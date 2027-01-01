#pragma once
#include "core/gyro/quaternion_motion/gravity_evidence.h"
#include <stdexcept>

namespace mapper::app::live {
enum class Gravity { Unused,Checking,Verified,Rejected,Unconfirmed };

// Monitor and live verification observe the same fresh sensor measurements.
// The probe never decides whether an output may run.
class GravityProbe {
    core::quaternion_motion::GravityEvidence evidence_;
public:
    Gravity observe(core::quaternion_motion::Vec3 gyro,core::quaternion_motion::Vec3 accel,
                    std::uint64_t measurement,std::uint64_t segment){
        if(!core::quaternion_motion::finite(gyro))throw std::invalid_argument("GYRO_UNUSABLE: nonfinite sample");
        if(!core::quaternion_motion::finite(accel))return Gravity::Rejected;
        try{evidence_.observe(gyro,accel,measurement,segment,250'000'000);}
        catch(const std::invalid_argument&){return Gravity::Rejected;}
        return evidence_.verified?Gravity::Verified:Gravity::Checking;
    }
};
}
