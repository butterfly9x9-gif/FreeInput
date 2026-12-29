#include "core/core.h"
#include "gyro_calibration_fixture.h"
#include "output/output.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
using namespace mapper;
using namespace mapper::core;
namespace {
constexpr std::uint64_t ms = 1'000'000;
void check(bool v, const char* m) { if (!v) throw std::runtime_error(m); }
template<class F> void rejects(F f) { try { f(); } catch (const std::exception&) { return; } throw std::runtime_error("expected rejection"); }
struct Fake final : output::OutputAdapter {
    std::vector<UnifiedOutputFrame> frames;
    bool submit(const UnifiedOutputFrame& f) override { frames.push_back(f); return true; }
};
struct Rig {
    CoreProcessor core;
    Fake sink;
    explicit Rig(BasicProfile p) : core(std::move(p)) {}
    UnifiedOutputFrame run(input::UnifiedPhysicalInputFrame f, std::uint64_t instance = 1) {
        // These cases verify the original motion/time contract. Give each live
        // source a real stationary calibration before its first motion frame.
        // A separate test suite exercises raw startup motion and calibration retries.
        constexpr std::uint64_t offset=12'000'000'000;
        constexpr std::uint64_t sequence_offset=10'000;
        const auto first_host=f.sensor_samples.front().timestamp_ns+offset;
        const auto first_measurement=f.sensor_samples.front().measurement_time;
        if(core.input_state().sources().empty() ||
           !core.input_state().sources().contains(SourceKey{f.identity,instance})) {
            test::calibrate_stationary(core,[&](std::uint64_t sequence,std::uint64_t host) {
                auto quiet=f;
                quiet.sequence=sequence;
                quiet.timestamp_ns=host;
                quiet.buttons.assign(quiet.buttons.size(),false);
                quiet.sensor_samples.resize(1);
                auto& sample=quiet.sensor_samples.front();
                sample.gyro={0,0,0};
                sample.timestamp_ns=host;
                sample.source_arrival_timestamp_ns=host;
                sample.source_report_sequence=sequence;
                if(first_measurement)
                    sample.measurement_time=input::SensorMeasurementTime{
                        first_measurement->timestamp_ns+offset-(first_host-host),
                        first_measurement->segment};
                quiet.sensor_timestamp_ns=host;
                return quiet;
            },1,first_host-10'001'000'000,10'000'000,instance,true);
        }
        f.sequence+=sequence_offset;
        f.timestamp_ns+=offset;
        f.sensor_timestamp_ns+=offset;
        for(auto& sample:f.sensor_samples) {
            sample.timestamp_ns+=offset;
            sample.source_arrival_timestamp_ns+=offset;
            sample.source_report_sequence=f.sequence;
            if(sample.measurement_time)sample.measurement_time->timestamp_ns+=offset;
        }
        auto out = core.process(f,instance); check(output::deliver(out,sink),"fake submit");
        check(sink.frames.back().sequence == f.sequence && sink.frames.back().source_timestamp_ns == f.timestamp_ns,"provenance");
        return out;
    }
};
BasicBinding gyro(BindingId id=1) {
    BasicBinding b{id,{SourceKind::Gyro,0},{TargetKind::MouseMotion,0}};
    b.gyro = GyroConfig{{},{},0,1,1,1,100,100,100*ms}; return b;
}
BasicProfile profile() { return {{},{},{gyro()}}; }
input::UnifiedPhysicalInputFrame frame(std::uint64_t seq, std::initializer_list<std::uint64_t> times,
                                     float x=1, float y=2, float z=3, bool held=false) {
    input::UnifiedPhysicalInputFrame f;
    f.identity = {0x1234,0x5678,1,1,5,0,input::Bus::Usb}; f.capabilities = {43,10,3,true,true,0};
    f.valid = true; f.sequence = seq; f.timestamp_ns = *std::max_element(times.begin(),times.end());
    f.buttons.assign(43,false); f.buttons[7]=held; f.buttons[42]=held;
    f.axes.assign(10,0); f.hats.assign(3,0);
    for (auto time : times) {
        input::SensorSample s; s.timestamp_ns=time; s.source_identity=f.identity;
        s.source_report_sequence=seq; s.source_arrival_timestamp_ns=f.timestamp_ns; s.gyro={x,y,z};
        f.sensor_samples.push_back(s);
    }
    f.sensor_timestamp_ns=f.sensor_samples.back().timestamp_ns; return f;
}
std::pair<double,double> motion(const UnifiedOutputFrame& f) {
    double x{},y{}; for (auto e:f.events) if(e.kind==EventKind::MouseMotion) { x+=e.x; y+=e.y; }
    return {x,y};
}
void expected(const UnifiedOutputFrame& f,double x,double y) {
    const auto actual=motion(f);
    if(actual!=std::pair{x,y})
        throw std::runtime_error("exact motion mismatch sequence="+std::to_string(f.sequence)+
            " expected="+std::to_string(x)+","+std::to_string(y)+
            " actual="+std::to_string(actual.first)+","+std::to_string(actual.second));
}
void joystick_source_composition() {
    BasicProfile p;
    auto g=gyro(3);g.target={TargetKind::Axis,0};
    g.gyro->joystick_mapping=gyro_motion::JoystickMapping{.2,1.2,0,1};
    g.gyro->joystick_y_target={TargetKind::Axis,1};
    p.bindings={{1,{SourceKind::Axis,0},{TargetKind::Axis,0}},
                {2,{SourceKind::Axis,1},{TargetKind::Axis,1}},g};
    const auto compiled=compile_profile(p);
    OutputComposition composer;
    const SourceKey physical{{0x1234,0x5678,1,1,5,0,input::Bus::Usb},1};
    const std::vector<MappingContribution> both{
        {physical,1,p.bindings[0].target,16384,0},
        {physical,2,p.bindings[1].target,0,0},
        {physical,3,g.target,6554,0},
        {physical,3,g.gyro->joystick_y_target,0,0}};
    const auto combined=composer.compose(compiled.configuration(),both,1,1);
    check(combined.axes[0]==22938 && combined.axes[1]==0,"physical and Gyro contributions sum");
    auto reversed=both;std::reverse(reversed.begin(),reversed.end());
    check(composer.compose(compiled.configuration(),reversed,2,2).axes==combined.axes,"stick sum independent of binding execution order");
    auto physical_only=both;physical_only[2].value=0;
    check(composer.compose(compiled.configuration(),physical_only,3,3).axes[0]==16384,"Gyro center retains physical stick");
    auto gyro_only=both;gyro_only[0].value=0;
    check(composer.compose(compiled.configuration(),gyro_only,4,4).axes[0]==6554,"physical center retains Gyro stick");
    auto diagonal=both;diagonal[1].value=32767;diagonal[3].value=32767;
    const auto limited=composer.compose(compiled.configuration(),diagonal,5,5);
    check(std::hypot(double(limited.axes[0]),double(limited.axes[1]))<=32768.0,
          "combined stick saturates radially");
    auto invalid=p;invalid.bindings[2].gyro->joystick_y_target={TargetKind::Axis,0};
    rejects([&]{CoreProcessor core(invalid);});
    // Official virtual controllers use field identities rather than numbered
    // axes; the same composition must happen before the platform adapter.
    auto hid=p;
    for(auto& binding:hid.bindings) {
        binding.target.hid=HidOutputSelector{0,{1,0x33,0,0,{{1,5,0},{1,0,1}}}};
        if(binding.id==2)binding.target.hid->field.usage=0x34;
    }
    hid.bindings[2].gyro->joystick_y_target.hid=hid.bindings[1].target.hid;
    OutputComposition hid_composer;
    auto addressed=both;
    addressed[0].target=hid.bindings[0].target;
    addressed[1].target=hid.bindings[1].target;
    addressed[2].target=hid.bindings[0].target;
    addressed[3].target=hid.bindings[1].target;
    const auto hid_frame=hid_composer.compose(compile_profile(hid).configuration(),addressed,1,1);
    check(hid_frame.hid_fields.size()==2 && hid_frame.hid_fields[0].value==22938 &&
          hid_frame.hid_fields[1].value==0,"profile-addressed stick sums before SDK conversion");
    Rig rig(p);auto idle=frame(1,{0},0,0,0);idle.axes[0]=16384;
    check(rig.run(idle).axes[0]==16384,"uncalibrated Gyro does not gate physical stick");
    auto moving=frame(2,{10*ms},1,0,0);moving.axes[0]=16384;
    check(rig.run(moving).axes[0]>16384,"formal Core composes physical stick and calibrated Gyro");
    moving=frame(3,{20*ms},0,0,0);moving.axes[0]=16384;
    check(rig.run(moving).axes[0]==16384,"Gyro stop does not recenter physical stick");
    moving=frame(4,{30*ms},1,0,0);moving.axes[0]=0;
    check(rig.run(moving).axes[0]>0,"physical stick center retains calibrated Gyro contribution");
    rig.core.set_binding_enabled(3,false);
    moving=frame(5,{40*ms},1,0,0);moving.axes[0]=16384;
    check(rig.run(moving).axes[0]==16384,"disabling Gyro clears only its contribution");
    const auto key=rig.core.input_state().sources().begin()->first;
    check(rig.core.disconnect(key).axes[0]==0,"physical disconnect clears all source contributions");
}
void target_policy_without_gyro() {
    BasicProfile profile;
    profile.axis_compositions.push_back({{TargetKind::Axis,0},{TargetKind::Axis,1}});
    profile.bindings={{1,{SourceKind::Axis,0},{TargetKind::Axis,0}},
                      {2,{SourceKind::Axis,1},{TargetKind::Axis,1}}};
    const auto plan=compile_profile(profile);
    check(plan.configuration().axis_compositions.size()==1,"explicit target policy compiled without Gyro");
    OutputComposition composer;
    const SourceKey a{{0x1111,1,1,1,5,0,input::Bus::Usb},1};
    const SourceKey b{{0x2222,2,1,1,5,0,input::Bus::Usb},2};
    std::vector<MappingContribution> values{{a,1,profile.bindings[0].target,16384,0},
        {b,1,profile.bindings[0].target,8192,0},
        {a,2,profile.bindings[1].target,0,0}};
    auto out=composer.compose(plan.configuration(),values,1,1);
    check(out.axes[0]==24576 && out.axes[1]==0,"non-Gyro sources compose by target policy");
    values[1].value=0;
    out=composer.compose(plan.configuration(),values,2,2);
    check(out.axes[0]==16384,"one source zero leaves other source intact");
    values.erase(values.begin());
    out=composer.compose(plan.configuration(),values,3,3);
    check(out.axes[0]==0,"source removal releases only its contribution");
    auto invalid=profile;invalid.axis_compositions[0].y=invalid.axis_compositions[0].x;
    rejects([&]{(void)compile_profile(invalid);});
}
void target_mapping(){
    // The DSE test presets reverse the horizontal sign for both destinations.
    // Exercise the real Core output so the sign cannot merely parse correctly.
    auto reversed_mouse=profile();
    reversed_mouse.bindings[0].gyro->horizontal_sign=-1;
    Rig left_mouse(reversed_mouse);
    left_mouse.run(frame(1,{0},1,0,0));
    check(motion(left_mouse.run(frame(2,{10*ms},1,0,0))).first<0,
          "reversed DSE mouse direction follows horizontal sign");
    Rig right_mouse(reversed_mouse);
    right_mouse.run(frame(1,{0},-1,0,0));
    check(motion(right_mouse.run(frame(2,{10*ms},-1,0,0))).first>0,
          "opposite DSE mouse direction follows horizontal sign");
    auto reversed_stick=reversed_mouse;
    reversed_stick.bindings[0].target={TargetKind::Axis,0};
    reversed_stick.bindings[0].gyro->joystick_mapping=gyro_motion::JoystickMapping{.2,1.2,.1,.9};
    reversed_stick.bindings[0].gyro->joystick_y_target={TargetKind::Axis,1};
    Rig left_stick(reversed_stick);
    left_stick.run(frame(1,{0},1,0,0));
    check(left_stick.run(frame(2,{10*ms},1,0,0)).axes[0]<0,
          "reversed DSE joystick direction follows horizontal sign");
    Rig right_stick(reversed_stick);
    right_stick.run(frame(1,{0},-1,0,0));
    check(right_stick.run(frame(2,{10*ms},-1,0,0)).axes[0]>0,
          "opposite DSE joystick direction follows horizontal sign");
    auto p=profile();auto& c=*p.bindings[0].gyro;
    c.shaping.reduction_end_rad_s=2;c.mouse_mapping=gyro_motion::MouseMapping{2*std::numbers::pi*100,2};
    Rig mouse(p);expected(mouse.run(frame(1,{0},1,0,0)),0,0);
    // Raw 1 rad/s is shaped to .5 rad/s, then Natural 2x gives 1 count in 10 ms.
    expected(mouse.run(frame(2,{10*ms},1,0,0)),1,0);
    expected(mouse.run(frame(3,{20*ms},1,0,0)),1,0);
    auto joystick=profile();auto& b=joystick.bindings[0];b.target={TargetKind::Axis,0};
    b.gyro->joystick_mapping=gyro_motion::JoystickMapping{.2,1.2,.1,.9};
    b.gyro->joystick_y_target={TargetKind::Axis,1};
    Rig stick(joystick);stick.run(frame(1,{0},1,0,0));
    const auto moved=stick.run(frame(2,{10*ms},1,0,0));
    check(moved.axes.size()>=2&&moved.axes[0]>0&&moved.axes[1]==0,"Simple Gyro joystick radial output");
    const auto held=stick.core.advance_time(12'000'000'000+20*ms);
    check(held.axes[0]==moved.axes[0],"joystick held state survives timer publication");
    const auto centered=stick.run(frame(3,{30*ms},0,0,0));
    check(centered.axes[0]==0&&centered.axes[1]==0,"zero gyro recenters joystick");
    stick.run(frame(4,{40*ms},1,0,0));
    const auto released=stick.core.disconnect(stick.core.input_state().sources().begin()->first);
    check(released.axes[0]==0&&released.axes[1]==0,"disconnect releases Simple Gyro stick");
    for(unsigned hz:{250u,500u,1000u}){
        auto rate_profile=profile();auto& m=*rate_profile.bindings[0].gyro;
        m.shaping.reduction_end_rad_s=2;m.mouse_mapping=gyro_motion::MouseMapping{2*std::numbers::pi*100,2};
        Rig rate_run(rate_profile);double total{};
        for(unsigned i=0;i<=hz;++i){
            const auto [x,y]=motion(rate_run.run(frame(i+1,{std::uint64_t(i)*1'000'000'000/hz},1,0,0)));
            total+=x;check(y==0,"no cross-axis motion");
        }
        check(std::abs(total-100)<=1,"shaped physical motion approximately sample-rate invariant");
    }
}
void integration() {
    Rig r(profile()); expected(r.run(frame(1,{0})),0,0);
    expected(r.run(frame(2,{10*ms})),1,2);
    expected(r.run(frame(3,{30*ms})),2,4); // not fixed frequency
    expected(r.run(frame(4,{40*ms},-1,-2)), -1,-2);
    auto quiet=r.run(frame(5,{50*ms},0,0)); check(quiet.events.empty(),"stationary event");
    check(r.core.advance_time(12'000'000'000+60*ms).events.empty(),"timer replayed sensors");
    auto p=profile(); p.bindings[0].gyro=GyroConfig{{},{},2,0,-1,1,50,200,100*ms};
    Rig transformed(p); transformed.run(frame(1,{0}));
    expected(transformed.run(frame(2,{20*ms})), -3,4);
    auto invalid=p; invalid.bindings[0].gyro->horizontal_axis=3;
    rejects([&]{ transformed.core.replace_profile(invalid); });
    expected(transformed.run(frame(3,{40*ms})), -3,4); // atomic validation
    for (double bad : {std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN(),-1.0}) {
        invalid=p; invalid.bindings[0].gyro->horizontal_counts_per_radian=bad;
        rejects([&]{ CoreProcessor c(invalid); });
    }
    invalid=p; invalid.bindings[0].gyro->vertical_sign=0; rejects([&]{ CoreProcessor c(invalid); });
    invalid=p; invalid.bindings[0].gyro->max_gap_ns=0; rejects([&]{ CoreProcessor c(invalid); });
}
void batch_precision() {
    Rig singles(profile()), batches(profile()); double sx{},sy{},bx{},by{};
    for(std::uint64_t i=0;i<11;++i) { auto [x,y]=motion(singles.run(frame(i+1,{i*ms},2,3))); sx+=x; sy+=y; }
    for(auto f : {frame(1,{0},2,3),frame(2,{ms,2*ms,3*ms},2,3),
                  frame(3,{4*ms,5*ms,6*ms,7*ms,8*ms,9*ms,10*ms},2,3)}) {
        auto [x,y]=motion(batches.run(f)); bx+=x; by+=y;
    }
    check(sx==bx && sy==by && sx==2 && sy==3,"1/3/7 batch equivalence and fractional accumulation");
    auto f=batches.core.input_state().sources().begin()->second.current;
    check(f.sensor_samples.size()==7 && f.sensor_samples[0].timestamp_ns==12'000'000'000+4*ms,"batch retained");
    Rig variable(profile()); auto first=frame(1,{0,10*ms,30*ms},0,0);
    first.sensor_samples[1].gyro={1,0,0}; first.sensor_samples[2].gyro={2,0,0};
    expected(variable.run(first),5,0); // 1*.01*100 + 2*.02*100
    auto reversed=frame(2,{40*ms,35*ms}); rejects([&]{ variable.run(reversed); });
    expected(variable.run(frame(2,{40*ms},1,0)),1,0); // rejection didn't mutate history
}
void anomalies() {
    Rig r(profile()); r.run(frame(1,{10*ms}));
    expected(r.run(frame(2,{10*ms})),0,0); // duplicate
    auto backward=frame(3,{5*ms}); backward.timestamp_ns=20*ms;
    backward.sensor_samples[0].source_arrival_timestamp_ns=20*ms;
    expected(r.run(backward),0,0);
    expected(r.run(frame(4,{30*ms})),2,4); // retained 10ms high water
    expected(r.run(frame(5,{500*ms})),0,0); // large gap rebases
    expected(r.run(frame(6,{510*ms})),1,2);
    expected(r.run(frame(7,{520*ms},std::numeric_limits<float>::quiet_NaN())),0,0);
    expected(r.run(frame(8,{530*ms})),0,0); // first valid after invalid
    expected(r.run(frame(9,{540*ms})),1,2);
    expected(r.run(frame(10,{550*ms},std::numeric_limits<float>::infinity())),0,0);
    auto huge=profile(); huge.bindings[0].gyro->horizontal_counts_per_radian=1e308;
    Rig overflow(huge); overflow.run(frame(1,{0})); expected(overflow.run(frame(2,{ms},100,0)),0,0);
}
void activation_lifecycle() {
    auto p=profile(); p.layers={{1,{SourceKind::Button,7},LayerMode::Momentary}}; p.bindings[0].condition.layer=1;
    p.bindings.push_back({2,{SourceKind::Button,42},{TargetKind::Keyboard,12}});
    Rig r(p); auto on=r.run(frame(1,{0,ms,2*ms},5,0,0,true)); expected(on,1,0);
    check(on.events.size()==2 && on.events[0].pressed,"batch repeated digital edges");
    auto off=r.run(frame(2,{3*ms},5,0)); expected(off,0,0); check(off.events.size()==1 && !off.events[0].pressed,"release");
    expected(r.run(frame(3,{90*ms},5,0,0,true)),0,0); // re-enable baseline
    expected(r.run(frame(4,{100*ms},5,0,0,true)),5,0);
    r.core.set_binding_enabled(1,false); r.run(frame(5,{110*ms},5,0,0,true));
    r.core.set_binding_enabled(1,true); expected(r.run(frame(6,{120*ms},5,0,0,true)),0,0);
    expected(r.run(frame(7,{130*ms},5,0,0,true)),5,0);
    auto key=r.core.input_state().sources().begin()->first;
    auto release=r.core.disconnect(key); check(!release.events.empty() && !release.events[0].pressed,"disconnect releases digital");
    expected(r.run(frame(1,{140*ms},5,0,0,true)),0,0);
    r.core.reset(); expected(r.run(frame(1,{150*ms},5,0,0,true)),0,0);
    r.core.replace_profile(p); expected(r.run(frame(2,{160*ms},5,0,0,true)),5,0);
    auto shut=r.core.shutdown(); check(!shut.events.empty() && !shut.events[0].pressed,"shutdown release");
    rejects([&]{ r.run(frame(2,{170*ms})); });
    r.core.reset(); expected(r.run(frame(1,{170*ms},5,0,0,true)),0,0);
    // Toggle only once for 7 sensor samples, and doesn't clear ordinary ownership.
    p.layers[0].mode=LayerMode::Toggle; Rig toggle(p);
    expected(toggle.run(frame(1,{0,ms,2*ms,3*ms,4*ms,5*ms,6*ms},10,0,0,true)),6,0);
    expected(toggle.run(frame(2,{7*ms},10,0,0,true)),1,0);
    toggle.run(frame(3,{8*ms},10,0)); expected(toggle.run(frame(4,{9*ms},10,0,0,true)),0,0);
    // Same-source held condition without a Gyro-specific button API.
    auto chord=profile(); chord.bindings[0].condition.chord_buttons={7}; Rig c(chord);
    c.run(frame(1,{0},1,0)); expected(c.run(frame(2,{ms},1,0,0,true)),0,0);
    expected(c.run(frame(3,{11*ms},1,0,0,true)),1,0);
}
void isolation_and_composition() {
    Rig r(profile()); r.run(frame(1,{0},1,0),1); r.run(frame(1,{20*ms},1,0),2);
    expected(r.run(frame(2,{10*ms},1,0),1),1,0);
    expected(r.run(frame(2,{30*ms},1,0),2),1,0);
    // residual owned by binding + logical instance, never shared.
    Rig residual(profile()); residual.run(frame(1,{0},1,0),1); residual.run(frame(1,{0},1,0),2);
    expected(residual.run(frame(2,{5*ms},1,0),1),0,0);
    expected(residual.run(frame(2,{5*ms},1,0),2),0,0);
    expected(residual.run(frame(3,{10*ms},1,0),1),1,0);
    auto p=profile(); auto second=gyro(2); second.gyro->horizontal_counts_per_radian=200; p.bindings.push_back(second);
    Rig combined(p); combined.run(frame(1,{0},1,0)); expected(combined.run(frame(2,{10*ms},1,0)),3,0);
    // Sensor provenance within a composed logical source has independent clocks.
    Rig composition(profile()); auto a=frame(1,{0},1,0); composition.run(a);
    auto b=frame(2,{10*ms},1,0); b.sensor_samples[0].source_identity.product_id++;
    expected(composition.run(b),0,0);
    expected(composition.run(frame(3,{20*ms},1,0)),2,0);
}
void replay() {
    Rig a(profile()),b(profile());
    for (auto f : {frame(1,{0},1,0),frame(2,{ms,2*ms,3*ms},1,0),frame(3,{9*ms,10*ms},1,0),frame(4,{20*ms},-1,0)}) {
        auto x=a.run(f),y=b.run(f); check(x.events.size()==y.events.size(),"replay count");
        for(std::size_t i=0;i<x.events.size();++i) check(x.events[i].x==y.events[i].x && x.events[i].y==y.events[i].y,"replay values");
    }
}
void residual_cleanup() {
    Rig r(profile()); r.run(frame(1,{0},1,0)); expected(r.run(frame(2,{5*ms},1,0)),0,0);
    r.core.set_binding_enabled(1,false); r.core.set_binding_enabled(1,true);
    expected(r.run(frame(3,{6*ms},1,0)),0,0);
    expected(r.run(frame(4,{11*ms},1,0)),0,0); // old .5 wasn't inherited
    expected(r.run(frame(5,{16*ms},1,0)),1,0);
    expected(r.run(frame(6,{21*ms},-1,0)),0,0);
    expected(r.run(frame(7,{26*ms},-1,0)),-1,0);
    auto key=r.core.input_state().sources().begin()->first;
    r.run(frame(8,{31*ms},1,0)); r.core.disconnect(key);
    expected(r.run(frame(1,{32*ms},1,0)),0,0);
    expected(r.run(frame(2,{37*ms},1,0)),0,0);
    r.core.reset(); expected(r.run(frame(1,{38*ms},1,0)),0,0);
    expected(r.run(frame(2,{43*ms},1,0)),0,0);
    r.core.replace_profile(profile()); expected(r.run(frame(3,{44*ms},1,0)),0,0);
    expected(r.run(frame(4,{49*ms},1,0)),1,0);
    auto zero=profile(); zero.bindings[0].gyro->horizontal_counts_per_radian=0;
    zero.bindings[0].gyro->vertical_counts_per_radian=0;
    Rig z(zero); z.run(frame(1,{0})); check(z.run(frame(2,{10*ms})).events.empty(),"zero sensitivity");
    // Per-binding fractions don't combine prematurely before quantization.
    auto two=profile(); two.bindings.push_back(gyro(2)); Rig owned(two);
    owned.run(frame(1,{0},1,0)); expected(owned.run(frame(2,{5*ms},1,0)),0,0);
    owned.core.set_binding_enabled(1,false);
    expected(owned.run(frame(3,{10*ms},1,0)),1,0); // only second retained .5
}
}
// Host provenance and measurement clocks deliberately occupy different domains.
void measurement_clock_cases() {
    auto measured=[](unsigned seq,std::uint64_t host,std::uint64_t time,std::uint64_t segment=1){
        auto f=frame(seq,{host},1,0);auto& s=f.sensor_samples[0];
        s.timing=input::SensorTiming::DeviceClockAnchored;s.measurement_time=input::SensorMeasurementTime{time,segment};return f;
    };
    Rig r(profile());expected(r.run(measured(1,100*ms,0)),0,0);
    expected(r.run(measured(2,101*ms,10*ms)),1,0);
    expected(r.run(measured(3,101*ms,20*ms)),1,0); // equal host stamp, genuine advancing device time
    auto duplicate=measured(4,102*ms,20*ms);duplicate.sensor_samples[0].gyro={100,0,0};
    expected(r.run(duplicate),0,0);expected(r.run(measured(5,103*ms,30*ms)),1,0);
    expected(r.run(measured(6,104*ms,0,2)),0,0); // new segment never integrates old clock
    expected(r.run(measured(7,105*ms,5*ms,2)),0,0); // residual .5
    expected(r.run(measured(8,106*ms,0,3)),0,0); // residual cleared
    expected(r.run(measured(9,107*ms,5*ms,3)),0,0);
    expected(r.run(measured(10,108*ms,10*ms,3)),1,0);
    expected(r.run(measured(11,109*ms,200*ms,3)),0,0); // max gap uses measurement interval
    expected(r.run(measured(12,110*ms,210*ms,3)),1,0);
    expected(r.run(measured(13,111*ms,205*ms,3)),0,0); // backwards retains high water
    expected(r.run(measured(14,112*ms,220*ms,3)),1,0);
    expected(r.run(frame(15,{113*ms},1,0)),0,0); // switching to legacy host domain reinitializes
    expected(r.run(frame(16,{123*ms},1,0)),1,0);
    expected(r.run(measured(17,124*ms,230*ms,3)),0,0); // switching back also reinitializes
    expected(r.run(measured(18,125*ms,240*ms,3)),1,0);
    auto batch=frame(1,{100*ms,100*ms,100*ms},10,0);
    for(unsigned i=0;i<3;++i){batch.sensor_samples[i].timing=input::SensorTiming::DeviceClockAnchored;batch.sensor_samples[i].measurement_time=input::SensorMeasurementTime{i*ms,1};}
    Rig batched(profile());expected(batched.run(batch),2,0);
    auto invalid=measured(1,100*ms,0,0);rejects([&]{Rig bad(profile());bad.run(invalid);});
    invalid=measured(1,100*ms,0);invalid.sensor_samples[0].timing=input::SensorTiming::Unspecified;
    rejects([&]{Rig bad(profile());bad.run(invalid);});
    invalid.sensor_samples[0].timing=static_cast<input::SensorTiming>(255);
    rejects([&]{Rig bad(profile());bad.run(invalid);});
    Rig independent(profile());independent.run(measured(1,100*ms,0),1);independent.run(measured(1,101*ms,900*ms),2);
    expected(independent.run(measured(2,102*ms,10*ms),1),1,0);
    expected(independent.run(measured(2,103*ms,910*ms),2),1,0);
    independent.core.reset();expected(independent.run(measured(1,104*ms,920*ms),2),0,0);
    r.core.set_binding_enabled(1,false);expected(r.run(measured(19,126*ms,250*ms,3)),0,0);
    r.core.set_binding_enabled(1,true);expected(r.run(measured(20,127*ms,260*ms,3)),0,0);
    expected(r.run(measured(21,128*ms,270*ms,3)),1,0);
    r.core.replace_profile(profile());expected(r.run(measured(22,129*ms,280*ms,3)),1,0);
    auto key=r.core.input_state().sources().begin()->first;r.core.disconnect(key);
    expected(r.run(measured(1,130*ms,290*ms,3)),0,0);
    auto estimated=[&](unsigned seq,std::uint64_t host,std::uint64_t claimed){
        auto f=measured(seq,host,claimed);
        f.sensor_samples[0].timing=input::SensorTiming::ArrivalEstimated;
        return f;
    };
    Rig e(profile()),different_sideband(profile());
    for(unsigned seq=1;seq<=4;++seq) {
        const auto host=(90+10*seq)*ms;
        const auto a=e.run(estimated(seq,host,seq*5*ms));
        const auto b=different_sideband.run(estimated(seq,host,(1000-seq*7)*ms));
        check(motion(a)==motion(b),"Input arrival-estimate sideband cannot control Core integration");
        expected(a,seq==1?0:1,0);
    }
    // One late completion is not converted into a 154 ms gyro impulse.
    expected(e.run(estimated(5,284*ms,10*ms)),1,0);
    expected(e.run(measured(6,285*ms,0,2)),0,0);
    expected(e.run(measured(7,286*ms,10*ms,2)),1,0);
    expected(e.run(estimated(8,300*ms,800*ms)),0,0);
    expected(e.run(estimated(9,310*ms,0)),1,0);
    e.core.reset();expected(e.run(estimated(1,320*ms,0)),0,0);
    e.core.disconnect(e.core.input_state().sources().begin()->first);
    expected(e.run(estimated(1,330*ms,0)),0,0);
    invalid=estimated(1,100*ms,0);invalid.sensor_samples[0].measurement_time->segment=0;
    rejects([&]{Rig bad(profile());bad.run(invalid);});
}
void live_clutch_configuration(){
 auto p=profile();Rig r(p);r.run(frame(1,{10*ms},1,0,0));
 check(motion(r.run(frame(2,{20*ms},1,0,0))).first!=0,"unclutched gyro moves");
 p.gyro_clutch=GyroClutchConfig{{SourceKind::Button,7},{gyro_clutch::Mode::HoldOff}};
 r.core.replace_profile(p);
 check(motion(r.run(frame(3,{30*ms},1,0,0,true))).first==0,"hot-added hold-off blocks actual mouse output");
 r.run(frame(4,{40*ms},1,0,0,false));
 check(motion(r.run(frame(5,{50*ms},1,0,0,false))).first!=0,"release resumes motion");
 p.gyro_clutch->settings.mode=gyro_clutch::Mode::HoldOn;r.core.replace_profile(p);
 check(motion(r.run(frame(6,{60*ms},1,0,0,false))).first==0,"hot-changed hold-on blocks unheld input");
 r.run(frame(7,{70*ms},1,0,0,true));
 check(motion(r.run(frame(8,{80*ms},1,0,0,true))).first!=0,"hold-on admits held motion");
 p.gyro_clutch.reset();r.core.replace_profile(p);
 r.run(frame(9,{90*ms},1,0,0,false));
 check(motion(r.run(frame(10,{100*ms},1,0,0,false))).first!=0,"hot removal restores unconditional motion");
 p.gyro_clutch=GyroClutchConfig{{SourceKind::Button,7},{gyro_clutch::Mode::Toggle}};r.core.replace_profile(p);
 r.run(frame(11,{110*ms},1,0,0,true));r.run(frame(12,{120*ms},1,0,0,false));
 check(motion(r.run(frame(13,{130*ms},1,0,0,false))).first==0,"toggle disabled");
 p.bindings[0].gyro->horizontal_counts_per_radian=200;r.core.replace_profile(p);
 check(motion(r.run(frame(14,{140*ms},1,0,0,false))).first==0,"sensitivity edit preserves disabled toggle state");
}
int main() {
    try { live_clutch_configuration();integration(); target_mapping(); joystick_source_composition(); target_policy_without_gyro(); batch_precision(); anomalies(); activation_lifecycle(); isolation_and_composition(); replay(); residual_cleanup();measurement_clock_cases();
        std::cout << "Core Gyro Foundation PASS: formal Core -> Fake Output, deterministic time and exact counts\n"; return 0;
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
