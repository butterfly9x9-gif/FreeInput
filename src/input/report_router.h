#pragma once

#include "input/input.h"
#include "input/runtime_sync.h"

#if defined(PICO_ON_DEVICE)
#include "pico/sem.h"
#else
#include <condition_variable>
#endif
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <span>

namespace mapper::input {

// Copies reports only while one command/reply waiter is armed. The normal
// source callback always receives every report; overflow fails the waiter
// explicitly instead of silently dropping its ordered reply stream.
class ReportRouter {
public:
    explicit ReportRouter(std::size_t capacity = 64);
    bool arm();
    void publish(std::span<const std::uint8_t> bytes, std::uint64_t timestamp_ns,
                 std::uint64_t sequence);
    ReportWaitStatus wait_next(OwnedRawReport& result, std::uint32_t timeout_ms);
    void finish() noexcept;
    void cancel() noexcept;
    void disconnect() noexcept;
    void reset() noexcept;

private:
    const std::size_t capacity_;
    RuntimeMutex mutex_;
#if defined(PICO_ON_DEVICE)
    semaphore_t wake_{};
#else
    std::condition_variable wake_;
#endif
    std::deque<OwnedRawReport> pending_;
    bool armed_{};
    bool cancelled_{};
    bool disconnected_{};
    bool overflow_{};
};

} // namespace mapper::input
