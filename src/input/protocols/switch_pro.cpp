#include "input/protocols/switch_pro.h"
#include "input/hid_sensor_encoding.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>

// PORT_ADAPT: SDL 3.4.16 SDL_hidapi_switch.c SHA-256
// AC99F4EE9CBB68982CDBEF6D8C5966FE13739D42D771B50CD17B03DA5319A307.
// Shared Pro USB/BT and individual first-generation Joy-Con BT protocol.
// No combined-device SDL lifecycle or player-facing horizontal-mode remapping.
namespace mapper::input::protocols {
namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kGravity = 9.80665f;
constexpr std::uint8_t kProprietary = 0x80, kSubcommand = 0x01;
constexpr std::uint8_t kReply = 0x21, kProprietaryReply = 0x81, kFullInput = 0x30;
constexpr std::uint8_t kSpiRead = 0x10, kInputMode = 0x03, kImu = 0x40, kVibration = 0x48;

std::int16_t signed16(const std::uint8_t* p) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(p[0]) |
        (static_cast<std::uint16_t>(p[1]) << 8));
}
std::uint32_t milliseconds(std::uint64_t ns) { return static_cast<std::uint32_t>(ns/1'000'000ULL); }
// SDL 3.4.16 Switch HD rumble amplitudes. Both bands use the same
// quantization thresholds, with different wire packing.
using MotorBlock = std::array<std::uint8_t,4>;
constexpr MotorBlock neutral_motor{0,1,0x40,0x40};
MotorBlock motor_block(std::uint8_t low,std::uint8_t high) {
    static constexpr std::array<unsigned,101> threshold{
        0, 514, 775, 921, 1096, 1303, 1550, 1843, 2192, 2606,
        3100, 3686, 4383, 5213, 6199, 7372, 7698, 8039, 8395, 8767,
        9155, 9560, 9984, 10426, 10887, 11369, 11873, 12398, 12947, 13520,
        14119, 14744, 15067, 15397, 15734, 16079, 16431, 16790, 17158, 17534,
        17918, 18310, 18711, 19121, 19540, 19967, 20405, 20851, 21308, 21775,
        22251, 22739, 23236, 23745, 24265, 24797, 25340, 25894, 26462, 27041,
        27633, 28238, 28856, 29488, 30134, 30794, 31468, 32157, 32861, 33581,
        34316, 35068, 35836, 36620, 37422, 38242, 39079, 39935, 40809, 41703,
        42616, 43549, 44503, 45477, 46473, 47491, 48531, 49593, 50679, 51789,
        52923, 54082, 55266, 56476, 57713, 58977, 60268, 61588, 62936, 64315,
        65535};
    auto level=[](std::uint8_t v){return unsigned(std::lower_bound(threshold.begin(),threshold.end(),
        unsigned(v)*257u)-threshold.begin());};
    if(!low && !high)return neutral_motor;
    const unsigned l=level(low);
    return {0x74,std::uint8_t(2*level(high)),std::uint8_t(0x3d|((l&1)<<7)),std::uint8_t(0x40+l/2)};
}
bool valid_motor_report(Bus bus,std::span<const std::uint8_t> b) {
    if(b.size()!=(bus==Bus::Bluetooth ? 49u:64u) || b[0]!=0x10 || b[1]>15 ||
       !std::equal(b.begin()+2,b.begin()+6,b.begin()+6) ||
       !std::all_of(b.begin()+10,b.end(),[](auto v){return v==0;}))return false;
    return std::equal(neutral_motor.begin(),neutral_motor.end(),b.begin()+2) ||
        (b[2]==0x74 && !(b[3]&1) && b[3]<=200 && (b[4]&0x7f)==0x3d &&
         b[5]>=0x40 && 2*(b[5]-0x40)+(b[4]>>7)<=100);
}
struct AxisCalibration { int center{2048}, min{1433}, max{1433}, extent_min{-1003}, extent_max{1003}; };

// One logical declaration per physical Switch 1 member. Wire 0x30/0x31/0x3f
// are alternate encodings of the SAME held controls, so one logical Report ID
// prevents a mode switch from leaving a binding held on an obsolete ID.
// The actual wire ID is retained below as a vendor-defined diagnostic item.
std::shared_ptr<const HidInputDescription> switch_description(SwitchController controller) {
    auto d=std::make_shared<HidInputDescription>();
    d->origin=HidInputDescription::Origin::ProtocolLogical;
    d->semantic_extension_version=1;
    d->buttons=controller==SwitchController::Pro?12:11;
    d->axes=controller==SwitchController::Pro?6:2;
    d->hats=controller==SwitchController::JoyConRight?0:1;
    const std::uint16_t game=0;
    d->collections.push_back({1,5,UINT16_MAX,0,1});
    d->collections.push_back({0x20,0x76,UINT16_MAX,0,1});
    d->collections.push_back({0x20,0x73,UINT16_MAX,0,1});
    const auto add=[&](std::uint8_t report,std::uint16_t page,std::uint16_t usage,
                       std::uint16_t collection,HidFieldKind kind,unsigned bits,
                       std::int64_t min,std::int64_t max,std::uint32_t legacy=0) {
        HidInputField f{};f.address=HidFieldAddress::Logical;f.report_id=report;
        f.usage_page=page;f.usage=f.usage_min=f.usage_max=usage;
        f.link_collection=collection;f.kind=kind;f.bit_size=static_cast<std::uint8_t>(bits);
        f.logical_min=min;f.logical_max=max;f.control_index=legacy;f.variable=true;
        d->fields.push_back(f);
    };
    constexpr std::uint8_t logical_report=1;
    for(std::uint32_t i=0;i<d->buttons;++i)
        add(logical_report,9,static_cast<std::uint16_t>(i+1),game,HidFieldKind::Button,1,0,1,i);
    constexpr std::array<std::uint16_t,6> axis_usage{0x30,0x31,0x33,0x34,0x32,0x35};
    for(std::uint32_t i=0;i<d->axes;++i)
        add(logical_report,1,axis_usage[i],game,HidFieldKind::Axis,16,-32768,32767,i);
    constexpr const char* axes_names[]{"left_stick_x","left_stick_y","right_stick_x","right_stick_y","ZL_axis","ZR_axis"};
    for(auto& field:d->fields)if(field.kind==HidFieldKind::Axis){
        const auto index=field.control_index+(controller==SwitchController::JoyConRight ? 2u:0u);
        field.editor_semantic=axes_names[index];
    }
    if(d->hats) {
        add(logical_report,1,0x39,game,HidFieldKind::Hat,4,0,7);
        d->fields.back().has_null=true;
    }
    for(std::uint16_t i=0;i<3;++i) {
        add(logical_report,0x20,static_cast<std::uint16_t>(0x457+i),1,HidFieldKind::Unsupported,32,-2147483647,2147483647);
        d->fields.back().unit=0xF012;d->fields.back().unit_exponent=-6;d->fields.back().report_count=3;
        d->fields.back().physical_min=-2147483647;d->fields.back().physical_max=2147483647;
        d->fields.back().has_null=true;
    }
    for(std::uint16_t i=0;i<3;++i) {
        add(logical_report,0x20,static_cast<std::uint16_t>(0x453+i),2,HidFieldKind::Unsupported,32,-2147483647,2147483647);
        d->fields.back().unit=0xE011;d->fields.back().unit_exponent=-6;d->fields.back().report_count=3;
        d->fields.back().physical_min=-2147483647;d->fields.back().physical_max=2147483647;
        d->fields.back().has_null=true;
    }
    for(std::uint16_t i=0;i<6;++i) {
        add(logical_report,0xff00,static_cast<std::uint16_t>(0x100+i),i<3?1:2,
            HidFieldKind::Unsupported,32,-32768,32767);
        d->fields.back().report_count=3;
        d->fields.back().has_null=true;
    }
    add(logical_report,0xff00,1,game,HidFieldKind::Unsupported,16,0,255);
    d->fields.back().has_null=true;
    return d;
}

