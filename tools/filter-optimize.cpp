#include "filter-labeled-trajectories.h"
#include "core/gyro/motion_shaping.h"
#include <fstream>
#include <sstream>
#include <iostream>
#include <iomanip>
#include <memory>
#include <vector>
#include <map>
using namespace mapper::core;
using namespace gyro_filter;
// Each row is a complete shared WDP/Stop group, never mutable global state.
static constexpr double Config::* fields[]={&Config::observation_window,&Config::reference_speed,&Config::event_window,&Config::reverse_time,&Config::minimum_angle,&Config::base_tau,&Config::mix_low,&Config::mix_high,&Config::rise_tau,&Config::strength_limit,&Config::correction_limit,&Config::max_gap,&Config::peak_tau,&Config::brake_history,&Config::confirm,&Config::peak_min,&Config::peak_limit,&Config::stop_peak_multiplier,&Config::stop_tail_low,&Config::stop_tail_high,&Config::stop_brake_low,&Config::stop_brake_high,&Config::stop_direction_cos};
int main(int argc,char**argv)try{
 if(argc!=4 && argc!=5)throw std::runtime_error("usage: mapper_filter_optimize candidates.csv output.csv screen|full|legacy");
 std::ifstream in(argv[1]);std::ofstream out(argv[2]);if(!in||!out)throw std::runtime_error("cannot open experiment files");
 const std::string stage=argv[3];if(stage!="screen"&&stage!="full"&&stage!="legacy"&&stage!="trace")throw std::runtime_error("invalid stage");
 struct Sample {std::string source,sequence;double timestamp,dt;Vec2 rate;};std::vector<Sample> samples;
 auto split=[](const std::string& line){std::vector<std::string> v;std::istringstream r(line);std::string c;while(std::getline(r,c,','))v.push_back(c);return v;};
 if(stage=="trace"){
  if(argc!=5)throw std::runtime_error("trace requires an existing Raw AimRate replay CSV");
  std::ifstream trace(argv[4]);std::string l;if(!std::getline(trace,l))throw std::runtime_error("empty trace");
  auto header=split(l);std::map<std::string,size_t> columns;for(size_t i=0;i<header.size();++i)columns[header[i]]=i;
  while(std::getline(trace,l)){auto values=split(l);auto get=[&](const char* k){return values.at(columns.at(k));};
   samples.push_back({get("source"),get("sequence"),std::stod(get("timestamp_ns")),std::stod(get("dt_s")),{std::stod(get("h")),std::stod(get("v"))}});
  }
 }
 std::string line;std::getline(in,line);
 if(stage=="trace")out<<"candidate,mode,source,sequence,timestamp_ns,dt_s,h,v,out_h,out_v,px,pr,cx,cr,sx,sr,g,stop,limited,reset\n";
 else
 out<<std::setprecision(17)<<"candidate,mode,scene,hz,variant,intent_energy,noise_energy,error_energy,active_loss_rad_s,angle_error,min20,retain1,retain5,retain10,retain20,max_direction_deg,max_abs_error,shaped_error,tail,cap,noamp,stop_time,rate_error,filter_rate_error,raw_rate_error,target_angle_error,raw_target_angle_error\n";
 while(std::getline(in,line)){
  std::istringstream row(line);std::string id,cell;std::getline(row,id,',');Config base;base.parameter_version=stage=="legacy"?3:4;
  for(auto field:fields){if(!std::getline(row,cell,','))throw std::runtime_error("missing candidate value");size_t used=0;const auto value=std::stod(cell,&used);if(used!=cell.size())throw std::runtime_error("invalid candidate value");base.*field=value;}
  if(std::getline(row,cell,','))throw std::runtime_error("extra candidate value");
  if(stage=="trace"){
   for(int mode=2;mode<=4;++mode){auto cfg=base;cfg.mode=static_cast<Mode>(mode);cfg.peak_stop=mode!=2;cfg.validate();
    std::map<std::string,std::unique_ptr<Engine>> streams;std::map<std::string,double> last;
    for(const auto& q:samples){auto& engine=streams[q.source];if(!engine)engine=std::make_unique<Engine>();
     if(last.contains(q.source)&&q.timestamp<=last[q.source])engine->reset();last[q.source]=q.timestamp;
     const auto y=engine->process(q.rate,q.dt,cfg);const auto& d=engine->diagnostic;
     out<<std::setprecision(17)<<id<<','<<mode<<','<<q.source<<','<<q.sequence<<','<<q.timestamp<<','<<q.dt<<','<<q.rate.x<<','<<q.rate.y<<','<<y.x<<','<<y.y<<','<<d.px<<','<<d.pr<<','<<d.cx<<','<<d.cr<<','<<d.sx<<','<<d.sr<<','<<d.mix<<','<<d.stop<<','<<d.limited<<','<<int(d.reset)<<'\n';
    }
   }
   continue;
  }
  for(int mode=2;mode<=4;++mode)for(int scene=0;scene<35;++scene){
   std::vector<Vec2> reference,reference_input;
   for(int hz: stage=="screen"?std::vector<int>{1000}:std::vector<int>{8000,4000,1000})for(int variant=0;variant<(stage=="screen"?1:3);++variant){
    Config cfg=base;cfg.mode=static_cast<Mode>(mode);cfg.peak_stop=mode!=2;cfg.validate();auto engine=std::make_unique<Engine>();
    double t=0,ie=0,ne=0,ee=0,loss=0,angle=0,min20=1,dir=0,abs_error=0,shaped=0,tail=0,stop=0,rate=0,filter_rate=0,raw_rate=0,next=.001;
    double responses[]={1,1,1,1};bool recorded[4]{};double offsets[]={.001,.005,.010,.020};unsigned cap=0,amp=0,n=0;size_t grid=0;
    Vec2 target_error{},raw_target_error{};
    const double onset=scene==17?.46:.5;
    while(t<1){double dt=(n==0&&variant==1?.63:variant==2?(n%3==0?.8:1.1):1.)/hz;dt=std::min(dt,1-t);t+=dt;++n;
     auto sig=mapper::filter_experiments::signal(scene,t);
     // Dedicated high-speed Stop evidence: paired intentional/noisy decelerations.
     if(scene>=31){const auto brake=smoothstep(.5,.52,t);const double speed=6*(1-brake)+.08*brake;
      sig={{speed,0},{}};
      if(scene==32)sig.noise={.18*std::sin(90*t)*brake,.12*std::sin(73*t)*brake};
      if(scene==33)sig={{t<.5?6.:0,0},{}};
      if(scene==34)sig={{6*(1-brake)+.02*brake,0},{}};
     }
     const auto x=sig.intent+sig.noise,y=engine->process(x,dt,cfg);const double nx=norm(x),ny=norm(y),ni=norm(sig.intent);
     if(!finite(y)||ny>nx+1e-12||dot(x,y)<-1e-12||norm(y-x)>cfg.correction_limit*nx+1e-12)throw std::runtime_error("safety failed "+id);
     if(nx==0 && y!=Vec2{})throw std::runtime_error("zero tail "+id);
     target_error=target_error+(y-sig.intent)*dt;raw_target_error=raw_target_error+(x-sig.intent)*dt;
     ie+=dot(sig.intent,sig.intent)*dt;ne+=dot(sig.noise,sig.noise)*dt;ee+=dot(y-sig.intent,y-sig.intent)*dt;
     if(ni>0){loss=std::max(loss,std::max(0.,dot(x-y,sig.intent)/ni));angle+=std::abs(dot(y-x,sig.intent)/ni)*dt;}
     const double ratio=nx>0?ny/nx:1;
     if(t>=onset&&t<=onset+.02+1e-12)min20=std::min(min20,ratio);
     for(int k=0;k<4;++k)if(!recorded[k]&&t>=onset+offsets[k]-1e-12){responses[k]=ratio;recorded[k]=true;}
     if(nx>0&&ny>0)dir=std::max(dir,std::abs(std::atan2(x.x*y.y-x.y*y.x,dot(x,y)))*180/std::numbers::pi);
     abs_error=std::max(abs_error,norm(y-x));
     for(auto m:{gyro_motion::AimMode::Circular,gyro_motion::AimMode::Elliptical,gyro_motion::AimMode::PerAxis}){
      gyro_motion::AimShaping c;c.mode=m;c.sensitivity={1.6,.8};c.common.deadzone_rad_s=.2*std::numbers::pi/180;c.common.reduction_end_rad_s=2.35*std::numbers::pi/180;c.common.acceleration_max_multiplier=2;c.deadzone={.003,.006};c.end={.02,.04};
      const auto a=gyro_motion::aim_rate({x.x,x.y},c),b=gyro_motion::aim_rate({y.x,y.y},c);shaped+=std::hypot(a[0]-b[0],a[1]-b[1])*dt/3;
     }
     if(nx==0)tail+=ny*dt;cap+=engine->diagnostic.correction_limited;amp+=engine->diagnostic.amplification_limited;if(engine->diagnostic.stop>0)stop+=dt;
     while(t+1e-12>=next){if(hz==8000&&variant==0){reference.push_back(y);reference_input.push_back(x);}else if(grid<reference.size()){rate=std::max(rate,norm(y-reference[grid]));filter_rate=std::max(filter_rate,norm((y-x)-(reference[grid]-reference_input[grid])));raw_rate=std::max(raw_rate,norm(x-reference_input[grid]));}++grid;next+=.001;}
    }
    out<<id<<','<<mode<<','<<scene<<','<<hz<<','<<variant<<','<<ie<<','<<ne<<','<<ee<<','<<loss<<','<<angle<<','<<min20;
    for(auto r:responses)out<<','<<r;
    out<<','<<dir<<','<<abs_error<<','<<shaped<<','<<tail<<','<<cap<<','<<amp<<','<<stop<<','<<rate<<','<<filter_rate<<','<<raw_rate<<','<<norm(target_error)<<','<<norm(raw_target_error)<<'\n';
   }
  }
  out.flush();std::cerr<<"completed "<<id<<'\n';
 }
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
