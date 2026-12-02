#pragma once
#include <cstdint>
#include <optional>
namespace mapper::output {
// Optional platform precision wait. Notifications must be retained until a
// wait consumes them (no lost wake between unlocking and entering wait).
struct WaitSignal {
    virtual ~WaitSignal()=default;
    virtual void notify() noexcept=0;
    virtual void wait(std::optional<std::uint64_t> duration_ns)=0;
};
}
