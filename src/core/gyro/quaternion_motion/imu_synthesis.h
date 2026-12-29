#pragma once
#include "contracts/motion_result.h"
#include "core/gyro/quaternion_motion/math.h"
namespace mapper::core::quaternion_motion {
inline VirtualImu synthesize(Quat previous_virtual,Quat current_virtual,Quat real,
                            Vec3 measured_specific_force,double dt) {
    if(!(dt>0)||!std::isfinite(dt))throw std::invalid_argument("invalid synthesis dt");
    // a_linear_world = R_real*f_real + g; f_virtual = R_virtual^-1*(a_linear_world-g).
    // Thus both gravity and measured linear acceleration rotate consistently.
    return {log_rotation(conjugate(previous_virtual)*current_virtual)/dt,
            rotate(conjugate(current_virtual),rotate(real,measured_specific_force))};
}
}