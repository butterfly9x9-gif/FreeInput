#include "core/core.h"
#include <iostream>
#include <stdexcept>
using namespace mapper::core;
namespace input=mapper::input;
using namespace mapper::core::button_behavior;
namespace {
unsigned checks{};
void check(bool value,const char* message){++checks;if(!value)throw std::runtime_error(message);}
constexpr std::uint64_t ms=1'000'000;
Config config(Arbitration mode=Arbitration::Independent){Config c;c.arbitration=mode;c.hold_ns=100*ms;c.double_ns=80*ms;c.chord_ns=30*ms;return c;}
void edge(Engine& e,bool down,unsigned t,bool won=false,bool held=false){e.update(true,down,won,held,t*ms);}
void timelines() {
    Engine direct(config());edge(direct,true,1);check(direct.output().press,"ordinary press immediate");
    edge(direct,true,2);check(!direct.output().tap,"repeated held not tap");
    edge(direct,false,3);check(!direct.output().press&&direct.output().release&&!direct.output().single,"ordinary release no second click");
    direct.finish_pulses();check(!direct.output().release,"release acknowledged");
    auto c=config(Arbitration::Exclusive);c.tap=c.double_click=c.hold=true;
    Engine e(c);edge(e,true,1);check(!e.output().press,"exclusive waits");edge(e,false,20);
    e.finish_pulses();e.advance(100*ms);check(!e.output().tap,"double inclusive boundary");
    e.advance(100*ms+1);check(e.output().tap&&e.output().single,"short decision keeps explicit tap and ordinary fallback subscribers");
    e.reset();edge(e,true,1);edge(e,false,20);e.finish_pulses();edge(e,true,100);
    check(e.output().double_click&&!e.output().tap&&!e.output().press,"double replaces single");
    e.finish_pulses();e.advance(210*ms);check(!e.output().hold,"winning double excludes hold");edge(e,false,220);
    e.reset();edge(e,true,1);e.advance(101*ms);check(e.output().hold&&!e.output().press,"hold boundary");
    edge(e,false,102);check(!e.output().hold&&!e.output().tap,"hold release excludes tap");
    e.reset();edge(e,true,1);e.update(false,true,false,false,50*ms);check(!e.output().hold&&!e.output().press&&!e.next_deadline(),"invalid clears holds and deadlines");
    c=config();c.hold=true;Engine independent(c);edge(independent,true,1);independent.advance(101*ms);
    check(independent.output().press&&independent.output().hold,"independent hold additive");
    edge(independent,false,105);check(!independent.output().press&&!independent.output().hold,"independent release");
    c=config();c.tap=c.double_click=c.hold=true;Engine additive(c);
    edge(additive,true,1);edge(additive,false,10);check(additive.output().tap,"independent tap does not wait for double");
    additive.finish_pulses();edge(additive,true,30);check(additive.output().double_click&&additive.output().press,"independent double adds to ordinary");
    additive.finish_pulses();additive.advance(130*ms);check(!additive.output().hold&&additive.output().press,"double consumes second gesture but preserves independent physical press");
    c=config(Arbitration::Exclusive);c.chord=true;Engine chord(c);edge(chord,true,1);check(!chord.output().press,"chord waits only window");
    edge(chord,true,20,true,true);check(chord.output().chord&&!chord.output().press,"chord wins");
    edge(chord,true,21,false,false);check(!chord.output().chord&&!chord.output().press,"member release does not rearm single");
    edge(chord,false,30);check(!chord.output().single,"consumed chord release no single");
    chord.reset();edge(chord,true,1);chord.advance(31*ms+1);check(chord.output().press,"unmatched chord ordinary starts after inclusive window");
    Engine other(config());edge(other,true,1);chord.reset();check(other.output().press,"engine isolation");
    other.advance(100*ms);edge(other,false,20);
    check(other.output().release&&!other.output().press,"late ordered source release survives newer global timer");
}
input::UnifiedPhysicalInputFrame frame(std::uint64_t sequence,unsigned t,bool down) {
    input::UnifiedPhysicalInputFrame f{};f.valid=true;f.sequence=sequence;f.timestamp_ns=t*ms;
    f.capabilities.button_count=1;f.buttons={down};return f;
}
void core_path() {
    BasicProfile p;BasicBinding b;b.id=1;b.source={SourceKind::Button,0};b.target={TargetKind::Keyboard,65};
    ButtonBehaviorConfig cfg;cfg.action=Action::Hold;cfg.timing=config();b.button_behavior=cfg;p.bindings.push_back(b);
    CoreProcessor core(p);auto first=core.process(frame(1,1,true),7);
    check(first.events.empty(),"Core hold not early");auto held=core.advance_time(101*ms);
    check(held.ordered_prefix.size()==1&&held.ordered_prefix[0].events.size()==1&&held.ordered_prefix[0].events[0].pressed,"Core deadline holds target");
    auto repeat=core.process(frame(2,110,true),7);check(repeat.events.empty(),"Core repeat no press");
    SourceKey source{frame(1,1,true).identity,7};auto released=core.disconnect(source);
    check(released.events.size()==1&&!released.events[0].pressed,"Core disconnect releases");
    CoreProcessor replaced(p);replaced.process(frame(1,1,true));replaced.replace_profile(compile_profile(p));
    auto after=replaced.process(frame(2,150,true));check(after.events.empty(),"profile replacement not press");
    check(!replaced.next_deadline(),"held after replacement has no armed deadline");
    p.bindings[0].target={TargetKind::Button,0};p.bindings[0].button_behavior->action=Action::Tap;
    p.bindings[0].button_behavior->timing.arbitration=Arbitration::Exclusive;
    BasicBinding dbl=p.bindings[0];dbl.id=2;dbl.target.channel=1;dbl.button_behavior->action=Action::Double;p.bindings.push_back(dbl);
    CoreProcessor pulse(p);pulse.process(frame(1,1,true));pulse.process(frame(2,20,false));
    const auto late=pulse.advance_time(200*ms);
    bool saw_press=false,saw_release=false;
    for(const auto& state:late.ordered_prefix) {
        if(!state.buttons.empty()&&state.buttons[0])saw_press=true;
        else if(saw_press)saw_release=true;
    }
    check(saw_press&&saw_release&&!late.buttons[0],"late wake preserves virtual tap press and release");
    CoreProcessor toggled(p);toggled.process(frame(1,1,true));
    toggled.set_binding_enabled(2,false);toggled.process(frame(2,2,false));
    toggled.process(frame(3,3,true));const auto single=toggled.process(frame(4,4,false));
    check(single.buttons[0],"disabled double no longer delays enabled tap");
    auto held_profile=p;held_profile.bindings.resize(1);
    held_profile.bindings[0].button_behavior->action=Action::Press;
    held_profile.bindings[0].button_behavior->timing.arbitration=Arbitration::Independent;
    CoreProcessor owners(held_profile);
    owners.process(frame(1,1,true),1);owners.process(frame(1,2,true),2);
    check(owners.process(frame(2,3,false),1).buttons[0],"other source still owns shared target");
    check(!owners.disconnect({frame(1,1,false).identity,2}).buttons[0],"last owner disconnect releases shared target");
    auto touch=held_profile.bindings[0];touch.id=2;touch.button_behavior.reset();
    touch.source={SourceKind::TouchRegion,0};held_profile.bindings.push_back(touch);
    CoreProcessor shared_touch(held_profile);
    auto contact=frame(1,1,true);contact.capabilities.touch_contacts=2;contact.touch={{true,.2f,.4f},{true,.8f,.4f}};
    check(shared_touch.process(contact).buttons[0],"button and two fingers share target");
    contact.sequence=2;contact.timestamp_ns=2*ms;contact.buttons[0]=false;contact.touch[0].active=false;
    check(shared_touch.process(contact).buttons[0],"remaining finger keeps advanced shared target");
    contact.sequence=3;contact.timestamp_ns=3*ms;contact.touch[1].active=false;
    check(!shared_touch.process(contact).buttons[0],"last finger release clears shared target");
}
void chords() {
    BasicProfile p;
    auto add=[&](unsigned id,unsigned input,unsigned output,Action action){
        BasicBinding b;b.id=id;b.source={SourceKind::Button,input};b.target={TargetKind::Button,output};
        ButtonBehaviorConfig c;c.action=action;c.timing=config(Arbitration::Exclusive);
        if(action==Action::Chord)c.chord.push_back({SourceKind::Button,1});b.button_behavior=c;p.bindings.push_back(b);
    };
    add(1,0,0,Action::Press);add(2,0,2,Action::Chord);add(3,1,1,Action::Press);
    for(bool reverse:{false,true}) {
        CoreProcessor core(p);std::uint64_t seq{};
        auto send=[&](unsigned t,bool a,bool b,std::uint64_t instance=1){auto f=frame(++seq,t,a);f.buttons={a,b};f.capabilities.button_count=2;return core.process(f,instance);};
        auto first=send(1,!reverse,reverse);check(!first.buttons[0]&&!first.buttons[1],"both chord orders defer singles");
        auto combined=send(20,true,true);check(combined.buttons[2]&&!combined.buttons[0]&&!combined.buttons[1],"chord atomic priority");
        auto partial=send(21,true,false);check(!partial.buttons[2]&&!partial.buttons[0],"member release clears chord not reactivates single");
        auto end=send(22,false,false);check(!end.buttons[0]&&!end.buttons[1]&&!end.buttons[2],"chord no trailing single");
        auto fresh=send(50,true,false);auto plain=core.advance_time(80*ms+1);check(plain.buttons[0],"fresh press after chord works");
        auto gone=core.disconnect({frame(1,1,false).identity,1});check(!gone.buttons[0],"disconnect releases virtual target");
    }
    CoreProcessor shared(p);auto f=frame(1,1,true);f.buttons={true,false};f.capabilities.button_count=2;shared.process(f,1);
    f=frame(1,20,false);f.buttons={false,true};f.capabilities.button_count=2;
    auto isolated=shared.process(f,2);check(!isolated.buttons[2],"chord cannot cross physical instances");
    auto ambiguous=p;auto extra=ambiguous.bindings[1];extra.id=4;extra.source.channel=2;extra.target.channel=3;
    ambiguous.bindings.push_back(extra);bool rejected=false;
    try{CoreProcessor invalid(ambiguous);}catch(const std::invalid_argument&){rejected=true;}
    check(rejected,"overlapping exclusive groups reject ambiguous arbitration");
}
}
void press_hold_boundaries() {
 for(auto policy:{Arbitration::Exclusive,Arbitration::Independent})for(unsigned threshold:{200U,250U})
 for(unsigned duration:{50U,100U,150U,199U,200U,249U,250U,300U}) {
  BasicProfile p;
  for(unsigned i=0;i<2;++i){BasicBinding b;b.id=41+i;b.source={SourceKind::Button,0};b.target={TargetKind::Button,i};
   ButtonBehaviorConfig c;c.action=i?Action::Hold:Action::Press;c.timing.arbitration=policy;c.timing.hold_ns=threshold*ms;b.button_behavior=c;p.bindings.push_back(b);}
  CoreProcessor core(p);auto down=core.process(frame(1,1,true),9);
  check(bool(down.buttons[0])==(policy==Arbitration::Independent),"ordinary initial state");
  auto up=core.process(frame(2,1+duration,false),9);
  bool saw_hold=false;for(const auto& prefix:up.ordered_prefix)if(prefix.buttons.size()>1&&prefix.buttons[1])saw_hold=true;
  check(saw_hold==(duration>=threshold),"hold deadline before same-time release");
  check(bool(up.buttons[0])==(policy==Arbitration::Exclusive&&duration<threshold),"ordinary short fallback");
  check(!up.buttons[1],"hold release");
  auto settled=core.advance_time((duration+3)*ms);check(!settled.buttons[0]&&!settled.buttons[1],"all released");
  std::cout<<"PRESS_HOLD policy="<<int(policy)<<" threshold_ms="<<threshold<<" duration_ms="<<duration<<" short="<<up.buttons[0]<<" hold="<<saw_hold<<'\n';
 }
}
void activator_contract() {
 for(bool interruptible:{false,true})for(unsigned gap:{0U,1U,5U,10U,20U,30U,40U,50U,80U,100U}) {
  BasicProfile p;
  for(unsigned i=0;i<2;++i){BasicBinding b;b.id=701+i;b.source={SourceKind::Button,0};b.target={TargetKind::Button,i};
   ButtonBehaviorConfig c;c.action=i?Action::Hold:Action::Press;c.activator_contract=true;
   c.timing.arbitration=Arbitration::Exclusive;c.timing.hold_ns=200*ms;
   if(!i)c.interruptible=interruptible;b.button_behavior=c;p.bindings.push_back(b);}
  CoreProcessor core(p);unsigned t=1,seq=0;
  for(unsigned n=0;n<5;++n){auto down=core.process(frame(++seq,t,true),7);
   check(bool(down.buttons[0])==!interruptible,"per-Regular immediate policy");
   auto up=core.process(frame(++seq,t+50,false),7);
   check(bool(up.buttons[0])==interruptible,"each 50ms generation emits Regular");
   check(!up.buttons[1],"short gesture does not emit Long");t+=50+gap;}
  auto down=core.process(frame(++seq,t,true),7);auto held=core.advance_time((t+200)*ms);
  check(held.buttons[1],"Long at current generation deadline");
  check(bool(held.buttons[0])==!interruptible,"Long only interrupts selected Regular");
  auto up=core.process(frame(++seq,t+300,false),7);check(!up.buttons[0]&&!up.buttons[1],"release both owners");
 }
 Config c=config(Arbitration::Exclusive);c.double_click=true;c.double_held=true;c.hold=true;c.double_ns=190*ms;c.hold_ns=200*ms;
 for(unsigned gap:{189U,190U,191U}){Engine e(c);e.update(true,true,false,false,ms);e.update(true,false,false,false,51*ms);
  e.update(true,true,false,false,(51+gap)*ms);check(e.output().double_click==(gap<=190),"activator double inclusive boundary");
  e.finish_pulses();e.advance((51+gap+300)*ms);
  check(e.output().double_click==(gap<=190),"Double remains held beyond Long threshold");
  check(e.output().hold==(gap>190),"Double consumes second Long candidate");
  e.update(true,false,false,false,(51+gap+301)*ms);check(!e.output().double_click,"Double releases with physical Up");}
}
void configurable_chords() {
 using Mode=chord_condition::Mode;using Match=chord_condition::Match;
 for(const auto mode:{Mode::Held,Mode::Unordered,Mode::Ordered})for(const auto match:{Match::Any,Match::All}) {
  BasicProfile p;BasicBinding b;b.id=901;b.source={SourceKind::Button,0};b.target={TargetKind::Button,0};
  ButtonBehaviorConfig cfg;cfg.action=Action::Chord;cfg.chord={{SourceKind::Button,1},{SourceKind::Button,2}};
  cfg.chord_rule=chord_condition::Rule{mode,match,mode==Mode::Held?0:100*ms};b.button_behavior=cfg;p.bindings.push_back(b);
  CoreProcessor core(p);unsigned seq=0;
  auto send=[&](unsigned t,bool a,bool m,bool n){auto f=frame(++seq,t,a);f.capabilities.button_count=3;f.buttons={a,m,n};return core.process(f,7);};
  send(1,false,false,false);check(!send(2,true,false,false).buttons[0],"primary alone never chord");
  check(bool(send(22,true,true,false).buttons[0])==(match==Match::Any),"any vs all requires selected members");
  check(send(42,true,true,true).buttons[0],"matching chord presses");
  check(send(900,true,true,true).buttons[0],"time window does not expire held chord");
  check(bool(send(901,true,false,true).buttons[0])==(match==Match::Any),"member release follows any/all");
  check(!send(902,false,false,true).buttons[0],"primary release always clears chord");
  send(903,false,false,false);send(910,false,true,true);
  check(bool(send(920,true,true,true).buttons[0])==(mode!=Mode::Ordered),"reverse order rejected only by ordered mode");
  send(930,false,false,false);send(940,true,false,false);
  check(bool(send(1040,true,true,true).buttons[0]),"inclusive combination window");
  send(1050,false,false,false);send(1060,true,false,false);
  check(bool(send(1161,true,true,true).buttons[0])==(mode==Mode::Held),"late members only allowed by held mode");
  send(1170,false,false,false);
  check(bool(send(1180,true,true,true).buttons[0])==(mode!=Mode::Ordered),"same-sample edges cannot establish primary-first order");
  send(1200,false,false,false);send(1210,true,false,false);send(1220,true,true,true);
  const auto released=core.disconnect({frame(1,1,false).identity,7});check(!released.buttons[0],"disconnect releases new chord");
 }
 // Held chords rearm while the primary remains pressed; no all-up gate.
 BasicProfile p;BasicBinding b;b.id=902;b.source={SourceKind::Button,0};b.target={TargetKind::MouseWheel,1};
 ButtonBehaviorConfig cfg;cfg.action=Action::Chord;cfg.chord={{SourceKind::Button,1}};cfg.chord_rule=chord_condition::Rule{};
 b.button_behavior=cfg;p.bindings.push_back(b);
 CoreProcessor wheel(p);unsigned seq=0;
 auto send=[&](unsigned t,bool a,bool m){auto f=frame(++seq,t,a);f.capabilities.button_count=2;f.buttons={a,m};return wheel.process(f,7);};
 send(1,false,false);send(2,true,false);const auto first=send(3,true,true);
 check(!first.events.empty(),"chord wheel emits first edge");check(send(4,true,true).events.empty(),"held chord wheel not repeated");
 send(5,true,false);check(!send(6,true,true).events.empty(),"member re-press emits new chord generation");
 // All unordered members must share one window, not two opposite windows around primary.
 std::vector<chord_condition::Sample> members={{true,10*ms},{true,190*ms}};
 check(!chord_condition::evaluate({Mode::Unordered,Match::All,100*ms},{true,100*ms},members).active,"unordered all uses total spread");
 check(chord_condition::evaluate({Mode::Unordered,Match::Any,100*ms},{true,100*ms},members).active,"unordered any evaluates each pair");
}
int main(){try{configurable_chords();activator_contract();press_hold_boundaries();timelines();core_path();chords();std::cout<<checks<<" button behavior assertions passed\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
