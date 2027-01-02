#pragma once
#include "config/orbit/import.h"
#include "config/behavior_fields.h"
#include <utility>

namespace mapper::config::orbit {
namespace plan=core::planning;
namespace runtime=core::behavior;
using std::string;
using json::View;
using json::Value;
using Object=Value::Object;
using Array=Value::Array;
// A direct subscription owns its binding. Multiple subscriptions may
// independently consume the same physical endpoint.
inline string direct_owner(const string& binding){ return "direct/"+binding; }
Value port_settings(View params,View instance);
void resolve_surface_references(View board,Value& params,const string& key);
using plan::Issue;

struct Failure : std::invalid_argument {
    Issue issue;
    Failure(string code,string field,string detail={})
        :std::invalid_argument(code),issue{std::move(code),std::move(field),std::move(detail)}{}
};
inline void require(bool ok,string code,string field,string detail={}){
    if(!ok)throw Failure(std::move(code),std::move(field),std::move(detail));
}
inline string id(View value,const string& path){
    auto key=value.str();
    require(!key.empty()&&key.size()<=512&&key.find('\0')==string::npos,"invalid-id",path);
    return key;
}
inline int bounded(View v,const string& key,int def,int lo,int hi){
    auto n=v[key];
    require(!n.p||n.get<json::Number>(),"invalid-integer",key);
    int result=n.integer(def);
    require(lo<=result&&result<=hi,"out-of-range",key);
    return result;
}
inline string identity(std::initializer_list<std::string_view> parts){
    // Length framing prevents separators in HID labels or group IDs colliding.
    string key;
    for(auto part:parts)key+=std::to_string(part.size())+"."+string(part);
    return key;
}
struct Field {
    string endpoint;
    runtime::Channel::Type type;
    std::vector<string> members;
};
class Catalog {
    const SourceLayout* source_;
    View descriptor_,board_;
    std::set<string> available_,digital_;
    std::map<string,View> bundles_;
    std::set<string> duplicate_;
    Value layout_doc_;
    Field physical(const string&)const;
public:
    const string device;
    const fields::Layout layout;
    explicit Catalog(View profile,const SourceLayout* =nullptr);
    Catalog(const Catalog&)=delete;
    Catalog& operator=(const Catalog&)=delete;
    Field resolve(const string&)const;
    bool capable(const string& flag)const;
    std::map<string,string> directory()const;
};
core::geometry::Region region(View);
// Check a proposed binding on its own. A saved multi-input action can still
// run its independent sources when the gravity-dependent input is unavailable.
enum class SensorCheck { Required, Deferred, AllowPartial };
inline SensorCheck action_sensors(size_t input_ports){
    return input_ports>1?SensorCheck::AllowPartial:SensorCheck::Required;
}
struct Inputs {
    const Catalog& catalog;
    View instances;
    std::map<string,std::shared_ptr<const plan::Processor>> shared;
    std::map<string,string> member_labels;
    SensorCheck sensors{SensorCheck::Required};
    void subscribe(plan::Input&,const string&,View);
    void raw_surface(plan::Action&,const string& port,const string& binding);
    void surface(plan::Action&,const string&,View,const string&,Value*);
    void read(plan::Action&,const string& port,View settings,const string& key,
              std::vector<Issue>& warnings,Value* effective=nullptr);
};
Review observe(View request);
struct PadPair {Value source,target;};
PadPair pad_pair(const Catalog&,const string& input,const string& output);
void append_pad_defaults(Review&,Inputs&,View profile);
Review inspect_base(View,const SourceLayout*);
Value project_layer(View doc,View layer);
void append_layers(Review&,View,const SourceLayout*);
Array unsupported_outputs(View catalog);
bool migrate_mouse(Value& settings,std::vector<Issue>& notes,const string& binding);
plan::Output output(const string& port,View settings,string binding,std::vector<Issue>& warnings);
}
