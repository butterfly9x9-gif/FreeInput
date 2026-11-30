#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <hidsdi.h>
#include <setupapi.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {

std::vector<std::wstring> ds4_paths()
{
    GUID guid{};
    HidD_GetHidGuid(&guid);
    HDEVINFO devices = SetupDiGetClassDevsW(&guid, nullptr, nullptr,
        DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (devices == INVALID_HANDLE_VALUE) return {};
    std::vector<std::wstring> result;
    for (DWORD index = 0;; ++index) {
        SP_DEVICE_INTERFACE_DATA iface{sizeof(iface)};
        if (!SetupDiEnumDeviceInterfaces(devices, nullptr, &guid, index, &iface)) {
            if (GetLastError() == ERROR_NO_MORE_ITEMS) break;
            continue;
        }
        DWORD bytes = 0;
        SetupDiGetDeviceInterfaceDetailW(devices, &iface, nullptr, 0, &bytes, nullptr);
        if (!bytes) continue;
        std::vector<std::uint8_t> storage(bytes);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage.data());
        detail->cbSize = sizeof(*detail);
        if (!SetupDiGetDeviceInterfaceDetailW(devices, &iface, detail, bytes, nullptr, nullptr))
            continue;
        HANDLE file = CreateFileW(detail->DevicePath, 0,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE) continue;
        HIDD_ATTRIBUTES attributes{sizeof(attributes)};
        const bool match = HidD_GetAttributes(file, &attributes) &&
            attributes.VendorID == 0x054c && attributes.ProductID == 0x09cc;
        CloseHandle(file);
        if (match) result.emplace_back(detail->DevicePath);
    }
    SetupDiDestroyDeviceInfoList(devices);
    return result;
}

bool submit(HANDLE file, std::uint8_t low, std::uint8_t high)
{
    // USB DualShock 4 output report 0x05. Byte 1 bit 0 declares that
    // bytes 4/5 update the small/right and large/left motors.
    std::array<std::uint8_t, 32> report{};
    report[0] = 0x05;
    report[1] = 0x01;
    report[4] = high;
    report[5] = low;
    DWORD written = 0;
    return WriteFile(file, report.data(), static_cast<DWORD>(report.size()),
                     &written, nullptr) && written == report.size();
}

}

int wmain(int argc, wchar_t** argv)
{
    const unsigned low = argc > 1 ? std::stoul(argv[1]) : 160;
    const unsigned high = argc > 2 ? std::stoul(argv[2]) : 80;
    const unsigned duration_ms = argc > 3 ? std::stoul(argv[3]) : 500;
    if (low > 255 || high > 255 || duration_ms > 5000) {
        std::cerr << "usage: mapper_ds4_feedback_probe [low 0..255] [high 0..255] [duration_ms 0..5000]\n";
        return 2;
    }
    const auto paths = ds4_paths();
    if (paths.size() != 1) {
        std::cerr << "expected exactly one present 054C:09CC DS4 HID, found "
                  << paths.size() << "\n";
        return 3;
    }
    HANDLE file = CreateFileW(paths.front().c_str(), GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        std::cerr << "failed to open virtual DS4 for output error=" << GetLastError() << "\n";
        return 4;
    }
    const auto begin = std::chrono::steady_clock::now();
    const bool started = submit(file, static_cast<std::uint8_t>(low),
        static_cast<std::uint8_t>(high));
    if (started && duration_ms) std::this_thread::sleep_for(std::chrono::milliseconds(duration_ms));
    const bool stopped = submit(file, 0, 0);
    CloseHandle(file);
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - begin).count();
    std::cout << "ds4_feedback_probe low=" << low << " high=" << high
              << " duration_requested_ms=" << duration_ms
              << " duration_actual_ms=" << elapsed
              << " start_write=" << started << " stop_write=" << stopped << "\n";
    return started && stopped ? 0 : 5;
}
