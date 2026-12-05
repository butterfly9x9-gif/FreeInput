#include "input/device_runtime.h"
#include "fixtures.h"
#include "hid_standard_roundtrip.h"
#include "app/validation.h"
#include "config/json.h"
#include "input/protocols/xbox_gip_usb.h"
#include <iostream>
using namespace mapper;using namespace mapper::app::test;
namespace {
input::ProtocolCandidate candidate(bool series=false){input::ProtocolCandidate c;
    c.device.identity={0x045e,std::uint16_t(series?0x0b12:0x02ea),1,0,0,0,input::Bus::Usb};
    c.device_class=input::SourceDeviceClass::Physical;c.physical_id="gip-device";
    c.device.locator.opaque="raw-gip-fixture";c.usb_interface=input::UsbInterfaceDescriptor{0xff,0x47,0xd0};return c;}
std::vector<std::uint8_t> packet(unsigned cmd,unsigned options,std::span<const std::uint8_t> data,unsigned offset=0){
    check(data.size()<128&&offset<128,"short fixture encoder bounds");
    std::vector<std::uint8_t> b{std::uint8_t(cmd),std::uint8_t(options),7,std::uint8_t(data.size())};
    if(options&0x80){if(offset){b[3]|=0x80;b.push_back(0);}b.push_back(std::uint8_t(offset));}
    b.insert(b.end(),data.begin(),data.end());return b;
}
void put16(std::span<std::uint8_t> b,unsigned at,int v){b[at]=std::uint8_t(v);b[at+1]=std::uint8_t(unsigned(v)>>8);}
std::vector<std::uint8_t> announce(){std::vector<std::uint8_t> b(28);put16(b,8,0x045e);put16(b,10,0x02ea);return packet(2,0x20,b);}
struct Wire final:input::DeviceTransport {
    Receive callback{};void* context{};bool opened{},reading{},fail_write{},short_write{};
    unsigned starts{};std::vector<std::vector<std::uint8_t>> writes;
    bool open(const input::PlatformDeviceLocator&)override{return opened=true;}
    void close()noexcept override{opened=reading=false;}
    int get_feature(std::span<std::uint8_t>)override{return -1;}
    int send_feature(std::span<const std::uint8_t>)override{throw std::runtime_error("unexpected feature write");}
    int write(std::span<const std::uint8_t> b)override{writes.emplace_back(b.begin(),b.end());return fail_write?-1:int(b.size())-(short_write?1:0);}
    bool start_receiving(void* p,Receive cb)override{++starts;context=p;callback=cb;return reading=true;}
    void stop_receiving()noexcept override{reading=false;}
    bool arm_report_wait()override{return false;}
    input::ReportWaitStatus wait_next_report(input::OwnedRawReport&,std::uint32_t)override{return input::ReportWaitStatus::Timeout;}
    void finish_report_wait()noexcept override{}void cancel_report_wait()noexcept override{}
    void emit(std::span<const std::uint8_t> b,std::uint64_t time,unsigned seq){check(reading,"sole source active");callback(context,{input::TransportEventKind::Report,{b,time,seq}});}
    void end(){callback(context,{input::TransportEventKind::Disconnected,{}});}
};
void selection_and_state(){input::protocols::XboxGipUsbDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    for(bool series:{false,true}){
        auto c=candidate(series);check(registry.select(c).driver==&driver,"GIP descriptor candidate");
        for(unsigned fault=0;fault<7;++fault){auto bad=c;if(fault==0)bad.usb_interface.reset();
            if(fault==1)bad.usb_interface->interface_protocol=1;if(fault==2)bad.device.identity.bus=input::Bus::Bluetooth;
            if(fault==3)bad.source_kind=input::InputSourceKind::NativeState;if(fault==4)bad.device_class=input::SourceDeviceClass::Virtual;
            if(fault==5)bad.device.identity.product_id=0x0b0a;if(fault==6)bad.device.identity.product_id=0x02ff;
            check(!driver.matches(bad),"no synthetic HID/native/Adaptive/incorrect transport match");}
        Clock clock;Wire wire;input::DeviceRuntime runtime(wire,clock,registry);std::vector<input::UnifiedPhysicalInputFrame> frames;
        check(runtime.open(c,[&](const auto& f){frames.push_back(f);}),"GIP same DeviceRuntime");check(wire.writes.empty(),"SDL initial Microsoft already-initialized assumption");
        std::vector<std::uint8_t> b(series?32:14);b[0]=0xfc;b[1]=0xf9;put16(b,2,512);put16(b,4,1023);
        put16(b,6,-32768);put16(b,8,-32768);put16(b,10,32767);put16(b,12,32767);if(series)b[14]=1;
        wire.emit(packet(0x20,0,b),100*ms,1);const auto f=frames.back();
        check(f.hid_description && f.hid_report_fields.size()==f.buttons.size()+6+4+1 &&
              f.hid_report_fields[f.buttons.size()+4].logical_value==512 &&
              f.hid_report_fields[f.buttons.size()+5].logical_value==1023,
              "GIP logical HID retains independent exact 10-bit triggers");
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
              "GIP decoded controls use the same vendor-independent Core HID consumer");
        check(f.buttons[0]&&f.buttons[4]&&f.buttons[6]&&f.buttons[9]&&!f.buttons[10]&&f.hats[0]==3&&
              f.axes==std::vector<std::int16_t>{-32768,32767,32767,-32768,0,32767},"SDL buttons/LE sticks/Y/10-bit triggers");
        check(f.capabilities.button_count==(series?12:11)&&(!series||f.buttons[11])&&f.touch.empty()&&f.sensor_samples.empty()&&!f.capabilities.battery,"honest capabilities/share");
        const std::array<std::uint8_t,1> guide{1};wire.emit(packet(7,0x30,guide),104*ms,2);
        check(frames.back().buttons[10]&&frames.back().axes==f.axes&&wire.writes.back()==std::vector<std::uint8_t>{1,0x20,7,9,0,7,0x20,1,0,0,0,0,0},"Guide updates preserve axes and exact required ACK");
        std::vector<std::uint8_t> neutral(series?32:14);wire.emit(packet(0x20,0,neutral),108*ms,3);
        check(frames.back().buttons[10]&&!frames.back().buttons[0]&&frames.back().axes[4]==-32768,"full packet must not clear separately held Guide");
        const std::array<std::uint8_t,1> release{0};wire.emit(packet(7,0x30,release),112*ms,4);check(!frames.back().buttons[10],"Guide release");
        if(series)for(unsigned len:{40u,44u}){neutral.resize(len);neutral[len==44?18:14]=1;wire.emit(packet(0x20,0,neutral),(len+100)*ms,len==40?5:6);check(frames.back().buttons[11],"Series firmware Share offsets");}
        unsigned seq=series?6:4;const auto accepted=runtime.accepted_reports();
        auto combined=packet(0x20,0,neutral);auto second=packet(7,0x20,guide);combined.insert(combined.end(),second.begin(),second.end());
        wire.emit(combined,200*ms,++seq);check(runtime.accepted_reports()==accepted,"multiple state packets rejected, not collapsed");
        wire.emit(std::array<std::uint8_t,4>{0x20,0,7,0x80},204*ms,++seq);
        wire.emit(std::array<std::uint8_t,4>{0x20,0,7,14},208*ms,++seq);
        check(runtime.decode_failures()==3,"nonterminated header / truncated payload reject");
        for(const auto& w:wire.writes)check(driver.permits_input_lifecycle_write(w),"only allowlisted lifecycle writes");
        auto active=wire.writes.back();active[0]=9;check(!driver.permits_input_lifecycle_write(active),"ACK cannot turn into rumble");
        runtime.close();check(!wire.reading&&!wire.opened&&clock.empty(),"source/maintenance close");
    }
}
void startup(){input::protocols::XboxGipUsbDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    for(unsigned scenario=0;scenario<5;++scenario){Clock clock;Wire wire;input::DeviceRuntime runtime(wire,clock,registry);unsigned frames=0;
        check(runtime.open(candidate(),[&](const auto&){++frames;}),"startup rig");
        wire.emit(announce(),ms,1);check(frames==0&&wire.writes.size()==1&&wire.writes[0]==std::vector<std::uint8_t>{4,0x20,1,0},"announce -> identify without fictitious state");
        if(scenario==0){const std::array<std::uint8_t,2> identity{0x12,0x34};
            wire.emit(packet(4,0xf0,std::span{identity}.first(1),2),2*ms,2);
            check(wire.writes.back()==std::vector<std::uint8_t>{1,0x20,7,9,0,4,0x20,1,0,0,0,1,0},"chunk-start ACK reports used/remaining");
            wire.emit(packet(4,0xb0,std::span{identity}.last(1),1),3*ms,3);
            wire.emit(packet(4,0xa0,{},2),4*ms,4);
        }else if(scenario==1)clock.fire(100*ms);
        else if(scenario==2){wire.fail_write=true;clock.fire(100*ms);check(runtime.protocol_work_failures()==1&&!runtime.active(),"scheduled startup failure is terminal while silent");runtime.close();continue;}
        else if(scenario==3){wire.short_write=true;const std::array<std::uint8_t,1> guide{1};wire.emit(packet(7,0x30,guide),2*ms,2);check(runtime.decode_failures()==1&&!runtime.active(),"short auxiliary ACK fails closed, not ignored");runtime.close();continue;}
        else {wire.emit(packet(4,0xa0,{},2),2*ms,2);check(runtime.decode_failures()==1,"orphan chunk rejected");runtime.close();continue;}
        check(wire.writes.size()>=5&&frames==0,"full standard startup emits no physical state");
        unsigned powers=0,leds=0,security=0,zero_rumble=0;for(const auto& w:wire.writes){check(driver.permits_input_lifecycle_write(w),"startup allowlist");powers+=w[0]==5;leds+=w[0]==0x0a;security+=w[0]==6;zero_rumble+=w[0]==9;}
        check(powers==1&&leds==1&&security==1&&zero_rumble==1,"SDL ordered startup, no active vibration");
        clock.fire(scenario==0?50*ms:150*ms);std::vector<std::uint8_t> neutral(14);
        wire.emit(packet(0x20,0,neutral),200*ms,scenario==0?5:2);check(frames==1,"prepare deadline restores normal input");
        runtime.close();check(clock.empty(),"close quiesces init timer");
    }
    for(unsigned fault=0;fault<4;++fault){Clock clock;Wire wire;input::DeviceRuntime runtime(wire,clock,registry);
        unsigned frames=0;check(runtime.open(candidate(),[&](const auto&){++frames;}),"chunk/identity fault rig");
        auto a=announce();if(fault==0)a[12]^=1;wire.emit(a,ms,1);
        if(fault==0){check(runtime.decode_failures()==1&&wire.writes.empty(),"announce identity mismatch refuses setup");runtime.close();continue;}
        const std::array<std::uint8_t,1> part{1};wire.emit(packet(4,0xf0,part,3),2*ms,2);
        auto bad=packet(4,0xa0,part,fault==1?2:1);if(fault==2)bad[2]=8;
        if(fault==3)bad=packet(4,0xa0,{},1);
        wire.emit(bad,3*ms,3);check(runtime.decode_failures()==1&&frames==0,"chunk gaps/sequence/incomplete termination are not fake identity success");runtime.close();
    }
}
void elite_wire(){
    input::protocols::XboxGipUsbDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    constexpr std::array<std::uint8_t,6> enable{0x4d,0,0,2,7,0};
    check(driver.permits_input_lifecycle_write(enable),"only exact SDL paddle input-enable packet admitted");
    for(unsigned i=0;i<enable.size();++i){auto bad=enable;bad[i]^=1;check(!driver.permits_input_lifecycle_write(bad),"mutated paddle request rejected");}
    for(unsigned pid:{0x02e3u,0x0b00u})for(unsigned length:{29u,34u,46u,47u}){
        auto c=candidate();c.device.identity.product_id=std::uint16_t(pid);
        check(registry.select(c).driver==&driver,"Elite identity uses existing generated family classification/Registry");
        Clock clock;Wire wire;input::DeviceRuntime runtime(wire,clock,registry);input::UnifiedPhysicalInputFrame f;
        check(runtime.open(c,[&](const auto& v){f=v;}),"Elite existing DeviceRuntime");
        std::vector<std::uint8_t> b(length);b[0]=0x10;put16(b,2,1023);put16(b,4,512);put16(b,6,-32768);put16(b,8,32767);
        if(length==29){b[14]=b[0];b[15]=b[1];b[28]=15;}
        else b[length==46?18:14]=15;
        wire.emit(packet(0x20,0,b),100*ms,1);
        check(f.capabilities.button_count==15&&f.buttons[0]&&f.axes[4]==32767&&f.axes[5]==0&&f.sensor_samples.empty(),"Elite independent triggers/basic controls with honest 15-button capability");
        for(unsigned k=11;k<15;++k)check(f.buttons[k],"all four independent paddles");
        check(wire.writes.size()==unsigned(length==46),"only 46-byte firmware requests unmapped mode");
        if(length==46)check(wire.writes.back()==std::vector<std::uint8_t>(enable.begin(),enable.end()),"exact SDL request, not active feedback");
        const auto at=length==29?28:length==46?18:14;
        constexpr std::array<unsigned,4> first_bits{2,8,1,4},new_bits{1,2,4,8};
        for(unsigned k=0;k<4;++k){b[at]=std::uint8_t((length==29?first_bits:new_bits)[k]);wire.emit(packet(0x20,0,b),(104+4*k)*ms,2+k);
            for(unsigned j=0;j<4;++j)check(f.buttons[11+j]==(j==k),"paddle ordering copied from SDL per firmware");}
        if(length==29)b[14]^=1;else b[length==34?15:length==46?19:20]=1;
        wire.emit(packet(0x20,0,b),124*ms,6);for(unsigned k=11;k<15;++k)check(!f.buttons[k],"mapped-mode transition releases independent paddles, no invented presses");
        if(length==29)b[14]^=1;else b[length==34?15:length==46?19:20]=0;
        wire.emit(packet(0x20,0,b),128*ms,7);
        auto axes=f.axes;const std::array<std::uint8_t,1> down{1};wire.emit(packet(7,0x20,down),132*ms,8);
        check(f.buttons[10]&&f.axes==axes,"Guide retains Elite state");
        std::vector<std::uint8_t> raw(17);std::copy_n(b.begin(),14,raw.begin());raw[14]=15;raw[15]=1;
        wire.emit(packet(0x0c,0,raw),136*ms,9);
        for(unsigned k=11;k<15;++k)check(f.buttons[k],"unmapped profile with identical main controls exposes paddles");
        check(f.buttons[10]&&f.axes==axes,"unmapped report never replays raw main controls or clears Guide");
        const auto writes=wire.writes.size();wire.emit(packet(0x20,0,b),140*ms,10);
        check(wire.writes.size()==writes,"confirmed unmapped stream stops mode requests");
        for(unsigned k=11;k<15;++k)check(f.buttons[k],"main report cannot overwrite authoritative unmapped paddle state");
        raw[0]^=1;wire.emit(packet(0x0c,0,raw),144*ms,11);
        for(unsigned k=11;k<15;++k)check(!f.buttons[k],"mapped raw/main mismatch releases independent paddles");
        raw[15]=0;wire.emit(packet(0x0c,0,raw),148*ms,12);
        check(f.buttons[11]&&f.buttons[0]&&f.axes==axes,"profile zero raw bits valid without replacing main state");
        auto before=runtime.accepted_reports();raw.resize(16);wire.emit(packet(0x0c,0,raw),152*ms,13);
        auto mixed=packet(0x20,0,b);raw.resize(17);auto second=packet(0x0c,0,raw);mixed.insert(mixed.end(),second.begin(),second.end());
        wire.emit(mixed,156*ms,14);check(runtime.accepted_reports()==before&&runtime.decode_failures()==2,"malformed/multiple control frames do not silently merge edges");
        runtime.close();check(!wire.reading&&clock.empty(),"Elite source/deadline close");
        check(runtime.open(c,[&](const auto& v){f=v;}),"Elite explicit restart");b.assign(14,0);wire.emit(packet(0x20,0,b),160*ms,1);
        for(unsigned k=10;k<15;++k)check(!f.buttons[k],"reconnect has no old Guide/paddle ownership");runtime.close();
    }
    for(bool partial:{false,true}){Clock clock;Wire wire;wire.fail_write=!partial;wire.short_write=partial;
        auto c=candidate();c.device.identity.product_id=0x0b00;input::DeviceRuntime rt(wire,clock,registry);unsigned published=0;
        check(rt.open(c,[&](const auto&){++published;}),"Elite failed enable rig");std::vector<std::uint8_t> b(46);b[18]=15;
        wire.emit(packet(0x20,0,b),ms,1);check(!published&&rt.decode_failures()==1,"denied/partial input enable never reports success");rt.close();}
}
config::ProfileDocument profile(unsigned button=0){auto doc=config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json");
    auto json=config::json::parse(doc.json());auto& bindings=std::get<config::json::Value::Array>(std::get<config::json::Value::Object>(std::get<config::json::Value::Object>(json.data).at("basic_controls").data).at("bindings").data);
    auto key=bindings[0],motion=bindings[14];auto& source=std::get<config::json::Value::Object>(std::get<config::json::Value::Object>(key.data).at("source").data);source["channel"]={config::json::Number{std::to_string(button)}};
    auto& m=std::get<config::json::Value::Object>(motion.data);m["processing"]={nullptr};std::get<config::json::Value::Object>(m.at("axis_motion").data)["counts_per_second"]={config::json::Number{"200"}};
    bindings={key,motion};return config::ProfileDocument::parse(config::json::write(json));}
