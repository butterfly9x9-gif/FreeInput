#pragma once
#include "app/live/ports.h"
#include "core/gyro/stationary_bias.h"

namespace mapper::app::live {
using Calibration=core::gyro_calibration::Phase;
using Estimate=core::gyro_calibration::Estimate;
inline const char* calibration_name(Calibration phase){
    switch(phase){
    case Calibration::Idle:return "idle";
    case Calibration::Collecting:return "collecting";
    case Calibration::Observing:return "observing";
    case Calibration::Ready:return "ready";
    case Calibration::Failed:return "failed";
    default:return "unavailable";
    }
}
// Explicit single-reader handoff. No process-wide device cache and no
// lifetime tied to a profile, layer or binding.
struct ConnectionCalibration {
    std::optional<Device> owner;
    core::gyro_calibration::StationaryBias zero;
    void attach(const Device& device,Time now){
        if(!owner||*owner!=device)zero.disconnect();
        else zero.handoff(now);
        owner=device;
    }
};
using CalibrationRef=std::shared_ptr<ConnectionCalibration>;
}
