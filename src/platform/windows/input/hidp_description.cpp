#include "platform/windows/input/hidp_description.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

namespace mapper::platform::windows::input {
namespace {
constexpr std::uint32_t kMaxControls = 4096;

bool record_report_id(std::uint8_t id, bool& saw_zero, bool& saw_nonzero,
                      std::uint8_t& highest)
{
    if (id) saw_nonzero = true;
    else saw_zero = true;
    highest = std::max(highest, id);
    return !(saw_zero && saw_nonzero);
}
}

bool convert_hidp_input_description(
    const HIDP_CAPS& caps, std::span<const HIDP_BUTTON_CAPS> buttons,
    std::span<const HIDP_VALUE_CAPS> values,
    mapper::input::HidInputDescription& result, const char** error,
    std::span<const HIDP_LINK_COLLECTION_NODE> collections)
{
    auto fail = [&](const char* reason) {
        result = {};
        if (error) *error = reason;
        return false;
    };
    if (!caps.InputReportByteLength || buttons.size() > caps.NumberInputButtonCaps ||
        values.size() > caps.NumberInputValueCaps)
        return fail("invalid input report length or capability count");

    mapper::input::HidInputDescription parsed;
    parsed.origin=mapper::input::HidInputDescription::Origin::PlatformDescriptor;
    parsed.input_report_bytes = caps.InputReportByteLength;
    if (collections.size() > UINT16_MAX) return fail("too many HID collections");
    for (std::size_t index = 0; index < collections.size(); ++index) {
        const auto& node = collections[index];
        if (index && node.Parent >= collections.size())
            return fail("invalid HID collection parent");
        // HidP keeps aliases consecutively, preferred usage last. Preserve
        // native collection indices, but give aliases the preferred meaning.
        auto preferred=index;
        while(preferred<collections.size() && collections[preferred].IsAlias)++preferred;
        if(preferred==collections.size())return fail("unterminated collection aliases");
        const auto& semantic=collections[preferred];
        const auto parent = index ? node.Parent : UINT16_MAX;
        std::uint16_t instance = 0;
        for (const auto& prior : parsed.collections)
            if (prior.parent == parent && prior.usage_page == node.LinkUsagePage &&
                prior.usage == node.LinkUsage) ++instance;
        parsed.collections.push_back({semantic.LinkUsagePage, semantic.LinkUsage, parent,
            instance, static_cast<std::uint8_t>(node.CollectionType)});
    }
    std::uint8_t highest_id = 0;
    bool saw_zero = false, saw_nonzero = false;
    for (const auto& cap : buttons) {
        // Microsoft orders each alias group with the preferred usage last.
        if(cap.IsAlias)continue;
        if (!record_report_id(cap.ReportID, saw_zero, saw_nonzero, highest_id))
            return fail("mixed report-ID metadata unsupported");
        const std::uint32_t first = cap.IsRange ? cap.Range.UsageMin : cap.NotRange.Usage;
        const std::uint32_t last = cap.IsRange ? cap.Range.UsageMax : cap.NotRange.Usage;
        const std::uint32_t first_data = cap.IsRange ? cap.Range.DataIndexMin : cap.NotRange.DataIndex;
        const std::uint32_t last_data = cap.IsRange ? cap.Range.DataIndexMax : cap.NotRange.DataIndex;
        if (!first || last < first || last - first >= kMaxControls ||
            last_data < first_data || last_data - first_data < last - first)
            return fail("invalid button usage/data-index range");
        for (std::uint32_t usage = first; usage <= last; ++usage) {
            mapper::input::HidInputField field;
            field.kind = cap.UsagePage == 0x09 ? mapper::input::HidFieldKind::Button
                                               : mapper::input::HidFieldKind::Unsupported;
            field.usage_page = cap.UsagePage;
            field.usage = static_cast<std::uint16_t>(usage);
            field.usage_min = static_cast<std::uint16_t>(first);
            field.usage_max = static_cast<std::uint16_t>(last);
            field.report_id = cap.ReportID;
            field.bit_size = 1;
            field.logical_min = 0;
            field.logical_max = 1;
            field.control_index = usage - 1;
            // HidP resolves Array selectors to individual Boolean usages.
            field.variable = true;
            field.relative = !cap.IsAbsolute;
            field.address = mapper::input::HidFieldAddress::DataIndex;
            field.data_index = static_cast<std::uint16_t>(first_data + usage - first);
            field.link_collection = cap.LinkCollection;
            if (!collections.empty() && field.link_collection >= collections.size())
                return fail("button collection index out of range");
            field.report_count = cap.ReportCount;
            parsed.fields.push_back(field);
            if (field.kind == mapper::input::HidFieldKind::Button)
                parsed.buttons = std::max(parsed.buttons, static_cast<std::size_t>(usage));
        }
    }
    for (const auto& cap : values) {
        // Microsoft orders each alias group with the preferred usage last.
        if(cap.IsAlias)continue;
        if (!record_report_id(cap.ReportID, saw_zero, saw_nonzero, highest_id))
            return fail("mixed report-ID metadata unsupported");
        const auto logical_max=cap.LogicalMin<0?std::int64_t(cap.LogicalMax):std::int64_t(std::uint32_t(cap.LogicalMax));
        const bool array=!cap.IsRange && cap.ReportCount>1;
        if (!cap.BitSize || cap.BitSize > (array?64:32) || !cap.ReportCount || cap.ReportCount>kMaxControls ||
            logical_max < cap.LogicalMin)
            return fail("invalid value width/count/logical range");
        const std::uint32_t first = cap.IsRange ? cap.Range.UsageMin : cap.NotRange.Usage;
        const std::uint32_t last = cap.IsRange ? cap.Range.UsageMax : cap.NotRange.Usage;
        const std::uint32_t first_data = cap.IsRange ? cap.Range.DataIndexMin : cap.NotRange.DataIndex;
        const std::uint32_t last_data = cap.IsRange ? cap.Range.DataIndexMax : cap.NotRange.DataIndex;
        if (!first || last < first || last - first >= kMaxControls ||
            last_data < first_data || (cap.IsRange && last_data - first_data < last - first))
            return fail("invalid value usage/data-index range");
        for (std::uint32_t usage = first; usage <= last; ++usage) {
          for(std::uint16_t slot=0;slot<(array?cap.ReportCount:1);++slot) {
            mapper::input::HidInputField field;
            field.value_array=array;field.array_slot=slot;
            field.usage_page = cap.UsagePage;
            field.usage = static_cast<std::uint16_t>(usage);
            field.usage_min = static_cast<std::uint16_t>(first);
            field.usage_max = static_cast<std::uint16_t>(last);
            field.report_id = cap.ReportID;
            field.bit_size = static_cast<std::uint8_t>(cap.BitSize);
            field.logical_min = cap.LogicalMin;
            field.logical_max = logical_max;
            const auto physical_max=cap.PhysicalMin<0?std::int64_t(cap.PhysicalMax):std::int64_t(std::uint32_t(cap.PhysicalMax));
            if(cap.PhysicalMin || cap.PhysicalMax) {
                field.physical_min=cap.PhysicalMin;field.physical_max=physical_max;
            }
            if (cap.Units || cap.UnitsExp) {
                field.unit = cap.Units;
                const auto nibble = static_cast<std::uint8_t>(cap.UnitsExp & 0x0fU);
                field.unit_exponent = static_cast<std::int8_t>(nibble < 8 ? nibble : nibble - 16);
            }
            field.variable = (cap.BitField & 0x02) != 0;
            field.relative = !cap.IsAbsolute;
            field.address = mapper::input::HidFieldAddress::DataIndex;
            field.data_index = static_cast<std::uint16_t>(first_data + usage - first);
            field.link_collection = cap.LinkCollection;
            if (!collections.empty() && field.link_collection >= collections.size())
                return fail("value collection index out of range");
            field.report_count = cap.ReportCount;
            field.has_null = cap.HasNull;
            if (cap.UsagePage == 0x01 && usage == 0x39) {
                field.kind = mapper::input::HidFieldKind::Hat;
                field.control_index = static_cast<std::uint32_t>(parsed.hats++);
            } else if (cap.UsagePage == 0x01 && usage >= 0x30 && usage <= 0x38) {
                field.kind = mapper::input::HidFieldKind::Axis;
                field.control_index = field.relative
                    ? std::numeric_limits<std::uint32_t>::max()
                    : static_cast<std::uint32_t>(parsed.axes++);
            }
            parsed.fields.push_back(field);
            if(parsed.fields.size()>kMaxControls)return fail("too many HID fields");
          }
        }
    }
    if (parsed.buttons > kMaxControls || parsed.axes > kMaxControls || parsed.hats > kMaxControls ||
        (parsed.fields.size() && parsed.input_report_bytes < 2))
        return fail("input capability exceeds safe report/control bounds");
    for(std::size_t index=0;index<parsed.collections.size();++index) {
        auto node=static_cast<std::uint16_t>(index);std::size_t depth=0;
        while(node!=UINT16_MAX) {
            if(node>=parsed.collections.size() || ++depth>parsed.collections.size())return fail("cyclic HID collection tree");
            node=parsed.collections[node].parent;
        }
    }
    parsed.numbered_reports = saw_nonzero;
    // HidP_CAPS supplies only the collection-wide maximum input length. The
    // per-ID payload bit lengths and raw bit offsets are *not* in these caps.
    // Zero here means unavailable, not an empty report.
    parsed.report_bits.resize(static_cast<std::size_t>(highest_id) + 1, 0);
    result = std::move(parsed);
    if (error) *error = nullptr;
    return true;
}

} // namespace mapper::platform::windows::input
