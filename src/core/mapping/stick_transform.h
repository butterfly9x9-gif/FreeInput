#pragma once
#include "core/geometry/vector.h"
#include "core/geometry/shaping.h"
#include <optional>

namespace mapper::core::stick_transform {
using geometry::Vec;
using std::clamp;
// Both vectors use the usable range after deadzone removal. Reduction
// affects output amplitude, not the position used to cross a boundary.
struct Travel {Vec position,output;};
// The deadzone defines the coordinates used by regions. Strength processing
// can change the output but must not move those coordinates.
struct Response {
    Vec position,gain;
    Vec reduce(Vec value,bool skipX=false,bool skipY=false)const{
        return {skipX?value.x:value.x*gain.x,skipY?value.y:value.y*gain.y};
    }
};
using geometry::Shape;
struct Stick {
    Vec center;
    std::array<double,4> ends{1,1,1,1};
    bool swap{},flipX{},flipY{};
    double angle{};
    std::optional<double> end_stop;
    Shape shape{};
    Vec dead,end;
    Vec orient(Vec) const;
    void set_domain(bool left,bool right,bool up,bool down);
    Vec calibrated(Vec) const;
    Response response(Vec,bool skipX=false,bool skipY=false) const;
    Travel shape_travel(Vec v)const{
        auto result=response(v);
        return {result.position,result.reduce(result.position)};
    }
    Travel evaluate(Vec raw)const{return shape_travel(calibrated(raw));}
    Vec limit(Vec v)const{
        v=geometry::unit_disk(v);
        if(!end_stop)return v;
        return {clamp(v.x,minimum.x,maximum.x),clamp(v.y,minimum.y,maximum.y)};
    }
    Vec minimum{-1,-1},maximum{1,1};
};
inline Vec Stick::orient(Vec v)const{
    if(swap)std::swap(v.x,v.y);
    if(flipX)v.x=-v.x;
    if(flipY)v.y=-v.y;
    const double c=std::cos(angle),s=std::sin(angle);
    auto snap=[](double x){return std::abs(x)<1e-10?0.:x;};
    return {snap(v.x*c-v.y*s),snap(v.x*s+v.y*c)};
}
inline void Stick::set_domain(bool left,bool right,bool up,bool down){
    end_stop.reset();
    if(left&&right&&up&&down)return;
    // A limited stick can only rotate in quarter turns. Its two opposite
    // corners still determine the bounds after swapping or flipping axes.
    auto a=orient({left?-1.:0.,up?-1.:0.});
    auto b=orient({right?1.:0.,down?1.:0.});
    left=std::min(a.x,b.x)<0;right=std::max(a.x,b.x)>0;
    up=std::min(a.y,b.y)<0;down=std::max(a.y,b.y)>0;
    minimum={left?-1.:0.,up?-1.:0.};
    maximum={right?1.:0.,down?1.:0.};
    bool quadrant[]{right&&up,right&&down,left&&down,left&&up};
    for(int i=0;i<4;i++)if(quadrant[i]&&!quadrant[(i+1)%4])end_stop=(i+1)*90.;
}
inline Vec Stick::calibrated(Vec raw)const{
    auto x=raw.x-center.x,y=raw.y-center.y;
    x/=ends[x>0]; y/=ends[2+(y>0)];
    return orient(geometry::unit_disk({x,y}));
}
inline Response Stick::response(Vec travel,bool skipX,bool skipY)const{
    const double r=travel.length();
    if(r<1e-8)return {};
    auto axis=[](double& value,double magnitude,double d,double e,bool skip){
        const auto z=magnitude*100;
        if(!skip)value=d>=100||z<=d||!magnitude?0:value*((z-d)/(100-d))/magnitude;
        return e>d?geometry::reduction_gain(z,skip?0:d,e):1.;
    };
    double x=std::abs(travel.x),y=std::abs(travel.y);
    auto d=dead,e=end;
    if(shape!=Shape::Axial){
        auto edge=[&](Vec limit){
            return shape==Shape::Ellipse?geometry::directional_radius({travel.x/r,travel.y/r},{limit.x,limit.y}):limit.x;
        };
        x=y=r;
        d.x=d.y=edge(dead);
        e.x=e.y=edge(end);
    }
    Vec gain{axis(travel.x,x,d.x,e.x,skipX),axis(travel.y,y,d.y,e.y,skipY)};
    return {travel,gain};
}
}
