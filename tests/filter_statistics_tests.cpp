#include "core/gyro/filter/engine.h"
#include <chrono>
#include <stdexcept>
#include <iostream>
#include <fstream>
#include <memory>
#include <sstream>
#include <vector>
#include <iomanip>
#include <limits>
using namespace mapper::core::gyro_filter;
void check(bool ok){if(!ok)throw std::runtime_error("filter statistics contract");}
void near(double a,double b){check(std::abs(a-b)<1e-10);}
int main(int argc,char** argv){
    // Shared observation measure: RMS and direction use the same intervals.
    Config common;common.parameter_version=2;common.mode=Mode::Observe;
    auto analysis=std::make_unique<Analysis>();
    check(analysis->advance({2,0},.007,.007,common));
    check(analysis->advance({-2,0},.013,.020,common));
    near(analysis->w,std::min(1.,2/common.reference_speed));near(analysis->d,.3);
    auto first=std::make_unique<Engine>(),second=std::make_unique<Engine>();
    auto ignored=common;ignored.amplitude_window=.081;ignored.direction_window=.073;
    for(int i=0;i<1000;++i){Vec2 x{.1*std::sin(i*.09),.02*std::cos(i*.073)};
        check(first->process(x,.001,common)==second->process(x,.001,ignored));
        near(first->diagnostic.wdp_correction.x,second->diagnostic.wdp_correction.x);
        near(first->diagnostic.dx,second->diagnostic.dx);
    }


    Config wdp;wdp.parameter_version=2;wdp.mode=Mode::Wdp;
    auto unused=wdp;unused.peak_stop=true;unused.brake_history=.099;unused.confirm=.004;
    unused.peak_min=.5;unused.peak_limit=.08;
    first->reset();second->reset();
    for(int i=0;i<3000;++i){const Vec2 x{.1*std::sin(i*.1),.02*std::cos(i*.07)};
        check(first->process(x,.000125,wdp)==second->process(x,.000125,unused));
    }

    // Independent continuous intents with optional disturbances, sampled at
    // actual intervals. Compare candidate arbiters from the same raw corrections.
    for(int scene=0;scene<18;++scene) {
        double worst=0;
        for(int hz:{1000,4000,8000}) {
            auto storage=std::make_unique<Engine>();auto& e=*storage;
            Config c;c.mode=Mode::Combined;c.peak_stop=true;
            double t=0,error[3]{},tail=0;unsigned count=0;
            while(t<1) {
                const double dt=(scene==17?(count%3==0?.7:count%3==1?1.2:1.1):1.)/hz;
                Vec2 intent{},noise{};
                switch(scene){
                case 0:break;
                case 1:intent={.2,0};break;
                case 2:intent={0,.2};break;
                case 3:intent={t<.2?5.:0.,0};break;
                case 4:intent={t<.2?5.:.02,0};break;
                case 5:intent={t<.3?.2:-.1,0};break;
                case 6:noise={.1*std::sin(t*90),0};break;
                case 7:noise={0,.1*std::sin(t*90)};break;
                case 8:noise={.07*std::sin(t*90),.07*std::sin(t*90)};break;
                case 9:noise={.06*std::sin(t*90),.06*std::sin(t*90)};break;
                case 10:noise={.1*std::sin(t*90+std::sin(t*21)),0};break;
                case 11:intent={.1,0};noise={.03*std::sin(t*90),0};break;
                case 12:intent={t<.5?.1:2.,0};noise={.03*std::sin(t*90),0};break;
                case 13:intent={t<.5?.1:-2.,0};noise={.03*std::sin(t*90),0};break;
                case 14:if(t<.5)noise={.1*std::sin(t*90),0};else intent={.2,0};break;
                case 15:if(t<.5)noise={.1*std::sin(t*90),0};break;
                case 16:intent={.04,.04};noise={.02*std::sin(t*90),.02*std::sin(t*90)};break;
                case 17:intent={.1,0};noise={.03*std::sin(t*90),0};break;
                }
                Vec2 x=intent+noise;auto y=e.process(x,dt,c);
                const auto w=e.diagnostic.wdp_correction,p=e.diagnostic.peak_correction;
                Vec2 candidates[]={y,constrain(x,(w+p)*.5,c.correction_limit).value,
                    constrain(x,norm(w)>0?w:p,c.correction_limit).value};
                for(int k=0;k<3;++k)error[k]+=norm(candidates[k]-intent)*dt;
                if(norm(x)==0)tail+=norm(y)*dt;
                check(norm(y-x)<=.3*norm(x)+1e-12);check(norm(y)<=norm(x)+1e-12);
                t+=dt;++count;
            }
            near(tail,0);worst=std::max(worst,error[0]);
            if(hz==8000)std::cout<<"scene="<<scene<<" intent_deviation_sum/convex/priority="<<error[0]<<","<<error[1]<<","<<error[2]<<"\n";
        }
    }
    for(double degrees:{30.,60.,100.}) {
        auto storage=std::make_unique<Engine>();Config c;c.mode=Mode::Wdp;c.reference_speed=degrees*std::numbers::pi/180;
        double rawEnergy=0,outEnergy=0,maxStrength=0;
        for(int i=0;i<8000;++i){Vec2 x{.1*std::sin(i*.000125*90),0};auto y=storage->process(x,.000125,c);
            rawEnergy+=dot(x,x);outEnergy+=dot(y,y);maxStrength=std::max(maxStrength,storage->diagnostic.sx);}
        std::cout<<"candidate Wref_deg_s="<<degrees<<" oscillation_energy_ratio="<<outEnergy/rawEnergy<<" max_strength="<<maxStrength<<"\n";
    }
    // Config/mode changes, nonfinite input and explicit source lifetime reset.
    {
        auto a=std::make_unique<Engine>(),b=std::make_unique<Engine>(),isolated=std::make_unique<Engine>();
        Config c;c.mode=Mode::Wdp;
        for(int i=0;i<1000;++i){
            a->process({.1*std::sin(i*.09),.02*std::cos(i*.07)},.001,c);
            Vec2 x{.03,.02};check(b->process(x,.001,c)==isolated->process(x,.001,c));
        }
        Config changed=c;changed.reference_speed=.5;
        auto fresh=std::make_unique<Engine>();Vec2 x{.1,.02};
        check(a->process(x,.001,changed)==fresh->process(x,.001,changed));
        check(a->diagnostic.reset==Reset::Configuration);
        a->reset();fresh->reset();check(a->process(x,.001,c)==fresh->process(x,.001,c));
        a->process({std::numeric_limits<double>::infinity(),0},.001,c);check(a->diagnostic.reset==Reset::InvalidSample);
        c.mode=Mode::Raw;check(a->process(x,.001,c)==x);
        c.mode=Mode::Observe;check(a->process(x,.001,c)==x);
    }
    Config cfg;cfg.validate();
    for(int hz:{1000,4000,8000}){
        auto filterStorage=std::make_unique<Engine>();auto& f=*filterStorage;Config c;c.mode=Mode::Wdp;
        double maxP=0,maxS=0;int events=0;
        Engine single;
        for(int i=0;i<hz/5;++i){Vec2 x{i<hz/10?.1:-.1,0};auto y=single.process(x,1./hz,c);near(norm(y-x),0);}

        for(int i=0;i<hz;++i){
            auto y=f.process({((i/(hz/50))%2?-.1:.1),0},1./hz,c);
            check(std::isfinite(y.x));maxP=std::max(maxP,f.diagnostic.px);maxS=std::max(maxS,f.diagnostic.sx);events=f.diagnostic.raw_events;
        }
        check(maxP>.9 && maxS>0 && events>=40);
        std::cout<<"repeated lobes hz="<<hz<<" events="<<events<<" maxP="<<maxP<<" maxS="<<maxS<<"\n";
        auto zero=f.process({},1./hz,c);near(norm(zero),0);
        auto isolatedStorage=std::make_unique<Engine>();auto& isolated=*isolatedStorage;near(norm(isolated.process({.01,0},1./hz,c)-Vec2{.01,0}),0);
        f.process({.01,0},0,c);check(f.diagnostic.reset==Reset::InvalidInterval);
        f.process({.01,0},1,c);check(f.diagnostic.reset==Reset::Gap);
        Config peak;peak.mode=Mode::Peak;peak.peak_stop=true;auto stopStorage=std::make_unique<Engine>();auto& stop=*stopStorage;
        double assist=0;
        for(int i=0;i<hz/10;++i){double t=double(i)/hz;double v=t<.04?5:t<.05?5-(t-.04)*450:.5;
            auto y=stop.process({v,0},1./hz,peak);assist=std::max(assist,stop.diagnostic.stop);check(y.x>0);}
        check(assist>0);near(norm(stop.process({},1./hz,peak)),0);
        near(norm(stop.process({-2,0},1./hz,peak)-Vec2{-2,0}),0);
    }

    for(int hz:{1000,4000,8000}) {
        double dt=1./hz;
        Reversals p;
        for(int i=0;i<hz/20;++i)p.advance({1,0},dt,i*dt,cfg);
        for(int i=hz/20;i<hz/10;++i)near(p.advance({-1,0},dt,i*dt,cfg),0);
        check(p.confirmed==1);
        double evidence=0;
        for(int i=hz/10;i<hz/5;++i)evidence=p.advance({i<hz*3/20?1.:-1.,0},dt,i*dt,cfg);
        check(p.confirmed==3);near(evidence,1);
        for(int i=hz/5;i<hz;++i)evidence=p.advance({},dt,i*dt,cfg);
        near(evidence,0);
        for(auto mode:{Mode::Raw,Mode::Observe,Mode::Wdp,Mode::Peak,Mode::Combined}) {
            auto filterStorage=std::make_unique<Engine>();auto& f=*filterStorage;Config c;c.mode=mode;c.peak_stop=true;
            double inputAngle=0,outputAngle=0,peakStrength=0;unsigned limited=0;
            auto start=std::chrono::steady_clock::now();
            for(int i=0;i<hz*3;++i) {
                double t=i*dt;
                Vec2 x=t<.4?Vec2{2,0}:t<.8?Vec2{}:
                    t<1.8?Vec2{.12*std::sin(t*87),.08*std::sin(t*103)}:
                    t<2.5?Vec2{.2+.08*std::sin(t*90),.02*std::cos(t*77)}:Vec2{};
                auto y=f.process(x,dt,c);
                if(mode==Mode::Raw||mode==Mode::Observe)near(norm(y-x),0);
                if(norm(x)==0)near(norm(y),0);
                check(norm(y)<=norm(x)+1e-12);check(norm(y-x)<=c.correction_limit*norm(x)+1e-12);
                check(dot(x,y)>=-1e-12);
                check(f.diagnostic.sx<=f.diagnostic.cx+1e-12 && f.diagnostic.sr<=f.diagnostic.cr+1e-12);
                if(t<.4)near(norm(y-x),0);
                inputAngle+=x.x*dt;outputAngle+=y.x*dt;peakStrength=std::max(peakStrength,f.diagnostic.sx);
                limited+=f.diagnostic.limited;
            }
            auto ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count();
            std::cout<<"hz="<<hz<<" mode="<<int(mode)<<" intended+disturbance angle="<<inputAngle<<" output="<<outputAngle
                     <<" peak_s="<<peakStrength<<" clipped="<<limited<<" ns/sample="<<ns/(hz*3)<<"\n";
        }
    }

    for(int hz:{1000,4000,8000}) {
        Window w;
        const double dt=1./hz;
        for(int i=0;i<hz/10;++i)check(w.push({3,4},i*dt,(i+1)*dt,.025));
        auto s=w.summarize(.1,.0123);
        check(s.valid);near(s.rms,5);near(s.direction,1);near(s.duration,.0123);
    }
    Window w;check(w.push({2,0},0,.007,.02));check(w.push({-2,0},.007,.02,.02));
    auto s=w.summarize(.02,.02);near(s.rms,2);near(s.direction,.3);
    near(w.summarize(.02,.01).direction,1);
    near(rise(.8,.2,.001,.05),.2);
    check(rise(.2,.5,.001,.05)>.2 && rise(.2,.5,.001,.05)<.5);
    check(norm(constrain({}, {1,2},.3).value)==0);
    for(int i=0;i<10000;++i){
        Vec2 input{std::sin(i),std::cos(i*.7)};
        Vec2 delta{std::cos(i)*5,std::sin(i*.2)*4};
        auto out=constrain(input,delta,.3).value;
        check(norm(out)<=norm(input)+1e-12);
        check(norm(out-input)<=.3*norm(input)+1e-12);check(dot(input,out)>=0);
    }
    std::cout<<"weighted boundaries, 1/4/8kHz, strength and safety passed\n";
}
