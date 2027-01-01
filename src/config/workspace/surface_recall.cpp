#include "config/workspace/surface_recall.h"
#include "config/orbit/readers.h"

namespace mapper::config::workspace {
namespace {
bool intersects(View a,View b){
    return a["x"].num()<b["x"].num()+b["w"].num(100)&&b["x"].num()<a["x"].num()+a["w"].num(100)&&
           a["y"].num()<b["y"].num()+b["h"].num(100)&&b["y"].num()<a["y"].num()+a["h"].num(100);
}
bool same_rect(View a,View b){
    for(auto field:{"x","y"})if(a[field].num()!=b[field].num())return false;
    for(auto field:{"w","h"})if(a[field].num(100)!=b[field].num(100))return false;
    return true;
}
Value& destination(Array& zones,View area,bool overlap){
    auto id=required(area["id"]);
    for(auto& zone:zones)if(View(zone)["id"].str()==id)return zone;
    if(!overlap)for(auto& zone:zones)if(same_rect(area,zone))return zone;
    check(overlap||std::none_of(zones.begin(),zones.end(),[&](View z){return intersects(area,z);}),
          "overlapping-region");
    auto& zone=zones.emplace_back(*area.p);
    object(zone).erase("input");
    return zone;
}
struct Owners { Resources actions,slots; };
Owners owners(const Profile& profile,const string& action,const string& port,const string& area){
    Owners result;
    for(auto& [key,row]:profile.rows){
        if(key==action)continue;
        auto& inputs=row.links[In].settings;
        if(!inputs.contains(port))continue;
        for(View entry:View(inputs.at(port))["touchInput"].list()){
            if(entry["area"]["id"].str()!=area)continue;
            result.actions.insert(key);
            result.slots.insert(entry["op"]["id"].str());
        }
    }
    return result;
}
// No other behavior's tuning is imported when rebuilding a missing area.
Value empty_input(View op){
    const auto type=required(op["type"]);
    if(type=="click"||type=="contact"){
        Object gestures;
        for(string trigger:{"按下","长按","双击","组合键","松开"}){
            gestures[trigger]=Value{Object{{"id",Value{uuid()}},{"type",Value{type}},{"trigger",Value{trigger}},
                {"exclusive",Value{op["exclusive"].flag()}},{"hold",number(400)},{"doubleMs",number(300)},
                {"releaseMs",number(100)},{"chordMs",number(80)},{"order",Value{string("held")}},
                {"any",Value{false}},{"members",Value{Array{}}}}};
        }
        return Value{Object{{"type",Value{type}},{"gestures",Value{std::move(gestures)}}}};
    }
    auto input=op.object();
    if(type=="swipe"||op["range"].p){
        input.erase("id");input.erase("direction");input.erase("range");
        Array slots;
        if(type=="swipe"){
            auto ways=op["ways"].str("4");
            for(int i=0;i<8;i+=ways=="free"?8:ways=="4"?2:1)
                slots.push_back(Value{Object{{"id",Value{uuid()}},{"direction",number(i)}}});
        }
        input["slots"]=Value{std::move(slots)};
    }
    return Value{std::move(input)};
}
Object shared_settings(View op){
    const auto type=required(op["type"]);
    if(type=="click"||type=="contact")
        return {{"type",*op["type"].p},{"exclusive",Value{op["exclusive"].flag()}}};
    auto header=fields(op);
    for(auto key:{"id","range","direction"})header.erase(key);
    return header;
}
void install(Value& input,Value& saved,const Owners& live,Resources& affected,bool created){
    View op(saved),current(input);
    const auto type=required(op["type"]);
    check(current["type"].str()==type,"region-type-conflict");
    auto keep=[&]{affected.insert(live.actions.begin(),live.actions.end());};
    auto slot_id=[&](View slot){
        auto id=created?required(op["id"]):required(slot["id"]);
        check(!live.slots.contains(id),"occupied-region-slot");
        object(saved)["id"]=Value{id};
    };
    if(current["gestures"].p){
        auto& gestures=object(object(input).at("gestures"));
        const auto trigger=op["trigger"].str("按下");
        check(gestures.contains(trigger),"unresolved-slot");
        slot_id(gestures.at(trigger));
        bool exclusive=op["exclusive"].flag();
        for(auto& [_,other]:gestures)if(live.slots.contains(View(other)["id"].str())){
            if(exclusive!=View(other)["exclusive"].flag())keep();
            exclusive=View(other)["exclusive"].flag();
        }
        gestures.at(trigger)=saved;
        for(auto& [_,other]:gestures)object(other)["exclusive"]=Value{exclusive};
        return;
    }
    if(!current["slots"].p){
        slot_id(current);
        input=saved;
        return;
    }
    const bool swipe=type=="swipe";
    if(swipe)check(current["ways"].str("4")==op["ways"].str("4"),"direction-mode-conflict");
    auto common=shared_settings(op),existing=current.object();
    check(current["slots"].get<Array>(),"invalid-region-slots");
    auto slots=std::move(std::get<Array>(existing.at("slots").data));
    existing.erase("slots");
    if(!live.actions.empty()&&json::write(Value{common})!=json::write(Value{existing})){
        keep();
        common=std::move(existing);
    }
    auto slot=std::find_if(slots.begin(),slots.end(),[&](View v){
        return swipe?v["direction"].integer()==op["direction"].integer():v["id"].str()==op["id"].str();
    });
    if(slot==slots.end()&&!swipe&&op["range"]["kind"].str()=="whole")
        slot=std::find_if(slots.begin(),slots.end(),[](View v){return v["range"]["kind"].str()=="whole";});
    if(slot==slots.end()){
        check(!swipe&&op["range"].p,"unresolved-slot");
        slots.push_back(Value{Object{{"id",*op["id"].p}}});
        slot=std::prev(slots.end());
    }
    slot_id(*slot);
    object(*slot)["id"]=*op["id"].p;
    if(!swipe&&op["range"].p)object(*slot)["range"]=*op["range"].p;
    common["slots"]=Value{std::move(slots)};
    input=Value{std::move(common)};
}
}
// Compare shared requirements, never another direction or gesture's local
// values. A conflict in one area cannot postpone an independent area.
Resources surface_conflicts(const Profile& profile,const std::map<string,const Preset*>& picks){
    Resources conflicts;
    if(picks.size()<2)return conflicts;
    struct Claim { string action,id,common; View area; };
    std::vector<Claim> prior;
    const bool overlap=View(profile.metadata)["touchBoard"]["overlap"].flag();
    std::map<string,Resources> orientations;
    for(auto& [action,preset]:picks){
        View data(preset->data);
        auto rotation=data["orientation"];
        Object axes{{"flipX",Value{rotation["flipX"].flag()}},{"flipY",Value{rotation["flipY"].flag()}},
                    {"angle",number(size_t(std::clamp(rotation["angle"].num(),0.,360.)))}};
        orientations[json::write(Value{std::move(axes)})].insert(action);
        for(View row:data["touchInput"].list()){
            auto area=row["area"],op=row["op"];
            auto header=shared_settings(op);
            Claim next{action,area["id"].str(),json::write(Value{std::move(header)}),area};
            for(auto& first:prior){
                if(first.action==action)continue;
                if(first.id!=next.id&&(overlap||!intersects(first.area,area)))continue;
                if(first.id==next.id&&same_rect(first.area,area)&&first.common==next.common)continue;
                conflicts.insert(action);
                conflicts.insert(first.action);
            }
            prior.push_back(std::move(next));
        }
    }
    if(orientations.size()>1)
        for(auto& [_,actions]:orientations)conflicts.insert(actions.begin(),actions.end());
    return conflicts;
}
SurfaceRecall recall_surface(const Profile& p,const string& action,const string& port,Value& data){
    SurfaceRecall result;
    View old=View(p.metadata)["touchBoard"];
    result.board=old.p?*old.p:Value{Object{{"version",number(6)},{"zones",Value{Array{}}},
        {"raw",Value{false}},{"overlap",Value{false}}}};
    auto& board=object(result.board);
    if(auto orientation=View(data)["orientation"];orientation.p){
        Resources active;
        for(auto& [key,row]:p.rows)
            if(key!=action&&row.links[In].settings.contains(port))active.insert(key);
        for(auto field:{"flipX","flipY","angle"}){
            if(!orientation[field].p)continue;
            if(active.empty())board[field]=*orientation[field].p;
            else if(orientation[field].num()!=old[field].num()||orientation[field].flag()!=old[field].flag())
                result.affected.insert(active.begin(),active.end());
        }
    }
    check(View(result.board)["zones"].get<Array>()&&!View(result.board)["raw"].flag(),"inactive-surface");
    check(View(data)["touchInput"].get<Array>(),"invalid-region");
    auto& zones=std::get<Array>(board.at("zones").data);
    Resources created,seen;
    for(auto& row:std::get<Array>(object(data).at("touchInput").data)){
        View area=View(row)["area"];
        auto& zone=destination(zones,area,old["overlap"].flag());
        const auto id=required(View(zone)["id"]);
        check(View(row)["op"].get<Object>(),"missing-region-operation");
        auto& saved=object(row).at("op");
        const auto slot=required(View(saved)["id"]);
        check(seen.insert(slot).second,"duplicate-region-slot");
        auto live=owners(p,action,port,id);
        if(!same_rect(area,zone)){
            if(live.actions.empty()){
                for(auto& other:zones)if(&other!=&zone&&!old["overlap"].flag())
                    check(!intersects(area,other),"overlapping-region");
                for(auto field:{"x","y","w","h"}){
                    if(area[field].p)object(zone)[field]=*area[field].p;
                    else object(zone).erase(field);
                }
            }else result.affected.insert(live.actions.begin(),live.actions.end());
        }
        if(!View(zone)["input"].p){
            if(old.p&&old["version"].integer()<6)continue;
            object(zone)["input"]=empty_input(saved);
            created.insert(id);
        }
        install(object(zone).at("input"),saved,live,result.affected,created.contains(id));
        object(object(row).at("area"))["id"]=Value{id};
    }
    orbit::resolve_surface_references(result.board,data,port);
    return result;
}
}
