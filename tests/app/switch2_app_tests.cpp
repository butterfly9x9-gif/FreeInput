#include "fixtures.h"
#include "hid_standard_roundtrip.h"
#include "app/validation.h"
#include "input/protocols/switch2.h"
#include "input/joycon_pair.h"
#include "input/device_runtime.h"
#include "config/json.h"
#include <iostream>
using namespace mapper;
using namespace mapper::app::test;
namespace {
struct Endpoint final : input::DeviceTransport,input::UsbControlIO,input::UsbBulkIO {
    Receive callback{};void* context{};
    bool reading{},claimed{},missing{},short_flash{},fail_write{},short_write{},invalid_bias{};
    unsigned claims{},releases{},starts{},writes{},controls{};
    std::vector<std::uint8_t> reply;
    std::size_t offset{};
    bool open(const input::PlatformDeviceLocator&) override {return true;}
    void close() noexcept override {reading=false;}
    input::TransportCapabilities available_capabilities() const noexcept override {
        using input::TransportCapability;return input::capability(TransportCapability::HidIo)|
            (missing ? 0:input::capability(TransportCapability::UsbControlIo)|input::capability(TransportCapability::UsbBulkIo));
    }
    input::UsbControlIO* usb_control_io() noexcept override {return missing ? nullptr:this;}
    input::UsbBulkIO* usb_bulk_io() noexcept override {return missing ? nullptr:this;}
    int get_feature(std::span<std::uint8_t>) override {return -1;}
    int send_feature(std::span<const std::uint8_t>) override {return -1;}
    int write(std::span<const std::uint8_t>) override {throw std::runtime_error("not a HID setup protocol");}
    bool start_receiving(void* p,Receive r) override {context=p;callback=r;++starts;return reading=true;}
    void stop_receiving() noexcept override {reading=false;}
    bool arm_report_wait() override {return false;}
    input::ReportWaitStatus wait_next_report(input::OwnedRawReport&,std::uint32_t) override {return input::ReportWaitStatus::Timeout;}
    void finish_report_wait() noexcept override {}
    void cancel_report_wait() noexcept override {}
    bool claim_interface(std::uint8_t n) override {check(n==1&&!claimed,"one USB claim");++claims;return claimed=true;}
    void release_interface(std::uint8_t n) noexcept override {if(n==1&&claimed){claimed=false;++releases;}}
    int control_transfer(std::uint8_t,std::uint8_t,std::uint16_t,std::uint16_t,std::span<std::uint8_t>,std::uint32_t) override {++controls;return -1;}
    std::vector<input::UsbEndpointInfo> bulk_endpoints() const override {return {{1,1,64},{1,0x81,64},{2,2,64}};}
    int transfer(std::uint8_t ep,std::span<std::uint8_t> b,std::uint32_t) override {
        check(claimed,"USB transfer requires session claim");
        if(ep&0x80) {
            const auto n=std::min(b.size(),reply.size()-offset);
            std::copy_n(reply.begin()+offset,n,b.begin());offset+=n;return static_cast<int>(n);
        }
        ++writes;if(fail_write)return -1;if(short_write)return 1;
        reply.assign(b[0]==2 ? (short_flash ? 64:80):8,0);offset=0;
        if(b[0]==2) {
            auto* data=reply.data()+16;
            const auto address=unsigned(b[12])|(unsigned(b[13])<<8)|(unsigned(b[14])<<16);
            if(address==0x13040 && invalid_bias){data[4]=0;data[5]=0;data[6]=0xc0;data[7]=0x7f;}
            if(address==0x13080 || address==0x130c0) {
                auto put=[&](unsigned at,unsigned x,unsigned y){data[at]=std::uint8_t(x);data[at+1]=std::uint8_t((x>>8)|(y<<4));data[at+2]=std::uint8_t(y>>4);};
                put(40,2048,2048);put(43,1024,1024);put(46,1024,1024);
            }
        }
        return static_cast<int>(b.size());
    }
    void emit(std::array<std::uint8_t,64> b,std::uint64_t seq) {
        check(reading,"HID sole reader active");callback(context,{input::TransportEventKind::Report,{b,seq*4*ms,seq}});
    }
};
input::ProtocolCandidate candidate(std::uint16_t product=0x2069) {
    input::ProtocolCandidate c;c.device.identity={0x057e,product,1,1,5,0,input::Bus::Usb};
    c.physical_id="switch2-fixture";c.device_class=input::SourceDeviceClass::Physical;
    c.device.locator.opaque="switch2-fixture-hid";return c;
}
std::array<std::uint8_t,64> report(std::uint32_t tick,bool down=true) {
    std::array<std::uint8_t,64> b{};b[5]=down ? 1:0;b[7]=down ? 2:0;
    b[11]=0;b[12]=8;b[13]=128;b[14]=0;b[15]=8;b[16]=128;
    for(unsigned i=0;i<4;++i)b[0x2b+i]=std::uint8_t(tick>>(i*8));
    b[0x32]=0x10;b[0x38]=0x10;return b;
}
config::ProfileDocument profile() {
    auto json=config::json::parse(config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json").json());
    auto& root=std::get<config::json::Value::Object>(json.data);
    auto& bindings=std::get<config::json::Value::Array>(std::get<config::json::Value::Object>(root.at("basic_controls").data).at("bindings").data);
    bindings.resize(1);return config::ProfileDocument::parse(config::json::write(json));
}
void formal_app() {
    for(const auto product:{0x2069,0x2067,0x2066})
    for(unsigned failure=0;failure<9;++failure) {
        input::protocols::Switch2UsbDriver driver;input::GenericHidDriver generic;
        input::ProtocolRegistry registry;registry.add(driver);registry.add(generic);Clock clock;
        auto t=std::make_shared<Endpoint>();auto sink=std::make_shared<Sink>();
        t->missing=failure==2;t->short_flash=failure==3;t->short_write=failure==4;
        t->fail_write=failure==5;t->invalid_bias=failure==6;
        app::ValidationApp application(registry,clock);app::ValidationRequest r;
        r.input_authorized=r.basic_controls=true;r.input_initialization_authorized=failure!=1;
        r.mode=app::ValidationMode::Desktop;r.basic_desktop_authorized=true;r.policy=app::SessionPolicy::BasicServe;
        r.user_profile=std::make_shared<config::ProfileDocument>(profile());
        auto layout=description();auto c=candidate(static_cast<std::uint16_t>(product));c.hid_description=&layout;
        const auto result=application.start(r,[&]{return std::vector{app::InputEndpoint{1,t,&clock,c,{}}};},[&]{return sink;});
        if(failure>0 && failure<7) {
            check(result!=output::Status::Ok,"unauthorized/missing/short setup must fail");
            check(application.session().stats().core_frames==0,"no mapping from partial initialization");
            const auto diagnostic=application.session().stats().input_initialization_diagnostic;
            if(failure==2)check(diagnostic.find("INPUT_TRANSPORT_CAPABILITY_MISSING")!=std::string::npos,"missing USB capability has an actionable diagnostic");
            if(failure>=3&&failure<=5)check(diagnostic.find("SWITCH2_CALIBRATION_READ_FAILED")!=std::string::npos,"failed calibration IO identifies initialization failure");
            if(failure==6)check(diagnostic.find("SWITCH2_CALIBRATION_INVALID")!=std::string::npos,"invalid factory calibration is not reported as ready");
            if(failure<3)check(t->writes==0,"no USB commands without authorization or capability");
            check(!t->claimed&&!t->reading,"failed setup releases session interface and reader");continue;
        }
        check(result==output::Status::Ok&&t->writes==17&&t->starts==1,"seven flash reads, ten exact setup commands, one reader");
        for(unsigned i=1;i<=107;++i){auto b=report(i*4000);if(product==0x2067)b[7]=1;
            t->emit(b,i);const auto status=application.session().synchronize();
            if(status!=output::Status::Ok)throw std::runtime_error(
                "formal Input Core Output product="+std::to_string(product)+
                " report="+std::to_string(i)+" status="+std::to_string(int(status))+
                " core_frames="+std::to_string(application.session().stats().core_frames));}
        if(failure>=7)t->callback(t->context,{failure==8 ? input::TransportEventKind::Error:input::TransportEventKind::Disconnected,{}});
        else t->emit(report(108*4000,false),108);
        application.session().synchronize();
        application.stop_desktop_motion();check(application.session().shutdown()==output::Status::Ok,"normal final release");
        unsigned down=0,up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard){e.pressed ? ++down:++up;}
        check(down==1&&up==1,"held input and sensor reports do not duplicate edges");
        check(t->claims==1&&t->releases==1&&t->controls==0,"owned USB release and no control writes");
        check(application.observation()->samples()==(failure>=7 ? 3:4),"SDL sensor readiness then every measured sample");
        check(application.session().stats().input_errors==(failure==8 ? 1u:0u),"read faults remain failures distinct from successful release");
    }
}
void parsing_and_policy() {
    input::protocols::Switch2UsbDriver driver;
    check(driver.matches(candidate()),"Switch2 USB match");
    using Role=input::ProtocolDriver::PairRole;
    check(driver.pair_role(candidate(0x2067))==Role::JoyCon2Left &&
          driver.pair_role(candidate(0x2066))==Role::JoyCon2Right &&
          driver.pair_role(candidate(0x2069))==Role::None &&
          input::compatible_joycon_pair(Role::JoyCon2Left,Role::JoyCon2Right) &&
          !input::compatible_joycon_pair(Role::JoyCon1Left,Role::JoyCon2Right),
        "protocol-owned Switch 2 Joy-Con roles cannot be mixed with Pro or generation one");
    auto c=candidate();c.device.identity.bus=input::Bus::Bluetooth;check(!driver.matches(c),"Bluetooth not claimed");
    c=candidate();c.device_class=input::SourceDeviceClass::Virtual;check(!driver.matches(c),"virtual source excluded");
    std::array<std::uint8_t,16> flash{2,0x91,0,1,0,8,0,0,0,0,0,0,0x40,0x30,1,0};
    check(driver.permits_input_usb_bulk({1,1,64},flash,1000),"specific read-only flash request allowed");
    flash[0]=3;check(!driver.permits_input_usb_bulk({1,1,64},flash,1000),"not arbitrary USB writes");
    check(!driver.permits_input_usb_interface(0)&&!driver.permits_input_usb_interface(2),"interface whitelist");
    check(!driver.permits_input_usb_bulk({2,0x81,64},flash,100),"no foreign interface");
    check(!driver.permits_input_usb_bulk({1,0x81,64},flash,0),"bounded timeout required");
    for(auto product:{0x2069,0x2067,0x2066}) {
        Clock clock;Endpoint t;input::ProtocolRegistry registry;registry.add(driver);
        input::DeviceRuntime runtime(t,clock,registry);input::UnifiedPhysicalInputFrame f;
        check(runtime.open(candidate(static_cast<std::uint16_t>(product)),[&](const auto& v){f=v;}),"same Runtime for each physical unit");
        for(unsigned i=1;i<=106;++i){t.emit(report(i*4000),i);
            if(i==1){check(f.hid_description && f.hid_report_fields.size()==f.hid_description->fields.size() &&
                          f.hid_sensor_sample_times.empty(),"Switch 2 pre-ready HID sensor slots are null");
                      hid_standard_roundtrip(f);}}
        check(f.sensor_samples.size()==1,"calibrated sensor published after measured counter coefficient");
        { core::CoreProcessor consumer(core::BasicProfile{});
          consumer.process(f); }
        check(f.hid_description && f.hid_sensor_sample_times.size()==2 &&
              f.hid_report_fields.size()==f.hid_description->fields.size(),
              "Switch 2 calibrated sample and provenance use same logical HID report");
        hid_standard_roundtrip(f);
        const auto a=f.sensor_samples[0].measurement_time->timestamp_ns;
        auto b=report(107*4000);b[8]=3;t.emit(b,107);
        check(f.sensor_samples[0].measurement_time->timestamp_ns-a==4*ms,"native sample dt, not report count clock");
        const auto rate=4096.f*34.8f/32767.f;
        const auto accel=4096.f*9.80665f*8.f/32767.f;
        const auto axis=product==0x2069 ? 0:2;
        const float sign=product==0x2067 ? -1.f:1.f;
        check(std::abs(f.accel[axis]-sign*accel)<0.00001f,"exact SDL acceleration units and physical axis transform");
        check(std::abs(f.gyro[axis]-sign*rate)<0.00001f,"exact SDL angular-rate units and calibration axes");
        check(f.axes.size()==(product==0x2069 ? 6:2),"no imaginary second stick on JoyCon2");
        check(f.hats.size()==(product==0x2066 ? 0:1),"no imaginary right JoyCon hat");
        check(f.buttons.back(),"rear grip retained");
        b[product==0x2066 ? 15:12]=0x0a;t.emit(b,108);
        check(f.axes[0]==16383,"factory-calibrated half stick travel");
        b=report(100);t.emit(b,109);check(f.sensor_samples[0].measurement_time->segment==2,"counter rollback starts new time segment");
        runtime.close();check(t.releases==1,"owned interface close");
    }
}
class GuardProbeDevice final : public input::ProtocolDevice {
public:
    bool initialize(input::ProtocolIO& io) override {
        auto* control=io.usb_control_io();auto* bulk=io.usb_bulk_io();
        check(control&&bulk,"authorized optional capability facade");
        std::array<std::uint8_t,16> bytes{};
        check(!control->claim_interface(2),"cannot claim unrelated interface");
        check(bulk->transfer(1,bytes,1000)==-1,"no transfer before claim");
        check(control->claim_interface(1),"explicit owned claim");
        check(!control->claim_interface(1),"no duplicate claim");
        check(control->control_transfer(0x40,1,0,0,bytes,100)==-1,"control transfer default deny");
        check(bulk->transfer(1,bytes,1000)==-1,"unknown output packet blocked");
        check(bulk->transfer(2,bytes,1000)==-1,"unrelated endpoint blocked");
        check(bulk->transfer(0x81,bytes,0)==-1,"unbounded read blocked");
        std::array<std::uint8_t,65> large{};
        check(bulk->transfer(0x81,large,100)==-1,"oversize input blocked");
        // Intentionally leave claim held: the App facade must release it even
        // when a protocol's failed initialization does not do so itself.
        return false;
    }
    input::DeviceCapabilities capabilities() const override {return {};}
    bool consume(input::RawReport,input::UnifiedPhysicalInputFrame&) override {return false;}
    void shutdown(input::ProtocolIO&) noexcept override {}
};
class GuardProbeDriver final : public input::ProtocolDriver {
    input::protocols::Switch2UsbDriver policy_;
public:
    std::string_view id() const noexcept override {return "USB-authorization-fixture";}
    int priority() const noexcept override {return 200;}
    input::TransportCapabilities required_capabilities() const noexcept override {return policy_.required_capabilities();}
    bool matches(const input::ProtocolCandidate& c) const noexcept override {return policy_.matches(c);}
    bool permits_input_usb_interface(std::uint8_t n) const noexcept override {return policy_.permits_input_usb_interface(n);}
    bool permits_input_usb_bulk(const input::UsbEndpointInfo& e,std::span<const std::uint8_t> b,std::uint32_t t) const noexcept override {return policy_.permits_input_usb_bulk(e,b,t);}
    std::unique_ptr<input::ProtocolDevice> create(const input::ProtocolCandidate&) const override {return std::make_unique<GuardProbeDevice>();}
};
void authorization_boundary() {
    GuardProbeDriver driver;input::ProtocolRegistry registry;registry.add(driver);Clock clock;
    auto t=std::make_shared<Endpoint>();app::ValidationApp application(registry,clock);
    app::ValidationRequest r;r.input_authorized=r.input_initialization_authorized=r.basic_controls=true;
    r.user_profile=std::make_shared<config::ProfileDocument>(profile());
    check(application.start(r,[&]{return std::vector{app::InputEndpoint{1,t,&clock,candidate(),{}}};})!=output::Status::Ok,"deliberate failed probe cleanup");
    check(t->claims==1&&t->releases==1&&t->writes==0&&t->controls==0,"forbidden operations never reach underlying USB; leaked claim reclaimed");
}
}
int main(){try{parsing_and_policy();formal_app();authorization_boundary();std::cout<<"Switch2 USB controlled fixtures; hardware NOT RUN\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
