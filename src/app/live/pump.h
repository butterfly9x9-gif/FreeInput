#pragma once
#include "app/gesture_visibility.h"
#include "app/live/delivery.h"
#include "app/live/sensor_session.h"
#include "core/execution/session.h"
#include <atomic>
#include <memory>

namespace mapper::app::live {
enum class State { Prepared,Active,Paused,Waiting,Failed,Cleanup,Stopped,Review };
enum class Reason { None,Permission,Lease,Missing,Layout,Temporary,Overflow,Lost,Output,Input,Environment,Release };
struct Status {
    State state{State::Prepared};
    Reason reason{};
    Statistics stats;
    SensorStatus sensors;
    unsigned retries{};
    Time retry_at{};
    bool locked{},visibilityHeld{};
};
// Single owner. No platform callbacks into the engine or device writes on
// the caller's UI thread. A host may drive this with a real or virtual clock.
class Pump {
    Clock& clock_;
    Source& source_;
    Environment& env_;
    const Device device_;
    Status status_;
    GestureHolds holds_;
    std::unique_ptr<core::execution::Session> session_;
    std::unique_ptr<CursorFeed> cursor_feed_;
    core::behavior::Cursor cursor_{};
    Delivery delivery_;
    Authorization auth_;
    SensorSession sensors_;
    core::execution::Sampling sampling_;
    void check_gravity();
    void collect();
    bool connected_{},hidden_{},feedback_{};
    Time anchor_{},origin_{},previous_{},healthy_{},resume_at_{};
    std::optional<Time> segment_;
    Reason stage_{};
    void connect(bool paused,bool review=false);
    void finish_connect(bool paused);
    void arm();
    void enter_pause();
    bool silence(bool closing)noexcept;
    bool cleanup()noexcept;
    void fail(Reason)noexcept;
    void exception()noexcept;
    void lost(Reason);
    void consume(Frame*,Time);
public:
    Pump(core::execution::Program,Device,Clock&,Source&,Environment&,Writer&);
    Pump(const Pump&)=delete;
    ~Pump(){if(status_.locked)stop();}
    const Status& status()const{return status_;}
    bool use_calibration(const CalibrationRef& link){
        if(!link||status_.state!=State::Prepared||link.use_count()!=1)return false;
        sensors_.attach(link,device_,clock_.now());
        return true;
    }
    void start(Authorization);
    bool resolve_gravity(bool allow,bool paused);
    bool retune(core::execution::Program) noexcept;
    bool recalibrate();
    void pause(bool);
    void poll(const std::atomic_bool& cancel,const std::atomic_bool& pause_requested);
    bool stop()noexcept;
};
}
