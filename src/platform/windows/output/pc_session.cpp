#include "platform/windows/output/pc_session.h"
#include <cmath>
#include <limits>
#include <stdexcept>
#include <algorithm>

namespace mapper::platform::windows::output {
namespace {
bool exact_count(float v) {
    return std::isfinite(v) && std::trunc(v)==v &&
        static_cast<double>(v)>=std::numeric_limits<std::int32_t>::min() &&
        static_cast<double>(v)<=std::numeric_limits<std::int32_t>::max();
}
// Impossible opposed directions cannot be encoded as an octant: reject rather
// than fabricate a direction. Generic four-bit mask stays unchanged upstream.
int octant(std::uint8_t mask) {
    switch(mask) {
    case 0:return 0; case 1:return 1; case 3:return 2; case 2:return 3;
    case 6:return 4; case 4:return 5; case 12:return 6; case 8:return 7;
    case 9:return 8; default:return -1;
    }
}
}
GamepadSession::GamepadSession(std::shared_ptr<GamepadApi> a):api_(std::move(a)) {
    if(!api_) throw std::invalid_argument("gamepad API required; no implicit helper startup");
}
Status GamepadSession::open() {
    if(opened_) return Status::Invalid;
    cancelled_=false;
    auto s=api_->open(); opened_=s==Status::Ok;
    if(!opened_) api_->close();
    return s;
}
Capabilities GamepadSession::capabilities() const { return {pad_families,10,6,1}; }
Status GamepadSession::validate(const core::UnifiedOutputFrame& f) const {
    if(!f.valid) return Status::Invalid;
    if(f.buttons.size()>10 || f.axes.size()>6 || f.hats.size()>1) return Status::Unsupported;
    if(!f.hats.empty() && octant(f.hats[0])<0) return Status::Unsupported;
    // Positive target trigger domain is [0,32767], neutral 0. Do not interpret
    // it as an Input trigger's bipolar normalized physical channel.
    for(std::size_t i=4;i<f.axes.size();++i) if(f.axes[i]<0) return Status::Invalid;
    return Status::Ok;
}
Status GamepadSession::submit_delivery(const Delivery& d) {
    if(!opened_) return Status::Closed;
    if(cancelled_) return Status::Cancelled;
    auto s=validate(d.frame); if(s!=Status::Ok) return s;
    GamepadState state;
    for(std::size_t i=0;i<d.frame.buttons.size();++i) if(d.frame.buttons[i]) state.buttons |= 1u<<i;
    for(std::size_t i=0;i<d.frame.axes.size();++i)
        state.axes[i]=i<4 ? static_cast<float>((double(d.frame.axes[i])+32768)/65535) : float(d.frame.axes[i])/32767;
    if(!d.frame.hats.empty()) state.hat=static_cast<std::uint8_t>(octant(d.frame.hats[0]));
    return api_->submit(state);
}
Status GamepadSession::drain(std::chrono::milliseconds t) { return opened_?api_->drain(t):Status::Closed; }
void GamepadSession::cancel() noexcept { cancelled_=true; api_->cancel(); }
void GamepadSession::close() noexcept { if(opened_) { api_->close(); opened_=false; } }

DesktopSession::DesktopSession(std::shared_ptr<DesktopApi> a,bool release_owned,std::function<std::uint64_t()> clock):api_(std::move(a)),release_owned_(release_owned),diagnostic_clock_(std::move(clock)) {
    if(!api_) throw std::invalid_argument("desktop API required");
    if(!diagnostic_clock_) diagnostic_clock_=[] {return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());};
}
Status DesktopSession::open() { if(opened_ || !held_.empty()) return Status::Invalid; const auto ready=api_->open(); if(ready!=Status::Ok)return ready; opened_=true; cancelled_=false; progress_={}; statistics_={}; motion_count_=motion_first_=motion_last_=motion_max_=0;api_count_=api_max_=observation_to_api_count_=observation_to_api_max_=0; return Status::Ok; }
namespace {
DurationTiming summarize_durations(const std::array<std::uint64_t,8192>& samples,std::uint64_t count,std::uint64_t maximum) {
    DurationTiming t;t.count=count;t.retained=std::min<std::uint64_t>(count,samples.size());t.max_ns=maximum;
    auto sorted=samples;std::sort(sorted.begin(),sorted.begin()+t.retained);
    if(t.retained){const auto q=[&](unsigned p){return sorted[(t.retained*p+99)/100-1];};t.p50_ns=q(50);t.p95_ns=q(95);t.p99_ns=q(99);}
    return t;
}
}
DurationTiming DesktopSession::api_call_timing() const {return summarize_durations(api_durations_,api_count_,api_max_);}
DurationTiming DesktopSession::observation_to_api_return_timing() const {return summarize_durations(observation_to_api_,observation_to_api_count_,observation_to_api_max_);}
MouseSubmissionTiming DesktopSession::mouse_timing() const {
    MouseSubmissionTiming t;t.count=motion_count_;t.duration_ns=motion_count_ ? motion_last_-motion_first_ : 0;
    t.interval_count=motion_count_ ? motion_count_-1 : 0;t.retained_intervals=std::min<std::uint64_t>(t.interval_count,motion_intervals_.size());t.max_ns=motion_max_;
    if(t.duration_ns) t.submissions_per_second=double(t.interval_count)*1e9/double(t.duration_ns);
    auto sorted=motion_intervals_;std::sort(sorted.begin(),sorted.begin()+t.retained_intervals);
    if(t.retained_intervals) {const auto q=[&](unsigned p){return sorted[(t.retained_intervals*p+99)/100-1];};t.p50_ns=q(50);t.p95_ns=q(95);t.p99_ns=q(99);}
    return t;
}
Capabilities DesktopSession::capabilities() const {
    Capabilities c{desktop_families}; c.keyboard_code_max=254; c.mouse_button_code_max=5;c.guarded_events=true; return c;
}
Status DesktopSession::validate(const core::UnifiedOutputFrame& f) const {
    if(!f.valid) return Status::Invalid;
    for(auto e:f.events) {
        switch(e.kind) {
        case core::EventKind::Keyboard:
            if(!e.code || e.code>254 || e.x || e.y) return Status::Invalid; break;
        case core::EventKind::MouseButton:
            if(!e.code || e.code>5 || e.x || e.y) return Status::Invalid; break;
        case core::EventKind::MouseWheel:
            if(e.y||std::abs(e.x)>100)return Status::Invalid;
            [[fallthrough]];
        case core::EventKind::MouseMotion:
            // Core Gyro has already retained sub-count residuals. Never truncate
            // a second time: fractional foreign deltas require caller processing.
            if(e.code || e.pressed || !exact_count(e.x) || !exact_count(e.y)) return Status::Invalid; break;
        default:return Status::Unsupported;
        }
    }
    return Status::Ok;
}
Status DesktopSession::submit_delivery(const Delivery& d) {
    progress_={Status::Ok,d.id};
    if(!opened_) return progress_.status=Status::Closed;
    if(cancelled_) return progress_.status=Status::Cancelled;
    auto s=validate(d.frame); if(s!=Status::Ok) return progress_.status=s;
    for(auto e:d.frame.events) {
        if(cancelled_) {if(progress_.desktop_operations_accepted) ++statistics_.partial_deliveries;return progress_.status=Status::Cancelled;}
        if(e.kind==core::EventKind::MouseMotion && !e.x && !e.y) continue;
        const bool digital=e.kind==core::EventKind::Keyboard || e.kind==core::EventKind::MouseButton;
        const auto key=std::make_pair(e.kind,e.code);
        if(release_owned_ && digital && !e.pressed && !held_.contains(key)) {d.control.suppress(e);continue;}
        // Reserve ownership before the side effect: allocation failure cannot
        // leave a successfully pressed key outside the cleanup ledger.
        const bool inserted=release_owned_ && digital && e.pressed && held_.insert(key).second;
        // Ownership allocation precedes the final policy check; no blocking
        // or preparatory operation may separate that check from native send.
        const auto final_decision=d.control.before(e);
        if(final_decision.status!=Status::Ok || !final_decision.submit) {
            if(inserted) held_.erase(key);
            if(final_decision.status!=Status::Ok) {if(progress_.desktop_operations_accepted) ++statistics_.partial_deliveries;return progress_.status=final_decision.status;}
            continue;
        }
        ++statistics_.attempts;
        std::uint64_t api_begin{},api_end{};
        try {api_begin=diagnostic_clock_();} catch(...) {}
        try {s=api_->send({e.kind,e.code,e.pressed,static_cast<std::int32_t>(e.x),static_cast<std::int32_t>(e.y)});}
        catch(...) {d.control.complete(e,Status::Error);if(inserted) held_.erase(key);++statistics_.failures;if(progress_.desktop_operations_accepted) ++statistics_.partial_deliveries;throw;}
        try {
            api_end=diagnostic_clock_();
            if(api_begin && api_end>=api_begin){const auto dt=api_end-api_begin;api_durations_[api_count_++%api_durations_.size()]=dt;api_max_=std::max(api_max_,dt);}
            if(d.source_observed_ns && api_end>=d.source_observed_ns){const auto dt=api_end-d.source_observed_ns;observation_to_api_[observation_to_api_count_++%observation_to_api_.size()]=dt;observation_to_api_max_=std::max(observation_to_api_max_,dt);}
        } catch(...) {} // Diagnostic clock failure must not change a native side effect.
        d.control.complete(e,s);
        if(s!=Status::Ok) {
            if(inserted) held_.erase(key);
            ++statistics_.failures;statistics_.last_error=api_->last_error();
            if(progress_.desktop_operations_accepted) ++statistics_.partial_deliveries;
            return progress_.status=s;
        }
        ++statistics_.successful;
        if(api_end) {
            if(!statistics_.first_success_return_ns)statistics_.first_success_return_ns=api_end;
            statistics_.last_success_return_ns=api_end;
        }
        if(e.kind==core::EventKind::Keyboard) {if(e.pressed) ++statistics_.keyboard_down;else ++statistics_.keyboard_up;}
        if(e.kind==core::EventKind::MouseButton) {if(e.pressed) ++statistics_.mouse_down;else ++statistics_.mouse_up;}
        if(release_owned_ && digital && !e.pressed) held_.erase(key);
        statistics_.owned_held=held_.size();
        if(e.kind==core::EventKind::MouseMotion) {
            // Observe successful API completion only. Diagnostics never affect admission or encoding.
            // Clock failure must not turn an already successful OS side effect into a delivery failure.
            try {
                const auto now=diagnostic_clock_();
                if(!motion_count_) {motion_first_=motion_last_=now;motion_count_=1;}
                else if(now>=motion_last_) {const auto dt=now-motion_last_;motion_intervals_[(motion_count_-1)%motion_intervals_.size()]=dt;motion_max_=std::max(motion_max_,dt);motion_last_=now;++motion_count_;}
            } catch(...) {}
            statistics_.net_x+=e.x;statistics_.net_y+=e.y;
            statistics_.absolute_x+=std::abs(double(e.x));statistics_.absolute_y+=std::abs(double(e.y));
        }
        ++progress_.desktop_operations_accepted;
    }
    return Status::Ok;
}
Status DesktopSession::drain(std::chrono::milliseconds) { return !opened_?Status::Closed:cancelled_?Status::Cancelled:progress_.status; }
void DesktopSession::cancel() noexcept { cancelled_=true; }
void DesktopSession::close() noexcept {
    if(!opened_) return;
    // Called only after the Runtime submit worker quiesces. Best-effort, one
    // release per key THIS session successfully pressed, even on fail-stop.
    // No global key enumeration, no replay of accepted downs or motion.
    for(auto it=held_.begin();it!=held_.end();) {
        ++statistics_.owned_release_attempts;
        Status result=Status::Error;
        try {result=api_->send({it->first,it->second,false,0,0});} catch(...) {}
        if(result==Status::Ok) {++statistics_.owned_release_successful;it=held_.erase(it);}
        else {++statistics_.owned_release_failures;statistics_.last_error=api_->last_error();++it;}
    }
    statistics_.owned_held=held_.size();api_->close();opened_=false;
}

