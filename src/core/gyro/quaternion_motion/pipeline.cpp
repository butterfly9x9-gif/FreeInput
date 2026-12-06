#include "core/gyro/quaternion_motion/pipeline.h"
#include "core/state/input_state.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace mapper::core::quaternion_motion {
void validate_imu_targets(const Config::VirtualImuTargets& targets){
        const auto valid=[](const HidOutputSelector& t,std::uint16_t usage,std::uint16_t collection){
            return t.field.usage_page==0x20 && t.field.usage==usage && !t.field.report_id &&
                !t.field.occurrence && t.field.collection_path==
                std::vector<HidCollectionSelector>{{0x20,collection,0}};
        };
        if(!valid(targets.accel_x,0x453,0x73) ||
           !valid(targets.gyro_x,0x457,0x76) ||
           targets.accel_x.slot!=targets.gyro_x.slot)
            throw std::invalid_argument("invalid six-axis target identity");
}
static void validate_configuration(const Config& c) {
    c.filter.validate();
    if(c.filter.mode!=gyro_filter::Mode::Raw && !c.mouse_mapping &&
       !c.joystick_mapping && !c.mouse_counts_per_radian &&
       !(c.virtual_imu && c.virtual_imu->aim_match))
        throw std::invalid_argument("Aim Filter requires a two-dimensional aim output; native trajectory IMU is unchanged");
    validate_motion_processing(c.motion_processing);
    gyro_motion::validate(c.shaping);
    if(c.aim_shaping)gyro_motion::validate(*c.aim_shaping);
    if(c.aim_shaping && (!c.laser_pointer || !c.laser_pointer->gravity_ray_mouse || !c.motion_processing.neutral()))
        throw std::invalid_argument("2D aim shaping requires a spatial aim output without legacy motion processing");
    if(c.mouse_mapping)gyro_motion::validate(*c.mouse_mapping);
    if(c.joystick_mapping)gyro_motion::validate(*c.joystick_mapping);
    if(c.laser_pointer) {
        const auto& laser=*c.laser_pointer;
        if(!std::isfinite(laser.max_angle_rad) ||
           (laser.horizontal_sign!=1 && laser.horizontal_sign!=-1) ||
           (laser.vertical_sign!=1 && laser.vertical_sign!=-1) ||
           (laser.strategy!=RayStrategy::Legacy && !laser.gravity_ray_mouse) ||
           (int(laser.gravity_horizontal_fallback)+int(laser.local_equator_mouse)+int(laser.gravity_ray_mouse)>1) ||
           (laser.target==Config::LaserConfig::Target::Imu && (!c.virtual_imu || !c.virtual_imu->aim_match || !laser.gravity_ray_mouse || c.mouse_mapping || c.joystick_mapping)) ||
           (laser.target==Config::LaserConfig::Target::Mouse &&
               (!c.mouse_mapping || (c.joystick_mapping && !laser.gravity_ray_mouse) || c.mouse_counts_per_radian)) ||
           (laser.target==Config::LaserConfig::Target::Joystick &&
               (laser.gravity_horizontal_fallback || laser.local_equator_mouse || c.mouse_mapping || !c.joystick_mapping || c.mouse_counts_per_radian ||
                laser.stick_full_scale_rad!=0 || (!laser.gravity_ray_mouse && c.joystick_mapping->inner_radius!=0))))
            throw std::invalid_argument("invalid bounded Laser Pointer target configuration");
    }
    if(!std::isfinite(c.native_imu_rotation_multiplier)||c.native_imu_rotation_multiplier<0||
       c.native_imu_rotation_multiplier>16||
       (!c.shaping.neutral()&&!c.motion_processing.neutral())||
       (c.native_imu_rotation_multiplier!=1&&!c.motion_processing.neutral())||
       ((!c.joystick_x_hid&&!c.joystick_y_hid)&&c.joystick_x==c.joystick_y)||
       c.joystick_x>65535||c.joystick_y>65535||
       bool(c.joystick_x_hid)!=bool(c.joystick_y_hid)||
       (c.joystick_x_hid&&*c.joystick_x_hid==*c.joystick_y_hid))
        throw std::invalid_argument("invalid Quaternion Motion target processing configuration");
    if(c.virtual_imu && c.virtual_imu->aim_match) {
        c.virtual_imu->aim_match->validate();
        if(!c.laser_pointer || !c.laser_pointer->gravity_ray_mouse || !c.aim_shaping ||
           !c.motion_processing.neutral() || !c.shaping.neutral() || c.rotation_gain!=1)
            throw std::invalid_argument("aim-matched IMU requires a shaped spatial aim stream and neutral 3D processing");
    }
    if(c.virtual_imu) {
        validate_imu_targets(*c.virtual_imu);
        if(c.native_imu_rotation_multiplier!=1)throw std::invalid_argument("Virtual IMU requires neutral native gain");
    }
    if(!c.id)throw std::invalid_argument("Quaternion Motion needs a nonzero stream id");
    if(c.gyro_field.collection_path.empty() || c.accel_field.collection_path.empty() ||
       c.gyro_field.usage_page!=0x20 || c.gyro_field.usage!=0x457 ||
       c.accel_field.usage_page!=0x20 || c.accel_field.usage!=0x453 ||
       c.gyro_field.report_id!=c.accel_field.report_id)
        throw std::invalid_argument("Quaternion Motion needs explicit gyro X and accel X HID field selectors");
    if(!std::isfinite(c.rotation_gain)||c.rotation_gain<0||c.rotation_gain>16||
       !std::isfinite(c.gravity_correction_per_second)||c.gravity_correction_per_second<0||
       !std::isfinite(c.mouse_counts_per_radian)||c.mouse_counts_per_radian<0||c.mouse_counts_per_radian>1e6||
       !c.max_gap_ns||!std::isfinite(c.sensor_to_body.w)||!std::isfinite(c.sensor_to_body.x)||
       !std::isfinite(c.sensor_to_body.y)||!std::isfinite(c.sensor_to_body.z)||
       std::abs(dot(c.sensor_to_body,c.sensor_to_body)-1)>1e-6)
        throw std::invalid_argument("invalid Quaternion Motion configuration");
}
void GravityEvidence::observe(Vec3 gyro,Vec3 accel,std::uint64_t time,std::uint64_t clock_segment,std::uint64_t max_gap) {
    // Sustained exact component locking is a usability warning, not a claim
    // about the hardware fault. Time is continuous measurement time: duplicate
    // timestamps, held values and reconnect gaps cannot add activity evidence.
    if(finite(accel)){
        const bool restart=!fixed_axis_seen_||fixed_axis_segment_!=clock_segment||
            time<fixed_axis_last_||time-fixed_axis_last_>max_gap;
        if(restart){
            fixed_axis_seen_=true;fixed_axis_segment_=clock_segment;
            fixed_axis_since_.fill(time);other_axis_changes_={};
        }else if(time>fixed_axis_last_){
            const std::array<double,3> current{accel.x,accel.y,accel.z};
            const std::array<double,3> previous{fixed_axis_previous_.x,fixed_axis_previous_.y,fixed_axis_previous_.z};
            for(unsigned axis=0;axis<3;++axis){
                if(current[axis]!=previous[axis]){
                    fixed_axis_since_[axis]=time;other_axis_changes_[axis]={};
                    continue;
                }
                bool others_active=true;
                for(unsigned other=0;other<3;++other)if(other!=axis){
                    auto& changes=other_axis_changes_[axis][other];
                    if(current[other]!=previous[other])changes=std::min(8u,changes+1);
                    others_active=others_active&&changes>=8;
                }
                if(time-fixed_axis_since_[axis]>=3'000'000'000ULL&&others_active){
                    verified=false;
                    throw std::invalid_argument("ACCEL_UNUSABLE: suspected fixed axis for 3 seconds while other axes change");
                }
            }
        }
        if(restart||time>fixed_axis_last_){fixed_axis_previous_=accel;fixed_axis_last_=time;}
    }else fixed_axis_seen_=false;
    // Positive evidence is separate from "no fault yet". A stationary 1g
    // value cannot establish whether gravity responds correctly to tilt.
    if(!verified&&finite(gyro)&&finite(accel)&&norm(accel)>1e-8){
        if(!agreement_seen_||agreement_segment_!=clock_segment||time<agreement_last_||
           time-agreement_last_>max_gap||time-agreement_first_>2'000'000'000ULL){
            agreement_seen_=true;agreement_first_=agreement_last_=time;agreement_segment_=clock_segment;
            agreement_anchor_=unit(accel);agreement_accel_=accel;agreement_rotation_={};
            component_changes_={};previous_accel_=accel;
        }else if(time>agreement_last_){
            for(unsigned i=0;i<3;++i){
                const double current=i==0?accel.x:i==1?accel.y:accel.z;
                const double previous=i==0?previous_accel_.x:i==1?previous_accel_.y:previous_accel_.z;
                if(current!=previous)component_changes_[i]=std::min(8u,component_changes_[i]+1);
            }
            previous_accel_=accel;
            agreement_rotation_=unit(agreement_rotation_*exp_rotation(gyro*(double(time-agreement_last_)*1e-9)));
            agreement_last_=time;
            const auto expected=rotate(conjugate(agreement_rotation_),agreement_anchor_);
            const auto magnitude=norm(accel);
            Vec3 axis{1,0,0};
            if(std::abs(agreement_accel_.y)>std::abs(agreement_accel_.x))axis={0,1,0};
            if(std::abs(agreement_accel_.z)>std::abs(dot(agreement_accel_,axis)))axis={0,0,1};
            const bool responsive=std::all_of(component_changes_.begin(),component_changes_.end(),[](auto count){return count>=8;});
            const bool agrees_with_tilt=dot(agreement_anchor_,expected)<0.866025404&&
                dot(expected,unit(accel))>0.984807753&&std::abs(dot(accel-agreement_accel_,axis))>0.49;
            verified=time-agreement_first_>=750'000'000ULL&&std::abs(magnitude-9.80665)<0.981&&
                (responsive||agrees_with_tilt);
        }
    }
    const bool empty=norm(accel)<1e-8;
    const Vec3 direction=empty?Vec3{}:unit(accel);
    if(seen && segment==clock_segment && time<=last)return;
    constexpr double gravity=9.80665;
    constexpr double cos_one_degree=0.999847695;
    constexpr double cos_thirty_degrees=0.866025404;
    stable_direction=stable_direction && (empty || dot(direction,anchor)>=cos_one_degree);
    stable_component=stable_component && dot(accel,component_axis)==initial_component;
    if(!seen || clock_segment!=segment || time-last>max_gap || time-first>2'000'000'000ULL ||
       empty!=zero || (!stable_direction && !stable_component)) {
        seen=true;
        zero=empty;
        first=last=time;
        segment=clock_segment;
        anchor=direction;
        rotation={};
        stable_direction=true;
        // Some compatibility reports keep exactly one component at 1 g while
        // the other two vary. Track only a dominant, gravity-sized component.
        component_axis={1,0,0};
        if(std::abs(accel.y)>std::abs(accel.x))component_axis={0,1,0};
        if(std::abs(accel.z)>std::abs(dot(accel,component_axis)))component_axis={0,0,1};
        initial_component=dot(accel,component_axis);
        stable_component=std::abs(std::abs(initial_component)-gravity)<0.02*gravity &&
                         std::abs(norm(accel)-gravity)<0.05*gravity;
        return;
    }
    rotation=unit(rotation*exp_rotation(gyro*(double(time-last)*1e-9)));
    last=time;
    if(time-first<750'000'000ULL)return;
    if(empty)throw std::invalid_argument("ACCEL_UNUSABLE: sustained zero acceleration");
    const Vec3 predicted=rotate(conjugate(rotation),anchor);
    if(stable_direction && dot(anchor,predicted)<cos_thirty_degrees)
        throw std::invalid_argument("ACCEL_UNUSABLE: gravity direction unchanged despite measured tilt");
    if(stable_component && std::abs(dot(predicted-anchor,component_axis))>0.20)
        throw std::invalid_argument("ACCEL_UNUSABLE: gravity component locked despite measured tilt");
}
void Pipeline::validate(const Config& c) {
    validate_configuration(c);
    if(c.sensor_to_body.w!=1 || c.sensor_to_body.x!=0 ||
       c.sensor_to_body.y!=0 || c.sensor_to_body.z!=0)
        throw std::invalid_argument("fixed sensor mounting transform belongs in Input protocol adapter");
}
void Pipeline::validate_candidate(const Config& c) {validate_configuration(c);}
std::vector<Result> Pipeline::consume(const Config& config,const SourceKey& key,const SourceState& source,
                                      bool diagnostics,bool capture_raw) {
    std::vector<Result> out;
    const auto gyro_index=source.field_index(config.gyro_field);
    const auto accel_index=source.field_index(config.accel_field);
    if(!gyro_index||!accel_index||!source.current.hid_description)return out;
    const auto& fields=source.current.hid_description->fields;
    const auto& gf=fields[*gyro_index],&af=fields[*accel_index];
    const auto readings=source.processed_sensor_readings(config.gyro_field.occurrence,config.accel_field.occurrence);
    const auto raw_readings=(diagnostics||capture_raw) ? source.sensor_readings(config.gyro_field.occurrence,config.accel_field.occurrence)
                                        : std::vector<HidSensorReading>{};
    std::vector<std::pair<const HidSensorReading*,const HidSensorReading*>> pairs;
    for(const auto& g:readings) {
        if(g.kind!=HidSensorReading::Kind::Gyro || g.collection_index!=gf.link_collection ||
           g.report_id!=gf.report_id ||
           !std::all_of(g.present.begin(),g.present.end(),[](bool v){return v;}))continue;
        const auto a=std::find_if(readings.begin(),readings.end(),[&](const auto& candidate){
            return candidate.kind==HidSensorReading::Kind::Accel &&
                   candidate.collection_index==af.link_collection && candidate.report_id==af.report_id &&
                   candidate.sample_ordinal==g.sample_ordinal &&
                   std::all_of(candidate.present.begin(),candidate.present.end(),[](bool v){return v;});});
        if(a==readings.end())continue;
        if(g.timing!=a->timing || bool(g.measurement_time)!=bool(a->measurement_time) ||
           (g.measurement_time && (g.measurement_time->timestamp_ns!=a->measurement_time->timestamp_ns ||
                                   g.measurement_time->segment!=a->measurement_time->segment)))continue;
        pairs.emplace_back(&g,&*a);
    }
    std::stable_sort(pairs.begin(),pairs.end(),[](const auto& a,const auto& b){return a.first->sample_ordinal<b.first->sample_ordinal;});
    const auto& id=key.identity;
    const Key state_key{id.vendor_id,id.product_id,id.version,id.usage_page,id.usage,id.interface_number,
        static_cast<std::uint16_t>(id.bus),key.instance,config.id,gf.link_collection,gf.report_id};
    auto& s=states_[state_key];
    const auto projection=config.laser_pointer?
        std::tuple{int(config.laser_pointer->strategy),config.laser_pointer->gravity_ray_mouse,
            config.laser_pointer->gravity_horizontal_fallback,config.laser_pointer->local_equator_mouse,
            config.laser_pointer->horizontal_sign,config.laser_pointer->vertical_sign}:
        std::tuple{-1,false,false,false,1,1};
    if(s.projection && *s.projection!=projection) {
        const auto generation=s.trajectory_segment;s=State{};s.trajectory_segment=generation;
    }
    s.projection=projection;
    const bool needs_gravity=!diagnostics && (config.virtual_imu ||
        (config.laser_pointer && config.laser_pointer->gravity_ray_mouse));
    if(pairs.empty()){
        // Only count fresh complete gyro reports from the configured source.
        // Other controls, including split reports, supply no negative evidence.
        if(needs_gravity){
            for(const auto& g:readings){
                if(g.kind!=HidSensorReading::Kind::Gyro || g.collection_index!=gf.link_collection ||
                   g.report_id!=gf.report_id || !std::all_of(g.present.begin(),g.present.end(),[](bool v){return v;}))continue;
                const auto arrival=g.source_arrival_timestamp_ns;
                if(s.missing_accel_since && arrival<=s.last_missing_arrival)continue;
                if(!s.missing_accel_since || arrival-s.last_missing_arrival>config.max_gap_ns)
                    s.missing_accel_since=arrival;
                s.last_missing_arrival=arrival;
                if(arrival-*s.missing_accel_since>=750'000'000ULL)
                    throw std::invalid_argument("ACCEL_UNUSABLE: no paired acceleration samples");
            }
        }
        return out;
    }
    s.missing_accel_since.reset();
    const auto arrival=pairs.front().first->source_arrival_timestamp_ns;
    const bool device_clock=std::all_of(pairs.begin(),pairs.end(),[](const auto& pair){
        return pair.first->timing==input::SensorTiming::DeviceClockAnchored && pair.first->measurement_time.has_value();});
    const bool sample_clock=device_clock || (source.consumer_sample_timing && std::all_of(pairs.begin(),pairs.end(),[](const auto& pair){return pair.first->measurement_time.has_value();}));
    if(!sample_clock && s.cadence.started && arrival<=s.cadence.last_arrival)return out;
    const auto interval=sample_clock?0:s.cadence.observe(arrival,pairs.size());
    if(sample_clock)s.cadence={};
    for(std::size_t i=0;i<pairs.size();++i) {
        const auto& g=*pairs[i].first,&a=*pairs[i].second;
        const Vec3 raw_gyro{g.si[0],g.si[1],g.si[2]},raw_accel{a.si[0],a.si[1],a.si[2]};
        if(!finite(raw_gyro)||!finite(raw_accel)){
            const auto generation=s.trajectory_segment;s=State{};s.trajectory_segment=generation;continue;
        }
        // Protocol adapters publish the common body frame. The editable
        // diagnostic candidate alone may examine a hypothetical mounting
        // rotation; production never applies a second, profile-specific one.
        const auto gyro=diagnostics?rotate(config.sensor_to_body,raw_gyro):raw_gyro;
        const auto accel=diagnostics?rotate(config.sensor_to_body,raw_accel):raw_accel;
        std::uint64_t time{},segment{};
        const auto basis=device_clock?input::SensorTiming::DeviceClockAnchored:input::SensorTiming::ArrivalEstimated;
        if(sample_clock){time=g.measurement_time->timestamp_ns;segment=g.measurement_time->segment;}
        else {
            if(interval && s.cadence.timeline<=UINT64_MAX-interval)s.cadence.timeline+=interval;
            time=s.cadence.timeline;segment=1;
        }
        const bool host_gap=!device_clock && s.last_host && arrival>s.last_host && arrival-s.last_host>config.max_gap_ns;
        if(host_gap || (s.gravity_evidence.seen && s.evidence_basis!=basis))s.gravity_evidence={};
        s.evidence_basis=basis;
        if(needs_gravity)
            s.gravity_evidence.observe(gyro,accel,time,segment,config.max_gap_ns);
        if(norm(raw_accel)<1e-8){
            const auto evidence=s.gravity_evidence;
            const auto cadence=s.cadence;
            const auto generation=s.trajectory_segment;s=State{};s.trajectory_segment=generation;
            s.gravity_evidence=evidence;s.cadence=cadence;s.evidence_basis=basis;s.last_host=arrival;continue;
        }
        if(host_gap||!s.initialized||s.basis!=basis||s.segment!=segment||
           (time>s.time && time-s.time>config.max_gap_ns)) {
            s.filters[0].reset();s.filters[1].reset();
            s.matched={};s.attitude.reset();s.trajectory.reset();s.native_trajectory.reset();s.direction.reset();s.laser.reset();s.local_equator.reset();s.gravity_ray_x=s.gravity_ray_y=0;s.initialized=false;
            if(s.trajectory_segment==UINT64_MAX)throw std::overflow_error("Quaternion Motion trajectory segment overflow");
            ++s.trajectory_segment;
        }
        s.last_host=arrival;
        if(!s.initialized && std::abs(norm(accel)-9.80665)>2.5)continue; // No gravity baseline during strong linear acceleration
        if(s.initialized&&time<=s.time)continue; // duplicate/backward: high-water mark, no integration
        const double dt=s.initialized?double(time-s.time)*1e-9:0;
        const auto start_physical=s.attitude.value();
        const auto real=s.initialized?s.attitude.update(gyro,accel,dt,config.gravity_correction_per_second)
                                      :s.attitude.initialize(accel);
        Vec3 body_step{};
        const auto virt=s.trajectory.update(real,config.rotation_gain,dt,config.motion_processing,config.shaping,
                                            s.initialized?std::optional<Vec3>{gyro}:std::nullopt,
                                            config.virtual_imu.has_value(),&body_step);
        const auto native=config.native_imu_rotation_multiplier==1?virt:
            s.native_trajectory.update(real,config.rotation_gain*config.native_imu_rotation_multiplier,
                                       dt,{},config.shaping,s.initialized?std::optional<Vec3>{gyro}:std::nullopt);
        Result result{};result.source_id={id.vendor_id,id.product_id,id.version,id.usage_page,id.usage,
            id.interface_number,static_cast<std::uint16_t>(id.bus)};
        result.source_instance=key.instance;result.motion_id=config.id;
        result.physical=real;result.virtual_rotation=virt;result.imu_virtual_rotation=native;
        result.timestamp_ns=time;result.interval_seconds=dt;result.host_arrival_ns=arrival;result.clock_segment=segment;
        result.source_report_sequence=source.current.sequence;result.sample_ordinal=g.sample_ordinal;
        result.trajectory_segment=s.trajectory_segment;
        if(diagnostics||capture_raw) {
            const auto raw=std::find_if(raw_readings.begin(),raw_readings.end(),[&](const auto& r){
                return r.kind==HidSensorReading::Kind::Gyro && r.collection_index==g.collection_index &&
                       r.report_id==g.report_id && r.sample_ordinal==g.sample_ordinal;});
            if(raw!=raw_readings.end()) {
                result.diagnostic_raw_gyro={raw->si[0],raw->si[1],raw->si[2]};
                result.diagnostic_calibrated_gyro=raw_gyro;
                result.diagnostic_raw_accel=raw_accel;
                result.diagnostic_ordinal=g.sample_ordinal;
                result.diagnostic_sequence=source.current.sequence;
                result.diagnostic_values=true;
            }
        }
        result.time_basis=device_clock?TimeBasis::DeviceMeasurement:TimeBasis::ArrivalEstimated;
        if(s.initialized){
            // Project only the virtual motion increment from the preceding
            // fused spatial reference. Rebase to today's corrected reference
            // without emitting the reference correction as player motion.
            result.direction_delta=s.direction.update(unit(s.previous_physical*
                (conjugate(s.previous_virtual)*virt)));
            s.direction.update(real); // corrected reference rebase has no output event
        }else s.direction.update(real);
        if(s.initialized && !(config.virtual_imu && config.virtual_imu->aim_match)){result.imu=synthesize(config.virtual_imu?s.previous_virtual:s.previous_native,
            config.virtual_imu?virt:native,real,accel,dt);result.has_imu=true;}
        if(config.laser_pointer) {
            const auto& laser=*config.laser_pointer;
            if(laser.gravity_ray_mouse) {
                result.laser.gravity_ray_mode=true;
                result.laser.valid=true;
                result.laser.reference_id=s.trajectory_segment;
                result.laser.forward=rotate(real,{0,0,-1});
                if(s.initialized) {
                    // The measured body step projects from the previous physical pose;
                    // the independently processed 3D output never feeds back into aim.
                    const double projection_gain=config.aim_shaping?config.aim_shaping->legacy_projection_gain:config.rotation_gain;
                    const auto step=config.motion_processing.neutral()?gyro*(dt*projection_gain):body_step;
                    const auto aim=laser.strategy==RayStrategy::Legacy
                        ? gravity_ray_aim(start_physical,step)
                        : space_aim(laser.strategy,start_physical,step);
                    result.laser.gravity_ray_dx=aim.horizontal;
                    result.laser.gravity_ray_dy=aim.vertical;
                    result.laser.gravity_ray_start=aim.start_ray;
                    result.laser.gravity_ray_predicted=aim.predicted_ray;
                    result.laser.gravity_ray_world_rotation=aim.world_rotation;
                    result.laser.mouse_dx=aim.horizontal;
                    result.laser.dy=aim.vertical;
                    s.gravity_ray_x+=aim.horizontal;s.gravity_ray_y+=aim.vertical;
                }
                result.laser.x=result.laser.mouse_x=s.gravity_ray_x;
                result.laser.y=s.gravity_ray_y;
                result.laser.horizontal_angle_rad=std::atan2(result.laser.forward.x,-result.laser.forward.z);
                result.laser.vertical_angle_rad=std::asin(std::clamp(result.laser.forward.y,-1.0,1.0));
            } else {
                result.laser=s.laser.update(virt,laser.max_angle_rad,
                    laser.gravity_horizontal_fallback || laser.local_equator_mouse);
                result.laser.mouse_b_dx=result.laser.mouse_dx;
                if(laser.local_equator_mouse) {
                    const auto local=s.local_equator.update(virt);
                    result.laser.local_equator_dx=local.dx;
                    result.laser.local_ray_step=local.ray_step;
                    result.laser.local_up=local.up;
                    result.laser.local_right=local.right;
                    result.laser.local_polar=local.polar;
                    result.laser.local_switched=local.switched;
                    result.laser.local_reanchored=local.reanchored;
                    result.laser.mouse_dx=local.dx;
                    result.laser.mouse_x=local.x;
                }
            }
            result.laser.x*=laser.horizontal_sign;result.laser.dx*=laser.horizontal_sign;
            result.laser.mouse_x*=laser.horizontal_sign;
            result.laser.mouse_dx*=laser.horizontal_sign;
            result.laser.mouse_a_dx*=laser.horizontal_sign;
            result.laser.gravity_horizontal_dx*=laser.horizontal_sign;
            result.laser.mouse_b_dx*=laser.horizontal_sign;
            result.laser.local_equator_dx*=laser.horizontal_sign;
            result.laser.gravity_ray_dx*=laser.horizontal_sign;
            result.laser.gravity_ray_dy*=laser.vertical_sign;
            result.laser.y*=laser.vertical_sign;result.laser.dy*=laser.vertical_sign;
            if(laser.gravity_ray_mouse && s.initialized){
                const auto aim=config.aim_shaping.value_or(gyro_motion::legacy_aim(config.shaping,
                    config.mouse_mapping?config.mouse_mapping->natural_sensitivity:1));
                const gyro_filter::AimRate2D input{result.laser.mouse_dx/dt,result.laser.dy/dt};
                const auto filtered=s.filters[0].process(input,dt,config.filter);
                result.aim_filter_input={input.x,input.y};result.aim_filter_output={filtered.x,filtered.y};
                const auto rate=gyro_motion::aim_rate({filtered.x,filtered.y},aim);
                result.gravity_ray_motion={{rate[0]*dt,rate[1]*dt},dt,time,segment,
                    key.instance,source.current.sequence,result.source_id,true};
            }
        }
        if(s.initialized && !(config.laser_pointer && config.laser_pointer->gravity_ray_mouse)) {
            const bool bypass=config.filter.mode==gyro_filter::Mode::Raw || config.filter.mode==gyro_filter::Mode::Observe;
            if(config.laser_pointer) {
                const auto mouse=s.filters[0].process({result.laser.mouse_dx/dt,result.laser.dy/dt},dt,config.filter);
                const auto chart=s.filters[1].process({result.laser.dx/dt,result.laser.dy/dt},dt,config.filter);
                if(!bypass) {
                    result.laser.mouse_dx=mouse.x*dt;
                    result.laser.dx=chart.x*dt;
                    // Mouse and chart V share an input, but their filter histories
                    // differ. Keep the chart output separate for mixed targets.
                    result.filtered_chart_vertical=chart.y*dt;
                    result.laser.dy=mouse.y*dt;
                    result.has_filtered_chart=true;
                }
            } else {
                const auto filtered=s.filters[0].process({result.direction_delta.horizontal/dt,
                    result.direction_delta.vertical/dt},dt,config.filter);
                if(!bypass) result.direction_delta={filtered.x*dt,filtered.y*dt};
            }
        }
        if(config.virtual_imu && config.virtual_imu->aim_match){
            if(result.gravity_ray_motion.valid) {
                result.imu=s.matched.advance(*config.virtual_imu->aim_match,result.gravity_ray_motion);
                result.aim_matched_imu=true;result.has_imu=true;
            }
            result.imu_virtual_rotation=result.virtual_rotation=s.matched.pose();
        }
        s.previous_virtual=virt;s.previous_physical=real;s.previous_native=native;
        s.time=time;s.segment=segment;s.basis=basis;s.initialized=true;
        out.push_back(result);
    }
    return out;
}
void Pipeline::erase(const SourceKey& key) {
    const auto& id=key.identity;
    std::erase_if(states_,[&](const auto& entry){const auto& k=entry.first;
        return std::get<0>(k)==id.vendor_id && std::get<1>(k)==id.product_id &&
            std::get<2>(k)==id.version && std::get<3>(k)==id.usage_page &&
            std::get<4>(k)==id.usage && std::get<5>(k)==id.interface_number &&
            std::get<6>(k)==static_cast<std::uint16_t>(id.bus) && std::get<7>(k)==key.instance;});
}
}
