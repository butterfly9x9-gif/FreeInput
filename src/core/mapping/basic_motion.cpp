#include "core/mapping/relative_counts.h"
#include "core/mapping/basic_motion.h"
#include "core/state/temporal.h"
#include <algorithm>
#include "core/processing/stick_region.h"
#include <cmath>
#include <limits>
#include <stdexcept>

namespace mapper::core {
void BasicMotion::validate(const BasicProfile& p) {
    for(const auto& b:p.bindings) {
        if(b.output_curve){b.output_curve->validate();if(b.axis_digital)throw std::invalid_argument("digital output cannot have response curve");}
        if(b.scalar_control){const auto& c=*b.scalar_control;c.shape.validate();
            if(b.source.kind!=SourceKind::Axis||b.stick_processing||b.trigger_processing||c.sources.size()>64)throw std::invalid_argument("invalid scalar control");
            for(const auto& part:c.sources)if(part.vertical||part.source.kind!=SourceKind::Axis||part.source.device||part.source.identity||part.source.instance||(part.sign!=1&&part.sign!=-1))throw std::invalid_argument("invalid scalar composition");
        }
        if(b.axis_range) {
            const auto& c=*b.axis_range;
            const auto minimum=c.unipolar?0.:-1.;
            if(b.source.kind!=SourceKind::Axis || b.stick_processing || b.trigger_processing || b.flick ||
               !std::isfinite(c.inner)||!std::isfinite(c.outer)||c.inner<0||c.outer<0||c.inner+c.outer>=1||
               !std::isfinite(c.start)||!std::isfinite(c.end)||c.start==c.end||
               c.start<minimum||c.end<minimum||c.start>1||c.end>1||
               (b.axis_digital&&b.axis_digital->release_threshold))
                throw std::invalid_argument("invalid scalar axis range");
        }
        if(b.flick) {
            b.flick->motion.validate();
            if(!b.stick_processing || b.stick_processing->vertical || b.target.kind!=TargetKind::MouseMotion ||
               b.target.channel || b.axis_motion || b.axis_digital || b.processing || b.hid_relative_motion ||
               !std::isfinite(b.flick->calibrated_counts_per_radian) || b.flick->calibrated_counts_per_radian<=0 ||
               b.flick->calibrated_counts_per_radian>1'000'000 || b.condition.mode!=TemporalMode::Direct)
                throw std::invalid_argument("Flick requires one XY stick, Mouse target and shared 360 calibration");
        }
        if(b.stick_processing) {
            const auto& c=*b.stick_processing;c.shape.validate();
            if(c.sources.size()>64)throw std::invalid_argument("too many composed axis sources");
            for(const auto& part:c.sources) {
                if(part.source.kind!=SourceKind::Axis||part.source.device||part.source.identity||part.source.instance||
                   (part.sign!=1&&part.sign!=-1))throw std::invalid_argument("invalid same-device axis composition");
            }
            if(c.region)stick_region::validate(*c.region);
            if(c.region_magnitude&&(!c.region||b.target.kind!=TargetKind::Axis||b.axis_digital||b.axis_motion||b.flick))throw std::invalid_argument("region magnitude requires gated axis output");
            if(c.sector&&(!b.axis_digital||!std::isfinite((*c.sector)[0])||!std::isfinite((*c.sector)[1])||(*c.sector)[1]<=0||(*c.sector)[1]>180))throw std::invalid_argument("invalid digital stick sector");
            if(b.source.kind!=SourceKind::Axis || c.other_axis.kind!=SourceKind::Axis ||
               c.other_axis.device||c.other_axis.identity||c.other_axis.instance ||
               (b.source.hid==c.other_axis.hid && (b.source.hid || b.source.channel==c.other_axis.channel)) ||
               b.trigger_processing || (b.processing&&b.processing->domain()!=processing::Domain::Signed) ||
               (b.target.kind!=TargetKind::Axis && !b.axis_motion && !b.axis_digital && !b.flick))
                throw std::invalid_argument("stick processing requires a distinct same-source axis pair and supported target");
        }
        if(b.trigger_processing) {
            b.trigger_processing->validate();
            if(b.source.kind!=SourceKind::Axis||b.axis_motion||b.flick||
               (b.target.kind!=TargetKind::Axis&&!b.axis_digital) ||
               (b.processing&&b.processing->domain()!=processing::Domain::Unipolar) ||
               (b.axis_digital&&b.axis_digital->domain!=processing::Domain::Unipolar))
                throw std::invalid_argument("trigger processing requires a unipolar axis mapping");
        }
        if(b.axis_digital) {
            const auto& d=*b.axis_digital;
            if(b.source.kind!=SourceKind::Axis || (!b.camera_action && !b.target.hat_mask && b.target.kind!=TargetKind::Button &&
               b.target.kind!=TargetKind::Keyboard && b.target.kind!=TargetKind::MouseButton && b.target.kind!=TargetKind::Action) ||
               (d.domain!=processing::Domain::Signed && d.domain!=processing::Domain::Unipolar) ||
               (d.direction!=1 && d.direction!=-1) || (d.domain==processing::Domain::Unipolar && d.direction!=1) ||
               !std::isfinite(d.threshold) || d.threshold<=0 || d.threshold>1 ||
               (b.processing && b.processing->domain()!=d.domain) || b.axis_motion)
                throw std::invalid_argument("invalid Axis digital threshold/domain");
            if(d.release_threshold && (!std::isfinite(*d.release_threshold)||*d.release_threshold<=0||*d.release_threshold>d.threshold))
                throw std::invalid_argument("digital release threshold must be in (0, press]");
        }
        if(b.axis_motion) {
            const auto& m=*b.axis_motion;
            if(b.source.kind!=SourceKind::Axis || b.target.kind!=TargetKind::MouseMotion || b.target.channel ||
               b.condition.mode!=TemporalMode::Direct || (m.sign!=1 && m.sign!=-1) || !m.max_gap_ns ||
               !std::isfinite(m.counts_per_second) || m.counts_per_second<0 ||
               (b.processing && b.processing->domain()!=processing::Domain::Signed))
                throw std::invalid_argument("invalid Axis motion config");
        }
        if(b.hid_relative_motion) {
            const auto& m=*b.hid_relative_motion;
            if(!b.source.hid || b.source.kind!=SourceKind::Axis ||
               !(b.target.kind==TargetKind::MouseMotion || (b.target.hid && b.target.hid_relative &&
                   b.target.kind==TargetKind::Axis)) || (!b.target.hid && b.target.channel) ||
               b.axis_motion || b.axis_digital || b.processing ||
               b.condition.mode!=TemporalMode::Direct || (m.sign!=1 && m.sign!=-1) ||
               !std::isfinite(m.counts_per_unit) || m.counts_per_unit<=0)
                throw std::invalid_argument("invalid HID relative motion config");
        }
    }
}
void BasicMotion::reconcile(const BasicProfile& p,const InputState& states,const TemporalState& temporal) {
    for(auto& [key,bindings]:flicks_) {
        const auto* source=states.find(key);
        std::erase_if(bindings,[&](const auto& item){
            const auto b=std::find_if(p.bindings.begin(),p.bindings.end(),[&](const auto& b){return b.id==item.first;});
            return !source || b==p.bindings.end() || !b->flick || !temporal.allows(*b,key,*source) || !basic_stick_value(*b,*source).has_value();
        });
    }
    std::erase_if(flicks_,[](const auto& item){return item.second.empty();});
    for(auto& [key,bindings]:history_) {
        const auto* s=states.find(key);
        std::erase_if(bindings,[&](const auto& h) {
            const auto b=std::find_if(p.bindings.begin(),p.bindings.end(),[&](const auto& b){return b.id==h.first;});
            return !s || b==p.bindings.end() || !b->axis_motion || !temporal.allows(*b,key,*s) ||
                   !basic_axis_value(*b,*s).has_value();
        });
    }
    std::erase_if(history_,[](const auto& h){return h.second.empty();});
}
// A successful backend liveness observation is not an input sample. It may
// keep a held velocity alive, but cannot replay a sensor measurement or edge.
void BasicMotion::confirm_liveness(const BasicProfile& p,const SourceKey& key,std::uint64_t now) {
    auto source=history_.find(key);if(source==history_.end())return;
    for(auto& [id,h]:source->second) {
        const auto b=std::find_if(p.bindings.begin(),p.bindings.end(),[&](const auto& x){return x.id==id && x.enabled && x.axis_motion;});
        if(b==p.bindings.end() || !h.initialized || now<h.time || (h.live && now<h.confirmed))continue;
        if(h.live && now-h.confirmed>b->axis_motion->max_gap_ns) {
            h.time=now;h.residual=0; // recovery never replays an unobserved interval
        } else if(h.value==0) {
            h.time=now; // a live neutral interval keeps fractional history, without motion
        } else if(now-h.time>b->axis_motion->max_gap_ns) {
            h.time=now;h.residual=0;
        }
        h.confirmed=now;h.live=true;
    }
}
std::optional<std::uint64_t> BasicMotion::next_deadline(const BasicProfile& p) const noexcept {
    std::optional<std::uint64_t> next;
    const auto add=[](std::uint64_t a,std::uint64_t b){return b>UINT64_MAX-a?UINT64_MAX:a+b;};
    for(const auto& [key,bindings]:history_)for(const auto& [id,h]:bindings) {
        if(!h.live || !h.initialized || h.value==0)continue;
        const auto b=std::find_if(p.bindings.begin(),p.bindings.end(),[&](const auto& x){return x.id==id && x.enabled && x.axis_motion;});
        if(b==p.bindings.end())continue;
        const auto& m=*b->axis_motion;
        const double rate=h.value*m.counts_per_second*m.sign;
        if(!std::isfinite(rate) || rate==0)continue;
        const double distance=rate>0 ? 1.0-h.residual : 1.0+h.residual;
        const double ns=std::ceil(std::max(0.0,distance)*1e9/std::abs(rate));
        const auto delta=ns>=double(UINT64_MAX)?UINT64_MAX:std::max<std::uint64_t>(1,static_cast<std::uint64_t>(ns));
        const auto deadline=std::min(add(h.time,delta),add(add(h.confirmed,m.max_gap_ns),1));
        if(deadline<=h.time)continue; // saturated monotonic clock cannot advance further
        if(!next || deadline<*next)next=deadline;
    }
    return next;
}
std::vector<MotionContribution> BasicMotion::advance(const BasicProfile& p,std::uint64_t now) {
    std::vector<MotionContribution> out;
    for(auto& [key,bindings]:history_)for(auto& [id,h]:bindings) {
        if(!h.live || !h.initialized || now<=h.time)continue;
        const auto b=std::find_if(p.bindings.begin(),p.bindings.end(),[&](const auto& x){return x.id==id && x.enabled && x.axis_motion;});
        if(b==p.bindings.end())continue;
        const auto& m=*b->axis_motion;
        if(now-h.time>m.max_gap_ns || (now>h.confirmed && now-h.confirmed>m.max_gap_ns)) {
            h.live=false;h.time=now;h.residual=0;continue;
        }
        h.residual+=h.value*double(now-h.time)*1e-9*m.counts_per_second*m.sign;h.time=now;
        if(!std::isfinite(h.residual) || std::abs(h.residual)>1'000'000)
            throw std::invalid_argument("Axis motion exceeds representable contribution");
        const auto whole=take_whole_counts(h.residual);
        if(whole)out.push_back({key,id,m.vertical?0:whole,m.vertical?whole:0});
    }
    return out;
}
std::vector<MotionContribution> BasicMotion::consume(const BasicProfile& p,const SourceKey& key,
                                                   const SourceState& source,const TemporalState& temporal) {
    std::vector<MotionContribution> out;
    for(const auto& b:p.bindings) {
        if(b.flick && temporal.allows(b,key,source)) {
            const auto vector=basic_stick_value(b,source);
            auto& h=flicks_[key][b.id];
            const auto now=source.current.timestamp_ns;
            if(!vector || (h.time && (now<*h.time || now-*h.time>b.flick->motion.max_gap_ns))) {
                h.engine.reset();h.residual=0;
            }
            h.time=now;
            const auto input=vector.value_or(std::array<double,2>{});
            const auto shaped=stick_processing::apply(b.stick_processing->shape,input);
            if(b.stick_processing->region&&!stick_region::contains(*b.stick_processing->region,stick_processing::deadzoned(b.stick_processing->shape,input))){h.engine.reset();h.engine.update(b.flick->motion,{0,0},source.current.timestamp_ns,true);h.residual=0;continue;}
            const auto angle=h.engine.update(b.flick->motion,b.flick->motion.tuned?input:shaped,source.current.timestamp_ns,vector.has_value());
            if(!vector){h.residual=0;continue;}
            h.residual+=angle*b.flick->calibrated_counts_per_radian;
            if(!std::isfinite(h.residual)||std::abs(h.residual)>1'000'000)
                throw std::invalid_argument("Flick exceeds representable mouse contribution");
            const auto whole=std::trunc(h.residual);h.residual-=whole;
            if(whole)out.push_back({key,b.id,whole,0});
            continue;
        }
        if(!b.axis_motion || !temporal.allows(b,key,source)) continue;
        const auto selected=source.channel(b.source);
        if(!selected.valid) continue;
        const auto& m=*b.axis_motion;
        const auto normalized=basic_axis_value(b,source);if(!normalized)continue;
        const double value=*normalized;
        auto& h=history_[key][b.id];
        const auto now=source.current.timestamp_ns;
        if(!h.initialized) {h={now,true,0,value};continue;}
        if(h.live && now>=h.confirmed)h.confirmed=now;
        if(now<h.time) {h.value=value;continue;}
        if(now==h.time) {h.value=value;continue;}
        // A newly observed velocity applies from this sample onward.  The
        // interval ending here belongs to the previously held velocity.
        const auto elapsed=now-h.time;h.time=now;
        const auto held=h.value;h.value=value;
        if(elapsed>m.max_gap_ns) {h.residual=0;continue;}
        h.residual+=held*double(elapsed)*1e-9*m.counts_per_second*m.sign;
        if(!std::isfinite(h.residual) || std::abs(h.residual)>1'000'000)
            throw std::invalid_argument("Axis motion exceeds representable contribution");
        const auto whole=take_whole_counts(h.residual);
        if(whole) out.push_back({key,b.id,m.vertical ? 0 : whole,m.vertical ? whole : 0});
    }
    return out;
}
}
