#pragma once
#include "core/gyro/filter/engine.h"
namespace mapper::filter_experiments {
using namespace core::gyro_filter;
struct Signal{Vec2 intent,noise;};
inline Signal signal(int scene,double t){
 const double b=smoothstep(.5,.502,t),a=.1*std::sin(90*t);
 switch(scene){
 case 0:return {};
 case 1:return {{.2,0},{}};
 case 2:return {{0,.2},{}};
 case 3:return {{.2,.2},{}};
 case 4:return {{.07,.13},{}};
 case 5:return {{.2*(1-2*b),0},{}};
 case 6:return {{},{.1*std::sin(90*t+std::sin(21*t)),.01*std::sin(73*t)}};
 case 7:return {{},{a,0}};
 case 8:return {{},{0,a}};
 case 9:return {{.1,0},{.03*std::sin(90*t),0}};
 case 10:return {{.1,0},{.03*std::sin(90*t),.02*std::sin(73*t)}};
 case 11:return {{},{a,.08*std::cos(61*t)}};
 case 12:{double e=smoothstep(.2,.202,t);return {{5*(1-e),0},{e*.1*std::sin(90*(t-.2)),0}};}
 case 13:return {{.1+1.9*b,0},{.03*std::sin(90*t),0}};
 case 14:return {{2-1.9*b,0},{.03*std::sin(90*t),0}};
 case 15:return {{.1-2.1*b,0},{.03*std::sin(90*t),0}};
 case 16:return {{.2*b,0},{a*(1-b),0}};
 case 17:{double e=smoothstep(.45,.452,t),r=smoothstep(.46,.462,t);return {{.1*(1-e)+.15*r,.04*r},{.03*std::sin(90*t)*(1-e),.01*std::sin(73*t)*(1-e)}};}
 case 18:return {{},{t>=.5&&t<.500125?2.:a,0}};
 case 19:return {{-.2*b,0},{a*(1-b),0}};
 case 20:return {{.02*b,0},{a*(1-b),0}};
 case 22:return {{},{.1*std::sin(10*std::numbers::pi*t),0}};
 case 23:return {{},{.1*std::tanh(20*std::sin(90*t)),.02*std::sin(73*t)}};
 case 24:return {{.04,0},{.04*std::sin(73*t)+.03*std::cos(61*t),.03*std::sin(90*t)}};
 case 25:return {{.005*b,0},{a*(1-b),0}};
 // Adversarial faster oscillation tests whether path strength and vector
 // safety budgets are genuinely distinct before removing either contract.
 case 27:return {{.02*b,0},{.1*std::sin(250*t)*(1-b),0}};
 case 28:return {{},{.1*std::sin(250*t),0}};
 case 29:return {{.005*b,0},{.1*std::sin(250*t)*(1-b),0}};
 case 30:return {{.1*std::cos(18*t),.1*std::sin(18*t)}, {}};
 case 26:return {{},{1e-7*std::sin(130*t),1e-7*std::cos(110*t)}};
 default:return {{t<.5?2.:0,0},{}};
 }
}
}
