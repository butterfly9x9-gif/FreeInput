#include "core/core.h"
#include "output/output.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace mapper;
using namespace mapper::core;
using namespace mapper::core::processing;
namespace {
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
void near(double actual, double expected, const char* message) { check(std::abs(actual - expected) <= 1e-12, message); }
template<class F> void rejects(F fn, const char* message) {
    try { fn(); } catch (const std::invalid_argument&) { return; } throw std::runtime_error(message);
}
Chain chain(std::vector<Operation> ops, Domain d = Domain::Signed) { return Chain({d, std::move(ops)}); }
void numeric() {
    auto identity = chain({});
    for (int x = -32768; x <= 32767; ++x)
        check(identity.apply_axis(static_cast<std::int16_t>(x)) == x, "empty signed chain changed carrier");
    near(chain({Scale{.5}}).apply(-.5), -.25, "negative scale");
    near(chain({Scale{2}}).apply(.75), 1, "final saturation");
    near(chain({Scale{0}}).apply(-1), 0, "zero scale");
    near(chain({Offset{.25}}).apply(-.5), -.25, "offset");
    near(chain({Invert{}}).apply(-1), 1, "signed invert");
    near(chain({Invert{}}).apply(0), 0, "signed neutral");
    near(chain({Invert{}}, Domain::Unipolar).apply(0), 1, "unipolar invert rest");
    near(chain({Invert{}}, Domain::Unipolar).apply(1), 0, "unipolar invert full");
    near(chain({Clamp{-.2,.3}}).apply(-1), -.2, "lower clamp");
    near(chain({Clamp{-.2,.3}}).apply(1), .3, "upper clamp");
    near(chain({Clamp{.25,.25}}).apply(0), .25, "constant clamp");
    const auto dz = chain({Deadzone{.2}});
    for (double x : {-.2, -.1, 0., .1, .2}) near(dz.apply(x), 0, "deadzone interior/boundary");
    near(dz.apply(.6), .5, "deadzone rescale positive"); near(dz.apply(-.6), -.5, "deadzone negative");
    near(dz.apply(1), 1, "deadzone full positive"); near(dz.apply(-1), -1, "deadzone full negative");
    check(dz.apply(.2 + 1e-9) > 0 && dz.apply(.2 + 1e-9) < 2e-9, "deadzone discontinuity");
    near(chain({Deadzone{0}}).apply(-.5), -.5, "zero deadzone identity");
    const auto udz = chain({Deadzone{.2}}, Domain::Unipolar);
    near(udz.apply(0), 0, "unipolar rest"); near(udz.apply(.6), .5, "unipolar rescale");
    check(udz.apply_axis(-32768) == 0 && udz.apply_axis(32767) == 32767, "unipolar carrier endpoints");
    check(udz.apply_axis(0) > 0, "unipolar midpoint mistaken for rest");
    for (Domain d : {Domain::Signed, Domain::Unipolar}) {
        const auto c = chain({Curve{2}}, d);
        near(c.apply(0), 0, "curve neutral"); near(c.apply(.5), .25, "curve positive"); near(c.apply(1), 1, "curve full");
        if (d == Domain::Signed) { near(c.apply(-.5), -.25, "curve sign"); near(c.apply(-1), -1, "curve negative full"); }
    }
    near(chain({Curve{.5}}).apply(-.25), -.5, "fractional signed curve");
    near(chain({Scale{.5},Offset{.25}}).apply(.5), .5, "scale then offset");
    near(chain({Offset{.25},Scale{.5}}).apply(.5), .375, "offset then scale");
    near(chain({Deadzone{.2},Curve{2},Scale{.5},Clamp{-.1,.1}}).apply(.6), .1, "ordered chain");
    near(chain({Scale{4},Curve{2}}).apply(.5), 1, "normalized curve saturation");
    near(chain({Offset{-2}}, Domain::Unipolar).apply(.5), 0, "unipolar output range");
    const auto nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
    for (const auto value : {nan, inf, -inf}) {
        rejects([&] { identity.apply(value); }, "nonfinite input accepted");
        for (const auto& op : std::vector<Operation>{Scale{value},Offset{value},Clamp{value,1},Clamp{0,value},Deadzone{value},Curve{value}})
            rejects([&] { chain({op}); }, "nonfinite config accepted");
    }
    for (double bad : {-1., 1., 2.}) rejects([&] { chain({Deadzone{bad}}); }, "invalid deadzone");
    for (double bad : {0., .09, 10.1}) rejects([&] { chain({Curve{bad}}); }, "invalid curve");
    rejects([&] { chain({Clamp{1,-1}}); }, "reversed clamp");
    rejects([&] { identity.apply(1.1); }, "out-of-domain input");
    rejects([&] { udz.apply(-.1); }, "negative unipolar input");
    rejects([&] { Chain({static_cast<Domain>(255), {}}); }, "unknown domain");
    const double largest = std::numeric_limits<double>::max();
    rejects([&] { chain({Scale{largest},Scale{2},Clamp{-1,1}}); }, "intermediate overflow hidden by clamp");
    for (int x = -32768; x <= 32767; x += 127) {
        const auto p = chain({Deadzone{.15},Curve{1.5},Scale{2}}).apply_axis(static_cast<std::int16_t>(x));
        check(p >= -32768 && p <= 32767, "output carrier range");
    }
}
struct FakeOutput final : output::OutputAdapter {
    std::vector<UnifiedOutputFrame> frames;
    bool submit(const UnifiedOutputFrame& f) override { frames.push_back(f); return true; }
};
input::UnifiedPhysicalInputFrame frame(std::uint64_t seq, std::int16_t axis) {
    input::UnifiedPhysicalInputFrame f;
    f.identity = {0x1234,0x5678,1,1,5,0,input::Bus::Usb};
    f.capabilities = {43,10,3,true,true,1}; f.valid = true; f.sequence = seq; f.timestamp_ns = seq * 1'000'000;
    f.buttons.assign(43,false); f.buttons[42] = true;
    f.axes.assign(10,0); f.axes[9] = axis; f.axes[1] = 12000; f.axes[2] = 8000;
    f.hats.assign(3,0); f.hats[2] = 2; f.touch = {{true,.2f,.4f,.8f}};
    for (int i = 0; i < 5; ++i) {
        input::SensorSample s; s.timestamp_ns = f.timestamp_ns - (4-i)*100'000;
        s.source_identity = f.identity; s.source_report_sequence = seq; s.source_arrival_timestamp_ns = f.timestamp_ns;
        s.gyro = {float(i),2,3}; s.accel = {4,5,float(i)}; f.sensor_samples.push_back(s);
    }
    f.sensor_timestamp_ns = f.sensor_samples.back().timestamp_ns; return f;
}
BasicBinding axis(BindingId id, std::size_t src, std::size_t dst, int priority = 0) {
    return {id,{SourceKind::Axis,src},{TargetKind::Axis,dst},true,priority};
}
bool equal(const UnifiedOutputFrame& a, const UnifiedOutputFrame& b) {
    if (a.axes != b.axes || a.buttons != b.buttons || a.hats != b.hats || a.sequence != b.sequence ||
        a.source_timestamp_ns != b.source_timestamp_ns || a.events.size() != b.events.size()) return false;
    for (std::size_t i = 0; i < a.events.size(); ++i)
        if (a.events[i].kind != b.events[i].kind || a.events[i].code != b.events[i].code || a.events[i].pressed != b.events[i].pressed) return false;
    return true;
}
UnifiedOutputFrame deliver(FakeOutput& sink, UnifiedOutputFrame f) {
    check(output::deliver(f,sink) && equal(f,sink.frames.back()), "Fake Output differs"); return f;
}
UnifiedOutputFrame run(CoreProcessor& core, FakeOutput& sink, const input::UnifiedPhysicalInputFrame& f, std::uint64_t instance = 1) {
    auto out = deliver(sink,core.process(f,instance));
    check(out.sequence == f.sequence && out.source_timestamp_ns == f.timestamp_ns, "source timing changed"); return out;
}
BasicProfile profile() {
    BasicProfile p{{},{},{axis(1,9,0), axis(2,1,1,5), axis(3,2,1),
        {4,{SourceKind::Button,42},{TargetKind::Keyboard,30}},
        {5,{SourceKind::Hat,2,{},2},{TargetKind::Button,7}}}};
    p.bindings[0].processing = chain({Deadzone{.2},Curve{2},Scale{.5}});
    p.bindings[1].processing = chain({Deadzone{.5}});
    p.bindings[2].processing = chain({Scale{.5}}); return p;
}
void integration() {
    auto p = profile(); CoreProcessor core(p); FakeOutput sink;
    auto f = frame(1,-16384); auto out = run(core,sink,f);
    check(out.axes[0] == -2304 && out.axes[1] == 0 && out.buttons[7] && out.events.size() == 1 && out.events[0].pressed,
          "chain/zero winner/button/hat failed");
    const auto* state = core.input_state().find({f.identity,1});
    check(state->current.sensor_samples.size() == 5 && state->current.touch[0].x == .2f, "batch/touch lost");
    for (std::size_t i = 0; i < 5; ++i)
        check(state->current.sensor_samples[i].timestamp_ns == f.sensor_samples[i].timestamp_ns &&
              state->current.sensor_samples[i].gyro == f.sensor_samples[i].gyro &&
              state->current.sensor_samples[i].source_report_sequence == f.sequence, "sensor timing lost");
    out = deliver(sink,core.set_binding_enabled(2,false)); check(out.axes[1] == 4000, "disable failed to expose processed fallback");
    out = deliver(sink,core.set_binding_enabled(2,true)); check(out.axes[1] == 0, "zero winner discarded");
    auto invalid = p; invalid.bindings[3].processing = chain({Scale{.5}});
    rejects([&] { core.replace_profile(invalid); }, "digital numeric chain accepted");
    rejects([&] { auto bad = p; bad.bindings[0].processing = chain({Curve{0}}); core.replace_profile(std::move(bad)); }, "invalid new chain accepted");
    out = run(core,sink,frame(2,-16384)); check(out.axes[0] == -2304 && out.events.empty(), "invalid profile changed active plan");
    auto new_profile = p; new_profile.bindings[0].processing = chain({Scale{.5},Offset{.25}});
    out = deliver(sink,core.replace_profile(new_profile)); check(out.axes[0] == 0 && out.events.empty(), "profile did not immediately re-evaluate retained input");
    out = run(core,sink,frame(3,-16384)); check(out.axes[0] == 0, "replacement chain order");
    out = deliver(sink,core.disconnect({f.identity,1})); check(out.axes[0] == 0 && out.axes[1] == 0 && !out.buttons[7] && !out.events[0].pressed, "disconnect stuck contribution");
    run(core,sink,frame(1,32767)); out = deliver(sink,core.reset()); check(out.axes[0] == 0 && !out.events[0].pressed, "reset stuck contribution");
    run(core,sink,frame(1,32767)); out = deliver(sink,core.shutdown()); check(out.axes[0] == 0 && !out.events[0].pressed, "shutdown stuck contribution");
    // Identity chain absent: exact old carrier, including trigger-like endpoints.
    CoreProcessor direct(BasicProfile{{},{},{axis(1,9,0)}}); FakeOutput direct_sink;
    for (auto value : {-32768,-1,0,1,32767}) check(run(direct,direct_sink,frame(direct_sink.frames.size()+1,static_cast<std::int16_t>(value))).axes[0] == value, "no chain changed axis");
    auto u = axis(1,9,0); u.processing = chain({Deadzone{.2}},Domain::Unipolar);
    CoreProcessor unipolar(BasicProfile{{},{},{u}}); FakeOutput us;
    check(run(unipolar,us,frame(1,-32768)).axes[0] == 0 && run(unipolar,us,frame(2,32767)).axes[0] == 32767, "unipolar integration endpoints");
}
void arbitration_replay() {
    auto p = profile(); p.bindings[1].priority = 0; p.bindings[1].id = 20;
    CoreProcessor a(p), b(p); FakeOutput sa,sb;
    for (std::uint64_t i = 1; i <= 80; ++i) {
        auto f = frame(i,static_cast<std::int16_t>(int(i)*511-20000)); f.buttons[42] = (i%3) != 0;
        const auto x = run(a,sa,f), y = run(b,sb,f);
        check(equal(x,y) && x.axes[1] == 4000, "processed tie ID/replay changed");
    }
    check(sa.frames.size() == 80, "sensor batch multiplied digital frame count");
    // Same binding, equal priority: source key still wins after per-source processing.
    auto only = axis(1,9,0); only.processing = chain({Scale{.5}});
    CoreProcessor sources(BasicProfile{{},{},{only}}); FakeOutput sink;
    run(sources,sink,frame(1,20000),2);
    check(run(sources,sink,frame(1,10000),1).axes[0] == 5000, "processed SourceKey tie changed");
}
}
int main() {
    try { numeric(); integration(); arbitration_replay();
        std::cout << "Core Basic Processing numeric/chain/integration/arbitration/lifecycle/replay PASS\n"; return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
