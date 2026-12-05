#include "input/device_runtime.h"
#include "fixtures.h"
#include "app/validation.h"
#include "input/native_state.h"
#include "input/logical_devices.h"
#include "config/json.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <sstream>

using namespace mapper;
using namespace mapper::app::test;
namespace {
// Mock platform endpoint mirrors session-owned cleanup, not another Runtime.
struct OwnedSink final : output::SessionAdapter {
    Sink sink;std::set<std::uint16_t> held;unsigned released_on_close{};
    bool fail_submit{};
    output::Status open() override {return sink.open();}
    output::Capabilities capabilities() const override {return sink.capabilities();}
    output::Status submit_delivery(const output::Delivery& d) override {
        if(fail_submit) return output::Status::Error;
        const auto result=sink.submit_delivery(d);
        if(result==output::Status::Ok) {
            const auto delivered=sink.copy();
            for(const auto& e:delivered.back().frame.events)
                if(e.kind==core::EventKind::Keyboard){if(e.pressed)held.insert(e.code);else held.erase(e.code);}
        }
        return result;
    }
    output::Status drain(std::chrono::milliseconds t) override {return sink.drain(t);}
    void cancel() noexcept override {sink.cancel();}
    void close() noexcept override {released_on_close+=static_cast<unsigned>(held.size());held.clear();sink.close();}
};
struct NativeTransport final : input::DeviceTransport {
    Receive callback{};void* context{};
    bool opened{},reading{},reject_open{},advertise_native{true};unsigned starts{},closes{},io_calls{};
    bool open(const input::PlatformDeviceLocator&) override {return opened=!reject_open;}
    void close() noexcept override {opened=false;reading=false;++closes;}
    input::TransportCapabilities available_capabilities() const noexcept override {return advertise_native?input::capability(input::TransportCapability::NativeState):0;}
    int get_feature(std::span<std::uint8_t>) override {++io_calls;return -1;}
    int send_feature(std::span<const std::uint8_t>) override {++io_calls;return -1;}
    int write(std::span<const std::uint8_t>) override {++io_calls;return -1;}
    bool start_receiving(void* p,Receive cb) override {if(reading)return false;context=p;callback=cb;++starts;return reading=true;}
    void stop_receiving() noexcept override {reading=false;}
    bool arm_report_wait() override {return false;}
    input::ReportWaitStatus wait_next_report(input::OwnedRawReport&,std::uint32_t) override {return input::ReportWaitStatus::Cancelled;}
    void finish_report_wait() noexcept override {}
    void cancel_report_wait() noexcept override {}
    void emit(const input::UnifiedPhysicalInputFrame& state) {
        check(reading,"native source must be owned and started");
        callback(context,{input::TransportEventKind::NativeState,{},&state});
    }
    void end(bool error=false) {callback(context,{error?input::TransportEventKind::Error:input::TransportEventKind::Disconnected,{}});}
};
input::ProtocolCandidate candidate(std::string key="physical-A") {
    input::ProtocolCandidate c;c.source_kind=input::InputSourceKind::NativeState;
    c.physical_id=key;c.device_class=input::SourceDeviceClass::Physical;
    c.device.identity={0x1234,0x5678,1,0,0,0,input::Bus::Unknown}; // not an Xbox identity fixture
    c.device.locator.opaque="native-mock-"+key;c.device.capabilities={43,10,3};return c;
}
input::UnifiedPhysicalInputFrame snapshot(const input::ProtocolCandidate& c,std::uint64_t seq,std::uint64_t at,
                                        double axis=0,bool held=false,std::uint64_t update=42) {
    input::UnifiedPhysicalInputFrame f;f.capabilities=c.device.capabilities;f.valid=true;f.sequence=seq;f.timestamp_ns=at;
    f.buttons.resize(f.capabilities.button_count);f.axes.resize(f.capabilities.axis_count);f.hats.resize(f.capabilities.hat_count);
    f.buttons[42]=held;
    check(input::normalize_native_axis(axis,input::NativeAxisDomain::Signed,f.axes[9]),"signed native normalization");
    check(input::normalize_native_axis(0,input::NativeAxisDomain::Unipolar,f.axes[4]) &&
          input::normalize_native_axis(1,input::NativeAxisDomain::Unipolar,f.axes[5]),"independent trigger carrier conversion");
    f.provenance={input::InputOrigin::PolledSnapshot,true,update};return f;
}
config::ProfileDocument user_profile() {
    auto original=config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json");
    auto json=config::json::parse(original.json());
    auto& basic=std::get<config::json::Value::Object>(std::get<config::json::Value::Object>(json.data).at("basic_controls").data);
    auto& bindings=std::get<config::json::Value::Array>(basic.at("bindings").data);
    auto button=bindings[0],motion=bindings[14];
    std::get<config::json::Value::Object>(std::get<config::json::Value::Object>(button.data).at("source").data)["channel"]={config::json::Number{"42"}};
    auto& object=std::get<config::json::Value::Object>(motion.data);
    std::get<config::json::Value::Object>(object.at("source").data)["channel"]={config::json::Number{"9"}};
    object["processing"]={nullptr};
    std::get<config::json::Value::Object>(object.at("axis_motion").data)["counts_per_second"]={config::json::Number{"200"}};
    bindings={button,motion};return config::ProfileDocument::parse(config::json::write(json));
}
void numeric_and_capabilities() {
    std::int16_t v=123;
    check(input::normalize_native_axis(-1,input::NativeAxisDomain::Signed,v)&&v==-32768,"signed negative endpoint");
    check(input::normalize_native_axis(1,input::NativeAxisDomain::Signed,v)&&v==32767,"signed positive endpoint");
    check(input::normalize_native_axis(0,input::NativeAxisDomain::Signed,v)&&v==0,"signed neutral exact");
    check(input::normalize_native_axis(0,input::NativeAxisDomain::Unipolar,v)&&v==-32768,"unipolar rest full carrier minimum");
    check(input::normalize_native_axis(.5,input::NativeAxisDomain::Unipolar,v)&&v==-1,"unipolar quantized midpoint");
    check(input::normalize_native_axis(1,input::NativeAxisDomain::Unipolar,v)&&v==32767,"unipolar full endpoint");
    v=123;for(double bad:{-2.,2.,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()})
        check(!input::normalize_native_axis(bad,input::NativeAxisDomain::Signed,v)&&v==123,"reject nonfinite/out-of-domain without changing output");
    input::NativeStateDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    Clock clock;NativeTransport transport;auto c=candidate();c.device.capabilities.gyro=true;c.device.capabilities.accel=true;
    c.device.capabilities.touch_contacts=1;c.device.capabilities.battery=true;
    input::DeviceRuntime runtime(transport,clock,registry);std::vector<input::UnifiedPhysicalInputFrame> frames;
    check(runtime.open(c,[&](const auto& f){frames.push_back(f);}),"native instance opens in same Runtime");
    auto f=snapshot(c,1,2*ms);f.hats[2]=3;f.touch={{true,.2f,.3f,.4f}};
    f.battery={true,input::BatteryPowerState::Discharging,.75f};f.gyro={1,2,3};f.accel={4,5,6};
    input::SensorSample sample;sample.timestamp_ns=ms;sample.source_arrival_timestamp_ns=2*ms;sample.gyro=f.gyro;sample.accel=f.accel;
    f.sensor_samples={sample,sample};f.sensor_samples.back().timestamp_ns=2*ms;f.sensor_timestamp_ns=2*ms;
    transport.emit(f);
    check(frames.size()==1 && frames[0].axes[4]==-32768 && frames[0].axes[5]==32767 && frames[0].hats[2]==3 &&
          frames[0].sensor_samples.size()==2 && frames[0].touch[0].active && frames[0].battery.level==.75f,
          "native extras/high channels preserved, not invented or collapsed");
    check(frames[0].sensor_samples[0].source_report_sequence==0 && frames[0].sensor_samples[0].provenance.origin==input::InputOrigin::PolledSnapshot &&
          runtime.accepted_reports()==0 && runtime.accepted_native_states()==1 && !transport.io_calls,"native provenance never counts as HID report or sends device writes");
    f.sequence=2;f.timestamp_ns=3*ms;f.provenance={input::InputOrigin::NativeUpdate,false,0};transport.emit(f);
    check(frames.size()==2 && frames[1].provenance.origin==input::InputOrigin::NativeUpdate,
          "explicit API update and provider poll are distinct sources, both supported");
    runtime.close();check(!transport.reading&&!transport.opened,"normal resource cleanup");
}
void sustained_formal_app() {
    Clock clock;input::NativeStateDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto transport=std::make_shared<NativeTransport>();auto c=candidate();auto document=user_profile();
    auto sink=std::make_shared<Sink>();app::ValidationApp application(registry,clock);
    app::ValidationRequest request;request.input_authorized=true;request.basic_controls=true;
    request.user_profile=std::make_shared<config::ProfileDocument>(document);
    // Real production App + adapter interfaces, only source and native submission are Mock.
    request.mode=app::ValidationMode::Desktop;request.basic_desktop_authorized=true;request.policy=app::SessionPolicy::BasicServe;
    check(application.start(request,[&]{return std::vector{app::InputEndpoint{1,transport,&clock,c,{}}};},[&]{return sink;})==output::Status::Ok,"typed User Profile through formal App");
    for(unsigned i=0;i<=600;++i) {
        auto f=snapshot(c,i+1,i*5*ms,1,i>=10&&i<100,i<10?42:i<100?43:44);
        transport->emit(f);check(application.session().synchronize()==output::Status::Ok,"every held-state poll reaches existing Core");
    }
    auto stats=application.observation()->motion_statistics();
    check(stats.net_x==600 && stats.absolute_x==600 && stats.net_y==0 && stats.nonzero_events==600,"200 counts/sec * 3 seconds, unchanged stick keeps moving");
    unsigned down{},up{};for(const auto& d:sink->copy())for(const auto& e:d.frame.events)
        if(e.kind==core::EventKind::Keyboard){if(e.pressed)++down;else ++up;}
    check(down==1&&up==1,"held button never repeats Down; sampled press/release retained");
    auto centered=snapshot(c,602,3005*ms);transport->emit(centered);application.session().synchronize();
    for(unsigned i=1;i<=20;++i){auto f=snapshot(c,602+i,(3005+i*5)*ms);transport->emit(f);application.session().synchronize();}
    check(application.observation()->motion_statistics().net_x==601,"recenter promptly stops with no residual motion");
    // Nonuniform source time, residuals and sign, no fixed 1 ms assumption.
    transport->emit(snapshot(c,623,3110*ms,-.5));application.session().synchronize();
    transport->emit(snapshot(c,624,3117*ms,-.5));application.session().synchronize();
    transport->emit(snapshot(c,625,3128*ms,-.5));application.session().synchronize();
    check(application.observation()->motion_statistics().net_x==600,"first observation rebases velocity; 7+11 ms at negative half-speed emits -1 count with residual");
    transport->end();application.session().synchronize();check(application.observation()->stopped(),"disconnect reaches same App terminal observation");
    application.stop_desktop_motion();check(application.session().shutdown()==output::Status::Ok,"native disconnect final release uses same shutdown");
    const auto final=application.session().stats();
    check(final.runtime_accepted==0 && final.runtime_native_accepted==625 && final.final_release_delivered && transport->starts==1 && !transport->io_calls,
          "one source, native counter distinct from report counter");
    std::ostringstream log;application.observation()->print(log);
    check(log.str().find("raw_reports=0")!=std::string::npos && log.str().find("native_poll_snapshots=625")!=std::string::npos &&
          log.str().find("native_observed_update_id_changes=3")!=std::string::npos && log.str().find("native_hardware_report_rate=UNKNOWN")!=std::string::npos,
          "poll sample count not disguised as hardware update/report rate");
}
void ownership_and_fail_stop() {
    Clock clock;input::NativeStateDriver native;input::GenericHidDriver generic;input::ProtocolRegistry registry;registry.add(native);registry.add(generic);
    auto c=candidate();auto unknown=c;unknown.device_class=input::SourceDeviceClass::Unknown;
    check(!registry.select(unknown).driver,"native physical classification required");
    unknown=c;unknown.physical_id.clear();check(!registry.select(unknown).driver,"slot/index-only identity cannot open");
    unknown=c;unknown.device_class=input::SourceDeviceClass::Virtual;check(!registry.select(unknown).driver,"known virtual device never becomes input");
    NativeTransport t1,t2;input::DeviceRuntime r1(t1,clock,registry),r2(t2,clock,registry);
    NativeTransport unsupported;unsupported.advertise_native=false;input::DeviceRuntime unsupported_runtime(unsupported,clock,registry);
    check(!unsupported_runtime.open(c,[](const auto&) {}) && unsupported.starts==0,"required native capability must exist before starting source");
    check(r1.open(c,[](const auto&){}),"first authoritative source");
    check(!r2.open(c,[](const auto&){}),"same physical source cannot publish twice across Runtime instances");
    auto raw=c;raw.source_kind=input::InputSourceKind::RawReport;auto layout=description();raw.hid_description=&layout;raw.device.identity.usage_page=1;raw.device.identity.usage=5;
    Transport raw_transport;input::DeviceRuntime raw_runtime(raw_transport,clock,registry);
    check(!raw_runtime.open(raw,[](const auto&){}),"related raw HID cannot compete with native physical owner");
    r1.close();check(r2.open(c,[](const auto&){}),"lease released on close; explicit reconnect can open");
    std::vector<input::UnifiedPhysicalInputFrame> states;r2.close();
    check(r2.open(c,[&](const auto& f){states.push_back(f);}),"reconnect fresh time/sequence");
    t2.emit(snapshot(c,1,0));check(states.size()==1,"reconnect restarts sequence at one");r2.close();
    auto missing=c;missing.device.locator.opaque="unknown-native";std::vector<input::IdentifiedInterface> interfaces={{c,c.physical_id},{raw,raw.physical_id}};
    auto logical=input::logical_devices(interfaces,registry);
    check(logical.size()==1&&logical[0].primary&&logical[0].driver_id=="native-state","same verified physical group selects native over generic fallback");
    interfaces.push_back({missing,"wrong-key"});logical=input::logical_devices(interfaces,registry);
    check(logical.back().rejection=="NATIVE_PHYSICAL_ID_UNVERIFIED","mismatched identity association rejected, not guessed");
    for(int fault=0;fault<6;++fault) {
        auto transport=std::make_shared<NativeTransport>();auto sink=std::make_shared<OwnedSink>();app::Orchestrator session(registry,clock);
        auto button=binding(1,core::SourceKind::Button,42,core::TargetKind::Keyboard,32);core::BasicProfile p;p.bindings={button};
        check(session.start(p,{{{1,output::all_families,sink}}},{{1,transport,&clock,c,{}}})==output::Status::Ok,"fault rig formal start");
        transport->emit(snapshot(c,1,ms,0,true));check(session.synchronize()==output::Status::Ok,"owned down setup");
        auto bad=snapshot(c,2,2*ms,0,false);
        if(fault==0)bad.provenance.origin=input::InputOrigin::RawReport;
        if(fault==1)bad.timestamp_ns=ms;
        if(fault==2)bad.sequence=4;
        if(fault==3)bad.axes.pop_back();
        if(fault==4)bad.hats[2]=16;
        if(fault==5)bad.timestamp_ns=0;
        transport->emit(bad);check(session.synchronize()==output::Status::Error,"malformed/ordering/time native source fail-stops even outside Serve");
        check(session.shutdown()==output::Status::Error && !transport->reading && !transport->opened &&
              session.stats().runtime_decode_failures==1,"real failure not disguised as normal shutdown");
        check(sink->held.empty() && sink->released_on_close==1,"Mock platform close cleans only owned key after fail-stop");
    }
    // Simultaneous same-model physical devices remain distinct; shared target ownership.
    auto a=std::make_shared<NativeTransport>(),b=std::make_shared<NativeTransport>();auto sink=std::make_shared<Sink>();
    auto cb=candidate("physical-B");app::Orchestrator session(registry,clock);core::BasicProfile p;
    p.bindings={binding(1,core::SourceKind::Button,42,core::TargetKind::Keyboard,32)};
    check(session.start(p,{{{1,output::all_families,sink}}},{{1,a,&clock,c,{}},{2,b,&clock,cb,{}}})==output::Status::Ok,"two actual physical identities not merged by VID/PID");
    a->emit(snapshot(c,1,ms,0,true));session.synchronize();b->emit(snapshot(cb,1,ms,0,true));session.synchronize();
    a->emit(snapshot(c,2,2*ms));session.synchronize();check(sink->copy().back().frame.events.empty(),"other native source still owns shared key");
    b->end(true);session.synchronize();check(session.stats().input_errors==1 && !sink->copy().back().frame.events.back().pressed,"native input error terminal releases shared owner");
    check(session.shutdown()==output::Status::Ok && session.stats().final_release_delivered,"input error diagnostic distinct from cleanup success");
    // Explicit application stop/reload, output failure and same-source ownership checks.
    auto t=std::make_shared<NativeTransport>();auto owned=std::make_shared<OwnedSink>();app::Orchestrator lifecycle(registry,clock);
    check(lifecycle.start(p,{{{1,output::all_families,owned}}},{{1,t,&clock,c,{}}})==output::Status::Ok,"lifecycle open");
    t->emit(snapshot(c,1,ms,0,true));lifecycle.synchronize();
    auto replacement=p;replacement.bindings[0].target.channel=70;
    check(lifecycle.replace_profile(replacement)==output::Status::Ok && lifecycle.synchronize()==output::Status::Ok &&
          owned->held.size()==1 && owned->held.contains(70),"native Profile switch releases old key and preserves new ownership");
    check(lifecycle.shutdown()==output::Status::Ok && owned->held.empty(),"native normal stop final release");
    app::Orchestrator pulse(registry,clock);auto pulse_sink=std::make_shared<Sink>();
    check(pulse.start(p,{{{1,output::all_families,pulse_sink}}},{{1,t,&clock,c,{}}})==output::Status::Ok,"native history pulse start");
    for(unsigned i=0;i<3;++i) {
        auto f=snapshot(c,i+1,(1000+i*125)*1000,0,i==1);f.provenance={input::InputOrigin::NativeUpdate,true,i};
        t->emit(f);pulse.synchronize();
    }
    const auto edges=pulse_sink->copy();
    check(edges.size()==3 && edges[1].frame.events.size()==1 && edges[1].frame.events[0].pressed &&
          edges[2].frame.events.size()==1 && !edges[2].frame.events[0].pressed,
          "125 microsecond short press supplied by API history is never state-merged away");
    check(pulse.shutdown()==output::Status::Ok,"short API event sequence closes");
    app::Orchestrator rejected(registry,clock);
    auto alias=c;alias.device.locator.opaque="different-locator-same-physical";
    check(rejected.start(p,{{{1,output::all_families,std::make_shared<Sink>()}}},
          {{1,t,&clock,c,{}},{2,std::make_shared<NativeTransport>(),&clock,alias,{}}})==output::Status::Invalid,
          "App admission rejects multiple publishers of same physical key");
    raw.physical_id.clear();raw.device.locator.opaque="raw-unknown";
    check(rejected.start(p,{{{1,output::all_families,std::make_shared<Sink>()}}},
          {{1,t,&clock,c,{}},{2,std::make_shared<Transport>(),&clock,raw,{}}})==output::Status::Invalid,
          "mixed native/HID sources cannot bypass unknown physical correlation");
    auto failed=std::make_shared<OwnedSink>();app::Orchestrator output_failure(registry,clock);
    check(output_failure.start(p,{{{1,output::all_families,failed}}},{{1,t,&clock,c,{}}})==output::Status::Ok,"output failure native open");
    t->emit(snapshot(c,1,ms,0,true));output_failure.synchronize();failed->fail_submit=true;
    t->emit(snapshot(c,2,2*ms));check(output_failure.synchronize()==output::Status::Error,"backend failure preserved on native path");
    check(output_failure.shutdown()==output::Status::Error && failed->held.empty() && failed->released_on_close==1,
          "output failure fallback delegates owned cleanup to endpoint");
}
void independent_trigger_mapping() {
    Clock clock;input::NativeStateDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto c=candidate();auto t=std::make_shared<NativeTransport>();auto sink=std::make_shared<Sink>();
    core::BasicProfile p;auto left=binding(1,core::SourceKind::Axis,4,core::TargetKind::Keyboard,70);
    auto right=binding(2,core::SourceKind::Axis,5,core::TargetKind::MouseButton,1);
    left.axis_digital=core::AxisDigitalConfig{core::processing::Domain::Unipolar,1,.5};right.axis_digital=left.axis_digital;
    auto hat=binding(3,core::SourceKind::Hat,2,core::TargetKind::Keyboard,87);hat.source.hat_mask=1;p.bindings={left,right,hat};
    app::Orchestrator app(registry,clock);
    check(app.start(p,{{{1,output::all_families,sink}}},{{1,t,&clock,c,{}}})==output::Status::Ok,"independent trigger/hat formal start");
    auto emit=[&](unsigned seq,double l,double r,std::uint8_t direction) {
        auto f=snapshot(c,seq,seq*ms);f.hats[2]=direction;
        check(input::normalize_native_axis(l,input::NativeAxisDomain::Unipolar,f.axes[4]) &&
              input::normalize_native_axis(r,input::NativeAxisDomain::Unipolar,f.axes[5]),"separate native trigger normalization");
        t->emit(f);check(app.synchronize()==output::Status::Ok,"same Core unipolar digital thresholds");
    };
    emit(1,0,0,0);check(sink->copy().back().frame.events.empty(),"both resting triggers create no Down");
    emit(2,.75,1,3);auto both=sink->copy().back().frame.events;
    check(both.size()==3 && both[0].pressed && both[1].pressed && both[2].pressed,"both triggers plus diagonal-up contribution active");
    emit(3,0,1,2);auto release=sink->copy().back().frame.events;
    check(release.size()==2 && !release[0].pressed && !release[1].pressed,"left trigger and up direction release without releasing held right trigger");
    emit(4,0,0,0);auto last=sink->copy().back().frame.events;
    check(last.size()==1 && last[0].kind==core::EventKind::MouseButton && !last[0].pressed,"right trigger independently releases mouse button");
    check(app.shutdown()==output::Status::Ok,"trigger/hat final release");
}
}
int main(){try{numeric_and_capabilities();sustained_formal_app();ownership_and_fail_stop();independent_trigger_mapping();std::cout<<"Native-state input seam Mock PASS; Xbox SDK/hardware NOT RUN\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
