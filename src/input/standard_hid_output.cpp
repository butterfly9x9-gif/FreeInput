#include "input/standard_hid_output.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <utility>

namespace mapper::input {
namespace {
bool fail(std::string* error, const char* reason) {
    if (error) *error = reason;
    return false;
}

void item(std::vector<std::uint8_t>& bytes, std::uint8_t prefix,
          std::uint32_t value, unsigned width) {
    bytes.push_back(prefix);
    for (unsigned i=0; i<width; ++i)
        bytes.push_back(static_cast<std::uint8_t>(value >> (8*i)));
}

}

std::shared_ptr<HidInputDescription> numbered_controls_description(std::size_t buttons,std::size_t axes_count,std::size_t hats) {
    if(buttons>4096 || axes_count>4096 || hats>16)return {};
    auto d=std::make_shared<HidInputDescription>();
    d->origin=HidInputDescription::Origin::ProtocolLogical;
    d->numbered_reports=true;
    d->buttons=buttons;d->axes=axes_count;d->hats=hats;
    d->collections.push_back({1,5,UINT16_MAX,0,1});
    const auto add=[&](std::uint16_t page,std::uint16_t usage,HidFieldKind kind,
                       std::uint8_t bits,std::int64_t min,std::int64_t max,unsigned channel) {
        HidInputField f{};f.address=HidFieldAddress::Logical;f.report_id=1;
        f.usage_page=page;f.usage=f.usage_min=f.usage_max=usage;
        f.link_collection=0;f.kind=kind;f.bit_size=bits;
        f.logical_min=min;f.logical_max=max;f.control_index=channel;f.variable=true;
        d->fields.push_back(f);
    };
    for(unsigned i=0;i<d->buttons;++i)
        add(9,static_cast<std::uint16_t>(i+1),HidFieldKind::Button,1,0,1,i);
    constexpr std::array<std::uint16_t,9> axes{0x30,0x31,0x33,0x34,0x32,0x35,0x36,0x37,0x38};
    for(unsigned i=0;i<d->axes;++i)
        add(1,axes[i%axes.size()],HidFieldKind::Axis,16,-32768,32767,i);
    for(unsigned i=0;i<d->hats;++i) {
        add(1,0x39,HidFieldKind::Hat,4,0,7,i);
        d->fields.back().has_null=true;
    }
    return d;
}

namespace {
std::shared_ptr<const HidInputDescription> numbered_description(const UnifiedPhysicalInputFrame& frame) {
    if(frame.capabilities.gyro || frame.capabilities.accel || frame.capabilities.touch_contacts)return {};
    return numbered_controls_description(frame.buttons.size(),frame.axes.size(),frame.hats.size());
}
bool representable(std::int64_t value, std::uint8_t bits, bool signed_value) {
    if (!bits || bits>32) return false;
    if (signed_value) {
        const auto bound=std::int64_t{1}<<(bits-1);
        return value>=-bound && value<bound;
    }
    return value>=0 && static_cast<std::uint64_t>(value)<(std::uint64_t{1}<<bits);
}

std::optional<std::int64_t> null_value(const HidInputField& f) {
    if(!f.has_null)return {};
    const bool sign=f.logical_min<0;
    if(representable(f.logical_min-1,f.bit_size,sign))return f.logical_min-1;
    if(representable(f.logical_max+1,f.bit_size,sign))return f.logical_max+1;
    return {};
}

std::uint8_t hat_value(std::uint8_t mask) {
    constexpr std::array<std::uint8_t,16> direction{
        8,0,2,1,4,8,3,8,6,7,8,8,5,8,8,8};
    return mask<direction.size()?direction[mask]:8;
}

} // namespace

std::unique_ptr<StandardHidOutput> StandardHidOutput::create(
    const UnifiedPhysicalInputFrame& first, std::string* error) {
    auto result=std::unique_ptr<StandardHidOutput>(new StandardHidOutput);
    if(!result->prepare(first,error))return {};
    return result;
}

bool StandardHidOutput::prepare(const UnifiedPhysicalInputFrame& first,std::string* error) {
    if(!first.valid || first.buttons.size()!=first.capabilities.button_count ||
       first.axes.size()!=first.capabilities.axis_count ||
       first.hats.size()!=first.capabilities.hat_count)
        return fail(error,"invalid Input frame shape");
    source_description_=first.hid_description;
    legacy_=!source_description_;
    effective_description_=legacy_?numbered_description(first):source_description_;
    if(!effective_description_ || effective_description_->fields.empty() ||
       effective_description_->collections.empty() ||
       effective_description_->fields.size()>4096 ||
       effective_description_->collections.size()>4096)
        return fail(error,"no exportable HID Input declaration");
    // A private-protocol touchpad already publishes individual standard Finger
    // items. Declare the standard report-level count too; no private contact
    // index or synthetic touch position is needed by an independent consumer.
    if(!legacy_ && effective_description_->origin==HidInputDescription::Origin::ProtocolLogical) {
        const auto& source=*effective_description_;
        for(std::uint16_t pad=0;pad<source.collections.size();++pad) {
            const auto& c=source.collections[pad];
            if(c.parent!=UINT16_MAX || c.usage_page!=0x0d || c.usage!=0x05)continue;
            std::uint16_t fingers{};
            std::optional<std::uint8_t> report_id;
            for(std::uint16_t node=0;node<source.collections.size();++node)
                if(source.collections[node].parent==pad &&
                   source.collections[node].usage_page==0x0d &&
                   source.collections[node].usage==0x22) {
                    ++fingers;
                    for(const auto& f:source.fields)if(f.link_collection==node) {
                        if(!report_id)report_id=f.report_id;
                        else if(*report_id!=f.report_id) return fail(error,"touch fingers use different Report IDs");
                    }
                }
            const auto already=std::any_of(source.fields.begin(),source.fields.end(),
                [&](const HidInputField& f){return f.link_collection==pad &&
                    f.usage_page==0x0d && f.usage==0x54;});
            if(fingers<2 || fingers>255 || !report_id || already)continue;
            auto expanded=std::make_shared<HidInputDescription>(source);
            HidInputField count{};
            count.address=HidFieldAddress::Logical;count.kind=HidFieldKind::Unsupported;
            count.usage_page=0x0d;count.usage=count.usage_min=count.usage_max=0x54;
            count.report_id=*report_id;count.bit_size=8;count.logical_max=fingers;
            count.link_collection=pad;count.variable=true;
            contact_count_field_=static_cast<std::uint32_t>(expanded->fields.size());
            expanded->fields.push_back(count);
            effective_description_=std::move(expanded);
            break;
        }
    }
    // Sensor Timestamp is an ordinary Sensor Page field (0x0529). Export only
    // an actual device-clock measurement; absent/estimated time is HID Null.
    // Microseconds wrap at 2^32-1 (the remaining code represents Null).
    if(!legacy_ && effective_description_->origin==HidInputDescription::Origin::ProtocolLogical) {
        auto expanded=std::make_shared<HidInputDescription>(*effective_description_);
        const auto original_count=expanded->fields.size();
        for(std::size_t i=0;i<original_count;++i) {
            const auto f=expanded->fields[i];
            if(f.usage_page!=0x20 || (f.usage!=0x457 && f.usage!=0x453))continue;
            if(std::any_of(expanded->fields.begin(),expanded->fields.end(),[&](const auto& t){
                return t.usage_page==0x20 && t.usage==0x529 && t.link_collection==f.link_collection && t.report_id==f.report_id;
            }))continue;
            HidInputField t;
            t.address=HidFieldAddress::Logical;t.variable=true;t.has_null=true;
            t.usage_page=0x20;t.usage=t.usage_min=t.usage_max=0x529;
            t.link_collection=f.link_collection;t.report_id=f.report_id;
            t.report_count=f.report_count;t.bit_size=32;t.logical_max=UINT32_MAX-1;
            t.unit=0x1001;t.unit_exponent=-6;
            timestamp_fields_.push_back(static_cast<std::uint32_t>(expanded->fields.size()));
            expanded->fields.push_back(t);
        }
        effective_description_=std::move(expanded);
    }
    capabilities_=first.capabilities;
    const auto& d=*effective_description_;
    bool zero_id=false,nonzero_id=false;
    std::vector<std::uint8_t> bytes;
    bytes.reserve(d.fields.size()*42);
    // Emission order is the new descriptor's field order, not private wire
    // order or HidP DataIndex order. The same order defines bit packing below.
    const auto visit=[&](auto&& self,std::uint16_t index)->bool {
        const auto& c=d.collections[index];
        if(!c.usage_page || !c.usage || c.type>6)
            return fail(error,"unsupported HID Collection identity/type");
        item(bytes,0x06,c.usage_page,2);item(bytes,0x0a,c.usage,2);
        item(bytes,0xa1,c.type,1);
        for(std::uint32_t field_index=0;field_index<d.fields.size();++field_index) {
            const auto& f=d.fields[field_index];
            if(f.link_collection!=index)continue;
            const unsigned count=f.address==HidFieldAddress::Logical?f.report_count:1;
            if(!f.usage_page || (f.variable && !f.usage) || !count || count>4096 ||
               !f.bit_size || f.bit_size>32 || f.logical_min>f.logical_max ||
               !representable(f.logical_min,f.bit_size,f.logical_min<0) ||
               !representable(f.logical_max,f.bit_size,f.logical_min<0) ||
               (f.physical_min.has_value()!=f.physical_max.has_value()) ||
               (f.physical_min && (*f.physical_min>*f.physical_max ||
                    !representable(*f.physical_min,32,*f.physical_min<0) ||
                    !representable(*f.physical_max,32,*f.physical_min<0))) ||
               (f.unit_exponent && (*f.unit_exponent < -8 || *f.unit_exponent > 7)))
                return fail(error,"unsupported or inconsistent HID Input field");
            if(f.report_id)nonzero_id=true;else zero_id=true;
            auto layout=std::find_if(layouts_.begin(),layouts_.end(),
                [&](const Layout& l){return l.id==f.report_id;});
            if(layout==layouts_.end()) {
                layouts_.push_back({f.report_id,0,{}});
                layout=std::prev(layouts_.end());
            }
            if(static_cast<std::uint64_t>(layout->bits)+count*f.bit_size>65536)
                return fail(error,"HID Input report exceeds 8192-byte safety bound");
            bytes.push_back(0xa4); // Global Push: optional Unit/ranges must not leak.
            item(bytes,0x06,f.usage_page,2);
            if(!f.variable && !f.array_usages.empty()){
                for(auto usage:f.array_usages)item(bytes,0x0b,usage,4);
            } else if(!f.variable && f.usage_max>=f.usage_min) {
                item(bytes,0x1a,f.usage_min,2);item(bytes,0x2a,f.usage_max,2);
            } else item(bytes,0x0a,f.usage,2);
            item(bytes,0x17,static_cast<std::uint32_t>(f.logical_min),4);
            item(bytes,0x27,static_cast<std::uint32_t>(f.logical_max),4);
            if(f.physical_min) {
                item(bytes,0x37,static_cast<std::uint32_t>(*f.physical_min),4);
                item(bytes,0x47,static_cast<std::uint32_t>(*f.physical_max),4);
            }
            if(f.unit_exponent)item(bytes,0x55,static_cast<std::uint8_t>(*f.unit_exponent)&15U,1);
            if(f.unit)item(bytes,0x67,*f.unit,4);
            if(f.report_id)item(bytes,0x85,f.report_id,1);
            item(bytes,0x75,f.bit_size,1);
            if(count<=255)item(bytes,0x95,count,1);
            else item(bytes,0x96,count,2);
            item(bytes,0x81,(f.variable?2U:0U)|(f.relative?4U:0U)|(f.has_null?0x40U:0U),1);
            bytes.push_back(0xb4); // Global Pop
            for(std::uint16_t ordinal=0;ordinal<count;++ordinal) {
                layout->slots.push_back({field_index,ordinal,layout->bits,f.bit_size});
                layout->bits+=f.bit_size;
            }
        }
        for(std::uint16_t child=0;child<d.collections.size();++child)
            if(d.collections[child].parent==index && !self(self,child))return false;
        bytes.push_back(0xc0);
        return true;
    };
    for(std::uint16_t root=0;root<d.collections.size();++root)
        if(d.collections[root].parent==UINT16_MAX && !visit(visit,root))return false;
    if(layouts_.empty() || (zero_id && nonzero_id))
        return fail(error,"missing or mixed HID Report IDs");
    for(const auto& f:d.fields)
        if(f.link_collection>=d.collections.size())
            return fail(error,"HID field is outside Collection tree");
    numbered_=nonzero_id;
    descriptor_=std::make_shared<const std::vector<std::uint8_t>>(std::move(bytes));
    return true;
}

bool StandardHidOutput::accepts(const UnifiedPhysicalInputFrame& f) const noexcept {
    return f.valid && f.hid_description==source_description_ &&
           f.buttons.size()==capabilities_.button_count &&
           f.axes.size()==capabilities_.axis_count &&
           f.hats.size()==capabilities_.hat_count &&
           f.capabilities.button_count==capabilities_.button_count &&
           f.capabilities.axis_count==capabilities_.axis_count &&
           f.capabilities.hat_count==capabilities_.hat_count;
}

bool StandardHidOutput::encode(const UnifiedPhysicalInputFrame& frame,
                               freehid::Report& output,std::string* error) const {
    if(!accepts(frame))return fail(error,"HID declaration or capabilities changed within session");
    const auto& d=*effective_description_;
    std::vector<HidReportFieldValue> legacy_values;
    std::vector<HidReportFieldValue> expanded_values;
    const auto* values=&frame.hid_report_fields;
    if(legacy_) {
        legacy_values.reserve(d.fields.size());
        for(std::uint32_t i=0;i<d.fields.size();++i) {
            const auto& f=d.fields[i];
            std::int64_t logical{};
            if(f.kind==HidFieldKind::Button)logical=frame.buttons.at(f.control_index)?1:0;
            else if(f.kind==HidFieldKind::Axis)logical=frame.axes.at(f.control_index);
            else if(f.kind==HidFieldKind::Hat)logical=hat_value(frame.hats.at(f.control_index));
            HidReportFieldValue v{};v.field_index=i;v.usage_page=f.usage_page;v.usage=f.usage;
            v.usage_min=f.usage_min;v.usage_max=f.usage_max;v.report_id=f.report_id;
            v.bit_size=f.bit_size;v.logical_min=f.logical_min;v.logical_max=f.logical_max;
            v.logical_value=logical;v.variable=true;v.has_null=f.has_null;
            v.valid=logical>=f.logical_min && logical<=f.logical_max;
            legacy_values.push_back(v);
        }
        values=&legacy_values;
    }
    if(contact_count_field_) {
        expanded_values=*values;
        const auto& f=effective_description_->fields[*contact_count_field_];
        HidReportFieldValue v{};
        v.field_index=*contact_count_field_;v.usage_page=f.usage_page;v.usage=f.usage;
        v.usage_min=f.usage_min;v.usage_max=f.usage_max;v.report_id=f.report_id;
        v.bit_size=f.bit_size;v.logical_min=f.logical_min;v.logical_max=f.logical_max;
        v.logical_value=std::count_if(frame.touch.begin(),frame.touch.end(),
            [](const TouchContact& contact){return contact.active;});
        v.variable=true;
        if(v.logical_value>f.logical_max)
            return fail(error,"active touch count exceeds declared fingers");
        expanded_values.push_back(v);values=&expanded_values;
    }
    if(!timestamp_fields_.empty() && !values->empty()) {
        if(values!=&expanded_values)expanded_values=*values;
        const auto report_id=values->front().report_id;
        values=&expanded_values;
        for(const auto index:timestamp_fields_) {
            const auto& f=effective_description_->fields[index];
            if(f.report_id!=report_id)continue;
            for(std::uint16_t ordinal=0;ordinal<f.report_count;++ordinal) {
                HidReportFieldValue v;
                v.field_index=index;v.usage_page=f.usage_page;v.usage=f.usage;
                v.usage_min=f.usage_min;v.usage_max=f.usage_max;v.report_id=f.report_id;
                v.bit_size=f.bit_size;v.logical_min=f.logical_min;v.logical_max=f.logical_max;
                v.variable=true;v.has_null=true;v.sample_ordinal=ordinal;
                v.valid=false;
                for(const auto& time:frame.hid_sensor_sample_times)
                    if(time.collection_index==f.link_collection && time.sample_ordinal==ordinal &&
                       time.timing==SensorTiming::DeviceClockAnchored && time.measurement_time) {
                        v.logical_value=(time.measurement_time->timestamp_ns/1000)%UINT32_MAX;
                        v.valid=true;break;
                    }
                expanded_values.push_back(v);
            }
        }
    }
    if(values->empty())return fail(error,"HID report contains no Input fields");
    const auto id=values->front().report_id;
    const auto layout=std::find_if(layouts_.begin(),layouts_.end(),
        [&](const Layout& l){return l.id==id;});
    if(layout==layouts_.end())return fail(error,"undeclared HID Report ID");
    std::vector<std::uint8_t> report((layout->bits+7)/8+(numbered_?1:0));
    if(numbered_)report[0]=id;
    std::vector<bool> seen(layout->slots.size());
    for(const auto& v:*values) {
        if(v.report_id!=id || v.field_index>=d.fields.size())
            return fail(error,"mixed Report ID or invalid HID field index");
        const auto& f=d.fields[v.field_index];
        if(v.usage_page!=f.usage_page || v.usage!=f.usage ||
           v.logical_min!=f.logical_min || v.logical_max!=f.logical_max ||
           v.bit_size!=f.bit_size || v.relative!=f.relative ||
           v.variable!=f.variable || v.has_null!=f.has_null)
            return fail(error,"reported HID value differs from its declaration");
        const auto slot=std::find_if(layout->slots.begin(),layout->slots.end(),
            [&](const Slot& s){return s.field==v.field_index && s.ordinal==v.sample_ordinal;});
        if(slot==layout->slots.end())return fail(error,"undeclared HID sample ordinal");
        const auto slot_index=static_cast<std::size_t>(slot-layout->slots.begin());
        if(seen[slot_index])return fail(error,"duplicate HID Input item");
        seen[slot_index]=true;
        const auto logical=v.valid?std::optional<std::int64_t>{v.logical_value}:null_value(f);
        if(!logical || (v.valid && (*logical<f.logical_min || *logical>f.logical_max)) ||
           !representable(*logical,f.bit_size,f.logical_min<0))
            return fail(error,"HID logical value has no valid wire encoding");
        const auto raw=static_cast<std::uint64_t>(*logical);
        for(unsigned bit=0;bit<slot->bits;++bit)
            if((raw>>bit)&1U)
                report[(numbered_?1:0)+(slot->bit_offset+bit)/8] |=
                    static_cast<std::uint8_t>(1U<<((slot->bit_offset+bit)%8));
    }
    for(std::size_t i=0;i<layout->slots.size();++i)if(!seen[i]) {
        const auto& slot=layout->slots[i];
        const auto& f=d.fields[slot.field];
        const auto empty=null_value(f);
        if(!empty)return fail(error,"missing non-null HID Input item");
        const auto raw=static_cast<std::uint64_t>(*empty);
        for(unsigned bit=0;bit<slot.bits;++bit)
            if((raw>>bit)&1U)
                report[(numbered_?1:0)+(slot.bit_offset+bit)/8] |=
                    static_cast<std::uint8_t>(1U<<((slot.bit_offset+bit)%8));
    }
    freehid::Report result;
    result.descriptor=descriptor_;
    result.bytes=std::move(report);
    output=std::move(result);
    return true;
}

} // namespace mapper::input
