#include "core/gyro/motion_shaping.h"
#include "core/gyro/target_mapping.h"
#include "core/gyro/quaternion_motion/trajectory.h"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
namespace gm=mapper::core::gyro_motion;
namespace {
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
void near(double actual,double expected,double tolerance,const char* message){
    check(std::abs(actual-expected)<=tolerance,message);
}
template<class F>void rejects(F f){bool rejected=false;try{f();}catch(const std::invalid_argument&){rejected=true;}check(rejected,"invalid config accepted");}
void shaping(){
    gm::Shaping c;const std::array<double,3> direction{-.6,.8,0};
    check(gm::shape({},c)==std::array<double,3>{},"zero velocity");
    c.deadzone_rad_s=.2;c.reduction_end_rad_s=.5;
    for(auto [speed,gain]:std::array<std::pair<double,double>,7>{{{.19,0},{.2,0},{.25,1./6},
        {.3,1./3},{.35,.5},{.425,.75},{.5,1}}}){
        const auto out=gm::shape({direction[0]*speed,direction[1]*speed,0},c);
        near(std::hypot(out[0],out[1]),speed*gain,1e-12,"continuous deadzone/reduction");
    }
    c.reduction_end_rad_s=0;
    near(gm::shape({-.6,.8,0},c)[0],-.6,1e-12,"reduction disabled preserves direction");
    c.deadzone_rad_s=0;c.reduction_end_rad_s=1;
    for(double fraction:{0.,.25,.5,.75,1.,2.})
        near(gm::shape({fraction,0,0},c)[0],fraction*std::min(1.,fraction),1e-12,
             "zero-deadzone reduction fractions");
    c.reduction_end_rad_s=0;c.acceleration_min_rad_s=1;c.acceleration_max_rad_s=3;
    for(double multiplier:{1.,2.,3.,5.})for(auto curve:{gm::Curve::Linear,gm::Curve::Convex,gm::Curve::Concave})
        for(double strength:{1.,2.,3.,5.}){
            c.acceleration_max_multiplier=multiplier;c.curve=curve;c.curve_strength=strength;
            for(auto [speed,x]:std::array<std::pair<double,double>,5>{{{.5,0},{1,0},{2,.5},{3,1},{4,1}}}){
                const double f=curve==gm::Curve::Convex?std::pow(x,strength):
                    curve==gm::Curve::Concave?1-std::pow(1-x,strength):x;
                near(gm::shape({speed,0,0},c)[0],speed*(1+(multiplier-1)*f),1e-12,"curve result");
            }
        }
    c.deadzone_rad_s=.2;c.reduction_end_rad_s=.5;c.acceleration_min_rad_s=.3;
    c.acceleration_max_rad_s=1;c.acceleration_max_multiplier=3;c.curve=gm::Curve::Convex;c.curve_strength=2;
    gm::validate(c); // intentional overlap is supported
    near(gm::shape({.35,0,0},c)[0],.35*.5*(1+2*std::pow(.05/.7,2)),1e-12,
         "reduction and acceleration use the same raw speed");
    c.reduction_end_rad_s=.2;rejects([&]{gm::validate(c);});
    c.reduction_end_rad_s=.5;c.curve_strength=6;rejects([&]{gm::validate(c);});
    c.curve_strength=2;c.acceleration_max_rad_s=2001*std::numbers::pi/180;rejects([&]{gm::validate(c);});
}
void target_mapping(){
    gm::MouseMapping mouse{1800,1};gm::validate(mouse);
    near(std::numbers::pi/2*gm::counts_per_radian(mouse),450,1e-10,"90 degree natural mouse");
    for(auto sensitivity:{.5,1.,2.}){
        mouse.natural_sensitivity=sensitivity;
        near(2*std::numbers::pi*gm::counts_per_radian(mouse),1800*sensitivity,1e-9,
             "full turn mouse counts");
    }
    gm::JoystickMapping joystick{.2,1.2,.1,.9};gm::validate(joystick);
    check(gm::stick({.2,0},joystick)==std::array<std::int32_t,2>{},"stick center at minimum");
    const auto mid=gm::stick({.7,.7},joystick),full=gm::stick({4,0},joystick);
    check(mid[0]==mid[1]&&mid[0]>0,"stick radial diagonal");
    near(full[0],std::lround(.9*32767),1,"stick outer saturation");
    check(full[1]==0,"stick direction");
    // Quaternion Laser uses the shared radial mapper with no starting radius.
    // The legacy nonzero-radius Simple Gyro case above remains unchanged.
    const double deg=std::numbers::pi/180;
    const gm::JoystickMapping linear{2*deg,300*deg,0,1};
    gm::validate(linear);
    for(const double speed:{0.,1.,2.,3.,25.,50.,75.,100.,150.,200.,250.,300.,600.}) {
        const double expected=std::clamp((speed-2)/298.,0.,1.);
        const auto axial=gm::stick({speed*deg,0},linear);
        near(axial[0],std::lround(expected*32767),1,
             "2..300 degree/s radial speed mapping is strictly linear");
        check(axial[1]==0,"linear stick has no cross-axis motion");
        const auto diagonal=gm::stick({speed*deg/std::numbers::sqrt2,
                                       speed*deg/std::numbers::sqrt2},linear);
        near(std::hypot(double(diagonal[0]),double(diagonal[1])),expected*32767,2,
             "linear diagonal stick uses the same radial speed");
    }
    check(gm::stick({2.001*deg,0},linear)[0]<1,
          "linear stick has no ten-percent jump just above minimum speed");
    joystick.max_rad_s=.2;rejects([&]{gm::validate(joystick);});
}
void measurement_intervals(){
    namespace qm=mapper::core::quaternion_motion;
    gm::Shaping c;c.reduction_end_rad_s=1;
    c.acceleration_min_rad_s=.3;c.acceleration_max_rad_s=1.2;
    c.acceleration_max_multiplier=3;c.curve=gm::Curve::Concave;c.curve_strength=3;
    const auto run=[&](unsigned hz,bool irregular){
        qm::Trajectory trajectory;qm::Quat physical{};
        trajectory.update(physical,1,0,{},c);
        double elapsed=0;unsigned i=0;
        while(elapsed<1-1e-12){
            double dt=irregular?(1+.2*std::sin(i*.17))/hz:1./hz;
            dt=std::min(dt,1-elapsed);elapsed+=dt;++i;
            physical=qm::unit(physical*qm::exp_rotation({.6*dt,.8*dt,0}));
            trajectory.update(physical,1,dt,{},c);
        }
        return trajectory.value();
    };
    const auto reference=run(250,false);
    for(const auto [hz,irregular]:std::array<std::pair<unsigned,bool>,3>{{{500,false},{1000,false},{500,true}}})
        near(qm::norm(qm::log_rotation(qm::conjugate(reference)*run(hz,irregular))),0,1e-9,
             "shared shaping uses actual measurement time, not report count");
}
}
int main(){try{shaping();target_mapping();measurement_intervals();std::cout<<"Shared Gyro shaping and target mapping PASS\n";return 0;}
catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
