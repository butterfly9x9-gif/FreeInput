#include "generic_hid.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace mapper::input {
namespace {
struct GlobalState {
    std::uint16_t usage_page{};
    std::int64_t logical_min{};
    std::int64_t logical_max{};
    std::optional<std::int64_t> physical_min;
    std::optional<std::int64_t> physical_max;
    std::optional<std::int8_t> unit_exponent;
    std::optional<std::uint32_t> unit;
    std::uint32_t report_size{};
    std::uint32_t report_count{};
    std::uint8_t report_id{};
};
struct LocalState {
    std::vector<std::uint32_t> usages;
    std::uint32_t usage_min{};
    std::uint32_t usage_max{};
    bool has_range{};
    void clear() { usages.clear(); usage_min = usage_max = 0; has_range = false; }
    std::uint32_t at(std::uint32_t index) const
    {
        if (index < usages.size()) return usages[index];
        if (has_range && usage_min <= usage_max) {
            const auto value = static_cast<std::uint32_t>(usage_min) + index;
            if (value <= usage_max) return value;
        }
        return usages.empty() ? 0 : usages.back();
    }
};
struct BitCursor { std::uint32_t bits{}; };

std::uint32_t unsigned_item(std::span<const std::uint8_t> bytes, std::size_t& pos, unsigned size)
{
    if (size == 4) {
        const auto value = static_cast<std::uint32_t>(bytes[pos]) |
            (static_cast<std::uint32_t>(bytes[pos + 1]) << 8U) |
            (static_cast<std::uint32_t>(bytes[pos + 2]) << 16U) |
            (static_cast<std::uint32_t>(bytes[pos + 3]) << 24U);
        pos += 4;
        return value;
    }
    std::uint32_t value = 0;
    for (unsigned i = 0; i < size; ++i) value |= static_cast<std::uint32_t>(bytes[pos++]) << (8U * i);
    return value;
}

std::int32_t sign_extend(std::uint32_t value, unsigned width)
{
    if (!width) return 0;
    if (width == 32U) return static_cast<std::int32_t>(value);
    const std::uint32_t sign = std::uint32_t{1} << (width - 1U);
    if ((value & sign) == 0) return static_cast<std::int32_t>(value);
    const std::int64_t modulus = std::int64_t{1} << width;
    return static_cast<std::int32_t>(static_cast<std::int64_t>(value) - modulus);
}

std::int32_t signed_item(std::uint32_t value, unsigned size)
{
    return sign_extend(value, size * 8U);
}

std::uint32_t extract_bits(std::span<const std::uint8_t> report, std::uint32_t offset,
                           std::uint8_t width, bool& valid)
{
    std::uint32_t value = 0;
    valid = width > 0 && width <= 32 &&
            static_cast<std::uint64_t>(offset) + width <= report.size() * 8ULL;
    if (!valid) return 0;
    for (std::uint8_t bit = 0; bit < width; ++bit) {
        const auto source = offset + bit;
        value |= static_cast<std::uint32_t>((report[source / 8U] >> (source % 8U)) & 1U) << bit;
    }
    return value;
}

std::int64_t decode_logical(std::uint32_t raw, const HidInputField& field)
{
    if (field.logical_min < 0) return sign_extend(raw, field.bit_size);
    return raw;
}

HidReportFieldValue report_value(const HidInputField& field, std::uint32_t index,
                                 std::int64_t logical, std::uint32_t raw, bool has_raw)
{
    auto value=HidReportFieldValue{index, field.usage_page, field.usage, field.usage_min, field.usage_max, field.report_id,
            field.bit_size, field.logical_min, field.logical_max,
            logical, raw, has_raw, field.relative, field.variable, field.has_null};
    value.valid=logical>=field.logical_min && logical<=field.logical_max;
    return value;
}

}

