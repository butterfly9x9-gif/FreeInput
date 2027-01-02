#include "config/workspace/migration.h"
#include "config/workspace/projection.h"
#include "config/orbit/readers.h"
#include "config/orbit/parameters.h"

namespace mapper::config::workspace {
namespace {
// Stable, document-local UUIDs for missing identities. Never use these as
// device IDs. Explicit identities always take precedence over generated ones.
string legacy_id(const string& path){
    string result="00000000-0000-8000-8000-000000000000";
    auto hash=[](std::string_view key,uint64_t seed){
        for(unsigned char c:key)seed=(seed^c)*1099511628211ULL;
        return seed;
    };
    auto h=hash(path,14695981039346656037ULL);
    for(size_t i=0;i<result.size();++i){
        if(i==19)h=hash(path,7809847782465536322ULL);
        if(result[i]=='0'){
            result[i]="0123456789abcdef"[h&15];
            h>>=4;
        }
    }
    return result;
}
struct Audit{
    Object identities;
    Array conversions,unresolved;
    size_t bindings{},variants{},regions{},members{};
    void identify(const string& path,View existing){
        auto id=existing.str();
        if(existing.get<json::Number>())id=json::write(*existing.p);
        identities.emplace(path,Value{id.empty()?legacy_id(path):id});
    }
    void settings(View data,const string& path,View zones={}){
        for(auto key:{"stickRanges","touchInput"}){
            size_t n=0;
            for(View r:data[key].list()){
                const auto location=path+"/"+key+"/"+std::to_string(n++);
                if(r["area"].p){
                    auto area=r["area"];
                    auto id=area["id"].str();
                    identify(location,area["id"]);
                    if(!id.empty()){
                        auto matches=std::count_if(zones.list().begin(),zones.list().end(),
                            [&](View z){return z["id"].str()==id;});
                        if(matches!=1)unresolved.push_back(Value{Object{{"path",Value{location}},
                            {"region",Value{id}},{"matches",number(matches)}}});
                    }
                }else identify(location,r["id"]);
                ++regions;
            }
        }
        auto dependencies=[&](View src,const string& name){
            size_t n=0;
            for(View m:src["members"].list()){
                if(m.get<string>()){
                    identify(name+"/members/"+std::to_string(n),{});
                    ++members;
                }
                ++n;
            }
        };
        dependencies(data,path);
        dependencies(data["motion"]["activation"],path+"/motion/activation");
        if(!data["motion"]["activation"]["key"].str().empty())++members;
    }
    Value count(View doc){
        size_t i=0;
        for(View profile:doc["profiles"].list()){
            auto base="profiles/"+std::to_string(i++);
            identify(base,profile["profileId"]);
            for(const auto& [idx,row]:profile["bindings"].object())for(auto side:sides)
                for(View port:View(row)[name(side)].list()){
                    auto key=idx+"|"+name(side)+"|"+port.str();
                    auto data=profile["params"][key];
                    auto path=base+"/params/"+key;
                    identify(path,data["bindingId"]);
                    settings(data,path,profile["touchBoard"]["zones"]);
                    ++bindings;
                }
            for(const auto& [kind,board]:profile["layout"]["boards"].object()){
                size_t j=0;
                for(View group:View(board)["bundles"].list())
                    settings(group,base+"/boards/"+kind+"/"+std::to_string(j++));
            }
        }
        for(const auto& [_,h]:doc["history"].object())
            for(const auto& [key,v]:View(h)["variants"].object())variants+=View(v).list().size();
        return Value{Object{{"actions",number(doc["names"].list().size())},{"profiles",number(i)},
            {"bindings",number(bindings)},{"variants",number(variants)},{"regions",number(regions)},
            {"members",number(members)}}};
    }
};
// Remove only the foreign fields emitted by the old shared defaults. Keep
// inactive settings of the same output, including its other response curves.
bool upgrade_analog(const string& port,Value& data){
    auto a=View(data)["analogOutput"];
    if(!a.get<Object>())return false;
    const auto type=a["type"].str();
    const bool mouse=port=="鼠标 / 移动";
    const bool imu=port.ends_with(" / 陀螺仪");
    const bool stick=port.ends_with(" / LS")||port.ends_with(" / RS");
    const bool scalar=port.ends_with(" / L2")||port.ends_with(" / R2")||
        port.ends_with(" / LT")||port.ends_with(" / RT")||(!stick&&(type=="trigger"||type=="axis"));
    const bool pad=stick||scalar;
    if(!mouse&&!imu&&!pad)return false;
    auto& analog=object(object(data).at("analogOutput"));
    bool changed=false;
    if(imu){
        for(auto k:{"paths","route","continuousRoute","editAxis","verticalPercent","horizontal","vertical"})
            changed|=analog.erase(k)!=0;
        return changed;
    }
    for(auto k:{"imuMode","space","reverseH","reverseV"})changed|=analog.erase(k)!=0;
    if(mouse){
        std::vector<orbit::Issue> notes;
        return orbit::migrate_mouse(data,notes,port)||changed;
    }
    if(a["paths"].get<Object>())for(auto& [_,lane]:object(analog.at("paths"))){
        if(!View(lane).get<Object>())continue;
        if(scalar)changed|=object(lane).erase("full")!=0;
        for(auto k:{"speed","counts","scale","scaleX","scaleY","viewRoute","angleFlags","verticalPercent"})
            changed|=object(lane).erase(k)!=0;
    }
    return changed;
}
bool clean_input(Value& entry){
    auto data=std::get_if<Object>(&entry.data);
    return data&&orbit::strip_binding_bias(*data);
}
bool convert(Object& params,const string& path,Array& changed){
    bool cleaned=false;
    for(auto& [key,value]:params){
        auto i=key.find("|out|");
        if(i!=string::npos){
            if(!upgrade_analog(key.substr(i+5),value))continue;
        }else if((key.starts_with("in|")||key.find("|in|")!=string::npos)&&clean_input(value)){
            cleaned=true;
        }else continue;
        changed.push_back(Value{path+"/"+key});
    }
    return cleaned;
}
void clean_auto(Object& row){
    if(!row.contains("auto"))return;
    auto& marker=row.at("auto");
    if(View(marker)["in"].p&&View(marker)["settings"].p)clean_input(object(marker).at("settings"));
}
}
void upgrade_output(const string& port,Value& data){
    upgrade_analog(port,data);
}
void upgrade_choices(Array& pending){
    for(auto& item:pending){
        if(!View(item)["options"].get<Array>())continue;
        if(View(item)["side"].str()!="out"){
            for(auto& choice:std::get<Array>(object(item).at("options").data))
                for(const char* k:{"input","settings"})if(View(choice)[k].p)clean_input(object(choice).at(k));
            continue;
        }
        for(auto& choice:std::get<Array>(object(item).at("options").data))
            if(View(choice)["settings"].p)upgrade_output(View(choice)["port"].str(),object(choice).at("settings"));
    }
}
// Normalize every copy before comparing presets, including the snapshot
// that distinguishes a previous automatic choice from a manual edit.
Array upgrade_parameters(Value& draft){
    Array changed;
    auto& doc=object(draft);
    size_t index=0;
    for(auto& profile:std::get<Array>(doc.at("profiles").data)){
        auto base="profiles/"+std::to_string(index++);
        auto& p=object(profile);
        if(p.contains("params"))convert(object(p.at("params")),base+"/params",changed);
        if(p.contains("operationInstances"))
            for(auto& [_,instance]:object(p.at("operationInstances")))
                if(View(instance)["common"].p)clean_input(object(instance).at("common"));
        if(View(profile)["behaviorLayers"].get<Array>())
            for(auto& layer:std::get<Array>(p.at("behaviorLayers").data)){
                if(!View(layer)["rows"].get<Object>())continue;
                for(auto& [id,row]:object(object(layer).at("rows"))){
                    if(View(row)["params"].get<Object>())convert(object(object(row).at("params")),base+"/layers/"+id,changed);
                    if(View(row).get<Object>())clean_auto(object(row));
                }
            }
        if(!p.contains("bindings"))continue;
        for(auto& [idx,row]:object(p.at("bindings"))){
            clean_auto(object(row));
            View marker=View(row)["auto"];
            if(marker["out"].p&&marker["settings"].p&&
               upgrade_analog(marker["out"].str(),object(object(row).at("auto")).at("settings")))
                changed.push_back(Value{base+"/bindings/"+idx+"/auto/settings"});
        }
    }
    // Old receipts may differ only in which editor was visible. Normalize
    // before publishing ordinals so a displayed choice and recall() agree.
    bool merge=false;
    auto clean_receipt=[&](Value& value){
        if(auto data=std::get_if<Object>(&value.data))merge|=orbit::omit_editor_view(*data);
    };
    if(doc.contains("history"))for(auto& [idx,h]:object(doc.at("history"))){
        auto& row=object(h);
        auto base="history/"+idx;
        if(row.contains("settings")){
            auto& settings=object(row.at("settings"));
            merge|=convert(settings,base+"/settings",changed);
            for(auto& [_,entry]:settings)clean_receipt(entry);
        }
        if(!row.contains("variants"))continue;
        for(auto& [key,variants]:object(row.at("variants"))){
            if(!View(variants).get<Array>())continue;
            size_t n=0;
            for(auto& variant:std::get<Array>(variants.data)){
                clean_receipt(variant);
                if(key.starts_with("in|"))merge|=clean_input(variant);
                if(key.starts_with("out|")&&upgrade_analog(key.substr(4),variant))
                    changed.push_back(Value{base+"/variants/"+std::to_string(n)+"/"+idx+"|"+key});
                ++n;
            }
        }
    }
    // Collapse only equivalent variants, retaining the union of their
    // layer origins through the same catalog codec used for recall.
    if(merge){
        auto canonical=encode(decode(draft));
        doc["history"]=std::move(object(canonical).at("history"));
    }
    return changed;
}
Value migrate(View envelope){
    auto revision=envelope["revision"].num(-1);
    check(envelope["schema"].integer()==1 && revision>=0 && std::trunc(revision)==revision &&
        envelope["document"].get<Object>(),"invalid legacy workspace");
    Value draft=*envelope["document"].p;
    auto& doc=object(draft);
    auto names=View(draft)["names"];
    check(names.list().size()<=4096,"invalid legacy action count");
    if(!doc.contains("actionIds")){
        Array ids;
        for(size_t i=0;i<names.list().size();++i)
            ids.push_back(Value{legacy_id("actions/"+std::to_string(i)+"/"+names.at(i).str())});
        doc["actionIds"]=Value{std::move(ids)};
    }
    Audit previous,current;
    auto before=previous.count(draft);
    size_t index=0;
    for(auto& profile:std::get<Array>(doc.at("profiles").data)){
        auto base="profiles/"+std::to_string(index++);
        auto& p=object(profile);
        p.try_emplace("profileId",previous.identities.at(base));
    }
    current.conversions=upgrade_parameters(draft);
    // Use the same codec as a commit. Don't run completion or repair missing
    // bindings here. Preserve the original editor draft until explicit save.
    auto canonical=encode(decode(draft));
    collect_editor(canonical);
    auto after=current.count(project_editor(canonical));
    Array differences;
    for(const auto& [k,v]:View(before).object())
        if(View(v).num()!=View(after)[k].num())differences.push_back(Value{k});
    for(size_t i=0;i<names.list().size();++i)
        current.identify("actions/"+std::to_string(i),View(draft)["actionIds"].at(i));
    Object report{{"before",std::move(before)},{"after",std::move(after)},
        {"changedCounts",Value{std::move(differences)}},{"ids",Value{std::move(current.identities)}},
        {"unresolved",Value{std::move(current.unresolved)}},
        {"converted",Value{std::move(current.conversions)}}};
    return Value{Object{{"editor",std::move(draft)},{"migration",Value{std::move(report)}}}};
}
}
