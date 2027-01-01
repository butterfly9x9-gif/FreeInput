#include "config/orbit/readers.h"
#include "contracts/virtual_models.h"

namespace mapper::config::orbit {
namespace {
using T=plan::Transfer;
using K=runtime::Route::Kind;
Value number(double v){return Value{json::Number{std::to_string(v)}};}
unsigned usage(const string& name){
    static const std::map<string,unsigned> other{
        {"Enter",40},{"Esc",41},{"Back",42},{"Tab",43},{"Space",44},{"-",45},{"=",46},
        {"[",47},{"]",48},{"\\",49},{";",51},{"'",52},{"\x60",53},{",",54},{".",55},{"/",56},
        {"Caps",57},{"PrtSc",70},{"ScrLk",71},{"Pause",72},{"Ins",73},{"Home",74},
        {"PgUp",75},{"Del",76},{"End",77},{"PgDn",78},{"→",79},{"←",80},{"↓",81},
        {"↑",82},{"Menu",101},{"Ctrl",224},{"Shift",225},{"Alt",226},{"Win",227},
        {"RCtrl",228},{"RShift",229},{"RAlt",230},{"RWin",231}
    };
    if(name.size()==1){
        if(name[0]>='A'&&name[0]<='Z')return name[0]-'A'+4;
        if(name[0]>='1'&&name[0]<='9')return name[0]-'1'+30;
        if(name=="0")return 39;
    }
    if(name.starts_with("F"))for(unsigned n=1;n<=12;n++)if(name=="F"+std::to_string(n))return 57+n;
    if(auto it=other.find(name);it!=other.end())return it->second;
    throw Failure("invalid-key","keyDirections");
}
string keyboard(const string& key){return "keyboard/"+std::to_string(usage(key));}

string decode(std::string_view value){
    string result;
    for(size_t i=0;i<value.size();++i){
        if(value[i]!='%'){result+=value[i];continue;}
        require(i+2<value.size(),"bad-encoding","keyDirections");
        unsigned code{};
        auto first=value.data()+i+1;
        auto r=std::from_chars(first,first+2,code,16);
        require(r.ec==std::errc{}&&r.ptr==first+2&&code<256,"bad-encoding","keyDirections");
        result+=char(code);i+=2;
    }
    return result;
}

std::vector<string> expand(std::string_view label,View overrides){
    std::vector<string> keys;
    if(overrides.p){
        for(View member:overrides.list())keys.push_back(keyboard(id(member,"keyDirections")));
    }else{
        for(;;){
            auto comma=label.find(',');
            keys.push_back(keyboard(decode(label.substr(0,comma))));
            if(comma==std::string_view::npos)break;
            label.remove_prefix(comma+1);
        }
    }
    require(keys.size()==4&&std::set<string>(keys.begin(),keys.end()).size()==4,
            "invalid-direction-group","keyDirections");
    return keys;
}

struct Target {
    string endpoint;
    K kind;
    T mode;
    bool scalar{};
    double gyro_limit{};
};

void validate_choice(View p,const string& key,std::initializer_list<std::string_view> options){
    auto value=p[key];
    if(value.p)require(value.get<string>()&&std::find(options.begin(),options.end(),value.str())!=options.end(),
                       "unknown-output-mode",key,value.str());
}

Target classify(const string& model,const string& key,View settings){
    if(model=="键盘")return {keyboard(key),K::Digital,T::Button};
    if(model=="鼠标"){
        if(key=="移动")return {"mouse/move",K::Mouse,T::Speed};
        if(key=="滚轮上"||key=="滚轮下")return {key=="滚轮上"?"mouse/wheel/up":"mouse/wheel/down",K::Digital,T::Wheel};
        const string names[]{"左键","右键","中键","侧键1","侧键2"};
        for(int i=0;i<5;i++)if(names[i]==key)return {"mouse/"+std::to_string(i+1),K::Digital,T::Button};
        throw Failure("unsupported-target","mouse",key);
    }
    static const std::map<string,string> models{{"Xbox","xbox"},{"DS4","ds4"},{"DSE","dse"},
        {"Switch 1","switch1"},{"Switch 2","switch2"}};
    require(models.contains(model),"unknown-target","model",model);
    const string prefix="pad/"+models.at(model)+"/";
    bool sony=model=="DS4"||model=="DSE",sw=model.starts_with("Switch");
    if(key=="LS"||key=="RS")return {prefix+key,K::Analog,T::Continuous};
    if(!sw&&(key=="LT"||key=="RT"||key=="L2"||key=="R2"))
        return {prefix+(key.starts_with("L")?"LT":"RT"),K::Analog,T::Continuous,true};
    if(key=="陀螺仪"&&model!="Xbox"){
        auto a=settings["analogOutput"];
        require(!a.p||a.get<Object>(),"invalid-output","analogOutput");
        validate_choice(a,"imuMode",{"raw","match"});
        if(a["imuMode"].str()=="match")validate_choice(a,"space",{"local_yaw","local_roll","world","player"});
        auto scale=contracts::virtual_model(models.at(model))->gyro_scale;
        return {prefix+"imu",K::Motion,settings["analogOutput"]["imuMode"].str()=="match"?T::Match:T::RawMotion,
                false,32767./scale};
    }
    if(key=="触摸板"&&sony){
        auto p=settings["touchOutput"];
        require(!p.p||p.get<Object>(),"invalid-output","touchOutput");
        validate_choice(p,"mode",{"fixed","click","move","raw"});
        validate_choice(p,"slot",{"auto","one","two"});
        for(auto field:{"x","y","radius"}){
            auto n=p[field];
            require(!n.p||(n.get<json::Number>()&&n.num()>=0&&n.num()<=100),
                    "invalid-output","touchOutput",field);
        }
        if(p["mode"].str()=="move")validate_choice(p,"move",{"absolute","relative","stick"});
        auto mode=p["mode"].str("fixed"),move=p["move"].str("absolute");
        T transfer=mode=="raw"?T::RawTouch:mode=="click"?T::Button:mode!="move"?T::Fixed:
            move=="absolute"?T::Absolute:move=="relative"?T::Relative:T::Offset;
        return {prefix+"touch",K::Touch,transfer};
    }
    static const std::map<string,string> common{
        {"↑","up"},{"→","right"},{"↓","down"},{"←","left"},{"L3","l3"},{"R3","r3"},
        {"A","a"},{"B","b"},{"X","x"},{"Y","y"},{"×","a"},{"○","b"},{"□","x"},{"△","y"},
        {"LB","lb"},{"L1","lb"},{"L","lb"},{"RB","rb"},{"R1","rb"},{"R","rb"}};
    static const std::map<string,string> extra{{"静音","mute"},{"截图","capture"},{"主页","home"},
        {"−","minus"},{"+","plus"},{"GL","gl"},{"GR","gr"},{"C","c"},{"背左","back-l"},{"背右","back-r"},
        {"Fn左","fn-l"},{"Fn右","fn-r"},{"Share","share"},{"Options","options"},
        {"View","view"},{"Menu","menu"},{"ZL","zl"},{"ZR","zr"}};
    if(common.contains(key))return {prefix+common.at(key),K::Digital,T::Button};
    const bool supported=(sony&&(key=="Share"||key=="Options"||key=="主页"))||
        (model=="DSE"&&(key=="静音"||key=="Fn左"||key=="Fn右"||key=="背左"||key=="背右"))||
        (sw&&(key=="ZL"||key=="ZR"||key=="截图"||key=="主页"||key=="−"||key=="+"))||
        (model=="Switch 2"&&(key=="GL"||key=="GR"||key=="C"))||
        (model=="Xbox"&&(key=="View"||key=="Menu"));
    require(supported,"unsupported-target",model,key);
    return {prefix+extra.at(key),K::Digital,T::Button};
}

}

// Interpret legacy percentages once at import. Never write through to the source.
void migrate_view_gain(Object& path,std::vector<Issue>& notes,const string& binding){
    Value original{path};View p(original);
    if(!p["verticalPercent"].p)return;
    const auto percent=p["verticalPercent"].num();
    auto gain=[](double n){return std::clamp(std::round(n/10),1.,100.)*10;};
    double common=gain(p["scale"].num(100));
    if(p["viewRoute"].str(percent==100?"xy":"split")=="split"){
        path["viewRoute"]=Value{string("split")};
        path["scaleX"]=number(gain(p["scaleX"].num(common)));
        path["scaleY"]=number(gain(p["scaleY"].num(common*percent/100)));
    }
    path.erase("verticalPercent");
    notes.push_back({"legacy-vertical-converted",binding,"verticalPercent"});
}

bool migrate_mouse(Value& settings,std::vector<Issue>& notes,const string& binding){
    if(!View(settings)["analogOutput"]["paths"].get<Object>())return false;
    auto& analog=std::get<Object>(std::get<Object>(settings.data).at("analogOutput").data);
    auto& paths=std::get<Object>(analog.at("paths").data);
    const auto before=notes.size();
    bool removed=false;
    for(auto& [lane,value]:paths){
        auto* path=std::get_if<Object>(&value.data);
        if(!path)continue;
        // Older editors copied the virtual stick scale onto mouse paths.
        // It must not create a distinct historical mouse preset.
        removed|=path->erase("full")!=0;
        removed|=path->erase("limit")!=0;
        if(fields::upgrade_mouse_path(*path))
            notes.push_back({"legacy-relative-converted",binding,lane});
        else if(path->contains("verticalPercent"))migrate_view_gain(*path,notes,binding);
    }
    return removed||before!=notes.size();
}
namespace {
void analog(Target& target,Value& copy,std::vector<Issue>& notes,const string& binding){
    if(target.kind==K::Mouse)migrate_mouse(copy,notes,binding);
    View p=View(copy)["analogOutput"];
    auto route=p["route"].str("xy");
    require(route=="xy"||route=="x"||route=="y"||route=="split","invalid-projection","analogOutput.route");
    string lane=route=="split"?"x":route;
    auto path=p["paths"][lane];
    bool mouse=target.kind==K::Mouse;
    auto mode=path["mode"].str(mouse?"speed":"continuous");
    if(mode=="fixed")target.mode=T::Fixed;
    else if(mouse&&mode=="angle"){
        auto flags=path["angleFlags"];
        if(flags.p)require(flags.get<Object>(),"invalid-settings","angleFlags");
        bounded(flags,"turnMs",100,0,runtime::TurnTiming::max_ms);
        const auto exponent=flags["timeExponent"];
        require(!exponent.p||exponent.get<json::Number>(),"invalid-number","timeExponent");
        const auto n=exponent.num();
        require(n>=0&&n<=runtime::TurnTiming::max_exponent,"out-of-range","timeExponent");
        target.mode=T::Angle;
    }
    else require(mode==(mouse?"speed":"continuous"),"invalid-transfer","analogOutput.mode",mode);
}
}

Array unsupported_outputs(View catalog){
    Array result;
    for(View port:catalog.list()){
        std::vector<Issue> notes;
        try{output(port.str(),{},"catalog",notes);}
        catch(const std::invalid_argument&){result.push_back(*port.p);}
    }
    return result;
}

plan::Output output(const string& port,View settings,string binding,std::vector<Issue>& notes){
    plan::Output out{};
    out.binding=std::move(binding);
    constexpr std::string_view prefix="键盘 / 方向组:";
    if(port.starts_with(prefix)){
        out.resources=expand(std::string_view(port).substr(prefix.size()),settings["keyDirections"]);
        out.endpoint=identity({"directions",out.resources[0],out.resources[1],out.resources[2],out.resources[3]});
        out.transfer=T::Directions;
        out.route.kind=K::Keys;
        return out;
    }
    auto sep=port.find(" / ");
    require(sep!=string::npos,"invalid-output","out",port);
    string key=port.substr(sep+3);
    auto target=classify(port.substr(0,sep),key,settings);
    if(out.binding.empty())out.binding=target.endpoint;
    Value copy=settings.p?*settings.p:Value{Object{}};
    if(target.kind==K::Mouse||target.kind==K::Analog)analog(target,copy,notes,out.binding);
    out.endpoint=target.endpoint;
    out.resources={target.endpoint};
    out.scalar=target.scalar;
    out.transfer=target.mode;
    if(target.kind==K::Digital||target.mode==T::Button){
        auto effect=target.kind==K::Touch?settings["touchOutput"]:settings;
        if(effect["repeat"].flag())out.effect.hz=bounded(effect,"hz",8,1,20);
        if(target.mode==T::Wheel)out.effect.notches=bounded(effect,"notches",1,1,12)*(key=="滚轮上"?1:-1);
        else out.effect.latch=effect["latch"].flag();
        if(target.kind==K::Digital)return out;
    }
    static const std::map<T,string> modes{{T::Match,"Match"},{T::RawMotion,"RawMotion"},{T::Continuous,"Continuous"},
        {T::Fixed,"Fixed"},{T::Relative,"Relative"},{T::Speed,"Speed"},{T::Angle,"Angle"},{T::Button,"Button"},
        {T::Absolute,"Absolute"},{T::Offset,"Offset"},{T::RawTouch,"RawTouch"}};
    out.route.kind=target.kind;
    out.route=fields::configure_target(out.route,copy,modes.at(target.mode),target.gyro_limit,target.scalar);
    return out;
}
}
