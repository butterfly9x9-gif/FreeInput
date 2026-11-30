#include "core/core.h"
#include <iostream>
#include <stdexcept>
using namespace mapper::core;
using namespace mapper::core::button_behavior;
constexpr std::uint64_t ms=1000000;
void require(bool v,const char* s){if(!v)throw std::runtime_error(s);}
Config config(){Config c;c.arbitration=Arbitration::Exclusive;c.tap=c.hold=c.double_click=true;c.hold_ns=250*ms;c.double_ns=190*ms;return c;}
void log(const char* name,std::uint64_t t,const Engine& e){const auto& o=e.output();std::cout<<name<<","<<t<<",tap="<<o.tap<<",double="<<o.double_click<<",hold="<<o.hold<<",ordinary="<<o.press<<"\n";}
int main(){try{
 for(unsigned duration:{249U,250U,251U,300U}){
  Engine e(config());e.update(true,true,false,false,0);e.advance(duration*ms);log("held",duration,e);
  require(e.output().hold==(duration>=250),"hold threshold");
  e.update(true,false,false,false,duration*ms);log("release",duration,e);
  require(!e.output().hold,"hold released");e.finish_pulses();e.advance((duration+191)*ms);
  require(e.output().tap==(duration<250),"hold must exclude short/double candidate");
 }
 for(unsigned gap:{189U,190U,191U}){
  Engine e(config());e.update(true,true,false,false,0);e.update(true,false,false,false,100*ms);e.finish_pulses();
  e.update(true,true,false,false,(100+gap)*ms);log("second",100+gap,e);
  require(e.output().double_click==(gap<=190),"release-to-press inclusive double");
  require(e.output().tap==(gap>190),"expired first short");e.finish_pulses();e.advance((100+gap+250)*ms);
  require(e.output().hold==(gap>190),"double second press consumed");
  e.update(true,false,false,false,(100+gap+300)*ms);require(!e.output().hold,"second release");
 }
 Engine e(config());e.update(true,true,false,false,0);e.update(true,false,false,false,100*ms);e.finish_pulses();
 e.advance(290*ms);require(!e.output().tap,"deadline inclusive");e.advance(290*ms+1);require(e.output().tap,"deadline expires without new input");
 e.reset();for(unsigned i=0;i<3;++i){e.update(true,true,false,false,(i*100)*ms);log("triple-press",i*100,e);require(e.output().double_click==(i==1),"triple press one double");e.finish_pulses();e.update(true,false,false,false,(i*100+20)*ms);e.finish_pulses();}
 e.advance(411*ms);require(e.output().tap,"third press new short");
 std::cout<<"BUTTON_ARBITRATION_TIMELINES_PASS\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
