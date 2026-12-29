#include "config/orbit/physical.h"
#include <algorithm>
#include <stdexcept>

namespace mapper::config::orbit {
SourceLayout read_physical(json::View d){
    return describe({d["key"].str(),d["driver"].str(),d["vendor"].integer(),d["product"].integer(),
        unsigned(d["buttons"].integer()),unsigned(d["axes"].integer()),unsigned(d["hats"].integer()),
        unsigned(d["contacts"].integer()),d["gyro"].flag()||d["gyro"].num()>0,
        d["accel"].flag()||d["accel"].num()>0});
}
const char* source_mismatch(json::View profile,const SourceLayout& source){
    auto saved=profile["controller"];
    auto differs=[&](const char* field,const std::string& value){
        auto old=saved[field].str();
        return !old.empty()&&old!=value;
    };
    if(differs("key",source.key))return "key";
    if(differs("signature",source.signature))return "signature";
    if(differs("kind",source.kind))return "kind";
    return nullptr;
}
SourceLayout describe(const Physical& d){
    if(d.buttons>1024||d.axes>1024||d.hats>1024)throw std::invalid_argument("unsupported report size");
    SourceLayout s;
    s.key=d.key;s.gyro=d.gyro;s.accel=d.accel;s.contacts=d.contacts;
    s.signature=std::to_string(d.vendor)+"/"+std::to_string(d.product)+"/"+d.driver;
    for(auto n:{d.buttons,d.axes,d.hats,unsigned(d.gyro),d.contacts})
        s.signature+="/"+std::to_string(n);
    auto& b=s.buttons;
    if(d.driver.starts_with("ps5-")){
        s.kind=d.driver.find("edge")!=std::string::npos?"DSE":"DualSense";
        b={"A","B","X","Y","View","M1","Menu","L3","R3","LB","RB","Mute","触摸板","FnL","FnR","BackL","BackR"};
        if(s.kind=="DualSense")b.resize(13);
    }else if(d.driver=="ps4-hid"){
        s.kind="DS4";b={"A","B","X","Y","LB","RB","View","Menu","L3","R3","M1","触摸板"};
    }else if(d.driver.starts_with("xbox")||d.driver=="native-state"){
        s.kind="Xbox";b={"A","B","X","Y","LB","RB","View","Menu","L3","R3","M1"};
        if(d.buttons==12)b.push_back("Share");
        else for(unsigned i=11;i<d.buttons;++i)b.push_back("P"+std::to_string(i-10));
    }else if(d.driver.starts_with("switch-pro-")){
        s.kind="Switch";b={"A","B","X","Y","View","M1","Menu","L3","R3","LB","RB","Capture"};
    }else if(d.driver=="switch2-usb"&&d.product==0x2069){
        s.kind="Switch2";b={"X","Y","A","B","LB","RB","View","Menu","R3","L3","M1","Capture","C","BackR","BackL"};
    }else if(d.driver=="joycon-pair"&&d.buttons==22){
        s.kind="Switch";b={"↓","↑","→","←","SL1","SR1","View","L3","LB","LT","Capture",
                           "X","Y","A","B","SL2","SR2","Menu","R3","RB","RT","M1"};
    }else s.kind="通用 HID";
    while(b.size()<d.buttons)b.push_back("HidButton"+std::to_string(b.size()+1));
    b.resize(d.buttons);s.ports=b;
    auto add=[&](std::string key){
        if(std::find(s.ports.begin(),s.ports.end(),key)==s.ports.end())s.ports.push_back(key);
    };
    for(unsigned i=0;i<d.hats;++i)for(auto k:{"↑","→","↓","←"})
        add((i?"帽"+std::to_string(i+1):std::string{})+k);
    constexpr const char* axis[]{"LS X","LS Y","RS X","RS Y","LT","RT"};
    for(unsigned i=0;i<d.axes;++i)
        add(s.kind!="通用 HID"&&i<6?std::string(axis[i]):"HidAxis"+std::to_string(i+1));
    if(s.kind!="通用 HID"&&d.axes>=4){add("LS");add("RS");}
    if(d.gyro)add("陀螺仪");
    if(d.contacts)add("触摸板");
    return s;
}
}
