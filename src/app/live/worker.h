#pragma once
#include "app/live/pump.h"
#include <condition_variable>
#include <thread>

namespace mapper::app::live {
// One owner thread for input, output and visibility leases. Lifecycle
// commands are acknowledged only after the owner finishes the transition.
class Worker {
    Pump& pump_;
    std::mutex commands_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::atomic_bool stopping_{},paused_{};
    Status published_;
    std::optional<core::execution::Program> replacement_;
    std::optional<bool> gravity_decision_;
    bool pending_{},finished_{},calibrate_{},accepted_{};
    std::thread thread_;
    void run(Authorization);
    void request(std::unique_lock<std::mutex>&);
public:
    explicit Worker(Pump& pump):pump_(pump),published_(pump.status()){}
    Worker(const Worker&)=delete;
    ~Worker();
    Status status()const;
    bool start(Authorization,bool paused=false);
    bool resolve_gravity(bool allow);
    bool pause(bool);
    bool retune(core::execution::Program);
    bool recalibrate();
    bool stop();
};
}
