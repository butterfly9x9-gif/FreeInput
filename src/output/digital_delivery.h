#pragma once
#include "output/synthetic_hold.h"
#include "contracts/output_frame.h"
#include <set>
#include <deque>

namespace mapper::output {
class DigitalDelivery {
    using Target=core::DigitalDeliveryTarget;
    SyntheticHolds leases_;
    std::map<Target,std::uint64_t> targets_;
    std::map<std::uint64_t,std::uint64_t> seen_;
    std::set<std::uint64_t> actions_;
    std::map<Target,bool> physical_,submitted_,prepared_;
    struct Occurrence {std::uint64_t gesture{};std::vector<std::uint64_t> actions;};
    struct Sequence {
        std::deque<Occurrence> pending;
        bool active{},awaiting_up{};
        std::optional<std::uint64_t> released_until;
    };
    std::map<Target,Sequence> sequences_;
    std::uint64_t minimum_;
    std::uint64_t next_target_{1};
public:
    explicit DigitalDelivery(std::uint64_t minimum_ns=synthetic_visibility_ns):leases_(minimum_ns),minimum_(std::min(minimum_ns,synthetic_release_visibility_ns)){}
    std::span<const SyntheticHolds::Event> trace()const{return leases_.trace();}
    std::uint64_t trace_dropped()const{return leases_.trace_dropped();}
    void reset_trace(){leases_.reset_trace();}
    bool owns_event(const core::OutputEvent& event)const {
        for(const auto& [t,id]:targets_)if(!t.hid&&t.channel==event.code&&
            ((t.kind==Target::Kind::Keyboard&&event.kind==core::EventKind::Keyboard)||
             (t.kind==Target::Kind::MouseButton&&event.kind==core::EventKind::MouseButton)))return true;
        return false;
    }
    std::optional<std::uint64_t> deadline() const {
        auto result=leases_.deadline();
        for(const auto& [target,s]:sequences_)if(!s.pending.empty()&&!s.active&&!s.awaiting_up&&s.released_until &&
            !(physical_.contains(target)&&physical_.at(target)) && (!result||*s.released_until<*result))result=s.released_until;
        return result;
    }
    void clear(std::uint64_t now=0){leases_.clear(now);seen_.clear();actions_.clear();physical_.clear();sequences_.clear();}
    void observe(const core::UnifiedOutputFrame& frame,std::uint64_t now=0) {
        if(frame.reset_digital_leases)clear(now);
        if(!frame.digital_ownership_valid)return;
        std::set<std::uint64_t> live;physical_.clear();
        for(const auto& o:frame.digital_owners){
            live.insert(o.owner);
            auto [target,created]=targets_.try_emplace(o.target,next_target_);if(created)++next_target_;
            physical_[o.target]|=o.physical_down;
            if(o.action&&seen_[o.owner]!=o.action){
                if(leases_.size()>=1024)throw std::runtime_error("synthetic action queue capacity exceeded");
                leases_.request(o.action,o.owner,target->second,now);actions_.insert(o.action);seen_[o.owner]=o.action;
                auto& s=sequences_[o.target];const auto gesture=o.gesture?o.gesture:o.action;
                auto cohort=std::find_if(s.pending.begin(),s.pending.end(),[&](const auto& p){return p.gesture==gesture;});
                if(cohort==s.pending.end()){s.pending.push_back({gesture,{o.action}});}
                else cohort->actions.push_back(o.action);
            }else seen_.try_emplace(o.owner,0);
        }
        std::erase_if(seen_,[&](const auto& item){if(live.contains(item.first))return false;leases_.cancel_source(item.first,now);return true;});
    }
    void prepare(core::UnifiedOutputFrame& frame,std::uint64_t now) {
        leases_.expire(now);std::erase_if(actions_,[&](auto id){return !leases_.contains(id);});prepared_.clear();
        for(const auto& [target,id]:targets_){
            auto& s=sequences_[target];
            for(auto& occurrence:s.pending)std::erase_if(occurrence.actions,[&](auto action){return !leases_.contains(action);});
            if(s.active&&(s.pending.empty()||s.pending.front().actions.empty())){s.active=false;s.awaiting_up=submitted_[target];}
            std::erase_if(s.pending,[](const auto& p){return p.actions.empty();});
            // Physical ownership is never interrupted to manufacture an edge.
            // Each queued decision waits for a successful up and visible low interval.
            if(!s.active&&!s.awaiting_up&&!physical_[target]&&!submitted_[target]&&!s.pending.empty()&&
                (!s.released_until||now>=*s.released_until)){s.active=true;s.released_until.reset();}
            const bool down=physical_[target]||s.active;prepared_[target]=down;
            if(target.hid){
                auto it=std::find_if(frame.hid_fields.begin(),frame.hid_fields.end(),[&](const auto& f){return f.target==*target.hid;});
                if(target.kind==Target::Kind::Hat){
                    if(it!=frame.hid_fields.end())it->value=(it->value&~target.hat_mask)|(down?target.hat_mask:0);
                    else frame.hid_fields.push_back({*target.hid,core::HidOutputKind::Hat,down?target.hat_mask:0});
                }else if(it!=frame.hid_fields.end())it->value=down;
                else frame.hid_fields.push_back({*target.hid,core::HidOutputKind::Button,down});
            }else if(target.kind==Target::Kind::Button){
                if(frame.buttons.size()<=target.channel)frame.buttons.resize(target.channel+1);
                frame.buttons[target.channel]=down;
            }else if(target.kind==Target::Kind::Hat){
                if(frame.hats.size()<=target.channel)frame.hats.resize(target.channel+1);
                frame.hats[target.channel]=(frame.hats[target.channel]&~target.hat_mask)|(down?target.hat_mask:0);
            }else{
                const auto kind=target.kind==Target::Kind::Keyboard?core::EventKind::Keyboard:core::EventKind::MouseButton;
                std::erase_if(frame.events,[&](const auto& e){return e.kind==kind&&e.code==target.channel;});
                if(submitted_[target]!=down)frame.events.push_back({kind,static_cast<std::uint16_t>(target.channel),down});
            }
        }
    }
    void committed(std::uint64_t now,std::optional<std::span<const core::OutputEvent>> native_edges={}){
        std::set<std::uint64_t> confirmed;
        for(const auto& [target,id]:targets_){
            auto& down=prepared_[target];
            if(down!=submitted_[target]&&native_edges&&(target.kind==Target::Kind::Keyboard||target.kind==Target::Kind::MouseButton)){
                const auto kind=target.kind==Target::Kind::Keyboard?core::EventKind::Keyboard:core::EventKind::MouseButton;
                // A gate may return success after suppressing a new down. It
                // is not a native submission and cannot start a visibility lease.
                const bool confirmed=std::any_of(native_edges->begin(),native_edges->end(),[&](const auto& e){return e.kind==kind&&e.code==target.channel&&e.pressed==down;});
                if(!confirmed)down=submitted_[target];
            }
            auto& s=sequences_[target];
            if(down&&s.active&&!s.pending.empty())for(auto action:s.pending.front().actions)confirmed.insert(action);
            if(!down&&(submitted_[target]||s.awaiting_up)){
                if(now>UINT64_MAX-minimum_)throw std::overflow_error("synthetic release deadline overflow");
                s.awaiting_up=false;s.released_until=now+minimum_;
            }
        }
        for(auto action:confirmed)leases_.delivered(action,now);
        submitted_=prepared_;
    }
};
}
