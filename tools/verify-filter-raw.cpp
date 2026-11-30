#include "config/profile_document.h"
#include <iostream>
#include <cmath>
#include <stdexcept>
int main(int argc,char** argv) try {
 if(argc!=3)throw std::runtime_error("expected previous and final session Profiles");
 const auto previous=mapper::config::ProfileDocument::load(argv[1]);
 const auto last=mapper::config::ProfileDocument::load(argv[2]);
 const auto& before=previous.plan().configuration().quaternion_motions.at(0).filter;
 const auto& current=last.plan().configuration().quaternion_motions.at(0);
 namespace gf=mapper::core::gyro_filter;
 if(current.filter.mode!=gf::Mode::Raw)throw std::runtime_error("final compiled mode is not Raw");
 gf::Engine engine;
 for(int i=0;i<20000;++i)engine.process({std::sin(i*.13),std::cos(i*.17)},.001,before);
 for(int i=0;i<100000;++i){gf::Vec2 v{std::sin(i*.071)*(i%100)*.01,std::cos(i*.113)*.002};
  const auto out=engine.process(v,.001,current.filter);
  if(v.x!=out.x||v.y!=out.y)throw std::runtime_error("Raw changed input after active filter history");}
 std::cout<<"compiled_mode=raw previous_mode="<<int(before.mode)<<" raw_exact_identity_samples=100000 history_warmup_samples=20000 peak_stop="<<current.filter.peak_stop<<"\n";
 if(current.aim_shaping){const auto& s=*current.aim_shaping;const double rad=std::acos(-1)/180;
  for(auto v:{std::array<double,2>{.1,0},std::array<double,2>{.5,0},std::array<double,2>{0,1}}){auto out=mapper::core::gyro_motion::aim_rate({v[0]*rad,v[1]*rad},s);
   std::cout<<"post_raw_shape in_deg_s="<<v[0]<<","<<v[1]<<" out_deg_s="<<out[0]/rad<<","<<out[1]/rad<<"\n";}}
 return 0;
}catch(const std::exception& e){std::cerr<<e.what();return 1;}
