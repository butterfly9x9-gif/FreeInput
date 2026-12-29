#include "config/orbit/readers.h"

namespace mapper::config::orbit {
namespace {
using Type=runtime::Channel::Type;
bool numbered(std::string_view name,std::string_view prefix,int limit){
    if(!name.starts_with(prefix))return false;
    auto s=name.substr(prefix.size());
    int n{};
    auto result=std::from_chars(s.data(),s.data()+s.size(),n);
    return result.ec==std::errc{}&&result.ptr==s.data()+s.size()&&n>0&&n<=limit&&s.front()!='0';
}
string base(string key){
    if(key.ends_with("+"))key.pop_back();
    else if(key.ends_with("−"))key.resize(key.size()-string("−").size());
    return key;
}
const std::set<string> keys{"A","B","X","Y","LB","RB","View","Menu","L3","R3",
    "M1","Mute","FnL","FnR","BackL","BackR","Share","Capture","C","SL1","SL2","SR1","SR2"};
const std::set<string> axes{"LS X","LS Y","RS X","RS Y"};
View saved_device(View profile){
    if(auto tagged=profile["controller"];tagged.p)return tagged;
    auto layout=profile["layout"],last=layout["lastInput"];
    if(last["ports"].get<Array>()&&last["kind"].str()==layout["device"].str())return last;
    return {};
}
Value descriptor(View profile,View board,const string& device,const std::set<string>& digital,const SourceLayout* source){
    Object doc{{"Device",Value{device}}};
    auto copy=[&](string name,View value){if(value.p)doc.emplace(name,*value.p);};
    copy("Board",board);
    copy("Surface",profile["touchBoard"]);
    copy("Calibration",profile["stickCalibration"]);
    Array order;
    auto add=[&](const string& name){
        if(keys.contains(name)||digital.contains(name)||name=="触摸板"||
           numbered(name,"P",8)||numbered(name,"HidButton",1024))order.push_back(Value{name});
    };
    View ports=saved_device(profile)["ports"];
    if(source){
        // Physical key order excludes logical hats and trigger axes.
        for(auto& name:source->buttons)order.push_back(Value{name});
    }else if(ports.p){
        for(View v:ports.list())add(v.str());
    }else{
        for(auto& key:keys)add(key);
        for(int i=1;i<=8;i++)add("P"+std::to_string(i));
        for(int i=1;i<=1024;i++)add("HidButton"+std::to_string(i));
        for(auto& key:digital)add(key);
        add("触摸板");
    }
    doc.emplace("order",Value{std::move(order)});
    return Value{std::move(doc)};
}
}

Catalog::Catalog(View profile,const SourceLayout* source):
    source_(source),descriptor_(saved_device(profile)),
    device(source?source->kind:descriptor_["kind"].str(profile["layout"]["device"].str("扩展 9 键"))),layout([&]{
        board_=profile["layout"]["boards"][device];
        View ports=descriptor_["ports"];
        if(source)available_.insert(source->ports.begin(),source->ports.end());
        else{
            require(!ports.p||ports.get<Array>(),"invalid-fields","controller.ports");
            for(View v:ports.list())require(available_.insert(id(v,"ports")).second,"duplicate-field","controller.ports");
        }
        for(View v:board_["digital"].list())digital_.insert(v.str());
        for(View v:board_["raw"].list())digital_.erase(v.str());
        if(device.starts_with("Switch"))digital_.insert({"LT","RT"});
        for(View group:board_["bundles"].list()){
            auto key=id(group["id"],"bundles.id");
            if(!bundles_.emplace(key,group).second)duplicate_.insert(key);
        }
        layout_doc_=descriptor(profile,board_,device,digital_,source);
        return View(layout_doc_);
    }()){}

bool Catalog::capable(const string& flag)const{
    if(source_){
        if(flag=="gyro")return source_->gyro;
        if(flag=="accel")return source_->accel;
        if(flag=="contacts")return source_->contacts>0;
    }
    auto f=descriptor_[flag];
    return f.get<bool>()?f.flag():f.num(1)>0;
}
Field Catalog::physical(const string& name)const{
    auto key=base(name);
    const auto axis=axes.contains(key)||numbered(key,"HidAxis",1024);
    const auto trigger=key=="LT"||key=="RT";
    if((source_||descriptor_["ports"].p)&&!available_.contains(name)&&!available_.contains(key)){
        const bool pair=(key=="LS"||key=="RS")&&available_.contains(key+" X")&&available_.contains(key+" Y");
        const bool component=axes.contains(key)&&available_.contains(key.substr(0,2));
        require(pair||component,"missing-field","controller.ports",name);
    }
    require(key==name||axis||trigger,"invalid-half","input",name);
    if(!descriptor_["ports"].p&&device=="DS4")
        require(key!="FnL"&&key!="FnR"&&key!="BackL"&&key!="BackR"&&key!="Mute","missing-field","controller.ports",name);
    if(axis||trigger){
        auto type=trigger&&key==name?(digital_.contains(key)?Type::Key:Type::Trigger):Type::Axis;
        auto endpoint=string(type==Type::Key?"button/":"axis/")+name;
        return {endpoint,type,{}};
    }
    int dir=fields::direction(key);
    if(dir>=0){
        auto stem=key.substr(0,key.size()-3);
        require(stem.empty()||numbered(stem,"帽",1024),"invalid-hat","input",name);
        return {"hat/"+(stem.empty()?string("1"):stem.substr(3))+"/"+std::to_string(dir),Type::Key,{}};
    }
    if(key=="LS"||key=="RS")return {"stick/"+key,Type::Signal,{"axis/"+key+" X","axis/"+key+" Y"}};
    if(key=="陀螺仪"){
        require(capable("gyro"),"missing-sensor","controller.gyro");
        return {"sensor/imu",Type::Signal,{}};
    }
    if(key=="触摸板"){
        require(capable("contacts"),"missing-surface","controller.contacts");
        return {"surface/0",Type::Signal,{}};
    }
    require(keys.contains(key)||numbered(key,"P",8)||numbered(key,"HidButton",1024),
            "unknown-field","input",key);
    return {"button/"+key,Type::Key,{}};
}
Field Catalog::resolve(const string& name)const{
    auto group=bundles_.find(name);
    if(group==bundles_.end())return physical(name);
    require(!duplicate_.contains(name),"duplicate-layout-id","bundles",name);
    auto seats=group->second["members"];
    auto shape=group->second["shape"].str();
    require(shape=="axis"||shape=="stick"||shape=="pair"||shape=="bipolar"||shape=="trigger",
            "unknown-assembly","bundles.shape",name);
    size_t capacity=shape=="trigger"?1:shape=="pair"||shape=="bipolar"?2:4;
    require(seats.get<Array>()&&seats.list().size()<=4,"invalid-members","bundles",name);
    Field field{"group/"+name,shape=="bipolar"?Type::Axis:Type::Signal,{}};
    for(size_t i=0;i<seats.list().size();++i){
        auto seat=seats.at(i);
        if(seat.get<std::nullptr_t>()||(seat.get<string>()&&seat.str().empty()))continue;
        auto member=id(seat,"members");
        require(i<capacity&&!bundles_.contains(member),"invalid-member","bundles",member);
        auto part=physical(member);
        require(part.type!=Type::Signal,"unsupported-member","bundles",member);
        field.members.push_back(part.endpoint);
        if(shape=="trigger")field.type=part.type==Type::Key||group->second["asButton"].flag()?Type::Key:Type::Trigger;
    }
    require(!field.members.empty(),"empty-assembly","bundles",name);
    if(shape=="axis"||shape=="stick"){
        const bool x=!seats.at(1).str().empty()||!seats.at(2).str().empty();
        const bool y=!seats.at(0).str().empty()||!seats.at(3).str().empty();
        if(x!=y)field.type=Type::Axis;
    }
    return field;
}
std::map<string,string> Catalog::directory()const{
    std::map<string,string> result;
    for(const auto& name:available_){
        try{result.emplace(name,physical(name).endpoint);}
        catch(const Failure&){result.emplace(name,"");}
    }
    return result;
}
}
