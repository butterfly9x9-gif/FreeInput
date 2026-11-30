#include "core/gyro/filter/engine.h"
#include "core/gyro/motion_shaping.h"
#include "core/gyro/target_mapping.h"
#include <iostream>
#include <iomanip>
#include <memory>
#include <vector>
#include <map>
#include <tuple>
#include <string>
using namespace mapper::core;
using namespace gyro_filter;
void require(bool v,const char* why){if(!v)throw std::runtime_error(why);}
#include "../tools/filter-labeled-trajectories.h"
using mapper::filter_experiments::signal;
int main(int argc,char** argv)try{
 const unsigned version=argc>1?std::stoul(argv[1]):1;
 const int scenes=argc>2?(std::string(argv[2])=="freeze"?31:27):22;
 std::map<std::tuple<int,int,int>,std::vector<Vec2>> curves;
 std::cout<<std::setprecision(12)<<"scene,hz,phase,jitter,mode,energy_ratio,correction_rad,min20,retain1,retain5,retain10,retain20,max_error20,angle_error20,max_direction_deg,tail,cap,noamp,zero,events_x,events_r,mouse_angle_error,stick_max_error,output_maxdiff_8k,output_integral_diff_8k,active_angle_retention20\n";
 for(int scene=0;scene<scenes;++scene)for(int hz:{8000,4000,1000})for(int variant=0;variant<3;++variant)for(int mode=0;mode<4;++mode){
  Config c;c.parameter_version=version;c.mode=mode==0?Mode::Raw:mode==1?Mode::Observe:Mode::Wdp;c.peak_w=mode==3;
  auto engine=std::make_unique<Engine>();double t=0,energy=0,rawEnergy=0,correction=0,tail=0,min20=1,err20=0,ang20=0,dir=0;
  double response[4]={1,1,1,1};bool recorded[4]{};double at[]={.001,.005,.010,.020};unsigned cap=0,amp=0,zero=0;
  double projectedIn=0,projectedOut=0;double shapedError=0,stickError=0;int n=0;double nextGrid=.001;std::vector<Vec2> curve;const double onset=scene==17?.46:.5;
  while(t<1){double dt=(n==0?(variant==1?.63:1):variant==2?(n%3==0?.8:1.1):1)/hz;dt=std::min(dt,1-t);t+=dt;++n;
   const auto sig=signal(scene,t);const auto x=sig.intent+sig.noise,y=engine->process(x,dt,c);
   while(t+1e-12>=nextGrid){curve.push_back(y);nextGrid+=.001;}
   if(mode<2)require(y==x,"Raw/Observe exact equality");
   require(finite(y)&&norm(y)<=norm(x)+1e-12&&dot(x,y)>=-1e-12&&norm(y-x)<=.3*norm(x)+1e-12,"safety");
   if(norm(x)==0){require(y==Vec2{},"zero tail");tail+=norm(y)*dt;}
   rawEnergy+=dot(sig.noise,sig.noise)*dt;energy+=dot(y-sig.intent,y-sig.intent)*dt;correction+=norm(y-x)*dt;
   const double ratio=norm(x)>1e-12?norm(y)/norm(x):1;
   if(t>=onset&&t<=onset+.020+1e-12){if(norm(sig.intent)>1e-12){const auto u=sig.intent*(1/norm(sig.intent));projectedIn+=dot(x,u)*dt;projectedOut+=dot(y,u)*dt;}min20=std::min(min20,ratio);err20=std::max(err20,norm(y-x));ang20+=norm(y-x)*dt;}
   for(int j=0;j<4;++j)if(!recorded[j]&&t>=onset+at[j]-1e-12){response[j]=ratio;recorded[j]=true;}
   if(norm(x)>1e-12&&norm(y)>1e-12)dir=std::max(dir,std::abs(std::atan2(x.x*y.y-x.y*y.x,dot(x,y)))*180/std::numbers::pi);
   cap+=engine->diagnostic.correction_limited;amp+=engine->diagnostic.amplification_limited;zero+=engine->diagnostic.zero_guard;
   for(auto shape:{gyro_motion::AimMode::Circular,gyro_motion::AimMode::Elliptical,gyro_motion::AimMode::PerAxis}){
    gyro_motion::AimShaping cfg;cfg.mode=shape;cfg.sensitivity={1.6,.8};cfg.common.deadzone_rad_s=.2*std::numbers::pi/180;
    cfg.common.reduction_end_rad_s=2.35*std::numbers::pi/180;cfg.deadzone={.003,.006};cfg.end={.02,.04};
    cfg.common.acceleration_max_multiplier=2;
    auto a=gyro_motion::aim_rate({x.x,x.y},cfg),b=gyro_motion::aim_rate({y.x,y.y},cfg);
    auto sa=gyro_motion::stick(a,{}),sb=gyro_motion::stick(b,{});
    shapedError+=std::hypot(a[0]-b[0],a[1]-b[1])*dt/3;
    stickError=std::max(stickError,std::hypot(double(sa[0]-sb[0]),double(sa[1]-sb[1])));
   }
  }
  double rateDiff=0,integralDiff=0;
  const auto key=std::make_tuple(scene,variant,mode);
  if(hz==8000)curves[key]=curve;
  else{const auto& reference=curves.at(key);require(reference.size()==curve.size(),"common output grid");
    for(size_t i=0;i<curve.size();++i){const double d=norm(curve[i]-reference[i]);rateDiff=std::max(rateDiff,d);integralDiff+=d*.001;}}
  if(scene>=1&&scene<=5)require(correction<1e-12,"unidirectional or single reversal suppressed");
  std::cout<<scene<<','<<hz<<','<<(variant==1?.37:0)<<','<<(variant==2)<<','<<mode<<','<<(rawEnergy?energy/rawEnergy:0)<<','<<correction<<','<<min20;
  for(double v:response)std::cout<<','<<v;
  std::cout<<','<<err20<<','<<ang20<<','<<dir<<','<<tail<<','<<cap<<','<<amp<<','<<zero<<','<<engine->diagnostic.raw_events<<','<<engine->diagnostic.residual_events<<','<<shapedError<<','<<stickError<<','<<rateDiff<<','<<integralDiff<<','<<(std::abs(projectedIn)>1e-12?projectedOut/projectedIn:1)<<'\n';
 }
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
