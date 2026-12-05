#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "platform/windows/hid_field_values.h"

#include <Windows.h>
#include <hidsdi.h>
#include <hidpi.h>

#include <algorithm>
#include <bit>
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

std::int64_t logical_value(std::uint64_t raw, const mapper::input::HidInputField& field)
{
    if(field.bit_size<64) {
        const auto mask=(std::uint64_t{1}<<field.bit_size)-1;
        raw&=mask;
        if(field.logical_min<0 && (raw&(std::uint64_t{1}<<(field.bit_size-1))))raw|=~mask;
    }
    return std::bit_cast<std::int64_t>(raw);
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
        return extract_hidp_values(preparsed_,caps_,report,description,values);
    }
private:
    PHIDP_PREPARSED_DATA preparsed_{};
    HIDP_CAPS caps_{};
};
}

bool extract_hidp_values(PHIDP_PREPARSED_DATA preparsed,const HIDP_CAPS& caps,
    std::span<const std::uint8_t> report,const mapper::input::HidInputDescription& description,
    std::vector<mapper::input::HidFieldValue>& values,const HidPValueCalls& calls)
{
    values.clear();
    if(report.empty() || report.size()!=caps.InputReportByteLength ||
       description.input_report_bytes!=caps.InputReportByteLength ||
       !caps.NumberInputDataIndices || caps.NumberInputDataIndices>4096)return false;
    std::vector<mapper::input::HidFieldValue> decoded;
    std::vector<HIDP_DATA> data(caps.NumberInputDataIndices);
    ULONG count=static_cast<ULONG>(data.size());
    auto* bytes=reinterpret_cast<PCHAR>(const_cast<std::uint8_t*>(report.data()));
    if(calls.data(HidP_Input,data.data(),&count,preparsed,bytes,static_cast<ULONG>(report.size()))!=HIDP_STATUS_SUCCESS || count>data.size())return false;
    const auto id=description.numbered_reports?report[0]:0;
    for(ULONG n=0;n<count;++n) {
        const auto& datum=data[n];
        const auto it=std::find_if(description.fields.begin(),description.fields.end(),[&](const auto& field){
            return !field.value_array && field.report_id==id &&
                field.address==mapper::input::HidFieldAddress::DataIndex && field.data_index==datum.DataIndex;
        });
        if(it==description.fields.end())continue;
        if(!it->bit_size || it->bit_size>32)return false;
        const auto raw=it->bit_size==1 ? std::uint64_t(datum.On?1:0):std::uint64_t(datum.RawValue);
        decoded.push_back({static_cast<std::size_t>(it-description.fields.begin()),logical_value(raw,*it),raw,true});
    }
    for(std::size_t index=0;index<description.fields.size();++index) {
        const auto& field=description.fields[index];
        if(!field.value_array || field.array_slot || field.report_id!=id)continue;
        if(!field.bit_size || field.bit_size>64 || field.report_count<2 || field.report_count>4096)return false;
        const auto size=(std::size_t(field.bit_size)*field.report_count+7)/8;
        if(size>UINT16_MAX)return false;
        std::vector<char> buffer(size);
        if(calls.array(HidP_Input,field.usage_page,field.link_collection,field.usage,buffer.data(),
            static_cast<USHORT>(size),preparsed,bytes,static_cast<ULONG>(report.size()))!=HIDP_STATUS_SUCCESS)return false;
        for(std::size_t slot=0;slot<field.report_count;++slot) {
            if(index+slot>=description.fields.size())return false;
            const auto& member=description.fields[index+slot];
            if(!member.value_array || member.array_slot!=slot || member.usage!=field.usage ||
               member.report_id!=id || member.data_index!=field.data_index || member.link_collection!=field.link_collection)return false;
            std::uint64_t raw=0;
            for(unsigned bit=0;bit<field.bit_size;++bit) {
                const auto pos=slot*field.bit_size+bit;
                raw|=std::uint64_t((std::uint8_t(buffer[pos/8])>>(pos%8))&1)<<bit;
            }
            decoded.push_back({index+slot,logical_value(raw,member),raw,true});
        }
    }
    values=std::move(decoded);return true;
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
