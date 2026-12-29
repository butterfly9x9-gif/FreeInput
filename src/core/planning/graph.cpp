#include "core/planning/graph.h"
#include <set>
#include <stdexcept>

namespace mapper::core::planning {
namespace {
std::optional<Issue> connect(Action& action){
    for(const auto& source:action.inputs){
        if(!source.processor||source.binding.empty()||source.processor->owner.empty())
            return Issue{"missing-owner",source.binding,{}};
        if((source.processor->operation==Operation::Direct)!=source.slot.empty())
            return Issue{"invalid-slot",source.binding,source.slot};
    }
    if(action.inputs.empty()||action.outputs.empty())return Issue{"incomplete","bindings",{}};
    if(action.inputs.size()>4096/action.outputs.size())return Issue{"too-many-routes","bindings",{}};
    action.edges.clear();
    for(size_t i=0;i<action.inputs.size();++i){
        const auto& source=action.inputs[i];
        for(size_t j=0;j<action.outputs.size();++j){
            const auto& target=action.outputs[j];
            using P=behavior::Route::Projection;
            const auto projection=target.route.projection;
            auto conversion=convert(source.signal,target.transfer,target.scalar,projection==P::X||projection==P::Y);
            if(conversion==Conversion::Reject){
                Issue issue{"incompatible",target.binding,source.binding};
                if(source.signal==Signal::AngularRate&&target.transfer==Transfer::Speed)
                    issue.reason="angle-required";
                return issue;
            }
            if(conversion==Conversion::NeedProjection)
                return Issue{"projection-required",target.binding,source.binding};
            action.edges.push_back({i,j,conversion});
        }
    }
    return {};
}
}
Compilation compile(string profile,std::vector<Action> candidates){
    Compilation result;
    result.graph.profile=std::move(profile);
    auto& rejected=result.rejected;
    std::map<string,string> bindings;
    std::map<std::pair<string,string>,string> slots;
    std::map<string,std::pair<const Processor*,string>> owners;
    auto conflict=[&](const string& first,const string& second,string field){
        rejected.try_emplace(first,Issue{"duplicate-ownership",field,second});
        rejected.try_emplace(second,Issue{"duplicate-ownership",field,first});
    };
    std::set<string> action_ids;
    for(auto& action:candidates){
        if(action.id.empty()||!action_ids.insert(action.id).second)
            throw std::invalid_argument("missing or duplicate action identity");
        if(auto issue=connect(action)){
            rejected.emplace(action.id,*issue);
            continue;
        }
        auto bind=[&](const string& id){
            auto [it,ok]=bindings.emplace(id,action.id);
            if(!ok)conflict(it->second,action.id,id);
        };
        for(const auto& source:action.inputs){
            bind(source.binding);
            const auto& p=*source.processor;
            auto [owner,added]=owners.try_emplace(p.owner,source.processor.get(),action.id);
            if(!added&&(p.operation==Operation::Direct||owner->second.first!=source.processor.get()))
                conflict(owner->second.second,action.id,p.owner);
            auto [it,ok]=slots.emplace(std::make_pair(p.owner,source.slot),action.id);
            if(!ok)conflict(it->second,action.id,p.owner);
        }
        for(const auto& target:action.outputs)bind(target.binding);
    }
    for(auto& action:candidates){
        if(rejected.contains(action.id))continue;
        for(const auto& input:action.inputs)
            result.graph.processors.try_emplace(input.processor->owner,input.processor);
        result.graph.actions.push_back(std::move(action));
    }
    return result;
}
}
