#pragma once
#include "core/gyro/quaternion_motion/imu_synthesis.h"
#include <numbers>

namespace mapper::core::quaternion_motion {
enum class GameSpace { LocalYaw, LocalRoll, World, Player };
struct AimMatch {
    GameSpace space{GameSpace::LocalYaw};
    // Signed camera radians per radian returned by the game's native model.
    double horizontal_response{1}, vertical_response{1};
    auto operator<=>(const AimMatch&) const = default;
    void validate() const {
        if(!std::isfinite(horizontal_response) || !std::isfinite(vertical_response) ||
           horizontal_response==0 || vertical_response==0)
            throw std::invalid_argument("native Gyro responses must be finite and nonzero");
    }
};

class MatchedTrajectory {
    Quat pose_{};
public:
    Quat pose() const noexcept {return pose_;}
    VirtualImu advance(const AimMatch& config,const gyro_motion::AngularMotion2D& motion) {
        const double h=motion.radians[0]/config.horizontal_response;
        const double v=motion.radians[1]/config.vertical_response;
        Vec3 step{v,h,0};
        if(config.space==GameSpace::LocalRoll)step={v,0,h};
        if(config.space==GameSpace::World || config.space==GameSpace::Player) {
            // On the yaw/pitch manifold q = Ry(yaw) Rx(pitch), the body log's
            // transverse component lies along the midpoint body-up direction.
            // The two endpoint projections are equal. Account for their cosine
            // loss before exponentiating; the default GMH player relaxation is 1.41.
            const auto up=rotate(conjugate(pose_),{0,1,0});
            double lateral=h;
            double half_pitch=0;
            for(unsigned i=0;;++i) {
                const double angle=std::hypot(v,lateral);
                if(!(angle<std::numbers::pi))
                    throw std::invalid_argument("aim-matched IMU increment exceeds shortest rotation");
                half_pitch=angle==0?0:std::atan2(v*std::sin(angle/2)/angle,std::cos(angle/2));
                double gain=std::cos(half_pitch);
                if(config.space==GameSpace::Player)gain=std::min(1.0,1.41*gain);
                if(std::abs(lateral*gain-h)<=2e-15*(1+std::abs(h)))break;
                if(i==31)throw std::invalid_argument("native Gyro target cannot resolve this sample interval");
                lateral=h/gain;
            }
            const auto middle=rotate(exp_rotation({-half_pitch,0,0}),up);
            step={v,lateral*middle.y,lateral*middle.z};
        }
        if(!(norm(step)<std::numbers::pi))
            throw std::invalid_argument("aim-matched IMU increment exceeds shortest rotation");
        const auto next=unit(pose_*exp_rotation(step));
        const auto imu=synthesize(pose_,next,{}, {0,9.80665,0},motion.interval_seconds);
        pose_=next;
        return imu;
    }
};
}
