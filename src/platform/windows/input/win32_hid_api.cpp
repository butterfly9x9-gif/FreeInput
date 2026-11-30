#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "platform/windows/input/windows_input.h"
#include "platform/windows/input/hidp_description.h"
#include "platform/windows/input/hid_output_write.h"

#include <Windows.h>
#include <cfgmgr32.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <setupapi.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cwctype>
#include <memory>
#include <string>
#include <vector>

namespace mapper::platform::windows::input {
namespace {

std::string utf8(const wchar_t* value)
{
    if (!value || !*value) return {};
    const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1,
                                          nullptr, 0, nullptr, nullptr);
    if (count <= 1) return {};
    std::string out(static_cast<std::size_t>(count), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1,
                            out.data(), count, nullptr, nullptr) != count) return {};
    out.pop_back();
    return out;
}

std::wstring wide(const std::string& value)
{
    if (value.empty()) return {};
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(),
                                          -1, nullptr, 0);
    if (count <= 1) return {};
    std::wstring out(static_cast<std::size_t>(count), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1,
                            out.data(), count) != count) return {};
    out.pop_back();
    return out;
}

mapper::input::Bus bus_for_devnode(DEVINST node)
{
    for (int depth = 0; depth < 12; ++depth) {
        wchar_t name[128]{};
        ULONG length = sizeof(name);
        if (CM_Get_DevNode_Registry_PropertyW(node, CM_DRP_ENUMERATOR_NAME,
                                               nullptr, name, &length, 0) == CR_SUCCESS) {
            if (_wcsicmp(name, L"USB") == 0) return mapper::input::Bus::Usb;
            if (_wcsicmp(name, L"BTHENUM") == 0 || _wcsicmp(name, L"BTHLEDEVICE") == 0 ||
                _wcsicmp(name, L"BTH") == 0) return mapper::input::Bus::Bluetooth;
        }
        DEVINST parent{};
        if (CM_Get_Parent(&parent, node, 0) != CR_SUCCESS) break;
        node = parent;
    }
    return mapper::input::Bus::Unknown;
}

std::uint8_t interface_number(const std::wstring& path)
{
    std::wstring lower = path;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    const auto pos = lower.find(L"&mi_");
    if (pos == std::wstring::npos || pos + 6 > lower.size()) return 0;
    auto hex = [](wchar_t c) -> int {
        if (c >= L'0' && c <= L'9') return c - L'0';
        if (c >= L'a' && c <= L'f') return c - L'a' + 10;
        return -1;
    };
    const int high = hex(lower[pos + 4]), low = hex(lower[pos + 5]);
    return high < 0 || low < 0 ? 0 : static_cast<std::uint8_t>((high << 4) | low);
}

NextReportStatus failure_status(DWORD error)
{
    if (error == ERROR_OPERATION_ABORTED) return NextReportStatus::Cancelled;
    if (error == ERROR_DEVICE_NOT_CONNECTED || error == ERROR_INVALID_HANDLE ||
        error == ERROR_GEN_FAILURE || error == ERROR_NO_SUCH_DEVICE)
        return NextReportStatus::Disconnected;
    return NextReportStatus::Error;
}

class Win32HidEndpoint final : public HidEndpoint {
public:
    ~Win32HidEndpoint() override { close(); }
    void set_read_diagnostics(HidReadDiagnostics* diagnostics) noexcept override { diagnostics_ = diagnostics; }
    std::size_t last_read_diagnostic_index() const noexcept override { return last_diagnostic_index_; }

    bool open_path(const std::wstring& path)
    {
        read_file_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                 FILE_FLAG_OVERLAPPED, nullptr);
        if (read_file_ == INVALID_HANDLE_VALUE)
            read_file_ = CreateFileW(path.c_str(), GENERIC_READ,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                     FILE_FLAG_OVERLAPPED, nullptr);
        if (read_file_ == INVALID_HANDLE_VALUE) return false;
        control_file_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
        if (control_file_ == INVALID_HANDLE_VALUE)
            control_file_ = CreateFileW(path.c_str(), GENERIC_READ,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
        // A readable input interface remains usable when the optional control
        // handle is unavailable; feature/write calls then fail explicitly.
        PHIDP_PREPARSED_DATA preparsed = nullptr;
        HIDP_CAPS caps{};
        if (!HidD_GetPreparsedData(read_file_, &preparsed)) return false;
        const bool valid = HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS;
        HidD_FreePreparsedData(preparsed);
        if (!valid || caps.InputReportByteLength == 0) return false;
        buffer_.resize(caps.InputReportByteLength);
        output_report_length_ = caps.OutputReportByteLength;
        read_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        return read_event_ != nullptr;
    }

