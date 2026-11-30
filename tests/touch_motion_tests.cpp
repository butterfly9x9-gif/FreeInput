#include "core/touch/motion.h"
#include "core/core.h"
#include <iostream>
#include <stdexcept>
using namespace mapper::core::touch;
static void check(bool v,const char* m){if(!v)throw std::runtime_error(m);}
int main(){
 Rect r{.1,.2,.4,.5};r.validate();check(r.contains(.2,.3)&&!r.contains(.9,.3),"region bounds");
 MotionConfig c;c.validate();MotionTracker t;
 check(t.update(c,.5,.5,1).dx==0,"first sample neutral");
 auto a=t.update(c,.65,.5,20'000'001);check(a.swipe==2 && a.stick_x>.99 && a.flick_radians>1,"right motion");
 check(t.update(c,.7,.5,40'000'001).swipe==0,"swipe once");
 t.release();c.flick_mode=MotionConfig::FlickMode::Speed;c.minimum_flick_speed=20;t.update(c,.5,.5,1);
 a=t.update(c,.65,.5,20'000'001);check(a.flick_radians==0 && a.dx>0,"gate affects flick only");
 a=t.update(c,.8,.5,25'000'001);check(a.flick_radians>1,"fast motion enables flick");
 a=t.update(c,.801,.5,30'000'001);check(a.flick_radians==0,"slow continuation suppressed");
 a=t.update(c,.95,.5,35'000'001);check(a.flick_radians==0,"speed reentry cannot replay absolute turn");
 a=t.update(c,.9,.5,500'000'001);check(a.dx==0&&a.flick_radians==0,"gap resets without jump");
 a=t.update(c,.95,.5,400'000'001);check(a.dx==0,"backwards time resets");
 {
 MotionConfig g;g.region={.1,.2,.8,.4};g.geometry=MotionConfig::Geometry::FixedEdge;g.center_size=.2;
 MotionTracker tracker;auto result=tracker.update(g,.9,.4,1);
 check(result.stick_x>.999,"fixed center produces full output on first edge contact");
 result=tracker.update(g,.54,.4,20'000'001);check(result.stick_x==0,"fixed center deadzone");
 result=tracker.update(g,.74,.4,40'000'001);check(std::abs(result.stick_x-.5)<1e-6,"deadzone rescales remaining range");
 result=tracker.update(g,.9,.6,60'000'001);check(std::abs(std::hypot(result.stick_x,result.stick_y)-1)<1e-6,"rectangle corner full unit vector");
 g.geometry=MotionConfig::Geometry::FloatingEdge;g.center_size=0;tracker.release();tracker.update(g,.2,.3,1);
 result=tracker.update(g,.9,.3,20'000'001);check(result.stick_x>.999,"offcenter origin reaches right edge");
 result=tracker.update(g,.1,.3,40'000'001);check(result.stick_x<-.999,"offcenter origin reaches nearer left edge");
 tracker.release();result=tracker.update(g,.8,.5,60'000'001);check(result.stick_x==0&&result.stick_y==0,"every new contact resets origin");
 result=tracker.update(g,.8,.6,80'000'001);check(result.stick_y>.999,"new origin uses new edge distance");
 g.geometry=MotionConfig::Geometry::FloatingRadius;g.stick_radius=.1;tracker.release();tracker.update(g,.5,.4,1);
 result=tracker.update(g,.55,.4,20'000'001);check(std::abs(result.stick_x-.5)<1e-6,"fixed radius scales displacement");
 g.flick_mode=MotionConfig::FlickMode::Speed;g.minimum_flick_speed=1;tracker.release();tracker.update(g,.5,.4,1);
 result=tracker.update(g,.55,.4,20'000'001);check(result.flick_radians>1,"speed flick does not require reaching stick edge");
 result=tracker.update(g,.55,.3,40'000'001);check(result.flick_radians==0,"speed flick never sweeps after activation");
 g.flick_mode=MotionConfig::FlickMode::Stick;g.minimum_flick_speed=100;tracker.release();tracker.update(g,.5,.4,1);
 result=tracker.update(g,.6,.4,20'000'001);check(result.flick_radians>1,"stick flick ignores speed gate");
 result=tracker.update(g,.5,.3,40'000'001);check(result.flick_radians < -1,"stick flick sweeps along edge");
 }
 {
 MotionConfig g;g.shape=MotionConfig::Shape::Circle;g.stick_radius=.2;g.center_size=.25;
 MotionTracker tracker;tracker.update(g,.5,.5,1);
 auto horizontal=tracker.update(g,.55,.5,20'000'001);
 auto vertical=tracker.update(g,.5,.6,40'000'001);
 check(std::abs(horizontal.stick_x-vertical.stick_y)<1e-6,"circle equal rendered distance has equal output");
 check(tracker.update(g,.52,.5,60'000'001).stick_x==0,"circular center suppresses horizontal jitter");
 check(tracker.update(g,.5,.54,80'000'001).stick_y==0,"circular center suppresses equal vertical jitter");
 g.shape=MotionConfig::Shape::Region;g.region={.1,.2,.8,.4};g.geometry=MotionConfig::Geometry::FixedEdge;tracker.release();
 horizontal=tracker.update(g,.7,.4,1);vertical=tracker.update(g,.5,.5,20'000'001);
 check(std::abs(horizontal.stick_x-vertical.stick_y)<1e-6,"region shape follows region aspect ratio");
 g.shape=MotionConfig::Shape::Circle;tracker.release();
 auto first=tracker.update(g,.9,.4,1);
 check(first.flick_radians>1.5,"fixed-center flick emits on initial edge contact");
 check(tracker.update(g,.9,.4,20'000'001).flick_radians==0,"fixed-center flick never repeats stationary angle");
 check(tracker.update(g,.5,.2,40'000'001).flick_radians < -1.5,"fixed-center flick edge sweep");
 check(tracker.update(g,.9,.4,400'000'001).flick_radians==0,"fixed flick must not replay after timestamp gap");
 check(tracker.update(g,.9,.4,420'000'001).flick_radians==0,"fixed flick gap requires neutral before rearming");
 tracker.release();check(tracker.update(g,.1,.4,60'000'001).flick_radians < -1.5,"fixed-center flick rearms on new contact");
 }
 {
 MotionConfig g;g.shape=MotionConfig::Shape::Circle;g.origin_zone=.5;g.region={.1,.1,.8,.8};g.geometry=MotionConfig::Geometry::FixedEdge;g.center_size=.2;
 MotionTracker tracker;auto result=tracker.update(g,.6,.5,1);check(result.stick_x==0,"landing inside center region becomes virtual center");
 result=tracker.update(g,.640001,.5,20'000'001);check(result.stick_x>0&&result.stick_x<.001,"leaving circular deadzone begins at zero, not offset");
 result=tracker.update(g,.9,.5,40'000'001);check(result.stick_x>.999,"new center still reaches full output at boundary");
 tracker.release();result=tracker.update(g,.9,.5,60'000'001);check(result.stick_x>.999,"outside center zone uses region center");
 tracker.release();result=tracker.update(g,.4,.5,80'000'001);check(result.stick_x==0,"each touch chooses a fresh center");
 g.geometry=MotionConfig::Geometry::FloatingRadius;g.origin_zone=-1;g.flick_mode=MotionConfig::FlickMode::Speed;g.minimum_flick_speed=0;g.center_size=0;g.flick.tuned=true;g.flick.snap_tightness=0;
 tracker.release();tracker.update(g,.5,.5,1);double total=tracker.update(g,.51,.5,20'000'001).flick_radians;
 for(std::uint64_t t=40'000'001;t<600'000'001;t+=20'000'000)total+=tracker.lift(g,t);
 check(std::abs(total-std::numbers::pi/2)<1e-8,"zero speed threshold and smooth touch flick retain full angle after lift");
 }
 {
 using namespace mapper::core;
 BasicBinding physical;physical.id=1;physical.source.kind=SourceKind::Axis;physical.source.channel=0;physical.target={TargetKind::Axis,0};
 auto x=physical;x.id=2;x.source.kind=SourceKind::TouchRegion;x.touch_action=TouchActionConfig{};x.touch_action->mode=TouchActionConfig::Mode::StickX;
 auto y=x;y.id=3;y.target.channel=1;y.touch_action->mode=TouchActionConfig::Mode::StickY;
 BasicProfile profile;profile.bindings={physical,x,y};profile.axis_compositions.push_back({x.target,y.target});CoreProcessor core(profile);
 mapper::input::UnifiedPhysicalInputFrame f{};f.valid=true;f.sequence=1;f.timestamp_ns=1;f.capabilities.touch_contacts=1;f.capabilities.axis_count=1;f.axes={0};f.touch={{true,.5f,.5f,0,true,1}};
 core.process(f);f.sequence++;f.timestamp_ns+=20'000'000;f.touch[0].x=.65f;auto out=core.process(f);
 check(out.axes[0]>32000,"neutral physical mapping must not mask touch stick");
 f.sequence++;f.timestamp_ns+=20'000'000;f.touch[0].active=false;f.axes[0]=16000;out=core.process(f);
 check(std::abs(out.axes[0]-16000)<2,"lift preserves physical stick contribution");
 }
 {
 using namespace mapper::core;
 BasicBinding b;b.id=1;b.source.kind=SourceKind::TouchRegion;b.target={TargetKind::Keyboard,65};b.touch_action=TouchActionConfig{};
 auto axis=b;axis.id=2;axis.target={TargetKind::Axis,0};axis.touch_action->mode=TouchActionConfig::Mode::StickX;
 auto mouse=b;mouse.id=3;mouse.target={TargetKind::MouseMotion,0};mouse.touch_action->mode=TouchActionConfig::Mode::MouseX;
 BasicProfile p;p.bindings={b,axis,mouse};CoreProcessor core(p);
 mapper::input::UnifiedPhysicalInputFrame f{};f.valid=true;f.sequence=1;f.timestamp_ns=1;f.capabilities.touch_contacts=1;f.touch={{true,.5f,.5f,0,true,7}};
 auto out=core.process(f);check(!out.events.empty()&&out.events[0].pressed,"contact activates real composition");
 f.sequence++;f.timestamp_ns+=20'000'000;f.touch[0].x=.65f;out=core.process(f);
 check(out.axes[0]>32000,"touch drives composed axis");check(std::any_of(out.events.begin(),out.events.end(),[](const auto& e){return e.kind==EventKind::MouseMotion&&e.x>100;}),"touch emits mouse delta");
 out=core.advance_time(f.timestamp_ns+1);check(std::none_of(out.events.begin(),out.events.end(),[](const auto& e){return e.kind==EventKind::MouseMotion;}),"deadline cannot replay mouse");
 f.sequence++;f.timestamp_ns+=20'000'000;f.touch[0].active=false;out=core.process(f);
 check(out.axes[0]==0&&std::any_of(out.events.begin(),out.events.end(),[](const auto& e){return e.kind==EventKind::Keyboard&&!e.pressed;}),"lift releases key and centers axis");
 f.sequence++;f.timestamp_ns+=20'000'000;f.touch[0].active=true;core.process(f);
 out=core.replace_profile(p);check(out.axes[0]==0,"profile replacement resets touch");
 f.sequence++;f.timestamp_ns+=20'000'000;core.process(f);
 out=core.advance_time(f.timestamp_ns+250'000'000);
 check(out.axes[0]==0&&std::any_of(out.events.begin(),out.events.end(),[](const auto& e){return e.kind==EventKind::Keyboard&&!e.pressed;}),"stale input releases contact without a new sample");
 check(!core.next_deadline(),"touch expiry consumes its deadline");
 f.sequence++;f.timestamp_ns+=300'000'000;core.process(f);
 out=core.disconnect({f.identity,0});
 check(std::any_of(out.events.begin(),out.events.end(),[](const auto& e){return e.kind==EventKind::Keyboard&&!e.pressed;}),"disconnect releases contact");
 out=core.shutdown();check(out.axes[0]==0,"shutdown neutral");
 }
 {
 using namespace mapper;using namespace mapper::core;
 // One physical click plus gated FlickStick on the same region, driven by
 // actual HID values rather than a UI-selected virtual button.
 auto d=std::make_shared<input::HidInputDescription>();
 d->collections.push_back({1,5,UINT16_MAX,0,1});
 input::HidInputField hf{};hf.kind=input::HidFieldKind::Button;hf.usage_page=9;hf.usage=14;hf.report_id=1;hf.bit_size=1;hf.logical_max=1;hf.variable=true;hf.link_collection=0;
 d->fields.push_back(hf);d->report_bits={0,8};d->input_report_bytes=2;
 BasicBinding click;click.id=1;click.source.kind=SourceKind::TouchClickRegion;click.source.hid=HidFieldSelector{9,14,1,0,{{1,5,0}}};click.target={TargetKind::Keyboard,65};click.touch_action=TouchActionConfig{};click.touch_action->mode=TouchActionConfig::Mode::Click;
 auto flick=click;flick.id=2;flick.source.kind=SourceKind::TouchRegion;flick.source.hid.reset();flick.target={TargetKind::MouseMotion,0};flick.touch_action->mode=TouchActionConfig::Mode::Flick;flick.touch_action->motion.minimum_flick_speed=2;flick.touch_action->motion.flick_mode=MotionConfig::FlickMode::Speed;flick.touch_action->gain=1000;
 auto swipe=flick;swipe.id=3;swipe.target={TargetKind::Keyboard,66};swipe.touch_action->mode=TouchActionConfig::Mode::SwipeRight;
 BasicProfile p;p.bindings={click,flick,swipe};CoreProcessor core(p);
 input::UnifiedPhysicalInputFrame f{};f.valid=true;f.sequence=1;f.timestamp_ns=1;f.hid_description=d;f.capabilities.touch_contacts=2;f.touch={{true,.5f,.5f,0,true,7},{true,.9f,.9f,0,true,12}};
 input::HidReportFieldValue v{};v.field_index=0;v.usage_page=9;v.usage=14;v.report_id=1;v.bit_size=1;v.logical_max=1;v.variable=true;v.logical_value=1;f.hid_report_fields={v};
 auto out=core.process(f);check(std::any_of(out.events.begin(),out.events.end(),[](auto e){return e.kind==EventKind::Keyboard&&e.code==65&&e.pressed;}),"physical press and touch coexist");
 f.sequence++;f.timestamp_ns+=20'000'000;f.touch[0].x+=.001f;out=core.process(f);
 check(std::none_of(out.events.begin(),out.events.end(),[](auto e){return e.kind==EventKind::MouseMotion;}),"press jitter cannot turn camera");
 std::swap(f.touch[0],f.touch[1]);f.sequence++;f.timestamp_ns+=20'000'000;out=core.process(f);
 check(std::none_of(out.events.begin(),out.events.end(),[](auto e){return e.kind==EventKind::MouseMotion;}),"contact ID survives slot reorder");
 f.touch[1].x=.8f;f.sequence++;f.timestamp_ns+=20'000'000;out=core.process(f);
 check(std::any_of(out.events.begin(),out.events.end(),[](auto e){return e.kind==EventKind::MouseMotion&&e.x>200;}),"fast flick still turns while pressed");
 check(std::any_of(out.events.begin(),out.events.end(),[](auto e){return e.kind==EventKind::Keyboard&&e.code==66&&e.pressed;}),"right swipe drives digital output");
 f.touch[1].active=false;f.sequence++;f.timestamp_ns+=20'000'000;out=core.process(f);
 check(std::count_if(out.events.begin(),out.events.end(),[](auto e){return e.kind==EventKind::Keyboard&&!e.pressed;})==2,"captured finger lift releases click and swipe despite another contact");
 }
 {
 using namespace mapper::core;
 for(auto policy:{TouchActionConfig::Outside::Hold,TouchActionConfig::Outside::Stop,TouchActionConfig::Outside::Continue}) {
  BasicBinding b;b.id=1;b.source.kind=SourceKind::TouchRegion;b.target={TargetKind::Axis,0};b.touch_action=TouchActionConfig{};
  b.touch_action->region={.2,.2,.4,.4};b.touch_action->outside=policy;b.touch_action->mode=TouchActionConfig::Mode::StickX;b.touch_action->motion.stick_radius=1;
  BasicProfile p;p.bindings={b};CoreProcessor core(p);
  mapper::input::UnifiedPhysicalInputFrame f{};f.valid=true;f.sequence=1;f.timestamp_ns=1;f.capabilities.touch_contacts=1;f.touch={{true,.4f,.4f,0,true,7}};
  core.process(f);f.sequence++;f.timestamp_ns+=20'000'000;f.touch[0].x=.8f;auto out=core.process(f);
  if(policy==TouchActionConfig::Outside::Stop)check(out.axes[0]==0,"outside stop neutralizes");
  else check(std::abs(out.axes[0]-6553)<3,"stick outside is bounded including legacy continue");
  f.sequence++;f.timestamp_ns+=20'000'000;f.touch[0].x=.3f;out=core.process(f);
  if(policy!=TouchActionConfig::Outside::Stop)check(std::abs(out.axes[0]+3277)<3,"hold reentry immediately follows current contact");
  if(policy==TouchActionConfig::Outside::Stop)check(out.axes[0]==0,"stop reentry resets floating origin without jump");
  f.sequence++;f.timestamp_ns+=20'000'000;f.touch[0].active=false;out=core.process(f);check(out.axes[0]==0,"all outside modes release on lift");
 }
 }
 {
 using namespace mapper::core;
 BasicBinding b;b.id=1;b.source.kind=SourceKind::TouchRegion;b.target={TargetKind::MouseMotion,0};b.touch_action=TouchActionConfig{};
 b.touch_action->mode=TouchActionConfig::Mode::Flick;b.touch_action->gain=6555;
 b.touch_action->motion.flick_mode=MotionConfig::FlickMode::Speed;b.touch_action->motion.minimum_flick_speed=0;
 b.touch_action->motion.flick.tuned=true;b.touch_action->motion.flick.snap_tightness=0;
 BasicProfile p;p.bindings={b};CoreProcessor core(p);
 mapper::input::UnifiedPhysicalInputFrame f{};f.valid=true;f.sequence=1;f.timestamp_ns=1;f.capabilities.touch_contacts=1;f.touch={{true,.5f,.5f,0,true,1}};
 core.process(f);f.touch[0].x=.7f;double sum=0;
 for(int i=0;i<30;++i){f.sequence++;f.timestamp_ns+=20'000'000;if(i)f.touch[0].active=false;auto out=core.process(f);for(auto e:out.events)if(e.kind==EventKind::MouseMotion)sum+=e.x;}
 check(std::abs(sum-6555./4)<1,"production touch contact release preserves calibrated smooth turn counts");
 f.touch[0]={true,.5f,.5f,0,true,2};f.sequence++;f.timestamp_ns+=20'000'000;core.process(f);
 f.touch[0].x=.7f;f.sequence++;f.timestamp_ns+=20'000'000;core.process(f);auto out=core.shutdown();
 check(std::none_of(out.events.begin(),out.events.end(),[](auto e){return e.kind==EventKind::MouseMotion;}),"shutdown cancels pending smooth flick without a final jump");
 }
 {
 MotionConfig c;c.shape=MotionConfig::Shape::Circle;c.origin_zone=1;c.origin_any=true;c.center_size=.2;c.geometry=MotionConfig::Geometry::FixedEdge;
 MotionTracker t;auto a=t.update(c,.02,.02,1);check(a.stick_x==0&&a.stick_y==0,"any origin includes rectangle corner outside ellipse");
 auto b=t.update(c,.03,.02,10000001);check(b.stick_x>0&&b.stick_x<.02,"any origin starts near zero from landing");
 t.release();a=t.update(c,.98,.98,20000001);check(a.stick_x==0&&a.stick_y==0,"any origin resets each contact");
 }
 {
 using namespace mapper::core;
 for(auto policy:{TouchActionConfig::Outside::Hold,TouchActionConfig::Outside::Continue}) {
 BasicBinding x;x.id=1;x.source.kind=SourceKind::TouchRegion;x.target={TargetKind::Axis,0};x.touch_action=TouchActionConfig{};
 x.touch_action->region={.2,.2,.4,.4};x.touch_action->outside=policy;x.touch_action->mode=TouchActionConfig::Mode::StickX;x.touch_action->motion.stick_radius=1;
 auto y=x;y.id=2;y.target.channel=1;y.touch_action->mode=TouchActionConfig::Mode::StickY;
 BasicProfile p;p.bindings={x,y};CoreProcessor core(p);
 mapper::input::UnifiedPhysicalInputFrame f{};f.valid=true;f.timestamp_ns=1;f.capabilities.touch_contacts=1;f.touch={{true,.4f,.4f,0,true,7}};
 auto sample=[&](float px,float py){f.sequence++;f.timestamp_ns+=20'000'000;f.touch[0].x=px;f.touch[0].y=py;return core.process(f);};
 sample(.4f,.4f);auto a=sample(.1f,.4f);auto b=sample(.1f,.3f);
 check(std::abs(a.axes[0]+6553)<3&&a.axes[1]==0,"left exit clamps only X");
 check(a.axes[0]==b.axes[0]&&std::abs(b.axes[1])>3200,"outside left edge still follows vertical movement");
 auto corner=sample(.1f,.1f);auto still=sample(.05f,.05f);check(corner.axes==still.axes,"outside corner saturates both components");
 auto back=sample(.4f,.4f);check(std::abs(back.axes[0])<3&&std::abs(back.axes[1])<3,"reentry restores both axes without lift");
 f.touch[0].active=false;auto lift=sample(.4f,.4f);check(lift.axes[0]==0&&lift.axes[1]==0,"edge tracking releases on lift");
 }
 }
 std::cout<<"touch motion foundation passed\n";
}

