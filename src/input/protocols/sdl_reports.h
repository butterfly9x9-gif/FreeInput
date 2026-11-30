#pragma once
#include "input/protocol.h"
namespace mapper::input::protocols {
// Two source recipes, one adapter/lifecycle and publication implementation.
enum class SdlReportFamily {Luna,Stadia};
class SdlReportDriver final:public ProtocolDriver {
    SdlReportFamily family_;
public:
    explicit SdlReportDriver(SdlReportFamily f):family_(f){}
    std::string_view id() const noexcept override;
    int priority() const noexcept override{return 100;}
    bool matches(const ProtocolCandidate&) const noexcept override;
    bool permits_input_lifecycle_write(std::span<const std::uint8_t>) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};
}
