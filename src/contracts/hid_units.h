#pragma once
#include "contracts/hid_semantics.h"
#include <limits>
#include <numbers>

namespace mapper::input {
// HID 1.11 6.2.2.7: unit system bases are cm/rad/in/deg, not m/rad/in/deg.
// Kept independent of transports, protocols and mapping. Sensor-page omitted
// units use the standard usage defaults (degrees/s and gravitational g).
enum class HidQuantity { AngularVelocity, Acceleration, Time };
inline std::optional<double> hid_physical_value(const HidInputField& f,std::int64_t logical) {
    if(logical<f.logical_min || logical>f.logical_max ||
       f.physical_min.has_value()!=f.physical_max.has_value())return {};
    double value=static_cast<double>(logical);
    // Both physical limits zero means unspecified, per the HID global items.
    if(f.physical_min && (*f.physical_min!=0 || *f.physical_max!=0)) {
        if(f.logical_max<=f.logical_min)return {};
        value=double(*f.physical_min)+(value-double(f.logical_min))*
            (double(*f.physical_max)-double(*f.physical_min))/
            (double(f.logical_max)-double(f.logical_min));
    }
    value*=std::pow(10.0,f.unit_exponent.value_or(0));
    return std::isfinite(value)?std::optional(value):std::nullopt;
}
inline std::optional<float> hid_quantity_si(const HidInputField& f,std::int64_t logical,HidQuantity quantity) {
    auto physical=hid_physical_value(f,logical);
    if(!physical)return {};
    double factor{};
    const auto unit=f.unit.value_or(0);
    if(!unit) {
        if(quantity==HidQuantity::AngularVelocity)factor=std::numbers::pi/180.0;
        else if(quantity==HidQuantity::Acceleration)factor=9.80665;
        else return {}; // Timestamp defaults belong to its declared usage.
    } else {
        const auto system=unit&15U;
        const auto dimensions=unit&0xfffffff0U;
        if(quantity==HidQuantity::AngularVelocity && dimensions==0xF010U) {
            if(system==2)factor=1;
            else if(system==4)factor=std::numbers::pi/180.0;
            else return {};
        } else if(quantity==HidQuantity::Acceleration && dimensions==0xE010U) {
            if(system==1)factor=0.01;
            else if(system==3)factor=0.0254;
            else return {};
        } else if(quantity==HidQuantity::Time && dimensions==0x1000U && system>=1 && system<=4)factor=1;
        else return {};
    }
    const double result=*physical*factor;
    return std::isfinite(result) && std::abs(result)<=std::numeric_limits<float>::max()
        ?std::optional(static_cast<float>(result)):std::nullopt;
}
}
