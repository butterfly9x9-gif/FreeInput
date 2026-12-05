#pragma once

#include "input/protocol.h"
#include "input/report_router.h"
#include "input/runtime_sync.h"
#include "input/standard_hid_output.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string_view>

namespace mapper::input {

// One open physical interface, one transport reader and one selected parser.
// The callback follows its source: raw arrival or an explicitly tagged native
// update/poll snapshot. Runtime never starts a periodic sampling/output clock.
class DeviceRuntime final : private ProtocolIO {
public:
    using FrameSink = std::function<void(const UnifiedPhysicalInputFrame&)>;
    DeviceRuntime(DeviceTransport&, PlatformServices&, const ProtocolRegistry&);
    ~DeviceRuntime();
    DeviceRuntime(const DeviceRuntime&) = delete;
    DeviceRuntime& operator=(const DeviceRuntime&) = delete;
    // Optional protocol-originated terminal notification. Transport terminals
    // retain their existing owner path; callback must only enqueue, not close.
    // work_ready only posts/wakes the Input owner; it MUST NOT call process_input
    // inline. Required only for owner-driven raw protocols. No new runtime thread.
    // The caller owns that dispatcher and must quiesce its queued calls before
    // destroying/reopening this Runtime. close cancels waits and joins in-flight
    // protocol execution via operation_mutex_, not an external task scheduler.
    // At least one of FrameSink (internal protocol diagnostics) or StandardHidSink
    // (standard descriptor and binary report only) must be supplied.
    bool open(const ProtocolCandidate&, FrameSink, std::function<void()> protocol_terminal = {},
              std::function<void()> work_ready = {}, StandardHidSink standard_hid_sink = {});
    bool process_input();
    void close() noexcept;
    bool active() const noexcept;
    std::string_view selected_driver() const noexcept;
    std::uint64_t accepted_reports() const noexcept;
    std::uint64_t accepted_native_states() const noexcept;
    std::uint64_t decode_failures() const noexcept;
    std::uint64_t protocol_work_failures() const noexcept;
    std::uint64_t standard_hid_failures() const noexcept;
    const std::string& standard_hid_diagnostic() const noexcept { return standard_hid_diagnostic_; }
    bool disconnected() const noexcept;
    bool control(std::uint32_t command, std::span<const std::uint8_t> payload);
    std::uint64_t next_deadline_ns() const noexcept;
    bool service_due(std::uint64_t now_ns);
    // Owner-thread startup result, retained across close; no per-report logging.
    const std::string& initialization_diagnostic() const noexcept {return initialization_diagnostic_;}
    const std::string& protocol_diagnostic() const noexcept {return protocol_diagnostic_;}

private:
    static void receive_callback(void*, TransportEvent);
    static void deadline_callback(void*);
    void receive(TransportEvent);
    bool notify_device_disconnected() noexcept override;
    bool report_protocol_work_failure() noexcept override;
    bool mark_disconnected() noexcept;
    int get_feature(std::span<std::uint8_t>) override;
    int send_feature(std::span<const std::uint8_t>) override;
    int write(std::span<const std::uint8_t>) override;
    bool set_native_rumble(std::uint8_t, std::uint8_t) override;
    UsbControlIO* usb_control_io() noexcept override;
    UsbBulkIO* usb_bulk_io() noexcept override;
    bool arm_reply_wait() override;
    ReportWaitStatus wait_report(OwnedRawReport&, std::uint32_t timeout_ms) override;
    void finish_reply_wait() noexcept override;
    void cancel_reply_wait() noexcept override;
    std::uint64_t monotonic_time_ns() const override;
    void delay_ms(std::uint32_t) override;
    bool schedule_work_at(std::uint64_t monotonic_ns) override;
    void cancel_scheduled_work() noexcept override;
    ReportWaitStatus next_source_report(OwnedRawReport&, std::uint32_t) override;
    bool publish_source_frame(const UnifiedPhysicalInputFrame&) override;
    void owner_failure() noexcept;
    void publish_standard_hid(const UnifiedPhysicalInputFrame&);

    DeviceTransport& transport_;
    PlatformServices& services_;
    const ProtocolRegistry& registry_;
    std::unique_ptr<ProtocolDevice> device_;
    const ProtocolDriver* driver_{};
    DeviceIdentity identity_{};
    InputSourceKind source_kind_{InputSourceKind::RawReport};
    std::string owned_physical_id_;
    std::string owned_subdevice_id_;
    std::string initialization_diagnostic_;
    std::string protocol_diagnostic_;
    FrameSink sink_;
    StandardHidSink standard_hid_sink_;
    std::unique_ptr<StandardHidOutput> standard_hid_output_;
    std::string standard_hid_diagnostic_;
    std::atomic<std::uint64_t> standard_hid_failures_{0};
    std::function<void()> protocol_terminal_;
    std::function<void()> work_ready_;
    std::atomic<bool> owner_mode_{false};
    ReportRouter owner_reports_{64};
    std::uint64_t owner_sequence_{},owner_timestamp_{};
    bool owner_published_{},owner_fault_{}; // owner execution context only
    std::atomic<bool> ready_{false};
    std::atomic<bool> closing_{true};
    std::atomic<bool> disconnected_{false};
    std::atomic<std::uint64_t> accepted_{0};
    std::atomic<std::uint64_t> native_accepted_{0};
    std::atomic<std::uint64_t> failures_{0};
    std::atomic<std::uint64_t> work_failures_{0};
    std::atomic<std::uint64_t> deadline_ns_{0};
    RuntimeMutex callback_mutex_;
    // Serialize final frame publication against protocol-terminal publication;
    // never held while invoking consume or protocol scheduled work.
    RuntimeMutex publication_mutex_;
    RuntimeMutex operation_mutex_; // control/timer/shutdown; never held by source callback
    std::uint64_t last_sequence_{}; // receive callback thread only
    std::uint64_t last_native_timestamp_{};
};

} // namespace mapper::input
