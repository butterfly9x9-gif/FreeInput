#pragma once

#include "input/input.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>
#include <optional>

namespace mapper::input {

// HID semantics are shared with Core without importing protocol or transport
// execution APIs. HidP DataIndex and raw bit offsets remain distinct.

// A platform HID frontend may extract logical values without exposing its
// native parser's addressing scheme. field_index refers to the description's
// field vector, never to a Windows DataIndex or a USB bit offset.
struct HidFieldValue {
    std::size_t field_index{};
    std::int64_t logical_value{};
    std::uint32_t raw_bits{};
    bool has_raw_bits{};
};
class HidFieldValueSource {
public:
    virtual ~HidFieldValueSource() = default;
    virtual bool extract(std::span<const std::uint8_t> report,
                         const HidInputDescription& description,
                         std::vector<HidFieldValue>& values) = 0;
};

enum class InputSourceKind : std::uint8_t { RawReport, NativeState };
enum class SourceDeviceClass : std::uint8_t { Unknown, Physical, Virtual, SessionLogical };
// Descriptor facts supplied only by a raw USB frontend. HID usage and native
// API slots cannot substitute for these; absence preserves existing matching.
struct UsbInterfaceDescriptor {
    std::uint8_t interface_class{};
    std::uint8_t interface_subclass{};
    std::uint8_t interface_protocol{};
};
struct ProtocolCandidate {
    DeviceCandidate device;
    const HidInputDescription* hid_description{};
    HidFieldValueSource* hid_values{}; // optional platform field-value frontend
    InputSourceKind source_kind{InputSourceKind::RawReport};
    // Platform-verified common physical key shared by related HID/native sources;
    // SessionLogical instead carries a session ownership key, not a permanent
    // physical identity. Empty remains valid for legacy raw paths.
    std::string physical_id;
    SourceDeviceClass device_class{SourceDeviceClass::Unknown};
    std::optional<UsbInterfaceDescriptor> usb_interface;
    // Platform-proven child of a shared native receiver, independent of the
    // number/order of currently connected controllers.
    std::string native_child_id;
};

// The sole transport reader is owned by DeviceRuntime. Protocols may arm a
// bounded waiter for command replies; they never issue an OS input read.
class ProtocolIO {
public:
    virtual ~ProtocolIO() = default;
    virtual int get_feature(std::span<std::uint8_t>) = 0;
    virtual int send_feature(std::span<const std::uint8_t>) = 0;
    virtual int write(std::span<const std::uint8_t>) = 0;
    virtual bool set_native_rumble(std::uint8_t, std::uint8_t) { return false; }
    virtual UsbControlIO* usb_control_io() noexcept = 0;
    virtual UsbBulkIO* usb_bulk_io() noexcept = 0;
    virtual bool arm_reply_wait() = 0;
    virtual ReportWaitStatus wait_report(OwnedRawReport&, std::uint32_t timeout_ms) = 0;
    virtual void finish_reply_wait() noexcept = 0;
    virtual void cancel_reply_wait() noexcept = 0;
    virtual std::uint64_t monotonic_time_ns() const = 0;
    // Initialization/control-thread delay only; never a source cadence clock.
    virtual void delay_ms(std::uint32_t) = 0;
    // One-shot protocol maintenance deadline. Returns false when this
    // platform cannot provide an event timer; no fixed-frequency fallback.
    virtual bool schedule_work_at(std::uint64_t monotonic_ns) = 0;
    virtual void cancel_scheduled_work() noexcept = 0;
    // A protocol may observe loss of a controller while its receiver/transport
    // stays online. Latch the existing terminal lifecycle, never close from a
    // source/timer callback. Unsupported external implementations return false.
    virtual bool notify_device_disconnected() noexcept { return false; }
    // A protocol's scheduled maintenance can fail independently of an ordinary
    // terminal disconnect. Report that fault explicitly; the host then uses
    // its existing fail-stop path and counts a protocol-work failure.
    virtual bool report_protocol_work_failure() noexcept = 0;
    // Optional owner-driven protocols pull the sole ordered source stream and
    // publish before advancing to the next report. Defaults reject: existing
    // inline/native producers retain source compatibility and behavior. This is
    // an internal C++ interface extension: dependents must be rebuilt, not ABI mixed.
    virtual ReportWaitStatus next_source_report(OwnedRawReport&, std::uint32_t) { return ReportWaitStatus::Busy; }
    virtual bool publish_source_frame(const UnifiedPhysicalInputFrame&) { return false; }
};

class ProtocolDevice {
public:
    virtual ~ProtocolDevice() = default;
    virtual bool initialize(ProtocolIO&) = 0;
    virtual DeviceCapabilities capabilities() const = 0;
    // Complete logical input declaration when available before initialization.
    // A null result means unknown, not an empty device.
    virtual std::shared_ptr<const HidInputDescription> declared_hid_description() const { return {}; }
    // Opt-in only. The same DeviceRuntime queues bounded reports; an external
    // Input owner is notified to invoke process_input(), never on the reader.
    virtual bool owner_driven() const noexcept { return false; }
    virtual bool process_input(ProtocolIO&) { return false; }
    // consume runs on the source callback. control and scheduled work may run
    // on a host thread while reports arrive; a protocol module must protect
    // any state shared with those operations. Waiting for replies must never
    // hold a lock needed by the source callback.
    virtual bool consume(RawReport, UnifiedPhysicalInputFrame&) = 0;
    // Optional source branch. Raw protocols reject it by default.
    virtual bool consume_native(const UnifiedPhysicalInputFrame&, UnifiedPhysicalInputFrame&) { return false; }
    // Protocol-owned auxiliary reports (for example command replies) are
    // observed by the same ordered transport stream, but are not physical
    // state generations. The Runtime never interprets report IDs itself.
    virtual bool is_auxiliary_report(RawReport) const noexcept { return false; }
    // Optional protocol processing without publishing a physical state (e.g.
    // GIP identification chunks/ACK). Default preserves the legacy skip.
    // Called on the sole source callback; failures use existing fail-stop stats.
    virtual bool handle_auxiliary_report(RawReport, ProtocolIO&) { return true; }
    virtual bool control(std::uint32_t command, std::span<const std::uint8_t> payload,
                         ProtocolIO&) { return false; }
    virtual void on_scheduled_work(ProtocolIO&) {}
    virtual void shutdown(ProtocolIO&) noexcept = 0;
    // Optional final diagnostic text, read only after callbacks/work quiesce.
    // Never used for device selection, mapping or lifecycle decisions.
    virtual std::string diagnostic_summary() const { return {}; }
};

class ProtocolDriver {
public:
    virtual ~ProtocolDriver() = default;
    virtual std::string_view id() const noexcept = 0;
    virtual int priority() const noexcept = 0;
    virtual TransportCapabilities required_capabilities() const noexcept {
        return capability(TransportCapability::HidIo);
    }
    virtual bool matches(const ProtocolCandidate&) const noexcept = 0;
    enum class PairRole : std::uint8_t { None, JoyCon1Left, JoyCon1Right, JoyCon2Left, JoyCon2Right };
    virtual PairRole pair_role(const ProtocolCandidate&) const noexcept { return PairRole::None; }
    // Optional protocol-owned slot within a physical attachment. Empty keeps
    // the existing whole-device identity/lease. This labels an attachment slot,
    // NOT a verified child serial or a combined controller. No App/VID table.
    virtual std::string_view subdevice_id(const ProtocolCandidate&) const noexcept { return {}; }
    // Optional, protocol-owned allowlist for input setup/recovery/close reports.
    // App authorization can grant this narrow policy without granting arbitrary
    // device control, feature writes, or any mapped OS output. Default deny.
    virtual bool permits_feedback_write(Bus, std::span<const std::uint8_t>) const noexcept { return false; }
    virtual bool permits_input_lifecycle_write(std::span<const std::uint8_t>) const noexcept { return false; }
    // Optional USB setup permission. Claim and bounded bulk transactions are
    // separate from HID output permission; both default to deny. IN spans
    // describe requested capacity, not received bytes. No control transfers
    // are authorized by these hooks. Platform identities never enter policy.
    virtual bool permits_input_usb_interface(std::uint8_t) const noexcept { return false; }
    virtual bool permits_input_usb_bulk(const UsbEndpointInfo&,
        std::span<const std::uint8_t>, std::uint32_t) const noexcept { return false; }
    // Optional active identification uses the already-open shared I/O stream.
    // A probe may issue feature/output requests or wait for reports, but never
    // owns another reader. Returning false permits the next matching driver.
    virtual bool probe(const ProtocolCandidate&, ProtocolIO&) const { return true; }
    virtual std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const = 0;
};

enum class MatchStatus : std::uint8_t { Matched, NoMatch, Ambiguous };
struct DriverSelection {
    MatchStatus status{MatchStatus::NoMatch};
    const ProtocolDriver* driver{};
};
class ProtocolRegistry {
public:
    ProtocolRegistry();
    ~ProtocolRegistry();
    ProtocolRegistry(const ProtocolRegistry&) = delete;
    ProtocolRegistry& operator=(const ProtocolRegistry&) = delete;
    void add(const ProtocolDriver&);
    DriverSelection select(const ProtocolCandidate&) const noexcept;
    std::vector<const ProtocolDriver*> matching(const ProtocolCandidate&) const;
    std::string_view subdevice_id(const ProtocolCandidate&) const noexcept;
private:
    struct Ownership;
    friend class DeviceRuntime;
    bool claim_source(const std::string&,const std::string&,const void*) const;
    void release_source(const std::string&,const std::string&,const void*) const noexcept;
    std::vector<const ProtocolDriver*> drivers_;
    // Source lease synchronization belongs to the host runtime, not every
    // portable protocol translation unit that includes this descriptor API.
    std::unique_ptr<Ownership> owners_;
};

// A whole-device publisher conflicts with every child; distinct validated
// slots may coexist. Empty legacy physical IDs do not acquire shared leases.
inline bool source_scopes_overlap(std::string_view a,std::string_view as,
    std::string_view b,std::string_view bs) noexcept {
    return !a.empty() && a==b && (as.empty() || bs.empty() || as==bs);
}

} // namespace mapper::input
