#include "input/protocols/xbox_bluetooth.h"
#include "input/protocols/report_bytes.h"
#include "input/protocols/xbox_hid_state.h"
#include "input/sdl_devices.h"
#include <algorithm>
#include <array>

// PORT_ADAPT: SDL 3.4.16 SDL_hidapi_xboxone.c, Bluetooth_HandleButtons16,
// Bluetooth_HandleButtons/StatePacket/GuidePacket/BatteryPacket. SHA256:
// 701AC8BA4D0B21A980C2416002AE17E31076119C2E79648B6F793EB59C960229.
// No SDL framework glue. Original source license:
// Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>
// This software is provided 'as-is', without any express or implied warranty.
// In no event will the authors be held liable for any damages arising from
// the use of this software. Permission is granted to anyone to use this
// software for any purpose, including commercial applications, and to alter
// it and redistribute it freely, subject to the following restrictions:
// 1. The origin of this software must not be misrepresented; you must not
// claim that you wrote the original software. If you use this software in a
// product, an acknowledgment in the product documentation would be
// appreciated but is not required.
// 2. Altered source versions must be plainly marked as such, and must not be
// misrepresented as being the original software.
// 3. This notice may not be removed or altered from any source distribution.
namespace mapper::input::protocols {
namespace {
unsigned u16(std::span<const std::uint8_t> b, unsigned n) {
    return wire::u16(b.data()+n);
}
// SDL dispatches 16-byte legacy state separately, all larger known state
// layouts through HandleButtons. 19/33 retain basic input, but have no
// independent paddle block in the pinned handler (only 20/39/55 do).
bool state_length(std::size_t n) {
    return n==16 || n==17 || n==18 || n==19 || n==20 || n==33 || n==39 || n==55;
}
class Device final : public ProtocolDevice {
    UnifiedPhysicalInputFrame state_;
    bool series_, elite_, guide_packet_{};
    std::uint64_t next_rumble_ns_{};
public:
    Device(bool series,bool elite):series_(series),elite_(elite) {
        state_.capabilities=capabilities();
        state_.buttons.resize(state_.capabilities.button_count);
        state_.axes={0,0,0,0,-32768,-32768};state_.hats.resize(1);
    }
    DeviceCapabilities capabilities() const override {
        DeviceCapabilities c;c.button_count=elite_ ? 15:series_ ? 12:11;c.axis_count=6;c.hat_count=1;c.battery=true;
        c.rumble=c.feedback_low_high=true;return c;
    }
    bool initialize(ProtocolIO&) override { return true; } // No protocol setup writes for this batch.
    void shutdown(ProtocolIO&) noexcept override { state_={};guide_packet_=false;next_rumble_ns_=0; }
    bool control(std::uint32_t command,std::span<const std::uint8_t> strength,ProtocolIO& io) override {
        if(command!=2 || strength.size()!=2)return false;
        // SDL 3.4.16 Xbox One Bluetooth effect: the four magnitudes are
        // 0..100. Only the selected HID handle is written. SDL serializes
        // Bluetooth rumble updates at least 50 ms apart; this bounded wait is
        // on the feedback worker and never schedules or delays input reads.
        const auto now=io.monotonic_time_ns();
        if(next_rumble_ns_>now) {
            const auto remaining=next_rumble_ns_-now;
            if(remaining>50'000'000ULL)return false;
            io.delay_ms(static_cast<std::uint32_t>((remaining+999'999)/1'000'000));
        }
        const auto scale=[](std::uint8_t value){return std::uint8_t((unsigned(value)*257u)/655u);};
        const std::array<std::uint8_t,9> packet{0x03,0x0f,0,0,scale(strength[0]),scale(strength[1]),0xff,0,0xeb};
        if(io.write(packet)!=int(packet.size()))return false;
        const auto sent=io.monotonic_time_ns();
        next_rumble_ns_=sent<=UINT64_MAX-50'000'000ULL ? sent+50'000'000ULL:UINT64_MAX;
        return true;
    }
    bool consume(RawReport r, UnifiedPhysicalInputFrame& out) override {
        const auto b=r.bytes;
        if(b.empty()) return false;
        auto next=state_;
        if(b[0]==1) {
            const bool paddle_report=elite_ && (b.size()==20 || b.size()==39 || b.size()==55);
            if(!state_length(b.size()) || (!elite_ && (b.size()==20 || b.size()==39 || b.size()==55)) ||
               ((series_ || elite_) && b.size()==16)) return false;
            if(b[13]>8 || u16(b,9)>1023 || u16(b,11)>1023) return false;
            for(unsigned i=0;i<4;++i) next.axes[i]=static_cast<std::int16_t>(int(u16(b,1+2*i))-32768);
            // SDL's 10-bit trigger scaling, preserving its maximum endpoint fix.
            for(unsigned i=0;i<2;++i) {
                const auto v=u16(b,9+2*i);
                next.axes[4+i]=v==1023 ? 32767:static_cast<std::int16_t>(int(v)*64-32768);
            }
            constexpr std::array<std::uint8_t,9> hats{0,1,3,2,6,4,12,8,9};
            next.hats[0]=hats[b[13]];
            auto set=[&](unsigned channel,unsigned byte,unsigned mask){next.buttons[channel]=(b[byte]&mask)!=0;};
            if(b.size()==16) {
                for(unsigned i=0;i<8;++i) set(i,14,1u<<i);
                set(8,15,1);set(9,15,2); // Guide remains owned by report 02.
            } else {
                constexpr std::array<unsigned,6> bits{1,2,8,16,64,128};
                for(unsigned i=0;i<6;++i) set(i,14,bits[i]);
                next.buttons[6]=(b[15]&4)!=0 || (!series_ && (b[16]&1)!=0);
                set(7,15,8);set(8,15,32);set(9,15,64);
                if(!guide_packet_) set(10,15,16);
                if(series_) set(11,16,1);
                if(elite_) {
                    // SDL Bluetooth_HandleButtons: distinct unmapped paddle bits.
                    // Mapped mode does not expose independent presses; never infer
                    // them from duplicated face-button events.
                    unsigned paddles=0;
                    if(paddle_report) {
                        const unsigned at=b.size()==55 ? 33:b.size()==39 ? 17:19;
                        const unsigned mode=b.size()==55 ? 35:b.size()==39 ? 19:17;
                        if(b[mode]==0)paddles=b[at];
                    }
                    for(unsigned i=0;i<4;++i)next.buttons[11+i]=(paddles&(1u<<i))!=0;
                }
            }
        } else if(b[0]==2 || b[0]==4) {
            // Windows may pad short report IDs to this collection's max length.
            if(b.size()!=2 && !state_length(b.size())) return false;
            // Only byte 1 belongs to these auxiliary payloads. Descriptor-sized
            // Windows tail padding is not protocol data and need not be zero;
            // SDL Guide/Battery handlers likewise do not interpret that tail.
            if(b[0]==2) {
                next.buttons[10]=(b[1]&1)!=0;guide_packet_=true;
            } else {
                constexpr std::array<float,4> levels{.1f,.4f,.7f,1.f};
                next.battery={true,(b[1]&12)==0 ? BatteryPowerState::Charging:BatteryPowerState::Discharging,levels[b[1]&3]};
            }
        } else return false;
        // Auxiliary Guide/battery reports update the same logical snapshot.
        // The 10-bit trigger state is exact after the existing endpoint mapping.
        const std::array<unsigned,2> triggers{
            unsigned((int(next.axes[4])+32768)/64),unsigned((int(next.axes[5])+32768)/64)};
        if(!xbox_hid::publish(next,1023,triggers))return false;
        next.valid=true;next.sequence=r.sequence;next.timestamp_ns=r.arrival_timestamp_ns;
        state_=next;out=std::move(next);return true;
    }
};
}
bool XboxBluetoothDriver::permits_feedback_write(Bus bus,std::span<const std::uint8_t> b) const noexcept {
    if(bus==Bus::Bluetooth && b.size()==9 &&
           b[0]==0x03 && b[1]==0x0f && b[2]==0 && b[3]==0 && b[4]<=100 && b[5]<=100 &&
           b[6]==0xff && b[7]==0 && b[8]==0xeb)
            return true;
    return false;
}
bool XboxBluetoothDriver::matches(const ProtocolCandidate& c) const noexcept {
    const auto& i=c.device.identity;
    if(c.source_kind!=InputSourceKind::RawReport || c.device_class==SourceDeviceClass::Virtual ||
       i.bus!=Bus::Bluetooth || i.vendor_id!=0x045e || i.usage_page!=1 || (i.usage!=4 && i.usage!=5)) return false;
    return std::find(std::begin(sdl_xbox_bt_ids),std::end(sdl_xbox_bt_ids),i.product_id)!=std::end(sdl_xbox_bt_ids);
}
std::unique_ptr<ProtocolDevice> XboxBluetoothDriver::create(const ProtocolCandidate& c) const {
    if(!matches(c)) return {};
    const auto pid=c.device.identity.product_id;
    return std::make_unique<Device>(pid==0x0b13,pid==0x0b05 || pid==0x0b22);
}
}
