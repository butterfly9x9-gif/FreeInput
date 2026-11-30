#include "core/mapping/analog_conditions.h"
#include <algorithm>
#include "core/processing/stick_region.h"

namespace mapper::core {
namespace {
double signed_value(std::int32_t raw) {return double(raw)/(raw<0?32768.0:32767.0);}
}
std::optional<double> basic_axis_value(const BasicBinding& b,const SourceState& s) {
    const auto input=s.channel(b.source);if(!input.valid)return {};
    const bool unipolar=b.trigger_processing || (b.axis_digital&&b.axis_digital->domain==processing::Domain::Unipolar) ||
        (b.processing&&b.processing->domain()==processing::Domain::Unipolar);
    double value=unipolar?(double(input.value)+32768)/65535:signed_value(input.value);
    if(b.stick_processing) {
        const auto& c=*b.stick_processing;const auto other=s.channel(c.other_axis);if(!other.valid)return {};
        auto vector=c.vertical?std::array<double,2>{signed_value(other.value),value}:
            std::array<double,2>{value,signed_value(other.value)};
        if(c.region&&!stick_region::contains(*c.region,vector))return {};
        if(c.region_magnitude)return std::min(1.,std::hypot(vector[0],vector[1]));
        if(c.sector){
            const auto angle=std::atan2(vector[0],-vector[1])*180/3.14159265358979323846;
            const auto delta=std::remainder(angle-(*c.sector)[0],360.);
            return delta>=-(*c.sector)[1]&&delta<(*c.sector)[1]?std::min(1.,std::hypot(vector[0],vector[1])):0.;
        }
        value=stick_processing::apply(c.shape,vector)[c.vertical?1:0];
    }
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
