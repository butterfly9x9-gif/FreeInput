#include "core/behavior/routes.h"
#include <tuple>

namespace mapper::core::behavior {
using geometry::rad;
double AxisResponse::project(double value,double size,double range)const{
    return size?value/size*curve.apply(size/range)*scale:0;
}
Vec Route::project(const Signal& s)const{
    if(auto fixed=std::get_if<FixedTravel>(&transfer))return fixed->offset;
    Vec v=s.v;
    if(projection==Projection::X)v.y=0;
    if(projection==Projection::Y)v.x=0;
    const double n=v.length();
    const bool split=projection==Projection::Split;
    const auto x=split?std::abs(v.x):n,y=split?std::abs(v.y):n;
    if(auto mouse=std::get_if<MouseSpeed>(&transfer)){
        if(s.angular)return {};
        return {mouse->x.project(v.x,x),mouse->y.project(v.y,y)};
    }
    if(auto axis=std::get_if<AxisTravel>(&transfer)){
        if(s.angular)return {};
        return {axis->x.project(v.x,x),axis->y.project(v.y,y)};
    }
    const auto& pad=std::get<PadTravel>(transfer);
    const auto range=s.angular?pad.full:Vec{1,1};
    return {pad.x.project(v.x,x,range.x),pad.y.project(v.y,y,range.y)};
}
Vec Route::project(const ActionSignal& action)const{
    Vec travel=project(action.control);
    if(!action.rate.angular||!is<PadTravel>())return travel;
    Vec rate=project(action.rate);
    return stronger(rate,travel)?rate:travel;
}
double RouteState::release_direction(Time now){
    if(!turn)return 0;
    return turn->release(now);
}
Vec RouteState::mouse(const Route& r,const ActionSignal& a,Time now,MouseTick tick){
    if(auto view=std::get_if<MouseView>(&r.transfer)){
        const auto v=a.control.v;
        if(!turn&&tick.fresh&&(v.x||v.y))turn=std::make_unique<DirectionTurn>(view->counts_per_degree.x);
        double sweep=0;
        if(turn)sweep=tick.fresh?turn->sample(v,now,tick.direction_seconds,view->timing,view->follow)
                                :turn->advance(now);
        if(!tick.fresh)return {sweep,0};
        // Only the rate needs integration. Direction and distance produce
        // angular increments, all sharing one counts-per-degree calibration.
        const double dx=a.degrees.x+a.rate.v.x*tick.rate_seconds;
        const double dy=a.degrees.y+a.rate.v.y*tick.rate_seconds;
        return {sweep+dx*view->counts_per_degree.x,dy*view->counts_per_degree.y};
    }
    if(r.is<FixedTravel>()&&!edge)return {};
    return r.project(a);
}

void PortMix::offer(Change v,bool raw){
    if(native&&!raw)return;
    if(value&&value->down){
        if(!v.down)return;
        if(native==raw&&v.motion){
            const auto magnitude=[](const Triple& w){return std::hypot(w[0],w[1],w[2]);};
            const auto x=magnitude(v.gyro),y=magnitude(value->gyro);
            if(x<y||(x==y&&std::tie(v.gyro,v.accel)<=std::tie(value->gyro,value->accel)))return;
        }else if(native==raw&&!stronger(v.value,value->value))return;
    }
    native=raw;
    value=v;
}
Change RouteState::pad(const Route& r,const ActionSignal& signal,const Observation& f,Time now,double dt){
    Change e{now,r.port,true};
    if(r.kind==Route::Kind::Motion){
        e.motion=true;e.measurement=f.measurement;e.segment=f.sensor_segment();
        if(r.raw){e.gyro=f.gyro;e.accel=f.accel;return e;}
        e.accel={0,9.80665,0};
        if(dt<=0){synthesis.reset();return e;}
        using namespace quaternion_motion;
        e.matched_interval=dt;
        if(!synthesis)synthesis=std::make_unique<MatchedTrajectory>();
        // Same full throw as the editor preview. MatchedTrajectory
        // synthesizes gravity in the virtual pose, not linear acceleration.
        const auto v=signal.control.v,wanted=signal.rate.v;
        const Vec speed{180*v.x+wanted.x,180*v.y+wanted.y};
        const double step=rad*dt;
        auto a=synthesis->advance_bounded({GameSpace(r.space)},
            {{speed.x*r.sign.x*step,speed.y*r.sign.y*step},dt},r.limitDps*rad);
        auto w=a.gyro_rad_s,g=a.accel_m_s2;
        e.gyro={w.x,w.y,w.z};e.accel={g.x,g.y,g.z};
    }else{
        auto v=r.project(signal);
        e.value={std::clamp(v.x/100,-1.,1.),std::clamp(v.y/100,-1.,1.)};
    }
    return e;
}
}