void formal_app(){for(bool authorized:{false,true}){Clock clock;input::protocols::XboxGipUsbDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto wire=std::make_shared<Wire>();auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);app::ValidationRequest req;
    req.input_authorized=req.basic_controls=req.basic_desktop_authorized=true;req.mode=app::ValidationMode::Desktop;req.policy=app::SessionPolicy::BasicServe;
    req.input_initialization_authorized=authorized;req.user_profile=std::make_shared<config::ProfileDocument>(profile());
    check(app.start(req,[&]{return std::vector{app::InputEndpoint{1,wire,&clock,candidate(),{}}};},[&]{return sink;})==output::Status::Ok,"formal App uses only injected Fake Adapter");
    if(!authorized){wire->emit(announce(),ms,1);app.session().synchronize();check(wire->writes.empty()&&app.session().stats().failure==output::Status::Error,"unapproved device setup never reaches transport");
        app.stop_desktop_motion();check(app.session().shutdown()!=output::Status::Ok&&!wire->opened,"denied startup fails closed");continue;}
    std::vector<std::uint8_t> b(14);b[0]=0x10;put16(b,10,32767);
    for(unsigned i=0;i<=250;++i){wire->emit(packet(0x20,0,b),ms+4*i*ms,i+1);check(app.session().synchronize()==output::Status::Ok,"same source-driven executor");}
    check(app.observation()->motion_statistics().net_x==200,"one second 200 counts/s axis motion");
    b.assign(14,0);wire->emit(packet(0x20,0,b),1005*ms,252);app.session().synchronize();wire->emit(packet(0x20,0,b),1009*ms,253);app.session().synchronize();
    check(app.observation()->motion_statistics().net_x==200,"recenter no trailing motion");b[0]=0x10;wire->emit(packet(0x20,0,b),1013*ms,254);app.session().synchronize();
    wire->end();app.session().synchronize();app.stop_desktop_motion();check(app.session().shutdown()==output::Status::Ok,"disconnect owned contribution release");
    unsigned down=0,up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard&&e.code==32)e.pressed?++down:++up;
    check(down==2&&up==2&&wire->starts==1&&!wire->reading&&!wire->opened,"one reader, held edge not repeated, final release");
}}
void elite_formal_app(){for(unsigned pid:{0x02e3u,0x0b00u})for(unsigned length:{29u,34u,46u,47u}){
    Clock clock;input::protocols::XboxGipUsbDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto wire=std::make_shared<Wire>();auto sink=std::make_shared<Sink>();app::ValidationApp app(registry,clock);app::ValidationRequest req;
    req.input_authorized=req.input_initialization_authorized=req.basic_controls=req.basic_desktop_authorized=true;
    req.mode=app::ValidationMode::Desktop;req.policy=app::SessionPolicy::BasicServe;
    req.user_profile=std::make_shared<config::ProfileDocument>(profile(11));auto c=candidate();c.device.identity.product_id=std::uint16_t(pid);
    check(app.start(req,[&]{return std::vector{app::InputEndpoint{1,wire,&clock,c,{}}};},[&]{return sink;})==output::Status::Ok,"Elite typed user Profile -> existing App -> injected Fake");
    std::vector<std::uint8_t> b(length);b[length==29?28:length==46?18:14]=length==29?2:1;put16(b,10,32767);
    for(unsigned i=0;i<=250;++i){wire->emit(packet(0x20,0,b),ms+4*i*ms,i+1);check(app.session().synchronize()==output::Status::Ok,"Elite continuous motion follows reports");}
    check(app.observation()->motion_statistics().net_x==200,"Elite held stick one second -> exact 200 counts");
    put16(b,10,0);wire->emit(packet(0x20,0,b),1005*ms,252);app.session().synchronize();
    check(app.observation()->motion_statistics().net_x==200,"Elite recenter stops motion without output re-clock");
    app.apply_user_profile(profile(0)); // removes the held paddle's old contribution
    app.apply_user_profile(profile(11));wire->emit(packet(0x20,0,b),1009*ms,253);app.session().synchronize();
    wire->end();app.session().synchronize();app.stop_desktop_motion();
    check(app.session().shutdown()==output::Status::Ok&&app.session().stats().final_release_delivered,"Elite profile/disconnect final release");
    unsigned down=0,up=0;for(const auto& d:sink->copy())for(const auto& e:d.frame.events)if(e.kind==core::EventKind::Keyboard&&e.code==32)e.pressed?++down:++up;
    check(down==2&&up==2&&wire->starts==1&&!wire->opened&&clock.empty(),"paddle edges not repeated; profile replacement and disconnect release once");
}
    Clock clock;input::protocols::XboxGipUsbDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto wire=std::make_shared<Wire>();app::ValidationApp app(registry,clock);app::ValidationRequest req;req.input_authorized=req.basic_controls=true;
    req.policy=app::SessionPolicy::BasicServe;req.user_profile=std::make_shared<config::ProfileDocument>(profile(11));
    auto c=candidate();c.device.identity.product_id=0x0b00;
    check(app.start(req,[&]{return std::vector{app::InputEndpoint{1,wire,&clock,c,{}}};},[]{return std::make_shared<Sink>();})==output::Status::Ok,"Elite Fake mode does not implicitly grant setup writes");
    std::vector<std::uint8_t> b(46);wire->emit(packet(0x20,0,b),ms,1);app.session().synchronize();
    check(wire->writes.empty()&&app.session().stats().failure==output::Status::Error,"real Serve boundary blocks unapproved input enable and fails stopped");
    check(app.session().shutdown()!=output::Status::Ok,"denied required input enable is not a successful Serve shutdown");
    const auto stats=app.session().stats();
    check(stats.runtime_decode_failures==1&&stats.runtime_protocol_work_failures==1&&
          stats.runtime_accepted==0&&stats.input_frames==0&&stats.core_frames<=1&&
          !stats.final_release_delivered,
          "denied setup publishes no device input; optional queued source withdrawal cannot make failed shutdown successful");
}
}
int main(){try{selection_and_state();startup();elite_wire();formal_app();elite_formal_app();std::cout<<"Microsoft GIP USB standard/Elite cohort Fixture; hardware/platform raw access NOT RUN\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
