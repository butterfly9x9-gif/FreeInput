#pragma once
#include "input/generic_hid.h"
#include "contracts/hid_normalization.h"
#include <map>

namespace mapper::input {
// FreeInput's standard byte ingress. Identity and arrival time are supplied by
// the host; all functional capabilities and values come from the descriptor.
// This class has no translator, vendor, layout preset or mapping dependency.
class HidReportDecoder {
    GenericHidLayout layout_;
    std::shared_ptr<const HidInputDescription> description_;
    UnifiedPhysicalInputFrame state_;
    std::vector<std::uint16_t> fingers_;
    struct Clock { bool initialized{}; double previous{}, elapsed{}; std::uint64_t segment{1}; };
    std::map<std::uint32_t,Clock> clocks_;
public:
    bool configure(std::span<const std::uint8_t> descriptor,const char** error=nullptr) {
        GenericHidLayout next;
        if(!GenericHidLayout::parse(descriptor,next,error))return false;
        return configure(next.description());
    }
    // The OS may expose the descriptor's fields through HidP rather than its
    // original byte encoding. This is the same standard description contract.
    bool configure(const HidInputDescription& supplied) {
        if(supplied.fields.empty() || supplied.fields.size()>4096 || supplied.collections.size()>4096 ||
           supplied.buttons>4096 || supplied.axes>4096 || supplied.hats>4096)return false;
        GenericHidLayout layout;
        const bool bit_addressed=std::all_of(supplied.fields.begin(),supplied.fields.end(),
            [](const auto& f){return f.address==HidFieldAddress::BitOffset;});
        if(bit_addressed && !GenericHidLayout::from_description(supplied,layout))return false;
        for(std::size_t index=0;index<supplied.collections.size();++index) {
            auto node=static_cast<std::uint16_t>(index);
            std::size_t depth=0;
            while(node!=UINT16_MAX) {
                if(node>=supplied.collections.size() || ++depth>supplied.collections.size())return false;
                node=supplied.collections[node].parent;
            }
        }
        auto description=std::make_shared<HidInputDescription>(supplied);
        description->semantic_extension_version=1;
        layout_=std::move(layout);description_=std::move(description);state_={};clocks_.clear();fingers_.clear();
        state_.hid_description=description_;
        state_.buttons.resize(description_->buttons);state_.axes.resize(description_->axes);state_.hats.resize(description_->hats);
        state_.capabilities.button_count=state_.buttons.size();state_.capabilities.axis_count=state_.axes.size();state_.capabilities.hat_count=state_.hats.size();
        for(const auto& field:description_->fields){
            if(!((field.usage_page==0x0d && (field.usage==0x42 || field.usage==0x51)) ||
                 (field.usage_page==1 && (field.usage==0x30 || field.usage==0x31))))continue;
            const auto finger=hid_finger_collection(*description_,field.link_collection);
            if(finger!=UINT16_MAX&&std::find(fingers_.begin(),fingers_.end(),finger)==fingers_.end())fingers_.push_back(finger);
        }
        state_.touch.resize(fingers_.size());state_.capabilities.touch_contacts=fingers_.size();
        for(const auto& field:description_->fields)if(field.usage_page==0x20) {
            if(field.usage>=0x457 && field.usage<=0x459)state_.capabilities.gyro=true;
            if(field.usage>=0x453 && field.usage<=0x455)state_.capabilities.accel=true;
        }
        return true;
    }
    const auto& description() const noexcept {return description_;}
    const auto& frame() const noexcept {return state_;}
    bool decode(std::span<const std::uint8_t> bytes,std::uint64_t arrival,std::uint64_t sequence) {
        if(!description_ || !layout_.decode(bytes,state_,arrival,sequence))return false;
        return normalize(arrival);
    }
    bool accept_fields(const UnifiedPhysicalInputFrame& decoded) {
        if(!description_ || !decoded.valid)return false;
        auto contacts=std::move(state_.touch);
        state_=decoded;
        state_.touch=std::move(contacts);
        return normalize(decoded.timestamp_ns);
    }
private:
    bool normalize(std::uint64_t arrival) {
        state_.hid_description=description_;state_.hid_sensor_sample_times.clear();
        state_.touch.resize(fingers_.size());state_.capabilities.touch_contacts=fingers_.size();
        state_.capabilities.gyro=false;state_.capabilities.accel=false;
        for(const auto& field:description_->fields)if(field.usage_page==0x20) {
            if(field.usage>=0x457 && field.usage<=0x459)state_.capabilities.gyro=true;
            if(field.usage>=0x453 && field.usage<=0x455)state_.capabilities.accel=true;
        }
        for(const auto& value:state_.hid_report_fields) {
            if(!value.valid || value.field_index>=description_->fields.size())continue;
            const auto& field=description_->fields[value.field_index];
            if(field.usage_page!=0x20 || field.usage!=0x529 || field.relative || !field.variable)continue;
            const auto unit=field.unit.value_or(0);
            if((unit&0xfffffff0U)!=0x1000 || (unit&15)<1 || (unit&15)>4)continue;
            auto seconds=hid_physical_value(field,value.logical_value);
            if(!seconds)continue;
            // Repeated timestamp elements in one collection share a clock.
            const auto key=(std::uint32_t(field.report_id)<<16)|field.link_collection;
            auto& clock=clocks_[key];
            double delta=0;
            if(clock.initialized) {
                delta=*seconds-clock.previous;
                if(delta<0) {
                    const auto lo=hid_physical_value(field,field.logical_min);
                    const auto hi=hid_physical_value(field,field.logical_max);
                    const double quantum=field.logical_max>field.logical_min && lo && hi ? (*hi-*lo)/double(field.logical_max-field.logical_min):0;
                    const double period=lo && hi?*hi-*lo+quantum:0;
                    if(period>0 && clock.previous-*seconds>period/2)delta+=period;
                    else {++clock.segment;clock.elapsed=0;delta=0;}
                }
            }
            clock.elapsed+=delta;clock.previous=*seconds;clock.initialized=true;
            if(clock.elapsed<0 || static_cast<long double>(clock.elapsed)*1e9L>=static_cast<long double>(UINT64_MAX))continue;
            state_.hid_sensor_sample_times.push_back({field.link_collection,value.sample_ordinal,arrival,arrival,
                SensorTiming::DeviceClockAnchored,SensorMeasurementTime{static_cast<std::uint64_t>(static_cast<long double>(clock.elapsed)*1e9L+0.5L),clock.segment}});
        }
        for(const auto& touch:normalize_hid_touch(state_)) {
            const auto it=std::find(fingers_.begin(),fingers_.end(),touch.collection_index);
            if(it==fingers_.end())continue;
            auto& contact=state_.touch[it-fingers_.begin()];
            // Reports may update coordinates separately from Tip Switch/ID.
            // Absence of a field is not a release or a reset of contact identity.
            for(const auto& value:state_.hid_report_fields) {
                if(!value.valid || value.field_index>=description_->fields.size())continue;
                const auto& field=description_->fields[value.field_index];
                if(field.usage_page==0x0d && field.usage==0x42 &&
                   hid_finger_collection(*description_,field.link_collection)==touch.collection_index)
                    contact.active=touch.active;
            }
            if(touch.has_contact_id){contact.has_contact_id=true;contact.contact_id=touch.contact_id;}
            if(touch.x)contact.x=*touch.x;if(touch.y)contact.y=*touch.y;
            contact.pressure=contact.active?1.f:0.f;
        }
        return true;
    }
};
}