bool GenericHidLayout::parse(std::span<const std::uint8_t> descriptor,
                             GenericHidLayout& result, const char** error)
{
    auto fail = [&](const char* message) { if (error) *error = message; return false; };
    GenericHidLayout parsed;
    std::vector<GlobalState> global_stack;
    GlobalState global{};
    LocalState local{};
    std::vector<std::uint16_t> collection_stack;
    std::vector<bool> collection_gamepad_stack;
    std::array<BitCursor, 256> cursors{};
    std::uint32_t button_index = 0, axis_index = 0, hat_index = 0;
    bool game_controller_collection = false;
    std::size_t position = 0;
    while (position < descriptor.size()) {
        const std::uint8_t prefix = descriptor[position++];
        if (prefix == 0xfe) {
            if (position + 2 > descriptor.size()) return fail("truncated long item");
            const auto length = descriptor[position++];
            ++position; // long-item tag
            if (position + length > descriptor.size()) return fail("truncated long item payload");
            position += length;
            continue;
        }
        unsigned size = prefix & 0x03U;
        if (size == 3) size = 4;
        const unsigned type = (prefix >> 2U) & 0x03U;
        const unsigned tag = (prefix >> 4U) & 0x0fU;
        if (position + size > descriptor.size()) return fail("truncated short item");
        const auto value = unsigned_item(descriptor, position, size);
        if (type == 1) { // Global
            switch (tag) {
            case 0: global.usage_page = static_cast<std::uint16_t>(value); break;
            case 1: global.logical_min = signed_item(value, size); break;
            case 2: global.logical_max = global.logical_min < 0 ? signed_item(value, size)
                                                                  : static_cast<std::int64_t>(value); break;
            case 3: global.physical_min = signed_item(value, size); break;
            case 4: global.physical_max = global.physical_min && *global.physical_min < 0
                ? signed_item(value, size) : static_cast<std::int64_t>(value); break;
            case 5: {
                const auto nibble = static_cast<std::uint8_t>(value & 0x0fU);
                global.unit_exponent = static_cast<std::int8_t>(nibble < 8 ? nibble : nibble - 16);
                break;
            }
            case 6: global.unit = value; break;
            case 7: global.report_size = value; break;
            case 8:
                if (value == 0 || value > 255) return fail("invalid report ID");
                global.report_id = static_cast<std::uint8_t>(value);
                parsed.max_report_id_ = std::max(parsed.max_report_id_, global.report_id);
                break;
            case 9: global.report_count = value; break;
            case 10: global_stack.push_back(global); break;
            case 11:
                if (global_stack.empty()) return fail("global Pop without Push");
                global = global_stack.back(); global_stack.pop_back(); break;
            default: break;
            }
        } else if (type == 2) { // Local
            switch (tag) {
            case 0: local.usages.push_back(value); break;
            case 1: local.usage_min = value; local.has_range = true; break;
            case 2: local.usage_max = value; local.has_range = true; break;
            default: break;
            }
        } else if (type == 0) { // Main
            if (tag == 10) { // Collection
                const auto usage = local.at(0);
                collection_gamepad_stack.push_back(game_controller_collection);
                const auto page = static_cast<std::uint16_t>(usage >> 16U ? usage >> 16U : global.usage_page);
                const auto short_usage = static_cast<std::uint16_t>(usage);
                if (value == 1 && page == 0x01 && (short_usage == 0x04 || short_usage == 0x05))
                    game_controller_collection = true;
                if (parsed.collections_.size() >= UINT16_MAX) return fail("too many HID collections");
                const std::uint16_t parent = collection_stack.empty() ? UINT16_MAX : collection_stack.back();
                std::uint16_t instance = 0;
                for (const auto& prior : parsed.collections_)
                    if (prior.parent == parent && prior.usage_page == page && prior.usage == short_usage)
                        ++instance;
                collection_stack.push_back(static_cast<std::uint16_t>(parsed.collections_.size()));
                parsed.collections_.push_back({page, short_usage, parent, instance,
                    static_cast<std::uint8_t>(value)});
                local.clear();
            } else if (tag == 12) { // End Collection
                if (collection_stack.empty()) return fail("End Collection without Collection");
                collection_stack.pop_back();
                if (!collection_gamepad_stack.empty()) {
                    game_controller_collection = collection_gamepad_stack.back();
                    collection_gamepad_stack.pop_back();
                }
                local.clear();
            } else if (tag == 8) { // Input
                if (global.report_size == 0 || global.report_size > 32 || global.report_count == 0 ||
                    global.report_count > 4096 || global.logical_max < global.logical_min)
                    return fail("invalid input field declaration");
                const bool constant = (value & 1U) != 0;
                const bool variable = (value & 2U) != 0;
                const std::uint32_t total_bits = global.report_size * global.report_count;
                auto& cursor = cursors[global.report_id];
                if (!constant && !collection_stack.empty()) {
                    for (std::uint32_t element = 0; element < global.report_count; ++element) {
                        const auto usage = local.at(element);
                        HidInputField field{};
                        field.usage_page = static_cast<std::uint16_t>(usage >> 16U ? usage >> 16U : global.usage_page);
                        field.usage = static_cast<std::uint16_t>(usage);
                        field.usage_min = static_cast<std::uint16_t>(local.has_range ? local.usage_min : usage);
                        field.usage_max = static_cast<std::uint16_t>(local.has_range ? local.usage_max : usage);
                        field.report_id = global.report_id;
                        field.bit_size = static_cast<std::uint8_t>(global.report_size);
                        field.bit_offset = cursor.bits + element * global.report_size;
                        field.logical_min = global.logical_min;
                        field.logical_max = global.logical_max;
                        field.physical_min = global.physical_min;
                        field.physical_max = global.physical_max;
                        field.unit_exponent = global.unit_exponent;
                        field.unit = global.unit;
                        field.link_collection = collection_stack.back();
                        field.report_count = static_cast<std::uint16_t>(global.report_count);
                        field.variable = variable;
                        field.relative = (value & 4U) != 0;
                        field.has_null = (value & 0x40U) != 0;
                        if (game_controller_collection && field.usage_page == 0x09) {
                            field.kind = HidFieldKind::Button;
                            field.control_index = usage ? static_cast<std::uint16_t>(usage - 1U) : 0;
                            if (variable && usage) button_index = std::max(button_index,
                                static_cast<std::uint32_t>(field.control_index) + 1U);
                            else if (!variable && local.has_range && local.usage_max)
                                button_index = std::max(button_index, static_cast<std::uint32_t>(local.usage_max));
                        } else if (game_controller_collection && field.usage_page == 0x01 && field.usage == 0x39) {
                            field.kind = HidFieldKind::Hat;
                            field.control_index = static_cast<std::uint16_t>(hat_index++);
                        } else if (game_controller_collection && field.usage_page == 0x01 && field.usage >= 0x30 && field.usage <= 0x38) {
                            field.kind = HidFieldKind::Axis;
                            field.control_index = field.relative
                                ? std::numeric_limits<std::uint32_t>::max() : axis_index++;
                        } else {
                            field.kind = HidFieldKind::Unsupported;
                        }
                        if (field.kind != HidFieldKind::Unsupported || field.usage_page != 0x01 || field.usage != 0)
                            parsed.fields_.push_back(field);
                    }
                }
                cursor.bits += total_bits;
                local.clear();
            } else {
                local.clear();
            }
        }
    }
    if (!collection_stack.empty() || !global_stack.empty()) return fail("unclosed HID collection/global state");
    if (parsed.fields_.empty()) return fail("no physical input fields");
    parsed.button_capacity_ = button_index;
    parsed.axis_capacity_ = axis_index;
    parsed.hat_capacity_ = hat_index;
    if (parsed.button_capacity_ > 4096 || parsed.axis_capacity_ > 4096 ||
        parsed.hat_capacity_ > 4096) return fail("descriptor control capacity exceeds safety limit");
    parsed.report_bits_.resize(static_cast<std::size_t>(parsed.max_report_id_) + 1);
    for (std::size_t id = 0; id < parsed.report_bits_.size(); ++id)
        parsed.report_bits_[id] = cursors[id].bits;
    parsed.raw_report_descriptor_.assign(descriptor.begin(),descriptor.end());
    parsed.sample_ordinals_.resize(parsed.fields_.size());
    for(std::size_t i=0;i<parsed.fields_.size();++i) {
        const auto& field=parsed.fields_[i];
        if(field.report_count<=1)continue;
        std::uint16_t earlier{};
        for(std::size_t j=0;j<i;++j) {
            const auto& prior=parsed.fields_[j];
            if(prior.report_id==field.report_id && prior.link_collection==field.link_collection &&
               prior.usage_page==field.usage_page && prior.usage==field.usage)++earlier;
        }
        parsed.sample_ordinals_[i]=earlier%field.report_count;
    }
    result = std::move(parsed);
    if (error) *error = nullptr;
    return true;
}

