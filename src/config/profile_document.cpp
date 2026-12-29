#include "config/profile_document.h"
#include "config/json.h"
#include <charconv>
#include <cmath>
#include <fstream>
#include <atomic>
#include <chrono>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <set>

namespace mapper::config {
namespace {
using J=json::Value;
[[noreturn]] void error(const std::string& s){throw std::invalid_argument("Profile V1: "+s);}
template<class T>const T& as(const J& j,const std::string& p){const auto* v=std::get_if<T>(&j.data);if(!v)error(p+": wrong type");return *v;}
const J::Object& object(const J& j,const std::string& p,std::initializer_list<const char*> allowed){const auto& o=as<J::Object>(j,p);for(const auto& [k,v]:o){bool known{};for(auto a:allowed)if(k==a)known=true;if(!known)error(p+": unknown field "+k);}return o;}
const J& field(const J::Object& o,const char* k,const std::string& p){auto it=o.find(k);if(it==o.end())error(p+": missing "+k);return it->second;}
bool null(const J& j){return std::holds_alternative<std::nullptr_t>(j.data);}
std::uint64_t integer(const J& j,const std::string& p,std::uint64_t max=UINT64_MAX){const auto& s=as<json::Number>(j,p).text;std::uint64_t n{};auto r=std::from_chars(s.data(),s.data()+s.size(),n);if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size()||n>max)error(p+": integer out of range");return n;}
int sint(const J& j,const std::string& p){const auto& s=as<json::Number>(j,p).text;int n{};auto r=std::from_chars(s.data(),s.data()+s.size(),n);if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size())error(p+": integer out of range");return n;}
double numeric(const J& j,const std::string& p){const auto& s=as<json::Number>(j,p).text;double n{};auto r=std::from_chars(s.data(),s.data()+s.size(),n);if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size()||!std::isfinite(n))error(p+": finite number required");return n;}
void flick_tuning(const J& j,core::flick_stick::Config& c,const std::string& path){
    const auto& o=object(j,path,{"snap_tightness","sweep_tightness","release_speed","inner","outer","snap_only"});
    c.tuned=true;
    if(o.contains("snap_only"))c.snap_only=as<bool>(o.at("snap_only"),path);
    if(o.contains("snap_tightness"))c.snap_tightness=numeric(o.at("snap_tightness"),path);
    if(o.contains("sweep_tightness"))c.sweep_tightness=numeric(o.at("sweep_tightness"),path);
    if(o.contains("release_speed"))c.release_speed=numeric(o.at("release_speed"),path);
    if(o.contains("inner"))c.inner=numeric(o.at("inner"),path);
    if(o.contains("outer"))c.outer=numeric(o.at("outer"),path);
    c.validate();
}
core::processing::Domain domain(const J& j,const std::string& p){auto s=as<std::string>(j,p);if(s=="signed")return core::processing::Domain::Signed;if(s=="unipolar")return core::processing::Domain::Unipolar;error(p+": domain must be signed/unipolar");}
core::HidFieldSelector hid_selector(const J& j,const std::string& p){
    auto& h=object(j,p,{"usage_page","usage","report_id","occurrence","collection_path"});
    core::HidFieldSelector selector;
    selector.usage_page=static_cast<std::uint16_t>(integer(field(h,"usage_page",p),p,UINT16_MAX));
    selector.usage=static_cast<std::uint16_t>(integer(field(h,"usage",p),p,UINT16_MAX));
    selector.report_id=static_cast<std::uint8_t>(integer(field(h,"report_id",p),p,UINT8_MAX));
    selector.occurrence=static_cast<std::uint16_t>(integer(field(h,"occurrence",p),p,UINT16_MAX));
    const auto& path=as<J::Array>(field(h,"collection_path",p),p);
    if(path.empty()||path.size()>64)error(p+": HID collection_path needs 1..64 items");
    for(const auto& node:path){
        auto& c=object(node,p+".collection_path",{"usage_page","usage","instance"});
        selector.collection_path.push_back({
            static_cast<std::uint16_t>(integer(field(c,"usage_page",p),p,UINT16_MAX)),
            static_cast<std::uint16_t>(integer(field(c,"usage",p),p,UINT16_MAX)),
            static_cast<std::uint16_t>(integer(field(c,"instance",p),p,UINT16_MAX))});
    }
    return selector;
}
core::SourceReference source(const J& j,const std::string& p){
    auto& o=object(j,p,{"kind","channel","hat_mask","hid","instance","zone"});core::SourceReference s;
    if(o.contains("instance")) {
        const auto value=integer(o.at("instance"),p+".instance");
        if(!value)error(p+": source instance must be nonzero");
        s.instance=value;
    }
    auto k=as<std::string>(field(o,"kind",p),p);
    if(k=="button")s.kind=core::SourceKind::Button;
    else if(k=="axis")s.kind=core::SourceKind::Axis;
    else if(k=="hat")s.kind=core::SourceKind::Hat;
    else if(k=="sensor")s.kind=core::SourceKind::Sensor;
    else if(k=="gyro")s.kind=core::SourceKind::Gyro;
    else if(k=="touch_region")s.kind=core::SourceKind::TouchRegion;
    else if(k=="touch_click_region")s.kind=core::SourceKind::TouchClickRegion;
    else error(p+": source must be button/axis/hat/sensor/gyro/touch_region/touch_click_region");
    if(s.kind==core::SourceKind::TouchRegion || s.kind==core::SourceKind::TouchClickRegion){
        if(o.contains("channel") || o.contains("hat_mask") ||
           (s.kind==core::SourceKind::TouchRegion && o.contains("hid")) ||
           (s.kind==core::SourceKind::TouchClickRegion && !o.contains("hid")))
            error(p+": touch source needs zone; click region additionally needs the physical click HID field");
        const auto zone=as<std::string>(field(o,"zone",p),p+".zone");
        if(zone=="any")s.touch_zone=core::TouchZone::Any;
        else if(zone=="left")s.touch_zone=core::TouchZone::Left;
        else if(zone=="middle")s.touch_zone=core::TouchZone::Middle;
        else if(zone=="right")s.touch_zone=core::TouchZone::Right;
        else error(p+": touch zone must be any/left/middle/right");
        if(s.kind==core::SourceKind::TouchClickRegion){
            s.hid=hid_selector(o.at("hid"),p+".hid");
        }
        return s;
    }
    if(o.contains("zone"))error(p+": zone only applies to touch_region");
    if(o.contains("hid")){
        if(o.contains("channel"))error(p+": HID source cannot also name a numbered channel");
        s.hid=hid_selector(o.at("hid"),p+".hid");
    }else s.channel=integer(field(o,"channel",p),p,65535);
    if(s.kind==core::SourceKind::Hat)s.hat_mask=static_cast<std::uint8_t>(integer(field(o,"hat_mask",p),p,15));
    else if(o.contains("hat_mask"))error(p+": hat_mask only for Hat");
    return s;
}
std::optional<core::processing::Chain> processing(const J& j,const std::string& p){if(null(j))return {};auto& o=object(j,p,{"domain","operations"});core::processing::ChainSpec spec;spec.domain=domain(field(o,"domain",p),p);for(const auto& v:as<J::Array>(field(o,"operations",p),p)){auto& op=as<J::Object>(v,p);auto k=as<std::string>(field(op,"op",p),p);auto n=[&](const char* f){return numeric(field(op,f,p),p+"."+f);};using namespace core::processing;
    if(k=="scale"){object(v,p,{"op","factor"});spec.operations.push_back(Scale{n("factor")});}else if(k=="offset"){object(v,p,{"op","amount"});spec.operations.push_back(Offset{n("amount")});}else if(k=="invert"){object(v,p,{"op"});spec.operations.push_back(Invert{});}else if(k=="clamp"){object(v,p,{"op","minimum","maximum"});spec.operations.push_back(Clamp{n("minimum"),n("maximum")});}else if(k=="deadzone"){object(v,p,{"op","threshold"});spec.operations.push_back(Deadzone{n("threshold")});}else if(k=="curve"){object(v,p,{"op","exponent"});spec.operations.push_back(Curve{n("exponent")});}else error(p+": unknown processor");}return core::processing::Chain(std::move(spec));}
