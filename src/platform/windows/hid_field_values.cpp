#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "platform/windows/hid_field_values.h"

#include <Windows.h>
#include <hidsdi.h>
#include <hidpi.h>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace mapper::platform::windows {
namespace {
std::wstring wide(const std::string& text)
{
    if (text.empty()) return {};
    const auto count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                            text.c_str(), -1, nullptr, 0);
    if (count <= 1) return {};
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(), -1,
                            result.data(), count) != count) return {};
    result.pop_back();
    return result;
}

std::int64_t logical_value(std::uint32_t raw, const mapper::input::HidInputField& field)
{
    if (field.logical_min >= 0 || field.bit_size == 0 || field.bit_size > 32)
        return raw;
    if (field.bit_size == 32) return static_cast<std::int32_t>(raw);
    const auto mask = (std::uint32_t{1} << field.bit_size) - 1U;
    raw &= mask;
    if (!(raw & (std::uint32_t{1} << (field.bit_size - 1U))))
        return static_cast<std::int32_t>(raw);
    return static_cast<std::int32_t>(static_cast<std::int64_t>(raw) -
                                      (std::int64_t{1} << field.bit_size));
}

class HidPValues final : public mapper::input::HidFieldValueSource {
public:
    HidPValues(PHIDP_PREPARSED_DATA preparsed, HIDP_CAPS caps)
        : preparsed_(preparsed), caps_(caps) {}
    ~HidPValues() override { HidD_FreePreparsedData(preparsed_); }
    bool extract(std::span<const std::uint8_t> report,
                 const mapper::input::HidInputDescription& description,
                 std::vector<mapper::input::HidFieldValue>& values) override
    {
        values.clear();
        if (report.empty() || report.size() != caps_.InputReportByteLength ||
            description.input_report_bytes != caps_.InputReportByteLength ||
            !caps_.NumberInputDataIndices || caps_.NumberInputDataIndices > 4096)
            return false;
        std::vector<HIDP_DATA> data(caps_.NumberInputDataIndices);
        ULONG count = static_cast<ULONG>(data.size());
        // HidP's signature is mutable, but its input report is not modified.
        const auto status = HidP_GetData(HidP_Input, data.data(), &count, preparsed_,
            reinterpret_cast<PCHAR>(const_cast<std::uint8_t*>(report.data())),
            static_cast<ULONG>(report.size()));
        if (status != HIDP_STATUS_SUCCESS || count > data.size()) return false;
        const auto id = description.numbered_reports ? report[0] : 0;
        for (ULONG n = 0; n < count; ++n) {
            const auto& datum = data[n];
            const auto it = std::find_if(description.fields.begin(), description.fields.end(),
                [&](const mapper::input::HidInputField& field) {
                    return field.report_id == id &&
                           field.address == mapper::input::HidFieldAddress::DataIndex &&
                           field.data_index == datum.DataIndex;
                });
            if (it == description.fields.end()) continue; // unsupported HID item
            const auto index = static_cast<std::size_t>(it - description.fields.begin());
            const auto raw = it->kind == mapper::input::HidFieldKind::Button
                ? static_cast<std::uint32_t>(datum.On ? 1 : 0) : datum.RawValue;
            values.push_back({index, logical_value(raw, *it), raw, true});
        }
        return true;
    }
private:
    PHIDP_PREPARSED_DATA preparsed_{};
    HIDP_CAPS caps_{};
};
}

std::unique_ptr<mapper::input::HidFieldValueSource> make_hidp_field_values(
    const mapper::input::PlatformDeviceLocator& locator)
{
    const auto path = wide(locator.opaque);
    if (path.empty()) return {};
    HANDLE file = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    PHIDP_PREPARSED_DATA preparsed = nullptr;
    HIDP_CAPS caps{};
    const bool valid = HidD_GetPreparsedData(file, &preparsed) &&
                       HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS &&
                       caps.NumberInputDataIndices > 0 &&
                       caps.NumberInputDataIndices <= 4096;
    CloseHandle(file);
    if (!valid) {
        if (preparsed) HidD_FreePreparsedData(preparsed);
        return {};
    }
    return std::make_unique<HidPValues>(preparsed, caps);
}

} // namespace mapper::platform::windows
