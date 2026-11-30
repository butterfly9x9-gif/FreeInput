#include "app/basic_profile.h"
namespace mapper::app {
core::BasicProfile basic_controls_profile() {
    core::BasicProfile p;
    auto add=[&](core::SourceKind source,std::size_t channel,core::TargetKind target,std::size_t code) -> core::BasicBinding& {
        core::BasicBinding b;b.id=p.bindings.size()+1;b.source={source,channel};b.target={target,code};
        p.bindings.push_back(b);return p.bindings.back();
    };
    add(core::SourceKind::Button,0,core::TargetKind::Keyboard,32); // Space
    add(core::SourceKind::Button,1,core::TargetKind::Keyboard,69); // E
    add(core::SourceKind::Button,2,core::TargetKind::MouseButton,1);
    add(core::SourceKind::Button,3,core::TargetKind::MouseButton,2);
    for(unsigned i=0;i<2;++i) {
        auto& b=add(core::SourceKind::Axis,4+i,core::TargetKind::MouseButton,1+i);
        b.axis_digital=core::AxisDigitalConfig{core::processing::Domain::Unipolar,1,.55};
    }
    constexpr unsigned keys[]{87,68,83,65}; // W D S A
    for(unsigned i=0;i<4;++i) {
        auto& b=add(core::SourceKind::Hat,0,core::TargetKind::Keyboard,keys[i]);b.source.hat_mask=1U<<i;
    }
    for(unsigned i=0;i<4;++i) {
        auto& b=add(core::SourceKind::Axis,i%2 ? 0 : 1,core::TargetKind::Keyboard,keys[i]);
        b.axis_digital=core::AxisDigitalConfig{core::processing::Domain::Signed,i<2 ? (i==0 ? -1 : 1) : (i==2 ? 1 : -1),.35};
    }
    for(unsigned i=0;i<2;++i) {
        auto& b=add(core::SourceKind::Axis,2+i,core::TargetKind::MouseMotion,0);
        b.axis_motion=core::AxisMotionConfig{bool(i),1,100,100'000'000};
        b.processing=core::processing::Chain({core::processing::Domain::Signed,{core::processing::Deadzone{.2}}});
    }
    return p;
}
}