std::uint8_t hid_hat(std::uint8_t bits) {
    constexpr std::array<std::uint8_t,8> order{1,3,2,6,4,12,8,9};
    for(std::uint8_t i=0;i<8;++i)if(order[i]==bits)return i;
    return 8; // HID null state, including contradictory wire directions
}

class SwitchProDevice final : public ProtocolDevice {
public:
    SwitchProDevice(SwitchController controller=SwitchController::Pro,bool bluetooth=false,bool grip=false)
        :controller_(controller),bluetooth_(bluetooth),grip_(grip) {
        state_.capabilities = capabilities();
        state_.buttons.resize(capabilities().button_count);state_.axes.resize(capabilities().axis_count);state_.hats.resize(capabilities().hat_count);
        state_.hid_description=switch_description(controller_);
        for (auto& axis : stick_) axis = {};
        const float accel = kGravity / 4096.f, gyro = kPi / 180.f / 14.2842f;
        accel_scale_.fill(accel); gyro_scale_.fill(gyro);
    }
    std::shared_ptr<const HidInputDescription> declared_hid_description() const override {
        return state_.hid_description;
    }
    DeviceCapabilities capabilities() const override {
        DeviceCapabilities c{};
        c.button_count = controller_==SwitchController::Pro ? 12:11;
        c.axis_count=controller_==SwitchController::Pro ? 6:2;
        c.hat_count=controller_==SwitchController::JoyConRight ? 0:1;
        c.gyro = c.accel = c.battery = c.led = true;
        c.rumble=c.feedback_low_high=true;
        return c;
    }
    bool initialize(ProtocolIO& io) override {
        io_ = &io;
        // SDL's USB Pro path: device status, handshake/high-speed/handshake,
        // force USB, stick+IMU SPI calibration, vibration and full input mode.
        std::vector<std::uint8_t> status;
        if(bluetooth_){
            if(!subcommand(0x02,{},&status)||status.size()<18)return false;
            detect_compatible_side(status[17]);
            const unsigned expected=controller_==SwitchController::JoyConLeft ? 1:controller_==SwitchController::JoyConRight ? 2:3;
            // SDL also recognizes the licensed Pro type (6). It uses the same
            // Pro report/calibration path, not a new brand-specific protocol.
            if(status[17]!=expected && !(expected==3 && status[17]==6))return false;
        } else {
            if (!proprietary(0x01, true, &status) || status.size() < 10) return false;
            if(!grip_)detect_compatible_side(status[3]);
            if(grip_) {
                const auto expected=controller_==SwitchController::JoyConLeft ? 1:2;
                if(status[3]!=expected ||
                   std::all_of(status.begin()+4,status.begin()+10,[](auto b){return b==0;}))
                    {initialization_error_="JOYCON_GRIP_SLOT_EMPTY_OR_TYPE_IDENTITY_UNVERIFIED";return false;}
                std::copy_n(status.begin()+4,6,grip_mac_.begin());
            }
            if (!proprietary(0x02, true)) return false;
            // SDL BTrySetupUSB: some compatible controllers do not ACK high
            // speed or the second handshake. The first handshake and ForceUSB
            // remain mandatory; later calibration/mode ACKs still prove setup.
            proprietary(0x03, true);
            proprietary(0x02, true);
            if (!proprietary(0x04, false)) return false;
        }
        if (!load_sticks()) return false;
        if (!load_imu()) return false;
        const std::array<std::uint8_t, 1> on{1}, mode{kFullInput};
        if (!subcommand(kVibration, on) || !subcommand(kInputMode, mode)) return false;
        input_mode_ = kFullInput;
        // Record the ACKed device mode before another fallible request, so
        // failed IMU setup still restores simple mode through normal shutdown.
        if (!subcommand(kImu, on)) return false;
        // SDL sends ForceUSB again after report mode setup. Its wired idle
        // recovery is driven here by a one-shot deadline, never by an input
        // update loop or a second HID reader.
        if (!bluetooth_&&!proprietary(0x04, false)) return false;
        const auto started=io.monotonic_time_ns();
        last_input_ms_.store(milliseconds(started),std::memory_order_release);
        last_imu_reset_ms_=milliseconds(started);
        return io.schedule_work_at(started + (bluetooth_ ? 1'000'000'000ULL:grip_ ? 500'000'000ULL:100'000'000ULL));
    }
    bool consume(RawReport report, UnifiedPhysicalInputFrame& out) override {
        const auto b = report.bytes;
        if(!b.empty() && b[0]==0x3f)return consume_simple(report,out);
        // SDL FullControllerAndMcuState has the identical first 48 payload
        // bytes; the trailing NFC/IR data is not another controller sample.
        if (b.size() < 49 || (b[0] != kFullInput && b[0]!=0x31)) return false;
        auto next = state_;
        const auto right = b[3], middle = b[4], left = b[5];
        if(controller_==SwitchController::Pro){
        // These are SDL's numbered joystick button slots, not Mapping names.
        next.buttons[0] = (right & 0x04) != 0; next.buttons[1] = (right & 0x08) != 0;
        next.buttons[2] = (right & 0x01) != 0; next.buttons[3] = (right & 0x02) != 0;
        next.buttons[4] = (middle & 0x01) != 0; next.buttons[5] = (middle & 0x10) != 0;
        next.buttons[6] = (middle & 0x02) != 0; next.buttons[7] = (middle & 0x08) != 0;
        next.buttons[8] = (middle & 0x04) != 0; next.buttons[9] = (left & 0x40) != 0;
        next.buttons[10] = (right & 0x40) != 0; next.buttons[11] = (middle & 0x20) != 0;
        }
        std::uint8_t hat = 0;
        if (left & 0x02) hat |= 1; if (left & 0x04) hat |= 2;
        if (left & 0x01) hat |= 4; if (left & 0x08) hat |= 8;
        if(!next.hats.empty())next.hats[0] = hat;
        if(controller_==SwitchController::Pro){next.axes[4] = (left & 0x80) ? 32767 : -32768;next.axes[5] = (right & 0x80) ? 32767 : -32768;}
        std::array<std::int64_t,6> raw_axes{};
        const auto stick = [&](unsigned offset, unsigned which, unsigned axis, unsigned destination) {
            int raw = axis ? ((b[offset + 1] >> 4) | (b[offset + 2] << 4)) :
                             (b[offset] | ((b[offset + 1] & 15) << 8));
            raw_axes[destination]=raw;
            auto& cal = stick_[which * 2 + axis];
            raw -= cal.center;
            if (raw >= 0) {
                cal.extent_max = std::max(cal.extent_max, raw);
                return static_cast<std::int16_t>(static_cast<float>(raw) * 32767.f / cal.extent_max);
            }
            cal.extent_min = std::min(cal.extent_min, raw);
            return static_cast<std::int16_t>(static_cast<float>(raw) * -32768.f / cal.extent_min);
        };
        if(controller_==SwitchController::Pro){
            next.axes[0] = stick(6, 0, 0, 0); next.axes[1] = static_cast<std::int16_t>(~stick(6, 0, 1, 1));
            next.axes[2] = stick(9, 1, 0, 2); next.axes[3] = static_cast<std::int16_t>(~stick(9, 1, 1, 3));
            raw_axes[4]=(left&0x80)?1:0;raw_axes[5]=(right&0x80)?1:0;
        } else {
            const bool l=controller_==SwitchController::JoyConLeft;
            const auto bits=l ? left:right;
            for(unsigned i=0;i<4;++i)next.buttons[i]=(bits&(1u<<i))!=0;
            next.buttons[4]=(bits&0x20)!=0;next.buttons[5]=(bits&0x10)!=0; // SL, SR
            next.buttons[6]=(middle&(l ? 1:2))!=0;next.buttons[7]=(middle&(l ? 8:4))!=0;
            next.buttons[8]=(bits&0x40)!=0;next.buttons[9]=(bits&0x80)!=0;
            next.buttons[10]=(middle&(l ? 0x20:0x10))!=0;
            next.axes[0]=stick(l ? 6:9,l ? 0:1,0,0);
            next.axes[1]=static_cast<std::int16_t>(~stick(l ? 6:9,l ? 0:1,1,1));
        }
        next.sensor_samples.clear();
        std::array<std::array<std::int16_t,6>,3> sensor_raw{};
        const auto* first_imu = b.data() + 13;
        // SDL emits packet IMU slots 2, 1, 0 in chronological order. A zero
        // first acceleration slot indicates that the device supplied no IMU
        // batch; retain the last snapshot but publish no fictitious samples.
        if (signed16(first_imu) || signed16(first_imu + 2) ||
            signed16(first_imu + 4)) {
            has_sensor_data_.store(true,std::memory_order_release);
            imu_missing_.store(false,std::memory_order_release);
            const auto arrival = report.arrival_timestamp_ns;
            if (have_sensor_time_ && arrival < last_sample_timestamp_ns_) return false;
            // 0x30 provides three ordered samples, but no per-sample clock.
            // Host arrival is a report observation, not three physical sample
            // times. The consumer reconstructs its own motion timeline.
            imu_samples_ += 3;
            for (unsigned chronological = 0; chronological < 3; ++chronological) {
                const auto* imu = b.data() + 13 + (2 - chronological) * 12;
                const auto ax = signed16(imu), ay = signed16(imu + 2), az = signed16(imu + 4);
                const auto gx = signed16(imu + 6), gy = signed16(imu + 8), gz = signed16(imu + 10);
                sensor_raw[chronological]={gy,gz,gx,ay,az,ax};
                SensorSample sample;
                sample.timestamp_ns = arrival;
                sample.source_arrival_timestamp_ns = report.arrival_timestamp_ns;
                sample.gyro = {-gyro_scale_[1] * gy, gyro_scale_[2] * gz, -gyro_scale_[0] * gx};
                sample.accel = {-accel_scale_[1] * ay, accel_scale_[2] * az, -accel_scale_[0] * ax};
                if(controller_==SwitchController::JoyConRight){sample.gyro[0]=-sample.gyro[0];sample.gyro[1]=-sample.gyro[1];sample.accel[0]=-sample.accel[0];sample.accel[1]=-sample.accel[1];}
                next.sensor_samples.push_back(sample);
            }
            next.gyro = next.sensor_samples.back().gyro;
            next.accel = next.sensor_samples.back().accel;
            next.sensor_timestamp_ns = arrival;
            last_sample_timestamp_ns_ = arrival;
            have_sensor_time_ = true;
        } else if (has_sensor_data_.load(std::memory_order_acquire)) {
            // Recovery I/O belongs to scheduled work, never the report reader.
            imu_missing_.store(true,std::memory_order_release);
        }
        const int level = (b[2] & 0xe0) >> 4;
        next.battery.valid = true;
        next.battery.level = static_cast<float>(level) / 8.f;
        next.battery.power = (b[2] & 0x10) ?
            (level == 8 ? BatteryPowerState::Charged : BatteryPowerState::Charging) :
            BatteryPowerState::Discharging;
        next.timestamp_ns = report.arrival_timestamp_ns;
        next.sequence = report.sequence; next.valid = true;
        if(!publish_hid(next,b[0],raw_axes,hat,sensor_raw,true))return false;
        last_input_ms_.store(milliseconds(report.arrival_timestamp_ns), std::memory_order_release);
        simple_mode_.store(false,std::memory_order_release);
        state_ = std::move(next); out = state_;
        return true;
    }
    bool is_auxiliary_report(RawReport report) const noexcept override {
        return !report.bytes.empty() &&
               (report.bytes[0] == kReply || report.bytes[0] == kProprietaryReply);
    }
    bool handle_auxiliary_report(RawReport r,ProtocolIO& io) override {
        const auto b=r.bytes;
        if(grip_ && b.size()>=10 && b[0]==kProprietaryReply && b[1]==1) {
            const auto expected=controller_==SwitchController::JoyConLeft ? 1:2;
            if(b[3]!=expected || !std::equal(grip_mac_.begin(),grip_mac_.end(),b.begin()+4))
                return io.notify_device_disconnected();
        }
        return true;
    }
    void on_scheduled_work(ProtocolIO& io) override {
        const auto now = io.monotonic_time_ns();
        const auto now_ms=milliseconds(now);
        const auto idle_ms=now_ms-last_input_ms_.load(std::memory_order_acquire);
        if(bluetooth_ && !simple_mode_.load(std::memory_order_acquire) && idle_ms>=3000) {
            io.notify_device_disconnected();return;
        }
        if(grip_ && idle_ms>=500) {
            grip_silence_terminal_=true;io.notify_device_disconnected();return;
        }
        if(has_sensor_data_.load(std::memory_order_acquire) &&
           imu_missing_.load(std::memory_order_acquire) &&
           now_ms-last_imu_reset_ms_>=3000) {
            // SDL retries EnableIMU after valid samples disappear. This
            // request waits for an ACK on the existing report router.
            const std::array<std::uint8_t,1> enabled{1};
            if(!subcommand(kImu,enabled)) {io.report_protocol_work_failure();return;}
            last_imu_reset_ms_=now_ms;
        }
        if(motor_!=neutral_motor) {
            if(!write_motor(io,motor_) || !io.schedule_work_at(now+50'000'000ULL))io.report_protocol_work_failure();
            if(!bluetooth_ && !grip_ && idle_ms>=100 && !proprietary(0x04,false))io.report_protocol_work_failure();
            return;
        }
        if(bluetooth_) {
            // SDL UpdateDevice: enhanced Bluetooth silence is terminal after
            // three seconds. Simple reports are change-driven and may be idle.
            if(!io.schedule_work_at(now+1'000'000'000ULL))
                io.report_protocol_work_failure();
            return;
        }
        if(grip_) {
            if(!io.schedule_work_at(now+(500-idle_ms)*1'000'000ULL))
                io.report_protocol_work_failure();
            return;
        }
        if (idle_ms >= 100 && !proprietary(0x04, false)) {io.report_protocol_work_failure();return;}
        if (!io.schedule_work_at(now+(idle_ms>=100 ? 100:100-idle_ms)*1'000'000ULL))
            io.report_protocol_work_failure();
    }
    bool write_motor(ProtocolIO& io,const MotorBlock& block) {
        std::array<std::uint8_t,64> packet{};
        packet[0]=0x10;packet[1]=counter_++ & 15;
        std::copy(block.begin(),block.end(),packet.begin()+2);
        std::copy(block.begin(),block.end(),packet.begin()+6);
        const auto bytes=std::span<const std::uint8_t>(packet).first(bluetooth_ ? 49:64);
        return io.write(bytes)==static_cast<int>(bytes.size());
    }
    bool control(std::uint32_t command, std::span<const std::uint8_t> payload,
                 ProtocolIO& io) override {
        io_ = &io;
        if(command==2 && payload.size()==2) {
            const auto desired=motor_block(payload[0],payload[1]);
            if(!write_motor(io,desired))return false;
            const bool start_refresh=motor_==neutral_motor && desired!=neutral_motor;
            motor_=desired;
            return !start_refresh || io.schedule_work_at(io.monotonic_time_ns()+50'000'000ULL);
        }
        if (command == 1 && payload.size() == 1)
            return subcommand(0x30, payload); // SDL player lights
        return false;
    }
    void shutdown(ProtocolIO& io) noexcept override {
        io_ = &io;
        if(motor_!=neutral_motor) {
            motor_=neutral_motor;
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
            try {write_motor(io,motor_);} catch (...) {}
#else
            write_motor(io,motor_);
#endif
        }
        if (input_mode_ == kFullInput) {
            const std::array<std::uint8_t, 1> simple{0x3f};
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
            try { subcommand(kInputMode, simple); } catch (...) {}
#else
            // The embedded transport contract reports failure by return value.
            subcommand(kInputMode, simple);
#endif
        }
        input_mode_ = 0;
        io_ = nullptr;
    }
    std::string diagnostic_summary() const override {
        if(!initialization_error_.empty())return initialization_error_;
        char out[256]{};
        std::snprintf(out,sizeof(out),"kind=SWITCH_SENSOR_TIME timing=HOST_REPORT_ARRIVAL samples=%llu hardware_sample_clock=0 grip_slot=%s grip_silence_terminal=%u compatible_side_detected=%u",
            static_cast<unsigned long long>(imu_samples_),
            grip_ ? (controller_==SwitchController::JoyConLeft ? "LEFT":"RIGHT"):"NONE",
            unsigned(grip_silence_terminal_),unsigned(compatible_side_detected_));
        return out;
    }
private:
    bool publish_hid(UnifiedPhysicalInputFrame& next,std::uint8_t report_id,
                     const std::array<std::int64_t,6>& raw_axes,std::uint8_t hat_raw,
                     const std::array<std::array<std::int16_t,6>,3>& sensor_raw,
                     bool has_axis_raw) const {
        next.hid_report_fields.clear();next.hid_sensor_sample_times.clear();
        const auto& desc=*next.hid_description;
        next.hid_report_fields.reserve(desc.fields.size()+12);
        const auto emit=[&](std::uint32_t index,std::int64_t value,std::uint16_t ordinal=0,
                            std::optional<double> engineering={},
                            HidReportFieldValue::EngineeringUnit unit=HidReportFieldValue::EngineeringUnit::None,
                            std::optional<std::int64_t> before={}) {
            const auto& f=desc.fields[index];
            HidReportFieldValue item{};item.field_index=index;item.usage_page=f.usage_page;
            item.usage=f.usage;item.usage_min=f.usage_min;item.usage_max=f.usage_max;
            item.report_id=f.report_id;item.bit_size=f.bit_size;
            item.logical_min=f.logical_min;item.logical_max=f.logical_max;
            item.logical_value=value;item.relative=f.relative;item.variable=f.variable;
            item.has_null=f.has_null;item.sample_ordinal=ordinal;
            item.valid=value>=f.logical_min&&value<=f.logical_max;
            item.engineering_value=engineering;item.engineering_unit=unit;
            item.protocol_value_before_projection=before;
            next.hid_report_fields.push_back(item);
        };
        for(std::uint32_t index=0;index<desc.fields.size();++index) {
            const auto& f=desc.fields[index];
            if(f.kind==HidFieldKind::Button)emit(index,next.buttons[f.control_index]?1:0);
            else if(f.kind==HidFieldKind::Axis) {
                std::optional<std::int64_t> raw;
                if(has_axis_raw)raw=raw_axes[f.control_index];
                emit(index,next.axes[f.control_index],0,{},HidReportFieldValue::EngineeringUnit::None,raw);
            } else if(f.kind==HidFieldKind::Hat)
                emit(index,hid_hat(next.hats[0]),0,{},HidReportFieldValue::EngineeringUnit::None,hat_raw);
            else if(f.usage_page==0x20 || (f.usage_page==0xff00 && f.usage>=0x100))
                for(std::uint16_t ordinal=0;ordinal<f.report_count;++ordinal) {
                if(ordinal>=next.sensor_samples.size()) {
                    // A fixed HID report carries an explicit Null State for
                    // absent slots, never an invented or replayed IMU sample.
                    emit(index,f.logical_min-1,ordinal);
                    continue;
                }
                const auto& sample=next.sensor_samples[ordinal];
                const bool raw_count=f.usage_page==0xff00;
                const bool gyro=raw_count?f.usage<0x103:f.usage>=0x457;
                const unsigned axis=raw_count?(f.usage-0x100)%3:
                    gyro?f.usage-0x457:f.usage-0x453;
                const unsigned raw_offset=(gyro?0:3)+axis;
                if(raw_count)emit(index,sensor_raw[ordinal][raw_offset],ordinal);
                else {
                    const auto encoded=hid_sensor_micro_units(gyro?sample.gyro[axis]:sample.accel[axis]);
                    if(!encoded)return false;
                    emit(index,*encoded,ordinal);
                }
            }
            else if(f.usage_page==0xff00)emit(index,report_id);
        }
        for(const auto& sample:next.sensor_samples) {
            const auto ordinal=static_cast<std::uint16_t>(&sample-next.sensor_samples.data());
            for(const std::uint16_t collection:{std::uint16_t{1},std::uint16_t{2}})
                next.hid_sensor_sample_times.push_back({collection,ordinal,sample.timestamp_ns,
                    sample.source_arrival_timestamp_ns,sample.timing,sample.measurement_time});
        }
        return true;
    }
    bool consume_simple(RawReport report,UnifiedPhysicalInputFrame& out) {
        const auto b=report.bytes;
        if(b.size()<12)return false;
        auto next=state_;next.sensor_samples.clear();
        const auto a=b[1],m=b[2],h=b[3];
        if(controller_==SwitchController::Pro) {
            for(unsigned i=0;i<4;++i)next.buttons[i]=(a&(1u<<i))!=0;
            next.buttons[4]=(m&1)!=0;next.buttons[5]=(m&16)!=0;
            next.buttons[6]=(m&2)!=0;next.buttons[7]=(m&8)!=0;
            next.buttons[8]=(m&4)!=0;next.buttons[9]=(a&16)!=0;
            next.buttons[10]=(a&32)!=0;next.buttons[11]=(m&32)!=0;
            constexpr std::array<std::uint8_t,9> hats{1,3,2,6,4,12,8,9,0};
            next.hats[0]=hats[std::min<unsigned>(h,8)];
            next.axes[4]=(a&64)?32767:-32768;
            next.axes[5]=((a&128)||(m&128))?32767:-32768;
            // SDL ApplySimpleStickCalibration: unsigned center 0x8000,
            // independent expanding half-range extents, no full-mode SPI scale.
            for(unsigned i=0;i<4;++i) {
                const int raw=int(b[4+2*i]|(unsigned(b[5+2*i])<<8))-32768;
                auto& extent=simple_extents_[i];
                if(raw>=0){extent[1]=std::max(extent[1],raw);next.axes[i]=std::int16_t(float(raw)*32767.f/extent[1]);}
                else {extent[0]=std::min(extent[0],raw);next.axes[i]=std::int16_t(float(raw)*-32768.f/extent[0]);}
            }
        } else {
            // Preserve this library's physical/vertical channel numbers rather
            // than SDL's optional horizontal mini-gamepad remapping.
            const bool left=controller_==SwitchController::JoyConLeft;
            constexpr unsigned left_bits[]{1,2,3,0},right_bits[]{3,1,2,0};
            for(unsigned i=0;i<4;++i)next.buttons[i]=(a&(1u<<(left?left_bits[i]:right_bits[i])))!=0;
            next.buttons[4]=(a&(left?16:32))!=0;next.buttons[5]=(a&(left?32:16))!=0;
            next.buttons[6]=(m&(left?1:2))!=0;next.buttons[7]=(m&(left?4:8))!=0;
            next.buttons[8]=(m&64)!=0;next.buttons[9]=(m&128)!=0;
            next.buttons[10]=(m&(left?32:16))!=0;
            if(left)next.hats[0]=std::uint8_t(((a&4)?1:0)|((a&8)?2:0)|((a&2)?4:0)|((a&1)?8:0));
            // Simple single Joy-Con reports encode the stick as eight compass
            // positions. These are the upstream combined/vertical orientations.
            constexpr int dx[]{1,1,0,-1,-1,-1,0,1},dy[]{0,1,1,1,0,-1,-1,-1};
            int x=h<8?dx[h]:0,y=h<8?dy[h]:0;if(!left){x=-x;y=-y;}
            next.axes[0]=x<0?-32768:x>0?32767:0;next.axes[1]=y<0?-32768:y>0?32767:0;
        }
        next.timestamp_ns=report.arrival_timestamp_ns;next.sequence=report.sequence;next.valid=true;
        std::array<std::int64_t,6> raw_axes{};
        if(controller_==SwitchController::Pro) {
            for(unsigned i=0;i<4;++i)raw_axes[i]=b[4+2*i]|(std::uint16_t(b[5+2*i])<<8);
            raw_axes[4]=(a&64)?1:0;raw_axes[5]=((a&128)||(m&128))?1:0;
        } else {
            // The 0x3f mini-controller compass is the source of both
            // projected stick axes; retain that one exact byte on each item.
            raw_axes[0]=raw_axes[1]=h;
        }
        if(!publish_hid(next,0x3f,raw_axes,next.hats.empty()?0:next.hats[0],{},
                        true))return false;
        last_input_ms_.store(milliseconds(report.arrival_timestamp_ns),std::memory_order_release);
        simple_mode_.store(true,std::memory_order_release);
        state_=std::move(next);out=state_;return true;
    }
    void detect_compatible_side(unsigned type) {
        // SDL ReadJoyConControllerType / BReadDeviceInfo: compatible single
        // Joy-Cons may identify as Pro. Trust the actual status type, not a
        // guessed second stick or manufacturer identity. Explicit side IDs
        // still require their matching type in initialize().
        if(controller_!=SwitchController::Pro || (type!=1 && type!=2))return;
        controller_=type==1 ? SwitchController::JoyConLeft:SwitchController::JoyConRight;
        compatible_side_detected_=true;
        state_.capabilities=capabilities();state_.buttons.resize(capabilities().button_count);
        state_.axes.resize(capabilities().axis_count);state_.hats.resize(capabilities().hat_count);
        state_.hid_description=switch_description(controller_);
    }
    bool await(std::uint8_t report_id, std::uint8_t expected,
               std::span<const std::uint8_t> spi, std::vector<std::uint8_t>* out) {
        const auto deadline = io_->monotonic_time_ns() + 100'000'000ULL;
        for (;;) {
            const auto now = io_->monotonic_time_ns();
            if (now >= deadline) return false;
            const auto remaining = static_cast<std::uint32_t>(std::max<std::uint64_t>(1,
                (deadline - now + 999'999ULL) / 1'000'000ULL));
            OwnedRawReport report;
            const auto result = io_->wait_report(report, remaining);
            if (result == ReportWaitStatus::Timeout || result == ReportWaitStatus::Cancelled ||
                result == ReportWaitStatus::Disconnected || result == ReportWaitStatus::Overflow ||
                result == ReportWaitStatus::Busy) return false;
            const auto& b = report.bytes;
            if (report_id == kProprietaryReply) {
                if (b.size() >= 2 && b[0] == report_id && b[1] == expected) {
                    if (out) *out = b;
                    return true;
                }
            } else if (b.size() >= 16 && b[0] == kReply && b[14] == expected &&
                       (b[13] & 0x80) && (expected != kSpiRead ||
                       (b.size() >= 20 && spi.size() == 5 &&
                        std::equal(spi.begin(), spi.end(), b.begin() + 15)))) {
                if (out) *out = b;
                return true;
            }
        }
    }
    bool proprietary(std::uint8_t id, bool reply, std::vector<std::uint8_t>* out = nullptr) {
        std::array<std::uint8_t, 64> packet{};
        packet[0] = kProprietary; packet[1] = id;
        for (unsigned attempt = 0; attempt < 5; ++attempt) {
            if (reply && !io_->arm_reply_wait()) return false;
            const bool sent = io_->write(packet) == static_cast<int>(packet.size());
            const bool matched = sent && (!reply || await(kProprietaryReply, id, {}, out));
            if (reply) io_->finish_reply_wait();
            if (matched) return true;
        }
        return false;
    }
    bool subcommand(std::uint8_t id, std::span<const std::uint8_t> payload,
                    std::vector<std::uint8_t>* out = nullptr) {
        if (payload.size() > 38) return false;
        for (unsigned attempt = 0; attempt < 5; ++attempt) {
            std::array<std::uint8_t, 64> packet{};
            packet[0] = kSubcommand; packet[1] = counter_++ & 15;
            // SDL's neutral rumble packet in both motor slots.
            packet[2] = packet[6] = 0x00; packet[3] = packet[7] = 0x01;
            packet[4] = packet[8] = 0x40; packet[5] = packet[9] = 0x40;
            packet[10] = id;
            std::copy(payload.begin(), payload.end(), packet.begin() + 11);
            if (!io_->arm_reply_wait()) return false;
            const auto bytes=std::span<const std::uint8_t>(packet).first(bluetooth_ ? 49:64);
            const bool sent = io_->write(bytes) == static_cast<int>(bytes.size());
            const bool matched = sent && await(kReply, id,
                id == kSpiRead ? payload : std::span<const std::uint8_t>{}, out);
            io_->finish_reply_wait();
            if (matched) return true;
        }
        return false;
    }
    bool spi(std::uint32_t address, std::uint8_t length, std::vector<std::uint8_t>& data) {
        const std::array<std::uint8_t, 5> request{
            static_cast<std::uint8_t>(address), static_cast<std::uint8_t>(address >> 8),
            static_cast<std::uint8_t>(address >> 16), static_cast<std::uint8_t>(address >> 24), length};
        std::vector<std::uint8_t> reply;
        if (!subcommand(kSpiRead, request, &reply) || reply.size() < 20 + length) return false;
        data.assign(reply.begin() + 20, reply.begin() + 20 + length);
        return true;
    }
    bool load_sticks() {
        std::vector<std::uint8_t> user, factory;
        const bool have_user = spi(0x8010, 0x16, user);
        const bool user_left = have_user && user.size() >= 22 && user[0] == 0xb2 && user[1] == 0xa1;
        const bool user_right = have_user && user.size() >= 22 && user[11] == 0xb2 && user[12] == 0xa1;
        // SDL LoadStickCalibration: complete user data needs no factory read;
        // partial data must retain the calibrated side and fill only the other.
        if ((!user_left || !user_right) &&
            (!spi(0x603d, 0x12, factory) || factory.size() < 18)) return false;
        const auto unpack = [&](const std::uint8_t* p, unsigned which) {
            const auto word = [&](unsigned offset) {
                return static_cast<int>(p[offset] | ((p[offset + 1] & 15) << 8));
            };
            const auto word_y = [&](unsigned offset) {
                return static_cast<int>((p[offset] >> 4) | (p[offset + 1] << 4));
            };
            const int x0 = word(0), y0 = word_y(1);
            const int x1 = word(3), y1 = word_y(4);
            const int x2 = word(6), y2 = word_y(7);
            auto& x = stick_[which * 2], &y = stick_[which * 2 + 1];
            if (which == 0) { x.max = x0; y.max = y0; x.center = x1; y.center = y1; x.min = x2; y.min = y2; }
            else { x.center = x0; y.center = y0; x.min = x1; y.min = y1; x.max = x2; y.max = y2; }
        };
        unpack(user_left ? user.data() + 2 : factory.data(), 0);
        unpack(user_right ? user.data() + 13 : factory.data() + 9, 1);
        for (unsigned n=0;n<stick_.size();++n) {
            auto& axis=stick_[n];
            if((controller_==SwitchController::JoyConLeft&&n>=2)||(controller_==SwitchController::JoyConRight&&n<2)){axis={};continue;}
            if (axis.center == 0xfff) axis.center = 2048;
            if (axis.max == 0xfff) axis.max = static_cast<int>(axis.center * .7f);
            if (axis.min == 0xfff) axis.min = static_cast<int>(axis.center * .7f);
            axis.extent_min = -static_cast<int>(axis.min * .7f);
            axis.extent_max = static_cast<int>(axis.max * .7f);
            if (axis.extent_min == 0 || axis.extent_max == 0) return false;
        }
        return true;
    }
    bool load_imu() {
        std::vector<std::uint8_t> factory;
        // SDL LoadIMUCalibration uses nominal scales when SPI is unavailable.
        // This does not forgive invalid returned data or a later failed IMU ACK.
        if (!spi(0x6020, 0x18, factory)) return true;
        std::vector<std::uint8_t> user;
        const bool have_user = spi(0x8026, 0x14, user) && user.size() == 20 &&
            user[0] == 0xb2 && user[1] == 0xa1;
        for (unsigned axis = 0; axis < 3; ++axis) {
            const int ar = signed16(factory.data() + axis * 2);
            const int as = signed16(factory.data() + 6 + axis * 2);
            const int gr = signed16(factory.data() + 12 + axis * 2);
            const int gs = signed16(factory.data() + 18 + axis * 2);
            const int ua = have_user ? signed16(user.data() + 2 + axis * 2) : ar;
            const int ug = have_user ? signed16(user.data() + 14 + axis * 2) : gr;
            if (as == ua || gs == ug) return false;
            accel_scale_[axis] = 4.f / (as - ua) * kGravity;
            gyro_scale_[axis] = 936.f / (gs - ug) * kPi / 180.f;
        }
        return true;
    }
    MotorBlock motor_{neutral_motor};
    ProtocolIO* io_{};
    SwitchController controller_;
    bool bluetooth_{};
    bool grip_{},grip_silence_terminal_{};
    bool compatible_side_detected_{};
    std::array<std::uint8_t,6> grip_mac_{};
    std::uint8_t counter_{}, input_mode_{};
    UnifiedPhysicalInputFrame state_{};
    std::array<AxisCalibration, 4> stick_{};
    std::array<float, 3> accel_scale_{}, gyro_scale_{};
    std::uint64_t last_sample_timestamp_ns_{}; // source callback thread only
    bool have_sensor_time_{};
    std::uint64_t imu_samples_{};
    std::atomic<std::uint32_t> last_input_ms_{};
    std::uint32_t last_imu_reset_ms_{};
    std::atomic<bool> has_sensor_data_{},imu_missing_{};
    std::string initialization_error_;
    std::atomic<bool> simple_mode_{};
    std::array<std::array<int,2>,4> simple_extents_{{{-16384,16383},{-16384,16383},{-16384,16383},{-16384,16383}}};
};
}

bool SwitchProDriver::matches(const ProtocolCandidate& candidate) const noexcept {
    const auto& id = candidate.device.identity;
    // Pro HID collections can declare Joystick (0x04), not only Gamepad
    // (0x05). Usage describes the collection, not its Switch wire protocol.
    return candidate.source_kind==InputSourceKind::RawReport &&
           candidate.device_class!=SourceDeviceClass::Virtual &&
           id.vendor_id == 0x057e && id.product_id == 0x2009 &&
           id.bus == Bus::Usb && id.usage_page == 1 && (id.usage == 4 || id.usage == 5);
}
bool SwitchProDriver::permits_feedback_write(Bus bus,std::span<const std::uint8_t> bytes) const noexcept {
    return valid_motor_report(bus,bytes);
}
bool SwitchProDriver::permits_input_lifecycle_write(std::span<const std::uint8_t> b) const noexcept {
    if (b.size() != 64) return false;
    const auto zeros = [&](std::size_t from) {
        return std::all_of(b.begin() + from, b.end(), [](auto v) { return v == 0; });
    };
    if (b[0] == kProprietary)
        return b[1] >= 1 && b[1] <= 4 && zeros(2); // status/handshake/speed/ForceUSB
    if (b[0] != kSubcommand || b[1] > 15) return false;
    constexpr std::array<std::uint8_t, 8> neutral{0,1,0x40,0x40,0,1,0x40,0x40};
    if (!std::equal(neutral.begin(), neutral.end(), b.begin() + 2)) return false;
    if (b[10] == kSpiRead) {
        const std::uint32_t address = std::uint32_t(b[11]) | (std::uint32_t(b[12]) << 8) |
            (std::uint32_t(b[13]) << 16) | (std::uint32_t(b[14]) << 24);
        const bool read = (address == 0x8010 && b[15] == 0x16) ||
            (address == 0x603d && b[15] == 0x12) || (address == 0x6020 && b[15] == 0x18) ||
            (address == 0x8026 && b[15] == 0x14);
        return read && zeros(16); // no SPI write or arbitrary address
    }
    if (b[10] == kInputMode) return (b[11] == 0x30 || b[11] == 0x3f) && zeros(12);
    return (b[10] == kImu || b[10] == kVibration) && b[11] == 1 && zeros(12);
}
std::unique_ptr<ProtocolDevice> SwitchProDriver::create(const ProtocolCandidate& c) const {
    return matches(c) ? std::make_unique<SwitchProDevice>():nullptr;
}
std::string_view SwitchBluetoothDriver::id() const noexcept {
    return controller_==SwitchController::JoyConLeft ? "switch-joycon-left-bt":controller_==SwitchController::JoyConRight ? "switch-joycon-right-bt":"switch-pro-bt";
}
bool SwitchBluetoothDriver::matches(const ProtocolCandidate& c) const noexcept {
    const auto& i=c.device.identity;const auto pid=controller_==SwitchController::JoyConLeft ? 0x2006:controller_==SwitchController::JoyConRight ? 0x2007:0x2009;
    return c.source_kind==InputSourceKind::RawReport&&c.device_class!=SourceDeviceClass::Virtual&&i.vendor_id==0x057e&&i.product_id==pid&&i.bus==Bus::Bluetooth&&i.usage_page==1&&(i.usage==4||i.usage==5);
}
ProtocolDriver::PairRole SwitchBluetoothDriver::pair_role(const ProtocolCandidate& c) const noexcept {
    if(!matches(c))return PairRole::None;
    return controller_==SwitchController::JoyConLeft ? PairRole::JoyCon1Left :
           controller_==SwitchController::JoyConRight ? PairRole::JoyCon1Right : PairRole::None;
}
bool SwitchBluetoothDriver::permits_feedback_write(Bus bus,std::span<const std::uint8_t> bytes) const noexcept {
    return valid_motor_report(bus,bytes);
}
bool SwitchBluetoothDriver::permits_input_lifecycle_write(std::span<const std::uint8_t> b) const noexcept {
    if(b.size()!=49||b[0]!=1)return false;
    if(b[1]<=15&&b[10]==2){
        constexpr std::array<std::uint8_t,8> neutral{0,1,0x40,0x40,0,1,0x40,0x40};
        return std::equal(neutral.begin(),neutral.end(),b.begin()+2)&&std::all_of(b.begin()+11,b.end(),[](auto v){return v==0;});
    }
    std::array<std::uint8_t,64> padded{};std::copy(b.begin(),b.end(),padded.begin());
    return SwitchProDriver{}.permits_input_lifecycle_write(padded);
}
std::unique_ptr<ProtocolDevice> SwitchBluetoothDriver::create(const ProtocolCandidate& c) const {
    return matches(c) ? std::make_unique<SwitchProDevice>(controller_,true):nullptr;
}
bool SwitchGripDriver::matches(const ProtocolCandidate& c) const noexcept {
    const auto& i=c.device.identity;
    return c.source_kind==InputSourceKind::RawReport && c.device_class!=SourceDeviceClass::Virtual &&
        i.vendor_id==0x057e && i.product_id==0x200e && i.bus==Bus::Usb &&
        i.usage_page==1 && (i.usage==4 || i.usage==5) && i.interface_number<=1;
}
std::string_view SwitchGripDriver::subdevice_id(const ProtocolCandidate& c) const noexcept {
    if(!matches(c))return {};
    return c.device.identity.interface_number==1 ? "joycon-left":"joycon-right";
}
bool SwitchGripDriver::permits_feedback_write(Bus bus,std::span<const std::uint8_t> bytes) const noexcept {
    return valid_motor_report(bus,bytes);
}
bool SwitchGripDriver::permits_input_lifecycle_write(std::span<const std::uint8_t> b) const noexcept {
    return SwitchProDriver{}.permits_input_lifecycle_write(b);
}
std::unique_ptr<ProtocolDevice> SwitchGripDriver::create(const ProtocolCandidate& c) const {
    if(!matches(c))return {};
    return std::make_unique<SwitchProDevice>(c.device.identity.interface_number==1 ?
        SwitchController::JoyConLeft:SwitchController::JoyConRight,false,true);
}
}
