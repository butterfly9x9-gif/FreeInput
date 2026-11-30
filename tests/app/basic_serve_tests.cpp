#include "fixtures.h"
#include "app/validation.h"
#include "app/session_control.h"
#include "config/json.h"
#include <atomic>
#include <iostream>
#include <sstream>
using namespace mapper;
using namespace mapper::app::test;
namespace {
using Time=std::chrono::steady_clock::time_point;
config::ProfileDocument profile() {
    auto d=config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json");
    auto j=config::json::parse(d.json());
    auto& basic=std::get<config::json::Value::Object>(std::get<config::json::Value::Object>(j.data).at("basic_controls").data);
    auto& bindings=std::get<config::json::Value::Array>(basic.at("bindings").data);
    auto& motion=std::get<config::json::Value::Object>(bindings[14].data);
    std::get<config::json::Value::Object>(motion.at("source").data)["channel"]={config::json::Number{"9"}};
    std::get<config::json::Value::Object>(motion.at("axis_motion").data)["counts_per_second"]={config::json::Number{"200"}};
    std::get<config::json::Value::Object>(std::get<config::json::Value::Object>(bindings[1].data).at("target").data)["code"]={config::json::Number{"32"}};
    return config::ProfileDocument::parse(config::json::write(j));
}
struct Rig {
    Clock clock;input::GenericHidDriver driver;input::ProtocolRegistry registry;
    input::HidInputDescription layout=description();std::shared_ptr<Transport> transport=std::make_shared<Transport>();
    std::shared_ptr<Sink> sink=std::make_shared<Sink>();std::unique_ptr<app::ValidationApp> application;
    std::atomic<std::uint64_t> time{};std::uint64_t sequence{};
    config::ProfileDocument document=profile();
    explicit Rig(app::SessionPolicy policy=app::SessionPolicy::BasicServe) {
        registry.add(driver);application=std::make_unique<app::ValidationApp>(registry,clock);
        app::ValidationRequest request;request.mode=app::ValidationMode::Desktop;request.input_authorized=true;
        request.basic_controls=true;request.basic_desktop_authorized=true;request.policy=policy;
        request.user_profile=std::make_shared<config::ProfileDocument>(document);request.desktop_duration_ms=policy==app::SessionPolicy::BasicServe?0:1000;
        request.safety_clock=[this]{return Time(std::chrono::nanoseconds(time.load()));};
        check(application->start(request,[&]{return std::vector{endpoint(transport,clock,&layout)};},[&]{return sink;})==output::Status::Ok,"same formal App session startup");
    }
    output::Status emit(std::uint64_t at,bool held=false,std::int16_t axis=0,unsigned bits=0) {
        time=at;auto bytes=report(false,axis);bytes[0]=static_cast<std::uint8_t>((held?1:0)|bits);
        transport->emit(bytes,at,++sequence);return application->session().synchronize();
    }
    output::Status stop() {application->stop_desktop_motion();return application->session().shutdown();}
};
void long_session_and_reload() {
    Rig r;check(!app::session_deadline(app::SessionPolicy::BasicServe,Time{},0),"serve supervisor has no deadline");
    check(r.emit(0,false,32767)==output::Status::Ok,"first motion sample initializes only");
    for(unsigned i=1;i<=6001;++i)check(r.emit(i*10*ms,i%2,32767)==output::Status::Ok,"continuous source-driven delivery past old limits");
    const auto stats=r.application->observation()->motion_statistics();
    check(stats.net_x==12002 && stats.absolute_x==12002 && stats.nonzero_events==6001,"200 counts/sec * 60.01 simulated seconds, exact residual output");
    unsigned down{},up{},motions{};
    for(const auto& delivery:r.sink->copy())for(const auto& event:delivery.frame.events) {
        if(event.kind==core::EventKind::MouseMotion)++motions;
        else if(event.kind==core::EventKind::Keyboard){if(event.pressed)++down;else ++up;}
    }
    check(motions==6001 && down==3001 && up==3000 && motions+down+up==12002,"all motion and digital edges exceed old event budget without loss");
    check(!r.application->desktop_stopped() && r.application->session().output_stats().accepted==r.application->session().output_stats().delivered,"no duration/counts/events stop or backlog");
    config::ProfileService service;service.select(r.document,[](const auto&){});
    const auto before=r.sink->copy().size();
    service.select(r.document,[&](const auto& d){r.application->apply_user_profile(d);});
    check(r.sink->copy().size()==before+1 && r.sink->copy().back().frame.events.empty(),"same held target reload no false click or sensor replay");
    bool rejected=false;try{service.select(config::ProfileDocument::parse("{}"),[&](const auto& d){r.application->apply_user_profile(d);});}catch(const std::exception&){rejected=true;}
    check(rejected && service.current()->json()==r.document.json() && !r.application->desktop_stopped(),"bad reload retains valid session/profile");
    auto unavailable=config::json::parse(r.document.json());
    auto& root=std::get<config::json::Value::Object>(unavailable.data);
    auto& controls=std::get<config::json::Value::Object>(root.at("basic_controls").data);
    auto& entries=std::get<config::json::Value::Array>(controls.at("bindings").data);
    auto& unavailable_target=std::get<config::json::Value::Object>(
        std::get<config::json::Value::Object>(entries[0].data).at("target").data);
    unavailable_target["kind"]={std::string("gamepad_button")};
    unavailable_target["code"]={config::json::Number{"0"}};
    const auto unavailable_document=config::ProfileDocument::parse(config::json::write(unavailable));
    rejected=false;
    try {service.select(unavailable_document,[&](const auto& d){r.application->apply_user_profile(d);});}
    catch(const std::exception&){rejected=true;}
    check(rejected && service.current()->json()==r.document.json() &&
          r.application->session().stats().failure==output::Status::Ok,
          "unopened virtual family must reject reload without changing session");
    auto replacement=r.document.json();const auto id=replacement.find("\"code\": 32");check(id!=std::string::npos,"serialized target found");replacement.replace(id,10,"\"code\": 70");
    auto next=config::ProfileDocument::parse(replacement);service.select(next,[&](const auto& d){r.application->apply_user_profile(d);});
    const auto switched=r.sink->copy().back().frame.events;
    check(switched.size()==2 && switched[0].code==32 && !switched[0].pressed && switched[1].code==70 && switched[1].pressed,"profile old target releases before new target presses");
    app::SessionControl control;
    check(app::session_command('Q',true,true)==app::SessionCommand::Quit,"serve Q control recognized");
    control.request(app::StopRequest::Quit);
    std::ostringstream log,errors;
    const auto closed=app::finish_session(*r.application,"QUIT_COMMAND",log);
    const auto code=app::session_exit_code(r.application->session().stats(),closed);
    check(app::complete_session_log(code,log,errors)==0 && control.requested()==app::StopRequest::Quit &&
        log.str().find("stop_reason=QUIT_COMMAND")!=std::string::npos && log.str().find("final_release=1 shutdown_status=0")!=std::string::npos &&
        log.str().find("session_summary_complete=1 application_exit_code=0")!=std::string::npos && errors.str().empty(),"Q normal close and complete success summary");
    check(closed==output::Status::Ok && r.application->session().stats().final_release_delivered && !r.transport->reading && !r.transport->opened,"Q owner stop releases and closes");
    const auto release=r.sink->copy().back().frame.events;check(release.size()==1 && release[0].code==70 && !release[0].pressed,"final held keyboard target released");
    std::cout<<"serve logical_time_seconds=60.01 motion_counts=12002 events=12002 hardware_rate_claim=NONE\n";
}
void ownership_and_failures() {
    {Rig r;r.emit(0,true);r.emit(ms,true,0,2);r.emit(2*ms,false,0,2);
     check(r.sink->copy().back().frame.events.empty(),"other binding still owns shared target");r.emit(3*ms);
     check(r.sink->copy().back().frame.events.size()==1 && !r.sink->copy().back().frame.events[0].pressed,"last owner releases");
     r.transport->end();check(r.application->session().synchronize()==output::Status::Ok && r.application->observation()->stopped(),"disconnect requests stop");check(r.stop()==output::Status::Ok,"disconnect close");}
    {Rig r;r.emit(0,true);r.transport->end(true);check(r.application->session().synchronize()==output::Status::Ok && r.application->observation()->stopped(),"read error stops and releases");check(r.stop()==output::Status::Ok && r.application->session().stats().input_errors==1,"successful cleanup distinct from failed input run");}
    {Rig r;r.emit(0,true);const std::array<std::uint8_t,1> malformed{0};r.transport->emit(malformed,ms,2);
     check(r.application->session().synchronize()==output::Status::Error,"decode failure fail-stops serve");check(r.stop()==output::Status::Error && r.application->session().stats().runtime_decode_failures==1,"decode failure not false success");}
    {Rig r;r.emit(0,true);r.sink->fail_submit=true;check(r.emit(ms)==output::Status::Error,"backend failure stops");check(r.stop()==output::Status::Error && !r.application->session().stats().final_release_delivered,"failed release not falsely confirmed");}
}
void policies() {
    auto document=profile();const auto& p=document.plan().configuration();
    auto run=[&](app::SessionPolicy policy){
        auto safety=std::make_shared<app::DesktopSafety>();safety->basic_policy=true;safety->policy=policy;
        Time now{};safety->clock=[&]{return now;};auto sink=std::make_shared<Sink>();
        auto guard=app::make_basic_desktop_guard(sink,safety,p,1000);check(guard->open()==output::Status::Ok,"guard open");
        output::Delivery d;d.frame.valid=true;d.frame.events={{core::EventKind::MouseMotion,0,false,1,0}};
        now=Time(std::chrono::seconds(31));check(guard->submit_delivery(d)==output::Status::Ok,"policy deadline handling");
        if(policy==app::SessionPolicy::ControlledTest)check(safety->stopped && safety->deadline_expired && sink->copy().back().frame.events.empty(),"test deadline still suppresses motion");
        else {check(!safety->deadline && !safety->stopped,"serve no finite deadline");d.frame.events[0].x=1001;check(guard->submit_delivery(d)==output::Status::Ok && safety->limit_hits==0,"serve permits configured Flick motion beyond controlled-test budget");}
        guard->close();
    };run(app::SessionPolicy::ControlledTest);run(app::SessionPolicy::BasicServe);
    for(bool motion:{false,true}) {
        auto safety=std::make_shared<app::DesktopSafety>();safety->basic_policy=true;safety->clock=[] {return Time{};};auto sink=std::make_shared<Sink>();auto guard=app::make_basic_desktop_guard(sink,safety,p,1000);guard->open();
        output::Delivery d;d.frame.valid=true;d.frame.events={motion?core::OutputEvent{core::EventKind::MouseMotion,0,false,1000,0}:core::OutputEvent{core::EventKind::Keyboard,32,true,0,0}};
        const unsigned allowed=motion?10:10000;for(unsigned i=0;i<allowed;++i)check(guard->submit_delivery(d)==output::Status::Ok,"controlled cumulative boundary allowed");
        check(guard->submit_delivery(d)==output::Status::Error && safety->limit_hits==1,"controlled cumulative budget preserved");guard->close();
    }
    {Rig r;r.emit(0,true);r.application->stop_desktop_motion();const auto accepted=r.sink->copy().size();
     check(r.emit(ms,true,32767)==output::Status::Ok && r.sink->copy().size()==accepted+1 && r.sink->copy().back().frame.events.empty(),"stop gate suppresses future motion/down");
     check(r.stop()==output::Status::Ok && !r.sink->copy().back().frame.events[0].pressed,"stop gate still permits owned release");}
}
int redirected_q_fixture() {
    Rig r;check(r.emit(0,true)==output::Status::Ok,"redirect fixture owned key setup");
    check(r.emit(31'000*ms,true)==output::Status::Ok && !r.application->desktop_stopped(),"serve beyond 30 simulated seconds");
    check(app::session_command('R',true,true)==app::SessionCommand::Reload,"R unchanged");
    r.application->apply_user_profile(r.document);
    check(app::session_command('q',true,true)==app::SessionCommand::Quit,"application Q received");
    app::SessionControl control;control.request(app::StopRequest::Quit);
    check(control.requested()==app::StopRequest::Quit,"stop request retained");
    const auto closed=app::finish_session(*r.application,"QUIT_COMMAND",std::cout);
    auto frames=r.sink->copy();check(!frames.back().frame.events.empty() && !frames.back().frame.events[0].pressed,"redirect fixture key release");
    return app::complete_session_log(app::session_exit_code(r.application->session().stats(),closed),std::cout,std::cerr);
}
void control_and_log_failure() {
    check(app::session_command('Q',false,true)==app::SessionCommand::None,"test mode Q behavior unchanged");
    check(app::session_command('R',true,true)==app::SessionCommand::Reload && app::session_command('R',true,false)==app::SessionCommand::None,"reload requires selected profile");
    app::SessionControl control;control.request(app::StopRequest::Interrupt);control.request(app::StopRequest::Quit);
    check(control.requested()==app::StopRequest::Interrupt,"handler-like stop request is idempotent first reason");
    Rig r;r.emit(0,true);std::ostringstream out,error;
    auto closed=app::finish_session(*r.application,"CTRL_C_OR_BREAK",out);
    check(app::complete_session_log(app::session_exit_code(r.application->session().stats(),closed),out,error)==0,"interrupt-equivalent normal shutdown");
    check(app::session_exit_code(r.application->session().stats(),closed,1,1)==4,"native ownership failure cannot return success");
    std::ostringstream broken;broken.setstate(std::ios::badbit);
    check(app::complete_session_log(0,broken,error)==5 && error.str().find("SESSION_LOG_WRITE_FAILED")!=std::string::npos,"log flush error explicit nonzero");
    Rig quiet;std::ostringstream quiet_log;
    const auto quiet_closed=app::finish_session(*quiet.application,"QUIT_COMMAND",quiet_log);
    check(app::session_exit_code(quiet.application->session().stats(),quiet_closed,0,0,false)==0 &&
          app::session_exit_code(quiet.application->session().stats(),quiet_closed)==4,
          "serve clean Q before first report is normal; run input-evidence requirement retained");
}
void stop_reason_deadlines() {
    using app::StopRequest;
    using app::DesktopStopState;
    const auto classify=[](StopRequest request, bool terminal, DesktopStopState desktop,
                           output::Status failure, bool elapsed) {
        return std::string(app::session_stop_reason(request,terminal,desktop,failure,elapsed));
    };
    check(classify(StopRequest::None,false,{true,true,false},output::Status::Ok,false)=="DURATION",
          "adapter deadline precedes supervisor deadline: normal duration, not error");
    check(classify(StopRequest::None,false,{},output::Status::Ok,true)=="DURATION",
          "Fake/supervisor-only deadline is normal duration");
    check(classify(StopRequest::None,false,{true,true,false},output::Status::Ok,true)=="DURATION",
          "coincident deadlines remain duration");
    check(classify(StopRequest::None,true,{true,true,false},output::Status::Ok,true)=="ERROR_OR_DISCONNECT",
          "real disconnect not hidden by deadline");
    check(classify(StopRequest::None,false,{true,true,false},output::Status::Error,true)=="ERROR_OR_DISCONNECT",
          "runtime/backend failure not hidden by deadline");
    check(classify(StopRequest::None,false,{true,true,true},output::Status::Ok,true)=="ERROR_OR_DISCONNECT",
          "desktop fault marker not hidden by deadline");
    check(classify(StopRequest::None,false,{true,false,false},output::Status::Ok,false)=="ERROR_OR_DISCONNECT",
          "unexplained gate closure is not duration");
    check(classify(StopRequest::Quit,false,{},output::Status::Ok,false)=="QUIT_COMMAND" &&
          classify(StopRequest::Interrupt,false,{},output::Status::Ok,false)=="CTRL_C_OR_BREAK",
          "serve user stop controls unchanged");
    check(classify(StopRequest::Quit,false,{},output::Status::Error,false)=="ERROR_OR_DISCONNECT",
          "user stop cannot hide observed backend fault");
    {
        auto safety=std::make_shared<app::DesktopSafety>();safety->basic_policy=true;
        Time now{};safety->clock=[&]{return now;};auto sink=std::make_shared<Sink>();
        auto guard=app::make_basic_desktop_guard(sink,safety,profile().plan().configuration(),1000);
        check(guard->open()==output::Status::Ok,"coincident fault guard open");
        sink->fail_submit=true;now=Time(std::chrono::seconds(1));
        output::Delivery release;release.frame.valid=true;
        release.frame.events={{core::EventKind::Keyboard,32,false,0,0}};
        check(guard->submit_delivery(release)==output::Status::Error && safety->deadline_expired && safety->faulted,
              "deadline still forwards release; backend failure recorded distinctly");
        check(classify(StopRequest::None,false,{safety->stopped.load(),safety->deadline_expired,safety->faulted},
                       output::Status::Ok,false)=="ERROR_OR_DISCONNECT",
              "real guard failure at deadline cannot become duration");
        guard->close();
    }
    Rig r(app::SessionPolicy::ControlledTest);
    check(r.emit(0,true,32767)==output::Status::Ok && r.emit(ms,true,32767)==output::Status::Ok,
          "formal timed App starts mapping before deadline");
    const auto before=r.application->observation()->motion_statistics().nonzero_events;
    check(r.emit(1000*ms,true,32767)==output::Status::Ok,"deadline gate consumes output without failing runtime");
    const auto stop=r.application->desktop_stop_state();
    check(stop.stopped && stop.deadline_expired && !stop.faulted &&
          r.application->observation()->motion_statistics().nonzero_events==before,
          "deadline closes gate with no new successful motion and no manufactured failure");
    const auto reason=app::session_stop_reason(StopRequest::None,r.application->observation()->stopped(),stop,
                                             r.application->session().stats().failure,false);
    std::ostringstream log,error;
    const auto closed=app::finish_session(*r.application,reason,log);
    check(app::complete_session_log(app::session_exit_code(r.application->session().stats(),closed),log,error)==0 &&
          log.str().find("stop_reason=DURATION")!=std::string::npos &&
          log.str().find("final_release=1 shutdown_status=0")!=std::string::npos,
          "timed App deadline first: successful shutdown with truthful DURATION summary");
    check(!r.sink->copy().back().frame.events.back().pressed,"held owned target released through existing shutdown");
}
}
int main(int argc,char** argv){try{if(argc==2 && std::string(argv[1])=="--q-stop-fixture")return redirected_q_fixture();long_session_and_reload();ownership_and_failures();policies();control_and_log_failure();stop_reason_deadlines();std::cout<<"Basic serve controlled integration PASS; hardware/SendInput NOT RUN\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
