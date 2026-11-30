#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <limits>
#include "core/mapping/flick_stick.h"

namespace mapper::core::touch {
// Normalized surface geometry; protocol coordinates remain in Input/Output.
struct Rect {
    double x{}, y{}, width{1}, height{1};
    void validate() const {
        if(!std::isfinite(x+y+width+height)||x<0||y<0||width<=0||height<=0||x+width>1+1e-9||y+height>1+1e-9)
            throw std::invalid_argument("touch rectangle must fit the normalized surface");
    }
    bool contains(double px,double py) const noexcept {
        return std::isfinite(px)&&std::isfinite(py)&&px>=x&&py>=y&&px<=x+width&&py<=y+height;
    }
};
struct MotionConfig {
    enum class Geometry { FloatingRadius, FixedEdge, FloatingEdge };
    enum class FlickMode { Stick, Speed };
    Geometry geometry{Geometry::FloatingRadius};
    FlickMode flick_mode{FlickMode::Stick};
    enum class Shape { Legacy, Circle, Region };
    Shape shape{Shape::Legacy}; // absent in old compiled profiles: preserve their response
    double surface_aspect{2}; // authored surface metric, independent of device report encoding
    Rect region;
    double origin_zone{-1}; // negative: legacy; otherwise fraction of region ellipse/circle
    bool origin_circle{};
    bool origin_any{};
    double center_size{}; // fraction of travel suppressed, remaining range rescales to 1
    double stick_radius{0.15};
    double minimum_flick_speed{}; // normalized surface units per second; zero disables gate
    double swipe_distance{0.12};
    std::uint64_t max_gap_ns{100'000'000};
    flick_stick::Config flick;
    std::array<double,2> metric() const noexcept {
        if(shape==Shape::Circle)return {surface_aspect,1};
        if(shape==Shape::Region){const auto unit=std::min(region.width*surface_aspect,region.height);return {unit/region.width,unit/region.height};}
        return {1,1};
    }
    void validate() const {
        if(!std::isfinite(stick_radius)||stick_radius<=0||stick_radius>1||
           !std::isfinite(minimum_flick_speed)||minimum_flick_speed<0||
           !std::isfinite(swipe_distance)||swipe_distance<=0||swipe_distance>1||!max_gap_ns)
            throw std::invalid_argument("invalid touch motion settings");
        region.validate();
        if(!std::isfinite(surface_aspect)||surface_aspect<=0||surface_aspect>100)throw std::invalid_argument("invalid touch surface aspect");
        if(!std::isfinite(center_size)||center_size<0||center_size>=.9)throw std::invalid_argument("invalid touch center size");
        if(!std::isfinite(origin_zone)||origin_zone < -1||origin_zone>1)throw std::invalid_argument("invalid touch origin zone");
        flick.validate();
    }
};
struct MotionResult {
    double dx{},dy{},stick_x{},stick_y{},flick_radians{},speed{};
    unsigned swipe{}; // 0 none, 1 up, 2 right, 3 down, 4 left
};
// One instance per captured contact/region. Call release on lift, source loss,
// profile change or shutdown. Call only for genuine input samples.
class MotionTracker {
public:
    void release() noexcept { initialized_=swiped_=flicked_=false; flick_.reset(); }
    double lift(const MotionConfig& c,std::uint64_t timestamp) noexcept {
        initialized_=swiped_=flicked_=false;
        return c.flick_mode==MotionConfig::FlickMode::Speed?flick_.impulse(c.flick,0,timestamp):flick_.update(c.flick,{0,0},timestamp);
    }
    MotionResult update(const MotionConfig& c,double x,double y,std::uint64_t timestamp) noexcept {
        MotionResult out;
        if(!std::isfinite(x)||!std::isfinite(y)){release();return out;}
        if(!initialized_||timestamp<=time_||timestamp-time_>c.max_gap_ns) {
            const bool new_contact=!initialized_;
            if(!new_contact)release();
            initialized_=true;swiped_=flicked_=false;origin_x_=last_x_=x;origin_y_=last_y_=y;time_=timestamp;
            if(c.origin_zone>=0 || c.geometry==MotionConfig::Geometry::FixedEdge){
                const double cx=c.region.x+c.region.width/2,cy=c.region.y+c.region.height/2;
                const auto rx=c.origin_circle?std::min(c.region.width,c.region.height/c.surface_aspect)/2:c.region.width/2;
                const auto ry=c.origin_circle?rx*c.surface_aspect:c.region.height/2;
                if(!c.origin_any && (c.origin_zone<=0 || std::hypot((x-cx)/rx,(y-cy)/ry)>c.origin_zone)){origin_x_=cx;origin_y_=cy;}
            }
            if(new_contact || c.geometry!=MotionConfig::Geometry::FixedEdge)out.flick_radians+=flick_.update(c.flick,{0,0},timestamp);
            if(c.origin_zone>=0 || c.geometry==MotionConfig::Geometry::FixedEdge){
                stick(c,x,y,out);
                if(c.flick_mode==MotionConfig::FlickMode::Stick)out.flick_radians+=flick_.update(c.flick,{out.stick_x,out.stick_y},timestamp);
            }
            return out;
        }
        const auto dt=double(timestamp-time_)/1e9;
        out.dx=x-last_x_;out.dy=y-last_y_;out.speed=std::hypot(out.dx,out.dy)/dt;
        last_x_=x;last_y_=y;time_=timestamp;
        const auto [sx,sy]=c.metric();
        const auto vx=(x-origin_x_)*sx,vy=(y-origin_y_)*sy;
        stick(c,x,y,out);
        if(!swiped_&&std::hypot(x-origin_x_,y-origin_y_)>=c.swipe_distance){
            swiped_=true;out.swipe=std::abs(x-origin_x_)>std::abs(y-origin_y_)?(x>origin_x_?2:4):(y>origin_y_?3:1);
        }
        if(c.flick_mode==MotionConfig::FlickMode::Speed) {
            // One rapid directional flick per contact: never feed edge rotation
            // into the stick engine. Slow presses cannot accumulate a late sweep.
            if(!flicked_ && out.speed>=c.minimum_flick_speed &&
               std::hypot(vx,vy)>=std::max(.002,c.center_size*c.stick_radius)) {
                out.flick_radians=std::atan2(vx,-vy);flicked_=true;
            }
            out.flick_radians=flick_.impulse(c.flick,out.flick_radians,timestamp);
            return out;
        }
        out.flick_radians+=flick_.update(c.flick,{out.stick_x,out.stick_y},timestamp);
        return out;
    }
private:
    void stick(const MotionConfig& c,double x,double y,MotionResult& out) const noexcept {
        const auto [sx,sy]=c.metric();
        const auto dx=(x-origin_x_)*sx,dy=(y-origin_y_)*sy,length=std::hypot(dx,dy);
        if(length<1e-12)return;
        double reach=c.stick_radius,neutral=reach*c.center_size;
        if(c.geometry!=MotionConfig::Geometry::FloatingRadius){
            const auto ux=dx/length,uy=dy/length;
            const auto tx=std::abs(ux)<1e-12?std::numeric_limits<double>::infinity():
                (ux>0?c.region.x+c.region.width-origin_x_:c.region.x-origin_x_)*sx/ux;
            const auto ty=std::abs(uy)<1e-12?std::numeric_limits<double>::infinity():
                (uy>0?c.region.y+c.region.height-origin_y_:c.region.y-origin_y_)*sy/uy;
            reach=std::max(1e-9,std::min(tx,ty));
            // Circular/region-proportioned center, with directional travel to the
            // actual rectangular boundary. Old documents retain their rectangular center.
            const auto inner=std::max(0.,std::min({(origin_x_-c.region.x)*sx,(c.region.x+c.region.width-origin_x_)*sx,
                (origin_y_-c.region.y)*sy,(c.region.y+c.region.height-origin_y_)*sy}));
            neutral=c.center_size*(c.shape==MotionConfig::Shape::Legacy?reach:inner);
        }
        const auto magnitude=std::clamp((length-neutral)/std::max(1e-9,reach-neutral),0.0,1.0);
        out.stick_x=dx/length*magnitude;out.stick_y=dy/length*magnitude;
    }

    bool initialized_{},swiped_{},flicked_{};
    double origin_x_{},origin_y_{},last_x_{},last_y_{};
    std::uint64_t time_{};
    flick_stick::Engine flick_;
};
}
