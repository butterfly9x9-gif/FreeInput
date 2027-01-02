#include "config/orbit/readers.h"
#include <algorithm>

namespace mapper::config::orbit {
namespace {
// Physical IDs describe positions. Only the virtual connector names vary.
struct Seat { const char *input,*xbox,*sony,*nintendo; };
constexpr Seat seats[]{
    {"A","A","×","B"},{"B","B","○","A"},{"X","X","□","Y"},{"Y","Y","△","X"},
    {"LB","LB","L1","L"},{"RB","RB","R1","R"},{"LT","LT","L2","ZL"},{"RT","RT","R2","ZR"},
    {"View","View","Share","−"},{"Menu","Menu","Options","+"},
    {"↑","↑","↑","↑"},{"→","→","→","→"},{"↓","↓","↓","↓"},{"←","←","←","←"},
    {"LS","LS","LS","LS"},{"RS","RS","RS","RS"},{"L3","L3","L3","L3"},{"R3","R3","R3","R3"},
    {"M1","","主页","主页"},{"Capture","","","截图"},{"C","","","C"},
    {"BackL","","背左","GL"},{"BackR","","背右","GR"},{"FnL","","Fn左",""},
    {"FnR","","Fn右",""},{"Mute","","静音",""},
    {"陀螺仪","","陀螺仪","陀螺仪"},{"触摸板","","触摸板",""}
};
string target(const Seat& seat,const string& model){
    const string input=seat.input;
    if(model=="DS4"&&(input=="BackL"||input=="BackR"||input=="FnL"||input=="FnR"||input=="Mute"))return {};
    if(model=="Switch 1"&&(input=="BackL"||input=="BackR"||input=="C"))return {};
    return model=="Xbox"?seat.xbox:model.starts_with("Switch")?seat.nintendo:seat.sony;
}
string root(string endpoint){
    if(endpoint.starts_with("axis/")){
        if(endpoint.ends_with("+"))endpoint.pop_back();
        if(endpoint.ends_with("−"))endpoint.resize(endpoint.size()-string("−").size());
    }
    return endpoint;
}
// Claim only accepted physical inputs, never dangling rows or condition keys.
// A pad-specific override belongs to its virtual device. Non-pad mappings
// replace that physical input across the profile's enabled pad destinations.
struct Claims {
    std::map<string,std::set<string>> inputs;
    std::set<string> exclusive_outputs;
    explicit Claims(const Review& review){
        for(const auto& action:review.compilation.graph.actions){
            const auto& ports=review.admitted.at(action.id);
            for(size_t i=0;i<action.outputs.size();++i){
                const auto& target=action.outputs[i];
                const auto& port=ports.outputs.at(i).name;
                if(target.route.kind==runtime::Route::Kind::Motion||
                   (target.route.kind==runtime::Route::Kind::Touch&&target.route.surface!=runtime::Route::Surface::Click))
                    exclusive_outputs.insert(port);
                auto& taken=inputs[target.endpoint.starts_with("pad/")?port.substr(0,port.find(" / ")):""];
                for(const auto& source:ports.inputs){
                    const auto& field=*review.compilation.graph.processors.at(source.owner);
                    taken.insert(root(field.endpoint));
                    // Composite members consume axes. Chord/gate dependencies do not.
                    if(field.endpoint.starts_with("stick/")||field.endpoint.starts_with("group/"))
                        for(auto& part:field.dependencies)taken.insert(root(part));
                }
            }
        }
    }
    bool contains(const string& model,const Field& field)const{
        auto match=[&](const string& key){
            auto it=inputs.find(key);
            if(it==inputs.end())return false;
            const auto& set=it->second;
            return set.contains(root(field.endpoint))||std::any_of(field.members.begin(),field.members.end(),
                [&](const auto& part){return set.contains(root(part));});
        };
        return match("")||match(model);
    }
};
PadPair settings(const string& input,bool digital,const string& destination){
    PadPair pair{Value{Object{}},Value{Object{}}};
    const bool trigger=destination=="LT"||destination=="RT"||destination=="L2"||destination=="R2";
    if(input=="触摸板")pair.source=json::parse(R"({"passTouch":true,"touchMode":"raw"})");
    if(input=="触摸板"&&destination=="触摸板")pair.target=json::parse(R"({"touchOutput":{"mode":"raw"}})");
    if(input=="陀螺仪"&&destination=="陀螺仪")pair.source=json::parse(R"({"motion":{"mode":"穿透"}})");
    if(input=="LS"||input=="RS")pair.source=json::parse(R"({"stickShape":{"on":false}})");
    if((input=="LT"||input=="RT")&&!digital){
        // Preserve the full analogue travel. Digital destinations use
        // the standard trigger threshold, including Switch ZL and ZR.
        if(trigger)pair.source=json::parse(R"({"axisBand":[0,100]})");
        else pair.source=json::parse(R"({"axisBand":[20,100]})");
    }
    if(digital&&trigger)
        pair.target=json::parse(R"({"analogOutput":{"type":"trigger","route":"x","paths":{"x":{"mode":"fixed","x":100}}}})");
    return pair;
}
}

PadPair pad_pair(const Catalog& catalog,const string& input,const string& output){
    auto sep=output.find(" / ");
    if(sep==string::npos||output.starts_with("键盘 / ")||output.starts_with("鼠标 / "))
        return {Value{Object{}},Value{Object{}}};
    return settings(input,catalog.resolve(input).type==runtime::Channel::Type::Key,output.substr(sep+3));
}

// The editor receives the same resolved pairs as the compiler. Neither
// direction occupies a history slot or supplies an auto-completion candidate.
static Array pad_routes(View profile,const Catalog& catalog,const Review& review){
    Array rows;
    auto defaults=profile["padDefaults"];
    if(!defaults.p)return rows;
    require(defaults.get<Object>(),"invalid-pad-defaults","padDefaults");
    const Claims taken(review);
    for(auto& [model,item]:defaults.object()){
        View options(item);
        require((model=="Xbox"||model=="DS4"||model=="DSE"||model=="Switch 1"||model=="Switch 2")&&
                options.get<Object>(),"invalid-pad-model","padDefaults",model);
        auto disabled=options["disabled"];
        require(!disabled.p||disabled.get<Array>(),"invalid-pad-defaults",model);
        std::set<string> muted;
        for(View name:disabled.list())muted.insert(id(name,"padDefaults.disabled"));
        if(!options["enabled"].flag(true))continue;
        for(const auto& seat:seats){
            auto name=target(seat,model);
            if(name.empty())continue;
            const string input=seat.input;
            Field field;
            try{field=catalog.resolve(input);}catch(const Failure&){continue;}
            const bool claimed=taken.contains(model,field);
            const bool reserved=taken.exclusive_outputs.contains(model+" / "+name);
            auto pair=settings(input,field.type==runtime::Channel::Type::Key,name);
            rows.push_back(Value{Object{{"input",Value{input}},{"output",Value{model+" / "+name}},
                {"occupied",Value{claimed||reserved}},{"targetOccupied",Value{reserved}},{"disabled",Value{muted.contains(input)}},
                {"group",Value{identity({input,json::compact(pair.source)})}},
                {"source",std::move(pair.source)},{"target",std::move(pair.target)}}});
        }
    }
    return rows;
}

void append_pad_defaults(Review& review,Inputs& reader,View profile){
    auto pairs=pad_routes(profile,reader.catalog,review);
    std::vector<plan::Action> candidates;
    std::map<string,size_t> indices;
    reader.sensors=SensorCheck::Required;
    for(View pair:pairs){
        if(pair["occupied"].flag()||pair["disabled"].flag())continue;
        auto input=pair["input"].str(),port=pair["output"].str();
        auto route=identity({"pad-default",input,json::compact(*pair["source"].p)});
        auto [it,first]=indices.emplace(route,candidates.size());
        std::vector<Issue> notes;
        if(first){
            auto key=route;
            while(review.names.contains(key))key+="/";
            review.names.emplace(key,"整套映射 · "+input);
            auto& action=candidates.emplace_back(plan::Action{key});
            if(input=="触摸板")reader.raw_surface(action,input,identity({key,"in","surface/0"}));
            else reader.read(action,input,pair["source"],key,notes);
            review.labels.emplace(action.inputs.at(0).processor->endpoint,input);
            review.admitted[key].implicit=true;
        }
        auto& action=candidates[it->second];
        auto out=output(port,pair["target"],identity({action.id,"out",port}),notes);
        out.route.fallback=true;
        review.labels.emplace(out.endpoint,port);
        action.outputs.push_back(std::move(out));
    }
    review.pad_routes.emplace("",Value{std::move(pairs)});
    if(candidates.empty())return;
    // Preserve ownership checks across both sets, without reconsidering a rejected action.
    auto& compiled=review.compilation;
    auto& all=compiled.graph.actions;
    all.insert(all.end(),std::make_move_iterator(candidates.begin()),std::make_move_iterator(candidates.end()));
    auto effective=plan::compile(compiled.graph.profile,std::move(all));
    effective.rejected.merge(compiled.rejected);
    compiled=std::move(effective);
}
}
