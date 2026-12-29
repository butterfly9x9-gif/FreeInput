#include "output/live/pad.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace mapper::output::live {
Pad::Pad(const contracts::VirtualModel& model):model_(model){
    report_.fields.reserve(48);
    report_.samples.reserve(6);
}
void Pad::center(){
    buttons_.reset();vendor_.reset();hat_.reset();axes_={};
    contacts_={};seen_=false;
    motion(nullptr,{});
}
void Pad::accepted(){
    report_.samples.clear();
    report_.reset=dirty_=false;
}
void Pad::set(Port p,bool down,double x,double y){
    if(!std::isfinite(x)||!std::isfinite(y))throw std::invalid_argument("nonfinite axis");
    if(!down)x=y=0;
    switch(p.kind){
    case Kind::Button:buttons_.set(p.code,down);break;
    case Kind::Vendor:vendor_.set(p.code,down);break;
    case Kind::Hat:hat_.set(p.code,down);break;
    case Kind::Stick:
        axes_.at(2*p.code)=std::clamp(x,-1.,1.);
        axes_.at(2*p.code+1)=std::clamp(y,-1.,1.);
        break;
    case Kind::Trigger:axes_.at(4+p.code)=std::clamp(x,0.,1.);break;
    default:throw std::logic_error("unexpected pad output");
    }
    dirty_=true;
}
void Pad::contact(int slot,bool down,unsigned id,double x,double y){
    if(id>127||!(x>=0&&x<=1&&y>=0&&y<=1))throw std::invalid_argument("invalid contact");
    contacts_.at(slot)={down,id,x,y};
    dirty_=true;
}
void Pad::motion(const Motion* sample,Stamp stamp){
    if(!sample){
        motion_={};report_.samples.clear();report_.reset=dirty_=true;return;
    }
    if(!sample->measurement||!report_.samples.empty())throw std::invalid_argument("invalid IMU packet");
    ordinal_=seen_&&sequence_==stamp.sequence?std::uint16_t(ordinal_+1):0;
    sequence_=stamp.sequence;seen_=true;
    // A passthrough device may only provide angular velocity. An unusable
    // acceleration vector has the same encoding as an absent one.
    auto value=*sample;
    if(!value.interval)for(double a:value.accel){
        const auto raw=std::nearbyint(a*1e6);
        if(!(raw>=INT32_MIN&&raw<=INT32_MAX)){value.accel={};break;}
    }
    for(int i=0;i<6;++i){
        const double si=i<3?value.accel[i]:value.gyro[i-3];
        const double raw=std::nearbyint(si*1e6);
        if(!(raw>=INT32_MIN&&raw<=INT32_MAX))throw std::range_error("IMU range");
        auto& v=report_.samples.emplace_back();
        v.page=32;v.usage=std::uint16_t(i<3?0x453+i:0x457+i-3);
        v.micro_si=static_cast<std::int32_t>(raw);
        v.timestamp_ns=v.measurement_ns=sample->measurement;
        v.host_arrival_ns=stamp.arrival;v.segment=sample->segment;
        v.source_instance=stamp.instance;v.report_sequence=sequence_;v.ordinal=ordinal_;
        v.basis=stamp.basis;v.matched_si=si;v.matched_interval=sample->interval;
    }
    motion_=value;dirty_=true;
}
const Report& Pad::encode(){
    auto& f=report_.fields;
    f.clear();
    auto add=[&](int page,int usage,int kind,int raw=1,double value=1){
        f.push_back({std::uint16_t(page),std::uint16_t(usage),kind,raw,float(value)});
    };
    auto name=model_.name;
    bool sony=name=="ds4"||name=="dse";
    add(1,48,2,0,(axes_[0]+1)/2);
    add(1,49,2,0,(axes_[1]+1)/2);
    add(1,sony?50:51,2,0,(axes_[2]+1)/2);
    add(1,sony||name=="switch2"?53:52,2,0,(axes_[3]+1)/2);
    if(!name.starts_with("switch")){
        add(1,sony?51:50,2,0,axes_[4]);
        add(1,sony?52:53,2,0,axes_[5]);
    }
    for(int i=0;i<2;++i)if(auto& t=contacts_[i];t.down){
        add(13,0x42,6+i);
        add(13,0x51,6+i,0,t.id/127.);
        add(1,48,6+i,0,t.x);
        add(1,49,6+i,0,t.y);
    }
    int x=int(hat_[2])-int(hat_[4]),y=int(hat_[1])-int(hat_[3]);
    constexpr int direction[3][3]={{5,4,3},{6,0,2},{7,0,1}};
    if(x||y)add(1,57,3,direction[y+1][x+1]+int(name=="xbox"));
    for(int i=1;i<32;++i){
        if(buttons_[i])add(9,i,1);
        if(vendor_[i])add(0xff00,i,5);
    }
    if(motion_.measurement)for(int i=0;i<3;++i){
        add(32,0x453+i,4,0,motion_.accel[i]);
        add(32,0x457+i,4,0,motion_.gyro[i]);
    }
    return report_;
}
}
