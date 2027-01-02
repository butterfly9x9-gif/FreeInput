#include "config/orbit/readers.h"
#include "config/orbit/physical.h"

namespace mapper::config::orbit {
namespace {
size_t index(const string& key,size_t count){
    size_t result{};
    auto r=std::from_chars(key.data(),key.data()+key.size(),result);
    require(r.ec==std::errc{}&&r.ptr==key.data()+key.size()&&result<count&&key==std::to_string(result),
            "invalid-action-reference","bindings",key);
    return result;
}

}

// An editor may inspect an unbound operation. Decode with the same field,
// slot and capability rules as a saved binding, without inventing a target.
Review observe(View request){
    auto profile=request["profile"];
    Catalog catalog(profile);
    Inputs reader{catalog,profile["operationInstances"],{}, {}};
    auto port=id(request["port"],"observe.port");
    Review review;
    review.device=catalog.device;
    review.names.emplace("probe",port);
    auto& graph=review.compilation.graph;
    plan::Action action{"probe"};
    reader.read(action,port,request["settings"],"probe",review.notes["probe"]);
    std::set<string> bindings;
    for(auto& input:action.inputs){
        require(bindings.insert(input.binding).second,"duplicate-slot","probe",input.slot);
        graph.processors.emplace(input.processor->owner,input.processor);
    }
    graph.actions.push_back(std::move(action));
    return review;
}

Review inspect(std::string_view document,const SourceLayout* source){
    auto root=json::parse(document);
    View doc(root);
    auto review=inspect_base(doc,source);
    append_layers(review,doc,source);
    return review;
}
Review inspect_base(View doc,const SourceLayout* source){
    auto profiles=doc["profiles"],names=doc["names"],ids=doc["actionIds"];
    require(!names.list().empty()&&names.list().size()<=4096&&profiles.get<Array>(),
            "invalid-document","profiles/names");
    auto selected=bounded(doc,"profile",-1,0,int(profiles.list().size())-1);
    View profile=profiles.at(selected),rows=profile["bindings"],settings=profile["params"];
    require(rows.get<Object>()&&(!settings.p||settings.get<Object>()),"invalid-profile","bindings/params");
    require(!ids.p||ids.list().size()==names.list().size(),"invalid-action-ids","actionIds");
    Review review;
    if(source)if(auto field=source_mismatch(profile,*source))throw Failure("source-mismatch",field);
    Catalog catalog(profile,source);
    review.device=catalog.device;
    review.fields=catalog.directory();
    Inputs reader{catalog,profile["operationInstances"],{}, {}};
    std::vector<plan::Action> candidates;
    std::map<string,Issue> rejected;
    std::vector<string> actions;
    string profile_id=profile["profileId"].str();
    if(profile_id.empty()){
        profile_id=identity({"legacy-profile",profile["libraryId"].str(),profile["controller"]["key"].str(),
                             profile["controller"]["signature"].str(),std::to_string(selected)});
        review.notes[""].push_back({"legacy-profile-id","profile",profile_id});
    }
    for(size_t i=0;i<names.list().size();++i){
        auto key=ids.p?id(ids.at(i),"actionIds"):"legacy-action/"+std::to_string(i);
        require(review.names.emplace(key,id(names.at(i),"names")).second,"duplicate-action","actionIds",key);
        actions.push_back(key);
    }
    if(!ids.p)review.notes[""].push_back({"legacy-action-ids","actionIds","snapshot-local"});
    for(auto& [row_key,item]:rows.object()){
        auto& key=actions[index(row_key,actions.size())];
        plan::Action action{key};
        View row(item);
        string path="bindings."+row_key;
        try{
            require(row["in"].get<Array>()&&row["out"].get<Array>(),"invalid-binding",path);
            if(row["in"].list().empty()&&row["out"].list().empty())continue;
            reader.sensors=action_sensors(row["in"].list().size());
            for(string side:{"in","out"}){
                std::set<string> endpoints;
                for(View entry:row[side].list()){
                    auto port=id(entry,path+"."+side);
                    path=row_key+"|"+side+"|"+port;
                    require(endpoints.insert(port).second,"duplicate-endpoint",path);
                    View p=settings[path];
                    require(!p.p||p.get<Object>(),"invalid-parameters",path);
                    if(side=="in"){
                        const auto before=action.inputs.size();
                        Value effective;
                        reader.read(action,port,p,path,review.notes[key],&effective);
                        if(action.inputs.size()!=before){
                            const auto& processor=*action.inputs.back().processor;
                            const auto& motion=processor.channel.motion;
                            review.admitted[key].inputs.push_back({port,motion&&motion->needs_gravity(),std::move(effective),processor.owner});
                            review.labels.emplace(action.inputs.back().processor->endpoint,port);
                        }
                    }else{
                        require(!p["instanceId"].p&&!p["slotIds"].p,"invalid-output-reference",path);
                        auto binding=p["bindingId"].p?id(p["bindingId"],path):string{};
                        auto target=output(port,p,binding,review.notes[key]);
                        if(binding.empty())target.binding=identity({key,"out",target.endpoint});
                        review.labels.emplace(target.endpoint,port);
                        review.admitted[key].outputs.push_back({port,false,port_settings(p,{}),{}});
                        action.outputs.push_back(std::move(target));
                    }
                }
            }
            candidates.push_back(std::move(action));
        }catch(const Failure& e){
            rejected.emplace(key,e.issue);
        }catch(const std::invalid_argument& e){
            rejected.emplace(key,Issue{"invalid-parameter",path,e.what()});
        }
    }
    review.labels.merge(reader.member_labels);
    review.compilation=plan::compile(profile_id,std::move(candidates));
    review.compilation.rejected.merge(rejected);
    if(profile["padDefaults"].p)append_pad_defaults(review,reader,profile);
    return review;
}
}
