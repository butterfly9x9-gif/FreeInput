/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
// Altered portable adaptation of the pinned SDL PS5 input protocol, not SDL Runtime.
#include "input/protocols/ps5_dse.h"
#include "input/protocols/report_bytes.h"
#include "input/sdl_devices.h"
#include "input/protocols/sensor_measurement_clock.h"
#include "input/hid_sensor_encoding.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <atomic>
#include <cstdio>
#include <sstream>

// PORT_ADAPT from SDL 3.4.16 SDL_hidapi_ps5.c, source SHA-256
// C535231BF9EC785E4E7DC1805C5D989D534CA5B9A3F47B1FE354B224FAF22A16.
// This product module has no SDL runtime, private ABI, joystick or event glue.
namespace mapper::input::protocols {
namespace {
constexpr std::uint8_t kState = 0x01, kCalibration = 0x05;
constexpr float kGyroScale = 1024.f, kAccelScale = 8192.f;
constexpr float kGravity = 9.80665f, kPi = 3.14159265358979323846f;
// Sony's hid-playstation DualSense touchpad dimensions are 1920 x 1080;
// integer contact coordinates therefore run through width/height minus one.
constexpr unsigned kTouchXMax=1919, kTouchYMax=1079;
constexpr std::uint64_t kBluetoothIdleNs=500'000'000ULL;
std::array<std::uint8_t,78> bluetooth_packet(bool tickle=false) {
    std::array<std::uint8_t,78> p{};p[0]=0x31;p[1]=tickle ? 2:0;
    if(!tickle){p[2]=0x10;const std::array<std::uint8_t,1> hdr{0xa2};
        const auto crc=wire::crc32(std::span{p}.first(74),wire::crc32(hdr));
        for(unsigned i=0;i<4;++i)p[74+i]=std::uint8_t(crc>>(8*i));}
    return p;
}
bool bluetooth_state(std::span<const std::uint8_t> b) {
    if(b.size()!=78||b[0]!=0x31)return false;
    const std::array<std::uint8_t,1> hdr{0xa1};
    return wire::u32(b.data()+74)==wire::crc32(b.first(74),wire::crc32(hdr));
}

std::int16_t i16(std::span<const std::uint8_t> b, std::size_t n) {
    return wire::i16(b.data()+n);
}
std::uint32_t u32(std::span<const std::uint8_t> b, std::size_t n) {
    return wire::u32(b.data()+n);
}

// Logical HID declaration for the private PS5 report, not an assertion that
// the wire carries this descriptor. The collection/usage identities follow
// USB HID Usage Tables; calibration stays in the protocol implementation.
std::shared_ptr<const HidInputDescription> dse_description(bool edge, bool bluetooth) {
    auto description=std::make_shared<HidInputDescription>();
    description->origin=HidInputDescription::Origin::ProtocolLogical;
    description->semantic_extension_version=1;
    description->collections.reserve(6);
    description->fields.reserve(edge?44:40);
    description->buttons=edge?17:13;description->axes=6;description->hats=1;
    const std::uint8_t report_id=bluetooth?0x31:0x01;
    auto collection=[&](std::uint16_t page,std::uint16_t usage,std::uint16_t parent,
                        std::uint16_t instance,std::uint8_t type){
        description->collections.push_back({page,usage,parent,instance,type});
        return static_cast<std::uint16_t>(description->collections.size()-1);
    };
    const auto gamepad=collection(0x01,0x05,UINT16_MAX,0,1);
    const auto gyro=collection(0x20,0x76,UINT16_MAX,0,1);
    const auto accel=collection(0x20,0x73,UINT16_MAX,0,1);
    const auto pad=collection(0x0d,0x05,UINT16_MAX,0,1);
    const auto finger0=collection(0x0d,0x22,pad,0,2);
    const auto finger1=collection(0x0d,0x22,pad,1,2);
    const auto add=[&](std::uint16_t page,std::uint16_t usage,std::uint16_t parent,
                       HidFieldKind kind,std::uint8_t bits,std::int64_t min,std::int64_t max,
                       std::uint32_t legacy=0){
        HidInputField f{};f.usage_page=page;f.usage=usage;f.usage_min=usage;f.usage_max=usage;
        f.report_id=report_id;f.bit_size=bits;f.logical_min=min;f.logical_max=max;
        f.link_collection=parent;f.kind=kind;f.control_index=legacy;f.variable=true;
        f.address=HidFieldAddress::Logical;description->fields.push_back(f);
    };
    for(std::uint32_t i=0;i<description->buttons;++i)
        add(0x09,static_cast<std::uint16_t>(i+1),gamepad,HidFieldKind::Button,1,0,1,i);
    constexpr std::array<std::uint16_t,6> axes{0x30,0x31,0x33,0x34,0x32,0x35};
    for(std::uint32_t i=0;i<axes.size();++i)
        add(0x01,axes[i],gamepad,HidFieldKind::Axis,8,0,255,i);
    add(0x01,0x39,gamepad,HidFieldKind::Hat,4,0,7);
    description->fields.back().has_null=true; // wire 8 means neutral
    for(std::uint16_t i=0;i<3;++i) {
        add(0x20,static_cast<std::uint16_t>(0x457+i),gyro,HidFieldKind::Unsupported,32,
            -2147483647,2147483647);
        description->fields.back().unit=0xF012; // radians/second
        description->fields.back().unit_exponent=-6;
        description->fields.back().physical_min=-2147483647;
        description->fields.back().physical_max=2147483647;
    }
    for(std::uint16_t i=0;i<3;++i) {
        add(0x20,static_cast<std::uint16_t>(0x453+i),accel,HidFieldKind::Unsupported,32,
            -2147483647,2147483647);
        description->fields.back().unit=0xE011; // centimetres/second²; micro m/s² payload
        description->fields.back().unit_exponent=-4;
        description->fields.back().physical_min=-2147483647;
        description->fields.back().physical_max=2147483647;
    }
    for(const auto finger:{finger0,finger1}) {
        add(0x0d,0x42,finger,HidFieldKind::Button,1,0,1); // Tip Switch
        add(0x0d,0x51,finger,HidFieldKind::Unsupported,7,0,127); // contact ID
        // SDL's 1920/1070 divisors are a normalized presentation choice,
        // not the native logical bounds. Keep the full Sony touch surface;
        // out-of-range 12-bit wire values remain explicit HID nulls.
        add(0x01,0x30,finger,HidFieldKind::Axis,12,0,kTouchXMax);
        description->fields.back().has_null=true;
        add(0x01,0x31,finger,HidFieldKind::Axis,12,0,kTouchYMax);
        description->fields.back().has_null=true;
    }
    // Lossless protocol counts are not standard physical measurements.
    // Keep them explicitly vendor-defined alongside calibrated HID sensors.
    for(std::uint16_t i=0;i<3;++i)
        add(0xff00,static_cast<std::uint16_t>(0x100+i),gyro,HidFieldKind::Unsupported,16,-32768,32767);
    for(std::uint16_t i=0;i<3;++i)
        add(0xff00,static_cast<std::uint16_t>(0x103+i),accel,HidFieldKind::Unsupported,16,-32768,32767);
    return description;
}

class Ps5DseDevice final : public ProtocolDevice {
public:
    explicit Ps5DseDevice(bool edge=true,bool bluetooth=false):edge_(edge),bluetooth_(bluetooth) {
        state_.capabilities = capabilities();
        state_.buttons.resize(edge_ ? 17:13); state_.axes.resize(6);
        state_.hats.resize(1); state_.touch.resize(2);
        state_.hid_description=dse_description(edge_,bluetooth_);
    }
    DeviceCapabilities capabilities() const override {
        DeviceCapabilities c{};
        c.button_count = edge_ ? 17:13; c.axis_count = 6; c.hat_count = 1;
        c.gyro = c.accel = c.battery = c.led = true;
        c.rumble = true; // ordinary two-motor control on selected USB/BT transport
        c.feedback_low_high = true;
        c.touch_contacts = 2;
        return c;
    }
    std::shared_ptr<const HidInputDescription> declared_hid_description() const override {
        return state_.hid_description;
    }
    bool initialize(ProtocolIO& io) override {
        int wrote=-999;unsigned reports{},timeouts{};std::size_t length{};int id=-1,header1=-1;
        bool crc_checked{},crc_valid{};std::uint32_t received{},expected{};const char* wait_status="NOT_CALLED";
        const auto fail=[&](const char* stage){
            std::snprintf(diagnostic_.data(),diagnostic_.size(),
                "PS5_BT_INIT stage=%s feature05_result=%d calibration_applied=%d activation_size=78 write_result=%d"
                " reports_examined=%u timeouts=%u wait_status=%s report_length=%zu report_id=%d header1=%d"
                " crc_checked=%d crc_valid=%d crc_received=0x%x crc_expected=0x%x not_called_sentinel=-999",
                stage,calibration_count_,int(calibrated_),wrote,reports,timeouts,wait_status,length,id,header1,
                int(crc_checked),int(crc_valid),received,expected);
            return false;
        };
        if(!load_calibration(io))return false;
        if(!bluetooth_)return true;
        // SDL SetEnhancedMode -> UpdateEffects(0): zero effect fields, no rumble/LED.
        // Confirm the mode using the existing sole-reader waiter, not a fake ACK.
        if(!io.arm_reply_wait())return fail("ARM_REPORT_WAIT");
        const auto packet=bluetooth_packet();
        wrote=io.write(packet);
        if(wrote!=int(packet.size())){io.finish_reply_wait();return fail("WRITE_ACTIVATION");}
        const auto start=io.monotonic_time_ns();bool confirmed{};const char* reason="NO_ENHANCED_REPORT";
        for(unsigned packets=0;packets<4096&&timeouts<20;++packets){
            const auto now=io.monotonic_time_ns();if(now<start||now-start>=1'000'000'000ULL){reason=now<start?"CLOCK_BACKWARDS":"CONFIRMATION_TIMEOUT";break;}
            const auto remaining=std::uint32_t((1'000'000'000ULL-(now-start)+999'999)/1'000'000);
            OwnedRawReport r;const auto status=io.wait_report(r,std::min<std::uint32_t>(remaining,50u));
            switch(status){case ReportWaitStatus::Report:wait_status="REPORT";break;case ReportWaitStatus::Timeout:wait_status="TIMEOUT";break;case ReportWaitStatus::Cancelled:wait_status="CANCELLED";break;case ReportWaitStatus::Disconnected:wait_status="DISCONNECTED";break;case ReportWaitStatus::Overflow:wait_status="OVERFLOW";break;case ReportWaitStatus::Busy:wait_status="BUSY";break;}
            if(status==ReportWaitStatus::Timeout){++timeouts;continue;}
            if(status!=ReportWaitStatus::Report){reason="WAIT_TERMINAL";break;}
            ++reports;length=r.bytes.size();id=length?r.bytes[0]:-1;header1=length>1?r.bytes[1]:-1;
            crc_checked=id==0x31&&length==78;crc_valid=false;received=expected=0;
            if(crc_checked){const std::array<std::uint8_t,1> h{0xa1};received=wire::u32(r.bytes.data()+74);expected=wire::crc32(std::span{r.bytes}.first(74),wire::crc32(h));crc_valid=received==expected;}
            if(bluetooth_state(r.bytes)){confirmed=true;break;}
            // SDL simple 01 is 10 bytes, or padded to 78 by Windows. It has no
            // sensor/touch payload. Ignore only this known transitional format.
            if(r.bytes.empty()||r.bytes[0]!=1||(r.bytes.size()!=10&&r.bytes.size()!=78)){reason=crc_checked&&!crc_valid?"ENHANCED_CRC_REJECTED":"UNEXPECTED_REPORT";break;}
        }
        io.finish_reply_wait();if(!confirmed)return fail(reason);
        const auto armed_at=io.monotonic_time_ns();
        last_input_ms_.store(static_cast<std::uint32_t>(armed_at/1'000'000ULL));
        if(!io.schedule_work_at(armed_at+kBluetoothIdleNs))return fail("ARM_MAINTENANCE");
        return true;
    }
    bool load_calibration(ProtocolIO& io) {
        std::array<std::uint8_t, 64> report{};
        report[0] = kCalibration;
        const int count = io.get_feature(report);
        calibration_count_=count;
        // SDL keeps the nominal conversion when calibration is unavailable.
        if (count < 35 || count>int(report.size()) || report[0] != kCalibration) return true;
        std::span<const std::uint8_t> b{report.data(), static_cast<std::size_t>(count)};
        const float numerator = static_cast<float>(i16(b, 19) + i16(b, 21)) * kGyroScale;
        bool valid = true;
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const int gp = i16(b, 7 + axis * 4), gm = i16(b, 9 + axis * 4);
            const int ap = i16(b, 23 + axis * 4), am = i16(b, 25 + axis * 4);
            if (gp == gm || ap == am) { valid = false; break; }
            calibration_[axis] = {i16(b, 1 + axis * 2), numerator / (gp - gm)};
            calibration_[axis + 3] = {static_cast<std::int16_t>(ap - (ap - am) / 2),
                                      2.f * kAccelScale / (ap - am)};
        }
        if (valid) for (std::size_t axis = 0; axis < 6; ++axis) {
            const float divisor = axis < 3 ? 64.f : 1.f;
            if (std::abs(calibration_[axis].bias) > 1024 ||
                std::abs(1.f - calibration_[axis].sensitivity / divisor) > .5f)
                valid = false;
        }
        calibrated_ = valid; // SDL falls back to nominal sensor scaling.
        return true;
    }
    bool consume(RawReport report, UnifiedPhysicalInputFrame& output) override {
        auto b = report.bytes;
        if(bluetooth_){if(!bluetooth_state(b))return false;b=b.subspan(1,64);}
        // Full BT payload at offset 2 now shares USB's payload-at-1 indexes.
        // This span adjustment is internal decoding, never a fabricated RawReport.
        else if (b.size() != 64 || b[0] != kState) return false;
        if (have_tick_ && report.arrival_timestamp_ns < last_arrival_ns_) return false;
        auto next = state_;
        const auto h = b[8], a = b[9], x = b[10];
        next.buttons[0] = (h & 0x20) != 0; next.buttons[1] = (h & 0x40) != 0;
        next.buttons[2] = (h & 0x10) != 0; next.buttons[3] = (h & 0x80) != 0;
        next.buttons[4] = (a & 0x10) != 0; next.buttons[5] = (x & 0x01) != 0;
        next.buttons[6] = (a & 0x20) != 0; next.buttons[7] = (a & 0x40) != 0;
        next.buttons[8] = (a & 0x80) != 0; next.buttons[9] = (a & 0x01) != 0;
        next.buttons[10] = (a & 0x02) != 0; next.buttons[11] = (x & 0x04) != 0;
        next.buttons[12] = (x & 0x02) != 0;
        if(edge_) for (unsigned i = 13; i < 17; ++i) next.buttons[i] = (x & (1U << (i - 9))) != 0;
        static constexpr std::array<std::uint8_t, 9> hats{1, 3, 2, 6, 4, 12, 8, 9, 0};
        next.hats[0] = hats[std::min<unsigned>(h & 15U, 8U)];
        for (unsigned i = 0; i < 4; ++i)
            next.axes[i] = static_cast<std::int16_t>(static_cast<int>(b[i + 1]) * 257 - 32768);
        for (unsigned i = 0; i < 2; ++i)
            next.axes[i + 4] = b[i + 5] == 0 && (a & (1U << (i + 2))) ? 32767 :
                static_cast<std::int16_t>(static_cast<int>(b[i + 5]) * 257 - 32768);
        const auto tick = u32(b, 28);
        const auto delta = static_cast<std::uint32_t>(tick - last_tick_);
        const bool clock_reset=!have_tick_||delta>0x7fffffffU||
            report.arrival_timestamp_ns-last_arrival_ns_>=0x80000000ULL*1000/3;
        const auto measurement=measurement_clock_.advance(delta,clock_reset,1000,3);
        if(!measurement)return false;
        // Device ticks are 1/3 microsecond, not the platform clock epoch.
        // Anchor a device-time segment at its first host arrival. A small
        // modulo delta includes wrap; a half-range backward jump is treated
        // as a device clock reset, never as ~24 minutes of angular motion.
        if (!have_tick_ || delta > 0x7fffffffU) {
            ticks_ = 0; anchor_ticks_ = 0;
            anchor_ns_ = report.arrival_timestamp_ns; have_tick_ = true;
        } else ticks_ += delta;
        last_tick_ = tick;
        auto elapsed_ticks = ticks_ - anchor_ticks_;
        // Also bound arithmetic for arbitrarily long/malformed replay streams.
        if (elapsed_ticks > std::numeric_limits<std::uint64_t>::max() / 1000ULL ||
            elapsed_ticks * 1000ULL / 3ULL > report.arrival_timestamp_ns - anchor_ns_) {
            // The estimated sample cannot be later than its observed arrival.
            // Re-anchor this segment at the earlier arrival; this bounds clock
            // drift/jitter without inventing a frequency or future samples.
            anchor_ticks_ = ticks_; anchor_ns_ = report.arrival_timestamp_ns;
            elapsed_ticks = 0;
        }
        next.sensor_timestamp_ns = anchor_ns_ + elapsed_ticks * 1000ULL / 3ULL;
        last_arrival_ns_ = report.arrival_timestamp_ns;
        // Sony's X/Y/Z report ordering and factory-scaled SI axes match the
        // standardized controller frame (as in SDL 3.4.16's PS5 HIDAPI
        // sensor path). No extra profile-side rotation is required. Keep the
        // original signed counts separately in the vendor HID fields below.
        for (unsigned i = 0; i < 3; ++i) {
            next.gyro[i] = sensor(i, i16(b, 16 + i * 2));
            next.accel[i] = sensor(i + 3, i16(b, 22 + i * 2));
        }
        for (unsigned finger = 0; finger < 2; ++finger) {
            const unsigned base = finger ? 37 : 33;
            auto& touch = next.touch[finger];
            touch.active = (b[base] & 0x80) == 0;
            const unsigned tx = b[base + 1] | ((b[base + 2] & 15U) << 8U);
            const unsigned ty = (b[base + 2] >> 4U) | (static_cast<unsigned>(b[base + 3]) << 4U);
            touch.x = static_cast<float>(tx)/kTouchXMax;
            touch.y = static_cast<float>(ty)/kTouchYMax;
            touch.pressure = touch.active ? 1.f : 0.f;
            touch.has_contact_id=true;touch.contact_id=b[base]&0x7f;
            touch.x=std::clamp(touch.x,0.f,1.f);touch.y=std::clamp(touch.y,0.f,1.f);
        }
        const unsigned power = (b[53] >> 4U) & 15U, level = b[53] & 15U;
        next.battery.valid = power <= 2;
        next.battery.power = power == 0 ? BatteryPowerState::Discharging :
                             power == 1 ? BatteryPowerState::Charging :
                             power == 2 ? BatteryPowerState::Charged : BatteryPowerState::Unknown;
        next.battery.level = power == 2 ? 1.f :
            static_cast<float>(std::min(level * 10U + 5U, 100U)) / 100.f;
        next.timestamp_ns = report.arrival_timestamp_ns;
        next.sequence = report.sequence; next.valid = true;
        // The full PS5 packet has ONE gyro/accel pair with ONE sensor tick.
        // Replace, do not append to the copied previous frame's batch.
        SensorSample sample;
        sample.timestamp_ns = next.sensor_timestamp_ns;
        sample.source_report_sequence = report.sequence;
        sample.source_arrival_timestamp_ns = report.arrival_timestamp_ns;
        sample.gyro = next.gyro; sample.accel = next.accel;
        sample.timing=SensorTiming::DeviceClockAnchored;
        sample.raw_device_tick=tick;
        sample.raw_device_tick_bits=32;
        sample.measurement_time=*measurement;
        // DeviceRuntime stamps source_identity from the selected physical
        // candidate before validating/publishing this frame.
        next.sensor_samples.assign(1, sample);
        next.hid_sensor_sample_times.clear();
        next.hid_sensor_sample_times.reserve(2);
        const auto sensor_base=next.hid_description->buttons+7;
        for(const auto index:{sensor_base,sensor_base+3}) {
            next.hid_sensor_sample_times.push_back({
                next.hid_description->fields[index].link_collection,0,
                sample.timestamp_ns,sample.source_arrival_timestamp_ns,
                sample.timing,sample.measurement_time});
        }
        // Emit values in the immutable logical declaration's order. Raw sensor
        // integers and calibrated SI values coexist; neither is reconstructed
        // from the lossy normalized legacy axis/touch projections.
        next.hid_report_fields.clear();
        next.hid_report_fields.reserve(next.hid_description->fields.size());
        const auto emit=[&](std::int64_t value,std::optional<double> engineering={},
                            HidReportFieldValue::EngineeringUnit unit=HidReportFieldValue::EngineeringUnit::None){
            const auto index=static_cast<std::uint32_t>(next.hid_report_fields.size());
            const auto& field=next.hid_description->fields[index];
            HidReportFieldValue item{};item.field_index=index;item.usage_page=field.usage_page;
            item.usage=field.usage;item.usage_min=field.usage_min;item.usage_max=field.usage_max;
            item.report_id=field.report_id;item.bit_size=field.bit_size;
            item.logical_min=field.logical_min;item.logical_max=field.logical_max;
            item.logical_value=value;item.relative=field.relative;item.variable=field.variable;
            item.has_null=field.has_null;item.engineering_value=engineering;item.engineering_unit=unit;
            item.valid=value>=field.logical_min && value<=field.logical_max;
            next.hid_report_fields.push_back(item);
        };
        for(const auto pressed:next.buttons)emit(pressed?1:0);
        for(unsigned i=0;i<6;++i) {
            const auto original=b[i+1];
            const auto projected=i>=4 && original==0 && (a & (1U << (i-2))) ? 255 : original;
            emit(projected);
            if(projected!=original)
                next.hid_report_fields.back().protocol_value_before_projection=original;
        }
        emit(std::min<unsigned>(h&15U,8U));
        for(unsigned i=0;i<3;++i) {
            const auto encoded=hid_sensor_micro_units(next.gyro[i]);
            if(!encoded)return false;
            emit(*encoded);
        }
        for(unsigned i=0;i<3;++i) {
            const auto encoded=hid_sensor_micro_units(next.accel[i]);
            if(!encoded)return false;
            emit(*encoded);
        }
        for(unsigned finger=0;finger<2;++finger){
            const unsigned base=finger?37:33;
            const auto tx=b[base+1]|((b[base+2]&15U)<<8U);
            const auto ty=(b[base+2]>>4U)|(static_cast<unsigned>(b[base+3])<<4U);
            emit(next.touch[finger].active?1:0);emit(next.touch[finger].contact_id);
            emit(tx);emit(ty);
        }
        for(unsigned i=0;i<3;++i)emit(i16(b,16+i*2));
        for(unsigned i=0;i<3;++i)emit(i16(b,22+i*2));
        state_ = std::move(next); output = state_;
        if(bluetooth_)last_input_ms_.store(static_cast<std::uint32_t>(report.arrival_timestamp_ns/1'000'000ULL));
        return true;
    }
    bool control(std::uint32_t command, std::span<const std::uint8_t> payload,
                 ProtocolIO& io) override {
        // Public device control 2: ordinary low/high motor strength (0..255).
        // Use the existing input transport; opening a second HID handle would
        // race the reader and lose the selected-device identity.
        if(command==2 && payload.size()==2 && bluetooth_) {
            auto packet=bluetooth_packet();
            if(payload[0] || payload[1]) {
                packet[3]=0x03; // emulate rumble and disable audio haptics
                packet[5]=payload[1]/2; // right/high motor
                packet[6]=payload[0]/2; // left/low motor
            }
            const std::array<std::uint8_t,1> hdr{0xa2};
            const auto crc=wire::crc32(std::span{packet}.first(74),wire::crc32(hdr));
            for(unsigned i=0;i<4;++i)packet[74+i]=std::uint8_t(crc>>(8*i));
            return io.write(packet)==static_cast<int>(packet.size());
        }
        if(command==2 && payload.size()==2) {
            std::array<std::uint8_t,48> packet{};
            packet[0]=0x02;
            if(payload[0] || payload[1]) {
                packet[1]=0x03; // rumble emulation, disable audio haptics
                packet[3]=payload[1]/2; // right/high motor
                packet[4]=payload[0]/2; // left/low motor
            } else {
                packet[1]=0x01; // explicitly update both motors to zero
            }
            return io.write(packet)==static_cast<int>(packet.size());
        }
        if (command != 1 || payload.size() != 3) return false; // RGB lightbar
        if(bluetooth_){auto packet=bluetooth_packet();packet[4]=4;
            packet[47]=payload[0];packet[48]=payload[1];packet[49]=payload[2];
            const std::array<std::uint8_t,1> hdr{0xa2};const auto crc=wire::crc32(std::span{packet}.first(74),wire::crc32(hdr));
            for(unsigned i=0;i<4;++i)packet[74+i]=std::uint8_t(crc>>(8*i));
            return io.write(packet)==int(packet.size());}
        std::array<std::uint8_t, 48> packet{};
        packet[0] = 0x02; packet[2] = 0x04;
        packet[45] = payload[0]; packet[46] = payload[1]; packet[47] = payload[2];
        return io.write(packet) == static_cast<int>(packet.size());
    }
    void on_scheduled_work(ProtocolIO& io) override {
        if(!bluetooth_)return;
        const auto now=io.monotonic_time_ns();
        const auto now_ms=static_cast<std::uint32_t>(now/1'000'000ULL);
        const auto last_ms=last_input_ms_.load();
        // A modulo 32-bit millisecond clock keeps the report/work handoff
        // atomic on RP2350. The 500 ms comparison is safe across wrap.
        const auto idle_ms=static_cast<std::uint32_t>(now_ms-last_ms);
        if(idle_ms>=500U && idle_ms<0x80000000U){
            // SDL TickleBluetooth intentionally omits CRC/effect bits.
            const auto packet=bluetooth_packet(true);
            if(io.write(packet)!=int(packet.size())){io.report_protocol_work_failure();return;}
            last_input_ms_.store(now_ms);
        }
        if(!io.schedule_work_at(now+kBluetoothIdleNs))io.report_protocol_work_failure();
    }
    void shutdown(ProtocolIO& io) noexcept override {if(bluetooth_)io.cancel_scheduled_work();}
    std::string diagnostic_summary() const override {
        std::ostringstream out;
        out<<"PS5_FACTORY_CALIBRATION feature05_count="<<calibration_count_
           <<" applied="<<calibrated_;
        if(calibrated_)for(unsigned axis=0;axis<3;++axis)
            out<<" gyro_bias_"<<axis<<"_counts="<<calibration_[axis].bias
               <<" gyro_sensitivity_"<<axis<<"="<<calibration_[axis].sensitivity;
        if(diagnostic_[0])out<<" "<<diagnostic_.data();
        return out.str();
    }
private:
    bool edge_,bluetooth_;
    int calibration_count_{-999};
    std::atomic<std::uint32_t> last_input_ms_{};
    std::array<char,512> diagnostic_{};
    struct Calibration { std::int16_t bias{}; float sensitivity{}; };
    float sensor(unsigned axis, std::int16_t raw) const {
        const float scaled = calibrated_
            ? (raw - calibration_[axis].bias) * calibration_[axis].sensitivity
            : axis < 3 ? raw * 64.f : static_cast<float>(raw);
        return axis < 3 ? scaled / kGyroScale * kPi / 180.f
                        : scaled / kAccelScale * kGravity;
    }
    UnifiedPhysicalInputFrame state_{};
    std::array<Calibration, 6> calibration_{};
    bool calibrated_{}, have_tick_{};
    std::uint32_t last_tick_{};
    std::uint64_t ticks_{};
    std::uint64_t anchor_ticks_{}, anchor_ns_{}, last_arrival_ns_{};
    SensorMeasurementClock measurement_clock_;
};
}

bool Ps5DseDriver::permits_feedback_write(Bus bus,std::span<const std::uint8_t> b) const noexcept {
    if(bus==Bus::Usb && b.size()==48 && b[0]==0x02 &&
           (b[1]==0x03 || b[1]==0x01) && b[2]==0 &&
           std::all_of(b.begin()+5,b.end(),[](auto value){return value==0;}))
            return true;
    return false;
}
bool Ps5DseDriver::matches(const ProtocolCandidate& candidate) const noexcept {
    const auto& id = candidate.device.identity;
    return candidate.source_kind==InputSourceKind::RawReport &&
           candidate.device_class!=SourceDeviceClass::Virtual &&
           id.vendor_id == 0x054c && id.product_id == 0x0df2 &&
           id.bus == Bus::Usb && id.usage_page == 1 && id.usage == 5;
}
std::unique_ptr<ProtocolDevice> Ps5DseDriver::create(const ProtocolCandidate& c) const {
    return matches(c) ? std::make_unique<Ps5DseDevice>():nullptr;
}
bool Ps5WiredDriver::permits_feedback_write(Bus bus,std::span<const std::uint8_t> b) const noexcept {
    return Ps5DseDriver{}.permits_feedback_write(bus,b);
}
bool Ps5WiredDriver::matches(const ProtocolCandidate& c) const noexcept {
    const auto& i=c.device.identity;
    // Access and third-party PS5-type entries have other reports/capabilities.
    // Classification knowledge alone is not permission to parse a Sony layout.
    return c.source_kind==InputSourceKind::RawReport && c.device_class!=SourceDeviceClass::Virtual &&
        i.vendor_id==0x054c && i.product_id!=0x0df2 && i.product_id!=0x0e5f &&
        i.bus==Bus::Usb && i.usage_page==1 && (i.usage==4 || i.usage==5) &&
        sdl_device_type(i.vendor_id,i.product_id)=="PS5Controller";
}
std::unique_ptr<ProtocolDevice> Ps5WiredDriver::create(const ProtocolCandidate& c) const {
    if(!matches(c))return {};
    return std::make_unique<Ps5DseDevice>(false);
}
bool Ps5BluetoothDriver::permits_feedback_write(Bus bus,std::span<const std::uint8_t> b) const noexcept {
    if(bus==Bus::Bluetooth && b.size()==78 && b[0]==0x31 && b[1]==0 && b[2]==0x10 &&
           b[4]==0 && (b[3]==0x03 || (b[3]==0 && b[5]==0 && b[6]==0)) &&
           std::all_of(b.begin()+7,b.begin()+74,[](auto value){return value==0;})) {
            const std::array<std::uint8_t,1> hdr{0xa2};
            if(wire::u32(b.data()+74)==
               wire::crc32(b.first(74),wire::crc32(hdr)))
                return true;
        }
    return false;
}
bool Ps5BluetoothDriver::matches(const ProtocolCandidate& c) const noexcept {
    const auto& i=c.device.identity;
    return c.source_kind==InputSourceKind::RawReport&&c.device_class!=SourceDeviceClass::Virtual&&
        i.bus==Bus::Bluetooth&&i.usage_page==1&&(i.usage==4||i.usage==5)&&i.vendor_id==0x054c&&
        (edge_ ? i.product_id==0x0df2:i.product_id!=0x0df2&&i.product_id!=0x0e5f&&sdl_device_type(i.vendor_id,i.product_id)=="PS5Controller");
}
bool Ps5BluetoothDriver::permits_input_lifecycle_write(std::span<const std::uint8_t> b) const noexcept {
    if(b.size()!=78)return false;
    const auto enable=bluetooth_packet(),tickle=bluetooth_packet(true);
    return std::equal(b.begin(),b.end(),enable.begin())||std::equal(b.begin(),b.end(),tickle.begin());
}
std::unique_ptr<ProtocolDevice> Ps5BluetoothDriver::create(const ProtocolCandidate& c) const {
    return matches(c) ? std::make_unique<Ps5DseDevice>(edge_,true):nullptr;
}
}