std::uint32_t GenericHidLayout::report_bits(std::uint8_t report_id) const noexcept
{
    return report_id < report_bits_.size() ? report_bits_[report_id] : 0;
}

HidInputDescription GenericHidLayout::description() const
{
    HidInputDescription description{fields_, report_bits_, button_capacity_, axis_capacity_,
            hat_capacity_, max_report_id_ != 0,
            static_cast<std::uint16_t>((max_report_id_ != 0 ? 1 : 0) +
                ((report_bits_.empty() ? 0 : *std::max_element(report_bits_.begin(), report_bits_.end())) + 7) / 8),
            collections_};
    description.raw_report_descriptor=raw_report_descriptor_;
    return description;
}

bool GenericHidLayout::from_description(const HidInputDescription& source, GenericHidLayout& result)
{
    if (source.fields.empty() || source.report_bits.empty() || source.report_bits.size() > 256 ||
        source.buttons > 4096 || source.axes > 4096 || source.hats > 4096 ||
        source.fields.size() > 4096) return false;
    for (const auto& field : source.fields) {
        if (field.address != HidFieldAddress::BitOffset ||
            field.bit_size == 0 || field.bit_size > 32 ||
            field.report_id >= source.report_bits.size() ||
            static_cast<std::uint64_t>(field.bit_offset) + field.bit_size >
                source.report_bits[field.report_id] ||
            field.logical_max < field.logical_min) return false;
        const auto capacity = field.kind == HidFieldKind::Button ? source.buttons :
                              field.kind == HidFieldKind::Axis ? source.axes : source.hats;
        if (field.kind != HidFieldKind::Unsupported &&
            !(field.kind == HidFieldKind::Axis && field.relative) &&
            field.control_index >= capacity) return false;
    }
    GenericHidLayout parsed;
    parsed.fields_ = source.fields;
    parsed.report_bits_ = source.report_bits;
    parsed.button_capacity_ = source.buttons;
    parsed.axis_capacity_ = source.axes;
    parsed.hat_capacity_ = source.hats;
    parsed.collections_ = source.collections;
    parsed.raw_report_descriptor_ = source.raw_report_descriptor;
    parsed.sample_ordinals_.resize(source.fields.size());
    parsed.max_report_id_ = source.numbered_reports ?
        static_cast<std::uint8_t>(source.report_bits.size() - 1) : 0;
    result = std::move(parsed);
    return true;
}

