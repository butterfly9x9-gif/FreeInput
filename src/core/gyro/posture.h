#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <numbers>
#include <stdexcept>

namespace mapper::core::posture {
struct Config {
    // Body X pitch, Y yaw, Z roll. hysteresis_deg is the reverse release angle.
    unsigned direction{};
    double threshold_deg{20}, hysteresis_deg{5};
    bool hold{true};
    std::int32_t value{32767};
    double window_seconds{2};
};
inline void validate(const Config& c) {
    if(c.direction>5 || !std::isfinite(c.threshold_deg) || c.threshold_deg<=0 || c.threshold_deg>90 ||
       !std::isfinite(c.hysteresis_deg) || c.hysteresis_deg<=0 || c.hysteresis_deg>90 ||
       !std::isfinite(c.window_seconds) || c.window_seconds<1 || c.window_seconds>5 ||
       c.value < -32768 || c.value > 32767 || !c.value)
        throw std::invalid_argument("invalid gesture direction/angles/window/value");
}
// Body-axis angular displacement within a rolling measurement-time window.
// No world orientation, accelerometer, or pose origin is involved. Clutch gates
// contributions in Core; it does not change the gesture detector's reference.
class State {
    struct Slice {double end, duration, degrees;};
    std::deque<Slice> history_;
    double elapsed_{}, sum_{};
    bool ready_{}, active_{}, output_{};
    std::uint64_t deadline_{}, generation_{};
    void clear_window(){history_.clear();sum_=0;}
public:
    void begin(){*this={};ready_=true;}
    // A gap invalidates accumulated degrees. An already recognized hold
    // still belongs to the user until reversal, gate close or disconnect.
    void break_window(){clear_window();elapsed_=0;}
    void advance(const Config& c,const std::array<float,3>& rate,double dt,std::uint64_t arrival) {
        if(!ready_)begin();
        elapsed_+=dt;
        const std::array<double,6> rates{rate[0],-rate[0],rate[2],-rate[2],rate[1],-rate[1]};
        const double degrees=rates[c.direction]*dt*180/std::numbers::pi*(active_?-1:1);
        history_.push_back({elapsed_,dt,degrees});sum_+=degrees;
        const double cutoff=elapsed_-c.window_seconds;
        while(!history_.empty() && history_.front().end<=cutoff){sum_-=history_.front().degrees;history_.pop_front();}
        if(!history_.empty()){
            auto& s=history_.front();const double expired=cutoff-(s.end-s.duration);
            if(expired>0){const double removed=s.degrees*expired/s.duration;s.duration-=expired;s.degrees-=removed;sum_-=removed;}
        }
        // Moving in the opposite direction cannot accumulate a debt before a gesture.
        if(sum_<0){clear_window();return;}
        if(sum_+1e-9 < (active_?c.hysteresis_deg:c.threshold_deg))return;
        clear_window();
        if(active_){active_=output_=false;return;}
        if(c.hold){active_=output_=true;return;}
        ++generation_;output_=true;
        deadline_=arrival>UINT64_MAX-40'000'000?UINT64_MAX:arrival+40'000'000;
    }
    void expire(std::uint64_t now){if(deadline_ && deadline_<=now){deadline_=0;output_=false;}}
    double travel() const noexcept{return sum_;}
    bool held() const noexcept{return active_;}
    bool ready() const noexcept{return ready_;}
    bool output() const noexcept{return output_;}
    std::uint64_t deadline() const noexcept{return deadline_;}
    std::uint64_t generation() const noexcept{return generation_;}
};
} // namespace mapper::core::posture
