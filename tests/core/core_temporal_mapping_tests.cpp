#include "core/core.h"
#include "output/output.h"
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace mapper;
using namespace mapper::core;
namespace {
constexpr std::uint64_t ms = 1'000'000;
void check(bool ok, const char* m) { if (!ok) throw std::runtime_error(m); }
template<class E = std::invalid_argument, class F> void rejects(F f, const char* m) {
    try { f(); } catch (const E&) { return; } throw std::runtime_error(m);
}
struct FakeOutput final : output::OutputAdapter {
    std::vector<UnifiedOutputFrame> frames;
    bool submit(const UnifiedOutputFrame& f) override { frames.push_back(f); return true; }
};
input::UnifiedPhysicalInputFrame input_frame(std::uint64_t seq, std::uint64_t time, std::initializer_list<std::size_t> buttons) {
    input::UnifiedPhysicalInputFrame f;
    f.identity = {0x1234,0x5678,1,1,5,0,input::Bus::Usb}; f.capabilities = {43,10,3,true,true,1};
    f.valid = true; f.sequence = seq; f.timestamp_ns = time; f.buttons.assign(43,false);
    for (auto b : buttons) f.buttons[b] = true;
    f.axes.assign(10,0); f.axes[9] = 20000; f.hats.assign(3,0); f.hats[2] = 2; f.touch = {{true,.2f,.4f,.8f}};
    for (int i = 0; i < 5; ++i) {
        input::SensorSample s; s.timestamp_ns = time >= std::uint64_t(4-i) ? time-(4-i) : 0;
        s.source_identity = f.identity; s.source_report_sequence = seq; s.source_arrival_timestamp_ns = time;
        s.gyro = {float(i),2,3}; f.sensor_samples.push_back(s);
    }
    f.sensor_timestamp_ns = time; return f;
}
BasicBinding button(BindingId id, std::size_t src, std::size_t code) {
    return {id,{SourceKind::Button,src},{TargetKind::Keyboard,code}};
}
BasicBinding timed(BindingId id, std::size_t code, TemporalMode mode, std::uint64_t duration = 250*ms) {
    auto b = button(id,3,code); b.condition.mode = mode; b.condition.threshold_ns = duration; return b;
}
UnifiedOutputFrame deliver(FakeOutput& out, UnifiedOutputFrame f) {
    check(output::deliver(f,out), "Output rejected Core frame");
    check(out.frames.back().axes == f.axes && out.frames.back().buttons == f.buttons &&
          out.frames.back().events.size() == f.events.size(), "Output differed from Core"); return f;
}
UnifiedOutputFrame run(CoreProcessor& c, FakeOutput& out, std::uint64_t seq, std::uint64_t t,
                       std::initializer_list<std::size_t> buttons, std::uint64_t instance = 1) {
    return deliver(out,c.process(input_frame(seq,t,buttons),instance));
}
void events(const UnifiedOutputFrame& f, std::initializer_list<std::pair<std::uint16_t,bool>> expected) {
    check(f.events.size() == expected.size(), "unexpected transition count");
    std::size_t i = 0;
    for (auto [code,pressed] : expected) {
        check(f.events[i].code == code && f.events[i].pressed == pressed, "wrong event order/value"); ++i;
    }
}
struct FakeScheduler {
    CoreProcessor& core; FakeOutput& output; std::uint64_t time{};
    UnifiedOutputFrame advance(std::uint64_t t) {
        check(t >= time, "fake clock regression"); time = t; return deliver(output,core.advance_time(t));
    }
};
void layers_chord() {
    auto momentary = button(1,1,10); momentary.condition.layer = 1;
    auto toggle = button(2,42,20); toggle.condition.layer = 2;
    auto chord = button(3,4,50); chord.condition.chord_buttons = {4,5};
    auto single = button(4,4,40);
    BasicBinding analog{5,{SourceKind::Axis,9},{TargetKind::Axis,0}};
    analog.condition.layer = 2; analog.processing = processing::Chain({processing::Domain::Signed,{processing::Scale{.5}}});
    BasicBinding hat{6,{SourceKind::Hat,2,{},2},{TargetKind::Button,7}}; hat.condition.chord_buttons = {4,5};
    BasicProfile p{{},{},{momentary,toggle,chord,single,analog,hat},false,
                   {{1,{SourceKind::Button,7},LayerMode::Momentary},{2,{SourceKind::Button,8},LayerMode::Toggle}}};
    CoreProcessor c(p); FakeOutput out;
    auto f = run(c,out,1,1*ms,{1,7,8,42,4,5}); events(f,{{10,true},{20,true},{40,true},{50,true}});
    check(f.axes[0] == 10000 && f.buttons[7], "same-frame layer/processing/hat failed");
    events(run(c,out,2,2*ms,{1,7,8,42,4,5}),{}); // IMU batch and held toggle do not retrigger.
    f = run(c,out,3,3*ms,{1,42,4}); events(f,{{10,false},{50,false}}); check(!f.buttons[7], "chord release failed");
    events(run(c,out,4,4*ms,{1,7,8,42,4}),{{10,true},{20,false}});
    check(out.frames.back().axes[0] == 0, "toggle deactivation analog release");
    run(c,out,5,5*ms,{1,7,42,4});
    f = run(c,out,6,6*ms,{1,7,8,42,4}); events(f,{{20,true}}); check(f.axes[0] == 10000, "layer did not restore held input");
    const auto* state = c.input_state().find({input_frame(1,0,{}).identity,1});
    check(state->current.sensor_samples.size() == 5 && state->current.sensor_samples[0].source_report_sequence == 6,
          "Temporal lost sensor batch");
    events(deliver(out,c.disconnect({state->current.identity,1})),{{10,false},{20,false},{40,false}});
}
void isolation_ownership() {
    auto b = button(1,1,30); b.condition.layer = 1;
    auto chord = button(2,4,40); chord.condition.chord_buttons = {4,5};
    auto other = button(3,5,30);
    BasicProfile p{{},{},{b,chord,other},false,{{1,{SourceKind::Button,7},LayerMode::Momentary}}};
    CoreProcessor c(p); FakeOutput out;
    events(run(c,out,1,ms,{1,7,4},1),{{30,true}});
    events(run(c,out,1,ms,{1,5},2),{}); // other instance cannot borrow Layer 1 or button 4.
    events(run(c,out,2,2*ms,{1,4},1),{}); // release layer owner, second device still owns target.
    events(run(c,out,2,2*ms,{1},2),{{30,false}});
    events(run(c,out,3,3*ms,{1,4,5},1),{{30,true},{40,true}});
    const auto identity = input_frame(1,0,{}).identity;
    events(deliver(out,c.disconnect({identity,1})),{{30,false},{40,false}});
    events(run(c,out,3,4*ms,{1},2),{});
}
void taps_holds() {
    BasicProfile p{{},{},{timed(1,10,TemporalMode::Tap),timed(2,20,TemporalMode::Hold)}};
    CoreProcessor c(p); FakeOutput out; FakeScheduler scheduler{c,out};
    events(run(c,out,1,0,{3}),{}); check(c.next_deadline() == 250*ms, "hold deadline missing");
    events(run(c,out,2,249*ms,{}),{{10,true},{10,false}});
    check(!c.next_deadline(), "tap release did not cancel deadline");
    events(scheduler.advance(250*ms),{}); // stale callback harmless.
    events(run(c,out,3,300*ms,{3}),{});
    events(scheduler.advance(549*ms),{}); events(scheduler.advance(550*ms),{{20,true}});
    check(!c.next_deadline(), "hold scheduled repeatedly");
    events(scheduler.advance(600*ms),{}); events(run(c,out,4,601*ms,{3}),{});
    events(run(c,out,5,602*ms,{}),{{20,false}}); // never a Tap after Hold.
    // Equal threshold: deadline precedes physical release, both preserved without a fresh report in between.
    events(run(c,out,6,700*ms,{3}),{});
    events(run(c,out,7,950*ms,{}),{{20,true},{20,false}});
    check(!c.next_deadline(), "equal-boundary release left deadline");
    // Same timestamp press/release remains a deterministic short click.
    run(c,out,8,1000*ms,{3}); events(run(c,out,9,1000*ms,{}),{{10,true},{10,false}});
    rejects([&] { c.advance_time(999*ms); }, "backward time accepted");
}
void deadline_order_cancel() {
    auto a = timed(1,90,TemporalMode::Hold,100*ms);
    auto b = timed(2,10,TemporalMode::Hold,200*ms);
    b.source.channel = 4;
    CoreProcessor c(BasicProfile{{},{},{a,b}}); FakeOutput out; FakeScheduler clock{c,out};
    run(c,out,1,0,{3,4}); events(clock.advance(300*ms),{{90,true},{10,true}}); // deadline order, not target code order.
    events(run(c,out,2,301*ms,{}),{{10,false},{90,false}});
    run(c,out,3,400*ms,{3,4}); deliver(out,c.set_binding_enabled(1,false));
    check(c.next_deadline() == 600*ms, "disable did not cancel its deadline");
    deliver(out,c.set_binding_enabled(2,false)); check(!c.next_deadline(), "all deadlines not cancelled");
    events(clock.advance(700*ms),{});
    deliver(out,c.set_binding_enabled(1,true)); events(run(c,out,4,701*ms,{3}),{}); // cancelled cycle does not rearm from hold.
    run(c,out,5,702*ms,{}); run(c,out,6,703*ms,{3});
    check(c.next_deadline() == 803*ms, "fresh press did not rearm");
    const auto identity = input_frame(1,0,{}).identity;
    deliver(out,c.disconnect({identity,1})); check(!c.next_deadline(), "disconnect deadline retained");
    events(clock.advance(900*ms),{});
}
void lifecycle_validation() {
    BasicProfile p{{},{},{timed(1,10,TemporalMode::Tap),timed(2,20,TemporalMode::Hold)}};
    CoreProcessor c(p); FakeOutput out;
    run(c,out,1,0,{3});
    auto invalid = p; invalid.bindings[0].condition.threshold_ns = 0;
    rejects([&] { c.replace_profile(invalid); }, "zero threshold accepted");
    check(c.next_deadline() == 250*ms, "invalid profile damaged deadline");
    invalid = p; invalid.bindings[0].target.kind = TargetKind::Button;
    rejects([&] { c.replace_profile(invalid); }, "snapshot tap silently lost click");
    invalid = p; invalid.bindings[0].condition.layer = 99;
    rejects([&] { c.replace_profile(invalid); }, "undefined layer accepted");
    invalid = p; invalid.bindings[0].condition.threshold_ns = 500*ms;
    rejects([&] { c.replace_profile(invalid); }, "inconsistent Tap/Hold boundary accepted");
    events(deliver(out,c.replace_profile(p)),{});
    check(c.next_deadline()==250*ms, "unchanged temporal contract lost pending deadline");
    events(deliver(out,c.advance_time(250*ms)),{{20,true}});
    run(c,out,2,300*ms,{}); run(c,out,3,300*ms,{3}); events(deliver(out,c.advance_time(550*ms)),{{20,true}});
    events(deliver(out,c.reset()),{{20,false}}); check(!c.next_deadline(), "reset deadline retained");
    run(c,out,1,600*ms,{3}); deliver(out,c.shutdown()); check(!c.next_deadline(), "shutdown deadline retained");
    rejects<std::logic_error>([&] { c.advance_time(850*ms); }, "shutdown serviced timer");
    deliver(out,c.reset()); events(deliver(out,c.advance_time(900*ms)),{});
    // Losing a layer during a pending cycle cancels both tap and hold.
    p.layers = {{1,{SourceKind::Button,7},LayerMode::Momentary}};
    for (auto& binding : p.bindings) binding.condition.layer = 1;
    deliver(out,c.replace_profile(p)); run(c,out,1,1000*ms,{3,7}); run(c,out,2,1100*ms,{3});
    check(!c.next_deadline(), "layer loss did not cancel cycle");
    events(run(c,out,3,1101*ms,{}),{}); events(deliver(out,c.advance_time(1300*ms)),{});
}
bool same(const UnifiedOutputFrame& a, const UnifiedOutputFrame& b) {
    if (a.sequence != b.sequence || a.source_timestamp_ns != b.source_timestamp_ns || a.axes != b.axes ||
        a.buttons != b.buttons || a.hats != b.hats || a.events.size() != b.events.size()) return false;
    for (std::size_t i = 0; i < a.events.size(); ++i)
        if (a.events[i].kind != b.events[i].kind || a.events[i].code != b.events[i].code || a.events[i].pressed != b.events[i].pressed) return false;
    return true;
}
void replay_shared_pulse() {
    auto tap = timed(1,30,TemporalMode::Tap); auto owner = button(2,1,30);
    CoreProcessor c(BasicProfile{{},{},{tap,owner}}); FakeOutput out;
    events(run(c,out,1,0,{1,3}),{{30,true}}); events(run(c,out,2,ms,{1}),{}); // Tap cannot release another owner.
    events(run(c,out,3,2*ms,{}),{{30,false}});
    BasicProfile p{{},{},{timed(1,10,TemporalMode::Tap),timed(2,20,TemporalMode::Hold)}};
    CoreProcessor a(p), b(p); FakeOutput sa,sb;
    for (std::uint64_t cycle = 0; cycle < 10; ++cycle) {
        const auto t = cycle*1000*ms;
        check(same(run(a,sa,cycle*2+1,t,{3}),run(b,sb,cycle*2+1,t,{3})), "press replay differed");
        if (cycle%2) check(same(deliver(sa,a.advance_time(t+250*ms)),deliver(sb,b.advance_time(t+250*ms))), "timer replay differed");
        check(same(run(a,sa,cycle*2+2,t+(cycle%2 ? 300 : 100)*ms,{}),
                   run(b,sb,cycle*2+2,t+(cycle%2 ? 300 : 100)*ms,{})), "release replay differed");
    }
}
void temporal_arbitration_and_errors() {
    BasicBinding high{1,{SourceKind::Axis,9},{TargetKind::Axis,0},true,5};
    high.condition.layer = 1;
    high.processing = processing::Chain({processing::Domain::Signed,{processing::Scale{0}}});
    BasicBinding low{2,{SourceKind::Axis,1},{TargetKind::Axis,0}};
    BasicProfile p{{},{},{high,low},false,{{1,{SourceKind::Button,7},LayerMode::Momentary}}};
    CoreProcessor c(p); FakeOutput out;
    auto f = input_frame(1,ms,{7}); f.axes[1] = 12345;
    check(deliver(out,c.process(f,1)).axes[0] == 0, "layered zero priority lost");
    f = input_frame(2,2*ms,{}); f.axes[1] = 12345;
    check(deliver(out,c.process(f,1)).axes[0] == 12345, "layer removal did not expose fallback");
    auto invalid = p; invalid.layers.push_back(invalid.layers.front());
    rejects([&] { c.replace_profile(invalid); }, "duplicate layer accepted");
    invalid = p; invalid.bindings[0].condition.chord_buttons = {4,4};
    rejects([&] { c.replace_profile(invalid); }, "duplicate chord accepted");
    // Timed same-model sources retain independent press-cycle deadlines.
    CoreProcessor independent(BasicProfile{{},{},{timed(1,10,TemporalMode::Tap),timed(2,20,TemporalMode::Hold)}});
    FakeOutput io;
    run(independent,io,1,0,{3},1); run(independent,io,1,100*ms,{3},2);
    events(deliver(io,independent.advance_time(250*ms)),{{20,true}});
    events(run(independent,io,2,300*ms,{},2),{{10,true},{10,false}});
    check(!independent.next_deadline(), "released instance retained deadline");
    events(run(independent,io,2,301*ms,{},1),{{20,false}});
    // A stale cancelled timer cannot trigger a new press before its own deadline.
    run(independent,io,3,400*ms,{3},1); deliver(io,independent.reset());
    run(independent,io,1,500*ms,{3},1);
    events(deliver(io,independent.advance_time(650*ms)),{});
    check(independent.next_deadline() == 750*ms, "stale deadline affected new cycle");
    auto malformed = input_frame(2,700*ms,{3}); malformed.axes.pop_back();
    rejects([&] { independent.process(malformed,1); }, "bad frame accepted");
    check(independent.next_deadline() == 750*ms, "bad frame changed temporal state");
    auto overflow = input_frame(2,std::numeric_limits<std::uint64_t>::max(),{3});
    rejects([&] { independent.process(overflow,2); }, "deadline overflow accepted");
    check(independent.next_deadline() == 750*ms, "overflow changed temporal state");
}
void delayed_other_source() {
    auto tap=timed(1,10,TemporalMode::Tap,10*ms);
    CoreProcessor c(BasicProfile{{},{},{tap}});FakeOutput out;
    events(run(c,out,1,100*ms,{3},1),{});
    const auto late=run(c,out,1,90*ms,{3},2);
    check(late.source_timestamp_ns==90*ms && c.logical_time_ns()==100*ms,
          "late independent source keeps actual Host observation without rewinding mapping time");
    events(run(c,out,2,91*ms,{},2),{{10,true},{10,false}});
    check(c.logical_time_ns()==100*ms,"late source release rewound shared deadline time");
    rejects([&] { c.process(input_frame(2,89*ms,{}),2); },
            "per-source timestamp regression was accepted");
    events(run(c,out,2,101*ms,{},1),{{10,true},{10,false}});
    // B's press was observed before A's report, though delivered afterwards.
    // Its 10 ms Tap/Hold threshold must start at B's own 90 ms observation.
    CoreProcessor hold(BasicProfile{{},{},{timed(1,20,TemporalMode::Hold,10*ms),
                                     timed(2,21,TemporalMode::Tap,10*ms)}});
    FakeOutput hold_out;
    run(hold,hold_out,1,100*ms,{},1);
    events(run(hold,hold_out,1,90*ms,{3},2),{});
    check(hold.next_deadline()==100*ms,"late source press inherited another source's timestamp");
    const auto late_release=run(hold,hold_out,2,105*ms,{},2);
    events(late_release,{{20,true},{20,false}});
    check(!hold.next_deadline(),"late source release left a stale deadline");
}
}
int main() {
    try { layers_chord(); isolation_ownership(); taps_holds(); deadline_order_cancel(); lifecycle_validation(); replay_shared_pulse(); temporal_arbitration_and_errors(); delayed_other_source();
        std::cout << "Core Temporal Mapping layers/chord/tap/hold/deadline/isolation/lifecycle/replay PASS\n"; return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
