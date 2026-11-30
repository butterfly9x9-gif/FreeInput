#pragma once

#include "input/input.h"
#include <array>
#include <memory>

namespace mapper::input::protocols::xbox_hid {
// Xbox Bluetooth/GIP and XInput expose the same basic *decoded* control
// classes, but not the same transport packet or trigger resolution. These
// declarations describe logical Input fields, never a device HID descriptor.
inline std::shared_ptr<const HidInputDescription> description(unsigned buttons,unsigned trigger_max) {
    const auto make=[](unsigned count,unsigned trigger_limit) {
        auto d=std::make_shared<HidInputDescription>();
        d->origin=HidInputDescription::Origin::ProtocolLogical;
        d->numbered_reports=true;d->buttons=count;d->axes=6;d->hats=1;
        d->collections.push_back({1,5,UINT16_MAX,0,1});
        const auto add=[&](std::uint16_t page,std::uint16_t usage,HidFieldKind kind,
                           std::uint8_t bits,std::int64_t min,std::int64_t max,unsigned channel=0) {
            HidInputField f{};f.kind=kind;f.usage_page=page;f.usage=f.usage_min=f.usage_max=usage;
            f.report_id=1;f.bit_size=bits;f.logical_min=min;f.logical_max=max;
            f.variable=true;f.address=HidFieldAddress::Logical;f.link_collection=0;
            f.control_index=channel;d->fields.push_back(f);
        };
        for(unsigned i=0;i<count;++i)add(9,static_cast<std::uint16_t>(i+1),HidFieldKind::Button,1,0,1,i);
        constexpr std::array<std::uint16_t,6> axes{0x30,0x31,0x33,0x34,0x32,0x35};
        for(unsigned i=0;i<6;++i)add(1,axes[i],HidFieldKind::Axis,
            i<4?16:trigger_limit==255?8:10,i<4?-32768:0,i<4?32767:trigger_limit,i);
        for(const auto usage:{0x90,0x91,0x92,0x93})add(1,usage,HidFieldKind::Button,1,0,1);
        add(1,0x39,HidFieldKind::Hat,4,0,7);d->fields.back().has_null=true;
        return d;
    };
    if(trigger_max==255) {
        if(buttons==10){static const auto d=make(10,255);return d;}
        if(buttons==11){static const auto d=make(11,255);return d;}
    }
    if(trigger_max==1023) {
        if(buttons==11){static const auto d=make(11,1023);return d;}
        if(buttons==12){static const auto d=make(12,1023);return d;}
        if(buttons==15){static const auto d=make(15,1023);return d;}
    }
    return {};
}

inline bool publish(UnifiedPhysicalInputFrame& frame,unsigned trigger_max,
                    std::array<unsigned,2> triggers) {
    if(frame.buttons.size()!=frame.capabilities.button_count || frame.axes.size()!=6 ||
       frame.hats.size()!=1 || frame.hats[0]>15 ||
       triggers[0]>trigger_max || triggers[1]>trigger_max)return false;
    frame.hid_description=description(static_cast<unsigned>(frame.buttons.size()),trigger_max);
    if(!frame.hid_description)return false;
    const auto& d=*frame.hid_description;
    frame.hid_report_fields.clear();frame.hid_report_fields.reserve(d.fields.size());
    const auto emit=[&](std::int64_t logical) {
        const auto index=static_cast<std::uint32_t>(frame.hid_report_fields.size());
        const auto& field=d.fields[index];HidReportFieldValue v{};
        v.field_index=index;v.usage_page=field.usage_page;v.usage=field.usage;
        v.usage_min=field.usage_min;v.usage_max=field.usage_max;
        v.report_id=field.report_id;v.bit_size=field.bit_size;
        v.logical_min=field.logical_min;v.logical_max=field.logical_max;
        v.logical_value=logical;v.variable=true;v.has_null=field.has_null;
        v.valid=logical>=field.logical_min&&logical<=field.logical_max;
        frame.hid_report_fields.push_back(v);
    };
    for(bool pressed:frame.buttons)emit(pressed?1:0);
    for(unsigned i=0;i<4;++i)emit(frame.axes[i]);
    emit(triggers[0]);emit(triggers[1]);
    const unsigned mask=frame.hats[0];
    for(const unsigned bit:{1u,4u,2u,8u})emit((mask&bit)!=0);
    constexpr std::array<std::uint8_t,16> direction{
        8,0,2,1,4,8,3,8,6,7,8,8,5,8,8,8};
    emit(direction[mask]);
    return true;
}
} // namespace mapper::input::protocols::xbox_hid
