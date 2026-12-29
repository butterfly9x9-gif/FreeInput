#include "output/runtime.h"
#include "output/tick_merge.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace mapper::output {
struct PolicyState {
    std::function<std::uint64_t()> clock;
    mutable std::mutex mutex;
    EventStatistics stats;
    bool cancelled{};
    std::array<std::uint64_t,8192> ages{};
    void age(std::uint64_t n) {ages[stats.age_count++%ages.size()]=n;stats.age_max_ns=std::max(stats.age_max_ns,n);}
};
namespace {
bool digital(const core::OutputEvent& e) {return e.kind==core::EventKind::Keyboard || e.kind==core::EventKind::MouseButton;}
bool moving(const core::OutputEvent& e) {return (e.kind==core::EventKind::MouseMotion||e.kind==core::EventKind::MouseWheel) && (e.x || e.y);}
}
EventDecision DeliveryControl::before(const core::OutputEvent& e,bool native) const {
    if(!state_) return {};
    const auto now=state_->clock();std::lock_guard l(state_->mutex);auto& s=state_->stats;
    if(native && state_->cancelled) {if(moving(e)) ++s.motion_suppressed;else if(digital(e)) ++s.digital_suppressed;return {Status::Cancelled,false};}
    if(now<origin_ns_) {++s.clock_errors;return {Status::Invalid,false};}
    const auto elapsed=now-origin_ns_;
    // Waiting for this sample's intended place in its batch is not stale
    // queue time. Actual processing/backpressure delay still expires normally.
    const auto age=elapsed>pacing_allowance_ns_?elapsed-pacing_allowance_ns_:0;
    if(moving(e)) {
        const bool expired=policy_.relative_motion_budget_ns && age>policy_.relative_motion_budget_ns;
        if(native || expired) state_->age(age);
        if(expired) {++s.motion_expired;s.expired_net_x+=e.x;s.expired_net_y+=e.y;s.expired_abs_x+=std::abs(double(e.x));s.expired_abs_y+=std::abs(double(e.y));return {Status::Ok,false};}
    } else if(native && digital(e) && policy_.digital_edge_budget_ns && age>policy_.digital_edge_budget_ns) {
        ++s.digital_failed;++(e.pressed?s.down_failed:s.up_failed);return {Status::Timeout,false};
    }
    return {};
}
void DeliveryControl::complete(const core::OutputEvent& e,Status status) const {
    if(receipt_&&status==Status::Ok&&digital(e)){
        if(receipt_->count<receipt_->successful_digital.size())receipt_->successful_digital[receipt_->count++]=e;
        else receipt_->overflow=true;
    }
    if(!state_) return;
    std::lock_guard l(state_->mutex);auto& s=state_->stats;
    if(moving(e)) {if(status==Status::Ok) ++s.motion_submitted;else ++s.motion_failed;}
    else if(digital(e)) {if(status==Status::Ok) {++s.digital_delivered;++(e.pressed?s.down_delivered:s.up_delivered);}else {++s.digital_failed;++(e.pressed?s.down_failed:s.up_failed);}}
}
void DeliveryControl::suppress(const core::OutputEvent& e) const {
    if(!state_) return;
    std::lock_guard l(state_->mutex);
    if(moving(e)) ++state_->stats.motion_suppressed;
    else if(digital(e)) ++state_->stats.digital_suppressed;
}
namespace {
Families event_family(core::EventKind kind) {
    switch(kind) {
    case core::EventKind::Keyboard: return family(Family::Keyboard);
    case core::EventKind::MouseButton: return family(Family::MouseButton);
    case core::EventKind::MouseWheel:
    case core::EventKind::MouseMotion: return family(Family::MouseMotion);
    case core::EventKind::Action: return family(Family::Action);
    }
    return 0;
}
bool same_digital(const core::UnifiedOutputFrame& a,const core::UnifiedOutputFrame& b) {
    if(a.digital_owners!=b.digital_owners || a.reset_digital_leases || b.reset_digital_leases)return false;
    if (!a.events.empty() || !b.events.empty() ||
        a.buttons!=b.buttons || a.hats!=b.hats || a.axes.size()!=b.axes.size() ||
        a.hid_fields.size()!=b.hid_fields.size()) return false;
    for (std::size_t i=0;i<a.hid_fields.size();++i) {
        const auto& x=a.hid_fields[i];const auto& y=b.hid_fields[i];
        if (x.target!=y.target || x.kind!=y.kind ||
            (x.target.field.usage_page==0x0d && x.target.field.usage==0x51 && x.value!=y.value) ||
            (x.kind!=core::HidOutputKind::Axis && x.kind!=core::HidOutputKind::Sensor &&
             x.value!=y.value)) return false;
    }
    return true;
}
core::UnifiedOutputFrame route_frame(const core::UnifiedOutputFrame& f,Families mask) {
    core::UnifiedOutputFrame out; out.valid=f.valid; out.sequence=f.sequence; out.source_timestamp_ns=f.source_timestamp_ns;
    out.ordered_sensor_step=f.ordered_sensor_step;out.sensor_delivery_time=f.sensor_delivery_time;
    out.digital_ownership_valid=f.digital_ownership_valid;out.reset_digital_leases=f.reset_digital_leases;
    for(const auto& owner:f.digital_owners){
        const auto needed=owner.target.hid?family(Family::HidFields):
            owner.target.kind==core::DigitalDeliveryTarget::Kind::Button?family(Family::Buttons):
            owner.target.kind==core::DigitalDeliveryTarget::Kind::Hat?family(Family::Hats):
            owner.target.kind==core::DigitalDeliveryTarget::Kind::Keyboard?family(Family::Keyboard):family(Family::MouseButton);
        if(mask&needed)out.digital_owners.push_back(owner);
    }
    if(mask & family(Family::Buttons)) out.buttons=f.buttons;
    if(mask & family(Family::Axes)) out.axes=f.axes;
    if(mask & family(Family::Hats)) out.hats=f.hats;
    if(mask & family(Family::HidFields)) {
        out.hid_fields=f.hid_fields;
        out.hid_sensor_samples=f.hid_sensor_samples;
        out.quaternion_motion_samples=f.quaternion_motion_samples;
        out.reset_sensor_history_slots=f.reset_sensor_history_slots;
        out.sensor_expiry_barrier=f.sensor_expiry_barrier;
    }
    for(auto e:f.events) if(mask & event_family(e.kind)) out.events.push_back(e);
    return out;
}
}
OutputRuntime::OutputRuntime(std::size_t capacity,WorkerMode mode,std::function<std::uint64_t()> clock,std::uint64_t synthetic_minimum_ns,std::shared_ptr<WaitSignal> precision_wait) : precision_wait_(std::move(precision_wait)),capacity_(capacity),mode_(mode),monotonic_clock_(std::move(clock)),synthetic_minimum_ns_(synthetic_minimum_ns) {
    if(!synthetic_minimum_ns || synthetic_minimum_ns>1'000'000'000)throw std::invalid_argument("invalid synthetic minimum hold");
    if(!capacity || (mode!=WorkerMode::Threaded && mode!=WorkerMode::External)) throw std::invalid_argument("invalid Output queue capacity/mode");
    if(!monotonic_clock_) monotonic_clock_=[] {return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());};
}
OutputRuntime::~OutputRuntime() { shutdown(ShutdownMode::Cancel); }
void OutputRuntime::set_tick_period(std::uint64_t period) {
    if(period && (period<40'000 || period>100'000'000))throw std::invalid_argument("invalid output tick period");
    std::lock_guard lock(mutex_);
    if(!period){if(active_)throw std::logic_error("cannot disable active tick");fixed_tick_=false;return;}
    if(!fixed_tick_)tick_clock_.reset(monotonic_clock_(),period);
    else tick_clock_.set_period(period);
    fixed_tick_=true;notify_waiters();
}
std::uint64_t OutputRuntime::tick_period() const {std::lock_guard lock(mutex_);return fixed_tick_?tick_clock_.period():0;}
Status OutputRuntime::start(TargetProfile profile) {
    // Lifecycle calls belong to a single orchestration owner, never concurrent
    // with start/shutdown. enqueue/stats/cancel are worker-safe.
    if(active_) return Status::Invalid;
    digital_delivery_.clear();last_delivery_frame_={};sample_pacer_.clear();
    startup_diagnostic_.clear();
    Families used{}; std::set<TargetId> ids; std::set<SessionAdapter*> adapters;
    bool event_owner{};
    if(profile.routes.empty()) {startup_diagnostic_="stage=route_contract reason=no_routes";return Status::Invalid;}
    for(const auto& r:profile.routes) {
        if(!r.id || !ids.insert(r.id).second || !r.adapter || !adapters.insert(r.adapter.get()).second ||
           !r.families || (r.families & ~all_families) || (used & r.families)) {
            startup_diagnostic_="stage=route_contract target="+std::to_string(r.id)+" reason=invalid_or_overlapping_route";
            return Status::Invalid;
        }
        used |= r.families;
        const auto event_mask=all_families & ~(family(Family::Buttons)|family(Family::Axes)|family(Family::Hats)|family(Family::HidFields));
        if(r.families & event_mask) {
            if(event_owner) {
                startup_diagnostic_="stage=route_contract target="+std::to_string(r.id)+" reason=multiple_event_owners";
                return Status::Unsupported; // splitting ordered events could reorder across targets
            }
            event_owner=true;
        }
    }
    std::vector<Capabilities> caps;
    std::size_t opened{};
    const auto rollback=[&] { for(std::size_t i=0;i<opened;++i) profile.routes[i].adapter->close(); };
    try {
        for(const auto& r:profile.routes) {
            Status result;
            try { result=r.adapter->open(); }
            catch(...) {
                startup_diagnostic_="stage=adapter_open target="+std::to_string(r.id)+" reason=exception";
                r.adapter->close(); throw;
            }
            if(result!=Status::Ok) {
                startup_diagnostic_="stage=adapter_open target="+std::to_string(r.id)+" status="+std::to_string(static_cast<int>(result));
                r.adapter->close(); rollback(); return result;
            }
            ++opened;
            auto c=r.adapter->capabilities();
            if((c.families & r.families)!=r.families || ((r.policy.relative_motion_budget_ns || r.policy.digital_edge_budget_ns) && !c.guarded_events)) {
                startup_diagnostic_="stage=adapter_capabilities target="+std::to_string(r.id)+
                    " required_families="+std::to_string(r.families)+" actual_families="+std::to_string(c.families)+
                    " required_guard="+std::to_string(bool(r.policy.relative_motion_budget_ns || r.policy.digital_edge_budget_ns))+
                    " actual_guard="+std::to_string(c.guarded_events);
                rollback(); return Status::Unsupported;
            }
            caps.push_back(c);
        }
        profile_=std::move(profile); capabilities_=std::move(caps);
        policy_state_=std::make_shared<PolicyState>();policy_state_->clock=monotonic_clock_;++epoch_;
        delivery_receipt_=std::make_shared<DeliveryReceipt>();
        { std::lock_guard lock(mutex_); stats_={};stats_.lease_trace.reserve(4096); queue_.clear(); next_id_=1;
          tick_timeline_.clear();
          if(fixed_tick_)tick_clock_.reset(monotonic_clock_(),tick_clock_.period());
          active_=accepting_=true; stop_=busy_=cancelled_=false; }
        if(mode_==WorkerMode::Threaded) thread_=std::thread(&OutputRuntime::worker,this);
    } catch(...) {
        if(startup_diagnostic_.empty())startup_diagnostic_="stage=output_runtime_start reason=exception";
        if(active_) { for(auto& r:profile_.routes) r.adapter->close(); active_=accepting_=false; }
        else rollback();
        return Status::Error;
    }
    return Status::Ok;
}
bool OutputRuntime::validate(const core::UnifiedOutputFrame& f) const {
    if(!f.valid) return false;
    Families needed{};
    if(!f.buttons.empty()) needed |= family(Family::Buttons);
    if(!f.axes.empty()) needed |= family(Family::Axes);
    if(!f.hats.empty()) needed |= family(Family::Hats);
    if(!f.hid_fields.empty() || !f.hid_sensor_samples.empty()) needed |= family(Family::HidFields);
    for(const auto& owner:f.digital_owners) {
        if(!owner.owner || !f.digital_ownership_valid)return false;
        const auto& target=owner.target;
        const bool hat=target.kind==core::DigitalDeliveryTarget::Kind::Hat;
        if(hat ? (target.hat_mask!=1&&target.hat_mask!=2&&target.hat_mask!=4&&target.hat_mask!=8) : target.hat_mask!=0)return false;
        if(target.hid){
            if((!hat&&target.kind!=core::DigitalDeliveryTarget::Kind::Button) || target.channel ||
               std::none_of(f.hid_fields.begin(),f.hid_fields.end(),[&](const auto& field){return field.target==*target.hid && field.kind==(hat?core::HidOutputKind::Hat:core::HidOutputKind::Button);} ))return false;
            needed|=family(Family::HidFields);
        }else if(target.kind==core::DigitalDeliveryTarget::Kind::Button)needed|=family(Family::Buttons);
        else if(hat)needed|=family(Family::Hats);
        else if(target.kind==core::DigitalDeliveryTarget::Kind::Keyboard)needed|=family(Family::Keyboard);
        else if(target.kind==core::DigitalDeliveryTarget::Kind::MouseButton)needed|=family(Family::MouseButton);
        else return false;
    }
    if(f.hid_sensor_samples.size()>tick_history_limit || f.quaternion_motion_samples.size()>tick_history_limit) return false;
    for(const auto& sample:f.quaternion_motion_samples)
        if(!sample.motion_id || !sample.clock_segment || !sample.trajectory_segment || !std::isfinite(sample.virtual_rotation.w) || !std::isfinite(sample.virtual_rotation.x) ||
           !std::isfinite(sample.virtual_rotation.y) || !std::isfinite(sample.virtual_rotation.z) ||
           !core::quaternion_motion::finite(sample.imu.gyro_rad_s) ||
           !core::quaternion_motion::finite(sample.imu.accel_m_s2))return false;
    for(const auto& sample:f.hid_sensor_samples)
        if(sample.target.field.usage_page!=0x20 ||
           !((sample.target.field.usage>=0x453 && sample.target.field.usage<=0x455) ||
             (sample.target.field.usage>=0x457 && sample.target.field.usage<=0x459)) ||
           (sample.measurement_time && sample.measurement_time->first==0)) return false;
    for(auto h:f.hats) if(h>15) return false;
    for(auto e:f.events) {
        const auto flag=event_family(e.kind);
        if(!flag || !std::isfinite(e.x) || !std::isfinite(e.y)) return false;
        if(e.kind==core::EventKind::MouseMotion||e.kind==core::EventKind::MouseWheel) { if(e.code || e.pressed) return false; }
        else if(e.x || e.y) return false;
        if(e.kind==core::EventKind::MouseWheel && (e.y || std::abs(e.x)>100 || std::trunc(e.x)!=e.x))return false;
        needed |= flag;
    }
    Families provided{};
    for(std::size_t i=0;i<profile_.routes.size();++i) {
        const auto mask=profile_.routes[i].families; const auto& c=capabilities_[i]; provided |= mask;
        if((mask & family(Family::Buttons)) && f.buttons.size()>c.buttons) return false;
        if((mask & family(Family::Axes)) && f.axes.size()>c.axes) return false;
        if((mask & family(Family::Hats)) && f.hats.size()>c.hats) return false;
        for(const auto& owner:f.digital_owners)if(!owner.target.hid){
            const auto& t=owner.target;
            if(t.kind==core::DigitalDeliveryTarget::Kind::Button && (mask&family(Family::Buttons)) && t.channel>=c.buttons)return false;
            if(t.kind==core::DigitalDeliveryTarget::Kind::Hat && (mask&family(Family::Hats)) && t.channel>=c.hats)return false;
            if(t.kind==core::DigitalDeliveryTarget::Kind::Keyboard && (mask&family(Family::Keyboard)) && t.channel>c.keyboard_code_max)return false;
            if(t.kind==core::DigitalDeliveryTarget::Kind::MouseButton && (mask&family(Family::MouseButton)) && t.channel>c.mouse_button_code_max)return false;
        }
        for(auto e:f.events) if(mask & event_family(e.kind)) {
            if(e.kind==core::EventKind::Keyboard && e.code>c.keyboard_code_max) return false;
            if(e.kind==core::EventKind::MouseButton && e.code>c.mouse_button_code_max) return false;
            if(e.kind==core::EventKind::Action && e.code>c.action_code_max) return false;
        }
    }
    return (provided & needed)==needed;
}
Status OutputRuntime::inspect_candidate(const core::UnifiedOutputFrame& demand) const {
    {std::lock_guard lock(mutex_);if(!active_ || !accepting_)return Status::Closed;}
    if(!validate(demand))return Status::Unsupported;
    for(const auto& route:profile_.routes) {
        if(!(route.families & family(Family::HidFields)))continue;
        try {
            const auto status=route.adapter->inspect_targets(demand.hid_fields);
            if(status!=Status::Ok)return status;
        } catch(...) {return Status::Error;}
    }
    return Status::Ok;
}
EventOrigin OutputRuntime::capture_origin() const {return {monotonic_clock_(),epoch_,this};}
Admission OutputRuntime::enqueue(const core::UnifiedOutputFrame& f,FramePolicy policy,EventOrigin origin) {
    if(f.deferred)return {Status::Invalid,0};
    // Enforce sample ownership here too, including callers outside App.
    if(f.ordered_sensor_step||f.sensor_delivery_time)policy=FramePolicy::Barrier;
    if(f.sensor_delivery_time && (!f.ordered_sensor_step || !f.sensor_delivery_time->stream || !f.sensor_delivery_time->segment || !f.sensor_delivery_time->interval_ns || f.sensor_delivery_time->interval_ns>250'000'000 || f.sensor_delivery_time->batch_offset_ns>250'000'000 || (f.sensor_delivery_time->receipt_offset_ns && *f.sensor_delivery_time->receipt_offset_ns>f.sensor_delivery_time->batch_offset_ns)))return {Status::Invalid,0};
    std::lock_guard lock(mutex_);
    if(!accepting_) return {stats_.failure.status==Status::Ok ? Status::Closed : stats_.failure.status,0};
    if(!origin.owner) {
        if(std::any_of(profile_.routes.begin(),profile_.routes.end(),[](const auto& r){return r.policy.relative_motion_budget_ns || r.policy.digital_edge_budget_ns;})) {++stats_.invalid;return {Status::Invalid,0};}
        origin=capture_origin();
    }
    if(origin.owner!=this || origin.epoch!=epoch_ || origin.time_ns>monotonic_clock_() || (policy!=FramePolicy::Normal && policy!=FramePolicy::Barrier) || !validate(f) || next_id_==std::numeric_limits<std::uint64_t>::max()) {
        ++stats_.invalid; return {Status::Invalid,0};
    }
    if(fixed_tick_){
        const auto now=monotonic_clock_();
        if(queue_.empty()&&now>tick_clock_.deadline())tick_clock_.advance(now-1);
        const auto sample_due=f.sensor_delivery_time?tick_timeline_.due(*f.sensor_delivery_time,origin.time_ns):origin.time_ns;
        // Preserve complete-state ordering across streams and digital edges.
        // Half-open bins: a sample exactly on a boundary belongs to the next
        // interval, not to the interval that just ended.
        const auto ready=queue_.empty()?sample_due+1:std::max(sample_due+1,queue_.back().ready_ns);
        const auto slot=tick_clock_.at_or_after(ready);
        const auto allowance=(ready>origin.time_ns?ready-origin.time_ns:0)+tick_clock_.period();
        auto frame=f;frame.sensor_delivery_time.reset();frame.ordered_sensor_step=false;
        const auto count_motion=[](const auto& events){return std::count_if(events.begin(),events.end(),moving);};
        compact_tick_events(frame.events);
        if(!validate(frame)){++stats_.invalid;return {Status::Invalid,0};}
        std::uint64_t coalesced_motion=count_motion(f.events)-count_motion(frame.events);
        if(!queue_.empty() && tick_clock_.at_or_after(queue_.back().ready_ns)==slot && tick_mergeable(queue_.back().delivery.frame,frame)){
            auto& prior=queue_.back();
            auto combined=merge_tick(prior.delivery.frame,frame);
            if(!validate(combined)){++stats_.invalid;return {Status::Invalid,0};}
            coalesced_motion+=count_motion(prior.delivery.frame.events)+count_motion(frame.events)-count_motion(combined.events);
            prior.delivery.frame=std::move(combined);prior.delivery.id=next_id_;
            // Preserve the oldest arrival for stale-work protection.
            prior.ready_ns=ready;
            prior.tick_allowance_ns=std::max(prior.tick_allowance_ns,allowance);
            ++stats_.coalesced;
        }else{
            if(queue_.size()==capacity_){++stats_.backpressure;return {Status::Backpressure,0};}
            queue_.push_back({{next_id_,std::move(frame),{},origin.time_ns,now},policy,origin,allowance,ready});
        }
        if(f.sensor_delivery_time)tick_timeline_.commit(*f.sensor_delivery_time,sample_due);
        {std::lock_guard p(policy_state_->mutex);
         for(const auto& r:profile_.routes)if(r.policy.relative_motion_budget_ns || r.policy.digital_edge_budget_ns){
            if(r.families&family(Family::MouseMotion))policy_state_->stats.motion_coalesced+=coalesced_motion;
            for(const auto& e:f.events)if(r.families&event_family(e.kind)){
                if(moving(e))++policy_state_->stats.motion_accepted;
                else if(digital(e)){++policy_state_->stats.digital_accepted;++(e.pressed?policy_state_->stats.down_accepted:policy_state_->stats.up_accepted);}
            }
         }}
        const auto id=next_id_++;++stats_.accepted;stats_.max_depth=std::max(stats_.max_depth,queue_.size());notify_waiters();return {Status::Ok,id};
    }
    if(f.sensor_expiry_barrier) {
        if(policy!=FramePolicy::Barrier) {++stats_.invalid;return {Status::Invalid,0};}
        // A complete neutral sensor snapshot supersedes every still-queued
        // continuous state after the last digital/event barrier. The active
        // native submit, if any, finishes before this frame on the worker.
        while(!queue_.empty() && queue_.back().policy==FramePolicy::Normal) {
            queue_.pop_back();++stats_.coalesced;
        }
    }
    std::size_t count{},samples=f.hid_sensor_samples.size(),q_samples=f.quaternion_motion_samples.size();
    if(policy==FramePolicy::Normal) for(auto it=queue_.rbegin();it!=queue_.rend();++it) {
        const auto extra=it->delivery.frame.hid_sensor_samples.size();
        const auto q_extra=it->delivery.frame.quaternion_motion_samples.size();
        if(it->policy!=FramePolicy::Normal || it->delivery.frame.reset_sensor_history_slots!=f.reset_sensor_history_slots || !same_digital(it->delivery.frame,f) || samples+extra>96 || q_samples+q_extra>96) break;
        samples+=extra;q_samples+=q_extra;
        ++count;
    }
    if(count) {
        // Prepare complete copy before mutating queue (allocation failure safe).
        Pending next{{next_id_,f,{},origin.time_ns,monotonic_clock_()},policy,origin};
        std::vector<core::HidOutputSensorSample> history;
        history.reserve(samples);
        for(auto it=queue_.end()-static_cast<std::ptrdiff_t>(count);it!=queue_.end();++it)
            history.insert(history.end(),it->delivery.frame.hid_sensor_samples.begin(),it->delivery.frame.hid_sensor_samples.end());
        history.insert(history.end(),f.hid_sensor_samples.begin(),f.hid_sensor_samples.end());
        next.delivery.frame.hid_sensor_samples=std::move(history);
        std::vector<core::quaternion_motion::Result> quaternion_history;
        quaternion_history.reserve(q_samples);
        for(auto it=queue_.end()-static_cast<std::ptrdiff_t>(count);it!=queue_.end();++it)
            quaternion_history.insert(quaternion_history.end(),it->delivery.frame.quaternion_motion_samples.begin(),it->delivery.frame.quaternion_motion_samples.end());
        quaternion_history.insert(quaternion_history.end(),f.quaternion_motion_samples.begin(),f.quaternion_motion_samples.end());
        next.delivery.frame.quaternion_motion_samples=std::move(quaternion_history);
        // An undelivered absolute state is already stale, even when the
        // queue is not yet full. Never cross a digital/event/barrier boundary.
        queue_.back()=std::move(next);
        if(count>1) queue_.erase(queue_.end()-static_cast<std::ptrdiff_t>(count),queue_.end()-1);
        stats_.coalesced+=count;
    } else if(queue_.size()==capacity_) { ++stats_.backpressure; return {Status::Backpressure,0}; }
    else queue_.push_back({{next_id_,f,{},origin.time_ns,monotonic_clock_()},policy,origin});
    {std::lock_guard p(policy_state_->mutex);for(const auto& r:profile_.routes) if(r.policy.relative_motion_budget_ns || r.policy.digital_edge_budget_ns)
        for(const auto& e:f.events) if(r.families & event_family(e.kind)) {if(moving(e)) ++policy_state_->stats.motion_accepted;else if(digital(e)) {++policy_state_->stats.digital_accepted;++(e.pressed?policy_state_->stats.down_accepted:policy_state_->stats.up_accepted);}}}
    const auto id=next_id_++; ++stats_.accepted;
    stats_.max_depth=std::max(stats_.max_depth,queue_.size()); notify_waiters();
    return {Status::Ok,id};
}
void OutputRuntime::fail(Status status,TargetId target,std::uint64_t id) {
    std::lock_guard lock(mutex_);
    if(stats_.failure.status==Status::Ok) stats_.failure={status,target,id};
    suppress_pending();accepting_=false; stop_=true; stats_.cancelled+=queue_.size(); queue_.clear(); notify_waiters();
}
void OutputRuntime::suppress_pending() {
    std::lock_guard p(policy_state_->mutex);policy_state_->cancelled=true;
    for(const auto& q:queue_) for(const auto& r:profile_.routes) if(r.policy.relative_motion_budget_ns || r.policy.digital_edge_budget_ns)
        for(const auto& e:q.delivery.frame.events) if((r.families & event_family(e.kind)) && moving(e)) ++policy_state_->stats.motion_suppressed;
}
bool OutputRuntime::consume_one() {
    std::lock_guard execute(executor_);
    Pending next;
    { std::lock_guard lock(mutex_);
      const auto now=monotonic_clock_();
      const auto scheduled=fixed_tick_?tick_clock_.at_or_after(queue_.empty()?now:queue_.front().ready_ns):queue_.empty()||!queue_.front().delivery.frame.sensor_delivery_time?now:sample_pacer_.deadline(*queue_.front().delivery.frame.sensor_delivery_time,now,queue_.front().origin.time_ns);
      const bool scheduled_frame=!queue_.empty() && now>=scheduled;
      if(!scheduled_frame) {
          const auto deadline=visibility_deadline();if(!deadline||monotonic_clock_()<*deadline)return false;
          next.delivery.frame=last_delivery_frame_;next.delivery.frame.events.clear();
          next.delivery.frame.hid_sensor_samples.clear();next.delivery.frame.quaternion_motion_samples.clear();
          next.delivery.frame.ordered_prefix.clear();next.delivery.frame.reset_sensor_history_slots.clear();
          next.delivery.frame.sensor_delivery_time.reset();next.delivery.frame.ordered_sensor_step=false;
          next.delivery.frame.digital_owners.clear();next.delivery.frame.digital_ownership_valid=false;
          next.delivery.frame.reset_digital_leases=false;
          next.origin={monotonic_clock_(),epoch_,this};
      }else {
          next=std::move(queue_.front());queue_.pop_front();
          if(fixed_tick_){
              // A late worker consumes compatible results only through the
              // current grid boundary. Future samples remain queued. Missed
              // slots never cause back-to-back native calls or repeated motion.
              const auto cutoff=tick_clock_.latest_due(now);
              while(!queue_.empty() && queue_.front().ready_ns<=cutoff && tick_mergeable(next.delivery.frame,queue_.front().delivery.frame)){
                  const auto& following=queue_.front();
                  const auto motions=[](const auto& f){return std::count_if(f.events.begin(),f.events.end(),moving);};
                  auto merged=merge_tick(next.delivery.frame,following.delivery.frame);
                  const auto count=motions(next.delivery.frame)+motions(following.delivery.frame)-motions(merged);
                  {std::lock_guard p(policy_state_->mutex);
                   for(const auto& r:profile_.routes)if((r.families&family(Family::MouseMotion))&&(r.policy.relative_motion_budget_ns||r.policy.digital_edge_budget_ns))policy_state_->stats.motion_coalesced+=count;}
                  next.delivery.frame=std::move(merged);next.delivery.id=following.delivery.id;
                  next.tick_allowance_ns=std::max(next.tick_allowance_ns,following.tick_allowance_ns);
                  queue_.pop_front();++stats_.coalesced;
              }
          }
          last_delivery_frame_=next.delivery.frame;
      }
      busy_=true;
      next.delivery.dequeued_ns=monotonic_clock_();
      // Advance the grid through the actual dequeue. Preparation can span
      // multiple ticks. Visibility-only frames never spend a queued slot.
      if(scheduled_frame&&fixed_tick_){
          tick_clock_.advance(next.delivery.dequeued_ns);
          ++stats_.paced_samples;
          stats_.pacing_lateness_max_ns=std::max(stats_.pacing_lateness_max_ns,next.delivery.dequeued_ns-scheduled);
      }
      if(next.delivery.frame.sensor_delivery_time){
          // Queue preparation can itself be preempted. Recovery spacing must
          // start at the actual handoff boundary, not the earlier readiness
          // check, or the next sample can be released immediately afterwards.
          sample_pacer_.commit(*next.delivery.frame.sensor_delivery_time,scheduled,next.delivery.dequeued_ns);
          ++stats_.paced_samples;stats_.pacing_lateness_max_ns=std::max(stats_.pacing_lateness_max_ns,next.delivery.dequeued_ns-scheduled);
      } }
    bool delivered=true;
    for(const auto& r:profile_.routes) {
        { std::lock_guard lock(mutex_); if(cancelled_) { delivered=false; break; } }
        try {
            auto f=route_frame(next.delivery.frame,r.families);
            auto& digital=digital_delivery_.try_emplace(r.id,synthetic_minimum_ns_).first->second;digital.observe(f,monotonic_clock_());
            if(r.policy.relative_motion_budget_ns || r.policy.digital_edge_budget_ns){
                std::lock_guard policy(policy_state_->mutex);auto& stats=policy_state_->stats;
                for(const auto& event:f.events)if(digital.owns_event(event)){--stats.digital_accepted;--(event.pressed?stats.down_accepted:stats.up_accepted);}
            }
            digital.prepare(f,monotonic_clock_());
            collect_lease_trace(r.id,digital);
            if(r.policy.relative_motion_budget_ns || r.policy.digital_edge_budget_ns){
                std::lock_guard policy(policy_state_->mutex);auto& stats=policy_state_->stats;
                for(const auto& event:f.events)if(digital.owns_event(event)){++stats.digital_accepted;++(event.pressed?stats.down_accepted:stats.up_accepted);}
            }
            DeliveryControl control;
            const bool native_receipt=r.adapter->capabilities().guarded_events;
            if(native_receipt){delivery_receipt_->count=0;delivery_receipt_->overflow=false;control.receipt_=delivery_receipt_;}
            if(r.policy.relative_motion_budget_ns || r.policy.digital_edge_budget_ns) {control.state_=policy_state_;control.policy_=r.policy;control.origin_ns_=next.origin.time_ns;
                control.pacing_allowance_ns_=next.tick_allowance_ns;
                if(next.delivery.frame.sensor_delivery_time){const auto& time=*next.delivery.frame.sensor_delivery_time;control.pacing_allowance_ns_=time.receipt_offset_ns.value_or(time.batch_offset_ns);}
                // Queue-exit check avoids passing expired deltas into platform safety budgets.
                // Same control is checked again immediately before each native operation.
                std::erase_if(f.events,[&](const auto& e) {if(!moving(e)) return false;auto decision=control.before(e,false);if(decision.status!=Status::Ok) throw std::runtime_error("output clock regressed");return !decision.submit;});
            }
            // Empty target payload still acknowledges this complete-frame
            // boundary. Adapter may perform no I/O, but must not invent events.
            auto result=r.adapter->submit_delivery({next.delivery.id,std::move(f),control,
                next.delivery.source_observed_ns,next.delivery.admitted_ns,next.delivery.dequeued_ns});
            { std::lock_guard lock(mutex_); ++stats_.target_submits; }
            if(result!=Status::Ok) { fail(result,r.id,next.delivery.id); delivered=false; break; }
            if(native_receipt&&delivery_receipt_->overflow){fail(Status::Error,r.id,next.delivery.id);delivered=false;break;}
            if(native_receipt)digital.committed(monotonic_clock_(),std::span<const core::OutputEvent>{delivery_receipt_->successful_digital.data(),delivery_receipt_->count});
            else digital.committed(monotonic_clock_());
            collect_lease_trace(r.id,digital);
        } catch(...) { fail(Status::Error,r.id,next.delivery.id); delivered=false; break; }
    }
    { std::lock_guard lock(mutex_); busy_=false;
      if(delivered){if(next.delivery.id)++stats_.delivered;else ++stats_.visibility_deadline_deliveries;}else ++stats_.cancelled; notify_waiters(); }
    return true;
}
bool OutputRuntime::pump_one() {
    { std::lock_guard lock(mutex_); if(!active_ || mode_!=WorkerMode::External) return false; }
    return consume_one();
}
void OutputRuntime::worker() {
    try {
        for(;;) {
            { std::unique_lock lock(mutex_);
              for(;;){
                  if(stop_&&queue_.empty())break;
                  const auto due=next_delivery_deadline();const auto now=monotonic_clock_();
                  if(due&&now>=*due)break;
                  if(precision_wait_){
                      auto wait=precision_wait_;lock.unlock();
                      wait->wait(due?std::optional<std::uint64_t>(*due-now):std::nullopt);
                      lock.lock();
                  }else if(due)wake_.wait_for(lock,std::chrono::nanoseconds(*due-now));
                  else wake_.wait(lock);
              }
              if(stop_ && queue_.empty()) return; }
            consume_one();
        }
    }catch(...){fail(Status::Error,0,0);}
}
std::optional<std::uint64_t> OutputRuntime::next_delivery_deadline() const {
    auto due=visibility_deadline();
    if(!queue_.empty()){
        const auto now=monotonic_clock_();const auto& frame=queue_.front().delivery.frame;
        const auto sample=fixed_tick_?tick_clock_.at_or_after(queue_.front().ready_ns):frame.sensor_delivery_time?sample_pacer_.deadline(*frame.sensor_delivery_time,now,queue_.front().origin.time_ns):now;
        if(!due||sample<*due)due=sample;
    }
    return due;
}
std::optional<std::uint64_t> OutputRuntime::visibility_deadline() const {
    std::optional<std::uint64_t> next;
    for(const auto& [id,delivery]:digital_delivery_){auto due=delivery.deadline();if(due&&(!next||*due<*next))next=due;}
    return next;
}
void OutputRuntime::collect_lease_trace(TargetId route,DigitalDelivery& delivery) {
    std::lock_guard lock(mutex_);
    for(const auto& event:delivery.trace()) {
        if(stats_.lease_trace.size()<4096)stats_.lease_trace.push_back({route,event});
        else ++stats_.lease_trace_dropped;
    }
    stats_.lease_trace_dropped+=delivery.trace_dropped();delivery.reset_trace();
}
Status OutputRuntime::flush(std::chrono::milliseconds timeout) {
    if(timeout.count()<0) return Status::Invalid;
    if(mode_==WorkerMode::External) {
        const auto end=std::chrono::steady_clock::now()+timeout;
        for(;;){
            if(pump_one())continue;
            std::unique_lock lock(mutex_);if(queue_.empty()&&!busy_)break;
            if(std::chrono::steady_clock::now()>=end)return Status::Timeout;
            const auto due=next_delivery_deadline();const auto now=monotonic_clock_();
            if(!due)break;
            wake_.wait_for(lock,std::min(std::chrono::duration_cast<std::chrono::nanoseconds>(end-std::chrono::steady_clock::now()),std::chrono::nanoseconds(*due>now?*due-now:1)));
        }
    }
    std::unique_lock lock(mutex_);
    if(!active_) return Status::Closed;
    if(!wake_.wait_for(lock,timeout,[&]{ return queue_.empty() && !busy_; })) return Status::Timeout;
    if(stats_.failure.status!=Status::Ok) return stats_.failure.status;
    return cancelled_ ? Status::Cancelled : Status::Ok;
}
void OutputRuntime::cancel() noexcept {
    { std::lock_guard lock(mutex_); if(!active_) return;
      accepting_=false; stop_=cancelled_=true;
      suppress_pending();
      stats_.cancelled+=queue_.size(); queue_.clear(); notify_waiters(); }
    for(auto& r:profile_.routes) r.adapter->cancel();
}
Status OutputRuntime::finish(const core::UnifiedOutputFrame& final_release,std::chrono::milliseconds timeout) {
    if(timeout.count()<0) return Status::Invalid;
    const auto origin=capture_origin();
    auto release=final_release;release.reset_digital_leases=true;release.digital_ownership_valid=true;release.digital_owners.clear();
    auto admitted=enqueue(release,FramePolicy::Barrier,origin);
    if(admitted.status==Status::Backpressure) {
        auto result=flush(timeout);
        if(result!=Status::Ok) { shutdown(ShutdownMode::Cancel,timeout); return result; }
        admitted=enqueue(release,FramePolicy::Barrier,origin);
    }
    if(admitted.status!=Status::Ok) {
        if(admitted.status!=Status::Invalid && admitted.status!=Status::Backpressure)
            shutdown(ShutdownMode::Cancel,timeout);
        return admitted.status; // never claim release delivery
    }
    return shutdown(ShutdownMode::Drain,timeout);
}
Status OutputRuntime::shutdown(ShutdownMode mode,std::chrono::milliseconds timeout) {
    if((mode!=ShutdownMode::Drain && mode!=ShutdownMode::Cancel) || timeout.count()<0 ||
       (thread_.joinable() && thread_.get_id()==std::this_thread::get_id())) return Status::Invalid;
    { std::lock_guard lock(mutex_); if(!active_) return Status::Closed; accepting_=false; }
    Status result=Status::Ok;
    if(mode==ShutdownMode::Cancel) { cancel(); result=Status::Cancelled; }
    else { result=flush(timeout); if(result==Status::Timeout) cancel(); }
    { std::lock_guard lock(mutex_); stop_=true; notify_waiters(); }
    if(thread_.joinable()) thread_.join();
    if(mode==ShutdownMode::Drain && result==Status::Ok) {
        for(const auto& r:profile_.routes) {
            try { auto status=r.adapter->drain(timeout); if(status!=Status::Ok) { fail(status,r.id,0); result=status; break; } }
            catch(...) { fail(Status::Error,r.id,0); result=Status::Error; break; }
        }
    }
    for(auto& r:profile_.routes) r.adapter->close();
    for(auto& [route,delivery]:digital_delivery_){delivery.clear(monotonic_clock_());collect_lease_trace(route,delivery);}
    digital_delivery_.clear();last_delivery_frame_={};sample_pacer_.clear();
    { std::lock_guard lock(mutex_); active_=false; }
    return result;
}
Stats OutputRuntime::stats() const {
    std::lock_guard lock(mutex_); auto s=stats_; s.depth=queue_.size();
    if(policy_state_) {std::lock_guard p(policy_state_->mutex);s.events=policy_state_->stats;
        auto values=policy_state_->ages;auto& e=s.events;e.age_retained=std::min<std::uint64_t>(e.age_count,values.size());
        std::sort(values.begin(),values.begin()+e.age_retained);
        if(e.age_retained) {const auto q=[&](unsigned n){return values[(e.age_retained*n+99)/100-1];};e.age_p50_ns=q(50);e.age_p95_ns=q(95);e.age_p99_ns=q(99);}
        e.digital_unfinished=e.digital_accepted-e.digital_delivered-e.digital_failed-e.digital_suppressed;
        e.motion_unfinished=e.motion_accepted-e.motion_submitted-e.motion_expired-e.motion_suppressed-e.motion_failed-e.motion_coalesced;
    }
    return s;
}
} // namespace mapper::output
