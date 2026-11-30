#include "core/gyro/quaternion_motion/space_aim.h"
#include "core/gyro/quaternion_motion/trajectory.h"
#include <stdexcept>
#include <cmath>
using namespace mapper::core::quaternion_motion;
void near(double a,double b){if(!(std::abs(a-b)<1e-12))throw std::runtime_error("space aim mismatch");}
void test_shaping() {
    using namespace mapper::core::gyro_motion;
    constexpr double rad=std::numbers::pi/180;
    constexpr double speeds[]{0,.1,.19,.2,.21,.5,1,2,2.35,2.5,5,10};
    for(double speed:speeds) for(double deadzone:{0.,.2}) for(double end:{0.,2.35}) {
        Shaping cfg;
        cfg.deadzone_rad_s=deadzone*rad;
        cfg.reduction_end_rad_s=end*rad;
        const double expected=speed<=deadzone ? 0 :
            (end && speed<end ? speed*(speed-deadzone)/(end-deadzone) : speed);
        for(auto curve:{Curve::Linear,Curve::Concave,Curve::Convex}) {
            cfg.curve=curve;
            cfg.acceleration_min_rad_s=0;
            cfg.acceleration_max_rad_s=5*rad;
            for(double sign:{-1.,1.}) {
                const auto shaped=shape({sign*speed*rad,0,0},cfg);
                near(shaped[0]/rad,sign*expected);
                for(double dt:{.000125,.001,.008}) {
                    Trajectory trajectory;
                    trajectory.update({},1);
                    Vec3 step;
                    auto pose=trajectory.update({},1,dt,{},cfg,Vec3{sign*speed*rad,0,0},false,&step);
                    near(gravity_ray_aim({},log_rotation(pose)).vertical/(dt*rad),sign*expected);
                    for(auto strategy:{RayStrategy::LocalPitch,RayStrategy::UsbLatitude})
                        near(space_aim(strategy,{},step).vertical/(dt*rad),sign*expected);
                }
            }
        }
    }
    Shaping point;
    point.acceleration_min_rad_s=20*rad;point.acceleration_max_rad_s=200*rad;
    point.acceleration_max_multiplier=3;point.control_point=std::array<double,2>{.25,.75};validate(point);
    near(acceleration_gain(20*rad,point),1);near(acceleration_gain(65*rad,point),2.5);
    near(acceleration_gain(200*rad,point),3);near(acceleration_gain(400*rad,point),3);
    const auto left=acceleration_gain(65*rad,point);
    for(double bend:{-100.,-50.,0.,50.,100.}) {
        point.segment_bends={bend,-bend};validate(point);
        near(acceleration_gain(42.5*rad,point),1+1.5/(1+std::exp2(bend/25)));
        near(acceleration_gain(65*rad,point),2.5);
        near(acceleration_gain(200*rad,point),3);
        double previous=1;
        for(int i=0;i<=1000;++i){const double value=acceleration_gain((20+.18*i)*rad,point);if(value<previous-1e-12||value>3)throw std::runtime_error("acceleration arc not bounded/monotonic");previous=value;}
    }
    point.segment_bends={0,0};
    point.control_point=std::array<double,2>{.75,.75};
    near(acceleration_gain(65*rad,point),1.5);
    if(!(left>acceleration_gain(65*rad,point)))throw std::runtime_error("horizontal node movement ignored");
    for(double x:{0.,1.,-1.,std::numeric_limits<double>::quiet_NaN()}){
        point.control_point=std::array<double,2>{x,.5};bool rejected=false;
        try{validate(point);}catch(const std::invalid_argument&){rejected=true;}
        if(!rejected)throw std::runtime_error("bad control point accepted");
    }
    Shaping cfg;
    cfg.deadzone_rad_s=.2*rad;
    auto diagonal=shape({.15*rad,.15*rad,0},cfg);
    near(diagonal[0]/rad,.15);
    near(diagonal[1]/rad,.15);
}
void test_plateau_smoothing() {
    using namespace mapper::core::gyro_motion;
    Shaping c;c.acceleration_min_rad_s=1;c.acceleration_max_rad_s=3;
    c.acceleration_max_multiplier=3;c.boundary_smooth=true;
    const auto verify=[&](){
        validate(c);const double e=1e-7;
        near(acceleration_gain(.5,c),1);near(acceleration_gain(4,c),3);
        if(std::abs((acceleration_gain(1+e,c)-1)/e)>1e-4 ||
           std::abs((3-acceleration_gain(3-e,c))/e)>1e-4)
            throw std::runtime_error("acceleration plateau tangent is not horizontal");
        double previous=1;
        for(int i=0;i<=1000;++i){const double gain=acceleration_gain(1+2*i/1000.,c);
            if(gain<previous-1e-12||gain<1-1e-12||gain>3+1e-12)throw std::runtime_error("S-curve overshoot");previous=gain;}
    };
    verify();near(acceleration_gain(1.5,c),1.3125);
    for(double x:{.05,.4,.95})for(double y:{0.,.2,.8,1.}){
        c.control_point=std::array<double,2>{x,y};c.control_point_smooth=true;verify();
        near(acceleration_gain(1+2*x,c),1+2*y);
        const double v=1+2*x,e=1e-7;
        const double l=(acceleration_gain(v,c)-acceleration_gain(v-e,c))/e;
        const double r=(acceleration_gain(v+e,c)-acceleration_gain(v,c))/e;
        if(std::abs(l-r)>.001)throw std::runtime_error("S-curve middle junction not smooth");
    }
}
void test_aim_shaping() {
    using namespace mapper::core::gyro_motion;
    constexpr double rad=std::numbers::pi/180;
    AimShaping c;
    c.common.deadzone_rad_s=.2*rad;c.common.reduction_end_rad_s=2.35*rad;
    c.deadzone.fill(.2*rad);c.end.fill(2.35*rad);
    for(auto mode:{AimMode::Circular,AimMode::Elliptical,AimMode::PerAxis}){
        c.mode=mode;validate(c);
        for(double h:{0.,.1,.2,.21,1.,2.35,5.,1000.})for(double v:{0.,.15,.3,1.,5.}){
            for(double sign:{-1.,1.}){
                const auto out=aim_rate({sign*h*rad,-sign*v*rad},c);
                const auto expected=[](double speed){return std::clamp((speed-.2)/2.15,0.,1.);};
                const double s=std::hypot(h,v);
                near(out[0]/rad,sign*h*expected(mode==AimMode::PerAxis?h:s));
                near(out[1]/rad,-sign*v*expected(mode==AimMode::PerAxis?v:s));
            }
        }
    }
    c.mode=AimMode::Elliptical;c.deadzone={.2*rad,.4*rad};c.end={2*rad,4*rad};
    const double effective=.2/std::sqrt(.36+.64/4);
    auto diagonal=aim_rate({.6*rad,.8*rad},c);
    near(diagonal[0]/rad,.6*(1-effective)/(9*effective));
    near(diagonal[1]/rad,.8*(1-effective)/(9*effective));
    c.deadzone[0]=0;
    near(aim_rate({rad,0},c)[0]/rad,.5);
    near(aim_rate({0,rad},c)[1]/rad,(1-.4)/(4-.4));
    c.end={};validate(c);
    near(aim_rate({rad,rad},c)[1]/rad,1);
    c.mode=AimMode::PerAxis;c.deadzone={};c.sensitivity={2,.5};
    c.common.acceleration_min_rad_s=0;c.common.acceleration_max_rad_s=10*rad;
    c.common.acceleration_max_multiplier=3;
    const auto accelerated=aim_rate({3*rad,4*rad},c);
    near(accelerated[0]/rad,12);near(accelerated[1]/rad,4);
    for(double bad:{-1.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}){
        auto invalid=c;invalid.sensitivity[0]=bad;
        try{validate(invalid);}catch(const std::invalid_argument&){continue;}
        throw std::runtime_error("invalid aim sensitivity accepted");
    }
    c.mode=AimMode::Elliptical;c.end[1]=rad;
    try{validate(c);}catch(const std::invalid_argument&){return;}
    throw std::runtime_error("mixed elliptical reduction accepted");
}
void test_ellipse_boundary() {
    using namespace mapper::core::gyro_motion;
    constexpr double rad=std::numbers::pi/180;
    AimShaping c;c.mode=AimMode::Elliptical;
    for(auto d: {std::array{.2,.6},std::array{0.,.6},std::array{.2,0.},std::array{0.,0.}}){
        c.deadzone={d[0]*rad,d[1]*rad};
        for(double enabled:{0.,1.}){
            c.end={enabled*rad,2*enabled*rad};validate(c);
            for(double sign:{-1.,1.})for(double other:{-1.,1.}){
                for(auto input:{std::array{.2,.2},std::array{.15,.15},std::array{d[0],0.},std::array{0.,d[1]}}){
                    const double h=input[0]*sign,v=input[1]*other,s=std::hypot(h,v);
                    if(s==0)continue;
                    const double radius=h==0?d[1]:v==0?d[0]:(d[0]==0 || d[1]==0)?0:
                        s/std::hypot(h/d[0],v/d[1]);
                    const double outer=s/std::hypot(h,v/2);
                    const double m=s<=radius?0:enabled?std::clamp((s-radius)/(outer-radius),0.,1.):1.;
                    auto out=aim_rate({h*rad,v*rad},c);
                    near(out[0]/rad,h*m);near(out[1]/rad,v*m);
                }
            }
        }
    }
    // (3/5,8/10) is exactly on the ellipse in normalized coordinates.
    c.deadzone={5.,10.};
    for(double end:{0.,2.}){
        c.end={5*end,10*end};
        const auto edge=aim_rate({3.,8.},c);
        near(edge[0],0);near(edge[1],0);
        const auto outside=aim_rate({3.0001,8.},c);
        if(!(outside[0]>0 && outside[1]>0))throw std::runtime_error("ellipse exterior rejected");
    }
    for(double small:{0.,1e-310,1e-300,1e-200,1e-15}){
        c.deadzone={small,.6*rad};c.end={};
        const auto out=aim_rate({.2*rad,.2*rad},c);
        near(out[0]/rad,.2);near(out[1]/rad,.2);
        near(aim_rate({0,.5*rad},c)[1],0);
        const double r=directional_radius({.6,.8},c.deadzone);
        if(small>0)near(r/small,1/.6);else near(r,0);
    }
    for(unsigned i:{0U,1U}){
        c.deadzone={};c.end={};c.end[i]=rad;
        try{validate(c);}catch(const std::invalid_argument&){continue;}
        throw std::runtime_error("accepted one-sided elliptical reduction");
    }
}
int main(){
    test_ellipse_boundary();
    test_plateau_smoothing();
    test_aim_shaping();
    test_shaping();
    for(double pitch:{0.,30.,45.,80.,90.})for(double bank:{0.,45.,90.}){
        double p=pitch*std::numbers::pi/180,r=bank*std::numbers::pi/180;
        auto q=exp_rotation({p,0,0})*exp_rotation({0,0,r});
        for(double dt:{0.000125,0.001,0.008})for(Vec3 rate:{Vec3{},Vec3{3,0,0},Vec3{0,1,0},Vec3{0,0,8},Vec3{1e-5,2,-3}}){
            auto b=space_aim(RayStrategy::LocalPitch,q,rate*dt);
            auto c=space_aim(RayStrategy::UsbLatitude,q,rate*dt);
            near(b.horizontal,-dt*(rate.y*std::cos(r)*std::cos(p)-rate.z*std::sin(p)));
            near(b.horizontal,c.horizontal);near(b.vertical,rate.x*dt);
            near(c.vertical,gravity_ray_aim(q,rate*dt).vertical);
            const auto direct_space=axis_space_aim(q,rate*dt);
            const auto direct_ray=axis_ray_aim(q,rate*dt);
            near(b.horizontal,direct_space.horizontal);near(b.vertical,direct_space.vertical);
            near(c.horizontal,direct_ray.horizontal);near(c.vertical,direct_ray.vertical);
            // Legacy callers of this compatibility function retain its old
            // AxisRay fallback; the production Legacy path is separate.
            const auto legacy=space_aim(RayStrategy::Legacy,q,rate*dt);
            near(legacy.horizontal,c.horizontal);near(legacy.vertical,c.vertical);
        }
    }
}
