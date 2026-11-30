#include "input/protocols/gamesir.h"
#include "input/protocols/translated_gamepad.h"
#include <atomic>

// Independent translation of the documented A1/C8 enhanced wire protocol.
// Provenance/altered-source notice: third_party/controller_protocols/README.md.
namespace mapper::input::protocols {
namespace {
std::span<const std::uint8_t> payload(std::span<const std::uint8_t> b) {
    if(b.size()>=3 && b[0]==0x43)b=b.subspan(1);
    if(b.size()<28 || b[0]!=0xa1 || b[1]!=0xc8)return {};
    return b.subspan(2);
}
class Device final:public ProtocolDevice {
    DeviceIdentity identity_;bool tarantula_,ready_{};unsigned output_bytes_;
    std::shared_ptr<const HidInputDescription> description_;
    translated::ArrivalClock clock_;
    std::atomic<std::uint64_t> last_input_{};
    std::uint64_t opened_{};
    std::string error_;
public:
    explicit Device(const DeviceCandidate& c):identity_(c.identity),tarantula_(c.identity.product_id==0x103c),output_bytes_(c.hid.output_report_bytes) {
        std::vector<const char*> names{"face_a","face_b","face_x","face_y","L1","R1","back","start","left_stick_click","right_stick_click","guide","capture","L4","R4","L5","R5"};
        if(tarantula_)for(const char* n:{"L6","R6","L7","R7","L8"})names.push_back(n);
        names.push_back("LT_digital");names.push_back("RT_digital");
        description_=translated::description(names,translated::axes,true,26);
    }
    std::shared_ptr<const HidInputDescription> declared_hid_description() const override{return description_;}
    DeviceCapabilities capabilities() const override{return {description_->buttons,6,1,true,true};}
    bool initialize(ProtocolIO& io) override {
        std::vector<std::uint8_t> mode(output_bytes_);mode[0]=0xa2;mode[1]=1;
        for(unsigned attempt=0;attempt<3;++attempt) {
            if(!io.arm_reply_wait())break;
            const bool sent=io.write(mode)==int(mode.size());
            const auto start=io.monotonic_time_ns();
            for(unsigned n=0;sent && n<256 && io.monotonic_time_ns()-start<250'000'000;++n) {
                OwnedRawReport r;const auto status=io.wait_report(r,250);
                if(status!=ReportWaitStatus::Report)break;
                if(!payload(r.bytes).empty()){ready_=true;break;}
            }
            io.finish_reply_wait();if(ready_){
                opened_=io.monotonic_time_ns();
                ready_=io.schedule_work_at(opened_+1'000'000'000);
                if(!ready_)error_="GAMESIR_MAINTENANCE_TIMER_UNAVAILABLE";
                return ready_;
            }
        }
        error_="GAMESIR_ENHANCED_REPORT_NOT_RECEIVED_CHECK_MODE_FIRMWARE_COLLECTION";return false;
    }
    bool consume(RawReport r,UnifiedPhysicalInputFrame& out) override {
        const auto b=payload(r.bytes);if(!ready_||b.empty())return false;
        UnifiedPhysicalInputFrame f;f.identity=identity_;f.capabilities=capabilities();f.valid=true;
        f.timestamp_ns=r.arrival_timestamp_ns;f.sequence=r.sequence;f.hid_description=description_;
        f.buttons={(b[0]&1)!=0,(b[0]&2)!=0,(b[0]&8)!=0,(b[0]&0x10)!=0,(b[0]&0x40)!=0,(b[0]&0x80)!=0,
            (b[1]&4)!=0,(b[1]&8)!=0,(b[1]&0x20)!=0,(b[1]&0x40)!=0,(b[1]&0x10)!=0,(b[1]&0x80)!=0,
            (b[2]&0x40)!=0,(b[2]&0x80)!=0};
        for(unsigned i=0;i<(tarantula_?7u:2u);++i)f.buttons.push_back(b[3]&(1u<<i));
        f.buttons.push_back(b[1]&1);f.buttons.push_back(b[1]&2);
        constexpr std::uint8_t hats[]{0,1,3,2,6,4,12,8,9};
        f.hats={std::uint8_t((b[2]&15)<9?hats[b[2]&15]:0)};
        f.axes={translated::be(b,4),translated::inverse(translated::be(b,6)),translated::be(b,8),translated::inverse(translated::be(b,10)),translated::trigger8(b[12]),translated::trigger8(b[13])};
        for(unsigned i=0;i<3;++i){f.gyro[i]=translated::be(b,20+i*2)*(0.017453292519943295f/16);f.accel[i]=translated::be(b,14+i*2)*(4*9.80665f/32768);}
        clock_.sample(f,r);
        if(!translated::publish(f,b.first(26)))return false;
        last_input_.store(r.arrival_timestamp_ns);out=std::move(f);return true;
    }
    void on_scheduled_work(ProtocolIO& io) override {
        if(!ready_)return;
        const auto now=io.monotonic_time_ns(),last=last_input_.load();
        if(now>(last?last:opened_)+3'000'000'000){io.notify_device_disconnected();return;}
        if(!io.schedule_work_at(now+1'000'000'000))io.report_protocol_work_failure();
    }
    void shutdown(ProtocolIO& io) noexcept override{io.cancel_scheduled_work();ready_=false;}
    std::string diagnostic_summary() const override{return error_.empty()?"gamesir_enhanced=verified imu_clock=ARRIVAL_ESTIMATED scale=UPSTREAM_NOMINAL":error_;}
};
}
bool GameSirDriver::matches(const ProtocolCandidate& c) const noexcept {
    const auto& i=c.device.identity;const auto& h=c.device.hid;
    // Select the enhanced collection itself. Never search globally for a
    // same-model output handle (two attached controllers must remain isolated).
    return c.source_kind==InputSourceKind::RawReport && c.device_class!=SourceDeviceClass::Virtual && i.bus==Bus::Usb &&
        i.vendor_id==0x3537 && (i.product_id==0x10b8 || (i.product_id==0x103c && i.version>553)) &&
        (i.usage_page>=0xff00 || (i.usage_page==1 && i.usage==5)) &&
        ((h.input_report_bytes==64 && h.output_report_bytes==64)||(h.input_report_bytes==37 && h.output_report_bytes==37));
}
bool GameSirDriver::permits_input_lifecycle_write(std::span<const std::uint8_t> b) const noexcept {
    return (b.size()==64||b.size()==37) && b[0]==0xa2 && b[1]==1 && std::all_of(b.begin()+2,b.end(),[](auto x){return x==0;});
}
std::unique_ptr<ProtocolDevice> GameSirDriver::create(const ProtocolCandidate& c) const {
    return matches(c)?std::make_unique<Device>(c.device):nullptr;
}
}