    bool begin_read() override
    {
        return read_event_ && read_file_ != INVALID_HANDLE_VALUE && !pending_ && arm_read();
    }

    NextReportStatus next(mapper::input::OwnedRawReport& result) override
    {
        if (!pending_) return next_failure_;
        const auto wait_enter = diagnostics_ ? hid_diagnostic_now_ns() : 0;
        const auto waited = WaitForSingleObject(read_event_, INFINITE);
        const auto wait_return = diagnostics_ ? hid_diagnostic_now_ns() : 0;
        if (waited != WAIT_OBJECT_0) {
            pending_ = false;
            record_read_error(wait_enter, wait_return, GetLastError());
            return NextReportStatus::Error;
        }
        DWORD bytes_read = 0;
        if (!GetOverlappedResult(read_file_, &overlapped_, &bytes_read, FALSE)) {
            const auto error = GetLastError();
            pending_ = false;
            record_read_error(wait_enter, wait_return, error);
            return failure_status(error);
        }
        const auto result_return = diagnostics_ ? hid_diagnostic_now_ns() : 0;
        pending_ = false;
        if (!bytes_read || bytes_read > buffer_.size()) {
            record_read_error(wait_enter, wait_return, ERROR_INVALID_DATA);
            return NextReportStatus::Disconnected;
        }
        const auto arrival = std::chrono::steady_clock::now();
        result.bytes.assign(buffer_.begin(), buffer_.begin() + bytes_read);
        result.arrival_timestamp_ns = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(arrival.time_since_epoch()).count());
        HidReadDiagnosticRow row;
        if (diagnostics_) {
            row.kind = HidReadDiagnosticRow::Kind::Report;
            row.thread_id = hid_diagnostic_thread_id();
            row.read_submit_ns = read_submit_ns_;
            row.read_submit_end_ns = read_submit_end_ns_;
            row.immediate = read_immediate_;
            row.wait_enter_ns = wait_enter;
            row.wait_return_ns = wait_return;
            row.result_return_ns = result_return;
            row.bytes = bytes_read;
            row.report_id = result.bytes[0];
            row.byte1 = bytes_read > 1 ? result.bytes[1] : 0;
            if (row.report_id == 0x30 && bytes_read >= 49) {
                std::uint64_t hash = 14695981039346656037ULL;
                for (std::size_t i = 13; i < 49; ++i) {
                    hash ^= result.bytes[i];
                    hash *= 1099511628211ULL;
                }
                row.imu_fingerprint = hash;
            }
        }
        // Preserve the old verified order: the next OS read is pending before
        // the caller parses, routes or publishes this completed report.
        arm_read(); // failure is returned by the following next() call
        if (diagnostics_) {
            row.next_submit_ns = read_submit_ns_;
            row.next_submit_end_ns = read_submit_end_ns_;
            row.next_immediate = read_immediate_;
            // A synchronously completed next read is armed but not pending in
            // the kernel; keep that distinct from ERROR_IO_PENDING.
            row.pending_after = pending_ && !read_immediate_;
            last_diagnostic_index_ = diagnostics_->append(row);
        }
        return NextReportStatus::Report;
    }

    void cancel_read() noexcept override
    {
        const auto begin = diagnostics_ ? hid_diagnostic_now_ns() : 0;
        const auto cancelled = read_file_ != INVALID_HANDLE_VALUE ? CancelIoEx(read_file_, nullptr) : FALSE;
        if (diagnostics_) {
            HidReadDiagnosticRow row;
            row.kind = HidReadDiagnosticRow::Kind::Cancel;
            row.thread_id = hid_diagnostic_thread_id();
            row.event_begin_ns = begin;
            row.event_end_ns = hid_diagnostic_now_ns();
            row.result = cancelled ? 1 : 0;
            diagnostics_->append(row);
        }
    }

    int get_feature(std::span<std::uint8_t> bytes) override
    {
        if (control_file_ == INVALID_HANDLE_VALUE || bytes.empty() || bytes.size() > MAXDWORD) return -1;
        return HidD_GetFeature(control_file_, bytes.data(), static_cast<ULONG>(bytes.size()))
            ? static_cast<int>(bytes.size()) : -1;
    }

    int send_feature(std::span<const std::uint8_t> bytes) override
    {
        if (control_file_ == INVALID_HANDLE_VALUE || bytes.empty() || bytes.size() > MAXDWORD) return -1;
        return HidD_SetFeature(control_file_, const_cast<std::uint8_t*>(bytes.data()),
                               static_cast<ULONG>(bytes.size()))
            ? static_cast<int>(bytes.size()) : -1;
    }

    int write(std::span<const std::uint8_t> bytes) override
    {
        if (control_file_ == INVALID_HANDLE_VALUE || bytes.empty() || bytes.size() > MAXDWORD) return -1;
        return write_hid_output(bytes, output_report_length_, output_buffer_,
            [this](std::span<const std::uint8_t> transfer) {
                DWORD written = 0;
                return WriteFile(control_file_, transfer.data(), static_cast<DWORD>(transfer.size()),
                                 &written, nullptr) ? static_cast<int>(written) : -1;
            });
    }

    void close() noexcept override
    {
        cancel_read();
        pending_ = false;
        if (read_event_) { CloseHandle(read_event_); read_event_ = nullptr; }
        if (read_file_ != INVALID_HANDLE_VALUE) { CloseHandle(read_file_); read_file_ = INVALID_HANDLE_VALUE; }
        if (control_file_ != INVALID_HANDLE_VALUE) { CloseHandle(control_file_); control_file_ = INVALID_HANDLE_VALUE; }
    }

