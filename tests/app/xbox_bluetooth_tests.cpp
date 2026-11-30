#include "fixtures.h"
#include "hid_standard_roundtrip.h"
#include "app/validation.h"
#include "config/json.h"
#include "input/device_runtime.h"
#include "input/logical_devices.h"
#include "input/protocols/xbox_bluetooth.h"
#include "input/protocols/switch_pro.h"
#include <iostream>
using namespace mapper;
using namespace mapper::app::test;
namespace {
// Constructed wire-format fixtures from pinned SDL Bluetooth parser offsets.
// NOT old-project captures, NOT mapper-next hardware evidence.
input::ProtocolCandidate candidate(unsigned pid=0x0b13) {
    input::ProtocolCandidate c;c.device.identity={0x045e,static_cast<std::uint16_t>(pid),1,1,5,0,input::Bus::Bluetooth};
    c.device.locator.opaque="fixture-bt";c.physical_id="fixture-bt-container";return c;
}
std::vector<std::uint8_t> packet(unsigned length=17) {
    std::vector<std::uint8_t> b(length);b[0]=1;
    for(unsigned at:{1u,3u,5u,7u}) b[at+1]=128;
    return b;
}
void put16(std::vector<std::uint8_t>& b,unsigned at,unsigned v) {b[at]=std::uint8_t(v);b[at+1]=std::uint8_t(v>>8);}
void registry_and_wire() {
    Clock clock;input::protocols::XboxBluetoothDriver xbox;input::protocols::Ps5DseDriver dse;
    input::protocols::SwitchProDriver sw;input::GenericHidDriver generic;input::ProtocolRegistry registry;
    registry.add(generic);registry.add(xbox);registry.add(dse);registry.add(sw);
    auto layout=description();auto c=candidate();c.hid_description=&layout;
    for(unsigned pid:{0x02e0u,0x02fdu,0x0b20u,0x0b13u,0x0b05u,0x0b22u})for(unsigned usage:{4u,5u}) {
        c=candidate(pid);c.device.identity.usage=static_cast<std::uint16_t>(usage);c.hid_description=&layout;
        check(registry.select(c).driver==&xbox,"dedicated Bluetooth registry wins fallback");
    }
    for(auto bus:{input::Bus::Usb,input::Bus::Unknown}) {c=candidate();c.device.identity.bus=bus;check(!xbox.matches(c),"never parse GIP/unknown bus as Bluetooth");}
    c=candidate(0x9999);check(!xbox.matches(c),"unknown firmware identity not silently claimed");
    c=candidate();c.device.identity.vendor_id=0x1234;check(!xbox.matches(c),"unknown compatibility identity needs reviewed matching knowledge");
    c.device.identity={0x054c,0x0df2,1,1,5,0,input::Bus::Usb};check(registry.select(c).driver==&dse,"DSE unchanged");
    c.device.identity={0x057e,0x2009,1,1,4,0,input::Bus::Usb};check(registry.select(c).driver==&sw,"Switch unchanged");
    for(unsigned pid:{0x02fdu,0x0b13u}) {
        Transport transport;input::DeviceRuntime runtime(transport,clock,registry);std::vector<input::UnifiedPhysicalInputFrame> frames;
        c=candidate(pid);check(runtime.open(c,[&](const auto& f){frames.push_back(f);}),"Bluetooth same DeviceRuntime");
        std::uint64_t seq=0;auto emit=[&](auto b){++seq;transport.emit(b,seq*ms,seq);};
        auto b=packet();put16(b,1,0);put16(b,3,65535);put16(b,9,512);put16(b,11,1023);
        b[13]=2;b[14]=0xdb;b[15]=0x7c;b[16]=1;emit(b);
        const auto& f=frames.back();
        check(f.hid_description && f.hid_report_fields.size()==f.buttons.size()+6+4+1 &&
              f.hid_report_fields[f.buttons.size()+4].logical_value==512 &&
              f.hid_report_fields[f.buttons.size()+5].logical_value==1023,
              "Bluetooth logical HID retains independent exact 10-bit triggers");
        hid_standard_roundtrip(f);
        core::InputState hid_state;
        const auto root=core::HidCollectionSelector{1,5,0};
        core::SourceReference face{},trigger{},dpad{};
        face.kind=core::SourceKind::Button;face.hid=core::HidFieldSelector{9,1,1,0,{root}};
        trigger.kind=core::SourceKind::Axis;trigger.hid=core::HidFieldSelector{1,0x32,1,0,{root}};
        dpad.kind=core::SourceKind::Button;dpad.hid=core::HidFieldSelector{1,0x90,1,0,{root}};
        const auto& consumed=hid_state.update({f.identity,0},f);
        check(consumed.channel(face).pressed && consumed.channel(dpad).held &&
              consumed.channel(trigger).value>0,
              "Bluetooth decoded controls use the same vendor-independent Core HID consumer");
        check(f.axes==std::vector<std::int16_t>({-32768,32767,0,0,0,32767}) && f.hats[0]==3,"signed endpoints/independent 10bit triggers/hat");
        check(f.buttons[0]&&f.buttons[1]&&f.buttons[2]&&f.buttons[3]&&f.buttons[4]&&f.buttons[5]&&f.buttons[6]&&f.buttons[7]&&f.buttons[8]&&f.buttons[9]&&f.buttons[10],"modern button bit layout");
        check(f.buttons.size()==(pid==0x0b13 ? 12:11) && (pid!=0x0b13 || f.buttons[11]),"Share only on Series; no phantom paddles");
        check(f.sequence==1&&f.timestamp_ns==ms&&f.identity.product_id==pid&&f.sensor_samples.empty(),"arrival provenance, no invented IMU");
        emit(std::vector<std::uint8_t>{2,0});check(!frames.back().buttons[10]&&
            !frames.back().hid_report_fields[10].logical_value,"separate Guide release reaches logical HID");
        emit(b);check(!frames.back().buttons[10],"once present Guide packet owns Guide, no stale inline re-press");
        emit(std::vector<std::uint8_t>{2,1});check(frames.back().buttons[10],"Guide press cached full state");
        auto battery=std::vector<std::uint8_t>(18);battery[0]=4;battery[1]=7;emit(battery);
        check(frames.back().battery.valid&&frames.back().battery.level==1&&frames.back().battery.power==input::BatteryPowerState::Discharging,"battery report retained");
        const auto accepted=frames.size();
        for(auto bad:{std::vector<std::uint8_t>{1},std::vector<std::uint8_t>{3,0},std::vector<std::uint8_t>{2},std::vector<std::uint8_t>{2,0,1},packet(15)}) emit(bad);
        auto bad=packet();bad[13]=9;emit(bad);bad=packet();put16(bad,9,1024);emit(bad);
        check(frames.size()==accepted&&runtime.decode_failures()==7,"malformed/unknown reports rejected without state mutation");
        runtime.close();check(!transport.opened&&!transport.reading&&!transport.feature_reads&&!transport.output_writes,"read-only initialization/close");
    }
    // Old 16-byte layout has entirely different button bits and separate Guide.
    Transport t;input::DeviceRuntime rt(t,clock,registry);input::UnifiedPhysicalInputFrame f;
    check(rt.open(candidate(0x02e0),[&](const auto& v){f=v;}),"old firmware open");
    auto b=packet(16);b[14]=255;b[15]=3;t.emit(b,ms,1);
    check(std::all_of(f.buttons.begin(),f.buttons.begin()+10,[](bool v){return v;})&&!f.buttons[10],"legacy 16 byte button layout");
    for(unsigned h=0;h<=8;++h){b[13]=std::uint8_t(h);t.emit(b,(h+2)*ms,h+2);constexpr std::array<unsigned,9> masks{0,1,3,2,6,4,12,8,9};check(f.hats[0]==masks[h],"all hat directions");}
    b=packet(18);t.emit(b,11*ms,11);check(!f.buttons[0]&&f.axes[4]==-32768,"18 byte newer state and rest");rt.close();
}
config::ProfileDocument profile(unsigned button_channel=0) {
    auto document=config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json");
    auto json=config::json::parse(document.json());
    auto& bindings=std::get<config::json::Value::Array>(std::get<config::json::Value::Object>(std::get<config::json::Value::Object>(json.data).at("basic_controls").data).at("bindings").data);
    auto button=bindings[0],motion=bindings[14];
    std::get<config::json::Value::Object>(std::get<config::json::Value::Object>(button.data).at("source").data)["channel"]={config::json::Number{std::to_string(button_channel)}};
    auto& m=std::get<config::json::Value::Object>(motion.data);
    std::get<config::json::Value::Object>(m.at("source").data)["channel"]={config::json::Number{"2"}};
    m["processing"]={nullptr};std::get<config::json::Value::Object>(m.at("axis_motion").data)["counts_per_second"]={config::json::Number{"200"}};
    bindings={button,motion};return config::ProfileDocument::parse(config::json::write(json));
}
void firmware_lengths() {
    // SDL accepts the common >16-byte button prefix even when the firmware
    // supplies no separately recognized independent paddle block.
    for(unsigned pid:{0x02fdu,0x0b05u,0x0b22u,0x0b13u})for(unsigned length:{19u,33u}) {
        Clock clock;input::protocols::XboxBluetoothDriver driver;input::ProtocolRegistry registry;registry.add(driver);
        auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);
        app::ValidationRequest q;q.input_authorized=q.basic_controls=true;q.policy=app::SessionPolicy::BasicServe;
        q.mode=app::ValidationMode::Desktop;q.basic_desktop_authorized=true; // injected Sink, never SendInput
        q.user_profile=std::make_shared<config::ProfileDocument>(profile());
        check(app.start(q,[&]{return std::vector{app::InputEndpoint{1,t,&clock,candidate(pid),{}}};},[&]{return sink;})==output::Status::Ok,"known newer BT layout formal App");
        auto b=packet(length);put16(b,5,65535);put16(b,9,1023);put16(b,11,512);b[14]=1;
        for(unsigned i=0;i<=250;++i){t->emit(b,(100+4*i)*ms,i+1);check(app.session().synchronize()==output::Status::Ok,"newer firmware source driven frame");}
        check(app.observation()->motion_statistics().net_x==200,"newer report held stick integrates exact 200 counts/sec");
        // Windows HID padding is unspecified, not a second input payload.
        auto guide=std::vector<std::uint8_t>(length,0xcd);guide[0]=2;guide[1]=1;
        t->emit(guide,1104*ms,252);check(app.session().synchronize()==output::Status::Ok,"padded Guide prefix accepts nonzero unused tail");
        auto battery=guide;battery[0]=4;battery[1]=7;t->emit(battery,1108*ms,253);check(app.session().synchronize()==output::Status::Ok,"padded Battery prefix accepts nonzero unused tail");
        b=packet(length);t->emit(b,1112*ms,254);app.session().synchronize();
        t->end();app.session().synchronize();app.stop_desktop_motion();
        check(app.session().shutdown()==output::Status::Ok&&app.session().stats().runtime_decode_failures==0&&app.session().stats().final_release_delivered,"newer layout disconnect/final release");
        unsigned down=0,up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard){e.pressed?++down:++up;}
        check(down==1&&up==1,"held prefix, auxiliary reports and recenter do not duplicate digital edges");
    }
    Clock clock;input::protocols::XboxBluetoothDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    Transport t;input::DeviceRuntime runtime(t,clock,registry);input::UnifiedPhysicalInputFrame f;
    check(runtime.open(candidate(0x0b22),[&](const auto& v){f=v;}),"Elite prefix fallback test");
    auto b=packet(20);b[19]=15;t.emit(b,ms,1);check(f.buttons[11]&&f.buttons[14],"independent paddle packet first");
    b=packet(19);t.emit(b,2*ms,2);check(std::none_of(f.buttons.begin()+11,f.buttons.end(),[](bool v){return v;}),"common-only prefix does not retain old paddle holds");runtime.close();
}
void formal_app() {
    for(auto [pid,hz]:{std::pair{0x02fdu,250u},std::pair{0x0b13u,250u},std::pair{0x0b13u,1000u},std::pair{0x0b13u,8000u},std::pair{0x0b05u,250u},std::pair{0x0b22u,250u}}) {
        Clock clock;input::protocols::XboxBluetoothDriver driver;input::ProtocolRegistry registry;registry.add(driver);
        auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();auto c=candidate(pid);
        app::ValidationApp app(registry,clock);app::ValidationRequest request;request.input_authorized=true;request.basic_controls=true;
        request.mode=app::ValidationMode::Desktop;request.basic_desktop_authorized=true; // Controlled Sink, never a native API.
        request.policy=app::SessionPolicy::BasicServe;request.user_profile=std::make_shared<config::ProfileDocument>(profile());
        check(app.start(request,[&]{
            auto devices=input::logical_devices({{c,c.physical_id}},registry);
            check(input::select_logical_device(devices,{})==0&&devices[0].driver_id==driver.id(),"logical selection -> Xbox Registry");
            return std::vector{app::InputEndpoint{1,t,&clock,c,{}}};
        },[&]{return sink;})==output::Status::Ok,"User Profile -> formal App -> Fake backend");
        auto b=packet();put16(b,5,65535);b[14]=1;
        for(unsigned i=0;i<=hz;++i) {
            t->emit(b,ms+std::uint64_t(i)*(1'000'000'000/hz),i+1);
            check(app.session().synchronize()==output::Status::Ok,"report-driven continuous mapping");
        }
        check(app.observation()->motion_statistics().net_x==200,"full stick integrates exact 200 counts in 1 second at each logical frequency");
        b=packet();t->emit(b,1'002*ms,hz+2);app.session().synchronize();
        t->emit(b,1'010*ms,hz+3);app.session().synchronize();
        check(app.observation()->motion_statistics().net_x==200,"recenter stops mouse motion");
        unsigned down=0,up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard){e.pressed?++down:++up;}
        check(down==1&&up==1,"held button one Down/Up, no repeated edges");
        b[14]=1;t->emit(b,1'011*ms,hz+4);app.session().synchronize();
        check(app.session().replace_profile(core::BasicProfile{})==output::Status::Ok,"profile replacement same Core ownership");app.session().synchronize();
        t->end();app.session().synchronize();app.stop_desktop_motion();
        check(app.session().shutdown()==output::Status::Ok&&app.session().stats().final_release_delivered,"disconnect/final release");
        check(!t->reading&&!t->opened&&!t->output_writes&&!t->feature_reads,"no initialization writes, reader closed");
        down=up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard){e.pressed?++down:++up;}
        check(down==2&&up==2,"one-report short press released on profile replacement, no held contribution survives");
        std::cout<<"pid="<<std::hex<<pid<<std::dec<<" logical_hz="<<hz<<" reports="<<hz+4<<" integrated_counts=200 PASS\n";
    }
    Clock clock;input::protocols::XboxBluetoothDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);
    app::ValidationRequest r;r.input_authorized=true;r.basic_controls=true;r.policy=app::SessionPolicy::BasicServe;r.user_profile=std::make_shared<config::ProfileDocument>(profile());
    check(app.start(r,[&]{return std::vector{app::InputEndpoint{1,t,&clock,candidate(),{}}};},[&]{return sink;})==output::Status::Ok,"failure rig");
    t->emit(std::array<std::uint8_t,1>{1},ms,1);app.session().synchronize();
    check(app.session().stats().failure==output::Status::Error,"malformed report fail-stops serve");
    app.stop_desktop_motion();app.session().shutdown();
    check(app.session().stats().runtime_decode_failures==1&&!t->reading&&!t->opened,"decode failure finalized on close, no live reader");
}
void elite_paddles() {
    Clock clock;input::protocols::XboxBluetoothDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    for(unsigned pid:{0x0b05u,0x0b22u})for(unsigned length:{20u,39u,55u}) {
        Transport t;input::DeviceRuntime rt(t,clock,registry);input::UnifiedPhysicalInputFrame f;
        check(rt.open(candidate(pid),[&](const auto& v){f=v;}),"Elite same Runtime");
        auto b=packet(length);const unsigned at=length==55 ? 33:length==39 ? 17:19;
        const unsigned mode=length==55 ? 35:length==39 ? 19:17;
        for(unsigned i=0;i<4;++i) {
            b[at]=std::uint8_t(1u<<i);t.emit(b,(i+1)*ms,i+1);
            check(f.buttons.size()==15,"Elite independent numbered paddle capability");
            for(unsigned j=0;j<4;++j)check(f.buttons[11+j]==(i==j),"each paddle bit independent");
            for(unsigned j=0;j<4;++j)check(!f.buttons[j],"paddle not fabricated from ABXY");
        }
        b[mode]=1;b[14]=1;t.emit(b,5*ms,5);
        check(f.buttons[0]&&std::none_of(f.buttons.begin()+11,f.buttons.end(),[](bool v){return v;}),"mapped mode explicitly lacks independent paddle presses");
        b=packet(17);t.emit(b,6*ms,6);check(!f.buttons[0]&&!f.buttons[11],"basic-only report never keeps stale paddle presses");rt.close();
    }
    auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);
    app::ValidationRequest r;r.input_authorized=r.basic_controls=r.basic_desktop_authorized=true;
    r.mode=app::ValidationMode::Desktop;r.policy=app::SessionPolicy::BasicServe;r.user_profile=std::make_shared<config::ProfileDocument>(profile(11));
    check(app.start(r,[&]{return std::vector{app::InputEndpoint{1,t,&clock,candidate(0x0b22),{}}};},[&]{return sink;})==output::Status::Ok,"Elite paddle typed Profile to same formal App");
    auto b=packet(20);b[19]=1;t->emit(b,ms,1);app.session().synchronize();
    b[19]=0;t->emit(b,2*ms,2);app.session().synchronize();t->end();app.session().synchronize();app.stop_desktop_motion();
    check(app.session().shutdown()==output::Status::Ok,"Elite paddle final release");
    unsigned down=0,up=0;for(auto& d:sink->copy())for(auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard&&e.code==32){e.pressed?++down:++up;}
    check(down==1&&up==1,"independent paddle creates exactly one owned Down/Up");
}
}
int main(){try{registry_and_wire();elite_paddles();firmware_lengths();formal_app();std::cout<<"Xbox Bluetooth protocol/App Fixture PASS (no hardware)\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
