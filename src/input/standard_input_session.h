#pragma once
#include "input/protocol.h"
#include "input/translated_report.h"
#include <functional>

namespace mapper::input {
// FreeInput owns the receipt, not the translator. Neither field identity nor
// physical meaning is obtained from it; all input values go through HID.
struct HidReceipt {
    DeviceIdentity identity{};
    std::uint64_t sequence{}, arrival_ns{};
    InputProvenance provenance{};
};
// Host ingress: native standard HID, native-API adaptation, or FreeHid's public
// bytes-only Session. The only published frame is standard-HID-decoded.
class StandardInputSession final {
public:
    using Sink=std::function<void(const UnifiedPhysicalInputFrame&)>;
    using ReportObserver=std::function<void(const freehid::Report&,const HidReceipt&)>;
    StandardInputSession(DeviceTransport&,PlatformServices&,const ProtocolRegistry&);
    ~StandardInputSession();
    bool open(const ProtocolCandidate&,Sink,std::function<void()> terminal={},ReportObserver={});
    void close() noexcept;
    bool control(std::uint32_t,std::span<const std::uint8_t>);
    std::string_view selected_driver() const noexcept;
    std::string initialization_diagnostic() const;
    std::string protocol_diagnostic() const;
    std::uint64_t accepted_reports() const noexcept;
    std::uint64_t accepted_native_states() const noexcept;
    std::uint64_t decode_failures() const noexcept;
    std::uint64_t ingress_failures() const noexcept;
    std::uint64_t protocol_work_failures() const noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
