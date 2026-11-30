#include "fixtures.h"
#include "hid_standard_roundtrip.h"
#include "app/windows_sources.h"
#include "app/validation.h"
#include "input/native_state.h"
#include "config/json.h"
#include <iostream>
using namespace mapper;
using namespace mapper::app::test;
namespace win=platform::windows;
namespace {
struct Api final:win::XInputApi {
    Clock& clock;std::atomic<unsigned> reads{};
    std::mutex gate_mutex;std::condition_variable gate;bool enabled{};
    bool unavailable{},multiple{},bad_value{},read_error{};
    bool extras{};
    explicit Api(Clock& c):clock(c){}
    input::DeviceCapabilities capabilities(unsigned) const override{return input::protocols::xbox_native_basic_capabilities(extras,extras);}
    void enable(){std::lock_guard lock(gate_mutex);enabled=true;gate.notify_all();}
    win::XInputResult available(unsigned slot) override {
        if(slot>0&&!(multiple&&slot==1))return win::XInputResult::Disconnected;
        return unavailable ? win::XInputResult::Error:win::XInputResult::Ok;
    }
    win::XInputResult read(unsigned,win::XInputSample& s) override {
        {std::unique_lock lock(gate_mutex);gate.wait(lock,[&]{return enabled;});}
        const auto i=reads.fetch_add(1);
        if(read_error&&i>=1)return win::XInputResult::Error;
        if(i>601)return win::XInputResult::Disconnected;
        {std::lock_guard lock(clock.mutex);clock.now=ms+i*5*ms;}
        s.update_id=42; // held input still publishes; no fake device updates
        s.state.sticks[2]=i<=600?1:0;s.state.buttons[0]=i<=600;
        s.state.triggers={0,1};s.state.hat=3;
        s.state.guide_supported=extras;s.state.guide_pressed=extras&&i<=600;s.state.battery_supported=extras;
        s.state.battery={extras,input::BatteryPowerState::Discharging,.7f};
        if(bad_value)s.state.triggers[0]=2;
        return win::XInputResult::Ok;
    }
};
struct Hid final:win::input::HidApi {
    unsigned opens{};bool synthetic{},dedicated{};input::HidInputDescription d=description();
    std::vector<input::DeviceCandidate> enumerate() override {
        input::DeviceCandidate c;c.identity={0x045e,0x02ea,1,1,5,0,input::Bus::Usb};c.locator.opaque="mock-usb-hid";
        if(synthetic)c.locator.opaque="mock-usb-IG_00-hid";
        if(dedicated){c.identity.vendor_id=0x054c;c.identity.product_id=0x0df2;}
        return {c};
    }
    bool describe_input(const input::PlatformDeviceLocator&,input::HidInputDescription& out) override {out=d;return true;}
    std::unique_ptr<win::input::HidEndpoint> open(const input::PlatformDeviceLocator&) override {++opens;throw std::runtime_error("duplicate HID reader forbidden");}
};
app::LogicalSources discover(Hid& hid,Clock& clock,input::ProtocolRegistry& registry,std::shared_ptr<Api> api) {
    return app::discover_windows_logical_sources(hid,clock,registry,{},[](const auto&){return "";},api);
}
config::ProfileDocument profile(bool guide=false) {
    auto json=config::json::parse(config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json").json());
    auto& b=std::get<config::json::Value::Array>(std::get<config::json::Value::Object>(std::get<config::json::Value::Object>(json.data).at("basic_controls").data).at("bindings").data);
    auto button=b[0],motion=b[14];auto& m=std::get<config::json::Value::Object>(motion.data);
    m["processing"]={nullptr};std::get<config::json::Value::Object>(m.at("source").data)["channel"]={config::json::Number{"2"}};
    std::get<config::json::Value::Object>(m.at("axis_motion").data)["counts_per_second"]={config::json::Number{"200"}};
    if(guide)std::get<config::json::Value::Object>(std::get<config::json::Value::Object>(button.data).at("source").data)["channel"]={config::json::Number{"10"}};
    b={button,motion};return config::ProfileDocument::parse(config::json::write(json));
}
void selection() {
    Clock clock;Hid hid;auto api=std::make_shared<Api>(clock);input::NativeStateDriver native;input::GenericHidDriver generic;input::ProtocolRegistry r;r.add(generic);r.add(native);
    auto s=discover(hid,clock,r,api);
    auto i=input::select_logical_device(s.devices,std::string("xinput-slot-0"));
    check(s.devices[i].driver_id==native.id(),"slot usable without audio or physical identity");
    check(s.endpoints[*s.devices[i].primary].candidate.device_class==input::SourceDeviceClass::SessionLogical,"honest session identity");
    check(s.devices[0].primary.has_value(),"standard HID not blocked by missing Container ID");
    const auto& identity=s.endpoints[*s.devices[i].primary].candidate.device.identity;
    check(!identity.vendor_id&&!identity.product_id&&identity.bus==input::Bus::Unknown,"slot never fabricates physical model or connection");
    hid.synthetic=true;s=discover(hid,clock,r,api);
    check(s.endpoints.size()==1&&s.devices[0].id=="xinput-slot-0","IG_ generic duplicate suppressed, only native publisher");
    input::protocols::Ps5DseDriver dse;r.add(dse);hid.dedicated=true;s=discover(hid,clock,r,api);
    check(s.endpoints.size()==2&&s.devices[0].driver_id==dse.id(),"specialized HID never suppressed or merged into XInput");
    hid.dedicated=hid.synthetic=false;
    api->multiple=true;s=discover(hid,clock,r,api);
    i=input::select_logical_device(s.devices,std::string("xinput-slot-1"));
    check(s.devices[i].driver_id==native.id(),"multiple slots separately selectable");
    api->unavailable=true;s=discover(hid,clock,r,api);
    check(s.endpoints.size()==1&&!s.source_diagnostics.empty(),"native failure retains normal HID fallback");
    check(hid.opens==0&&api->reads==0,"discovery never starts readers");
}
void extended_state() {
    Clock clock;Hid hid;hid.synthetic=true;input::NativeStateDriver native;input::GenericHidDriver generic;
    input::ProtocolRegistry registry;registry.add(native);registry.add(generic);
    auto api=std::make_shared<Api>(clock);api->extras=true;
    auto sources=discover(hid,clock,registry,api);check(sources.endpoints.size()==1,"extended native remains sole producer");
    const auto& endpoint=sources.endpoints.front();check(endpoint.candidate.device.capabilities.button_count==11&&endpoint.candidate.device.capabilities.battery,"runtime API capabilities published before open");
    input::protocols::XboxNativeBasic facts;facts.guide_supported=facts.guide_pressed=facts.battery_supported=true;
    facts.battery={true,input::BatteryPowerState::Discharging,.7f};input::UnifiedPhysicalInputFrame f;
    check(input::protocols::normalize_xbox_native_basic(facts,f)&&f.buttons.size()==11&&f.buttons[10]&&f.battery.level==.7f,"Guide/battery canonical values");
}
void portable_numbers() {
    input::protocols::XboxNativeBasic v;v.sticks={-1,1,1,-1};v.triggers={0,1};v.hat=9;input::UnifiedPhysicalInputFrame f;
    check(input::protocols::normalize_xbox_native_basic(v,f)&&f.axes==std::vector<std::int16_t>({-32768,-32768,32767,32767,-32768,32767}),"portable numbered endpoints, Y convention, independent LT/RT");
    v={};check(input::protocols::normalize_xbox_native_basic(v,f)&&f.axes[1]==0&&f.axes[3]==0,"no negative one center bias");
    v.triggers={.5,.25};check(input::protocols::normalize_xbox_native_basic(v,f)&&f.axes[4]==-1&&f.axes[5]==-16384,"unipolar carrier fractions");
    check(f.hid_description && f.hid_description->origin==input::HidInputDescription::Origin::ProtocolLogical &&
          f.hid_report_fields[f.buttons.size()+4].logical_value==128 &&
          f.hid_report_fields[f.buttons.size()+5].logical_value==64,
          "XInput sample exposes only its 8-bit trigger resolution as logical HID");
    hid_standard_roundtrip(f);
    f.sequence=1;f.timestamp_ns=1;
    core::InputState hid_state;
    core::SourceReference trigger{};trigger.kind=core::SourceKind::Axis;
    trigger.hid=core::HidFieldSelector{1,0x32,1,0,{core::HidCollectionSelector{1,5,0}}};
    const auto& consumed=hid_state.update({f.identity,0},f);
    check(consumed.channel(trigger).value>0,
          "XInput native reading enters the same Core HID consumer without a raw HID claim");
    check(f.capabilities.button_count==10&&!f.capabilities.gyro&&!f.capabilities.rumble,"no invented Guide/Share/paddles or device controls");
}
void lifecycle() {
    for(unsigned pass=0;pass<4;++pass) {
        Clock clock;Hid hid;auto api=std::make_shared<Api>(clock);api->read_error=pass==1;api->bad_value=pass==2;api->extras=pass==0;
        input::NativeStateDriver native;input::GenericHidDriver generic;input::ProtocolRegistry registry;registry.add(generic);registry.add(native);
        auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);app::ValidationRequest request;
        request.mode=app::ValidationMode::Desktop;request.basic_controls=request.input_authorized=request.basic_desktop_authorized=true;
        request.policy=app::SessionPolicy::BasicServe;request.user_profile=std::make_shared<config::ProfileDocument>(profile(pass==0));
        check(app.start(request,[&]{auto sources=discover(hid,clock,registry,api);const auto i=input::select_logical_device(sources.devices,std::string("xinput-slot-0"));return std::vector{std::move(sources.endpoints[*sources.devices[i].primary])};},[&]{return sink;})==output::Status::Ok,"same formal App Runtime, real Provider class with injected SDK facade");
        api->enable();
        const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(8);
        while(pass==3 ? app.session().stats().core_frames<2:!app.observation()->stopped()) {
            if(std::chrono::steady_clock::now()>=limit){std::cerr<<"pass="<<pass<<" reads="<<api->reads<<" core="<<app.session().stats().core_frames<<" failure="<<int(app.session().stats().failure)<<'\n';throw std::runtime_error("provider did not stop");}
            std::this_thread::yield();
        }
        app.session().synchronize();app.stop_desktop_motion();const auto closed=app.session().shutdown();
        if(pass==0 || pass==3) {
            check(closed==output::Status::Ok&&app.session().stats().final_release_delivered,"disconnect follows existing final release");
        }
        if(pass==0) {
            check(app.observation()->motion_statistics().net_x==600,"unchanged stick 3 logical seconds -> exact 600 counts, recenter stops");
            unsigned down=0,up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard){e.pressed?++down:++up;}
            check(down==1&&up==1,"held optional Guide one Down/Up through NativeState/Runtime/Core/App");
            check(app.session().stats().runtime_accepted==0&&app.session().stats().runtime_native_accepted>=600,"polled NativeState never fake RawReport");
        } else if(pass!=3)check(app.session().stats().input_errors==1,"read fault and malformed provider data fail-stop explicitly");
        if(pass==3) {
            check(app.session().stats().input_errors==0,"explicit stop is not an input error");
            unsigned down=0,up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard){e.pressed?++down:++up;}
            check(down==1&&up==1,"explicit stop releases held native key");
        }
        if(pass==1) {
            unsigned down=0,up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard){e.pressed?++down:++up;}
            check(down==1&&up==1&&app.session().stats().final_release_delivered,"held key released after input read error");
        }
        check(hid.opens==0,"no second OS HID reader");
    }
}
}
int main(){try{selection();extended_state();portable_numbers();lifecycle();std::cout<<"XInput real Provider / Mock API controlled fixture PASS; hardware NOT RUN\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
