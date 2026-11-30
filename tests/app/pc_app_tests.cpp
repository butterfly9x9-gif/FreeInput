#include "fixtures.h"
#include "dse_capture_fixture.h"
#include "app/validation.h"
#include "app/session_control.h"
#include "app/windows_sources.h"
#include "platform/windows/output/pc_session.h"
#include "platform/windows/output/win32_desktop_api.h"
#include <iostream>
#include <sstream>
using namespace mapper;
using namespace app::test;
namespace pc=platform::windows::output;
namespace win=platform::windows::input;
namespace {
struct Pad final : pc::GamepadApi {
    std::vector<pc::GamepadState> states;
    unsigned closes{};
    output::Status open() override {return output::Status::Ok;}
    output::Status submit(const pc::GamepadState& s) override {states.push_back(s);return output::Status::Ok;}
    output::Status drain(std::chrono::milliseconds) override {return output::Status::Ok;}
    void cancel() noexcept override {}
    void close() noexcept override {++closes;}
};
struct Desktop final : pc::DesktopApi {
    std::vector<pc::DesktopOperation> operations;
    bool fail{};
    output::Status send(const pc::DesktopOperation& op) override {
        if(fail) return output::Status::Error;
        operations.push_back(op);return output::Status::Ok;
    }
};
// OS endpoint replacement only. WindowsHidTransport (including single-reader
// claim, routing and shutdown) is the actual production class.
struct Wire {
    std::mutex mutex;std::condition_variable changed;
    std::deque<input::OwnedRawReport> reports;
    bool cancelled{}, closed{};
    void emit(std::uint64_t seq,bool held) {
        const auto bytes=report(held,20000,2);
        std::lock_guard l(mutex);reports.push_back({{bytes.begin(),bytes.end()},seq*ms,seq});changed.notify_all();
    }
};
struct Endpoint final : win::HidEndpoint {
    std::shared_ptr<Wire> wire;
    explicit Endpoint(std::shared_ptr<Wire> w):wire(std::move(w)) {}
    bool begin_read() override {return true;}
    win::NextReportStatus next(input::OwnedRawReport& r) override {
        std::unique_lock l(wire->mutex);wire->changed.wait(l,[&]{return wire->cancelled || !wire->reports.empty();});
        if(wire->cancelled) return win::NextReportStatus::Cancelled;
        r=std::move(wire->reports.front());wire->reports.pop_front();return win::NextReportStatus::Report;
    }
    void cancel_read() noexcept override {std::lock_guard l(wire->mutex);wire->cancelled=true;wire->changed.notify_all();}
    int get_feature(std::span<std::uint8_t>) override {return -1;}
    int send_feature(std::span<const std::uint8_t>) override {return -1;}
    int write(std::span<const std::uint8_t>) override {return -1;}
    void close() noexcept override {wire->closed=true;}
};
struct Api final : win::HidApi {
    std::shared_ptr<Wire> wire=std::make_shared<Wire>();
    std::vector<input::DeviceCandidate> enumerate() override {
        input::DeviceCandidate c;c.identity={0x1234,0x5678,1,1,5,0,input::Bus::Usb};
        c.locator.opaque="controlled-windows-interface";c.hid.input_report_bytes=9;return {c};
    }
    bool describe_input(const input::PlatformDeviceLocator&,input::HidInputDescription& d) override {d=description();return true;}
    std::unique_ptr<win::HidEndpoint> open(const input::PlatformDeviceLocator&) override {return std::make_unique<Endpoint>(wire);}
};
void controlled_pc() {
    Clock clock;input::ProtocolRegistry registry;input::GenericHidDriver generic;registry.add(generic);
    auto pad=std::make_shared<Pad>();auto desktop=std::make_shared<Desktop>();
    auto pc_session=std::make_shared<pc::PcSession>(pad,desktop);
    Api api;auto sources=app::discover_windows_sources(api,clock,{});
    check(sources.size()==1 && sources[0].candidate.hid_description,"actual App Discovery composition");
    core::BasicProfile profile;
    profile.bindings={binding(1,core::SourceKind::Button,42,core::TargetKind::Button,0),
        binding(2,core::SourceKind::Axis,9,core::TargetKind::Axis,0),
        binding(3,core::SourceKind::Hat,2,core::TargetKind::Hat,0),
        binding(4,core::SourceKind::Button,42,core::TargetKind::Keyboard,65)};
    app::Orchestrator session(registry,clock);
    check(session.start(profile,{{{1,pc::pad_families|pc::desktop_families,pc_session}}},sources)==output::Status::Ok,"Windows App starts");
    api.wire->emit(1,true);api.wire->emit(2,false);
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    while(session.stats().input_frames<2 && std::chrono::steady_clock::now()<until) std::this_thread::yield();
    check(session.synchronize()==output::Status::Ok,"Windows actual reader pipeline flush");
    check(session.shutdown()==output::Status::Ok,"PC final release");
    check(pad->states.size()==3 && pad->states[0].buttons==1 && pad->states[1].buttons==0,"PC controlled state conversion");
    check(pad->states[0].axes[0]>.8f && pad->states[0].hat==3,"PC axes/hats conversion");
    check(desktop->operations.size()==2 && desktop->operations[0].pressed && !desktop->operations[1].pressed,"desktop ordered edges");
    check(api.wire->closed && pad->closes==1,"owned input and output closed");
}
void partial_backend_failure() {
    Clock clock;input::GenericHidDriver generic;input::ProtocolRegistry registry;registry.add(generic);
    auto transport=std::make_shared<Transport>();auto layout=description();
    auto pad=std::make_shared<Pad>();auto desktop=std::make_shared<Desktop>();desktop->fail=true;
    auto pc_session=std::make_shared<pc::PcSession>(pad,desktop);
    core::BasicProfile p;p.bindings={binding(1,core::SourceKind::Button,42,core::TargetKind::Keyboard,65)};
    app::Orchestrator session(registry,clock);
    check(session.start(p,{{{1,pc::pad_families|pc::desktop_families,pc_session}}},{endpoint(transport,clock,&layout)})==output::Status::Ok,"partial rig start");
    transport->emit(report(true),ms,1);
    check(session.synchronize()==output::Status::Error,"partial prefix reported as error");
    check(pc_session->progress().gamepad_accepted && !pc_session->progress().desktop_operations_accepted,"actual PC prefix retained");
    check(session.shutdown()==output::Status::Error && pad->states.size()==1,"no replay on partial failure");
    check(!session.stats().final_release_delivered,"unavailable backend no false release confirmation");
}
void validation_windows_bootstrap() {
    Clock clock;input::GenericHidDriver generic;input::ProtocolRegistry registry;registry.add(generic);
    Api api;app::ValidationApp validation(registry,clock);
    unsigned discovery_calls{};
    check(validation.start({app::ValidationMode::Fake,true,false},[&] {
        ++discovery_calls;return app::discover_windows_sources(api,clock,{},[](const auto&,std::size_t index){return index==0;});
    })==output::Status::Ok,"CLI's actual bootstrap -> Windows Discovery -> Transport -> Runtime");
    api.wire->emit(1,true);api.wire->emit(2,false);
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    while(validation.session().stats().input_frames<2 && std::chrono::steady_clock::now()<until) std::this_thread::yield();
    check(validation.session().synchronize()==output::Status::Ok,"bootstrap generic/Core/Fake synchronization");
    check(validation.session().stats().core_frames==2 && discovery_calls==1,"formal bootstrap consumes all frames once");
    check(validation.session().shutdown()==output::Status::Ok && api.wire->closed,"formal bootstrap owned shutdown");
}
void native_desktop_boundary() {
    Clock clock;SensorDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    app::ValidationApp validation(registry,clock);auto t=std::make_shared<Transport>();
    auto e=endpoint(t,clock,nullptr);e.candidate.device.identity.vendor_id=0xf00d;
    LONG x{},y{};unsigned sends{};
    auto native=pc::make_win32_desktop_api([&](UINT n,LPINPUT inputs,int size) {
        check(n==1 && size==sizeof(INPUT) && inputs[0].type==INPUT_MOUSE,"actual native desktop encoder");
        check(inputs[0].mi.dwFlags==MOUSEEVENTF_MOVE,"only relative motion, no clicks");
        x+=inputs[0].mi.dx;y+=inputs[0].mi.dy;++sends;return n;
    });
    check(validation.start({app::ValidationMode::Desktop,true,true},[&]{return std::vector{e};},
        [&]{return std::make_shared<pc::DesktopSession>(native);})==output::Status::Ok,"real DesktopSession and encoder, injected OS endpoint only");
    std::array<std::uint8_t,3> bytes{7,0,2};
    const std::array<std::uint8_t,3> still{1,0,0};
    for(unsigned seq=1;seq<=1430;++seq){t->emit(still,seq*7*ms,seq);check(validation.session().synchronize()==output::Status::Ok,"native boundary stationary calibration");}
    for(unsigned seq=1431;seq<=1530;++seq) {t->emit(bytes,seq*7*ms,seq);check(validation.session().synchronize()==output::Status::Ok,"native boundary delivery");}
    check(validation.session().shutdown()==output::Status::Ok && x==4 && y==-2 && sends>0,"exact PC-profile gyro native encoding and release");
    // Same formal App, owner-thread stop used by timeout and Ctrl+C. Late Core
    // frames may drain but cannot call the native boundary or count as delivery motion.
    app::ValidationApp stopped(registry,clock);auto ts=std::make_shared<Transport>();
    auto es=endpoint(ts,clock,nullptr);es.candidate.device.identity.vendor_id=0xf00d;
    auto stopped_desktop=std::make_shared<pc::DesktopSession>(native);
    check(stopped.start({app::ValidationMode::Desktop,true,true},[&]{return std::vector{es};},[&]{return stopped_desktop;})==output::Status::Ok,"stop App bootstrap");
    ts->emit(bytes,7*ms,1);check(stopped.session().synchronize()==output::Status::Ok,"initial sensor baseline");
    stopped.stop_desktop_motion();const auto before=sends;
    for(unsigned seq=2;seq<=100;++seq) {ts->emit(bytes,seq*7*ms,seq);check(stopped.session().synchronize()==output::Status::Ok,"late reports drain without mailbox overflow or OS calls");}
    check(stopped.session().shutdown()==output::Status::Ok && stopped.session().stats().final_release_delivered && sends==before && !ts->reading && !ts->opened,
          "owner stop denies all late native motion while closing real App workers");
    check(stopped.observation()->motion()==std::pair<double,double>{0,0},"suppressed frames never falsely counted as accepted motion");
    // Same real adapter path, native rejection. No actual SendInput occurs.
    app::ValidationApp failed(registry,clock);auto t2=std::make_shared<Transport>();auto e2=endpoint(t2,clock,nullptr);e2.candidate.device.identity.vendor_id=0xf00d;
    auto rejected=pc::make_win32_desktop_api([](UINT,LPINPUT,int)->UINT{return 0;});
    check(failed.start({app::ValidationMode::Desktop,true,true},[&]{return std::vector{e2};},[&]{return std::make_shared<pc::DesktopSession>(rejected);})==output::Status::Ok,"fault rig open");
    for(unsigned seq=1;seq<=1430;++seq){t2->emit(still,seq*7*ms,seq);check(failed.session().synchronize()==output::Status::Ok,"fault rig stationary calibration");}
    const std::array<std::uint8_t,3> fast{1,0,100};t2->emit(fast,10015*ms,1431);t2->emit(fast,10025*ms,1432);
    check(failed.session().synchronize()==output::Status::Error,"native injection failure reported");
    check(failed.observation()->stopped() && failed.session().shutdown()==output::Status::Error,"backend failure requests stop, never claims final release");
}
void desktop_safety_and_partial_failure() {
    unsigned calls{};
    auto native=pc::make_win32_desktop_api([&](UINT n,LPINPUT p,int)->UINT {
        check(p->type==INPUT_MOUSE && p->mi.dwFlags==MOUSEEVENTF_MOVE,"real native boundary is relative motion only");
        ++calls;return n;
    });
    auto session=std::make_shared<pc::DesktopSession>(native);
    auto safety=std::make_shared<app::DesktopSafety>();auto guard=app::make_desktop_guard(session,safety,5000);
    check(guard->open()==output::Status::Ok,"guard open");
    output::Delivery d;d.id=1;d.frame.valid=true;
    for(auto kind:{core::EventKind::Keyboard,core::EventKind::MouseButton,core::EventKind::Action}) {
        d.frame.events={{kind,1,true,0,0}};
        check(guard->submit_delivery(d)==output::Status::Unsupported && !calls,"whitelist rejects real adapter side effects");
    }
    d.frame.events={{core::EventKind::MouseMotion,0,false,17,0}};
    check(guard->submit_delivery(d)==output::Status::Error && !calls && safety->limit_hits==1,"per delivery limit fails, never clips");guard->close();
    safety=std::make_shared<app::DesktopSafety>();guard=app::make_desktop_guard(session,safety,5000);guard->open();
    d.frame.events={{core::EventKind::MouseMotion,0,false,10,0}};
    for(unsigned i=0;i<20;++i) check(guard->submit_delivery(d)==output::Status::Ok,"exact total limit allowed");
    check(guard->submit_delivery(d)==output::Status::Error && calls==20 && safety->limit_hits==1,"session budget counts absolute motion, rejects whole frame");guard->close();
    safety=std::make_shared<app::DesktopSafety>();guard=app::make_desktop_guard(session,safety,5000);guard->open();
    {std::lock_guard l(safety->mutex);safety->deadline=std::chrono::steady_clock::time_point::min();}
    check(guard->submit_delivery(d)==output::Status::Ok && calls==20 && safety->deadline_expired && safety->suppressed_events==1,"deadline uses same stop gate, no late submission");guard->close();
    unsigned partial_calls{};
    auto partial=pc::make_win32_desktop_api([&](UINT n,LPINPUT,int)->UINT {if(++partial_calls==1) return n;SetLastError(ERROR_ACCESS_DENIED);return 0;});
    pc::DesktopSession failed(partial);failed.open();
    d.frame.events={{core::EventKind::MouseMotion,0,false,3,-2},{core::EventKind::MouseMotion,0,false,2,1}};
    check(failed.submit_delivery(d)==output::Status::Error,"native frame accepted prefix then fails");
    const auto stats=failed.statistics();
    check(stats.attempts==2 && stats.successful==1 && stats.failures==1 && stats.partial_deliveries==1 &&
          stats.net_x==3 && stats.net_y==-2 && stats.absolute_x==3 && stats.absolute_y==2 && stats.last_error==ERROR_ACCESS_DENIED,
          "OS accepted prefix counted exactly, failed suffix not counted, error retained");failed.close();
}
void queued_motion_stop() {
    std::mutex mutex;std::condition_variable changed;bool entered{},release{};unsigned calls{};
    auto native=pc::make_win32_desktop_api([&](UINT n,LPINPUT,int) {
        std::unique_lock l(mutex);++calls;entered=true;changed.notify_all();changed.wait(l,[&]{return release;});return n;
    });
    auto desktop=std::make_shared<pc::DesktopSession>(native);auto safety=std::make_shared<app::DesktopSafety>();
    auto guard=app::make_desktop_guard(desktop,safety,5000);
    output::OutputRuntime runtime(4);check(runtime.start({{{1,output::family(output::Family::MouseMotion),guard}}})==output::Status::Ok,"actual OutputRuntime with guarded native adapter");
    core::UnifiedOutputFrame f;f.valid=true;f.sequence=1;f.events={{core::EventKind::MouseMotion,0,false,3,1}};
    check(runtime.enqueue(f,output::FramePolicy::Barrier).status==output::Status::Ok,"first motion admitted");
    {std::unique_lock l(mutex);changed.wait(l,[&]{return entered;});}
    f.sequence=2;check(runtime.enqueue(f,output::FramePolicy::Barrier).status==output::Status::Ok,"backlogged motion admitted");
    std::thread stop([&]{safety->stop();});
    while(!safety->stopped.load()) std::this_thread::yield();
    {std::lock_guard l(mutex);release=true;changed.notify_all();}stop.join();
    check(runtime.flush(std::chrono::seconds(1))==output::Status::Ok,"bounded drain completes without replay");
    core::UnifiedOutputFrame final;final.valid=true;final.sequence=3;
    check(runtime.finish(final,std::chrono::seconds(1))==output::Status::Ok,"empty final release and worker close");
    check(calls==1 && safety->suppressed_events==1 && safety->suppressed_motion_events==1 && desktop->statistics().successful==1,"stop suppresses backlog, only already in-flight call succeeds");
}
void basic_desktop_owned_lifecycle() {
    Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();std::vector<INPUT> sent;
    auto native=pc::make_win32_desktop_api([&](UINT n,LPINPUT p,int){sent.push_back(*p);return n;});
    auto desktop=std::make_shared<pc::DesktopSession>(native,true);app::ValidationApp app(registry,clock);
    app::ValidationRequest request{app::ValidationMode::Desktop,true,false};request.basic_controls=true;request.basic_desktop_authorized=true;
    check(app.start(request,[&]{return std::vector{dse::endpoint(t,clock)};},[&]{return desktop;})==output::Status::Ok,"actual Basic App -> native encoder with fake SendInput");
    auto r=dse::bytes(dse::capture[0].hex);r[1]=r[2]=r[3]=r[4]=128;r[5]=r[6]=0;r[8]=0x28;r[9]=r[10]=0;
    t->emit(r,100*ms,1);check(app.session().synchronize()==output::Status::Ok,"Space down delivered once");
    app.stop_desktop_motion();r[8]=0x48;dse::put_tick(r,3000);t->emit(r,101*ms,2);
    check(app.session().synchronize()==output::Status::Ok && app.session().shutdown()==output::Status::Ok,"stop permits up, suppresses new down, drains closes");
    check(sent.size()==2 && sent[0].type==INPUT_KEYBOARD && sent[0].ki.wVk==32 && !sent[0].ki.dwFlags &&
          sent[1].ki.wVk==32 && (sent[1].ki.dwFlags&KEYEVENTF_KEYUP),"only session Space down/up, no late E or global cleanup");
    check(!desktop->statistics().owned_held && !desktop->statistics().owned_release_failures,"nothing remains owned");
    std::cout<<"BASIC_DESKTOP_TIMING api_calls="<<desktop->api_call_timing().count
             <<" source_to_api="<<desktop->observation_to_api_return_timing().count<<'\n';
    check(desktop->api_call_timing().count==2 && desktop->observation_to_api_return_timing().count==2 &&
          desktop->statistics().first_success_return_ns &&
          desktop->statistics().last_success_return_ns>=desktop->statistics().first_success_return_ns,
          "ordered keyboard sends record API-call and source-observation timings without counting cleanup");
    desktop->close();check(sent.size()==2,"repeated close does not repeat releases");
    // Same production DesktopSession, accepted prefix followed by failure.
    unsigned attempts{};std::vector<pc::DesktopOperation> accepted;
    struct Fault final:pc::DesktopApi {
        unsigned& attempts;std::vector<pc::DesktopOperation>& accepted;
        Fault(unsigned& n,std::vector<pc::DesktopOperation>& a):attempts(n),accepted(a){}
        output::Status send(const pc::DesktopOperation& op) override {if(++attempts==2) return output::Status::Error;accepted.push_back(op);return output::Status::Ok;}
    };
    pc::DesktopSession failed(std::make_shared<Fault>(attempts,accepted),true);failed.open();
    output::Delivery delivery;delivery.frame.valid=true;delivery.frame.events={{core::EventKind::Keyboard,65,true,0,0},{core::EventKind::MouseButton,1,true,0,0}};
    check(failed.submit_delivery(delivery)==output::Status::Error && failed.progress().desktop_operations_accepted==1,"partial send is error, accepted prefix never replayed");
    failed.cancel();failed.close();failed.close();
    check(accepted.size()==2 && accepted[0].code==65 && accepted[0].pressed && accepted[1].code==65 && !accepted[1].pressed &&
          failed.statistics().owned_release_successful==1 && !failed.statistics().owned_held,"failure closes only confirmed held key, no failed mouse down release");
    struct Denied final:pc::DesktopApi {
        output::Status send(const pc::DesktopOperation& op) override{return op.pressed ? output::Status::Ok : output::Status::Error;}
    };
    pc::DesktopSession unavailable(std::make_shared<Denied>(),true);unavailable.open();delivery.frame.events.resize(1);
    check(unavailable.submit_delivery(delivery)==output::Status::Ok,"release-error setup");unavailable.close();
    check(unavailable.statistics().owned_release_failures==1 && unavailable.statistics().owned_held==1,"failed cleanup reported, not false release success");
}
void serve_owned_native_boundary() {
    const auto document=config::ProfileDocument::parse(R"({"schema_version":1,"id":"serve-fixture","name":"serve","basic_controls":{"layers":[],"bindings":[{"id":1,"enabled":true,"priority":0,"source":{"kind":"button","channel":0},"target":{"kind":"keyboard","code":70},"condition":{"mode":"direct","threshold_ns":1,"layer":null,"chord_buttons":[]},"processing":null,"axis_digital":null,"axis_motion":null}]}})");
    for(unsigned scenario=0;scenario<3;++scenario) {
        struct Native final:pc::DesktopApi {
            bool deny_release{},fail_once{};unsigned downs{},ups{};
            output::Status send(const pc::DesktopOperation& op) override {
                if(fail_once){fail_once=false;return output::Status::Error;}
                if(!op.pressed && deny_release)return output::Status::Error;
                if(op.pressed)++downs;else ++ups;return output::Status::Ok;
            }
        };
        Clock clock;input::GenericHidDriver driver;input::ProtocolRegistry registry;registry.add(driver);
        auto layout=description();auto transport=std::make_shared<Transport>();auto api=std::make_shared<Native>();
        auto desktop=std::make_shared<pc::DesktopSession>(api,true);app::ValidationApp application(registry,clock);
        app::ValidationRequest request;request.mode=app::ValidationMode::Desktop;request.input_authorized=true;
        request.basic_controls=true;request.basic_desktop_authorized=true;request.policy=app::SessionPolicy::BasicServe;
        request.desktop_duration_ms=0;request.user_profile=std::make_shared<config::ProfileDocument>(document);
        check(application.start(request,[&]{return std::vector{endpoint(transport,clock,&layout)};},[&]{return desktop;})==output::Status::Ok,"serve actual DesktopSession with native substitute");
        auto raw=report();raw[0]=1;transport->emit(raw,ms,1);check(application.session().synchronize()==output::Status::Ok && api->downs==1,"native owned down exactly once");
        if(scenario){api->deny_release=scenario==2;api->fail_once=scenario==1;raw[0]=0;transport->emit(raw,2*ms,2);check(application.session().synchronize()==output::Status::Error,"native release failure is terminal, not replay");}
        std::ostringstream log,errors;
        check(app::session_command('Q',true,true)==app::SessionCommand::Quit,"native substitute uses formal Q control");
        auto closed=app::finish_session(application,scenario ? "ERROR_OR_DISCONNECT":"QUIT_COMMAND",log);const auto& stats=desktop->statistics();
        const int code=app::complete_session_log(app::session_exit_code(application.session().stats(),closed,stats.owned_release_failures,stats.owned_held),log,errors);
        check(code==(scenario?4:0) && log.str().find("session_summary_complete=1")!=std::string::npos,"Q/failure exit and final logging reflect native release result");
        if(!scenario)check(closed==output::Status::Ok && api->ups==1 && stats.owned_held==0,"normal stop delivered owned release");
        else if(scenario==1)check(closed==output::Status::Error && api->downs==1 && api->ups==1 && stats.owned_release_successful==1 && stats.owned_held==0,"failure cleanup releases session key without repeating down");
        else check(closed==output::Status::Error && stats.owned_release_failures==1 && stats.owned_held==1,"persistent native denial explicitly reports unreleased owned state");
        desktop->close();check(api->downs==1,"repeated close never duplicates press");
    }
}
}
int main() {try {controlled_pc();partial_backend_failure();validation_windows_bootstrap();native_desktop_boundary();desktop_safety_and_partial_failure();queued_motion_stop();basic_desktop_owned_lifecycle();serve_owned_native_boundary();std::cout<<"controlled PC App PASS; real OS I/O=NONE\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
