// Copyright (c) 2026 SHUxBUTTERFLY
// Copyright (c) 2026 freeinput contributors
// SPDX-License-Identifier: MIT
#include "core/gyro/quaternion_motion/axis_space_aim.h"
#include "core/gyro/quaternion_motion/axis_ray_aim.h"
#include <iostream>

using namespace mapper::core::quaternion_motion;
int main() {
    // Reference attitude BEFORE a measured sample. Real integrations supply
    // their own fusion and monotonic measurement timestamps.
    const auto q=exp_rotation({0,0,0.7});
    const Vec3 omega{0.4,0.2,-0.3}; // rad/s in FreeInput body coordinates
    const double dt=0.004;          // this sample's actual elapsed seconds
    const auto d=omega*dt;
    const auto gravity=gravity_ray_aim(q,d);
    const auto axis=axis_space_aim(q,d);
    const auto ray=axis_ray_aim(q,d);
    const auto up=rotate(conjugate(q),{0,1,0});
    const auto near=[](double a,double b){return std::abs(a-b)<1e-12;};
    if(!near(axis.vertical,d.x)||!near(ray.vertical,gravity.vertical)||
       !near(axis.horizontal,ray.horizontal)||
       !near(gravity.horizontal-axis.horizontal,-d.x*up.x))return 1;
    const auto stationary=gravity_ray_aim(q,{});
    if(!near(stationary.horizontal,0)||!near(stationary.vertical,0))return 2;
    std::cout<<"Gravity-Ray "<<gravity.horizontal<<", "<<gravity.vertical
             <<"\nAxisSpace "<<axis.horizontal<<", "<<axis.vertical
             <<"\nAxisRay "<<ray.horizontal<<", "<<ray.vertical<<" rad\n";
}
