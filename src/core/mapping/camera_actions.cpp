#include "core/mapping/camera_actions.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <set>
namespace mapper::core {
void CameraActions::validate(const BasicProfile& p) {
    for(const auto& b:p.bindings)if(b.camera_action){
        const auto& c=*b.camera_action;
        if(b.target.kind!=TargetKind::MouseMotion||b.target.channel||b.target.hid||
           (b.source.kind!=SourceKind::Button&&b.source.kind!=SourceKind::Hat&&!(b.source.kind==SourceKind::Axis&&b.axis_digital))||
           b.axis_motion||b.flick||b.gyro||b.hid_relative_motion||b.touch_action||
           !std::isfinite(c.counts_per_360)||c.counts_per_360<=0||c.counts_per_360>10'000'000||
           !std::isfinite(c.degrees)||std::abs(c.degrees)>3600)
            throw std::invalid_argument("Camera action requires digital activation, mouse motion and finite shared 360 calibration");
    }
}
std::vector<MotionContribution> CameraActions::consume(const BasicProfile& p,const InputState& input,
        std::vector<MappingContribution>& contributions,std::uint64_t now) {
    std::vector<MotionContribution> out;
    std::set<std::pair<SourceKey,BindingId>> active;
    for(const auto& c:contributions){
        const auto b=std::find_if(p.bindings.begin(),p.bindings.end(),[&](const auto& b){return b.id==c.binding&&b.camera_action;});
        if(b==p.bindings.end()||!c.value)continue;
        const auto key=std::make_pair(c.source,c.binding);active.insert(key);
        auto& h=states_[key];const auto& cfg=*b->camera_action;
        if(!h.down&&!h.running){
            if(cfg.recenter){
                // Separate directional submissions across a short game sampling window.
                // Same-frame opposite deltas can be summed before pitch clamping.
                out.push_back({c.source,c.binding,0,-std::round(cfg.counts_per_360*100/360)});
                h.running=true;h.next=now+32'000'000;
            }
            else out.push_back({c.source,c.binding,std::round(cfg.degrees/360*cfg.counts_per_360),0});
        }
        h.down=true;
    }
    // Camera activations never become generic digital events in composition.
    std::erase_if(contributions,[&](const auto& c){return std::any_of(p.bindings.begin(),p.bindings.end(),[&](const auto& b){return b.id==c.binding&&b.camera_action;});});
    for(auto it=states_.begin();it!=states_.end();){
        const auto& [key,id]=it->first;auto& h=it->second;
        const auto b=std::find_if(p.bindings.begin(),p.bindings.end(),[&](const auto& b){return b.id==id&&b.enabled&&b.camera_action;});
        if(!input.find(key)||b==p.bindings.end()){it=states_.erase(it);continue;}
        h.down=active.contains(it->first);
        if(h.running&&now>=h.next){
            out.push_back({key,id,0,std::round(b->camera_action->counts_per_360/8)});
            h.running=false;
        }
        if(!h.running&&!h.down)it=states_.erase(it);else ++it;
    }
    return out;
}
std::optional<std::uint64_t> CameraActions::next_deadline() const {
    std::optional<std::uint64_t> out;
    for(const auto& [key,s]:states_)if(s.running&&(!out||s.next<*out))out=s.next;
    return out;
}
}
