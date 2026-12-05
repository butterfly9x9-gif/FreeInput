#pragma once
#include "input/protocol.h"
#include "input/translated_report.h"
#include <functional>

namespace freehid {
// Descriptor + report bytes are the complete functional output contract.
// This does not create an operating-system HID device. A consumer may retain
// this owning value beyond the callback and use any standard HID parser.
enum class Support { Supported, Unsupported, Ambiguous };
struct SupportResult {
    Support status{Support::Unsupported};
    std::string protocol;
    mapper::input::TransportCapabilities required_transport{};
};
enum class OpenStatus { Opened, Unsupported, Ambiguous, InvalidCallback, AlreadyOpen, InitializationFailed };
struct OpenResult {
    OpenStatus status{OpenStatus::InitializationFailed};
    std::string diagnostic;
    explicit operator bool() const noexcept {return status==OpenStatus::Opened;}
};
struct SessionHealth {
    bool active{}, disconnected{};
    std::uint64_t reports{}, rejected_reports{}, encoding_failures{}, protocol_failures{};
};
// Optional pre-open declaration, emitted by the same encoder as live reports.
// Null means initialization/input is required to learn it, not an empty device.
// Neither overload opens or probes hardware. The returned value is standard HID.
std::shared_ptr<const std::vector<std::uint8_t>> describe_input(
    const mapper::input::ProtocolCandidate&);
std::shared_ptr<const std::vector<std::uint8_t>> describe_input(
    const mapper::input::ProtocolRegistry&,const mapper::input::ProtocolCandidate&);
// Output-control availability is separate from input semantics. No layout or
// input capability companion is exposed alongside Report.
bool supports_low_high_feedback(const mapper::input::ProtocolRegistry&,
                                const mapper::input::ProtocolCandidate&);
// Hosts retain enumeration and platform transport ownership. No generic HID
// fallback is installed: Unsupported leaves the transport untouched so the
// host can use its native HID path. Transport/services must outlive Session.
class Session final {
public:
    Session(mapper::input::DeviceTransport&,mapper::input::PlatformServices&);
    // Optional translator registry for embedders providing additional private
    // protocol implementations. Registry and drivers must outlive Session.
    Session(mapper::input::DeviceTransport&,mapper::input::PlatformServices&,
            const mapper::input::ProtocolRegistry&);
    ~Session();
    Session(const Session&)=delete;
    Session& operator=(const Session&)=delete;
    SupportResult query(const mapper::input::ProtocolCandidate&) const;
    // Callbacks run on the source/owner context. terminal and work_ready only
    // notify the host; they must not close/pump inline. Pump queued owner work
    // with process_input() and quiesce it before destroying the session.
    OpenResult open(const mapper::input::ProtocolCandidate&,std::function<void(Report)>,
                    std::function<void()> terminal={},std::function<void()> work_ready={});
    bool process_input();
    SessionHealth health() const;
    std::string_view selected_driver() const noexcept;
    std::string initialization_diagnostic() const;
    std::string protocol_diagnostic() const;
    bool control(std::uint32_t command,std::span<const std::uint8_t> payload);
    void close() noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
