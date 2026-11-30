#include "input/joycon_pair.h"

#include <algorithm>
#include <utility>

namespace mapper::input {
namespace {
bool same(const DeviceIdentity& a,const DeviceIdentity& b) noexcept {
    return a.vendor_id==b.vendor_id && a.product_id==b.product_id &&
           a.version==b.version && a.usage_page==b.usage_page && a.usage==b.usage &&
           a.interface_number==b.interface_number && a.bus==b.bus;
}
std::size_t full_field_count(const HidInputDescription& d) {
    return static_cast<std::size_t>(std::count_if(d.fields.begin(),d.fields.end(),
        [](const auto& f){return f.report_id==1;}));
}
std::size_t control_count(const HidInputDescription& d) {
    return d.buttons+d.axes+d.hats;
}
}
std::shared_ptr<const HidInputDescription> joycon_pair_description(const HidInputDescription& left,
                                                             const HidInputDescription& right) {
    if(!full_field_count(left)||!full_field_count(right))return {};
    auto result=std::make_shared<HidInputDescription>();
    result->origin=HidInputDescription::Origin::ProtocolLogical;
    result->semantic_extension_version=1;
    result->buttons=left.buttons+right.buttons;
    result->axes=left.axes+right.axes;
    result->hats=left.hats+right.hats;
    const auto append=[&](const HidInputDescription& member,bool right_side){
        const auto collection_offset=static_cast<std::uint16_t>(result->collections.size());
        for(auto collection:member.collections) {
            if(collection.parent!=UINT16_MAX)collection.parent+=collection_offset;
            // The identical Usage on the two physical members has a separate
            // logical instance; the first-level collection is never merged.
            if(right_side && collection.parent==UINT16_MAX)collection.instance=1;
            result->collections.push_back(collection);
        }
        for(auto field:member.fields)if(field.report_id==1) {
            field.report_id=1;field.address=HidFieldAddress::Logical;
            if(field.link_collection!=UINT16_MAX)field.link_collection+=collection_offset;
            if(right_side) {
                if(field.kind==HidFieldKind::Button)field.control_index+=left.buttons;
                else if(field.kind==HidFieldKind::Axis)field.control_index+=left.axes;
                else if(field.kind==HidFieldKind::Hat)field.control_index+=left.hats;
            }
            result->fields.push_back(field);
        }
    };
    append(left,false);append(right,true);
    return result;
}
bool compatible_joycon_pair(ProtocolDriver::PairRole lr,
                            ProtocolDriver::PairRole rr) noexcept {
    using Role=ProtocolDriver::PairRole;
    return (lr==Role::JoyCon1Left && rr==Role::JoyCon1Right) ||
           (lr==Role::JoyCon2Left && rr==Role::JoyCon2Right);
}
JoyConPair::JoyConPair(PairMember left,PairMember right,DeviceIdentity logical_identity)
    :left_(std::move(left)),right_(std::move(right)),logical_identity_(logical_identity) {}

bool JoyConPair::valid() const noexcept {
    return left_.instance && right_.instance && left_.instance!=right_.instance &&
           !left_.physical_id.empty() && !right_.physical_id.empty() &&
           left_.physical_id!=right_.physical_id &&
           !same(left_.identity,right_.identity) &&
           !same(logical_identity_,left_.identity) && !same(logical_identity_,right_.identity);
}
PairFeedStatus JoyConPair::feed(std::uint64_t instance,const UnifiedPhysicalInputFrame& frame,
                               UnifiedPhysicalInputFrame& output) {
    // The Joy-Con pair contract has no source-qualified touch contact ID.
    // Reject such a future variant instead of silently merging ambiguous IDs.
    if(!valid() || !valid_frame_shape(frame) || frame.capabilities.touch_contacts)
        return PairFeedStatus::InvalidSource;
    auto* slot=instance==left_.instance ? &left_state_ : instance==right_.instance ? &right_state_ : nullptr;
    const auto* member_id=instance==left_.instance ? &left_.identity : instance==right_.instance ? &right_.identity : nullptr;
    if(!slot || !same(frame.identity,*member_id))return PairFeedStatus::InvalidSource;
    if(*slot && (frame.sequence<=(*slot)->sequence || frame.timestamp_ns<(*slot)->timestamp_ns))
        return PairFeedStatus::OutOfOrder;
    *slot=frame;
    if(!left_state_ || !right_state_)return PairFeedStatus::Waiting;

    // Only the newly arrived report contributes sensor samples and raw HID
    // values. The other member contributes persistent numbered control state.
    // Both complete member snapshots remain available for per-side metadata.
    output=frame;
    output.identity=logical_identity_;
    output.sequence=++sequence_;
    // Independent readers can publish in an order different from their Host
    // observation timestamps. The combined logical session has one monotonic
    // delivery clock; current-member sensor metadata retains its actual Host
    // arrival and its independent measurement clock below.
    output.timestamp_ns=published_ ? std::max(last_timestamp_,frame.timestamp_ns) : frame.timestamp_ns;
    output.buttons=left_state_->buttons;
    output.buttons.insert(output.buttons.end(),right_state_->buttons.begin(),right_state_->buttons.end());
    output.axes=left_state_->axes;
    output.axes.insert(output.axes.end(),right_state_->axes.begin(),right_state_->axes.end());
    output.hats=left_state_->hats;
    output.hats.insert(output.hats.end(),right_state_->hats.begin(),right_state_->hats.end());
    output.touch.clear();
    output.capabilities.button_count=output.buttons.size();
    output.capabilities.axis_count=output.axes.size();
    output.capabilities.hat_count=output.hats.size();
    output.capabilities.touch_contacts=output.touch.size();
    output.capabilities.gyro=left_state_->capabilities.gyro||right_state_->capabilities.gyro;
    output.capabilities.accel=left_state_->capabilities.accel||right_state_->capabilities.accel;
    output.capabilities.battery=false; // two physical batteries remain per-member
    output.capabilities.rumble=output.capabilities.feedback_low_high=
        left_state_->capabilities.feedback_low_high && right_state_->capabilities.feedback_low_high;
    output.capabilities.led=false;
    output.battery={};
    if(left_state_->hid_description && right_state_->hid_description) {
        if(!hid_description_)
            hid_description_=joycon_pair_description(*left_state_->hid_description,
                                              *right_state_->hid_description);
        output.hid_description=hid_description_;
        output.hid_report_fields.clear();output.hid_sensor_sample_times.clear();
        if(hid_description_) {
            bool incomplete_report{};
            const auto add_values=[&](const UnifiedPhysicalInputFrame& member,bool right_side,
                                      bool current_report) {
                const auto& d=*member.hid_description;
                const auto controls=control_count(d);
                const auto offset=right_side?full_field_count(*left_state_->hid_description):0;
                const auto collection_offset=right_side?left_state_->hid_description->collections.size():0;
                if(member.hid_report_fields.size()<controls){incomplete_report=true;return;}
                const auto report=member.hid_report_fields.front().report_id;
                const auto block=std::find_if(d.fields.begin(),d.fields.end(),[&](const auto& f){
                    return f.report_id==report;});
                if(block==d.fields.end()){incomplete_report=true;return;}
                const auto base=static_cast<std::size_t>(block-d.fields.begin());
                for(const auto& value:member.hid_report_fields) {
                    const auto relative=std::size_t(value.field_index)-base;
                    const auto index=offset+relative;
                    if(index>=hid_description_->fields.size())continue;
                    auto item=value;item.field_index=static_cast<std::uint32_t>(index);
                    item.report_id=1;
                    if(relative>=controls && !current_report) {
                        const auto& field=hid_description_->fields[index];
                        // The other Joy-Con contributes held absolute controls,
                        // but not a second copy of its previous IMU batch or
                        // diagnostic wire report. Its HID slots are Null.
                        if(!field.has_null){incomplete_report=true;return;}
                        item.logical_value=field.logical_min<0 ? field.logical_min-1 : field.logical_max+1;
                        item.valid=false;
                        item.engineering_value.reset();
                        item.engineering_unit=HidReportFieldValue::EngineeringUnit::None;
                        item.protocol_value_before_projection.reset();
                    }
                    output.hid_report_fields.push_back(item);
                }
                if(current_report)for(auto stamp:member.hid_sensor_sample_times) {
                    stamp.collection_index=static_cast<std::uint16_t>(stamp.collection_index+collection_offset);
                    output.hid_sensor_sample_times.push_back(stamp);
                }
            };
            add_values(*left_state_,false,instance==left_.instance);
            add_values(*right_state_,true,instance==right_.instance);
            if(incomplete_report)return PairFeedStatus::InvalidSource;
        }
    } else {
        // A non-HID-v1 pair remains on its established numbered projection;
        // never publish one member's declaration as the pair's declaration.
        output.hid_description.reset();output.hid_report_fields.clear();
        output.hid_sensor_sample_times.clear();
    }
    last_timestamp_=output.timestamp_ns;
    published_=true;
    return valid_frame_shape(output) ? PairFeedStatus::Published : PairFeedStatus::InvalidSource;
}
bool JoyConPair::disconnect(std::uint64_t instance) noexcept {
    if(instance!=left_.instance && instance!=right_.instance)return false;
    const bool was_published=published_;
    reset();
    return was_published;
}
void JoyConPair::reset() noexcept {
    left_state_.reset();right_state_.reset();hid_description_.reset();
    sequence_=last_timestamp_=0;published_=false;
}
const UnifiedPhysicalInputFrame* JoyConPair::member(std::uint64_t instance) const noexcept {
    const auto* slot=instance==left_.instance ? &left_state_ : instance==right_.instance ? &right_state_ : nullptr;
    return slot&&*slot ? &**slot : nullptr;
}
} // namespace mapper::input
