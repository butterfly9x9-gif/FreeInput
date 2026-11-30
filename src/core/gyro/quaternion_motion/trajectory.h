#pragma once
#include "core/gyro/quaternion_motion/math.h"
#include "core/gyro/quaternion_motion/motion_processing.h"
#include "core/gyro/motion_shaping.h"
#include <optional>
namespace mapper::core::quaternion_motion {
// Only quaternion states are authoritative. A gain scales each body-local rotation increment.
class Trajectory {
public:
    void reset() noexcept { initialized_=false;q_={};previous_real_={}; }
    Quat value() const noexcept {return q_;}
    Quat update(Quat real,double rotation_gain,double dt=0,
                const MotionProcessingConfig& motion={},const gyro_motion::Shaping& shaping={},
                std::optional<Vec3> measured_rate=std::nullopt,bool preserve_world_axis=false,Vec3* processed_body_step=nullptr) {
        real=unit(real);
        if(!initialized_) {initialized_=true;previous_real_=real;q_=real;return q_;}
        if(dot(real,previous_real_)<0)real=-real;
        auto delta=log_rotation(conjugate(previous_real_)*real);
        // Gravity correction changes the reference estimate, not the controller's
        // physical rotation. In the production pipeline only calibrated Gyro
        // supplies motion; the first fused pose establishes the spatial baseline.
        if(measured_rate){
            if(!(dt>0)||!std::isfinite(dt)||!finite(*measured_rate))
                throw std::invalid_argument("invalid physical Gyro measurement interval");
            delta=*measured_rate*dt;
        }
        if(!motion.neutral()||!shaping.neutral()) {
            if(!(dt>0)||!std::isfinite(dt))throw std::invalid_argument("invalid motion measurement interval");
            if(!shaping.neutral()) {
                const auto rate=gyro_motion::shape({delta.x/dt,delta.y/dt,delta.z/dt},shaping);
                delta={rate[0]*dt,rate[1]*dt,rate[2]*dt};
            } else delta=process_motion(delta/dt,motion)*dt;
        }
        // A processed virtual body no longer shares the physical body's axes.
        // Virtual IMU motion therefore transports the measured physical-body
        // increment through the previous physical pose before applying it to
        // the virtual pose. Legacy aiming trajectories retain their behavior.
        if(processed_body_step)*processed_body_step=delta*rotation_gain;
        q_=preserve_world_axis ? unit(exp_rotation(rotate(previous_real_,delta)*rotation_gain)*q_)
                               : unit(q_*exp_rotation(delta*rotation_gain));
        previous_real_=real;
        return q_;
    }
private:bool initialized_{};Quat q_{},previous_real_{};
};
}
