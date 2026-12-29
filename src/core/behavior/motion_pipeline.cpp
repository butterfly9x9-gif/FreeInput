#include "core/behavior/motion.h"
#include "core/gyro/motion_shaping.h"
#include "core/gyro/quaternion_motion/space_aim.h"

namespace mapper::core::behavior {
double Gain::apply(double speed)const{
    return start+(finish-start)*curve.apply((speed-low)/std::max(.0001,high-low));
}
static void shape(const Stage& s,Triple& v,double dt,gyro_filter::Engine& filter,gyro_filter::Engine* depth=nullptr){
    if(!s.on)return;
    auto norm=[&](){return std::hypot(v[0],v[1],v[2]);};
    double length=norm();
    auto edge=[&](Triple limits){
        if(s.shape!=Shape::Ellipse)return limits[0];
        double sum=0;
        for(int i=0;i<3;i++)sum+=std::pow(v[i]/std::max(.000001,limits[i]),2);
        return sum?length/std::sqrt(sum):0;
    };
    double dead=edge(s.dead),end=edge(s.end);
    for(int i=0;i<3;i++){
        bool axial=s.shape==Shape::Axial;
        auto d=axial?s.dead[i]:dead,e=axial?s.end[i]:end;
        v[i]*=gyro_motion::reduction_gain(axial?std::abs(v[i]):length,d,e>d?e:0);
    }
    if(s.acceleration){
        double gain=s.gains[0].apply(norm());
        for(int i=0;i<3;i++)v[i]*=s.per_axis?s.gains[i].apply(std::abs(v[i])):gain;
    }
    if(s.filter&&dt>0){
        auto result=filter.process({v[0]*rad,v[1]*rad},dt,s.settings);
        v[0]=result.x/rad;v[1]=result.y/rad;
        // Engine is planar. Z has its own history, never injected into XY.
        if(depth)v[2]=depth->process({v[2]*rad,0},dt,s.settings).x/rad;
    }
}
bool MotionPipeline::Gate::open(const Motion& c,const Observation& f){
    if(c.members.empty())return true;
    auto test=[&](const Source& src){return src.engaged(f);};
    const bool held=c.any?std::ranges::any_of(c.members,test):std::ranges::all_of(c.members,test);
    if(held&&!down)latched=!latched;
    down=held;
    if(c.gate==Motion::Gate::Toggle)return latched;
    return c.gate==Motion::Gate::Pause?!held:held;
}
void MotionPipeline::prepare(const Motion& c,const filters::Factory* factory){
    if(c.mode==Motion::Mode::Raw)return;
    spatial.prepare(c.space.custom,3,factory);
    planar.prepare(c.flat.custom,2,factory);
    if(c.mode==Motion::Mode::Pose)banking.prepare(c.flat.custom,1,factory);
}
void MotionPipeline::reset_measurement(){
    spatial.reset();planar.reset();banking.reset();
    // The activation switch belongs to the connection, not the sensor clock.
    pose={};space.reset();flat.reset();depth.reset();roll.reset();
    enabled=false;
}
MotionSample MotionPipeline::process(const Motion& c,const Observation& f,double dt){
    using Mode=Motion::Mode;
    if(!gate.open(c,f)){
        if(enabled)reset_measurement();
        return {};
    }
    // Gate transitions can be reported between measurements.
    MotionSample result{true,f.motion};
    if(!f.motion)return result;
    if(!enabled)dt=0;
    enabled=true;
    result.seconds=dt;
    for(int i=0;i<3;i++)result.body[i]=f.gyro[i]/rad;
    if(c.mode==Mode::Raw){
        result.spatial=result.body;
        return result;
    }
    auto& rates=result.spatial;
    const auto& bias=f.gyro_bias?*f.gyro_bias:c.bias;
    for(int i=0;i<3;i++)rates[i]=result.body[i]-bias[i];
    if(c.space.on&&c.space.filter&&!depth)depth=std::make_unique<gyro_filter::Engine>();
    shape(c.space,rates,dt,space,depth.get());
    if(c.space.on)spatial.apply(rates,dt,f.accel);
    if(c.mode==Mode::Pose){
        // Body rate, not an aim projection. Roll uses the horizontal response
        // with its own history even if no roll slot is currently subscribed.
        Triple yawPitch{rates[1],rates[0],0},bank{rates[2],0,0};
        shape(c.flat,yawPitch,dt,flat);
        if(c.flat.on){
            if(!roll)roll=std::make_unique<gyro_filter::Engine>();
            shape(c.flat,bank,dt,*roll);
            planar.apply(yawPitch,dt,f.accel);
            banking.apply(bank,dt,f.accel);
        }
        result.shaped={yawPitch[1],yawPitch[0],bank[0]};
        return result;
    }
    Triple xy{};
    if(c.mode==Mode::Simple)xy={rates[c.horizontal],rates[c.vertical],0};
    else if(dt>0){
        using namespace quaternion_motion;
        Vec3 a{f.accel[0],f.accel[1],f.accel[2]},w{rates[0]*rad,rates[1]*rad,rates[2]*rad};
        if(!pose.initialized())pose.initialize(norm(a)>1e-6?a:Vec3{0,9.80665,0});
        const auto start=pose.value();
        pose.update(w,a,dt,2);
        auto p=c.mode==Mode::Space?axis_space_aim(start,w*dt):c.mode==Mode::Ray?axis_ray_aim(start,w*dt):gravity_ray_aim(start,w*dt);
        xy={p.horizontal/dt/rad,p.vertical/dt/rad,0};
    }
    xy[0]*=c.sign.x;xy[1]*=c.sign.y;
    result.projected={xy[0],xy[1]};
    shape(c.flat,xy,dt,flat);
    if(c.flat.on)planar.apply(xy,dt,f.accel);
    result.plane={xy[0],xy[1]};
    return result;
}
}