PcSession::PcSession(std::shared_ptr<GamepadApi> p,std::shared_ptr<DesktopApi> d):pad_(std::move(p)),desktop_(std::move(d)) {}
Status PcSession::open() {
    if(opened_) return Status::Invalid;
    failed_=false; progress_={};
    auto s=pad_.open(); if(s!=Status::Ok) return s;
    s=desktop_.open(); if(s!=Status::Ok) { pad_.close(); return s; }
    opened_=true; return Status::Ok;
}
Capabilities PcSession::capabilities() const {
    auto c=pad_.capabilities(); auto d=desktop_.capabilities(); c.families|=d.families;
    c.keyboard_code_max=d.keyboard_code_max; c.mouse_button_code_max=d.mouse_button_code_max;c.guarded_events=d.guarded_events; return c;
}
Status PcSession::submit_delivery(const Delivery& d) {
    if(!opened_) return Status::Closed;
    if(failed_) return progress_.status;
    progress_={Status::Ok,d.id};
    auto s=pad_.validate(d.frame);
    if(s==Status::Ok) s=desktop_.validate(d.frame);
    if(s!=Status::Ok) { failed_=true; return progress_.status=s; }
    s=pad_.submit_delivery(d);
    if(s==Status::Ok) {
        progress_.gamepad_accepted=true;
        s=desktop_.submit_delivery(d);
        progress_.desktop_operations_accepted=desktop_.progress().desktop_operations_accepted;
    }
    progress_.status=s; failed_=s!=Status::Ok; return s;
}
Status PcSession::drain(std::chrono::milliseconds t) {
    if(!opened_) return Status::Closed;
    if(failed_) return progress_.status;
    const auto start=std::chrono::steady_clock::now();
    auto s=pad_.drain(t); if(s!=Status::Ok) return s;
    auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start);
    return desktop_.drain(elapsed<t?t-elapsed:std::chrono::milliseconds{0});
}
void PcSession::cancel() noexcept { pad_.cancel(); desktop_.cancel(); }
void PcSession::close() noexcept { if(opened_) { desktop_.close(); pad_.close(); opened_=false; } }
} // namespace mapper::platform::windows::output
