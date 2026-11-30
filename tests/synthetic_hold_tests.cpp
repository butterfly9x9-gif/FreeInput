#include "output/synthetic_hold.h"
#include "output/runtime.h"
#include "core/core.h"
#include <iostream>
#include <stdexcept>
using mapper::output::SyntheticHolds;
constexpr std::uint64_t ms=1000000;
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
struct Sink:mapper::output::SessionAdapter {
 std::uint64_t& now;std::vector<mapper::core::UnifiedOutputFrame> frames;bool reject{};
 explicit Sink(std::uint64_t& time):now(time){}
 mapper::output::Status open()override{return mapper::output::Status::Ok;}
 mapper::output::Capabilities capabilities()const override{return {mapper::output::all_families,16,16,1};}
 mapper::output::Status submit_delivery(const mapper::output::Delivery& d)override{now+=3*ms;if(reject)return mapper::output::Status::Error;frames.push_back(d.frame);return mapper::output::Status::Ok;}
 mapper::output::Status drain(std::chrono::milliseconds)override{return mapper::output::Status::Ok;}
 void cancel()noexcept override{} void close()noexcept override{}
};
void worker_test(){using namespace mapper;using namespace output;
 for(auto kind:{core::DigitalDeliveryTarget::Kind::Button,core::DigitalDeliveryTarget::Kind::Keyboard,core::DigitalDeliveryTarget::Kind::MouseButton}){
  std::uint64_t now=100*ms;auto sink=std::make_shared<Sink>(now);OutputRuntime runtime(32,WorkerMode::External,[&]{return now;},20*ms);
  check(runtime.start({{{1,all_families,sink}}})==Status::Ok,"worker start");
  core::UnifiedOutputFrame frame;frame.valid=true;frame.digital_ownership_valid=true;
  core::DigitalDeliveryTarget target{kind,0,{}};frame.digital_owners={{1,11,target,false}};
  check(runtime.enqueue(frame).status==Status::Ok,"worker admission");now=500*ms;check(runtime.pump_one(),"worker submission");
  const auto delivered=now;frame.digital_owners[0].action=0;runtime.enqueue(frame);runtime.pump_one();
  now=delivered+20*ms-1;check(!runtime.pump_one(),"release deadline started before successful return");
  now=delivered+20*ms;check(runtime.pump_one(),"worker deadline without new input");
  const auto& last=sink->frames.back();
  if(kind==core::DigitalDeliveryTarget::Kind::Button)check(!last.buttons[0],"virtual release");
  else check(last.events.size()==1&&!last.events[0].pressed,"desktop release edge");
  frame.digital_owners={{1,12,target,false},{2,0,target,true}};runtime.enqueue(frame);runtime.pump_one();
  frame.digital_owners[0].action=0;runtime.enqueue(frame);runtime.pump_one();now+=20*ms;runtime.pump_one();
  if(kind==core::DigitalDeliveryTarget::Kind::Button)check(sink->frames.back().buttons[0],"lease released physical owner");
  else check(sink->frames.back().events.empty(),"lease released physical desktop owner");
  check(runtime.finish({.valid=true})==Status::Ok,"finish cancels owners immediately");
 }
}
// Direction leases use the production worker, preserving the other hat bits.
void hat_worker_test(){using namespace mapper;using namespace output;using K=core::DigitalDeliveryTarget::Kind;
 for(bool hid:{false,true}){
  std::uint64_t now=0;auto sink=std::make_shared<Sink>(now);OutputRuntime runtime(32,WorkerMode::External,[&]{return now;},20*ms);
  check(runtime.start({{{1,all_families,sink}}})==Status::Ok,"hat worker start");
  core::DigitalDeliveryTarget up{K::Hat,0,{},1},right{K::Hat,0,{},2};
  if(hid){up.hid=core::HidOutputSelector{0,{1,0x39,1,0,{}}};right.hid=up.hid;}
  core::UnifiedOutputFrame f;f.valid=true;f.digital_ownership_valid=true;
  if(hid)f.hid_fields.push_back({*up.hid,core::HidOutputKind::Hat,0});else f.hats={0};
  auto value=[&](){const auto& out=sink->frames.back();return hid?out.hid_fields.at(0).value:int(out.hats.at(0));};
  f.digital_owners={{1,101,up,false},{2,0,right,true}};
  check(runtime.enqueue(f).status==Status::Ok,"hat owner admission");check(runtime.pump_one(),"hat submitted");
  check(value()==3,"hat synthetic and physical form diagonal");auto delivered=now;
  f.digital_owners[0].action=0;runtime.enqueue(f);runtime.pump_one();
  now=delivered+20*ms-1;check(!runtime.pump_one(),"hat early deadline");
  now=delivered+20*ms;check(runtime.pump_one(),"hat release deadline");check(value()==2,"hat expiry preserved right owner");
  f.digital_owners={{1,102,up,false},{2,0,right,true},{3,0,up,true}};runtime.enqueue(f);runtime.pump_one();
  check(value()==3,"same direction physical owner retained");
  f.digital_owners[0].action=0;runtime.enqueue(f);runtime.pump_one();now+=30*ms;runtime.pump_one();
  check(value()==3,"queued short must not release physical direction");
  f.reset_digital_leases=true;f.digital_owners.clear();runtime.enqueue(f);runtime.pump_one();check(value()==0,"disconnect clears hat owners and pending leases");
  check(runtime.finish({.valid=true})==Status::Ok,"hat worker stop");
 }
}
void delivery_lifecycle_test(){using namespace mapper;using namespace output;
 for(auto kind:{core::DigitalDeliveryTarget::Kind::Button,core::DigitalDeliveryTarget::Kind::Keyboard,core::DigitalDeliveryTarget::Kind::MouseButton,core::DigitalDeliveryTarget::Kind::Hat}){
  for(unsigned gap:{5U,10U,20U,30U,40U,50U,80U,100U}){
   DigitalDelivery delivery(20*ms);core::DigitalDeliveryTarget target{kind,1,{}};if(kind==core::DigitalDeliveryTarget::Kind::Hat)target.hat_mask=2;
   core::UnifiedOutputFrame frame;frame.valid=true;frame.digital_ownership_valid=true;
   frame.digital_owners={{1,101,target,false},{2,0,target,false}};
   delivery.observe(frame);delivery.prepare(frame,0);check(!delivery.deadline(),"pending submit falsely acknowledged");
   delivery.committed(3*ms);check(delivery.deadline()==23*ms,"delivery-based deadline");
   bool last=true;std::vector<std::pair<std::uint64_t,bool>> edges{{3*ms,true}};
   for(unsigned t=4;t<=180;++t){
    frame.digital_owners[0].action=0;frame.digital_owners[1].action=t==3+gap?102:0;
    frame.events.clear();delivery.observe(frame,t*ms);delivery.prepare(frame,t*ms);
    bool down=last;if(kind==core::DigitalDeliveryTarget::Kind::Button)down=frame.buttons[1];
    else if(kind==core::DigitalDeliveryTarget::Kind::Hat)down=frame.hats[1]!=0;
    else for(const auto& event:frame.events)down=event.pressed;
    if(down!=last){edges.push_back({t*ms,down});last=down;}
    delivery.committed(t*ms);
   }
   check(edges.size()==4,"two logical actions must produce two down/up pairs");
   check(edges[0].second&&!edges[1].second&&edges[2].second&&!edges[3].second,"action edge order");
   check(edges[1].first-edges[0].first>=20*ms && edges[3].first-edges[2].first>=20*ms,"minimum down visibility");
   check(edges[2].first-edges[1].first>=20*ms,"minimum released visibility");
   check(!delivery.deadline(),"completed sequence remains scheduled");
   frame.digital_owners={{3,103,target,false}};frame.events.clear();delivery.observe(frame,200*ms);delivery.prepare(frame,200*ms);delivery.committed(200*ms);
   frame.digital_owners.clear();frame.events.clear();delivery.observe(frame,201*ms);delivery.prepare(frame,201*ms);
   check(!delivery.deadline(),"disconnect retained source lease");
   if(kind==core::DigitalDeliveryTarget::Kind::Button)check(!frame.buttons[1],"disconnect retained button");
   else if(kind==core::DigitalDeliveryTarget::Kind::Hat)check(!frame.hats[1],"disconnect retained direction");
   else check(frame.events.size()==1&&!frame.events[0].pressed,"disconnect missing desktop release");
   delivery.committed(201*ms);
   frame.digital_owners={{4,104,target,false}};delivery.observe(frame,230*ms);delivery.prepare(frame,230*ms);delivery.committed(230*ms);
   frame.reset_digital_leases=true;frame.digital_owners.clear();frame.events.clear();delivery.observe(frame,231*ms);delivery.prepare(frame,231*ms);
   check(!delivery.deadline(),"profile/stop reset retained sequence");
  }
 }
}
void ordinary_profile_transition(){using namespace mapper;using namespace core;using namespace output;
 std::uint64_t now=100*ms;auto sink=std::make_shared<Sink>(now);OutputRuntime runtime(32,WorkerMode::External,[&]{return now;});
 check(runtime.start({{{1,all_families,sink}}})==Status::Ok,"transition worker start");
 BasicProfile profile;BasicBinding binding;binding.id=1;binding.source={SourceKind::Button,0};binding.target={TargetKind::Button,0};
 ButtonBehaviorConfig behavior;behavior.action=button_behavior::Action::Tap;binding.button_behavior=behavior;profile.bindings.push_back(binding);
 CoreProcessor core(profile);
 const auto submit=[&](UnifiedOutputFrame f){for(auto& prefix:f.ordered_prefix){runtime.enqueue(prefix,FramePolicy::Barrier);runtime.pump_one();}f.ordered_prefix.clear();runtime.enqueue(f,FramePolicy::Barrier);runtime.pump_one();};
 input::UnifiedPhysicalInputFrame source{};source.valid=true;source.capabilities.button_count=1;source.buttons={true};source.sequence=1;source.timestamp_ns=ms;
 submit(core.process(source,7));source.buttons[0]=false;source.sequence=2;source.timestamp_ns=2*ms;submit(core.process(source,7));
 check(sink->frames.back().buttons[0],"tap did not reach worker");
 profile.bindings[0].button_behavior.reset();submit(core.replace_profile(profile));
 source.buttons[0]=true;source.sequence=3;source.timestamp_ns=3*ms;submit(core.process(source,7));
 check(sink->frames.back().buttons[0],"old pulse target masks new ordinary Profile press");
 source.buttons[0]=false;source.sequence=4;source.timestamp_ns=4*ms;submit(core.process(source,7));
 check(!sink->frames.back().buttons[0],"ordinary release acquired synthetic hold");
 profile.numbered_passthrough=true;profile.bindings[0].button_behavior=behavior;submit(core.replace_profile(profile));
 source.buttons[0]=true;source.sequence=5;source.timestamp_ns=5*ms;submit(core.process(source,7));
 check(sink->frames.back().buttons[0],"advanced target suppressed numbered physical pass-through");
 profile.bindings.clear();submit(core.replace_profile(profile));
 check(sink->frames.back().buttons[0],"pass-through-only Profile lost physical owner");
 check(runtime.finish({.valid=true})==Status::Ok,"transition finish");
}
void failed_delivery_test(){using namespace mapper;using namespace output;
 std::uint64_t now=ms;auto sink=std::make_shared<Sink>(now);sink->reject=true;
 OutputRuntime runtime(8,WorkerMode::External,[&]{return now;});
 check(runtime.start({{{1,all_families,sink}}})==Status::Ok,"failure start");
 core::UnifiedOutputFrame f;f.valid=true;f.digital_ownership_valid=true;
 f.digital_owners={{7,8,{core::DigitalDeliveryTarget::Kind::Button,0,{}},false}};
 check(runtime.enqueue(f).status==Status::Ok&&runtime.pump_one(),"failure delivery attempted");
 check(runtime.stats().failure.status==Status::Error,"backend error was swallowed");
 check(runtime.shutdown(ShutdownMode::Cancel)==Status::Cancelled,"failure cleanup");
 auto trace=runtime.stats().lease_trace;bool cancelled=false;
 for(const auto& row:trace){check(row.event.kind!=SyntheticHolds::EventKind::Delivered,"failed backend acknowledged lease");cancelled|=row.event.kind==SyntheticHolds::EventKind::Cancelled;}
 check(cancelled,"failed delivery owner not cancelled");
 sink->reject=false;check(runtime.start({{{1,all_families,sink}}})==Status::Ok,"backend reinitialization");
 f.digital_owners.clear();runtime.enqueue(f);runtime.pump_one();
 check(sink->frames.back().buttons.empty(),"old lease survived reinitialization");
 check(runtime.finish({.valid=true})==Status::Ok,"restart finish");
}
void suppressed_down_test(){using namespace mapper;using namespace output;
 DigitalDelivery delivery;core::UnifiedOutputFrame f;f.valid=true;f.digital_ownership_valid=true;
 f.digital_owners={{1,2,{core::DigitalDeliveryTarget::Kind::Keyboard,65,{}},false}};
 delivery.observe(f,ms);delivery.prepare(f,ms);
 delivery.committed(2*ms,std::span<const core::OutputEvent>{});
 check(!delivery.deadline(),"suppressed down falsely started lease");
 f.events.clear();delivery.prepare(f,3*ms);
 check(f.events.size()==1&&f.events[0].pressed,"unsubmitted down was lost instead of retried");
 delivery.committed(4*ms,std::span<const core::OutputEvent>{f.events});
 check(delivery.deadline()==104*ms,"native completion must start lease");
}
void distinct_action_edges(){using namespace mapper;using namespace output;
 DigitalDelivery delivery;core::UnifiedOutputFrame f;f.valid=true;f.digital_ownership_valid=true;
 core::DigitalDeliveryTarget target{core::DigitalDeliveryTarget::Kind::Button,0,{}};
 f.digital_owners={{1,11,target,false}};delivery.observe(f,0);delivery.prepare(f,0);delivery.committed(0);
 f.digital_owners[0].action=12;delivery.observe(f,10*ms);delivery.prepare(f,10*ms);delivery.committed(10*ms);
 delivery.prepare(f,100*ms);check(!f.buttons[0],"second action merged with first: missing release boundary");delivery.committed(100*ms);
 delivery.prepare(f,140*ms);check(f.buttons[0],"queued second action missing new down");delivery.committed(140*ms);
 delivery.prepare(f,240*ms);check(!f.buttons[0],"second action final release missing");delivery.committed(240*ms);
}
void physical_and_cohort_sequence(){using namespace mapper;using namespace output;
 DigitalDelivery d;core::UnifiedOutputFrame f;f.valid=true;f.digital_ownership_valid=true;
 core::DigitalDeliveryTarget t{core::DigitalDeliveryTarget::Kind::Button,0,{}};
 f.digital_owners={{1,11,t,false,99},{2,12,t,false,99},{3,0,t,true}};
 d.observe(f,0);d.prepare(f,0);d.committed(0);check(!d.deadline(),"physical hold falsely acknowledged queued tap");
 f.digital_owners[2].physical_down=false;f.digital_owners[0].action=f.digital_owners[1].action=0;
 d.observe(f,10*ms);d.prepare(f,10*ms);check(!f.buttons[0],"physical release must precede queued synthetic down");d.committed(10*ms);
 d.prepare(f,50*ms);check(f.buttons[0],"queued tap did not resume");d.committed(50*ms);
 d.prepare(f,150*ms);check(!f.buttons[0],"same physical decision subscribers were replayed twice");d.committed(150*ms);
 check(!d.deadline(),"completed cohort retained deadline");
 f.digital_owners={{4,20,t,false}};d.observe(f,200*ms);d.prepare(f,200*ms);d.committed(200*ms);
 f.digital_owners[0].action=21;d.observe(f,210*ms);d.prepare(f,210*ms);d.committed(210*ms);
 d.prepare(f,500*ms);check(!f.buttons[0],"late wake skipped released state");d.committed(500*ms);
 check(d.deadline()==540*ms,"low interval must start at actual successful release");
 d.prepare(f,540*ms);check(f.buttons[0],"late second action missing");d.committed(540*ms);
 f.reset_digital_leases=true;f.digital_owners.clear();d.observe(f,541*ms);d.prepare(f,541*ms);check(!f.buttons[0]&&!d.deadline(),"stop must cancel queued and active actions immediately");
}
void core_decision_cohorts(){using namespace mapper;using namespace core;
 BasicProfile p;BasicBinding press;press.id=1;press.source={SourceKind::Button,0};press.target={TargetKind::Button,0};
 ButtonBehaviorConfig behavior;behavior.action=button_behavior::Action::Press;behavior.timing.arbitration=button_behavior::Arbitration::Exclusive;behavior.timing.hold_ns=200*ms;press.button_behavior=behavior;
 p.bindings.push_back(press);auto tap=press;tap.id=2;tap.button_behavior->action=button_behavior::Action::Tap;p.bindings.push_back(tap);
 auto hold=press;hold.id=3;hold.target.channel=1;hold.button_behavior->action=button_behavior::Action::Hold;p.bindings.push_back(hold);
 CoreProcessor processor(p);input::UnifiedPhysicalInputFrame source{};source.valid=true;source.capabilities.button_count=1;source.buttons={true};source.sequence=1;source.timestamp_ns=ms;
 processor.process(source,7);source.buttons[0]=false;source.sequence=2;source.timestamp_ns=100*ms;auto f=processor.process(source,7);
 std::vector<DigitalDeliveryOwner> pulses;for(const auto& o:f.digital_owners)if(o.action)pulses.push_back(o);
 check(pulses.size()==2,"Press fallback and explicit Tap must both subscribe to Short decision");
 check(pulses[0].owner!=pulses[1].owner&&pulses[0].action!=pulses[1].action,"different bindings lost output ownership");
 check(pulses[0].gesture&&pulses[0].gesture==pulses[1].gesture,"same physical decision split into duplicate output actions");
 const auto previous=pulses[0].gesture;
 source.buttons[0]=true;source.sequence=3;source.timestamp_ns=110*ms;processor.process(source,7);
 source.buttons[0]=false;source.sequence=4;source.timestamp_ns=120*ms;f=processor.process(source,7);
 for(const auto& o:f.digital_owners)if(o.action)check(o.gesture!=previous,"next physical decision reused old occurrence");
 source.buttons[0]=true;source.sequence=1;source.timestamp_ns=121*ms;processor.process(source,8);
 source.buttons[0]=false;source.sequence=2;source.timestamp_ns=130*ms;f=processor.process(source,8);
 for(const auto& o:f.digital_owners)if(o.action)check(o.gesture!=previous,"another source inherited decision history");
}
void immediate_regular_press_rearm(){using namespace mapper;using namespace core;
 BasicProfile p;BasicBinding press;press.id=1;press.source={SourceKind::Button,0};press.target={TargetKind::Button,0};
 ButtonBehaviorConfig behavior;behavior.action=button_behavior::Action::Press;behavior.timing.arbitration=button_behavior::Arbitration::Exclusive;behavior.timing.hold_ns=200*ms;press.button_behavior=behavior;p.bindings.push_back(press);
 auto hold=press;hold.id=2;hold.target.channel=1;hold.button_behavior->action=button_behavior::Action::Hold;p.bindings.push_back(hold);
 CoreProcessor processor(p);input::UnifiedPhysicalInputFrame source{};source.valid=true;source.capabilities.button_count=1;source.buttons={false};source.sequence=1;source.timestamp_ns=0;processor.process(source,7);
 const auto edge=[&](bool down,std::uint64_t at){source.buttons[0]=down;source.sequence++;source.timestamp_ns=at;return processor.process(source,7);};
 edge(true,ms);auto first=edge(false,51*ms);std::uint64_t first_action{};for(const auto& o:first.digital_owners)if(o.action)first_action=o.action;
 check(first_action,"first regular short action missing");
 // The next Down may arrive at the same timestamp as the prior Up. It must
 // establish a fresh generation even though the first 1 ms Core pulse and
 // the synthetic Output action are still alive.
 auto rearmed=edge(true,51*ms);for(const auto& o:rearmed.digital_owners)check(!o.action,"fresh Down relabelled the prior short action");
 auto second=edge(false,101*ms);std::uint64_t second_action{};for(const auto& o:second.digital_owners)if(o.action)second_action=o.action;
 check(second_action&&second_action!=first_action,"immediate next physical cycle reused or lost the completed gesture");
 edge(true,111*ms);auto before=processor.advance_time(310*ms);bool b_before{};for(const auto& o:before.digital_owners)if(o.target.channel==1)b_before|=o.physical_down;check(!b_before,"old hold deadline contaminated new generation");
 auto at=processor.advance_time(311*ms);bool b_at{};for(const auto& o:at.digital_owners)if(o.target.channel==1)b_at|=o.physical_down;check(b_at,"new generation hold deadline missing");edge(false,411*ms);
}
void tap_and_double_contract(){using namespace mapper::core::button_behavior;
 for(auto mode:{Arbitration::Independent,Arbitration::Exclusive}){
  Config c;c.arbitration=mode;c.tap=true;c.hold_ns=200*ms;
  for(unsigned duration:{20U,50U,100U,150U,199U,200U,201U,250U,500U}){
   Engine e(c);e.update(true,true,false,false,0);e.update(true,false,false,false,duration*ms);
   check(e.output().tap==(duration<200),"tap-only must respect hold threshold even without Hold subscriber");check(!e.output().hold,"tap-only generated unconfigured hold");
  }
  c.hold=c.double_click=true;c.double_ns=190*ms;Engine e(c);
  e.update(true,true,false,false,0);e.update(true,false,false,false,20*ms);e.finish_pulses();
  e.update(true,true,false,false,210*ms);check(e.output().double_click,"inclusive double boundary");e.finish_pulses();e.advance(500*ms);
  check(!e.output().hold,"second double press converted into hold");e.update(true,false,false,false,510*ms);check(!e.output().tap,"double release emitted another tap");
 }
}
int main(){try{ distinct_action_edges(); physical_and_cohort_sequence(); tap_and_double_contract(); core_decision_cohorts(); immediate_regular_press_rearm();
 worker_test();
 hat_worker_test();
 delivery_lifecycle_test();
 ordinary_profile_transition();
 failed_delivery_test();
 suppressed_down_test();
 SyntheticHolds candidate;candidate.request(1,1,1);candidate.delivered(1,10*ms);
 check(candidate.deadline()==110*ms,"100ms policy delivery origin");
 SyntheticHolds h(20*ms);
 h.request(1,10,20);check(!h.deadline(),"queue admission must not start deadline");
 h.expire(1000*ms);check(h.holds(20),"pending delivery expired before submission");
 h.delivered(1,1000*ms);check(h.deadline()==1020*ms,"successful delivery origin");
 h.delivered(1,1010*ms);check(h.deadline()==1020*ms,"repeat frame extended lease");
 h.expire(1020*ms-1);check(h.holds(20),"early expiry");h.expire(1020*ms);check(!h.holds(20),"expiry");
 for(unsigned gap:{5U,10U,20U,30U}){
  h.clear();h.request(1,10,20);h.delivered(1,0);
  h.expire(gap*ms);h.request(2,11,20);h.delivered(2,gap*ms);
  h.expire(std::max(20U,gap)*ms);check(h.holds(20),"earlier lease released later owner");
  h.expire((gap+20)*ms);check(!h.holds(20),"overlap final release lost");
 }
 h.request(3,10,20);h.request(4,11,21);h.delivered(3,0);h.delivered(4,0);
 h.cancel_source(10);check(!h.holds(20)&&h.holds(21),"source cancellation crossed owners");
 h.clear();check(!h.deadline()&&!h.size(),"shutdown not immediate");
 h.request(5,12,22);h.cancel(5);check(!h.size(),"failed submit cancellation");
 std::cout<<"SYNTHETIC_HOLD_OWNERSHIP_AND_PRODUCTION_WORKER_PASS (controlled clock, recording backend)\n";
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
