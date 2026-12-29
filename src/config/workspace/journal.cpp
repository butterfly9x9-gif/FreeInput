#include "config/workspace/journal.h"

namespace mapper::config::workspace {
namespace {
void compare(Strings& path,View left,View right,Array& delta) {
    if (left.get<Object>() && right.get<Object>()) {
        auto walk=[&](const string& k) {
            path.push_back(k);
            compare(path,left[k],right[k],delta);
            path.pop_back();
        };
        for (const auto& [k,_]:left.object()) walk(k);
        for (const auto& [k,_]:right.object()) if (!left[k].p) walk(k);
        return;
    }
    if (left.get<Array>() && right.get<Array>() && left.list().size()==right.list().size()) {
        for (size_t i=0;i<left.list().size();++i) {
            path.push_back(std::to_string(i));
            compare(path,left.at(i),right.at(i),delta);
            path.pop_back();
        }
        return;
    }
    if (left.p && right.p && json::write(*left.p)==json::write(*right.p)) return;
    Object entry{{"path",strings(path)}};
    if (left.p) entry["before"]=*left.p;
    if (right.p) entry["after"]=*right.p;
    delta.push_back(Value{std::move(entry)});
}
// Structural edits keep a profile by identity when its contents are unchanged.
// Changed, added or removed profiles carry their exact value on that side.
// This is private to undo. SDK callers still get ordinary before/after deltas.
void pack_profiles(Value& entry) {
    View diff(entry);
    if(diff["path"].list().size()!=1||diff["path"].at(0).str()!="profiles"||
       !diff["before"].get<Array>()||!diff["after"].get<Array>())return;
    std::map<string,View> previous;
    for(View p:diff["before"].list())previous.emplace(required(p["profileId"]),p);
    Resources same;
    for(View p:diff["after"].list()){
        auto id=required(p["profileId"]);
        if(auto it=previous.find(id);it!=previous.end()&&json::compact(*it->second.p)==json::compact(*p.p))
            same.insert(id);
    }
    for(auto side:{"before","after"}){
        auto& profiles=std::get<Array>(object(entry).at(side).data);
        for(auto& p:profiles){
            auto id=required(View(p)["profileId"]);
            if(same.contains(id))p=Value{std::move(id)};
        }
    }
    object(entry)["byProfileId"]=Value{true};
}
void restore_profiles(Value& document,View entry){
    auto& current=std::get<Array>(object(document).at("profiles").data);
    auto& expected=entry["after"].list();
    check(current.size()==expected.size(),"undo identity conflict");
    std::map<string,Value> retained;
    for(size_t i=0;i<current.size();++i){
        View item(expected[i]);
        if(item.get<string>()){
            auto id=required(item);
            check(View(current[i])["profileId"].str()==id,"undo identity conflict");
            retained.emplace(id,std::move(current[i]));
        }else check(json::compact(current[i])==json::compact(expected[i]),"undo conflict");
    }
    Array restored;
    for(View item:entry["before"].list()){
        if(!item.get<string>())restored.push_back(*item.p);
        else{
            auto node=retained.extract(required(item));
            check(!node.empty(),"undo identity conflict");
            restored.push_back(std::move(node.mapped()));
        }
    }
    check(retained.empty(),"undo identity conflict");
    current=std::move(restored);
}
size_t index(const string& key) {
    size_t i{};
    auto r=std::from_chars(key.data(),key.data()+key.size(),i);
    check(r.ec==std::errc{} && i<4096 && key==std::to_string(i),"invalid undo index");
    return i;
}
}
void record(Array& journal,Object transaction){
    auto& delta=std::get<Array>(transaction.at("changes").data);
    for(auto& entry:delta)pack_profiles(entry);
    journal.push_back(Value{std::move(transaction)});
    // Retain a contiguous suffix. Even a single large import can exceed the
    // soft budget. Keep the newest transaction for exact retries and undo.
    constexpr size_t budget=1024*1024;
    size_t bytes=0,keep=0;
    for(auto it=journal.rbegin();it!=journal.rend()&&keep<32;++it){
        bytes+=json::compact(*it).size()+1;
        if(keep&&bytes>budget)break;
        ++keep;
    }
    journal.erase(journal.begin(),journal.end()-keep);
}
Array changes(const Value& before,const Value& after) {
    Strings path;
    Array delta;
    compare(path,before,after,delta);
    return delta;
}
// Both directions use the same path traversal. For forward edits the transaction
// already guards the whole base revision. Undo additionally checks each value.
static void apply(Value& document,View delta,bool undo) {
    check(delta.get<Array>(), "invalid undo record");
    for (View entry:delta.list()) {
        auto& path=entry["path"].list();
        check(!path.empty() && path.size()<=128,"invalid edit path");
        if(undo&&entry["byProfileId"].flag()){
            restore_profiles(document,entry);
            continue;
        }
        auto* parent=&document;
        for (size_t i=0;i<path.size();++i) {
            string k=View(path[i]).str();
            auto array=std::get_if<Array>(&parent->data);
            auto obj=std::get_if<Object>(&parent->data);
            check(array||obj,"undo conflict");
            Value* target=nullptr;
            if (array && index(k)<array->size()) target=&array->at(index(k));
            if (obj && obj->contains(k)) target=&obj->at(k);
            if (i+1<path.size()) {
                check(target,"undo conflict");
                parent=target;
                continue;
            }
            auto prev=entry[undo?"before":"value"], next=entry["after"];
            if(undo)check(next.p ? target && json::write(*target)==json::write(*next.p) : !target,"undo conflict");
            else check(prev.p||entry["erase"].flag(),"expected value or erase");
            if (obj) {
                if (prev.p) (*obj)[k]=*prev.p;
                else obj->erase(k);
            } else {
                check(target && prev.p,"invalid undo");
                *target=*prev.p;
            }
        }
    }
}
void revert(Value& document,View delta){ apply(document,delta,true); }
void apply_draft(Value& document,View edits){ apply(document,edits,false); }
}
