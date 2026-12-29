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
    Travel evaluate(Vec) const;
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
    bool quadrant[]{right&&up,right&&down,left&&down,left&&up};
    for(int i=0;i<4;i++)if(quadrant[i]&&!quadrant[(i+1)%4])end_stop=(i+1)*90.;
}
inline Travel Stick::evaluate(Vec raw)const{
    auto x=raw.x-center.x,y=raw.y-center.y;
    x/=ends[x>0]; y/=ends[2+(y>0)];
    Vec travel=orient(geometry::unit_disk({x,y}));
    const double r=travel.length();
    if(r<1e-8)return {};
    Vec out;
    auto shape_axis=[](double& value,double d,double e){
        double z=std::abs(value)*100;
        value=d>=100?0:std::copysign(std::max(0.,(z-d)/(100-d)),value);
        return value*geometry::reduction_gain(z,d,e>d?e:0);
    };
    if(shape==Shape::Axial){
        out={shape_axis(travel.x,dead.x,end.x),shape_axis(travel.y,dead.y,end.y)};
    }else{
        auto edge=[&](Vec limit){
            return shape==Shape::Ellipse?geometry::directional_radius({travel.x/r,travel.y/r},{limit.x,limit.y}):limit.x;
        };
        double t=r,s=shape_axis(t,edge(dead),edge(end));
        out={travel.x*s/r,travel.y*s/r};
        travel={travel.x*t/r,travel.y*t/r};
    }
    return {travel,out};
}
}
