#include "fixtures.h"
#include "app/basic_profile.h"
#include <iostream>
#include <chrono>
using namespace mapper;
using namespace mapper::app::test;
namespace {
struct Observation final : app::Observation {
    std::mutex mutex;
    std::map<std::uint64_t,std::uint64_t> generated, admitted, received;
    std::uint64_t mailbox_max{},core_max{};
    void raw(input::RawReport r) noexcept override {std::lock_guard l(mutex);received.try_emplace(r.sequence,app::observation_now());}
    void output_motion(const core::UnifiedOutputFrame& f,bool accepted) noexcept override {
        std::lock_guard l(mutex);(accepted ? admitted : generated).try_emplace(f.sequence,app::observation_now());
    }
    void core_duration(std::uint64_t wait,std::uint64_t work) noexcept override {
        std::lock_guard l(mutex);mailbox_max=std::max(mailbox_max,wait);core_max=std::max(core_max,work);
    }
};
struct MeasuredSink final : output::SessionAdapter {
    std::shared_ptr<Observation> observation;
    std::vector<output::Delivery> deliveries;
    std::mutex mutex;std::condition_variable changed;
    bool block{},entered{},cancelled{},fail{};
    std::uint64_t queue_max{},queue_lower_max{},motion_age_max{},source_age_max{},submit_max{};
    explicit MeasuredSink(std::shared_ptr<Observation> o):observation(std::move(o)) {}
    output::Status open() override {return output::Status::Ok;}
    output::Capabilities capabilities() const override {output::Capabilities c{output::all_families,128,32,8};c.guarded_events=true;return c;}
    output::Status submit_delivery(const output::Delivery& d) override {
        const auto begin=app::observation_now();
        std::unique_lock l(mutex);entered=true;changed.notify_all();
        changed.wait(l,[&]{return !block || cancelled;});
        if(cancelled) return output::Status::Cancelled;
        if(fail) return output::Status::Error;
        const auto submitted=app::observation_now();
        {std::lock_guard metrics(observation->mutex);
            const auto g=observation->generated.find(d.frame.sequence);
            const auto a=observation->admitted.find(d.frame.sequence);
            if(a!=observation->admitted.end() && begin>=a->second) queue_lower_max=std::max(queue_lower_max,begin-a->second);
            if(g!=observation->generated.end()) {
                queue_max=std::max(queue_max,begin-g->second); // includes admission overhead; excludes adapter blocking
                for(auto e:d.frame.events) if(e.kind==core::EventKind::MouseMotion) {
                    motion_age_max=std::max(motion_age_max,submitted-g->second);
                    const auto r=observation->received.find(d.frame.sequence);
                    if(r!=observation->received.end()) source_age_max=std::max(source_age_max,submitted-r->second);
                }
            }
        }
        auto actual=d;output::Status status=output::Status::Ok;
        std::erase_if(actual.frame.events,[&](const auto& e) {const auto decision=d.control.before(e);if(decision.status!=output::Status::Ok) {status=decision.status;return true;}if(decision.submit) d.control.complete(e,output::Status::Ok);return !decision.submit;});
        submit_max=std::max(submit_max,submitted-begin);deliveries.push_back(std::move(actual));return status;
    }
    output::Status drain(std::chrono::milliseconds) override {return output::Status::Ok;}
    void cancel() noexcept override {std::lock_guard l(mutex);cancelled=true;changed.notify_all();}
    void close() noexcept override {}
    void wait_entered() {std::unique_lock l(mutex);check(changed.wait_for(l,std::chrono::seconds(3),[&]{return entered;}),"backend entry");}
    void release() {std::lock_guard l(mutex);block=false;changed.notify_all();}
};
core::BasicProfile profile(double speed) {
    core::BasicProfile p;
    p.bindings={binding(1,core::SourceKind::Button,42,core::TargetKind::Keyboard,65),
                binding(2,core::SourceKind::Axis,9,core::TargetKind::MouseMotion,0)};
    p.bindings[1].axis_motion=core::AxisMotionConfig{false,1,speed,100*ms};return p;
}
void verify(const std::vector<output::Delivery>& ds,unsigned expected_motion,unsigned edges,double counts) {
    unsigned motions{},digital{};double sum{};bool held{};
    for(std::size_t i=0;i<ds.size();++i) {
        check(ds[i].id==i+1,"delivery IDs ordered without duplicates");
        for(auto e:ds[i].frame.events) {
            if(e.kind==core::EventKind::MouseMotion) {check(e.x!=0 && e.y==0,"real nonzero representable motion");++motions;sum+=e.x;}
            else if(e.kind==core::EventKind::Keyboard) {check(e.pressed!=held,"digital edge ordering");held=e.pressed;++digital;}
        }
    }
    check(motions==expected_motion && digital==edges && !held && sum==counts,"motion/edge count or integrated displacement");
}
void automatic_fixed_tick_session() {
    Clock clock;input::GenericHidDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto transport=std::make_shared<Transport>();auto desc=description();auto metrics=std::make_shared<Observation>();auto sink=std::make_shared<MeasuredSink>(metrics);
    app::Orchestrator session(registry,clock,{64,32,std::chrono::milliseconds(1000),metrics});
    session.enable_automatic_cadence();
    check(session.start(profile(100),{{{1,output::all_families,sink,{8*ms,100*ms}}}},{endpoint(transport,clock,&desc)})==output::Status::Ok,"automatic tick App starts");
    check(session.output_tick_period()==0,"normal source input does not start a provisional output grid");
    for(unsigned i=0;i<180;++i){transport->emit(report(false,32767),(100+i*5)*ms,i+1);check(session.synchronize()==output::Status::Ok,"automatic tick App drains");}
    const auto status=session.cadence_status();
    check(status.size()==1&&status[0].confirmed&&status[0].report_period_ns==5*ms&&session.output_tick_period()==0,"200 Hz arrival telemetry never imposes a global output tick");
    check(session.shutdown()==output::Status::Ok&&session.stats().final_release_delivered,"automatic tick final release");
}
void frequency(unsigned hz,char scenario) {
    Clock clock;input::GenericHidDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();auto desc=description();auto metrics=std::make_shared<Observation>();auto sink=std::make_shared<MeasuredSink>(metrics);
    app::Orchestrator session(registry,clock,{64,32,std::chrono::milliseconds(1000),metrics});
    // B/D are explicit representability stress profiles, NOT a change to the player's speed.
    const double speed=scenario=='B' || scenario=='D' ? hz : 100;
    check(session.start(profile(speed),{{{1,output::all_families,sink,{8*ms,100*ms}}}},{endpoint(t,clock,&desc)})==output::Status::Ok,"production start");
    // End low-speed replay away from an integer truncation boundary, so it
    // tests residual integration rather than asserting bit-exact decimal sums.
    const auto intervals=scenario=='C' ? hz+hz/8 : hz;
    for(unsigned i=0;i<=intervals;++i) {
        const auto bytes=report(scenario=='D' && i%2,scenario=='A' ? 0 : 32767);
        t->emit(bytes,100*ms+i*(1'000'000'000ULL/hz),i+1);
        check(session.synchronize()==output::Status::Ok,"logical source delivery");
    }
    check(session.shutdown()==output::Status::Ok,"normal final release");
    const auto a=session.stats();const auto o=session.output_stats();
    const unsigned motion=scenario=='A' ? 0 : scenario=='C' ? 112 : hz;
    verify(sink->deliveries,motion,scenario=='D' ? hz : 0,scenario=='A' ? 0 : scenario=='C' ? 112 : hz);
    for(unsigned i=0;i<=intervals;++i) check(sink->deliveries[i].frame.sequence==i+1 && sink->deliveries[i].frame.source_timestamp_ns==100*ms+i*(1'000'000'000ULL/hz),"no output re-clock or sequence replacement");
    check(a.runtime_accepted==intervals+1 && a.core_frames==intervals+1 && o.accepted==intervals+2 && o.delivered==o.accepted && !o.coalesced && !o.cancelled,"complete source frame delivery");
    check(o.events.motion_expired==0 && o.events.motion_submitted==motion,"normal path no age loss");
    std::cout<<"logical_fixture hz="<<hz<<" scenario="<<scenario<<" source="<<a.runtime_accepted<<" core="<<a.core_frames
        <<" accepted="<<o.accepted<<" delivered="<<o.delivered<<" motion="<<motion<<" digital_edges="<<(scenario=='D' ? hz : 0)
        <<" queue_depth_max="<<o.max_depth<<" mailbox_wait_max_ns="<<metrics->mailbox_max<<" core_max_ns="<<metrics->core_max
        <<" generation_to_worker_max_ns="<<sink->queue_max<<" motion_age_max_ns="<<sink->motion_age_max
        <<" policy_expired="<<o.events.motion_expired<<" policy_age_p50_ns="<<o.events.age_p50_ns
        <<" policy_age_p95_ns="<<o.events.age_p95_ns<<" policy_age_p99_ns="<<o.events.age_p99_ns
        <<" policy_age_max_ns="<<o.events.age_max_ns<<" real_rate_validation=NO\n";
}
void burst_throughput() {
    Clock clock;input::GenericHidDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();auto desc=description();auto metrics=std::make_shared<Observation>();auto sink=std::make_shared<MeasuredSink>(metrics);
    app::Orchestrator session(registry,clock,{64,32,std::chrono::milliseconds(1000),metrics});
    check(session.start(profile(8000),{{{1,output::all_families,sink}}},{endpoint(t,clock,&desc)})==output::Status::Ok,"burst start");
    const auto before=app::observation_now();
    for(unsigned i=0;i<=8000;++i) {t->emit(report(i%2,32767),100*ms+i*125000ULL,i+1);
        if(i%16==0) check(session.synchronize()==output::Status::Ok,"bounded burst synchronization");}
    check(session.shutdown()==output::Status::Ok,"burst final release");
    const auto elapsed=app::observation_now()-before;const auto o=session.output_stats();verify(sink->deliveries,8000,8000,8000);
    check(o.accepted==8002 && o.delivered==8002 && !o.cancelled && !o.coalesced,"burst generations");
    std::cout<<"unpaced_burst source=8001 core="<<session.stats().core_frames<<" delivered="<<o.delivered
        <<" wall_ns="<<elapsed<<" fixture_throughput_per_second="<<8001e9/double(elapsed)<<" batch_sync=16 queue_depth_max="<<o.max_depth
        <<" backpressure="<<o.backpressure<<" sustained_physical_8000hz=NOT_PROVEN\n";
}
void slow_backend(bool failure,bool cancel,bool timeout=false) {
    Clock clock;input::GenericHidDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();auto desc=description();auto metrics=std::make_shared<Observation>();auto sink=std::make_shared<MeasuredSink>(metrics);
    app::Orchestrator session(registry,clock,{64,2,std::chrono::milliseconds(timeout ? 1 : 1000),metrics});
    check(session.start(profile(1000),{{{1,output::all_families,sink,{8*ms,100*ms}}}},{endpoint(t,clock,&desc)})==output::Status::Ok,"slow start");
    t->emit(report(false,32767),100*ms,1);check(session.synchronize()==output::Status::Ok,"prime motion time");
    {std::lock_guard l(sink->mutex);sink->block=true;sink->entered=false;sink->fail=failure;}
    t->emit(report(true,32767),101*ms,2);sink->wait_entered();
    for(unsigned i=2;i<=10;++i) t->emit(report(i%2,32767),(100+i)*ms,i+1);
    const auto start=std::chrono::steady_clock::now();
    // Only fake backend service is held for a real interval; source time remains logical.
    {std::unique_lock l(sink->mutex);sink->changed.wait_for(l,std::chrono::milliseconds(60),[]{return false;});}
    if(cancel) session.cancel();
    sink->release();
    const auto synchronized=session.synchronize();
    if(!failure && !cancel && !timeout) {t->emit(report(false,32767),111*ms,12);check(session.synchronize()==output::Status::Ok,"fresh recovery delivery");}
    const auto closed=session.shutdown();
    const auto a=session.stats();const auto o=session.output_stats();
    if(!failure && !cancel && !timeout) {
        check(synchronized==output::Status::Ok && closed==output::Status::Ok && a.retries>0 && o.max_depth==2,"pressure/drain");
        verify(sink->deliveries,1,10,1);
        check(sink->motion_age_max>=50*ms && o.events.motion_expired==10 && o.events.motion_submitted==1 && o.events.expired_net_x==10 && o.events.expired_abs_x==10 && o.delivered==13 && a.final_release_delivered,"old motion discarded, fresh motion and final release delivered");
    } else {check(o.cancelled>0 || a.cancelled_events>0,"failure/cancel must be explicit");check(!a.final_release_delivered,"failed/cancelled release must not be claimed");}
    if(timeout) check(a.failure==output::Status::Timeout,"timeout must remain explicit");
    std::cout<<"slow_backend failure="<<failure<<" cancel="<<cancel<<" timeout="<<timeout<<" real_hold_ns="<<std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count()
        <<" queue_depth_max="<<o.max_depth<<" generation_to_worker_max_ns="<<sink->queue_max<<" queue_residence_lower_max_ns="<<sink->queue_lower_max<<" motion_age_max_ns="<<sink->motion_age_max
        <<" source_receipt_to_motion_precheck_max_ns="<<sink->source_age_max
        <<" backend_service_max_ns="<<sink->submit_max<<" mailbox_wait_max_ns="<<metrics->mailbox_max<<" backpressure="<<o.backpressure
        <<" delivered="<<o.delivered<<" cancelled="<<o.cancelled<<" final_release="<<a.final_release_delivered<<" shutdown="<<int(closed)<<'\n';
    std::cout<<"motion_submitted="<<o.events.motion_submitted<<" expired="<<o.events.motion_expired
        <<" suppressed="<<o.events.motion_suppressed<<" expired_net_x="<<o.events.expired_net_x<<" expired_net_y="<<o.events.expired_net_y
        <<" expired_abs_x="<<o.events.expired_abs_x<<" expired_abs_y="<<o.events.expired_abs_y
        <<" policy_age_p50_ns="<<o.events.age_p50_ns<<" policy_age_p95_ns="<<o.events.age_p95_ns
        <<" policy_age_p99_ns="<<o.events.age_p99_ns<<" policy_age_max_ns="<<o.events.age_max_ns
        <<" digital_delivered="<<o.events.digital_delivered<<" digital_failed="<<o.events.digital_failed<<'\n';
}
}
int main() {try {automatic_fixed_tick_session();for(auto hz:{250U,1000U,8000U}) for(auto scenario:{'A','B','C','D'}) frequency(hz,scenario);
    burst_throughput();slow_backend(false,false);slow_backend(true,false);slow_backend(false,true);slow_backend(false,false,true);
    std::cout<<"Source follow fixtures PASS; hardware/native injection NOT RUN\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
