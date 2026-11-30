#include "config/profile_document.h"
#include "config/json.h"
#include "app/validation.h"
#include "app/basic_profile.h"
#include "../app/fixtures.h"
#include "../app/dse_capture_fixture.h"
#include "../core/gyro_calibration_fixture.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <numbers>
#include <sstream>
using namespace mapper;
using namespace app::test;
namespace {
using J=config::json::Value;
J::Object& obj(J& j){return std::get<J::Object>(j.data);}
J::Array& array(J& j){return std::get<J::Array>(j.data);}
J number(std::string n){return {config::json::Number{n}};}
J base(){auto d=config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json");return config::json::parse(d.json());}
J::Array& bindings(J& j){return array(obj(obj(j).at("basic_controls")).at("bindings"));}
config::ProfileDocument doc(const J& j){return config::ProfileDocument::parse(config::json::write(j));}
unsigned events(const std::vector<output::Delivery>& ds,core::EventKind k,unsigned code,bool pressed){unsigned n{};for(auto& d:ds)for(auto& e:d.frame.events)if(e.kind==k&&e.code==code&&e.pressed==pressed)++n;return n;}
template<class F> void rejects(F f,const char* reason){bool failed{};try{f();}catch(const std::exception&){failed=true;}check(failed,reason);}
void document_and_store() {
    auto original=doc(base());auto builtin=app::basic_controls_profile();const auto& p=original.plan().configuration();
    check(p.bindings.size()==builtin.bindings.size() && !p.numbered_passthrough,"complete builtin coverage");
    for(unsigned i=0;i<p.bindings.size();++i){const auto& a=p.bindings[i];const auto& b=builtin.bindings[i];check(a.id==b.id&&a.source.kind==b.source.kind&&a.source.channel==b.source.channel&&a.source.hat_mask==b.source.hat_mask&&a.target.kind==b.target.kind&&a.target.channel==b.target.channel,"example matches original bindings");if(a.processing)for(auto raw:{-32768,-12000,0,12000,32767})check(a.processing->apply_axis(raw)==b.processing->apply_axis(raw),"processing round trip");}
    auto path=std::filesystem::temp_directory_path()/std::filesystem::path("mapper-profile-tests-"+std::to_string(app::observation_now()));check(std::filesystem::create_directory(path),"unique test staging directory ownership");
    try {
        auto file=path/"profile.json";original.save(file);auto reloaded=config::ProfileDocument::load(file);check(reloaded.json()==original.json(),"save reload exact semantic representation");
        auto changed=base();obj(changed)["name"]={std::string("changed")};auto newer=doc(changed);newer.save(file);check(config::ProfileDocument::load(file).name()=="changed","atomic overwrite existing file");
        const auto before=config::ProfileDocument::load(file).json();rejects([&]{newer.save(path/"missing"/"profile.json");},"failed save explicit");check(config::ProfileDocument::load(file).json()==before,"failed save never truncates existing profile");
        rejects([&]{newer.save(path);},"rename to nonempty directory rejected");check(config::ProfileDocument::load(file).json()==before,"failed final replacement preserves original data");
        config::ProfileService service;service.select(original,[](const auto&){});
        rejects([&]{service.select(newer,[](const auto&){throw std::runtime_error("apply rejected");});},"failed apply explicit");check(service.current()->name()==original.name(),"failed apply preserves selected document");
        {std::ofstream out(path/"bad.json");out<<"{";}
        rejects([&]{service.reload(path/"bad.json",[](const auto&){});},"malformed reload");check(service.current()->name()==original.name(),"malformed load preserves valid profile");
        service.save(file);check(config::ProfileDocument::load(file).json()==original.json(),"service save");
    }catch(...){std::filesystem::remove_all(path);throw;}
    std::filesystem::remove_all(path);
    for(auto text:{"{}","{\"schema_version\":1,\"schema_version\":1}","[]","NaN","{\"a\":01}","{\"a\":1,}","\"\\ud800\""})rejects([&]{config::ProfileDocument::parse(text);},"malformed/missing/duplicate fields");
    for(unsigned mode=0;mode<11;++mode){auto j=base();auto& b=obj(bindings(j)[0]);
        if(mode==0)obj(j)["schema_version"]=number("2");
        if(mode==1)obj(j)["unexpected"]={true};
        if(mode==2)b.erase("enabled");
        if(mode==3)obj(b["target"])["kind"]={std::string("virtual_pad")};
        if(mode==4)obj(b["target"])["code"]=number("255");
        if(mode==5)b["id"]=number("-1");
        if(mode==6)b["priority"]=number("1.5");
        if(mode==7)obj(obj(bindings(j)[4])["axis_digital"])["threshold"]=number("0");
        if(mode==8)obj(obj(bindings(j)[14])["axis_motion"])["counts_per_second"]=number("1e309");
        if(mode==9)obj(obj(j)["extensions"])["motion"]=J{J::Object{}};
        if(mode==10)obj(b["source"])["locator"]={std::string("not allowed")};
        rejects([&]{doc(j);},"strict V1 schema and typed validation");}
    auto j=base();obj(bindings(j)[0])["id"]=number("18446744073709551615");auto max=doc(j);check(max.plan().configuration().bindings[0].id==UINT64_MAX,"stable uint64 ID no floating precision loss");
    check(config::ProfileDocument::parse("\xef\xbb\xbf"+original.json()).json()==original.json(),"UTF8 BOM accepted");
    auto addressed=base();auto& target=obj(obj(bindings(addressed)[0])["target"]);
    target.erase("code");target["kind"]={std::string("hid_axis")};target["slot"]=number("12");
    target["hid"]=config::json::parse(R"({"usage_page":1,"usage":50,"report_id":2,"occurrence":0,"collection_path":[{"usage_page":1,"usage":5,"instance":3}]})");
    const auto addressed_plan=doc(addressed).plan().configuration();
    check(addressed_plan.bindings[0].target.hid && addressed_plan.bindings[0].target.hid->slot==12 &&
          addressed_plan.bindings[0].target.hid->field.report_id==2 &&
          addressed_plan.bindings[0].target.hid->field.collection_path[0].instance==3,
          "output HID identity lost");
    auto numbered=base();auto& nt=obj(obj(bindings(numbered)[0])["target"]);
    nt["kind"]={std::string("gamepad_button")};nt["code"]=number("40");
    check(doc(numbered).plan().configuration().bindings[0].target.channel==40,
          "shared Profile must not impose old backend 10-button limit");
    auto processors=base();obj(obj(bindings(processors)[14])["processing"])["operations"]=config::json::parse(R"([{"op":"scale","factor":0.5},{"op":"offset","amount":0.1},{"op":"invert"},{"op":"clamp","minimum":-0.5,"maximum":0.5},{"op":"deadzone","threshold":0.2},{"op":"curve","exponent":2}])");
    check(doc(processors).plan().configuration().bindings[14].processing->apply_axis(32767)==-4608,"all six operations and declaration order preserved");
    auto conditional=base();obj(obj(conditional)["basic_controls"])["layers"]=config::json::parse(R"([{"id":1,"source":{"kind":"button","channel":7},"mode":"toggle"}])");
    auto& condition=obj(obj(bindings(conditional)[0])["condition"]);condition["mode"]={std::string("hold")};condition["threshold_ns"]=number("10000000");condition["layer"]=number("1");condition["chord_buttons"]=config::json::parse("[8]");
    auto timed=doc(conditional);check(timed.plan().requires_logical_order()&&timed.plan().configuration().bindings[0].condition.threshold_ns==10*ms&&timed.plan().configuration().layers[0].mode==core::LayerMode::Toggle,"typed temporal/layer/chord semantics retained");
    rejects([&]{config::ProfileDocument::parse(std::string("\xff"));},"invalid UTF8 rejected");
    original.validate_capabilities({17,6,1});rejects([&]{original.validate_capabilities({2,1,0});},"device capability mismatch explicit");
}
void quaternion_motion_document(){
    auto j=base();auto& basic=obj(obj(j)["basic_controls"]);
    basic["quaternion_motions"]=config::json::parse(R"([{
      "id":7,
      "gyro_field":{"usage_page":32,"usage":1111,"report_id":1,"occurrence":0,"collection_path":[{"usage_page":32,"usage":118,"instance":0}]},
      "accel_field":{"usage_page":32,"usage":1107,"report_id":1,"occurrence":0,"collection_path":[{"usage_page":32,"usage":118,"instance":0}]},
      "sensor_frame_verified":true,
      "motion_processing":{"deadzone_deg_s":1,"reduction_deg_s":2,"sensitivity":1.5,
        "acceleration_start_deg_s":4,"acceleration_full_deg_s":12,"acceleration_max_multiplier":2}
    }])");
    const auto d=doc(j);const auto& motions=d.plan().configuration().quaternion_motions;
    check(motions.size()==1&&motions[0].id==7,"Quaternion Motion JSON must reach Core");
    const auto& m=motions[0].motion_processing;
    constexpr double deg=std::numbers::pi/180;
    check(std::abs(m.deadzone_rad_s-deg)<1e-12&&std::abs(m.reduction_rad_s-2*deg)<1e-12&&
          std::abs(m.acceleration_start_rad_s-4*deg)<1e-12&&
          std::abs(m.acceleration_full_rad_s-12*deg)<1e-12&&
          m.sensitivity==1.5&&m.acceleration_max_multiplier==2,"deg/s converted exactly once at JSON boundary");
    check(doc(base()).plan().configuration().quaternion_motions.empty(),"old Profile keeps no Quaternion Motion streams");
    auto saved=std::filesystem::temp_directory_path()/std::filesystem::path("mapper-motion-profile-"+std::to_string(app::observation_now())+".json");
    try{d.save(saved);const auto loaded=config::ProfileDocument::load(saved);
        check(loaded.json()==d.json()&&loaded.plan().configuration().quaternion_motions[0].motion_processing.sensitivity==1.5,
              "motion settings survive save/reload");}
    catch(...){std::filesystem::remove(saved);throw;}
    std::filesystem::remove(saved);
    auto bad=j;
    auto& entry=obj(array(obj(obj(bad)["basic_controls"])["quaternion_motions"])[0]);
    obj(entry["motion_processing"])["acceleration_start_deg_s"]=number("1");
    rejects([&]{doc(bad);},"acceleration start below reduction threshold rejected");
    bad=j;auto& next=obj(array(obj(obj(bad)["basic_controls"])["quaternion_motions"])[0]);
    obj(next["motion_processing"])["deadzone_deg_s"]=number("-1");
    rejects([&]{doc(bad);},"negative motion speed rejected");
}
void gyro_target_document(){
    auto j=base();
    bindings(j).push_back(config::json::parse(R"({
      "id":901,"enabled":true,"priority":0,
      "source":{"kind":"gyro","channel":0},"target":{"kind":"gamepad_axis","code":0},
      "condition":{"mode":"direct","threshold_ns":250000000,"layer":null,"chord_buttons":[]},
      "processing":null,"axis_digital":null,"axis_motion":null,
      "gyro":{"horizontal_axis":0,"vertical_axis":1,
        "shaping":{"gyro_deadzone_deg_s":0.2,"reduction_end_speed_deg_s":0.5,
          "acceleration_min_speed_deg_s":20,"acceleration_max_speed_deg_s":500,
          "acceleration_max_multiplier":5,"acceleration_curve_type":"concave","acceleration_curve_strength":3},
        "joystick_mapping":{"gyro_min_speed_deg_s":1,"gyro_max_speed_deg_s":300,
          "inner_radius":0.1,"outer_radius":0.9},
        "joystick_y_target":{"kind":"gamepad_axis","code":1}}
    })"));
    auto& basic=obj(obj(j)["basic_controls"]);
    basic["quaternion_motions"]=config::json::parse(R"([{
      "id":902,"gyro_field":{"usage_page":32,"usage":1111,"report_id":1,"occurrence":0,
        "collection_path":[{"usage_page":32,"usage":118,"instance":0}]},
      "accel_field":{"usage_page":32,"usage":1107,"report_id":1,"occurrence":0,
        "collection_path":[{"usage_page":32,"usage":118,"instance":0}]},
      "sensor_frame_verified":true,
      "shaping":{"acceleration_min_speed_deg_s":30,"acceleration_max_speed_deg_s":2000,
        "acceleration_max_multiplier":3,"acceleration_curve_type":"convex","acceleration_curve_strength":5},
      "mouse_mapping":{"game_counts_per_360":1800,"natural_sensitivity_multiplier":2},
      "joystick_mapping":{"gyro_min_speed_deg_s":2,"gyro_max_speed_deg_s":300,
        "inner_radius":0.1,"outer_radius":1},
      "native_imu_rotation_multiplier":3
    }])");
    const auto profile=doc(j);const auto& p=profile.plan().configuration();
    const auto& s=p.bindings.back().gyro->shaping;
    check(std::abs(s.deadzone_rad_s-.2*std::numbers::pi/180)<1e-12&&
          s.curve==core::gyro_motion::Curve::Concave&&s.curve_strength==3,
          "Simple Gyro shaping parses with deg/s conversion");
    check(p.bindings.back().target.kind==core::TargetKind::Axis&&
          p.bindings.back().gyro->joystick_y_target.channel==1,"Simple Gyro joystick target parses");
    const auto& q=p.quaternion_motions[0];
    check(q.shaping.curve==core::gyro_motion::Curve::Convex&&
          std::abs(q.shaping.acceleration_max_rad_s-2000*std::numbers::pi/180)<1e-12&&
          q.mouse_mapping->game_counts_per_360==1800&&q.native_imu_rotation_multiplier==3,
          "Quaternion target-specific settings parse without a common sensitivity");
    auto saved=std::filesystem::temp_directory_path()/std::filesystem::path("mapper-gyro-target-"+std::to_string(app::observation_now())+".json");
    try{profile.save(saved);const auto reloaded=config::ProfileDocument::load(saved);
        check(reloaded.json()==profile.json()&&reloaded.plan().configuration().quaternion_motions[0].native_imu_rotation_multiplier==3,
              "target settings survive save/reload");}
    catch(...){std::filesystem::remove(saved);throw;}
    std::filesystem::remove(saved);
    auto bad=j;auto& bad_shape=obj(obj(array(obj(obj(bad)["basic_controls"])["quaternion_motions"])[0])["shaping"]);
    bad_shape["acceleration_max_speed_deg_s"]=number("2001");
    rejects([&]{doc(bad);},"acceleration speed above configurable maximum rejected");
    bad=j;auto& bad_joy=obj(obj(bindings(bad).back())["gyro"]);
    obj(bad_joy["joystick_mapping"])["gyro_max_speed_deg_s"]=number("1");
    rejects([&]{doc(bad);},"invalid joystick speed range rejected");
}
void editable_gyro_test_profiles(){
    const auto root=std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles";
    const auto simple=config::ProfileDocument::load(root/"gyro-test-dse-usb.json");
    const auto joystick=config::ProfileDocument::load(root/"gyro-test-dse-usb-joystick.json");
    const auto& first=simple.plan().configuration().bindings;
    const auto& second=joystick.plan().configuration().bindings;
    check(first.size()==2&&first[0].enabled&&!first[1].enabled&&
          second.size()==2&&!second[0].enabled&&second[1].enabled,
          "editable Simple Gyro presets select one output target");
    check(first[0].gyro->horizontal_axis==second[1].gyro->horizontal_axis&&
          first[0].gyro->horizontal_sign==-1&&second[1].gyro->horizontal_sign==-1&&
          first[0].gyro->vertical_axis==second[1].gyro->vertical_axis&&
          first[0].gyro->vertical_sign==second[1].gyro->vertical_sign,
          "DSE Simple Mouse and Joystick use the same tested physical direction convention");
    const auto configured_counts=first[0].gyro->mouse_mapping->game_counts_per_360;
    check(configured_counts>=0&&
          first[0].gyro->mouse_mapping->natural_sensitivity==1&&
          second[1].gyro->joystick_mapping->max_rad_s>
              second[1].gyro->joystick_mapping->min_rad_s&&
          second[1].gyro->joystick_mapping->max_rad_s<=2000*std::numbers::pi/180,
          "test Profile target values survive typed compilation");
    const auto& stick_x=*second[1].target.hid;
    const auto& stick_y=*second[1].gyro->joystick_y_target.hid;
    check(stick_x.field.usage_page==1&&stick_x.field.usage==0x33&&
          stick_y.field.usage_page==1&&stick_y.field.usage==0x34&&
          stick_x.field.report_id==0&&stick_y.field.report_id==0&&
          stick_x.field.collection_path==stick_y.field.collection_path&&
          stick_x.field.collection_path.size()==2&&
          stick_x.field.collection_path[1]==core::HidCollectionSelector{1,0,1},
          "DSE Gyro preset must address Xbox One Original right-stick X/Y, not left stick");
    core::CoreProcessor stick_core(joystick.plan().configuration());
    const input::DeviceIdentity dse_usb{0x054c,0x0df2,1,1,5,0,input::Bus::Usb};
    const auto gyro_frame=[&](std::uint64_t sequence,std::uint64_t time,float yaw) {
        input::UnifiedPhysicalInputFrame f{};
        f.valid=true;f.identity=dse_usb;f.capabilities.gyro=true;
        f.sequence=sequence;f.timestamp_ns=time;f.sensor_timestamp_ns=time;
        input::SensorSample s{};s.source_identity=dse_usb;
        s.source_report_sequence=sequence;s.source_arrival_timestamp_ns=time;
        s.timestamp_ns=time;s.gyro={0,yaw,0};
        s.timing=input::SensorTiming::DeviceClockAnchored;
        s.measurement_time=input::SensorMeasurementTime{time,1};
        f.sensor_samples.push_back(s);
        return f;
    };
    test::calibrate_stationary(stick_core,[&](std::uint64_t sequence,std::uint64_t time) {
        return gyro_frame(sequence,time,0);
    },1,1'000'000'000,10'000'000,0,true);
    stick_core.process(gyro_frame(1002,11'010'000'000,0));
    const auto turned_left=stick_core.process(gyro_frame(1003,11'020'000'000,1));
    check(turned_left.hid_fields.size()==2&&turned_left.axes.empty()&&
          turned_left.events.empty()&&turned_left.hid_fields[0].value<0&&
          turned_left.hid_fields[1].value==0,
          "calibrated DSE yaw must reach only the virtual right-stick HID X field");
    const auto released=stick_core.process(gyro_frame(1004,11'030'000'000,0));
    check(released.hid_fields.size()==2&&released.hid_fields[0].value==0&&
          released.hid_fields[1].value==0,
          "Simple Gyro joystick must return the virtual right stick to neutral");
    const auto turned_right=stick_core.process(gyro_frame(1005,11'040'000'000,-1));
    check(turned_right.hid_fields.size()==2&&turned_right.hid_fields[0].value>0&&
          turned_right.hid_fields[1].value==0,
          "opposite DSE yaw must reverse the virtual right-stick X field");
    const auto disconnected=stick_core.disconnect({dse_usb,0});
    check(disconnected.hid_fields.size()==2&&
          disconnected.hid_fields[0].value==0&&disconnected.hid_fields[1].value==0,
          "disconnect must release the owned virtual right-stick state");
    const auto saved=std::filesystem::temp_directory_path()/
        ("mapper-gyro-test-profile-"+std::to_string(app::observation_now())+".json");
    try {simple.save(saved);const auto loaded=config::ProfileDocument::load(saved);
         check(loaded.plan().configuration().bindings[0].gyro->mouse_mapping->game_counts_per_360==configured_counts,
               "editable Gyro Profile survives save/load");}
    catch(...){std::filesystem::remove(saved);throw;}
    std::filesystem::remove(saved);
    const auto legacy=config::ProfileDocument::load(root/"gyro-test-quaternion-dse-usb-template.json");
    check(legacy.plan().configuration().quaternion_motions.size()==1,
          "legacy verification metadata does not gate standardized Input sensors");
    std::ifstream template_file(root/"gyro-test-quaternion-dse-usb-template.json");
    const std::string template_text(std::istreambuf_iterator<char>{template_file},{});
    const auto quaternion=config::ProfileDocument::parse(template_text);
    const auto& q=quaternion.plan().configuration().quaternion_motions.at(0);
    check(q.joystick_mapping.has_value()&&q.mouse_mapping.has_value()&&
          q.native_imu_rotation_multiplier==1&&q.gyro_field.report_id==1&&q.accel_field.report_id==1,
          "Quaternion template retains all typed target settings");
    input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    Clock clock;auto transport=std::make_shared<Transport>();app::ValidationApp application(registry,clock);
    app::ValidationRequest request;request.mode=app::ValidationMode::Fake;
    request.input_authorized=true;request.basic_controls=true;
    request.user_profile=std::make_shared<config::ProfileDocument>(simple);
    check(application.start(request,[&]{return std::vector{dse::endpoint(transport,clock)};})==output::Status::Ok,
          "editable Gyro Profile enters formal App/Core path");
    std::ostringstream log;application.print_applied_profile(log);
    std::ostringstream effective_counts;effective_counts<<"game_counts_per_360="<<configured_counts<<" natural_sensitivity=1";
    check(log.str().find("effective_gyro mode=simple binding_id=1 enabled=1 target=mouse")!=std::string::npos&&
          log.str().find(effective_counts.str())!=std::string::npos&&
          log.str().find("quaternion_motion=0")!=std::string::npos,
          "session prints compiled effective Gyro parameters, not JSON text");
    application.session().cancel();
    auto qtransport=std::make_shared<Transport>();app::ValidationApp qapplication(registry,clock);
    request.user_profile=std::make_shared<config::ProfileDocument>(quaternion);
    check(qapplication.start(request,[&]{return std::vector{dse::endpoint(qtransport,clock)};})==output::Status::Ok,
          "verified Quaternion template enters formal App/Core path without a device frame");
    std::ostringstream qlog;qapplication.print_applied_profile(qlog);
    check(qlog.str().find("effective_gyro mode=quaternion stream_id=1")!=std::string::npos&&
          qlog.str().find("native_imu_rotation_multiplier=1")!=std::string::npos&&
          qlog.str().find("joystick_max_deg_s=300")!=std::string::npos,
          "Quaternion session prints effective target values after compilation");
    qapplication.session().cancel();
}
void dse_full_app_custom_profile() {
    auto j=base();auto& bs=bindings(j);obj(obj(bs[0])["target"])["code"]=number("70");obj(obj(bs[1])["target"])["code"]=number("71");obj(obj(bs[2])["target"])["code"]=number("5");
    for(unsigned i=0;i<4;++i)obj(obj(bs[6+i])["target"])["code"]=number(std::to_string(i==0?38:i==1?39:i==2?40:37));
    obj(obj(bs[4])["axis_digital"])["threshold"]=number("0.8");
    for(unsigned i=10;i<14;++i){auto& s=obj(obj(bs[i])["source"]);s["channel"]=number(std::to_string(std::stoi(std::get<config::json::Number>(s["channel"].data).text)+2));}
    for(unsigned i=0;i<2;++i){auto& b=obj(bs[14+i]);obj(b["source"])["channel"]=number(std::to_string(i));obj(b["axis_motion"])["counts_per_second"]=number(i?"50":"200");obj(b["axis_motion"])["sign"]=number(i?"1":"-1");obj(array(obj(b["processing"])["operations"])[0])["threshold"]=number("0.4");}
    auto custom=doc(j);config::ProfileService service;Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::ValidationApp application(registry,clock);
    app::ValidationRequest request;request.basic_controls=true;request.input_authorized=true;request.mode=app::ValidationMode::Desktop;request.basic_desktop_authorized=true;request.user_profile=std::make_shared<config::ProfileDocument>(custom);
    check(application.start(request,[&]{return std::vector{dse::endpoint(t,clock)};},[&]{return sink;})==output::Status::Ok,"file profile actual App -> DSE Registry -> Core -> Output path");service.select(custom,[](const auto&){});
    auto r=dse::bytes(dse::capture[0].hex);r[1]=r[2]=r[3]=r[4]=128;r[5]=r[6]=0;r[8]=8;r[9]=r[10]=0;unsigned seq{};
    const auto emit=[&]{dse::put_tick(r,seq*30000);++seq;t->emit(r,(100+10*seq)*ms,seq);check(application.session().synchronize()==output::Status::Ok,"profile ordered frame");};
    emit();r[8]=0x28;emit();emit();r[8]=8;emit();check(events(sink->copy(),core::EventKind::Keyboard,70,true)==1&&events(sink->copy(),core::EventKind::Keyboard,70,false)==1,"custom key press held release");
    r[8]=0x18;emit();r[8]=8;emit();check(events(sink->copy(),core::EventKind::MouseButton,5,true)==1&&events(sink->copy(),core::EventKind::MouseButton,5,false)==1,"custom mouse button");
    r[5]=203;emit();check(events(sink->copy(),core::EventKind::MouseButton,1,true)==0,"modified trigger below .8");r[5]=205;emit();r[5]=0;emit();check(events(sink->copy(),core::EventKind::MouseButton,1,true)==1&&events(sink->copy(),core::EventKind::MouseButton,1,false)==1,"modified threshold releases");
    r[8]=1;emit();r[8]=8;emit();for(auto code:{38,39})check(events(sink->copy(),core::EventKind::Keyboard,code,true)==1&&events(sink->copy(),core::EventKind::Keyboard,code,false)==1,"custom Dpad diagonal");
    r[3]=255;r[4]=0;emit();r[3]=r[4]=128;emit();for(auto code:{87,68})check(events(sink->copy(),core::EventKind::Keyboard,code,true)==1&&events(sink->copy(),core::EventKind::Keyboard,code,false)==1,"right stick swapped to keys recenter");
    double before{};for(auto& d:sink->copy())for(auto& e:d.frame.events)if(e.kind==core::EventKind::MouseMotion)before+=e.x;
    r[1]=160;emit();double small{};for(auto& d:sink->copy())for(auto& e:d.frame.events)if(e.kind==core::EventKind::MouseMotion)small+=e.x;check(small==before,"edited deadzone zero");
    r[1]=255;emit();emit();r[1]=128;emit();double after{};for(auto& d:sink->copy())for(auto& e:d.frame.events)if(e.kind==core::EventKind::MouseMotion)after+=e.x;check(after-before==-4,"left stick X negative 200 counts/sec * 20ms, no extra algorithm");
    r[8]=0x28;emit();auto replacement=base();obj(obj(bindings(replacement)[0])["target"])["code"]=number("72");auto next=doc(replacement);service.select(next,[&](const auto& d){application.apply_user_profile(d);});
    check(events(sink->copy(),core::EventKind::Keyboard,70,false)==2&&events(sink->copy(),core::EventKind::Keyboard,72,true)==1,"profile switch old release new ownership");
    // Same target while held is not released/repressed by replacement.
    service.select(next,[&](const auto& d){application.apply_user_profile(d);});check(events(sink->copy(),core::EventKind::Keyboard,72,true)==1&&events(sink->copy(),core::EventKind::Keyboard,72,false)==0,"same target replacement no fake click");
    auto invalid=base();obj(obj(bindings(invalid)[0])["source"])["channel"]=number("42");rejects([&]{service.select(doc(invalid),[&](const auto& d){application.apply_user_profile(d);});},"capability mismatch retains valid config");check(service.current()->json()==next.json(),"invalid replacement retains selected document");
    r[8]=8;emit();check(events(sink->copy(),core::EventKind::Keyboard,72,false)==1,"valid mapping unchanged after rejection");
    r[8]=0x28;emit();auto disabled=base();obj(bindings(disabled)[0])["enabled"]={false};auto off=doc(disabled);service.select(off,[&](const auto& d){application.apply_user_profile(d);});check(events(sink->copy(),core::EventKind::Keyboard,72,false)==2,"disabled replacement releases old key");
    service.select(next,[&](const auto& d){application.apply_user_profile(d);});check(events(sink->copy(),core::EventKind::Keyboard,72,true)==3,"re-enable uses existing current input state");
    t->end();check(application.session().synchronize()==output::Status::Ok&&application.session().shutdown()==output::Status::Ok,"disconnect/final release clean");check(events(sink->copy(),core::EventKind::Keyboard,72,false)==3,"disconnect releases reenabled held key");
}
void high_channels_and_shared_ownership() {
    auto j=base();auto all=bindings(j);auto& b=bindings(j);b={all[0],all[1],all[6],all[14]};obj(obj(b[0])["source"])["channel"]=number("42");obj(obj(b[1])["source"])["channel"]=number("0");obj(obj(b[1])["target"])["code"]=number("32");obj(obj(b[2])["source"])["channel"]=number("2");obj(obj(b[3])["source"])["channel"]=number("9");auto d=doc(j);d.validate_capabilities({43,10,3});
    Clock clock;input::GenericHidDriver driver;input::ProtocolRegistry registry;registry.add(driver);auto desc=description();auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);app::ValidationRequest request;request.basic_controls=true;request.input_authorized=true;request.user_profile=std::make_shared<config::ProfileDocument>(d);
    request.mode=app::ValidationMode::Desktop;request.basic_desktop_authorized=true;
    check(app.start(request,[&]{return std::vector{endpoint(t,clock,&desc)};},[&]{return sink;})==output::Status::Ok,"Generic high channels production session");
    unsigned seq{};auto raw=report();
    auto send=[&]{++seq;t->emit(raw,(100+seq*10)*ms,seq);check(app.session().synchronize()==output::Status::Ok,"Generic/Runtime/Core high frame delivered");};
    send();raw=report(true);send();raw[0]=1;send();raw=report(false);raw[0]=1;send();check(events(sink->copy(),core::EventKind::Keyboard,32,false)==0,"shared source ownership preserved");raw=report(false,32767,0);send();send();check(events(sink->copy(),core::EventKind::Keyboard,32,false)==1&&events(sink->copy(),core::EventKind::Keyboard,87,true)==1,"high numbered release and hat");check(app.session().shutdown()==output::Status::Ok,"shutdown releases high controls");
}
void incompatible_initial_profile() {
    auto j=base();obj(obj(bindings(j)[0])["source"])["channel"]=number("42");auto d=doc(j);
    Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);auto t=std::make_shared<Transport>();app::ValidationApp app(registry,clock);
    app::ValidationRequest request;request.input_authorized=true;request.basic_controls=true;request.user_profile=std::make_shared<config::ProfileDocument>(d);
    check(app.start(request,[&]{return std::vector{dse::endpoint(t,clock)};})==output::Status::Ok,"capability validation waits for actual decoded capability, not guessed HID metadata");
    auto raw=dse::bytes(dse::capture[0].hex);t->emit(raw,100*ms,1);
    check(app.session().synchronize()==output::Status::Unsupported && app.session().stats().core_frames==0 && app.session().output_stats().accepted==0,"incompatible initial profile rejected before mapping/output");
    check(app.session().shutdown()==output::Status::Unsupported,"initial capability failure not reported successful");
}
void hid_document_formal_app_path() {
    auto j=base();auto first=bindings(j).front();bindings(j)={first};
    auto& source=obj(obj(bindings(j)[0])["source"]);
    source.erase("channel");
    source["hid"]=config::json::parse(R"({"usage_page":9,"usage":1,"report_id":1,"occurrence":0,"collection_path":[{"usage_page":1,"usage":5,"instance":0}]})");
    auto document=doc(j);
    check(document.plan().configuration().bindings.size()==1 &&
          document.plan().configuration().bindings[0].source.hid &&
          document.plan().configuration().bindings[0].source.hid->usage_page==9,
          "HID field selector compiled from user document");
    auto invalid=j;obj(obj(bindings(invalid)[0])["source"])["channel"]=number("0");
    rejects([&]{doc(invalid);},"HID identity and legacy channel cannot conflict");
    Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::ValidationApp application(registry,clock);
    app::ValidationRequest request;request.basic_controls=true;request.input_authorized=true;
    request.user_profile=std::make_shared<config::ProfileDocument>(document);
    request.mode=app::ValidationMode::Desktop;request.basic_desktop_authorized=true;
    check(application.start(request,[&]{return std::vector{dse::endpoint(t,clock)};},[&]{return sink;})==output::Status::Ok,
          "user HID document starts formal DSE App session");
    auto raw=dse::bytes(dse::capture[0].hex);raw[8]=8;
    t->emit(raw,100*ms,1);check(application.session().synchronize()==output::Status::Ok,"HID idle frame");
    raw[8]=0x28;t->emit(raw,101*ms,2);
    check(application.session().synchronize()==output::Status::Ok,"HID press frame");
    raw[8]=8;t->emit(raw,102*ms,3);
    check(application.session().synchronize()==output::Status::Ok,"HID release frame");
    check(events(sink->copy(),core::EventKind::Keyboard,32,true)==1 &&
          events(sink->copy(),core::EventKind::Keyboard,32,false)==1,
          "user HID selector produces one actual press/release through App/Core/Output");
    check(application.session().shutdown()==output::Status::Ok,"HID document session clean close");
}
void generic_hid_document_formal_app_path() {
    auto j=base();auto first=bindings(j).front();bindings(j)={first};
    auto& source=obj(obj(bindings(j)[0])["source"]);source.erase("channel");
    source["hid"]=config::json::parse(R"({"usage_page":9,"usage":1,"report_id":1,"occurrence":0,"collection_path":[{"usage_page":1,"usage":4,"instance":0}]})");
    const auto document=doc(j);
    const std::vector<std::uint8_t> descriptor{
        0x05,0x01,0x09,0x04,0xa1,0x01,0x85,0x01,
        0x05,0x09,0x09,0x01,0x15,0x00,0x25,0x01,
        0x75,0x01,0x95,0x01,0x81,0x02,
        0x75,0x07,0x95,0x01,0x81,0x03,0xc0};
    input::GenericHidLayout layout;
    check(input::GenericHidLayout::parse(descriptor,layout),"actual Generic HID descriptor parses");
    auto description=layout.description();
    Clock clock;input::GenericHidDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::ValidationApp application(registry,clock);
    app::ValidationRequest request;request.basic_controls=true;request.input_authorized=true;
    request.user_profile=std::make_shared<config::ProfileDocument>(document);
    request.mode=app::ValidationMode::Desktop;request.basic_desktop_authorized=true;
    auto device=endpoint(t,clock,&description);device.candidate.device.identity.usage=4;
    check(application.start(request,[&]{return std::vector{device};},[&]{return sink;})==output::Status::Ok,
          "Generic HID and DSE use same user HID document/App/Core entry");
    t->emit(std::array<std::uint8_t,2>{1,0},100*ms,1);
    t->emit(std::array<std::uint8_t,2>{1,1},101*ms,2);
    t->emit(std::array<std::uint8_t,2>{1,0},102*ms,3);
    check(application.session().synchronize()==output::Status::Ok &&
          events(sink->copy(),core::EventKind::Keyboard,32,true)==1 &&
          events(sink->copy(),core::EventKind::Keyboard,32,false)==1,
          "Generic descriptor field produces one press/release through formal App");
    check(application.session().shutdown()==output::Status::Ok,"Generic HID document session clean close");
}
void independent_target_composition_document() {
    auto json=base();auto& controls=obj(obj(json).at("basic_controls"));
    auto& entries=array(controls.at("bindings"));entries.resize(1);
    auto& entry=obj(entries[0]);
    auto& source=obj(entry.at("source"));source["kind"]={std::string("axis")};source["channel"]=number("0");
    auto& target=obj(entry.at("target"));target["kind"]={std::string("gamepad_axis")};target["code"]=number("0");
    controls["axis_compositions"]=config::json::parse(R"([{"strategy":"vector_sum_radial_clamp","x":{"kind":"gamepad_axis","code":0},"y":{"kind":"gamepad_axis","code":1}}])");
    const auto document=doc(json);
    check(!document.plan().configuration().bindings[0].gyro &&
          document.plan().configuration().axis_compositions.size()==1,
          "independent JSON target policy must compile without Simple Gyro");
    core::CoreProcessor processor(document.plan());
    input::UnifiedPhysicalInputFrame first;first.valid=true;first.identity={1,1,1,1,5,0,input::Bus::Usb};
    first.capabilities.axis_count=1;first.axes={20000};first.sequence=1;first.timestamp_ns=ms;
    processor.process(first,1);
    auto second=first;second.identity.vendor_id=2;second.axes={20000};second.sequence=2;second.timestamp_ns=2*ms;
    const auto combined=processor.process(second,2);
    check(combined.axes.size()==2 && combined.axes[0]==32767 && combined.axes[1]==0,
          "JSON target policy must sum and radially clamp two physical sources");
    second.axes={0};second.sequence=3;second.timestamp_ns=3*ms;
    check(processor.process(second,2).axes[0]==20000,"one source zero must preserve the other");
    processor.disconnect({first.identity,1});
    check(processor.disconnect({second.identity,2}).axes[0]==0,"last source disconnect must neutralize target");
}
void laser_pointer_documents() {
    const auto directory=std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles";
    for(const auto& name:{"gyro-test-quaternion-laser-mouse-dse-usb-template.json",
                           "gyro-test-quaternion-laser-joystick-dse-usb-template.json",
                           "gyro-test-quaternion-laser-mouse-dse-usb.json",
                           "gyro-test-quaternion-laser-joystick-dse-usb.json"}) {
        check(config::ProfileDocument::load(directory/name).plan().configuration().quaternion_motions.size()==1,
              "legacy Laser Pointer verification metadata is not a production gate");
        std::ifstream file(directory/name);
        check(bool(file),"Laser Pointer template must exist");
        std::string source((std::istreambuf_iterator<char>(file)),{});
        auto json=config::json::parse(source);
        auto document=doc(json);
        const auto& config=document.plan().configuration().quaternion_motions.at(0);
        check(config.laser_pointer.has_value(),"Laser Pointer survives Profile compile");
        check(config.laser_pointer->horizontal_sign==1 && config.laser_pointer->vertical_sign==-1,
              "standard forward-ray projection uses target screen vertical sign");
        const auto requirements=core::target_requirement_frame(document.plan());
        if(config.laser_pointer->target==core::quaternion_motion::Config::LaserConfig::Target::Joystick) {
            check(requirements.hid_fields.size()==2 && requirements.axes.empty(),
                  "Laser Pointer joystick requires only addressed HID fields");
            check(config.joystick_mapping.has_value() && config.joystick_mapping->inner_radius==0 &&
                  config.laser_pointer->stick_full_scale_rad==0,
                  "Laser joystick requires explicit speed-to-stick mapping, not absolute pose radius");
            auto legacy_radius=json;
            auto& legacy_motion=obj(array(obj(obj(legacy_radius).at("basic_controls")).at("quaternion_motions"))[0]);
            obj(legacy_motion.at("joystick_mapping"))["inner_radius"]=number("0.1");
            rejects([&]{doc(legacy_radius);},"Laser joystick rejects a legacy starting radius explicitly");
        } else check(!requirements.events.empty() && requirements.hid_fields.empty(),
                   "Laser Pointer mouse requires Desktop event only");
        auto invalid=json;
        obj(obj(array(obj(obj(invalid).at("basic_controls")).at("quaternion_motions"))[0]).at("laser_pointer"))["horizontal_sign"]=number("0");
        rejects([&]{doc(invalid);},"invalid Laser Pointer axis sign rejected");
        auto misplaced=json;
        auto& motion=obj(array(obj(obj(misplaced).at("basic_controls")).at("quaternion_motions"))[0]);
        config::json::Value::Object rotation{{"w",number("0")},{"x",number("0")},
                                              {"y",number("1")},{"z",number("0")}};
        motion["sensor_to_body"]={rotation};
        rejects([&]{doc(misplaced);},"device-fixed axis rotation rejected in production Profile");
    }
}
void posture_document(){
    auto j=base();auto& bs=bindings(j);bs.resize(1);auto& b=obj(bs[0]);
    b["source"]=config::json::parse(R"({"kind":"gyro","channel":0})");
    b["target"]=config::json::parse(R"({"kind":"keyboard","code":87})");
    b["processing"]={nullptr};b["axis_digital"]={nullptr};b["axis_motion"]={nullptr};
    b["gyro"]=config::json::parse(R"({"posture":{"direction":"pitch_up","hold":false,"value":12345}})");
    auto parsed=doc(j);const auto& p=*parsed.plan().configuration().bindings[0].gyro->posture;
    check(!p.hold && p.direction==0 && p.threshold_deg==20 && p.hysteresis_deg==5 && p.value==12345,"posture parser/defaults");
    auto bad=j;obj(obj(bindings(bad)[0]).at("gyro"))["filter"]=config::json::parse(R"({"mode":"raw"})");
    rejects([&]{doc(bad);},"posture rejects 2D filter settings");
    bad=j;obj(obj(obj(bindings(bad)[0]).at("gyro")).at("posture"))["hysteresis_deg"]=number("91");
    rejects([&]{doc(bad);},"posture rejects invalid hysteresis");
    bad=j;obj(obj(obj(bindings(bad)[0]).at("gyro")).at("posture"))["direction"]={std::string("pitch_side")};
    rejects([&]{doc(bad);},"posture rejects unknown direction");
}

}
int main(){try{posture_document();document_and_store();quaternion_motion_document();gyro_target_document();editable_gyro_test_profiles();dse_full_app_custom_profile();high_channels_and_shared_ownership();incompatible_initial_profile();hid_document_formal_app_path();generic_hid_document_formal_app_path();independent_target_composition_document();laser_pointer_documents();std::cout<<"Profile document/service + actual DSE/Generic App/Core/Output fixture PASS; hardware NOT RUN\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
