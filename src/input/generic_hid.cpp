#include "generic_hid.h"

#include <algorithm>
#include <array>
#include <bit>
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
    // Keep local declarations in order; short usages inherit the Usage Page
    // at the Main item, extended usages carry their own page (including zero).
    std::vector<std::uint64_t> usages;
    std::optional<std::uint64_t> minimum;
    bool delimiter_open{}, delimiter_preferred{};
    void clear() {usages.clear();minimum.reset();delimiter_open=delimiter_preferred=false;}
    bool add(std::uint32_t value,unsigned size) {
        if(delimiter_open && delimiter_preferred)return true;
        if(usages.size()>=65536)return false;
        usages.push_back(std::uint64_t(value)|(size==4?1ULL<<32:0));
        if(delimiter_open)delimiter_preferred=true;
        return true;
    }
    bool range_end(std::uint32_t value,unsigned size) {
        if(!minimum)return false;
        const auto high=std::uint64_t(value)|(size==4?1ULL<<32:0);
        const auto low=*minimum;minimum.reset();
        if((low>>16)!=(high>>16) || low>high || usages.size()+high-low+1>65536)return false;
        if(delimiter_open && delimiter_preferred)return true;
        for(auto v=low;v<=high;++v)usages.push_back(v);
        if(delimiter_open)delimiter_preferred=true;
        return true;
    }
    std::uint32_t at(std::uint32_t index,std::uint16_t page) const {
        if(usages.empty())return std::uint32_t(page)<<16;
        const auto v=usages[std::min<std::size_t>(index,usages.size()-1)];
        return (v>>32)?std::uint32_t(v):(std::uint32_t(page)<<16)|std::uint32_t(v);
    }
    std::vector<std::uint32_t> resolved(std::uint16_t page) const {
        std::vector<std::uint32_t> out;out.reserve(usages.size());
        for(std::size_t i=0;i<usages.size();++i)out.push_back(at(i,page));
        return out;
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

std::uint64_t extract_bits(std::span<const std::uint8_t> report, std::uint32_t offset,
                           std::uint8_t width, bool& valid)
{
    std::uint64_t value = 0;
    valid = width > 0 && width <= 64 &&
            static_cast<std::uint64_t>(offset) + width <= report.size() * 8ULL;
    if (!valid) return 0;
    for (std::uint8_t bit = 0; bit < width; ++bit) {
        const auto source = offset + bit;
        value |= static_cast<std::uint64_t>((report[source / 8U] >> (source % 8U)) & 1U) << bit;
    }
    return value;
}

std::int64_t decode_logical(std::uint64_t raw, const HidInputField& field)
{
    if(field.logical_min<0 && field.bit_size<64 && (raw&(1ULL<<(field.bit_size-1))))
        raw|=(~0ULL)<<field.bit_size;
    return std::bit_cast<std::int64_t>(raw);
}

HidReportFieldValue report_value(const HidInputField& field, std::uint32_t index,
                                 std::int64_t logical, std::uint64_t raw, bool has_raw)
{
    auto value=HidReportFieldValue{index, field.usage_page, field.usage, field.usage_min, field.usage_max, field.report_id,
            field.bit_size, field.logical_min, field.logical_max,
            logical, raw, has_raw, field.relative, field.variable, field.has_null};
    value.valid=logical>=field.logical_min && logical<=field.logical_max;
    if(field.value_array)value.sample_ordinal=field.array_slot;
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
            case 0: if(!local.add(value,size))return fail("too many usages"); break;
            case 1: local.minimum=std::uint64_t(value)|(size==4?1ULL<<32:0);break;
            case 2: if(!local.range_end(value,size))return fail("invalid usage range");break;
            case 10:
                if(value==1 && !local.delimiter_open){local.delimiter_open=true;local.delimiter_preferred=false;}
                else if(value==0 && local.delimiter_open){local.delimiter_open=false;}
                else return fail("unbalanced usage delimiter");
                break;
            default: break;
            }
        } else if (type == 0) { // Main
            if(local.delimiter_open || local.minimum)return fail("unfinished local usage declaration");
            if (tag == 10) { // Collection
                const auto usage = local.at(0,global.usage_page);
                collection_gamepad_stack.push_back(game_controller_collection);
                const auto page = static_cast<std::uint16_t>(usage >> 16U);
                const auto short_usage = static_cast<std::uint16_t>(usage);
                if (value == 1 && page == 0x01 && (short_usage == 0x04 || short_usage == 0x05 || short_usage == 0x08))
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
                const bool constant=(value&1U)!=0;
                const bool variable=(value&2U)!=0;
                const bool padding=constant||local.usages.empty();
                const auto total=std::uint64_t(global.report_size)*global.report_count;
                auto& cursor=cursors[global.report_id];
                if(!global.report_size || !global.report_count || total>524272 ||
                   std::uint64_t(cursor.bits)+total>524272 ||
                   (!padding && (global.report_size>64 || global.report_count>4096 || global.logical_max<global.logical_min)))
                    return fail("input declaration exceeds supported report bounds");
                const auto total_bits=static_cast<std::uint32_t>(total);
                if (!padding && !collection_stack.empty()) {
                    for (std::uint32_t element = 0; element < global.report_count; ++element) {
                        const auto usage = local.at(variable ? element : 0,global.usage_page);
                        HidInputField field{};
                        field.usage_page = static_cast<std::uint16_t>(usage >> 16U);
                        field.usage = static_cast<std::uint16_t>(usage);
                        field.usage_min = static_cast<std::uint16_t>(usage);
                        field.usage_max = static_cast<std::uint16_t>(usage);
                        field.report_id = global.report_id;
                        field.bit_size = static_cast<std::uint8_t>(global.report_size);
                        field.bit_offset = cursor.bits + element * global.report_size;
                        field.logical_min = global.logical_min;
                        field.logical_max = global.logical_max;
                        field.physical_min = global.physical_min;
                        field.physical_max = global.physical_max;
                        if(field.physical_min || field.physical_max) {
                            field.physical_min=field.physical_min.value_or(0);field.physical_max=field.physical_max.value_or(0);
                        }
                        field.unit_exponent = global.unit_exponent;
                        field.unit = global.unit;
                        field.link_collection = collection_stack.back();
                        field.report_count = static_cast<std::uint16_t>(global.report_count);
                        field.variable = variable;
                        field.relative = (value & 4U) != 0;
                        field.has_null = (value & 0x40U) != 0;
                        if(!variable) { field.array_slot=static_cast<std::uint16_t>(element); field.array_usages=local.resolved(global.usage_page); }
                        if (game_controller_collection && field.usage_page == 0x09) {
                            field.kind = HidFieldKind::Button;
                            field.control_index = field.usage ? static_cast<std::uint16_t>(field.usage - 1U) : 0;
                            if (variable && field.usage) button_index = std::max(button_index,
                                static_cast<std::uint32_t>(field.control_index) + 1U);
                            else if (!variable) {
                                for(auto named:field.array_usages)if((named>>16)==field.usage_page)button_index=std::max(button_index,named&65535);
                            }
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
                        if(parsed.fields_.size()>=4096)return fail("too many input fields");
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
    if (local.delimiter_open || local.minimum || !collection_stack.empty() || !global_stack.empty()) return fail("unclosed HID collection/global state");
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
            field.bit_size == 0 || field.bit_size > 64 ||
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
    for(std::size_t i=0;i<source.fields.size();++i) {
        const auto& field=source.fields[i];
        if(field.report_count<=1)continue;
        std::uint16_t earlier{};
        for(std::size_t j=0;j<i;++j) {
            const auto& prior=source.fields[j];
            if(prior.report_id==field.report_id && prior.link_collection==field.link_collection &&
               prior.usage_page==field.usage_page && prior.usage==field.usage)++earlier;
        }
        parsed.sample_ordinals_[i]=earlier%field.report_count;
    }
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
                for (unsigned usage = std::max<unsigned>(1,field.usage_min); usage <= field.usage_max; ++usage) {
                    if (usage - 1 >= output.buttons.size()) return false;
                    output.buttons[usage - 1] = false;
                }
                for(auto usage:field.array_usages)if((usage>>16)==field.usage_page&&(usage&65535)>0&&(usage&65535)<=output.buttons.size())output.buttons[(usage&65535)-1]=false;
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
        if(!output.hid_report_fields.back().valid)continue;
        switch (field.kind) {
        case HidFieldKind::Button:
            if (field.variable) {
                if (field.control_index >= output.buttons.size()) return false;
                output.buttons[field.control_index] = logical != 0;
            } else if (const auto selected=hid_array_usage(field,logical); selected && (*selected&65535)>0 && (*selected>>16)==field.usage_page) {
                const auto index = static_cast<unsigned>((*selected&65535) - 1);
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
            if (!next.hid_report_fields.back().valid && field.has_null && field.kind!=HidFieldKind::Hat) continue;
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
    if(!candidate.hid_description)return false;
    const auto& identity=candidate.device.identity;
    // Controller enumeration must not accidentally choose an auxiliary mouse
    // interface as the controller's primary publisher.
    if(identity.usage_page==1 && identity.usage!=4 && identity.usage!=5 && identity.usage!=8)return false;
    // Capability discovery is descriptor-based, including separate sensor and
    // digitizer collections. A familiar gamepad top-level Usage is unnecessary.
    return std::any_of(candidate.hid_description->fields.begin(),candidate.hid_description->fields.end(),[](const auto& f){
        return f.kind!=HidFieldKind::Unsupported ||
            (f.usage_page==0x20 && ((f.usage>=0x453 && f.usage<=0x455)||(f.usage>=0x457 && f.usage<=0x459))) ||
            (f.usage_page==0x0d && (f.usage==0x42 || f.usage==0x51));
    });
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