private:
    bool arm_read()
    {
        ResetEvent(read_event_);
        overlapped_ = {};
        overlapped_.hEvent = read_event_;
        DWORD immediate = 0;
        read_submit_ns_ = diagnostics_ ? hid_diagnostic_now_ns() : 0;
        const auto completed = ReadFile(read_file_, buffer_.data(), static_cast<DWORD>(buffer_.size()),
                                        &immediate, &overlapped_) != FALSE;
        const auto error = completed ? ERROR_SUCCESS : GetLastError();
        read_submit_end_ns_ = diagnostics_ ? hid_diagnostic_now_ns() : 0;
        read_immediate_ = completed;
        if (completed || error == ERROR_IO_PENDING) {
            pending_ = true;
            return true;
        }
        next_failure_ = failure_status(error);
        pending_ = false;
        record_read_error(0, 0, error);
        return false;
    }

    void record_read_error(std::uint64_t wait_enter, std::uint64_t wait_return,
                           DWORD error) noexcept
    {
        if (!diagnostics_) return;
        HidReadDiagnosticRow row;
        row.kind = HidReadDiagnosticRow::Kind::ReadError;
        row.thread_id = hid_diagnostic_thread_id();
        row.read_submit_ns = read_submit_ns_;
        row.read_submit_end_ns = read_submit_end_ns_;
        row.immediate = read_immediate_;
        row.wait_enter_ns = wait_enter;
        row.wait_return_ns = wait_return;
        row.result_return_ns = hid_diagnostic_now_ns();
        row.os_error = error;
        diagnostics_->append(row);
    }

    HANDLE read_file_{INVALID_HANDLE_VALUE};
    HANDLE control_file_{INVALID_HANDLE_VALUE};
    HANDLE read_event_{};
    OVERLAPPED overlapped_{};
    HidReadDiagnostics* diagnostics_{};
    std::size_t last_diagnostic_index_{HidReadDiagnostics::invalid_index};
    std::uint64_t read_submit_ns_{}, read_submit_end_ns_{};
    bool read_immediate_{};
    std::vector<std::uint8_t> buffer_;
    std::vector<std::uint8_t> output_buffer_;
    std::uint16_t output_report_length_{};
    bool pending_{};
    NextReportStatus next_failure_{NextReportStatus::Error};
};

