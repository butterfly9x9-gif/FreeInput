#include "core/execution/program.h"
#include "core/planning/input_domain.h"
#include <stdexcept>
#include <set>

namespace mapper::core::execution {

Sampling Program::sampling()const{
    Sampling result;
    result.ordered=watches_sensor;
    result.cursor=watches_cursor;
    for(const auto& c:processors){
        result.ordered|=bool(c.motion)||bool(c.touch);
        result.independent|=!c.motion||!c.motion->needs_gravity();
        if(c.motion){
            result.gravity|=c.motion->needs_gravity();
            result.processed|=c.motion->mode!=behavior::Motion::Mode::Raw;
        }
    }
    for(const auto& dest:destinations)
        result.ordered|=dest.route.kind==behavior::Route::Kind::Motion;
    return result;
}

Program lower(const planning::Graph& graph){
    Program p;
    auto& plan=p.timeline;
    std::map<std::string,Slot> nodes,ports;
    auto port=[&](const std::string& name){
        const auto [it,added]=ports.try_emplace(name,Slot(ports.size()));
        if(added)p.names.ports.push_back(name);
        return it->second;
    };
    for(const auto& [owner,node]:graph.processors){
        if(!node||node->owner!=owner)throw std::invalid_argument("unsupported processor");
        nodes.emplace(owner,plan.channels++);
        p.names.owners.push_back(owner);
        p.processors.push_back(node->channel);
    }
    std::map<std::string,Slot> groups;
    for(const auto& a:graph.actions)groups.try_emplace(a.id,Slot(groups.size()));
    std::map<planning::InputDomain,Slot> domains;
    std::set<std::pair<Slot,Slot>> inherited;
    for(const auto& r:graph.layers){
        p.names.layers.push_back(r.id);
        auto& selector=p.layers.emplace_back();
        for(const auto& t:r.triggers){
            using Signal=behavior::ConditionSource::Signal;
            auto& item=selector.triggers.emplace_back(Program::Trigger{t.condition,{}});
            if(t.condition.signal==Signal::Reports||t.condition.signal==Signal::Enabled)p.watches_sensor=true;
            p.watches_cursor|=t.condition.cursor();
            p.needs_snapshot|=p.watches_sensor||p.watches_cursor||t.condition.rule.duration!=0;
            if(t.condition.signal==Signal::Enabled){
                const auto slot=nodes.at(t.motion_owner);
                item.motion=slot;
                if(std::find(p.watched_gates.begin(),p.watched_gates.end(),slot)==p.watched_gates.end())
                    p.watched_gates.push_back(slot);
            }
        }
        for(const auto& id:r.overrides)if(groups.contains(id))selector.groups.push_back(groups.at(id));
        for(const auto& id:r.disabled)if(groups.contains(id))selector.groups.push_back(groups.at(id));
        for(const auto& id:r.peers)if(groups.contains(id)){
            selector.peers.push_back(groups.at(id));
            inherited.emplace(Slot(p.layers.size()),groups.at(id));
        }
    }
    size_t links=0;
    for(const auto& action:graph.actions){
        const Slot id=plan.actions++,first=Slot(plan.inputs.size()),base=plan.targets;
        p.names.actions.push_back(action.id);
        p.action_groups.push_back(groups.at(action.id));
        p.action_layers.push_back(action.layer);
        if(action.edges.size()!=action.inputs.size()*action.outputs.size()||
           (links+=action.edges.size())>65536)throw std::invalid_argument("invalid execution graph");
        for(const auto& in:action.inputs){
            if(!in.processor||graph.processors.at(in.processor->owner)!=in.processor)
                throw std::invalid_argument("processor identity");
            const auto index=nodes.at(in.processor->owner);
            if((in.signal==planning::Signal::Vector&&!in.processor->channel.stick)||
               (in.signal==planning::Signal::Posture)!=in.pose.has_value()||
               ((in.signal==planning::Signal::AngularRate||in.signal==planning::Signal::SixAxis||in.pose)&&
                   !in.processor->channel.motion))
                throw std::invalid_argument("inconsistent input processing");
            Subscription item{index,in.signal,{},{}};
            auto rule=in.rule;
            rule.action=id;
            // Gesture arbitration and range adjacency are local to a processor.
            // Pose and region hits are independent channels *after* shaping.
            using S=planning::Signal;
            rule.continuous=in.signal==S::AngularRate||in.signal==S::SixAxis||
                in.signal==S::Vector||in.signal==S::TouchVector||in.signal==S::Delta||in.signal==S::Position;
            const bool split=in.pose||in.swipe_mask||in.signal==S::Vector||
                             in.signal==S::TouchVector||in.signal==S::Delta;
            rule.channel=split?plan.channels++:index;
            if(in.swipe_mask){
                auto& t=p.processors[index].touch;
                if(!t||t->action!=behavior::TouchInput::Action::Swipe||in.swipe_mask>255)
                    throw std::invalid_argument("invalid swipe selection");
                item.swipe_mask=in.swipe_mask;
                t->active_directions|=in.swipe_mask;
            }
            rule.members.clear();
            for(const auto& member:in.member_sources){
                rule.members.push_back(plan.channels);
                p.dependencies.emplace_back(plan.channels++,member);
            }
            if(in.pose){
                posture::validate(in.pose->config);
                item.pose=in.pose->config;
            }
            if(in.region){
                item.regions.add(*in.region);
                item.restrict_contact=!in.region->whole();
            }
            if(!p.layers.empty()){
                auto [domain,added]=domains.try_emplace(planning::input_domain(in),Slot(domains.size()));
                const bool primary=action.layer&&!inherited.contains({action.layer,groups.at(action.id)});
                const Slot rank=primary?Slot(p.layers.size()+1-action.layer):0;
                p.claims.push_back({domain->second,rank,bool(in.region&&!in.region->whole())});
            }
            p.names.bindings.push_back(in.binding);
            p.names.slots.push_back(in.slot);
            p.subscriptions.push_back(std::move(item));
            plan.inputs.push_back(std::move(rule));
        }
        for(const auto& out:action.outputs){
            auto effect=out.effect;
            effect.action=id;
            effect.target=plan.targets++;
            plan.outputs.push_back(effect);
            Destination dest{out.route,out.scalar,{}};
            auto& route=dest.route;
            route.action=id;
            if(route.kind==behavior::Route::Kind::Keys){
                for(size_t k=0;k<4;k++)route.keys[k]=port(out.resources.at(k));
            }else route.port=port(out.endpoint);
            p.names.targets.push_back(out.binding);
            p.destinations.push_back(std::move(dest));
        }
        for(const auto& edge:action.edges){
            if(edge.input>=action.inputs.size()||edge.output>=action.outputs.size())
                throw std::invalid_argument("invalid edge");
            p.destinations[base+edge.output].links.push_back({first+Slot(edge.input),edge.conversion});
        }
    }
    p.domain_count=Slot(domains.size());
    return p;
}
}
