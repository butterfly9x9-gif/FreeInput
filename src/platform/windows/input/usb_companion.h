#pragma once
#include "platform/windows/input/windows_input.h"
#include <functional>

namespace mapper::platform::windows::input {
// A companion owns only an already driver-bound interface of the SAME USB
// device. It never reads HID reports or publishes frames. Factory is invoked
// only when the owning DeviceTransport is explicitly opened.
struct UsbCompanion : mapper::input::UsbControlIO, mapper::input::UsbBulkIO {
    virtual ~UsbCompanion() = default;
};
using UsbCompanionFactory = std::function<std::unique_ptr<UsbCompanion>(
    const mapper::input::PlatformDeviceLocator&)>;
std::shared_ptr<mapper::input::DeviceTransport> with_usb_companion(
    std::shared_ptr<mapper::input::DeviceTransport>, UsbCompanionFactory);
// No enumeration, opening, driver mutation or device I/O at construction.
UsbCompanionFactory win32_usb_companion_factory();
}
