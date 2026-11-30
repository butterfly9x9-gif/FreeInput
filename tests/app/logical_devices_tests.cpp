#include "fixtures.h"
#include "input/logical_devices.h"
#include "app/validation.h"
#include "config/profile_document.h"
#include "dse_capture_fixture.h"
#include <iostream>
using namespace mapper;
using namespace mapper::app::test;
namespace {
template<class F> void rejects(F f) {bool failed=false;try{f();}catch(const std::invalid_argument&){failed=true;}check(failed,"selection must fail closed");}
void grouping_and_selection() {
    input::GenericHidDriver generic;input::protocols::Ps5DseDriver ps5;
    input::ProtocolRegistry registry;registry.add(generic);registry.add(ps5);
    auto layout=description();Clock clock;
    auto endpoint_a=endpoint(std::make_shared<Transport>(),clock,&layout);
    auto p=endpoint_a.candidate;
    auto auxiliary=p;auxiliary.device.identity.usage=2;
    std::vector<input::IdentifiedInterface> records{{auxiliary,"physical-A"},{p,"physical-A"}};
    auto devices=input::logical_devices(records,registry);
    check(devices.size()==1 && devices[0].interfaces.size()==2 && devices[0].primary==1,"related interfaces one logical controller");
    check(input::select_logical_device(devices)==0,"unique automatic selection");
    records.push_back({p,"physical-B"});devices=input::logical_devices(records,registry);
    check(devices.size()==2,"identical VID/PID distinct physical instances");
    rejects([&]{input::select_logical_device(devices);});
    check(input::select_logical_device(devices,std::string("physical-B"))==1,"explicit logical identity selection");
    rejects([&]{input::select_logical_device(devices,std::string("absent"));});
    std::swap(records[0],records[2]);devices=input::logical_devices(records,registry);
    auto chosen=input::select_logical_device(devices,std::string("physical-A"));
    check(records[*devices[chosen].primary].physical_id=="physical-A","reordered enumeration identity stable");
    records={{p,"physical-A"},{p,"physical-A"}};devices=input::logical_devices(records,registry);
    check(!devices[0].primary,"two equal input interfaces not guessed");rejects([&]{input::select_logical_device(devices);});
    records={{p,{}}};devices=input::logical_devices(records,registry);
    check(devices[0].rejection=="PHYSICAL_ID_UNAVAILABLE","missing physical metadata rejected");
    records={{auxiliary,"unsupported"}};devices=input::logical_devices(records,registry);
    check(devices[0].rejection=="NO_SUPPORTED_PROTOCOL","unsupported usage not chosen");
    p.device.identity={0x054c,0x0df2,1,1,5,0,input::Bus::Usb};
    auto secondary=p;secondary.device.identity.product_id=0x1234;
    records={{p,"dse"}};devices=input::logical_devices(records,registry);
    check(devices[0].driver_id==ps5.id(),"Registry protocol priority not App model table");
    records.push_back({secondary,"dse"});devices=input::logical_devices(records,registry);
    check(!devices[0].primary,"inconsistent physical group identity rejected");
}
void selected_runtime_lifecycle() {
    Clock clock;input::GenericHidDriver generic;input::ProtocolRegistry registry;registry.add(generic);
    auto layout=description();
    // Use high numbered generic fixture binding, same compiler/config API.
    core::BasicProfile profile;profile.bindings={binding(1,core::SourceKind::Button,42,core::TargetKind::Keyboard,70)};
    for(unsigned pass=0;pass<3;++pass) {
        auto t=std::make_shared<Transport>();auto e=endpoint(t,clock,&layout,pass+1);
        const auto devices=input::logical_devices({{e.candidate,"physical-reconnected"}},registry);
        check(input::select_logical_device(devices,std::string("physical-reconnected"))==0,"reconnect revalidates identity/registry");
        auto sink=std::make_shared<Sink>();app::Orchestrator session(registry,clock);
        check(session.start(profile,{{{1,output::all_families,sink}}},{e})==output::Status::Ok,"selected input uses existing Core/runtime");
        t->emit(report(true),ms,1);check(session.synchronize()==output::Status::Ok,"ordered source frame delivered");
        check(sink->copy().back().frame.events[0].pressed,"configured key held");
        if(pass==0) {t->end();check(session.synchronize()==output::Status::Ok,"disconnect release");check(!sink->copy().back().frame.events[0].pressed,"disconnect releases own key");}
        if(pass==1) {check(session.replace_profile(profile)==output::Status::Ok,"same profile reapplication");check(session.synchronize()==output::Status::Ok,"replacement synchronized");check(sink->copy().back().frame.events.empty(),"no duplicate press");}
        check(session.shutdown()==output::Status::Ok,"normal owned shutdown");
        check(session.stats().final_release_delivered && !t->opened && !t->reading,"reader closed and final release delivered");
    }
}
void dse_selected_profile_reconnect() {
    Clock clock;input::protocols::Ps5DseDriver ps5;input::GenericHidDriver generic;
    input::ProtocolRegistry registry;registry.add(generic);registry.add(ps5);
    auto document=config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json");
    for(unsigned pass=0;pass<2;++pass) {
        auto t=std::make_shared<Transport>();t->has_calibration=true;t->calibration=dse::bytes(dse::calibration_hex);
        auto e=dse::endpoint(t,clock,pass+1);auto sink=std::make_shared<Sink>();
        app::ValidationApp application(registry,clock);app::ValidationRequest request;
        request.input_authorized=true;request.basic_controls=true;request.mode=app::ValidationMode::Desktop;
        request.basic_desktop_authorized=true;request.user_profile=std::make_shared<config::ProfileDocument>(document);
        check(application.start(request,[&] {
            auto devices=input::logical_devices({{e.candidate,"physical-DSE"}},registry);
            check(input::select_logical_device(devices,pass?std::optional<std::string>("physical-DSE"):std::nullopt)==0,"DSE logical selection on initial/reconnected session");
            return std::vector{e};
        },[&]{return sink;})==output::Status::Ok,"DSE file profile formal App startup");
        auto raw=dse::bytes(dse::capture[0].hex);raw[1]=raw[2]=raw[3]=raw[4]=128;raw[5]=raw[6]=0;raw[8]=8;raw[9]=raw[10]=0;
        t->emit(raw,100*ms,1);check(application.session().synchronize()==output::Status::Ok,"reconnect neutral frame");
        check(sink->copy().back().frame.events.empty(),"no inherited pressed state on reconnect");
        raw[8]=0x28;dse::put_tick(raw,30000);t->emit(raw,110*ms,2);
        check(application.session().synchronize()==output::Status::Ok,"DSE profile output synchronized");
        check(sink->copy().back().frame.events[0].code==32 && sink->copy().back().frame.events[0].pressed,"selected Profile keyboard target applied");
        application.apply_user_profile(document);
        check(sink->copy().back().frame.events.empty(),"same Profile no duplicate press");
        if(!pass){t->end();check(application.session().synchronize()==output::Status::Ok,"DSE disconnect ownership release");}
        application.stop_desktop_motion();check(application.session().shutdown()==output::Status::Ok,"DSE controlled stop releases");
        bool released=false;for(const auto& delivery:sink->copy())for(const auto& event:delivery.frame.events)
            if(event.kind==core::EventKind::Keyboard && event.code==32 && !event.pressed)released=true;
        check(released && t->feature_reads==1 && !t->opened && !t->reading,"owned release, one calibration, no lingering reader");
    }
}
}
int main(){try{grouping_and_selection();selected_runtime_lifecycle();dse_selected_profile_reconnect();std::cout<<"logical_devices PASS\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
