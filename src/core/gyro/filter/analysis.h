#pragma once
#include "core/gyro/filter/reversals.h"
namespace mapper::core::gyro_filter {
struct Analysis {
    Window window;Reversals reversals;
    double w{},d{1},p{},c{},s{},peak{};
    bool advance(Vec2 x,double dt,double now,const Config& cfg,double peakProtection=0,bool main_path=false) {
        const auto wtime=cfg.parameter_version>=2?cfg.observation_window:cfg.amplitude_window;
        const auto dtime=cfg.parameter_version>=2?cfg.observation_window:cfg.direction_window;
        if(!window.push(x,now-dt,now,std::max(wtime,dtime)))return false;
        const auto amplitude=window.summarize(now,wtime);
        peak=amplitude.peak;
        if(cfg.parameter_version>=3 && main_path && cfg.peak_w)peakProtection=std::clamp(peak/cfg.reference_speed,0.,1.);
        w=std::max(std::clamp(amplitude.rms/cfg.reference_speed,0.,1.),peakProtection);
        d=cfg.parameter_version>=2?amplitude.direction:window.summarize(now,dtime).direction;
        p=reversals.advance(x,dt,now,cfg);c=(1-w)*(1-d)*p;
        s=std::min(cfg.strength_limit,rise(s,c,dt,cfg.rise_tau));
        return !reversals.overflow;
    }
};
}
