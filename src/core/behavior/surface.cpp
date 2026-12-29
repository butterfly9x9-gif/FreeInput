#include "core/behavior/surface.h"
#include <tuple>

namespace mapper::core::behavior {
void Surface::passthrough(std::span<const Finger> fingers){
    if(native_)return;
    native_=true;
    requests_.clear();
    // Native contact identity belongs to the device, independent of action order.
    for(auto p:fingers)requests_.push_back({{0,p.id&127},-1,{p.x,p.y}});
}
void Surface::finish(Slot port,Time now,std::vector<Change>& out){
    // Refresh existing fingers first. The order of a raw report must never
    // transfer a contact to a different slot.
    for(int i=0;i<2;i++)if(owners_[i]){
        auto it=std::ranges::find(requests_,*owners_[i],&Request::owner);
        if(it==requests_.end())owners_[i].reset();
        else {fingers_[i].x=it->point.x;fingers_[i].y=it->point.y;}
    }
    for(const auto& q:requests_){
        if(owners_[0]==q.owner||owners_[1]==q.owner)continue;
        int i=q.slot>=0?q.slot:owners_[0]?1:0;
        if(owners_[i])continue;
        int id=q.owner.id<0?next_:q.owner.id&127;
        if(owners_[1-i]&&fingers_[1-i].id==id)id=(id+1)&127;
        next_=(id+1)&127;
        owners_[i]=q.owner;
        fingers_[i]={q.point.x,q.point.y,id};
    }
    bool active=clicked_||owners_[0]||owners_[1];
    if(active||down_){
        Change e{now,port,active};
        e.surface=true;e.click=clicked_;
        for(int i=0;i<2;i++)if(owners_[i])e.contacts[i]=fingers_[i];
        out.push_back(e);
    }
    down_=active;
}
void RouteState::touch(Slot index,const Route& r,Surface& surface,Signal s,std::span<const Finger> fingers,bool fresh){
    using T=Route::Surface;
    if(r.surface==T::Click){surface.click();return;}
    if(r.surface==T::Raw){
        if(s.touch_click)surface.click();
        surface.passthrough(fingers);
        return;
    }
    if(fresh||!previous){
        auto loc=r.point;
        if(r.surface==T::Absolute)loc=s.absolute;
        if(r.surface==T::Relative){
            loc=previous.value_or(loc);
            loc.x+=s.v.x;loc.y+=s.v.y;
        }
        if(r.surface==T::Offset){loc.x+=s.v.x*r.radius;loc.y+=s.v.y*r.radius;}
        previous=Vec{std::clamp(loc.x,0.,1.),std::clamp(loc.y,0.,1.)};
    }
    surface.request(index,r.slot,*previous);
}
}
