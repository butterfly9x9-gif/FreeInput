#include "output/runtime.h"
#include <iostream>
#include <stdexcept>
#include <set>
using namespace mapper;
using namespace mapper::output;
namespace {
constexpr std::uint64_t ms=1'000'000;
void check(bool b,const char* why) {if(!b) throw std::runtime_error(why);}
struct Endpoint final : SessionAdapter {
    std::vector<core::OutputEvent> sent;
    std::set<std::pair<core::EventKind,unsigned>> held;
    std::function<Status(const core::OutputEvent&)> native;
    std::uint64_t cleanup{};
    Status open() override {return Status::Ok;}
    Capabilities capabilities() const override {Capabilities c{all_families,128,32,8};c.guarded_events=true;return c;}
    Status submit_delivery(const Delivery& d) override {
        for(auto e:d.frame.events) {
            auto decision=d.control.before(e);if(decision.status!=Status::Ok) return decision.status;if(!decision.submit) continue;
            const auto status=native ? native(e) : Status::Ok;d.control.complete(e,status);if(status!=Status::Ok) return status;
            sent.push_back(e);
            if(e.kind==core::EventKind::Keyboard || e.kind==core::EventKind::MouseButton) {
                if(e.pressed) held.insert({e.kind,e.code});else held.erase({e.kind,e.code});
            }
        }return Status::Ok;
    }
    Status drain(std::chrono::milliseconds) override {return Status::Ok;}
    void cancel() noexcept override {}
    void close() noexcept override {cleanup+=held.size();held.clear();}
};
core::UnifiedOutputFrame frame(std::initializer_list<core::OutputEvent> es) {core::UnifiedOutputFrame f;f.valid=true;f.events=es;return f;}
Admission send(OutputRuntime& r,const core::UnifiedOutputFrame& f,FramePolicy p=FramePolicy::Barrier,EventOrigin o={}) {if(!o.owner) o=r.capture_origin();return r.enqueue(f,p,o);}
const core::OutputEvent down{core::EventKind::Keyboard,65,true},up{core::EventKind::Keyboard,65,false};
const core::OutputEvent click_down{core::EventKind::MouseButton,1,true},click_up{core::EventKind::MouseButton,1,false};
const core::OutputEvent move{core::EventKind::MouseMotion,0,false,3,-2};
void mixed_and_native_block() {
    std::uint64_t now{};auto endpoint=std::make_shared<Endpoint>();OutputRuntime r(4,WorkerMode::External,[&]{return now;});
    check(r.start({{{1,all_families,endpoint,{8*ms,100*ms}}}})==Status::Ok,"policy capability start");
    endpoint->native=[&](const auto& e){if(e.kind==core::EventKind::Keyboard && e.pressed) now+=60*ms;return Status::Ok;};
    check(r.enqueue(frame({move})).status==Status::Invalid,"timed target requires explicit origin, no admission-time refresh fallback");
    check(send(r,frame({down,move,up,click_down,click_up})).status==Status::Ok,"mixed admitted");r.pump_one();
    auto s=r.stats();check(endpoint->sent.size()==4 && endpoint->sent[0].pressed && !endpoint->sent[1].pressed && endpoint->held.empty(),"expired motion must not lose mixed digital edges");
    check(s.events.motion_expired==1 && s.events.expired_net_x==3 && s.events.expired_net_y==-2 && s.events.expired_abs_x==3 && s.events.expired_abs_y==2 && s.events.digital_delivered==4,"expired accounting");
    endpoint->native={};send(r,frame({move}));r.pump_one();check(r.stats().events.motion_submitted==1,"fresh recovers without old displacement compensation");
    // A motion already inside the native call cannot be recalled.
    endpoint->native=[&](const auto&){now+=60*ms;return Status::Ok;};
    send(r,frame({move,move}));r.pump_one();s=r.stats();
    check(s.events.motion_submitted==2 && s.events.motion_expired==2,"only already entered native motion may complete");
    check(r.shutdown()==Status::Ok && endpoint->held.empty(),"normal close");
}
void retry_clock_and_lifecycle() {
    std::uint64_t now{};auto endpoint=std::make_shared<Endpoint>();OutputRuntime r(1,WorkerMode::External,[&]{return now;});
    check(r.start({{{1,all_families,endpoint,{8*ms,100*ms}}}})==Status::Ok,"retry start");
    const auto origin=r.capture_origin();r.enqueue(frame({move}),FramePolicy::Barrier,origin);
    check(r.enqueue(frame({move}),FramePolicy::Barrier,origin).status==Status::Backpressure,"caller retains origin");
    now=60*ms;r.pump_one();check(r.enqueue(frame({move}),FramePolicy::Barrier,origin).status==Status::Ok,"same origin retry");r.pump_one();
    check(r.stats().events.motion_expired==2 && endpoint->sent.empty(),"retry must not refresh origin");
    send(r,frame({move}));now+=8*ms;r.pump_one();check(r.stats().events.motion_submitted==1,"exact budget boundary fresh");
    // Timestamp namespace is session-owned, independent of device ticks.
    auto foreign=origin;foreign.owner=reinterpret_cast<const OutputRuntime*>(1);
    check(r.enqueue(frame({move}),FramePolicy::Barrier,foreign).status==Status::Invalid,"reject foreign clock token");
    send(r,frame({down,click_down}));r.pump_one();
    send(r,frame({up,move,click_up}));now+=101*ms;
    check(r.flush(std::chrono::milliseconds(1))==Status::Timeout,"aged digital edges fail stop, not late clicks");
    check(r.shutdown()==Status::Timeout && endpoint->held.empty() && endpoint->cleanup==2,"failure owned cleanup");
    check(r.stats().events.digital_failed==1 && r.stats().events.digital_unfinished==1,"failed/unattempted edges distinguished");
    check(r.start({{{1,all_families,endpoint,{8*ms,100*ms}}}})==Status::Ok,"restart");
    check(r.enqueue(frame({move}),FramePolicy::Barrier,origin).status==Status::Invalid,"reject previous-session token");r.shutdown();
}
void partial_failure_and_cancel() {
    std::uint64_t now{};auto endpoint=std::make_shared<Endpoint>();OutputRuntime r(4,WorkerMode::External,[&]{return now;});r.start({{{1,all_families,endpoint,{8*ms,100*ms}}}});
    unsigned native_calls{};endpoint->native=[&](const auto&){return ++native_calls==2 ? Status::Error : Status::Ok;};
    send(r,frame({down,move,up}));send(r,frame({move}));
    check(r.flush(std::chrono::milliseconds(1))==Status::Error && native_calls==2,"accepted prefix never retried");
    check(r.shutdown()==Status::Error && endpoint->cleanup==1 && endpoint->held.empty(),"partial native failure releases owned key");
    auto s=r.stats();check(s.events.digital_delivered==1 && s.events.motion_failed==1 && s.events.motion_suppressed==1,"partial/cancelled accounting");
    endpoint->native={};r.start({{{1,all_families,endpoint,{8*ms,100*ms}}}});send(r,frame({move}));r.cancel();
    check(r.shutdown(ShutdownMode::Cancel)==Status::Cancelled && r.stats().events.motion_suppressed==1,"cancel classifies queued relative motion");
}
}
int main(){try{mixed_and_native_block();retry_clock_and_lifecycle();partial_failure_and_cancel();std::cout<<"Portable event delivery policy PASS; no platform I/O\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
