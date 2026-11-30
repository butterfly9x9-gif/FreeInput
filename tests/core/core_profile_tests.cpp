#include "core/core.h"
#include "gyro_calibration_fixture.h"
#include "output/output.h"
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace mapper;
using namespace mapper::core;
namespace {
constexpr std::uint64_t ms=1'000'000;
void check(bool ok,const char* m) { if (!ok) throw std::runtime_error(m); }
template<class F> void rejects(F f) {
    try { f(); } catch(const std::invalid_argument& e) { check(*e.what()!=0,"empty diagnostic"); return; }
    throw std::runtime_error("invalid Profile accepted");
}
struct Fake final: output::OutputAdapter {
    std::vector<UnifiedOutputFrame> frames;
    bool submit(const UnifiedOutputFrame& f) override { frames.push_back(f); return true; }
};
UnifiedOutputFrame deliver(Fake& out, UnifiedOutputFrame f) { check(output::deliver(f,out),"fake rejected frame"); return out.frames.back(); }
input::UnifiedPhysicalInputFrame frame(std::uint64_t seq,std::uint64_t time,bool held=true,std::size_t count=1) {
    input::UnifiedPhysicalInputFrame f;
    f.identity={0x1234,0x5678,1,1,5,0,input::Bus::Usb}; f.capabilities={43,10,3,true,true,0};
    f.sequence=seq; f.timestamp_ns=time; f.valid=true;
    f.buttons.assign(43,false); for (auto b:{3,4,5,7,8,42}) f.buttons[b]=held;
    f.axes.assign(10,0); f.axes[9]=20000; f.hats.assign(3,0); f.hats[2]=2;
    for (std::size_t i=0;i<count;++i) {
        input::SensorSample s; s.timestamp_ns=time-(count-1-i)*ms;
        s.source_identity=f.identity; s.source_report_sequence=seq; s.source_arrival_timestamp_ns=time;
        s.gyro={1,0,0}; f.sensor_samples.push_back(s);
    }
    f.sensor_timestamp_ns=time; return f;
}
BasicBinding button(BindingId id,std::size_t src,std::size_t target) {
    return {id,{SourceKind::Button,src},{TargetKind::Keyboard,target}};
}
BasicProfile all() {
    auto tap=button(4,3,31); tap.condition.mode=TemporalMode::Tap; tap.condition.threshold_ns=250*ms;
    auto hold=button(5,3,32); hold.condition.mode=TemporalMode::Hold; hold.condition.threshold_ns=250*ms;
    auto layer=button(6,42,33); layer.condition.layer=1; layer.condition.chord_buttons={4,5};
    auto toggle=button(7,42,34); toggle.condition.layer=2;
    BasicBinding g{8,{SourceKind::Gyro,0},{TargetKind::MouseMotion,0}};
    g.gyro=GyroConfig{{},{},0,1,1,1,100,100,100*ms}; g.condition.layer=1;
    BasicProfile p{{},{},{button(1,42,30),{2,{SourceKind::Axis,9},{TargetKind::Axis,0}},
        {3,{SourceKind::Hat,2,{},2},{TargetKind::Button,0}},tap,hold,layer,toggle,g},false,
        {{1,{SourceKind::Button,7},LayerMode::Momentary},{2,{SourceKind::Button,8},LayerMode::Toggle}}};
    p.bindings[1].processing=processing::Chain({processing::Domain::Signed,{processing::Scale{.5}}});
    return p;
}
bool event(const UnifiedOutputFrame& f,std::uint16_t code,bool pressed) {
    for (auto e:f.events) if(e.kind==EventKind::Keyboard && e.code==code && e.pressed==pressed) return true;
    return false;
}
double dx(const UnifiedOutputFrame& f) { double x{}; for(auto e:f.events) if(e.kind==EventKind::MouseMotion) x+=e.x; return x; }
void compiled_model() {
    auto p=all(); auto plan=compile_profile(p);
    check(plan.binding_index(8)==7 && !plan.binding_index(100),"compiled index");
    check(plan.requires_logical_order() && plan.configuration().bindings[1].processing->domain()==processing::Domain::Signed,"typed plan");
    p.bindings[0].enabled=false; check(plan.configuration().bindings[0].enabled,"caller mutation changed compiled snapshot");
    CoreProcessor c(plan); Fake out;
    mapper::test::calibrate_stationary(c,[](auto seq,auto time){
        auto still=frame(seq,time,false);still.sensor_samples[0].gyro={};return still;
    },1,0,10*ms,1);
    constexpr auto base=1001*ms;
    auto f=deliver(out,c.process(frame(102,base),1));
    check(event(f,30,true) && event(f,33,true) && event(f,34,true) && f.axes[0]==10000 && f.buttons[0],"combined plan");
    c.set_binding_enabled(1,false); check(plan.configuration().bindings[0].enabled,"Core instance override mutated supplied plan");
    CoreProcessor independent(plan); check(event(independent.process(frame(1,0),2),30,true),"shared plan runtime state");
    f=deliver(out,c.process(frame(103,base+10*ms,true,3),1)); check(dx(f)==1,"compiled gyro 3 batch");
    f=deliver(out,c.process(frame(104,base+20*ms,true,7),1)); check(dx(f)==1,"compiled gyro 7 batch");
    f=deliver(out,c.advance_time(base+250*ms)); check(event(f,32,true),"compiled Hold deadline");
    f=deliver(out,c.process(frame(105,base+260*ms,false),1)); check(event(f,32,false) && !event(f,31,true),"compiled no Tap after Hold");
    deliver(out,c.process(frame(106,base+300*ms),1));
    f=deliver(out,c.process(frame(107,base+350*ms,false),1));
    check(event(f,31,true) && event(f,31,false),"compiled Tap ordered click");
}
void validation() {
    auto p=all(); CoreProcessor c(compile_profile(p)); Fake out;
    mapper::test::calibrate_stationary(c,[](auto seq,auto time){
        auto still=frame(seq,time,false);still.sensor_samples[0].gyro={};return still;
    },1,0,10*ms,1);
    constexpr auto base=1001*ms;
    deliver(out,c.process(frame(102,base),1));
    const auto fail=[&](BasicProfile bad) {
        const auto before=out.frames.size(); const auto deadline=c.next_deadline();
        rejects([&]{ deliver(out,c.replace_profile(std::move(bad))); });
        check(out.frames.size()==before && c.next_deadline()==deadline && c.input_state().sources().size()==1,
              "failed profile altered active output/state/deadline");
    };
    auto bad=p; bad.bindings[1].id=1; fail(bad);
    bad=p; bad.bindings[0].target.kind=TargetKind::Axis; fail(bad);
    bad=p; bad.bindings[0].source.kind=static_cast<SourceKind>(255); fail(bad);
    bad=p; bad.bindings[0].target.kind=static_cast<TargetKind>(255); fail(bad);
    bad=p; bad.bindings[0].processing=processing::Chain({processing::Domain::Signed,{processing::Scale{1}}}); fail(bad);
    rejects([&]{ auto candidate=p; candidate.bindings[1].processing=processing::Chain({processing::Domain::Signed,
        {processing::Curve{std::numeric_limits<double>::infinity()}}}); c.replace_profile(candidate); });
    bad=p; bad.bindings[7].gyro->horizontal_counts_per_radian=std::numeric_limits<double>::quiet_NaN(); fail(bad);
    bad=p; bad.bindings[7].gyro->vertical_axis=3; fail(bad);
    bad=p; bad.bindings[3].condition.threshold_ns=0; fail(bad);
    bad=p; bad.bindings[3].target.kind=TargetKind::Button; fail(bad);
    bad=p; bad.bindings[5].condition.layer=99; fail(bad);
    bad=p; bad.bindings[5].condition.chord_buttons={4,4}; fail(bad);
    bad=p; bad.layers[1].layer=1; fail(bad);
    bad=p; bad.bindings[0].source.identity=frame(1,0).identity;
    bad.bindings[0].source.device=SourceKey{*bad.bindings[0].source.identity,1};
    bad.bindings[0].source.identity->product_id++; fail(bad);
    // vector rejects this unmaterializable extent with length_error before
    // attempting a huge allocation. The installed Core must remain untouched.
    auto huge=p; huge.bindings[1].target.channel=std::numeric_limits<std::size_t>::max()-2;
    auto compiled=compile_profile(huge);
    const auto before=out.frames.size();
    bool failed=false;
    try { deliver(out,c.replace_profile(std::move(compiled))); }
    catch(const std::length_error& e) { failed=*e.what()!=0; }
    check(failed && out.frames.size()==before && c.next_deadline()==base+250*ms,
          "candidate materialization failure committed partial state");
    auto f=deliver(out,c.process(frame(103,base+5*ms),1)); check(dx(f)==0 && f.axes[0]==10000,"invalid candidate altered Gyro");
    f=deliver(out,c.process(frame(104,base+10*ms),1)); check(dx(f)==1,"failed compilation cleared fractional history");
    check(c.next_deadline()==base+250*ms,"failed compile cleared temporal cycle");
}
void replacement() {
    auto p=all(); CoreProcessor c(p); Fake out;
    mapper::test::calibrate_stationary(c,[](auto seq,auto time){
        auto still=frame(seq,time,false);still.sensor_samples[0].gyro={};return still;
    },1,0,10*ms,1);
    constexpr auto base=1001*ms;
    deliver(out,c.process(frame(102,base),1)); deliver(out,c.process(frame(103,base+5*ms),1)); // .5 residual
    auto next=all(); next.bindings[0].target.channel=40;
    next.bindings[1].target.channel=2; next.bindings[1].processing=processing::Chain({processing::Domain::Signed,{processing::Scale{.25}}});
    auto f=deliver(out,c.replace_profile(compile_profile(next)));
    check(event(f,30,false) && event(f,40,true),"old/new digital contributions");
    check(!event(f,34,false) && !event(f,34,true) && !event(f,33,false),
          "unchanged layer and toggle state survives unrelated Profile edits");
    check(f.axes[0]==0 && f.axes[2]==5000 && f.buttons[0],"analog removal / held input not reevaluated");
    check(dx(f)==0 && c.next_deadline()==base+250*ms,
          "replacement replayed sensor or lost unchanged press-cycle deadline");
    check(c.input_state().find({frame(1,0).identity,1})->current.sequence==103,"snapshot sequence lost");
    f=deliver(out,c.process(frame(104,base+6*ms),1)); check(dx(f)==0 && !event(f,34,true),"synthetic toggle edge / Gyro baseline");
    f=deliver(out,c.process(frame(105,base+11*ms),1)); check(dx(f)==1,"unchanged Gyro residual lost on unrelated Profile edit");
    f=deliver(out,c.process(frame(106,base+16*ms),1)); check(dx(f)==0,"retained residual duplicated motion");
    deliver(out,c.advance_time(base+250*ms)); check(!c.next_deadline(),"stale deadline fired");
    deliver(out,c.process(frame(107,base+260*ms,false),1)); deliver(out,c.process(frame(108,base+300*ms),1));
    check(c.next_deadline()==base+550*ms,"fresh timed cycle not armed");
    // Old and new binding contributions share a target: do not generate release/repress.
    auto shared=next; shared.bindings[0].id=100;
    f=deliver(out,c.replace_profile(shared)); check(!event(f,40,false) && !event(f,40,true),"ownership spurious transition");
    f=deliver(out,c.replace_profile(BasicProfile{})); check(event(f,40,false) && f.axes[2]==0,"empty profile cleanup");
    check(!c.next_deadline() && c.input_state().sources().size()==1,"cleanup cleared physical identity");
}
void unrelated_edit_retains_axis_motion() {
    BasicProfile profile;
    profile.bindings.push_back(button(1,42,30));
    BasicBinding motion{2,{SourceKind::Axis,9},{TargetKind::MouseMotion,0}};
    motion.axis_motion=AxisMotionConfig{false,1,100,100*ms};
    profile.bindings.push_back(motion);
    CoreProcessor core(profile);Fake out;
    constexpr auto base=1'000'000'000ull;
    deliver(out,core.process(frame(1,base)));
    auto f=deliver(out,core.process(frame(2,base+10*ms)));
    check(dx(f)==0,"first axis motion step should retain fractional history");
    auto edited=profile;edited.bindings[0].target.channel=31;
    f=deliver(out,core.replace_profile(edited));
    check(dx(f)==0,"unrelated Profile edit emitted axis motion");
    f=deliver(out,core.process(frame(3,base+20*ms)));
    check(dx(f)==1,"unrelated Profile edit cleared axis motion history");
}
void selectors_and_replay() {
    auto p=all(); p.bindings[0].source.identity=frame(1,0).identity; // logical: both matching instances
    auto exact=button(99,42,50); exact.source.device=SourceKey{*p.bindings[0].source.identity,2}; p.bindings.push_back(exact);
    const auto plan=compile_profile(p); CoreProcessor a(plan),b(plan); Fake fa,fb;
    const auto compare=[&](UnifiedOutputFrame x,UnifiedOutputFrame y) {
        deliver(fa,x); deliver(fb,y);
        check(x.axes==y.axes && x.buttons==y.buttons && x.events.size()==y.events.size(),"replay state");
        for(std::size_t i=0;i<x.events.size();++i) check(x.events[i].code==y.events[i].code &&
            x.events[i].kind==y.events[i].kind && x.events[i].pressed==y.events[i].pressed &&
            x.events[i].x==y.events[i].x && x.events[i].y==y.events[i].y,"replay events");
    };
    compare(a.process(frame(1,0),1),b.process(frame(1,0),1));
    auto other=a.process(frame(1,0),2); auto other2=b.process(frame(1,0),2);
    check(event(other,50,true) && !event(other,30,true),"instance selector / shared target"); compare(other,other2);
    compare(a.replace_profile(plan),b.replace_profile(plan));
    auto one=a.process(frame(2,5*ms,false),1); auto one2=b.process(frame(2,5*ms,false),1);
    check(!event(one,30,false) && !event(one,50,false),"same-model instance ownership"); compare(one,one2);
    compare(a.process(frame(2,10*ms,true,3),2),b.process(frame(2,10*ms,true,3),2));
    compare(a.disconnect({frame(1,0).identity,2}),b.disconnect({frame(1,0).identity,2}));
    compare(a.reset(),b.reset()); compare(a.shutdown(),b.shutdown());
    check(plan.configuration().bindings[0].enabled,"runtime state leaked to plan");
}
}
int main() {
    try { compiled_model(); validation(); replacement(); unrelated_edit_retains_axis_motion(); selectors_and_replay();
        std::cout << "Core Profile / Compiled Plan PASS: formal API, candidate validation and atomic state switch\n"; return 0;
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
