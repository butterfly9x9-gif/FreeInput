#pragma once

// DeviceRuntime/ReportRouter may be called by the transport receive context
// while the owner performs protocol work. The embedded implementation uses
// a real SDK mutex, never an empty lock. Callbacks acquiring it must be
// dispatched outside IRQ context; this is not an IRQ-safe blocking API.
#if defined(PICO_ON_DEVICE)
#include "pico/mutex.h"
namespace mapper::input {
class RuntimeMutex final {
public:
    RuntimeMutex() { mutex_init(&mutex_); }
    RuntimeMutex(const RuntimeMutex&) = delete;
    RuntimeMutex& operator=(const RuntimeMutex&) = delete;
    void lock() { mutex_enter_blocking(&mutex_); }
    void unlock() { mutex_exit(&mutex_); }
private:
    mutex_t mutex_{};
};
}
#else
#include <mutex>
namespace mapper::input { using RuntimeMutex = std::mutex; }
#endif
