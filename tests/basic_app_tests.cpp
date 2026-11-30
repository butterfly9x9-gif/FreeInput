#include "basic_app_fixtures.h"
#include <iostream>
#include "app/validation.h"
using namespace mapper;
using namespace mapper::app::test;
int main(){try {
 for(const auto target:{core::TargetKind::Button,core::TargetKind::Keyboard,core::TargetKind::MouseButton}) {
    Clock clock;input::GenericHidDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto transport=std::make_shared<Transport>();auto desc=description();auto sink=std::make_shared<Sink>();
    core::BasicProfile profile;
    auto tap=binding(1,core::SourceKind::Button,42,target,target==core::TargetKind::Keyboard?65:target==core::TargetKind::MouseButton?1:0);
    core::ButtonBehaviorConfig behavior;behavior.action=core::button_behavior::Action::Tap;
    behavior.timing.arbitration=core::button_behavior::Arbitration::Exclusive;
    behavior.timing.double_ns=80*ms;tap.button_behavior=behavior;profile.bindings.push_back(tap);
    auto twice=tap;twice.id=2;++twice.target.channel;twice.button_behavior->action=core::button_behavior::Action::Double;
    profile.bindings.push_back(twice);
    app::Orchestrator session(registry,clock);
    check(session.start(profile,{{{1,output::all_families,sink}}},{endpoint(transport,clock,&desc)})==output::Status::Ok,"app start");
    transport->emit(report(true),ms,1);check(session.synchronize()==output::Status::Ok,"press accepted");
    transport->emit(report(false),20*ms,2);check(session.synchronize()==output::Status::Ok,"release accepted");
    // Deliberately pass both the delayed tap and its release deadline in one
    // wake. The real App and Output worker must still submit both states.
    clock.fire(250*ms);check(session.synchronize()==output::Status::Ok,"late wake delivered");
    check(session.shutdown()==output::Status::Ok,"safe shutdown");
    bool held=false;unsigned presses=0,releases=0;
    for(const auto& d:sink->copy()) {
        check(d.frame.ordered_prefix.empty(),"App consumes ordered Core transitions");
        if(target==core::TargetKind::Button){
            const bool current=!d.frame.buttons.empty()&&d.frame.buttons[0];
            if(current&&!held)++presses;if(!current&&held)++releases;held=current;
            check(d.frame.buttons.size()<2||!d.frame.buttons[1],"single never becomes double");
        }else for(const auto& event:d.frame.events){
            check(event.code==tap.target.channel,"single never becomes double event");
            check(event.pressed!=held,"no duplicate digital edge");
            if(event.pressed)++presses;else ++releases;held=event.pressed;
        }
    }
    check(presses==1&&releases==1&&!held,"virtual tap one press one release through production workers");
    check(session.stats().final_release_delivered&&clock.empty(),"final release and deadline cleanup");
    std::cout<<"Generic HID -> App -> Core -> Output worker: delayed virtual tap and cleanup PASS\n";
 }
 {
    // The user's 6555 count/turn touch FlickStick produces >1000 counts at 90 degrees.
    // Exercise Core -> production desktop gate using a recording sink, never SendInput.
    core::BasicBinding b;b.id=1;b.source.kind=core::SourceKind::TouchRegion;b.target={core::TargetKind::MouseMotion,0};
    b.touch_action=core::TouchActionConfig{};b.touch_action->mode=core::TouchActionConfig::Mode::Flick;
    b.touch_action->motion.flick_mode=core::touch::MotionConfig::FlickMode::Speed;
    b.touch_action->motion.geometry=core::touch::MotionConfig::Geometry::FixedEdge; // retained from the other UI mode
    b.touch_action->motion.minimum_flick_speed=3.91;b.touch_action->gain=6555;
    core::BasicProfile p;p.bindings={b};core::CoreProcessor core(p);
    input::UnifiedPhysicalInputFrame f{};f.valid=true;f.sequence=1;f.timestamp_ns=1;f.capabilities.touch_contacts=1;f.touch={{true,.3f,.7f,0,true,1}};
    core.process(f);f.sequence++;f.timestamp_ns+=20'000'000;f.touch[0].x=.5f;
    output::Delivery d;d.frame=core.process(f);
    check(!d.frame.events.empty()&&d.frame.events[0].x>1600,"reproduce calibrated flick above legacy test cap");
    auto sink=std::make_shared<Sink>();auto safety=std::make_shared<app::DesktopSafety>();safety->policy=app::SessionPolicy::BasicServe;
    auto gate=app::make_basic_desktop_guard(sink,safety,p,0);check(gate->open()==output::Status::Ok,"open ordinary desktop session");
    check(gate->submit_delivery(d)==output::Status::Ok&&!safety->stopped&&!safety->faulted,"large legitimate flick must not stop all mapping");
    check(sink->copy().back().frame.events[0].x==d.frame.events[0].x,"flick count is not clipped or lost");
    gate->close();auto limited=std::make_shared<app::DesktopSafety>();
    auto test=app::make_basic_desktop_guard(sink,limited,p,5000);test->open();
    check(test->submit_delivery(d)==output::Status::Error&&limited->faulted,"controlled-test budget remains enforced");test->close();
    std::cout<<"Calibrated touch flick -> ordinary desktop gate: PASS (controlled-test cap preserved)\n";
 }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
