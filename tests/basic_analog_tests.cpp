#include "core/core.h"
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>
using namespace mapper::core;
namespace {
unsigned count{};
void require(bool b,const char* why){++count;if(!b)throw std::runtime_error(why);}
void close(double a,double b,const char* why,double eps=1e-10){require(std::abs(a-b)<eps,why);}
void stick() {
    stick_processing::Config c;c.inner=.2;c.outer=.1;c.validate();
    const auto apply=[&](double x,double y){return stick_processing::apply(c,{x,y});};
    close(apply(0,0)[0],0,"centre");close(apply(.2,0)[0],0,"inner boundary");
    close(apply(.55,0)[0],.5,"radial midpoint");close(apply(.9,0)[0],1,"outer boundary");
    auto diagonal=apply(.9,.9);close(std::hypot(diagonal[0],diagonal[1]),1,"diagonal normalized");
    close(diagonal[0],diagonal[1],"radial preserves diagonal");
    c.mode=stick_processing::Deadzone::Axial;diagonal=apply(.9,.9);close(diagonal[0],1,"axial independent");
    c.curve={{0,0},{.4,.1},{.7,.6},{1,1}};c.validate();
    double previous=-1;for(unsigned i=0;i<=1000;++i){auto v=stick_processing::interpolate(c,i/1000.0);require(v>=previous,"curve monotonic");previous=v;}
    close(stick_processing::interpolate(c,.55),.35,"linear control-point segment");
    auto bad=c;bad.curve[2].x=.3;bool rejected{};try{bad.validate();}catch(...){rejected=true;}require(rejected,"unordered curve rejected");
    bad=c;bad.inner=.9;rejected=false;try{bad.validate();}catch(...){rejected=true;}require(rejected,"empty live zone rejected");
}
void trigger() {
    trigger_processing::Config c{.2,.8};c.validate();
    close(trigger_processing::apply(c,.1),0,"trigger below start");close(trigger_processing::apply(c,.2),0,"trigger start");
    close(trigger_processing::apply(c,.5),.5,"trigger mid");close(trigger_processing::apply(c,.8),1,"trigger full");
    trigger_processing::Digital d;
    require(!d.update(.59,true,.6,.5),"below press");require(d.update(.6,true,.6,.5),"press inclusive");
    require(d.update(.51,true,.6,.5),"hysteresis retains");require(d.update(.5,true,.6,.5),"release boundary retains");
    require(!d.update(.49,true,.6,.5),"release below");require(d.update(1,true,.6,.5),"repress");
    require(!d.update(1,false,.6,.5),"invalid clears");
}
void flick() {
    using namespace std::numbers;
    flick_stick::Config c;flick_stick::Engine e;
    close(e.update(c,{1,0},1),0,"no surprise flick on startup held");
    close(e.update(c,{0,0},2),0,"arm at centre");
    close(e.update(c,{1,0},3),pi/2,"right flick quarter turn");
    close(e.update(c,{0,1},4),pi/2,"rotate another quarter");
    close(e.update(c,{-1,0},5),pi/2,"wrap positive pi crossing");
    close(e.update(c,{0,-1},6),pi/2,"complete 360");
    close(e.update(c,{0,0},7),0,"centre no reverse compensation");
    close(e.update(c,{-1,0},8),-pi/2,"continuous second flick");
    close(e.update(c,{1,0},200'000'000),0,"long gap requires neutral");
    e.reset();e.update(c,{0,0},0);
    auto v=[](double deg){const double a=deg*std::numbers::pi/180;return std::array<double,2>{std::sin(a),-std::cos(a)};};
    e.update(c,v(179),1);close(e.update(c,v(-179),2),2*pi/180,"179 to -179 shortest arc");
}
void tuned_flick() {
    using namespace std::numbers;
    flick_stick::Config c;c.tuned=true;c.snap_tightness=0;c.sweep_tightness=0;c.release_speed=0;c.validate();
    for(const auto dt:{1'000'000ULL,4'000'000ULL,10'000'000ULL}){
        flick_stick::Engine e;e.update(c,{0,0},1);double total=e.update(c,{1,0},1+dt);
        require(total>0&&total<pi/2,"low tightness spreads initial flick over native samples");
        for(auto t=2*dt;t<=800'000'000;t+=dt)total+=e.update(c,{0,0},1+t);
        close(total,pi/2,"initial angle conserved even when stick releases early",1e-8);
    }
    c.snap_tightness=1;c.sweep_tightness=1;
    flick_stick::Engine e;e.update(c,{0,0},1);close(e.update(c,{1,0},5'000'001),pi/2,"100 tightness is immediate");
    close(e.update(c,{0,1},10'000'001),pi/2,"100 sweep is immediate");
    c.release_speed=2.5;e.reset();e.update(c,{0,0},1);e.update(c,{1,0},5'000'001);
    close(e.update(c,{.6,.6},10'000'001),0,"fast inward movement suppresses unintended sweep");
    c.release_speed=0;e.reset();e.update(c,{0,0},1);e.update(c,{1,0},5'000'001);
    close(e.update(c,{.6,.6},10'000'001),pi/4,"zero release suppression preserves sweep");
    c.snap_tightness=.5;flick_stick::Engine near,far;near.update(c,{0,0},1);far.update(c,{0,0},1);
    require(near.update(c,{.51,0},5'000'001)<far.update(c,{.9,0},5'000'001),"inner to outer range scales flick speed");
    e.reset();c.snap_tightness=0;e.impulse(c,pi/2,1);e.reset();close(e.impulse(c,0,5'000'001),0,"reset cancels pending angle");
    c.inner=c.outer;bool rejected=false;try{c.validate();}catch(...){rejected=true;}require(rejected,"invalid flick range rejected");
}
mapper::input::UnifiedPhysicalInputFrame frame(std::uint64_t seq,std::uint64_t time,std::int16_t x,std::int16_t y=0) {
    mapper::input::UnifiedPhysicalInputFrame f{};f.valid=true;f.sequence=seq;f.timestamp_ns=time;
    f.axes={x,y};f.capabilities.axis_count=2;return f;
}
void hats() {
    BasicProfile p; BasicBinding a;a.id=1;a.source={SourceKind::Button,0};a.target={TargetKind::Hat,0};a.target.hat_mask=1;
    auto b=a;b.id=2;b.source.channel=1;b.target.hat_mask=2;p.bindings={a,b};CoreProcessor core(p);
    mapper::input::UnifiedPhysicalInputFrame f{};f.valid=true;f.capabilities.button_count=2;f.buttons={true,true};f.sequence=1;f.timestamp_ns=1;
    require(core.process(f).hats[0]==3,"directions OR into diagonal");
    f.buttons[0]=false;f.sequence++;f.timestamp_ns++;require(core.process(f).hats[0]==2,"release preserves other direction owner");
    f.buttons[1]=false;f.sequence++;f.timestamp_ns++;require(core.process(f).hats[0]==0,"last release neutralizes hat");
    a.source={SourceKind::Hat,0};a.source.hat_mask=2;a.target={TargetKind::Keyboard,65};b=a;b.id=2;b.target={TargetKind::MouseButton,1};p.bindings={a,b};CoreProcessor keys(p);
    f={};f.valid=true;f.capabilities.hat_count=1;f.hats={3};f.sequence=1;f.timestamp_ns=1;
    require(keys.process(f).events.size()==2,"diagonal activates keyboard and mouse");f.hats[0]=1;f.sequence++;f.timestamp_ns++;auto released=keys.process(f);require(released.events.size()==2&&!released.events[0].pressed&&!released.events[1].pressed,"direction release clears digital owners");
    a.source={SourceKind::Axis,0};a.target={TargetKind::Hat,0};a.target.hat_mask=8;a.axis_digital=AxisDigitalConfig{processing::Domain::Signed,1,.6,.5};p.bindings={a};CoreProcessor axis(p);
    require(axis.process(frame(1,1,30000)).hats[0]==8,"axis digital selects hat direction");require(axis.process(frame(2,2,0)).hats[0]==0,"axis releases hat");
    for(auto action:{button_behavior::Action::Press,button_behavior::Action::Tap,button_behavior::Action::Double,button_behavior::Action::Hold}) {
        a={};a.id=1;a.source={SourceKind::Hat,0};a.source.hat_mask=2;a.target={TargetKind::Hat,0};a.target.hat_mask=8;a.button_behavior=ButtonBehaviorConfig{};a.button_behavior->action=action;p.bindings={a};CoreProcessor advanced(p);
        auto sample=[&](unsigned seq,unsigned long long time,int mask){mapper::input::UnifiedPhysicalInputFrame f{};f.valid=true;f.sequence=seq;f.timestamp_ns=time;f.capabilities.hat_count=1;f.hats={static_cast<std::uint8_t>(mask)};return advanced.process(f);};
        auto down=sample(1,1,2);
        if(action==button_behavior::Action::Press)require(down.hats[0]==8,"advanced direction press");
        if(action==button_behavior::Action::Hold)require(sample(2,300000001,2).hats[0]==8,"advanced direction hold");
        else {auto up=sample(2,10000001,0);if(action==button_behavior::Action::Tap)require(up.hats[0]==8,"advanced tap survives release");if(action==button_behavior::Action::Double)require(sample(3,20000001,2).hats[0]==8,"advanced direction double");}
    }
    a={};a.id=1;a.source={SourceKind::Hat,0};a.source.hat_mask=2;a.target={TargetKind::Hat,0};a.target.hat_mask=8;a.condition.mode=TemporalMode::Tap;a.condition.threshold_ns=100;
    b=a;b.id=2;b.source.hat_mask=1;b.condition.threshold_ns=200;b.target.hat_mask=4;p.bindings={a,b};CoreProcessor temporal(p);
    f={};f.valid=true;f.sequence=1;f.timestamp_ns=1;f.capabilities.hat_count=1;f.hats={3};temporal.process(f);
    f.sequence++;f.timestamp_ns=50;f.hats[0]=1;auto tap=temporal.process(f);
    unsigned tapMask=0;for(const auto& owner:tap.digital_owners)if(owner.action&&owner.target.kind==DigitalDeliveryTarget::Kind::Hat)tapMask|=owner.target.hat_mask;
    require(tapMask==8&&tap.hats[0]==0,"temporal tap direction survives in delivery metadata after settling");
    // Whole hats retain legacy priority arbitration in both value and delivery metadata.
    a={};a.id=1;a.source={SourceKind::Hat,0};a.target={TargetKind::Hat,0};a.priority=2;
    b=a;b.id=2;b.source.channel=1;b.priority=1;p.bindings={a,b};CoreProcessor whole(p);
    f={};f.valid=true;f.sequence=1;f.timestamp_ns=1;f.capabilities.hat_count=2;f.hats={1,2};
    auto winner=whole.process(f);require(winner.hats[0]==1,"whole hat priority preserved");
    unsigned physical=0;for(const auto& o:winner.digital_owners)if(o.target.kind==DigitalDeliveryTarget::Kind::Hat&&o.physical_down)physical|=o.target.hat_mask;
    require(physical==1,"metadata reflects only winning whole hat");
    BasicProfile passthrough;passthrough.numbered_passthrough=true;CoreProcessor pass(passthrough);
    f.capabilities.button_count=2;f.buttons={false,true};auto numbered=pass.process(f);
    std::uint64_t buttonOwner=0,hatOwner=0;for(const auto& o:numbered.digital_owners){if(o.target.kind==DigitalDeliveryTarget::Kind::Button&&o.target.channel==1)buttonOwner=o.owner;if(o.target.kind==DigitalDeliveryTarget::Kind::Hat&&o.target.channel==0&&o.target.hat_mask==1)hatOwner=o.owner;}
    require(buttonOwner&&hatOwner&&buttonOwner!=hatOwner,"hat and button passthrough owners distinct");
    a.target.hat_mask=3;p.bindings={a};bool rejected=false;try{CoreProcessor bad(p);}catch(const std::invalid_argument&){rejected=true;}require(rejected,"reject multi-direction target mask");
}
void directional_sectors() {
 BasicProfile p;BasicBinding b;b.id=1;b.source={SourceKind::Axis,0};b.target={TargetKind::Keyboard,87};b.axis_digital=AxisDigitalConfig{processing::Domain::Signed,1,.35,.3};b.stick_processing=StickProcessingConfig{};b.stick_processing->other_axis={SourceKind::Axis,1};b.stick_processing->sector=std::array<double,2>{0,67.5};p.bindings={b};
 auto r=b;r.id=2;r.target={TargetKind::Keyboard,68};r.stick_processing->sector=std::array<double,2>{90,67.5};p.bindings.push_back(r);CoreProcessor core(p);
 core.process(frame(1,1,0,0));auto out=core.process(frame(2,10000001,23000,-23000));
 int presses=0;for(auto e:out.events)if(e.pressed)++presses;require(presses==2,"overlapping diagonal presses both keys");
 out=core.process(frame(3,20000001,0,0));int releases=0;for(auto e:out.events)if(!e.pressed)++releases;require(releases==2,"neutral releases both sector keys");
 stick_processing::Config c;c.inner=.1;c.curve={{0,.2},{1,.8}};c.validate();close(stick_processing::apply(c,{0,0})[0],0,"nonzero curve start preserves neutral");close(stick_processing::apply(c,{1,0})[0],.8,"adjustable full output");require(stick_processing::apply(c,{.10001,0})[0]>.19,"adjustable initial output beyond deadzone");
}
void outer_regions() {
 BasicBinding inner;inner.id=1;inner.source={SourceKind::Axis,0};inner.target={TargetKind::Keyboard,87};inner.axis_digital=AxisDigitalConfig{processing::Domain::Signed,1,.2,.17};
 inner.stick_processing=StickProcessingConfig{};inner.stick_processing->other_axis={SourceKind::Axis,1};inner.stick_processing->sector=std::array<double,2>{0,180};
 auto ring=inner;ring.id=2;ring.target={TargetKind::Keyboard,16};ring.stick_processing->region=std::array<double,4>{.8,1,0,180};
 BasicProfile p;p.bindings={inner,ring};CoreProcessor both(p);
 both.process(frame(1,1,0,0));auto o=both.process(frame(2,2,0,-30000));
 require(o.events.size()==2&&o.events[0].pressed&&o.events[1].pressed,"inner key and whole ring Shift combine");
 o=both.process(frame(3,3,0,-15000));require(o.events.size()==1&&!o.events[0].pressed,"leaving ring releases only ring key");
 inner.stick_processing->region=std::array<double,4>{0,.8,0,180};p.bindings={inner,ring};CoreProcessor split(p);
 split.process(frame(1,1,0,0));o=split.process(frame(2,2,0,-15000));require(o.events.size()==1&&o.events[0].pressed,"inner zone activates");
 o=split.process(frame(3,3,0,-30000));require(o.events.size()==2,"crossing boundary releases inner and presses ring");
 o=split.process(frame(4,4,0,0));require(o.events.size()==1&&!o.events[0].pressed,"return center releases outer");
 ring.stick_processing->region=std::array<double,4>{.8,1,90,45};p.bindings={ring};CoreProcessor right(p);
 require(right.process(frame(1,1,0,-32768)).events.empty(),"outside angular sector inactive");
 require(right.process(frame(2,2,32767,0)).events.size()==1,"right annular sector presses");
 require(right.process(frame(3,3,0,-32768)).events.size()==1,"crossing angle releases");
 BasicBinding axis;axis.id=1;axis.source={SourceKind::Axis,0};axis.target={TargetKind::Axis,0};axis.stick_processing=StickProcessingConfig{};axis.stick_processing->other_axis={SourceKind::Axis,1};
 auto override=axis;override.id=2;override.priority=10;override.stick_processing->region=std::array<double,4>{.8,1,0,180};override.stick_processing->shape.curve={{0,0},{1,.5}};p.bindings={axis,override};CoreProcessor axes(p);
 require(std::abs(axes.process(frame(1,1,16000)).axes[0]-16000)<=1,"outside ring cannot mask inner axis");
 require(std::abs(axes.process(frame(2,2,32767)).axes[0]-16384)<=1,"active ring axis wins priority");
 require(std::abs(axes.process(frame(3,3,16000)).axes[0]-16000)<=1,"leaving restores inner axis");
 override.stick_processing->region_magnitude=true;p.bindings={override};CoreProcessor magnitude(p);
 require(magnitude.process(frame(1,1,0,-32768)).axes[0]==32767,"radial trigger output ignores direction");
 require(std::abs(magnitude.process(frame(2,2,0,-29491)).axes[0]-29490)<=2,"outer trigger preserves unipolar radial magnitude");
 require(magnitude.process(frame(3,3,0,0)).axes[0]==0,"outside ring trigger neutralizes");
 BasicBinding flick;flick.id=1;flick.source={SourceKind::Axis,0};flick.target={TargetKind::MouseMotion,0};flick.stick_processing=StickProcessingConfig{};flick.stick_processing->other_axis={SourceKind::Axis,1};flick.stick_processing->region=std::array<double,4>{.8,1,0,180};flick.flick=FlickConfig{{},3600/(2*std::numbers::pi)};p.bindings={flick};CoreProcessor turns(p);
 turns.process(frame(1,1,0,0));o=turns.process(frame(2,2,32767,0));require(o.events.size()==1,"entering outer ring fires Flick after neutral");close(o.events[0].x,900,"outer Flick uses shared calibration",1e-4);
 require(turns.process(frame(3,3,16000,0)).events.empty(),"leaving ring cancels turn");
 o=turns.process(frame(4,4,-32768,0));require(o.events.size()==1,"ring reentry rearms");close(o.events[0].x,-900,"new ring entry does not sweep from stale angle",1e-4);
 auto bad=flick;bad.stick_processing->region=std::array<double,4>{.9,.8,0,180};p.bindings={bad};bool rejected=false;try{compile_profile(p);}catch(...){rejected=true;}require(rejected,"inverted ring rejected");
}
void single_flick() {
    flick_stick::Config c;c.tuned=true;c.snap_only=true;c.snap_tightness=1;
    flick_stick::Engine e;e.update(c,{0,0},1);
    close(e.update(c,{1,0},10000001),std::numbers::pi/2,"single flick initial angle");
    close(e.update(c,{0,1},20000001),0,"single flick suppresses sweep");
    close(e.update(c,{-1,0},30000001),0,"single flick stays latched");
    e.update(c,{0,0},40000001);
    close(e.update(c,{-1,0},50000001),-std::numbers::pi/2,"single flick rearms after neutral");
}
void curved_response() {
    using namespace mapper::core::stick_processing;
    for(double bend:{-100.,-50.,0.,50.,100.}) {
        Config c;c.curve={{0,.1,bend},{.4,.7,-bend},{1,.9}};c.validate();
        close(interpolate(c,0),.1,"curve start");close(interpolate(c,.4),.7,"curve node");close(interpolate(c,1),.9,"curve end");
        double previous=.1;
        for(int i=0;i<=1000;++i){const auto y=interpolate(c,i/1000.0);require(y>=previous-1e-12&&y>=.1&&y<=.9,"arc monotonic and bounded");previous=y;}
        close(interpolate(c,.2),.1+.6/(1+std::exp2(bend/25)),"rational half segment");
        const double k=std::exp2(bend/25),middle=interpolate(c,.2);
        Config split=c;split.curve={{0,.1,25*std::log2(2*k/(k+1))},{.2,middle,25*std::log2((k+1)/2)},{.4,.7,-bend},{1,.9}};split.validate();
        for(int i=0;i<=100;++i)close(interpolate(c,i/100.0),interpolate(split,i/100.0),"splitting arc preserves response");
    }
    Config invalid;invalid.curve[0].bend=101;bool rejected=false;try{invalid.validate();}catch(const std::invalid_argument&){rejected=true;}require(rejected,"invalid bend rejected");
}
void camera_actions() {
    BasicBinding b;b.id=1;b.source={SourceKind::Button,0};b.target={TargetKind::MouseMotion,0};b.camera_action=CameraActionConfig{3600,90,false};
    b.button_behavior=ButtonBehaviorConfig{};BasicProfile p;p.bindings={b};CoreProcessor core(p);
    auto sample=[](std::uint64_t n,std::uint64_t t,bool down){auto f=frame(n,t,0);f.capabilities.button_count=1;f.buttons={down};return f;};
    core.process(sample(1,1,false));auto turn=core.process(sample(2,2,true));
    require(turn.events.size()==1,"camera angle one event");close(turn.events[0].x,900,"camera quarter turn shared count");
    require(core.process(sample(3,3,true)).events.empty(),"held camera never repeats");
    core.process(sample(4,4,false));require(core.process(sample(5,5,true)).events.size()==1,"camera rearmed on release");
    b.camera_action->recenter=true;p.bindings={b};CoreProcessor center(p);
    center.process(sample(1,1,false));const auto initial_up=center.process(sample(2,2,true));
    double up=0,down=0;bool descended=false;
    const auto inspect=[&](const UnifiedOutputFrame& f){for(const auto& e:f.events)if(e.kind==EventKind::MouseMotion){if(e.y<0){require(!descended,"upward precedes downward");up+=e.y;}if(e.y>0){descended=true;down+=e.y;}}};
    inspect(initial_up);require(center.advance_time(31000002).events.empty(),"recenter keeps directions in separate updates");
    auto completed=center.advance_time(32000002);for(const auto& f:completed.ordered_prefix)inspect(f);inspect(completed);
    close(up,-1000,"recenter upward 100 degrees");close(down,450,"recenter down 45 degrees");require(!center.next_deadline(),"recenter finite sequence");
    require(center.process(sample(3,400000003,true)).events.empty(),"recenter held never repeats");
    center.process(sample(4,400000004,false));center.process(sample(5,400000005,true));center.shutdown();require(!center.next_deadline(),"shutdown cancels camera action");
    b.camera_action->counts_per_360=0;p.bindings={b};bool rejected=false;try{compile_profile(p);}catch(...){rejected=true;}require(rejected,"camera rejects missing calibration");
}
void smooth_response(){
 for(double x:{.05,.3,.8,.95})for(double y:{0.,.01,.5,.99,1.}){
  stick_processing::Config c;c.curve={{0,0,50,false},{x,y,-70,true},{1,1,0,false}};c.validate();
  const double e=1e-7;
  const double left=(stick_processing::interpolate(c,x)-stick_processing::interpolate(c,x-e))/e;
  const double right=(stick_processing::interpolate(c,x+e)-stick_processing::interpolate(c,x))/e;
  close(left,right,"shared smooth tangent",.001);
  double previous=-1;for(int i=0;i<=1000;++i){const double value=stick_processing::interpolate(c,i/1000.);require(value>=-1e-12&&value<=1+1e-12&&value>=previous-1e-12,"smooth curve monotone without overshoot");previous=value;}
  close(stick_processing::interpolate(c,x),y,"smooth knot exact");
 }
}
void composite_zero() {
    BasicBinding b;b.id=1;b.source={SourceKind::Axis,0};b.target={TargetKind::Axis,0};
    StickProcessingConfig c;c.other_axis={SourceKind::Axis,1};c.unipolar_x=true;c.unipolar_y=true;c.shape.inner=0;c.shape.outer=0;b.stick_processing=c;
    BasicProfile p;p.bindings={b};CoreProcessor pair(p);
    close(pair.process(frame(1,1,-32768,-32768)).axes[0],0,"two released triggers remain neutral in composed pair",1);
    close(pair.process(frame(2,2,0,-32768)).axes[0],16384,"half trigger remains half axis in pair",2);
}
void directional_sources() {
    BasicBinding b;b.id=1;b.source={SourceKind::Axis,0};b.target={TargetKind::Axis,0};
    StickProcessingConfig c;c.other_axis={SourceKind::Axis,1};
    c.sources={{{SourceKind::Axis,0},true,false,-1,true},{{SourceKind::Axis,1},true,false,1,true},{{SourceKind::Axis,2},false,true,1,false}};
    b.stick_processing=c;BasicProfile p;p.bindings={b};CoreProcessor core(p);
    auto f=frame(1,1,-32768,-32768);f.capabilities.axis_count=4;f.axes.resize(4);f.axes[2]=0;
    close(core.process(f).axes[0],0,"two triggers and signed axis start at centre",1);
    f=frame(2,2,32767,-32768);f.capabilities.axis_count=4;f.axes.resize(4);f.axes[2]=0;
    close(core.process(f).axes[0],-32768,"left trigger drives negative X",1);
    f=frame(3,3,32767,32767);f.capabilities.axis_count=4;f.axes.resize(4);f.axes[2]=0;
    close(core.process(f).axes[0],0,"opposing triggers cancel",1);
    c.sources[2].unipolar=true;c.sources[2].sign=-1;c.sources[2].positive_half=true;
    c.sources.push_back({{SourceKind::Axis,3},true,true,1,true});c.vertical=true;
    b.stick_processing=c;p.bindings={b};CoreProcessor four(p);
    f=frame(1,1,-32768,-32768);f.capabilities.axis_count=4;f.axes.resize(4);f.axes[2]=-32768;f.axes[3]=32767;
    close(four.process(f).axes[0],32767,"four unipolar sources support down",1);
    f=frame(2,2,-32768,-32768);f.capabilities.axis_count=4;f.axes.resize(4);f.axes[2]=32767;f.axes[3]=32767;
    close(four.process(f).axes[0],0,"four-source opposing Y cancels",1);
}
void deadzone_region_order() {
    BasicBinding b;b.id=1;b.source={SourceKind::Axis,0};b.target={TargetKind::Keyboard,65};b.axis_digital=AxisDigitalConfig{};
    StickProcessingConfig c;c.other_axis={SourceKind::Axis,1};c.shape.inner=.2;c.region=std::array<double,4>{.4,.8,0,180};c.sector=std::array<double,2>{90,45};b.stick_processing=c;
    BasicProfile p;p.bindings={b};CoreProcessor core(p);
    require(core.process(frame(1,1,16384,0)).events.empty(),"region observes deadzone-normalized radius, not raw radius");
    require(core.process(frame(2,2,22000,0)).events[0].pressed,"post-deadzone region activates");
}
void scalar_ranges() {
    BasicProfile p;BasicBinding b;b.id=1;b.source={SourceKind::Axis,0};b.target={TargetKind::Axis,0};
    b.axis_range=AxisRangeConfig{true,.2,.5};p.bindings={b};CoreProcessor axis(p);
    const auto raw=[](double v){return static_cast<std::int16_t>(std::lround(v*65535-32768));};
    close(axis.process(frame(1,1,raw(.35))).axes[0],16384,"range midpoint reaches half output",3);
    close(axis.process(frame(2,2,raw(.1))).axes[0],0,"outside interval releases analog output",1);
    b.axis_range=AxisRangeConfig{true,.2,1};p.bindings={b};CoreProcessor full(p);
    close(full.process(frame(1,1,32767)).axes[0],32767,"last interval includes device maximum",1);
    b.axis_range=AxisRangeConfig{false,0,-1};p.bindings={b};CoreProcessor negative(p);
    close(negative.process(frame(1,1,-16384)).axes[0],16384,"negative half renormalizes from rest",1);
    close(negative.process(frame(2,2,16000)).axes[0],0,"other half does not activate",1);
    b.target={TargetKind::Keyboard,65};b.axis_range=AxisRangeConfig{false,0,.5};b.axis_digital=AxisDigitalConfig{};
    p.bindings={b};CoreProcessor key(p);
    require(key.process(frame(1,1,0)).events.empty(),"range start excludes neutral");
    auto on=key.process(frame(2,2,1000));require(on.events.size()==1&&on.events[0].pressed,"above start activates");
    auto off=key.process(frame(3,3,20000));require(off.events.size()==1&&!off.events[0].pressed,"leaving range releases key");
    b.axis_range=AxisRangeConfig{false,0,1,.1,.1};b.target={TargetKind::Axis,0};b.axis_digital.reset();p.bindings={b};CoreProcessor deadzone(p);
    close(deadzone.process(frame(1,1,2000)).axes[0],0,"inner deadzone neutral before range",1);
    close(deadzone.process(frame(2,2,16384)).axes[0],16384,"deadzone remaining travel normalized",2);
    close(deadzone.process(frame(3,3,31000)).axes[0],32767,"outer deadzone reaches full output early",1);
    b.axis_range=AxisRangeConfig{false,0,-.5,.1,0};b.target={TargetKind::Keyboard,65};b.axis_digital=AxisDigitalConfig{};p.bindings={b};CoreProcessor negativeKey(p);
    require(negativeKey.process(frame(1,1,-2000)).events.empty(),"negative deadzone stays released");
    require(negativeKey.process(frame(2,2,-8000)).events[0].pressed,"reverse range starts after deadzone");
    b.axis_range=AxisRangeConfig{false,0,-.5};p.bindings={b};CoreProcessor endpoint(p);
    require(endpoint.process(frame(1,1,0)).events.empty(),"directed start excluded");
    require(endpoint.process(frame(2,2,-16384)).events[0].pressed,"directed end included");
    require(!endpoint.process(frame(3,3,-16385)).events[0].pressed,"past directed end releases");
    b.axis_range=AxisRangeConfig{false,0,.5};
    p.bindings.clear();for(int i=0;i<5;++i){b.id=i+1;b.target={TargetKind::Keyboard,static_cast<std::size_t>(65+i)};p.bindings.push_back(b);}CoreProcessor many(p);
    require(many.process(frame(1,1,1000)).events.size()==5,"Core imposes no frontend range count limit");
}
void scalar_control_response() {
    BasicBinding b;b.id=1;b.source={SourceKind::Axis,0};b.target={TargetKind::Axis,0};
    ScalarControlConfig c;c.shape.inner=.1;c.shape.outer=.1;
    c.sources={{{SourceKind::Axis,0},true,false,-1,true},{{SourceKind::Axis,1},true,false,1,true}};
    b.scalar_control=c;BasicProfile p;p.bindings={b};CoreProcessor core(p);
    close(core.process(frame(1,1,-32768,-32768)).axes[0],0,"two released unipolar sources compose to bipolar neutral",1);
    close(core.process(frame(2,2,-32768,32767)).axes[0],32767,"positive source drives whole bipolar axis",1);
    close(core.process(frame(3,3,32767,-32768)).axes[0],-32768,"negative source drives whole bipolar axis",1);
    close(core.process(frame(4,4,32767,32767)).axes[0],0,"opposite sources cancel before shaping",1);
    b.axis_range=AxisRangeConfig{false,0,1};b.scalar_control->shape.curve={{0,0},{.5,.25},{1,1}};p.bindings={b};CoreProcessor shaped(p);
    close(shaped.process(frame(1,1,-32768,0)).axes[0],8192,"composition then deadzone then curve then range",3);
    b.target={TargetKind::Keyboard,65};b.axis_digital=AxisDigitalConfig{};p.bindings={b};CoreProcessor gated(p);
    require(gated.process(frame(1,1,-32768,-32768)).events.empty(),"neutral does not trigger range button");
    require(gated.process(frame(2,2,-32768,0)).events[0].pressed,"shaped scalar available to button consumer");
}
void output_curve_order() {
 BasicBinding b;b.id=1;b.source={SourceKind::Axis,0};b.target={TargetKind::Axis,0};
 b.scalar_control=ScalarControlConfig{};b.scalar_control->shape.inner=.2;
 b.axis_range=AxisRangeConfig{false,0,.5};b.output_curve=stick_processing::Config{};b.output_curve->curve={{0,0},{.5,.25},{1,1}};
 BasicProfile p;p.bindings={b};CoreProcessor c(p);
 close(c.process(frame(1,1,13107)).axes[0],8192,"deadzone then range rescale then output curve",3);
 b.target={TargetKind::Keyboard,65};b.axis_digital=AxisDigitalConfig{};b.output_curve.reset();p.bindings={b};CoreProcessor key(p);
 require(key.process(frame(1,1,0)).events.empty(),"input deadzone keeps neutral released");
 require(key.process(frame(2,2,13107)).events[0].pressed,"digital range independent of analog curve");
}
void production() {
    BasicProfile p;BasicBinding b;b.id=1;b.source={SourceKind::Axis,0};b.target={TargetKind::Axis,0};
    b.trigger_processing=trigger_processing::Config{.2,.8};p.bindings.push_back(b);CoreProcessor core(p);
    require(core.process(frame(1,1,-32768)).axes[0]==0,"production released trigger neutral");
    require(core.process(frame(2,2,32767)).axes[0]==32767,"production full trigger");
    b.target={TargetKind::Keyboard,65};b.axis_digital=AxisDigitalConfig{processing::Domain::Unipolar,1,.6,.5};
    p.bindings={b};CoreProcessor digital(p);
    require(digital.process(frame(1,1,20000)).events[0].pressed,"production digital press");
    require(digital.process(frame(2,2,1000)).events.empty(),"production hysteresis not early release");
    auto off=digital.process(frame(3,3,-20000));require(off.events.size()==1&&!off.events[0].pressed,"production digital release");
    b={};b.id=1;b.source={SourceKind::Axis,0};b.target={TargetKind::MouseMotion,0};
    StickProcessingConfig s;s.other_axis={SourceKind::Axis,1};b.stick_processing=s;
    b.flick=FlickConfig{{},3600/(2*std::numbers::pi)};p.bindings={b};CoreProcessor mouse(p);
    mouse.process(frame(1,1,0,0));auto turn=mouse.process(frame(2,2,32767,0));
    require(turn.events.size()==1,"Flick delivered by existing output event");close(turn.events[0].x,900,"Flick shared 360 calibration quarter turn",1e-4);
    mouse.replace_profile(compile_profile(p));
    require(mouse.process(frame(3,3,0,32767)).events.empty(),"profile application discards old Flick bearing and requires neutral");
    mouse.process(frame(4,4,0,0));
    auto fresh=mouse.process(frame(5,5,32767,0));
    require(fresh.events.size()==1,"Flick rearmed after new neutral");close(fresh.events[0].x,900,"fresh calibrated turn",1e-4);
}
}
int main(){try{output_curve_order();scalar_control_response();composite_zero();scalar_ranges();directional_sources();deadzone_region_order();smooth_response();stick();trigger();flick();tuned_flick();single_flick();directional_sectors();outer_regions();curved_response();hats();production();camera_actions();std::cout<<count<<" analog assertions passed\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
