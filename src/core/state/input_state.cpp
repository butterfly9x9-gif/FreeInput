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
        if (field.usage_page != selector.usage_page ||
            (field.variable ? field.usage != selector.usage :
             selector.usage < field.usage_min || selector.usage > field.usage_max) ||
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
namespace { std::optional<float> sensor_si(const input::HidInputField&,const input::HidReportFieldValue&,bool); }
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
    if (!index || *index >= hid_values.size() || !hid_values[*index]) return result;
    const auto& field = current.hid_description->fields[*index];
    if (ref.kind == SourceKind::Sensor) {
        if (!field.variable || field.relative || field.usage_page != 0x20 ||
            !((field.usage >= 0x453 && field.usage <= 0x455) ||
              (field.usage >= 0x457 && field.usage <= 0x459)) ||
            *index >= hid_values.size() || !hid_values[*index])
            return result;
        const auto gyro = field.usage >= 0x457;
        input::HidReportFieldValue value{};
        value.logical_value=*hid_values[*index];
        const auto si=sensor_si(field,value,gyro);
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
        // declared array can hold the selected Usage; zero is its release.
        const auto span=std::min<std::size_t>(field.report_count,
            current.hid_description->fields.size()-*index);
        bool updated{};
        for(std::size_t slot=0;slot<span;++slot) {
            const auto at=*index+slot;
            const auto& item=current.hid_description->fields[at];
            if(item.variable || item.usage_page!=field.usage_page ||
               item.usage_min!=field.usage_min || item.usage_max!=field.usage_max ||
               item.report_id!=field.report_id || item.link_collection!=field.link_collection) break;
            result.held |= at<hid_values.size() && hid_values[at] &&
                *hid_values[at]==ref.hid->usage;
            result.previous |= at<hid_previous_values.size() &&
                hid_previous_values[at]==ref.hid->usage;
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

namespace {
std::optional<float> sensor_si(const input::HidInputField& field,
                               const input::HidReportFieldValue& value, bool gyro) {
    // Standard HID logical/physical range and unit are authoritative. An
    // optional private engineering companion must not override them.
    if (field.physical_min.has_value()!=field.physical_max.has_value()) return {};
    double physical=static_cast<double>(value.logical_value);
    if (field.physical_min) {
        if (field.logical_min==field.logical_max) return {};
        physical=double(*field.physical_min)+
            (physical-field.logical_min)*(double(*field.physical_max)-double(*field.physical_min))/
            (double(field.logical_max)-double(field.logical_min));
    }
    physical*=std::pow(10.0,field.unit_exponent.value_or(0));
    // USB HID Sensor Page defaults: angular velocity in degrees/s and
    // acceleration in g. Explicit supported units override those defaults.
    if (gyro) {
        if (field.unit && *field.unit==0xF012) return static_cast<float>(physical);
        if (field.unit && *field.unit!=0xF014) return {};
        physical*=std::numbers::pi/180.0;
    } else {
        if (field.unit && *field.unit==0xE011) return static_cast<float>(physical);
        if (field.unit) return {};
        physical*=9.80665;
    }
    return std::isfinite(physical) && std::abs(physical)<=std::numeric_limits<float>::max()
        ? std::optional(static_cast<float>(physical)) : std::nullopt;
}

std::uint16_t finger_collection(const input::HidInputDescription& description,
                                std::uint16_t node) noexcept {
    while(node<description.collections.size()) {
        const auto& collection=description.collections[node];
        if(collection.usage_page==0x0d && collection.usage==0x22) return node;
        node=collection.parent;
    }
    return UINT16_MAX;
}
}

std::vector<HidSensorReading> SourceState::sensor_readings(
    std::optional<std::uint16_t> gyro_occurrence,
    std::optional<std::uint16_t> accel_occurrence) const {
    std::vector<HidSensorReading> readings;
    if(!current.hid_description) return readings;
    readings.reserve(4); // ordinary gyro+accel pairs need one allocation
    const auto& description=*current.hid_description;
    for(const auto& value:current.hid_report_fields) {
        if(!value.valid || value.usage_page!=0x20) continue;
        const bool gyro=value.usage>=0x457 && value.usage<=0x459;
        const bool accel=value.usage>=0x453 && value.usage<=0x455;
        if(!gyro && !accel) continue;
        const auto& field=description.fields[value.field_index];
        if(field.relative || !field.variable) continue;
        const auto converted=sensor_si(field,value,gyro);
        if(!converted || !std::isfinite(*converted)) continue;
        const auto kind=gyro?HidSensorReading::Kind::Gyro:HidSensorReading::Kind::Accel;
        std::uint16_t occurrence=0;
        for(std::size_t i=0;i<value.field_index;++i) {
            const auto& earlier=description.fields[i];
            if(earlier.usage_page==field.usage_page && earlier.usage==field.usage &&
               earlier.link_collection==field.link_collection && earlier.report_id==field.report_id)
                ++occurrence;
        }
        if(const auto selected=gyro?gyro_occurrence:accel_occurrence;
           selected && occurrence!=*selected)continue;
        auto found=std::find_if(readings.begin(),readings.end(),[&](const auto& r){
            return r.kind==kind && r.collection_index==field.link_collection &&
                r.report_id==field.report_id && r.sample_ordinal==value.sample_ordinal &&
                r.occurrence==occurrence;
        });
        if(found==readings.end()) {
            HidSensorReading reading{};
            reading.kind=kind;reading.collection_index=field.link_collection;
            reading.report_id=field.report_id;reading.sample_ordinal=value.sample_ordinal;
            reading.occurrence=occurrence;
            reading.timestamp_ns=current.timestamp_ns;
            reading.source_arrival_timestamp_ns=current.timestamp_ns;
            for(const auto& stamp:current.hid_sensor_sample_times)
                if(stamp.collection_index==field.link_collection &&
                   stamp.sample_ordinal==value.sample_ordinal) {
                    reading.timestamp_ns=stamp.timestamp_ns;
                    reading.source_arrival_timestamp_ns=stamp.source_arrival_timestamp_ns;
                    reading.timing=stamp.timing;
                    reading.measurement_time=stamp.measurement_time;
                    break;
                }
            readings.push_back(reading);found=std::prev(readings.end());
        }
        const auto axis=static_cast<unsigned>(value.usage-(gyro?0x457:0x453));
        found->logical[axis]=value.logical_value;
        found->si[axis]=*converted;
        found->present[axis]=true;
    }
    return readings;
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
    std::vector<HidTouchReading> readings;
    if(!current.hid_description) return readings;
    const auto& description=*current.hid_description;
    for(const auto& value:current.hid_report_fields) {
        if(!value.valid) continue;
        const auto& field=description.fields[value.field_index];
        const auto collection=finger_collection(description,field.link_collection);
        if(collection==UINT16_MAX || field.relative) continue;
        if(!((value.usage_page==0x0d && (value.usage==0x42 || value.usage==0x51)) ||
             (value.usage_page==0x01 && (value.usage==0x30 || value.usage==0x31)))) continue;
        auto found=std::find_if(readings.begin(),readings.end(),[&](const auto& r){
            return r.collection_index==collection;
        });
        if(found==readings.end()) {
            readings.push_back({});found=std::prev(readings.end());
            found->collection_index=collection;
        }
        if(value.usage_page==0x0d && value.usage==0x42) found->active=value.logical_value!=0;
        else if(value.usage_page==0x0d && value.usage==0x51) {
            found->has_contact_id=true;found->contact_id=static_cast<std::uint32_t>(value.logical_value);
        } else if(value.usage_page==0x01 && (value.usage==0x30 || value.usage==0x31)) {
            std::optional<double> coordinate;
            // Digitizer X/Y are standard HID logical coordinates. Physical
            // bounds (when supplied) describe real-world extent, not a
            // second normalization range. Private normalized companions must
            // not override the declared Input item.
            if(field.logical_max>field.logical_min)
                coordinate=double(value.logical_value-field.logical_min)/
                    double(field.logical_max-field.logical_min);
            if(coordinate) {
                coordinate=std::clamp(*coordinate,0.0,1.0);
                (value.usage==0x30?found->x:found->y)=coordinate;
            }
        }
    }
    return readings;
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
