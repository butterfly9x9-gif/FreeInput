#pragma once
#include "input/input.h"
#include "input/protocols/report_bytes.h"

// Altered SDL 3.4.16 Xbox360/360W HandleStatePacket shared state layout.
// Original SDL/Valve zlib notice is retained in xbox360_usb.cpp and the
// wireless implementation. This is byte decoding, not a new Input runtime.
namespace mapper::input::protocols::xbox360 {
// A logical HID gamepad for the shared wired/receiver state packet. The XUSB
// envelope is not an HID report; this declaration describes the already
// decoded controls and retains the four independent D-pad switch bits even
// when the convenience Hat cannot represent a contradictory combination.
inline std::shared_ptr<const HidInputDescription> hid_description() {
    static const auto description=[] {
        auto d=std::make_shared<HidInputDescription>();
        d->origin=HidInputDescription::Origin::ProtocolLogical;
        d->numbered_reports=true;
        d->buttons=11;d->axes=6;d->hats=1;
        d->collections.push_back({1,5,UINT16_MAX,0,1});
        const auto add=[&](std::uint16_t page,std::uint16_t usage,HidFieldKind kind,
                           std::uint8_t bits,std::int64_t min,std::int64_t max,
                           std::uint32_t channel=0) {
            HidInputField f{};f.kind=kind;f.usage_page=page;f.usage=usage;
            f.usage_min=f.usage_max=usage;f.report_id=1;f.bit_size=bits;
            f.logical_min=min;f.logical_max=max;f.variable=true;
            f.address=HidFieldAddress::Logical;f.link_collection=0;
            f.control_index=channel;d->fields.push_back(f);
        };
        for(unsigned i=0;i<11;++i)add(9,static_cast<std::uint16_t>(i+1),HidFieldKind::Button,1,0,1,i);
        constexpr std::array<std::uint16_t,6> axes{0x30,0x31,0x33,0x34,0x32,0x35};
        for(unsigned i=0;i<6;++i)add(1,axes[i],HidFieldKind::Axis,i<4?16:8,
                                      i<4?-32768:0,i<4?32767:255,i);
        constexpr std::array<std::uint16_t,4> dpad{0x90,0x91,0x92,0x93};
        for(unsigned i=0;i<4;++i)add(1,dpad[i],HidFieldKind::Button,1,0,1,11+i);
        add(1,0x39,HidFieldKind::Hat,4,0,7);
        d->fields.back().has_null=true;
        return d;
    }();
    return description;
}

inline void publish_hid(std::span<const std::uint8_t> packet,UnifiedPhysicalInputFrame& f) {
    f.hid_description=hid_description();
    f.hid_report_fields.clear();f.hid_report_fields.reserve(f.hid_description->fields.size());
    const auto emit=[&](std::int64_t logical) {
        const auto index=static_cast<std::uint32_t>(f.hid_report_fields.size());
        const auto& field=f.hid_description->fields[index];
        HidReportFieldValue value{};value.field_index=index;
        value.usage_page=field.usage_page;value.usage=field.usage;
        value.usage_min=field.usage_min;value.usage_max=field.usage_max;
        value.report_id=field.report_id;value.bit_size=field.bit_size;
        value.logical_min=field.logical_min;value.logical_max=field.logical_max;
        value.logical_value=logical;value.variable=true;value.has_null=field.has_null;
        value.valid=logical>=field.logical_min&&logical<=field.logical_max;
        f.hid_report_fields.push_back(value);
    };
    for(bool pressed:f.buttons)emit(pressed?1:0);
    for(unsigned i=0;i<4;++i)emit(f.axes[i]);
    emit(packet[4]);emit(packet[5]);
    const auto mask=f.hats[0];
    for(const unsigned bit:{1u,4u,2u,8u})emit((mask&bit)!=0);
    constexpr std::array<std::uint8_t,16> directions{
        8,0,2,1,4,8,3,8,6,7,8,8,5,8,8,8};
    emit(directions[mask&15]);
}
inline DeviceCapabilities capabilities(bool battery=false) {
    DeviceCapabilities c;c.button_count=11;c.axis_count=6;c.hat_count=1;c.battery=battery;c.rumble=c.feedback_low_high=true;return c;
}
inline bool decode(std::span<const std::uint8_t> b,UnifiedPhysicalInputFrame& f) {
    if(b.size()<14)return false;
    f.buttons.resize(11);f.axes.resize(6);f.hats.resize(1);
    for(unsigned i=0;i<4;++i)f.buttons[i]=(b[3]&(0x10u<<i))!=0;
    f.buttons[4]=(b[3]&1)!=0;f.buttons[5]=(b[3]&2)!=0;
    f.buttons[6]=(b[2]&0x20)!=0;f.buttons[7]=(b[2]&0x10)!=0;
    f.buttons[8]=(b[2]&0x40)!=0;f.buttons[9]=(b[2]&0x80)!=0;
    f.buttons[10]=(b[3]&4)!=0;
    f.hats[0]=((b[2]&1)?1:0)|((b[2]&8)?2:0)|((b[2]&2)?4:0)|((b[2]&4)?8:0);
    f.axes[0]=wire::i16(b.data()+6);f.axes[1]=static_cast<std::int16_t>(~wire::i16(b.data()+8));
    f.axes[2]=wire::i16(b.data()+10);f.axes[3]=static_cast<std::int16_t>(~wire::i16(b.data()+12));
    f.axes[4]=static_cast<std::int16_t>(int(b[4])*257-32768);
    f.axes[5]=static_cast<std::int16_t>(int(b[5])*257-32768);
    publish_hid(b,f);
    return true;
}
}
