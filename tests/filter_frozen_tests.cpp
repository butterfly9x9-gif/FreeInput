#include "core/gyro/filter/engine.h"
#include <memory>
#include <iostream>
using namespace mapper::core::gyro_filter;
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main()try {
 Config c;c.parameter_version=3;c.mode=Mode::Wdp;c.validate();
 auto a=std::make_unique<Engine>(),b=std::make_unique<Engine>();
 Config unused=c;unused.fade=.15;unused.reverse_ratio=.9;unused.reference_cap=2;unused.opposition=.99;
 unused.lobe_age=.001;unused.peak_tau=.9;unused.peak_limit=.14;unused.confirm=.001;unused.brake_history=.099;unused.peak_min=.01;
 for(int hz:{1000,4000,8000}) {
  a->reset();b->reset();double t=0;
  for(int i=0;i<hz*2;++i){t+=1./hz;Vec2 x{.1*std::sin(90*t),.03*std::cos(73*t)};
   check(a->process(x,1./hz,c)==b->process(x,1./hz,unused),"removed parameters still influence v3");
  }
  Reversals p; t=0;for(int i=0;i<hz/100;++i)p.advance({.1,0},1./hz,t+=1./hz,c);
  const auto ref=p.current.angle;p.advance({0,.1},1./hz,t+=1./hz,c);
  check(p.current.angle==ref,"orthogonal sample replaced reference");
  p.advance({-2,0},1./hz,t+=1./hz,c);p.advance({.1,0},1./hz,t+=1./hz,c);
  check(p.confirmed==0,"single high amplitude sample counts");
  p={};t=0;for(int i=0;i<hz;++i)p.advance({1e-7*std::sin(i*90./hz),0},1./hz,t+=1./hz,c);
  check(p.confirmed==0,"sub-resolution oscillation counts");
 }
 // Continuous cosine evidence, not an arbitrary opposition threshold: one
 // accepted oblique reverse has weight in (0,1), then refines without recount.
 Reversals p;double t=0;for(int i=0;i<20;++i)p.advance({.1,0},.001,t+=.001,c);
 for(int i=0;i<4;++i)check(p.advance({-.06,.08},.001,t+=.001,c)==0,"single reverse P");
 check(p.confirmed==1,"oblique reverse count");const auto old=p.events[p.first].weight;
 for(int i=0;i<12;++i)p.advance({-.1,0},.001,t+=.001,c);
 check(p.confirmed==1 && p.events[p.first].weight>old,"geometric weight refinement");
 p.advance({},c.event_window+.001,t+=c.event_window+.001,c);check(p.count==0,"event expiry");
 // PeakW is the maximum of exactly the same observation measure. It cannot
 // use independent exponential history or experimental Stop values.
 c.mode=Mode::Observe;c.peak_w=true;a->reset();a->process({2,0},.001,c);
 a->process({.1,0},.010,c);check(a->diagnostic.peak==2,"peak prematurely lost");
 a->process({.1,0},.011,c);check(a->diagnostic.peak==.1,"expired peak kept");
 // Window capacity at 8 kHz and maximum supported statistical horizon.
 c.observation_window=.1;a->reset();for(int i=0;i<8000;++i){a->process({.1,0},.000125,c);check(a->diagnostic.reset!=Reset::Capacity,"8k window capacity");}
 c.reverse_time=1e-9;bool rejected=false;try{c.validate();}catch(...){rejected=true;}check(rejected,"impossible event capacity accepted");
 std::cout<<"frozen geometry, removed freedoms, independent experiment and capacity contracts passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
