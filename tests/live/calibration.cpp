#include "fakes.h"
#include "config/orbit/physical.h"

using namespace test;
namespace orbit=mapper::config::orbit;
using core::geometry::rad;
using core::gyro_calibration::StationaryBias;

static void windows(){
    // Variance and a stable gravity vector cannot rule out constant yaw.
    for(double speed:{-.2,.2,.45,.65,1.,4.,9.}){
        StationaryBias zero;
        for(int i=0;i<=1200;++i)zero.sample({0,speed*rad,0},{0,9.81,0},i*10*ms,1,i*10*ms);
        VERIFY(!zero.status().offset);
    }
    StationaryBias zero;
    Time now=0;
    auto step=[&](double turn,double tilt=0.,bool duplicate=false){
        now+=10*ms;
        zero.sample({turn*rad,0,0},{0,9.81,tilt},duplicate?1:now,1,now);
    };
    for(int i=0;i<1200;++i)step(i<500?.35:-.35);
    VERIFY(!zero.status().offset);
    zero.disconnect();
    for(int i=0;i<1200;++i)step(.1,i*.00017); // tilt by one degree in ten seconds
    VERIFY(!zero.status().offset);
    zero.disconnect();
    for(int i=0;i<600;++i)step(.08);
    now+=300*ms;
    for(int i=0;i<600;++i)step(.08);
    VERIFY(!zero.status().offset);
    for(int i=0;i<500;++i)step(.08);
    VERIFY(zero.status().offset&&std::abs((*zero.status().offset)[0]-.08)<1e-6);
    auto offset=zero.status().offset;
    zero.begin(now);
    for(int i=0;i<510;++i)step(1,0,true);
    VERIFY(zero.status().phase==Calibration::Failed&&zero.status().offset==offset);
    zero.begin(now);
    for(int i=0;i<=310;++i)step(i%2?3:-3);
    VERIFY(zero.status().phase==Calibration::Failed&&zero.status().offset==offset);
    zero.begin(now);step(12.);
    VERIFY(zero.status().phase==Calibration::Failed&&zero.status().offset==offset);
    zero.disconnect();
    VERIFY(!zero.status().offset);
    zero.begin(now);step(10);
    for(int i=0;i<200;++i)step(.05);
    VERIFY(zero.status().phase==Calibration::Failed);
    for(int i=0;i<1100;++i)step(.05);
    VERIFY(zero.status().phase==Calibration::Ready);
}

static void mixed(){
    auto layout=orbit::describe({"pad","ps5-wired-dualsense-edge",1356,3570,17,6,1,2,true,true});
    Host h;
    h.device={"pad",layout.signature,false,17,6,1};
    int keys[17]{},axes[6]{0,0,0,0,-32768,-32768},hats[1]{};
    double speed=.08;
    Time received=0;
    h.measurement=[&](Frame& f){
        f.received=received?received:h.t;
        f.data.motion=true;f.data.keys=keys;f.data.axes=axes;f.data.hats=hats;
        f.data.gyro={0,speed*rad,0};f.data.accel={0,9.81,0};
    };
    auto compile=[&](bool adjusted=false){
        std::string doc=R"({"names":["aim","button","stick"],"profile":0,"profiles":[{
            "bindings":{"0":{"in":["陀螺仪"],"out":["DSE / RS"]},"1":{"in":["A"],"out":["键盘 / Q"]},"2":{"in":["LS"],"out":["DSE / LS"]}},
            "params":{"0|in|陀螺仪":{"motion":{"mode":"简单","bias":[0,4,0]}}}}]})";
        if(adjusted)doc.replace(doc.find("\"bias\""),6,R"("horizontalSign18":"反向","bias")");
        auto review=orbit::inspect(doc,&layout);
        VERIFY(review.compilation.rejected.empty());
        auto plan=core::execution::lower(review.compilation.graph);
        VERIFY(plan.names.actions.size()==3&&plan.sampling().processed);
        return plan;
    };
    auto link=std::make_shared<ConnectionCalibration>();
    link->attach(h.device,h.t);
    for(int i=0;i<=1050;++i){
        h.t+=10*ms;
        link->zero.sample({0,speed*rad,0},{0,9.81,0},h.t,1,h.t);
    }
    Pump pump(compile(),h.device,h,h,h,h);
    VERIFY(pump.use_calibration(link));
    Pump second(compile(),h.device,h,h,h,h);
    VERIFY(!second.use_calibration(link));
    pump.start(allowed);
    auto ticks=[&](int count){for(int i=0;i<count;++i)h.tick(pump,0,10);};
    auto bias=[&](){return pump.status().sensors.offset.value()[1];};
    VERIFY(std::abs(bias()-.08)<1e-6);
    h.paused=true;ticks(1);
    auto sent=h.reports.size();
    speed=4;
    VERIFY(pump.recalibrate());
    ticks(100);
    VERIFY(pump.retune(compile(true)));
    ticks(100);
    VERIFY(h.reports.size()==sent&&h.desktop_log.empty());
    VERIFY(pump.status().sensors.calibration==Calibration::Collecting);
    VERIFY(std::abs(bias()-.08)<1e-6);
    keys[0]=1;axes[0]=22000;
    received=h.t-ms;
    h.paused=false;ticks(1);
    VERIFY(h.desktop_log.empty()&&h.reports.size()==sent);
    received=0;ticks(105);
    VERIFY(pump.status().state==State::Active);
    VERIFY(pump.status().sensors.calibration==Calibration::Ready&&std::abs(bias()-4)<1e-6);
    VERIFY(h.desktop_log.size()==1&&h.desktop_log.back().down);
    VERIFY(h.reports.size()>sent);
    speed=44;
    ticks(2);
    bool reversed=false;
    for(const auto& f:h.reports.back().second.fields)
        if(f.page==1&&f.usage==50&&f.kind==2)reversed=f.normalized<.49;
    VERIFY(reversed);
    h.read_state=Read::Lost;ticks(1);
    VERIFY(pump.status().state==State::Waiting&&!link->zero.status().offset);
    VERIFY(!h.desktop_log.back().down);
    h.read_state=Read::Sample;keys[0]=0;speed=.06;
    h.tick(pump,0,1001);
    VERIFY(!pump.status().sensors.has_bias);
    ticks(1010);
    VERIFY(std::abs(bias()-.06)<1e-6);
    VERIFY(pump.stop());h.clean();
    VERIFY(link->zero.status().offset);
}
int main(){windows();mixed();}
