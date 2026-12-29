#include "output/live/targets.h"
#include <algorithm>
#include <charconv>
#include <stdexcept>

namespace mapper::output::live {
namespace {
using namespace std::literals;
using Text=std::string_view;
[[noreturn]] void invalid(){throw std::invalid_argument("unsupported output port");}
unsigned short number(Text s){
    unsigned short n{};
    auto p=std::from_chars(s.data(),s.data()+s.size(),n);
    if(p.ec!=std::errc{}||p.ptr!=s.data()+s.size())invalid();
    return n;
}
Port desktop_port(Text s){
    if(s.starts_with("keyboard/")){
        auto n=number(s.substr(9));
        if((n>=4&&n<=82&&n!=50)||n==101||(n>=224&&n<=231))return {Kind::Key,n};
    }
    if(s=="mouse/move")return {Kind::Move};
    if(s=="mouse/wheel/up"||s=="mouse/wheel/down")return {Kind::Wheel};
    if(s.starts_with("mouse/")){
        auto n=number(s.substr(6));
        if(n>=1&&n<=5)return {Kind::Mouse,n};
    }
    invalid();
}
// Index in the descriptor is significant, including reserved fields.
unsigned short index(Text table,Text key){
    for(unsigned short i=1;!table.empty();++i){
        const auto end=table.find(' ');
        if(key!="-"&&table.substr(0,end)==key)return i;
        if(end==Text::npos)break;
        table.remove_prefix(end+1);
    }
    return 0;
}
Port pad_port(Text model,Text key,int slot){
    const bool sw=model.starts_with("switch");
    if(key=="LS"||key=="RS")return {Kind::Stick,std::uint16_t(key=="RS"),slot};
    if(!sw&&(key=="LT"||key=="RT"))return {Kind::Trigger,std::uint16_t(key=="RT"),slot};
    if(key=="touch"&&(model=="ds4"||model=="dse"))return {Kind::Touch,14,slot};
    if(key=="imu"&&model!="xbox")return {Kind::Imu,0,slot};
    if(model=="dse")if(auto i=index("fn-l fn-r back-l back-r",key))return {Kind::Vendor,i,slot};
    if(model!="switch2")if(auto i=index("up right down left",key))return {Kind::Hat,i,slot};
    auto buttons=model=="xbox"?"a b x y lb rb view menu l3 r3"sv:
        model=="ds4"?"x a b y lb rb - - share options l3 r3 home"sv:
        model=="dse"?"x a b y lb rb - - share options l3 r3 home - mute"sv:
        model=="switch1"?"b a y x lb rb zl zr minus plus l3 r3 home capture"sv:
        "b a y x rb zr plus r3 down right left up lb zl minus l3 home capture gr gl c"sv;
    if(auto i=index(buttons,key))return {Kind::Button,i,slot};
    invalid();
}
}
Targets::Targets(const std::vector<std::string>& names){
    for(Text s:names){
        if(!s.starts_with("pad/")){
            ports.push_back(desktop_port(s));desktop=true;continue;
        }
        s.remove_prefix(4);
        const auto split=s.find('/');
        auto model=contracts::virtual_model(s.substr(0,split));
        if(!model||split==Text::npos)invalid();
        auto it=std::find(devices.begin(),devices.end(),model);
        int slot=static_cast<int>(it-devices.begin());
        if(it==devices.end())devices.push_back(model);
        ports.push_back(pad_port(model->name,s.substr(split+1),slot));
    }
}
}