class Win32HidApi final : public HidApi {
public:
    bool describe_input(const mapper::input::PlatformDeviceLocator& locator,
                        mapper::input::HidInputDescription& result) override
    {
        result = {};
        const auto path = wide(locator.opaque);
        if (path.empty()) return false;
        HANDLE file = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        PHIDP_PREPARSED_DATA preparsed = nullptr;
        HIDP_CAPS caps{};
        bool valid = HidD_GetPreparsedData(file, &preparsed) &&
                     HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS;
        std::vector<HIDP_BUTTON_CAPS> buttons;
        std::vector<HIDP_VALUE_CAPS> values;
        std::vector<HIDP_LINK_COLLECTION_NODE> collections;
        if (valid && caps.NumberLinkCollectionNodes) {
            collections.resize(caps.NumberLinkCollectionNodes);
            ULONG count = caps.NumberLinkCollectionNodes;
            if (HidP_GetLinkCollectionNodes(collections.data(), &count, preparsed) != HIDP_STATUS_SUCCESS)
                valid = false;
            collections.resize(valid ? count : 0);
        }
        if (valid) {
            buttons.resize(caps.NumberInputButtonCaps);
            USHORT count = caps.NumberInputButtonCaps;
            if (count && HidP_GetButtonCaps(HidP_Input, buttons.data(), &count, preparsed) != HIDP_STATUS_SUCCESS)
                valid = false;
            buttons.resize(valid ? count : 0);
        }
        if (valid) {
            values.resize(caps.NumberInputValueCaps);
            USHORT count = caps.NumberInputValueCaps;
            if (count && HidP_GetValueCaps(HidP_Input, values.data(), &count, preparsed) != HIDP_STATUS_SUCCESS)
                valid = false;
            values.resize(valid ? count : 0);
        }
        if (valid) valid = convert_hidp_input_description(caps, buttons, values, result,
            nullptr, collections);
        if (preparsed) HidD_FreePreparsedData(preparsed);
        CloseHandle(file);
        return valid;
    }

    std::vector<mapper::input::DeviceCandidate> enumerate() override
    {
        std::vector<mapper::input::DeviceCandidate> result;
        GUID guid{};
        HidD_GetHidGuid(&guid);
        HDEVINFO info = SetupDiGetClassDevsW(&guid, nullptr, nullptr,
                                             DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        if (info == INVALID_HANDLE_VALUE) return result;
        SP_DEVICE_INTERFACE_DATA interface_data{};
        interface_data.cbSize = sizeof(interface_data);
        for (DWORD index = 0; SetupDiEnumDeviceInterfaces(info, nullptr, &guid, index,
                                                           &interface_data); ++index) {
            DWORD required = 0;
            SetupDiGetDeviceInterfaceDetailW(info, &interface_data, nullptr, 0,
                                              &required, nullptr);
            if (required < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) continue;
            std::vector<std::uint64_t> storage((required + sizeof(std::uint64_t) - 1) /
                                                sizeof(std::uint64_t));
            auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage.data());
            detail->cbSize = sizeof(*detail);
            SP_DEVINFO_DATA devinfo{};
            devinfo.cbSize = sizeof(devinfo);
            if (!SetupDiGetDeviceInterfaceDetailW(info, &interface_data, detail, required,
                                                  nullptr, &devinfo)) continue;
            HANDLE file = CreateFileW(detail->DevicePath, 0,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE) continue;
            HIDD_ATTRIBUTES attrs{};
            attrs.Size = sizeof(attrs);
            PHIDP_PREPARSED_DATA preparsed = nullptr;
            HIDP_CAPS caps{};
            const bool valid = HidD_GetAttributes(file, &attrs) &&
                HidD_GetPreparsedData(file, &preparsed) &&
                HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS;
            if (preparsed) HidD_FreePreparsedData(preparsed);
            CloseHandle(file);
            if (!valid || caps.InputReportByteLength == 0) continue;
            mapper::input::DeviceCandidate candidate;
            candidate.identity = {attrs.VendorID, attrs.ProductID, attrs.VersionNumber,
                                  caps.UsagePage, caps.Usage, interface_number(detail->DevicePath),
                                  bus_for_devnode(devinfo.DevInst)};
            candidate.locator.opaque = utf8(detail->DevicePath);
            if (candidate.locator.opaque.empty()) continue;
            candidate.hid = {caps.InputReportByteLength, caps.OutputReportByteLength,
                             caps.FeatureReportByteLength, caps.NumberInputButtonCaps,
                             caps.NumberInputValueCaps};
            result.push_back(std::move(candidate));
        }
        SetupDiDestroyDeviceInfoList(info);
        std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
            return a.locator.opaque < b.locator.opaque;
        });
        return result;
    }

    std::unique_ptr<HidEndpoint> open(const mapper::input::PlatformDeviceLocator& locator) override
    {
        const auto path = wide(locator.opaque);
        if (path.empty()) return {};
        auto endpoint = std::make_unique<Win32HidEndpoint>();
        if (!endpoint->open_path(path)) return {};
        return endpoint;
    }
};

} // namespace

std::unique_ptr<HidApi> make_win32_hid_api() { return std::make_unique<Win32HidApi>(); }

} // namespace mapper::platform::windows::input
