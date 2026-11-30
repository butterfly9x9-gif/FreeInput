#include "core/touch/actions.h"
#include <numbers>
namespace mapper::core {
void update_touch_actions(const BasicProfile& profile,SourceState& source,const SourceKey& key) {
    const auto& f=source.current;
    for(const auto& b:profile.bindings)if(b.touch_action && b.source.matches(key)) {
        auto& state=source.touch_actions[b.id];const auto& c=*b.touch_action;
        if(!b.enabled){state={};continue;}
        const input::TouchContact* chosen=nullptr;
        std::uint64_t chosen_id{};
        for(std::size_t i=0;i<f.touch.size();++i){
            const auto& contact=f.touch[i];if(!contact.active)continue;
            const std::uint64_t id=contact.has_contact_id?contact.contact_id:(std::uint64_t(1)<<32)|i;
            if(state.contact ? id==*state.contact : c.region.contains(contact.x,contact.y)) {
                chosen=&contact;chosen_id=id;break;
            }
        }
        if(!chosen){
            if(c.mode==TouchActionConfig::Mode::Flick && c.motion.flick.tuned){
                state.value=state.tracker.lift(c.motion,f.timestamp_ns)*c.gain/(2*std::numbers::pi);
                state.contact.reset();
            }else state={};
            continue;
        }
        if(!state.contact){if(c.mode!=TouchActionConfig::Mode::Flick || !c.motion.flick.tuned)state={};state.contact=chosen_id;}
        double px=chosen->x,py=chosen->y;
        if(!c.region.contains(px,py)) {
            if(c.outside==TouchActionConfig::Outside::Stop){state.tracker.release();state.value=state.residual=0;continue;}
            // Hold projects each sample onto the rectangle, not onto the first
            // exit point. Tangential movement and reentry remain responsive.
            // Legacy stick Continue settings have the same bounded semantics.
            if(c.outside==TouchActionConfig::Outside::Hold ||
               c.mode==TouchActionConfig::Mode::StickX || c.mode==TouchActionConfig::Mode::StickY){
                px=std::clamp(px,c.region.x,c.region.x+c.region.width);
                py=std::clamp(py,c.region.y,c.region.y+c.region.height);
            }
        }
        auto config=c.motion;config.region=c.region;
        // Speed flick always measures from this contact's landing point, even
        // when the author previously selected a fixed center in stick mode.
        if(c.mode==TouchActionConfig::Mode::Flick && config.flick_mode==touch::MotionConfig::FlickMode::Speed)
            {config.geometry=touch::MotionConfig::Geometry::FloatingRadius;config.origin_zone=-1;}
        auto motion=state.tracker.update(config,px,py,f.timestamp_ns);
        using M=TouchActionConfig::Mode;
        switch(c.mode){
        case M::Contact: state.value=1;break;
        case M::Click: {auto click=source.channel(b.source);state.value=click.valid&&click.value!=0?1:0;break;}
        case M::MouseX:state.value=motion.dx*c.gain;break;
        case M::MouseY:state.value=motion.dy*c.gain;break;
        case M::StickX:state.value=std::round(motion.stick_x*32767);break;
        case M::StickY:state.value=std::round(motion.stick_y*32767);break;
        case M::Flick:state.value=motion.flick_radians*c.gain/(2*std::numbers::pi);break;
        default: if(motion.swipe==unsigned(c.mode)-unsigned(M::SwipeUp)+1)state.value=1;break;
        }
    }
}
}
