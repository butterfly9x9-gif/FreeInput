#include "input/device_runtime.h"
#include "fixtures.h"
#include "../core/gyro_calibration_fixture.h"
#include "app/validation.h"
#include "app/session_control.h"
#include "hid_standard_roundtrip.h"
#include "input/protocols/switch_pro.h"
#include "input/logical_devices.h"
#include "input/joycon_pair.h"
#include "input/report_router.h"
#include "config/json.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <new>
#include <tuple>
// Test-only ordinary allocations; aligned/custom allocators are not counted.
namespace { std::atomic<std::uint64_t> ordinary_new_calls{},ordinary_new_bytes{}; }
void* operator new(std::size_t n) {
    if(void* p=std::malloc(n?n:1)) {ordinary_new_calls.fetch_add(1,std::memory_order_relaxed);
        ordinary_new_bytes.fetch_add(n?n:1,std::memory_order_relaxed);return p;}
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    if(void* p=std::malloc(n?n:1)) {ordinary_new_calls.fetch_add(1,std::memory_order_relaxed);
        ordinary_new_bytes.fetch_add(n?n:1,std::memory_order_relaxed);return p;}
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete[](void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
void operator delete[](void* p,std::size_t) noexcept {std::free(p);}
using namespace mapper;
using namespace mapper::app::test;
namespace {
struct CoreTimeProbe {
    core::ArrivalCadence cadence;
    std::vector<std::uint64_t> observe(const input::UnifiedPhysicalInputFrame& frame) {
        const auto arrival=frame.timestamp_ns;
        for(const auto& sample:frame.sensor_samples)
            check(!sample.measurement_time && sample.timing==input::SensorTiming::Unspecified &&
                  sample.timestamp_ns==arrival && sample.source_arrival_timestamp_ns==arrival,
                  "Input reports Host observation without inventing per-sample time");
        const auto period=cadence.observe(arrival,frame.sensor_samples.size());
        std::vector<std::uint64_t> times;
        for(std::size_t i=0;i<frame.sensor_samples.size();++i) {
            const auto extra=(cadence.remainder*(i+1))/frame.sensor_samples.size()-
                             (cadence.remainder*i)/frame.sensor_samples.size();
            cadence.timeline+=period+extra;
            times.push_back(cadence.timeline);
        }
        return times;
    }
};
// Input bytes copied verbatim from the old read-only project's
// tests/controller_compat/fixtures/switch_pro_lifecycle/input_0x30.hex.
// Source file SHA256: 595C2100F4D9E534747BFF4752E2B0FFA09F00415B1AFFF73E79715E243EFD81.
// The legacy proof fixture is not a mapper-next hardware capture. Replies and
// calibration below are deterministic emulation, not captured hardware data.
std::array<std::uint8_t,49> input_report() {
    return {0x30,0,0,4,0,6,0xb8,0x0b,0x80,0,8,0x80,0,0x10,0,0x20,0,0x30,0,
        0x10,0,0x20,0,0x30,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
}
struct Endpoint final : input::DeviceTransport {
    input::ReportRouter router;
    Receive callback{}; void* context{};
    bool opened{},reading{},short_write{},bad_reply{},no_reply{},fail_imu{},invalid_calibration{};
    bool interleave_recovery_press{};
    unsigned imu_enables{};
    unsigned starts{},stops{},feature_writes{};
    bool bt_only{},grip{},empty_mac{},advertise_usb_type{};std::uint8_t controller_type{3};
    bool user_left_cal{},user_right_cal{},fail_factory_sticks{},fail_factory_imu{};
    bool no_high_speed_reply{},no_second_handshake_reply{},no_handshake_reply{},command_timeout{},fail_force_usb{};
    unsigned handshakes{};
    std::uint64_t sequence{1},arrival{1};
    std::vector<std::vector<std::uint8_t>> writes;
    bool open(const input::PlatformDeviceLocator&) override {return opened=true;}
    void close() noexcept override {opened=false;}
    bool start_receiving(void* p,Receive cb) override {check(!reading,"one reader");context=p;callback=cb;reading=true;router.reset();++starts;return true;}
    void stop_receiving() noexcept override {reading=false;router.cancel();++stops;}
    int get_feature(std::span<std::uint8_t>) override {return -1;}
    int send_feature(std::span<const std::uint8_t>) override {++feature_writes;return -1;}
    bool arm_report_wait() override {return reading && router.arm();}
    input::ReportWaitStatus wait_next_report(input::OwnedRawReport& r,std::uint32_t ms) override {
        if(no_reply || bad_reply || command_timeout)return input::ReportWaitStatus::Timeout;
        return router.wait_next(r,ms);
    }
    void finish_report_wait() noexcept override {router.finish();}
    void cancel_report_wait() noexcept override {router.cancel();}
    void emit(std::span<const std::uint8_t> b,std::uint64_t time) {
        check(reading,"report requires live sole reader");
        router.publish(b,time,sequence);
        callback(context,{input::TransportEventKind::Report,{b,time,sequence++}});
    }
    int write(std::span<const std::uint8_t> b) override {
        check(reading,"command/reply uses existing reader");writes.emplace_back(b.begin(),b.end());
        if(bt_only)check(b.size()==49&&b[0]==1,"Bluetooth framing, no USB-only proprietary commands");
        if(short_write)return 1;
        if(fail_force_usb&&b[0]==0x80&&b[1]==4)return -1;
        command_timeout=false;
        if(fail_imu && b[0]==1 && b[10]==0x40)return -1;
        if(no_reply)return static_cast<int>(b.size());
        if(b[0]==1 && b[10]==0x40 && ++imu_enables>=2 && interleave_recovery_press) {
            auto pressed=input_report();
            emit(pressed,arrival++); // normal report while the ACK waiter is armed
        }
        std::array<std::uint8_t,64> reply{};
        if(b[0]==0x80) {
            if(b[1]==2)++handshakes;
            if((b[1]==3&&no_high_speed_reply)||(b[1]==2&&(no_handshake_reply||(no_second_handshake_reply&&handshakes>=2)))) {
                command_timeout=true;return int(b.size());
            }
            if(b[1]==4)return static_cast<int>(b.size());
            reply[0]=0x81;reply[1]=bad_reply ? 0xff:b[1];
            if((grip||advertise_usb_type) && b[1]==1){reply[3]=controller_type;if(!empty_mac)reply[4]=1;}
        } else {
            reply[0]=0x21;reply[13]=bad_reply ? 0:0x80;reply[14]=b[10];
            if(b[10]==2)reply[17]=controller_type;
            if(b[10]==0x10) {
                std::copy_n(b.begin()+11,5,reply.begin()+15);
                const auto address=std::uint32_t(b[11])|(std::uint32_t(b[12])<<8);
                if((address==0x603d&&fail_factory_sticks)||(address==0x6020&&fail_factory_imu))return -1;
                auto put12=[&](unsigned at,int x,int y){reply[at]=std::uint8_t(x);reply[at+1]=std::uint8_t((x>>8)|(y<<4));reply[at+2]=std::uint8_t(y>>4);};
                if(address==0x8010) {
                    if(user_left_cal){reply[20]=0xb2;reply[21]=0xa1;put12(22,1600,1600);put12(25,2000,2000);put12(28,1600,1600);}
                    if(user_right_cal){reply[31]=0xb2;reply[32]=0xa1;put12(33,2100,2100);put12(36,1600,1600);put12(39,1600,1600);}
                }
                if(address==0x603d) {
                    // SDL factory layout: left max/center/min, right center/min/max.
                    put12(20,1600,1600);put12(23,2048,2048);put12(26,1600,1600);
                    put12(29,2048,2048);put12(32,1600,1600);put12(35,1600,1600);
                }
                if(address==0x6020 && !invalid_calibration)for(unsigned axis=0;axis<3;++axis) {reply[20+6+axis*2+1]=0x40;reply[20+18+axis*2+1]=0x40;}
            }
        }
        emit(reply,arrival++);
        return static_cast<int>(b.size());
    }
    void disconnect(bool error=false) {router.disconnect();callback(context,{error ? input::TransportEventKind::Error:input::TransportEventKind::Disconnected,{}});}
};
config::ProfileDocument single_profile() {
    auto json=config::json::parse(config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json").json());
    auto& root=std::get<config::json::Value::Object>(json.data);
    auto& bindings=std::get<config::json::Value::Array>(std::get<config::json::Value::Object>(root.at("basic_controls").data).at("bindings").data);
    auto button=bindings[0],motion=bindings[14];auto& m=std::get<config::json::Value::Object>(motion.data);
    std::get<config::json::Value::Object>(m.at("source").data)["channel"]={config::json::Number{"0"}};
    bindings={button,motion};return config::ProfileDocument::parse(config::json::write(json));
}
void bluetooth_family() {
    for(auto type:{input::protocols::SwitchController::JoyConLeft,input::protocols::SwitchController::JoyConRight,input::protocols::SwitchController::Pro}){
        Clock clock;input::protocols::SwitchBluetoothDriver driver(type);input::ProtocolRegistry registry;registry.add(driver);
        auto t=std::make_shared<Endpoint>();t->bt_only=true;t->controller_type=type==input::protocols::SwitchController::JoyConLeft ? 1:type==input::protocols::SwitchController::JoyConRight ? 2:3;
        input::ProtocolCandidate c;c.device.identity={0x057e,std::uint16_t(type==input::protocols::SwitchController::JoyConLeft ? 0x2006:type==input::protocols::SwitchController::JoyConRight ? 0x2007:0x2009),1,1,4,0,input::Bus::Bluetooth};c.device.locator.opaque="single-bt";
        input::DeviceRuntime runtime(*t,clock,registry);input::UnifiedPhysicalInputFrame f;std::vector<freehid::Report> standard;
        check(runtime.open(c,[&](const auto& v){f=v;},{},{},[&](const auto& v){standard.push_back(v);}),"same Runtime and Switch calibration/state machine for BT");
        auto b=input_report();b[3]=1;b[4]=0x3f;b[5]=1|0xf0;
        for(unsigned sample=0;sample<3;++sample){const unsigned at=13+sample*12;
            auto put=[&](unsigned n,int value){b[at+n]=std::uint8_t(value);b[at+n+1]=std::uint8_t(value>>8);};
            put(0,4096);put(2,2048);put(4,8192);put(6,100+sample);put(8,200+sample);put(10,300+sample);
        }
        t->emit(b,100*ms);
        check(standard.size()==1 && standard[0].descriptor && !standard[0].bytes.empty() && runtime.standard_hid_failures()==0,
              "Joy-Con/Pro full report reaches standard bytes containing ordered IMU fields");
        check(f.sensor_samples.size()==3&&f.sensor_samples[0].timing==input::SensorTiming::Unspecified&&
              !f.sensor_samples[0].measurement_time&&f.sensor_samples[0].timestamp_ns==f.timestamp_ns,
              "all chronological IMU slots preserved without a fabricated device clock");
        const auto& oriented=f.sensor_samples[0];
        check(oriented.gyro[0]*(type==input::protocols::SwitchController::JoyConRight?1:-1)>0 &&
              oriented.gyro[1]*(type==input::protocols::SwitchController::JoyConRight?-1:1)>0 &&
              oriented.gyro[2]<0 &&
              oriented.accel[0]*(type==input::protocols::SwitchController::JoyConRight?1:-1)>0 &&
              oriented.accel[1]*(type==input::protocols::SwitchController::JoyConRight?-1:1)>0 &&
              oriented.accel[2]<0,
              "SDL Switch/Joy-Con calibrated gyro and accel share the same axis permutation/signs");
        check(f.hid_description && f.hid_description->buttons==(type==input::protocols::SwitchController::Pro?12:11) &&
              f.hid_description->axes==(type==input::protocols::SwitchController::Pro?6:2) &&
              f.hid_description->hats==(type==input::protocols::SwitchController::JoyConRight?0:1) &&
              f.hid_sensor_sample_times.size()==6,
              "shared HID translator declares only the member's controls and all IMU samples");
        hid_standard_roundtrip(f);
        const auto sensor_base=f.buttons.size()+f.axes.size()+f.hats.size();
        for(unsigned sample=0;sample<3;++sample) {
            const auto& calibrated=f.hid_report_fields[sensor_base+sample];
            const auto& raw=f.hid_report_fields[sensor_base+18+sample];
            check(calibrated.usage_page==0x20 && calibrated.usage==0x457 &&
                  calibrated.sample_ordinal==sample && !calibrated.engineering_value &&
                  std::abs(calibrated.logical_value*1e-6-f.sensor_samples[sample].gyro[0])<1e-6 &&
                  raw.usage_page==0xff00 && raw.sample_ordinal==sample &&
                  raw.logical_value==202-sample,
                  "calibrated standard SI measurement and lossless vendor raw count remain distinct");
        }
        if(type!=input::protocols::SwitchController::Pro){
            check(f.axes.size()==2&&f.buttons.size()==11&&f.buttons[0]&&f.buttons[6]&&f.buttons[7]&&f.buttons[10],"one physical Joy-Con, no fake second stick or missing side/system buttons");
            if(type==input::protocols::SwitchController::JoyConLeft)check(f.buttons[4]&&f.buttons[5]&&f.buttons[8]&&f.buttons[9]&&f.hats[0]==4,"Left SL/SR/L/ZL, capture and physical d-pad");
            else check(f.hats.empty()&&f.gyro[0]>0&&f.gyro[1]<0,"Right has no fictional Hat; SDL right-hand IMU sign corrections");
            std::array<std::uint8_t,12> simple{};simple[0]=0x3f;simple[3]=2;
            t->emit(simple,101*ms);
            check(standard.size()==2 && standard[1].descriptor==standard[0].descriptor &&
                  !standard[1].bytes.empty() && runtime.standard_hid_failures()==0,
                  "simple mode keeps immutable HID declaration and no invented IMU");
            check(f.hid_report_fields.size()==f.buttons.size()+f.axes.size()+f.hats.size()+37 &&
                  f.hid_report_fields[f.buttons.size()].protocol_value_before_projection==2 &&
                  f.hid_report_fields.back().logical_value==0x3f &&
                  f.sensor_samples.empty() && f.hid_sensor_sample_times.empty(),
                  "Joy-Con 0x3f compass remains exact pre-projection data, without synthetic IMU");
            hid_standard_roundtrip(f);
        }
        auto bad=b;bad[0]=0;t->emit(bad,102*ms);check(runtime.decode_failures()==1,"unsupported report rejected");runtime.close();
        // Formal App/Profile/Output path: continuous numbered input, batched
        // sensors, no repeated digital edge, disconnect releases owned key.
        auto transport=std::make_shared<Endpoint>();transport->bt_only=true;transport->controller_type=t->controller_type;
        auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);app::ValidationRequest request;
        request.input_authorized=request.input_initialization_authorized=request.basic_controls=true;
        request.mode=app::ValidationMode::Desktop;request.basic_desktop_authorized=true;request.policy=app::SessionPolicy::BasicServe;
        request.user_profile=std::make_shared<config::ProfileDocument>(single_profile());
        check(app.start(request,[&]{return std::vector{app::InputEndpoint{1,transport,&clock,c,{}}};},[&]{return sink;})==output::Status::Ok,"BT in formal App, typed capability-valid profile");
        // Button[0] for Pro is wire bit 04; individual units expose bit 01.
        if(type==input::protocols::SwitchController::Pro)b[3]=4;
        for(unsigned i=1;i<=5;++i){transport->emit(b,(100+i)*ms);app.session().synchronize();}
        transport->disconnect();app.session().synchronize();app.stop_desktop_motion();check(app.session().shutdown()==output::Status::Ok,"BT final release");
        unsigned down=0,up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard&&e.code==32){e.pressed ? ++down:++up;}
        check(down==1&&up==1,"three IMU samples do not triple digital edges");
        Endpoint wrong;wrong.bt_only=true;wrong.controller_type=0;input::DeviceRuntime rejected(wrong,clock,registry);
        check(!rejected.open(c,[](const auto&){}),"device-info mismatch fails initialization, not assumed from PID");
    }
}
struct Rig {
    Clock clock; input::protocols::SwitchProDriver driver; input::GenericHidDriver generic;
    input::ProtocolRegistry registry;
    std::shared_ptr<Endpoint> transport=std::make_shared<Endpoint>();
    std::shared_ptr<Sink> output=std::make_shared<Sink>();
    std::unique_ptr<app::ValidationApp> application;
    app::ValidationRequest request;
    Rig() {
        registry.add(generic);registry.add(driver);application=std::make_unique<app::ValidationApp>(registry,clock);
        request.mode=app::ValidationMode::Desktop;request.input_authorized=true;request.basic_controls=true;
        request.basic_desktop_authorized=true;request.policy=app::SessionPolicy::BasicServe;
        request.input_initialization_authorized=true;
        request.user_profile=std::make_shared<config::ProfileDocument>(config::ProfileDocument::load(
            std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json"));
    }
    app::InputEndpoint endpoint() {
        input::ProtocolCandidate candidate;
        candidate.device.identity={0x057e,0x2009,1,1,4,0,input::Bus::Usb};
        candidate.device.locator.opaque="controlled-switch";
        return {1,transport,&clock,candidate,{}};
    }
    output::Status start() {return application->start(request,[&]{
        auto e=endpoint();
        auto devices=input::logical_devices({{e.candidate,"controlled-physical-switch"}},registry);
        check(input::select_logical_device(devices,{})==0 && devices[0].driver_id=="switch-pro-usb",
            "formal logical selection uses protocol Registry");
        return std::vector{e};
    },[&]{return output;});}
    void report(std::array<std::uint8_t,49> b,std::uint64_t t) {
        transport->emit(b,t);check(application->session().synchronize()==output::Status::Ok,"Core/Output delivery");
    }
    unsigned edges(bool pressed) const {
        unsigned n=0;for(const auto& d:output->deliveries)for(const auto& e:d.frame.events)
            if(e.kind==core::EventKind::Keyboard && e.code==32 && e.pressed==pressed)++n;
        return n;
    }
};
void production_path() {
    Rig r;
    auto candidate=r.endpoint().candidate;
    auto description=app::test::description();candidate.hid_description=&description;
    check(r.registry.select(candidate).driver==&r.driver,"specialized match beats Generic");
    candidate.device.identity.usage=5;
    check(r.registry.select(candidate).driver==&r.driver,"Gamepad usage also matches");
    candidate.device.identity.bus=input::Bus::Bluetooth;
    check(!r.driver.matches(candidate),"wired match only");
    candidate=r.endpoint().candidate;candidate.source_kind=input::InputSourceKind::NativeState;
    check(!r.driver.matches(candidate)&&!r.driver.create(candidate),"Switch USB cannot parse a native snapshot as HID");
    candidate=r.endpoint().candidate;candidate.device_class=input::SourceDeviceClass::Virtual;
    check(!r.driver.matches(candidate)&&!r.driver.create(candidate),"Switch USB excludes explicitly virtual sources");
    check(r.start()==output::Status::Ok,"authorized actual Switch App initialization");
    check(r.transport->writes.size()==13 && r.transport->feature_writes==0,"finite known initialization sequence; no feature writes");
    const std::array<std::uint8_t,13> commands{1,2,3,2,4,0x10,0x10,0x10,0x10,0x48,3,0x40,4};
    for(std::size_t i=0;i<commands.size();++i)check(r.transport->writes[i][r.transport->writes[i][0]==0x80 ? 1:10]==commands[i],"USB initialization order");
    check(r.transport->starts==1 && r.application->session().stats().active_drivers==std::vector<std::string>{"switch-pro-usb"},"one authoritative driver/reader");
    auto report=input_report();r.report(report,20*ms);r.report(report,35*ms);
    check(r.edges(true)==1 && r.edges(false)==0,"held button does not duplicate down");
    const auto caps=r.application->observation()->capabilities();
    check(caps && caps->button_count==12 && caps->axis_count==6 && caps->hat_count==1 && caps->gyro,"Switch App capability publication");
    check(r.application->observation()->samples()==2 && r.application->session().stats().core_frames==2,
        "unconfirmed static batch supplies one provisional observation per report without delaying controls");
    check(r.output->deliveries.back().frame.source_timestamp_ns==35*ms,"source timestamp reaches actual Output");
    report[3]=0;r.report(report,50*ms);check(r.edges(false)==1,"button release through Core/Output");
    r.clock.fire(100*ms);r.clock.fire(150*ms); // no input re-clock: one-shot recovery only
    check(r.transport->writes.back()[0]==0x80 && r.transport->writes.back()[1]==4,"scheduled idle recovery");
    for(const auto& b:r.transport->writes)check(r.driver.permits_input_lifecycle_write(b),"all actual requests meet protocol policy");
    auto forbidden=r.transport->writes.front();forbidden[2]=1;
    check(!r.driver.permits_input_lifecycle_write(forbidden),"arbitrary proprietary payload rejected");
    forbidden.assign(64,0);forbidden[0]=0x10;
    check(!r.driver.permits_input_lifecycle_write(forbidden),"rumble report denied");
    forbidden=r.transport->writes.back();forbidden[1]=5;
    check(!r.driver.permits_input_lifecycle_write(forbidden),"unknown command denied");
    forbidden=r.transport->writes[5];forbidden[10]=0x11;
    check(!r.driver.permits_input_lifecycle_write(forbidden),"SPI writes denied");
    forbidden=r.transport->writes[5];forbidden[11]^=1;
    check(!r.driver.permits_input_lifecycle_write(forbidden),"unlisted calibration address denied");
    forbidden=r.transport->writes[5];forbidden[16]=1;
    check(!r.driver.permits_input_lifecycle_write(forbidden),"hidden trailing payload denied");
    forbidden=r.transport->writes[10];forbidden[10]=0x30;
    check(!r.driver.permits_input_lifecycle_write(forbidden),"player lights excluded from input authorization");
    forbidden=r.transport->writes[10];forbidden[2]=1;
    check(!r.driver.permits_input_lifecycle_write(forbidden),"non-neutral motor content denied");
    forbidden.resize(63);check(!r.driver.permits_input_lifecycle_write(forbidden),"wrong report length denied");
    check(r.application->session().shutdown()==output::Status::Ok,"normal final release");
    check(!r.transport->opened && !r.transport->reading && r.clock.empty(),"shutdown resources");
    check(r.transport->writes.back()[10]==3 && r.transport->writes.back()[11]==0x3f,"restore simple mode");
}
void field_contract() {
    Rig r;input::UnifiedPhysicalInputFrame last;
    input::DeviceRuntime runtime(*r.transport,r.clock,r.registry);
    check(runtime.open(r.endpoint().candidate,[&](const auto& f){last=f;}),"same production Runtime field test");
    r.transport->emit(input_report(),20*ms);
    check(last.buttons.size()==12 && last.axes.size()==6 && last.hats[0]==3 && last.buttons[0],"actual Switch fields");
    // Signed int16 Y complement matches SDL: calibrated center 0 becomes -1.
    // (3000 - 2048) * 32767 / (1600 * 0.7) truncates to 27851.
    check(last.axes[0]==27851 && last.axes[1]==-1 && last.axes[2]==0 && last.axes[3]==-1,"calibrated sticks");
    check(last.sensor_samples.size()==3 && last.sensor_samples[0].timestamp_ns==20*ms &&
        last.sensor_samples[2].timestamp_ns==20*ms && last.sensor_samples[0].source_report_sequence==last.sequence,"ordered sensor timing/provenance");
    check(last.hid_description && last.hid_description->origin==input::HidInputDescription::Origin::ProtocolLogical &&
          last.hid_description->buttons==12 && last.hid_description->axes==6 &&
          last.hid_report_fields.size()==56 && last.hid_sensor_sample_times.size()==6,
          "Switch Pro declares its own HID-v1 controls and complete three-sample sensor batch");
    hid_standard_roundtrip(last);
    check(last.hid_report_fields[0].logical_value==1 &&
          last.hid_report_fields[12].logical_value==last.axes[0] &&
          last.hid_report_fields[12].protocol_value_before_projection==3000 &&
          last.hid_report_fields[18].usage==0x39 &&
          last.hid_report_fields[18].logical_value==1 &&
          last.hid_report_fields[18].protocol_value_before_projection==3,
          "HID-v1 button, normalized stick with original 12-bit value, and hat projection remain distinct");
    check(last.hid_report_fields[19].sample_ordinal==0 &&
          last.hid_report_fields[20].sample_ordinal==1 &&
          last.hid_report_fields[21].sample_ordinal==2 &&
          last.hid_description->fields[19].unit==0xF012 &&
          last.hid_description->fields[19].unit_exponent==-6 &&
          last.hid_report_fields[39].usage_page==0xff00 &&
          last.hid_report_fields[39].logical_value==32 &&
          last.hid_sensor_sample_times[0].timing==input::SensorTiming::Unspecified &&
          !last.hid_sensor_sample_times[0].measurement_time &&
          last.hid_sensor_sample_times[0].timestamp_ns==20*ms &&
          last.hid_sensor_sample_times[0].source_arrival_timestamp_ns==20*ms,
          "all wire IMU slots preserve raw values, chronological ordinals and Host provenance");
    core::CoreProcessor hid_consumer(core::BasicProfile{});
    hid_consumer.process(last);
    core::BasicBinding numbered{1,{core::SourceKind::Button,0},{core::TargetKind::Keyboard,32}};
    auto selected=numbered;
    selected.source.hid=core::HidFieldSelector{9,1,1,0,{{1,5,0}}};
    core::CoreProcessor numbered_core(core::BasicProfile{{},{},{numbered}}),selected_core(core::BasicProfile{{},{},{selected}});
    const auto first_old=numbered_core.process(last),first_hid=selected_core.process(last);
    check(first_old.events.size()==1 && first_hid.events.size()==1 &&
          first_old.events[0].pressed && first_hid.events[0].pressed,
          "numbered and HID-selected Switch button both press once");
    const auto* state=hid_consumer.input_state().find({last.identity,0});
    check(state && state->sensor_readings().size()==6,
          "Switch report reaches the same Core HID sensor consumer as Generic HID and DSE");
    auto mcu=input_report();mcu[0]=0x31;r.transport->emit(mcu,35*ms);
    check(last.hid_report_fields.size()==56 && last.hid_report_fields.front().report_id==1 &&
          last.hid_report_fields.back().logical_value==0x31,
          "0x31 MCU packet uses the same logical controls; its exact wire ID remains observable");
    hid_consumer.process(last);
    check(numbered_core.process(last).events.empty() && selected_core.process(last).events.empty(),
          "0x30 to 0x31 packet change does not duplicate the held edge");
    std::array<std::uint8_t,12> simple{};simple[0]=0x3f;simple[3]=8;
    r.transport->emit(simple,50*ms);
    check(last.hid_report_fields.size()==56 && last.hid_report_fields.front().report_id==1 &&
          last.hid_report_fields.back().logical_value==0x3f &&
          last.hid_sensor_sample_times.empty() && last.sensor_samples.empty(),
          "simple report publishes controls but never replays the prior IMU batch");
    hid_standard_roundtrip(last);
    check(std::all_of(last.hid_report_fields.begin()+19,last.hid_report_fields.end()-1,
                      [](const auto& value){return !value.valid && value.has_null &&
                          value.logical_value<value.logical_min;}),
          "0x3f carries explicit HID Null State for all absent IMU slots");
    hid_consumer.process(last);
    const auto released_old=numbered_core.process(last),released_hid=selected_core.process(last);
    check(released_old.events.size()==1 && released_hid.events.size()==1 &&
          !released_old.events[0].pressed && !released_hid.events[0].pressed,
          "0x3f mode change releases numbered and HID-selected Switch controls equally");
    check(hid_consumer.input_state().find({last.identity,0})->sensor_readings().empty(),
          "Core HID sensor view invalidates absent 0x3f samples");
    runtime.close();
}
void calibration_fallbacks() {
    for(bool left:{false,true})for(bool right:{false,true})for(bool missing_imu:{false,true}) {
        Rig r;r.transport->user_left_cal=left;r.transport->user_right_cal=right;
        r.transport->fail_factory_sticks=left&&right;r.transport->fail_factory_imu=missing_imu;
        input::DeviceRuntime runtime(*r.transport,r.clock,r.registry);input::UnifiedPhysicalInputFrame f;
        check(runtime.open(r.endpoint().candidate,[&](const auto& v){f=v;}),"SDL user/factory stick and nominal IMU fallback initialization");
        const bool read_factory=std::any_of(r.transport->writes.begin(),r.transport->writes.end(),[](const auto& b){return b[0]==1&&b[10]==0x10&&b[11]==0x3d&&b[12]==0x60;});
        check(read_factory==!(left&&right),"factory read only for missing side, no dependency when both user blocks exist");
        auto b=input_report();
        auto stick=[&](unsigned at,int x,int y){b[at]=std::uint8_t(x);b[at+1]=std::uint8_t((x>>8)|(y<<4));b[at+2]=std::uint8_t(y>>4);};
        stick(6,left?2000:2048,left?2000:2048);stick(9,right?2100:2048,right?2100:2048);
        for(unsigned slot=0;slot<3;++slot){const unsigned at=13+12*slot;
            b[at]=0;b[at+1]=0x10; // raw acceleration X = 4096
            b[at+6]=100;b[at+7]=0;
        }
        r.transport->emit(b,20*ms);
        check(f.axes[0]==0&&f.axes[1]==-1&&f.axes[2]==0&&f.axes[3]==-1,"independent calibrated user/factory centers, not overwritten");
        check(f.sensor_samples.size()==3,"fallback retains actual three-sample batch");
        if(missing_imu)check(std::abs(f.accel[2]+9.80665f)<1e-5&&std::abs(f.gyro[2]+100.f/14.2842f*3.14159265358979323846f/180.f)<1e-6,"SDL nominal IMU SI units, not zero/fabricated calibration");
        runtime.close();check(!r.transport->reading&&!r.transport->opened&&r.clock.empty(),"calibration fallback clean close");
    }
    Rig r;r.transport->user_left_cal=r.transport->user_right_cal=true;
    r.transport->fail_factory_sticks=r.transport->fail_factory_imu=true;
    check(r.start()==output::Status::Ok,"fallback through formal authorized App, typed Profile and Fake");
    auto b=input_report();r.report(b,20*ms);r.report(b,35*ms);b[3]=0;r.report(b,50*ms);
    check(r.edges(true)==1&&r.edges(false)==1,"fallback preserves held ownership and release");
    r.transport->disconnect();r.application->session().synchronize();
    check(r.application->session().shutdown()==output::Status::Ok&&r.application->session().stats().final_release_delivered,"fallback formal disconnect final release");
    Rig incomplete;incomplete.transport->user_left_cal=true;incomplete.transport->fail_factory_sticks=true;
    check(incomplete.start()!=output::Status::Ok&&incomplete.application->session().stats().core_frames==0,"one calibrated side cannot hide missing required other-side calibration");
}
void optional_usb_replies() {
    for(unsigned missing=1;missing<=3;++missing){
        Rig r;r.transport->no_high_speed_reply=(missing&1)!=0;r.transport->no_second_handshake_reply=(missing&2)!=0;
        check(r.start()==output::Status::Ok,"SDL optional USB high-speed/second-handshake ACKs need not exist");
        auto b=input_report();r.report(b,20*ms);b[3]=0;r.report(b,35*ms);
        check(r.edges(true)==1&&r.edges(false)==1,"optional-ACK compatible controller uses same Core/Fake ownership");
        check(r.application->session().shutdown()==output::Status::Ok&&r.application->session().stats().final_release_delivered,"optional ACK case still verifies setup/mode and final release");
        check(!r.transport->opened&&!r.transport->reading&&r.clock.empty(),"optional ACK close has no pending reader/timer");
    }
    Rig rejected;rejected.transport->no_handshake_reply=true;
    check(rejected.start()!=output::Status::Ok&&rejected.application->session().stats().core_frames==0,"first USB handshake remains mandatory, no fabricated successful initialization");
    check(!rejected.transport->opened&&!rejected.transport->reading&&rejected.clock.empty(),"mandatory handshake failure cleans up");
    Rig force;force.transport->fail_force_usb=true;
    check(force.start()!=output::Status::Ok&&force.application->session().stats().core_frames==0,"ForceUSB write remains mandatory");
}
void sensor_burst_replay() {
    // Same three IMU batches, different delivery times. This isolates our
    // interval assignment; it is NOT a reconstruction of the user's BT stream.
    for(auto type:{input::protocols::SwitchController::Pro,input::protocols::SwitchController::JoyConLeft,input::protocols::SwitchController::JoyConRight})for(bool bt:{false,true})for(bool burst:{false,true}) {
        if(!bt&&type!=input::protocols::SwitchController::Pro)continue;
        Clock clock;input::protocols::SwitchBluetoothDriver driver(type);input::protocols::SwitchProDriver wired;
        input::ProtocolRegistry registry;registry.add(driver);registry.add(wired);auto t=std::make_shared<Endpoint>();auto sink=std::make_shared<Sink>();
        t->bt_only=bt;t->controller_type=type==input::protocols::SwitchController::Pro?3:type==input::protocols::SwitchController::JoyConLeft?1:2;input::ProtocolCandidate c;
        c.device.identity={0x057e,std::uint16_t(t->controller_type==3?0x2009:t->controller_type==1?0x2006:0x2007),1,1,4,0,bt?input::Bus::Bluetooth:input::Bus::Usb};c.device.locator.opaque="sensor-burst-fixture";
        core::BasicBinding g{1,{core::SourceKind::Gyro,0},{core::TargetKind::MouseMotion,0}};
        const float rate=(936.f/16384.f*3.14159265358979323846f/180.f)*16384.f;
        g.gyro=core::GyroConfig{{},{},2,0,1,1,1000./double(rate),0,100*ms};
        // This fixture compares numerical input-arrival policies; physical
        // output waiting has its own fake-clock and Windows timer tests.
        std::atomic<std::uint64_t> output_time{1'000'000'000};app::Options options;
        options.output_monotonic_clock=[&]{return output_time.fetch_add(10*ms);};
        app::Orchestrator session(registry,clock,options);
        check(session.start(core::BasicProfile{{},{},{g}},{{{1,output::all_families,sink}}},{app::InputEndpoint{1,t,&clock,c,{}}})==output::Status::Ok,"Switch burst replay uses formal Runtime/Core/OutputRuntime/Fake");
        auto still=input_report();
        for(unsigned slot=0;slot<3;++slot){const auto at=13+12*slot;
            std::fill_n(still.begin()+at,12,0);still[at+1]=0x10;}
        for(unsigned i=0;i<=668;++i){t->emit(still,(100+15*i)*ms);
            check(session.synchronize()==output::Status::Ok,"Switch stationary Core calibration");}
        for(unsigned n=0;n<3;++n){auto b=input_report();
            for(unsigned slot=0;slot<3;++slot){const auto at=13+12*slot;std::fill_n(b.begin()+at,12,0);b[at+1]=0x10;
                if(n<2)b[at+7]=0xc0; // raw Gyro X = -16384 -> canonical gyro[2] positive
            }
            const auto arrival=(10320+(n==0?100:n==1?(burst?254:115):(burst?255:130)))*ms;
            t->emit(b,arrival);check(session.synchronize()==output::Status::Ok,"ordered source batches delivered without a processing clock");
        }
        t->disconnect();session.synchronize();check(session.shutdown()==output::Status::Ok&&session.stats().final_release_delivered,"burst fixture closes/releases normally");
        double x=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::MouseMotion)x+=e.x;
        std::cout<<"SWITCH_TIME_REPLAY type="<<unsigned(t->controller_type)<<" bt="<<bt<<" burst="<<burst<<" same_rates=1 mouse_x="<<x<<"\n";
        check(burst?(x>0&&x<=15):x==15,"unconfirmed static windows retain motion without integrating host stalls or claiming three independent samples");
    }
}
void sensor_window_and_restart() {
    Clock clock;clock.now=100*ms;input::protocols::SwitchBluetoothDriver driver(input::protocols::SwitchController::JoyConRight);
    input::ProtocolRegistry registry;registry.add(driver);
    auto make_candidate=[](){input::ProtocolCandidate c;c.device.identity={0x057e,0x2007,1,1,4,0,input::Bus::Bluetooth};c.device.locator.opaque="window-fixture";return c;};
    Endpoint a,b;a.bt_only=b.bt_only=true;a.controller_type=b.controller_type=2;
    input::DeviceRuntime ra(a,clock,registry),rb(b,clock,registry);input::UnifiedPhysicalInputFrame fa,fb;
    CoreTimeProbe time_a,time_b;std::vector<std::uint64_t> ta,tb;
    auto ca=make_candidate(),cb=make_candidate();ca.physical_id="window-A";cb.physical_id="window-B";
    check(ra.open(ca,[&](const auto& f){fa=f;ta=time_a.observe(f);})&&
          rb.open(cb,[&](const auto& f){fb=f;tb=time_b.observe(f);}),"independent Input sessions");
    auto packet=input_report();
    for(unsigned slot=0;slot<3;++slot){const auto at=13+slot*12;std::fill_n(packet.begin()+at,12,0);packet[at+1]=0x10;}
    for(unsigned i=1;i<=333;++i)a.emit(packet,(100+18*i)*ms);
    check(ta.back()==5976*ms,"Core estimates 6ms slots from observed 18ms reports");
    auto absent=packet;std::fill(absent.begin()+13,absent.end(),0);a.emit(absent,6095*ms);
    check(fa.sensor_samples.empty(),"zero-acceleration batch does not fabricate estimated samples");
    a.emit(packet,6112*ms); // 1002 samples / 6012 ms -> exactly 6 ms per sample
    check(ta.front()==5982*ms&&ta.back()==5994*ms,"Core observation window does not retime established cadence");
    check(fa.sensor_samples.front().timing==input::SensorTiming::Unspecified&&input::valid_frame_shape(fa),"Input does not claim a device clock");
    auto invalid=fa;invalid.sensor_samples[0].timing=input::SensorTiming::ArrivalEstimated;
    invalid.sensor_samples[0].measurement_time=input::SensorMeasurementTime{0,0};
    check(!input::valid_frame_shape(invalid),"invalid estimated segment is rejected");
    b.emit(packet,200*ms);check(tb.front()==0&&tb.back()==0,"other consumer does not inherit cadence");
    a.emit(packet,6111*ms);check(ra.decode_failures()==1,"backwards arrival remains rejected");
    ra.close();check(ra.protocol_diagnostic().find("timing=HOST_REPORT_ARRIVAL samples=1002 hardware_sample_clock=0")!=std::string::npos,"Input diagnostic reports only observed facts");
    time_a={};check(ra.open(ca,[&](const auto& f){fa=f;ta=time_a.observe(f);}),"explicit restart owns a fresh protocol session");
    a.emit(packet,200*ms);check(ta.front()==0&&ta.back()==0,"consumer restart has no old cadence");
    ra.close();rb.close();check(!a.reading&&!b.reading&&clock.empty(),"estimated clocks create no extra worker or timer");
    Endpoint startup;startup.bt_only=true;startup.controller_type=2;input::DeviceRuntime pending(startup,clock,registry);
    check(pending.open(ca,[&](const auto& f){fa=f;}),"first completion can precede the ready transition");
    startup.emit(packet,90*ms);check(pending.accepted_reports()==1&&!fa.sensor_samples.front().measurement_time,"initialization dispatch race does not invent a sample clock");pending.close();
}
void estimated_rate_and_core_integration() {
    // Logical-time reports traverse the real Registry/DeviceRuntime/Core path.
    // Repeating all IMU values also proves that equality never deduplicates slots.
    for(const auto period : {1*ms,2*ms,4*ms,8*ms,11*ms,15*ms}) {
        Clock clock;clock.now=100*ms;
        input::protocols::SwitchProDriver driver;input::ProtocolRegistry registry;registry.add(driver);
        Endpoint transport;input::ProtocolCandidate candidate;
        candidate.device.identity={0x057e,0x2009,1,1,4,0,input::Bus::Usb};
        candidate.device.locator.opaque="estimated-rate-fixture";
        input::DeviceRuntime runtime(transport,clock,registry);
        core::BasicBinding gyro{1,{core::SourceKind::Gyro,0},{core::TargetKind::MouseMotion,0}};
        const float rate=(936.f/16384.f*3.14159265358979323846f/180.f)*16384.f;
        gyro.gyro=core::GyroConfig{{},{},2,0,1,1,1000./double(rate),0,500*ms};
        core::CoreProcessor processor(core::BasicProfile{{},{},{gyro}});
        CoreTimeProbe time;
        std::uint64_t first_measurement=0,last_measurement=0,first_host=0,last_host=0;
        std::size_t samples=0;double motion=0;bool prepared{};
        check(runtime.open(candidate,[&](const auto& frame){
            if(frame.sensor_samples.empty())return;
            if(!prepared){mapper::test::calibrate_hid_replay(processor,frame);prepared=true;}
            const auto times=time.observe(frame);
            if(!samples){first_measurement=times.front();
                first_host=frame.sensor_samples.front().timestamp_ns;}
            samples+=frame.sensor_samples.size();
            last_measurement=times.back();
            last_host=frame.sensor_samples.back().timestamp_ns;
            const auto output=processor.process(frame);
            for(const auto& event:output.events)if(event.kind==core::EventKind::MouseMotion)motion+=event.x;
        }),"estimated rate opens through formal Runtime");
        auto packet=input_report();
        for(unsigned slot=0;slot<3;++slot){const auto at=13+12*slot;
            packet[at+6]=0;packet[at+7]=0xc0;}
        const auto count=unsigned((2000*ms)/period);
        for(unsigned i=0;i<count;++i)transport.emit(packet,100*ms+(i+1)*period);
        const auto host_span=last_host-first_host,measurement_span=last_measurement-first_measurement;
        check(samples==3*count,"equal-valued independent samples are never discarded");
        check(measurement_span>host_span-20*ms && measurement_span<host_span+20*ms,
              "Core-estimated duration follows observed report rate");
        check(std::abs(motion-double(measurement_span)/double(ms))<=2,
              "Core integrates its estimated measurement clock once, in seconds");
        std::cout<<"SWITCH_ESTIMATED_RATE period_ns="<<period<<" reports="<<count
                 <<" host_span_ns="<<host_span<<" measurement_span_ns="<<measurement_span
                 <<" core_mouse_counts="<<motion<<'\n';
        runtime.close();
    }
}
void estimated_rate_changes_and_bursts() {
    const auto run=[](const std::vector<std::uint64_t>& gaps) {
        Clock clock;clock.now=100*ms;input::protocols::SwitchProDriver driver;
        input::ProtocolRegistry registry;registry.add(driver);Endpoint transport;
        input::ProtocolCandidate candidate;
        candidate.device.identity={0x057e,0x2009,1,1,4,0,input::Bus::Usb};
        candidate.device.locator.opaque="estimated-transition-fixture";
        input::DeviceRuntime runtime(transport,clock,registry);
        std::vector<std::uint64_t> measurement;
        CoreTimeProbe time;
        check(runtime.open(candidate,[&](const auto& frame){
            if(!frame.sensor_samples.empty())
                measurement.push_back(time.observe(frame).back());
        }),"rate transition opens through formal Runtime");
        const auto packet=input_report();std::uint64_t arrival=110*ms;
        transport.emit(packet,arrival);
        for(const auto gap:gaps){arrival+=gap;transport.emit(packet,arrival);}
        runtime.close();return measurement;
    };
    std::vector<std::uint64_t> changed(80,8*ms);
    changed.insert(changed.end(),80,15*ms);
    const auto stamps=run(changed);
    const auto host_elapsed=80*8*ms+80*15*ms;
    const auto measured=stamps.back()-stamps.front();
    check(measured>host_elapsed-25*ms&&measured<host_elapsed+25*ms,
          "8ms to 15ms rate change converges without long-window clock drift");
    check(stamps.back()-stamps[80]>80*15*ms-25*ms,
          "new rate affects measurement before 1000 received samples");
    std::vector<std::uint64_t> burst(16,8*ms);
    burst.push_back(100*ms);burst.insert(burst.end(),8,1*ms);
    burst.insert(burst.end(),16,8*ms);
    const auto delayed=run(burst);
    check(delayed[17]-delayed[16]<20*ms,
          "one late USB completion does not create a 100ms gyro impulse");
    check(delayed.back()>delayed[17]&&delayed.back()-delayed[25]>100*ms,
          "fresh motion resumes after a delayed and bursty delivery");
    const std::vector<std::uint64_t> long_run(3125,8*ms);
    const auto stable=run(long_run);
    const auto stable_host=3125*8*ms;
    const auto stable_measurement=stable.back()-stable.front();
    check(stable_measurement>stable_host-20*ms&&stable_measurement<stable_host+20*ms,
          "25s 125Hz logical replay has no accumulated startup-scale clock drift");
    std::cout<<"SWITCH_ESTIMATED_TRANSITION host_span_ns="<<host_elapsed
             <<" measurement_span_ns="<<measured
             <<" delayed_batch_advance_ns="<<delayed[17]-delayed[16]
             <<" stable_25s_host_ns="<<stable_host
             <<" stable_25s_measurement_ns="<<stable_measurement<<'\n';
}
void slow_period_confirmation_regression() {
    struct Result {
        std::vector<std::uint64_t> measurement, host;
        std::vector<double> frame_motion;
        std::uint64_t max_sample_dt{};
        std::size_t samples{};
        double motion{};
    };
    const auto run=[](const std::vector<std::uint64_t>& gaps,
                      const std::vector<int>& rates = std::vector<int>{},bool joycon=false) {
        Clock clock;clock.now=100*ms;
        input::protocols::SwitchProDriver pro;
        input::protocols::SwitchBluetoothDriver con(input::protocols::SwitchController::JoyConRight);
        input::ProtocolRegistry registry;registry.add(joycon ?
            static_cast<const input::ProtocolDriver&>(con) : static_cast<const input::ProtocolDriver&>(pro));
        Endpoint transport;transport.bt_only=joycon;transport.controller_type=joycon ? 2 : 3;
        input::ProtocolCandidate candidate;
        candidate.device.identity={0x057e,joycon ? std::uint16_t{0x2007} : std::uint16_t{0x2009},
                                   1,1,4,0,joycon ? input::Bus::Bluetooth : input::Bus::Usb};
        candidate.device.locator.opaque="slow-period-fixture";
        input::DeviceRuntime runtime(transport,clock,registry);
        core::BasicBinding gyro{1,{core::SourceKind::Gyro,0},{core::TargetKind::MouseMotion,0}};
        const float native_rate=(936.f/16384.f*3.14159265358979323846f/180.f)*16384.f;
        gyro.gyro=core::GyroConfig{{},{},2,0,1,1,1000./double(native_rate),0,500*ms};
        core::CoreProcessor processor(core::BasicProfile{{},{},{gyro}});
        CoreTimeProbe time;bool prepared{};
        Result result;std::uint64_t previous{};bool have_previous=false;
        check(runtime.open(candidate,[&](const auto& frame){
            check(frame.sensor_samples.size()==3,"every Switch report retains three IMU slots");
            if(!prepared){mapper::test::calibrate_hid_replay(processor,frame);prepared=true;}
            const auto times=time.observe(frame);
            for(const auto current:times) {
                if(have_previous) {
                    check(current>=previous,"Core estimate never runs backwards");
                    result.max_sample_dt=std::max(result.max_sample_dt,current-previous);
                }
                previous=current;have_previous=true;++result.samples;
            }
            result.measurement.push_back(times.back());
            result.host.push_back(frame.sensor_samples.back().timestamp_ns);
            double frame_motion=0;
            for(const auto& event:processor.process(frame).events)
                if(event.kind==core::EventKind::MouseMotion)frame_motion+=event.x;
            result.motion+=frame_motion;
            result.frame_motion.push_back(frame_motion);
        }),"slow-period fixture opens the formal Input/Core path");
        auto packet=input_report();std::uint64_t arrival=110*ms;
        const auto emit=[&](int rate) {
            for(unsigned slot=0;slot<3;++slot) {
                const auto at=13+slot*12;
                packet[at+6]=0;
                packet[at+7]=rate>0 ? 0xc0 : rate<0 ? 0x40 : 0;
            }
            transport.emit(packet,arrival);
        };
        emit(rates.empty() ? 1 : rates.front());
        for(std::size_t i=0;i<gaps.size();++i) {
            arrival+=gaps[i];emit(rates.empty() ? 1 : rates[i+1]);
        }
        check(result.measurement.size()==gaps.size()+1 && result.samples==3*(gaps.size()+1),
              "all reports and IMU slots reach Core");
        runtime.close();return result;
    };
    const auto repeat=[](std::size_t n,std::uint64_t gap){return std::vector<std::uint64_t>(n,gap);};
    for(const auto gap:{1*ms,2*ms,4*ms,8*ms,11*ms,15*ms,20*ms,30*ms,40*ms,50*ms,100*ms}) {
        const auto r=run(repeat(40,gap));
        const auto host=r.host.back()-r.host[r.host.size()-11];
        const auto measured=r.measurement.back()-r.measurement[r.measurement.size()-11];
        check(measured>host-100'000 && measured<host+100'000,
              "a stable report rate does not retain a wrong measurement multiplier");
        check(std::abs(r.motion-double(r.measurement.back())/double(ms))<=2,
              "Core integrates the same established time as Input publishes");
        std::cout<<"SWITCH_SLOW_STABLE gap_ns="<<gap<<" host_last10_ns="<<host
                 <<" core_dt_last10_ns="<<measured<<" max_sample_dt_ns="<<r.max_sample_dt<<'\n';
    }
    auto up=repeat(40,8*ms);up.insert(up.end(),40,40*ms);
    const auto slower=run(up);
    check(slower.measurement[41]-slower.measurement[40]<20*ms,
          "first long completion cannot immediately create a large step");
    check(slower.measurement[42]-slower.measurement[41]<20*ms,
          "second long completion remains unconfirmed");
    check(slower.measurement[43]-slower.measurement[42]>39*ms &&
          slower.measurement[43]-slower.measurement[42]<41*ms,
          "third similar long gap confirms the new period");
    check(slower.measurement.back()-slower.measurement[70]>10*40*ms-100'000,
          "confirmed 40ms reports do not accumulate a continuing deficit");
    auto down=repeat(40,40*ms);down.insert(down.end(),40,8*ms);
    const auto faster=run(down);
    check(faster.measurement.back()-faster.measurement[70]>10*8*ms-100'000 &&
          faster.measurement.back()-faster.measurement[70]<10*8*ms+100'000,
          "a confirmed slow period returns to normal rate");
    auto roundtrip=up;roundtrip.insert(roundtrip.end(),40,8*ms);
    const auto returned=run(roundtrip);
    check(returned.measurement.back()-returned.measurement[110]>10*8*ms-100'000,
          "8-to-40-to-8ms remains bounded after settling");
    auto normal_up=repeat(40,8*ms);normal_up.insert(normal_up.end(),40,15*ms);
    const auto fifteen=run(normal_up);
    check(fifteen.host.back()-fifteen.host.front()-
          (fifteen.measurement.back()-fifteen.measurement.front())>10*ms &&
          fifteen.host.back()-fifteen.host.front()-
          (fifteen.measurement.back()-fifteen.measurement.front())<11*ms,
          "8-to-15ms retains its finite, non-catching-up phase deficit");
    auto normal_down=repeat(40,15*ms);normal_down.insert(normal_down.end(),40,8*ms);
    const auto eight=run(normal_down);
    check(eight.measurement.back()-eight.measurement.front()-
          (eight.host.back()-eight.host.front())>10*ms &&
          eight.measurement.back()-eight.measurement.front()-
          (eight.host.back()-eight.host.front())<11*ms,
          "15-to-8ms retains its bounded opposite phase offset");
    auto uneven=repeat(40,8*ms);
    for(unsigned i=0;i<80;++i)uneven.push_back(i%2 ? 60*ms : 40*ms);
    const auto variable=run(uneven);
    check(variable.measurement.back()-variable.measurement[100]>
              variable.host.back()-variable.host[100]-100'000 &&
          variable.measurement.back()-variable.measurement[100]<
              variable.host.back()-variable.host[100]+100'000,
          "repeated uneven slow arrivals do not stay on the prior 8ms multiplier");
    for(const auto delayed:{40*ms,100*ms}) {
        auto burst=repeat(40,8*ms);burst.push_back(delayed);
        burst.insert(burst.end(),40,8*ms);
        const auto r=run(burst);
        check(r.measurement[41]-r.measurement[40]<10*ms && r.max_sample_dt<10*ms,
              "isolated long arrival does not turn into a gyro impulse");
    }
    auto dropped=repeat(40,8*ms);dropped.insert(dropped.end(),{16*ms,24*ms,8*ms,8*ms,8*ms});
    const auto missing=run(dropped);
    check(missing.measurement.back()>missing.measurement[40],
          "missing reports and resumed input keep advancing");
    auto short_burst=repeat(40,8*ms);
    short_burst.insert(short_burst.end(),{16*ms,500'000,8*ms,8*ms,8*ms,8*ms});
    const auto jitter=run(short_burst);
    check(jitter.max_sample_dt<10*ms,"a short host burst cannot make an abnormal sample dt");
    auto isolated_stall=repeat(40,8*ms);
    isolated_stall.insert(isolated_stall.end(),{100*ms,500'000,8*ms,8*ms,8*ms,8*ms});
    const auto stalled=run(isolated_stall);
    check(stalled.max_sample_dt<10*ms &&
          stalled.measurement[41]-stalled.measurement[40]<10*ms,
          "one unbalanced long/short pair cannot convert a stall into a gyro impulse");
    auto motion=repeat(40,8*ms);motion.insert(motion.end(),40,40*ms);
    auto stopped=std::vector<int>(motion.size()+1,1);
    std::fill(stopped.begin()+43,stopped.end(),0);
    const auto stop=run(motion,stopped);
    check(stop.motion>0 && stop.motion<400,"sudden stop does not integrate the whole long-report tail");
    check(std::all_of(stop.frame_motion.begin()+43,stop.frame_motion.end(),
                      [](double x){return x==0;}),"no motion is emitted after a stopped gyro batch");
    std::fill(stopped.begin()+43,stopped.end(),-1);
    const auto reverse=run(motion,stopped);
    check(reverse.motion<stop.motion,"direction reversal reaches the same Core integrator");
    const auto joy=run(up,{},true);
    check(joy.measurement[43]-joy.measurement[42]>39*ms,
          "Joy-Con shares the confirmed slow-period estimator");
    std::cout<<"SWITCH_SLOW_TRANSITION host_ns="<<slower.host.back()-slower.host.front()
             <<" measurement_ns="<<slower.measurement.back()-slower.measurement.front()
             <<" confirm_after_long_reports=3 max_sample_dt_ns="<<slower.max_sample_dt
             <<" down_host_ns="<<faster.host.back()-faster.host.front()
             <<" down_measurement_ns="<<faster.measurement.back()-faster.measurement.front()
             <<" roundtrip_host_ns="<<returned.host.back()-returned.host.front()
             <<" roundtrip_measurement_ns="<<returned.measurement.back()-returned.measurement.front()
             <<" uneven_host_ns="<<variable.host.back()-variable.host.front()
             <<" uneven_measurement_ns="<<variable.measurement.back()-variable.measurement.front()
             <<" stop_counts="<<stop.motion<<" reverse_counts="<<reverse.motion<<'\n';
}
void independent_and_rolling_motion() {
    struct Result {double counts{};int first{-1},last{-1};};
    const auto run=[](unsigned scenario,bool rolling) {
        Clock clock;clock.now=100*ms;input::protocols::SwitchProDriver driver;
        input::ProtocolRegistry registry;registry.add(driver);Endpoint transport;
        input::ProtocolCandidate candidate;
        candidate.device.identity={0x057e,0x2009,1,1,4,0,input::Bus::Usb};
        candidate.device.locator.opaque="imu-layout-fixture";
        input::DeviceRuntime runtime(transport,clock,registry);
        core::BasicBinding gyro{1,{core::SourceKind::Gyro,0},{core::TargetKind::MouseMotion,0}};
        const float rate=(936.f/16384.f*3.14159265358979323846f/180.f)*16384.f;
        gyro.gyro=core::GyroConfig{{},{},2,0,1,1,1000./double(rate),0,100*ms};
        core::CoreProcessor processor(core::BasicProfile{{},{},{gyro}});
        Result result;int report_index=-1;
        check(runtime.open(candidate,[&](const auto& frame){
            const auto output=processor.process(frame);
            for(const auto& event:output.events)if(event.kind==core::EventKind::MouseMotion&&event.x){
                result.counts+=event.x;
                if(result.first<0)result.first=report_index;
                result.last=report_index;
            }
        }),"fresh and rolling layouts use the same formal Input/Core pipeline");
        const auto amplitude=[&](std::int64_t time_ns) {
            if(time_ns<0)return 0.0;
            switch(scenario) {
            case 0:return 1.0; // constant
            case 1:return std::min(1.0,double(time_ns)/double(400*ms)); // accelerating
            case 2:return time_ns<400*ms ? 1.0:0.0; // sudden stop
            case 3:return time_ns<400*ms ? 1.0:time_ns<800*ms ? -1.0:0.0;
            default:return time_ns>=200*ms&&time_ns<232*ms ? 1.0:0.0; // short full-rate flick
            }
        };
        for(unsigned i=0;i<250;++i){
            auto packet=input_report();report_index=int(i);
            for(unsigned slot=0;slot<3;++slot){
                const auto index=rolling ? std::int64_t(i)+std::int64_t(slot)-2:
                    std::int64_t(i)*3+slot;
                const auto time_ns=index*(rolling ? 8*ms:8*ms/3);
                const auto raw=static_cast<std::int16_t>(std::lround(-16384*amplitude(time_ns)));
                const auto at=13+(2-slot)*12;
                packet[at+6]=std::uint8_t(raw);packet[at+7]=std::uint8_t(raw>>8);
            }
            transport.emit(packet,100*ms+i*8*ms);
        }
        runtime.close();return result;
    };
    for(unsigned scenario=0;scenario<5;++scenario){
        const auto fresh=run(scenario,false),rolling=run(scenario,true);
        check(std::abs(fresh.counts-rolling.counts)<=20,
              "rolling history changes response but not long-run relative angle materially");
        check(rolling.last<=fresh.last+2,
              "rolling three-slot history has bounded tail without deduplication");
        std::cout<<"SWITCH_LAYOUT_MOTION scenario="<<scenario
                 <<" fresh_counts="<<fresh.counts<<" rolling_counts="<<rolling.counts
                 <<" fresh_first="<<fresh.first<<" rolling_first="<<rolling.first
                 <<" fresh_last="<<fresh.last<<" rolling_last="<<rolling.last<<'\n';
    }
}
void imu_recovery_preserves_edges() {
    Rig r;check(r.start()==output::Status::Ok,"Switch recovery uses formal App session");
    auto valid=input_report();valid[3]=0;
    auto empty=valid;std::fill(empty.begin()+13,empty.end(),0);
    r.report(valid,10*ms);r.report(empty,20*ms);
    check(r.edges(true)==0&&r.application->observation()->samples()==1,
        "empty IMU batch keeps digital state but adds no false samples");
    r.transport->interleave_recovery_press=true;
    r.transport->arrival=3100*ms;
    r.clock.fire(3100*ms);
    check(r.transport->imu_enables==2,"previously live IMU is re-enabled after SDL's three-second window");
    check(r.application->session().synchronize()==output::Status::Ok&&r.edges(true)==1,
        "ordinary press arriving while subcommand ACK wait is armed reaches formal Core/Output");
    r.report(valid,3120*ms);
    check(r.edges(false)==1,"release after maintenance ACK is not swallowed or duplicated");
    check(r.application->session().shutdown()==output::Status::Ok&&r.edges(false)==1,
        "maintenance and final release do not invent another digital edge");
    // The preview may reset its estimated clock across the three-second gap.
    // Verify retained wire values independently of that display timeline.
    std::ostringstream recovery_summary;r.application->observation()->print(recovery_summary);
    check(recovery_summary.str().find("sensor_values=54 ")!=std::string::npos,
          "three valid reports retain all 3 x 6 standard sensor values");

    Rig failed;check(failed.start()==output::Status::Ok,"recovery failure fixture starts normally");
    failed.report(valid,10*ms);failed.report(empty,20*ms);
    failed.transport->fail_imu=true;
    failed.clock.fire(3100*ms);
    const auto closed=failed.application->session().shutdown();
    const auto stats=failed.application->session().stats();
    check(stats.runtime_protocol_work_failures==1 &&
          app::session_exit_code(stats,closed)==4,
        "failed IMU recovery is a reported terminal input fault");
    check(!failed.transport->reading&&failed.clock.empty(),"terminal recovery fault closes sole reader and timer");

    Clock bt_clock;input::protocols::SwitchBluetoothDriver bt_driver(input::protocols::SwitchController::JoyConRight);
    input::ProtocolRegistry bt_registry;bt_registry.add(bt_driver);
    Endpoint silent;silent.bt_only=true;silent.controller_type=2;
    input::ProtocolCandidate bc;bc.device.identity={0x057e,0x2007,1,1,4,0,input::Bus::Bluetooth};
    bc.device.locator.opaque="silent-bt";
    input::DeviceRuntime bt(silent,bt_clock,bt_registry);
    check(bt.open(bc,[](const auto&){}),"BT recovery/liveness fixture initialized");
    silent.emit(valid,10*ms);silent.emit(empty,20*ms);
    bt_clock.fire(3100*ms);
    check(bt.disconnected()&&silent.imu_enables==1,
        "silent Bluetooth disconnect takes precedence over pointless IMU retry writes");
    bt.close();
}
void explicit_joycon_pair() {
    Clock clock;
    input::protocols::SwitchBluetoothDriver left_driver(input::protocols::SwitchController::JoyConLeft);
    input::protocols::SwitchBluetoothDriver right_driver(input::protocols::SwitchController::JoyConRight);
    input::ProtocolRegistry registry;registry.add(left_driver);registry.add(right_driver);
    Endpoint left,right;left.bt_only=right.bt_only=true;left.controller_type=1;right.controller_type=2;
    input::ProtocolCandidate lc,rc;
    lc.device.identity={0x057e,0x2006,1,1,4,0,input::Bus::Bluetooth};
    rc.device.identity={0x057e,0x2007,1,1,4,0,input::Bus::Bluetooth};
    lc.physical_id="left-physical";rc.physical_id="right-physical";
    lc.device.locator.opaque="left-interface";rc.device.locator.opaque="right-interface";
    input::DeviceIdentity logical{0x057e,0x2008,1,1,5,0,input::Bus::Bluetooth};
    input::JoyConPair pair({1,lc.device.identity,lc.physical_id},{2,rc.device.identity,rc.physical_id},logical);
    check(pair.valid(),"explicit distinct physical Joy-Cons can form one logical session");
    input::JoyConPair invalid({1,lc.device.identity,lc.physical_id},{1,rc.device.identity,rc.physical_id},logical);
    check(!invalid.valid(),"pair cannot alias one physical source");
    input::JoyConPair same_physical({1,lc.device.identity,lc.physical_id},{2,rc.device.identity,lc.physical_id},logical);
    check(!same_physical.valid(),"two differently described interfaces of one physical device are not guessed into a wireless pair");
    core::BasicBinding lb{1,{core::SourceKind::Button,0},{core::TargetKind::Keyboard,30}};
    core::BasicBinding rb{2,{core::SourceKind::Button,11},{core::TargetKind::Keyboard,31}};
    auto rb_hid=rb;rb_hid.id=3;rb_hid.target.channel=32;
    rb_hid.source.channel=0;
    rb_hid.source.hid=core::HidFieldSelector{9,1,1,0,{{1,5,1}}};
    core::BasicBinding right_gyro{4,{core::SourceKind::Gyro,0},{core::TargetKind::MouseMotion,0}};
    right_gyro.source.hid=core::HidFieldSelector{0x20,0x457,1,0,{{0x20,0x76,1}}};
    const float native_rate=(936.f/16384.f*3.14159265358979323846f/180.f)*16384.f;
    right_gyro.gyro=core::GyroConfig{{},{},2,0,1,1,10'000./double(native_rate),0,100*ms};
    core::CoreProcessor processor(core::BasicProfile{{},{},{lb,rb,rb_hid,right_gyro}});
    std::vector<core::UnifiedOutputFrame> outputs;
    std::vector<input::UnifiedPhysicalInputFrame> combined;
    bool prepared{};
    const auto feed=[&](std::uint64_t instance,const input::UnifiedPhysicalInputFrame& frame) {
        input::UnifiedPhysicalInputFrame logical_frame;
        const auto status=pair.feed(instance,frame,logical_frame);
        check(status==input::PairFeedStatus::Waiting||status==input::PairFeedStatus::Published,
            "paired inputs preserve per-member order and identity");
        if(status==input::PairFeedStatus::Published){
            if(!prepared){mapper::test::calibrate_hid_replay(processor,logical_frame,99);prepared=true;}
            combined.push_back(logical_frame);
            outputs.push_back(processor.process(logical_frame,99));
        }
    };
    input::DeviceRuntime lrt(left,clock,registry),rrt(right,clock,registry);
    check(lrt.open(lc,[&](const auto& f){feed(1,f);})&&
          rrt.open(rc,[&](const auto& f){feed(2,f);}),"two sole-reader runtimes retain distinct physical ownership");
    auto l=input_report(),r=input_report();l[3]=0;l[5]=1;r[3]=1;r[5]=0;
    for(unsigned slot=0;slot<3;++slot) {
        l[19+12*slot]=std::uint8_t(11+slot);
        r[19+12*slot]=0;r[20+12*slot]=0xc0;
    }
    left.emit(l,10*ms);check(outputs.empty(),"pair never publishes guessed absent right state");
    right.emit(r,11*ms);
    check(outputs.size()==1&&combined.back().buttons.size()==22&&
          combined.back().buttons[0]&&combined.back().buttons[11]&&
          combined.back().sensor_samples.size()==3&&
          combined.back().sensor_samples[0].source_identity.product_id==0x2007,
        "one logical frame carries both numbered control states, only current report's ordered IMU");
    check(combined.back().hid_description &&
          combined.back().hid_description->collections.size()==6 &&
          combined.back().hid_description->collections[0].instance==0 &&
          combined.back().hid_description->collections[3].instance==1 &&
          combined.back().hid_sensor_sample_times.size()==6 &&
          combined.back().hid_sensor_sample_times[0].collection_index==4 &&
          combined.back().hid_report_fields.size()==(11+2+1+37)+(11+2+37),
          "paired HID declaration separates members and nulls the inactive IMU");
    hid_standard_roundtrip(combined.back());
    std::string pair_hid_error;
    auto pair_hid=input::StandardHidOutput::create(combined.back(),&pair_hid_error);
    freehid::Report pair_bytes;
    input::HidReportDecoder pair_decoder;
    const auto decoded_pair=[&](std::uint16_t collection,bool empty=false) {
        if(!pair_decoder.configure(*pair_bytes.descriptor) ||
           !pair_decoder.decode(pair_bytes.bytes,combined.back().timestamp_ns,combined.back().sequence))return false;
        const auto readings=normalize_hid_sensors(pair_decoder.frame());
        check(processor.requires_sensor_samples(pair_decoder.frame(),99)==(!empty&&collection==4),
              "mapping relevance uses decoded standard collection identity, not the other paired sensor");
        return empty?readings.empty():readings.size()==6 && readings[0].collection_index==collection;
    };
    check(pair_hid && pair_hid->encode(combined.back(),pair_bytes,&pair_hid_error) &&
          decoded_pair(4),
          "paired standard bytes retain the right sensor collection");
    const auto* right_state=processor.input_state().find({logical,99});
    check(right_state && right_state->sensor_readings().size()==6 &&
          right_state->sensor_readings()[0].collection_index==4,
          "paired right IMU reaches the common HID sensor consumer under its own Collection");
    l[5]=0;left.emit(l,12*ms);
    check(!combined.back().buttons[0]&&combined.back().buttons[11]&&
          combined.back().sensor_samples[0].source_identity.product_id==0x2006,
        "left update retains right controls but not stale right sensor samples");
    check(combined.back().hid_sensor_sample_times.size()==6 &&
          combined.back().hid_sensor_sample_times[0].collection_index==1,
          "left IMU has its own HID collection and source-clock provenance");
    check(pair_hid->encode(combined.back(),pair_bytes,&pair_hid_error) &&
          decoded_pair(1) &&
          pair_bytes.descriptor==pair_hid->descriptor(),
          "same paired declaration publishes left-source report without time merging");
    const auto* left_state=processor.input_state().find({logical,99});
    check(left_state && left_state->sensor_readings().size()==6 &&
          left_state->sensor_readings()[0].collection_index==1,
          "paired left IMU replaces the report batch without replaying stale right samples");
    right.emit(r,11*ms+500'000);
    check(combined.back().timestamp_ns==12*ms &&
          combined.back().sensor_samples.size()==3 &&
          combined.back().sensor_samples[0].source_arrival_timestamp_ns==11*ms+500'000 &&
          combined.back().sensor_samples[0].source_identity.product_id==0x2007,
          "late cross-member report is accepted without relabeling its physical Host observation");
    double right_motion=0;
    for(const auto& event:outputs.back().events)
        if(event.kind==core::EventKind::MouseMotion)right_motion+=event.x;
    check(right_motion>=4&&right_motion<=5,
          "Pair Core cadence uses right member's 0.5ms Host gap, not the 1ms logical-frame gap");
    auto regressed=*pair.member(2);
    input::UnifiedPhysicalInputFrame ignored;
    check(pair.feed(2,regressed,ignored)==input::PairFeedStatus::OutOfOrder,
          "the same right member still rejects its own duplicate sequence");
    std::array<std::uint8_t,12> right_simple{};
    right_simple[0]=0x3f;right_simple[1]=8; // Right Button[0] stays held
    right.emit(right_simple,13*ms);
    regressed=*pair.member(2);regressed.sequence++;
    regressed.timestamp_ns=12*ms+900'000;
    check(pair.feed(2,regressed,ignored)==input::PairFeedStatus::OutOfOrder,
          "the same right member still rejects its own Host time regression");
    check(combined.back().sensor_samples.empty() &&
          combined.back().hid_sensor_sample_times.empty() &&
          combined.back().hid_report_fields.back().logical_value==0x3f &&
          combined.back().buttons[11],
          "paired right mode switch preserves held controls and does not replay old IMU");
    check(pair_hid->encode(combined.back(),pair_bytes,&pair_hid_error) &&
          decoded_pair(0,true) && pair_bytes.descriptor==pair_hid->descriptor(),
          "paired simple report preserves descriptor and avoids stale sensor batch");
    hid_standard_roundtrip(combined.back());
    unsigned down30=0,down31=0,down32=0,up30=0,up31=0,up32=0;
    const auto count=[&](const core::UnifiedOutputFrame& out) {
        for(const auto& e:out.events)if(e.kind==core::EventKind::Keyboard){
            if(e.code==30)(e.pressed?down30:up30)++;
            if(e.code==31)(e.pressed?down31:up31)++;
            if(e.code==32)(e.pressed?down32:up32)++;
        }
    };
    for(const auto& out:outputs)count(out);
    check(down30==1&&up30==1&&down31==1&&up31==0&&down32==1&&up32==0,
        "left release keeps right numbered and HID-selected targets held");
    right.disconnect();
    check(pair.disconnect(2),"disconnect invalidates whole pair, requiring explicit reassociation");
    count(processor.disconnect({logical,99}));
    check(up31==1&&up32==1&&!pair.member(1)&&!pair.member(2),
        "paired logical disconnect releases right numbered/HID ownership and stale snapshots");
    lrt.close();rrt.close();
    check(!left.opened&&!right.opened&&clock.empty(),"both physical sessions close independently");
    check(rrt.open(rc,[&](const auto& f){feed(2,f);})&&lrt.open(lc,[&](const auto& f){feed(1,f);}),
        "reconnected physical members use same drivers, fresh protocol sessions");
    right.emit(r,20*ms);check(!pair.member(1)&&pair.member(2),"old left state never survives reconnection");
    left.emit(l,21*ms);
    check(combined.back().sequence==1&&!combined.back().buttons[0]&&combined.back().buttons[11],
        "new pair starts with fresh logical sequence and explicit member state");
    lrt.close();rrt.close();
}
void paired_formal_app() {
    Clock clock;
    input::protocols::SwitchBluetoothDriver left_driver(input::protocols::SwitchController::JoyConLeft);
    input::protocols::SwitchBluetoothDriver right_driver(input::protocols::SwitchController::JoyConRight);
    input::ProtocolRegistry registry;registry.add(left_driver);registry.add(right_driver);
    auto left=std::make_shared<Endpoint>(),right=std::make_shared<Endpoint>();
    auto sink=std::make_shared<Sink>();
    left->bt_only=right->bt_only=true;left->controller_type=1;right->controller_type=2;
    input::ProtocolCandidate lc,rc;
    lc.device.identity={0x057e,0x2006,1,1,4,0,input::Bus::Bluetooth};
    rc.device.identity={0x057e,0x2007,1,1,4,0,input::Bus::Bluetooth};
    lc.physical_id="left-physical";rc.physical_id="right-physical";
    lc.device.locator.opaque="left-interface";rc.device.locator.opaque="right-interface";
    input::DeviceIdentity logical{0x057e,0x2008,1,1,5,0,input::Bus::Bluetooth};
    core::BasicBinding lb{1,{core::SourceKind::Button,0},{core::TargetKind::Keyboard,30}};
    core::BasicBinding rb{2,{core::SourceKind::Button,11},{core::TargetKind::Keyboard,31}};
    app::Orchestrator rejected(registry,clock);
    check(rejected.start_paired(core::compile_profile(core::BasicProfile{{},{},{lb,rb}}),
        {{{1,output::all_families,sink}}},
        {{2,right,&clock,rc,{}},{1,left,&clock,lc,{}}},logical,99)==output::Status::Invalid,
        "pairing refuses swapped or unverified protocol roles before opening either transport");
    check(!left->opened&&!right->opened,"invalid pair selection has no device side effects");
    app::Orchestrator session(registry,clock);
    check(session.start_paired(core::compile_profile(core::BasicProfile{{},{},{lb,rb}}),
        {{{1,output::all_families,sink}}},
        {{1,left,&clock,lc,{}},{2,right,&clock,rc,{}}},logical,99)==output::Status::Ok,
        "paired source uses existing Orchestrator/DeviceRuntime/Core/OutputRuntime");
    auto l=input_report(),r=input_report();l[3]=0;l[5]=1;r[3]=1;r[5]=0;
    left->emit(l,10*ms);right->emit(r,11*ms);
    check(session.synchronize()==output::Status::Ok,"both physical frames reach one logical Core source");
    l[5]=0;left->emit(l,12*ms);check(session.synchronize()==output::Status::Ok,"left release delivered");
    right->emit(r,11*ms+500'000);
    check(session.synchronize()==output::Status::Ok,
          "formal Pair accepts a later-delivered right report with an earlier Host observation");
    right->disconnect();check(session.synchronize()==output::Status::Ok,"right disconnect releases combined source");
    unsigned down30=0,down31=0,up30=0,up31=0;
    for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard){
        if(e.code==30)(e.pressed?down30:up30)++;
        if(e.code==31)(e.pressed?down31:up31)++;
    }
    const auto pair_counts=std::string("paired formal delivery has exactly one press/release per side: ") +
        std::to_string(down30)+"/"+std::to_string(up30)+" " +
        std::to_string(down31)+"/"+std::to_string(up31);
    check(down30==1&&up30==1&&down31==1&&up31==1,pair_counts.c_str());
    check(session.stats().input_frames==4&&session.stats().core_frames==4,
        "physical source frame count differs from published logical pair frames");
    check(session.stats().standard_hid_consumed==4 &&
          session.stats().standard_hid_consumed>0,
          "Pair parsed all four member HID reports before logical composition");
    check(session.shutdown()==output::Status::Ok&&session.stats().final_release_delivered&&
          !left->opened&&!right->opened&&clock.empty(),"paired session closes existing readers/timers and owned output");
}
void paired_validation_observation() {
    Clock clock;
    input::protocols::SwitchBluetoothDriver left_driver(input::protocols::SwitchController::JoyConLeft);
    input::protocols::SwitchBluetoothDriver right_driver(input::protocols::SwitchController::JoyConRight);
    input::ProtocolRegistry registry;registry.add(left_driver);registry.add(right_driver);
    auto left=std::make_shared<Endpoint>(),right=std::make_shared<Endpoint>();
    left->bt_only=right->bt_only=true;left->controller_type=1;right->controller_type=2;
    input::ProtocolCandidate lc,rc;
    lc.device.identity={0x057e,0x2006,1,1,4,0,input::Bus::Bluetooth};
    rc.device.identity={0x057e,0x2007,1,1,4,0,input::Bus::Bluetooth};
    lc.physical_id="left-physical";rc.physical_id="right-physical";
    lc.device.locator.opaque="left-interface";rc.device.locator.opaque="right-interface";
    auto document=std::make_shared<config::ProfileDocument>(config::ProfileDocument::load(
        std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/input-observation-v1.json"));
    app::ValidationRequest request;request.basic_controls=true;request.input_authorized=true;
    request.user_profile=document;
    unsigned discovers{};
    auto discover=[&] {++discovers;return std::vector<app::InputEndpoint>{
        {1,left,&clock,lc,{}},{2,right,&clock,rc,{}}};};
    app::ValidationApp denied(registry,clock);
    check(denied.start_paired_observation(request,discover)==output::Status::Invalid && !discovers,
          "pair observation denies opening before explicit lifecycle authorization");
    request.input_initialization_authorized=true;
    request.policy=app::SessionPolicy::BasicServe; // M1 Fake capture has no test-duration budget.
    app::ValidationApp observed(registry,clock);
    const auto trace_path=std::filesystem::temp_directory_path()/
        ("mapper-m1-pair-stages-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".csv");
    observed.observation()->enable_trace(trace_path,"warmup",app::InputTrace::Kind::All);
    check(observed.start_paired_observation(request,discover)==output::Status::Ok && discovers==1,
          "paired observation uses the existing owned two-source session and Fake output");
    auto l=input_report(),r=input_report();l[3]=0;l[5]=1;r[3]=1;r[5]=0;
    left->emit(l,10*ms);right->emit(r,11*ms);
    check(observed.session().synchronize()==output::Status::Ok &&
          observed.session().stats().input_frames==2 &&
          observed.session().stats().core_frames==1,
          "pair waits for both first source reports, then publishes one combined Core frame");
    check(observed.observation()->set_trace_stage("buttons",app::InputTrace::Kind::Buttons),
          "M1 diagnostic owner switches stage without restarting either DeviceRuntime");
    l[5]=0;
    for(unsigned slot=0;slot<3;++slot)l[19+12*slot]=std::uint8_t(31+slot);
    left->emit(l,12*ms);
    check(observed.session().synchronize()==output::Status::Ok && left->starts==1 && right->starts==1,
          "two M1 stages keep exactly one initialized reader per Joy-Con");
    for(unsigned slot=0;slot<3;++slot)r[19+12*slot]=std::uint8_t(41+slot);
    right->emit(r,13*ms);
    check(observed.session().synchronize()==output::Status::Ok,
          "alternating paired source reports reach the formal App session");
    right->disconnect();
    check(observed.session().synchronize()==output::Status::Ok &&
          observed.session().shutdown()==output::Status::Ok &&
          observed.session().stats().final_release_delivered && !left->opened && !right->opened,
          "paired observation disconnect closes both readers and completes owned release");
    const auto trace=observed.observation()->close_trace();
    std::cout<<"M1_PAIRED_CAPTURE_FIXTURE left_starts="<<left->starts<<" right_starts="<<right->starts
             <<" left_stops="<<left->stops<<" right_stops="<<right->stops
             <<" trace_recorded="<<trace.recorded<<" trace_dropped="<<trace.dropped
             <<" trace_write_failed="<<trace.write_failed<<'\n';
    check(!trace.dropped && !trace.write_failed && trace.recorded>0 &&
          left->starts==1 && right->starts==1 && left->stops>=1 && right->stops>=1,
          "M1 stage changes preserve one reader initialization per device and bounded trace delivery");
    const auto hid_dir=std::filesystem::path(trace_path.string()+".standard-hid");
    std::ifstream hid_index(hid_dir/"index.csv");
    std::string hid_row;std::getline(hid_index,hid_row);
    unsigned left_records{},right_records{},pair_records{};
    while(std::getline(hid_index,hid_row)) {
        if(hid_row.starts_with("1,"))++left_records;
        if(hid_row.starts_with("2,"))++right_records;
        if(hid_row.starts_with("3,"))++pair_records;
    }
    std::ifstream hid_status(hid_dir/"status.txt");
    std::string hid_status_text((std::istreambuf_iterator<char>(hid_status)),{});
    check(left_records==2 && right_records==2 && pair_records==0 &&
          std::filesystem::exists(hid_dir/"1.descriptor") && std::filesystem::exists(hid_dir/"2.descriptor") &&
          hid_status_text.find("recorded=4 dropped=0")!=std::string::npos &&
          hid_status_text.find("complete=1")!=std::string::npos,
          "formal App records both standard member streams without a private combined re-encoding");
    std::cout<<"M1_PAIRED_STANDARD_HID_DIR "<<hid_dir.string()<<'\n';
    auto releft=std::make_shared<Endpoint>(),reright=std::make_shared<Endpoint>();
    releft->bt_only=reright->bt_only=true;
    releft->controller_type=1;reright->controller_type=2;
    app::ValidationApp reconnected(registry,clock);
    const auto reconnect_trace=std::filesystem::temp_directory_path()/
        ("mapper-m1-pair-reconnect-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".csv");
    reconnected.observation()->enable_trace(reconnect_trace,"reconnected",app::InputTrace::Kind::All);
    check(reconnected.start_paired_observation(request,[&]{return std::vector<app::InputEndpoint>{
        {1,releft,&clock,lc,{}},{2,reright,&clock,rc,{}}};})==output::Status::Ok,
        "reconnected Pair starts a fresh formal App session");
    auto fresh_left=input_report(),fresh_right=input_report();
    for(unsigned slot=0;slot<3;++slot) {
        fresh_left[19+12*slot]=std::uint8_t(51+slot);
        fresh_right[19+12*slot]=std::uint8_t(61+slot);
    }
    releft->emit(fresh_left,20*ms);reright->emit(fresh_right,21*ms);
    check(reconnected.session().synchronize()==output::Status::Ok &&
          reconnected.session().shutdown()==output::Status::Ok &&
          !reconnected.observation()->close_trace().write_failed,
          "reconnected Pair independently records a fresh combined report");
    const auto reconnect_hid=std::filesystem::path(reconnect_trace.string()+".standard-hid");
    check(std::filesystem::exists(reconnect_hid/"1.descriptor") &&
          std::filesystem::exists(reconnect_hid/"2.descriptor") &&
          !std::filesystem::exists(reconnect_hid/"3.descriptor"),
          "new Pair capture has its own descriptor and no previous-session reports");
    std::cout<<"M1_PAIRED_RECONNECT_HID_DIR "<<reconnect_hid.string()<<'\n';
    std::ifstream input(trace_path);std::string contents((std::istreambuf_iterator<char>(input)),{});
    check(contents.find("warmup,")!=std::string::npos &&
          contents.find("buttons,")!=std::string::npos,
          "M1 trace rows carry the stage active when the input callback observed them");
    input.close();
    std::filesystem::remove(trace_path);
}
void paired_basic_desktop_serve() {
    Clock clock;
    input::protocols::SwitchBluetoothDriver left_driver(input::protocols::SwitchController::JoyConLeft);
    input::protocols::SwitchBluetoothDriver right_driver(input::protocols::SwitchController::JoyConRight);
    input::ProtocolRegistry registry;registry.add(left_driver);registry.add(right_driver);
    auto left=std::make_shared<Endpoint>(),right=std::make_shared<Endpoint>();
    left->bt_only=right->bt_only=true;left->controller_type=1;right->controller_type=2;
    input::ProtocolCandidate lc,rc;
    lc.device.identity={0x057e,0x2006,1,1,4,0,input::Bus::Bluetooth};
    rc.device.identity={0x057e,0x2007,1,1,4,0,input::Bus::Bluetooth};
    lc.physical_id="left-physical";rc.physical_id="right-physical";
    lc.device.locator.opaque="left-interface";rc.device.locator.opaque="right-interface";
    auto document=std::make_shared<config::ProfileDocument>(config::ProfileDocument::load(
        std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-joycon-pair-v1.json"));
    app::ValidationRequest request;request.mode=app::ValidationMode::Desktop;request.basic_controls=true;
    request.input_authorized=request.input_initialization_authorized=true;
    request.policy=app::SessionPolicy::BasicServe;request.user_profile=document;
    unsigned discovers{},factories{};
    auto discover=[&]{++discovers;return std::vector<app::InputEndpoint>{{1,left,&clock,lc,{}},{2,right,&clock,rc,{}}};};
    app::ValidationApp denied(registry,clock);
    check(denied.start_paired_observation(request,discover,[&]{++factories;return std::make_shared<Sink>();})==output::Status::Invalid &&
          !discovers && !factories,"Pair Desktop requires explicit output authorization before device access");
    request.basic_desktop_authorized=true;
    auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);

    check(app.start_paired_observation(request,discover,[&]{++factories;return sink;})==output::Status::Ok &&
          discovers==1 && factories==1,"authorized Pair Basic serve opens one guarded combined-HID session");
    auto l=input_report(),r=input_report();l[3]=0;l[5]=1;r[3]=1;r[5]=0;
    left->emit(l,10*ms);right->emit(r,11*ms);
    check(app.session().synchronize()==output::Status::Ok,"left/right Pair presses delivered");
    l[5]=0;left->emit(l,12*ms);
    check(app.session().synchronize()==output::Status::Ok,"left release delivered while right remains held");
    r[9]=0xff;r[10]=0x0f;r[11]=0x80;
    right->emit(r,27*ms);right->emit(r,42*ms);
    check(app.session().synchronize()==output::Status::Ok,"right stick reports reach the Pair desktop mapper");
    right->disconnect();
    check(app.session().synchronize()==output::Status::Ok && app.session().shutdown()==output::Status::Ok,
          "single-side loss closes Pair and releases remaining ownership");
    unsigned down_space{},up_space{},down_e{},up_e{},mouse_motion{};
    for(const auto& d:sink->copy())for(const auto& e:d.frame.events) {
        if(e.kind==core::EventKind::MouseMotion && (e.x||e.y))++mouse_motion;
        if(e.kind!=core::EventKind::Keyboard)continue;
        if(e.code==32)(e.pressed?down_space:up_space)++;
        if(e.code==69)(e.pressed?down_e:up_e)++;
    }
    std::cout<<"PAIR_BASIC_OUTPUT space="<<down_space<<'/'<<up_space<<" e="<<down_e<<'/'<<up_e
             <<" right_stick_motion="<<mouse_motion<<'\n';
    check(down_space==1 && up_space==1 && down_e==1 && up_e==1 && mouse_motion>0 &&
          app.session().stats().standard_hid_consumed==5 &&
          app.session().stats().standard_hid_consumed>0 &&
          !left->opened && !right->opened && clock.empty(),
          "Pair Basic output keeps both sides distinct, consumes public HID, and leaves no held key");
    std::ostringstream summary;app.observation()->print(summary);
    check(summary.str().find("source_arrival instance=1 reports=")!=std::string::npos &&
          summary.str().find("source_arrival instance=2 reports=")!=std::string::npos &&
          summary.str().find("output_queue_admission_to_dequeue clock=std_steady_clock_ns count=")!=std::string::npos,
          "Pair performance observations preserve independent physical source intervals and queue timing");
}
void failures_and_release() {
    for(unsigned mode=0;mode<7;++mode) {
        Rig r;
        if(mode==0)r.request.input_initialization_authorized=false;
        if(mode==1)r.request.input_authorized=false;
        if(mode==2)r.transport->short_write=true;
        if(mode==3)r.transport->no_reply=true;
        if(mode==4)r.transport->bad_reply=true;
        if(mode==5)r.transport->invalid_calibration=true;
        if(mode==6)r.transport->fail_imu=true;
        check(r.start()!=output::Status::Ok,"failed setup must reject session");
        check(r.application->session().stats().core_frames==0 && r.edges(true)==0,"no mapping before successful init");
        check(!r.transport->opened && !r.transport->reading && r.clock.empty(),"failed setup cleanup");
        if(mode<2)check(r.transport->writes.empty(),"missing authorization never writes");
        if(mode==6)check(r.transport->writes.back()[10]==3 && r.transport->writes.back()[11]==0x3f,"failure after mode ACK restores simple mode");
    }
    for(bool error:{false,true}) {
        Rig r;check(r.start()==output::Status::Ok,"disconnect setup");r.report(input_report(),20*ms);
        r.transport->disconnect(error);r.application->session().synchronize();
        const auto closed=r.application->session().shutdown();
        const auto stats=r.application->session().stats();
        check(closed==output::Status::Ok && stats.input_errors==unsigned(error),"cleanup success and input failure are distinct");
        check(app::session_exit_code(stats,closed)==(error ? 4:0),"App failure exit retains read-error evidence");
        check(r.edges(true)==1 && r.edges(false)==1,"disconnect/error releases Core ownership");
        check(!r.transport->reading && !r.transport->opened && r.clock.empty(),"disconnect cleanup");
    }
}
input::ProtocolCandidate grip_candidate(unsigned interface_number=1,std::string physical="physical-grip") {
    input::ProtocolCandidate c;c.device.identity={0x057e,0x200e,1,1,5,static_cast<std::uint8_t>(interface_number),input::Bus::Usb};
    c.physical_id=std::move(physical);c.device_class=input::SourceDeviceClass::Physical;
    c.device.locator.opaque=c.physical_id+"-interface-"+std::to_string(interface_number);return c;
}
void grip_family() {
    for(unsigned iface:{0u,1u})for(unsigned mode=0;mode<8;++mode) {
        Clock clock;input::protocols::SwitchGripDriver driver;input::GenericHidDriver generic;
        input::ProtocolRegistry registry;registry.add(generic);registry.add(driver);
        auto t=std::make_shared<Endpoint>();t->grip=true;t->controller_type=iface==1?1:2;
        t->no_second_handshake_reply=iface==0;
        if(mode==1)t->controller_type=0;
        if(mode==2)t->controller_type=3;
        if(mode==3)t->empty_mac=true;
        if(mode==4)t->short_write=true;
        auto sink=std::make_shared<Sink>();app::ValidationApp application(registry,clock);
        app::ValidationRequest r;r.input_authorized=r.input_initialization_authorized=r.basic_controls=true;
        r.policy=app::SessionPolicy::BasicServe;r.mode=app::ValidationMode::Desktop;r.basic_desktop_authorized=true;
        r.user_profile=std::make_shared<config::ProfileDocument>(single_profile());
        auto c=grip_candidate(iface);
        const auto opened=application.start(r,[&]{return std::vector{app::InputEndpoint{1,t,&clock,c,{}}};},[&]{return sink;});
        if(mode>=1 && mode<=4) {
            check(opened!=output::Status::Ok&&application.session().stats().core_frames==0,"empty/mismatched/unidentified grip slot or short write fails before mapping");
            check(!t->opened&&!t->reading&&clock.empty(),"partial grip init fully closes");continue;
        }
        check(opened==output::Status::Ok,"grip uses formal App/Core/Output path");
        auto b=input_report();b[3]=1;b[5]=1|0x30;b[4]=iface==1 ? 0x29:0x16;
        for(unsigned i=0;i<3;++i){t->emit(b,(100+i*15)*ms);application.session().synchronize();}
        const auto caps=application.observation()->capabilities();
        check(caps&&caps->axis_count==2&&caps->button_count==11&&caps->hat_count==(iface==1 ? 1:0),"actual single-unit controls, no phantom second stick");
        check(application.observation()->samples()==3,"static unconfirmed batch does not assert a threefold sensor rate");
        const auto before=t->writes.size();clock.fire(300*ms);
        check(t->writes.size()==before,"grip is excluded from Pro ForceUSB idle recovery");
        if(mode==0)clock.fire(631*ms); // last input 130 ms + 500 ms liveness budget
        if(mode==5){std::array<std::uint8_t,10> absent{0x81,1,0,0};t->emit(absent,140*ms);}
        if(mode==6)t->disconnect(true);
        if(mode==7){std::array<std::uint8_t,10> changed{0x81,1,0,t->controller_type,2};t->emit(changed,140*ms);}
        application.session().synchronize();application.stop_desktop_motion();
        check(application.session().shutdown()==output::Status::Ok,"grip shutdown/release");
        unsigned down=0,up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)
            if(e.kind==core::EventKind::Keyboard&&e.code==32){e.pressed?++down:++up;}
        check(down==1&&up==1,"slot loss/silence/read error releases held mapped key exactly once");
        check(application.session().stats().input_errors==(mode==6?1u:0u),"input read errors not hidden as ordinary slot loss");
        check(!t->opened&&!t->reading&&clock.empty(),"grip reader and timers quiesce");
    }
    Clock clock;input::protocols::SwitchGripDriver driver;input::protocols::SwitchProDriver pro;
    input::GenericHidDriver generic;input::ProtocolRegistry registry;registry.add(driver);registry.add(generic);registry.add(pro);
    auto left=grip_candidate(1),right=grip_candidate(0);
    auto devices=input::logical_devices({{left,left.physical_id},{right,right.physical_id}},registry);
    check(devices.size()==2&&devices[0].primary&&devices[1].primary&&devices[0].id!=devices[1].id,"two independent slots under one physical attachment");
    check(devices[0].physical_id==devices[1].physical_id&&devices[0].subdevice_id=="joycon-left","physical identity preserved; child is a slot, not invented serial");
    check(input::select_logical_device(devices,devices[1].id)==1,"explicit slot selection");
    const auto left_id=devices[0].id;
    auto reversed=input::logical_devices({{right,right.physical_id},{left,left.physical_id}},registry);
    check(reversed[input::select_logical_device(reversed,left_id)].subdevice_id=="joycon-left","slot selection survives candidate reordering");
    auto duplicate_group=input::logical_devices({{left,left.physical_id},{left,left.physical_id}},registry);
    check(!duplicate_group[0].primary,"duplicate equal interfaces within the same slot remain ambiguous");
    auto other_left=grip_candidate(1,"physical-grip-B");
    auto two_grips=input::logical_devices({{left,left.physical_id},{other_left,other_left.physical_id}},registry);
    check(two_grips.size()==2&&two_grips[0].id!=two_grips[1].id,"identical grips with different physical identities are not merged");
    auto mismatched=input::logical_devices({{left,"unverified-other-physical"}},registry);
    check(!mismatched[0].primary&&mismatched[0].rejection=="SUBDEVICE_PHYSICAL_ID_UNVERIFIED","selection and runtime cannot disagree about child physical ownership");
    bool multiple=false;try{input::select_logical_device(devices);}catch(const std::invalid_argument&){multiple=true;}
    check(multiple,"no automatic guessing between two slots");
    auto bad=left;bad.device.identity.interface_number=2;check(!driver.matches(bad),"unreviewed grip interfaces rejected");
    bad=left;bad.device.identity.bus=input::Bus::Bluetooth;check(!driver.matches(bad),"grip path is not Bluetooth");
    auto t1=std::make_shared<Endpoint>(),t2=std::make_shared<Endpoint>(),duplicate=std::make_shared<Endpoint>();
    t1->grip=t2->grip=duplicate->grip=true;t1->controller_type=duplicate->controller_type=1;t2->controller_type=2;
    input::DeviceRuntime l(*t1,clock,registry),rr(*t2,clock,registry),dup(*duplicate,clock,registry);
    check(l.open(left,[](const auto&){}),"left slot lease");
    check(!dup.open(left,[](const auto&){}),"same slot cannot publish twice");
    check(rr.open(right,[](const auto&){}),"different slots may coexist in same Registry");
    auto layout=description();auto whole=left;whole.device.identity.product_id=0x9999;whole.hid_description=&layout;
    check(!dup.open(whole,[](const auto&){}),"whole-device publisher cannot overlap live children");
    l.close();rr.close();check(dup.open(whole,[](const auto&){}),"whole-device scope can open after child leases release");
    check(!l.open(left,[](const auto&){}),"whole-device owner blocks child lease in reverse open order");dup.close();
    check(dup.open(left,[](const auto&){}),"owned lease is released on close");dup.close();
    app::Orchestrator app(registry,clock);auto sink=std::make_shared<Sink>();
    core::BasicProfile profile;profile.bindings={binding(1,core::SourceKind::Button,0,core::TargetKind::Keyboard,32)};
    check(app.start(profile,{{{1,output::all_families,sink}}},{{1,t1,&clock,left,{}},{2,t2,&clock,right,{}}})==output::Status::Ok,"existing Orchestrator accepts distinct verified child scopes, no second runtime");
    auto b=input_report();b[3]=b[5]=1;t1->emit(b,100*ms);t2->emit(b,101*ms);app.synchronize();
    t1->disconnect();app.synchronize();
    unsigned releases=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard&&!e.pressed)++releases;
    check(releases==0,"other slot still owns shared digital target");
    check(app.shutdown()==output::Status::Ok,"shared target final shutdown");
}
void pro_identity_single_units() {
    for(bool bt:{false,true})for(unsigned type:{1u,2u}) {
        input::protocols::SwitchProDriver usb;
        input::protocols::SwitchBluetoothDriver bluetooth(input::protocols::SwitchController::Pro);
        input::ProtocolRegistry registry;registry.add(usb);registry.add(bluetooth);Clock clock;
        auto t=std::make_shared<Endpoint>();t->bt_only=bt;t->advertise_usb_type=!bt;t->controller_type=static_cast<std::uint8_t>(type);
        input::ProtocolCandidate c;c.device.identity={0x057e,0x2009,1,1,5,0,bt?input::Bus::Bluetooth:input::Bus::Usb};
        c.device.locator.opaque="compatible-pro-identity-single-unit";
        input::DeviceRuntime runtime(*t,clock,registry);input::UnifiedPhysicalInputFrame f;
        check(runtime.open(c,[&](const auto& v){f=v;}),"actual device-info type supports compatible single unit with Pro identity");
        auto b=input_report();b[3]=b[5]=1|0x30;t->emit(b,100*ms);
        check(f.axes.size()==2&&f.buttons.size()==11&&f.hats.size()==(type==1?1:0)&&f.buttons[0]&&f.buttons[4]&&f.buttons[5],"no phantom second stick, retain SL/SR and true-side Hat");
        check(f.sensor_samples.size()==3,"compatible identity does not discard IMU batch");
        runtime.close();check(runtime.protocol_diagnostic().find("compatible_side_detected=1")!=std::string::npos,"runtime reports the observed side adaptation");
        auto wire=std::make_shared<Endpoint>();wire->bt_only=bt;wire->advertise_usb_type=!bt;wire->controller_type=static_cast<std::uint8_t>(type);
        auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);app::ValidationRequest request;
        request.input_authorized=request.input_initialization_authorized=request.basic_controls=true;
        request.mode=app::ValidationMode::Desktop;request.basic_desktop_authorized=true;request.policy=app::SessionPolicy::BasicServe;
        request.user_profile=std::make_shared<config::ProfileDocument>(single_profile());
        check(app.start(request,[&]{return std::vector{app::InputEndpoint{1,wire,&clock,c,{}}};},[&]{return sink;})==output::Status::Ok,"compatible side enters formal typed Profile and App path");
        wire->emit(b,100*ms);app.session().synchronize();b[3]=b[5]=0;wire->emit(b,110*ms);app.session().synchronize();
        app.stop_desktop_motion();check(app.session().shutdown()==output::Status::Ok,"compatible side final release");
        unsigned down=0,up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard&&e.code==32){e.pressed?++down:++up;}
        check(down==1&&up==1,"compatible identity maps actual physical controls once, without invented opposite-side channels");
    }
}
void hid_1khz_replay_cost() {
    Clock clock;input::protocols::SwitchProDriver driver;input::ProtocolRegistry registry;
    registry.add(driver);Endpoint wire;input::DeviceRuntime runtime(wire,clock,registry);
    input::ProtocolCandidate c;c.device.identity={0x057e,0x2009,1,1,4,0,input::Bus::Usb};
    c.device.locator.opaque="switch-hid-cost-fixture";
    input::UnifiedPhysicalInputFrame captured;
    check(runtime.open(c,[&](const auto& frame){captured=frame;}),"cost replay uses formal Switch Runtime");
    auto packet=input_report();
    std::vector<std::uint64_t> input_ns,input_alloc,input_bytes;
    input_ns.reserve(1000);input_alloc.reserve(1000);input_bytes.reserve(1000);
    for(unsigned i=0;i<1000;++i) {
        const auto before_alloc=ordinary_new_calls.load(std::memory_order_relaxed);
        const auto before_bytes=ordinary_new_bytes.load(std::memory_order_relaxed);
        const auto start=std::chrono::steady_clock::now();
        wire.emit(packet,(100+i)*ms);
        const auto end=std::chrono::steady_clock::now();
        input_ns.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(end-start).count());
        input_alloc.push_back(ordinary_new_calls.load(std::memory_order_relaxed)-before_alloc);
        input_bytes.push_back(ordinary_new_bytes.load(std::memory_order_relaxed)-before_bytes);
    }
    check(runtime.accepted_reports()==1000 && runtime.decode_failures()==0 &&
          captured.hid_report_fields.size()==56,"1kHz logical replay publishes every HID frame");
    runtime.close();
    auto legacy=captured;
    legacy.hid_description.reset();legacy.hid_report_fields.clear();legacy.hid_sensor_sample_times.clear();
    core::BasicBinding old{1,{core::SourceKind::Button,0},{core::TargetKind::Keyboard,32}};
    auto newer=old;newer.source.hid=core::HidFieldSelector{9,1,1,0,{{1,5,0}}};
    const auto replay=[&](input::UnifiedPhysicalInputFrame frame,core::BasicBinding binding){
        core::CoreProcessor processor(core::BasicProfile{{},{},{binding}});
        std::vector<std::uint64_t> ns,alloc,bytes;
        ns.reserve(1000);alloc.reserve(1000);bytes.reserve(1000);
        for(unsigned i=0;i<1000;++i) {
            frame.sequence=i+1;frame.timestamp_ns=captured.timestamp_ns+(i+1)*ms;
            frame.sensor_timestamp_ns=frame.timestamp_ns;
            for(auto& sample:frame.sensor_samples) {
                sample.timestamp_ns=captured.sensor_samples[&sample-frame.sensor_samples.data()].timestamp_ns+(i+1)*ms;
                sample.source_arrival_timestamp_ns=frame.timestamp_ns;
                sample.source_report_sequence=frame.sequence;
                if(sample.measurement_time)sample.measurement_time->timestamp_ns+=15*ms;
            }
            for(auto& stamp:frame.hid_sensor_sample_times) {
                stamp.timestamp_ns=captured.hid_sensor_sample_times[&stamp-frame.hid_sensor_sample_times.data()].timestamp_ns+(i+1)*ms;
                stamp.source_arrival_timestamp_ns=frame.timestamp_ns;
                if(stamp.measurement_time)stamp.measurement_time->timestamp_ns+=15*ms;
            }
            const auto before_alloc=ordinary_new_calls.load(std::memory_order_relaxed);
            const auto before_bytes=ordinary_new_bytes.load(std::memory_order_relaxed);
            const auto start=std::chrono::steady_clock::now();
            const auto output=processor.process(frame);
            const auto end=std::chrono::steady_clock::now();
            check(output.valid,"Core logical replay publishes every frame");
            ns.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(end-start).count());
            alloc.push_back(ordinary_new_calls.load(std::memory_order_relaxed)-before_alloc);
            bytes.push_back(ordinary_new_bytes.load(std::memory_order_relaxed)-before_bytes);
        }
        return std::tuple(std::move(ns),std::move(alloc),std::move(bytes));
    };
    const auto [old_ns,old_alloc,old_bytes]=replay(legacy,old);
    const auto [hid_ns,hid_alloc,hid_bytes]=replay(captured,newer);
    const auto percentile=[](std::vector<std::uint64_t> values,unsigned p){
        std::sort(values.begin(),values.end());return values[(values.size()-1)*p/100];
    };
    const auto print=[&](const char* stage,const auto& ns,const auto& alloc,const auto& bytes){
        std::cout<<"switch_hid_1khz_offline stage="<<stage
                 <<" p50_ns="<<percentile(ns,50)<<" p95_ns="<<percentile(ns,95)
                 <<" p99_ns="<<percentile(ns,99)
                 <<" ordinary_new_p50="<<percentile(alloc,50)
                 <<" ordinary_new_p95="<<percentile(alloc,95)
                 <<" ordinary_new_p99="<<percentile(alloc,99)
                 <<" ordinary_new_bytes_p50="<<percentile(bytes,50)
                 <<" ordinary_new_bytes_p95="<<percentile(bytes,95)
                 <<" ordinary_new_bytes_p99="<<percentile(bytes,99)<<'\n';
    };
    print("runtime_decode_and_capture",input_ns,input_alloc,input_bytes);
    print("core_legacy",old_ns,old_alloc,old_bytes);
    print("core_hid",hid_ns,hid_alloc,hid_bytes);
    const auto& d=*captured.hid_description;
    std::cout<<"switch_hid_storage description_bytes="
             <<d.fields.capacity()*sizeof(input::HidInputField)+d.collections.capacity()*sizeof(input::HidCollectionNode)
             <<" field_bytes="<<captured.hid_report_fields.capacity()*sizeof(input::HidReportFieldValue)
             <<" sample_time_bytes="<<captured.hid_sensor_sample_times.capacity()*sizeof(input::HidSensorSampleTime)
             <<" scope=offline_fixture_not_hardware_or_total_memory\n";
}
void captured_joycon_arrivals() {
    // Arrival deltas mechanically extracted from the two retained M1 ZIPs.
    // These are host completion times, not a claim of physical sample times.
    for (const auto* name : {"joycon-left-full-arrivals-ns.txt",
                              "joycon-left-single-arrivals-ns.txt"}) {
        std::ifstream stream(std::string(MAPPER_SOURCE_DIR)+"/tests/fixtures/"+name);
        check(bool(stream),"captured Joy-Con arrival fixture is available");
        Clock clock;clock.now=100*ms;
        input::protocols::SwitchBluetoothDriver driver(input::protocols::SwitchController::JoyConLeft);
        input::ProtocolRegistry registry;registry.add(driver);
        Endpoint transport;transport.bt_only=true;transport.controller_type=1;
        input::ProtocolCandidate candidate;
        candidate.device.identity={0x057e,0x2006,1,1,4,0,input::Bus::Bluetooth};
        candidate.device.locator.opaque="captured-joycon-arrivals";
        input::DeviceRuntime runtime(transport,clock,registry);
        std::uint64_t first_measurement=0,last_measurement=0,max_sample_dt=0,prior=0;
        std::uint64_t first_host=0,tail_host=0,tail_measurement=0;
        std::size_t reports=0;double core_motion=0;
        core::BasicBinding gyro{1,{core::SourceKind::Gyro,0},{core::TargetKind::MouseMotion,0}};
        const float native_rate=(936.f/16384.f*3.14159265358979323846f/180.f)*16384.f;
        gyro.gyro=core::GyroConfig{{},{},2,0,1,1,1000./double(native_rate),0,500*ms};
        core::CoreProcessor processor(core::BasicProfile{{},{},{gyro}});
        CoreTimeProbe time;bool prepared{};
        check(runtime.open(candidate,[&](const auto& frame) {
            check(frame.sensor_samples.size()==3,"captured delivery keeps all three IMU slots");
            if(!prepared){mapper::test::calibrate_hid_replay(processor,frame);prepared=true;}
            const auto times=time.observe(frame);
            for (std::size_t i=0;i<times.size();++i) {
                const auto t=times[i];
                if (!reports && i==0) {
                    first_measurement=t;first_host=frame.timestamp_ns;
                }
                if (prior) {
                    check(t>prior,"captured Core estimate is monotonic after startup");
                    max_sample_dt=std::max(max_sample_dt,t-prior);
                }
                prior=t;last_measurement=t;
            }
            if(!tail_host && frame.sensor_samples.back().timestamp_ns-first_host>=15'000*ms){
                tail_host=frame.sensor_samples.back().timestamp_ns;
                tail_measurement=last_measurement;
            }
            for(const auto& event:processor.process(frame).events)
                if(event.kind==core::EventKind::MouseMotion)core_motion+=event.x;
            ++reports;
        }),"captured Joy-Con replay opens formal Runtime");
        auto packet=input_report();
        for(unsigned slot=0;slot<3;++slot){const auto at=13+12*slot;packet[at+6]=0;packet[at+7]=0xc0;}
        std::uint64_t arrival=110*ms,host_span=0,gap{};
        transport.emit(packet,arrival);
        while(stream>>gap){arrival+=gap;host_span+=gap;transport.emit(packet,arrival);}
        runtime.close();
        check(reports>1000 && runtime.decode_failures()==0,"all captured reports decode");
        const auto measured=last_measurement-first_measurement;
        check(std::abs(double(measured)-double(host_span))<250*double(ms),
              "batch-delivered Joy-Con time has no continuing arrival-rate bias");
        check(max_sample_dt<20*ms,"batch delivery causes no large single gyro integration step");
        check(tail_host && std::abs(double(last_measurement-tail_measurement)-
              double(arrival-tail_host))<300*double(ms),
              "captured final 10s shows no continuing multi-second rate mismatch");
        check(std::abs(core_motion-double(measured)/double(ms))<5,
              "Core Gyro integrates the same bounded clock with no hidden time loss");
        std::cout<<"JOYCON_CAPTURED_REPLAY file="<<name<<" reports="<<reports
                 <<" host_span_ns="<<host_span<<" measurement_span_ns="<<measured
                 <<" tail_host_span_ns="<<arrival-tail_host
                 <<" tail_measurement_span_ns="<<last_measurement-tail_measurement
                 <<" max_sample_dt_ns="<<max_sample_dt<<" core_motion_counts="<<core_motion<<'\n';
    }
}
void captured_right_joycon_stability() {
    // The final 100 preceding IMU reports warm the same four/32-gap estimator.
    // Arrival deltas are mechanically extracted from the retained Right M1 ZIP;
    // they are host completions, not physical sample-clock evidence.
    for(const auto [name,expected_host,expected_reports] : {
        std::tuple{"joycon-right-stability-arrivals-ns.txt",25'109'546'100ull,1775u},
        std::tuple{"joycon-right-stability2-arrivals-ns.txt",25'169'543'200ull,1779u}}) {
    std::ifstream stream(std::string(MAPPER_SOURCE_DIR)+
                         "/tests/fixtures/"+name);
    check(bool(stream),"captured Right Joy-Con stability fixture is available");
    Clock clock;clock.now=100*ms;
    input::protocols::SwitchBluetoothDriver driver(input::protocols::SwitchController::JoyConRight);
    input::ProtocolRegistry registry;registry.add(driver);
    Endpoint transport;transport.bt_only=true;transport.controller_type=2;
    input::ProtocolCandidate candidate;
    candidate.device.identity={0x057e,0x2007,1,1,4,0,input::Bus::Bluetooth};
    candidate.device.locator.opaque="captured-right-stability";
    input::DeviceRuntime runtime(transport,clock,registry);
    std::size_t reports=0;
    std::uint64_t first_host=0,last_host=0,first_measurement=0,last_measurement=0;
    std::uint64_t previous_host=0,previous_measurement=0;
    std::vector<std::uint64_t> diagnostic_gaps;
    std::ofstream diagnostics;
    if(const auto* folder=std::getenv("MAPPER_JOYCON_TIMING_DIAGNOSTICS_DIR")){
        diagnostics.open(std::filesystem::path(folder)/(std::string(name)+".csv"));
        check(bool(diagnostics),"right timing diagnostics destination is writable");
        diagnostics<<"report,arrival_gap_ns,chosen_report_period_ns,batch_window,"
                     "host_elapsed_ns,measurement_elapsed_ns,lag_ns,core_motion_counts\n";
    }
    core::BasicBinding gyro{1,{core::SourceKind::Gyro,0},{core::TargetKind::MouseMotion,0}};
    const float native_rate=(936.f/16384.f*3.14159265358979323846f/180.f)*16384.f;
    gyro.gyro=core::GyroConfig{{},{},2,0,1,1,1000./double(native_rate),0,500*ms};
    core::CoreProcessor processor(core::BasicProfile{{},{},{gyro}});
    CoreTimeProbe time;bool prepared{};
    double motion=0,motion_at_stage_start=0;
    check(runtime.open(candidate,[&](const auto& frame) {
        check(frame.sensor_samples.size()==3,"Right capture keeps three IMU positions");
        if(!prepared){mapper::test::calibrate_hid_replay(processor,frame);prepared=true;}
        const auto times=time.observe(frame);
        if(reports==100){
            first_host=frame.sensor_samples.back().timestamp_ns;
            first_measurement=times.back();
        }
        last_host=frame.sensor_samples.back().timestamp_ns;
        last_measurement=times.back();
        for(const auto& event:processor.process(frame).events)
            if(event.kind==core::EventKind::MouseMotion)motion+=event.x;
        if(reports==100)motion_at_stage_start=motion;
        if(previous_host){
            const auto gap=last_host-previous_host;
            if(gap>250*ms)diagnostic_gaps.clear();
            else{
                diagnostic_gaps.push_back(gap);
                if(diagnostic_gaps.size()>32)diagnostic_gaps.erase(diagnostic_gaps.begin());
            }
            if(diagnostics && reports>=100){
                std::uint64_t sum=0,excess=0,deficit=0;
                for(const auto item:diagnostic_gaps)sum+=item;
                const auto mean=diagnostic_gaps.empty()?0:sum/diagnostic_gaps.size();
                unsigned long_gaps=0,short_gaps=0;
                for(const auto item:diagnostic_gaps){
                    if(item>30*ms){++long_gaps;if(item>mean)excess+=item-mean;}
                    if(item<2*ms){++short_gaps;if(item<mean)deficit+=mean-item;}
                }
                const auto batch=diagnostic_gaps.size()>=16 && long_gaps && short_gaps &&
                                 excess<=3*deficit;
                const auto host_elapsed=last_host-first_host;
                const auto measured_elapsed=last_measurement-first_measurement;
                diagnostics<<reports-100<<','<<gap<<','
                           <<last_measurement-previous_measurement<<','<<batch<<','
                           <<host_elapsed<<','<<measured_elapsed<<','
                           <<std::int64_t(host_elapsed)-std::int64_t(measured_elapsed)<<','
                           <<motion-motion_at_stage_start<<'\n';
            }
        }
        previous_host=last_host;previous_measurement=last_measurement;
        ++reports;
    }),"captured Right Joy-Con opens the formal Runtime");
    auto packet=input_report();
    for(unsigned slot=0;slot<3;++slot){const auto at=13+12*slot;packet[at+6]=0;packet[at+7]=0xc0;}
    std::uint64_t arrival=110*ms,gap{};
    transport.emit(packet,arrival);
    while(stream>>gap){arrival+=gap;transport.emit(packet,arrival);}
    runtime.close();
    check(reports==expected_reports && runtime.decode_failures()==0,"Right capture report sequence is complete");
    const auto host=last_host-first_host,measured=last_measurement-first_measurement;
    check(host==expected_host,"Right capture replays the exact host stability span");
    std::cout<<"JOYCON_RIGHT_STABILITY_REPLAY file="<<name<<" reports="<<reports-100
             <<" host_span_ns="<<host<<" measurement_span_ns="<<measured
             <<" lag_ns="<<std::int64_t(host)-std::int64_t(measured)
             <<" core_motion_counts="<<motion-motion_at_stage_start
             <<" physical_sample_clock=UNKNOWN\n";
    check(std::abs(double(measured)-double(host))<double(host)/200,
          "Right capture must not retain the measured 2-3 percent arrival-rate bias");
    check(std::abs((motion-motion_at_stage_start)-double(measured)/double(ms))<5,
          "Core Gyro consumes the same Right Joy-Con estimated time without hidden dt");
    }
}
void captured_right_joycon_motion_response() {
    // Real Windows/BT arrival cadence, synthetic known IMU motion. The fixture
    // cannot establish physical sample instants, but it can catch a clock
    // repair that adds latency, a giant catch-up step, or post-stop motion.
    const auto path=std::string(MAPPER_SOURCE_DIR)+
        "/tests/fixtures/joycon-right-stability2-arrivals-ns.txt";
    std::vector<std::uint64_t> gaps;
    {std::ifstream stream(path);check(bool(stream),"right arrival cadence is available");
     std::uint64_t gap{};while(stream>>gap)gaps.push_back(gap);}
    check(gaps.size()==1778,"right motion uses every captured host arrival");
    for(unsigned scenario=0;scenario<5;++scenario){
        Clock clock;clock.now=100*ms;
        input::protocols::SwitchBluetoothDriver driver(input::protocols::SwitchController::JoyConRight);
        input::ProtocolRegistry registry;registry.add(driver);
        Endpoint transport;transport.bt_only=true;transport.controller_type=2;
        input::ProtocolCandidate candidate;
        candidate.device.identity={0x057e,0x2007,1,1,4,0,input::Bus::Bluetooth};
        candidate.device.locator.opaque="right-motion-cadence";
        input::DeviceRuntime runtime(transport,clock,registry);
        core::BasicBinding gyro{1,{core::SourceKind::Gyro,0},{core::TargetKind::MouseMotion,0}};
        const float native_rate=(936.f/16384.f*3.14159265358979323846f/180.f)*16384.f;
        gyro.gyro=core::GyroConfig{{},{},2,0,1,1,1000./double(native_rate),0,500*ms};
        core::CoreProcessor processor(core::BasicProfile{{},{},{gyro}});
        CoreTimeProbe time;bool prepared{};
        unsigned report_index=0, first_motion=0, last_motion=0;
        std::uint64_t prior=0,max_sample_dt=0;
        double expected_counts=0, actual_counts=0;
        check(runtime.open(candidate,[&](const auto& frame){
            check(frame.sensor_samples.size()==3,"right motion retains all three samples");
            if(!prepared){mapper::test::calibrate_hid_replay(processor,frame);prepared=true;}
            for(const auto now:time.observe(frame)){
                if(prior){
                    check(now>prior,"right motion clock remains strictly monotonic");
                    const auto dt=now-prior;
                    max_sample_dt=std::max(max_sample_dt,dt);
                    const auto active=[&](){
                        if(report_index<100)return 0;
                        const auto stage=report_index-100;
                        switch(scenario){
                        case 0:return 1;
                        case 1:return stage>=100&&stage<200 ? 1:0;
                        case 2:return stage<100 ? 1:0;
                        case 3:return stage>=100&&stage<103 ? 1:0;
                        default:return stage<100 ? 1:stage<200 ? -1:0;
                        }
                    }();
                    expected_counts+=active*double(dt)/double(ms);
                }
                prior=now;
            }
            for(const auto& event:processor.process(frame).events)
                if(event.kind==core::EventKind::MouseMotion&&event.x){
                    actual_counts+=event.x;
                    if(!first_motion)first_motion=report_index+1;
                    last_motion=report_index+1;
                }
            ++report_index;
        }),"right real-cadence motion opens formal Runtime");
        std::uint64_t arrival=110*ms;
        for(std::size_t index=0;index<=gaps.size();++index){
            if(index)arrival+=gaps[index-1];
            auto packet=input_report();
            const auto stage=index>=100 ? index-100:0;
            int amplitude=0;
            if(index>=100)switch(scenario){
            case 0:amplitude=1;break;
            case 1:amplitude=stage>=100&&stage<200 ? 1:0;break;
            case 2:amplitude=stage<100 ? 1:0;break;
            case 3:amplitude=stage>=100&&stage<103 ? 1:0;break;
            default:amplitude=stage<100 ? 1:stage<200 ? -1:0;break;
            }
            const auto raw=static_cast<std::int16_t>(-16384*amplitude);
            for(unsigned slot=0;slot<3;++slot){
                const auto at=13+12*slot;
                packet[at+6]=std::uint8_t(raw);packet[at+7]=std::uint8_t(raw>>8);
            }
            transport.emit(packet,arrival);
        }
        runtime.close();
        check(report_index==1779&&runtime.decode_failures()==0,
              "right real-cadence motion decodes every report");
        check(max_sample_dt<10*ms,"real Bluetooth cadence has no large catch-up sample");
        const auto count_diagnostic="Core integrates bounded measurement dt without a hidden time correction actual="+
            std::to_string(actual_counts)+" expected="+std::to_string(expected_counts);
        check(std::abs(actual_counts-expected_counts)<6,count_diagnostic.c_str());
        check(first_motion&&last_motion,"right real-cadence motion reaches Core");
        if(scenario==0)check(first_motion==101,"constant motion starts without extra buffering");
        if(scenario==1||scenario==3)
            check(first_motion>=201&&first_motion<=202,"motion onset has no added delay");
        if(scenario==2)check(last_motion<=200,"stopped motion has no tail");
        if(scenario==3)check(last_motion<=203,"flick has no catch-up tail");
        if(scenario==4)check(last_motion<=300,"reversed motion stops without a tail");
        std::cout<<"JOYCON_RIGHT_REAL_CADENCE_MOTION scenario="<<scenario
                 <<" core_counts="<<actual_counts<<" expected_counts="<<expected_counts
                 <<" first_report="<<first_motion<<" last_report="<<last_motion
                 <<" max_sample_dt_ns="<<max_sample_dt<<'\n';
    }
}
}
int main() {try {production_path();field_contract();calibration_fallbacks();optional_usb_replies();sensor_burst_replay();sensor_window_and_restart();estimated_rate_and_core_integration();estimated_rate_changes_and_bursts();slow_period_confirmation_regression();captured_right_joycon_stability();captured_joycon_arrivals();captured_right_joycon_motion_response();independent_and_rolling_motion();imu_recovery_preserves_edges();explicit_joycon_pair();paired_formal_app();paired_validation_observation();paired_basic_desktop_serve();failures_and_release();bluetooth_family();grip_family();pro_identity_single_units();hid_1khz_replay_cost();std::cout<<"Switch authorized production App fixtures PASS; hardware NOT RUN\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
