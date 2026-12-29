#include "input/device_runtime.h"
#include "fixtures.h"
#include <iostream>
using namespace mapper;
using namespace mapper::app::test;
using output::Status;
using core::SourceKind;
using core::TargetKind;
namespace {
struct Rig {
    Clock clock;
    input::GenericHidDriver generic;
    input::protocols::Ps5DseDriver dse;
    SensorDriver sensor;
    input::ProtocolRegistry registry;
    input::HidInputDescription layout=description();
    std::shared_ptr<Transport> transport=std::make_shared<Transport>();
    std::shared_ptr<Sink> sink=std::make_shared<Sink>();
    std::unique_ptr<app::Orchestrator> session;
    Rig() {registry.add(generic);registry.add(dse);registry.add(sensor);}
    void start(core::BasicProfile profile,app::Options options={},std::vector<app::InputEndpoint> endpoints={},bool strict_hid=false) {
        session=std::make_unique<app::Orchestrator>(registry,clock,options);

        if(endpoints.empty()) endpoints.push_back(endpoint(transport,clock,&layout));
        check(session->start(std::move(profile),{{{1,output::all_families,sink}}},std::move(endpoints))==Status::Ok,"App start");
    }
    void flush() {check(session->synchronize()==Status::Ok,"App sync");}
    void emit(std::uint64_t seq,std::uint64_t time,bool held=false,std::int16_t axis=0,std::uint8_t hat=8) {
        transport->emit(report(held,axis,hat),time,seq);flush();
    }
    core::UnifiedOutputFrame last() {return sink->copy().back().frame;}
    void close() {check(session->shutdown()==Status::Ok,"normal final release");check(session->stats().final_release_delivered,"confirmed final release");}
};
void basic_processing_profile() {
    Rig r;core::BasicProfile p;
    p.bindings={binding(1,SourceKind::Button,42,TargetKind::Button,0),
        binding(2,SourceKind::Button,42,TargetKind::Keyboard,65),
        binding(3,SourceKind::Button,42,TargetKind::MouseButton,1),
        binding(4,SourceKind::Axis,9,TargetKind::Axis,0),binding(5,SourceKind::Hat,2,TargetKind::Hat,0)};
    p.bindings[3].processing=core::processing::Chain({core::processing::Domain::Signed,{core::processing::Scale{.5}}});
    r.start(p);r.emit(1,ms,true,20000,2);
    check(r.last().buttons[0] && r.last().axes[0]==10000 && r.last().hats[0]==2,"high numbered complete mapping");
    auto initial=r.last();check(initial.events.size()==2 && initial.events[0].pressed,"ordered digital down");
    r.emit(2,2*ms,true);check(r.last().events.empty(),"held no repeated edge");
    r.emit(3,3*ms,false);check(r.last().events.size()==2 && !r.last().events[0].pressed,"up preserved");
    r.emit(4,4*ms,true);
    auto invalid=p;invalid.bindings[0].id=0;
    check(r.session->replace_profile(invalid)==Status::Invalid,"atomic invalid replacement");
    r.emit(5,5*ms,true);check(r.last().buttons[0],"invalid profile retained");
    check(r.session->replace_profile({})==Status::Ok,"replacement admitted");r.flush();
    check(!r.last().buttons[0] && r.last().events.size()==2,"profile releases owned events");
    r.close();check(!r.transport->reading && !r.transport->opened,"input closes");
    check(r.session->shutdown()==Status::Ok,"repeated close");
}
void disabled_virtual_target_keeps_desktop_session_alive() {
    Rig r;core::BasicProfile p;
    auto active=binding(1,SourceKind::Gyro,0,TargetKind::MouseMotion,0);
    active.gyro=core::GyroConfig{};
    auto inactive=binding(2,SourceKind::Button,0,TargetKind::Axis,0);
    inactive.enabled=false;
    inactive.target.hid=core::HidOutputSelector{0,{0x01,0x33,0,0,{{0x01,0x05,0}}}};
    p.bindings={active,inactive};
    r.session=std::make_unique<app::Orchestrator>(r.registry,r.clock,app::Options{});
    check(r.session->start(p,{{{1,output::family(output::Family::MouseMotion),r.sink}}},
          {endpoint(r.transport,r.clock,&r.layout)})==Status::Ok,"desktop-only App start");
    r.emit(1,ms);
    check(r.session->stats().input_frames==1 && r.session->stats().core_frames==1 &&
          r.session->output_stats().accepted==1 && r.session->stats().failure==Status::Ok,
          "disabled virtual HID field terminated desktop session on first frame");
    r.emit(2,2*ms);
    check(r.session->stats().core_frames==2 && r.session->output_stats().accepted==2,
          "desktop session must keep consuming input");
    r.close();
}
void live_edit_and_pause_keep_input() {
    Rig r;core::BasicProfile p;
    auto b=binding(1,SourceKind::Button,42,TargetKind::Keyboard,32);
    b.button_behavior=core::ButtonBehaviorConfig{};
    b.button_behavior->action=core::button_behavior::Action::Press;
    b.button_behavior->timing.arbitration=core::button_behavior::Arbitration::Independent;
    p.bindings={b};r.start(p);r.emit(1,ms,true);
    check(r.last().events.size()==1&&r.last().events[0].pressed,"Space pressed before edit");
    p.bindings[0].target.channel=17;
    check(r.session->replace_profile(p)==Status::Ok,"live Ctrl replacement");r.flush();
    check(r.last().events.size()==1&&!r.last().events[0].pressed,"old Space released on edit");
    r.emit(2,2*ms,true);check(r.last().events.empty(),"held input cannot trigger new binding");
    r.emit(3,3*ms,false);r.emit(4,4*ms,true);
    check(r.last().events.size()==1&&r.last().events[0].pressed,"fresh press activates Ctrl");
    check(r.session->replace_profile({})==Status::Ok,"pause clears mapping");r.flush();
    check(r.last().events.size()==1&&!r.last().events[0].pressed,"pause releases Ctrl");
    check(r.transport->opened&&r.transport->reading,"pause retains input handle and reader");
    const auto count=r.session->stats().input_frames;r.emit(5,5*ms,false,20000);
    check(r.session->stats().input_frames==count+1&&r.last().events.empty(),"input continues without output mapping");
    check(r.session->replace_profile(p)==Status::Ok,"resume mapping in existing session");r.flush();
    r.emit(6,6*ms,true);check(r.last().events.size()==1&&r.last().events[0].pressed,"resume processes fresh input");
    r.close();
}
void deadlines_layers_chords() {
    Rig r;core::BasicProfile p;
    auto hold=binding(1,SourceKind::Button,42,TargetKind::Keyboard,65);
    hold.condition.mode=core::TemporalMode::Hold;hold.condition.threshold_ns=5*ms;p.bindings={hold};
    r.start(p);r.emit(1,ms,true);check(r.last().events.empty(),"hold starts empty");
    r.clock.fire(6*ms);r.flush();check(r.last().events.size()==1 && r.last().events[0].pressed,"deadline without report");
    check(r.session->stats().deadlines==1,"one-shot deadline executed");
    r.emit(2,7*ms,false);check(!r.last().events[0].pressed,"hold release");
    // Equal-time input release is processed by Core's due-before-input rule.
    r.emit(3,8*ms,true);r.emit(4,13*ms,false);
    const auto tied=r.sink->copy();
    check(tied.size()>=2 && tied[tied.size()-2].frame.events.size()==1 &&
          tied[tied.size()-2].frame.events[0].pressed && r.last().events.size()==1 &&
          !r.last().events[0].pressed,"deadline/input tie preserves down then up in separate deliveries");
    hold.condition.mode=core::TemporalMode::Tap;p.bindings={hold};
    check(r.session->replace_profile(p)==Status::Ok,"tap replace");r.flush();
    r.emit(5,14*ms,true);r.emit(6,15*ms,false);
    check(r.last().events.size()==1 && r.last().events[0].pressed,"tap begins output-owned visible action");
    p={};p.layers={{1,{SourceKind::Button,42},core::LayerMode::Toggle}};
    auto b=binding(2,SourceKind::Button,0,TargetKind::Button,0);b.condition.layer=1;b.condition.chord_buttons={1};p.bindings={b};
    check(r.session->replace_profile(p)==Status::Ok,"layer replace");r.flush();
    auto raw=report(true);raw[0]=3;r.transport->emit(raw,16*ms,7);r.flush();check(r.last().buttons[0],"toggle layer chord");
    raw[5]=0;r.transport->emit(raw,17*ms,8);r.flush();check(r.last().buttons[0],"toggle persists");
    raw[5]=4;r.transport->emit(raw,18*ms,9);r.flush();check(!r.last().buttons[0],"toggle off");
    // Replacing a profile with an armed hold timer must cancel that deadline.
    hold.condition.mode=core::TemporalMode::Hold;p={};p.bindings={hold};
    check(r.session->replace_profile(p)==Status::Ok,"pending deadline setup");r.flush();
    r.emit(10,19*ms,false);r.emit(11,20*ms,true);
    check(!r.clock.empty(),"hold timer armed");
    check(r.session->replace_profile({})==Status::Ok,"replace pending hold");r.flush();
    check(r.clock.empty(),"replacement cancels old deadline");
    const auto count=r.sink->copy().size();r.clock.fire(30*ms);r.flush();
    check(r.sink->copy().size()==count,"stale deadline cannot publish");
    r.close();check(r.clock.empty(),"shutdown cancels timers");r.clock.fire(100*ms);
}
void multisource_and_disconnect() {
    Rig r;auto second=std::make_shared<Transport>();
    core::BasicProfile p;p.bindings={binding(1,SourceKind::Button,42,TargetKind::Button,0),binding(2,SourceKind::Axis,9,TargetKind::Axis,0)};
    auto priority=p.bindings[1];priority.id=3;priority.priority=5;
    priority.source.device=core::SourceKey{endpoint(second,r.clock,&r.layout,2).candidate.device.identity,2};p.bindings.push_back(priority);
    r.start(p,{}, {endpoint(r.transport,r.clock,&r.layout),endpoint(second,r.clock,&r.layout,2)});
    r.emit(1,ms,true,500);
    second->emit(report(true,1000),2*ms,1);r.flush();check(r.last().axes[0]==1000,"analog priority winner");
    r.emit(2,3*ms,false,2000);check(r.last().buttons[0] && r.last().axes[0]==1000,"source isolation digital owner");
    second->end();r.flush();check(!r.last().buttons[0] && r.last().axes[0]==2000,"disconnect removes contributions");
    r.close();
}
std::pair<int,int> gyro_run(bool batched) {
    Rig r;core::BasicProfile p;auto g=binding(1,SourceKind::Gyro,0,TargetKind::MouseMotion,0);
    g.gyro=core::GyroConfig{{},{},0,1,1,1,100,100,100*ms};p.bindings={g,binding(2,SourceKind::Button,42,TargetKind::Keyboard,65)};
    auto e=endpoint(r.transport,r.clock,nullptr);e.candidate.device.identity.vendor_id=0xf00d;r.start(p,{}, {e});
    const std::array<std::uint8_t,3> still{1,0,0};
    for(std::uint64_t seq=1;seq<=10001;++seq){r.transport->emit(still,seq*ms,seq);r.flush();}
    if(batched) {
        for(auto [n,at,seq]:std::vector<std::tuple<int,std::uint64_t,std::uint64_t>>{{1,ms,1},{3,4*ms,2},{7,11*ms,3}}) {
            std::array<std::uint8_t,3> bytes{static_cast<std::uint8_t>(n),1,2};r.transport->emit(bytes,at+10001*ms,seq+10001);r.flush();
        }
    } else for(std::uint64_t i=1;i<=11;++i) {
        std::array<std::uint8_t,3> bytes{1,1,2};r.transport->emit(bytes,(i+10001)*ms,i+10001);r.flush();
    }
    r.close();int x{},y{},press{},release{};
    for(const auto& d:r.sink->copy()) for(auto ev:d.frame.events) {
        if(ev.kind==core::EventKind::MouseMotion) {x+=static_cast<int>(ev.x);y+=static_cast<int>(ev.y);}
        if(ev.kind==core::EventKind::Keyboard) (ev.pressed ? press : release)++;
    }
    check(press==1 && release==1,"sensor batch never duplicates digital edge/final release");return {x,y};
}
void dse_production_protocol() {
    Rig r;auto e=endpoint(r.transport,r.clock,nullptr);e.candidate.device.identity={0x054c,0x0df2,1,1,5,0,input::Bus::Usb};
    core::BasicProfile p;p.numbered_passthrough=true;r.start(p,{}, {e});
    // Same deterministic 64-byte source fixture used by portable_input_tests;
    // old faithful-source proof is the provenance, not new hardware evidence.
    std::array<std::uint8_t,64> bytes{};bytes[0]=1;bytes[1]=255;bytes[3]=bytes[4]=128;bytes[8]=0x21;bytes[10]=255;
    r.transport->emit(bytes,ms,1);r.flush();auto f=r.last();
    check(f.buttons.size()==17 && f.axes.size()==6 && f.hats.size()==1 && f.axes[0]==32767,"actual DSE Registry/Runtime/Core/Output");
    check(r.transport->feature_reads==1,"protocol calibration request traverses App transport wrapper");r.close();
}
void standard_hid_to_output_closure() {
    Rig r;
    auto e=endpoint(r.transport,r.clock,nullptr);
    e.candidate.device.identity={0x054c,0x0df2,1,1,5,0,input::Bus::Usb};
    auto selected=binding(1,SourceKind::Button,0,TargetKind::Keyboard,65);
    selected.source.hid=core::HidFieldSelector{9,1,1,0,{{1,5,0}}};
    core::BasicProfile profile;profile.bindings={selected};
    r.start(profile,{}, {e},true);
    std::array<std::uint8_t,64> raw{};raw[0]=1;raw[8]=0x21;
    r.transport->emit(raw,ms,1);r.flush();
    check(r.session->stats().standard_hid_consumed==1,
          "App consumed the runtime Descriptor and binary Input Report");
    check(r.last().events.size()==1 && r.last().events[0].kind==core::EventKind::Keyboard &&
          r.last().events[0].pressed,"HID Usage binding reaches existing Output submit");
    raw[8]=0x01;
    r.transport->emit(raw,2*ms,2);r.flush();
    check(r.session->stats().standard_hid_consumed==2 &&
          r.last().events.size()==1 && !r.last().events[0].pressed,
          "binary HID release reaches existing Output submit");
    r.close();
    Rig legacy;
    legacy.start({}, {}, {}, true);
    legacy.transport->emit(report(true),ms,1);
    check(legacy.session->synchronize()==Status::Ok &&
          legacy.session->stats().standard_hid_consumed==1,
          "native standard HID goes directly through the common decoder without FreeHid");
    check(legacy.session->shutdown()==Status::Ok,"native HID closes normally");
}
void backpressure_recovery() {
    Rig r;r.sink->block=true;
    core::BasicProfile p;p.bindings={binding(1,SourceKind::Button,42,TargetKind::Keyboard,65)};
    r.start(p,{16,1,std::chrono::seconds(2)});
    r.transport->emit(report(true),ms,1);r.sink->wait_entered();
    r.transport->emit(report(false),2*ms,2);r.transport->emit(report(true),3*ms,3);
    // Reader has returned while backend is held by a deterministic gate.
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    while(!r.session->stats().retries && std::chrono::steady_clock::now()<until) std::this_thread::yield();
    check(r.session->stats().retries==1,"caller truly retained/retried one pending frame");
    r.sink->unblock();r.flush();r.close();
    std::vector<bool> edges;std::uint64_t prior{};
    for(auto d:r.sink->copy()) {check(d.id==prior+1,"Delivery ID order/no retry duplicate");prior=d.id;for(auto ev:d.frame.events) edges.push_back(ev.pressed);}
    check(edges==std::vector<bool>({true,false,true,false}),"all blocked-backend edges retained");
}
void stale_analog_backlog() {
    Rig r;r.sink->block=true;
    core::BasicProfile p;
    p.bindings={binding(1,SourceKind::Axis,9,TargetKind::Axis,0),
                binding(2,SourceKind::Button,42,TargetKind::Button,0),
                binding(3,SourceKind::Hat,2,TargetKind::Hat,0)};
    r.start(p,{16,2,std::chrono::seconds(2)});
    r.transport->emit(report(false,100),ms,1);r.sink->wait_entered();
    for(std::uint64_t i=2;i<=4;++i)r.transport->emit(report(false,static_cast<std::int16_t>(i*100)),i*ms,i);
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    while((r.session->stats().core_frames<4 || r.session->output_stats().coalesced<2) &&
          std::chrono::steady_clock::now()<until)std::this_thread::yield();
    check(r.session->stats().core_frames==4,"Core must process all source states before output coalescing");
    check(r.session->output_stats().coalesced==2 && r.session->stats().retries==0,
          "backlogged absolute axes should retain only the latest snapshot");
    r.sink->unblock();r.flush();
    const auto analog=r.sink->copy();
    check(analog.size()==2 && analog[0].frame.sequence==1 && analog[1].frame.sequence==4 &&
          analog[1].frame.axes[0]==400,"stale analog output was delivered after its replacement");
    {std::lock_guard l(r.sink->mutex);r.sink->entered=false;r.sink->block=true;}
    r.transport->emit(report(true,500,2),5*ms,5);r.sink->wait_entered();
    r.transport->emit(report(false,600,0),6*ms,6);
    r.transport->emit(report(false,700,0),7*ms,7);
    r.transport->emit(report(false,800,0),8*ms,8);
    const auto ready=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    while(r.session->stats().core_frames<8 && std::chrono::steady_clock::now()<ready)std::this_thread::yield();
    check(r.session->stats().core_frames==8,"short press/release source reports must reach Core");
    r.sink->unblock();r.flush();r.close();
    const auto delivered=r.sink->copy();
    check(delivered.size()==5 && delivered[2].frame.buttons[0] && delivered[2].frame.hats[0]==2 &&
          !delivered[3].frame.buttons[0] && delivered[3].frame.hats[0]==1 &&
          delivered[3].frame.axes[0]==800,"state coalescing swallowed a short button/hat edge");
    check(r.session->output_stats().coalesced==4,"only redundant analog snapshots should be replaced");
}
void trigger_edges_under_analog_backlog() {
    Rig r;r.sink->block=true;
    core::BasicProfile p;
    auto analog=binding(1,SourceKind::Axis,9,TargetKind::Axis,0);
    auto threshold=binding(2,SourceKind::Axis,9,TargetKind::MouseButton,1);
    threshold.axis_digital=core::AxisDigitalConfig{core::processing::Domain::Signed,1,.5};
    p.bindings={analog,threshold};
    r.start(p,{16,8,std::chrono::seconds(2)});
    r.transport->emit(report(false,1000),ms,1);r.sink->wait_entered();
    for(std::uint64_t i=2;i<=6;++i) {
        const std::int16_t value=(i==2||i==3||i==5)?20'000:0;
        r.transport->emit(report(false,value),i*ms,i);
    }
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    while(r.session->stats().core_frames<6 && std::chrono::steady_clock::now()<until)std::this_thread::yield();
    check(r.session->stats().core_frames==6,"all trigger samples must reach Core before output coalescing");
    r.sink->unblock();r.flush();r.close();
    std::vector<bool> edges;
    for(const auto& delivery:r.sink->copy())for(const auto& e:delivery.frame.events)
        if(e.kind==core::EventKind::MouseButton && e.code==1)edges.push_back(e.pressed);
    check(edges==std::vector<bool>{true,false,true,false},
          "backlogged analog state must not swallow trigger threshold edges");
}
void persistent_stall_and_bounded_exhaustion() {
    Rig r;r.sink->block=true;core::BasicProfile p;p.bindings={binding(1,SourceKind::Button,42,TargetKind::Keyboard,65)};
    r.start(p,{2,1,std::chrono::milliseconds(20)});
    r.transport->emit(report(true),ms,1);r.sink->wait_entered();
    for(std::uint64_t i=2;i<100;++i) r.transport->emit(report(i%2),i*ms,i);
    const auto status=r.session->synchronize();check(status!=Status::Ok,"bounded overflow explicit failure");
    check(r.session->stats().max_pending<=2,"never unbounded mailbox");
    check(r.session->shutdown()!=Status::Ok && !r.session->stats().final_release_delivered,"unavailable backend never claims release");
    Rig stalled;stalled.sink->block=true;stalled.start(p,{16,1,std::chrono::milliseconds(20)});
    stalled.transport->emit(report(true),ms,1);stalled.sink->wait_entered();
    stalled.transport->emit(report(false),2*ms,2);stalled.transport->emit(report(true),3*ms,3);
    check(stalled.session->synchronize(std::chrono::seconds(2))==Status::Timeout,"persistent delivery stall fails bounded wait");
    check(stalled.session->shutdown()==Status::Timeout,"persistent failure preserved");
}
void startup_failure_restart() {
    Rig r;app::Orchestrator a(r.registry,r.clock);auto e=endpoint(r.transport,r.clock,&r.layout);
    r.transport->reject_open=true;
    check(a.start({},{{{1,output::all_families,r.sink}}},{e})==Status::Error,"partial input open failure");
    check(!r.sink->opened && !r.transport->opened,"rollback owned resources");
    r.transport->reject_open=false;
    check(a.start({},{{{1,output::all_families,r.sink}}},{e,e})==Status::Invalid,"duplicate interface rejected before open");
    check(a.start({},{{{1,output::all_families,r.sink}}},{e})==Status::Ok,"restart after failed init");
    check(a.start({},{{{1,output::all_families,r.sink}}},{e})==Status::Invalid,"duplicate start");
    check(a.shutdown()==Status::Ok && a.shutdown()==Status::Ok,"idempotent close");
    r.sink->reject_open=true;check(a.start({},{{{1,output::all_families,r.sink}}},{e})==Status::Error,"output preflight failure");
}
void explicit_cancel() {
    Rig r;r.sink->block=true;core::BasicProfile p;p.numbered_passthrough=true;
    r.start(p,{8,1,std::chrono::milliseconds(30)});
    r.transport->emit(report(true),ms,1);r.sink->wait_entered();
    r.session->cancel();
    check(r.session->shutdown()==Status::Cancelled,"explicit cancellation preserved");
    check(!r.session->stats().final_release_delivered && !r.transport->reading && !r.sink->opened,"cancel not false final release");
    check(r.session->shutdown()==Status::Cancelled,"cancel close idempotent");
}
void relative_backpressure_and_input_error() {
    Rig r;core::BasicProfile p;auto g=binding(1,SourceKind::Gyro,0,TargetKind::MouseMotion,0);
    g.gyro=core::GyroConfig{{},{},0,1,1,1,100,100,100*ms};p.bindings={g,binding(2,SourceKind::Button,42,TargetKind::Keyboard,65)};
    auto e=endpoint(r.transport,r.clock,nullptr);e.candidate.device.identity.vendor_id=0xf00d;r.start(p,{16,1,std::chrono::seconds(2)},{e});
    const std::array<std::uint8_t,3> still{1,0,0};
    for(std::uint64_t seq=1;seq<=10001;++seq){r.transport->emit(still,seq*ms,seq);r.flush();}
    std::array<std::uint8_t,3> bytes{1,1,2};r.transport->emit(bytes,10002*ms,10002);r.flush();
    {std::lock_guard l(r.sink->mutex);r.sink->entered=false;r.sink->block=true;}
    r.transport->emit(bytes,10012*ms,10003);r.sink->wait_entered();
    r.transport->emit(bytes,10022*ms,10004);r.transport->emit(bytes,10032*ms,10005);
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    while(!r.session->stats().retries && std::chrono::steady_clock::now()<until) std::this_thread::yield();
    check(r.session->stats().retries==1,"motion caller pending retry");r.sink->unblock();r.flush();
    r.transport->end(true);r.flush();check(r.session->stats().input_errors==1,"input error source isolated");
    check(r.last().events.size()==1 && !r.last().events[0].pressed,"input error release delivered");r.close();
    int x{},y{};for(auto d:r.sink->copy()) for(auto ev:d.frame.events) if(ev.kind==core::EventKind::MouseMotion) {x+=static_cast<int>(ev.x);y+=static_cast<int>(ev.y);}
    check(x==6 && y==9,"relative deltas preserved under actual retry");
}
std::vector<core::UnifiedOutputFrame> replay() {
    Rig r;core::BasicProfile p;p.bindings={binding(1,SourceKind::Button,42,TargetKind::Keyboard,65)};r.start(p);
    for(unsigned i=1;i<=20;++i) r.emit(i,i*ms,(i%3)!=0);
    r.close();std::vector<core::UnifiedOutputFrame> result;for(auto d:r.sink->copy()) result.push_back(d.frame);return result;
}
void deterministic_replay() {
    const auto a=replay(),b=replay();check(a.size()==b.size(),"replay count");
    for(std::size_t i=0;i<a.size();++i) {
        check(a[i].sequence==b[i].sequence && a[i].source_timestamp_ns==b[i].source_timestamp_ns && a[i].events.size()==b[i].events.size(),"replay metadata");
        for(std::size_t j=0;j<a[i].events.size();++j) check(a[i].events[j].pressed==b[i].events[j].pressed,"replay event");
    }
}
void thousand_hz_fixture_load() {
    Rig r;core::BasicProfile p;p.numbered_passthrough=true;r.start(p,{64,32,std::chrono::seconds(2)});
    const auto before=std::chrono::steady_clock::now();
    for(std::uint64_t i=1;i<=12000;++i) r.emit(i,i*ms,(i%2)!=0,static_cast<std::int16_t>(i));
    r.close();const auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-before).count();
    check(r.session->stats().input_frames==12000 && r.session->stats().core_frames==12000,"fixture report/Core count");
    const auto s=r.session->output_stats();check(s.accepted==12001 && s.delivered==12001 && !s.coalesced,"complete fixture output delivery");
    std::cout<<"fixture_logical_rate=1000/s reports=12000 actual_fixture_throughput="<<12000/elapsed
             <<"/s output_delivered="<<s.delivered<<" real_hardware=NOT_RUN\n";
}
void rejected_core_candidate_keeps_session() {
    Rig r;core::BasicProfile original;
    original.bindings={binding(1,SourceKind::Button,42,TargetKind::Button,0)};
    r.start(original);r.emit(1,ms,true);
    check(r.last().buttons.at(0),"original binding active");
    auto unavailable=original;
    unavailable.bindings[0].source.hid=core::HidFieldSelector{9,0xff,0,0,{{1,5,0}}};
    check(r.session->replace_profile(unavailable)==Status::Invalid,
          "candidate referencing absent physical HID field must be rejected");
    r.emit(2,2*ms,true);
    check(r.last().buttons.at(0) && r.session->stats().failure==Status::Ok,
          "Core candidate rejection must retain the old live session");
    r.emit(3,3*ms,false);
    check(!r.last().buttons.at(0),"old binding still releases after rejection");
    r.close();
}
}
int main() {
    try {
        basic_processing_profile();disabled_virtual_target_keeps_desktop_session_alive();live_edit_and_pause_keep_input();deadlines_layers_chords();multisource_and_disconnect();
        const auto a=gyro_run(false),b=gyro_run(true);check(a==b && a==std::pair{2,3},"batch1/3/7 integration plus residual");
        dse_production_protocol();standard_hid_to_output_closure();backpressure_recovery();persistent_stall_and_bounded_exhaustion();
        stale_analog_backlog();trigger_edges_under_analog_backlog();startup_failure_restart();explicit_cancel();relative_backpressure_and_input_error();deterministic_replay();thousand_hz_fixture_load();rejected_core_candidate_keeps_session();
        std::cout<<"APP_COMPOSITION_PASS: actual Registry/DeviceRuntime/Core/OutputRuntime, threaded delivery\n";return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
