#include "core/gyro/filter/engine.h"
#include <iostream>
#include <memory>
#include <vector>
#include <functional>
#include <string>
using namespace mapper::core::gyro_filter;
void require(bool x,const char* m){if(!x)throw std::runtime_error(m);}
unsigned selected_version=1;
struct Run { std::vector<double> times,p,c,s,out; double correction{}; };
Run run(int hz,double phase,bool jitter,const std::function<Vec2(double)>& motion,double length=.48){
    auto e=std::make_unique<Engine>();Config cfg;cfg.parameter_version=selected_version;cfg.mode=Mode::Wdp;
    Reversals p;Run r;double t=0,next=.001;unsigned count=0;int n=0;
    while(t<length){double dt=(n==0?1-phase:jitter?(n%3==0?.8:n%3==1?1.1:1.1):1.)/hz;dt=std::min(dt,length-t);t+=dt;++n;
        Vec2 x=motion(t),y=e->process(x,dt,cfg);double evidence=p.advance(x,dt,t,cfg);
        if(p.confirmed!=count){require(p.confirmed==count+1,"duplicate event");r.times.push_back(t);count=p.confirmed;}
        require(norm(y)<=norm(x)+1e-12 && norm(y-x)<=.3*norm(x)+1e-12 && dot(x,y)>=-1e-12,"safety");
        if(norm(x)==0)require(norm(y)==0,"tail");
        r.correction+=norm(y-x)*dt;
        while(t+1e-12>=next){r.p.push_back(evidence);r.c.push_back(e->diagnostic.cx);r.s.push_back(e->diagnostic.sx);r.out.push_back(norm(y-x));next+=.001;}
    }return r;
}
int main(int argc,char** argv)try{
    selected_version=argc>1?std::stoul(argv[1]):1;
    Config cfg;cfg.parameter_version=selected_version;
    // Independent geometry: forward, transition through an orthogonal vector,
    // backward. The middle vector must not become the forward reference.
    Reversals p;double t=0;
    for(int i=0;i<10;++i)p.advance({.1,0},.001,t+=.001,cfg);
    const auto reference=p.current.angle;
    p.advance({0,.1},.001,t+=.001,cfg);
    require(norm(p.current.angle-reference)==0,"ambiguous direction erased reference");
    for(int i=0;i<10;++i)require(p.advance({-.1,0},.001,t+=.001,cfg)==0,"single reversal P");
    require(p.confirmed==1,"one reversal");
    const double expiry=selected_version==3?.2:.1;p.advance({},expiry,t+=expiry,cfg);require(norm(p.current.angle)==0,"stale reference");
    // Interrupted candidate cannot accumulate disconnected short opposite bursts.
    p={};t=0;
    for(int i=0;i<20;++i)p.advance({.1,0},.001,t+=.001,cfg);
    for(int i=0;i<30;++i){p.advance({-.1,0},.001,t+=.001,cfg);p.advance({0,.1},.001,t+=.001,cfg);p.advance({.1,0},.001,t+=.001,cfg);}
    require(p.confirmed==0,"interrupted candidate accumulated");
    for(int scene=0;scene<7;++scene){
        auto wave=[scene](double t){
            // Smooth sign changes, with a non-collinear transition component.
            // Eight reversals, all with dwell >3ms.
            double a=.1*(1+.2*std::sin(13*t)),v=a*std::tanh(12*std::cos(2*std::numbers::pi*t/.12));
            if(scene==0)return Vec2{v,0};
            if(scene==1)return Vec2{0,v};
            if(scene==2)return Vec2{v/std::sqrt(2.),v/std::sqrt(2.)};
            if(scene==3)return Vec2{v,.015*std::sin(2*std::numbers::pi*t/.12)};
            if(scene==4)return Vec2{t<.02?5.:v,0};
            if(scene==6)return Vec2{a*std::tanh(12*std::cos(2*std::numbers::pi*t/.12+.15*std::sin(17*t))),0};
            return Vec2{v,.008*std::sin(73*t)};
        };
        auto reference=run(8000,0,false,wave);
        require(reference.times.size()==8,"analytic reversal count");
        for(int hz:{1000,4000,8000})for(double phase:{0.,.23,.71})for(bool jitter:{false,true}){
            auto r=run(hz,phase,jitter,wave);require(r.times.size()==reference.times.size(),"rate changed event count");
            double timing=0,dp=0,dc=0,ds=0,dy=0;
            for(size_t i=0;i<r.times.size();++i)timing=std::max(timing,std::abs(r.times[i]-reference.times[i]));
            for(size_t i=0;i<std::min(r.p.size(),reference.p.size());++i){dp=std::max(dp,std::abs(r.p[i]-reference.p[i]));dc=std::max(dc,std::abs(r.c[i]-reference.c[i]));ds=std::max(ds,std::abs(r.s[i]-reference.s[i]));dy=std::max(dy,std::abs(r.out[i]-reference.out[i]));}
            // Two sample intervals for duration/angle crossing, plus the reference grid.
            require(timing<=2.2/hz+.00025,"confirmation time drift");
            // Pointwise P may step by <=.5 at a confirmation boundary. Compare
            // curves by their time integral, retaining a separate timing bound.
            double area=0;for(size_t i=0;i<std::min(r.p.size(),reference.p.size());++i)area+=std::abs(r.p[i]-reference.p[i])*.001;
            double sa=0,ya=0;for(size_t i=0;i<std::min(r.s.size(),reference.s.size());++i){sa+=std::abs(r.s[i]-reference.s[i])*.001;ya+=std::abs(r.out[i]-reference.out[i])*.001;}
            require(area<.012,"P curve drift");
            // Discrete confirmations move discontinuities; integral error must
            // stay below .01 mean strength and .001 rad/s mean correction.
            require(sa<.0048,"integrated strength drift");require(ya<.00048,"integrated output drift");
            std::cout<<"scene="<<scene<<" hz="<<hz<<" phase="<<phase<<" jitter="<<jitter<<" events="<<r.times.size()<<" timing="<<timing<<" P_area="<<area<<" s_area="<<sa<<" output_area="<<ya<<" c_maxdiff="<<dc<<" s_maxdiff="<<ds<<" output_maxdiff="<<dy<<" correction="<<r.correction<<'\n';
        }
    }
    for(int hz:{1000,4000,8000}){
        auto one=run(hz,.23,true,[](double t){return Vec2{t<.08?.1:t<.16?-.1:0,0};});require(one.times.size()==1,"single count");for(double v:one.p)require(v==0,"single P");
        auto tiny=run(hz,0,false,[](double t){return Vec2{1e-7*std::sin(90*t),0};});require(tiny.times.empty(),"quantization noise");
        auto gradual=run(hz,0,false,[](double t){return Vec2{.1*std::cos(t),.1*std::sin(t)};});require(gradual.times.empty(),"gradual direction");
        auto tracking=run(hz,0,false,[](double t){return Vec2{.2+.03*std::sin(90*t),.01*std::sin(73*t)};});require(tracking.times.empty(),"tracking raw reversal");
        auto pause=run(hz,0,false,[](double t){return Vec2{t<.05?.1:t<.06?0:t<.1?.1:0,0};});require(pause.times.empty(),"pause reversal");
    }
    std::cout<<"reversal lifecycle and continuous rate/phase/jitter contracts passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