core::gyro_motion::Shaping shaping(const J& j,const std::string& p){
    const auto& o=object(j,p,{"gyro_deadzone_deg_s","reduction_end_speed_deg_s",
        "acceleration_min_speed_deg_s","acceleration_max_speed_deg_s",
        "acceleration_max_multiplier","acceleration_curve_type","acceleration_curve_strength","acceleration_control_point","acceleration_segment_bends","acceleration_control_point_smooth","acceleration_boundary_smooth"});
    core::gyro_motion::Shaping c;
    auto speed=[&](const char* name,double& dst){if(o.contains(name))dst=numeric(o.at(name),p+"."+name)*std::numbers::pi/180;};
    speed("gyro_deadzone_deg_s",c.deadzone_rad_s);
    speed("reduction_end_speed_deg_s",c.reduction_end_rad_s);
    speed("acceleration_min_speed_deg_s",c.acceleration_min_rad_s);
    speed("acceleration_max_speed_deg_s",c.acceleration_max_rad_s);
    if(o.contains("acceleration_max_multiplier"))c.acceleration_max_multiplier=numeric(o.at("acceleration_max_multiplier"),p);
    if(o.contains("acceleration_curve_strength"))c.curve_strength=numeric(o.at("acceleration_curve_strength"),p);
    if(o.contains("acceleration_curve_type")){
        const auto& kind=as<std::string>(o.at("acceleration_curve_type"),p);
        if(kind=="linear")c.curve=core::gyro_motion::Curve::Linear;
        else if(kind=="convex")c.curve=core::gyro_motion::Curve::Convex;
        else if(kind=="concave")c.curve=core::gyro_motion::Curve::Concave;
        else error(p+": unknown acceleration curve");
    }
    if(o.contains("acceleration_control_point_smooth"))c.control_point_smooth=as<bool>(o.at("acceleration_control_point_smooth"),p);
    if(o.contains("acceleration_boundary_smooth"))c.boundary_smooth=as<bool>(o.at("acceleration_boundary_smooth"),p);
    if(o.contains("acceleration_control_point")){
        const auto& a=as<J::Array>(o.at("acceleration_control_point"),p);
        if(a.size()!=2)error(p+": acceleration control point requires two coordinates");
        c.control_point=std::array<double,2>{numeric(a[0],p),numeric(a[1],p)};
    }
    if(o.contains("acceleration_segment_bends")){
        const auto& a=as<J::Array>(o.at("acceleration_segment_bends"),p);
        if(a.size()!=2)error(p+": acceleration segment bends requires two values");
        c.segment_bends={numeric(a[0],p),numeric(a[1],p)};
    }
    core::gyro_motion::validate(c);return c;
}
core::gyro_motion::AimShaping aim_shaping(const J& j,const std::string& p) {
    using namespace core::gyro_motion;
    const auto& o=object(j,p,{"mode","common","legacy_projection_gain","horizontal_deadzone_deg_s","vertical_deadzone_deg_s",
        "horizontal_reduction_end_deg_s","vertical_reduction_end_deg_s","horizontal_sensitivity","vertical_sensitivity"});
    AimShaping c;
    if(o.contains("legacy_projection_gain"))c.legacy_projection_gain=numeric(o.at("legacy_projection_gain"),p);
    c.common=shaping(field(o,"common",p),p+".common");
    const auto mode=as<std::string>(field(o,"mode",p),p+".mode");
    if(mode=="elliptical")c.mode=AimMode::Elliptical;
    else if(mode=="per_axis")c.mode=AimMode::PerAxis;
    else if(mode!="circular")error(p+": invalid 2D aim mode");
    for(unsigned i=0;i<2;++i){
        const std::string axis=i?"vertical":"horizontal";
        if(c.mode!=AimMode::Circular){
            c.deadzone[i]=numeric(field(o,(axis+"_deadzone_deg_s").c_str(),p),p)*std::numbers::pi/180;
            c.end[i]=numeric(field(o,(axis+"_reduction_end_deg_s").c_str(),p),p)*std::numbers::pi/180;
        }
        c.sensitivity[i]=numeric(field(o,(axis+"_sensitivity").c_str(),p),p);
    }
    validate(c);
    return c;
}
core::gyro_motion::MouseMapping mouse_mapping(const J& j,const std::string& p){
    const auto& o=object(j,p,{"game_counts_per_360","natural_sensitivity_multiplier"});
    core::gyro_motion::MouseMapping c;
    c.game_counts_per_360=numeric(field(o,"game_counts_per_360",p),p);
    if(o.contains("natural_sensitivity_multiplier"))c.natural_sensitivity=numeric(o.at("natural_sensitivity_multiplier"),p);
    core::gyro_motion::validate(c);return c;
}
core::gyro_motion::JoystickMapping joystick_mapping(const J& j,const std::string& p){
    const auto& o=object(j,p,{"gyro_min_speed_deg_s","gyro_max_speed_deg_s","inner_radius","outer_radius","game_response"});
    core::gyro_motion::JoystickMapping c;
    c.min_rad_s=numeric(field(o,"gyro_min_speed_deg_s",p),p)*std::numbers::pi/180;
    c.max_rad_s=numeric(field(o,"gyro_max_speed_deg_s",p),p)*std::numbers::pi/180;
    c.inner_radius=numeric(field(o,"inner_radius",p),p);
    c.outer_radius=numeric(field(o,"outer_radius",p),p);
    if(o.contains("game_response")){
        const auto& r=object(o.at("game_response"),p,{"version","horizontal_sign","vertical_sign","curves"});
        core::gyro_motion::GameResponse model;
        model.version=static_cast<unsigned>(integer(field(r,"version",p),p,1));
        model.horizontal_sign=sint(field(r,"horizontal_sign",p),p);model.vertical_sign=sint(field(r,"vertical_sign",p),p);
        const auto& curves=as<J::Array>(field(r,"curves",p),p);
        if(curves.size()!=4)error(p+": four signed response curves required");
        for(unsigned i=0;i<4;++i)for(const auto& knot:as<J::Array>(curves[i],p)){
            const auto& pair=as<J::Array>(knot,p);if(pair.size()!=2)error(p+": response knot must be [output, degrees/s]");
            model.curves[i].push_back({numeric(pair[0],p),numeric(pair[1],p)*std::numbers::pi/180});
        }
        c.game_response=std::move(model);
    }
    core::gyro_motion::validate(c);return c;
}
core::TargetReference axis_target(const J& j,const std::string& p){
    const auto& o=object(j,p,{"kind","code","slot","hid"});
    const auto& kind=as<std::string>(field(o,"kind",p),p);
    core::TargetReference t{core::TargetKind::Axis,0};
    if(kind=="gamepad_axis" && !o.contains("hid") && !o.contains("slot"))
        t.channel=integer(field(o,"code",p),p,65535);
    else if(kind=="hid_axis" && !o.contains("code")){
        core::HidOutputSelector h;h.slot=static_cast<std::uint16_t>(integer(field(o,"slot",p),p,UINT16_MAX));
        h.field=hid_selector(field(o,"hid",p),p+".hid");t.hid=h;
    }else error(p+": joystick target must be gamepad_axis or hid_axis");
    return t;
}
core::quaternion_motion::Config::VirtualImuTargets imu_targets(const J& j,const std::string& path){
        const auto& v=object(j,path,{"accel_x_target","gyro_x_target","aim_match"});
        const auto read_target=[&](const char* name){
            const auto p=path+"."+name;
            const auto& t=object(field(v,name,path),p,{"kind","slot","hid"});
            if(as<std::string>(field(t,"kind",p),p)!="sensor_field")error(p+": target must be sensor_field");
            core::HidOutputSelector out;
            out.slot=static_cast<std::uint16_t>(integer(field(t,"slot",p),p,UINT16_MAX));
            out.field=hid_selector(field(t,"hid",p),p+".hid");
            return out;
        };
        auto targets=core::quaternion_motion::Config::VirtualImuTargets{
            read_target("accel_x_target"),read_target("gyro_x_target")};
        if(v.contains("aim_match")) {
            const auto& m=object(v.at("aim_match"),path+".aim_match",{"game_space","horizontal_response","vertical_response"});
            using namespace core::quaternion_motion;
            AimMatch match;
            const auto space=as<std::string>(field(m,"game_space",path),path+".game_space");
            if(space=="local_yaw")match.space=GameSpace::LocalYaw;
            else if(space=="local_roll")match.space=GameSpace::LocalRoll;
            else if(space=="world")match.space=GameSpace::World;
            else if(space=="player")match.space=GameSpace::Player;
            else error(path+": unknown native gyro game_space");
            if(m.contains("horizontal_response"))match.horizontal_response=numeric(m.at("horizontal_response"),path);
            if(m.contains("vertical_response"))match.vertical_response=numeric(m.at("vertical_response"),path);
            match.validate();
            targets.aim_match=match;
        }
        return targets;
}
core::gyro_filter::Config filter_config(const J& j,const std::string& p) {
    const auto& o=object(j,p,{"wdp_version","peak_version","sample_count","sample_reference","base_alpha","confidence_delta","direction_threshold","peak_stop_experiment","parameter_version","observation_window","mode","peak_w","peak_stop","amplitude_window","direction_window","event_window","fade","reverse_time","reverse_ratio","opposition","lobe_age","minimum_angle","reference_cap","reference_speed","base_tau","rise_tau","strength_limit","mix_low","mix_high","peak_tau","brake_history","confirm","peak_min","peak_limit","correction_limit","max_gap"});
    core::gyro_filter::Config c;
    if(o.contains("parameter_version")){
        const auto version=integer(o.at("parameter_version"),p+".parameter_version");
        if(version!=1 && version!=2 && version!=3 && version!=4 && version!=5 && version!=6)error(p+": unsupported Filter parameter_version");
        c.parameter_version=static_cast<unsigned>(version);
    }
    for(const char* key:{"wdp_version","peak_version","sample_count","sample_reference","base_alpha","confidence_delta","direction_threshold"})
        if(o.contains(key) && c.parameter_version<6)error(p+": independent algorithms require parameter_version 6");
    if(o.contains("wdp_version"))c.wdp_version=static_cast<unsigned>(integer(o.at("wdp_version"),p));
    if(o.contains("peak_version"))c.peak_version=static_cast<unsigned>(integer(o.at("peak_version"),p));
    if(o.contains("sample_count"))c.sample_count=numeric(o.at("sample_count"),p);
    if(o.contains("sample_reference"))c.sample_reference=numeric(o.at("sample_reference"),p);
    if(o.contains("base_alpha"))c.base_alpha=numeric(o.at("base_alpha"),p);
    if(o.contains("confidence_delta"))c.confidence_delta=numeric(o.at("confidence_delta"),p);
    if(o.contains("direction_threshold"))c.direction_threshold=numeric(o.at("direction_threshold"),p);
    if(c.parameter_version>=2){
        if(o.contains("amplitude_window")||o.contains("direction_window"))error(p+": v2 uses observation_window; legacy windows require parameter_version 1");
        if(o.contains("observation_window"))c.observation_window=numeric(o.at("observation_window"),p+".observation_window");
    }else if(o.contains("observation_window"))error(p+": observation_window requires parameter_version 2");
    if(c.parameter_version>=3) {
        for(const char* field:{"fade","reverse_ratio","opposition","lobe_age","reference_cap",
                              "peak_tau","brake_history","confirm","peak_min","peak_limit","peak_stop"})
            if(o.contains(field))error(p+": removed or experimental field "+field+"; retain legacy version or use peak_stop_experiment");
        if(o.contains("peak_stop_experiment")) {
            const auto ep=p+".peak_stop_experiment";
            const auto& e=object(o.at("peak_stop_experiment"),ep,{"enabled","peak_tau","brake_history","confirm","peak_min","peak_limit"});
            if(e.contains("enabled"))c.peak_stop=as<bool>(e.at("enabled"),ep+".enabled");
            if(e.contains("peak_tau"))c.peak_tau=numeric(e.at("peak_tau"),ep+".peak_tau");
            if(e.contains("brake_history"))c.brake_history=numeric(e.at("brake_history"),ep+".brake_history");
            if(e.contains("confirm"))c.confirm=numeric(e.at("confirm"),ep+".confirm");
            if(e.contains("peak_min"))c.peak_min=numeric(e.at("peak_min"),ep+".peak_min");
            if(e.contains("peak_limit"))c.peak_limit=numeric(e.at("peak_limit"),ep+".peak_limit");
        }
    } else if(o.contains("peak_stop_experiment"))error(p+": peak_stop_experiment requires parameter_version 3");
    if(o.contains("mode")) {
        const auto m=as<std::string>(o.at("mode"),p+".mode");
        if(m=="raw")c.mode=core::gyro_filter::Mode::Raw;
        else if(m=="observe")c.mode=core::gyro_filter::Mode::Observe;
        else if(m=="wdp")c.mode=core::gyro_filter::Mode::Wdp;
        else if(m=="peak")c.mode=core::gyro_filter::Mode::Peak;
        else if(m=="combined_experimental")c.mode=core::gyro_filter::Mode::Combined;
        else error(p+": unsupported filter mode");
    }
    if(o.contains("peak_w"))c.peak_w=as<bool>(o.at("peak_w"),p);
    if(o.contains("peak_stop"))c.peak_stop=as<bool>(o.at("peak_stop"),p);
    if(o.contains("amplitude_window"))c.amplitude_window=numeric(o.at("amplitude_window"),p+".amplitude_window");
    if(o.contains("direction_window"))c.direction_window=numeric(o.at("direction_window"),p+".direction_window");
    if(o.contains("event_window"))c.event_window=numeric(o.at("event_window"),p+".event_window");
    if(o.contains("fade"))c.fade=numeric(o.at("fade"),p+".fade");
    if(o.contains("reverse_time"))c.reverse_time=numeric(o.at("reverse_time"),p+".reverse_time");
    if(o.contains("reverse_ratio"))c.reverse_ratio=numeric(o.at("reverse_ratio"),p+".reverse_ratio");
    if(o.contains("opposition"))c.opposition=numeric(o.at("opposition"),p+".opposition");
    if(o.contains("lobe_age"))c.lobe_age=numeric(o.at("lobe_age"),p+".lobe_age");
    if(o.contains("minimum_angle"))c.minimum_angle=numeric(o.at("minimum_angle"),p+".minimum_angle");
    if(o.contains("reference_cap"))c.reference_cap=numeric(o.at("reference_cap"),p+".reference_cap");
    if(o.contains("reference_speed"))c.reference_speed=numeric(o.at("reference_speed"),p+".reference_speed");
    if(o.contains("base_tau"))c.base_tau=numeric(o.at("base_tau"),p+".base_tau");
    if(o.contains("rise_tau"))c.rise_tau=numeric(o.at("rise_tau"),p+".rise_tau");
    if(o.contains("strength_limit"))c.strength_limit=numeric(o.at("strength_limit"),p+".strength_limit");
    if(o.contains("mix_low"))c.mix_low=numeric(o.at("mix_low"),p+".mix_low");
    if(o.contains("mix_high"))c.mix_high=numeric(o.at("mix_high"),p+".mix_high");
    if(o.contains("peak_tau"))c.peak_tau=numeric(o.at("peak_tau"),p+".peak_tau");
    if(o.contains("brake_history"))c.brake_history=numeric(o.at("brake_history"),p+".brake_history");
    if(o.contains("confirm"))c.confirm=numeric(o.at("confirm"),p+".confirm");
    if(o.contains("peak_min"))c.peak_min=numeric(o.at("peak_min"),p+".peak_min");
    if(o.contains("peak_limit"))c.peak_limit=numeric(o.at("peak_limit"),p+".peak_limit");
    if(o.contains("correction_limit"))c.correction_limit=numeric(o.at("correction_limit"),p+".correction_limit");
    if(o.contains("max_gap"))c.max_gap=numeric(o.at("max_gap"),p+".max_gap");
    c.validate();return c;
}
core::GyroConfig gyro_config(const J& j,const std::string& p){
    const auto& o=object(j,p,{"horizontal_axis","vertical_axis","horizontal_sign","vertical_sign",
        "horizontal_counts_per_radian","vertical_counts_per_radian","max_gap_ns","filter",
        "aim_shaping","shaping","mouse_mapping","joystick_mapping","joystick_x_target","joystick_y_target","virtual_imu","posture"});
    core::GyroConfig c;
    if(o.contains("posture")) {
        if(o.size()!=1)error(p+": posture does not accept aim/filter/space settings");
        const auto& a=object(o.at("posture"),p,{"direction","threshold_deg","hysteresis_deg","hold","value","window_seconds","window_seconds"});
        core::PostureConfig v;
        const auto direction=as<std::string>(field(a,"direction",p),p);
        const std::array<std::string,6> names{"pitch_up","pitch_down","roll_left","roll_right","yaw_left","yaw_right"};
        const auto it=std::find(names.begin(),names.end(),direction);
        if(it==names.end())error(p+": invalid posture direction");
        v.direction=static_cast<unsigned>(it-names.begin());
        if(a.contains("threshold_deg"))v.threshold_deg=numeric(a.at("threshold_deg"),p);
        if(a.contains("hysteresis_deg"))v.hysteresis_deg=numeric(a.at("hysteresis_deg"),p);
        if(a.contains("hold"))v.hold=as<bool>(a.at("hold"),p);
        if(a.contains("value"))v.value=sint(a.at("value"),p);
        if(a.contains("window_seconds"))v.window_seconds=numeric(a.at("window_seconds"),p);
        c.posture=v;return c;
    }
    if(o.contains("filter"))c.filter=filter_config(o.at("filter"),p+".filter");
    if(o.contains("virtual_imu"))c.virtual_imu=imu_targets(o.at("virtual_imu"),p+".virtual_imu");
    if(o.contains("horizontal_axis"))c.horizontal_axis=integer(o.at("horizontal_axis"),p,2);
    if(o.contains("vertical_axis"))c.vertical_axis=integer(o.at("vertical_axis"),p,2);
    if(o.contains("horizontal_sign"))c.horizontal_sign=sint(o.at("horizontal_sign"),p);
    if(o.contains("vertical_sign"))c.vertical_sign=sint(o.at("vertical_sign"),p);
    if(o.contains("horizontal_counts_per_radian"))c.horizontal_counts_per_radian=numeric(o.at("horizontal_counts_per_radian"),p);
    if(o.contains("vertical_counts_per_radian"))c.vertical_counts_per_radian=numeric(o.at("vertical_counts_per_radian"),p);
    if(o.contains("max_gap_ns"))c.max_gap_ns=integer(o.at("max_gap_ns"),p);
    if(o.contains("shaping"))c.shaping=shaping(o.at("shaping"),p+".shaping");
    if(o.contains("aim_shaping"))c.aim_shaping=aim_shaping(o.at("aim_shaping"),p+".aim_shaping");
    if(o.contains("mouse_mapping"))c.mouse_mapping=mouse_mapping(o.at("mouse_mapping"),p+".mouse_mapping");
    if(o.contains("joystick_mapping"))c.joystick_mapping=joystick_mapping(o.at("joystick_mapping"),p+".joystick_mapping");
    if(o.contains("joystick_y_target"))c.joystick_y_target=axis_target(o.at("joystick_y_target"),p+".joystick_y_target");
    if(o.contains("joystick_x_target"))c.joystick_x_target=axis_target(o.at("joystick_x_target"),p+".joystick_x_target");
    return c;
}
core::quaternion_motion::Config quaternion_motion(const J& j,const std::string& path){
    const auto& o=object(j,path,{"id","gyro_field","accel_field","sensor_frame_verified",
        "sensor_to_body","rotation_gain","gravity_correction_per_second",
        "mouse_counts_per_radian","max_gap_ns","motion_processing","aim_shaping","shaping",
        "mouse_mapping","joystick_mapping","laser_pointer","joystick_x_target","joystick_y_target",
        "native_imu_rotation_multiplier","virtual_imu","filter"});
    core::quaternion_motion::Config c;
    if(o.contains("filter"))c.filter=filter_config(o.at("filter"),path+".filter");
    c.id=integer(field(o,"id",path),path+".id");
    c.gyro_field=hid_selector(field(o,"gyro_field",path),path+".gyro_field");
    c.accel_field=hid_selector(field(o,"accel_field",path),path+".accel_field");
    // Legacy metadata is accepted for saved Profiles, but is not an enable
    // switch. Device-fixed sensor axes are the protocol adapter's contract.
    if(o.contains("sensor_frame_verified"))
        c.sensor_frame_verified=as<bool>(o.at("sensor_frame_verified"),path+".sensor_frame_verified");
    auto optional_number=[&](const char* key,double& dst){if(o.contains(key))dst=numeric(o.at(key),path+"."+key);};
    optional_number("rotation_gain",c.rotation_gain);
    optional_number("gravity_correction_per_second",c.gravity_correction_per_second);
    optional_number("mouse_counts_per_radian",c.mouse_counts_per_radian);
    optional_number("native_imu_rotation_multiplier",c.native_imu_rotation_multiplier);
    if(o.contains("virtual_imu"))c.virtual_imu=imu_targets(o.at("virtual_imu"),path+".virtual_imu");
    if(o.contains("shaping"))c.shaping=shaping(o.at("shaping"),path+".shaping");
    if(o.contains("aim_shaping"))c.aim_shaping=aim_shaping(o.at("aim_shaping"),path+".aim_shaping");
    if(o.contains("mouse_mapping"))c.mouse_mapping=mouse_mapping(o.at("mouse_mapping"),path+".mouse_mapping");
    if(o.contains("joystick_mapping"))c.joystick_mapping=joystick_mapping(o.at("joystick_mapping"),path+".joystick_mapping");
    if(o.contains("laser_pointer")){
        const auto& lp=object(o.at("laser_pointer"),path+".laser_pointer",
            {"target","max_angle_deg","stick_full_scale_deg","horizontal_sign","vertical_sign","gravity_horizontal_fallback","local_equator_mouse","gravity_ray_mouse","space_strategy"});
        core::quaternion_motion::Config::LaserConfig laser;
        const auto target=as<std::string>(field(lp,"target",path),path+".laser_pointer.target");
        if(target=="mouse")laser.target=decltype(laser.target)::Mouse;
        else if(target=="joystick")laser.target=decltype(laser.target)::Joystick;
        else if(target=="virtual_imu")laser.target=decltype(laser.target)::Imu;
        else throw std::invalid_argument("unknown laser_pointer.target");
        // Accepted for saved Profile compatibility; spherical motion has no
        // angular edge and this legacy value does not affect its trajectory.
        if(lp.contains("max_angle_deg"))laser.max_angle_rad=numeric(lp.at("max_angle_deg"),path+".laser_pointer.max_angle_deg")*std::numbers::pi/180;
        if(lp.contains("stick_full_scale_deg"))laser.stick_full_scale_rad=numeric(lp.at("stick_full_scale_deg"),path+".laser_pointer.stick_full_scale_deg")*std::numbers::pi/180;
        if(lp.contains("horizontal_sign"))laser.horizontal_sign=sint(lp.at("horizontal_sign"),path+".laser_pointer.horizontal_sign");
        if(lp.contains("vertical_sign"))laser.vertical_sign=sint(lp.at("vertical_sign"),path+".laser_pointer.vertical_sign");
        if(lp.contains("gravity_horizontal_fallback"))laser.gravity_horizontal_fallback=as<bool>(lp.at("gravity_horizontal_fallback"),path+".laser_pointer.gravity_horizontal_fallback");
        if(lp.contains("local_equator_mouse"))laser.local_equator_mouse=as<bool>(lp.at("local_equator_mouse"),path+".laser_pointer.local_equator_mouse");
        if(lp.contains("gravity_ray_mouse"))laser.gravity_ray_mouse=as<bool>(lp.at("gravity_ray_mouse"),path+".laser_pointer.gravity_ray_mouse");
        if(lp.contains("space_strategy")){
            const auto& name=as<std::string>(lp.at("space_strategy"),path+".laser_pointer.space_strategy");
            using Strategy=core::quaternion_motion::RayStrategy;
            if(name=="space_usb_latitude")laser.strategy=Strategy::UsbLatitude;
            else if(name=="space_local_pitch")laser.strategy=Strategy::LocalPitch;
            else if(name=="dynamic_ray" || name=="dynamic_ray_local_pitch")throw std::invalid_argument("Retired dynamic ray strategy: load logical configuration and select a new gyro mode");
            else throw std::invalid_argument("unknown laser_pointer.space_strategy: "+name);
        }
        c.laser_pointer=laser;
    }
    if(o.contains("joystick_x_target")){
        const auto t=axis_target(o.at("joystick_x_target"),path+".joystick_x_target");
        c.joystick_x=t.channel;c.joystick_x_hid=t.hid;
    }
    if(o.contains("joystick_y_target")){
        const auto t=axis_target(o.at("joystick_y_target"),path+".joystick_y_target");
        c.joystick_y=t.channel;c.joystick_y_hid=t.hid;
    }
    if(o.contains("max_gap_ns"))c.max_gap_ns=integer(o.at("max_gap_ns"),path+".max_gap_ns");
    if(o.contains("sensor_to_body")){
        const auto& q=object(o.at("sensor_to_body"),path+".sensor_to_body",{"w","x","y","z"});
        c.sensor_to_body={numeric(field(q,"w",path),path+".w"),numeric(field(q,"x",path),path+".x"),
                          numeric(field(q,"y",path),path+".y"),numeric(field(q,"z",path),path+".z")};
        if(c.sensor_to_body.w!=1 || c.sensor_to_body.x!=0 ||
           c.sensor_to_body.y!=0 || c.sensor_to_body.z!=0)
            throw std::invalid_argument("sensor_to_body is diagnostic-only; fixed sensor axes belong in the Input protocol adapter");
    }
    if(o.contains("motion_processing")&&!null(o.at("motion_processing"))){
        const auto& m=object(o.at("motion_processing"),path+".motion_processing",
            {"deadzone_deg_s","reduction_deg_s","sensitivity","acceleration_start_deg_s",
             "acceleration_full_deg_s","acceleration_max_multiplier"});
        auto set_speed=[&](const char* key,double& dst){if(m.contains(key))dst=numeric(m.at(key),path+".motion_processing."+key)*std::numbers::pi/180;};
        set_speed("deadzone_deg_s",c.motion_processing.deadzone_rad_s);
        set_speed("reduction_deg_s",c.motion_processing.reduction_rad_s);
        set_speed("acceleration_start_deg_s",c.motion_processing.acceleration_start_rad_s);
        set_speed("acceleration_full_deg_s",c.motion_processing.acceleration_full_rad_s);
        if(m.contains("sensitivity"))c.motion_processing.sensitivity=numeric(m.at("sensitivity"),path+".motion_processing.sensitivity");
        if(m.contains("acceleration_max_multiplier"))c.motion_processing.acceleration_max_multiplier=numeric(m.at("acceleration_max_multiplier"),path+".motion_processing.acceleration_max_multiplier");
    }
    return c;
}
core::BasicProfile profile(const J& j){auto& o=object(j,"basic_controls",{"bindings","layers","quaternion_motions","axis_compositions","raw_imu","gyro_clutch"});core::BasicProfile p;
    if(o.contains("gyro_clutch")) {
        const auto& g=object(o.at("gyro_clutch"),"gyro_clutch",{"source","mode","unipolar","direction","press","release"});
        core::GyroClutchConfig c;c.source=source(field(g,"source","gyro_clutch"),"gyro_clutch.source");
        const auto mode=as<std::string>(field(g,"mode","gyro_clutch"),"gyro_clutch.mode");
        if(mode=="hold_off")c.settings.mode=core::gyro_clutch::Mode::HoldOff;
        else if(mode=="hold_on")c.settings.mode=core::gyro_clutch::Mode::HoldOn;
        else if(mode=="toggle")c.settings.mode=core::gyro_clutch::Mode::Toggle;
        else error("invalid gyro_clutch mode");
        c.settings.unipolar=as<bool>(field(g,"unipolar","gyro_clutch"),"gyro_clutch.unipolar");
        c.settings.direction=sint(field(g,"direction","gyro_clutch"),"gyro_clutch.direction");
        c.settings.press=numeric(field(g,"press","gyro_clutch"),"gyro_clutch.press");
        c.settings.release=numeric(field(g,"release","gyro_clutch"),"gyro_clutch.release");
        p.gyro_clutch=c;
    }
    if(o.contains("axis_compositions")) {
        const auto& entries=as<J::Array>(o.at("axis_compositions"),"basic_controls.axis_compositions");
        if(entries.size()>64)error("too many target axis compositions");
        for(const auto& entry:entries) {
            const auto path="basic_controls.axis_compositions["+std::to_string(p.axis_compositions.size())+"]";
            const auto& pair=object(entry,path,{"strategy","x","y"});
            if(as<std::string>(field(pair,"strategy",path),path)!="vector_sum_radial_clamp")
                error(path+": unsupported target composition strategy");
            p.axis_compositions.push_back({axis_target(field(pair,"x",path),path+".x"),
                                           axis_target(field(pair,"y",path),path+".y")});
        }
    }
    if(o.contains("raw_imu"))for(const auto& entry:as<J::Array>(o.at("raw_imu"),"raw_imu")) {
        const auto& r=object(entry,"raw_imu",{"id","gyro_field","accel_field","virtual_imu"});
        core::RawImuConfig c;
        c.id=integer(field(r,"id","raw_imu"),"raw_imu.id");
        c.gyro_field=hid_selector(field(r,"gyro_field","raw_imu"),"raw_imu.gyro_field");
        c.accel_field=hid_selector(field(r,"accel_field","raw_imu"),"raw_imu.accel_field");
        c.virtual_imu=imu_targets(field(r,"virtual_imu","raw_imu"),"raw_imu.virtual_imu");
        p.raw_imu.push_back(c);
    }
    if(o.contains("quaternion_motions")){
        const auto& entries=as<J::Array>(o.at("quaternion_motions"),"basic_controls.quaternion_motions");
        if(entries.size()>64)error("too many Quaternion Motion streams");
        for(const auto& entry:entries)p.quaternion_motions.push_back(quaternion_motion(entry,
            "basic_controls.quaternion_motions["+std::to_string(p.quaternion_motions.size())+"]"));
    }
    for(const auto& v:as<J::Array>(field(o,"layers","basic_controls"),"layers")){auto& l=object(v,"layer",{"id","source","mode"});core::LayerActivation a;a.layer=static_cast<core::LayerId>(integer(field(l,"id","layer"),"layer.id",UINT32_MAX));a.button=source(field(l,"source","layer"),"layer.source");auto mode=as<std::string>(field(l,"mode","layer"),"layer.mode");if(mode=="momentary")a.mode=core::LayerMode::Momentary;else if(mode=="toggle")a.mode=core::LayerMode::Toggle;else error("invalid layer mode");p.layers.push_back(a);}
    for(const auto& v:as<J::Array>(field(o,"bindings","basic_controls"),"bindings")){auto path="bindings["+std::to_string(p.bindings.size())+"]";auto& b=object(v,path,{"id","enabled","priority","source","target","condition","processing","axis_digital","axis_motion","relative_motion","gyro","button_behavior","stick_processing","trigger_processing","axis_range","scalar_control","output_curve","flick","touch_action","camera_action"});auto get=[&](const char* k)->const J&{return field(b,k,path);};core::BasicBinding x;x.id=integer(get("id"),path+".id");x.enabled=as<bool>(get("enabled"),path+".enabled");x.priority=sint(get("priority"),path+".priority");x.source=source(get("source"),path+".source");
        if(b.contains("touch_action")) {
            const auto& a=object(b.at("touch_action"),path+".touch_action",{"rect","mode","gain","radius","minimum_speed","swipe_distance","geometry","center_size","flick_mode","outside","shape","surface_aspect","origin_zone","origin_circle","origin_any","flick_tuning"});
            core::TouchActionConfig c;
            const auto& r=as<J::Array>(field(a,"rect",path),path);if(r.size()!=4)error("touch rect requires four values");
            c.region={numeric(r[0],path),numeric(r[1],path),numeric(r[2],path),numeric(r[3],path)};
            auto m=as<std::string>(field(a,"mode",path),path);
            const std::array<std::string,11> modes={"contact","click","mouse_x","mouse_y","stick_x","stick_y","flick","swipe_up","swipe_right","swipe_down","swipe_left"};
            auto it=std::find(modes.begin(),modes.end(),m);if(it==modes.end())error("unknown touch action mode");
            c.mode=static_cast<core::TouchActionConfig::Mode>(it-modes.begin());
            if(a.contains("gain"))c.gain=numeric(a.at("gain"),path);
            if(a.contains("radius"))c.motion.stick_radius=numeric(a.at("radius"),path);
            if(a.contains("minimum_speed"))c.motion.minimum_flick_speed=numeric(a.at("minimum_speed"),path);
            if(a.contains("swipe_distance"))c.motion.swipe_distance=numeric(a.at("swipe_distance"),path);
            c.motion.region=c.region;
            if(a.contains("origin_zone"))c.motion.origin_zone=numeric(a.at("origin_zone"),path);
            if(a.contains("origin_any"))c.motion.origin_any=as<bool>(a.at("origin_any"),path);
            if(a.contains("origin_circle"))c.motion.origin_circle=as<bool>(a.at("origin_circle"),path);
            if(a.contains("flick_tuning"))flick_tuning(a.at("flick_tuning"),c.motion.flick,path);
            if(a.contains("surface_aspect"))c.motion.surface_aspect=numeric(a.at("surface_aspect"),path);
            if(a.contains("shape")){
                const auto value=as<std::string>(a.at("shape"),path);
                if(value=="circle")c.motion.shape=core::touch::MotionConfig::Shape::Circle;
                else if(value=="region")c.motion.shape=core::touch::MotionConfig::Shape::Region;
                else error("unknown touch range shape");
            }
            if(a.contains("center_size"))c.motion.center_size=numeric(a.at("center_size"),path);
            if(a.contains("geometry")){
                const auto value=as<std::string>(a.at("geometry"),path);
                if(value=="fixed_edge")c.motion.geometry=core::touch::MotionConfig::Geometry::FixedEdge;
                else if(value=="floating_edge")c.motion.geometry=core::touch::MotionConfig::Geometry::FloatingEdge;
                else if(value!="floating_radius")error("unknown touch geometry");
            }
            if(c.motion.minimum_flick_speed>0)c.motion.flick_mode=core::touch::MotionConfig::FlickMode::Speed;
            if(a.contains("flick_mode")){
                const auto value=as<std::string>(a.at("flick_mode"),path);
                if(value=="speed")c.motion.flick_mode=core::touch::MotionConfig::FlickMode::Speed;
                else if(value=="stick")c.motion.flick_mode=core::touch::MotionConfig::FlickMode::Stick;
                else error("unknown touch flick mode");
            }
            if(a.contains("outside")){
                const auto value=as<std::string>(a.at("outside"),path);
                if(value=="hold")c.outside=core::TouchActionConfig::Outside::Hold;
                else if(value=="stop")c.outside=core::TouchActionConfig::Outside::Stop;
                else if(value!="continue")error("unknown touch outside policy");
            }
            x.touch_action=c;
        }
        auto& t=object(get("target"),path+".target",{"kind","code","slot","hid","hat_mask","steps"});
        auto k=as<std::string>(field(t,"kind",path),path);
        if(t.contains("hid")) {
            if(t.contains("code") || !t.contains("slot")) error(path+": HID target needs slot and hid, no code");
            core::HidOutputSelector selector;
            selector.slot=static_cast<std::uint16_t>(integer(field(t,"slot",path),path,UINT16_MAX));
            selector.field=hid_selector(field(t,"hid",path),path+".target.hid");
            x.target.hid=std::move(selector);
            if(k=="hid_button") x.target.kind=core::TargetKind::Button;
            else if(k=="hid_axis") x.target.kind=core::TargetKind::Axis;
            else if(k=="hid_relative_axis") {x.target.kind=core::TargetKind::Axis;x.target.hid_relative=true;}
            else if(k=="hid_hat") x.target.kind=core::TargetKind::Hat;
            else if(k=="sensor_field") x.target.kind=core::TargetKind::Sensor;
            else error(path+": unknown HID output target kind");
        } else {
            if(t.contains("slot")) error(path+": numbered target cannot name a slot");
            if(k=="mouse_wheel"){
                const auto steps=numeric(field(t,"steps",path),path);
                if(!std::isfinite(steps)||std::trunc(steps)!=steps||steps==0||std::abs(steps)>100)error(path+": wheel steps must be nonzero integer in -100..100");
                x.target.kind=core::TargetKind::MouseWheel;x.target.channel=static_cast<std::uint16_t>(static_cast<std::int16_t>(steps));
            }else x.target.channel=integer(field(t,"code",path),path,65535);
            if(k=="mouse_wheel"){}
            else if(k=="keyboard"){x.target.kind=core::TargetKind::Keyboard;if(!x.target.channel||x.target.channel>254)error(path+": keyboard code 1..254 required");}
            else if(k=="mouse_button"){x.target.kind=core::TargetKind::MouseButton;if(!x.target.channel||x.target.channel>5)error(path+": mouse button 1..5 required");}
            else if(k=="mouse_motion"){x.target.kind=core::TargetKind::MouseMotion;if(x.target.channel)error(path+": mouse_motion code must be 0");}
            else if(k=="gamepad_button")x.target.kind=core::TargetKind::Button;
            else if(k=="gamepad_axis")x.target.kind=core::TargetKind::Axis;
            else if(k=="gamepad_hat")x.target.kind=core::TargetKind::Hat;
            else error(path+": unsupported output target");
        }
        if(t.contains("hat_mask")) {
            if(x.target.kind!=core::TargetKind::Hat)error(path+": hat_mask only for Hat target");
            x.target.hat_mask=static_cast<std::uint8_t>(integer(t.at("hat_mask"),path+".target.hat_mask",15));
            if(!x.target.hat_mask)error(path+": explicit target hat_mask must be nonzero");
        }
        auto& c=object(get("condition"),path+".condition",{"mode","threshold_ns","layer","chord_buttons"});auto mode=as<std::string>(field(c,"mode",path),path);if(mode=="direct")x.condition.mode=core::TemporalMode::Direct;else if(mode=="tap")x.condition.mode=core::TemporalMode::Tap;else if(mode=="hold")x.condition.mode=core::TemporalMode::Hold;else error(path+": unknown temporal mode");x.condition.threshold_ns=integer(field(c,"threshold_ns",path),path);auto& layer=field(c,"layer",path);if(!null(layer))x.condition.layer=static_cast<core::LayerId>(integer(layer,path,UINT32_MAX));for(auto& n:as<J::Array>(field(c,"chord_buttons",path),path))x.condition.chord_buttons.push_back(integer(n,path,65535));x.processing=processing(get("processing"),path+".processing");
        if(!null(get("axis_digital"))){auto& a=object(get("axis_digital"),path,{"domain","direction","threshold","release_threshold"});x.axis_digital=core::AxisDigitalConfig{domain(field(a,"domain",path),path),sint(field(a,"direction",path),path),numeric(field(a,"threshold",path),path)};if(a.contains("release_threshold"))x.axis_digital->release_threshold=numeric(a.at("release_threshold"),path+".release_threshold");}
        if(b.contains("camera_action")&&!null(get("camera_action"))){const auto& a=object(get("camera_action"),path,{"counts_per_360","degrees","recenter"});x.camera_action=core::CameraActionConfig{numeric(field(a,"counts_per_360",path),path),numeric(field(a,"degrees",path),path),as<bool>(field(a,"recenter",path),path)};}
        if(!null(get("axis_motion"))){auto& a=object(get("axis_motion"),path,{"axis","sign","counts_per_second","max_gap_ns"});auto axis=as<std::string>(field(a,"axis",path),path);if(axis!="x"&&axis!="y")error(path+": motion axis must be x/y");x.axis_motion=core::AxisMotionConfig{axis=="y",sint(field(a,"sign",path),path),numeric(field(a,"counts_per_second",path),path),integer(field(a,"max_gap_ns",path),path)};}
        if(b.contains("button_behavior")) {
            const auto name=path+".button_behavior";
            const auto& a=object(b.at("button_behavior"),name,{"action","arbitration","interruptible","activator_version","hold_ns","double_ns","chord_ns","chord","chord_mode","chord_match","chord_window_ns"});
            core::ButtonBehaviorConfig config;
            if(a.contains("activator_version")) {
                if(integer(a.at("activator_version"),name+".activator_version")!=1)error(name+": unsupported activator version");
                config.activator_contract=true;
            }
            const auto action=as<std::string>(field(a,"action",name),name+".action");
            using Action=core::button_behavior::Action;
            if(action=="press")config.action=Action::Press;else if(action=="release")config.action=Action::Release;
            else if(action=="tap")config.action=Action::Tap;else if(action=="double")config.action=Action::Double;
            else if(action=="hold")config.action=Action::Hold;else if(action=="chord")config.action=Action::Chord;
            else error(name+": invalid action");
            if(a.contains("interruptible")) {
                if(config.action!=Action::Press)error(name+": interruptible belongs to regular press");
                config.interruptible=as<bool>(a.at("interruptible"),name+".interruptible");
            }
            const auto policy=as<std::string>(field(a,"arbitration",name),name+".arbitration");
            if(policy=="independent")config.timing.arbitration=core::button_behavior::Arbitration::Independent;
            else if(policy=="exclusive")config.timing.arbitration=core::button_behavior::Arbitration::Exclusive;
            else error(name+": invalid arbitration");
            config.timing.hold_ns=integer(field(a,"hold_ns",name),name+".hold_ns");
            config.timing.double_ns=integer(field(a,"double_ns",name),name+".double_ns");
            config.timing.chord_ns=integer(field(a,"chord_ns",name),name+".chord_ns");
            for(const auto& member:as<J::Array>(field(a,"chord",name),name+".chord"))config.chord.push_back(source(member,name+".chord"));
            if(a.contains("chord_mode")||a.contains("chord_match")||a.contains("chord_window_ns")) {
                if(config.action!=Action::Chord)error(name+": chord rule requires chord action");
                core::chord_condition::Rule rule;
                const auto mode=as<std::string>(field(a,"chord_mode",name),name+".chord_mode");
                const auto match=as<std::string>(field(a,"chord_match",name),name+".chord_match");
                using Mode=core::chord_condition::Mode;using Match=core::chord_condition::Match;
                if(mode=="held")rule.mode=Mode::Held;else if(mode=="unordered")rule.mode=Mode::Unordered;
                else if(mode=="ordered")rule.mode=Mode::Ordered;else error(name+": invalid chord mode");
                if(match=="any")rule.match=Match::Any;else if(match=="all")rule.match=Match::All;else error(name+": invalid chord match");
                rule.window_ns=integer(field(a,"chord_window_ns",name),name+".chord_window_ns");rule.validate();
                config.chord_rule=rule;
            }
            x.button_behavior=std::move(config);
        }
        if(b.contains("stick_processing")) {
            const auto name=path+".stick_processing";
            const auto& a=object(b.at("stick_processing"),name,{"other_axis","component","deadzone","inner","outer","curve","sector","region","region_magnitude","unipolar_x","unipolar_y","sources"});
            core::StickProcessingConfig config;config.other_axis=source(field(a,"other_axis",name),name+".other_axis");
            if(a.contains("sources"))for(const auto& entry:as<J::Array>(a.at("sources"),name)) {
                const auto& part=object(entry,name+".sources",{"source","unipolar","component","sign","positive_half"});
                const auto component=as<std::string>(field(part,"component",name),name);
                if(component!="x"&&component!="y")error("axis source component must be x/y");
                config.sources.push_back({source(field(part,"source",name),name),as<bool>(field(part,"unipolar",name),name),
                    component=="y",static_cast<int>(sint(field(part,"sign",name),name)),as<bool>(field(part,"positive_half",name),name)});
            }
            if(a.contains("unipolar_x"))config.unipolar_x=as<bool>(a.at("unipolar_x"),name);
            if(a.contains("unipolar_y"))config.unipolar_y=as<bool>(a.at("unipolar_y"),name);
            const auto component=as<std::string>(field(a,"component",name),name+".component");
            if(component!="x"&&component!="y")error(name+": component must be x/y");config.vertical=component=="y";
            const auto mode=as<std::string>(field(a,"deadzone",name),name+".deadzone");
            if(mode=="radial")config.shape.mode=core::stick_processing::Deadzone::Radial;
            else if(mode=="axial")config.shape.mode=core::stick_processing::Deadzone::Axial;
            else error(name+": deadzone must be radial/axial");
            config.shape.inner=numeric(field(a,"inner",name),name+".inner");config.shape.outer=numeric(field(a,"outer",name),name+".outer");
            config.shape.curve.clear();
            for(const auto& point:as<J::Array>(field(a,"curve",name),name+".curve")) {
                const auto& pair=object(point,name+".curve",{"x","y","bend","smooth"});
                config.shape.curve.push_back({numeric(field(pair,"x",name),name),numeric(field(pair,"y",name),name),pair.contains("bend")?numeric(pair.at("bend"),name):0,pair.contains("smooth")?as<bool>(pair.at("smooth"),name):false});
            }
            if(a.contains("sector")){const auto& z=as<J::Array>(a.at("sector"),name);if(z.size()!=2)error("sector requires center/half-width");config.sector=std::array<double,2>{numeric(z[0],name),numeric(z[1],name)};}
            if(a.contains("region")){const auto& z=as<J::Array>(a.at("region"),name);if(z.size()!=4)error("region requires inner/outer/center/half-width");config.region=std::array<double,4>{numeric(z[0],name),numeric(z[1],name),numeric(z[2],name),numeric(z[3],name)};}
            if(a.contains("region_magnitude"))config.region_magnitude=as<bool>(a.at("region_magnitude"),name);
            x.stick_processing=std::move(config);
        }
        if(b.contains("output_curve")) {
            core::stick_processing::Config c;c.curve.clear();const auto name=path+".output_curve";
            for(const auto& point:as<J::Array>(b.at("output_curve"),name)){
                const auto& v=object(point,name,{"x","y","bend","smooth"});
                c.curve.push_back({numeric(field(v,"x",name),name),numeric(field(v,"y",name),name),v.contains("bend")?numeric(v.at("bend"),name):0,v.contains("smooth")?as<bool>(v.at("smooth"),name):false});
            }
            x.output_curve=std::move(c);
        }
        if(b.contains("scalar_control")) {
            const auto name=path+".scalar_control";
            const auto& a=object(b.at("scalar_control"),name,{"unipolar","inner","outer","curve","sources"});
            core::ScalarControlConfig config;config.unipolar=as<bool>(field(a,"unipolar",name),name);
            config.shape.inner=numeric(field(a,"inner",name),name);config.shape.outer=numeric(field(a,"outer",name),name);config.shape.curve.clear();
            for(const auto& point:as<J::Array>(field(a,"curve",name),name)) {
                const auto& v=object(point,name,{"x","y","bend","smooth"});
                config.shape.curve.push_back({numeric(field(v,"x",name),name),numeric(field(v,"y",name),name),v.contains("bend")?numeric(v.at("bend"),name):0,v.contains("smooth")?as<bool>(v.at("smooth"),name):false});
            }
            if(a.contains("sources"))for(const auto& entry:as<J::Array>(a.at("sources"),name)) {
                const auto& v=object(entry,name,{"source","unipolar","component","sign","positive_half"});
                if(as<std::string>(field(v,"component",name),name)!="x")error("scalar composition requires x components");
                config.sources.push_back({source(field(v,"source",name),name),as<bool>(field(v,"unipolar",name),name),false,static_cast<int>(sint(field(v,"sign",name),name)),as<bool>(field(v,"positive_half",name),name)});
            }
            x.scalar_control=std::move(config);
        }
        if(b.contains("axis_range")) {
            const auto name=path+".axis_range";
            const auto& a=object(b.at("axis_range"),name,{"unipolar","start","end","inner","outer"});
            x.axis_range=core::AxisRangeConfig{as<bool>(field(a,"unipolar",name),name),numeric(field(a,"start",name),name),numeric(field(a,"end",name),name),a.contains("inner")?numeric(a.at("inner"),name):0,a.contains("outer")?numeric(a.at("outer"),name):0};
        }
        if(b.contains("trigger_processing")) {
            const auto name=path+".trigger_processing";
            const auto& a=object(b.at("trigger_processing"),name,{"start","full"});
            x.trigger_processing=core::trigger_processing::Config{numeric(field(a,"start",name),name),numeric(field(a,"full",name),name)};
        }
        if(b.contains("flick")) {
            const auto name=path+".flick";
            const auto& a=object(b.at("flick"),name,{"engage","release","max_gap_ns","calibrated_counts_per_radian","tuning"});
            core::FlickConfig config;
            config.motion.engage=numeric(field(a,"engage",name),name);config.motion.release=numeric(field(a,"release",name),name);
            config.motion.max_gap_ns=integer(field(a,"max_gap_ns",name),name);
            config.calibrated_counts_per_radian=numeric(field(a,"calibrated_counts_per_radian",name),name);
            if(a.contains("tuning"))flick_tuning(a.at("tuning"),config.motion,name);
            x.flick=config;
        }
        if(b.contains("relative_motion")&&!null(b.at("relative_motion"))){
            auto& a=object(b.at("relative_motion"),path,{"axis","sign","counts_per_unit"});
            auto axis=as<std::string>(field(a,"axis",path),path);
            if(axis!="x"&&axis!="y")error(path+": relative motion axis must be x/y");
            x.hid_relative_motion=core::HidRelativeMotionConfig{axis=="y",
                sint(field(a,"sign",path),path),numeric(field(a,"counts_per_unit",path),path)};
        }
        if(b.contains("gyro")&&!null(b.at("gyro")))x.gyro=gyro_config(b.at("gyro"),path+".gyro");
        p.bindings.push_back(std::move(x));
    }return p;
}
}
ProfileDocument::ProfileDocument(std::string id,std::string name,std::string json,core::CompiledPlan plan,
    std::vector<ProfileInputSource> sources,std::vector<ProfileFeedbackRoute> routes,
    std::vector<ProfileVirtualOutput> outputs)
    :id_(std::move(id)),name_(std::move(name)),json_(std::move(json)),plan_(std::move(plan)),
     input_sources_(std::move(sources)),feedback_routes_(std::move(routes)),virtual_outputs_(std::move(outputs)){}
