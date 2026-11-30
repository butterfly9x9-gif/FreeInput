#pragma once
#include "contracts/physical_frame.h"
#include <span>
namespace mapper::input {
// Opaque platform locator stays at the platform edge. The portable Input
// module may pass it back to that same platform, but must not parse it.
struct PlatformDeviceLocator { std::string opaque; };
struct DeviceCandidate {
    DeviceIdentity identity{};
    DeviceCapabilities capabilities{};
    PlatformDeviceLocator locator{};
    struct HidInterfaceCapabilities {
        std::uint16_t input_report_bytes{};
        std::uint16_t output_report_bytes{};
        std::uint16_t feature_report_bytes{};
        std::uint16_t input_button_cap_count{};
        std::uint16_t input_value_cap_count{};
    } hid{};
};

struct RawReport {
    std::span<const std::uint8_t> bytes;
    std::uint64_t arrival_timestamp_ns{};
    std::uint64_t sequence{};
};

struct OwnedRawReport {
    std::vector<std::uint8_t> bytes;
    std::uint64_t arrival_timestamp_ns{};
    std::uint64_t sequence{};
};

enum class TransportEventKind : std::uint8_t { Report, Disconnected, Error, NativeState, Liveness };
struct TransportEvent {
    TransportEventKind kind{TransportEventKind::Report};
    RawReport report{}; // bytes are valid only during the callback
    // Already normalized by OUR Input's platform frontend. No native API type
    // or invented HID byte format. Valid only during this same source callback.
    const UnifiedPhysicalInputFrame* native_state{};
    std::uint64_t liveness_ns{}; // host observation only; never a sensor sample
};

enum class ReportWaitStatus : std::uint8_t {
    Report, Timeout, Cancelled, Disconnected, Overflow, Busy
};

// Optional physical-I/O capabilities. They describe what the opened platform
// transport can execute, not which controller protocol is attached to it.
enum class TransportCapability : std::uint32_t {
    HidIo = 1u << 0,
    UsbControlIo = 1u << 1,
    UsbBulkIo = 1u << 2,
    NativeState = 1u << 3,
};
using TransportCapabilities = std::uint32_t;
constexpr TransportCapabilities capability(TransportCapability value) noexcept {
    return static_cast<TransportCapabilities>(value);
}

struct UsbEndpointInfo {
    std::uint8_t interface_number{};
    std::uint8_t address{}; // includes USB direction bit
    std::uint16_t max_packet_bytes{};
};

// USB-capable platforms may provide these independently of HID I/O.
// Request bytes, interface choice and endpoint choice remain protocol knowledge.
// No WinUSB/libusb handle or platform locator crosses this boundary.
struct UsbControlIO {
    virtual ~UsbControlIO() = default;
    virtual bool claim_interface(std::uint8_t number) = 0;
    virtual void release_interface(std::uint8_t number) noexcept = 0;
    virtual int control_transfer(std::uint8_t request_type, std::uint8_t request,
                                 std::uint16_t value, std::uint16_t index,
                                 std::span<std::uint8_t> data,
                                 std::uint32_t timeout_ms) = 0;
    virtual std::vector<UsbEndpointInfo> bulk_endpoints() const = 0;
};

struct UsbBulkIO {
    virtual ~UsbBulkIO() = default;
    virtual int transfer(std::uint8_t endpoint_address,
                         std::span<std::uint8_t> data,
                         std::uint32_t timeout_ms) = 0;
};

struct DeviceDiscovery {
    virtual ~DeviceDiscovery() = default;
    virtual std::vector<DeviceCandidate> enumerate() = 0;
};

struct DeviceTransport {
    virtual ~DeviceTransport() = default;
    virtual bool open(const PlatformDeviceLocator&) = 0;
    virtual void close() noexcept = 0;
    virtual int get_feature(std::span<std::uint8_t>) = 0;
    virtual int send_feature(std::span<const std::uint8_t>) = 0;
    virtual int write(std::span<const std::uint8_t>) = 0;
    // Optional native-source actuator; no HID packet is implied.
    virtual bool set_native_rumble(std::uint8_t, std::uint8_t) { return false; }
    // The frozen Windows HID implementation inherits these HID-only defaults.
    // Optional USB adapters override only the capabilities they actually own.
    virtual TransportCapabilities available_capabilities() const noexcept {
        return capability(TransportCapability::HidIo);
    }
    virtual UsbControlIO* usb_control_io() noexcept { return nullptr; }
    virtual UsbBulkIO* usb_bulk_io() noexcept { return nullptr; }
    // Exactly one source pushes reports or explicitly tagged native snapshots.
    // A platform native Provider may poll; this never schedules Core/Output.
    using Receive = void (*)(void*, TransportEvent);
    virtual bool start_receiving(void* context, Receive callback) = 0;
    // Native snapshots may wait for the protocol consumer to become ready.
    virtual void input_ready() noexcept {}
    // Stop/close are called by the owning lifecycle thread, not from Receive.
    virtual void stop_receiving() noexcept = 0;
    // Arm before sending a command; the sole OS reader observes every report
    // and provides ordered copies to one waiter. The protocol module decides
    // which report, if any, is its reply. No device-specific filtering here.
    virtual bool arm_report_wait() = 0;
    virtual ReportWaitStatus wait_next_report(OwnedRawReport&, std::uint32_t timeout_ms) = 0;
    virtual void finish_report_wait() noexcept = 0;
    virtual void cancel_report_wait() noexcept = 0;
};

struct PlatformServices {
    virtual ~PlatformServices() = default;
    virtual std::uint64_t monotonic_time_ns() const = 0;
    // One-shot event timer; callbacks must not run inline from arm_one_shot.
    // A platform that does not provide one returns false;
    // protocols requiring deferred work must then fail initialization/control
    // explicitly. cancel_one_shot disarms a queued callback without waiting;
    // quiesce_one_shot joins any in-flight callback on the owning close thread.
    // This is not a periodic input clock.
    using DeadlineCallback = void (*)(void*);
    virtual bool arm_one_shot(std::uint64_t, void*, DeadlineCallback) { return false; }
    virtual void cancel_one_shot(void*) noexcept {}
    virtual void quiesce_one_shot(void*) noexcept {}
};

bool valid_frame_shape(const UnifiedPhysicalInputFrame&) noexcept;

} // namespace mapper::input
