#include "config/workspace/migration.h"

namespace mapper::config::workspace {
namespace {
using Translation=std::map<string,string>;
constexpr auto format="FreeInput.profile";

size_t locate(const Workspace& w,const string& id) {
    for(size_t i=0;i<w.profiles.size();++i)if(w.profiles[i].id==id)return i;
    throw std::invalid_argument("unknown profile");
}
string library(const Profile& p) { return View(p.metadata)["libraryId"].str(); }

string available_name(const Workspace& w,const string& title) {
    Resources used;
    for(const auto& p:w.profiles)used.insert(normalize(View(p.metadata)["name"].str()));
    auto result=title;
    for(size_t n=2;used.contains(normalize(result));++n)
        result=title+" ("+std::to_string(n)+")";
    check(result.size()<=512,"profile name too long");
    return result;
}

// Indexed editor drafts, action identities and OCR dictionaries use different
// keys. Translate them together, leaving operation and slot IDs profile-local.
void translate(Profile& p,const Translation& ids,const Translation& indices) {
    reindex(p.unused,indices);
    std::map<string,Row> rows;
    for(auto& [id,row]:p.rows)if(ids.contains(id))rows.emplace(ids.at(id),std::move(row));
    p.rows=std::move(rows);
    auto& meta=object(p.metadata);
    if(meta.contains("behaviorLayers"))for(auto& layer:std::get<Array>(meta.at("behaviorLayers").data)){
        if(View(layer)["conditions"].get<Array>())
            for(auto& item:std::get<Array>(object(layer).at("conditions").data)){
                auto source=View(item)["action"].str();
                if(ids.contains(source))object(item)["action"]=Value{ids.at(source)};
            }
        Object overrides;
        for(auto& [id,row]:object(object(layer)["rows"]))
            if(ids.contains(id))overrides.emplace(ids.at(id),std::move(row));
        object(layer)["rows"]=Value{std::move(overrides)};
    }
    if(meta.contains("gameNames")){
        Object labels;
        for(auto& [id,label]:object(meta.at("gameNames")))
            if(ids.contains(id))labels.emplace(ids.at(id),Value{required(label)});
        meta["gameNames"]=Value{std::move(labels)};
    }
    if(meta.contains("gameWords")){
        auto& words=object(meta.at("gameWords"));
        std::erase_if(words,[&](const auto& word){return !ids.contains(View(word.second).str());});
        for(auto& [_,ref]:words)ref=Value{ids.at(View(ref).str())};
    }
}

void validate_variant(const Profile& p) {
    validate_ownership(p);
    View meta(p.metadata);
    auto layout=meta["layout"];
    check(!layout.p||layout.get<Object>(),"invalid layout");
    for(auto device:{meta["controller"],layout["lastInput"]})if(device.p){
        required(device["kind"]);
        check(device["ports"].get<Array>(),"invalid device ports");
        if(device["key"].p)required(device["key"]);
        for(auto field:{"buttons","axes","contacts"}){
            int count=device[field].integer();
            check(count>=0&&count<=4096,"invalid device channels");
        }
    }
    if(layout["device"].p)required(layout["device"]);
    check(!layout["boards"].p||layout["boards"].get<Object>(),"invalid boards");
    for(const auto& [_,board]:layout["boards"].object()){
        View b(board);
        check(b.get<Object>()&&b["labels"].get<Object>()&&b["offsets"].get<Object>()&&
              b["open"].get<Array>(),"invalid board");
    }
}
}

Value export_profile(const Workspace& w,const string& id) {
    const auto& target=w.profiles[locate(w,id)];
    const auto group=library(target);
    Workspace bundle;
    Resources used;
    for(const auto& p:w.profiles){
        if(p.id!=id&&(group.empty()||library(p)!=group))continue;
        if(p.id==id)bundle.active=bundle.profiles.size();
        auto& copy=bundle.profiles.emplace_back(p);
        for(View layer:View(p.metadata)["behaviorLayers"].list()){
            for(auto& [id,_]:layer["rows"].object())used.insert(id);
            for(View item:layer["conditions"].list())if(item["action"].p)used.insert(item["action"].str());
        }
        for(auto& [key,row]:copy.rows){
            if(!row.links[In].ports.empty()||!row.links[Out].ports.empty()||
               row.extra.contains("member")||row.defer||row.links[In].cleared||row.links[Out].cleared)used.insert(key);
            // Materialize defaults so the recipient's remembered values cannot replace them.
            for(auto& link:row.links)link.implicit.clear();
        }
        for(auto& [key,_]:p.unused){
            auto sep=key.find('|');
            if(sep==string::npos)continue;
            size_t index{};
            auto parsed=std::from_chars(key.data(),key.data()+sep,index);
            if(parsed.ec==std::errc{}&&parsed.ptr==key.data()+sep&&index<w.actions.size())
                used.insert(w.actions[index].id);
        }
        View meta(p.metadata);
        for(auto& [key,_]:meta["gameNames"].object())used.insert(key);
        for(auto& [_,ref]:meta["gameWords"].object())used.insert(View(ref).str());
    }
    Translation ids,indices;
    for(size_t i=0;i<w.actions.size();++i){
        auto& a=w.actions[i];
        auto& index=indices[std::to_string(i)];
        if(!used.contains(a.id))continue;
        index=std::to_string(bundle.actions.size());
        ids[a.id]=a.id;
        bundle.actions.push_back(Action{a.id,a.title,a.aliases});
    }
    for(auto& p:bundle.profiles)translate(p,ids,indices);
    return Value{Object{{"format",Value{string(format)}},{"version",number(1)},{"document",encode(bundle)}}};
}

void import_profile(Workspace& w,View file) {
    check(file["format"].str()==format&&file["version"].integer()==1,"unsupported profile file");
    auto doc=file["document"];
    check(doc["actionIds"].get<Array>()&&doc["history"].object().empty(),"invalid profile catalog");
    auto normalized=*doc.p;
    upgrade_parameters(normalized);
    auto bundle=decode(normalized,true);
    auto title=required(View(bundle.current().metadata)["name"]);
    auto copy=available_name(w,title);
    auto group=bundle.profiles.size()>1?uuid():string{};
    auto original=library(bundle.current());
    check(group.empty()||!original.empty(),"missing profile group");
    for(const auto& p:bundle.profiles){
        check(library(p)==original&&View(p.metadata)["name"].str()==title,"mixed profile groups");
        validate_variant(p);
    }
    std::map<string,size_t> by_name;
    for(size_t i=0;i<w.actions.size();++i)by_name.emplace(normalize(w.actions[i].title),i);
    Resources seen;
    Translation ids,indices;
    for(size_t i=0;i<bundle.actions.size();++i){
        auto& a=bundle.actions[i];
        auto name=normalize(a.title);
        check(seen.insert(name).second,"duplicate profile action");
        auto [it,added]=by_name.emplace(name,w.actions.size());
        if(added){
            check(w.actions.size()<4096,"action limit");
            w.actions.push_back(Action{uuid(),a.title});
        }
        auto& dest=w.actions[it->second];
        Resources labels{name};
        for(auto& alias:dest.aliases)labels.insert(normalize(alias));
        for(auto& alias:a.aliases)if(labels.insert(normalize(alias)).second){
            dest.aliases.push_back(alias);
        }
        ids[a.id]=dest.id;
        indices[std::to_string(i)]=std::to_string(it->second);
    }
    w.active=w.profiles.size()+bundle.active;
    for(auto& p:bundle.profiles){
        translate(p,ids,indices);
        p.id=uuid();
        auto& meta=object(p.metadata);
        meta["name"]=Value{copy};
        if(group.empty())meta.erase("libraryId");
        else meta["libraryId"]=Value{group};
        w.profiles.push_back(std::move(p));
    }
}

void rename_profile(Workspace& w,View cmd) {
    const auto id=required(cmd["profile"]);
    const auto group=library(w.profiles[locate(w,id)]);
    auto title=required(cmd["name"]);
    check(title.find_first_of("\r\n\t")==string::npos,"invalid profile name");
    title=title.substr(title.find_first_not_of(' '));
    title.resize(title.find_last_not_of(' ')+1);
    auto belongs=[&](const Profile& p){return p.id==id||(!group.empty()&&library(p)==group);};
    const auto key=normalize(title);
    check(!key.empty(),"invalid profile name");
    for(const auto& p:w.profiles)if(!belongs(p))
        check(normalize(View(p.metadata)["name"].str())!=key,"duplicate profile name");
    for(auto& p:w.profiles)if(belongs(p))object(p.metadata)["name"]=Value{title};
}

void delete_profile(Workspace& w,View cmd) {
    auto id=required(cmd["profile"]),scope=required(cmd["scope"]);
    check(scope=="variant"||scope=="library","invalid deletion scope");
    auto index=locate(w,id);
    auto group=library(w.profiles[index]);
    auto active=w.current().id;
    std::erase_if(w.profiles,[&](const Profile& p){
        return p.id==id||(scope=="library"&&!group.empty()&&library(p)==group);
    });
    if(w.profiles.empty()){
        auto& p=w.profiles.emplace_back();
        p.id=uuid();
        p.metadata=Value{Object{{"name",Value{string("默认配置")}}}};
    }
    w.active=std::min(index,w.profiles.size()-1);
    for(size_t i=0;i<w.profiles.size();++i){
        auto& p=w.profiles[i];
        if(p.id==active){ w.active=i;break; }
        if(!group.empty()&&library(p)==group)w.active=i;
    }
}
}
