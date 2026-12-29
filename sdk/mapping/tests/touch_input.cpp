// Link without any runtime, output adapter or region library.
#include "core/touch/contact.h"

int main(){
    using namespace mapper::core::behavior;
    TouchState state;
    TouchInput config;
    config.action=TouchInput::Action::Contact;
    ContactReport f{};
    Finger finger{.3,.4,8};
    f.fingers={&finger,1};
    if(!state.read(config,f).pressed)return 1;
    f.fingers={};
    if(state.read(config,f).pressed||!state.tracks.empty())return 2;
    // Position, measured speed, and displacement do not need a target,
    // direction selector or a physical stick processor.
    config.action=TouchInput::Action::Delta;
    f.fingers={&finger,1};
    f.time=1'000'000'000;
    if(!state.read(config,f).touching)return 3;
    finger.x+=.025;
    f.time+=100'000'000;
    auto delta=state.read(config,f);
    if(std::abs(delta.v.x-.25)>1e-8||std::abs(delta.displacement.x-.025)>1e-8)return 4;
    f.time+=100'000'000;
    auto still=state.read(config,f);
    if(!still.touching||still.active()||still.displacement.x!=0)return 5;

    // The two areas see the same contacts, including IDs that landed outside.
    TouchInput left;
    left.action=TouchInput::Action::Swipe;
    left.aspect=1;
    left.w=50;
    left.active_directions=0xff;
    left.swipe_limit_ns=100*ms;
    auto right=left;
    right.x=50;
    right.continuous=true;
    right.outside=TouchInput::Outside::Clamp; // ignored even for direct callers
    TouchState a,b;
    constexpr unsigned up=1u,rightward=1u<<2,leftward=1u<<6;
    auto sample=[&](Time t,std::initializer_list<Finger> contacts,unsigned first,unsigned second){
        ContactReport report{{contacts.begin(),contacts.size()},t*ms,false};
        return a.read(left,report).directions==first&&b.read(right,report).directions==second;
    };
    if(!sample(0,{{.45,.5,7},{.50,.5,8}},0,0))return 6;
    if(!sample(90,{{.30,.5,8},{.65,.5,7}},rightward,leftward))return 7;
    if(!sample(100,{{.30,.5,8},{.65,.5,7}},0,0))return 8;
    // Re-arm outside the original rectangle, change direction, keep ownership.
    if(!sample(180,{{.45,.5,7},{.30,.3,8}},0,up))return 9;
    if(!sample(190,{{.15,.5,7}},0,0))return 10;
    if(!sample(200,{},0,0)||!a.tracks.empty()||!b.tracks.empty())return 11;
    if(!sample(220,{{.60,.5,7}},0,0)||!sample(260,{{.39,.5,7}},0,leftward))return 12;
    if(!sample(361,{{.19,.5,7}},0,0))return 13;

    TouchInput stick;
    stick.action=TouchInput::Action::Stick;
    stick.aspect=2;
    stick.x=25;stick.w=50;stick.y=25;stick.h=50;
    stick.zone=40;stick.dead=0;stick.radius=50;
    stick.start_zone=TouchInput::StartZone::Circle;
    stick.outside=TouchInput::Outside::Clamp;
    TouchState pad;
    auto read=[&](std::initializer_list<Finger> fingers){
        return pad.read(stick,{{fingers.begin(),fingers.size()},++f.time,false}).v.x;
    };
    // An old start gate must not suppress arbitrary landings. The first
    // sample sets neutral and a fresh landing after lift resets it.
    stick.origin=TouchInput::Origin::Any;
    if(read({{.30,.5,7}})||std::abs(read({{.40,.5,7}})-.4)>1e-8)return 20;
    read({});
    if(read({{.69,.5,7}})||std::abs(read({{.59,.5,7}})+.4)>1e-8)return 21;
    read({});
    stick.origin=TouchInput::Origin::Circle;
    // Both outside the physical region and inside the rectangle but outside
    // the start circle: no movement until lift, even through the exact centre.
    if(read({{.1,.5,7},{.59,.5,8}})||read({{.5,.5,7},{.5,.5,8}})||
       read({{.65,.5,7},{.65,.5,8}}))return 14;
    // One rejected finger must not reserve the area or suppress a second finger.
    if(read({{.65,.5,7},{.52,.5,9}})||std::abs(read({{.5,.5,7},{.72,.5,9}})-.8)>1e-8)return 15;
    if(read({})||!pad.tracks.empty())return 16;
    stick.origin=TouchInput::Origin::Ellipse;
    stick.start_zone=TouchInput::StartZone::Ellipse;
    if(read({{.59,.5,7}})||std::abs(read({{.69,.5,7}})-.4)>1e-8)return 17;
    read({});
    stick.origin=TouchInput::Origin::Fixed;
    stick.outside=TouchInput::Outside::Stop;
    // Legacy fixed + strict: the accepted landing inside the range is neutral.
    if(read({{.59,.5,7}})||read({{.9,.5,7}})||read({{.55,.5,7}}))return 18;
    read({});
    if(read({{.55,.5,7}})||std::abs(read({{.6,.5,7}})-.2)>1e-8)return 19;
    read({});
    stick.start_zone=TouchInput::StartZone::Anywhere;
    if(std::abs(read({{.55,.5,7}})-.2)>1e-8)return 22;
    return 0;
}
