/*
  Derived from SDL 3.4.16 SDL_hidapi_xbox360.c (Valve Corporation).
  This software is provided 'as-is', without any express or implied warranty.
  In no event will the authors be held liable for any damages arising from
  the use of this software.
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
#include "input/protocols/xbox360_usb.h"
#include "input/protocols/xbox360_state.h"
#include "input/sdl_devices.h"

namespace mapper::input::protocols {
namespace {
// Altered portable adaptation of HandleStatePacket: retain byte offsets,
// trigger scaling and bitwise Y inversion, publish a full numbered snapshot
// instead of SDL changed-button events. No SDL runtime or platform calls.
class Device final : public ProtocolDevice {
public:
    bool initialize(ProtocolIO&) override { return true; }
    DeviceCapabilities capabilities() const override {
        return xbox360::capabilities();
    }
    bool consume(RawReport r,UnifiedPhysicalInputFrame& out) override {
        const auto b=r.bytes;
        // Standard wired input is 00/14, 20 bytes. Padded transport buffers
        // are allowed; wireless envelopes and incomplete payloads are not.
        if(b.size()<20||b[0]!=0||b[1]!=20)return false;
        UnifiedPhysicalInputFrame f;f.capabilities=capabilities();
        if(!xbox360::decode(b,f))return false;
        f.timestamp_ns=r.arrival_timestamp_ns;f.sequence=r.sequence;f.valid=true;
        out=std::move(f);return true;
    }
    bool control(std::uint32_t command,std::span<const std::uint8_t> strength,ProtocolIO& io) override {
        if(command!=2 || strength.size()!=2)return false;
        const std::array<std::uint8_t,8> packet{0,8,0,strength[0],strength[1]};
        return io.write(packet)==static_cast<int>(packet.size());
    }
    void shutdown(ProtocolIO&) noexcept override {}
};
}
bool Xbox360UsbDriver::permits_feedback_write(Bus bus,std::span<const std::uint8_t> b) const noexcept {
    return bus==Bus::Usb && b.size()==8 && b[0]==0 && b[1]==8 && b[2]==0 &&
        std::all_of(b.begin()+5,b.end(),[](auto byte){return byte==0;});
}
bool Xbox360UsbDriver::matches(const ProtocolCandidate& c) const noexcept {
    const auto& i=c.device.identity;
    if(c.source_kind!=InputSourceKind::RawReport||c.device_class!=SourceDeviceClass::Physical||
       i.bus!=Bus::Usb||i.interface_number!=0||!c.usb_interface)return false;
    const auto& u=*c.usb_interface;
    if(u.interface_class!=0xff||u.interface_subclass!=0x5d||u.interface_protocol!=1)return false;
    if(i.vendor_id==0x0955 || (i.vendor_id==0x045e &&
       (i.product_id==0x0719||i.product_id==0x0291||i.product_id==0x02a9)))return false;
    // These SDL libusb variants require input-enabling control requests; do
    // not silently advertise them before adapting that initialization.
    if(i.vendor_id==0x0f0d||(i.vendor_id==0x05ac&&i.product_id==0x055b)||
       (i.vendor_id==0x20d6&&(i.product_id==0x4010||i.product_id==0x4025)))return false;
    return sdl_device_type(i.vendor_id,i.product_id)=="XBox360Controller";
}
std::unique_ptr<ProtocolDevice> Xbox360UsbDriver::create(const ProtocolCandidate& c) const {
    return matches(c)?std::make_unique<Device>():nullptr;
}
}
