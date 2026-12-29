#include "config/button_document.h"
#include "config/json.h"
#include <algorithm>
#include <charconv>
#include <map>
#include <set>
#include <stdexcept>

namespace mapper::config {
namespace {
using namespace core::behavior;
using json::Value;
using Object=Value::Object;
using Array=Value::Array;

void check(bool ok,const std::string& reason){
    if(!ok)throw std::invalid_argument(reason);
}
template<class T>
const T& as(const Value& value,const char* name){
    const auto* item=std::get_if<T>(&value.data);
    if(!item)throw std::invalid_argument(std::string("wrong type: ")+name);
    return *item;
}
const Value& field(const Object& obj,const char* name){
    auto it=obj.find(name);
    if(it==obj.end())throw std::invalid_argument(std::string("missing field: ")+name);
    return it->second;
}
void only(const Object& obj,std::initializer_list<std::string_view> allowed){
    for(auto& [key,_]:obj)
        if(std::find(allowed.begin(),allowed.end(),key)==allowed.end())
            throw std::invalid_argument("unknown field: "+key);
}
const std::string& text(const Value& value,const char* name){
    const auto& s=as<std::string>(value,name);
    check(!s.empty()&&s.size()<=256&&s.find('\0')==std::string::npos,std::string("invalid ")+name);
    return s;
}
unsigned number(const Value& value,const char* name){
    const auto& n=as<json::Number>(value,name).text;
    unsigned result{};
    auto [end,ec]=std::from_chars(n.data(),n.data()+n.size(),result);
    check(ec==std::errc{}&&end==n.data()+n.size(),std::string("invalid ")+name);
    return result;
}
const Array& list(const Object& obj,const char* name){
    const auto& items=as<Array>(field(obj,name),name);
    check(!items.empty()&&items.size()<=4096,std::string("invalid list size: ")+name);
    return items;
}
Gesture gesture(const std::string& name){
    if(name=="press")return Gesture::Press;
    if(name=="hold")return Gesture::Hold;
    if(name=="double")return Gesture::Double;
    if(name=="release")return Gesture::Release;
    throw std::invalid_argument("unknown gesture: "+name);
}
}

ButtonProgram compile_buttons(std::string_view bytes){
    auto root=json::parse(bytes);
    const auto& doc=as<Object>(root,"document");
    only(doc,{"schema","buttons","actions"});
    check(number(field(doc,"schema"),"schema")==1,"unsupported button schema");
    ButtonProgram program;
    auto& plan=program.plan;
    auto& timeline=plan.timeline;
    std::map<std::string,Slot> channels;
    for(const auto& value:list(doc,"buttons")){
        const auto& id=text(value,"button id");
        Slot channel=timeline.channels++;
        check(channels.emplace(id,channel).second,"duplicate button: "+id);
        program.buttons.push_back(id);
        auto& input=plan.processors.emplace_back();
        input.source.parts[0]={Field::Button,static_cast<int>(channel)};
    }

    Array resolved;
    std::set<std::string> actions;
    std::map<unsigned,Slot> ports;
    for(const auto& value:list(doc,"actions")){
        const auto& row=as<Object>(value,"action");
        only(row,{"id","name","inputs","keys"});
        const auto& id=text(field(row,"id"),"action id");
        const auto& name=text(field(row,"name"),"action name");
        check(actions.insert(id).second,"duplicate action: "+id);
        const Slot action=timeline.actions++;
        Array sources,destinations;
        std::set<std::pair<Slot,Gesture>> bound;
        for(const auto& source:list(row,"inputs")){
            const auto& binding=as<Object>(source,"input");
            only(binding,{"button","gesture","ms"});
            const auto& key=text(field(binding,"button"),"button");
            auto it=channels.find(key);
            check(it!=channels.end(),id+": unknown button "+key);
            const auto kind=gesture(text(field(binding,"gesture"),"gesture"));
            check(bound.emplace(it->second,kind).second,id+": repeated input");
            Time duration=0;
            if(kind==Gesture::Press)check(!binding.contains("ms"),id+": press has no duration");
            else{
                const auto n=number(field(binding,"ms"),"ms");
                check(n>=1&&n<=10000,id+": ms out of range");
                duration=n*ms;
            }
            check(timeline.inputs.size()<4096,"too many input bindings");
            timeline.inputs.push_back({action,it->second,kind,false,duration});
            const auto& input=timeline.inputs.back();
            plan.subscriptions.push_back({input.channel,core::planning::Signal::Button,{},{}});
            sources.push_back(Value{Object{
                {"index",Value{json::Number{std::to_string(input.channel)}}},
                {"button",Value{program.buttons.at(input.channel)}},
                {"gesture",field(binding,"gesture")},
                {"duration_ns",Value{json::Number{std::to_string(input.duration)}}}
            }});
        }
        std::set<unsigned> targets;
        for(const auto& key:list(row,"keys")){
            const unsigned usage=number(key,"keyboard usage");
            check((usage>=4&&usage<=0xa4)||(usage>=0xe0&&usage<=0xe7),id+": unsupported keyboard usage");
            check(targets.insert(usage).second,id+": repeated target");
            const auto [port,added]=ports.emplace(usage,timeline.targets);
            if(added){
                program.usages.push_back(usage);
                auto& route=plan.destinations.emplace_back().route;
                route.kind=Route::Kind::Digital;
                route.port=timeline.targets++;
            }
            check(timeline.outputs.size()<4096,"too many output bindings");
            timeline.outputs.push_back({action,port->second});
            const auto index=plan.destinations.at(port->second).route.port;
            destinations.push_back(Value{json::Number{std::to_string(program.usages.at(index))}});
        }
        resolved.push_back(Value{Object{
            {"id",Value{id}},{"name",Value{name}},
            {"inputs",Value{std::move(sources)}},{"usages",Value{std::move(destinations)}}
        }});
    }
    for(auto code:program.usages)plan.names.ports.push_back("keyboard/"+std::to_string(code));
    program.document=json::write(root);
    check(program.document.size()<=4*1024*1024,"saved document exceeds 4 MiB");
    program.explanation=json::write(Value{Object{
        {"plan",Value{json::Number{"1"}}},
        {"source",Value{std::string("simulated-buttons")}},
        {"sink",Value{std::string("keyboard-recorder")}},
        {"actions",Value{std::move(resolved)}}
    }});
    return program;
}
}
