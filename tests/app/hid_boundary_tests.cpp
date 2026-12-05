#include "app/validation.h"
#include "input/hid_report_decoder.h"
#include "fixtures.h"
#include "dse_capture_fixture.h"
#include "app/profile_input_validation.h"
#include "input/input_description.h"
#include "input/standard_input_session.h"
#include "input/translator.h"
#include <iostream>
using namespace mapper;
void touch_application(){
 for(bool finger:{false,true}){
    std::vector<std::uint8_t> d{5,0x0d,9,5,0xa1,1};
    if(finger)d.insert(d.end(),{9,0x22,0xa1,2});
    const std::vector<std::uint8_t> fields{9,0x42,0x15,0,0x25,1,0x75,8,0x95,1,0x81,2,
        5,1,9,0x30,0x25,100,0x81,2,9,0x31,0x81,2};
    d.insert(d.end(),fields.begin(),fields.end());if(finger)d.push_back(0xc0);d.push_back(0xc0);
    input::GenericHidLayout layout;app::test::check(input::GenericHidLayout::parse(d,layout),"parse");
    auto description=layout.description();input::HidReportDecoder decoder;
    app::test::check(decoder.configure(d)&&decoder.decode(std::array<std::uint8_t,3>{1,25,75},1000,1),"decode");
    app::test::check(decoder.frame().touch.size()==1&&decoder.frame().touch[0].x==.25f,"touch normalized");
    input::GenericHidDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    app::test::Clock clock;auto transport=std::make_shared<app::test::Transport>();
    auto sink=std::make_shared<app::test::Sink>();app::ValidationApp application(registry,clock);
    app::ValidationRequest request;request.mode=app::ValidationMode::Desktop;
    request.policy=app::SessionPolicy::BasicServe;request.input_authorized=true;
    request.input_initialization_authorized=true;request.basic_controls=true;request.basic_desktop_authorized=true;
    request.user_profile=std::make_shared<config::ProfileDocument>(config::ProfileDocument::parse(R"({"schema_version": 1, "id": "audit", "name": "audit", "basic_controls": {"layers": [], "bindings": [{"id": 1, "enabled": true, "priority": 0, "source": {"kind": "touch_region", "zone": "left"}, "target": {"kind": "keyboard", "code": 32}, "condition": {"mode": "direct", "threshold_ns": 250000000, "layer": null, "chord_buttons": []}, "processing": null, "axis_digital": null, "axis_motion": null}]}, "extensions": {}})"));
    input::ProtocolCandidate candidate;candidate.device.identity.usage_page=0x0d;candidate.device.identity.usage=5;
    candidate.hid_description=&description;
    const auto status=application.start(request,[&]{return std::vector{app::InputEndpoint{1,transport,&clock,candidate,{}}};},[&]{return sink;});
    std::cout<<"finger="<<finger<<" decoded_touch=1 start_ok="<<(status==output::Status::Ok)<<" status="<<int(status)<<'\n';
    app::test::check(status==output::Status::Ok,"standard touch preflight");
    unsigned seq=0;
    for(std::uint8_t pressed:{0,1,0}) {
        ++seq;
        transport->emit(std::array<std::uint8_t,3>{pressed,25,75},(100+seq)*app::test::ms,seq);
        app::test::check(application.session().synchronize()==output::Status::Ok,"touch delivery");
    }
    unsigned down=0,up=0;
    for(const auto& delivery:sink->copy())for(const auto& event:delivery.frame.events)
        if(event.kind==core::EventKind::Keyboard && event.code==32)(event.pressed?down:up)++;
    app::test::check(down==1 && up==1,"root/child touch map to real press and release");
    application.session().shutdown();
 }
}

