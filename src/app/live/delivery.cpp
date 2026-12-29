#include "app/live/delivery.h"
#include <cmath>
#include <stdexcept>

namespace mapper::app::live {
using out::Kind;
Delivery::Delivery(Writer& w,Statistics& stats,const std::vector<std::string>& names):
    writer_(w),stats_(stats),targets_(names),held_(names.size()){
    for(auto model:targets_.devices)devices_.push_back({out::Pad(*model)});
}
void Delivery::authorize(Authorization a)const{
    if(targets_.ports.empty())throw std::invalid_argument("no executable outputs");
    if(targets_.desktop&&!a.desktop)throw std::invalid_argument("desktop permission required");
    if(!devices_.empty()){
        if(!a.pads)throw std::invalid_argument("virtual device permission required");
        writer_.preflight(a.maintenance);
    }
    if(a.feedback&&devices_.size()!=1)throw std::invalid_argument("select one virtual feedback source");
}
bool Delivery::ordered()const{
    for(auto p:targets_.ports)if(p.kind==Kind::Imu)return true;
    return false;
}
void Delivery::open(bool maintenance){
    for(int i=0;i<int(devices_.size());++i){
        auto& d=devices_[i];
        writer_.open(i,*targets_.devices[i],maintenance);
        d.open=true;
        d.pad.center();
        flush(i);
        d.neutral=true;
    }
}
void Delivery::flush(int slot){
    auto& d=devices_[slot];
    if(!d.pad.dirty())return;
    const auto& report=d.pad.encode();
    writer_.submit(slot,report);
    ++stats_.reports;
    if(!report.samples.empty())++stats_.samples;
    d.pad.accepted();
}
void Delivery::write(size_t port,bool down,int x,int y,int notches){
    const auto p=targets_.ports[port];
    writer_.desktop({p.kind,p.code,down,x,y,notches});
    if(p.kind==Kind::Key||p.kind==Kind::Mouse)held_[port]=down;
    ++stats_.desktop_events;
}
void Delivery::send(std::span<const core::behavior::Change> changes,out::Stamp stamp){
    for(const auto& c:changes){
        const auto p=targets_.ports.at(c.port);
        if(p.slot<0){
            if(p.kind==Kind::Move){
                auto fits=[](double v){return v>=INT32_MIN&&v<=INT32_MAX;};
                if(!fits(c.value.x)||!fits(c.value.y)){++stats_.discarded_moves;continue;}
                write(c.port,true,int(c.value.x),int(c.value.y));
            }else write(c.port,c.down,0,0,c.notches);
            continue;
        }
        auto& d=devices_[p.slot];
        d.neutral=false;
        if(p.kind==Kind::Imu){
            const out::Motion sample{c.gyro,c.accel,c.measurement,c.segment,c.matched_interval};
            d.pad.motion(c.down?&sample:nullptr,stamp);
        }else if(p.kind==Kind::Touch){
            auto click=p;
            click.kind=Kind::Button;
            d.pad.set(click,c.click,0,0);
            for(int i=0;i<2;++i){
                if(auto& t=c.contacts[i])d.pad.contact(i,true,t->id,t->x,t->y);
                else d.pad.contact(i,false);
            }
        }else d.pad.set(p,c.down,c.value.x,c.value.y);
        if(!c.down||p.kind==Kind::Touch||p.kind==Kind::Button||p.kind==Kind::Hat||p.kind==Kind::Vendor)flush(p.slot);
    }
    for(int i=0;i<int(devices_.size());++i)flush(i);
}
bool Delivery::release(bool closing)noexcept{
    bool done=true;
    for(size_t i=0;i<held_.size();++i)if(held_[i])
        done&=attempt(stats_,[&]{write(i,false);});
    for(int i=0;i<int(devices_.size());++i){
        auto& d=devices_[i];
        if(!d.open)continue;
        if(!d.neutral){
            d.neutral=attempt(stats_,[&]{d.pad.center();flush(i);});
            done&=d.neutral;
        }
    }
    // First neutralize *all* slots: disposal of one driver instance may
    // block. Retry only the slots that did not confirm their close.
    if(closing)for(int i=0;i<int(devices_.size());++i){
        auto& d=devices_[i];
        if(!d.open||!d.neutral)continue;
        d.open=!attempt(stats_,[&]{writer_.close(i);});
        done&=!d.open;
    }
    return done;
}
}
