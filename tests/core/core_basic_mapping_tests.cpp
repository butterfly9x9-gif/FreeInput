#include "core/core.h"
#include "output/output.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>
using namespace mapper;
using namespace mapper::core;
namespace {
void check(bool v, const char* m) { if (!v) throw std::runtime_error(m); }
template<class E = std::invalid_argument, class F> void rejects(F fn, const char* m) {
    try { fn(); } catch (const E&) { return; } throw std::runtime_error(m);
}
struct FakeOutput final : output::OutputAdapter {
    std::vector<UnifiedOutputFrame> frames;
    bool submit(const UnifiedOutputFrame& f) override { frames.push_back(f); return true; }
};
input::UnifiedPhysicalInputFrame frame(std::uint64_t seq = 1) {
    input::UnifiedPhysicalInputFrame f;
    f.identity = {0x1234, 0x5678, 1, 1, 5, 0, input::Bus::Usb};
    f.capabilities = {43, 10, 3, true, true, 1};
    f.valid = true; f.sequence = seq; f.timestamp_ns = seq * 10'000'000;
    f.buttons.assign(43, false); f.axes.assign(10, 0); f.hats.assign(3, 0);
    f.touch = {{true, .25f, .75f, .5f}}; f.gyro = {1, 2, 3}; f.accel = {4, 5, 6};
    f.capabilities.battery = true;
    f.battery = {true, input::BatteryPowerState::Discharging, .8f};
    for (std::size_t i = 0; i < 7; ++i) {
        input::SensorSample s;
        s.timestamp_ns = f.timestamp_ns - (6 - i) * 1'000'000;
        s.source_identity = f.identity; s.source_report_sequence = seq;
        s.source_arrival_timestamp_ns = f.timestamp_ns;
        s.gyro = {float(i), 2, 3}; s.accel = {4, float(i), 6};
        f.sensor_samples.push_back(s);
    }
    f.sensor_timestamp_ns = f.sensor_samples.back().timestamp_ns;
    return f;
}
BasicBinding bind(BindingId id, SourceKind k, std::size_t src, TargetKind t, std::size_t dst, int p = 0) {
    return {id, {k, src}, {t, dst}, true, p};
}
bool same(const UnifiedOutputFrame& a, const UnifiedOutputFrame& b) {
    if (a.sequence != b.sequence || a.source_timestamp_ns != b.source_timestamp_ns || a.valid != b.valid ||
        a.buttons != b.buttons || a.axes != b.axes || a.hats != b.hats || a.hid_fields != b.hid_fields || a.events.size() != b.events.size()) return false;
    for (std::size_t i = 0; i < a.events.size(); ++i) {
        const auto& x = a.events[i]; const auto& y = b.events[i];
        if (x.kind != y.kind || x.code != y.code || x.pressed != y.pressed || x.x != y.x || x.y != y.y) return false;
    }
    return true;
}
UnifiedOutputFrame deliver(FakeOutput& sink, UnifiedOutputFrame f) {
    check(output::deliver(f, sink) && same(f, sink.frames.back()), "Fake Output changed Core state"); return f;
}
UnifiedOutputFrame run(CoreProcessor& c, FakeOutput& sink, const input::UnifiedPhysicalInputFrame& f, std::uint64_t instance = 1) {
    auto out = deliver(sink, c.process(f, instance));
    check(out.sequence == f.sequence && out.source_timestamp_ns == f.timestamp_ns, "source timing changed"); return out;
}
void wheel_steps() {
    CoreProcessor c(BasicProfile{{},{},{bind(1,SourceKind::Button,1,TargetKind::MouseWheel,static_cast<std::uint16_t>(-2))}});FakeOutput sink;
    auto f=frame(1);run(c,sink,f);
    f=frame(2);f.buttons[1]=true;auto out=run(c,sink,f);
    check(out.events.size()==1 && out.events[0].kind==EventKind::MouseWheel && out.events[0].x==-2 && !out.events[0].pressed,"wheel must emit two down notches on press");
    f=frame(3);f.buttons[1]=true;check(run(c,sink,f).events.empty(),"held button repeats wheel");
    f=frame(4);check(run(c,sink,f).events.empty(),"release must not reverse wheel");
    f=frame(5);f.buttons[1]=true;check(run(c,sink,f).events.size()==1,"second press missing wheel");
    CoreProcessor two(BasicProfile{{},{},{bind(1,SourceKind::Button,1,TargetKind::MouseWheel,2),bind(2,SourceKind::Button,2,TargetKind::MouseWheel,2)}});
    f=frame(1);run(two,sink,f);f=frame(2);f.buttons[1]=true;run(two,sink,f);
    f=frame(3);f.buttons[1]=f.buttons[2]=true;check(run(two,sink,f).events.size()==1,"held first binding swallowed second wheel activation");
    rejects([&]{CoreProcessor invalid(BasicProfile{{},{},{bind(1,SourceKind::Button,1,TargetKind::MouseWheel,0)}});},"zero wheel steps accepted");
}
void digital() {
    BasicProfile p{{},{},{bind(1, SourceKind::Button, 1, TargetKind::Keyboard, 30),
                    bind(2, SourceKind::Button, 5, TargetKind::Keyboard, 30),
                    bind(3, SourceKind::Button, 42, TargetKind::Button, 12),
                    bind(4, SourceKind::Button, 1, TargetKind::Button, 13),
                    bind(5, SourceKind::Button, 5, TargetKind::Button, 13)}};
    CoreProcessor c(p); FakeOutput sink;
    auto f = frame(); f.buttons[1] = f.buttons[42] = true;
    auto out = run(c, sink, f);
    check(out.events.size() == 1 && out.events[0].pressed && out.buttons[12], "press/high button mapping");
    SourceKey key{f.identity, 1}; const auto* s = c.input_state().find(key);
    auto first = s->channel(SourceKind::Button, 1);
    check(first.valid && !first.previous_valid && first.pressed && first.held, "first button state");
    check(!s->channel(SourceKind::Button, 99).valid, "undeclared channel valid");
    check(s->current.sensor_samples.size() == 7 && s->current.touch[0].x == .25f &&
          s->current.gyro == f.gyro && s->current.accel == f.accel && s->current.capabilities.axis_count == 10 &&
          s->current.battery.valid && s->current.battery.level == .8f, "metadata/sensors lost");
    for (std::size_t i = 0; i < 7; ++i) {
        const auto& sample = s->current.sensor_samples[i];
        check(sample.timestamp_ns == f.sensor_samples[i].timestamp_ns && sample.gyro == f.sensor_samples[i].gyro &&
              sample.accel == f.sensor_samples[i].accel && sample.source_report_sequence == f.sequence &&
              sample.source_arrival_timestamp_ns == f.timestamp_ns &&
              sample.source_identity.vendor_id == f.identity.vendor_id, "batch provenance lost");
    }
    f = frame(2); f.buttons[1] = f.buttons[5] = f.buttons[42] = true; out = run(c, sink, f);
    auto held = c.input_state().find(key)->channel(SourceKind::Button, 1);
    check(out.events.empty() && held.held && !held.pressed && !held.changed, "hold generated edge");
    check(c.input_state().find(key)->previous->sensor_samples.size() == 7, "previous batch lost");
    f = frame(3); f.buttons[5] = true; out = run(c, sink, f);
    check(out.events.empty() && !out.buttons[12] && out.buttons[13] && c.input_state().find(key)->channel(SourceKind::Button, 1).released,
          "release one owner released shared target");
    out = run(c, sink, frame(4)); check(out.events.size() == 1 && !out.events[0].pressed && !out.buttons[13], "last owner release missing");
    check(sink.frames.size() == 4, "sensor batch duplicated output");
}
void analog_hat() {
    BasicProfile p{{},{},{bind(20, SourceKind::Axis, 9, TargetKind::Axis, 4),
                    bind(10, SourceKind::Axis, 1, TargetKind::Axis, 4),
                    bind(30, SourceKind::Hat, 2, TargetKind::Hat, 1),
                    bind(31, SourceKind::Hat, 2, TargetKind::Button, 6),
                    bind(32, SourceKind::Hat, 2, TargetKind::MouseButton, 2)}};
    p.bindings[4].source.hat_mask = 2;
    CoreProcessor c(p); FakeOutput sink;
    auto f = frame(); f.axes[9] = 23456; f.axes[1] = -12345; f.hats[2] = 3;
    auto out = run(c, sink, f);
    check(out.axes[4] == -12345 && out.hats[1] == 3 && out.buttons[6] && out.events.size() == 1 && out.events[0].pressed,
          "analog tie/hat mapping");
    out = deliver(sink, c.set_binding_enabled(10, false)); check(out.axes[4] == 23456, "analog fallback");
    f = frame(2); f.axes[9] = -32768; out = run(c, sink, f);
    check(out.axes[4] == -32768 && !out.buttons[6] && out.events.size() == 1 && !out.events[0].pressed, "range/hat release");
    f = frame(3); f.axes[9] = 32767; check(run(c, sink, f).axes[4] == 32767, "analog high endpoint");
    p.bindings[0].priority = 5; deliver(sink, c.replace_profile(p));
    f = frame(4); f.axes[9] = 42; f.axes[1] = 999; out = run(c, sink, f);
    check(out.axes[4] == 42, "priority ignored");
    std::reverse(p.bindings.begin(), p.bindings.end()); CoreProcessor reversed(p); FakeOutput second;
    check(same(out, run(reversed, second, f)), "binding order changes result");
}
void lifecycle() {
    BasicProfile p{{},{},{bind(1, SourceKind::Button, 1, TargetKind::Action, 7), bind(2, SourceKind::Axis, 9, TargetKind::Axis, 0)}};
    CoreProcessor c(p); FakeOutput sink;
    auto a = frame(); a.buttons[1] = true; a.axes[9] = 123;
    auto b = frame(); b.buttons[1] = true; b.axes[9] = 456;
    check(run(c, sink, a, 1).events.size() == 1, "device A press"); auto out = run(c, sink, b, 2);
    check(out.events.empty() && out.axes[0] == 123, "instance ownership/analog source tie");
    check(c.input_state().find({b.identity, 2})->channel(SourceKind::Button, 1).pressed, "histories mixed");
    CoreProcessor reverse(p); FakeOutput reverse_sink;
    run(reverse, reverse_sink, b, 2);
    check(same(out, run(reverse, reverse_sink, a, 1)), "source arrival order changed composed state");
    out = deliver(sink, c.disconnect({a.identity, 1}));
    check(out.events.empty() && out.axes[0] == 456 && !c.input_state().find({a.identity, 1}), "disconnect stole ownership");
    out = deliver(sink, c.set_binding_enabled(1, false)); check(out.events.size() == 1 && !out.events[0].pressed, "disable release");
    out = deliver(sink, c.set_binding_enabled(1, true)); check(out.events.size() == 1 && out.events[0].pressed, "enable held state");
    out = deliver(sink, c.shutdown()); check(out.events.size() == 1 && !out.events[0].pressed && out.axes[0] == 0, "shutdown stuck output");
    rejects<std::logic_error>([&] { c.process(frame(2), 2); }, "stopped Core accepts input");
    check(deliver(sink, c.reset()).events.empty(), "reset duplicated release"); run(c, sink, b, 2);
    out = deliver(sink, c.replace_profile(BasicProfile{}));
    check(out.events.size() == 1 && !out.events[0].pressed && out.axes[0] == 0, "old profile retained");
    auto filtered = bind(5, SourceKind::Button, 1, TargetKind::Keyboard, 8); filtered.source.device = SourceKey{a.identity, 1};
    deliver(sink, c.replace_profile({{},{},{filtered}}));
    b.sequence = 2; b.timestamp_ns++;
    check(run(c, sink, b, 2).events.empty(), "source selector ignored");
    check(run(c, sink, a, 1).events.size() == 1, "selected source missing");
    out = deliver(sink, c.disconnect({a.identity, 1})); check(out.events.size() == 1 && !out.events[0].pressed, "last disconnect release");
    run(c, sink, frame(3), 2);
    a = frame(2); a.buttons[1] = true; run(c, sink, a, 1);
    out = deliver(sink, c.reset());
    check(out.events.size() == 1 && !out.events[0].pressed && c.input_state().sources().empty(), "reset while held failed");
    // Different model identities isolate histories even with default instance 0.
    CoreProcessor models(p); FakeOutput model_sink;
    a = frame(); b = frame(); a.buttons[1] = b.buttons[1] = true; b.identity.product_id++;
    run(models, model_sink, a, 0); run(models, model_sink, b, 0);
    check(models.input_state().find({b.identity, 0})->channel(SourceKind::Button, 1).pressed, "identity histories mixed");
}
void replay_validation() {
    BasicProfile p{{},{},{bind(1, SourceKind::Button, 42, TargetKind::Keyboard, 4), bind(2, SourceKind::Axis, 9, TargetKind::Axis, 3)}};
    CoreProcessor a(p), b(p); FakeOutput sa, sb;
    for (std::uint64_t i = 1; i <= 64; ++i) {
        auto f = frame(i); f.buttons[42] = (i % 4) < 2; f.axes[9] = static_cast<std::int16_t>(i * 127 - 4096);
        check(same(run(a, sa, f), run(b, sb, f)), "replay nondeterministic");
    }
    check(sa.frames.size() == 64, "source report/output count changed");
    auto bad = frame(65); bad.buttons.pop_back(); rejects([&] { a.process(bad, 1); }, "invalid shape accepted");
    bad = frame(65); std::swap(bad.sensor_samples[0], bad.sensor_samples[1]);
    rejects([&] { a.process(bad, 1); }, "unordered batch accepted");
    rejects([&] { a.process(frame(64), 1); }, "duplicate source report accepted");
    auto missing = p; missing.bindings[0].source.channel = 100; CoreProcessor m(missing); FakeOutput sink;
    check(run(m, sink, frame()).events.empty(), "unavailable channel contributed");
    auto invalid = p; invalid.bindings[1].id = 1; rejects([&] { a.replace_profile(invalid); }, "duplicate id accepted");
    invalid = p; invalid.bindings[0].target.kind = TargetKind::Axis;
    rejects([&] { CoreProcessor c(invalid); }, "unsupported conversion accepted");
    invalid = p; invalid.bindings[0].target.channel = 65536;
    rejects([&] { CoreProcessor c(invalid); }, "event code truncated");
    auto next = frame(65); next.buttons[42] = false;
    auto out = run(a, sa, next); check(out.events.size() == 1 && !out.events[0].pressed, "failure corrupted old state");
    next = frame(66); next.buttons[42] = true; run(a, sa, next);
    next = frame(67); next.buttons.resize(2); next.capabilities.button_count = 2;
    out = run(a, sa, next); check(out.events.size() == 1 && !out.events[0].pressed, "removed channel stuck output");
}
void profile_addressed_targets() {
    const HidOutputSelector button{0,{0x09,1,1,0,{{0x01,0x05,0}}}};
    const HidOutputSelector other_collection{0,{0x09,1,1,0,{{0x01,0x05,1}}}};
    const HidOutputSelector trigger{1,{0x01,0x32,2,0,{{0x01,0x05,0}}}};
    BasicProfile p;
    auto a=bind(1,SourceKind::Button,1,TargetKind::Axis,0);a.target.hid=trigger;p.bindings.push_back(a);
    auto b=bind(2,SourceKind::Axis,9,TargetKind::Button,0);b.target.hid=button;
    b.axis_digital=AxisDigitalConfig{};p.bindings.push_back(b);
    auto c=bind(3,SourceKind::Button,2,TargetKind::Button,0);c.target.hid=button;p.bindings.push_back(c);
    auto d=bind(4,SourceKind::Button,3,TargetKind::Button,0);d.target.hid=other_collection;p.bindings.push_back(d);
    CoreProcessor core(p);FakeOutput sink;
    auto f=frame();f.buttons[1]=true;f.axes[9]=32767;
    auto out=run(core,sink,f);
    check(out.buttons.empty()&&out.axes.empty()&&out.hid_fields.size()==3,"profile HID targets truncated to legacy vectors");
    const auto value=[&](const UnifiedOutputFrame& result,const HidOutputSelector& key){
        for(const auto& entry:result.hid_fields)if(entry.target==key)return entry.value;
        throw std::runtime_error("profile HID field identity missing");
    };
    check(value(out,trigger)==32767&&value(out,button)==1&&value(out,other_collection)==0,
          "button-to-axis or axis-to-button field targeting failed");
    f=frame(2);f.buttons[2]=true;out=run(core,sink,f);
    check(value(out,button)==1&&value(out,trigger)==0,"shared target OR or analog neutral failed");
    f=frame(3);f.buttons[3]=true;out=run(core,sink,f);
    check(value(out,button)==0&&value(out,other_collection)==1,"collection instances conflated");
    out=run(core,sink,frame(4));
    check(value(out,button)==0&&value(out,other_collection)==0,"profile target release missing");
}
void disabled_hid_target_does_not_pollute_desktop_output() {
    const HidOutputSelector target{0,{0x01,0x33,0,0,{{0x01,0x05,0}}}};
    auto inactive=bind(2,SourceKind::Button,0,TargetKind::Axis,0);
    inactive.target.hid=target;
    inactive.enabled=false;
    auto mouse=bind(1,SourceKind::Gyro,0,TargetKind::MouseMotion,0);
    mouse.gyro=GyroConfig{};
    CoreProcessor core(BasicProfile{{},{},{mouse,inactive}});
    FakeOutput sink;
    auto out=run(core,sink,frame());
    check(out.valid && out.hid_fields.empty() && out.axes.empty() && out.buttons.empty() && out.hats.empty(),
          "disabled virtual HID target leaked into desktop output");
}
void relative_hid_target_is_a_delta() {
    const HidFieldSelector source{1,0x30,0,0,{{1,2,0}}};
    const HidOutputSelector target{0,{1,0x30,0,0,{{1,2,0}}}};
    auto b=bind(1,SourceKind::Axis,0,TargetKind::Axis,0);
    b.source.hid=source;b.target.hid=target;b.target.hid_relative=true;
    b.hid_relative_motion=HidRelativeMotionConfig{false,1,1};
    CoreProcessor c(BasicProfile{{},{},{b}});FakeOutput sink;
    auto description=std::make_shared<input::HidInputDescription>();
    description->collections.push_back({1,2,UINT16_MAX,0,1});
    input::HidInputField field;field.kind=input::HidFieldKind::Axis;field.usage_page=1;
    field.usage=0x30;field.variable=true;field.relative=true;field.logical_min=-127;
    field.logical_max=127;field.link_collection=0;description->fields.push_back(field);
    auto send=[&](std::uint64_t seq,int delta) {
        auto f=frame(seq);f.hid_description=description;
        input::HidReportFieldValue v;v.field_index=0;v.usage_page=1;v.usage=0x30;
        v.logical_min=-127;v.logical_max=127;v.logical_value=delta;v.relative=true;v.variable=true;
        f.hid_report_fields.push_back(v);return run(c,sink,f);
    };
    auto first=send(1,7);check(first.hid_fields.size()==1 && first.hid_fields[0].value==7,
        "relative HID delta missing");
    auto second=send(2,0);check(second.hid_fields.empty(),"relative HID delta repeated as state");
    auto third=send(3,-4);check(third.hid_fields.size()==1 && third.hid_fields[0].value==-4,
        "relative HID delta did not preserve sign/order");
}
}
int main() {
    try { wheel_steps(); digital(); analog_hat(); lifecycle(); replay_validation(); profile_addressed_targets(); disabled_hid_target_does_not_pollute_desktop_output(); relative_hid_target_is_a_delta();
        std::cout << "Core Basic Mapping: state, ownership, high channels, lifecycle, replay, batched timing PASS\n"; return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
