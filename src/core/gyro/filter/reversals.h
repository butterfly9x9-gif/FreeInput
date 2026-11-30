#pragma once
#include "core/gyro/filter/config.h"
namespace mapper::core::gyro_filter {
struct Reversals {
    struct Lobe {Vec2 angle{};double travel{},duration{},last{};};
    struct Event {double time{},weight{};};
    Lobe current,pending;
    Vec2 geometric_reference{};bool refining{};
    std::array<Event,512> events{};
    std::size_t first{},count{};
    unsigned confirmed{},interrupted{},insufficient{};
    bool overflow{};
    static double cosine(Vec2 a,Vec2 b) {
        const double den=norm(a)*norm(b);
        return den>0?std::clamp(dot(a,b)/den,-1.,1.):0;
    }
    static void add(Lobe& l,Vec2 x,double dt,double now) {
        l.angle=l.angle+x*dt;l.travel+=norm(x)*dt;l.duration+=dt;l.last=now;
    }
    double advance(Vec2 x,double dt,double now,const Config& c) {
        if(c.parameter_version>=3)return advance_geometric(x,dt,now,c);
        while(count && now-events[first].time>=c.event_window){first=(first+1)%events.size();--count;}
        if(now-current.last>c.lobe_age){current={};pending={};}
        if(norm(x)>0) {
            if(norm(current.angle)==0)add(current,x,dt,now);
            else {
                const double alignment=cosine(current.angle,x);
                if(alignment<=-.5) {
                    add(pending,x,dt,now);
                    const double opposite=-cosine(current.angle,pending.angle);
                    const double required=std::max(c.minimum_angle,c.reverse_ratio*std::min(norm(current.angle),c.reference_cap));
                    if(pending.duration>=c.reverse_time && norm(pending.angle)>=required && opposite>=c.opposition) {
                        if(count==events.size())overflow=true;
                        else{events[(first+count)%events.size()]={now,opposite};++count;++confirmed;}
                        current=pending;pending={};
                    } else ++insufficient;
                } else {
                    if(pending.duration>0)++interrupted;
                    pending={};
                    if(alignment>=.3) {
                        // Limit the comparison lobe, independent of accumulated player rotation.
                        if(current.duration>=c.lobe_age)current={};
                        add(current,x,dt,now);
                    }
                    // Ambiguous direction is neither a new reference lobe nor
                    // proof of a reversal. Cancel unconfirmed opposite travel,
                    // but retain the last coherent reference until it expires.
                    // Otherwise a finer sampler observing the transition cone
                    // erases a reference that a coarser sampler keeps.
                }
            }
        } else pending={};
        double k=0;
        for(std::size_t i=0;i<count;++i){const auto& e=events[(first+i)%events.size()];
            k+=e.weight*std::clamp((c.event_window-(now-e.time))/c.fade,0.,1.);}
        return std::clamp((k-1)/2,0.,1.);
    }
    double advance_geometric(Vec2 x,double dt,double now,const Config& c) {
        while(count && now-events[first].time>=c.event_window){first=(first+1)%events.size();--count;}
        if(now-current.last>c.event_window){current={};pending={};refining=false;}
        if(norm(x)>0) {
            if(norm(current.angle)==0)add(current,x,dt,now);
            else {
                const double alignment=cosine(current.angle,x);
                if(alignment<0) {
                    add(pending,x,dt,now);
                    const double opposite=-cosine(current.angle,pending.angle);
                    const double required=c.minimum_angle;
                    if(pending.duration>=c.reverse_time && norm(pending.angle)>=required) {
                        if(count==events.size())overflow=true;
                        else{events[(first+count)%events.size()]={now,opposite};++count;++confirmed;}
                        geometric_reference=current.angle;refining=true;current=pending;pending={};
                    } else ++insufficient;
                } else {
                    if(pending.duration>0)++interrupted;
                    pending={};
                    if(alignment>0) {
                        // A direction reference is relevant only within the event memory.
                        // Its magnitude is never a future confirmation threshold.
                        if(current.duration>=c.event_window){current={};refining=false;}
                        add(current,x,dt,now);
                        if(refining && count)events[(first+count-1)%events.size()].weight=std::clamp(-cosine(geometric_reference,current.angle),0.,1.);
                    }
                    // Orthogonal travel does not replace the coherent reference.
                    // A resumed forward lobe refines its one event, never recounts it.
                }
            }
        } else pending={};
        double k=0;
        for(std::size_t i=0;i<count;++i){const auto& e=events[(first+i)%events.size()];
            k+=e.weight;}
        return std::clamp((k-1)/2,0.,1.);
    }
};
}
