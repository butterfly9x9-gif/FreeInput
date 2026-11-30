#include "config/profile_document.h"
#include <iomanip>
#include <iostream>
#include <stdexcept>
int main(int argc,char** argv) {
    try {
        if(argc!=2)throw std::invalid_argument("pass a UI-compiled Profile file");
        auto document=mapper::config::ProfileDocument::load(argv[1]);
        const auto& plan=document.plan();const auto& p=plan.configuration();
        mapper::core::CoreProcessor runtime(plan);
        std::cout<<std::setprecision(17)<<"bindings="<<p.bindings.size()<<'\n';
        for(const auto& b:p.bindings) {
            const auto key="b"+std::to_string(b.id)+".";
            if(b.button_behavior) {
                const auto& c=*b.button_behavior;
                std::cout<<key<<"activator_version="<<int(c.activator_contract)<<'\n'
                    <<key<<"interruptible="<<(c.interruptible?int(*c.interruptible):-1)<<'\n';
                std::cout<<key<<"action="<<int(c.action)<<'\n'<<key<<"arbitration="<<int(c.timing.arbitration)<<'\n'
                    <<key<<"hold_ns="<<c.timing.hold_ns<<'\n'<<key<<"double_ns="<<c.timing.double_ns<<'\n'
                    <<key<<"chord_ns="<<c.timing.chord_ns<<'\n'<<key<<"members="<<c.chord.size()<<'\n';
            }
            if(b.stick_processing) {
                const auto& c=b.stick_processing->shape;
                std::cout<<key<<"inner="<<c.inner<<'\n'<<key<<"outer="<<c.outer<<'\n'<<key<<"deadzone="<<int(c.mode)<<'\n'
                    <<key<<"points="<<c.curve.size()<<'\n';
                for(std::size_t i=0;i<c.curve.size();++i)std::cout<<key<<"curve"<<i<<"x="<<c.curve[i].x<<'\n'<<key<<"curve"<<i<<"y="<<c.curve[i].y<<'\n';
            }
            if(b.trigger_processing)std::cout<<key<<"start="<<b.trigger_processing->start<<'\n'<<key<<"full="<<b.trigger_processing->full<<'\n';
            if(b.axis_digital)std::cout<<key<<"press="<<b.axis_digital->threshold<<'\n'<<key<<"release="<<b.axis_digital->release_threshold.value_or(-1)<<'\n';
            if(b.flick)std::cout<<key<<"counts="<<b.flick->calibrated_counts_per_radian<<'\n'<<key<<"engage="<<b.flick->motion.engage<<'\n'<<key<<"flick_release="<<b.flick->motion.release<<'\n';
        }
        const auto stopped=runtime.shutdown();
        for(bool held:stopped.buttons)if(held)throw std::runtime_error("non-neutral shutdown");
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
