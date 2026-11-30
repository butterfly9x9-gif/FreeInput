#pragma once
#include "core/gyro/quaternion_motion/math.h"
#include <algorithm>
#include <cmath>
namespace mapper::core::quaternion_motion {
// Sensor/body and reference axes are right handed: +X right, +Y up, +Z forward.
// q rotates body into reference; specific force points +Y when resting level.
// Six-axis complementary correction has no absolute yaw reference.
class Attitude {
public:
    Quat value() const noexcept { return q_; }
    void reset() noexcept { q_={}; smooth_accel_={}; shakiness_=0; initialized_=false; }
    bool initialized() const noexcept { return initialized_; }
    Quat initialize(Vec3 specific_force) { q_=from_to(specific_force,{0,1,0});smooth_accel_=specific_force/9.80665;shakiness_=0;initialized_=true;return q_; }
    Quat update(Vec3 gyro,Vec3 specific_force,double dt,double correction_gain) {
        if(!initialized_)return initialize(specific_force);
        // Integrate the actual measurement interval first; gravity correction never delays motion.
        const auto delta=exp_rotation(gyro*dt);
        const auto predicted_q=unit(q_*delta);
        // GMH-inspired acceleration envelope: transport the previous estimate into this body
        // frame before comparing it with the new measurement. Units are g throughout.
        const auto accel_g=specific_force/9.80665;
        smooth_accel_=rotate(conjugate(delta),smooth_accel_);
        const auto decay=std::exp2(-dt/0.25);
        shakiness_=std::max(shakiness_*decay,norm(accel_g-smooth_accel_));
        smooth_accel_=accel_g+(smooth_accel_-accel_g)*decay;
        q_=predicted_q;
        const auto magnitude=norm(specific_force);
        if(correction_gain>0 && std::isfinite(magnitude) && std::abs(magnitude-9.80665)<2.5) {
            const auto measured=unit(specific_force);
            const auto predicted=rotate(conjugate(predicted_q),{0,1,0});
            const auto residual=cross(measured,predicted);
            const auto amount=norm(residual);
            if(amount>0) {
                const auto shake=std::clamp((shakiness_-0.01)/0.39,0.0,1.0);
                const auto speed=correction_gain*(1.0-0.9*shake);
                // Small gravity discrepancies during fast motion are gyro-led. Large
                // discrepancies may recover without waiting for the gyro to settle.
                const auto gyro_cap=std::max(norm(gyro)*0.1,0.08);
                const auto recovery=std::clamp((amount-0.05)/0.20,0.0,1.0);
                const auto cap=gyro_cap+(speed-gyro_cap)*recovery;
                // A sustained acceleration can look smooth. Its norm mismatch remains
                // observable even after the shakiness envelope decays.
                const auto magnitude_confidence=std::clamp((0.4-std::abs(magnitude-9.80665))/0.3,0.0,1.0);
                const auto trusted_cap=0.04+(cap-0.04)*magnitude_confidence;
                const auto step=std::min(amount*speed*dt,std::max(0.0,trusted_cap)*dt);
                q_=unit(predicted_q*exp_rotation(residual*(step/amount)));
            }
        }
        return q_;
    }
private: Quat q_{};Vec3 smooth_accel_{};double shakiness_{};bool initialized_{};
};
}
