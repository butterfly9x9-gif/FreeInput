#pragma once
#include "analysis.h"
#include "peak_stop.h"
#include <optional>
#include "sample_intent.h"

namespace mapper::test_reference::retired_filter {
enum class Reset {None,Configuration,InvalidSample,InvalidInterval,Gap,Capacity};
struct Diagnostics {
    Vec2 raw{},base{},residual{},output{},wdp_correction{},peak_correction{};
    double wx{},dx{},px{},cx{},sx{},wr{},dr{},pr{},cr{},sr{},mix{},peak{},stop{};
    unsigned raw_events{},residual_events{};
    bool limited{};Reset reset{};
    bool correction_limited{},amplification_limited{},zero_guard{};
};
class Engine {
    Config config_;bool initialized_{};
    Analysis raw_,residual_;
    Vec2 base_{},previous_{};
    double time_{},peak_{};
    PeakStop stop_;
    SampleIntent sample_intent_;
    SamplePeakStop sample_stop_;
public:
    Diagnostics diagnostic;
    // Callers opt into capture before replay. No file IO or dynamic allocation
    // is performed by process(). A full ring counts loss instead of blocking.
    std::array<Diagnostics,64> capture{};
    std::size_t captured{},dropped{};
    bool capture_enabled{};
    void enable_capture(bool enabled=true){capture_enabled=enabled;captured=dropped=0;}
    void reset() {const bool captureWasEnabled=capture_enabled;*this=Engine{};capture_enabled=captureWasEnabled;}
    Vec2 process(Vec2 x,double dt,const Config& config) {
        Reset reason=Reset::None;
        if(config!=config_){config.validate();reset();config_=config;reason=Reset::Configuration;}
        if(config.mode==Mode::Raw)return x;
        if(!finite(x)){reset();diagnostic.reset=Reset::InvalidSample;return {};}
        if(!(dt>0)||!std::isfinite(dt)||dt>config.max_gap){
            reset();diagnostic.reset=dt>config.max_gap?Reset::Gap:Reset::InvalidInterval;return x;
        }
        if(!initialized_){base_=x;previous_=x;initialized_=true;}
        time_+=dt;
        // v4 Stop-only never advances WDP's B/R, event or strength state.
        const bool analyze_wdp=config.parameter_version<4 || config.mode!=Mode::Peak;
        const bool sample_wdp=config.parameter_version>=6 && config.wdp_version==2;
        if(analyze_wdp && !sample_wdp)base_=base_+(x-base_)*(-std::expm1(-dt/config.base_tau));
        const auto residual=x-base_;const double speed=norm(x);
        if(config.parameter_version<3)peak_=std::max(speed,peak_*std::exp(-dt/config.peak_tau));
        const double protect=config.parameter_version<3 && config.peak_w?std::clamp(peak_/config.reference_speed,0.,1.):0;
        if(analyze_wdp && !sample_wdp && (!raw_.advance(x,dt,time_,config,protect,true)||!residual_.advance(residual,dt,time_,config))){
            reset();diagnostic.reset=Reset::Capacity;return x;
        }
        if(config.parameter_version>=3)peak_=raw_.peak;
        if(analyze_wdp && sample_wdp)sample_intent_.advance(x,dt,config);
        double stop=0;
        // Legacy preserves diagnostics and historical behavior. In v2 the
        // independent Stop experiment cannot reset WDP through an unused queue.
        if(config.parameter_version==1 || (config.peak_stop &&
           (config.mode==Mode::Peak || config.mode==Mode::Combined || config.mode==Mode::Observe))) {
        if(config.parameter_version>=6 && config.peak_version==2){stop=sample_stop_.advance(x,previous_,dt,config);peak_=sample_stop_.peak();}
        else if(!stop_.advance(x,previous_,speed,dt,time_,peak_,config,stop)){
            reset();diagnostic.reset=Reset::Capacity;return x;
        }
        }
        const double mix=smoothstep(config.mix_low,config.mix_high,raw_.d);
        const auto wdp=sample_wdp ? sample_intent_.correction : x*(-(1-mix)*raw_.s)+residual*(-mix*residual_.s);
        // Stop observes raw aim rate; in v4 Combined it attenuates the
        // unsafeguarded WDP candidate. One final safety projection follows.
        // v1-v3 retain their historical additive composition exactly.
        const auto peak=(config.parameter_version>=4 && config.mode==Mode::Combined ? x+wdp : x)*(-stop);
        Vec2 correction{};
        if(config.mode==Mode::Wdp)correction=wdp;
        if(config.mode==Mode::Peak)correction=peak;
        // Combined remains an explicit experiment: bounded sum, no serial passes.
        if(config.mode==Mode::Combined)correction=wdp+peak;
        const auto safe=constrain(x,correction,config.correction_limit);
        diagnostic={x,base_,residual,safe.value,wdp,peak,raw_.w,raw_.d,raw_.p,raw_.c,raw_.s,
            residual_.w,residual_.d,residual_.p,residual_.c,residual_.s,mix,peak_,stop,
            raw_.reversals.confirmed,residual_.reversals.confirmed,safe.limited,reason,safe.correction_limited,safe.amplification_limited,safe.zero_guard};
        if(analyze_wdp && sample_wdp) {
            const auto& v=sample_intent_;
            diagnostic.base=v.base;diagnostic.residual=v.remainder;
            diagnostic.wx=v.raw.w;diagnostic.dx=v.raw.d;diagnostic.px=v.raw.p;diagnostic.cx=v.raw.c;
            diagnostic.wr=v.residual.w;diagnostic.dr=v.residual.d;diagnostic.pr=v.residual.p;diagnostic.cr=v.residual.c;
            diagnostic.mix=v.residual_branch?1.:0.;
            diagnostic.sx=v.residual_branch?0:v.strength;diagnostic.sr=v.residual_branch?v.strength:0;
            diagnostic.raw_events=v.raw.reversals;diagnostic.residual_events=v.residual.reversals;
        }
        if(capture_enabled) {
            if(captured<capture.size())capture[captured++]=diagnostic;
            else ++dropped;
        }
        previous_=x;
        return safe.value;
    }
};
}
