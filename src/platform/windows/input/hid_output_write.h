#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace mapper::platform::windows::input {

// Windows HID writes use the descriptor's longest output report length,
// including its report ID. ProtocolIO reports logical payload bytes, not
// the padded native transfer size. The injected call returns -1 on failure.
template<class NativeWrite>
int write_hid_output(std::span<const std::uint8_t> payload,
                     std::uint16_t output_report_length,
                     std::vector<std::uint8_t>& scratch, NativeWrite&& native_write)
{
    if (payload.empty() || payload.size() > output_report_length) return -1;
    auto transfer = payload;
    if (payload.size() < output_report_length) {
        scratch.assign(output_report_length, 0);
        std::copy(payload.begin(), payload.end(), scratch.begin());
        transfer = scratch;
    }
    // Do not accept short, over-reported or failed native completions.
    return native_write(transfer) == static_cast<int>(transfer.size())
        ? static_cast<int>(payload.size()) : -1;
}

} // namespace mapper::platform::windows::input