bool GenericHidLayout::decode(std::span<const std::uint8_t> report, UnifiedPhysicalInputFrame& output,
                              std::uint64_t timestamp_ns, std::uint64_t sequence) const
{
    if (report.empty()) return false;
    const std::uint8_t report_id = max_report_id_ ? report[0] : 0;
    const auto expected_bits = report_bits(report_id);
    if (!expected_bits) return false;
    const auto payload = max_report_id_ ? report.subspan(1) : report;
    if (payload.size() * 8ULL < expected_bits) return false;
    output.timestamp_ns = timestamp_ns;
    output.sequence = sequence;
    output.valid = true;
    output.hid_report_fields.clear();
    // This report ID owns these declared fields; clear its controls first so
    // releases and centered values are represented in complete snapshots.
    for (const auto& field : fields_) {
        if (field.report_id != report_id) continue;
        if (field.kind == HidFieldKind::Button) {
            if (field.variable) {
                if (field.control_index >= output.buttons.size()) return false;
                output.buttons[field.control_index] = false;
            } else {
                for (unsigned usage = field.usage_min; usage <= field.usage_max && usage > 0; ++usage) {
                    if (usage - 1 >= output.buttons.size()) return false;
                    output.buttons[usage - 1] = false;
                }
            }
        }
        else if (field.kind == HidFieldKind::Axis && !field.relative &&
                 field.control_index < output.axes.size())
            output.axes[field.control_index] = normalize_hid_axis(0, field.logical_min, field.logical_max);
        else if (field.kind == HidFieldKind::Hat && field.control_index < output.hats.size())
            output.hats[field.control_index] = 0;
    }
    for (std::size_t index = 0; index < fields_.size(); ++index) {
        const auto& field = fields_[index];
        if (field.report_id != report_id) continue;
        bool valid = false;
        const auto raw = extract_bits(payload, field.bit_offset, field.bit_size, valid);
        if (!valid) return false;
        const auto logical = decode_logical(raw, field);
        auto value=report_value(field,static_cast<std::uint32_t>(index),logical,raw,true);
        value.sample_ordinal=sample_ordinals_[index];
        output.hid_report_fields.push_back(std::move(value));
        switch (field.kind) {
        case HidFieldKind::Button:
            if (field.variable) {
                if (field.control_index >= output.buttons.size()) return false;
                output.buttons[field.control_index] = logical != 0;
            } else if (logical > 0 && logical >= field.usage_min && logical <= field.usage_max) {
                const auto index = static_cast<unsigned>(logical - 1);
                if (index >= output.buttons.size()) return false;
                output.buttons[index] = true;
            }
            break;
        case HidFieldKind::Axis:
            if (!field.relative && field.control_index < output.axes.size())
                output.axes[field.control_index] = normalize_hid_axis(logical, field.logical_min, field.logical_max);
            break;
        case HidFieldKind::Hat:
            if (field.control_index < output.hats.size())
                output.hats[field.control_index] = decode_hid_hat(logical, field.logical_min, field.logical_max);
            break;
        case HidFieldKind::Unsupported: break;
        }
    }
    return true;
}

