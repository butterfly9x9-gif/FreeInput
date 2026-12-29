#include "core/mapping/analog_conditions.h"
#include <algorithm>
#include "core/mapping/axis_composition.h"
#include "core/processing/stick_region.h"

namespace mapper::core {
namespace {
double signed_value(std::int32_t raw) {return double(raw)/(raw<0?32768.0:32767.0);}
double axis_value(std::int32_t raw,bool unipolar) {return unipolar?(double(raw)+32768)/65535:signed_value(raw);}
}
std::optional<std::array<double,2>> basic_stick_value(const BasicBinding& b,const SourceState& s) {
    const auto& c=*b.stick_processing;
    if(!c.sources.empty())return axis_composition::value(c.sources,s);
    const auto input=s.channel(b.source),other=s.channel(c.other_axis);
    if(!input.valid||!other.valid)return {};
    return c.vertical?std::array<double,2>{axis_value(other.value,c.unipolar_x),axis_value(input.value,c.unipolar_y)}:
        std::array<double,2>{axis_value(input.value,c.unipolar_x),axis_value(other.value,c.unipolar_y)};
}
std::optional<double> basic_axis_value(const BasicBinding& b,const SourceState& s) {
    const auto input=s.channel(b.source);if(!input.valid)return {};
    const bool unipolar=(b.axis_range&&b.axis_range->unipolar) || b.trigger_processing || (b.axis_digital&&b.axis_digital->domain==processing::Domain::Unipolar) ||
        (b.processing&&b.processing->domain()==processing::Domain::Unipolar);
    double value=unipolar?(double(input.value)+32768)/65535:signed_value(input.value);
    if(b.stick_processing) {
        const auto& c=*b.stick_processing;const auto raw=basic_stick_value(b,s);if(!raw)return {};
        const auto vector=stick_processing::deadzoned(c.shape,*raw);
        if(c.region&&!stick_region::contains(*c.region,vector))return {};
        if(c.region_magnitude)return std::min(1.,std::hypot(vector[0],vector[1]));
        if(c.sector){
            const auto angle=std::atan2(vector[0],-vector[1])*180/3.14159265358979323846;
            const auto delta=std::remainder(angle-(*c.sector)[0],360.);
            return delta>=-(*c.sector)[1]&&delta<(*c.sector)[1]?std::min(1.,std::hypot(vector[0],vector[1])):0.;
        }
        value=stick_processing::apply(c.shape,*raw)[c.vertical?1:0];
    }
    if(b.scalar_control) {
        const auto& c=*b.scalar_control;
        value=axis_value(input.value,c.unipolar);
        if(!c.sources.empty()){const auto combined=axis_composition::value(c.sources,s);if(!combined)return {};value=(*combined)[0];}
        value=std::copysign(stick_processing::magnitude(c.shape,std::abs(value)),value);
    }
    if(b.axis_range) {
        const auto& c=*b.axis_range;
        value=std::copysign(std::clamp((std::abs(value)-c.inner)/(1-c.inner-c.outer),0.,1.),value);
        // Directed start is exclusive; directed end inclusive, also for reverse ranges.
        if(c.start<c.end ? (value<=c.start||value>c.end) : (value>=c.start||value<c.end))return {};
        value=(value-c.start)/(c.end-c.start);
    }
    if(b.output_curve)value=std::copysign(stick_processing::interpolate(*b.output_curve,std::abs(value)),value);
    if(b.trigger_processing)value=trigger_processing::apply(*b.trigger_processing,value);
    if(b.processing)value=b.processing->apply(value);
    return value;
}
void AnalogConditions::update(const BasicProfile& p,const SourceState& s,const SourceKey& key) {
    for(const auto& b:p.bindings)if(b.enabled&&b.axis_digital&&b.axis_digital->release_threshold&&b.source.matches(key)) {
        const auto value=basic_axis_value(b,s);const auto& c=*b.axis_digital;
        auto& state=states_[key][b.id];
        state.held=state.digital.update(value.value_or(0)*c.direction,value.has_value(),c.threshold,*c.release_threshold);
    }
}
bool AnalogConditions::allows(BindingId id,const SourceKey& key) const {
    const auto source=states_.find(key);if(source==states_.end())return false;
    const auto found=source->second.find(id);return found!=source->second.end()&&found->second.held;
}
void AnalogConditions::disable(BindingId id) {for(auto& [key,bindings]:states_)bindings.erase(id);}
} // namespace mapper::core
