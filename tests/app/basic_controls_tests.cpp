#include "fixtures.h"
#include "dse_capture_fixture.h"
#include "app/validation.h"
#include "app/basic_profile.h"
#include <iostream>
using namespace mapper;
using namespace app::test;
namespace {
unsigned events(const std::vector<output::Delivery>& ds,core::EventKind kind,unsigned code,bool pressed) {
    unsigned n{};for(const auto& d:ds) for(const auto& e:d.frame.events) if(e.kind==kind && e.code==code && e.pressed==pressed) ++n;return n;
}
void dse_formal_basic_path() {
    Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);
    app::ValidationRequest request{app::ValidationMode::Desktop,true,false};request.basic_controls=true;
    unsigned factories{};
    const auto discover=[&]{++factories;return std::vector{dse::endpoint(t,clock)};};
    check(app.start(request,discover,[&]{return sink;})==output::Status::Unsupported && !factories,"input-only cannot authorize basic desktop");
    request.desktop_authorized=true;
    check(app.start(request,discover,[&]{return sink;})==output::Status::Unsupported && !factories,"gyro authorization cannot authorize basic desktop");
    request.basic_desktop_authorized=true;
    check(app.start(request,discover,[&]{return sink;})==output::Status::Ok,"actual Basic App/Profile/Registry/Runtime/Core/Output path");
    auto r=dse::bytes(dse::capture[0].hex);r[1]=r[2]=r[3]=r[4]=128;r[5]=r[6]=0;r[8]=8;r[9]=r[10]=0;
    unsigned seq{};
    const auto emit=[&]{dse::put_tick(r,seq*3000);const auto time=(100+seq)*ms;++seq;t->emit(r,time,seq);check(app.session().synchronize()==output::Status::Ok,"ordered delivery");};
    emit();r[8]=0x28;emit();emit();r[8]=8;emit(); // Space press/held/release
    r[8]=0x18;emit();r[5]=255;emit();r[8]=8;emit(); // button2 releases while trigger remains
    check(events(sink->copy(),core::EventKind::MouseButton,1,true)==1 && events(sink->copy(),core::EventKind::MouseButton,1,false)==0,"button/trigger shared ownership");
    r[5]=0;emit();r[8]=1;emit(); // D-pad up+right
    r[1]=255;r[2]=0;emit();r[8]=8;emit(); // same W/D targets still held by stick
    r[1]=r[2]=128;emit();
    const auto ds=sink->copy();
    check(events(ds,core::EventKind::Keyboard,32,true)==1 && events(ds,core::EventKind::Keyboard,32,false)==1,"short press, no repeated down or lost up");
    check(events(ds,core::EventKind::MouseButton,1,true)==1 && events(ds,core::EventKind::MouseButton,1,false)==1,"trigger return releases");
    for(unsigned key:{87,68}) check(events(ds,core::EventKind::Keyboard,key,true)==1 && events(ds,core::EventKind::Keyboard,key,false)==1,"diagonal hat/stick ownership and centering");
    r[5]=140;emit();check(events(sink->copy(),core::EventKind::MouseButton,1,true)==1,"140/255 below explicit trigger threshold");
    r[5]=141;emit();r[5]=140;emit();r[5]=0;emit();
    check(events(sink->copy(),core::EventKind::MouseButton,1,true)==2 && events(sink->copy(),core::EventKind::MouseButton,1,false)==2,"141/255 above threshold then immediate release below");
    r[8]=0x88;emit();r[6]=255;emit();r[8]=8;emit();
    check(events(sink->copy(),core::EventKind::MouseButton,2,false)==0,"right button/trigger overlap remains pressed");
    r[6]=0;emit();check(events(sink->copy(),core::EventKind::MouseButton,2,true)==1 && events(sink->copy(),core::EventKind::MouseButton,2,false)==1,"right trigger and button release ownership");
    r[1]=0;r[2]=255;r[8]=5;emit();r[8]=8;emit();r[1]=r[2]=128;emit();
    for(unsigned key:{83,65}) check(events(sink->copy(),core::EventKind::Keyboard,key,true)==1 && events(sink->copy(),core::EventKind::Keyboard,key,false)==1,"opposite diagonal and recenter");
    r[8]=0x48;emit(); // E held
    check(app.session().replace_profile(core::BasicProfile{})==output::Status::Ok && app.session().synchronize()==output::Status::Ok,"atomic profile replacement");
    check(events(sink->copy(),core::EventKind::Keyboard,69,false)==1,"profile replacement releases E");
    check(app.session().replace_profile(app::basic_controls_profile())==output::Status::Ok && app.session().synchronize()==output::Status::Ok,"replacement reuses same Core with current held state");
    t->end();check(app.session().synchronize()==output::Status::Ok,"disconnect releases restored held E");
    check(events(sink->copy(),core::EventKind::Keyboard,69,true)==2 && events(sink->copy(),core::EventKind::Keyboard,69,false)==2,"no stuck key across profile switch/disconnect");
    const auto disconnected=app.session().stats();
    check(disconnected.core_disconnects==1 && disconnected.core_held_buttons_before_disconnect>=1 &&
          disconnected.core_disconnect_sources_removed==1 && disconnected.core_disconnect_release_edges>=1,
          "held physical source is erased and its configured digital target released by Core");
    check(app.session().shutdown()==output::Status::Ok && !t->reading && !t->opened && !t->feature_writes && !t->output_writes,"reader cleanup without Input writes");
    check(app.session().stats().core_shutdown_called && app.session().stats().core_sources_after_shutdown==0,
          "final Core input ownership has no remaining source");
    check(app.session().output_stats().coalesced==0 && app.session().output_stats().cancelled==0,"digital reports delivered once without coalescing");
}
void axis_math_and_lifecycle() {
    auto p=app::basic_controls_profile();core::CoreProcessor core(p);
    input::UnifiedPhysicalInputFrame f;f.valid=true;f.identity={1,2};f.capabilities.button_count=43;f.capabilities.axis_count=10;f.capabilities.hat_count=3;
    f.buttons.resize(43);f.axes.resize(10);f.hats.resize(3);f.axes[4]=f.axes[5]=-32768;
    unsigned seq{};double x{},y{};
    const auto run=[&](std::uint64_t time){f.sequence=++seq;f.timestamp_ns=time;auto o=core.process(f,1);for(const auto& e:o.events) if(e.kind==core::EventKind::MouseMotion){x+=e.x;y+=e.y;}return o;};
    f.axes[2]=32767;f.axes[3]=-32768;
    run(0);run(3*ms);run(10*ms);run(25*ms);
    check(x==2 && y==-2,"100 counts/s, nonuniform 25ms -> 2 counts with .5 residual on each axis");
    run(30*ms);check(x==3 && y==-3,"fractional carry reaches 3, not per-report rounding");
    f.axes[2]=f.axes[3]=0;run(40*ms);run(70*ms);check(x==4 && y==-4,"centering closes the previous held interval, then stops");
    f.axes[2]=32767;run(71*ms);check(x==4,"return from center integrates only current source interval");
    core.disconnect({f.identity,1});run(72*ms);check(x==4,"disconnect first sample no inherited dt");
    core.reset();run(73*ms);check(x==4,"reset no motion impulse");
    core.replace_profile(p);run(74*ms);check(x==4,"profile replacement reinitializes motion history");
    core.set_binding_enabled(15,false);run(80*ms);check(x==4,"disabled motion binding withdrawn");
    core.set_binding_enabled(15,true);run(81*ms);check(x==4,"reenable no accumulated inactive dt");
    run(300*ms);check(x==4,"large gap rebases");core.shutdown();
    auto bad=p;bad.bindings[4].axis_digital->threshold=0;
    bool rejected{};try{(void)core::compile_profile(bad);}catch(...){rejected=true;}check(rejected,"invalid threshold rejected by typed compiler");
}
void throughput_and_deadline() {
    Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::Orchestrator session(registry,clock);
    auto p=app::basic_controls_profile();
    auto hold=binding(100,core::SourceKind::Button,1,core::TargetKind::Keyboard,70);
    hold.condition.mode=core::TemporalMode::Hold;hold.condition.threshold_ns=10*ms;p.bindings.push_back(hold);
    check(session.start(p,{{{1,output::all_families,sink}}},{dse::endpoint(t,clock)})==output::Status::Ok,"basic pressure and real deadline path");
    auto r=dse::bytes(dse::capture[0].hex);r[1]=r[2]=r[3]=r[4]=128;r[5]=r[6]=0;r[8]=0x48;r[9]=r[10]=0;
    dse::put_tick(r,0);t->emit(r,100*ms,1);check(session.synchronize()==output::Status::Ok,"hold source starts");
    clock.fire(110*ms);check(session.synchronize()==output::Status::Ok,"deadline fires without new input");
    check(events(sink->copy(),core::EventKind::Keyboard,70,true)==1,"hold emits on deadline, not next report");
    r[8]=8;
    for(unsigned i=1;i<=1000;++i) {r[8]=(i%2 ? 0x28 : 8);dse::put_tick(r,(i+10)*3000);t->emit(r,(110+i)*ms,i+1);check(session.synchronize()==output::Status::Ok,"1000Hz logical-time replay");}
    t->end();check(session.synchronize()==output::Status::Ok && session.shutdown()==output::Status::Ok,"disconnect plus final release");
    const auto os=session.output_stats();check(os.accepted==os.delivered && !os.cancelled && !os.coalesced && !os.backpressure,"no structural report resampling, loss or duplicate queue events");
    check(events(sink->copy(),core::EventKind::Keyboard,32,true)==500 && events(sink->copy(),core::EventKind::Keyboard,32,false)==500,"rapid full edge sequence preserved");
}
}
int main(){try{dse_formal_basic_path();axis_math_and_lifecycle();throughput_and_deadline();std::cout<<"Basic Controls App integration PASS; hardware/SendInput NOT RUN\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
