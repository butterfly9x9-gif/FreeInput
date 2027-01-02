#include "core/touch/contact.h"

namespace mapper::core::behavior {
namespace {
Vec midpoint(const TouchInput& t){return {t.x+t.w/2,t.y+t.h/2};}

bool in_start_zone(const TouchInput& t,Vec point,bool circle){
    const auto center=midpoint(t);
    const Vec diff{(point.x-center.x)*t.aspect,point.y-center.y};
    const double width=t.w*t.aspect;
    const auto distance=circle?diff.length()/std::min(width,t.h):std::hypot(diff.x/width,diff.y/t.h);
    return distance<=t.zone/200;
}
}

void SwipeCycle::observe(std::span<const Finger> fingers){
    std::erase_if(consumed_,[&](const auto& item){
        return std::none_of(fingers.begin(),fingers.end(),[&](auto p){return p.id==item.first;});
    });
}

Signal TouchState::read(const TouchInput& t,ContactReport f){
    if(f.cycle){
        if(!f.subscribed)subscribed_since.reset();
        else if(!subscribed_since)subscribed_since=f.time;
    }
    const bool click=f.click;
    using std::clamp;
    if(t.action==TouchInput::Action::Raw)return {{},0,false,click||!f.fingers.empty(),click};
    std::erase_if(tracks,[&](const auto& entry){
        return std::none_of(f.fingers.begin(),f.fingers.end(),[&](auto p){return p.id==entry.first;});
    });
    using A=TouchInput::Action;
    using Origin=TouchInput::Origin;
    // Old profiles can carry a stale admission gate on a floating stick.
    // Any landing within the region is valid in that mode.
    const bool restricted=t.action==A::Stick&&t.origin!=Origin::Any&&
        t.start_zone!=TouchInput::StartZone::Anywhere;
    // A whole-pad hardware click is valid without a simultaneous touch report.
    if(t.action==A::Click){
        if(!click)return {};
        if(t.x==0&&t.y==0&&t.w==100&&t.h==100)return {{},0,false,true};
    }
    Signal result;
    for(auto p:f.fingers){
        double x=p.x*100,y=p.y*100;
        if(t.flipX)x=100-x;
        if(t.flipY)y=100-y;
        for(int i=0;i<t.rotations;i++){double prev=x;x=100-y;y=prev;}
        auto inside=[](double n,double lo,double span){return n>=lo&&(n<lo+span||(n==100&&lo+span==100));};
        const bool within=inside(x,t.x,t.w)&&inside(y,t.y,t.h);
        // Retain rejected IDs until lift, even when a finger crosses into
        // the area later. A valid landing may leave the inner start zone.
        const bool check_start=restricted||t.action==A::Swipe;
        if(!within&&!check_start&&!tracks.contains(p.id))continue;
        auto [it,first]=tracks.try_emplace(p.id,Track{{x,y},{x,y},f.time,f.time,within});
        auto& prev=it->second;
        if(first&&within&&restricted)
            prev.began_inside=in_start_zone(t,prev.start,t.start_zone==TouchInput::StartZone::Circle);
        if(check_start&&!prev.began_inside)continue;
        if(t.action!=A::Swipe&&!within){
            if(t.outside==TouchInput::Outside::Stop){
                if(restricted)prev.began_inside=false;
                else tracks.erase(it);
                continue;
            }
            if(t.outside==TouchInput::Outside::Clamp){x=clamp(x,t.x,t.x+t.w);y=clamp(y,t.y,t.y+t.h);}
        }
        if(t.action==A::Click||t.action==A::Contact)return {{},0,false,true};
        if(t.action==A::Swipe){
            Vec d{(x-prev.start.x)*t.aspect,y-prev.start.y};
            const auto stamp=f.time;
            int dir=int(std::floor(d.bearing()*t.ways/360+.5))%t.ways*(8/t.ways);
            const unsigned mask=1u<<dir;
            if(t.swipe_limit_ns&&(stamp<prev.started||stamp-prev.started>t.swipe_limit_ns))continue;
            if(!prev.done&&(t.free||(t.active_directions&mask))&&d.length()>=t.distance){
                if(t.continuous){prev.start={x,y};prev.started=stamp;}
                else{
                    prev.done=true;
                    if(f.cycle&&(!(f.subscribed&mask)||!f.cycle->accept(p.id,stamp,*subscribed_since)))continue;
                }
                result.directions|=mask;
            }
            continue;
        }
        prev.point={x,y};
    }
    if(t.action==A::Swipe||t.action==A::Contact||t.action==A::Click)return result;
    return continuous(t,f.time,restricted);
}

Signal TouchState::continuous(const TouchInput& t,Time now,bool restricted){
    using A=TouchInput::Action;
    using Origin=TouchInput::Origin;
    using std::clamp;
    // An existing owner wins even at rest. For a vacant region prefer
    // the oldest eligible landing. Map iteration breaks ties by numeric ID.
    auto selected=tracks.end();
    for(auto it=tracks.begin();it!=tracks.end();++it){
        if(!it->second.began_inside)continue;
        if(it->first==owner){selected=it;break;}
        if(selected==tracks.end()||it->second.started<selected->second.started)selected=it;
    }
    if(selected==tracks.end()){owner.reset();return {};}
    auto& [id,track]=*selected;
    const auto point=track.point;
    if(owner!=id){
        owner=id;
        // A waiting finger contributes no accumulated motion. Custom centre
        // gates still refer to the original landing, including strict ones.
        if(t.action==A::Delta||t.origin==Origin::Any)track.start=point;
        track.last=point;
        track.time=now;
    }
    Signal result;
    const auto [x,y]=point;
    const Vec delta{(x-track.last.x)*t.aspect,y-track.last.y};
    const double dt=now>track.time?(now-track.time)*1e-9:0;
    track.last=point;
    track.time=now;
    if(t.action==A::Position){
        Vec pos{(x-t.x)/t.w,(y-t.y)/t.h};
        result.v={2*pos.x-1,2*pos.y-1};
        result.absolute=pos;
        result.pressed=true;
    }else if(t.action==A::Delta){
        Vec d{(x-track.start.x)*t.aspect,y-track.start.y};
        track.open|=d.length()>=t.guard;
        if(track.open){
            const double span=t.width?t.w*t.aspect:t.h;
            result.touching=true;
            result.displacement={delta.x/span,delta.y/span};
            result.v=dt>0?Vec{result.displacement.x/dt,result.displacement.y/dt}:Vec{};
        }
    }else if(t.action==A::Stick){
        auto center=midpoint(t);
        if(t.origin==Origin::Any||restricted||(t.origin!=Origin::Fixed&&
            in_start_zone(t,track.start,t.origin==Origin::Circle)))center=track.start;
        Vec v{(x-center.x)*t.aspect,y-center.y};
        auto length=v.length();
        if(!length)return result;
        double radius=t.radius;
        if(t.edge){
            auto edge=[](double value,double extent){return value?std::abs(extent/value):HUGE_VAL;};
            radius=length*std::min(edge(v.x,((v.x>0?t.x+t.w:t.x)-center.x)*t.aspect),
                                   edge(v.y,(v.y>0?t.y+t.h:t.y)-center.y));
        }
        // The neutral circle is fixed even when the rim varies by angle.
        auto inner=t.edge?std::min({(center.x-t.x)*t.aspect,(t.x+t.w-center.x)*t.aspect,
                                   center.y-t.y,t.y+t.h-center.y}):radius;
        auto neutral=std::max(0.,inner)*t.dead/100;
        auto travel=clamp((length-neutral)/std::max(1e-9,radius-neutral),0.,1.);
        result.v={v.x/length*travel,v.y/length*travel};
    }
    return result;
}
}
