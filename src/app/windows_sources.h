#pragma once
#include "app/orchestrator.h"
#include "platform/windows/input/windows_input.h"
#include "input/logical_devices.h"
#include "platform/windows/xinput_source.h"
#include "platform/windows/input/usb_companion.h"

namespace mapper::app {
// Explicit discovery; construction itself performs no OS I/O. Caller selects
// endpoints and supplies its existing registry and output session.
std::vector<InputEndpoint> discover_windows_sources(
    platform::windows::input::HidApi&, input::PlatformServices&,
    std::function<std::unique_ptr<input::HidFieldValueSource>(const input::PlatformDeviceLocator&)>,
    std::function<bool(const input::DeviceCandidate&,std::size_t)> select = {});
struct LogicalSources {
    std::vector<InputEndpoint> endpoints;
    std::vector<input::LogicalDevice> devices;
    std::vector<std::string> source_diagnostics;
};
// A native API slot is a session key, never a HidHide HID interface path.
std::string_view hidhide_interface(const InputEndpoint&) noexcept;
// Same Discovery/Transport factory as diagnostic candidates, plus Input-owned
// registry grouping. Metadata resolver is injectable; never opens a HID reader.
LogicalSources discover_windows_logical_sources(
    platform::windows::input::HidApi&, input::PlatformServices&,
    const input::ProtocolRegistry&,
    std::function<std::unique_ptr<input::HidFieldValueSource>(const input::PlatformDeviceLocator&)>,
    std::function<std::string(const input::PlatformDeviceLocator&)> physical_identity,
    std::shared_ptr<platform::windows::XInputApi> native = {},
    platform::windows::input::UsbCompanionFactory usb = {});
}
