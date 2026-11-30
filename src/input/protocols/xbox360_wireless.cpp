/*
  Altered portable adaptation of SDL 3.4.16 SDL_hidapi_xbox360w.c.
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>
  This software is provided 'as-is', without any express or implied
  warranty. In no event will the authors be held liable for any damages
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
#include "input/protocols/xbox360_wireless.h"
#include "input/protocols/xbox360_state.h"
#include "input/sdl_devices.h"
#include <algorithm>
#include <cmath>
#include <atomic>
namespace mapper::input::protocols {
namespace {
constexpr std::array<std::uint8_t,12> presence_request{8,0,0x0f,0xc0,0,0,0,0,0,0,0,0};
bool presence(std::span<const std::uint8_t> b){return b.size()==2&&b[0]==8;}
bool initial_battery(std::span<const std::uint8_t> b){return b.size()==29&&b[0]==0&&b[1]==0x0f&&b[2]==0&&b[3]==0xf0;}
bool battery(std::span<const std::uint8_t> b){return b.size()==29&&b[0]==0&&b[1]==0&&b[2]==0&&b[3]==0x13;}
class Device final : public ProtocolDevice {
    std::atomic<bool> connected_{};
    BatteryState battery_{};
    std::array<std::uint8_t,7> serial_{};
    bool have_serial_{};
    const char* fault_{};
public:
    DeviceCapabilities capabilities() const override {return xbox360::capabilities(true);}
    bool initialize(ProtocolIO& io) override {
        if(!io.arm_reply_wait())return false;
        struct Wait {ProtocolIO& io;~Wait(){io.finish_reply_wait();}} wait{io};
        if(io.write(presence_request)!=static_cast<int>(presence_request.size()))return false;
        const auto deadline=io.monotonic_time_ns()+100'000'000ULL;
        for(unsigned reports=0;reports<64;++reports) {
            const auto now=io.monotonic_time_ns();if(now>=deadline)break;
            OwnedRawReport r;
            if(io.wait_report(r,static_cast<std::uint32_t>((deadline-now+999999)/1000000))!=ReportWaitStatus::Report)break;
            if(presence(r.bytes)) {
                if(!(r.bytes[1]&0x80)){fault_="XBOX360_RECEIVER_SLOT_EMPTY";return false;}
                connected_=true;return true;
            }
        }
        fault_="XBOX360_RECEIVER_PRESENCE_NOT_CONFIRMED";return false;
    }
    bool is_auxiliary_report(RawReport r) const noexcept override {
        return presence(r.bytes)||initial_battery(r.bytes)||battery(r.bytes);
    }
    bool handle_auxiliary_report(RawReport r,ProtocolIO& io) override {
        const auto b=r.bytes;
        if(presence(b)) {
            if(!(b[1]&0x80)){connected_=false;return io.notify_device_disconnected();}
        } else {
            if(initial_battery(b) && std::any_of(b.begin()+7,b.begin()+14,[](auto v){return v!=0;})) {
                if(have_serial_ && !std::equal(serial_.begin(),serial_.end(),b.begin()+7)) {
                    connected_=false;return io.notify_device_disconnected();
                }
                std::copy_n(b.begin()+7,7,serial_.begin());have_serial_=true;
            }
            const auto value=b[initial_battery(b)?17:4];
            // Same percent rounding as SDL UpdatePowerLevel, then normalized.
            battery_={true,BatteryPowerState::Discharging,std::round(value/255.f*100.f)/100.f};
        }
        return true;
    }
    bool consume(RawReport r,UnifiedPhysicalInputFrame& out) override {
        const auto b=r.bytes;
        if(!connected_||b.size()!=29||b[0]!=0||!(b[1]&1))return false;
        UnifiedPhysicalInputFrame f;f.capabilities=capabilities();
        if(!xbox360::decode(b.subspan(4),f))return false;
        f.battery=battery_;f.timestamp_ns=r.arrival_timestamp_ns;f.sequence=r.sequence;f.valid=true;
        out=std::move(f);return true;
    }
    bool control(std::uint32_t command,std::span<const std::uint8_t> strength,ProtocolIO& io) override {
        if(command!=2 || strength.size()!=2 || !connected_)return false;
        const std::array<std::uint8_t,12> packet{0,1,0x0f,0xc0,0,strength[0],strength[1]};
        return io.write(packet)==static_cast<int>(packet.size());
    }
    void shutdown(ProtocolIO&) noexcept override {connected_=false;battery_={};serial_={};have_serial_=false;}
    std::string diagnostic_summary() const override {return fault_?fault_:"";}
};
}
bool Xbox360WirelessDriver::permits_feedback_write(Bus bus,std::span<const std::uint8_t> b) const noexcept {
    return bus==Bus::Usb && b.size()==12 && b[0]==0 && b[1]==1 && b[2]==0x0f && b[3]==0xc0 && b[4]==0 &&
        std::all_of(b.begin()+7,b.end(),[](auto byte){return byte==0;});
}
bool Xbox360WirelessDriver::matches(const ProtocolCandidate& c) const noexcept {
    const auto& i=c.device.identity;
    if(c.source_kind!=InputSourceKind::RawReport || c.device_class!=SourceDeviceClass::Physical ||
       i.bus!=Bus::Usb || !c.usb_interface || i.interface_number>6 || (i.interface_number&1))return false;
    const auto& u=*c.usb_interface;
    if(u.interface_class!=0xff||u.interface_subclass!=0x5d)return false;
    const bool receiver=i.vendor_id==0x045e&&(i.product_id==0x0719||i.product_id==0x0291||i.product_id==0x02a9);
    return (u.interface_protocol==129 || (receiver&&u.interface_protocol==0)) &&
        sdl_device_type(i.vendor_id,i.product_id)=="XBox360Controller";
}
std::string_view Xbox360WirelessDriver::subdevice_id(const ProtocolCandidate& c) const noexcept {
    if(!matches(c))return {};
    constexpr std::array<std::string_view,4> slots{"xbox360-slot-1","xbox360-slot-2","xbox360-slot-3","xbox360-slot-4"};
    return slots[c.device.identity.interface_number/2];
}
bool Xbox360WirelessDriver::permits_input_lifecycle_write(std::span<const std::uint8_t> b) const noexcept {
    return std::equal(b.begin(),b.end(),presence_request.begin(),presence_request.end());
}
std::unique_ptr<ProtocolDevice> Xbox360WirelessDriver::create(const ProtocolCandidate& c) const {
    return matches(c)?std::make_unique<Device>():nullptr;
}
}
