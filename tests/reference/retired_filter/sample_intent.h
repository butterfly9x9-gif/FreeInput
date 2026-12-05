#pragma once
#include "config.h"

namespace mapper::test_reference::retired_filter {
// UI WDP v2. The sampling window is deliberately measured in observations,
// not packets or output ticks. Callers supply one reconstructed motion sample.
class SampleEvidence {
    std::array<Vec2,2048> samples_{};
    std::size_t next_{},count_{};
public:
    double w{},d{},p{},c{};
    unsigned reversals{};
    void advance(Vec2 x,const Config& cfg) {
        const auto n=static_cast<std::size_t>(cfg.sample_count);
        samples_[next_]=x;next_=(next_+1)%n;count_=std::min(count_+1,n);
        Vec2 directions{},previous{};bool have_previous=false;
        double energy=0,mean=0,m2=0;std::size_t last=0,intervals=0;
        reversals=0;
        for(std::size_t i=0;i<count_;++i) {
            const auto v=samples_[(next_+n-count_+i)%n];const double speed=norm(v);
            energy+=dot(v,v);
            if(speed==0)continue; // A zero has no direction; it cannot create a reversal.
            const auto direction=v*(1/speed);directions=directions+direction;
            if(have_previous && dot(previous,direction)<0) {
                if(reversals) {
                    const double interval=double(i-last);++intervals;
                    const double delta=interval-mean;mean+=delta/double(intervals);
                    m2+=delta*(interval-mean);
                }
                last=i;++reversals;
            }
            previous=direction;have_previous=true;
        }
        w=std::clamp(std::sqrt(energy/double(count_))/cfg.sample_reference,0.,1.);
        d=std::clamp(norm(directions)/double(count_),0.,1.);
        // At least two intervals are required before their regularity is meaningful.
        p=reversals>=3 ? mean/(mean+std::sqrt(std::max(0.,m2/double(intervals)))) : 0;
        c=(1-w)*(1-d)*p;
    }
};

class SampleIntent {
    Vec2 base_{};bool initialized_{};
    double previous_confidence_{},continuous_{};
    bool have_branch_{};
public:
    SampleEvidence raw,residual;
    Vec2 base{},remainder{},correction{};
    double confidence{},strength{};
    bool residual_branch{};
    void advance(Vec2 x,double dt,const Config& cfg) {
        if(!initialized_){base_=x;initialized_=true;}
        base_=base_+(x-base_)*cfg.base_alpha;
        base=base_;remainder=x-base_;
        raw.advance(x,cfg);residual.advance(remainder,cfg);
        // Histories stay warm; only the selected evidence/action participates.
        const bool next_branch=raw.d>=cfg.direction_threshold;
        confidence=next_branch?residual.c:raw.c;
        if((have_branch_ && next_branch!=residual_branch) ||
           std::abs(confidence-previous_confidence_)>cfg.confidence_delta)continuous_=0;
        else continuous_+=dt;
        residual_branch=next_branch;have_branch_=true;
        previous_confidence_=confidence;
        strength=std::min(cfg.strength_limit,confidence*(-std::expm1(-continuous_/cfg.rise_tau)));
        correction=(residual_branch?remainder:x)*(-strength);
    }
};

class SamplePeakStop {
    double peak_{},confirmation_{};
public:
    double peak()const{return peak_;}
    double advance(Vec2 x,Vec2 previous,double dt,const Config& cfg) {
        const double speed=norm(x);
        peak_=std::max(speed,peak_*std::exp(-1/cfg.sample_count));
        double request=0;
        const double den=speed*norm(previous);
        if(peak_>0 && den>0 && speed<=norm(previous) && dot(x,previous)/den>=cfg.stop_direction_cos)
            request=smoothstep(cfg.peak_min,2*cfg.peak_min,peak_)*
                (1-smoothstep(cfg.stop_tail_low,cfg.stop_tail_high,speed/peak_));
        confirmation_=request>0?confirmation_+dt:0;
        return confirmation_>=cfg.confirm?request:0;
    }
};
}
