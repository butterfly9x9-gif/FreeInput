#pragma once
#include "app/live/calibration.h"

// An optional ABI owner survives a deliberate reader transfer. Shared
// ownership protects an attached reader if its caller releases the handle.
struct fi_calibration_v1 {
    mapper::app::live::CalibrationRef link=std::make_shared<mapper::app::live::ConnectionCalibration>();
};
