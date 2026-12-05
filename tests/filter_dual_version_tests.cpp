#include "core/gyro/filter/engine.h"
#include "reference/retired_filter/engine.h"
#include <iostream>
#include <memory>
using namespace mapper::test_reference::retired_filter;
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
void near(double a,double b,const char* why){check(std::abs(a-b)<1e-10,why);}
int main()try {
    // Production contains no old-engine state. Replay the pre-retirement snapshot
    // against the live engine to prove current behavior stayed bit-identical.
    namespace live=mapper::core::gyro_filter;
    check(sizeof(live::Engine)<sizeof(Engine),"old state remains in production engine");
    for(unsigned version=1;version<=6;++version)for(auto mode:{Mode::Wdp,Mode::Peak,Mode::Combined})for(int hz:{125,200,1000,8000}) {
        Config historical;historical.parameter_version=version;historical.mode=mode;historical.peak_stop=mode!=Mode::Wdp;
        live::Config current;current.parameter_version=version;current.mode=static_cast<live::Mode>(mode);current.peak_stop=historical.peak_stop;
        auto a=std::make_unique<Engine>();auto b=std::make_unique<live::Engine>();
        for(int i=0;i<hz;++i){const double t=double(i)/hz;const Vec2 x=t>.8?Vec2{}:Vec2{t<.2?5.:.12*std::sin(t*150),.02*std::sin(t*220)};
            const auto y=a->process(x,1./hz,historical);const auto z=b->process({x.x,x.y},1./hz,current);
            check(y.x==z.x&&y.y==z.y,"retirement changed current output");}
    }
    for(bool peak:{false,true}){live::Config c;c.parameter_version=6;if(peak)c.peak_version=2;else c.wdp_version=2;bool rejected=false;try{c.validate();}catch(...){rejected=true;}check(rejected,"production accepted retired filter");}
    Config cfg;cfg.parameter_version=6;cfg.wdp_version=2;cfg.peak_version=2;
    cfg.mode=Mode::Wdp;cfg.sample_count=8;cfg.sample_reference=100;cfg.strength_limit=.99;
    cfg.validate();
    SampleEvidence e;e.advance({10,0},cfg);e.advance({-1,0},cfg);
    near(e.d,0,"v2 directions must have equal sample weight");
    near(e.w,std::sqrt(50.5)/100,"v2 sample RMS");near(e.p,0,"one reversal is not periodic evidence");
    e.advance({10,0},cfg);near(e.p,0,"two reversals have only one interval");
    e.advance({-1,0},cfg);near(e.p,1,"three regular reversals");
    SampleEvidence irregular;
    for(double v:{1.,-1.,-1.,1.,1.,1.,-1.})irregular.advance({v,0},cfg);
    check(irregular.p>0 && irregular.p<1,"irregular intervals must reduce Q");
    SampleEvidence zeros;
    for(double v:{1.,0.,0.,1.,0.,0.})zeros.advance({v,0},cfg);
    check(zeros.reversals==0,"zeros manufactured reversals");
    // Regular reversals must not be diluted by denser sampling.
    for(int spacing:{2,10,50}) {
        Config regular=cfg;regular.sample_count=256;SampleEvidence rhythm;
        for(int i=0;i<256;++i)rhythm.advance({(i/spacing)%2?1.:-1.,0},regular);
        near(rhythm.p,1,"P measures regularity, not reversal density");
    }
    SampleIntent intent;cfg.base_alpha=.1;cfg.confidence_delta=1;cfg.rise_tau=.01;
    double elapsed=0;
    for(int i=0;i<80;++i) {
        Vec2 x{1,i%2?.1:-.1};elapsed+=.001;intent.advance(x,.001,cfg);
        check(intent.residual_branch,"directional motion must use residual branch");
        near(intent.confidence,intent.residual.c,"residual confidence only");
        near(intent.strength,std::min(cfg.strength_limit,intent.confidence*(1-std::exp(-elapsed/cfg.rise_tau))),"selected confidence entry clock");
        check(intent.correction==intent.remainder*(-intent.strength),"residual branch must preserve B before safety projection");
    }
    SampleIntent whole;bool saw_raw=false,saw_residual=false;
    for(int i=0;i<80;++i){
        Vec2 x{i%2?1.:-1.,0};const bool was=whole.residual_branch;
        whole.advance(x,.001,cfg);
        if(i && was!=whole.residual_branch)near(whole.strength,0,"branch change must not inherit strength");
        if(!whole.residual_branch){saw_raw=true;near(whole.confidence,whole.raw.c,"whole confidence only");check(whole.correction==x*(-whole.strength),"whole branch must attenuate original input");}
    }
    for(int i=0;i<80;++i){
        const bool was=whole.residual_branch;whole.advance({1,i%2?.1:-.1},.001,cfg);
        if(was!=whole.residual_branch)near(whole.strength,0,"switch back must restart entry");
        saw_residual|=whole.residual_branch;
    }
    check(saw_raw&&saw_residual,"both branches must be exercised");
    // A 10Hz small tremor at the 100% preset must actually be suppressed.
    for(int hz:{200,1000}) {
        auto eng=std::make_unique<Engine>();Config c=cfg;c.sample_count=1024;c.base_alpha=.005;
        c.sample_reference=720*3.141592653589793/180;c.rise_tau=.001;c.confidence_delta=.3;c.correction_limit=.99;
        double input_energy=0,output_energy=0;
        for(int i=0;i<hz*12;++i){Vec2 x{.1*std::sin(2*3.141592653589793*10*(i+.25)/hz),0};auto y=eng->process(x,1./hz,c);
            if(i>hz*10){input_energy+=dot(x,x);output_energy+=dot(y,y);}}
        const double ratio=std::sqrt(output_energy/input_energy);
        check(ratio<.15,"full preset leaves regular tremor essentially unchanged");
        std::cout<<"10Hz tremor "<<hz<<"Hz output/input RMS="<<ratio<<'\n';
    }
    cfg.confidence_delta=.001;SampleIntent discontinuity;
    for(double v:{1.,-1.,1.})discontinuity.advance({v,0},.001,cfg);
    discontinuity.advance({-1,0},.001,cfg);
    near(discontinuity.strength,0,"confidence jump must immediately release");
    SamplePeakStop stop;cfg.sample_count=20;cfg.sample_reference=100;cfg.peak_min=1;cfg.confirm=.003;
    near(stop.advance({10,0},{10,0},.001,cfg),0,"peak alone cannot stop");
    near(stop.advance({1,0},{10,0},.001,cfg),0,"confirmation first sample");
    near(stop.advance({1,0},{1,0},.001,cfg),0,"confirmation second sample");
    check(stop.advance({1,0},{1,0},.001,cfg)>.9,"v2 uses no history gate or peak multiplier");
    near(stop.advance({-1,0},{1,0},.001,cfg),0,"direction change resets confirmation");
    // Raising WDP's reference must not disable Peak Stop.
    auto independent=cfg;independent.sample_reference=10000;
    SamplePeakStop ref_a,ref_b;
    for(double v:{10.,1.,1.,1.})near(ref_a.advance({v,0},{v,0},.001,cfg),ref_b.advance({v,0},{v,0},.001,independent),"Peak must own its threshold");
    SamplePeakStop fast,slow;
    for(int i=0;i<20;++i){Vec2 x{i?0.:10.,0};fast.advance(x,x,.001,cfg);slow.advance(x,x,.008,cfg);}
    near(fast.peak(),slow.peak(),"peak decay is measured in samples");
    // Legacy v1 is bit-identical even when its UI moves to schema 6.
    for(auto mode:{Mode::Wdp,Mode::Peak,Mode::Combined}) {
        Config old;old.parameter_version=5;old.mode=mode;old.peak_stop=mode!=Mode::Wdp;
        auto next=old;next.parameter_version=6;
        auto a=std::make_unique<Engine>(),b=std::make_unique<Engine>();
        for(int i=0;i<1200;++i){double t=i*.001;Vec2 x{t<.2?5.:.12*std::sin(t*150),.02*std::sin(t*220)};
            check(a->process(x,.001,old)==b->process(x,.001,next),"v1 migration changed output");}
    }
    for(unsigned w:{1u,2u})for(unsigned p:{1u,2u})for(int hz:{125,200,1000,8000}) {
        Config c;c.parameter_version=6;c.wdp_version=w;c.peak_version=p;c.mode=Mode::Combined;c.peak_stop=true;
        auto all=std::make_unique<Engine>(),wdp=std::make_unique<Engine>(),peak=std::make_unique<Engine>();
        auto cw=c;cw.mode=Mode::Wdp;cw.peak_stop=false;auto cp=c;cp.mode=Mode::Peak;
        for(int i=0;i<hz;++i){double t=double(i)/hz;Vec2 x=t>.8?Vec2{}:Vec2{t<.1?5.:.1,.03*std::sin(t*200)};
            auto y=all->process(x,1./hz,c);wdp->process(x,1./hz,cw);peak->process(x,1./hz,cp);
            auto correction=wdp->diagnostic.wdp_correction;
            check(all->diagnostic.stop==peak->diagnostic.stop,"Peak depends on WDP selection");
            check(y==constrain(x,correction+(x+correction)*(-peak->diagnostic.stop),c.correction_limit).value,"mixed versions composition");
            check(finite(y)&&norm(y)<=norm(x)+1e-10&&dot(x,y)>=-1e-10,"output safety");
            if(norm(x)==0)check(norm(y)==0,"zero input residual tail");
        }
    }
    for(double invalid:{3.,8.5,2049.}){cfg.sample_count=invalid;bool rejected=false;try{cfg.validate();}catch(...){rejected=true;}check(rejected,"invalid sample window accepted");}
    cfg.sample_count=128;
    for(double invalid:{0.,1.01,std::numeric_limits<double>::quiet_NaN()}){cfg.direction_threshold=invalid;bool rejected=false;try{cfg.validate();}catch(...){rejected=true;}check(rejected,"invalid D threshold accepted");}
    std::cout<<"dual filter formulas, clocks, migration and all mixed versions passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
