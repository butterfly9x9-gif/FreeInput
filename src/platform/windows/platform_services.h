#pragma once

#include "input/input.h"

#include <condition_variable>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace mapper::platform::windows {

// OS-independent implementation kept at the Windows platform edge. The one
// worker waits for the nearest protocol deadline; it never polls input.
class SteadyDeadlineServices final : public input::PlatformServices {
public:
    SteadyDeadlineServices();
    ~SteadyDeadlineServices() override;
    SteadyDeadlineServices(const SteadyDeadlineServices&) = delete;
    SteadyDeadlineServices& operator=(const SteadyDeadlineServices&) = delete;

    std::uint64_t monotonic_time_ns() const override;
    bool arm_one_shot(std::uint64_t at_ns, void* context, DeadlineCallback callback) override;
    void cancel_one_shot(void* context) noexcept override;
    void quiesce_one_shot(void* context) noexcept override;

private:
    struct Entry { std::uint64_t at_ns; DeadlineCallback callback; };
    void run() noexcept;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::unordered_map<void*, Entry> timers_;
    std::thread worker_;
    void* active_context_{};
    bool stopping_{};
};

} // namespace mapper::platform::windows