void descriptor_and_lifecycle() {
    using namespace app::test;
    Clock clock;Transport transport;transport.has_calibration=true;
    transport.calibration=dse::bytes(dse::calibration_hex);
    input::protocols::Ps5DseDriver driver;input::GenericHidDriver generic;
    input::ProtocolRegistry registry;registry.add(driver);registry.add(generic);
    auto candidate=dse::endpoint({},clock).candidate;
    const auto bytes=freehid::describe_input(registry,candidate);
    check(bytes && !transport.opened && !transport.feature_reads,"describe must not open hardware");
    const auto static_hid=input::inspect_input(registry,candidate);
    check(static_hid.hid && static_hid.capabilities.gyro && static_hid.capabilities.touch_contacts==2,"standard capabilities");
    input::StandardInputSession session(transport,clock,registry);
    unsigned reports=0;input::UnifiedPhysicalInputFrame received;
    const auto sink=[&](const auto& f){++reports;received=f;};
    check(session.open(candidate,sink,{},[&](const freehid::Report& report,const auto&){
        check(*bytes==*report.descriptor,"static/live descriptors diverged");
    }),"private session");
    check(!session.open(candidate,sink),"double open must fail");
    transport.emit(dse::bytes(dse::capture[0].hex),dse::capture[0].arrival,1);
    check(reports==1 && received.capabilities.gyro && received.hid_description,"private standard ingress");
    session.close();check(session.accepted_reports()==1,"close preserves diagnostics");
    auto desc=app::test::description();candidate=app::test::endpoint({},clock,&desc).candidate;
    check(!freehid::describe_input(registry,candidate),"native standard device must bypass translator");
    check(session.open(candidate,sink),"closed session reopens native HID");
    transport.emit(app::test::report(true),100*ms,1);
    check(reports==2 && received.buttons[42] && !received.capabilities.gyro,"reopen resets descriptor and clocks");
    check(session.accepted_reports()==1 && session.ingress_failures()==0,"reopen resets counters");
    session.close();transport.reject_open=true;
    check(!session.open(candidate,sink),"transport failure");
    transport.reject_open=false;check(session.open(candidate,sink),"failed open can retry");session.close();
}
void reference_validation() {
    using namespace app::test;
    auto desc=std::make_shared<input::HidInputDescription>(description());
    core::BasicProfile profile;auto b=binding(1,core::SourceKind::Button,0,core::TargetKind::Keyboard,32);
    core::HidFieldSelector absent;absent.usage_page=9;absent.usage=999;
    core::SourceReference missing;missing.hid=absent;
    b.button_behavior.emplace();b.button_behavior->chord.push_back(missing);profile.bindings={b};
    check(app::profile_input_error(profile,{},desc)!=nullptr,"missing chord member");
    profile.bindings[0].button_behavior.reset();profile.bindings[0].stick_processing.emplace();
    profile.bindings[0].stick_processing->other_axis=missing;
    check(app::profile_input_error(profile,{},desc)!=nullptr,"missing second stick axis");
    profile.bindings.clear();profile.layers.push_back({1,missing});
    check(app::profile_input_error(profile,{},desc)!=nullptr,"missing layer button");
    profile.layers.clear();profile.gyro_clutch.emplace();profile.gyro_clutch->source=missing;
    check(app::profile_input_error(profile,{},desc)!=nullptr,"missing clutch");
    app::ValidationObservation observation;observation.require_controls(profile);
    input::UnifiedPhysicalInputFrame f;f.hid_description=desc;f.valid=true;
    check(!observation.accept_frame(1,f),"initialized descriptor must reject deferred missing reference");
    profile.gyro_clutch.reset();observation.require_controls(profile);
    check(observation.accept_frame(1,f),"profile change invalidates validation cache");
    profile.gyro_clutch.emplace();profile.gyro_clutch->source=missing;
    check(!observation.profile_inputs_available(profile),"reject invalid replacement before touching running profile");
    profile.gyro_clutch.reset();
    auto disabled=binding(2,core::SourceKind::Button,999,core::TargetKind::Keyboard,32);disabled.enabled=false;
    profile.bindings={disabled};observation.require_controls(profile);
    check(observation.accept_frame(1,f),"disabled mappings cannot demand absent controls");
    profile.bindings.clear();
    desc=std::make_shared<input::HidInputDescription>();
    desc->collections={{0x0d,5,UINT16_MAX,0,1},{0x0d,0x22,0,0,2},{0x0d,0x22,0,1,2}};
    input::HidInputField tip;tip.usage_page=0x0d;tip.usage=0x42;tip.link_collection=1;tip.logical_max=1;
    input::HidInputField x;x.usage_page=1;x.usage=0x30;x.link_collection=2;x.logical_max=100;
    auto y=x;y.usage=0x31;desc->fields={tip,x,y};
    b=binding(1,core::SourceKind::TouchRegion,0,core::TargetKind::Keyboard,32);b.source.touch_zone=core::TouchZone::Left;
    profile.bindings={b};check(app::profile_input_error(profile,{},desc)!=nullptr,"different contacts cannot be combined");
    desc->fields[1].link_collection=1;check(!app::profile_input_error(profile,{},desc),"same contact X is sufficient for zone");
    b.touch_action.emplace();profile.bindings={b};check(app::profile_input_error(profile,{},desc)!=nullptr,"touch action requires same-contact Y");
}
int main(){try{touch_application();descriptor_and_lifecycle();reference_validation();
    std::cout<<"Standard HID discovery, preflight, live validation and reopen passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