ProfileDocument ProfileDocument::parse(std::string_view text){
    auto j=json::parse(text);
    auto& o=object(j,"root",{"schema_version","id","name","basic_controls","extensions","input_sources","feedback_routes","virtual_outputs"});
    if(integer(field(o,"schema_version","root"),"schema_version")!=1)error("unsupported schema_version");
    auto id=as<std::string>(field(o,"id","root"),"id"),name=as<std::string>(field(o,"name","root"),"name");
    if(id.empty()||name.empty()||id.size()>128||name.size()>256||id.find('\0')!=std::string::npos||name.find('\0')!=std::string::npos)error("invalid id/name");
    if(o.contains("extensions"))object(o.at("extensions"),"extensions",{});
    std::vector<ProfileInputSource> sources;
    std::set<std::uint64_t> instances;
    std::set<std::pair<std::string,std::string>> identities;
    if(o.contains("input_sources")) {
        const auto& entries=as<J::Array>(o.at("input_sources"),"input_sources");
        if(entries.empty() || entries.size()>8)error("input_sources needs 1..8 selected physical devices");
        for(const auto& entry:entries) {
            const auto& s=object(entry,"input_sources[]",{"instance","physical_id","driver"});
            ProfileInputSource source;
            source.instance=integer(field(s,"instance","input_sources[]"),"input_sources[].instance");
            source.physical_id=as<std::string>(field(s,"physical_id","input_sources[]"),"input_sources[].physical_id");
            source.driver=as<std::string>(field(s,"driver","input_sources[]"),"input_sources[].driver");
            if(!source.instance || source.physical_id.empty() || source.physical_id.size()>512 ||
               source.driver.empty() || source.driver.size()>128 ||
               source.physical_id.find('\0')!=std::string::npos || source.driver.find('\0')!=std::string::npos ||
               !instances.insert(source.instance).second ||
               !identities.insert({source.physical_id,source.driver}).second)
                error("input_sources identity or instance invalid/duplicated");
            sources.push_back(std::move(source));
        }
    }
    std::vector<ProfileFeedbackRoute> routes;
    std::set<int> slots;
    std::vector<ProfileVirtualOutput> outputs;
    std::set<int> output_slots;
    if(o.contains("virtual_outputs")) {
        const auto& entries=as<J::Array>(o.at("virtual_outputs"),"virtual_outputs");
        if(entries.empty() || entries.size()>8)error("virtual_outputs needs 1..8 official targets");
        for(const auto& entry:entries) {
            const auto& v=object(entry,"virtual_outputs[]",{"slot","profile_id"});
            ProfileVirtualOutput output;
            output.slot=static_cast<int>(integer(field(v,"slot","virtual_outputs[]"),"virtual_outputs[].slot",255));
            output.profile_id=as<std::string>(field(v,"profile_id","virtual_outputs[]"),"virtual_outputs[].profile_id");
            if(output.profile_id.empty() || output.profile_id.size()>128 ||
               output.profile_id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-")!=std::string::npos ||
               !output_slots.insert(output.slot).second)error("invalid or duplicate virtual output");
            outputs.push_back(std::move(output));
        }
    }
    if(o.contains("feedback_routes")) {
        const auto& entries=as<J::Array>(o.at("feedback_routes"),"feedback_routes");
        if(entries.empty() || entries.size()>8 || sources.empty())error("feedback_routes needs configured input_sources");
        for(const auto& entry:entries) {
            const auto& r=object(entry,"feedback_routes[]",{"slot","source_instance"});
            ProfileFeedbackRoute route;
            route.slot=static_cast<int>(integer(field(r,"slot","feedback_routes[]"),"feedback_routes[].slot",255));
            route.source_instance=integer(field(r,"source_instance","feedback_routes[]"),"feedback_routes[].source_instance");
            if(!slots.insert(route.slot).second || !instances.contains(route.source_instance) ||
               (!outputs.empty() && !output_slots.contains(route.slot)))
                error("feedback route must name a unique slot and a configured physical source");
            routes.push_back(route);
        }
    }
    auto plan=core::compile_profile(profile(field(o,"basic_controls","root")));
    for(const auto& binding:plan.configuration().bindings)
        if(binding.enabled && binding.source.instance && !instances.contains(*binding.source.instance))
            error("binding source.instance not declared in input_sources");
    if(plan.configuration().gyro_clutch && plan.configuration().gyro_clutch->source.instance &&
       !instances.contains(*plan.configuration().gyro_clutch->source.instance))error("gyro clutch source.instance not declared in input_sources");
    return {id,name,json::write(j),std::move(plan),std::move(sources),std::move(routes),std::move(outputs)};
}
ProfileDocument ProfileDocument::load(const std::filesystem::path& p){std::ifstream in(p,std::ios::binary);if(!in)throw std::runtime_error("Cannot open Profile: "+p.string());std::string data;char buffer[4096];while(in.read(buffer,sizeof buffer)||in.gcount()){data.append(buffer,static_cast<std::size_t>(in.gcount()));if(data.size()>4*1024*1024)error("4 MiB limit");}if(!in.eof())throw std::runtime_error("Profile read failed");return parse(data);}
void ProfileDocument::save(const std::filesystem::path& path) const {
    static std::atomic<unsigned long long> serial{};std::filesystem::path directory;bool created{};
    for(unsigned i=0;i<100;++i){directory=path;directory+=".save-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(++serial);std::error_code ec;if(std::filesystem::create_directory(directory,ec)){created=true;break;}}
    if(!created)throw std::runtime_error("Cannot create Profile save staging directory");const auto temp=directory/"document.json";
    try{std::ofstream out(temp,std::ios::binary|std::ios::trunc);if(!out)throw std::runtime_error("Profile save open failed");out.write(json_.data(),json_.size());out.flush();if(!out)throw std::runtime_error("Profile save write failed");out.close();if(out.fail())throw std::runtime_error("Profile save close failed");std::filesystem::rename(temp,path);}
    catch(...){std::error_code ec;std::filesystem::remove(temp,ec);std::filesystem::remove(directory,ec);throw;}
    std::error_code ec;std::filesystem::remove(directory,ec);
}
void ProfileDocument::validate_capabilities(const input::DeviceCapabilities& c) const {auto check=[&](const core::SourceReference& s){if(s.hid)return;if(s.kind==core::SourceKind::TouchRegion){if(!c.touch_contacts)error("selected device has no touch contacts");return;}auto count=s.kind==core::SourceKind::Button?c.button_count:s.kind==core::SourceKind::Axis?c.axis_count:c.hat_count;if(s.channel>=count)error("source channel "+std::to_string(s.channel)+" unavailable on selected device");};for(auto& b:plan_.configuration().bindings){check(b.source);if(b.scalar_control)for(const auto& part:b.scalar_control->sources)check(part.source);if(b.stick_processing){check(b.stick_processing->other_axis);for(const auto& part:b.stick_processing->sources)check(part.source);}if(b.button_behavior)for(const auto& member:b.button_behavior->chord)check(member);for(auto n:b.condition.chord_buttons)if(n>=c.button_count)error("chord channel unavailable");}for(auto& l:plan_.configuration().layers)check(l.button);if(plan_.configuration().gyro_clutch)check(plan_.configuration().gyro_clutch->source);}
void ProfileService::select(ProfileDocument d,const Apply& apply){if(!apply)error("apply callback required");apply(d);current_.emplace(std::move(d));}
void ProfileService::reload(const std::filesystem::path& p,const Apply& apply){select(ProfileDocument::load(p),apply);}
void ProfileService::save(const std::filesystem::path& p) const {if(!current_)error("no selected Profile");current_->save(p);}
}