namespace {
class GenericHidDevice final : public ProtocolDevice {
public:
    explicit GenericHidDevice(GenericHidLayout layout) : layout_(std::move(layout))
    {
        const auto desc = layout_.description();
        description_ = std::make_shared<const HidInputDescription>(desc);
        state_.capabilities.button_count = desc.buttons;
        state_.capabilities.axis_count = desc.axes;
        state_.capabilities.hat_count = desc.hats;
        state_.buttons.resize(desc.buttons);
        state_.axes.resize(desc.axes);
        state_.hats.resize(desc.hats);
    }
    bool initialize(ProtocolIO&) override { return true; }
    std::shared_ptr<const HidInputDescription> declared_hid_description() const override { return description_; }
    DeviceCapabilities capabilities() const override { return state_.capabilities; }
    bool consume(RawReport report, UnifiedPhysicalInputFrame& output) override
    {
        auto next = state_;
        next.hid_description = description_;
        next.hid_report_fields.clear();
        if (!layout_.decode(report.bytes, next, report.arrival_timestamp_ns, report.sequence)) return false;
        state_ = std::move(next);
        output = state_;
        return true;
    }
    void shutdown(ProtocolIO&) noexcept override {}
private:
    GenericHidLayout layout_;
    std::shared_ptr<const HidInputDescription> description_;
    UnifiedPhysicalInputFrame state_;
};

class GenericHidValueDevice final : public ProtocolDevice {
public:
    GenericHidValueDevice(HidInputDescription description, HidFieldValueSource& source)
        : description_(std::move(description)), source_(source)
    {
        shared_description_ = std::make_shared<const HidInputDescription>(description_);
        state_.capabilities.button_count = description_.buttons;
        state_.capabilities.axis_count = description_.axes;
        state_.capabilities.hat_count = description_.hats;
        state_.buttons.resize(description_.buttons);
        state_.axes.resize(description_.axes);
        state_.hats.resize(description_.hats);
    }
    bool initialize(ProtocolIO&) override { return true; }
    std::shared_ptr<const HidInputDescription> declared_hid_description() const override { return shared_description_; }
    DeviceCapabilities capabilities() const override { return state_.capabilities; }
    bool consume(RawReport report, UnifiedPhysicalInputFrame& output) override
    {
        if (report.bytes.empty() || !description_.input_report_bytes ||
            report.bytes.size() > description_.input_report_bytes) return false;
        const auto id = description_.numbered_reports ? report.bytes[0] : 0;
        std::vector<HidFieldValue> values;
        if (!source_.extract(report.bytes, description_, values)) return false;
        auto next = state_;
        next.hid_description = shared_description_;
        next.hid_report_fields.clear();
        bool declared_id = false;
        for (const auto& field : description_.fields) {
            if (field.report_id != id) continue;
            declared_id = true;
            if (field.kind == HidFieldKind::Button) {
                if (field.control_index >= next.buttons.size()) return false;
                next.buttons[field.control_index] = false;
            }
        }
        if (!declared_id) return false;
        std::vector<bool> seen(description_.fields.size());
        for (const auto& value : values) {
            if (value.field_index >= description_.fields.size() || seen[value.field_index]) return false;
            seen[value.field_index] = true;
            const auto& field = description_.fields[value.field_index];
            if (field.report_id != id) return false;
            next.hid_report_fields.push_back(report_value(field,
                static_cast<std::uint32_t>(value.field_index), value.logical_value,
                value.raw_bits, value.has_raw_bits));
            if (field.kind == HidFieldKind::Unsupported) continue;
            if (field.kind == HidFieldKind::Hat && field.has_null &&
                (value.logical_value < field.logical_min ||
                 value.logical_value > field.logical_max)) {
                if (field.control_index >= next.hats.size()) return false;
                next.hats[field.control_index] = 0;
                continue;
            }
            if (value.logical_value < field.logical_min ||
                value.logical_value > field.logical_max) return false;
            switch (field.kind) {
            case HidFieldKind::Button:
                // Canonical values address one declared button field. A raw
                // array's usage selection is resolved by its platform/USB
                // extractor before this boundary.
                next.buttons[field.control_index] = value.logical_value != 0;
                break;
            case HidFieldKind::Axis:
                if (!field.relative) {
                    if (field.control_index >= next.axes.size()) return false;
                    next.axes[field.control_index] = normalize_hid_axis(value.logical_value,
                        field.logical_min, field.logical_max);
                }
                break;
            case HidFieldKind::Hat:
                if (field.control_index >= next.hats.size()) return false;
                next.hats[field.control_index] = decode_hid_hat(value.logical_value,
                    field.logical_min, field.logical_max);
                break;
            case HidFieldKind::Unsupported: break;
            }
        }
        // HidP_GetData omits released buttons. Publish explicit zero values so
        // the HID consumer observes the same release edge as the numbered
        // compatibility projection, including across distinct Report IDs.
        for (std::size_t index = 0; index < description_.fields.size(); ++index) {
            const auto& field = description_.fields[index];
            if (field.report_id == id && field.bit_size == 1 &&
                field.logical_min == 0 && field.logical_max == 1 && !seen[index])
                next.hid_report_fields.push_back(report_value(field,
                    static_cast<std::uint32_t>(index), 0, 0, false));
        }
        next.timestamp_ns = report.arrival_timestamp_ns;
        next.sequence = report.sequence;
        next.valid = true;
        state_ = std::move(next);
        output = state_;
        return true;
    }
    void shutdown(ProtocolIO&) noexcept override {}
private:
    HidInputDescription description_;
    std::shared_ptr<const HidInputDescription> shared_description_;
    HidFieldValueSource& source_;
    UnifiedPhysicalInputFrame state_;
};
}

bool GenericHidDriver::matches(const ProtocolCandidate& candidate) const noexcept
{
    const auto& id = candidate.device.identity;
    return id.usage_page == 1 && (id.usage == 4 || id.usage == 5) &&
           candidate.hid_description && !candidate.hid_description->fields.empty();
}

std::unique_ptr<ProtocolDevice> GenericHidDriver::create(const ProtocolCandidate& candidate) const
{
    if (candidate.hid_description && candidate.hid_values) {
        const auto& description = *candidate.hid_description;
        if (description.fields.empty() || !description.input_report_bytes ||
            description.buttons > 4096 || description.axes > 4096 ||
            description.hats > 4096) return {};
        for (const auto& field : description.fields) {
            if (field.address != HidFieldAddress::DataIndex ||
                field.logical_max < field.logical_min) return {};
        }
        return std::make_unique<GenericHidValueDevice>(description, *candidate.hid_values);
    }
    GenericHidLayout layout;
    if (!candidate.hid_description ||
        !GenericHidLayout::from_description(*candidate.hid_description, layout)) return {};
    return std::make_unique<GenericHidDevice>(std::move(layout));
}

} // namespace mapper::input
