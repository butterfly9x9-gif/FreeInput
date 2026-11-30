#include "platform/windows/platform_services.h"

#include <algorithm>
#include <chrono>

namespace mapper::platform::windows {
namespace {
using Clock = std::chrono::steady_clock;
Clock::time_point point(std::uint64_t ns) {
    return Clock::time_point{std::chrono::nanoseconds{ns}};
}
}

SteadyDeadlineServices::SteadyDeadlineServices() : worker_([this] { run(); }) {}
SteadyDeadlineServices::~SteadyDeadlineServices() {
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
        timers_.clear();
    }
    changed_.notify_all();
    worker_.join();
}

std::uint64_t SteadyDeadlineServices::monotonic_time_ns() const {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        Clock::now().time_since_epoch()).count());
}
bool SteadyDeadlineServices::arm_one_shot(std::uint64_t at_ns, void* context,
                                          DeadlineCallback callback) {
    if (!context || !callback) return false;
    {
        std::lock_guard lock(mutex_);
        if (stopping_) return false;
        timers_[context] = {at_ns, callback};
    }
    changed_.notify_all();
    return true;
}
void SteadyDeadlineServices::cancel_one_shot(void* context) noexcept {
    {
        std::lock_guard lock(mutex_);
        timers_.erase(context);
    }
    changed_.notify_all();
}
void SteadyDeadlineServices::quiesce_one_shot(void* context) noexcept {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [&] { return active_context_ != context; });
}
void SteadyDeadlineServices::run() noexcept {
    std::unique_lock lock(mutex_);
    while (!stopping_) {
        if (timers_.empty()) {
            changed_.wait(lock, [&] { return stopping_ || !timers_.empty(); });
            continue;
        }
        const auto earliest = std::min_element(timers_.begin(), timers_.end(),
            [](const auto& a, const auto& b) { return a.second.at_ns < b.second.at_ns; });
        const auto deadline = earliest->second.at_ns;
        if (changed_.wait_until(lock, point(deadline), [&] {
                return stopping_ || timers_.empty() ||
                    std::any_of(timers_.begin(), timers_.end(), [&](const auto& item) {
                        return item.second.at_ns < deadline;
                    });
            })) continue;
        // A cancellation or replacement may have happened while waiting.
        const auto due = std::min_element(timers_.begin(), timers_.end(),
            [](const auto& a, const auto& b) { return a.second.at_ns < b.second.at_ns; });
        if (due == timers_.end() || due->second.at_ns > monotonic_time_ns()) continue;
        void* context = due->first;
        const auto callback = due->second.callback;
        timers_.erase(due);
        active_context_ = context;
        lock.unlock();
        try { callback(context); } catch (...) {}
        lock.lock();
        active_context_ = nullptr;
        changed_.notify_all();
    }
}
} // namespace mapper::platform::windows
