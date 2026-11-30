#include "core/gyro/filter/engine.h"
#include <memory>
#include <iostream>
using namespace mapper::core::gyro_filter;
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main()try{
 for(int hz:{1000,4000,8000}){
  Config w;w.parameter_version=4;w.mode=Mode::Wdp;
  auto p=w;p.mode=Mode::Peak;p.peak_stop=true;auto c=p;c.mode=Mode::Combined;
  Config old=w;old.parameter_version=3;
  auto a=std::make_unique<Engine>(),b=std::make_unique<Engine>(),d=std::make_unique<Engine>(),legacy=std::make_unique<Engine>();
  bool stop_seen=false;
  for(int i=1;i<=hz;++i){const double t=double(i)/hz,dt=1./hz;const double brake=smoothstep(.5,.52,t);
   const Vec2 x=t>.8?Vec2{}:Vec2{6*(1-brake)+.08*brake,.03*std::sin(90*t)};
   const auto y=a->process(x,dt,w),z=b->process(x,dt,p),q=d->process(x,dt,c);
   check(y==legacy->process(x,dt,old),"v4 WDP changes v3 math");
   const auto& wd=a->diagnostic;const auto& combo=d->diagnostic;const auto& stop=b->diagnostic;
   check(wd.px==combo.px&&wd.pr==combo.pr&&wd.sx==combo.sx&&wd.sr==combo.sr&&wd.base==combo.base&&wd.residual==combo.residual,"Stop contaminated WDP state");
   check(stop.raw_events==0&&stop.residual_events==0&&stop.sx==0&&stop.sr==0&&stop.wdp_correction==Vec2{},"Stop-only ran WDP");
   check(stop.stop==combo.stop,"Stop detector differs between modes");
   const auto candidate=x+wd.wdp_correction;
   const auto expected=constrain(x,wd.wdp_correction+candidate*(-stop.stop),w.correction_limit).value;
   check(q==expected,"composition not one safety projection");
   for(auto output:{y,z,q}){check(norm(output)<=norm(x)+1e-12&&dot(x,output)>=-1e-12,"safety");if(x==Vec2{})check(output==Vec2{},"tail");}
   stop_seen|=stop.stop>0;
  }
  check(stop_seen,"Stop test never exercised activation");
  c.peak_w=true;bool rejected=false;try{c.validate();}catch(...){rejected=true;}check(rejected,"v4 accepts PeakW");
 }
 std::cout<<"product mode isolation, compatibility, composition and safety passed\n";
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
