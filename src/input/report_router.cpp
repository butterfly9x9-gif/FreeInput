#include "input/report_router.h"

#if defined(PICO_ON_DEVICE)
#include "pico/time.h"
#include <cassert>
#else
#include <chrono>
#include <stdexcept>
#endif

namespace mapper::input {

ReportRouter::ReportRouter(std::size_t capacity) : capacity_(capacity)
{
#if defined(PICO_ON_DEVICE)
    assert(capacity_);
    sem_init(&wake_, 0, 1);
#else
    if (!capacity_) throw std::invalid_argument("report wait capacity must be positive");
#endif
}

bool ReportRouter::arm()
{
    std::lock_guard lock(mutex_);
    if (armed_ || disconnected_) return false;
    pending_.clear();
    cancelled_ = overflow_ = false;
    armed_ = true;
    return true;
}

void ReportRouter::publish(std::span<const std::uint8_t> bytes, std::uint64_t timestamp_ns,
                           std::uint64_t sequence)
{
    std::lock_guard lock(mutex_);
    if (!armed_ || cancelled_ || disconnected_ || overflow_) return;
    if (pending_.size() == capacity_) {
        overflow_ = true;
        pending_.clear();
    } else {
        pending_.push_back({{bytes.begin(), bytes.end()}, timestamp_ns, sequence});
    }
#if defined(PICO_ON_DEVICE)
    sem_release(&wake_);
#else
    wake_.notify_all();
#endif
}

ReportWaitStatus ReportRouter::wait_next(OwnedRawReport& result, std::uint32_t timeout_ms)
{
#if defined(PICO_ON_DEVICE)
    // A receive callback may run on the other core or a platform dispatcher.
    // The semaphore is a notification only; the protected queue is authoritative.
    const auto deadline = time_us_64() + std::uint64_t(timeout_ms) * 1000;
    for (;;) {
        {
            std::lock_guard lock(mutex_);
            if (!armed_) return ReportWaitStatus::Busy;
            if (disconnected_) return ReportWaitStatus::Disconnected;
            if (cancelled_) return ReportWaitStatus::Cancelled;
            if (overflow_) return ReportWaitStatus::Overflow;
            if (!pending_.empty()) {
                result = std::move(pending_.front());
                pending_.pop_front();
                return ReportWaitStatus::Report;
            }
        }
        const auto now = time_us_64();
        if (now >= deadline) return ReportWaitStatus::Timeout;
        const auto remaining = std::uint32_t((deadline - now + 999) / 1000);
        if (!sem_acquire_timeout_ms(&wake_, remaining)) return ReportWaitStatus::Timeout;
    }
#else
    std::unique_lock lock(mutex_);
    if (!armed_) return ReportWaitStatus::Busy;
    if (!wake_.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] {
            return cancelled_ || disconnected_ || overflow_ || !pending_.empty();
        })) return ReportWaitStatus::Timeout;
    if (disconnected_) return ReportWaitStatus::Disconnected;
    if (cancelled_) return ReportWaitStatus::Cancelled;
    if (overflow_) return ReportWaitStatus::Overflow;
    result = std::move(pending_.front());
    pending_.pop_front();
    return ReportWaitStatus::Report;
#endif
}

void ReportRouter::finish() noexcept
{
    std::lock_guard lock(mutex_);
    armed_ = false;
    pending_.clear();
#if defined(PICO_ON_DEVICE)
    sem_release(&wake_);
#else
    wake_.notify_all();
#endif
}

void ReportRouter::cancel() noexcept
{
    std::lock_guard lock(mutex_);
    cancelled_ = true;
    pending_.clear();
#if defined(PICO_ON_DEVICE)
    sem_release(&wake_);
#else
    wake_.notify_all();
#endif
}

void ReportRouter::disconnect() noexcept
{
    std::lock_guard lock(mutex_);
    disconnected_ = true;
    pending_.clear();
#if defined(PICO_ON_DEVICE)
    sem_release(&wake_);
#else
    wake_.notify_all();
#endif
}

void ReportRouter::reset() noexcept
{
    std::lock_guard lock(mutex_);
    armed_ = cancelled_ = disconnected_ = overflow_ = false;
    pending_.clear();
#if defined(PICO_ON_DEVICE)
    sem_release(&wake_);
#else
    wake_.notify_all();
#endif
}

} // namespace mapper::input
