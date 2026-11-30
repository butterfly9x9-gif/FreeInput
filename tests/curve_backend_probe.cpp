#include "config/profile_document.h"
#include <iostream>
#include <iomanip>
#include <numbers>
#include "axis_backend_probe.h"

// Verification-only executable. Loads the real compiled document and evaluates
// the same processing functions called by analog_mapping and both gyro pipelines.
int main(int argc,char** argv){
 try{
  if(argc!=2&&argc!=3)throw std::runtime_error("Pass a compiled profile");
  const auto doc=mapper::config::ProfileDocument::load(argv[1]);
  if(argc==3&&std::string(argv[2])=="--axes"){probe_axes(doc);return 0;}
  const auto& p=doc.plan().configuration();
  std::cout<<std::setprecision(17);
  unsigned curves=0;
  const auto gyro=[&](const mapper::core::gyro_motion::AimShaping& a){
   ++curves;
   for(int i=0;i<=400;++i){const double x=i/400.,v=(20+180*x)*std::numbers::pi/180;
    const auto out=mapper::core::gyro_motion::aim_rate({v,0},a);
    std::cout<<"gyro,"<<x<<','<<mapper::core::gyro_motion::acceleration_gain(v,a.common)<<','<<out[0]/v<<'\n';
   }
  };
  for(const auto& b:p.bindings){
   if(b.stick_processing){++curves;const auto& c=b.stick_processing->shape;
    for(int i=0;i<=400;++i){const double x=i/400.;
     std::cout<<"stick,"<<x<<','<<mapper::core::stick_processing::interpolate(c,x)<<','<<mapper::core::stick_processing::apply(c,{x,0})[0]<<'\n';
    }
   }
   if(b.gyro&&b.gyro->aim_shaping)gyro(*b.gyro->aim_shaping);
  }
  for(const auto& q:p.quaternion_motions)if(q.aim_shaping)gyro(*q.aim_shaping);
  if(!curves)throw std::runtime_error("No executable curves in compiled profile");
  return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
