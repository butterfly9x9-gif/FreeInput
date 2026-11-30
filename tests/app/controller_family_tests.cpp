#include "input/protocols/flydigi.h"
#include "input/protocols/gamesir.h"
#include "input/device_runtime.h"
#include "app/input_field_listing.h"
#include "hid_standard_roundtrip.h"
#include <deque>
#include <iostream>
#include <cmath>
using namespace mapper::input;
using mapper::app::test::hid_standard_roundtrip;
namespace {
void check(bool ok,const char* text){if(!ok)throw std::runtime_error(text);}
struct IO final:ProtocolIO {
    const ProtocolDriver& driver;unsigned model{19};bool v2{},game{},no_reply{},state_only{},denied{},old_firmware{},short_write{},timer_fail{};
    bool armed{},disconnected{},work_failed{};std::uint64_t now{1'000'000'000},deadline{};
    unsigned arms{},finishes{};std::deque<OwnedRawReport> replies;std::vector<std::vector<std::uint8_t>> writes;
    explicit IO(const ProtocolDriver& d):driver(d){}
    int get_feature(std::span<std::uint8_t>) override{return -1;}
    int send_feature(std::span<const std::uint8_t>) override{return -1;}
    int write(std::span<const std::uint8_t> b) override {
        check(driver.permits_input_lifecycle_write(b),"protocol escaped initialization allowlist");writes.emplace_back(b.begin(),b.end());
        if(short_write)return 1;if(no_reply)return int(b.size());
        std::vector<std::uint8_t> r(game?64:32);
        if(game){r[0]=0x43;r[1]=0xa1;r[2]=0xc8;}
        else if(v2) {
            r[0]=3;r[1]=0x5a;r[2]=0xa5;r[3]=b[3];
            if(b[3]==7){r[4]=1;}
            if(b[3]==1){r[6]=std::uint8_t(model);r[16]=old_firmware?0:0x72;r[17]=0x51;}
            if(b[3]==0x10)r[10]=denied?0:1;
            if(b[3]==0x1c)return int(b.size());
        } else {
            if(b[1]!=0xec)return int(b.size());
            r[0]=4;r[1]=0xff;r[3]=std::uint8_t(model);r[15]=0xec;
            if(state_only){r[1]=0xfe;r[3]=0;r[15]=0;}
        }
        if(armed)replies.push_back({r,now,1});return int(b.size());
    }
    UsbControlIO* usb_control_io() noexcept override{return nullptr;}
    UsbBulkIO* usb_bulk_io() noexcept override{return nullptr;}
    bool arm_reply_wait() override{check(!armed,"nested waiter");++arms;armed=true;return true;}
    ReportWaitStatus wait_report(OwnedRawReport& r,std::uint32_t timeout) override {
        check(armed,"unarmed read");if(replies.empty()){now+=timeout*1'000'000ull;return ReportWaitStatus::Timeout;}
        r=std::move(replies.front());replies.pop_front();return ReportWaitStatus::Report;
    }
    void finish_reply_wait() noexcept override{++finishes;armed=false;replies.clear();}
    void cancel_reply_wait() noexcept override{armed=false;replies.clear();}
    std::uint64_t monotonic_time_ns() const override{return now;}
    void delay_ms(std::uint32_t) override{throw std::runtime_error("no polling sleeps");}
    bool schedule_work_at(std::uint64_t at) override{deadline=at;return !timer_fail;}
    void cancel_scheduled_work() noexcept override{deadline=0;}
    bool notify_device_disconnected() noexcept override{disconnected=true;return true;}
    bool report_protocol_work_failure() noexcept override{work_failed=true;return true;}
};
ProtocolCandidate fly(bool v2=false,std::uint16_t pid=0) {
    ProtocolCandidate c;c.device.identity={std::uint16_t(v2?0x37d7:0x04b4),std::uint16_t(pid?pid:v2?0x2501:0x2412),1,0xffa0,1,2,Bus::Usb};
    c.device.hid.input_report_bytes=32;c.device.hid.output_report_bytes=32;
    c.physical_id="fixture-physical";c.device_class=SourceDeviceClass::Physical;c.device.locator.opaque="fixture";return c;
}
ProtocolCandidate game(bool tarantula=false,unsigned length=64) {
    auto c=fly();c.device.identity={0x3537,std::uint16_t(tarantula?0x103c:0x10b8),554,0xff00,1,0,Bus::Usb};
    c.device.hid.input_report_bytes=c.device.hid.output_report_bytes=std::uint16_t(length);return c;
}
std::vector<std::uint8_t> v1() {
    std::vector<std::uint8_t> r(32);r[0]=4;r[1]=0xfe;
    for(unsigned i:{17,19,21,22,23,24})r[i]=127;return r;
}
unsigned button(const UnifiedPhysicalInputFrame& f,const char* name) {
    for(const auto& a:f.hid_description->fields)if(a.editor_semantic && std::string_view(a.editor_semantic)==name)return a.control_index;
    throw std::runtime_error(std::string("missing button ")+name);
}
void old_models() {
    protocols::FlydigiDriver d;
    for(unsigned model:{19,20,21,22,23,24,26,28,29,80,81,84,85,91,105})for(auto pid:{0x2410,0x2411,0x2412}) {
        IO io(d);io.model=model;auto c=fly(false,std::uint16_t(pid));if(pid==0x2410)c.device.hid.output_report_bytes=8;auto p=d.create(c);
        check(p&&!p->declared_hid_description(),"shared VID cannot invent a model");check(p->initialize(io),"v1 identity initialization");
        check(io.arms==io.finishes && !io.armed,"waiter cleanup");
        auto r=v1();r[7]=0xff;r[8]=0x19;r[9]=0xf3;r[10]=0xff;r[26]=16;r[15]=1;
        UnifiedPhysicalInputFrame f;check(p->consume({r,io.now+4'000'000,1},f),"v1 decode");
        check(f.hats[0]==3 && f.buttons[11]&&f.buttons[14],"paddles and dpad independent");
        check(f.axes[0]==0&&f.axes[3]==0,"exact neutral");hid_standard_roundtrip(f);
        if(model==19) {
            check(f.buttons.size()==23 && !f.capabilities.gyro && f.axes[4]==0 && f.axes[5]==0,"Apex2 wheel not triggers, air mouse not SI");
            for(const auto name:{"C","Z","M5","M6","pair","return","LT_digital","RT_digital"})check(f.buttons[button(f,name)],"Apex2 extras independent");
            check(io.writes.size()==2 && io.writes[1][1]==0xe1,"Apex2 independent wheel request");
            r[23]=255;r[24]=0;r[10]=0;check(p->consume({r,io.now+8'000'000,2},f),"wheel move");
            check(f.axes[4]==32767 && f.axes[5]==-32768&&!f.buttons[button(f,"LT_digital")],"wheel cannot press trigger");
        }
        if(f.capabilities.gyro){check(f.sensor_samples.size()==1 && f.sensor_samples[0].timing==SensorTiming::ArrivalEstimated && !f.sensor_samples[0].raw_device_tick,"honest sensor timing");
            const auto first=f.sensor_samples[0].measurement_time;check(p->consume({r,io.now+22'000'000,3},f),"variable arrival");
            check(f.sensor_samples[0].measurement_time->timestamp_ns-first->timestamp_ns==18'000'000,"not fake fixed sensor cadence");}
        r.resize(20);check(!p->consume({r,io.now+30'000'000,4},f),"truncated v1 rejected");
        io.now+=4'000'000'000;p->on_scheduled_work(io);check(io.disconnected,"receiver silence disconnects rather than holding outputs");
        p->shutdown(io);check(!io.deadline,"timer cancelled");
    }
}
void new_models() {
    protocols::FlydigiDriver d;
    for(unsigned m:{128,129,133,134,130,149,150,152}) {
        auto c=fly(true,std::uint16_t(m==130?0x2401:m>=149?0x2502:0x2501));IO io(d);io.v2=true;io.model=m;
        auto p=d.create(c);check(p->initialize(io),"v2 initialize/status/acquire");
        std::vector<std::uint8_t> r(32);r[0]=3;r[1]=0x5a;r[2]=0xa5;r[3]=0xef;
        r[4]=0xff;r[5]=0x7f;r[6]=0;r[7]=0x80;r[14]=0xff;r[15]=9;r[16]=255;r[29]=0x10;r[18]=0x00;r[19]=0x10;
        UnifiedPhysicalInputFrame f;check(p->consume({r,io.now+1'000'000,1},f),"v2 input");
        check(f.axes[0]==32767 && f.axes[1]==32767 && f.axes[4]==32767,"signed sticks and trigger boundaries");
        check(f.buttons[button(f,"LM")]&&f.buttons[button(f,"RM")],"v2 top buttons");
        check(std::abs(f.accel[1]-9.80665f)<0.0001 && std::abs(f.gyro[0]-4.363323f)<0.001,"v2 sensor axis unit oracle");hid_standard_roundtrip(f);
        std::move(r.begin()+1,r.end(),r.begin());r.back()=0;check(p->consume({r,io.now+2'000'000,2},f),"unnumbered v2 input");
        r[2]=0x10;r[9]=0;check(p->is_auxiliary_report({r,io.now,3}),"status is not input");
        p->handle_auxiliary_report({r,io.now,3},io);check(io.disconnected,"revoked takeover stops stream");p->shutdown(io);
    }
}
void gamesir() {
    protocols::GameSirDriver d;
    for(bool tarantula:{false,true})for(unsigned length:{37,64}) {
        auto c=game(tarantula,length);IO io(d);io.game=true;auto p=d.create(c);check(p->initialize(io),"verified GameSir mode");
        std::vector<std::uint8_t> r(length);r[0]=0x43;r[1]=0xa1;r[2]=0xc8;
        r[3]=0xff;r[4]=0xff;r[5]=0xc2;r[6]=0x7f;r[7]=0x7f;r[8]=0xff;r[9]=0x80;r[15]=255;r[19]=0x20;r[23]=0x06;r[24]=0x40;
        UnifiedPhysicalInputFrame f;check(p->consume({r,2'000'000'000,1},f),"GameSir first real packet retained");
        check(f.buttons.size()==(tarantula?23:18)&&f.buttons[12]&&f.buttons[15],"model extras");
        check(f.axes[0]==32767&&f.axes[1]==32767&&f.axes[4]==32767&&f.hats[0]==3,"GameSir signed BE axes and hat");
        check(std::abs(f.gyro[0]-1.7453293f)<0.0001 && std::abs(f.accel[1]-9.80665f)<0.0001,"GameSir nominal unit oracle");hid_standard_roundtrip(f);
        r.erase(r.begin());check(p->consume({r,2'002'000'000,2},f),"A1 header without43");
        r.resize(27);check(!p->consume({r,2'003'000'000,3},f),"partial IMU not decoded");
        io.now=6'000'000'000;p->on_scheduled_work(io);check(io.disconnected,"GameSir silence releases outputs");
        p->shutdown(io);check(!io.deadline,"GameSir timer cleanup");
    }
}
void failures() {
    protocols::FlydigiDriver f;protocols::GameSirDriver g;
    for(auto bad:{0,1,2,3}) {auto c=fly();if(bad==0)c.device.identity.bus=Bus::Bluetooth;if(bad==1)c.device.identity.interface_number=0;if(bad==2)c.device.identity.usage_page=1;if(bad==3)c.device_class=SourceDeviceClass::Virtual;check(!f.matches(c),"exclude wrong endpoint");}
    auto c=game(true);c.device.identity.version=553;check(!g.matches(c),"Tarantula unsupported firmware gate");
    c=game();c.device.identity.usage_page=1;c.device.identity.usage=5;check(g.matches(c),"GameSir gamepad-labelled enhanced collection");
    c.device.hid.input_report_bytes=9;check(!g.matches(c),"do not hijack basic collection");
    for(unsigned failure=0;failure<5;++failure) {
        IO io(f);io.model=failure==0?255:19;io.no_reply=failure==1;io.short_write=failure==2;io.timer_fail=failure==3;
        auto c=fly();if(failure==0){c=fly(true);io.v2=true;}if(failure==4){c=fly(true);io.v2=true;io.model=128;io.denied=true;}
        auto p=f.create(c);check(!p->initialize(io),"fail closed initialization");p->shutdown(io);check(!io.armed&&!io.deadline,"failure cleanup");
    }
    IO io(g);io.no_reply=true;auto p=g.create(game());check(!p->initialize(io),"write success is not enhanced mode proof");
    std::array<std::uint8_t,12> forbidden{5,0x10};check(!f.permits_input_lifecycle_write(forbidden),"input permission cannot disable native HID pages");
    IO receiver(f);receiver.state_only=true;c=fly(false,0x2410);c.device.hid.output_report_bytes=8;
    auto generic=f.create(c);check(generic->initialize(receiver),"legacy receiver does not require a model reply");
    auto raw=v1();raw[7]=0xff;raw[10]=0x30;UnifiedPhysicalInputFrame decoded;
    check(generic->consume({raw,2'000'000'000,1},decoded),"generic legacy report");
    check(decoded.buttons.size()==23 && decoded.axes.size()==6 && !decoded.capabilities.gyro,"generic channels, no invented motion scale");
    check(decoded.buttons[button(decoded,"button_23")] && decoded.hid_description->fields[0].editor_semantic==std::string_view("button_1"),"generic numbered channels");
    hid_standard_roundtrip(decoded);generic->shutdown(receiver);
}
}
int main(int argc,char** argv){try{
    if(argc==2 && std::string_view(argv[1])=="--descriptors"){
        protocols::FlydigiDriver f;protocols::GameSirDriver g;
        for(unsigned model:{0,19,80,84,85,128,130,149,1000,1001}){
            const bool game_model=model>=1000;const ProtocolDriver& driver=game_model?static_cast<const ProtocolDriver&>(g):f;
            IO io(driver);io.model=model;io.v2=model>=128&&!game_model;io.game=game_model;io.state_only=model==0;
            const auto c=game_model?game(model==1001):fly(io.v2,std::uint16_t(model==130?0x2401:model==149?0x2502:0));
            auto p=driver.create(c);check(p->initialize(io),"descriptor init");
            for(const auto& row:mapper::app::input_field_rows(std::to_string(model),*p->declared_hid_description()))std::cout<<row<<'\n';
            p->shutdown(io);
        }return 0;
    }
    old_models();new_models();gamesir();failures();std::cout<<"Controller translation / standard HID fixture PASS; hardware NOT RUN\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
