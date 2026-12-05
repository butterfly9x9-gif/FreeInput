#include "input/device_runtime.h"
#include "fixtures.h"
#include "hid_standard_roundtrip.h"
#include "app/validation.h"
#include "config/json.h"
#include "input/protocols/xbox360_usb.h"
#include <iostream>

using namespace mapper;
using namespace mapper::app::test;
namespace {
input::ProtocolCandidate candidate() {
    input::ProtocolCandidate c;c.device.identity={0x045e,0x028e,1,0,0,0,input::Bus::Usb};
    c.device.locator.opaque="raw-usb360-fixture";c.physical_id="usb360-physical-A";
    c.device_class=input::SourceDeviceClass::Physical;
    c.usb_interface=input::UsbInterfaceDescriptor{0xff,0x5d,1};return c;
}
std::vector<std::uint8_t> neutral() {std::vector<std::uint8_t> b(20);b[1]=20;return b;}
void put16(std::span<std::uint8_t> b,unsigned at,int n){b[at]=std::uint8_t(n);b[at+1]=std::uint8_t(unsigned(n)>>8);}
void registry_and_wire() {
    input::protocols::Xbox360UsbDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto c=candidate();check(registry.select(c).driver==&driver,"raw USB 360 Registry candidate");
    for(unsigned rejection=0;rejection<11;++rejection){auto bad=c;
        if(rejection==0)bad.usb_interface.reset();
        if(rejection==1)bad.usb_interface->interface_protocol=0x81;
        if(rejection==2)bad.usb_interface->interface_class=3;
        if(rejection==3)bad.usb_interface->interface_subclass=0x47;
        if(rejection==4)bad.device.identity.interface_number=1;
        if(rejection==5)bad.device.identity.bus=input::Bus::Bluetooth;
        if(rejection==6)bad.device_class=input::SourceDeviceClass::Virtual;
        if(rejection==7)bad.source_kind=input::InputSourceKind::NativeState;
        if(rejection==8)bad.device.identity.product_id=0x0719;
        if(rejection==9)bad.device.identity={0x0f0d,0x000d,1,0,0,0,input::Bus::Usb};
        if(rejection==10)bad.device.identity={0x9999,0x9999,1,0,0,0,input::Bus::Usb};
        check(!driver.matches(bad),"unproven interface/receiver/init variant rejected");
    }
    Clock clock;Transport t;input::DeviceRuntime runtime(t,clock,registry);
    std::vector<input::UnifiedPhysicalInputFrame> frames;
    check(runtime.open(c,[&](const auto& f){frames.push_back(f);}),"same raw DeviceRuntime");
    check(!t.feature_reads&&!t.output_writes&&!t.feature_writes,"no mandatory LED or output writes");
    auto b=neutral();b[2]=0xf9;b[3]=0xf7;b[4]=128;b[5]=255;
    put16(b,6,-32768);put16(b,8,-32768);put16(b,10,32767);put16(b,12,32767);
    t.emit(b,100*ms,1);const auto& f=frames.back();
    check(f.hid_description && f.hid_description->fields.size()==22 &&
          f.hid_report_fields.size()==22 &&
          f.hid_report_fields[15].logical_value==128 &&
          f.hid_report_fields[16].logical_value==255 &&
          f.hid_report_fields[17].logical_value==1 &&
          f.hid_report_fields[19].logical_value==1 &&
          f.hid_report_fields[21].logical_value==1,
          "XUSB controls publish one standard HID logical gamepad with independent triggers and D-pad bits");
    hid_standard_roundtrip(f);
    core::InputState hid_state;
    const auto root=core::HidCollectionSelector{1,5,0};
    core::SourceReference face{},trigger{},dpad{};
    face.kind=core::SourceKind::Button;
    face.hid=core::HidFieldSelector{9,1,1,0,{root}};
    trigger.kind=core::SourceKind::Axis;
    trigger.hid=core::HidFieldSelector{1,0x32,1,0,{root}};
    dpad.kind=core::SourceKind::Button;
    dpad.hid=core::HidFieldSelector{1,0x90,1,0,{root}};
    const auto& hid_pressed=hid_state.update({f.identity,0},f);
    check(hid_pressed.channel(face).pressed && hid_pressed.channel(dpad).held &&
          hid_pressed.channel(trigger).value==f.axes[4],
          "same vendor-independent Core HID consumer sees XUSB face, D-pad and trigger");
    check(f.buttons.size()==11&&std::all_of(f.buttons.begin(),f.buttons.end(),[](bool v){return v;}),"all 11 SDL button fields including Guide");
    check(f.axes==std::vector<std::int16_t>{-32768,32767,32767,-32768,128*257-32768,32767}&&f.hats[0]==3,"LE sticks / bitwise Y / independent trigger scaling / diagonal Hat");
    check(!f.capabilities.gyro&&!f.capabilities.accel&&!f.capabilities.touch_contacts&&!f.capabilities.battery&&f.sensor_samples.empty(),"no invented extras");
    check(f.identity.product_id==0x028e&&f.timestamp_ns==100*ms&&f.sequence==1&&f.provenance.origin==input::InputOrigin::RawReport,"actual raw source time and identity");
    b=neutral();b.resize(32,0xa5);t.emit(b,104*ms,2);
    const auto& hid_released=hid_state.update({frames.back().identity,0},frames.back());
    check(hid_released.channel(face).released && !hid_released.channel(dpad).held,
          "XUSB HID button release follows the same source session");
    check(frames.size()==2&&std::none_of(frames.back().buttons.begin(),frames.back().buttons.end(),[](bool v){return v;})&&frames.back().axes[4]==-32768&&frames.back().axes[5]==-32768,"padded neutral report releases all controls");
    unsigned seq=2;
    for(auto invalid:{std::vector<std::uint8_t>{},std::vector<std::uint8_t>{0},std::vector<std::uint8_t>(19,0),std::vector<std::uint8_t>(20,1)}){++seq;t.emit(invalid,seq*ms+104*ms,seq);}
    b=neutral();b[1]=19;t.emit(b,120*ms,++seq);
    check(runtime.decode_failures()==5&&frames.size()==2,"truncated / wrong header do not publish stale input");
    Transport duplicate;input::DeviceRuntime other(duplicate,clock,registry);
    check(!other.open(c,[](const auto&){}),"one authoritative publisher per physical source");
    runtime.close();check(!t.reading&&!t.opened,"close joins same source");
}
config::ProfileDocument profile() {
    auto doc=config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json");
    auto json=config::json::parse(doc.json());auto& root=std::get<config::json::Value::Object>(json.data);
    auto& bindings=std::get<config::json::Value::Array>(std::get<config::json::Value::Object>(root.at("basic_controls").data).at("bindings").data);
    auto key=bindings[0],motion=bindings[14];auto& m=std::get<config::json::Value::Object>(motion.data);
    m["processing"]={nullptr};std::get<config::json::Value::Object>(m.at("axis_motion").data)["counts_per_second"]={config::json::Number{"200"}};
    bindings={key,motion};return config::ProfileDocument::parse(config::json::write(json));
}
void formal_app() {
    for(unsigned outcome=0;outcome<3;++outcome){
        Clock clock;input::protocols::Xbox360UsbDriver driver;input::ProtocolRegistry registry;registry.add(driver);
        auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);
        // Controlled adapter-injection branch; the factory below is Fake Sink,
        // never a Windows adapter or native output API.
        app::ValidationRequest req;req.input_authorized=req.basic_controls=req.basic_desktop_authorized=true;
        req.mode=app::ValidationMode::Desktop;req.policy=app::SessionPolicy::BasicServe;
        req.user_profile=std::make_shared<config::ProfileDocument>(profile());
        check(app.start(req,[&]{return std::vector{app::InputEndpoint{1,t,&clock,candidate(),{}}};},[&]{return sink;})==output::Status::Ok,"formal App / Registry / Runtime / typed profile / OutputRuntime / Fake");
        auto b=neutral();b[3]=0x10;put16(b,10,32767);
        for(unsigned i=0;i<=250;++i){t->emit(b,ms+i*4*ms,i+1);check(app.session().synchronize()==output::Status::Ok,"continuous full snapshots, not changed-state-only");}
        check(app.observation()->motion_statistics().net_x==200,"one second raw-axis hold = 200 counts");
        b=neutral();t->emit(b,1005*ms,252);app.session().synchronize();t->emit(b,1009*ms,253);app.session().synchronize();
        check(app.observation()->motion_statistics().net_x==200,"recenter stops with no residual movement");
        b[3]=0x10;t->emit(b,1013*ms,254);app.session().synchronize();
        if(outcome==0)t->end();else if(outcome==1)t->end(true);else t->emit(std::array<std::uint8_t,1>{0},1017*ms,255);
        app.session().synchronize();app.stop_desktop_motion();const auto closed=app.session().shutdown();
        check((closed==output::Status::Ok)==(outcome!=2),"terminal source cleanup succeeds; decoder corruption fails closed");
        check(app.session().stats().input_errors==(outcome==1?1u:0u),"read error remains explicitly counted even if release succeeds");
        unsigned down=0,up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard&&e.code==32){e.pressed?++down:++up;}
        check(down==2&&up==(outcome!=2?2u:1u)&&!t->opened&&!t->reading&&!t->output_writes,
              "no held repeats; normal disconnect releases, terminal faults cancel rather than fake final delivery");
        check(app.session().stats().final_release_delivered==(outcome!=2),
              "fault shutdown must not claim final frame delivered; native owned-state cleanup belongs to platform session");
    }
}
}
int main(){try{registry_and_wire();formal_app();std::cout<<"Xbox 360 raw USB Fixture; platform USB access/hardware NOT RUN\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
