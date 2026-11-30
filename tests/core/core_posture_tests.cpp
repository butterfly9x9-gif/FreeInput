#include "core/core.h"
#include "core/gyro/quaternion_motion/math.h"
#include <iostream>
#include <stdexcept>
#include <limits>
using namespace mapper;using namespace mapper::core;using namespace mapper::core::quaternion_motion;
constexpr std::uint64_t ms=1000000;
void check(bool b,const char* message){if(!b)throw std::runtime_error(message);}
BasicProfile profile(unsigned direction,bool hold=true,TargetKind target=TargetKind::Keyboard){
 BasicProfile p;BasicBinding b;b.id=1;b.source.kind=SourceKind::Gyro;b.target={target,target==TargetKind::Keyboard?87U:0U};
 b.gyro=GyroConfig{};b.gyro->posture=PostureConfig{direction,20,5,hold,16000};p.bindings.push_back(b);return p;
}
struct Fixture {
 CoreProcessor core;std::uint64_t time{},sequence{};Quat pose{};bool accel_valid{true}, accel_frozen{};
 explicit Fixture(BasicProfile p):core(std::move(p)){}
 UnifiedOutputFrame controls(bool button,std::int16_t axis=0){
  time+=ms;input::UnifiedPhysicalInputFrame f;f.valid=true;f.sequence=++sequence;f.timestamp_ns=time;
  f.buttons={button};f.axes={axis};f.capabilities.button_count=1;f.capabilities.axis_count=1;f.capabilities.gyro=f.capabilities.accel=true;
  return core.process(f);
 }
 UnifiedOutputFrame batch(unsigned count,Vec3 rate){
  input::UnifiedPhysicalInputFrame f;f.valid=true;f.sequence=++sequence;f.buttons={false};f.capabilities.button_count=1;f.capabilities.gyro=f.capabilities.accel=true;
  for(unsigned i=0;i<count;++i){
   time+=ms;pose=unit(pose*exp_rotation(rate*.001));input::SensorSample s;
   s.timestamp_ns=time;s.source_report_sequence=sequence;s.timing=input::SensorTiming::DeviceClockAnchored;s.measurement_time=input::SensorMeasurementTime{time,1};
   s.gyro={float(rate.x),float(rate.y),float(rate.z)};auto a=rotate(conjugate(pose),Vec3{0,9.80665,0});s.accel={float(a.x),float(a.y),float(a.z)};f.sensor_samples.push_back(s);
  }
  f.timestamp_ns=f.sensor_timestamp_ns=time;for(auto& sample:f.sensor_samples)sample.source_arrival_timestamp_ns=time;
  return core.process(f);
 }
 UnifiedOutputFrame send(Vec3 rate={},bool button=false,std::uint64_t dt=10*ms){
  time+=dt;pose=unit(pose*exp_rotation(rate*(double(dt)*1e-9)));
  input::UnifiedPhysicalInputFrame f;f.valid=true;f.sequence=++sequence;f.timestamp_ns=time;f.buttons={button};f.capabilities.button_count=1;f.capabilities.gyro=f.capabilities.accel=true;
  input::SensorSample s;s.timestamp_ns=time;s.source_arrival_timestamp_ns=time;s.source_report_sequence=sequence;s.timing=input::SensorTiming::DeviceClockAnchored;s.measurement_time=input::SensorMeasurementTime{time,1};
  s.gyro={float(rate.x),float(rate.y),float(rate.z)};const auto a=accel_frozen?Vec3{0,9.80665,0}:rotate(conjugate(pose),Vec3{0,9.80665,0});s.accel=accel_valid?std::array<float,3>{float(a.x),float(a.y),float(a.z)}:std::array<float,3>{};
  f.sensor_timestamp_ns=time;f.sensor_samples.push_back(s);return core.process(f);
 }
};
bool down(const UnifiedOutputFrame& f){for(const auto& o:f.digital_owners)if(o.physical_down||o.action)return true;return false;}
void directions(){
 const std::array<Vec3,6> rates{{{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,1,0},{0,-1,0}}};
 for(unsigned direction=0;direction<6;++direction){
  Fixture f(profile(direction));f.send();UnifiedOutputFrame out;
  for(int i=0;i<45;++i)out=f.send(rates[direction]);
  check(down(out),"direction threshold never activated");
  for(int i=0;i<25;++i)out=f.send();check(down(out),"stationary posture must stay held");
  for(int i=0;i<4;++i)out=f.send(rates[direction]*-1);check(down(out),"reverse angle below release threshold must stay held");
  for(int i=0;i<6;++i)out=f.send(rates[direction]*-1);check(!down(out),"posture exit must release");
 }
}
void pulses(){
 Fixture f(profile(0,false));f.send();bool fired=false;
 for(int i=0;i<45;++i){auto out=f.send({1,0,0});if(down(out)){fired=true;check(out.digital_owners[0].action!=0&&!out.digital_owners[0].physical_down,"one-shot must use synthetic lease");}}
 check(fired,"one-shot entry not delivered");auto out=f.core.advance_time(f.time+50*ms);f.time+=50*ms;check(!down(out),"one-shot timer must release without reports");
 for(int i=0;i<8;++i)check(!down(f.send()),"one-shot repeated within posture");
 fired=false;
 for(int i=0;i<30;++i)fired|=down(f.send({1,0,0}));check(fired,"same-direction gesture must retrigger without returning");
}
void clutch_lifecycle(){
 auto p=profile(0);p.gyro_clutch=GyroClutchConfig{{SourceKind::Button,0},{}};p.gyro_clutch->settings.mode=gyro_clutch::Mode::HoldOn;
 Fixture f(p);f.send();UnifiedOutputFrame out;for(int i=0;i<45;++i)out=f.send({1,0,0});check(!down(out),"hold-on gate leaked");
 check(down(f.send({},true)),"clutch must not recenter posture");check(!down(f.send({},false)),"clutch release must release output");check(down(f.send({},true)),"held posture must reactivate on clutch");
 check(!down(f.core.recalibrate_gyro()),"recalibration must immediately release posture");check(!down(f.send({},true)),"recalibration must establish new neutral");
 for(int i=0;i<45;++i)out=f.send({1,0,0},true);check(down(out),"new neutral allows rotation");
 check(!down(f.core.replace_profile(p)),"profile reload releases posture");check(!down(f.send({},true)),"reload must not replay old pose");
 for(int i=0;i<45;++i)out=f.send({1,0,0},true);check(down(out),"pose after reload");
 check(!down(f.core.disconnect({})),"disconnect release");
 Fixture no_accel(profile(0));no_accel.accel_valid=false;for(int i=0;i<60;++i)out=no_accel.send({1,0,0});check(down(out),"gyro gesture must work without accelerometer");
}
void composition(){
 auto p=profile(0,true,TargetKind::Axis);BasicBinding b;b.id=2;b.source={SourceKind::Axis,0};b.target={TargetKind::Axis,0};p.bindings.push_back(b);p.axis_compositions.push_back({{TargetKind::Axis,0},{TargetKind::Axis,1}});
 Fixture combined(p);combined.send();for(int i=0;i<45;++i)combined.send({1,0,0});
 check(combined.controls(false,8000).axes[0]==24000,"posture axis must compose with independent physical axis");
 // A neutral inactive posture contributes nothing; ordinary owner is preserved.
 Fixture f(profile(0,true,TargetKind::Button));f.send();UnifiedOutputFrame out;for(int i=0;i<45;++i)out=f.send({1,0,0});check(out.buttons[0],"button posture");
 Fixture axis(profile(0,false,TargetKind::Axis));axis.send();bool saw=false;for(int i=0;i<45;++i){out=axis.send({1,0,0});saw|=out.axes[0]==16000;}check(saw,"axis pulse amount");out=axis.core.advance_time(axis.time+100*ms);check(out.axes[0]==0,"axis pulse timer release");
 auto shared=profile(0);BasicBinding key;key.id=2;key.source={SourceKind::Button,0};key.target={TargetKind::Keyboard,87};shared.bindings.push_back(key);Fixture both(shared);both.send({},true);for(int i=0;i<45;++i)both.send({1,0,0},true);for(int i=0;i<45;++i)out=both.send({-1,0,0},true);check(down(out),"posture released another key owner");for(const auto& event:out.events)check(event.pressed,"shared key spuriously released");
}
void no_imu_clutch(){
 for(auto target:{TargetKind::Keyboard,TargetKind::Axis})for(auto mode:{gyro_clutch::Mode::HoldOn,gyro_clutch::Mode::HoldOff})for(auto input_kind:{SourceKind::Button,SourceKind::Axis}){
  auto p=profile(0,true,target);p.gyro_clutch=GyroClutchConfig{{input_kind,0},{}};p.gyro_clutch->settings.mode=mode;
  Fixture f(p);f.send();for(int i=0;i<45;++i)f.send({1,0,0});
  const auto active=[&](const UnifiedOutputFrame& out){return target==TargetKind::Axis?out.axes.at(0)==16000:down(out);};
  check(active(f.controls(true,32767))==(mode==gyro_clutch::Mode::HoldOn),"clutch press without IMU");
  check(active(f.controls(false,0))==(mode==gyro_clutch::Mode::HoldOff),"clutch release without IMU");
  check(active(f.controls(true,32767))==(mode==gyro_clutch::Mode::HoldOn),"clutch must preserve fixed neutral");
 }
}
void pulse_clutch_no_retrigger(){
 auto p=profile(0,false);p.gyro_clutch=GyroClutchConfig{{SourceKind::Button,0},{}};p.gyro_clutch->settings.mode=gyro_clutch::Mode::HoldOn;
 Fixture f(p);f.send({},true);UnifiedOutputFrame out;
 for(int i=0;i<40;++i){out=f.send({1,0,0},true);if(down(out))break;}
 check(down(out),"pulse clutch fixture");const auto action=out.digital_owners[0].action;
 check(!down(f.controls(false)),"pulse gate off");out=f.controls(true);
 check(out.digital_owners[0].action==action,"clutch must not issue a second synthetic occurrence for one entry");
}
void accel_health(){
 Fixture frozen(profile(0));frozen.accel_frozen=true;frozen.send();UnifiedOutputFrame out;
 for(int i=0;i<120;++i)out=frozen.send({2,0,0});
 check(down(out),"gesture must not depend on frozen acceleration");
 for(int i=0;i<30;++i)check(down(frozen.send({2,0,0})),"gyro-only hold remains active");
 Fixture missing(profile(0));missing.send();for(int i=0;i<45;++i)missing.send({1,0,0});
 auto f=missing.core.input_state().sources().begin()->second.current;f.sequence++;f.timestamp_ns+=ms;f.sensor_timestamp_ns=0;f.sensor_samples.clear();f.capabilities.accel=false;
 check(down(missing.core.process(f)),"losing accelerometer must not affect body-axis gestures");
}
void batches_and_releases(){
 Fixture f(profile(0,false));f.send();auto out=f.batch(200,{3,0,0});check(down(out),"large batch must deliver posture entry");
 auto stopped=f.core.shutdown();check(!down(stopped)&&!f.core.next_deadline(),"shutdown cancels pulse and timer");
 for(unsigned lifecycle=0;lifecycle<3;++lifecycle){
  auto p=profile(0,false);Fixture q(p);q.send();out=q.batch(200,{3,0,0});check(down(out),"pulse fixture entry");
  out=lifecycle==0?q.core.disconnect({}):lifecycle==1?q.core.replace_profile(p):q.core.reset();
  check(!down(out)&&!q.core.next_deadline(),"lifecycle retained pulse/timer");
 }
 Fixture invalid(profile(0));invalid.send();for(int i=0;i<45;++i)invalid.send({1,0,0});invalid.accel_valid=false;check(down(invalid.send()),"invalid acceleration does not affect gesture hold");
 Fixture badrate(profile(0));badrate.send();for(int i=0;i<45;++i)badrate.send({1,0,0});
 auto report=badrate.core.input_state().sources().begin()->second.current;report.sequence++;report.timestamp_ns+=ms;report.sensor_timestamp_ns=report.timestamp_ns;
 auto& sample=report.sensor_samples[0];sample.timestamp_ns=sample.source_arrival_timestamp_ns=report.timestamp_ns;sample.measurement_time->timestamp_ns=report.timestamp_ns;sample.gyro[0]=std::numeric_limits<float>::quiet_NaN();
 check(!down(badrate.core.process(report)),"invalid gyro must release held posture");
}
void gesture_windows(){
 for(double window:{1.,2.,5.}){
  posture::Config c;c.window_seconds=window;c.hold=false;posture::State s;s.begin();
  const float slow=float(10/window*std::numbers::pi/180);
  for(int i=1;i<=int(window*400);++i)s.advance(c,{slow,0,0},.01,i*10*ms);
  check(s.generation()==0,"old samples must expire before slow motion accumulates a trigger");
  s.begin();const float fast=float(30/window*std::numbers::pi/180);
  for(int i=1;i<=int(window*200);++i)s.advance(c,{fast,0,0},.01,i*10*ms);
  check(s.generation()>=2,"successive gestures within window must repeat without return");
 }
 posture::Config c;c.hold=true;c.hysteresis_deg=30;posture::validate(c);
 posture::State s;s.begin();for(int i=0;i<60;++i)s.advance(c,{1,0,0},.01,10*ms*(i+1));
 check(s.output(),"hold triggered");for(int i=0;i<1000;++i)s.advance(c,{0,0,0},.01,700*ms+i*10*ms);
 check(s.output(),"hold survives detection-window expiry");
 for(int i=0;i<54;++i)s.advance(c,{-1,0,0},.01,11'000*ms+i*10*ms);
 check(!s.output(),"independent reverse release angle works above trigger angle");
}
int main(){try{gesture_windows();directions();pulses();clutch_lifecycle();composition();no_imu_clutch();batches_and_releases();accel_health();pulse_clutch_no_retrigger();std::cout<<"Posture PASS\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
