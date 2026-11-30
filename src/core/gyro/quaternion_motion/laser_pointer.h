#pragma once
#include "contracts/motion_result.h"
#include <cmath>
#include <limits>
#include <numbers>

namespace mapper::core::quaternion_motion {
// Longitude/latitude of the forward ray in the fixed gravity frame. A sheet
// records which equivalent spherical chart follows the actual 3D orientation
// path across a pole. It changes the horizontal increment, never the latitude.
class LaserPointer {
public:
    void reset() noexcept { *this={}; }
    LaserPoint update(Quat orientation,double /* legacy_max_angle_rad */,bool gravity_experiment=false) {
        orientation=unit(orientation);
        const auto d=rotate(orientation,{0,0,-1});
        const double horizontal=std::hypot(d.x,d.z);
        const double latitude=std::atan2(d.y,horizontal);
        constexpr double undefined_longitude=8*std::numeric_limits<double>::epsilon();
        const bool at_pole=horizontal<=undefined_longitude;
        const double raw_longitude=at_pole && initialized_?previous_raw_longitude_:
                                   std::atan2(d.x,-d.z);
        LaserPoint point{};
        point.forward=d;point.horizontal_angle_rad=raw_longitude;
        point.vertical_angle_rad=latitude;point.valid=true;
        if(!initialized_) {
            initialized_=true;++reference_id_;
            longitude_=raw_longitude;unfolded_latitude_=latitude;
            // Gravity defines the initial horizontal tangent except at an
            // exact pole, where the projected fixed world X is the gauge.
            const Vec3 up{0,1,0};
            auto right=cross(d,up);
            if(norm(right)<1e-12)right={1-d.x*d.x,-d.x*d.y,-d.x*d.z};
            if(norm(right)<1e-12)right={-d.z*d.x,-d.z*d.y,1-d.z*d.z};
            right_=unit(right);
        } else {
            point.raw_delta_longitude_rad=
                std::remainder(raw_longitude-previous_raw_longitude_,2*std::numbers::pi);
            // Carry a roll-independent tangent through every ray motion. It
            // provides the physical arc direction if longitude becomes
            // ill-conditioned; ordinary world longitude is preserved.
            const auto axis=cross(previous_forward_,d);
            const double axis_size=norm(axis);
            const double arc=std::atan2(axis_size,dot(previous_forward_,d));
            double arc_horizontal{};
            if(axis_size>1e-12) {
                const auto rotation_vector=axis*(arc/axis_size);
                arc_horizontal=dot(cross(rotation_vector,previous_forward_),right_);
                right_=rotate(exp_rotation(rotation_vector),right_);
            } else {
                arc_horizontal=dot(d-previous_forward_,right_);
            }
            const auto rotation=log_rotation(conjugate(previous_orientation_)*orientation);
            // alpha=k*pi+(-1)^k*latitude and beta=raw_longitude-k*pi
            // describe the same endpoint ray for every integer sheet k.
            // Select the sheet whose interpolated ray best follows the full
            // quaternion path. No longitude-size threshold decides a crossing.
            double best=std::numeric_limits<double>::infinity();
            int chosen=sheet_;
            double next_alpha=unfolded_latitude_,next_beta=longitude_;
            for(int k=sheet_-1;k<=sheet_+1;++k) {
                const double alpha=k*std::numbers::pi+(k%2?-latitude:latitude);
                const double base_beta=at_pole?longitude_:raw_longitude-k*std::numbers::pi;
                const double beta=longitude_+std::remainder(base_beta-longitude_,2*std::numbers::pi);
                double score{};
                for(const double t:{0.25,0.5,0.75}) {
                    const auto actual=rotate(previous_orientation_*exp_rotation(rotation*t),{0,0,-1});
                    const double a=unfolded_latitude_+(alpha-unfolded_latitude_)*t;
                    const double b=longitude_+(beta-longitude_)*t;
                    const Vec3 proposed{std::cos(a)*std::sin(b),std::sin(a),-std::cos(a)*std::cos(b)};
                    const auto error=actual-proposed;
                    score+=dot(error,error);
                }
                if(score<best) {best=score;chosen=k;next_alpha=alpha;next_beta=beta;}
            }
            point.dx=next_beta-longitude_;
            point.attitude_step_rad=norm(rotation);
            // No component of a 2D pointing increment may exceed the complete
            // 3D attitude rotation that generated this sample. Near a pole,
            // longitude can change by pi for an arbitrarily small rotation.
            // In that case use the transported ray arc, without a fixed
            // latitude cone or a longitude-size heuristic. True world yaw at
            // high latitude stays on the ordinary longitude path.
            point.mouse_chart_unstable=std::abs(point.dx)>point.attitude_step_rad+1e-10;
            point.mouse_dx=point.mouse_chart_unstable?arc_horizontal:point.dx;
            point.mouse_a_dx=point.mouse_dx;
            if(gravity_experiment) {
                // The relative log is body-local. Rotate its finite-step
                // rotation vector into the fixed gravity frame.
                point.gravity_horizontal_dx=-rotate(previous_orientation_,rotation).y;
                const auto horizontal_radius=std::min(std::hypot(previous_forward_.x,previous_forward_.z),horizontal);
                point.gravity_horizontal_radius=horizontal_radius;
                const auto disagreement=std::abs(point.dx-point.gravity_horizontal_dx);
                const bool unreliable=horizontal_radius<0.05 &&
                    disagreement>2*point.attitude_step_rad+1e-10;
                const bool was_gravity_mode=gravity_mode_;
                if(unreliable)gravity_mode_=true;
                else if(horizontal_radius>0.08 || disagreement<point.attitude_step_rad)
                    gravity_mode_=false;
                point.gravity_horizontal_unreliable=unreliable;
                point.gravity_horizontal_switched=gravity_mode_!=was_gravity_mode;
                point.gravity_horizontal_used=gravity_mode_;
                if(gravity_mode_)point.mouse_dx=point.gravity_horizontal_dx;
            }
            mouse_x_+=point.mouse_dx;
            point.dy=latitude-previous_latitude_;
            x_+=point.dx;y_+=point.dy;
            point.chart_changed=chosen!=sheet_;
            sheet_=chosen;longitude_=next_beta;unfolded_latitude_=next_alpha;
        }
        point.chart_sheet=sheet_;
        point.x=x_;point.y=y_;point.reference_id=reference_id_;
        point.mouse_x=mouse_x_;point.transported_right=right_;
        previous_orientation_=orientation;previous_raw_longitude_=raw_longitude;
        previous_latitude_=latitude;previous_forward_=d;
        return point;
    }
private:
    double previous_raw_longitude_{},previous_latitude_{};
    double longitude_{},unfolded_latitude_{},x_{},y_{};
    double mouse_x_{};
    Vec3 previous_forward_{},right_{};
    Quat previous_orientation_{};
    std::uint64_t reference_id_{};
    int sheet_{};
    bool initialized_{};
    bool gravity_mode_{};
};
}
