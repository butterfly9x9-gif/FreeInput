#include "core/core.h"
#include "output/digital_delivery.h"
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
void prepare_calibrated(core::CoreProcessor& core,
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
void diagnostic_candidate_chain(){
 auto d=description();auto c=config();c.sensor_frame_verified=false;
 c.laser_pointer=qm::Config::LaserConfig{qm::Config::LaserConfig::Target::Joystick,.8,0,1,1};
 c.joystick_mapping=gyro_motion::JoystickMapping{.02,2,0,1};
 bool rejected=false;try {BasicProfile production;production.quaternion_motions.push_back(c);
     CoreProcessor blocked(production);}catch(const std::invalid_argument&){rejected=true;}
 check(!rejected,"legacy verification metadata does not block production Profile");
 CoreProcessor diagnostic(BasicProfile{});diagnostic.set_quaternion_diagnostic(c);
 prepare_calibrated(diagnostic,d,26);
 auto start=diagnostic.process(frame(d,1,11'000'000'000ULL,10'010'000'000ULL,{}, {0,g,0},99),26);
 check(start.events.empty()&&start.axes.empty()&&start.hid_fields.empty(),"diagnostic baseline has no output targets");
 auto moved=diagnostic.process(frame(d,2,11'010'000'000ULL,10'020'000'000ULL,{0,.4,0},{0,g,0},99),26);
 check(moved.events.empty()&&moved.axes.empty()&&moved.hid_fields.empty(),"diagnostic motion never creates mapped output");
 check(moved.quaternion_motion_samples.size()==1,"diagnostic emits one accepted sample");
 const auto& r=moved.quaternion_motion_samples.front();
 check(r.diagnostic_values&&r.source_instance==26&&r.timestamp_ns==10'020'000'000ULL,
       "diagnostic raw and pose refer to same measured source sample");
 near(r.diagnostic_raw_gyro.y,.4,1e-5,"raw gyro retained");
 near(r.diagnostic_calibrated_gyro.y,.4,1e-5,"calibrated gyro consumed by production estimator");
 near(r.diagnostic_raw_accel.y,g,1e-5,"raw accel retained");
 check(r.laser.valid&&r.laser.forward.x<0&&r.laser.x<0&&r.laser.reference_id!=0,
       "laser projection follows official virtual quaternion");
 for(const unsigned hz:{250u,500u,1000u}) {
  CoreProcessor sampled(BasicProfile{});sampled.set_quaternion_diagnostic(c);
  prepare_calibrated(sampled,d,27+hz);
  const auto first=10'010'000'000ULL;
  sampled.process(frame(d,1,11'000'000'000ULL,first,{}, {0,g,0},99),27+hz);
  auto last_time=first;
  for(unsigned step=1;step<=hz;++step){
   const auto measured=first+std::uint64_t(step)*1'000'000'000ULL/hz;
   const auto out=sampled.process(frame(d,step+1,11'000'000'000ULL+std::uint64_t(step)*1'000'000'000ULL/hz,
       measured,{0,.2,0},{0,g,0},99),27+hz);
   check(out.quaternion_motion_samples.size()==1,"diagnostic accepts each measured sample at every supported rate");
   const auto& sample=out.quaternion_motion_samples.front();
   check(sample.timestamp_ns==measured&&sample.timestamp_ns>last_time&&sample.laser.valid,
       "diagnostic pose and projection preserve ordered measurement time");
   last_time=measured;
  }
 }
 const auto stopped=diagnostic.shutdown();
 check(stopped.events.empty()&&stopped.axes.empty()&&stopped.hid_fields.empty(),"diagnostic shutdown has no output release");
}
void mathematics(){
 qm::Trajectory path;const auto q0=path.update({},2);
 const auto q1=path.update(qm::exp_rotation({0,pi/6,0}),2);
 near(qm::norm(qm::log_rotation(qm::conjugate(q0)*q1)),pi/3,1e-12,"30 to 60 degree trajectory");
 const auto equivalent=path.update(-qm::exp_rotation({0,pi/6,0}),2);
 near(qm::norm(qm::log_rotation(qm::conjugate(q1)*equivalent)),0,1e-12,"quaternion sign continuity");
 auto imu=qm::synthesize(q0,q1,qm::exp_rotation({0,pi/6,0}),{2,g,0},1);
 near(imu.gyro_rad_s.y,pi/3,1e-12,"virtual angular velocity");
 const auto recovered=qm::rotate(q1,imu.accel_m_s2);
 const auto expected=qm::rotate(qm::exp_rotation({0,pi/6,0}),{2,g,0});
 near(recovered.x,expected.x,1e-10,"linear acceleration retained");near(recovered.y,g,1e-10,"gravity retained");
 qm::SphericalDirection direction;
 direction.update(qm::exp_rotation({0,pi-.1,0}));
 near(direction.update(qm::exp_rotation({0,-pi+.1,0})).horizontal,.2,1e-10,"angle wrap");
 const auto stationary=direction.update(qm::exp_rotation({0,-pi+.1,0}));
 near(stationary.horizontal,0,1e-12,"stationary horizontal");
 qm::SphericalDirection pitch;pitch.update({});
 near(pitch.update(qm::exp_rotation({pi/6,0,0})).vertical,-.5235987755982988,1e-10,"vertical relative spherical direction");
 qm::Attitude solver;solver.initialize({0,g,0});
 auto corrected=solver.update({0,0,0},{1,g,0},.01,2);
 check(std::abs(corrected.z)>0,"gravity correction active");
 near(qm::dot(corrected,corrected),1,1e-12,"normalization");
 qm::Attitude yaw;yaw.initialize({0,g,0});yaw.update({0,.5,0},{0,g,0},.1,10);
 check(std::abs(qm::log_rotation(yaw.value()).y)>.04,"six-axis cannot anchor absolute yaw");
 const auto combined=qm::exp_rotation({.2,.3,.1});
 near(qm::norm(qm::rotate(combined,{1,2,3})),std::sqrt(14.),1e-12,"composite rotation preserves length");
 qm::SphericalDirection pole;
 pole.update(qm::exp_rotation({-pi/2+1e-7,0,0}));
 const auto near_pole=pole.update(qm::exp_rotation({-pi/2-1e-7,0,0}));
 check(std::abs(near_pole.horizontal)<.001,"pole noise amplified into mouse jump");
 qm::Trajectory half_turn;half_turn.update({},1);
 const auto at_180=half_turn.update(qm::exp_rotation({0,pi-1e-7,0}),1);
 near(qm::norm(qm::log_rotation(at_180)),pi-1e-7,1e-9,"near-180 quaternion increment");
}
void attitude_adaptive(){
 qm::Attitude attitude;attitude.initialize({0,g,0});
 qm::Quat truth{};
 // Gyro-only must be the same local, actual-dt integration even during linear acceleration.
 for(int i=0;i<1000;++i){
  const double dt=.001*(1+.2*std::sin(i*.19));
  const qm::Vec3 rate{.3,.2,.1};
  truth=qm::unit(truth*qm::exp_rotation(rate*dt));
  attitude.update(rate,qm::rotate(qm::conjugate(truth),{3,g,1}),dt,0);
 }
 near(qm::norm(qm::log_rotation(qm::conjugate(truth)*attitude.value())),0,1e-8,
      "zero gravity gain preserves exact gyro integration on irregular samples");
 near(qm::dot(attitude.value(),attitude.value()),1,1e-12,"adaptive attitude stays normalized");
 // A transient acceleration must not become a new gravity baseline.
 attitude.reset();attitude.initialize({0,g,0});
 for(int i=0;i<250;++i)attitude.update({}, {4,g,1},.004,2);
 check(qm::norm(qm::log_rotation(attitude.value()))<.15,
       "shakiness and rate cap bound dynamic acceleration tilt");
 for(int i=0;i<500;++i)attitude.update({}, {0,g,0},.004,2);
 check(qm::norm(qm::log_rotation(attitude.value()))<.04,
       "gravity reference recovers after motion stops");
 attitude.reset();attitude.initialize({0,g,0});
 for(int i=0;i<750;++i)attitude.update({}, {.3*g,g,0},.004,2);
 check(qm::norm(qm::log_rotation(attitude.value()))<.13,
       "sustained 0.3g acceleration does not become a full gravity tilt");
 for(int i=0;i<325;++i)attitude.update({}, {0,g,0},.004,2);
 check(qm::norm(qm::log_rotation(attitude.value()))<.018,
       "gravity recovers promptly after sustained 0.3g acceleration");
 attitude.reset();
 check(!attitude.initialized(),"reset clears attitude history");
 near(qm::norm(qm::log_rotation(attitude.initialize({0,g,0}))),0,1e-12,
      "new source starts with its own gravity baseline");
 qm::Attitude fresh;fresh.initialize({0,g,0});
 for(int i=0;i<400;++i){
  const qm::Vec3 rate{.2,0,.1};
  const qm::Vec3 accel{.1,g,0};
  attitude.update(rate,accel,.002,2);
  fresh.update(rate,accel,.002,2);
 }
 near(qm::norm(qm::log_rotation(qm::conjugate(fresh.value())*attitude.value())),0,1e-12,
      "reset clears smooth acceleration and shakiness as well as quaternion");
 // The first strong dynamic sample cannot define a gravity baseline. Rebase at the
 // next valid sample without integrating the intervening time or initial gyro.
 auto d=description();BasicProfile p;p.quaternion_motions.push_back(config());CoreProcessor core(p);
 check(core.process(frame(d,1,1'000'000,0,{2,0,0},{0,g+4,0})).quaternion_motion_samples.empty(),
       "strong-acceleration startup waits for valid gravity");
 core.reset();prepare_calibrated(core,d);
 const auto baseline=core.process(frame(d,2,2'000'000,1'000'000,{2,0,0},{0,g,0}));
 check(baseline.quaternion_motion_samples.size()==1&&!baseline.quaternion_motion_samples[0].has_imu,
       "first valid sample defines baseline without false gyro integration");
}
void core_time(){
 const auto d=description();
 for(auto period: {4'000'000ull,2'000'000ull,1'000'000ull}){
  BasicProfile p;p.quaternion_motions.push_back(config(2));CoreProcessor core(p);
  prepare_calibrated(core,d);
  const auto count=100'000'000ull/period; // 100ms of physical samples
  for(unsigned i=0;i<=count;++i){
   const auto t=i*period,host=t+1'000'000'000ull;
   const auto out=core.process(frame(d,i+1,host,t,{0,pi/6,0},{0,g,0}));
   check(out.quaternion_motion_samples.size()==1,"one sample per physical measurement");
   const auto& s=out.quaternion_motion_samples[0];
   check(s.motion_id==1 && s.source_id[0]==0x1234 && s.source_instance==0 && s.trajectory_segment==1 &&
       s.timestamp_ns==t && s.host_arrival_ns==host && s.time_basis==qm::TimeBasis::DeviceMeasurement,"measurement and host clocks separated");
   if(i){check(s.has_imu,"finite difference after baseline");near(s.imu.gyro_rad_s.y,pi/3,2e-4,"measured dt controls virtual gyro");}
  }
  const auto& source=core.input_state().sources().begin()->first;
  auto duplicate=frame(d,count+2,1'200'000'000ull,count*period,{0,100,0},{0,g,0});
  check(core.process(duplicate).quaternion_motion_samples.empty(),"duplicate time ignored");
  auto reset=frame(d,count+3,1'201'000'000ull,0,{0,pi/6,0},{0,g,0},2);
  const auto reset_output=core.process(reset);
  check(reset_output.quaternion_motion_samples.size()==1,"segment reset retains calibrated source");
  check(!reset_output.quaternion_motion_samples.at(0).has_imu,"segment reset rebase");
  core.disconnect(source);
  auto restart=frame(d,1,1'202'000'000ull,period,{0,pi/6,0},{0,g,0},2);
  const auto restart_output=core.process(restart);
  check(restart_output.quaternion_motion_samples.size()==1 &&
        !restart_output.quaternion_motion_samples[0].has_imu &&
        restart_output.quaternion_motion_samples[0].timestamp_ns==period &&
        restart_output.quaternion_motion_samples[0].host_arrival_ns==1'202'000'000ull,
        "disconnect clears bias; first raw sample establishes a timed baseline without motion");
 }
}
void timing_and_batches(){
 auto d=description();BasicProfile p;p.quaternion_motions.push_back(config());CoreProcessor core(p);
 prepare_calibrated(core,d);
 const std::uint64_t ms=1'000'000;
 auto sample=[&](unsigned seq,std::uint64_t host,std::uint64_t time,std::uint64_t segment=1){
  return frame(d,seq,host,time,{0,1,0},{0,g,0},segment);};
 auto a=core.process(sample(1,100*ms,0));check(!a.quaternion_motion_samples.at(0).has_imu,"first measurement is baseline");
 auto b=core.process(sample(2,104*ms,4*ms));near(b.quaternion_motion_samples.at(0).imu.gyro_rad_s.y,1,1e-5,"4ms interval");
 auto c=core.process(sample(3,130*ms,10*ms));near(c.quaternion_motion_samples.at(0).imu.gyro_rad_s.y,1,1e-5,"Bluetooth host latency does not change 6ms device interval");
 auto late=core.process(sample(4,300*ms,11*ms));near(late.quaternion_motion_samples.at(0).imu.gyro_rad_s.y,1,1e-5,"device clock survives delayed Host arrival");
 auto backwards=core.process(sample(5,301*ms,9*ms));check(backwards.quaternion_motion_samples.empty(),"backward time ignored");
 auto next=core.process(sample(6,302*ms,12*ms));near(next.quaternion_motion_samples.at(0).imu.gyro_rad_s.y,1,1e-5,"backward sample did not move high water");
 auto long_gap=core.process(sample(7,500*ms,200*ms));check(!long_gap.quaternion_motion_samples.at(0).has_imu &&
       long_gap.quaternion_motion_samples.at(0).trajectory_segment==2,"long measurement gap rebase");
 auto no_clock=sample(8,501*ms,201*ms);no_clock.hid_sensor_sample_times.clear();
 auto estimate=core.process(no_clock);check(!estimate.quaternion_motion_samples.at(0).has_imu && estimate.quaternion_motion_samples.at(0).trajectory_segment==3 &&
    estimate.quaternion_motion_samples.at(0).time_basis==qm::TimeBasis::ArrivalEstimated,"clock basis switch rebase");
 auto no_clock_next=sample(9,505*ms,205*ms);no_clock_next.hid_sensor_sample_times.clear();
 auto estimated=core.process(no_clock_next);check(estimated.quaternion_motion_samples.at(0).has_imu,"Host cadence estimate after observation");
 auto duplicate_arrival=sample(10,506*ms,206*ms);
 duplicate_arrival.hid_sensor_sample_times[0].timestamp_ns=505*ms;
 duplicate_arrival.hid_sensor_sample_times[0].source_arrival_timestamp_ns=505*ms;
 duplicate_arrival.hid_sensor_sample_times[0].timing=input::SensorTiming::Unspecified;
 duplicate_arrival.hid_sensor_sample_times[0].measurement_time.reset();
 check(core.process(duplicate_arrival).quaternion_motion_samples.empty(),"duplicate source arrival cannot invent another sample interval");
 // Three separate positions in one HID report: identical Host arrival, distinct device measurements.
 CoreProcessor batched(p);prepare_calibrated(batched,d);
 auto f=sample(1,600*ms,0);f.hid_report_fields.clear();f.hid_sensor_sample_times.clear();
 for(unsigned ordinal=0;ordinal<3;++ordinal){
  for(unsigned field=0;field<6;++field){input::HidReportFieldValue v{};const auto& def=d->fields[field];
   v.field_index=field;v.usage_page=def.usage_page;v.usage=def.usage;v.report_id=1;
   v.logical_min=def.logical_min;v.logical_max=def.logical_max;v.bit_size=32;v.variable=true;
   v.sample_ordinal=ordinal;v.valid=true;v.logical_value=field==1?1'000'000:(field==4?9'806'650:0);
   f.hid_report_fields.push_back(v);}
  input::HidSensorSampleTime stamp{};stamp.collection_index=0;stamp.sample_ordinal=ordinal;
  stamp.timestamp_ns=600*ms;stamp.source_arrival_timestamp_ns=600*ms;
  stamp.timing=input::SensorTiming::DeviceClockAnchored;
  stamp.measurement_time=input::SensorMeasurementTime{ordinal*ms,1};f.hid_sensor_sample_times.push_back(stamp);
 }
 const auto batch=batched.process(f);check(batch.quaternion_motion_samples.size()==3,"three IMU ordinals consumed once");
 for(unsigned i=0;i<3;++i)check(batch.quaternion_motion_samples[i].timestamp_ns==i*ms,"subsample order and time");
}void configuration_rejection(){
 auto c=config();c.sensor_frame_verified=false;
 bool rejected=false;try{BasicProfile p;p.quaternion_motions.push_back(c);CoreProcessor accepted(p);}catch(const std::invalid_argument&){rejected=true;}check(!rejected,"legacy unverified flag is not a production gate");
 c=config();c.sensor_to_body.w=std::numeric_limits<double>::quiet_NaN();rejected=false;
 try{BasicProfile p;p.quaternion_motions.push_back(c);CoreProcessor bad(p);}catch(const std::invalid_argument&){rejected=true;}check(rejected,"nonfinite coordinate transform rejected");
}
void source_isolation(){
 auto d=description();BasicProfile p;p.quaternion_motions.push_back(config());CoreProcessor core(p);
 prepare_calibrated(core,d,1);prepare_calibrated(core,d,2);
 core.process(frame(d,1,100'000'000,0,{0,1,0},{0,g,0}),1);
 core.process(frame(d,1,101'000'000,1'000'000'000,{0,2,0},{0,g,0}),2);
 auto one=core.process(frame(d,2,110'000'000,10'000'000,{0,1,0},{0,g,0}),1);
 auto two=core.process(frame(d,2,111'000'000,1'010'000'000,{0,2,0},{0,g,0}),2);
 near(one.quaternion_motion_samples.at(0).imu.gyro_rad_s.y,1,1e-5,"first source independent clock");
 near(two.quaternion_motion_samples.at(0).imu.gyro_rad_s.y,2,1e-5,"second source independent clock");
 auto repeated=description();
 for(unsigned axis=0;axis<6;++axis){auto field=repeated->fields[axis];field.bit_offset+=192;repeated->fields.push_back(field);}
 repeated->report_bits[1]=384;repeated->input_report_bytes=49;
 auto chosen=config();chosen.gyro_field.occurrence=1;chosen.accel_field.occurrence=1;
 BasicProfile repeated_profile;repeated_profile.quaternion_motions.push_back(chosen);
 CoreProcessor selected(repeated_profile);prepare_calibrated(selected,repeated);
 auto send=[&](unsigned seq,std::uint64_t time){
  auto f=frame(repeated,seq,100'000'000+time,time,{0,1,0},{0,g,0});
  for(unsigned axis=0;axis<6;++axis){auto value=f.hid_report_fields[axis];value.field_index=axis+6;
   value.logical_value=axis==1?2'000'000:(axis==4?9'806'650:0);f.hid_report_fields.push_back(value);}
  return selected.process(f);
 };
 check(!send(1,0).quaternion_motion_samples.at(0).has_imu,"duplicate sensor first baseline");
 near(send(2,10'000'000).quaternion_motion_samples.at(0).imu.gyro_rad_s.y,2,1e-5,
      "selected sensor instance must not use first triplet");
}void relative_mouse_contract(){
 auto d=description();auto c=config();c.mouse_counts_per_radian=100;
 BasicProfile p;p.quaternion_motions.push_back(c);CoreProcessor core(p);
 prepare_calibrated(core,d);
 auto first=core.process(frame(d,1,100'000'000,0,{0,1,0},{0,g,0}));
 check(first.events.empty(),"baseline must not move mouse");
 auto turn=core.process(frame(d,2,110'000'000,10'000'000,{0,1,0},{0,g,0}));
 check(turn.events.size()==1 && turn.events[0].kind==EventKind::MouseMotion &&
       turn.events[0].x>.99f && turn.events[0].x<1.01f && !turn.events[0].pressed,
       "spherical direction emits relative mouse motion");
 auto quiet=core.process(frame(d,3,120'000'000,20'000'000,{0,0,0},{0,g,0}));
 check(quiet.events.empty(),"stationary relative direction emits no event");
}
void processed_motion_core_chain(){
 auto d=description();auto c=config();c.mouse_counts_per_radian=100;
 c.motion_processing.deadzone_rad_s=.2;c.motion_processing.reduction_rad_s=1;
 c.motion_processing.sensitivity=2;c.motion_processing.acceleration_start_rad_s=1;
 c.motion_processing.acceleration_full_rad_s=2;c.motion_processing.acceleration_max_multiplier=2;
 BasicProfile p;p.quaternion_motions.push_back(c);CoreProcessor core(p);
 prepare_calibrated(core,d);
 qm::Quat truth{},previous_real{},previous_virtual{};std::uint64_t timestamp{};
 const auto first=core.process(frame(d,1,1'000'000'000,0,{}, {0,g,0}));
 check(first.quaternion_motion_samples.size()==1 && !first.quaternion_motion_samples[0].has_imu,
       "processed motion starts with one source baseline");
 previous_real=first.quaternion_motion_samples[0].physical;
 previous_virtual=first.quaternion_motion_samples[0].virtual_rotation;
 unsigned sequence=1;
 for(auto step:std::array<std::pair<qm::Vec3,std::uint64_t>,5>{{
     {{0,.1,0},4'000'000},{{.3,.4,0},2'000'000},{{.7,.9,.3},1'000'000},
     {{-.8,-1.2,.4},3'000'000},{{0,0,0},5'000'000}}}){
  const auto [rate,interval]=step;timestamp+=interval;
  const double dt=double(interval)*1e-9;
  truth=qm::unit(truth*qm::exp_rotation(rate*dt));
  const auto accel=qm::rotate(qm::conjugate(truth),{0,g,0});
  const auto output=core.process(frame(d,++sequence,1'000'000'000+timestamp,timestamp,rate,accel));
  check(output.quaternion_motion_samples.size()==1,"one processed sample per source report");
  const auto& sample=output.quaternion_motion_samples[0];
  check(sample.has_imu&&sample.timestamp_ns==timestamp&&sample.time_basis==qm::TimeBasis::DeviceMeasurement,
        "processed virtual IMU retains physical measurement timestamp");
  const auto real_delta=qm::log_rotation(qm::conjugate(previous_real)*sample.physical);
  const auto processed=qm::process_motion(real_delta/dt,c.motion_processing);
  const auto expected=qm::unit(previous_virtual*qm::exp_rotation(processed*dt));
  near(qm::norm(qm::log_rotation(qm::conjugate(expected)*sample.virtual_rotation)),0,1e-9,
       "formal Core uses processed 3D rotation for virtual quaternion");
  near(qm::norm(sample.imu.gyro_rad_s-processed),0,1e-8,
       "virtual gyro derives from processed quaternion");
  const auto source_accel=qm::Vec3{std::llround(accel.x*1'000'000)/1'000'000.,
                                    std::llround(accel.y*1'000'000)/1'000'000.,
                                    std::llround(accel.z*1'000'000)/1'000'000.};
  near(qm::norm(qm::rotate(sample.virtual_rotation,sample.imu.accel_m_s2)-
                qm::rotate(sample.physical,source_accel)),0,1e-5,
       "virtual accel uses the same virtual frame");
  double mouse_x{},mouse_y{};for(const auto& event:output.events)if(event.kind==EventKind::MouseMotion){
      mouse_x+=event.x;mouse_y+=event.y;}
  near(mouse_x,sample.direction_delta.horizontal*100,1e-5,"2D output uses processed quaternion");
  near(mouse_y,sample.direction_delta.vertical*100,1e-5,"2D vertical uses processed quaternion");
  previous_real=sample.physical;previous_virtual=sample.virtual_rotation;
 }
}
void target_specific_motion(){
 auto d=description();
 for(double multiplier:{.5,1.,2.,3.}){
  auto selected=config();selected.native_imu_rotation_multiplier=multiplier;
  BasicProfile only_imu;only_imu.quaternion_motions.push_back(selected);CoreProcessor solver(only_imu);
  prepare_calibrated(solver,d);
  solver.process(frame(d,1,1'000'000'000,0,{}, {0,g,0}));
  const auto rotated=qm::exp_rotation({0,.005,0});
  const auto result=solver.process(frame(d,2,1'010'000'000,10'000'000,{0,.5,0},
      qm::rotate(qm::conjugate(rotated),{0,g,0})));
  near(result.quaternion_motion_samples[0].imu.gyro_rad_s.y,.5*multiplier,2e-3,
       "target-specific native IMU multiplier");
 }
 auto c=config();c.shaping.reduction_end_rad_s=.25;
 c.mouse_mapping=gyro_motion::MouseMapping{2*pi*200,1};
 c.joystick_mapping=gyro_motion::JoystickMapping{.1,1.1,.05,.95};
 c.joystick_x=0;c.joystick_y=1;c.native_imu_rotation_multiplier=2;
 BasicProfile p;p.quaternion_motions.push_back(c);CoreProcessor core(p);
 prepare_calibrated(core,d);
 core.process(frame(d,1,1'000'000'000,0,{}, {0,g,0}));
 qm::Quat physical{};
 for(unsigned i=1;i<=3;++i){
  physical=qm::unit(physical*qm::exp_rotation({0,.005,0}));
  const auto accel=qm::rotate(qm::conjugate(physical),{0,g,0});
  const auto out=core.process(frame(d,i+1,1'000'000'000+i*10'000'000,i*10'000'000,{0,.5,0},accel));
  check(out.quaternion_motion_samples.size()==1,"Quaternion Motion target sample");
  const auto& s=out.quaternion_motion_samples[0];
  check(s.has_imu&&s.interval_seconds>.009,"measurement interval retained");
  near(s.imu.gyro_rad_s.y,1,2e-3,"Native IMU rotation multiplier affects virtual gyro");
  near(qm::norm(qm::rotate(s.imu_virtual_rotation,s.imu.accel_m_s2)-
                qm::rotate(s.physical,accel)),0,1e-5,"Native IMU accel shares target virtual pose");
  check(out.axes.size()>=2&&out.axes[0]>0&&out.axes[1]==0,"Quaternion spatial stick mapping");
  double mouse{};for(const auto& e:out.events)if(e.kind==EventKind::MouseMotion)mouse+=e.x;
  check(mouse>=0&&mouse<=2,"Quaternion natural mouse mapping");
 }
 const auto idle=core.advance_time(1'100'000'000);
 check(idle.axes[0]>0,"Quaternion joystick held across timer");
 const auto neutral=core.disconnect(core.input_state().sources().begin()->first);
 check(neutral.axes[0]==0&&neutral.axes[1]==0,"Quaternion joystick releases on disconnect");
}
void digital_owner_namespace_isolation(){
 for(const auto kind:{TargetKind::Hat,TargetKind::Button,TargetKind::Keyboard,TargetKind::MouseButton})
 for(bool axis_ray:{false,true})
 for(bool hid_stick:{false,true})
 for(bool addressed:{false,true}){
 if(addressed&&kind!=TargetKind::Hat&&kind!=TargetKind::Button)continue;
 auto d=description();auto c=config();c.joystick_mapping=gyro_motion::JoystickMapping{.01,1,0,1};
 if(axis_ray){
  c.laser_pointer=qm::Config::LaserConfig{qm::Config::LaserConfig::Target::Joystick};
  c.laser_pointer->gravity_ray_mouse=true;
  c.laser_pointer->strategy=qm::RayStrategy::UsbLatitude;
 }
 if(hid_stick){
  c.joystick_x_hid=HidOutputSelector{0,{1,0x32,1,0,{{1,5,0}}}};
  c.joystick_y_hid=HidOutputSelector{0,{1,0x35,1,0,{{1,5,0}}}};
 }
 BasicProfile p;p.quaternion_motions.push_back(c);
 BasicBinding button{};button.id=c.id;button.source={SourceKind::Button,0};
 button.target={kind,0};button.target.hat_mask=kind==TargetKind::Hat?8:0;
 if(addressed)button.target.hid=HidOutputSelector{0,{static_cast<std::uint16_t>(kind==TargetKind::Hat?1:9),static_cast<std::uint16_t>(kind==TargetKind::Hat?0x39:1),1,0,{{1,5,0}}}};
 button.button_behavior=ButtonBehaviorConfig{};
 p.bindings.push_back(button);CoreProcessor core(p);prepare_calibrated(core,d);
 output::DigitalDelivery delivery;
 auto sample=[&](unsigned i,bool held){auto f=frame(d,i+1,1'000'000'000+i*10'000'000,i*10'000'000,{0,.5,0},{0,g,0});
  f.capabilities.button_count=1;f.buttons={held};return core.process(f);};
 sample(0,false);
 auto moving=sample(1,false);
 const auto gyro_x=[&](const UnifiedOutputFrame& f){
  if(!hid_stick)return int(f.axes.at(0));
  const auto it=std::find_if(f.hid_fields.begin(),f.hid_fields.end(),[&](const auto& v){return v.target==*c.joystick_x_hid;});
  check(it!=f.hid_fields.end(),"gyro HID axis survives composition");return it->value;
 };
 const auto before_delivery=gyro_x(moving);
 check(before_delivery!=0,"fixture produces gyro stick output");
 check(moving.digital_owners.size()==1&&!moving.digital_owners[0].physical_down&&!moving.digital_owners[0].action,
       "gyro ID collision must not own a digital target");
 delivery.observe(moving);delivery.prepare(moving,0);
 check(gyro_x(moving)==before_delivery,"digital isolation preserves gyro axis through delivery");
 const auto hat_value=[&](const UnifiedOutputFrame& f){if(!addressed)return int(f.hats.at(0));
  const auto found=std::find_if(f.hid_fields.begin(),f.hid_fields.end(),[&](const auto& v){return v.target==*button.target.hid;});
  check(found!=f.hid_fields.end(),"addressed hat present");return found->value;};
 if(kind==TargetKind::Hat)check(hat_value(moving)==0,"gyro ID collision must not press D-pad through digital ownership");
 auto pressed=sample(2,true);delivery.observe(pressed);delivery.prepare(pressed,1);
 check(gyro_x(pressed)!=0,"real button press must not suppress gyro axis");
 check(pressed.digital_owners[0].physical_down,"real button still owns target while gyro moves");
 if(kind==TargetKind::Hat)check(hat_value(pressed)==8,"real button still presses left while gyro moves");
 auto released=sample(3,false);delivery.observe(released);delivery.prepare(released,2);
 check(gyro_x(released)!=0,"real button release must not suppress gyro axis");
 check(!released.digital_owners[0].physical_down&&!released.digital_owners[0].action,"real release is not replaced by gyro motion");
 if(kind==TargetKind::Hat)check(hat_value(released)==0,"real button release stays released while gyro moves");
 }
}
void correction_is_reference_not_motion(){
 auto d=description();auto c=config();c.gravity_correction_per_second=2;
 c.mouse_mapping=gyro_motion::MouseMapping{1800,1};
 c.joystick_mapping=gyro_motion::JoystickMapping{.01,1,.1,1};
 BasicProfile p;p.quaternion_motions.push_back(c);CoreProcessor core(p);
 prepare_calibrated(core,d);
 const auto baseline=core.process(frame(d,1,1'000'000'000,0,{}, {1,g,0}));
 const auto initial=baseline.quaternion_motion_samples[0].virtual_rotation;
 bool corrected=false;
 for(unsigned i=1;i<=250;++i){
  const qm::Vec3 force{.02*std::sin(double(i)),g,.01*std::cos(double(i))};
  const auto out=core.process(frame(d,i+1,1'000'000'000+i*10'000'000,
                                     i*10'000'000,{}, force));
  const auto& s=out.quaternion_motion_samples[0];
  corrected=corrected||qm::norm(qm::log_rotation(qm::conjugate(initial)*s.physical))>1e-4;
  near(qm::norm(qm::log_rotation(qm::conjugate(initial)*s.virtual_rotation)),0,1e-9,
       "gravity reference correction must not rotate virtual motion");
  near(qm::norm(s.imu.gyro_rad_s),0,1e-9,"correction must not create virtual gyro");
  check(out.axes.size()>=2&&out.axes[0]==0&&out.axes[1]==0,"correction must not deflect joystick");
  for(const auto& event:out.events)check(event.kind!=EventKind::MouseMotion,
      "correction must not create relative mouse motion");
  near(qm::norm(qm::rotate(s.virtual_rotation,s.imu.accel_m_s2)-
                qm::rotate(s.physical,force)),0,1e-5,
       "virtual accel remains expressed in the virtual pose");
 }
 check(corrected,"fixture must actually exercise fusion correction");
 const auto next=core.process(frame(d,252,3'510'000'000,2'510'000'000,{0,.5,0},{0,g,0}));
 const auto& moving=next.quaternion_motion_samples[0];
 check(moving.imu.gyro_rad_s.y>.45&&moving.direction_delta.horizontal>0,
       "measured rotation still reaches virtual IMU and spatial mapping during correction");
 const auto stopped=core.process(frame(d,253,3'520'000'000,2'520'000'000,{}, {0,g,0}));
 check(std::abs(stopped.quaternion_motion_samples[0].direction_delta.horizontal)<1e-10&&
       qm::norm(stopped.quaternion_motion_samples[0].imu.gyro_rad_s)<1e-10,
       "continued reference settling after motion stop creates no virtual rotation");
}
void legacy_sensitivity_composition(){
 auto d=description();auto c=config();c.motion_processing.sensitivity=2;
 c.mouse_mapping=gyro_motion::MouseMapping{2*pi*100,2};
 BasicProfile p;p.quaternion_motions.push_back(c);CoreProcessor core(p);
 prepare_calibrated(core,d);
 core.process(frame(d,1,1'000'000'000,0,{}, {0,g,0}));
 const auto real=qm::exp_rotation({0,.01,0});
 const auto out=core.process(frame(d,2,1'010'000'000,10'000'000,{0,1,0},
     qm::rotate(qm::conjugate(real),{0,g,0})));
 const auto& s=out.quaternion_motion_samples[0];
 near(s.imu.gyro_rad_s.y,2,1e-3,"legacy sensitivity remains a trajectory multiplier");
 near(s.direction_delta.horizontal,.02,1e-3,"legacy trajectory sensitivity precedes spatial mapping");
 double mouse{};for(const auto& e:out.events)if(e.kind==EventKind::MouseMotion)mouse+=e.x;
 near(mouse,4,1,"legacy 2x and new Natural 2x explicitly compose to 4x");
 auto invalid=c;invalid.native_imu_rotation_multiplier=2;
 bool rejected=false;try{BasicProfile conflict;conflict.quaternion_motions.push_back(invalid);CoreProcessor bad(conflict);}
 catch(const std::invalid_argument&){rejected=true;}
 check(rejected,"ambiguous legacy and target native multiplier rejected");
}
void profile_reload_configuration() {
 auto d=description();
 BasicProfile empty, first, second;
 first.quaternion_motions.push_back(config());
 second.quaternion_motions.push_back(config(2));
 auto old_plan=compile_profile(first),new_plan=compile_profile(second);
 old_plan.swap(new_plan);
 check(old_plan.configuration().quaternion_motions.size()==1 &&
       old_plan.configuration().quaternion_motions[0].rotation_gain==2 &&
       new_plan.configuration().quaternion_motions[0].rotation_gain==1,
       "compiled Quaternion configuration must swap with its plan");
 CoreProcessor core(first);
 prepare_calibrated(core,d);
 core.replace_profile(empty);
 auto report=[&](unsigned seq,std::uint64_t at){return frame(d,seq,at,at,{0,1,0},{0,g,0});};
 check(core.replace_profile(first).quaternion_motion_samples.empty(),"adding Quaternion is a neutral reload");
 auto added=core.process(report(1,1'000'000'000));
 check(added.quaternion_motion_samples.size()==1 && !added.quaternion_motion_samples[0].has_imu,
       "new Quaternion trajectory starts at a baseline");
 core.process(report(2,1'010'000'000));
   check(core.replace_profile(first).quaternion_motion_samples.empty(),
         "unchanged Quaternion reload emits no synthetic sample");
   auto continuous=core.process(report(3,1'020'000'000));
   check(continuous.quaternion_motion_samples.size()==1 && continuous.quaternion_motion_samples[0].has_imu,
         "unchanged Quaternion trajectory keeps its measurement history");
 check(core.replace_profile(second).quaternion_motion_samples.empty(),"parameter reload does not replay sensor motion");
   auto changed=core.process(report(4,1'030'000'000));
 check(changed.quaternion_motion_samples.size()==1 && !changed.quaternion_motion_samples[0].has_imu,
       "parameter reload resets old trajectory");
 check(changed.quaternion_motion_samples[0].physical.y>continuous.quaternion_motion_samples[0].physical.y,
       "parameter reload retains the physical attitude instead of resetting the sensor reference");
   auto moving=core.process(report(5,1'040'000'000));
 check(moving.quaternion_motion_samples.size()==1 && moving.quaternion_motion_samples[0].has_imu,
       "new Quaternion configuration consumes calibrated movement");
 check(core.replace_profile(empty).quaternion_motion_samples.empty(),"removing Quaternion is neutral");
   check(core.process(report(6,1'050'000'000)).quaternion_motion_samples.empty(),
       "removed Quaternion emits no stale output");
 check(core.replace_profile(first).quaternion_motion_samples.empty(),"second activation is neutral");
   check(!core.process(report(7,1'060'000'000)).quaternion_motion_samples.at(0).has_imu,
       "reactivated Quaternion starts a fresh trajectory");
}
void quaternion_edit_retains_simple_gyro() {
 auto d=description();BasicProfile first;
 first.quaternion_motions.push_back(config());
 BasicBinding simple;simple.id=2;simple.source.kind=SourceKind::Gyro;
 simple.target.kind=TargetKind::MouseMotion;simple.gyro=GyroConfig{};
 simple.gyro->horizontal_counts_per_radian=100;
 simple.gyro->vertical_counts_per_radian=0;
 first.bindings.push_back(simple);
 CoreProcessor core(first);prepare_calibrated(core,d);
 auto report=[&](unsigned seq,std::uint64_t at){return frame(d,seq,at,at,{0,1,0},{0,g,0});};
 auto mouse=[](const UnifiedOutputFrame& f){double x{};for(const auto& e:f.events)
     if(e.kind==EventKind::MouseMotion)x+=e.x;return x;};
 core.process(report(1,1'000'000'000));
 near(mouse(core.process(report(2,1'010'000'000))),1,1e-6,
      "Simple Gyro produces measured movement before Quaternion edit");
 auto second=first;second.quaternion_motions[0].rotation_gain=2;
 near(mouse(core.replace_profile(second)),0,1e-9,
      "Quaternion reload must not fabricate mouse movement");
 near(mouse(core.process(report(3,1'020'000'000))),1,1e-6,
      "unchanged Simple Gyro history survives Quaternion-only edit");
}
void inverse_fusion(){
 qm::Attitude inverse;qm::Trajectory path;
 qm::Quat previous{};bool first=true;
 for(int i=0;i<200;++i){
  const auto angle=i*.001*1.0;
  const auto real=qm::exp_rotation({angle,0,0});
  const auto virtual_q=path.update(real,2);
  const auto measured=qm::rotate(qm::conjugate(real),{0,g,0});
  if(first){inverse.initialize(qm::rotate(qm::conjugate(virtual_q),{0,g,0}));first=false;}
  else {const auto v=qm::synthesize(previous,virtual_q,real,measured,.001);
    inverse.update(v.gyro_rad_s,v.accel_m_s2,.001,2);}
  previous=virtual_q;
 }
 near(qm::norm(qm::log_rotation(qm::conjugate(inverse.value())*previous)),0,3e-3,"virtual IMU inverse fusion recovers trajectory");
 // Prescribed multi-axis motion and nonzero world-linear acceleration are
 // independent oracles for the synthesized virtual IMU.
 qm::Trajectory transformed;qm::Quat real{},expected{},integrated{},independent_six_axis{};
 const double gain=1.7;bool baseline=true;
 const std::array<double,4> steps{.001,.003,.002,.004};
 for(unsigned i=0;i<400;++i){
  const double dt=steps[i%steps.size()];
  const qm::Vec3 rate{.4*std::sin(i*.02),.5*std::cos(i*.03),.3};
  const auto increment=rate*dt;
  real=qm::unit(real*qm::exp_rotation(increment));
  expected=baseline?real:qm::unit(expected*qm::exp_rotation(increment*gain));
  const auto virt=transformed.update(real,gain);
  near(qm::norm(qm::log_rotation(qm::conjugate(expected)*virt)),0,1e-9,"noncommuting trajectory gain");
  const qm::Vec3 linear{1.2*std::sin(i*.04),.8*std::cos(i*.05),-.6};
  const qm::Vec3 world_force{linear.x,linear.y+g,linear.z};
  const auto measured=qm::rotate(qm::conjugate(real),world_force);
  if(!baseline){
   const auto v=qm::synthesize(previous,virt,real,measured,dt);
   const auto reconstructed=qm::rotate(virt,v.accel_m_s2);
   near(reconstructed.x,world_force.x,1e-9,"linear x preserved with rotation");
   near(reconstructed.y,world_force.y,1e-9,"linear y and gravity preserved");
   near(reconstructed.z,world_force.z,1e-9,"linear z preserved with rotation");
   integrated=qm::unit(integrated*qm::exp_rotation(v.gyro_rad_s*dt));
   near(qm::norm(qm::log_rotation(qm::conjugate(integrated)*virt)),0,1e-9,
        "virtual gyro independently integrates to target pose");
   const auto inferred_gravity=v.accel_m_s2-qm::rotate(qm::conjugate(integrated),linear);
   const auto expected_gravity=qm::rotate(qm::conjugate(integrated),{0,g,0});
   near(qm::norm(inferred_gravity-expected_gravity),0,1e-9,
        "six-axis inverse with known nonzero linear acceleration");
   // Independent predict-then-correct solver, with the synthetic world's
   // known linear acceleration removed before using gravity. Deliberately
   // start with a pitch error to prove that the accel channel contributes.
   const auto predicted=qm::unit(independent_six_axis*qm::exp_rotation(v.gyro_rad_s*dt));
   const auto measured_up=v.accel_m_s2-qm::rotate(qm::conjugate(predicted),linear);
   const auto predicted_up=qm::rotate(qm::conjugate(predicted),{0,g,0});
   const auto correction=qm::cross(qm::unit(measured_up),qm::unit(predicted_up))*(8*dt);
   independent_six_axis=qm::unit(predicted*qm::exp_rotation(correction));
  } else {integrated=virt;independent_six_axis=qm::unit(virt*qm::exp_rotation({.02,0,0}));baseline=false;}
  previous=virt;
 }
 check(qm::norm(qm::log_rotation(qm::conjugate(independent_six_axis)*previous))<.003,
       "independent six-axis re-solve did not recover trajectory with linear acceleration");
 qm::Attitude gated;gated.initialize({0,g,0});
 const auto rejected=gated.update({0,0,0},{g,0,g},.01,2);
 near(qm::norm(qm::log_rotation(rejected)),0,1e-12,"strong linear acceleration must not tilt gravity baseline");
}
void laser_pointer_mapping(){
 qm::LaserPointer pointer;
 const double limit=pi/3;
 const auto reference=pointer.update({},limit);
 near(reference.dx,0,1e-12,"laser reference is neutral");
 near(reference.forward.z,-1,1e-12,"controller forward ray is body -Z");
 const auto right=pointer.update(qm::exp_rotation({0,.2,0}),limit);
 near(right.x,-.2,1e-12,"positive yaw aims the physical forward ray left");
 near(right.dx,-.2,1e-12,"laser yaw delta follows body -Z");
 near(pointer.update(qm::exp_rotation({0,.2,0}),limit).dx,0,1e-12,"stationary pointer does not repeat motion");
 const auto up=pointer.update(qm::exp_rotation({.2,0,0}),limit);
 near(up.y,.2,1e-12,"laser pitch position");
 qm::LaserPointer rolled;rolled.update({},limit);
 const auto roll=rolled.update(qm::exp_rotation({0,0,.2}),limit);
 near(roll.x,0,1e-12,"roll cannot move laser horizontally");
 near(roll.y,0,1e-12,"roll cannot move laser vertically");
 const auto beyond=pointer.update(qm::exp_rotation({0,1.2,0}),limit);
 near(beyond.x,-1.2,1e-12,"longitude continues beyond obsolete angular edge");
 qm::LaserPointer pole;pole.update({},limit);
 // Reproducer from a small, physically possible compound attitude step near
 // the north pole. The ray moves 0.0034 rad but fixed longitude moves 1.63 rad.
 const auto near_pole_pose=qm::exp_rotation({0,.9344720752536078,0})*
     qm::exp_rotation({1.5720121757301497,0,0})*
     qm::exp_rotation({0,0,-2.8639476404886572});
 qm::LaserPointer jittered_pole;jittered_pole.update(near_pole_pose,limit);
 const auto jitter_step=jittered_pole.update(near_pole_pose*
     qm::exp_rotation({.0022038712759189895,.0026381161030817894,.00046482614113353194}),limit);
 check(std::abs(jitter_step.dx)>1,"regression fixture reaches the old singular longitude path");
 check(std::abs(jitter_step.mouse_dx)<.01 && jitter_step.mouse_chart_unstable,
       "small physical motion near a pole cannot yield a large mouse movement");
 check(std::abs(jitter_step.mouse_dx*6555/(2*pi))<11,
       "6555-count mouse path cannot deliver a half-turn near-pole impulse");
 const auto near_south_pose=qm::exp_rotation({0,-2.5443652083513886,0})*
     qm::exp_rotation({-1.5716606231771366,0,0})*
     qm::exp_rotation({0,0,-2.652179865961979});
 qm::LaserPointer jittered_south;jittered_south.update(near_south_pose,limit);
 const auto south_jitter=jittered_south.update(near_south_pose*
     qm::exp_rotation({.0007421519853387189,.0021363736489904282,.0035713506431127745}),limit);
 check(std::abs(south_jitter.dx)>1 && south_jitter.mouse_chart_unstable &&
       std::abs(south_jitter.mouse_dx*6555/(2*pi))<11,
       "small physical motion near the south pole cannot make a half-turn mouse impulse");
 // Exercise the same compound motion through calibration, measured Gyro,
 // Quaternion integration, Core Mouse conversion and fractional counts.
 {
  auto d=description();auto c=config();
  c.laser_pointer=qm::Config::LaserConfig{qm::Config::LaserConfig::Target::Mouse,limit,0,1,1};
  c.mouse_mapping=gyro_motion::MouseMapping{6555,1};
  BasicProfile profile;profile.quaternion_motions.push_back(c);
  CoreProcessor integrated(profile);prepare_calibrated(integrated,d);
  std::uint64_t host=11'000'000'000ULL, measured=10'010'000'000ULL;
  unsigned sequence=1;
  integrated.process(frame(d,sequence++,host,measured,{}, {0,g,0},99));
  for(const auto rate:{qm::Vec3{0,.9344720752536078,0},
                       qm::Vec3{1.5720121757301497,0,0},
                       qm::Vec3{0,0,-2.8639476404886572}})
   for(unsigned i=0;i<10;++i){
    host+=100'000'000;measured+=100'000'000;
    integrated.process(frame(d,sequence++,host,measured,rate,{0,g,0},99));
   }
  host+=1'000'000;measured+=1'000'000;
  const auto final=integrated.process(frame(d,sequence++,host,measured,
      {2.2038712759189895,2.6381161030817894,.46482614113353194},{0,g,0},99));
  check(final.quaternion_motion_samples.size()==1,
        "near-pole Core fixture preserves a measured Quaternion sample");
  check(std::abs(final.quaternion_motion_samples.front().laser.dx)>1,
        "formal measured-Gyro fixture reproduces the singular chart jump");
  double mouse_x{};
  for(const auto& event:final.events)if(event.kind==EventKind::MouseMotion)mouse_x+=event.x;
  check(std::abs(mouse_x)<20,
        "formal measured-Gyro Mouse path cannot output a half-turn impulse");
 }
 // A near-pole path that misses the exact apex by a tiny yaw perturbation
 // still has a tiny 3D ray displacement; longitude must not make a half turn.
 for(const double epsilon:{1e-5,1e-4,1e-3}) {
  qm::LaserPointer perturbed;
  perturbed.update(qm::exp_rotation({0,epsilon,0})*
                   qm::exp_rotation({pi/2-.002,0,0}),limit);
  const auto near_cross=perturbed.update(qm::exp_rotation({0,-epsilon,0})*
                   qm::exp_rotation({pi/2+.002,0,0}),limit);
  check(std::abs(near_cross.dx)<.5,
        "near-pole physical jitter must not produce a half-turn mouse movement");
 }
 for(const double pitch_offset:{-.01,-.001,.001,.01})
  for(const double yaw_offset:{-.1,-.01,0.,.01,.1})
   for(const double roll_offset:{-.2,-.02,0.,.02,.2}) {
    qm::LaserPointer perturbed;
    const auto first=qm::exp_rotation({pi/2-.001,0,0});
    const auto second=qm::exp_rotation({0,yaw_offset,0})*
        qm::exp_rotation({pi/2+pitch_offset,0,0})*
        qm::exp_rotation({0,0,roll_offset});
    perturbed.update(first,limit);
    const auto step=perturbed.update(second,limit);
    const auto ray_distance=qm::norm(step.forward-qm::rotate(first,{0,0,-1}));
    check(ray_distance>.03 || std::abs(step.dx)<.5,
          "small near-pole ray movement cannot yield a half-turn longitude impulse");
   }
 pole.update(qm::exp_rotation({pi/2-.02,0,0}),limit);
 const auto crossing=pole.update(qm::exp_rotation({pi/2+.02,0,0}),limit);
 near(crossing.vertical_angle_rad,pi/2-.02,1e-10,"latitude reverses after north pole");
 near(crossing.dx,0,1e-8,"sample interval crossing north pole removes chart half-turn");
 const double counts_per_radian=6555/(2*pi);
 near(crossing.dx*counts_per_radian,0,1e-5,"north crossing has no 3277.5-count mouse impulse");
 near(pole.update(qm::exp_rotation({pi/2-.02,0,0}),limit).dx,0,1e-8,
      "reversing across north pole does not accumulate chart half-turns");
 const auto pole_stick=gyro_motion::stick({crossing.dx/.01,crossing.dy/.01},{.02,2,.1,1});
 check(pole_stick[0]==0,"north crossing cannot slam horizontal joystick");
 const auto descending=pole.update(qm::exp_rotation({pi/2+.06,0,0}),limit);
 near(descending.dy,-.04,1e-10,"polar latitude delta has natural reversal");
 qm::LaserPointer exact_pole;exact_pole.update({},limit);
 const auto singular=exact_pole.update(qm::exp_rotation({pi/2,0,0}),limit);
 check(std::isfinite(singular.dx)&&std::isfinite(singular.dy),"exact pole stays finite");
 const auto exact_exit=exact_pole.update(qm::exp_rotation({pi/2+.02,0,0}),limit);
 near(exact_exit.dx,0,1e-8,"sampled exact north pole resumes continuous longitude");
 qm::LaserPointer south;south.update({},limit);
 const auto south_pole=south.update(qm::exp_rotation({-pi/2,0,0}),limit);
 check(std::isfinite(south_pole.dx)&&std::isfinite(south_pole.dy),"exact south pole stays finite");
 const auto south_exit=south.update(qm::exp_rotation({-pi/2-.02,0,0}),limit);
 near(south_exit.dx,0,1e-8,"sampled exact south pole resumes continuous longitude");
 qm::LaserPointer south_skip;south_skip.update(qm::exp_rotation({-pi/2+.02,0,0}),limit);
 near(south_skip.update(qm::exp_rotation({-pi/2-.02,0,0}),limit).dx,0,1e-8,
      "unsampled south pole removes chart half-turn");
 near(south_skip.update(qm::exp_rotation({-pi/2+.02,0,0}),limit).dx,0,1e-8,
      "reversing across south pole does not accumulate chart half-turns");
 qm::LaserPointer combined_pole;combined_pole.update(qm::exp_rotation({pi*85/180,0,0}),limit);
 const auto composite=combined_pole.update(
     qm::exp_rotation({0,-pi*8/180,0})*qm::exp_rotation({pi*95/180,0,0}),limit);
 near(composite.dx,pi*8/180,1e-8,"polar branch correction preserves genuine eight-degree azimuth");
 near(composite.dx*counts_per_radian,6555*8/360.,1e-5,
      "composite polar motion retains real mouse counts");
 qm::LaserPointer high_latitude;high_latitude.update(qm::exp_rotation({pi*85/180,0,0}),limit);
 const auto yaw_at_latitude=high_latitude.update(
     qm::exp_rotation({0,pi*30/180,0})*qm::exp_rotation({pi*85/180,0,0}),limit);
 near(yaw_at_latitude.dx,-pi*30/180,1e-8,
      "real high-latitude yaw is not mistaken for a polar apex");
 near(yaw_at_latitude.mouse_dx,-pi*30/180,1e-8,
      "mouse preserves genuine high-latitude yaw strength");
 for(const double pitch:{pi*89/180,pi*89.9/180})for(const double turn:{-.03,.03}) {
  qm::LaserPointer high_pointer;
  const auto aimed=qm::exp_rotation({pitch,0,0});
  high_pointer.update(aimed,limit);
  const auto turned=high_pointer.update(qm::exp_rotation({0,turn,0})*aimed,limit);
  near(turned.mouse_dx,-turn,1e-8,
       "horizontal left/right movement near 90 degrees keeps its normal response");
  check(!turned.mouse_chart_unstable,"genuine near-vertical yaw is not singular jitter");
  qm::LaserPointer pure_roll;pure_roll.update(aimed,limit);
  near(pure_roll.update(aimed*qm::exp_rotation({0,0,.1}),limit).mouse_dx,0,1e-10,
       "roll about the forward ray cannot move the mouse");
 }
 qm::LaserPointer fast_yaw;fast_yaw.update(qm::exp_rotation({pi*85/180,0,0}),limit);
 near(fast_yaw.update(qm::exp_rotation({0,pi*170/180,0})*
      qm::exp_rotation({pi*85/180,0,0}),limit).dx,-pi*170/180,1e-8,
      "genuine large high-latitude yaw is not discarded by polar detection");
 qm::LaserPointer approach;approach.update(qm::exp_rotation({pi*85/180,0,0}),limit);
 near(approach.update(qm::exp_rotation({pi*89/180,0,0}),limit).dx,0,1e-8,
      "approaching a pole does not invoke branch correction");
 qm::LaserPointer latitude;latitude.update({},limit);
 for(const double angle:{0.,pi/6,pi/3}){
  qm::LaserPointer at_latitude;at_latitude.update(qm::exp_rotation({angle,0,0}),limit);
  const auto shifted=at_latitude.update(qm::exp_rotation({0,.1,0})*qm::exp_rotation({angle,0,0}),limit);
  near(shifted.dx,-.1,1e-10,"equal longitude change is independent of latitude");
 }
 for(const double turns:{1.,2.}){
  qm::LaserPointer continuous;continuous.update({},limit);
  double sum{};
  for(unsigned i=1;i<=unsigned(turns*720);++i)
   sum+=continuous.update(qm::exp_rotation({0,-turns*2*pi*i/(turns*720),0}),limit).dx;
  near(sum,turns*2*pi,1e-8,"360/720 yaw continues across rear hemisphere and seam");
 }
 pointer.reset();near(pointer.update(qm::exp_rotation({0,1.2,0}),limit).dx,0,1e-12,
     "laser trajectory reset cannot produce mouse jump");
 for(const unsigned hz:{250u,500u,1000u}) {
  qm::LaserPointer sampled;sampled.update({},limit);
  double integrated{};
  for(unsigned i=1;i<=hz;++i){
   const auto step=sampled.update(qm::exp_rotation({0,.3*double(i)/hz,0}),limit);
   integrated+=step.dx;
  }
  near(integrated,-.3,1e-10,"laser final position independent of source report rate");
 }
 qm::LaserPointer irregular;irregular.update({},limit);
 double irregular_sum{};
 for(const double angle:{.001,.017,.018,.088,.2,.3})
  irregular_sum+=irregular.update(qm::exp_rotation({0,angle,0}),limit).dx;
 near(irregular_sum,-.3,1e-10,"irregular timestamps do not double count angular position");

 auto d=description();auto c=config();
 c.laser_pointer=qm::Config::LaserConfig{qm::Config::LaserConfig::Target::Mouse,limit,0,1,-1};
 c.mouse_mapping=gyro_motion::MouseMapping{2*pi*100,1};
 BasicProfile mouse_profile;mouse_profile.quaternion_motions.push_back(c);
 // Repeated crossings must be independent of sample phase and rate. Drive
 // measured Gyro through the formal Core path, not just ideal endpoint poses.
 for(const unsigned period_us:{500u,1000u,2000u,4000u})for(const double phase:{0.,.37}) {
  auto sampled_profile=mouse_profile;
  sampled_profile.quaternion_motions[0].mouse_mapping=gyro_motion::MouseMapping{6555,1};
  CoreProcessor sampled_core(sampled_profile);prepare_calibrated(sampled_core,d);
  const double rate=pi/2; // 90 degrees/s, so both poles are crossed.
  const double dt=double(period_us)*1e-6;
  std::uint64_t time=1'000'000'000;
  sampled_core.process(frame(d,1,time,0,{}, {0,g,0}));
  double horizontal_counts{};
  for(unsigned i=1;i<=unsigned(4/dt);++i) {
   time+=std::uint64_t(period_us)*1000;
   const auto out=sampled_core.process(frame(d,i+1,time,
       std::uint64_t((double(i)+phase)*period_us*1000),{rate,0,0},{0,g,0}));
   for(const auto& event:out.events)if(event.kind==EventKind::MouseMotion)
    horizontal_counts+=event.x;
   check(std::abs(horizontal_counts)<2,
         "sampled measured-Gyro pole crossing must not emit a half-turn mouse impulse");
  }
 }
 CoreProcessor mouse(mouse_profile);prepare_calibrated(mouse,d);
 mouse.process(frame(d,1,1'000'000'000,0,{}, {0,g,0}));
 double total{};
 for(unsigned i=1;i<=20;++i){
  const auto out=mouse.process(frame(d,i+1,1'000'000'000+i*10'000'000,
      i*10'000'000,{0,1,0},{0,g,0}));
  for(const auto& event:out.events)if(event.kind==EventKind::MouseMotion)total+=event.x;
  near(out.quaternion_motion_samples.at(0).laser.x,-double(i)*.01,1e-6,
      "Core laser consumes authoritative quaternion trajectory");
 }
 near(total,-20,1,"DSE laser mouse direction follows measured Profile sign");
 const auto idle=mouse.process(frame(d,22,1'210'000'000,210'000'000,{}, {0,g,0}));
 for(const auto& event:idle.events)check(event.kind!=EventKind::MouseMotion,
      "stationary Core laser emits no mouse movement");
 CoreProcessor vertical_mouse(mouse_profile);prepare_calibrated(vertical_mouse,d);
 vertical_mouse.process(frame(d,1,1'000'000'000,0,{}, {0,g,0}));
 const auto vertical_motion=vertical_mouse.process(
     frame(d,2,1'010'000'000,10'000'000,{1,0,0},{0,g,0}));
 check(vertical_motion.quaternion_motion_samples.at(0).laser.y<0,
       "physical upward pitch maps to upward screen motion");

 c.laser_pointer->target=qm::Config::LaserConfig::Target::Joystick;
 c.mouse_mapping.reset();
 c.joystick_mapping=gyro_motion::JoystickMapping{.02,2,0,1};
 c.joystick_x=0;c.joystick_y=1;
 BasicProfile stick_profile;stick_profile.quaternion_motions.push_back(c);
 CoreProcessor stick(stick_profile);prepare_calibrated(stick,d);
 auto baseline=stick.process(frame(d,1,1'000'000'000,0,{}, {0,g,0}));
 check(baseline.axes.size()>=2&&baseline.axes[0]==0&&baseline.axes[1]==0,"laser stick center");
 for(unsigned i=1;i<=20;++i){
  const auto out=stick.process(frame(d,i+1,1'000'000'000+i*10'000'000,
      i*10'000'000,{0,1,0},{0,g,0}));
  check(out.axes.size()>=2&&out.axes[0]<=0&&out.axes[0]>=-32767&&out.axes[1]==0,
      "laser stick remains in normalized target range");
  if(i==20)check(out.axes[0]<0&&out.axes[0]>-32767,"laser stick follows angular speed, not angular position");
 }
 const auto stationary=stick.process(frame(d,22,1'210'000'000,210'000'000,{}, {0,g,0}));
 check(stationary.axes[0]==0&&stationary.axes[1]==0,
       "held nonzero Laser position returns stick to center");
 const auto reverse=stick.process(frame(d,23,1'220'000'000,220'000'000,{0,-1,0},{0,g,0}));
 check(reverse.axes[0]>0&&reverse.axes[1]==0,"opposite turn reverses stick direction");
 const auto fast=stick.process(frame(d,24,1'230'000'000,230'000'000,{0,5,0},{0,g,0}));
 check(fast.axes[0]==-32767&&fast.axes[1]==0,"laser stick saturates at configured maximum angular speed");
  // The shipping DSE Laser Profile specifies 2..300 deg/s with no starting
  // radius. Equal measured angular rates must produce equal axes at each dt.
  for(const unsigned period_us:{500u,1000u,2000u,4000u})
   for(const double degrees:{0.,1.,2.,3.,25.,50.,75.,100.,150.,200.,250.,300.,600.}) {
    auto linear_profile=stick_profile;
    linear_profile.quaternion_motions[0].joystick_mapping=
        gyro_motion::JoystickMapping{2*pi/180,300*pi/180,0,1};
    CoreProcessor linear(linear_profile);prepare_calibrated(linear,d);
    linear.process(frame(d,1,1'000'000'000,0,{}, {0,g,0}));
    const auto moving=linear.process(frame(d,2,1'000'000'000+period_us*1000,
        period_us*1000,{0,degrees*pi/180,0},{0,g,0}));
    const double expected=std::clamp((degrees-2)/298.,0.,1.);
    near(std::abs(moving.axes[0]),std::lround(expected*32767),2,
         "measured-time Quaternion stick has strict 2..300 deg/s response");
    check(moving.axes[1]==0,"single-axis laser motion does not leak vertically");
    const auto stopped=linear.process(frame(d,3,1'000'000'000+2*period_us*1000,
        2*period_us*1000,{}, {0,g,0}));
    check(stopped.axes[0]==0&&stopped.axes[1]==0,
          "next measured stationary sample centers Quaternion stick immediately");
   }
 CoreProcessor vertical_stick(stick_profile);prepare_calibrated(vertical_stick,d);
 vertical_stick.process(frame(d,1,1'000'000'000,0,{}, {0,g,0}));
 const auto up_stick=vertical_stick.process(
     frame(d,2,1'010'000'000,10'000'000,{1,0,0},{0,g,0}));
 check(up_stick.axes[0]==0&&up_stick.axes[1]<0,
       "DSE Laser stick vertical direction shares the mouse projection");
 // Drive the same polar crossing through the formal Core consumption path.
 // The 6555-count mouse and addressed stick must see the corrected shared
 // longitude, not a branch-sized contribution hidden by a unit-only check.
 auto polar_mouse_profile=mouse_profile;
 polar_mouse_profile.quaternion_motions[0].mouse_mapping=gyro_motion::MouseMapping{6555,1};
 CoreProcessor polar_mouse(polar_mouse_profile);prepare_calibrated(polar_mouse,d);
 polar_mouse.process(frame(d,1,1'000'000'000,0,{}, {0,g,0}));
 for(unsigned i=1;i<=85;++i)
  polar_mouse.process(frame(d,i+1,1'000'000'000+std::uint64_t(i)*10'000'000,
      std::uint64_t(i)*10'000'000,{pi/180/.01,0,0},{0,g,0}));
 const auto mouse_cross=polar_mouse.process(frame(d,87,1'860'000'000,860'000'000,
     {pi*10/180/.01,0,0},{0,g,0}));
 double polar_mouse_x{};
 for(const auto& event:mouse_cross.events)if(event.kind==EventKind::MouseMotion)polar_mouse_x+=event.x;
 check(std::abs(polar_mouse_x)<=1,"formal 6555-count Mouse has no half-turn polar impulse");
 CoreProcessor polar_stick(stick_profile);prepare_calibrated(polar_stick,d);
 polar_stick.process(frame(d,1,1'000'000'000,0,{}, {0,g,0}));
 for(unsigned i=1;i<=85;++i)
  polar_stick.process(frame(d,i+1,1'000'000'000+std::uint64_t(i)*10'000'000,
      std::uint64_t(i)*10'000'000,{pi/180/.01,0,0},{0,g,0}));
 const auto stick_cross=polar_stick.process(frame(d,87,1'860'000'000,860'000'000,
     {pi*10/180/.01,0,0},{0,g,0}));
 check(std::abs(stick_cross.axes[0])<1000,
       "formal joystick has no chart-induced full-scale polar deflection");
 const auto neutral=stick.disconnect(stick.input_state().sources().begin()->first);
 check(neutral.axes[0]==0&&neutral.axes[1]==0,"laser stick disconnect neutral");

 CoreProcessor retained(stick_profile);prepare_calibrated(retained,d);
 retained.process(frame(d,1,1'000'000'000,0,{}, {0,g,0}));
 retained.process(frame(d,2,1'010'000'000,10'000'000,{0,1,0},{0,g,0}));
 retained.replace_profile(stick_profile);
 const auto after_reload=retained.process(frame(d,3,1'020'000'000,20'000'000,{0,1,0},{0,g,0}));
 check(after_reload.quaternion_motion_samples.size()==1 && after_reload.axes[0]<0,
       "unchanged Profile reload retains both proven gyro bias and Laser trajectory");

 auto edited=stick_profile;edited.quaternion_motions[0].joystick_mapping->max_rad_s=3;
 CoreProcessor reloaded(stick_profile);prepare_calibrated(reloaded,d);
 reloaded.process(frame(d,1,1'000'000'000,0,{}, {0,g,0}));
 reloaded.process(frame(d,2,1'010'000'000,10'000'000,{0,1,0},{0,g,0}));
 check(reloaded.replace_profile(edited).axes[0]==0,"Laser configuration reload removes stale stick contribution");
 const auto fresh=reloaded.process(frame(d,3,1'020'000'000,20'000'000,{0,1,0},{0,g,0}));
 check(!fresh.quaternion_motion_samples.at(0).has_imu && fresh.axes[0]==0,
       "changed Laser mapping establishes new neutral spatial reference");

 auto combined_profile=stick_profile;
 BasicBinding physical;physical.id=2;physical.source.kind=SourceKind::Axis;
 physical.source.channel=0;physical.target={TargetKind::Axis,0};
 combined_profile.bindings.push_back(physical);
 combined_profile.axis_compositions.push_back({{TargetKind::Axis,0},{TargetKind::Axis,1}});
 CoreProcessor combined(combined_profile);prepare_calibrated(combined,d);
 auto physical_frame=frame(d,1,1'000'000'000,0,{}, {0,g,0});
 physical_frame.capabilities.axis_count=1;physical_frame.axes={10000};
 check(combined.process(physical_frame).axes[0]==10000,"physical stick remains at laser center");
 auto moving_frame=frame(d,2,1'010'000'000,10'000'000,{0,1,0},{0,g,0});
 moving_frame.capabilities.axis_count=1;moving_frame.axes={10000};
 const auto mixed=combined.process(moving_frame);
 check(mixed.axes[0]<10000&&mixed.axes[0]>-32767,"physical stick and laser contributions compose");
 check(combined.disconnect(combined.input_state().sources().begin()->first).axes[0]==0,
       "source disconnect removes both physical and laser contributions");

 const HidOutputSelector hid_x{0,{1,0x33,0,0,{{1,5,0},{1,0,1}}}};
 const HidOutputSelector hid_y{0,{1,0x34,0,0,{{1,5,0},{1,0,1}}}};
 auto addressed_profile=stick_profile;
 addressed_profile.quaternion_motions[0].joystick_x_hid=hid_x;
 addressed_profile.quaternion_motions[0].joystick_y_hid=hid_y;
 const TargetReference target_x{TargetKind::Axis,0,hid_x};
 const TargetReference target_y{TargetKind::Axis,1,hid_y};
 BasicBinding physical_x;physical_x.id=2;physical_x.source.kind=SourceKind::Axis;
 physical_x.source.channel=0;physical_x.target=target_x;
 BasicBinding physical_y=physical_x;physical_y.id=3;physical_y.source.channel=1;
 physical_y.target=target_y;
 addressed_profile.bindings={physical_x,physical_y};
 addressed_profile.axis_compositions.push_back({target_x,target_y});
 CoreProcessor addressed(addressed_profile);prepare_calibrated(addressed,d);
 auto hid_frame=frame(d,1,1'000'000'000,0,{}, {0,g,0});
 hid_frame.capabilities.axis_count=2;hid_frame.axes={-30000,30000};
 const auto hid_baseline=addressed.process(hid_frame);
 const auto get_axis=[&](const UnifiedOutputFrame& out,const HidOutputSelector& target){
  const auto it=std::find_if(out.hid_fields.begin(),out.hid_fields.end(),[&](const auto& field){
   return field.target==target && field.kind==HidOutputKind::Axis;});
  check(it!=out.hid_fields.end(),"composed HID stick target is present");
  return it->value;
 };
 check(std::hypot(double(get_axis(hid_baseline,hid_x)),double(get_axis(hid_baseline,hid_y)))<=32768.5,
       "physical HID stick is radially limited through target composition");
 hid_frame=frame(d,2,1'010'000'000,10'000'000,{0,1,0},{0,g,0});
 hid_frame.capabilities.axis_count=2;hid_frame.axes={-30000,30000};
 const auto hid_mixed=addressed.process(hid_frame);
 check(get_axis(hid_mixed,hid_x)<get_axis(hid_baseline,hid_x) &&
       std::hypot(double(get_axis(hid_mixed,hid_x)),double(get_axis(hid_mixed,hid_y)))<=32768.5,
       "physical and Quaternion HID right-stick values sum then radially clamp");
 const auto hid_released=addressed.disconnect(addressed.input_state().sources().begin()->first);
 check(get_axis(hid_released,hid_x)==0&&get_axis(hid_released,hid_y)==0,
       "source release neutralizes both addressed HID stick contributors");
}
}
int main(){try{auto run=[](const char* name,auto test){try{test();}catch(const std::exception& e){throw std::runtime_error(std::string(name)+": "+e.what());}};
 run("mathematics",mathematics);run("attitude_adaptive",attitude_adaptive);run("core_time",core_time);
 run("timing_and_batches",timing_and_batches);run("configuration_rejection",configuration_rejection);
 run("source_isolation",source_isolation);run("relative_mouse_contract",relative_mouse_contract);
 run("processed_motion_core_chain",processed_motion_core_chain);run("target_specific_motion",target_specific_motion);
 run("correction_is_reference_not_motion",correction_is_reference_not_motion);
 run("digital_owner_namespace_isolation",digital_owner_namespace_isolation);
 run("legacy_sensitivity_composition",legacy_sensitivity_composition);
 run("profile_reload_configuration",profile_reload_configuration);
 run("quaternion_edit_retains_simple_gyro",quaternion_edit_retains_simple_gyro);
 run("inverse_fusion",inverse_fusion);
 run("laser_pointer_mapping",laser_pointer_mapping);
 run("diagnostic_candidate_chain",diagnostic_candidate_chain);
 std::cout<<"Quaternion Motion PASS\n";return 0;}
 catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
