#include "contracts/hid_units.h"
#include <algorithm>
#include "core/raw_imu.h"
#include "core/state/input_state.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <numbers>
#include <set>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>

namespace mapper::core {
namespace {
auto identity_tuple(const SourceKey& key) noexcept {
    const auto& d = key.identity;
    return std::tuple(d.vendor_id, d.product_id, d.version, d.usage_page, d.usage,
                      d.interface_number, d.bus, key.instance);
}
bool same_source(const SourceKey& a, const SourceKey& b) noexcept { return !(a < b) && !(b < a); }
std::optional<std::int32_t> channel_value(const input::UnifiedPhysicalInputFrame& f,
                                        SourceKind kind, std::size_t index) noexcept {
    switch (kind) {
    case SourceKind::Button: if (index < f.buttons.size()) return f.buttons[index] ? 1 : 0; break;
    case SourceKind::Axis: if (index < f.axes.size()) return f.axes[index]; break;
    case SourceKind::Hat: if (index < f.hats.size()) return f.hats[index]; break;
    case SourceKind::Sensor: break; // requires a standard HID field identity and unit
    case SourceKind::TouchRegion: case SourceKind::TouchClickRegion: break;
    }
    return {};
}
}
// Consumer-side shape validation depends only on shared contract types.
bool valid_physical_frame(const input::UnifiedPhysicalInputFrame& f, bool consumer_timing) noexcept {
    if (!f.valid || f.buttons.size() != f.capabilities.button_count ||
        f.axes.size() != f.capabilities.axis_count || f.hats.size() != f.capabilities.hat_count ||
        f.touch.size() != f.capabilities.touch_contacts) return false;
    for (auto hat : f.hats) if (hat > 15) return false;
    if (!f.hid_description && !f.hid_report_fields.empty()) return false;
    if (!f.hid_description && !f.hid_sensor_sample_times.empty()) return false;
    if (f.hid_description) {
        const auto& description = *f.hid_description;
        if (description.fields.empty() || description.fields.size() > 4096 ||
            description.collections.size() > 4096 ||
            description.semantic_extension_version > 1) return false;
        for (const auto& field : description.fields)
            if (field.logical_max < field.logical_min ||
                (!description.collections.empty() && field.link_collection != UINT16_MAX &&
                 field.link_collection >= description.collections.size())) return false;
        const auto report_id = f.hid_report_fields.empty() ? std::optional<std::uint8_t>{} :
            std::optional<std::uint8_t>{f.hid_report_fields.front().report_id};
        for (const auto& value : f.hid_report_fields) {
            if (value.field_index >= description.fields.size()) return false;
            const auto& field = description.fields[value.field_index];
            if (value.report_id != *report_id ||
                value.usage_page != field.usage_page || value.usage != field.usage ||
                value.usage_min != field.usage_min || value.usage_max != field.usage_max ||
                value.report_id != field.report_id || value.logical_min != field.logical_min ||
                value.logical_max != field.logical_max || value.relative != field.relative ||
                value.bit_size != field.bit_size || value.variable != field.variable ||
                value.has_null != field.has_null ||
                (value.valid && (value.logical_value < field.logical_min ||
                                 value.logical_value > field.logical_max)) ||
                (value.engineering_value && !std::isfinite(*value.engineering_value)) ||
                ((value.engineering_value || value.protocol_value_before_projection) &&
                 description.semantic_extension_version != 1) ||
                (value.engineering_value.has_value() !=
                 (value.engineering_unit != input::HidReportFieldValue::EngineeringUnit::None))) return false;
        }
        if(!consumer_timing && !f.hid_sensor_sample_times.empty() && description.semantic_extension_version!=1) return false;
        for(std::size_t i=0;i<f.hid_sensor_sample_times.size();++i) {
            const auto& stamp=f.hid_sensor_sample_times[i];
            if((stamp.collection_index>=description.collections.size() && !(consumer_timing && stamp.collection_index==UINT16_MAX)) ||
               stamp.timestamp_ns>stamp.source_arrival_timestamp_ns ||
               stamp.source_arrival_timestamp_ns>f.timestamp_ns ||
               (stamp.measurement_time && (!stamp.measurement_time->segment ||
                   stamp.timing==input::SensorTiming::Unspecified))) return false;
            for(std::size_t j=0;j<i;++j)
                if(f.hid_sensor_sample_times[j].collection_index==stamp.collection_index &&
                   f.hid_sensor_sample_times[j].sample_ordinal==stamp.sample_ordinal) return false;
        }
    }
    std::uint64_t previous{};
    for (const auto& s : f.sensor_samples) {
        if(s.measurement_time && (!s.measurement_time->segment ||
           (s.timing!=input::SensorTiming::DeviceClockAnchored &&
            s.timing!=input::SensorTiming::ArrivalEstimated)))return false;
        if (s.timestamp_ns < previous || s.timestamp_ns > s.source_arrival_timestamp_ns ||
            s.source_arrival_timestamp_ns > f.timestamp_ns) return false;
        previous = s.timestamp_ns;
    }
    return f.sensor_samples.empty() || f.sensor_timestamp_ns == f.sensor_samples.back().timestamp_ns;
}
bool SourceKey::operator<(const SourceKey& other) const noexcept { return identity_tuple(*this) < identity_tuple(other); }
ChannelState SourceState::channel(SourceKind kind, std::size_t index) const noexcept {
    ChannelState result;
    const auto now = channel_value(current, kind, index);
    const auto before = previous ? channel_value(*previous, kind, index) : std::nullopt;
    result.valid = now.has_value(); result.previous_valid = before.has_value();
    result.value = now.value_or(0); result.previous = before.value_or(0);
    result.changed = result.valid && (!result.previous_valid || result.value != result.previous);
    if (kind == SourceKind::Button) {
        result.held = result.valid && result.value != 0;
        result.pressed = result.held && (!result.previous_valid || result.previous == 0);
        result.released = result.previous_valid && result.previous != 0 && (!result.valid || result.value == 0);
    }
    return result;
}
std::optional<std::size_t> SourceState::field_index(const HidFieldSelector& selector) const noexcept {
    if (!current.hid_description) return {};
    const auto& description = *current.hid_description;
    std::uint16_t occurrence = 0;
    for (std::size_t i = 0; i < description.fields.size(); ++i) {
        const auto& field = description.fields[i];
        if ((field.variable ? field.usage_page!=selector.usage_page || field.usage != selector.usage :
             !input::hid_array_contains(field,selector.usage_page,selector.usage)) ||
            field.report_id != selector.report_id) continue;
        auto node = field.link_collection;
        bool path_matches = true;
        for (std::size_t part = selector.collection_path.size(); part > 0; --part) {
            if (node >= description.collections.size()) { path_matches = false; break; }
            const auto& actual = description.collections[node];
            const auto& wanted = selector.collection_path[part - 1];
            if (actual.usage_page != wanted.usage_page || actual.usage != wanted.usage ||
                actual.instance != wanted.instance) { path_matches = false; break; }
            node = actual.parent;
        }
        if (!path_matches || node != UINT16_MAX) continue;
        if (occurrence++ == selector.occurrence) return i;
    }
    return {};
}

ChannelState SourceState::digital_channel(const SourceReference& ref) const {
    auto v=channel(ref);
    if(ref.kind==SourceKind::Hat) {
        const bool before=v.previous_valid && (v.previous&ref.hat_mask)!=0;
        v.held=v.valid && (v.value&ref.hat_mask)!=0;
        v.pressed=v.changed&&v.held&&!before;v.released=(v.changed||!v.valid)&&before&&!v.held;
    }
    return v;
}
ChannelState SourceState::channel(const SourceReference& ref) const {
    if (!ref.hid) return channel(ref.kind, ref.channel);
    ChannelState result;
    const auto index = field_index(*ref.hid);
    if (!index || *index >= hid_values.size()) return result;
    const auto& field = current.hid_description->fields[*index];
    if(field.variable && !hid_values[*index])return result;
    if (ref.kind == SourceKind::Sensor) {
        if (!field.variable || field.relative || field.usage_page != 0x20 ||
            !((field.usage >= 0x453 && field.usage <= 0x455) ||
              (field.usage >= 0x457 && field.usage <= 0x459)) ||
            *index >= hid_values.size() || !hid_values[*index])
            return result;
        const auto gyro = field.usage >= 0x457;
        input::HidReportFieldValue value{};
        value.logical_value=*hid_values[*index];
        const auto si=input::hid_quantity_si(field,value.logical_value,gyro?input::HidQuantity::AngularVelocity:input::HidQuantity::Acceleration);
        if(!si) return result;
        const double micro=std::round(double(*si)*1'000'000.0);
        if(!std::isfinite(micro) || micro<INT32_MIN || micro>INT32_MAX) return result;
        result.valid=true;result.value=static_cast<std::int32_t>(micro);
        return result; // most recent real value; SDK may hold it until the next source sample
    }
    // Relative fields are events. They must never become a held/absolute
    // channel or replay on a deadline/profile replacement.
    if (field.relative) return result;
    if (!field.variable) {
        if (ref.kind != SourceKind::Button) return result;
        // HID array items select a Usage by *value*. Any slot in this one
        // declared array can hold the selected Usage; the descriptor defines the selector values.
        const auto span=std::min<std::size_t>(field.report_count,
            current.hid_description->fields.size()-*index);
        bool updated{};
        for(std::size_t slot=0;slot<span;++slot) {
            const auto at=*index+slot;
            const auto& item=current.hid_description->fields[at];
            if(item.variable || item.array_slot!=field.array_slot+slot || item.usage_page!=field.usage_page ||
               item.usage_min!=field.usage_min || item.usage_max!=field.usage_max || item.array_usages!=field.array_usages ||
               item.report_id!=field.report_id || item.link_collection!=field.link_collection) break;
            result.held |= at<hid_values.size() && hid_values[at] &&
                input::hid_array_usage(item,*hid_values[at])==std::optional((std::uint32_t(ref.hid->usage_page)<<16)|ref.hid->usage);
            result.previous |= previous.has_value() && at<hid_previous_values.size() &&
                input::hid_array_usage(item,hid_previous_values[at])==std::optional((std::uint32_t(ref.hid->usage_page)<<16)|ref.hid->usage);
            updated |= at<hid_updated_sequence.size() &&
                hid_updated_sequence[at]==current.sequence;
        }
        result.valid=true;result.previous_valid=previous.has_value();
        result.value=result.held;result.changed=updated && result.value!=result.previous;
        result.pressed=updated && result.held && !result.previous;
        result.released=updated && !result.held && result.previous;
        return result;
    }
    const auto project = [&](std::int64_t value) -> std::int32_t {
        if (ref.kind == SourceKind::Button || ref.kind == SourceKind::TouchClickRegion) return value != 0;
        if (ref.kind == SourceKind::Hat)
            return input::decode_hid_hat(value, field.logical_min, field.logical_max);
        return input::normalize_hid_axis(value, field.logical_min, field.logical_max);
    };
    result.valid = true;
    result.value = project(*hid_values[*index]);
    result.previous_valid = *index < hid_previous_values.size() && previous.has_value();
    result.previous = result.previous_valid ? project(hid_previous_values[*index]) : 0;
    const bool updated = *index < hid_updated_sequence.size() &&
        hid_updated_sequence[*index] == current.sequence;
    result.changed = updated && (!result.previous_valid || result.value != result.previous);
    if (ref.kind == SourceKind::Button || ref.kind == SourceKind::TouchClickRegion) {
        result.held = result.value != 0;
        result.pressed = updated && result.held && (!result.previous_valid || result.previous == 0);
        result.released = updated && result.previous_valid && result.previous != 0 && !result.held;
    }
    return result;
}

std::vector<HidSensorReading> SourceState::sensor_readings(
    std::optional<std::uint16_t> gyro_occurrence,
    std::optional<std::uint16_t> accel_occurrence) const {
    return input::normalize_hid_sensors(current,gyro_occurrence,accel_occurrence);
}

std::vector<HidSensorReading> SourceState::processed_sensor_readings(
    std::optional<std::uint16_t> gyro_occurrence,
    std::optional<std::uint16_t> accel_occurrence) const {
    if(!calibrated_sensor_readings)return sensor_readings(gyro_occurrence,accel_occurrence);
    auto readings=*calibrated_sensor_readings;
    std::erase_if(readings,[&](const auto& r){
        const auto selected=r.kind==HidSensorReading::Kind::Gyro?gyro_occurrence:accel_occurrence;
        return selected && r.occurrence!=*selected;
    });
    return readings;
}
std::vector<HidTouchReading> SourceState::touch_readings() const {
    return input::normalize_hid_touch(current);
}
SourceState& InputState::update(const SourceKey& key, const input::UnifiedPhysicalInputFrame& f, bool continuation, bool consumer_timing) {
    static_assert(std::is_nothrow_move_assignable_v<SourceState>);
    if (!same_source(key, {f.identity, key.instance}) || !valid_physical_frame(f,consumer_timing))
        throw std::invalid_argument("invalid physical input frame");
    auto it = sources_.find(key);
    if (continuation && (it == sources_.end() || f.sequence != it->second.current.sequence || f.timestamp_ns != it->second.current.timestamp_ns))
        throw std::invalid_argument("invalid sensor batch continuation");
    if (!continuation && it != sources_.end() && (f.sequence <= it->second.current.sequence || f.timestamp_ns < it->second.current.timestamp_ns))
        throw std::invalid_argument("source report order regression");
    SourceState next{f, {}};
    if (it != sources_.end()) {
        if (it->second.current.hid_description != f.hid_description)
            throw std::invalid_argument("HID description changed within a source session");
        // The current frame becomes the previous frame after the new frame
        // has been copied successfully. Move its owned buffers instead of
        // allocating/copying a second full HID report on every input.
        next.previous.emplace(std::move(it->second.current));
        next.hid_values = std::move(it->second.hid_values);
        next.hid_previous_values = std::move(it->second.hid_previous_values);
        next.hid_updated_sequence = std::move(it->second.hid_updated_sequence);
    }
    if (f.hid_description) {
        const auto count = f.hid_description->fields.size();
        if (next.hid_values.empty()) {
            next.hid_values.resize(count);
            next.hid_previous_values.resize(count);
            next.hid_updated_sequence.resize(count);
        }
        if (!f.hid_report_fields.empty()) {
            const auto report_id = f.hid_report_fields.front().report_id;
            // Only this Report ID was updated. Other IDs retain their
            // independent state, while absent items in this report become
            // unavailable rather than leaking a stale value into Mapping.
            for (std::size_t index = 0; index < count; ++index)
                if (f.hid_description->fields[index].report_id == report_id) {
                    next.hid_previous_values[index] = next.hid_values[index].value_or(0);
                    next.hid_values[index].reset();
                    next.hid_updated_sequence[index] = f.sequence;
                }
        }
        for (const auto& value : f.hid_report_fields) {
            const auto index = value.field_index;
            next.hid_values[index] = value.valid ? std::optional(value.logical_value) : std::nullopt;
            next.hid_updated_sequence[index] = f.sequence;
        }
    }
    if (it != sources_.end()) {
        next.touch_birth=std::move(it->second.touch_birth);
        next.touch_actions=std::move(it->second.touch_actions);
        next.touch_click_held=std::move(it->second.touch_click_held);
        next.touch_click_zone=std::move(it->second.touch_click_zone);
    }
    {
        std::map<std::uint64_t,std::uint64_t> active;
        for(std::size_t slot=0;slot<f.touch.size();++slot)if(f.touch[slot].active){
            const auto& contact=f.touch[slot];
            const auto id=contact.has_contact_id ? (std::uint64_t(contact.contact_id)<<1)|1 : std::uint64_t(slot)<<1;
            const auto prior=next.touch_birth.find(id);
            active.emplace(id,prior==next.touch_birth.end()?f.sequence:prior->second);
        }
        next.touch_birth=std::move(active);
    }
    if (it != sources_.end()) {
        it->second = std::move(next);
        return it->second;
    }
    return sources_.emplace(key, std::move(next)).first->second;
}
const SourceState* InputState::find(const SourceKey& key) const noexcept {
    const auto it = sources_.find(key); return it == sources_.end() ? nullptr : &it->second;
}
void InputState::erase(const SourceKey& key) { sources_.erase(key); }
void InputState::clear() noexcept { sources_.clear(); }

}
