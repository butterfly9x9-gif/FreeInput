#include "input/device_runtime.h"
#include "fixtures.h"
#include "hid_standard_roundtrip.h"
#include "app/validation.h"
#include "config/json.h"
#include "input/logical_devices.h"
#include "input/report_router.h"
#include "input/protocols/xbox360_wireless.h"
#include <iostream>
using namespace mapper;
using namespace mapper::app::test;
namespace {
struct Wire final : input::DeviceTransport {
    input::ReportRouter router;Receive callback{};void* context{};
    bool reading{},opened{},present{true},no_reply{},short_write{};
    unsigned writes{},starts{};std::uint64_t seq{1};
    bool open(const input::PlatformDeviceLocator&) override {return opened=true;}
    void close() noexcept override {opened=reading=false;}
    int get_feature(std::span<std::uint8_t>) override {return -1;}
    int send_feature(std::span<const std::uint8_t>) override {return -1;}
    int write(std::span<const std::uint8_t> b) override {
        ++writes;check(b.size()==12&&b[0]==8&&b[2]==0x0f&&b[3]==0xc0,"SDL exact presence request, no rumble or LEDs");
        if(short_write)return 1;
        if(!no_reply){std::array<std::uint8_t,2> status{8,static_cast<std::uint8_t>(present?0x80:0)};emit(status,1);}
        return static_cast<int>(b.size());
    }
    bool start_receiving(void* p,Receive cb) override {context=p;callback=cb;router.reset();++starts;return reading=true;}
    void stop_receiving() noexcept override {reading=false;router.cancel();}
    bool arm_report_wait() override {return router.arm();}
    input::ReportWaitStatus wait_next_report(input::OwnedRawReport& r,std::uint32_t ms) override {return no_reply?input::ReportWaitStatus::Timeout:router.wait_next(r,ms);}
    void finish_report_wait() noexcept override {router.finish();}
    void cancel_report_wait() noexcept override {router.cancel();}
    void emit(std::span<const std::uint8_t> b,std::uint64_t at) {
        check(reading,"one existing Runtime source");router.publish(b,at,seq);callback(context,{input::TransportEventKind::Report,{b,at,seq++}});
    }
};
input::ProtocolCandidate candidate(unsigned slot=0,std::string physical="receiver-A") {
    input::ProtocolCandidate c;c.device.identity={0x045e,0x0719,1,0,0,static_cast<std::uint8_t>(slot*2),input::Bus::Usb};
    c.device_class=input::SourceDeviceClass::Physical;c.physical_id=std::move(physical);
    c.usb_interface=input::UsbInterfaceDescriptor{0xff,0x5d,129};c.device.locator.opaque=c.physical_id+"-port-"+std::to_string(slot);return c;
}
std::array<std::uint8_t,29> packet(bool pressed=true,bool move=true) {
    std::array<std::uint8_t,29> b{};b[1]=1;b[7]=pressed ? 0x14:0; // A and Guide at payload byte3
    b[6]=9; // payload d-pad up + right
    b[8]=255;b[9]=128; // independent payload LT/RT
    if(move){b[10]=0xff;b[11]=0x7f;} // signed X max
    b[12]=0;b[13]=0x80; // Y minimum -> inverted maximum
    return b;
}
config::ProfileDocument profile() {
    auto j=config::json::parse(config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json").json());
    auto& root=std::get<config::json::Value::Object>(j.data);
    auto& bindings=std::get<config::json::Value::Array>(std::get<config::json::Value::Object>(root.at("basic_controls").data).at("bindings").data);
    auto motion=bindings[14];auto& m=std::get<config::json::Value::Object>(motion.data);
    std::get<config::json::Value::Object>(m.at("source").data)["channel"]={config::json::Number{"0"}};
    std::get<config::json::Value::Object>(m.at("axis_motion").data)["counts_per_second"]={config::json::Number{"200"}};
    bindings={bindings[0],motion};return config::ProfileDocument::parse(config::json::write(j));
}
void runtime() {
    input::protocols::Xbox360WirelessDriver driver;input::ProtocolRegistry registry;registry.add(driver);Clock clock;
    for(unsigned slot=0;slot<4;++slot) {
        Wire wire;input::DeviceRuntime runtime(wire,clock,registry);input::UnifiedPhysicalInputFrame f;
        bool ended=false;
        check(runtime.open(candidate(slot),[&](const auto& v){f=v;},[&]{ended=true;}),"confirmed receiver slot init");
        auto b=packet();wire.emit(b,10*ms);
        check(f.hid_description && f.hid_description->fields.size()==22 &&
              f.hid_report_fields.size()==22 &&
              f.hid_report_fields[15].logical_value==255 &&
              f.hid_report_fields[16].logical_value==128 &&
              f.hid_report_fields[21].logical_value==1,
              "receiver uses the same Xbox 360 logical HID declaration and exact trigger values");
        if(slot==0)hid_standard_roundtrip(f);
        check(f.buttons.size()==11&&f.buttons[0]&&f.buttons[10]&&f.axes.size()==6&&f.hats[0]==3,"wireless prefix decoded through shared 360 state parser");
        check(f.axes[0]==32767&&f.axes[1]==32767&&f.axes[4]==32767&&f.axes[5]==128,"exact stick endpoints, bitwise Y inversion and independent trigger scaling");
        check(!f.battery.valid,"no fabricated initial battery");
        std::array<std::uint8_t,29> battery{};battery[3]=0x13;battery[4]=128;wire.emit(battery,11*ms);
        wire.emit(b,12*ms);check(f.battery.valid&&f.battery.level==0.5f&&runtime.accepted_reports()==2,"battery auxiliary is not an extra physical state");
        std::array<std::uint8_t,2> absent{8,0};wire.emit(absent,13*ms);
        check(ended&&runtime.disconnected()&&!runtime.active(),"controller loss while receiver remains online is terminal");
        runtime.close();check(!wire.reading&&!wire.opened,"receiver slot close");
        ended=false;check(runtime.open(candidate(slot),[&](const auto& v){f=v;},[&]{ended=true;}),"slot restart explicitly revalidates presence");
        std::array<std::uint8_t,29> identification{};identification[1]=0x0f;identification[3]=0xf0;identification[7]=1;identification[17]=255;
        wire.emit(identification,20*ms);wire.emit(b,21*ms);check(f.battery.level==1.f,"initial battery envelope is not decoded as pressed input");
        identification[7]=2;wire.emit(identification,22*ms);check(ended&&runtime.disconnected(),"changed child serial terminates session instead of inheriting old held state");runtime.close();
    }
    auto c=candidate();c.device.identity.interface_number=1;check(!driver.matches(c),"audio interface excluded");
    c=candidate();c.usb_interface->interface_protocol=1;check(!driver.matches(c),"wired USB not confused with receiver protocol");
    c=candidate();c.device.identity.bus=input::Bus::Bluetooth;check(!driver.matches(c),"360 receiver is not Bluetooth");
    c=candidate();c.usb_interface.reset();check(!driver.matches(c),"VID/PID alone cannot certify raw receiver access");
    std::vector<input::IdentifiedInterface> inputs;for(unsigned slot=0;slot<4;++slot)inputs.push_back({candidate(slot),"receiver-A"});
    const auto devices=input::logical_devices(inputs,registry);
    check(devices.size()==4&&devices[0].primary&&devices[3].primary,"one physical receiver, four independently selectable slots");
}
void app_path() {
    for(unsigned scenario=0;scenario<6;++scenario) {
        input::protocols::Xbox360WirelessDriver driver;input::ProtocolRegistry registry;registry.add(driver);Clock clock;
        auto wire=std::make_shared<Wire>();auto sink=std::make_shared<Sink>();
        wire->present=scenario!=1;wire->no_reply=scenario==2;wire->short_write=scenario==3;
        app::ValidationApp app(registry,clock);app::ValidationRequest r;
        r.input_authorized=r.basic_controls=true;r.input_initialization_authorized=scenario!=4;
        r.policy=app::SessionPolicy::BasicServe;r.mode=app::ValidationMode::Desktop;r.basic_desktop_authorized=true;
        r.user_profile=std::make_shared<config::ProfileDocument>(profile());
        const auto opened=app.start(r,[&]{return std::vector{app::InputEndpoint{1,wire,&clock,candidate(),{}}};},[&]{return sink;});
        if(scenario>=1&&scenario<=4) {
            check(opened!=output::Status::Ok&&app.session().stats().core_frames==0,"unconfirmed/empty/short/unauthorized receiver cannot map");
            if(scenario==4)check(wire->writes==0,"no commands without input initialization grant");
            check(!wire->opened&&!wire->reading,"partial init closes");continue;
        }
        auto b=packet();wire->emit(b,100*ms);app.session().synchronize();
        // 125 source reports over one logical second, not a one-second
        // missing-sample gap or a newly introduced global processing tick.
        for(unsigned i=1;i<=125;++i){wire->emit(b,(100+8*i)*ms);app.session().synchronize();}
        b=packet(false,false);wire->emit(b,1101*ms);app.session().synchronize();
        if(scenario==5){b=packet();wire->emit(b,1102*ms);app.session().synchronize();std::array<std::uint8_t,2> absent{8,0};wire->emit(absent,1103*ms);app.session().synchronize();}
        app.stop_desktop_motion();check(app.session().shutdown()==output::Status::Ok,"formal receiver App closes safely");
        unsigned down=0,up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard&&e.code==32){e.pressed?++down:++up;}
        check(down==(scenario==5?2u:1u)&&up==down,"no duplicate held downs; loss releases target");
        const auto motion=app.observation()->motion_statistics();
        std::cout<<"receiver scenario="<<scenario<<" mouse_x="<<motion.net_x<<" absolute_x="<<motion.absolute_x<<'\n';
        check(motion.net_x==200,"one second held stick at profile 200 counts/s integrates exactly, recenter stops");
    }
}
}
int main(){try{runtime();app_path();std::cout<<"360 receiver controlled protocol/App fixtures; native raw access and hardware NOT RUN\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
