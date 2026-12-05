#include "input/device_runtime.h"
#include "input/hid_report_decoder.h"
#include "fixtures.h"
#include "../core/gyro_calibration_fixture.h"
#include "hid_standard_roundtrip.h"
#include "input/hid_sensor_encoding.h"
#include "app/validation.h"
#include "config/json.h"
#include "input/protocols/ps4.h"
#include "input/protocols/report_bytes.h"
#include "input/sdl_devices.h"
#include "input/protocols/sensor_measurement_clock.h"
#include <iostream>
#include <future>
#include <thread>
using namespace mapper;using namespace mapper::app::test;
namespace {
// Constructed from the mechanically extracted SDL wire layout, NOT captures.
input::ProtocolCandidate candidate(unsigned vid=0x054c,unsigned pid=0x05c4,input::Bus bus=input::Bus::Usb) {
    input::ProtocolCandidate c;c.device.identity={std::uint16_t(vid),std::uint16_t(pid),1,1,5,0,bus};c.device.locator.opaque="ps4-fixture";c.physical_id="ps4-fixture";return c;
}
void put16(std::span<std::uint8_t> b,unsigned at,int value){b[at]=std::uint8_t(value);b[at+1]=std::uint8_t(unsigned(value)>>8);}
std::vector<std::uint8_t> packet(bool bt=false,bool simple=false,unsigned id=0x11) {
    std::vector<std::uint8_t> b(simple ? 10:bt ? 78:64);b[0]=bt&&!simple ? std::uint8_t(id):1;
    const auto at=bt&&!simple ? 3:1;if(at==3)b[1]=0x80;
    for(unsigned i=0;i<4;++i)b[at+i]=128;b[at+4]=8;
    if(!simple){b[at+34]=b[at+38]=128;}return b;
}
void crc(std::vector<std::uint8_t>& b) {
    const std::array<std::uint8_t,1> hidp{0xa1};auto v=input::protocols::wire::crc32(std::span{b}.first(74),input::protocols::wire::crc32(hidp));
    for(unsigned i=0;i<4;++i)b[74+i]=std::uint8_t(v>>(8*i));
}
struct Transport final:input::DeviceTransport {
    bool dongle{},child_present{true},short_serial{},asymmetric_calibration{};
    Receive receive{};void* context{};bool active{},opened{},calibrated{},third_sensor{},bad_calibration{},accept_write{};unsigned reads{},writes{},device_type{},starts{};std::vector<unsigned> requests;std::vector<std::uint8_t> last_write;
    bool open(const input::PlatformDeviceLocator&) override {return opened=true;}
    void close() noexcept override {opened=active=false;}
    int get_feature(std::span<std::uint8_t> b) override {
        ++reads;const auto id=b[0];requests.push_back(id);std::fill(b.begin(),b.end(),0);b[0]=id;
        if(id==0x12){if(!dongle)return -1;if(child_present)b[1]=0x42;return short_serial?6:64;}
        if(id==3) {if(!third_sensor)return -1;b[2]=0x27;b[4]=0x42;b[5]=std::uint8_t(device_type);put16(b,10,1);put16(b,12,32);put16(b,14,1);put16(b,16,4096);return int(b.size());} // Windows padded count
        if(!calibrated)return -1;
        for(unsigned i=0;i<3;++i){
            const int gyro_span=16384+(asymmetric_calibration?1024*i:0);
            const int accel_span=8192+(asymmetric_calibration?256*i:0),ab=asymmetric_calibration?8*(i+1):0;
            put16(b,1+2*i,16*(i+1));put16(b,id==5||dongle ? 7+2*i:7+4*i,gyro_span+16*(i+1));put16(b,id==5||dongle ? 13+2*i:9+4*i,-gyro_span+16*(i+1));put16(b,23+4*i,accel_span+ab);put16(b,25+4*i,-accel_span+ab);
        }
        put16(b,19,1024);put16(b,21,1024);if(bad_calibration)put16(b,7,0);return 35;
    }
    int send_feature(std::span<const std::uint8_t>) override {++writes;return -1;}
    int write(std::span<const std::uint8_t> b) override {++writes;last_write.assign(b.begin(),b.end());return accept_write ? int(b.size()):-1;}
    bool start_receiving(void* p,Receive f) override {++starts;context=p;receive=f;return active=true;}
    void stop_receiving() noexcept override {active=false;}
    bool arm_report_wait() override {return false;}
    input::ReportWaitStatus wait_next_report(input::OwnedRawReport&,std::uint32_t) override {return input::ReportWaitStatus::Timeout;}
    void finish_report_wait() noexcept override {}void cancel_report_wait() noexcept override {}
    void emit(std::span<const std::uint8_t> b,std::uint64_t time,unsigned seq){check(active,"same sole reader");receive(context,{input::TransportEventKind::Report,{b,time,seq}});}
    void end(){receive(context,{input::TransportEventKind::Disconnected,{}});}
};
void wire_and_families() {
    Clock clock;input::protocols::Ps4Driver ps4;input::protocols::Ps5DseDriver edge;input::GenericHidDriver generic;input::ProtocolRegistry r;r.add(ps4);r.add(edge);r.add(generic);
    unsigned classified=0,selected=0;auto desc=description();
    for(const auto& rule:input::sdl_devices)if(rule.type=="PS4Controller") {
        ++classified;auto c=candidate(rule.id>>16,rule.id&65535);c.hid_description=&desc;
        if(ps4.matches(c)){++selected;check(r.select(c).driver==&ps4,"same data-driven family candidate");}
        else check(r.select(c).driver==&generic,"explicit receiver exclusion preserves fallback");
    }
    Transport instrument;instrument.third_sensor=true;instrument.device_type=1;
    input::DeviceRuntime fallback_runtime(instrument,clock,r);auto ic=candidate(0x0f0d,0x005e);ic.hid_description=&desc;input::UnifiedPhysicalInputFrame generic_frame;
    check(fallback_runtime.open(ic,[&](const auto& v){generic_frame=v;})&&fallback_runtime.selected_driver()==generic.id(),"active probe declines instrument to existing Generic HID");
    instrument.emit(report(true,1234,2),ms,1);check(generic_frame.buttons[42]&&instrument.starts==1,"fallback shares sole reader, canonical controls");fallback_runtime.close();
    check(classified==58&&selected==57,"58 classifications, 57 static candidates including Sony dongle, not hardware certificates");
    auto c=candidate();c.device.identity.bus=input::Bus::Unknown;check(!ps4.matches(c),"unknown transport not guessed");
    c=candidate(0x054c,0x0df2);check(r.select(c).driver==&edge,"DSE unchanged");
    const std::array<std::uint8_t,9> known{'1','2','3','4','5','6','7','8','9'};check(input::protocols::wire::crc32(known)==0xcbf43926,"IEEE CRC oracle");
    for(bool bt:{false,true})for(bool calibration:{false,true}) {
        Transport t;t.calibrated=calibration;input::DeviceRuntime runtime(t,clock,r);input::UnifiedPhysicalInputFrame f;freehid::Report binary;unsigned binary_count{};auto c=candidate(0x054c,bt ? 0x09cc:0x05c4,bt ? input::Bus::Bluetooth:input::Bus::Usb);
        check(runtime.open(c,[&](const auto& v){f=v;},{},{},[&](const auto& v){binary=v;++binary_count;}),"same Runtime/init");
        check(t.requests== (bt&&calibration ? std::vector<unsigned>{2,5}:std::vector<unsigned>{2}),"SDL calibration reads / BT mode request");
        auto b=packet(bt);const unsigned at=bt ? 3:1;b[at]=0;b[at+1]=255;b[at+4]=0xf2;b[at+5]=0xfc;b[at+6]=3;b[at+7]=0;b[at+8]=128;
        put16(b,at+9,65500);put16(b,at+12,1600+(calibration ? 16:0));put16(b,at+18,8192);b[at+29]=0x15;
        if(bt)crc(b);t.emit(b,100*ms,1);
        check(f.hid_description && f.hid_report_fields.size()==39 &&
              f.hid_description->collections.size()==6 &&
              f.hid_description->fields[19].usage_page==0x20 &&
              f.hid_description->fields[19].unit==0xF012,
              "DS4 enhanced report publishes protocol-derived standard controls and SI sensors");
        check(binary_count==1 && binary.descriptor && !binary.bytes.empty() &&
              runtime.standard_hid_failures()==0,"runtime publishes bytes-only standard HID");
        input::HidReportDecoder consumer;
        check(consumer.configure(*binary.descriptor) && consumer.decode(binary.bytes,f.timestamp_ns,f.sequence) &&
              !consumer.frame().hid_sensor_sample_times.empty(),
              "DS4 measurement clock is encoded as a standard HID Timestamp, without sideband");
        hid_standard_roundtrip(f);
        core::InputState hid_state;
        const auto& hid_source=hid_state.update({f.identity,0},f);
        const auto sensor_values=hid_source.sensor_readings();
        const auto touch_values=hid_source.touch_readings();
        check(sensor_values.size()==2 && touch_values.size()==2 &&
              sensor_values[0].measurement_time && f.sensor_samples[0].measurement_time &&
              sensor_values[0].measurement_time->timestamp_ns==
                  f.sensor_samples[0].measurement_time->timestamp_ns &&
              sensor_values[0].si[0]==f.gyro[0] &&
              touch_values[0].has_contact_id &&
              touch_values[0].contact_id==f.touch[0].contact_id,
              "DS4 and DSE use the same Core HID sensor/touch consumer");
        for(unsigned i=0;i<6;++i) {
            const auto& value=f.hid_report_fields[19+i];
            const double source=i<3 ? f.gyro[i]:f.accel[i-3];
            check(!value.engineering_value && value.engineering_unit==input::HidReportFieldValue::EngineeringUnit::None &&
                  f.hid_description->fields[19+i].unit_exponent==(i<3?-7:-5) &&
                  std::abs(double(value.logical_value)*1e-7-source)<=5.1e-8,
                  "DS4 standard SI field alone retains calibrated value within fixed-point half-step");
        }
        check(f.buttons[0]&&f.buttons[1]&&f.buttons[2]&&f.buttons[3]&&f.buttons[6]&&f.buttons[7]&&f.buttons[8]&&f.buttons[9]&&f.buttons[10]&&f.buttons[11],"SDL numbered button bits");
        check(f.touch[0].has_contact_id&&f.touch[1].has_contact_id&&f.sensor_samples[0].timing==input::SensorTiming::DeviceClockAnchored,"native touch identity and timing metadata");
        check(f.axes[0]==-32768&&f.axes[1]==32767&&f.axes[4]==32767&&f.axes[5]==128*257-32768&&f.hats[0]==2,"axis endpoints, independent triggers, digital-only trigger fallback");
        check(std::abs(f.gyro[0]-float(100*3.141592653589793/180))<1e-5&&std::abs(f.accel[0]-9.80665f)<1e-5,"SDL calibration/nominal -> physical SI units");
        check(f.sensor_samples.size()==1&&f.sensor_timestamp_ns==100*ms&&f.battery.valid&&f.battery.power==input::BatteryPowerState::Charging,"sensor provenance and battery");
        check(f.sensor_samples[0].source_report_sequence==1&&f.sensor_samples[0].source_identity.product_id==c.device.identity.product_id,"Runtime stamps actual source provenance");
        put16(b,at+9,152);if(bt)crc(b);t.emit(b,102*ms,2);
        check(f.sensor_timestamp_ns==101'002'666,"wrap tick 188 * 16/3 us; not receive interval");
        auto simple=packet(false,true);t.emit(simple,103*ms,3);check(!f.capabilities.gyro&&f.sensor_samples.empty()&&f.touch.empty(),"simple report publishes only available controls");
        check(f.hid_description && f.hid_report_fields[19].has_null &&
              !f.hid_report_fields[19].valid,
              "simple report marks missing sensors Null rather than replaying old IMU");
        hid_standard_roundtrip(f);
        if(bt) {
            for(unsigned i=0;i<5;++i){crc(b);t.emit(b,(104+i)*ms,4+i);}
            const auto accepted=runtime.accepted_reports();b[10]^=1;t.emit(b,110*ms,9);check(runtime.accepted_reports()==accepted&&runtime.decode_failures()==1,"SDL established-CRC corrupt report rejected");
            for(unsigned id=0x11;id<=0x19;++id){b=packet(true,false,id);crc(b);t.emit(b,(111+id)*ms,10+id-0x11);check(f.sequence==10+id-0x11,"all SDL BT extended report IDs");}
        }
        runtime.close();check(!t.active&&!t.opened&&!t.writes,"close without rumble/output writes");
    }
    Transport bad;bad.calibrated=bad.bad_calibration=true;input::DeviceRuntime fallback(bad,clock,r);input::UnifiedPhysicalInputFrame f;
    check(fallback.open(candidate(),[&](const auto& v){f=v;}),"bad calibration nominal fallback");auto b=packet();put16(b,13,1600);b[35]=0;b[36]=0xc0;b[37]=0xc3;b[38]=0x1c; // x=960,y=460
    bad.emit(b,ms,1);check(std::abs(f.gyro[0]-float(100*3.141592653589793/180))<1e-5,"invalid calibration cannot distort gyro");
    check(f.touch[0].active&&f.touch[0].x==.5f&&f.touch[0].y==460.f/942.f,"DS4 touch dimensions, not SDL's UI preference scale");
    const auto accepted=fallback.accepted_reports();unsigned seq=1;
    for(auto malformed:{std::vector<std::uint8_t>{},std::vector<std::uint8_t>{1},std::vector<std::uint8_t>(63,1),std::vector<std::uint8_t>{0xe2}}){++seq;bad.emit(malformed,seq*ms,seq);}
    check(fallback.accepted_reports()==accepted&&fallback.decode_failures()==4,"truncated/unknown reports do not publish stale state");fallback.close();
    // Two non-Sony SDL-classified variants share the same parser, with and without capability metadata.
    for(auto [vid,pid]:{std::pair{0x0f0du,0x005eu},std::pair{0x0738u,0x8250u}}) {
        auto c=candidate(vid,pid);check(ps4.matches(c),"table-recognized third-party variant");
        Transport t;t.third_sensor=vid==0x0f0d;input::DeviceRuntime runtime(t,clock,r);input::UnifiedPhysicalInputFrame f;
        check(runtime.open(c,[&](const auto& v){f=v;}),"same third-party Runtime");auto b=packet();put16(b,13,3200);put16(b,19,4096);t.emit(b,ms,1);
        check(f.capabilities.gyro==t.third_sensor,"no invented third-party sensors");if(t.third_sensor)check(std::abs(f.gyro[0]-float(100*3.141592653589793/180))<1e-5&&std::abs(f.accel[0]-9.80665f)<1e-5,"feature03 independent unit ratios");runtime.close();
    }
}
void sensor_fixed_point_limits() {
    using input::hid_sensor_scaled_units;
    check(hid_sensor_scaled_units(0,10'000'000.0)==0 &&
          hid_sensor_scaled_units(0.00000015,10'000'000.0)==2 &&
          hid_sensor_scaled_units(-0.00000015,10'000'000.0)==-2,
          "DS4 signed nearest 0.1-micro SI rounding");
    check(hid_sensor_scaled_units(214.7483647,10'000'000.0)==2147483647 &&
          hid_sensor_scaled_units(-214.7483647,10'000'000.0)==-2147483647 &&
          !hid_sensor_scaled_units(214.7483648,10'000'000.0) &&
          !hid_sensor_scaled_units(std::numeric_limits<double>::infinity(),10'000'000.0),
          "DS4 32-bit declared range rejects overflow/nonfinite rather than clipping");
}
void bluetooth_maintenance() {
    input::protocols::Ps4Driver driver;input::ProtocolRegistry registry;registry.add(driver);
    for(bool enhanced:{false,true})for(bool accept:{false,true}) {
        Clock clock;Transport t;t.calibrated=true;t.accept_write=accept;
        input::DeviceRuntime runtime(t,clock,registry);input::UnifiedPhysicalInputFrame f;
        check(runtime.open(candidate(0x054c,0x09cc,input::Bus::Bluetooth),[&](const auto& v){f=v;}),"BT enhanced initialization");
        auto b=packet(true,!enhanced);if(enhanced){put16(b,15,1616);crc(b);}t.emit(b,100*ms,1);
        if(enhanced)check(std::abs(f.gyro[0]-float(100*3.141592653589793/180))<1e-5,"BT feature05 calibrated SI angular rate");
        clock.fire(599*ms);check(!t.writes,"no idle recovery before 500ms report silence");
        clock.fire(1099*ms);
        check(t.writes==unsigned(enhanced),"simple mode never receives enhanced recovery");
        if(enhanced){check(driver.permits_input_lifecycle_write(t.last_write),"only exact input-maintenance payload allowed");auto invalid=t.last_write;invalid[2]=1;check(!driver.permits_input_lifecycle_write(invalid),"feedback payload is not an input recovery write");}
        check(runtime.decode_failures()==unsigned(enhanced&&!accept),"maintenance write failure is observable, not fake success");
        runtime.close();check(clock.empty()&&!t.active&&!t.opened,"close cancels protocol maintenance");
    }
}
void calibration_axis_oracles() {
    // Independent spans/biases expose USB interleaving vs BT/receiver grouping;
    // an all-identical scale fixture cannot detect a swapped calibration axis.
    for(unsigned connection=0;connection<3;++connection){
        const bool bt=connection==1;Clock clock;Transport t;t.calibrated=t.asymmetric_calibration=true;t.dongle=connection==2;
        input::protocols::Ps4Driver driver;input::ProtocolRegistry registry;registry.add(driver);
        input::DeviceRuntime runtime(t,clock,registry);input::UnifiedPhysicalInputFrame f;
        check(runtime.open(candidate(0x054c,t.dongle?0x0ba0:0x09cc,bt?input::Bus::Bluetooth:input::Bus::Usb),[&](const auto& v){f=v;}),"DS4 six-axis calibration oracle open");
        auto b=packet(bt);const unsigned at=bt?3:1;
        for(unsigned i=0;i<3;++i){put16(b,at+12+2*i,1600+16*(i+1));put16(b,at+18+2*i,(8192+256*i)/2+8*(i+1));}
        if(bt)crc(b);t.emit(b,100*ms,1);
        for(unsigned i=0;i<3;++i){const double expected=100.*16384/(16384+1024*i)*3.14159265358979323846/180.;
            check(std::abs(f.gyro[i]-expected)<1e-6&&std::abs(f.accel[i]-9.80665/2)<1e-6,"DS4 each physical axis uses its own bias/scale exactly once");}
        runtime.close();
    }
}
void descriptor_sized_reports() {
    // Windows may return its longest descriptor report. SDL validates BT CRC
    // over the first 78 bytes, not the entire OS buffer. Never trim transport
    // provenance or let unrelated trailing bytes change decoded state.
    input::protocols::Ps4Driver driver;input::ProtocolRegistry registry;registry.add(driver);
    for(bool bt:{false,true})for(unsigned length:{128u,547u}) {
        Clock clock;Transport t;t.calibrated=true;input::DeviceRuntime runtime(t,clock,registry);
        std::vector<input::UnifiedPhysicalInputFrame> frames;
        check(runtime.open(candidate(0x054c,0x09cc,bt?input::Bus::Bluetooth:input::Bus::Usb),
                           [&](const auto& f){frames.push_back(f);}),"descriptor-size rig");
        auto compact=packet(bt);const unsigned at=bt?3:1;
        compact[at+4]=0x23;compact[at+5]=0x41;compact[at+2]=255;
        put16(compact,at+9,100);put16(compact,at+12,1616);
        compact[at+34]=7;compact[at+35]=0xc0;compact[at+36]=0xc3;compact[at+37]=0x1c;
        if(bt)crc(compact);
        t.emit(compact,100*ms,1);
        auto extended=compact;extended.resize(length,0xa5);
        t.emit(extended,104*ms,2);
        check(frames.size()==2&&frames[0].buttons==frames[1].buttons&&frames[0].axes==frames[1].axes&&
              frames[0].hats==frames[1].hats&&frames[0].gyro==frames[1].gyro&&frames[0].accel==frames[1].accel&&
              frames[1].touch[0].contact_id==7&&frames[1].touch[0].x==.5f&&frames[1].touch[0].y==460.f/942.f,
              "descriptor padding must not alter controls/calibration/touch");
        check(frames[0].sensor_timestamp_ns==frames[1].sensor_timestamp_ns&&
              frames[1].sensor_samples[0].source_report_sequence==2,
              "repeated native tick preserved; report provenance remains distinct");
        put16(extended,at+9,850);if(bt)crc(extended);t.emit(extended,108*ms,3);
        check(frames.back().sensor_timestamp_ns-frames.front().sensor_timestamp_ns==4*ms,
              "padding must not retime device ticks");
        if(bt) {
            unsigned sequence=3;
            for(unsigned id=0x11;id<=0x19;++id){extended[0]=std::uint8_t(id);crc(extended);t.emit(extended,(110+id)*ms,++sequence);check(frames.back().sequence==sequence,"long BT report IDs all published");}
            const auto accepted=runtime.accepted_reports();extended[10]^=1;t.emit(extended,150*ms,++sequence);
            check(runtime.accepted_reports()==accepted&&runtime.decode_failures()==1,"extended reports retain established CRC rejection");
            extended[1]=0;t.emit(extended,151*ms,++sequence);extended[0]=0x20;t.emit(extended,152*ms,++sequence);
            check(runtime.decode_failures()==3,"long unknown ID / absent HID-data flag rejected");
        }
        runtime.close();
    }
}
config::ProfileDocument profile() {
    auto doc=config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json");auto json=config::json::parse(doc.json());
    auto& bindings=std::get<config::json::Value::Array>(std::get<config::json::Value::Object>(std::get<config::json::Value::Object>(json.data).at("basic_controls").data).at("bindings").data);
    auto b=bindings[0],motion=bindings[14];auto& m=std::get<config::json::Value::Object>(motion.data);m["processing"]={nullptr};
    std::get<config::json::Value::Object>(m.at("axis_motion").data)["counts_per_second"]={config::json::Number{"200"}};
    bindings={b,motion};return config::ProfileDocument::parse(config::json::write(json));
}
void formal_app() {
    for(bool bt:{false,true})for(bool padded:{false,true}) {
        if(!bt&&padded)continue;
        Clock clock;input::protocols::Ps4Driver driver;input::ProtocolRegistry r;r.add(driver);auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::ValidationApp app(r,clock);
        app::ValidationRequest req;req.input_authorized=req.basic_controls=req.basic_desktop_authorized=true;req.mode=app::ValidationMode::Desktop;req.policy=app::SessionPolicy::BasicServe;req.user_profile=std::make_shared<config::ProfileDocument>(profile());
        const auto c=candidate(0x054c,0x09cc,bt ? input::Bus::Bluetooth:input::Bus::Usb);
        check(app.start(req,[&]{return std::vector{app::InputEndpoint{1,t,&clock,c,{}}};},[&]{return sink;})==output::Status::Ok,"formal App -> Registry -> Runtime -> Profile -> Core -> Fake output");
        auto b=packet(bt);if(padded)b.resize(547,0xa5);const unsigned at=bt ? 3:1;b[at+2]=255;b[at+4]=0x28;
        for(unsigned i=0;i<=250;++i){if(bt)crc(b);t->emit(b,ms+4*i*ms,i+1);check(app.session().synchronize()==output::Status::Ok,"source-driven integration");}
        check(app.observation()->motion_statistics().net_x==200,"one second stick hold integrates configured 200 counts");
        b=packet(bt);if(padded)b.resize(547,0xa5);if(bt)crc(b);t->emit(b,1005*ms,252);app.session().synchronize();t->emit(b,1009*ms,253);app.session().synchronize();
        check(app.observation()->motion_statistics().net_x==200,"recenter stops movement");t->end();app.session().synchronize();app.stop_desktop_motion();check(app.session().shutdown()==output::Status::Ok,"disconnect/final release");
        unsigned down=0,up=0;for(auto& d:sink->copy())for(auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard&&e.code==32){e.pressed?++down:++up;}
        check(down==1&&up==1&&!t->writes,"held key no repeats, release complete; no hardware writes");
    }
    Clock clock;input::protocols::Ps4Driver driver;input::ProtocolRegistry r;r.add(driver);auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::ValidationApp app(r,clock);
    app::ValidationRequest req;req.input_authorized=req.basic_controls=true;req.policy=app::SessionPolicy::BasicServe;req.user_profile=std::make_shared<config::ProfileDocument>(profile());
    check(app.start(req,[&]{return std::vector{app::InputEndpoint{1,t,&clock,candidate(),{}}};},[&]{return sink;})==output::Status::Ok,"decode fault rig");
    t->emit(std::array<std::uint8_t,1>{1},ms,1);app.session().synchronize();check(app.session().stats().failure==output::Status::Error,"malformed input fail-stops formal Serve");
    app.stop_desktop_motion();check(app.session().shutdown()!=output::Status::Ok&&!t->active&&!t->opened&&app.session().stats().runtime_decode_failures==1,"fault is not reclassified success; reader closes");
}
void sony_dongle() {
    input::protocols::Ps4Driver driver;input::ProtocolRegistry registry;registry.add(driver);
    const auto c=candidate(0x054c,0x0ba0);
    check(driver.matches(c)&&!driver.matches(candidate(0x054c,0x0ba0,input::Bus::Bluetooth)),"official receiver USB only");
    check(!driver.matches(candidate(0x3285,0x0d16)),"Nacon receiver remains excluded");
    for(unsigned scenario=0;scenario<3;++scenario){
        Clock clock;Transport t;t.dongle=scenario!=2;t.child_present=scenario!=0;t.short_serial=scenario==1;
        input::DeviceRuntime rt(t,clock,registry);
        check(!rt.open(c,[](const auto&){}),"empty/short/unavailable receiver serial cannot start mapping");
        check(rt.initialization_diagnostic().find("PS4_DONGLE_NO_CONNECTED_CONTROLLER")!=std::string::npos&&!t.active&&!t.opened,"clear startup failure and close");
    }
    for(bool timeout:{false,true}) {
        Clock clock;auto t=std::make_shared<Transport>();t->dongle=t->calibrated=true;
        auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);
        app::ValidationRequest q;q.input_authorized=q.basic_controls=q.basic_desktop_authorized=true;q.mode=app::ValidationMode::Desktop;q.policy=app::SessionPolicy::BasicServe;
        auto doc=config::json::parse(profile().json());
        auto& bindings=std::get<config::json::Value::Array>(std::get<config::json::Value::Object>(std::get<config::json::Value::Object>(doc.data).at("basic_controls").data).at("bindings").data);
        auto mouse=bindings[0];auto& m=std::get<config::json::Value::Object>(mouse.data);m["id"]={config::json::Number{"99"}};
        auto& target=std::get<config::json::Value::Object>(m.at("target").data);target["kind"]={std::string{"mouse_button"}};target["code"]={config::json::Number{"1"}};
        bindings.push_back(mouse);q.user_profile=std::make_shared<config::ProfileDocument>(config::ProfileDocument::parse(config::json::write(doc)));
        check(app.start(q,[&]{return std::vector{app::InputEndpoint{1,t,&clock,c,{}}};},[&]{return sink;})==output::Status::Ok,"receiver formal App/Fake start");
        check(t->requests==std::vector<unsigned>{0x12,2}&&t->starts==1,"one reader, serial12 then USB calibration02");
        auto b=packet();b[5]=0x28;b[3]=255;put16(b,13,1616);
        t->emit(b,100*ms,1);check(app.session().synchronize()==output::Status::Ok,"held keyboard/mouse and stick published");
        std::ostringstream log;app.observation()->print(log);
        check(log.str().find("imu_samples=1")!=std::string::npos,"receiver Motion still published");
        if(timeout){clock.fire(599*ms);check(!app.observation()->stopped(),"fresh report postpones initial presence deadline");clock.fire(600*ms);}
        else {b[31]|=4;t->emit(b,104*ms,2);}
        check(app.session().synchronize()==output::Status::Ok&&app.observation()->stopped(),"protocol disconnect reaches existing App lifecycle without transport unplug");
        b[31]&=~4;t->emit(b,604*ms,timeout?2:3);t->end();app.session().synchronize();
        app.stop_desktop_motion();check(app.session().shutdown()==output::Status::Ok,"terminal release completes normally");
        unsigned kd=0,ku=0,md=0,mu=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events){
            if(e.kind==core::EventKind::Keyboard&&e.code==32){e.pressed?++kd:++ku;}
            if(e.kind==core::EventKind::MouseButton&&e.code==1){e.pressed?++md:++mu;}}
        const auto stats=app.session().stats();
        if(!(kd==1&&ku==1&&md==1&&mu==1&&stats.runtime_accepted==1&&stats.runtime_decode_failures==0&&stats.runtime_protocol_work_failures==0))
            std::cerr<<"receiver timeout="<<timeout<<" keyboard="<<kd<<'/'<<ku<<" mouse="<<md<<'/'<<mu<<" accepted="<<stats.runtime_accepted<<" decode="<<stats.runtime_decode_failures<<" work="<<stats.runtime_protocol_work_failures<<'\n';
        check(kd==1&&ku==1&&md==1&&mu==1&&stats.runtime_accepted==1&&stats.runtime_decode_failures==0&&stats.runtime_protocol_work_failures==0,"one terminal, held keyboard/mouse released, no reconnect publication or fake decode error");
        check(clock.empty()&&!t->active&&!t->opened&&!t->writes,"no receiver tickle/output, timers and reader closed");
    }
    Clock clock;Transport t;t.dongle=t.calibrated=true;input::DeviceRuntime rt(t,clock,registry);input::UnifiedPhysicalInputFrame frame;unsigned terminals{};
    check(rt.open(c,[&](const auto& f){frame=f;},[&]{++terminals;}),"receiver numeric and callback fixture");
    auto b=packet();put16(b,13,1616);t.emit(b,100*ms,1);
    check(std::abs(frame.gyro[0]-float(100*3.141592653589793/180))<1e-5&&frame.touch.size()==2,"dongle feature02 uses BT calibration layout, shared full decoder");
    b[31]=4;t.emit(b,104*ms,2);t.emit(b,108*ms,3);clock.fire(900*ms);
    check(terminals==1&&rt.disconnected()&&!rt.active()&&rt.decode_failures()==0,"terminal latched once");rt.close();
    // Controlled concurrency, not a sensor-time/performance test: hold the
    // last frame callback while a protocol timeout requests disconnection.
    Clock concurrent_clock;Transport concurrent_transport;concurrent_transport.dongle=true;
    input::DeviceRuntime concurrent(concurrent_transport,concurrent_clock,registry);
    std::promise<void> entered,release,timer_started,timer_finished;auto released=release.get_future().share();
    std::atomic<bool> frame_finished{},terminal_overtook{};unsigned notified{};
    check(concurrent.open(c,[&](const auto&){entered.set_value();released.wait();frame_finished=true;},[&]{terminal_overtook=!frame_finished.load();++notified;}),"concurrent receiver fixture");
    auto full=packet();std::thread source([&]{concurrent_transport.emit(full,100*ms,1);});
    entered.get_future().wait();auto timer_done=timer_finished.get_future();
    std::thread timer([&]{timer_started.set_value();concurrent_clock.fire(600*ms);timer_finished.set_value();});
    timer_started.get_future().wait();const auto blocked=timer_done.wait_for(std::chrono::milliseconds(30));
    release.set_value();source.join();timer.join();
    check(blocked==std::future_status::timeout&&!terminal_overtook&&notified==1&&concurrent.accepted_reports()==1,"terminal cannot overtake the in-flight final frame publication");
    concurrent_transport.emit(full,604*ms,2);check(concurrent.accepted_reports()==1,"nothing published after timeout terminal");concurrent.close();
}
void touch_coordinate_bounds() {
    input::protocols::Ps4Driver driver;input::ProtocolRegistry registry;registry.add(driver);
    for(bool bt:{false,true}) {
        Clock clock;Transport t;input::DeviceRuntime rt(t,clock,registry);
        input::UnifiedPhysicalInputFrame frame;
        check(rt.open(candidate(0x054c,0x09cc,bt?input::Bus::Bluetooth:input::Bus::Usb),
                      [&](const auto& f){frame=f;}),"DS4 touch boundary Runtime");
        const auto at=bt?3u:1u;
        const auto emit_touch=[&](unsigned x,unsigned y,unsigned seq) {
            auto b=packet(bt);b[at+34]=7;
            b[at+35]=std::uint8_t(x);
            b[at+36]=std::uint8_t((x>>8)|((y&15)<<4));
            b[at+37]=std::uint8_t(y>>4);
            if(bt)crc(b);
            t.emit(b,seq*ms,seq);
        };
        emit_touch(1919,941,1);
        check(frame.touch[0].active && frame.hid_description->fields[27].logical_max==1919 &&
              frame.hid_description->fields[28].logical_max==941 &&
              frame.hid_report_fields[27].valid && frame.hid_report_fields[28].valid &&
              frame.hid_report_fields[27].logical_value==1919 && frame.hid_report_fields[28].logical_value==941 &&
              frame.touch[0].x==1919.f/1920.f && frame.touch[0].y==941.f/942.f,
              "DS4 last in-range active pixel retained without clipping");
        emit_touch(1920,942,2);
        check(frame.touch[0].active && !frame.hid_report_fields[27].valid && !frame.hid_report_fields[28].valid &&
              frame.hid_report_fields[27].logical_value==1920 && frame.hid_report_fields[28].logical_value==942 &&
              frame.touch[0].x==1.f && frame.touch[0].y==1.f,
              "DS4 out-of-range active pixel remains observable, not silently clamped valid");
        rt.close();
    }
}
void sensor_time_diagnostics() {
    input::protocols::Ps4Driver driver;input::ProtocolRegistry registry;registry.add(driver);
    for(bool bt:{false,true}) {
        Clock clock;auto t=std::make_shared<Transport>();app::ValidationApp app(registry,clock);
        app::ValidationRequest q;q.input_authorized=q.basic_controls=true;q.policy=app::SessionPolicy::BasicServe;
        q.user_profile=std::make_shared<config::ProfileDocument>(config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/input-observation-v1.json"));
        check(app.start(q,[&]{return std::vector{app::InputEndpoint{1,t,&clock,candidate(0x054c,0x09cc,bt?input::Bus::Bluetooth:input::Bus::Usb),{}}};},[]{return std::make_shared<Sink>();})==output::Status::Ok,"sensor diagnostic formal App");
        auto b=packet(bt);const unsigned at=bt?3:1;put16(b,at+9,100);put16(b,at+12,100);put16(b,at+18,8192);
        for(unsigned seq=1;seq<=5;++seq){
            if(seq==3)put16(b,at+12,110);
            if(seq==4){put16(b,at+12,120);put16(b,at+18,8000);}
            if(seq==5)put16(b,at+9,850);
            if(bt)crc(b);t->emit(b,(96+4*seq)*ms,seq);check(app.session().synchronize()==output::Status::Ok,"diagnostic leaves frame publication unchanged");
        }
        t->end();app.session().synchronize();check(app.session().shutdown()==output::Status::Ok,"diagnostic finalization unchanged");
        const auto stats=app.session().stats();check(stats.runtime_accepted==5&&stats.runtime_decode_failures==0&&stats.protocol_diagnostics.size()==1,"final summary through real Runtime/App stats");
        const auto& d=stats.protocol_diagnostics[0];
        check(d.find("samples=5 raw_tick_repeated=3 repeated_tick_same_imu=1 repeated_tick_changed_gyro=2 repeated_tick_changed_accel=1 max_repeated_tick_run=3")!=std::string::npos,"raw IMU equality/changes distinguished");
        check(d.find("converted_timestamp_repeated=3 advancing_tick_repeated_timestamp=0 clock_segments=1 ahead_reanchors=0 changed_examples=2")!=std::string::npos,"converted timestamps are not fake-advanced");
        check(d.find("example0=3,100,100,4000000,0,100,0,0,8192,0,0,110,0,0,8192,0,0")!=std::string::npos,"bounded raw evidence includes original tick and six IMU values");
        check(d.find("source_span_ns=16000000 positive_tick_deltas=1 accepted_tick_delta_sum=750 tick_delta_gcd=750 tick_delta_min=750 tick_delta_max=750 measurement_resets=0 repeated_gyro_abs_raw_delta=20,0,0 repeated_gyro_max_raw_delta=10,0,0")!=std::string::npos,"raw tick steps and all repeated-rate change magnitudes observed, never retimed");
        std::ostringstream out;app.observation()->print(out);check(app.session().stats().standard_hid_consumed==5,"all source reports reach standard HID consumption; repeated device timestamps remain in protocol diagnostics");
        check(!t->writes&&!t->active&&clock.empty(),"no diagnostic writes or extra reader/timer");
    }
}
void sensor_timing_replay() {
    input::protocols::SensorMeasurementClock fractional;
    fractional.advance(0,true,16000,3);
    for(unsigned i=0;i<750;++i)fractional.advance(1,false,16000,3);
    check(fractional.value().timestamp_ns==4*ms,"DS4 fractional ticks accumulate before nanosecond division");
    check(fractional.advance(0,true,16000,3)->segment==2&&fractional.value().timestamp_ns==0,"measurement segment reset has no old interval");
    for(bool bt:{false,true}) {
        // Test a candidate tick-step explanation, not a hardware assertion or
        // a new conversion factor. SDL's 188 * 16/3 us is 1.002666... ms.
        Clock clock;Transport t;input::protocols::Ps4Driver driver;input::ProtocolRegistry registry;registry.add(driver);
        input::DeviceRuntime rt(t,clock,registry);input::UnifiedPhysicalInputFrame f;
        check(rt.open(candidate(0x054c,0x09cc,bt?input::Bus::Bluetooth:input::Bus::Usb),[&](const auto& v){f=v;}),"SDL tick-step accounting fixture");
        for(unsigned i=0;i<=800;++i){auto b=packet(bt);put16(b,(bt?3:1)+9,(65500+188*i)&65535);if(bt)crc(b);t.emit(b,(100+i)*ms,i+1);}
        rt.close(); // Protocol summaries are intentionally finalized at close.
        const auto d=rt.protocol_diagnostic();
        std::cout<<"DS4_RAW_TICK_ORACLE "<<d<<'\n';
        check(f.sensor_samples[0].measurement_time->timestamp_ns==802'133'333,"raw counter conversion retains SDL 16000/3 units without host-rate correction");
        check(d.find("source_span_ns=800000000 positive_tick_deltas=800 accepted_tick_delta_sum=150400 tick_delta_gcd=188 tick_delta_min=188 tick_delta_max=188 measurement_resets=0")!=std::string::npos,"wrap-safe raw step diagnostic independently explains the complete synthetic clock span");
        check(rt.accepted_reports()==801&&rt.decode_failures()==0,"tick-step diagnostics do not drop frames");
    }
    for(bool bt:{false,true}) {
        Clock clock;Transport t;input::protocols::Ps4Driver driver;input::ProtocolRegistry registry;registry.add(driver);
        input::DeviceRuntime rt(t,clock,registry);input::UnifiedPhysicalInputFrame f;
        auto c=candidate(0x054c,0x09cc,bt?input::Bus::Bluetooth:input::Bus::Usb);
        check(rt.open(c,[&](const auto& v){f=v;}),"DS4 measurement rollover fixture");
        const std::array<unsigned,7> ticks{65500,152,152,140,890,1640,2390};
        const std::array<unsigned,7> arrivals{100,102,104,106,110,800,804};
        const std::array<std::uint64_t,7> times{0,1'002'666,1'002'666,0,4*ms,0,4*ms};
        const std::array<unsigned,7> segments{1,1,1,2,2,3,3};
        for(unsigned i=0;i<ticks.size();++i){auto b=packet(bt);put16(b,(bt?3:1)+9,ticks[i]);if(bt)crc(b);t.emit(b,arrivals[i]*ms,i+1);
            check(f.sensor_samples[0].measurement_time->timestamp_ns==times[i]&&f.sensor_samples[0].measurement_time->segment==segments[i],"DS4 wrap/duplicate/reset/ambiguous long silence preserve correct measurement segment");
            check(input::valid_frame_shape(f),"host timing bounds still enforced");}
        auto invalid=f;invalid.sensor_samples[0].measurement_time->segment=0;check(!input::valid_frame_shape(invalid),"Input rejects invalid measurement segment");
        rt.close();check(rt.open(c,[&](const auto& v){f=v;}),"DS4 explicit restart fresh clock");auto b=packet(bt);if(bt)crc(b);t.emit(b,900*ms,1);
        check(f.sensor_samples[0].measurement_time->segment==1&&f.sensor_samples[0].measurement_time->timestamp_ns==0,"restart never inherits measurement clock");rt.close();
    }
    // Regression for the proven host-anchor integration issue. Changed-rate
    // equal ticks remain a separate hardware observation, not assigned fake dt.
    // Reports/rates/arrival shifts are constructed, NOT a reconstruction of
    // the user's full report stream (the summary does not contain that stream).
    struct Fake final:output::OutputAdapter {
        std::int64_t x{};
        bool submit(const core::UnifiedOutputFrame& f) override {
            for(const auto& e:f.events)if(e.kind==core::EventKind::MouseMotion)x+=e.x;
            return true;
        }
    };
    auto replay=[](bool bt,bool jitter,bool duplicate,bool changed) {
        Clock clock;Transport t;input::protocols::Ps4Driver driver;input::ProtocolRegistry registry;registry.add(driver);
        input::DeviceRuntime rt(t,clock,registry);Fake sink;std::vector<std::uint64_t> times;
        core::BasicBinding binding{1,{core::SourceKind::Gyro,0},{core::TargetKind::MouseMotion,0}};
        binding.gyro=core::GyroConfig{{},{},0,1,1,1,1,0,100*ms};
        std::unique_ptr<core::CoreProcessor> processor;
        bool prepared{};
        check(rt.open(candidate(0x054c,0x09cc,bt?input::Bus::Bluetooth:input::Bus::Usb),[&](const auto& f){
            if(!processor){binding.gyro->horizontal_counts_per_radian=1000./double(f.gyro[0]);processor=std::make_unique<core::CoreProcessor>(core::BasicProfile{{},{},{binding}});}
            if(!prepared){mapper::test::calibrate_hid_replay(*processor,f,1);prepared=true;}
            times.push_back(f.sensor_timestamp_ns);check(output::deliver(processor->process(f,1),sink),"timing replay formal Core -> Fake");
        }),"timing replay Runtime");
        const unsigned at=bt?3:1;unsigned seq{};
        for(unsigned i=0;i<=5;++i){auto b=packet(bt);put16(b,at+9,750*i);put16(b,at+12,1600);
            const auto arrival=(100+4*i-(jitter&&i>=2?1:0))*ms;
            if(bt)crc(b);t.emit(b,arrival,++seq);
            if(duplicate&&i<5){if(changed)put16(b,at+12,3200);if(bt)crc(b);t.emit(b,arrival+ms,++seq);}
        }
        check(rt.decode_failures()==0,"replay has no decode faults");rt.close();
        check(times.back()-times.front()==(jitter?19:20)*ms,"current anchor rebase changes device span under earlier arrival");
        const auto motion_message="same device interval -> same 20 counts regardless of host reanchor or duplicate reports actual="+std::to_string(sink.x);
        check(sink.x==20,motion_message.c_str());
        if(jitter)check(rt.protocol_diagnostic().find("ahead_reanchors=1")!=std::string::npos,"one controlled ahead reanchor");
        std::cout<<"DS4_TIME_REPLAY bus="<<(bt?"BT":"USB")<<" arrival_shift_ms="<<(jitter?1:0)
                 <<" duplicate="<<duplicate<<" changed_gyro="<<changed<<" device_span_ns=20000000 published_span_ns="<<times.back()-times.front()
                 <<" mouse_x="<<sink.x<<" arrival_independent_integration=1\n";
    };
    for(bool bt:{false,true}) {
        replay(bt,false,false,false);replay(bt,false,true,false);replay(bt,false,true,true);
        replay(bt,true,false,false);replay(bt,true,true,false);replay(bt,true,true,true);
    }
    for(bool bt:{false,true}) {
        // Raw fields of USB example0 and BT example3 from the uploaded logs.
        // Isolated pair only: original calibration/full stream not captured.
        const std::array<int,6> before=bt?std::array<int,6>{849,0,-468,-1156,7361,-4018}:std::array<int,6>{-7,0,-14,-658,8473,114};
        auto after=before;after[1]=bt?73:-1;
        Clock clock;Transport t;input::protocols::Ps4Driver driver;input::ProtocolRegistry registry;registry.add(driver);
        core::BasicBinding binding{1,{core::SourceKind::Gyro,0},{core::TargetKind::MouseMotion,0}};
        binding.gyro=core::GyroConfig{{},{},1,0,1,1,1000,0,100*ms};core::CoreProcessor core(core::BasicProfile{{},{},{binding}});Fake sink;
        input::DeviceRuntime rt(t,clock,registry);std::vector<input::UnifiedPhysicalInputFrame> frames;
        check(rt.open(candidate(0x054c,bt?0x05c4:0x09cc,bt?input::Bus::Bluetooth:input::Bus::Usb),[&](const auto& f){frames.push_back(f);check(output::deliver(core.process(f,1),sink),"observed pair -> real Core/Fake");}),"observed pair Runtime");
        for(unsigned n=0;n<2;++n){auto b=packet(bt);const unsigned at=bt?3:1;put16(b,at+9,bt?49464:51536);
            const auto& raw=n?after:before;for(unsigned k=0;k<6;++k)put16(b,at+12+2*k,raw[k]);if(bt)crc(b);
            t.emit(b,100*ms+(n?(bt?5'002'600ULL:4'029'700ULL):0),n+1);}
        check(frames.size()==2&&frames[0].sensor_timestamp_ns==frames[1].sensor_timestamp_ns&&frames[0].gyro[1]!=frames[1].gyro[1]&&sink.x==0,"observed changed raw pair survives Input; equal timestamp contributes no extra Core motion");
        rt.close();std::cout<<"DS4_OBSERVED_PAIR bus="<<(bt?"BT":"USB")<<" changed_rate_preserved=1 same_timestamp=1 mouse_x=0 unknown_physical_dt=1\n";
    }
}
}
int main(){try{sensor_fixed_point_limits();wire_and_families();calibration_axis_oracles();bluetooth_maintenance();descriptor_sized_reports();formal_app();sony_dongle();touch_coordinate_bounds();sensor_time_diagnostics();sensor_timing_replay();std::cout<<"DS4 family USB/BT/official receiver constructed Fixture PASS; hardware NOT RUN\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
