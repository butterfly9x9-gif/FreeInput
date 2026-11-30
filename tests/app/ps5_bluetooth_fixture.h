#pragma once
#include "fixtures.h"
#include "dse_capture_fixture.h"
#include "app/validation.h"
#include "input/protocols/report_bytes.h"
#include <sstream>

namespace mapper::app::test::ps5bt {
// Synthetic Bluetooth framing from pinned SDL, NOT Bluetooth hardware captures.
inline std::array<std::uint8_t,64> neutral() {
    std::array<std::uint8_t,64> b{};b[0]=1;for(unsigned i=1;i<5;++i)b[i]=128;
    b[8]=8;b[33]=b[37]=128;return b;
}
inline std::vector<std::uint8_t> packet(std::span<const std::uint8_t> usb) {
    std::vector<std::uint8_t> b(78);b[0]=0x31;b[1]=0;
    std::copy(usb.begin()+1,usb.end(),b.begin()+2);
    const std::array<std::uint8_t,1> h{0xa1};const auto crc=input::protocols::wire::crc32(std::span{b}.first(74),input::protocols::wire::crc32(h));
    for(unsigned i=0;i<4;++i)b[74+i]=std::uint8_t(crc>>(8*i));return b;
}
struct Endpoint final:input::DeviceTransport {
    Receive cb{};void* context{};bool active{},opened{},armed{},reject_write{},timeout{},corrupt_init{},disconnect_init{},simple_only{},with_calibration{};
    bool short_write{},reject_arm{},wrong_id{},short_init{};
    input::ReportWaitStatus terminal_status{input::ReportWaitStatus::Report};
    unsigned readers{},writes{},waits{},finishes{};std::vector<std::uint8_t> written;
    std::optional<std::array<std::uint8_t,64>> calibration_override;
    bool open(const input::PlatformDeviceLocator&) override{return opened=true;}
    void close() noexcept override{opened=false;}
    int get_feature(std::span<std::uint8_t> b) override {
        check(b[0]==5,"same calibration feature05");if(!with_calibration&&!calibration_override)return -1;
        const auto bytes=calibration_override.value_or(dse::bytes(dse::calibration_hex));std::copy(bytes.begin(),bytes.end(),b.begin());return 64;
    }
    int send_feature(std::span<const std::uint8_t>) override {throw std::runtime_error("feature writes forbidden");}
    int write(std::span<const std::uint8_t> b) override{++writes;written.assign(b.begin(),b.end());return reject_write?-1:int(b.size())-(short_write?1:0);}
    bool start_receiving(void* p,Receive r) override {++readers;context=p;cb=r;return active=true;}
    void stop_receiving() noexcept override {active=false;}
    bool arm_report_wait() override {return armed=!reject_arm;}
    input::ReportWaitStatus wait_next_report(input::OwnedRawReport& r,std::uint32_t budget) override {
        check(armed&&budget<=50&&budget>0,"bounded same-reader mode wait");++waits;
        if(disconnect_init)return input::ReportWaitStatus::Disconnected;
        if(terminal_status!=input::ReportWaitStatus::Report)return terminal_status;
        if(timeout||simple_only&&waits>1)return input::ReportWaitStatus::Timeout;
        if(waits==1){r.bytes.assign(78,0);r.bytes[0]=1;return input::ReportWaitStatus::Report;} // Windows padded simple mode
        r.bytes=packet(neutral());if(corrupt_init)r.bytes[20]^=1;if(wrong_id)r.bytes[0]=2;if(short_init)r.bytes.resize(77);return input::ReportWaitStatus::Report;
    }
    void finish_report_wait() noexcept override{armed=false;++finishes;}
    void cancel_report_wait() noexcept override{armed=false;}
    void emit(std::span<const std::uint8_t> b,std::uint64_t time,unsigned seq){check(active,"one production reader");cb(context,{input::TransportEventKind::Report,{b,time,seq}});}
    void end(){cb(context,{input::TransportEventKind::Disconnected,{}});}
};
inline input::ProtocolCandidate candidate(bool edge=true) {
    input::ProtocolCandidate c;c.device.identity={0x054c,std::uint16_t(edge?0x0df2:0x0ce6),1,1,5,0,input::Bus::Bluetooth};c.device.locator.opaque="constructed-ps5-bt";return c;
}
inline void run() {
    input::protocols::Ps5BluetoothDriver edge_bt(true),ds5_bt;
    input::protocols::Ps5DseDriver edge_usb;input::protocols::Ps5WiredDriver ds5_usb;input::GenericHidDriver generic;
    input::ProtocolRegistry registry;registry.add(edge_bt);registry.add(ds5_bt);registry.add(edge_usb);registry.add(ds5_usb);registry.add(generic);
    // Common source/lifecycle boundary applies to wired Edge as well as the
    // other family entry points: native snapshots are not Sony HID bytes.
    for(bool edge:{false,true})for(unsigned usage:{4u,5u}) {
        auto c=candidate(edge);c.device.identity.bus=input::Bus::Usb;c.device.identity.usage=std::uint16_t(usage);
        const input::ProtocolDriver& driver=edge?static_cast<const input::ProtocolDriver&>(edge_usb):ds5_usb;
        if(edge&&usage==4){check(!driver.matches(c)&&!driver.create(c),"retain existing wired Edge Usage boundary; no unsupported identity broadening");continue;}
        check(driver.matches(c)&&driver.create(c)!=nullptr,"Sony USB accepts verified Joystick or Gamepad usage");
        c.source_kind=input::InputSourceKind::NativeState;
        check(!driver.matches(c)&&!driver.create(c),"Sony USB never consumes native snapshots as HID reports");
        c.source_kind=input::InputSourceKind::RawReport;c.device_class=input::SourceDeviceClass::Virtual;
        check(!driver.matches(c)&&!driver.create(c),"Sony USB excludes explicitly virtual input candidates");
    }
    for(bool edge:{false,true})for(bool bt:{false,true}) {
        Clock clock;Endpoint t;t.calibration_override.emplace();auto& cal=*t.calibration_override;cal[0]=5;
        constexpr std::array<int,3> spans{16000,14000,18000};
        for(unsigned i=0;i<3;++i){
            dse::put16(cal,1+2*i,16*(i+1));dse::put16(cal,7+4*i,spans[i]+16*(i+1));dse::put16(cal,9+4*i,-spans[i]+16*(i+1));
            dse::put16(cal,23+4*i,8192+256*i+8*(i+1));dse::put16(cal,25+4*i,-8192-256*i+8*(i+1));
        }
        dse::put16(cal,19,1024);dse::put16(cal,21,1024);
        auto c=candidate(edge);if(!bt)c.device.identity.bus=input::Bus::Usb;
        input::DeviceRuntime runtime(t,clock,registry);input::UnifiedPhysicalInputFrame f;
        check(runtime.open(c,[&](const auto& v){f=v;}),"DS5/DSE independent six-axis calibration oracle");
        auto b=neutral();for(unsigned i=0;i<3;++i){dse::put16(b,16+2*i,1600+16*(i+1));dse::put16(b,22+2*i,(8192+256*i)/2+8*(i+1));}
        if(bt)t.emit(packet(b),100*ms,1);else t.emit(b,100*ms,1);
        for(unsigned i=0;i<3;++i){const double expected=1600.*2048/(2*spans[i])*3.14159265358979323846/180.;
            check(std::abs(f.gyro[i]-expected)<1e-6&&std::abs(f.accel[i]-9.80665/2)<1e-6,"DS5/DSE per-axis factory calibration/physical units applied once on both transports");}
        runtime.close();check(!t.active&&!t.opened&&clock.empty(),"Sony calibration oracle closes lifecycle");
    }
    for(bool edge:{false,true}){
        auto c=candidate(edge);check(registry.select(c).driver==(edge?&edge_bt:&ds5_bt),"BT family selection not Generic or USB");
        c.device.identity.bus=input::Bus::Usb;check(registry.select(c).driver==(edge?static_cast<input::ProtocolDriver*>(&edge_usb):static_cast<input::ProtocolDriver*>(&ds5_usb)),"USB selection unchanged");
        c=candidate(edge);c.device.identity.usage=4;check((edge?edge_bt:ds5_bt).matches(c),"Joystick Usage also valid");
        c.source_kind=input::InputSourceKind::NativeState;check(!(edge?edge_bt:ds5_bt).matches(c),"no native masquerading as raw");
        for(bool calibrated:{false,true}){
            Clock clock;Endpoint t;t.with_calibration=calibrated;input::DeviceRuntime rt(t,clock,registry);std::vector<input::UnifiedPhysicalInputFrame> frames;
            check(rt.open(candidate(edge),[&](const auto& f){frames.push_back(f);}),"confirmed enhanced BT initialization");
            check(rt.initialization_diagnostic().empty(),"successful initialization has no stale failure diagnostic");
            check(t.readers==1&&t.finishes==1&&t.writes==1&&t.written[2]==0x10&&input::protocols::wire::u32(t.written.data()+74)==0x231501b5,"SDL zero-effect activation, independent zlib CRC oracle");
            check((edge?edge_bt:ds5_bt).permits_input_lifecycle_write(t.written),"exact activation allowed");
            auto invalid=t.written;invalid[4]=4;check(!(edge?edge_bt:ds5_bt).permits_input_lifecycle_write(invalid),"LED/control bytes denied");
            invalid=t.written;invalid[77]^=1;check(!(edge?edge_bt:ds5_bt).permits_input_lifecycle_write(invalid),"invalid setup CRC denied");
            auto b=neutral();b[8]=0xf2;b[9]=0xf3;b[10]=0xf7;b[1]=0;b[4]=255;b[5]=128;b[6]=255;
            dse::put16(b,16,1600);dse::put16(b,22,8192);dse::put_tick(b,6000);
            b[33]=7;b[34]=0xc0;b[35]=0x73;b[36]=0x21;b[37]=9;b[53]=0x15;
            auto bt=packet(b);t.emit(bt,100*ms,1);check(frames.size()==1,"one full report one frame");
            const auto& f=frames[0];check(f.buttons.size()==(edge?17:13)&&f.buttons[11]&&f.buttons[12]&&(!edge||f.buttons[16]),"Mute/Touch/Edge fields retained");
            check(f.axes[0]==-32768&&f.axes[3]==32767&&f.axes[4]==128*257-32768&&f.axes[5]==32767&&f.hats[0]==2,"independent analog triggers and hat");
            check(f.touch[0].active&&f.touch[1].active&&f.touch[0].contact_id==7&&f.touch[1].contact_id==9&&
                  std::abs(f.touch[0].x-960.f/1919.f)<1e-5&&std::abs(f.touch[0].y-535.f/1079.f)<1e-5,
                  "native multi-touch IDs/coordinates");
            check(f.battery.valid&&f.battery.power==input::BatteryPowerState::Charging&&f.sensor_samples.size()==1&&f.sensor_samples[0].source_identity.bus==input::Bus::Bluetooth,"motion/battery/source provenance");
            // Compare the SAME payload/calibration to the accepted USB family path.
            Transport usb;usb.has_calibration=calibrated;usb.calibration=dse::bytes(dse::calibration_hex);input::DeviceRuntime ur(usb,clock,registry);input::UnifiedPhysicalInputFrame uf;auto uc=candidate(edge);uc.device.identity.bus=input::Bus::Usb;
            check(ur.open(uc,[&](const auto& v){uf=v;}),"USB numeric oracle");usb.emit(b,100*ms,1);
            check(uf.buttons==f.buttons&&uf.axes==f.axes&&uf.gyro==f.gyro&&uf.accel==f.accel&&uf.sensor_timestamp_ns==f.sensor_timestamp_ns,"same full decoder and SI calibration, not new algorithms");ur.close();
            dse::put_tick(b,12000);bt=packet(b);t.emit(bt,103*ms,2);check(frames[1].sensor_timestamp_ns-frames[0].sensor_timestamp_ns==2*ms,"device tick interval, not BT arrival interval");
            b[10]=0;b[33]=0x87;b[37]=0x89;bt=packet(b);t.emit(bt,104*ms,3);check(!frames.back().touch[0].active&&!frames.back().touch[1].active&&!frames.back().buttons[11],"touch/button release");
            bt[20]^=1;t.emit(bt,105*ms,4);check(rt.decode_failures()==1&&frames.size()==3,"bad input CRC never published");
            std::vector<std::uint8_t> simple(78);simple[0]=1;t.emit(simple,106*ms,5);check(rt.decode_failures()==2,"unexpected mode regression not fake full input");
            t.emit(std::span(bt).first(77),107*ms,6);check(rt.decode_failures()==3,"truncated BT report rejected");
            clock.fire(604*ms);check(t.writes==2&&t.written[0]==0x31&&t.written[1]==2&&(edge?edge_bt:ds5_bt).permits_input_lifecycle_write(t.written),"500ms silence input recovery, no CRC/effect enable");
            t.reject_write=true;clock.fire(1104*ms);check(rt.decode_failures()==4,"maintenance failure not silent success");rt.close();check(clock.empty()&&!t.active&&!t.opened,"close quiesces maintenance and sole reader");
        }
        for(unsigned failure=0;failure<12;++failure){Clock clock;Endpoint t;t.reject_write=failure==0;t.timeout=failure==1;t.corrupt_init=failure==2;t.disconnect_init=failure==3;t.simple_only=failure==4;t.short_write=failure==5;t.reject_arm=failure==6;t.wrong_id=failure==7;t.short_init=failure==8;
            if(failure==9)t.terminal_status=input::ReportWaitStatus::Overflow;if(failure==10)t.terminal_status=input::ReportWaitStatus::Busy;if(failure==11)t.terminal_status=input::ReportWaitStatus::Cancelled;
            input::DeviceRuntime rt(t,clock,registry);check(!rt.open(candidate(edge),[](const auto&){throw std::runtime_error("failed initialization must not publish");})&&!t.active&&!t.opened&&clock.empty(),"initialization faults retain existing fail-closed cleanup");
            const auto detail=rt.initialization_diagnostic();check(detail.find("PS5_BT_INIT stage=")!=std::string::npos&&detail.find("feature05_result=-1 calibration_applied=0")!=std::string::npos,"protocol diagnostic survives failed open/close");
            if(failure==0||failure==5)check(detail.find("stage=WRITE_ACTIVATION")!=std::string::npos&&detail.find(failure==0?"write_result=-1":"write_result=77")!=std::string::npos,"full/partial write failure differentiated");
            if(failure==1||failure==4)check(detail.find("timeouts=20 wait_status=TIMEOUT")!=std::string::npos,"bounded confirmation timeout preserved");
            if(failure==2)check(detail.find("stage=ENHANCED_CRC_REJECTED")!=std::string::npos&&detail.find("report_length=78 report_id=49")!=std::string::npos&&detail.find("crc_checked=1 crc_valid=0")!=std::string::npos,"bad CRC identified, not bypassed");
            if(failure==3)check(detail.find("stage=WAIT_TERMINAL")!=std::string::npos&&detail.find("wait_status=DISCONNECTED")!=std::string::npos,"disconnect distinct from timeout");
            if(failure==6)check(detail.find("stage=ARM_REPORT_WAIT")!=std::string::npos&&detail.find("write_result=-999")!=std::string::npos,"no write attempted after arm failure");
            if(failure==7||failure==8)check(detail.find("stage=UNEXPECTED_REPORT")!=std::string::npos&&detail.find(failure==7?"report_id=2":"report_length=77")!=std::string::npos,"wrong report ID/length not fake CRC fault");
            if(failure>=9)check(detail.find(failure==9?"wait_status=OVERFLOW":failure==10?"wait_status=BUSY":"wait_status=CANCELLED")!=std::string::npos,"terminal waiter reason preserved");
            t.reject_write=t.timeout=t.corrupt_init=t.disconnect_init=t.simple_only=t.short_write=t.reject_arm=t.wrong_id=t.short_init=false;t.terminal_status=input::ReportWaitStatus::Report;
            check(rt.open(candidate(edge),[](const auto&){})&&rt.initialization_diagnostic().empty(),"explicit retry clears prior startup detail");rt.close();
        }
        // Same device clock/rate but different host latency, through existing
        // App Orchestrator/Core/OutputRuntime and Fake sink, USB and BT alike.
        for(bool bt:{false,true})for(bool shift:{false,true}) {
            Clock clock;auto t=std::make_shared<Endpoint>();auto sink=std::make_shared<Sink>();auto c=candidate(edge);
            if(!bt)c.device.identity.bus=input::Bus::Usb;
            core::BasicBinding g{1,{core::SourceKind::Gyro,0},{core::TargetKind::MouseMotion,0}};
            const float rate=64.f*3.14159265358979323846f/180.f;
            g.gyro=core::GyroConfig{{},{},0,1,1,1,3000./double(rate),0,100*ms};
            core::BasicBinding key{2,{core::SourceKind::Button,0},{core::TargetKind::Keyboard,32}};
            app::Orchestrator session(registry,clock);
            check(session.start(core::BasicProfile{{},{},{g,key}},{{{1,output::all_families,sink}}},{app::InputEndpoint{1,t,&clock,c,{}}})==output::Status::Ok,"Sony measurement clock formal App start");
            for(unsigned i=0;i<=2500;++i){auto still=neutral();dse::put_tick(still,12000*i);
                if(bt)t->emit(packet(still),100*ms+4*i*ms,i+1);
                else t->emit(still,100*ms+4*i*ms,i+1);
                check(session.synchronize()==output::Status::Ok,"stationary Sony Core calibration");}
            for(unsigned i=0;i<=5;++i){auto b=neutral();b[8]=0x28;dse::put16(b,16,1024);dse::put_tick(b,12000*(2501+i));
                const auto arrival=(10108+4*i-(shift&&i>=2?1:0))*ms;
                if(bt)t->emit(packet(b),arrival,i+2502);else t->emit(b,arrival,i+2502);
                check(session.synchronize()==output::Status::Ok,"Sony source follows without host-clock integration");}
            t->end();session.synchronize();check(session.shutdown()==output::Status::Ok,"Sony measured-clock release");
            double x{};unsigned downs{},ups{};for(const auto& d:sink->copy())for(const auto& e:d.frame.events){
                if(e.kind==core::EventKind::MouseMotion)x+=e.x;
                if(e.kind==core::EventKind::Keyboard&&e.code==32){e.pressed?++downs:++ups;}}
            check(x==60&&downs==1&&ups==1&&session.stats().runtime_decode_failures==0,"DS5/DSE USB/BT same measured 20ms -> 60 counts, one Down/Up");
        }
        // Formal App authorization, typed Profile, same Core/OutputRuntime/Fake sink.
        for(unsigned scenario=0;scenario<4;++scenario){const bool authorize=scenario!=0;
            Clock clock;auto t=std::make_shared<Endpoint>();auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);app::ValidationRequest q;
            q.input_authorized=q.basic_controls=true;q.input_initialization_authorized=authorize;q.policy=app::SessionPolicy::BasicServe;
            q.user_profile=std::make_shared<config::ProfileDocument>(config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json"));
            auto discovery=[&]{app::InputEndpoint e{1,t,&clock,candidate(edge),{}};return std::vector{e};};
            const auto started=app.start(q,discovery,[&]{return sink;});
            if(!authorize){check(started!=output::Status::Ok&&!t->writes&&!t->active,"read authorization alone cannot activate BT input");check(app.session().stats().input_initialization_diagnostic.find("stage=WRITE_ACTIVATION")!=std::string::npos,"formal App retains failure detail after source destruction");continue;}
            check(started==output::Status::Ok,"same formal App opens BT family");auto b=neutral();b[8]=0x28;b[3]=255;
            for(unsigned i=0;i<=250;++i){dse::put_tick(b,12000*i);t->emit(packet(b),100*ms+4*i*ms,i+1);check(app.session().synchronize()==output::Status::Ok,"source-driven BT mapping");}
            check(app.observation()->motion_statistics().net_x==100,"held stick real frame dt -> exactly checked-in 100 counts/s");
            if(scenario==2){t->reject_write=true;clock.fire(1600*ms);check(app.session().stats().failure==output::Status::Error,"silent maintenance failure visible without next report");app.stop_desktop_motion();check(app.session().shutdown()==output::Status::Error&&app.session().stats().runtime_protocol_work_failures==1&&!app.session().stats().final_release_delivered,"maintenance error remains failure, no fake successful release");}
            else if(scenario==3){auto bad=packet(b);bad[20]^=1;t->emit(bad,1104*ms,252);app.session().synchronize();check(app.session().stats().failure==output::Status::Error,"bad BT CRC fail-stops Serve");app.stop_desktop_motion();check(app.session().shutdown()!=output::Status::Ok,"bad CRC not reclassified success");}
            else{b=neutral();dse::put_tick(b,12000*251);t->emit(packet(b),1104*ms,252);app.session().synchronize();t->end();app.session().synchronize();app.stop_desktop_motion();check(app.session().shutdown()==output::Status::Ok,"disconnect/final release");
                std::ostringstream log;app.observation()->print(log);check(log.str().find("timing_device_anchored=252")!=std::string::npos&&log.str().find("accepted_keyboard_down=1 accepted_keyboard_up=1")!=std::string::npos,"existing diagnostics, held key one Down/Up");}
            check(!t->active&&!t->opened&&clock.empty(),"formal close cancels input timers");
        }
    }
}
}
