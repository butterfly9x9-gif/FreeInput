#include "app/ordered_input.h"
#include "core/core.h"
#include "output/runtime.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <limits>
#include <numbers>
#include <stdexcept>
using namespace mapper;
using namespace mapper::core;
namespace qm=mapper::core::quaternion_motion;
namespace {
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
void near(double a,double b,double eps,const char* why){check(std::abs(a-b)<=eps,why);}
constexpr double pi=std::numbers::pi,g=9.80665;
std::shared_ptr<input::HidInputDescription> description(){
 auto d=std::make_shared<input::HidInputDescription>();d->semantic_extension_version=1;
 d->collections.push_back({0x20,0x76,UINT16_MAX,0,1});
 for(int kind=0;kind<2;++kind)for(int axis=0;axis<3;++axis){
  input::HidInputField f{};f.usage_page=0x20;f.usage=(kind?0x453:0x457)+axis;
  f.report_id=1;f.bit_size=32;f.bit_offset=(kind*3+axis)*32;f.logical_min=-1'000'000'000;
  f.logical_max=1'000'000'000;f.unit=kind?0xE011:0xF012;f.unit_exponent=kind?-4:-6;
  f.variable=true;f.link_collection=0;d->fields.push_back(f);
 }
 d->report_bits.resize(2);d->report_bits[1]=192;d->input_report_bytes=25;return d;
}
qm::Config config(double gain=1){qm::Config c{};c.id=1;c.sensor_frame_verified=true;c.rotation_gain=gain;
 c.gravity_correction_per_second=0;c.max_gap_ns=100'000'000;
 c.gyro_field={0x20,0x457,1,0,{{0x20,0x76,0}}};
 c.accel_field={0x20,0x453,1,0,{{0x20,0x76,0}}};return c;}
input::UnifiedPhysicalInputFrame frame(std::shared_ptr<input::HidInputDescription> d,
  unsigned seq,std::uint64_t host,std::uint64_t measured,qm::Vec3 gyro,qm::Vec3 accel,
  std::uint64_t segment=1){
 input::UnifiedPhysicalInputFrame f{};f.valid=true;f.identity={0x1234,0x5678,1,1,5,0,input::Bus::Usb};
 f.capabilities.gyro=f.capabilities.accel=true;f.sequence=seq;f.timestamp_ns=host;
 f.hid_description=d;
 const double values[6]={gyro.x,gyro.y,gyro.z,accel.x,accel.y,accel.z};
 for(unsigned i=0;i<6;++i){const auto& field=d->fields[i];input::HidReportFieldValue v{};
  v.field_index=i;v.usage_page=field.usage_page;v.usage=field.usage;v.report_id=1;
  v.logical_min=field.logical_min;v.logical_max=field.logical_max;v.bit_size=32;v.variable=true;
  v.logical_value=std::llround(values[i]*1'000'000);v.valid=true;f.hid_report_fields.push_back(v);}
 input::HidSensorSampleTime stamp{};stamp.collection_index=0;stamp.sample_ordinal=0;
 stamp.timestamp_ns=host;stamp.source_arrival_timestamp_ns=host;
 stamp.timing=input::SensorTiming::DeviceClockAnchored;stamp.measurement_time=input::SensorMeasurementTime{measured,segment};
 f.hid_sensor_sample_times.push_back(stamp);return f;
}
// A single real Core report can contain multiple measured IMU samples. Use
// distinct device times to complete calibration without sleeping or changing
// the motion trajectory subsequently tested.
void prepare_calibrated(app::OrderedInputProcessor& core,
                        const std::shared_ptr<input::HidInputDescription>& d,
                        std::uint64_t instance=0) {
 auto quiet=frame(d,0,0,0,{}, {0,g,0},99);
 quiet.hid_report_fields.clear();quiet.hid_sensor_sample_times.clear();
 for(unsigned ordinal=0;ordinal<=1000;++ordinal) {
  for(unsigned field=0;field<d->fields.size();++field) {
   input::HidReportFieldValue value{};const auto& def=d->fields[field];
   value.field_index=field;value.usage_page=def.usage_page;value.usage=def.usage;
   value.report_id=1;value.logical_min=def.logical_min;value.logical_max=def.logical_max;
   value.bit_size=32;value.variable=true;value.sample_ordinal=ordinal;value.valid=true;
   value.logical_value=field%6==4?9'806'650:0;
   quiet.hid_report_fields.push_back(value);
  }
  input::HidSensorSampleTime stamp{};stamp.collection_index=0;stamp.sample_ordinal=ordinal;
  stamp.timing=input::SensorTiming::DeviceClockAnchored;
  stamp.measurement_time=input::SensorMeasurementTime{std::uint64_t(ordinal)*10'000'000,99};
  quiet.hid_sensor_sample_times.push_back(stamp);
 }
 core.process(quiet,instance);
 bool ready=false;for(const auto& event:core.take_calibration_events())
  ready|=event.status==core::gyro_calibration::Status::Ready;
 check(ready,"multi-sample stationary Core calibration fixture reached Ready");
}
// A selected-axis speed of 1 deg/s with 50 deg/s of unused roll.
void compare_outputs(std::optional<qm::RayStrategy> strategy,gyro_motion::AimMode mode,unsigned interval_ms) {
    const auto d=description();
    const double rad=pi/180;
    gyro_motion::AimShaping aim;
    aim.mode=mode;aim.common.deadzone_rad_s=.2*rad;aim.common.reduction_end_rad_s=2.35*rad;
    aim.deadzone.fill(.2*rad);aim.end.fill(2.35*rad);aim.sensitivity={2,.5};
    const gyro_motion::MouseMapping mouse{360000,1};
    const gyro_motion::JoystickMapping stick{0,10*rad,0,1};
    HidOutputSelector x{0,{1,0x32,1,0,{{1,5,0}}}},y{0,{1,0x35,1,0,{{1,5,0}}}};
    BasicProfile profile,reference;
    if(strategy){
        auto q=config(2);
        q.virtual_imu=qm::Config::VirtualImuTargets{
            {0,{0x20,0x453,0,0,{{0x20,0x73,0}}}}, {0,{0x20,0x457,0,0,{{0x20,0x76,0}}}}};
        q.shaping.reduction_end_rad_s=100*rad;
        reference.quaternion_motions.push_back(q);
        q.laser_pointer=qm::Config::LaserConfig{qm::Config::LaserConfig::Target::Mouse,pi/3,0,1,1};
        q.laser_pointer->gravity_ray_mouse=true;q.laser_pointer->strategy=*strategy;
        q.aim_shaping=aim;q.mouse_mapping=mouse;q.joystick_mapping=stick;
        q.joystick_x_hid=x;q.joystick_y_hid=y;
        profile.quaternion_motions.push_back(q);
    }else{
        BasicBinding b{1,{SourceKind::Gyro,0},{TargetKind::MouseMotion,0}};
        b.source.hid=config().gyro_field;b.gyro=GyroConfig{};
        auto& g=*b.gyro;g.horizontal_axis=1;g.vertical_axis=0;
        g.horizontal_sign=-1;g.vertical_sign=1;
        g.aim_shaping=aim;g.mouse_mapping=mouse;g.joystick_mapping=stick;
        g.joystick_x_target=TargetReference{TargetKind::Axis,0,x};
        g.joystick_y_target=TargetReference{TargetKind::Axis,0,y};
        profile.bindings.push_back(b);
    }
    app::OrderedInputProcessor mapper(profile),imu(reference);
    prepare_calibrated(mapper,d);if(strategy)prepare_calibrated(imu,d);
    auto baseline=frame(d,1,11'000'000'000ULL,10'010'000'000ULL,{}, {0,g,0},99);
    mapper.process(baseline);imu.process(baseline);
    const auto interval_ns=interval_ms*1'000'000ULL;
    auto measured=frame(d,2,11'000'000'000ULL+interval_ns,10'010'000'000ULL+interval_ns,{0,rad,50*rad},{0,g,0},99);
    const auto out=mapper.process(measured);
    const auto control=imu.process(measured);
    const auto expected_counts=-std::trunc(2*(1-.2)/(2.35-.2)*interval_ms);
    const double counts=out.events.empty()?0:out.events.front().x;
    check(counts==expected_counts && out.events.size()<=1,"shaped mouse count");
    auto axis=std::find_if(out.hid_fields.begin(),out.hid_fields.end(),[&](const auto& f){return f.target==x;});
    check(axis!=out.hid_fields.end(),"missing shaped stick X");
    near(axis->value,-2438,1,"shaped stick X");
    if(strategy){
        check(out.hid_sensor_samples.size()==6,"missing six-axis output");
        for(const auto& axis:out.hid_sensor_samples)
            check(axis.matched_interval==0,"legacy three-dimensional IMU entered matched encoder");
        const auto& sample=out.quaternion_motion_samples.at(0);
        const auto& original=control.quaternion_motion_samples.at(0);
        near(qm::norm(sample.imu.gyro_rad_s-original.imu.gyro_rad_s),0,0,"virtual gyro changed");
        near(qm::norm(sample.imu.accel_m_s2-original.imu.accel_m_s2),0,0,"virtual accel changed");
        near(qm::norm(qm::log_rotation(qm::conjugate(sample.physical)*original.physical)),0,1e-14,"physical pose changed");
    }
}
// Independent forward evaluation uses reported specific force, not the inverse's
// midpoint or its internal virtual angles. The GMH reference uses gravity DOWN.
std::array<double,2> native_camera(qm::GameSpace mode,qm::Vec3 gyro,qm::Vec3 accel){
    const auto up=qm::unit(accel);
    if(mode==qm::GameSpace::LocalYaw)return {gyro.y,gyro.x};
    if(mode==qm::GameSpace::LocalRoll)return {gyro.z,gyro.x};
    if(mode==qm::GameSpace::Player){
        const double yaw=up.y*gyro.y+up.z*gyro.z;
        return {std::copysign(std::min(1.41*std::abs(yaw),std::hypot(gyro.y,gyro.z)),yaw),gyro.x};
    }
    auto pitch=qm::Vec3{1,0,0}-up*up.x;
    const double side=std::clamp((std::max(std::abs(up.y),std::abs(up.z))-.125)/.125,0.,1.);
    return {qm::dot(up,gyro),side*qm::dot(qm::unit(pitch),gyro)};
}
void long_native_trajectory(){
    // Simultaneous 20/10 degree pan, then repeated reversals, then a slow
    // correction and a hard stop. Independently integrate the decoded camera.
    gyro_motion::AimShaping shaping;
    shaping.common.deadzone_rad_s=.2*pi/180;
    shaping.common.reduction_end_rad_s=2.35*pi/180;
    const auto slow=gyro_motion::aim_rate({pi/180,.3*pi/180},shaping);
    near(slow[0]*180/pi,.39257239576328135,1e-12,"Circular matched example H");
    near(slow[1]*180/pi,.1177717187289844,1e-12,"Circular matched example V");
    double worst=0, slow_error=0;
    for(auto space:{qm::GameSpace::LocalYaw,qm::GameSpace::LocalRoll,qm::GameSpace::World,qm::GameSpace::Player}){
        qm::MatchedTrajectory trajectory;
        double elapsed=0,dh=0,dv=0;
        for(unsigned i=0;i<200000;++i){
            double dt=(1+i%4)*.0005;
            double h=i<800?20:i<5000?65*std::cos(elapsed*3):i<199000?slow[0]*180/pi:0;
            double v=i<800?10:i<5000?28*std::sin(elapsed*2):i<199000?slow[1]*180/pi:0;
            gyro_motion::AngularMotion2D a{{h*pi/180*dt,v*pi/180*dt},dt};a.valid=true;
            const auto imu=trajectory.advance({space,1,1},a);
            const auto out=native_camera(space,imu.gyro_rad_s,imu.accel_m_s2);
            dh+=(out[0]*180/pi-h)*dt;dv+=(out[1]*180/pi-v)*dt;elapsed+=dt;
            worst=std::max({worst,std::abs(dh),std::abs(dv)});
            if(i==799){near(elapsed,1,1e-12,"20/10 duration");near(dh,0,1e-9,"20 degree pan");near(dv,0,1e-9,"10 degree tilt");}
            if(i==199000)slow_error=std::max({slow_error,std::abs(dh),std::abs(dv)});
            if(i>=199000)near(qm::norm(imu.gyro_rad_s),0,1e-10,"long stop");
        }
    }
    std::cout<<"250s each: worst cumulative degrees "<<worst<<" at slow phase end "<<slow_error<<"\n";
    check(worst<1e-7,"long native camera drift");
}
void matched_matrix(unsigned version=3,gyro_filter::Mode filter_mode=gyro_filter::Mode::Wdp){
    const auto desc=description();
    double max_rate=0,max_path=0,max_si_rate=0,max_pose=0,max_direction=0;
    for(int source=0;source<4;++source)for(auto space:{qm::GameSpace::LocalYaw,qm::GameSpace::LocalRoll,
        qm::GameSpace::World,qm::GameSpace::Player})for(auto mode:{gyro_motion::AimMode::Circular,
        gyro_motion::AimMode::Elliptical,gyro_motion::AimMode::PerAxis}){
        qm::Config::VirtualImuTargets targets{{0,{0x20,0x453,0,0,{{0x20,0x73,0}}}},
            {0,{0x20,0x457,0,0,{{0x20,0x76,0}}}},qm::AimMatch{space,-1.7,.8}};
        gyro_motion::AimShaping aim;aim.mode=mode;aim.sensitivity={1.6,.85};
        aim.common.deadzone_rad_s=.2*pi/180;aim.common.reduction_end_rad_s=2.35*pi/180;
        aim.deadzone={.2*pi/180,.6*pi/180};aim.end={1*pi/180,2.35*pi/180};
        if(mode==gyro_motion::AimMode::PerAxis)aim.end[0]=0;
        if(mode!=gyro_motion::AimMode::Circular){
            aim.common.acceleration_max_multiplier=2;aim.common.curve=gyro_motion::Curve::Convex;
        }
        BasicProfile p;
        if(source==0){
            BasicBinding b{1,{SourceKind::Gyro,0},{TargetKind::Sensor,0,targets.gyro_x}};
            b.source.hid=config().gyro_field;b.gyro=GyroConfig{};b.gyro->filter.parameter_version=version;b.gyro->filter.mode=filter_mode;b.gyro->filter.peak_stop=filter_mode==gyro_filter::Mode::Peak||filter_mode==gyro_filter::Mode::Combined;b.gyro->aim_shaping=aim;b.gyro->virtual_imu=targets;
            p.bindings.push_back(b);
        }else{
            auto q=config();q.filter.parameter_version=version;q.filter.mode=filter_mode;q.filter.peak_w=version==3;q.filter.peak_stop=filter_mode==gyro_filter::Mode::Peak||filter_mode==gyro_filter::Mode::Combined;q.aim_shaping=aim;q.virtual_imu=targets;
            q.laser_pointer=qm::Config::LaserConfig{qm::Config::LaserConfig::Target::Imu};
            q.laser_pointer->gravity_ray_mouse=true;
            q.laser_pointer->strategy=source==1?qm::RayStrategy::Legacy:source==2?qm::RayStrategy::LocalPitch:qm::RayStrategy::UsbLatitude;
            p.quaternion_motions.push_back(q);
        }
        app::OrderedInputProcessor processor(p);prepare_calibrated(processor,desc);
        std::uint64_t ns=11000000000ULL;
        // New device-clock segment: establish a neutral start, independent of calibration samples.
        processor.process(frame(desc,1,ns,ns,{}, {0,g,0},100));
        qm::Quat phys{},replayed{};double path[2]{};
        for(unsigned i=1;i<=1600;++i){
            const auto interval=250000ULL+(i%7)*300000ULL;const double dt=interval*1e-9;
            ns+=interval;double t=i*.009;
            double amp=i<400?2.0:i<900?.012:i<1350?1.3:0;
            qm::Vec3 w{amp*std::sin(t*1.3),amp*std::cos(t),amp*.7*std::cos(t*2.3)};
            phys=qm::unit(phys*qm::exp_rotation(w*dt));
            auto out=processor.process(frame(desc,i+1,ns,ns,w,qm::rotate(qm::conjugate(phys),{0,g,0}),100));
            check(out.hid_sensor_samples.size()==6 && out.events.empty(),"IMU-only routes");
            const auto& r=out.quaternion_motion_samples.at(0);
            auto game=native_camera(space,r.imu.gyro_rad_s,r.imu.accel_m_s2);
            qm::Vec3 groups[2];
            for(int k=0;k<2;++k){
                const auto& s=out.hid_sensor_samples;
                const auto vector=k?r.imu.gyro_rad_s:r.imu.accel_m_s2;
                const double expected_axes[]={vector.x,vector.y,vector.z};
                for(int axis=0;axis<3;++axis){
                    const auto& field=s[k*3+axis];
                    near(field.matched_si,expected_axes[axis],0,"lost full precision before report encoder");
                    near(field.matched_interval,dt,1e-15,"wrong matched integration time");
                    check(field.motion_id==r.motion_id && field.trajectory_segment==r.trajectory_segment,
                          "wrong matched trajectory identity");
                }
                groups[k]={s[k*3].micro_si*1e-6,s[k*3+1].micro_si*1e-6,s[k*3+2].micro_si*1e-6};
                check(s[k*3].measurement_time && s[k*3].measurement_time->second==ns,"sensor timestamp");
            }
            const auto encoded=native_camera(space,groups[1],groups[0]);
            auto expected=r.gravity_ray_motion.rate();
            for(unsigned axis=0;axis<2;++axis){
                const double gain=axis?.8:-1.7;game[axis]*=gain;
                const auto delta=game[axis]-expected[axis];
                max_rate=std::max(max_rate,std::abs(delta));path[axis]+=delta*dt;
                max_path=std::max(max_path,std::abs(path[axis]));
                max_si_rate=std::max(max_si_rate,std::abs(encoded[axis]*gain-expected[axis]));
            }
            if(std::hypot(expected[0],expected[1])>1e-5)
                max_direction=std::max(max_direction,std::abs(std::atan2(game[0]*expected[1]-game[1]*expected[0],
                    game[0]*expected[0]+game[1]*expected[1])));
            replayed=qm::unit(replayed*qm::exp_rotation(r.imu.gyro_rad_s*dt));
            max_pose=std::max(max_pose,qm::norm(qm::log_rotation(qm::conjugate(replayed)*r.imu_virtual_rotation)));
            near(qm::norm(r.imu.accel_m_s2-qm::rotate(qm::conjugate(replayed),{0,g,0})),0,1e-8,"specific force consistency");
            if(space==qm::GameSpace::World || space==qm::GameSpace::Player)near(r.imu.accel_m_s2.x,0,1e-9,"canonical sidetilt");
            if(!amp)near(qm::norm(r.imu.gyro_rad_s),0,1e-9,"stopped virtual Gyro");
        }
        check(processor.shutdown().hid_sensor_samples.empty(),"shutdown replayed IMU");
    }
    std::cout<<"matched 48 paths, rad units: max_rate="<<max_rate<<" max_path="<<max_path
        <<" max_micro_si_rate="<<max_si_rate<<" max_pose="<<max_pose<<" max_direction="<<max_direction<<"\n";
    check(max_rate<1e-8 && max_path<1e-9 && max_si_rate<3e-6 && max_pose<1e-9 && max_direction<1e-7,
        "forward camera error");
}
void legacy_scalar_targets() {
    // Compare with the same neutral-shaping replay on 927bc0e:
    // Mouse -20, stick-only -3277, dual (-20,-3277).
    for(unsigned outputs:{1U,2U,3U}){
        const bool mouse=outputs&1,stick=outputs&2;
        BasicBinding b{1,{SourceKind::Gyro,0},{mouse?TargetKind::MouseMotion:TargetKind::Axis,0}};
        b.source.hid=config().gyro_field;b.gyro=GyroConfig{};
        auto& gyro=*b.gyro;gyro.horizontal_axis=1;gyro.vertical_axis=0;gyro.horizontal_sign=-1;
        if(mouse)gyro.mouse_mapping=gyro_motion::MouseMapping{369000,2};
        if(stick){
            gyro.joystick_mapping=gyro_motion::JoystickMapping{0,10*pi/180,0,1};
            gyro.joystick_y_target={TargetKind::Axis,1};
            if(mouse)gyro.joystick_x_target=TargetReference{TargetKind::Axis,0};
        }
        BasicProfile p;p.bindings.push_back(b);app::OrderedInputProcessor core(p);
        const auto d=description();prepare_calibrated(core,d);
        core.process(frame(d,1,11000000000,10010000000,{}, {0,g,0},99));
        const auto out=core.process(frame(d,2,11010000000,10020000000,{0,pi/180,0},{0,g,0},99));
        check(mouse?(out.events.size()==1 && out.events[0].x==-20):out.events.empty(),"legacy mouse scalar");
        if(stick)check(out.axes.at(0)==(mouse?-6553:-3277),"legacy stick scalar");
    }
}
void filter_integration(unsigned version=3){
 const auto d=description();
 // Compare actual Core mouse/stick output against selected, signed 2D rates.
 // The unselected physical axis differs radically in a second independent Core.
 for(auto shape:{gyro_motion::AimMode::Circular,gyro_motion::AimMode::Elliptical,gyro_motion::AimMode::PerAxis})
 for(int axes=0;axes<3;++axes)for(int mode=0;mode<(version==4?5:4);++mode){
  BasicProfile p;BasicBinding b{1,{SourceKind::Gyro,0},{TargetKind::MouseMotion,0}};
  b.source.hid=config().gyro_field;b.gyro=GyroConfig{};auto& cfg=*b.gyro;
  cfg.horizontal_axis=axes;cfg.vertical_axis=(axes+1)%3;cfg.horizontal_sign=-1;cfg.vertical_sign=1;
  cfg.filter.parameter_version=version;cfg.filter.mode=mode==0?gyro_filter::Mode::Raw:mode==1?gyro_filter::Mode::Observe:gyro_filter::Mode::Wdp;
  cfg.filter.peak_w=version==3&&mode==3;if(version==4){cfg.filter.mode=static_cast<gyro_filter::Mode>(mode);cfg.filter.peak_stop=mode>=3;}cfg.mouse_mapping=gyro_motion::MouseMapping{12000,1};
  gyro_motion::AimShaping aim;aim.mode=shape;aim.sensitivity={1.6,.8};
  aim.common.deadzone_rad_s=.2*pi/180;aim.common.reduction_end_rad_s=2.35*pi/180;
  aim.common.acceleration_max_multiplier=2;aim.deadzone={.003,.006};aim.end={.02,.04};cfg.aim_shaping=aim;
  cfg.joystick_mapping=gyro_motion::JoystickMapping{};
  cfg.joystick_x_target=TargetReference{TargetKind::Axis,0};cfg.joystick_y_target=TargetReference{TargetKind::Axis,1};
  p.bindings.push_back(b);app::OrderedInputProcessor core(p),other(p);prepare_calibrated(core,d);prepare_calibrated(other,d);
  auto ref=std::make_unique<gyro_filter::Engine>();double mouse[2]{};long counts[2]{};
  uint64_t ns=11'000'000'000ULL;
  core.process(frame(d,1,ns,ns,{}, {0,g,0},100));other.process(frame(d,1,ns,ns,{}, {0,g,0},100));
  for(unsigned i=1;i<=800;++i){ns+=1'000'000;double a[3]{};
   a[axes]=std::round(.1*std::sin(i*.09)*1e6)/1e6;
   a[(axes+1)%3]=std::round(.025*std::cos(i*.073)*1e6)/1e6;
   auto out=core.process(frame(d,i+1,ns,ns,{a[0],a[1],a[2]},{0,g,0},100));
   a[(axes+2)%3]=50*std::sin(i*.18);
   auto alt=other.process(frame(d,i+1,ns,ns,{a[0],a[1],a[2]},{0,g,0},100));
   check(out.axes==alt.axes,"unused physical axis changed filtered stick");
   check(out.events.size()==alt.events.size(),"unused physical axis changed mouse edge");
   for(size_t j=0;j<out.events.size();++j)check(out.events[j].x==alt.events[j].x&&out.events[j].y==alt.events[j].y,"unused physical axis changed mouse counts");
   // Input's standardized float representation is the production boundary.
   const auto v=ref->process({-double(float(a[axes])),double(float(a[(axes+1)%3]))},.001,cfg.filter);
   auto shaped=gyro_motion::aim_rate({v.x,v.y},aim);auto stick=gyro_motion::stick(shaped,*cfg.joystick_mapping);
   near(out.axes.at(0),stick[0],1,"filter order stick H");near(out.axes.at(1),stick[1],1,"filter order stick V");
   for(int j=0;j<2;++j)mouse[j]+=shaped[j]*.001*12000/(2*pi);
   for(const auto& e:out.events){counts[0]+=e.x;counts[1]+=e.y;}
  }
  near(counts[0],mouse[0],1.001,"mouse fractional carry H");near(counts[1],mouse[1],1.001,"mouse fractional carry V");
  core.shutdown();other.shutdown();
 }
 std::cout<<"Simple versioned Core paths: axis selection -> 2D filter -> shaping -> mouse/stick; unused axis isolation passed\n";
}

void universal_filter_matrix(unsigned version=3){
 const auto d=description();unsigned paths=0,changed=0;
 for(int strategy=0;strategy<3;++strategy)for(int mode=0;mode<(version==4?5:4);++mode){
  std::vector<std::array<double,2>> reference;
  for(auto shape:{gyro_motion::AimMode::Circular,gyro_motion::AimMode::Elliptical,gyro_motion::AimMode::PerAxis}){
   auto q=config();q.laser_pointer=qm::Config::LaserConfig{qm::Config::LaserConfig::Target::Mouse,pi/3};
   q.laser_pointer->gravity_ray_mouse=true;q.laser_pointer->strategy=static_cast<qm::RayStrategy>(strategy);
   q.filter.parameter_version=version;q.filter.mode=mode==0?gyro_filter::Mode::Raw:mode==1?gyro_filter::Mode::Observe:gyro_filter::Mode::Wdp;
   q.filter.peak_w=version==3&&mode==3;if(version==4){q.filter.mode=static_cast<gyro_filter::Mode>(mode);q.filter.peak_stop=mode>=3;}q.aim_shaping=gyro_motion::AimShaping{};q.aim_shaping->mode=shape;
   q.aim_shaping->sensitivity={1.3,.7};q.aim_shaping->common.deadzone_rad_s=.001;
   q.aim_shaping->common.reduction_end_rad_s=.02;q.aim_shaping->deadzone={.001,.002};q.aim_shaping->end={.02,.03};
   q.mouse_mapping=gyro_motion::MouseMapping{12000,1};q.joystick_mapping=gyro_motion::JoystickMapping{0,1,0,1};
   BasicProfile p;p.quaternion_motions.push_back(q);app::OrderedInputProcessor core(p);prepare_calibrated(core,d);
   auto engine=std::make_unique<gyro_filter::Engine>();std::uint64_t ns=11000000000ULL;
   core.process(frame(d,1,ns,ns,{}, {0,g,0},100));double counts[2]{},expected_counts[2]{};
   for(unsigned i=1;i<=500;++i){
    ns+=1000000;const double a=i<450?.08*std::sin(i*.14):0;
    const auto out=core.process(frame(d,i+1,ns,ns,{a*.8,a,a*.3},{0,g,0},100));
    const auto& r=out.quaternion_motion_samples.at(0);
    auto y=engine->process({r.aim_filter_input[0],r.aim_filter_input[1]},.001,q.filter);
    near(r.aim_filter_output[0],y.x,1e-15,"universal H filter executed once");
    near(r.aim_filter_output[1],y.y,1e-15,"universal V filter executed once");
    if(shape==gyro_motion::AimMode::Circular)reference.push_back(r.aim_filter_output);
    else check(reference[i-1]==r.aim_filter_output,"shaping changed Filter history");
    if(mode<2)check(r.aim_filter_output==r.aim_filter_input,"Raw/Observe not exact");
    if(r.aim_filter_output!=r.aim_filter_input)++changed;
    const auto shaped=gyro_motion::aim_rate({y.x,y.y},*q.aim_shaping);
    const auto stick=gyro_motion::stick(shaped,*q.joystick_mapping);
    for(int axis=0;axis<2;++axis){
     near(r.gravity_ray_motion.rate()[axis],shaped[axis],1e-15,"spatial filter before shape");
     near(out.axes.at(axis),stick[axis],1,"spatial filtered stick");
     expected_counts[axis]+=shaped[axis]*.001*12000/(2*pi);
    }
    for(const auto& e:out.events){counts[0]+=e.x;counts[1]+=e.y;}
    if(i>=450)check(y.x==0&&y.y==0,"spatial stop tail");
   }
   for(int axis=0;axis<2;++axis)near(counts[axis],expected_counts[axis],1.001,"spatial mouse fractional carry");
   core.shutdown();++paths;
  }
 }
 check(changed>0,"matrix did not exercise actual suppression");
 std::cout<<"Universal spatial filter: "<<paths<<" strategy/mode/shaping paths; changed samples="<<changed<<"\n";
}

void legacy_and_lifecycle_filter(){
 const auto d=description();BasicProfile input_profile;auto input_motion=config();input_motion.mouse_counts_per_radian=1;
 input_profile.quaternion_motions.push_back(input_motion);app::OrderedInputProcessor input_core(input_profile);prepare_calibrated(input_core,d);
 std::uint64_t ns=11000000000ULL;unsigned sequence=1;
 auto pipeline=std::make_unique<qm::Pipeline>(),fresh=std::make_unique<qm::Pipeline>();
 for(int path=0;path<5;++path)for(auto mode:{gyro_filter::Mode::Raw,gyro_filter::Mode::Observe,gyro_filter::Mode::Wdp}){
  auto q=config();q.filter.mode=mode;q.mouse_mapping=gyro_motion::MouseMapping{12000,1};
  if(path){q.laser_pointer=qm::Config::LaserConfig{qm::Config::LaserConfig::Target::Mouse,pi/3};
   q.laser_pointer->gravity_horizontal_fallback=path==2;q.laser_pointer->local_equator_mouse=path==3;
   if(path==4){q.mouse_mapping.reset();q.joystick_mapping=gyro_motion::JoystickMapping{0,1,0,1};q.laser_pointer->target=qm::Config::LaserConfig::Target::Joystick;}}
  qm::Pipeline::validate(q);pipeline->clear();fresh->clear();auto engine=std::make_unique<gyro_filter::Engine>();
  auto raw=q;raw.filter.mode=gyro_filter::Mode::Raw;
  SourceKey key{};
  for(unsigned i=0;i<=350;++i){
   ns+=1000000;auto f=frame(d,++sequence,ns,ns,{.03*std::sin(i*.14),.04*std::sin(i*.17),.01*std::cos(i*.1)},{0,g,0},100);
   input_core.process(f);key={f.identity,0};const auto& state=*input_core.input_state().find(key);
   const auto a=pipeline->consume(q,key,state).at(0),b=fresh->consume(raw,key,state).at(0);
   if(!i)continue;
   const gyro_filter::Vec2 x=path?gyro_filter::Vec2{(path==4?b.laser.dx:b.laser.mouse_dx)/.001,b.laser.dy/.001}:
       gyro_filter::Vec2{b.direction_delta.horizontal/.001,b.direction_delta.vertical/.001};
   const auto y=engine->process(x,.001,q.filter);
   const gyro_filter::Vec2 actual=path?gyro_filter::Vec2{(path==4?a.laser.dx:a.laser.mouse_dx)/.001,
       (path==4&&a.has_filtered_chart?a.filtered_chart_vertical:a.laser.dy)/.001}:
       gyro_filter::Vec2{a.direction_delta.horizontal/.001,a.direction_delta.vertical/.001};
   near(actual.x,y.x,1e-14,"legacy projection filter H");near(actual.y,y.y,1e-14,"legacy projection filter V");
  }
 }
 // A strategy change resets projection history but preserves physical attitude.
 // Compare against an uninterrupted sensor stream and an independent filter.
 auto q=config();q.filter.mode=gyro_filter::Mode::Wdp;q.mouse_mapping=gyro_motion::MouseMapping{12000,1};
 q.laser_pointer=qm::Config::LaserConfig{qm::Config::LaserConfig::Target::Mouse,pi/3};q.laser_pointer->gravity_ray_mouse=true;
 pipeline->clear();fresh->clear();
 const auto uninterrupted=q;
 auto isolated=std::make_unique<qm::Pipeline>();
 auto reference=std::make_unique<gyro_filter::Engine>();
 for(unsigned i=0;i<=650;++i){
  ns+=1000000;auto f=frame(d,++sequence,ns,ns,{.03*std::sin(i*.2),.05*std::cos(i*.17),0},{0,g,0},101);
  input_core.process(f);SourceKey key{f.identity,0};const auto& state=*input_core.input_state().find(key);
  if(i==300)q.laser_pointer->strategy=qm::RayStrategy::LocalPitch;
  if(i==450)q.laser_pointer->strategy=qm::RayStrategy::UsbLatitude;
  const auto a=pipeline->consume(q,key,state).at(0),b=fresh->consume(uninterrupted,key,state).at(0);
  const auto solo=isolated->consume(q,key,state).at(0);
  check(a.aim_filter_input==solo.aim_filter_input&&a.aim_filter_output==solo.aim_filter_output,
        "unrelated source affected projection");
  check(a.physical.w==b.physical.w&&a.physical.x==b.physical.x&&
        a.physical.y==b.physical.y&&a.physical.z==b.physical.z,"projection interrupted sensor attitude");
  if(i==0||i==300||i==450||i==551){
   reference->reset();
   check(a.aim_filter_input==std::array<double,2>{}&&a.aim_filter_output==std::array<double,2>{},
         "motion leaked into projection rebase");
  }else{
   const auto expected=reference->process({a.aim_filter_input[0],a.aim_filter_input[1]},.001,q.filter);
   near(a.aim_filter_output[0],expected.x,1e-15,"strategy inherited horizontal history");
   near(a.aim_filter_output[1],expected.y,1e-15,"strategy inherited vertical history");
  }
  // Feed an unrelated source into the shared pipeline; it must not affect key 0.
  auto other=key;other.instance=99;pipeline->consume(q,other,state);
  if(i==550){pipeline->erase(key);fresh->clear();isolated->clear();}
 }
 input_core.shutdown();std::cout<<"15 legacy projections/modes; strategy/source/erase isolation passed\n";
}

}
struct RawSink final: mapper::output::SessionAdapter {
 mapper::output::Status open() override{return mapper::output::Status::Ok;}
 mapper::output::Capabilities capabilities() const override{return {mapper::output::all_families,64,16,4};}
 mapper::output::Status submit_delivery(const mapper::output::Delivery&) override{return mapper::output::Status::Ok;}
 mapper::output::Status drain(std::chrono::milliseconds) override{return mapper::output::Status::Ok;}
 void cancel() noexcept override{}
 void close() noexcept override{}
};
int raw_axis(const UnifiedOutputFrame& f,unsigned usage){
 const auto i=std::find_if(f.hid_sensor_samples.begin(),f.hid_sensor_samples.end(),[&](const auto& v){return v.target.field.usage==usage;});
 check(i!=f.hid_sensor_samples.end(),"raw axis published");return i->micro_si;
}
void raw_transport_test() {
    auto d=description();auto q=config();BasicProfile p;
    RawImuConfig r{77,q.gyro_field,q.accel_field,{
        {0,{0x20,0x453,0,0,{{0x20,0x73,0}}}},
        {0,{0x20,0x457,0,0,{{0x20,0x76,0}}}}}};
    p.raw_imu.push_back(r);auto plan=compile_profile(p);
    check(target_requirement_frame(plan).hid_fields.size()==6,"raw target requirements");
    app::OrderedInputProcessor core(plan);
    auto f=frame(d,1,100000000,123000,{1,-2,3},{4,5,6},9);
    auto out=core.process(f,42);
    check(out.hid_sensor_samples.size()==6,"raw first sample without calibration");
    for(const auto& sample:out.hid_sensor_samples) {
        check(sample.source_instance==42 && sample.source_report_sequence==1,"raw source provenance");
        check(sample.timestamp_ns==123000 && sample.host_arrival_ns==100000000,"raw separate clocks");
    }
    check(raw_axis(out,0x458)==-2000000,"raw SI unchanged");
    check(out.quaternion_motion_samples.empty(),"raw is not a fabricated attitude trajectory");
    auto sink=std::make_shared<RawSink>();mapper::output::OutputRuntime runtime;
    check(runtime.start({{{1,mapper::output::all_families,sink}}})==mapper::output::Status::Ok,"raw output start");
    check(runtime.enqueue(out).status==mapper::output::Status::Ok,"raw first report admitted by real output runtime");
    auto broken=out;qm::Result fake;fake.motion_id=77;broken.quaternion_motion_samples.push_back(fake);
    check(runtime.enqueue(broken).status==mapper::output::Status::Invalid,"malformed attitude still rejected");
    runtime.shutdown();
    bool duplicate=false;try{core.process(f,42);}catch(const std::invalid_argument&){duplicate=true;}
    check(duplicate,"raw duplicate report rejected");
    check(core.reset().hid_sensor_samples.empty(),"raw reset does not invent samples");
    auto bad=p;bad.raw_imu.push_back(r);bool rejected=false;
    try{compile_profile(bad);}catch(const std::invalid_argument&){rejected=true;}
    check(rejected,"duplicate raw stream rejected");
}
void clutch_tests() {
    using M=gyro_clutch::Mode;
    for(auto mode:{M::HoldOff,M::HoldOn,M::Toggle}) {
        gyro_clutch::Settings settings;settings.mode=mode;gyro_clutch::State state;
        state.update(settings,true,0);check(state.allows(settings)==(mode!=M::HoldOn),"clutch initial");
        state.update(settings,true,.5);check(state.allows(settings)==(mode==M::HoldOn),"inclusive press");
        state.update(settings,true,.45);check(state.allows(settings)==(mode==M::HoldOn),"hysteresis no toggle repeat");
        state.update(settings,true,.4);check(state.allows(settings)==(mode==M::HoldOff),"inclusive release");
        state.update(settings,true,1);check(state.allows(settings)==(mode!=M::HoldOff),"second edge");
        state.update(settings,false,0);check(!state.allows(settings),"invalid fails closed");
    }
    auto d=description();auto q=config();
    for(auto mode:{M::HoldOff,M::HoldOn,M::Toggle})for(bool axis:{false,true}) {
        BasicProfile p; p.gyro_clutch=GyroClutchConfig{{axis?SourceKind::Axis:SourceKind::Button,0},{mode,true,1,.5,.4}};
        p.raw_imu.push_back({77,q.gyro_field,q.accel_field,{
            {0,{0x20,0x453,0,0,{{0x20,0x73,0}}}}, {0,{0x20,0x457,0,0,{{0x20,0x76,0}}}}}});
        BasicBinding button{99,{SourceKind::Button,0},{TargetKind::Button,0}};p.bindings.push_back(button);
        app::OrderedInputProcessor core(p);
        const auto send=[&](unsigned n,bool down,std::uint64_t instance=42) {
            auto f=frame(d,n,100000000+n*1000000,100000000+n*1000000,{1,2,3},{4,5,6},9);
            f.capabilities.button_count=1;f.buttons={down};
            f.capabilities.axis_count=1;f.axes={down?32767:-32768};
            return core.process(f,instance);
        };
        auto out=send(1,false);check((raw_axis(out,0x457)!=0)==(mode!=M::HoldOn),"raw initial gate");
        out=send(2,true);check((raw_axis(out,0x457)!=0)==(mode==M::HoldOn),"raw press gate");
        check(out.buttons[0],"clutch does not consume ordinary button");
        check(out.hid_sensor_samples.size()==6,"actual sensor publication retained");
        for(const auto& v:out.hid_sensor_samples)if(v.target.field.usage>=0x457 && v.target.field.usage<=0x459)
            check((v.micro_si!=0)==(mode==M::HoldOn),"published IMU sample respects gate");

        out=send(3,true);check((raw_axis(out,0x457)!=0)==(mode==M::HoldOn),"held no retrigger");
        out=send(4,false);check((raw_axis(out,0x457)!=0)==(mode==M::HoldOff),"raw release");
        out=send(1,false,43);check((raw_axis(out,0x457)!=0)==(mode!=M::HoldOn),"source isolation");
        core.disconnect({frame(d,1,0,0,{},{}).identity,42});
        out=send(1,false);check((raw_axis(out,0x457)!=0)==(mode!=M::HoldOn),"reconnect resets");
        core.replace_profile(p);
        out=send(2,false);check((raw_axis(out,0x457)!=0)==(mode!=M::HoldOn),"profile reload resets gate");
        check(core.shutdown().hid_sensor_samples.empty(),"shutdown has no replay");
    }
    // Both mapping producers keep consuming while closed; resumed output is only the fresh interval.
    for(bool quaternion:{false,true}) {
        BasicProfile p;p.gyro_clutch=GyroClutchConfig{{SourceKind::Button,0},{}};
        if(quaternion){auto c=config();c.mouse_mapping=gyro_motion::MouseMapping{360000,1};
            c.joystick_mapping=gyro_motion::JoystickMapping{0,1,0,1};p.quaternion_motions.push_back(c);}
        else{BasicBinding b{1,{SourceKind::Gyro,0},{TargetKind::MouseMotion,0}};b.source.hid=config().gyro_field;b.gyro=GyroConfig{};
            b.gyro->mouse_mapping=gyro_motion::MouseMapping{360000,1};b.gyro->joystick_mapping=gyro_motion::JoystickMapping{0,1,0,1};
            b.gyro->joystick_x_target=TargetReference{TargetKind::Axis,0};p.bindings.push_back(b);}
        app::OrderedInputProcessor core(p);prepare_calibrated(core,d);
        const auto send=[&](unsigned n,bool held){auto f=frame(d,n,11'000'000'000ULL+n*1000000,10'010'000'000ULL+n*1000000,{0,.5,0},{0,g,0},99);
            f.capabilities.button_count=1;f.buttons={held};return core.process(f);};
        send(1,false);auto moving=send(2,false);check(!moving.events.empty(),"open gyro mouse output");
        for(unsigned n=3;n<103;++n){auto closed=send(n,true);check(closed.events.empty(),"closed mouse suppressed");
            check(std::all_of(closed.axes.begin(),closed.axes.end(),[](auto v){return v==0;}),"closed gyro axes neutral");}
        auto resumed=send(103,false);check(!resumed.events.empty(),"resume maps fresh motion");
        for(const auto& e:resumed.events)check(std::abs(e.x)<100&&std::abs(e.y)<100,"resume no accumulated jump");
    }
    std::cout<<"gyro clutch: modes, hysteresis, Simple/Quaternion mouse+axes, raw IMU, source/lifecycle passed\n";
}
void standard_clutch_tests() {
 auto d=description();input::HidInputField button{};button.usage_page=9;button.usage=10;button.logical_max=1;button.report_id=1;button.variable=true;button.link_collection=0;d->fields.push_back(button);
 for(bool quaternion:{false,true})for(auto mode:{gyro_clutch::Mode::HoldOff,gyro_clutch::Mode::HoldOn,gyro_clutch::Mode::Toggle}){
  BasicProfile p;p.gyro_clutch=GyroClutchConfig{{SourceKind::Button,0},{}};p.gyro_clutch->settings.mode=mode;
  p.gyro_clutch->source.hid=HidFieldSelector{9,10,1,0,{{0x20,0x76,0}}};
  if(quaternion){auto c=config();c.mouse_mapping=gyro_motion::MouseMapping{360000,1};p.quaternion_motions.push_back(c);}
  else{BasicBinding b{1,{SourceKind::Gyro,0},{TargetKind::MouseMotion,0}};b.source.hid=config().gyro_field;b.gyro=GyroConfig{};b.gyro->mouse_mapping=gyro_motion::MouseMapping{360000,1};p.bindings.push_back(b);}
  app::OrderedInputProcessor core(p);
  const auto send=[&](unsigned n,bool held){auto f=frame(d,n,1'000'000'000ULL+n*1'000'000,1'000'000'000ULL+n*1'000'000,{0,.5,0},{0,g,0});
   input::HidReportFieldValue value{};value.field_index=6;value.usage_page=9;value.usage=10;value.report_id=1;value.variable=true;value.valid=true;value.logical_max=1;value.logical_value=held;f.hid_report_fields.push_back(value);
   return core.process_ordered(f);};
  send(1,false);auto open=send(2,false);check(open.events.empty()==(mode==gyro_clutch::Mode::HoldOn),"standard clutch initial");
  for(unsigned n=3;n<20;++n){auto out=send(n,true);check(out.events.empty()==(mode!=gyro_clutch::Mode::HoldOn),"standard HID clutch suppresses mouse");}
  auto released=send(20,false);check(released.events.empty()==(mode!=gyro_clutch::Mode::HoldOff),"standard clutch release");
  const auto& evidence=core.motion_diagnostics();
  check(evidence.clutch_checks==20 && evidence.clutch_pressed==17 && evidence.clutch_invalid==0,"runtime evidence counts actual HID clutch input");
  check(evidence.clutch_blocked>0 && evidence.blocked_gyro_mouse_counts>0,"runtime evidence distinguishes discarded gyro motion from published motion");
 }
}
void ordered_batch_delivery() {
 auto d=description();for(auto& field:d->fields)field.report_count=3;
 const qm::Config::VirtualImuTargets targets{
  {0,{0x20,0x453,0,0,{{0x20,0x73,0}}}}, {0,{0x20,0x457,0,0,{{0x20,0x76,0}}}}};
 struct Capture final:output::SessionAdapter {
  std::vector<UnifiedOutputFrame> frames;
  output::Status open() override{return output::Status::Ok;}
  output::Capabilities capabilities() const override{return {output::all_families,64,16,4};}
  output::Status submit_delivery(const output::Delivery& delivery) override{frames.push_back(delivery.frame);return output::Status::Ok;}
  output::Status drain(std::chrono::milliseconds) override{return output::Status::Ok;}
  void cancel() noexcept override{} void close() noexcept override{}
 };
 for(bool estimated:{false,true})for(unsigned path=0;path<5;++path) {
  BasicProfile profile;
  if(path==0) {
   BasicBinding b{1,{SourceKind::Gyro,0},{TargetKind::MouseMotion,0}};
   b.source.hid=config().gyro_field;b.gyro=GyroConfig{};
   b.gyro->horizontal_axis=1;b.gyro->horizontal_counts_per_radian=10000;
   b.gyro->joystick_mapping=gyro_motion::JoystickMapping{0,1,0,1};
   b.gyro->joystick_x_target=TargetReference{TargetKind::Axis,0};profile.bindings.push_back(b);
  } else if(path==1)profile.raw_imu.push_back({1,config().gyro_field,config().accel_field,targets});
  else {
   auto c=config();c.virtual_imu=targets;
   if(path>2){c.aim_shaping=gyro_motion::AimShaping{};c.virtual_imu->aim_match=qm::AimMatch{qm::GameSpace::LocalYaw,1,1};c.laser_pointer=qm::Config::LaserConfig{qm::Config::LaserConfig::Target::Imu,pi/3,0,1,1};c.laser_pointer->gravity_ray_mouse=true;c.laser_pointer->strategy=path==3?qm::RayStrategy::UsbLatitude:qm::RayStrategy::LocalPitch;}
   profile.quaternion_motions.push_back(c);
  }
  app::OrderedInputProcessor core(profile);if(path!=1)prepare_calibrated(core,d);
  const auto batch=[&](unsigned sequence,std::uint64_t host,std::uint64_t measured,bool moving) {
   auto f=frame(d,sequence,host,measured,{}, {0,g,0},99);
   f.hid_report_fields.clear();f.hid_sensor_sample_times.clear();
   for(unsigned ordinal=0;ordinal<3;++ordinal) {
    const auto rate=moving?.1*(ordinal+1):(estimated&&sequence>2?.0001*(sequence*3+ordinal):0);
    auto sample=frame(d,sequence,host,measured+ordinal*5'000'000ULL,{0,rate,0},{0,g,0},99);
    for(auto value:sample.hid_report_fields){value.sample_ordinal=ordinal;f.hid_report_fields.push_back(value);}
    auto stamp=sample.hid_sensor_sample_times.front();stamp.sample_ordinal=ordinal;
    if(estimated){stamp.timing=input::SensorTiming::Unspecified;stamp.measurement_time.reset();}
    f.hid_sensor_sample_times.push_back(stamp);
   }return f;
  };
  core.process_ordered(batch(1,11'000'000'000ULL,10'010'000'000ULL,false));
  core.process_ordered(batch(2,11'015'000'000ULL,10'025'000'000ULL,false));
  for(unsigned sequence=3;sequence<=32;++sequence)
   core.process_ordered(batch(sequence,11'000'000'000ULL+(sequence-1)*15'000'000ULL,10'010'000'000ULL+(sequence-1)*15'000'000ULL,false));
  auto result=core.process_ordered(batch(33,11'480'000'000ULL,10'490'000'000ULL,true));
  check(result.ordered_prefix.size()==2,"all output types preserve three sample states");
  auto sink=std::make_shared<Capture>();output::OutputRuntime runtime(3,output::WorkerMode::External);
  check(runtime.start({{{1,output::all_families,sink}}})==output::Status::Ok,"ordered output starts");
  for(const auto& step:result.ordered_prefix)check(runtime.enqueue(step).status==output::Status::Ok,"ordered prefix accepted");
  result.ordered_prefix.clear();check(runtime.enqueue(result).status==output::Status::Ok,"last sample accepted");
  check(runtime.enqueue(result).status==output::Status::Backpressure,"full ordered queue must apply backpressure, never replace samples");
  check(runtime.shutdown()==output::Status::Ok && sink->frames.size()==3 && runtime.stats().coalesced==0,"three samples reach adapter independently even for eventless IMU/stick frames");
  for(unsigned i=0;i<3;++i) {
   const auto& step=sink->frames[i];check(step.ordered_sensor_step,"sample barrier survives output routing");
   if(path==0) {
    check(!step.events.empty() && step.axes.size()>=2,"mouse and stick coexist in each independent sample");
    if(i)check(step.axes[0]>sink->frames[i-1].axes[0],"intermediate gyro joystick values are not overwritten");
   }else{
    check(step.hid_sensor_samples.size()==6,"exactly one complete IMU sample per delivery");
    check(step.hid_sensor_samples.front().sample_ordinal==i,"IMU ordinal survives mapping and queue");
    if(i)check(step.hid_sensor_samples.front().timestamp_ns-sink->frames[i-1].hid_sensor_samples.front().timestamp_ns==5'000'000,"sample timestamps retain 5 ms spacing even when submitted together");
    if(path==1)near(raw_axis(step,0x458),100000*(i+1),1,"raw sample values retain all intermediate rates");
   }
  }
 }
 std::cout<<"ordered sensor delivery: mouse, stick, raw IMU and spatial IMU; measured/estimated clocks PASS\n";
}
void high_rate_startup() {
 auto d=description();for(auto& field:d->fields)field.report_count=3;
 BasicProfile profile;
 const qm::Config::VirtualImuTargets targets{
  {0,{0x20,0x453,0,0,{{0x20,0x73,0}}}}, {0,{0x20,0x457,0,0,{{0x20,0x76,0}}}}};
 profile.raw_imu.push_back({1,config().gyro_field,config().accel_field,targets});
 app::OrderedInputProcessor core(profile);
 std::uint64_t previous=0;unsigned delivered=0;
 for(unsigned packet=0;packet<80;++packet){
  const auto host=11'000'000'000ULL+packet*125'000ULL;
  auto f=frame(d,packet+1,host,host,{}, {0,g,0},99);f.hid_report_fields.clear();f.hid_sensor_sample_times.clear();
  for(unsigned ordinal=0;ordinal<3;++ordinal){
   auto sample=frame(d,packet+1,host,host,{0,.1+(packet*3+ordinal)*.001,0},{0,g,0},99);
   for(auto value:sample.hid_report_fields){value.sample_ordinal=ordinal;f.hid_report_fields.push_back(value);}
   auto stamp=sample.hid_sensor_sample_times.front();stamp.sample_ordinal=ordinal;stamp.timing=input::SensorTiming::Unspecified;stamp.measurement_time.reset();f.hid_sensor_sample_times.push_back(stamp);
  }
  auto out=core.process_ordered(f);
  if(packet==0){check(out.deferred&&out.ordered_prefix.empty(),"unclocked startup waits for actual arrival cadence");continue;}
  if(packet<20)continue; // A declared count alone cannot establish three new instants.
  auto steps=std::move(out.ordered_prefix);out.ordered_prefix.clear();steps.push_back(std::move(out));
  for(const auto& step:steps){
   check(step.sensor_delivery_time.has_value(),"8k report missing sample clock");
   const auto timing=*step.sensor_delivery_time;
   if(previous){const auto dt=timing.sample_ns-previous;check(dt==41'666||dt==41'667,"8k physical reports must produce evenly spaced 24k sample times, including packet boundaries");}
   check(timing.batch_offset_ns>=125'000,"intentional startup buffering is separate from queue expiry");
   check(step.hid_sensor_samples.size()==6,"equal-value sample must not be deduplicated");
   previous=timing.sample_ns;++delivered;
  }
 }
 check(delivered==180,"confirmed independent batch clock must retain every measurement");
 std::cout<<"8k report/24k sample timeline: 180 confirmed samples, exact fractional-ns remainder PASS\n";
}
int main() try {
    high_rate_startup();
    ordered_batch_delivery();
    clutch_tests();standard_clutch_tests();
    raw_transport_test();
    legacy_and_lifecycle_filter();
    universal_filter_matrix();universal_filter_matrix(4);
    filter_integration();filter_integration(4);
    long_native_trajectory();
    matched_matrix();
    for(auto mode:{gyro_filter::Mode::Wdp,gyro_filter::Mode::Peak,gyro_filter::Mode::Combined})matched_matrix(4,mode);
    legacy_scalar_targets();
    for(auto mode:{gyro_motion::AimMode::Circular,gyro_motion::AimMode::Elliptical,gyro_motion::AimMode::PerAxis}){
        for(auto interval:{1U,10U}){
            compare_outputs(std::nullopt,mode,interval);
            for(auto s:{qm::RayStrategy::Legacy,qm::RayStrategy::UsbLatitude,qm::RayStrategy::LocalPitch})
                compare_outputs(s,mode,interval);
        }
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}

