#include "core/gyro/quaternion_motion/motion_processing.h"
#include "core/gyro/quaternion_motion/trajectory.h"
#include "core/gyro/quaternion_motion/imu_synthesis.h"
#include "core/gyro/quaternion_motion/spherical_direction.h"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
namespace qm=mapper::core::quaternion_motion;
namespace {
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
void near(double actual,double expected,double tolerance,const char* message){check(std::abs(actual-expected)<=tolerance,message);}
void controls(){
    qm::MotionProcessingConfig c{};
    check(qm::process_motion({},c).x==0,"zero motion");
    const qm::Vec3 diagonal{-.6,.8,0}; // length 1; signs and axis preserved
    c.deadzone_rad_s=1;
    check(qm::norm(qm::process_motion(diagonal,c))==0,"deadzone includes threshold");
    check(qm::norm(qm::process_motion(diagonal*.99,c))==0,"deadzone below threshold");
    near(qm::process_motion(diagonal*1.01,c).x,-.606,1e-12,"hard deadzone keeps vector above threshold");
    c.deadzone_rad_s=0;
    near(qm::process_motion(diagonal*.25,c).y,.2,1e-12,"zero deadzone disables it");
    c.reduction_rad_s=1;
    for(double fraction:{0.,.25,.5,.75,1.,2.}){
        const auto input=diagonal*fraction;
        const auto output=qm::process_motion(input,c);
        const auto gain=std::min(fraction,1.);
        near(qm::norm(output),fraction*gain,1e-12,"reduction linear ramp and saturation");
    }
    c.reduction_rad_s=0;
    for(double sensitivity:{.5,1.,2.}){
        c.sensitivity=sensitivity;
        const auto output=qm::process_motion(diagonal,c);
        near(output.x,-.6*sensitivity,1e-12,"sensitivity x");
        near(output.y,.8*sensitivity,1e-12,"sensitivity y");
    }
    c.sensitivity=1;c.acceleration_start_rad_s=1;c.acceleration_full_rad_s=3;
    c.acceleration_max_multiplier=2;
    for(auto [speed,expected]:std::array<std::pair<double,double>,5>{{{.5,1},{1,1},{2,1.5},{3,2},{4,2}}})
        near(qm::norm(qm::process_motion(diagonal*speed,c)),speed*expected,1e-12,"acceleration linear curve");
    for(double boundary:{1.,3.}){
        const auto below=qm::norm(qm::process_motion(diagonal*(boundary-1e-7),c));
        const auto above=qm::norm(qm::process_motion(diagonal*(boundary+1e-7),c));
        check(above>=below && above-below<1e-6,"acceleration remains continuous at both speed boundaries");
    }
    c.acceleration_max_multiplier=1;
    near(qm::norm(qm::process_motion(diagonal*3,c)),3,1e-12,"acceleration disabled at max multiplier one");
    c={};c.deadzone_rad_s=.1;c.reduction_rad_s=1;c.sensitivity=2;
    c.acceleration_start_rad_s=1;c.acceleration_full_rad_s=3;c.acceleration_max_multiplier=2;
    check(qm::norm(qm::process_motion(diagonal*.05,c))==0,"independent deadzone before reduction");
    near(qm::norm(qm::process_motion(diagonal*.5,c)),.5,1e-12,"same raw speed drives reduction and sensitivity");
    near(qm::norm(qm::process_motion(diagonal*2,c)),6,1e-12,"same raw speed drives acceleration");
    qm::validate_motion_processing(c);
    c.acceleration_start_rad_s=.5;
    bool rejected=false;try{qm::validate_motion_processing(c);}catch(const std::invalid_argument&){rejected=true;}
    check(rejected,"acceleration start below reduction rejected");
    c.acceleration_start_rad_s=1;c.acceleration_full_rad_s=1;
    rejected=false;try{qm::validate_motion_processing(c);}catch(const std::invalid_argument&){rejected=true;}
    check(rejected,"acceleration full speed must exceed start");
    c.acceleration_full_rad_s=3;c.deadzone_rad_s=-1;
    rejected=false;try{qm::validate_motion_processing(c);}catch(const std::invalid_argument&){rejected=true;}
    check(rejected,"negative deadzone rejected");
}
qm::Quat run(int hz,bool irregular,const qm::MotionProcessingConfig& config){
    qm::Trajectory path;qm::Quat real{};path.update(real,1,0,config);
    double elapsed=0;int i=0;
    while(elapsed<1-1e-12){
        double dt=irregular?(1+.2*std::sin(i*.17))/hz:1.0/hz;
        dt=std::min(dt,1-elapsed);elapsed+=dt;++i;
        const qm::Vec3 rate{.6,-.8,.3};
        real=qm::unit(real*qm::exp_rotation(rate*dt));
        path.update(real,1,dt,config);
    }
    return path.value();
}
void trajectory_and_imu(){
    qm::MotionProcessingConfig c{};c.reduction_rad_s=.5;c.sensitivity=1.5;
    c.acceleration_start_rad_s=1;c.acceleration_full_rad_s=2;c.acceleration_max_multiplier=2;
    const auto first=run(250,false,c);
    for(int hz:{500,1000})near(qm::norm(qm::log_rotation(qm::conjugate(first)*run(hz,false,c))),0,1e-9,
                               "constant physical speed independent of sample rate");
    near(qm::norm(qm::log_rotation(qm::conjugate(first)*run(500,true,c))),0,1e-9,
         "irregular measurement intervals preserve physical motion");
    qm::Trajectory path;qm::SphericalDirection direction;
    qm::Quat real{},expected{},previous{},reconstructed{},six_axis{};bool first_sample=true;
    for(int i=0;i<400;++i){
        const double dt=std::array<double,4>{.001,.003,.002,.004}[i%4];
        const qm::Vec3 rate{.4*std::sin(i*.02),.5*std::cos(i*.03),.3};
        real=qm::unit(real*qm::exp_rotation(rate*dt));
        const auto motion=qm::process_motion(rate,c);
        expected=first_sample?real:qm::unit(expected*qm::exp_rotation(motion*dt));
        const auto virt=path.update(real,1,dt,c);
        near(qm::norm(qm::log_rotation(qm::conjugate(expected)*virt)),0,1e-9,
             "noncommuting virtual quaternion follows processed 3D rate");
        const auto mouse=direction.update(virt);
        check(std::isfinite(mouse.horizontal)&&std::isfinite(mouse.vertical),"2D direction from same virtual quaternion");
        if(!first_sample){
            const qm::Vec3 world_force{.4*std::sin(i*.03),9.80665+.2*std::cos(i*.04),-.1};
            const auto measured=qm::rotate(qm::conjugate(real),world_force);
            const auto imu=qm::synthesize(previous,virt,real,measured,dt);
            near(qm::norm(imu.gyro_rad_s-motion),0,1e-8,"virtual gyro matches processed quaternion increment");
            near(qm::norm(qm::rotate(virt,imu.accel_m_s2)-world_force),0,1e-9,
                 "virtual accel retains world linear acceleration");
            reconstructed=qm::unit(reconstructed*qm::exp_rotation(imu.gyro_rad_s*dt));
            near(qm::norm(qm::log_rotation(qm::conjugate(reconstructed)*virt)),0,1e-8,
                 "virtual IMU gyro independently re-solves processed pose");
            const qm::Vec3 linear{world_force.x,world_force.y-9.80665,world_force.z};
            const auto recovered_gravity=imu.accel_m_s2-qm::rotate(qm::conjugate(reconstructed),linear);
            near(qm::norm(recovered_gravity-qm::rotate(qm::conjugate(reconstructed),{0,9.80665,0})),
                 0,1e-8,"virtual IMU accel independently re-solves gravity with known linear acceleration");
            const auto predicted=qm::unit(six_axis*qm::exp_rotation(imu.gyro_rad_s*dt));
            const auto measured_up=imu.accel_m_s2-qm::rotate(qm::conjugate(predicted),linear);
            const auto predicted_up=qm::rotate(qm::conjugate(predicted),{0,9.80665,0});
            six_axis=qm::unit(predicted*qm::exp_rotation(
                qm::cross(qm::unit(measured_up),qm::unit(predicted_up))*(8*dt)));
        }
        if(first_sample){reconstructed=virt;six_axis=qm::unit(virt*qm::exp_rotation({.02,0,0}));}
        previous=virt;first_sample=false;
    }
    check(qm::norm(qm::log_rotation(qm::conjugate(six_axis)*previous))<.003,
          "independent six-axis solution recovers processed virtual trajectory");
    path.reset();near(qm::norm(qm::log_rotation(path.update(real,1,0,c)*qm::conjugate(real))),0,1e-9,
                      "segment reset establishes a new quaternion baseline");
}
}
int main(){try{controls();trajectory_and_imu();std::cout<<"Gyro Motion Processing PASS\n";return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
