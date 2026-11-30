#include "input/protocols/flydigi.h"
#include "input/protocols/translated_gamepad.h"
#include <atomic>
#include <string>

// Independent protocol translation; SDL is a wire-format reference, not a
// dependency. Altered protocol recipe: see third_party/controller_protocols.
namespace mapper::input::protocols {
namespace {
constexpr float rad=0.017453292519943295f,g=9.80665f;
struct Model {const char* name;bool cz{},top{},circle{},imu{},apex2{},v2{};float accel{};std::array<float,3> gyro{};};
Model model(unsigned id) {
    switch(id) {
    case 19:return {"Apex_2",true,true,false,false,true};
    case 24:case 26:case 29:return {"Apex_3"};
    case 84:return {"Apex_4",false,false,false,true,false,false,g/800,{12750*rad/32767,12750*rad/32767,-3500*rad/32767}};
    case 20:case 21:case 23:return {"Vader_2",true};
    case 22:return {"Vader_2_Pro",true};
    case 28:return {"Vader_3",true};
    case 80:case 81:return {"Vader_3_Pro",true,false,false,true,false,false,g/256,{-72000*rad/32767,-72000*rad/32767,-1200*rad/32767}};
    case 85:case 91:case 105:return {"Vader_4_Pro",true,false,false,true,false,false,g/256,{-72000*rad/32767,-72000*rad/32767,-1200*rad/32767}};
    case 128:case 129:case 133:case 134:return {"Apex_5",false,true,false,true,false,true,g/4096,{2000*rad/32768,2000*rad/32768,2000*rad/32768}};
    case 130:return {"Vader_5_Pro",true,true,true,true,false,true,g/4096,{2000*rad/32768,2000*rad/32768,2000*rad/32768}};
    case 149:case 150:case 152:return {"Apex_6",false,true,false,true,false,true,g/4096,{2000*rad/32768,2000*rad/32768,2000*rad/32768}};
    default:return {};
    }
}
std::span<const std::uint8_t> payload(std::span<const std::uint8_t> b) {
    if(b.size()==32 && b[0]!=0x5a)b=b.subspan(1);
    return b.size()>=31 && b[0]==0x5a && b[1]==0xa5?b:std::span<const std::uint8_t>{};
}
class Device final:public ProtocolDevice {
    DeviceIdentity identity_;bool v2_;Model model_{};unsigned model_id_{},output_bytes_{};
    std::shared_ptr<const HidInputDescription> description_;
    translated::ArrivalClock clock_;std::atomic<std::uint64_t> last_input_{};
    std::uint64_t opened_{},heartbeat_{};bool initialized_{},acquired_{},generic_v1_{},saw_state_{};
    std::string error_;
    unsigned query_sent_{},query_reports_{};int query_status_{};
    std::string query_sample_;
    std::vector<std::uint8_t> command(unsigned cmd,bool acquire=true) const {
        if(!v2_) {std::vector<std::uint8_t> b(output_bytes_==8?8:12);b[0]=5;b[1]=std::uint8_t(cmd);if(cmd==0xe1)b[2]=1;return b;}
        std::vector<std::uint8_t> b(cmd==0x1c?32:cmd==0x10?4:6);
        b[0]=identity_.product_id==0x2501?3:0;b[1]=0x5a;b[2]=0xa5;b[3]=std::uint8_t(cmd);
        if(cmd==1)b[4]=2;
        if(cmd==0x1c){b[4]=23;b[5]=acquire?1:0;b[6]='F';b[7]='I';}
        return b;
    }
    bool send(ProtocolIO& io,unsigned cmd,bool acquire=true) {
        const auto b=command(cmd,acquire);return io.write(b)==int(b.size());
    }
    bool query(ProtocolIO& io,unsigned cmd,std::vector<std::uint8_t>& result) {
        if(!io.arm_reply_wait())return false;
        const bool sent=send(io,cmd);
        if(sent)++query_sent_;
        bool ok=false;
        // Bound both elapsed time and packet count: a busy receiver must not
        // turn an identity query into an unbounded initialization loop.
        const auto start=io.monotonic_time_ns();
        // A legacy receiver can stream valid input even when it rejects queries.
        // Observe the existing reader; write acceptance is not model evidence.
        for(unsigned n=0;n<256 && io.monotonic_time_ns()-start<150'000'000;++n) {
            OwnedRawReport r;const auto status=io.wait_report(r,150);
            query_status_=int(status);
            if(status!=ReportWaitStatus::Report)break;
            ++query_reports_;
            const auto b=std::span<const std::uint8_t>(r.bytes);
            if(!v2_ && b.size()==32 && b[0]==4 && b[1]==0xfe)saw_state_=true;
            if(query_sample_.empty() || (b.size()>1 && b[1]!=0xfe)){
                constexpr char hex[]="0123456789ABCDEF";query_sample_.clear();
                for(auto v:b){query_sample_+=hex[v>>4];query_sample_+=hex[v&15];}
            }
            if(!v2_ && b.size()==32 && b[0]==4 && b[1]!=0xfe && b[15]==0xec) {result.assign(b.begin(),b.end());ok=true;break;}
            const auto p=payload(b);
            if(v2_ && !p.empty() && p[2]==cmd){result.assign(p.begin(),p.end());ok=true;break;}
        }
        io.finish_reply_wait();return ok;
    }
    void declare() {
        if(generic_v1_){
            // The legacy wire format exposes these independent control channels.
            // Keep their identities generic: shared receivers cannot prove a
            // model, physical key labels, trigger domain or IMU scale.
            constexpr const char* names[]{"button_1","button_2","button_3","button_4","button_5","button_6","button_7","button_8","button_9","button_10","button_11","button_12","button_13","button_14","button_15","button_16","button_17","button_18","button_19","button_20","button_21","button_22","button_23"};
            constexpr const char* axes[]{"axis_1","axis_2","axis_3","axis_4","axis_5","axis_6"};
            description_=translated::description(names,axes,false,32);return;
        }
        std::vector<const char*> buttons{"face_a","face_b","face_x","face_y","L1","R1","back","start","left_stick_click","right_stick_click","guide","M1","M2","M3","M4"};
        if(model_.cz){buttons.push_back("C");buttons.push_back("Z");}
        if(model_.top){buttons.push_back(model_.apex2?"M5":"LM");buttons.push_back(model_.apex2?"M6":"RM");}
        if(model_.circle)buttons.push_back("circle_button");
        if(model_.apex2){buttons.push_back("pair");buttons.push_back("return");buttons.push_back("LT_digital");buttons.push_back("RT_digital");}
        std::vector<const char*> axes(std::begin(translated::axes),std::end(translated::axes));
        if(model_.apex2){axes[4]="wheel_x";axes[5]="wheel_y";}
        description_=translated::description(buttons,axes,model_.imu,32);
    }
public:
    explicit Device(const DeviceCandidate& c):identity_(c.identity),v2_(c.identity.vendor_id==0x37d7),output_bytes_(c.hid.output_report_bytes){}
    std::shared_ptr<const HidInputDescription> declared_hid_description() const override{return description_;}
    DeviceCapabilities capabilities() const override {
        if(!description_)return {};return {description_->buttons,description_->axes,1,model_.imu,model_.imu};
    }
    bool initialize(ProtocolIO& io) override {
        std::vector<std::uint8_t> reply;
        if(v2_) {
            if(!query(io,7,reply)||!query(io,1,reply)){error_="FLYDIGI_INFO_NO_REPLY";return false;}
            const auto fw=(unsigned(reply[15])<<8)|reply[16];
            if((identity_.product_id==0x2501 && fw<0x7031)||(identity_.product_id==0x2401 && fw<0x7141)) {error_="FLYDIGI_FIRMWARE_TOO_OLD";return false;}
            model_id_=reply[5];
        } else {
            for(unsigned attempt=0;attempt<(identity_.product_id==0x2410?2u:20u) && reply.empty();++attempt)query(io,0xec,reply);
            if(reply.empty()){
                if(saw_state_){
                    generic_v1_=true;
                }else {error_="FLYDIGI_MODEL_NO_REPLY sent="+std::to_string(query_sent_)+" reports="+std::to_string(query_reports_)+" wait_status="+std::to_string(query_status_)+" sample="+query_sample_;return false;}
            }else {
                model_id_=reply[3];
            }
        }
        model_=model(model_id_);
        if(!v2_ && (!model_.name || generic_v1_)){
            generic_v1_=true;model_={"Legacy_generic",true,true,false,false,true};
        }
        if(!model_.name||model_.v2!=v2_){error_="FLYDIGI_UNKNOWN_MODEL_"+std::to_string(model_id_);return false;}
        if(v2_) {
            if(!query(io,0x10,reply)||reply[9]!=1){error_="FLYDIGI_THIRD_PARTY_ACCESS_DISABLED";return false;}
            if(!send(io,0x1c)){error_="FLYDIGI_ACQUIRE_FAILED";return false;}acquired_=true;
        }
        // Apex 2's 23/24 are the wheel, NOT analog triggers. Request the
        // documented independent wheel stream; never rewrite a stored profile.
        if(model_.apex2 && !send(io,0xe1) && !generic_v1_){error_="FLYDIGI_WHEEL_SPLIT_FAILED";return false;}
        declare();opened_=io.monotonic_time_ns();heartbeat_=opened_;
        initialized_=io.schedule_work_at(opened_+1'000'000'000);
        if(!initialized_)error_="FLYDIGI_MAINTENANCE_TIMER_UNAVAILABLE";
        return initialized_;
    }
    bool is_auxiliary_report(RawReport r) const noexcept override {
        if(!v2_)return r.bytes.size()==32 && r.bytes[0]==4 && r.bytes[1]!=0xfe;
        const auto p=payload(r.bytes);return !p.empty() && p[2]!=0xef;
    }
    bool handle_auxiliary_report(RawReport r,ProtocolIO& io) override {
        if(!v2_) {
            if(!generic_v1_ && r.bytes[15]==0xec && r.bytes[3]!=model_id_){io.notify_device_disconnected();return false;}
            return true;
        }
        const auto p=payload(r.bytes);
        if(p.empty())return false;
        if(p[2]==0x10 && p[9]!=1){io.notify_device_disconnected();return false;}
        if(p[2]==1 && p[5]!=model_id_){io.notify_device_disconnected();return false;}
        if(p[2]==0x11)return send(io,0x10);
        return true;
    }
    bool consume(RawReport r,UnifiedPhysicalInputFrame& out) override {
        if(!initialized_ || r.bytes.size()!=32)return false;
        const auto raw=r.bytes;auto b=v2_?payload(raw):raw;
        if(b.empty() || (v2_?b[2]!=0xef:(b[0]!=4 || b[1]!=0xfe)))return false;
        UnifiedPhysicalInputFrame f;f.identity=identity_;f.capabilities=capabilities();f.valid=true;
        f.timestamp_ns=r.arrival_timestamp_ns;f.sequence=r.sequence;f.hid_description=description_;
        const unsigned a=v2_?11:9,c=v2_?12:10,e=v2_?13:7,h=v2_?14:8;
        f.buttons={(b[a]&0x10)!=0,(b[a]&0x20)!=0,(b[a]&0x80)!=0,(b[c]&1)!=0,
            (b[c]&4)!=0,(b[c]&8)!=0,(b[a]&0x40)!=0,(b[c]&2)!=0,(b[c]&0x40)!=0,(b[c]&0x80)!=0,
            (b[h]&8)!=0,(b[e]&4)!=0,(b[e]&8)!=0,(b[e]&0x10)!=0,(b[e]&0x20)!=0};
        if(model_.cz){f.buttons.push_back(b[e]&1);f.buttons.push_back(b[e]&2);}
        if(model_.top){f.buttons.push_back(b[e]&0x40);f.buttons.push_back(b[e]&0x80);}
        if(model_.circle)f.buttons.push_back(b[h]&1);
        if(model_.apex2){f.buttons.push_back(b[h]&1);f.buttons.push_back(b[h]&0x10);f.buttons.push_back(b[c]&0x10);f.buttons.push_back(b[c]&0x20);}
        f.hats={std::uint8_t(b[a]&15)};
        if(v2_)f.axes={translated::le(b,3),translated::inverse(translated::le(b,5)),translated::le(b,7),translated::inverse(translated::le(b,9)),translated::trigger8(b[15]),translated::trigger8(b[16])};
        else f.axes={translated::stick8(b[17]),translated::stick8(b[19]),translated::stick8(b[21]),translated::stick8(b[22]),
            model_.apex2?translated::stick8(b[23]):translated::trigger8(b[23]),model_.apex2?translated::stick8(b[24]):translated::trigger8(b[24])};
        if(model_.imu) {
            if(v2_) {
                f.gyro={translated::le(b,17)*model_.gyro[0],translated::le(b,21)*model_.gyro[1],-translated::le(b,19)*model_.gyro[2]};
                f.accel={translated::le(b,23)*model_.accel,translated::le(b,27)*model_.accel,-translated::le(b,25)*model_.accel};
            } else {
                const auto yaw=static_cast<std::int16_t>(b[18]|(unsigned(b[20])<<8));
                f.gyro={translated::le(b,26)*model_.gyro[0],yaw*model_.gyro[1],translated::le(b,29)*model_.gyro[2]};
                f.accel={-translated::le(b,11)*model_.accel,translated::le(b,15)*model_.accel,translated::le(b,13)*model_.accel};
            }
            clock_.sample(f,r);
        }
        if(!translated::publish(f,raw))return false;
        last_input_.store(r.arrival_timestamp_ns);out=std::move(f);return true;
    }
    void on_scheduled_work(ProtocolIO& io) override {
        if(!initialized_)return;const auto now=io.monotonic_time_ns();
        const auto last=last_input_.load();
        if(now>(last?last:opened_)+3'000'000'000) {io.notify_device_disconnected();return;}
        // Maintenance is not sampling. No injected frames or invented IMU ticks.
        if(now-heartbeat_>=20'000'000'000) {
            if(!(v2_?(send(io,0x1c)&&send(io,1)&&send(io,0x10)):send(io,0xec))) {io.report_protocol_work_failure();return;}
            heartbeat_=now;
        }
        if(!io.schedule_work_at(now+1'000'000'000))io.report_protocol_work_failure();
    }
    void shutdown(ProtocolIO& io) noexcept override {
        io.cancel_scheduled_work();initialized_=false;
        // Protocol ownership expires when heartbeat stops; no release command
        // that could revoke another application's shared takeover is sent.
        acquired_=false;
    }
    std::string diagnostic_summary() const override {
        return error_.empty()?std::string("flydigi_model=")+(model_.name?model_.name:"unknown")+" model_source="+(generic_v1_?"GENERIC_WIRE_CHANNELS":"DEVICE_REPLY")+" imu="+(model_.imu?"SI_ARRIVAL_ESTIMATED":"UNVERIFIED_RAW_ONLY"):error_;
    }
};
}
bool FlydigiDriver::matches(const ProtocolCandidate& c) const noexcept {
    const auto& i=c.device.identity;
    if(c.source_kind!=InputSourceKind::RawReport || c.device_class==SourceDeviceClass::Virtual || i.bus!=Bus::Usb)return false;
    // 2410: first-generation receiver; observed locally, model response required.
    // Model query still gates initialization; the VID/PID alone is not identity.
    if(i.vendor_id==0x04b4)return (i.product_id==0x2410||i.product_id==0x2411||i.product_id==0x2412) && i.interface_number==2 && i.usage_page>=0xff00 && c.device.hid.input_report_bytes==32;
    return i.vendor_id==0x37d7 && (i.product_id==0x2501||i.product_id==0x2502||i.product_id==0x2401) &&
        (i.usage_page>=0xff00 || (i.usage_page==1 && i.usage==5)) && c.device.hid.input_report_bytes==32;
}
bool FlydigiDriver::permits_input_lifecycle_write(std::span<const std::uint8_t> b) const noexcept {
    if((b.size()==8||b.size()==12) && b[0]==5 && (b[1]==0xec||b[1]==0xe1))
        return b[2]==(b[1]==0xe1?1:0) && std::all_of(b.begin()+3,b.end(),[](auto x){return x==0;});
    if(b.size()<4 || (b[0]!=0 && b[0]!=3)||b[1]!=0x5a||b[2]!=0xa5)return false;
    if(b[3]==0x10)return b.size()==4;
    if(b[3]==1||b[3]==7)return b.size()==6 && b[4]==(b[3]==1?2:0) && b[5]==0;
    return b.size()==32 && b[3]==0x1c && b[4]==23 && b[5]==1 && b[6]=='F' && b[7]=='I' &&
        std::all_of(b.begin()+8,b.end(),[](auto x){return x==0;});
}
std::unique_ptr<ProtocolDevice> FlydigiDriver::create(const ProtocolCandidate& c) const {
    return matches(c)?std::make_unique<Device>(c.device):nullptr;
}
}
