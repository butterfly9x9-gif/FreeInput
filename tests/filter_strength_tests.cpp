#include "config/json.h"
#include "core/gyro/filter/engine.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
using namespace mapper;
using namespace core::gyro_filter;
using J=config::json::Value;
const J& at(const J& j,const char* key){return std::get<J::Object>(j.data).at(key);}
J load(const char* path){std::ifstream f(path);if(!f)throw std::runtime_error("missing table");return config::json::parse(std::string(std::istreambuf_iterator<char>(f),{}));}
void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
Config parameters(const J& row,const std::string& mode,unsigned version){
 Config c;c.parameter_version=version;c.mode=mode=="wdp"?Mode::Wdp:mode=="peak"?Mode::Peak:Mode::Combined;c.peak_stop=mode!="wdp";
 for(const auto& [k,v]:std::get<J::Object>(row.data)){
  auto x=std::stod(std::get<config::json::Number>(v.data).text);
  if(k=="observation_window")c.observation_window=x/1000;
  else if(k=="reference_speed")c.reference_speed=x*std::numbers::pi/180;
  else if(k=="event_window")c.event_window=x/1000;
  else if(k=="reverse_time")c.reverse_time=x/1000;
  else if(k=="minimum_angle")c.minimum_angle=x*std::numbers::pi/180;
  else if(k=="base_tau")c.base_tau=x/1000;
  else if(k=="mix_low")c.mix_low=x;
  else if(k=="mix_high")c.mix_high=x;
  else if(k=="rise_tau")c.rise_tau=x/1000;
  else if(k=="strength_limit")c.strength_limit=x;
  else if(k=="peak_tau")c.peak_tau=x/1000;
  else if(k=="brake_history")c.brake_history=x/1000;
  else if(k=="confirm")c.confirm=x/1000;
  else if(k=="peak_min")c.peak_min=x*std::numbers::pi/180;
  else if(k=="peak_limit")c.peak_limit=x;
  else if(k=="correction_limit")c.correction_limit=x;
  else throw std::runtime_error("unknown strength parameter");
 }
 c.validate();return c;
}

int extension(const J& table) {
 const auto& modes=at(at(table,"families"),"joint");
 int regressions=0;
 std::cout<<"mode,scene,hz,level,error_rms,output_roughness\n";
 for(const char* mode:{"wdp","peak"}) {
  const auto& rows=std::get<J::Array>(at(modes,mode).data);
  for(int scene=0;scene<5;++scene)for(int hz:{125,200,1000}) {
   double prior_error=1e30,prior_roughness=1e30;
   for(int level:{60,70,80,90,100}) {
    auto c=parameters(rows[level],mode,6);auto engine=std::make_unique<Engine>();
    double error=0,roughness=0;Vec2 previous{};bool previous_measured=false;
    for(int i=0;i<2*hz;++i){double t=double(i)/hz;
     Vec2 desired{},x{};
     if(scene==0)x={.1*std::sin(t*2*std::numbers::pi*10),0};
     if(scene==1){desired={1,0};x=desired+Vec2{.08*std::sin(t*2*std::numbers::pi*10),.1*std::sin(t*2*std::numbers::pi*13)};}
     if(scene==2)x={.1*std::sin(t*2*std::numbers::pi*7)+.03*std::sin(t*2*std::numbers::pi*23),.1*std::sin(t*2*std::numbers::pi*11)};
     if(scene==3){double phase=std::fmod(t,.5);double v=phase<.1?5.:phase<.15?5.*(.15-phase)/.05:.05*std::exp(-(phase-.15)*20);x={v,0};desired=phase<.15?x:Vec2{};}
     if(scene==4){desired={.3,0};x=desired;}
     auto y=engine->process(x,1./hz,c);check(finite(y),"extension produced nonfinite output");
     // Peak is evaluated on the unwanted post-stop tail, not on the
     // intentionally attenuated deceleration before the stop.
     const bool measured=i>hz && (std::string(mode)!="peak" || scene!=3 || std::fmod(t,.5)>=.15);
     if(measured){error+=dot(y-desired,y-desired);if(previous_measured)roughness+=dot(y-previous,y-previous);}
     previous=y;previous_measured=measured;
    }
    error=std::sqrt(error/hz);roughness=std::sqrt(roughness/hz);
    std::cout<<mode<<','<<scene<<','<<hz<<','<<level<<','<<error<<','<<roughness<<'\n';
    if(error>prior_error*1.01+1e-8 || roughness>prior_roughness*1.01+1e-8)++regressions;
    prior_error=error;prior_roughness=roughness;
   }
  }
 }
 std::cerr<<"extension_regressions="<<regressions<<'\n';
 return regressions?1:0;
}
int main(int argc,char** argv)try{
 if(argc==3 && std::string(argv[2])=="--extension")return extension(load(argv[1]));
 check(argc==3,"expected v2 and v1 tables");const auto next=load(argv[1]),old=load(argv[2]);
 size_t groups=0,samples=0;auto started=std::chrono::steady_clock::now();
 std::cout<<"family,mode,level,hz,retained_energy,correction_energy\n";
 for(const auto& [family,modes]:std::get<J::Object>(at(next,"families").data))
 for(const auto& [mode,rows]:std::get<J::Object>(modes.data)){
  const auto& values=std::get<J::Array>(rows.data);
  check(values.size()==101,"incomplete strength scale");
  for(const auto& row:values){parameters(row,mode,5);++groups;}
  const auto& prior=std::get<J::Array>(at(at(at(old,"families"),family.c_str()),mode.c_str()).data);
  for(int level:{0,3,20,40,60,80,100})for(int hz:{1000,4000,8000}){
   auto c=parameters(values[level],mode,5);auto legacy=parameters(prior[std::min(level*5,100)],mode,4);
   auto engine=std::make_unique<Engine>(),reference=std::make_unique<Engine>();
   double input=0,output=0,correction=0;
   for(int i=0;i<hz;++i){double t=double(i)/hz,dt=1./hz;
    // Constant travel -> braking -> small oscillatory aim -> complete release.
    const double travel=t<.2?3: t<.23?.15: t<.35?.15*(.35-t)/.12:0;
    Vec2 x=t>.85?Vec2{}:t<.35?Vec2{travel,0}:Vec2{.12*std::sin(240*t),.08*std::sin(190*t)};
    auto y=engine->process(x,dt,c);++samples;
    check(finite(y)&&norm(y)<=norm(x)+1e-12&&dot(x,y)>=-1e-12,"finite/no amplification/no reversal");
    check(norm(y-x)<=c.correction_limit*norm(x)+1e-12,"correction cap");
    if(x==Vec2{})check(y==Vec2{},"zero-input tail");
    if(level<=20)check(y==reference->process(x,dt,legacy),"v1 preservation/new20 old100 anchor");
    check(engine->diagnostic.reset!=Reset::Capacity,"bounded history overflow");
    input+=dot(x,x)*dt;output+=dot(y,y)*dt;correction+=dot(y-x,y-x)*dt;
   }
   std::cout<<family<<','<<mode<<','<<level<<','<<hz<<','<<output/input<<','<<correction/input<<'\n';
  }
 }
 std::cerr<<"validated_groups="<<groups<<" samples="<<samples<<" elapsed_ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count()<<'\n';
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
