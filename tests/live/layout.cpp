#include "fakes.h"
#include "config/orbit/physical.h"

using namespace test;
using namespace mapper::config::orbit;
void check(Physical physical,std::string name,int index){
    auto source=describe(physical);
    VERIFY(source.buttons.at(index)==name);
    auto doc=R"({"names":["jump"],"profile":0,"profiles":[{"bindings":{"0":{"in":[")"+name+
        R"("],"out":["键盘 / A","DSE / Fn左","Xbox / A"]}}}]})";
    auto review=inspect(doc,&source);
    VERIFY(review.compilation.rejected.empty());
    auto plan=core::execution::lower(review.compilation.graph);
    VERIFY(plan.processors.size()==1&&plan.processors[0].source.parts[0].index==index);
    core::execution::Session session(plan);
    core::behavior::Observation sample;
    std::vector<int> buttons(physical.buttons,0);
    sample.keys=buttons;sample.motion=false;
    VERIFY(session.step(ms,&sample).empty());
    buttons[index]=1;sample.measurement=2*ms;
    auto events=session.step(2*ms,&sample);
    VERIFY(events.size()==3&&events.front().down&&events.back().down);
    VERIFY(session.stop(3*ms).size()==3);
}
void independent_clocks(){
    auto layout=describe({"a","ps5-edge-usb",1356,3570,17,6,1,2,true,true});
    auto review=inspect(R"({"names":["sensor","stick"],"profile":0,"profiles":[{
        "bindings":{"0":{"in":["陀螺仪"],"out":["DSE / 陀螺仪"]},
                    "1":{"in":["LS"],"out":["DS4 / 陀螺仪"]}},
        "params":{"0|in|陀螺仪":{"motion":{"mode":"穿透"}},
                  "1|out|DS4 / 陀螺仪":{"analogOutput":{"imuMode":"match","space":"world"}}}}]})",&layout);
    VERIFY(review.compilation.rejected.empty());
    core::execution::Session s(core::execution::lower(review.compilation.graph));
    core::behavior::Observation f;
    int axes[6]{};
    f.axes=axes;f.motion=false;f.report_time=100*ms;
    VERIFY(s.step(ms,&f).empty());
    axes[0]=32767;f.report_time=110*ms;f.motion=true;f.measurement=3*ms;
    f.gyro={1,2,3};f.accel={1,2,9};f.gyro_bias=core::behavior::Triple{10,20,30};
    auto first=s.step(11*ms,&f);
    VERIFY(first.size()==2);
    bool raw=false,matched=false;
    for(auto& c:first){
        raw|=c.measurement==3*ms&&c.gyro==f.gyro&&c.accel==f.accel;
        matched|=c.measurement==110*ms&&c.matched_interval==.01;
    }
    VERIFY(raw&&matched);
    f.measurement=4*ms;
    auto next=s.step(12*ms,&f);
    VERIFY(next.size()==1&&next[0].measurement==4*ms);
    VERIFY(s.step(13*ms,&f).empty());
    f.motion=false;f.report_time=120*ms;
    auto key_only=s.step(21*ms,&f);
    VERIFY(key_only.size()==1&&key_only[0].measurement==120*ms);
    VERIFY(s.stop(22*ms).size()==2);
}
int main(){
    independent_clocks();
    core::behavior::MotionPipeline filter;
    core::behavior::Motion simple;
    simple.mode=core::behavior::Motion::Mode::Simple;
    simple.bias={1,2,3};
    core::behavior::Observation f;
    const double factor=core::geometry::rad;
    f.gyro={10*factor,20*factor,0};
    VERIFY(std::abs(filter.process(simple,f,.01).plane.x-18)<.001);
    f.gyro_bias=core::behavior::Triple{10,20,0};
    VERIFY(filter.process(simple,f,.01).plane.length()<.001);
    VERIFY(simple.bias[1]==2);
    check({"a","ps5-edge-usb",1356,3570,17,6,1,2,true},"FnL",13);
    check({"a","ps5-edge-usb",1356,3570,17,6,1,2,true},"BackR",16);
    check({"a","joycon-pair",0,0,22,4,0,0,true},"A",13);
    check({"a","joycon-pair",0,0,22,4,0,0,true},"↑",1);
    check({"a","switch2-usb",0,0x2069,15,6,1},"BackL",14);
    check({"a","generic-hid",1,2,6,2,0},"HidButton6",5);
    auto layout=describe({"a","native-state",0,0,11,6,1});
    try{
        inspect(R"({"names":["a"],"profile":0,"profiles":[{"controller":{"key":"b"},"bindings":{}}]})",&layout);
        VERIFY(false);
    }catch(const std::invalid_argument&){}
}
