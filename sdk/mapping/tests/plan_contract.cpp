#include "config/orbit/import.h"
#include "core/behavior/session.h"
#include <cmath>
using namespace mapper;

int main(){
    // The same typed objects used by the current C++ numeric code, without
    // serializing a plan back through an editor or passing it to an output pump.
    auto review=config::orbit::inspect(R"({
      "names":["a","left","right","b"],"actionIds":["a","l","r","b"],"profile":0,
      "profiles":[{"bindings":{
        "0":{"in":["陀螺仪"],"out":["鼠标 / 移动"]},
        "1":{"in":["陀螺仪"],"out":["键盘 / Q"]},
        "2":{"in":["陀螺仪"],"out":["键盘 / E"]},
        "3":{"in":["陀螺仪"],"out":["鼠标 / 移动"]}},
      "operationInstances":{"lean":{"kind":"pose","endpoint":"陀螺仪",
        "common":{"motion":{"mode":"姿态","stages":{"flat":{"on":true,"dead":5}}}},
        "slots":{"4":{"threshold":23},"5":{"threshold":36}}}},
      "params":{
        "0|in|陀螺仪":{"motion":{"mode":"简单"}},
        "0|out|鼠标 / 移动":{"analogOutput":{"paths":{"xy":{"mode":"angle","counts":36000,"verticalPercent":50}}}},
        "1|in|陀螺仪":{"instanceId":"lean","slotIds":["4"]},
        "2|in|陀螺仪":{"instanceId":"lean","slotIds":["5"]},
        "3|in|陀螺仪":{"motion":{"mode":"简单"}},
        "3|out|鼠标 / 移动":{"analogOutput":{"paths":{"xy":{"mode":"angle","counts":36000}}}}
      }}]})");
    auto& graph=review.compilation.graph;
    if(!review.compilation.rejected.empty()||graph.actions.size()!=4||graph.processors.size()!=3)return 1;
    auto source=[&](size_t index)->const auto&{return graph.actions.at(index).inputs.at(0);};
    if(source(1).processor!=source(2).processor||source(0).processor==source(3).processor)return 2;
    if(source(0).processor->channel.motion==source(3).processor->channel.motion)return 3;
    const auto& shared=*source(1).processor->channel.motion;
    if(!shared.poses.empty()||shared.flat.dead[0]!=5)return 4;
    if(source(1).pose->config.threshold_deg!=23||source(2).pose->config.threshold_deg!=36)return 5;
    using namespace core::behavior;
    auto distance=[&](size_t index){
        MotionState processor;
        RouteState target;
        Observation frame;
        frame.gyro[0]=std::numbers::pi;
        auto& config=*source(index).processor->channel.motion;
        processor.update(config,frame,0,ms);
        ActionSignal action;
        action.include(processor.update(config,frame,.01,11*ms).value());
        return target.mouse(graph.actions.at(index).outputs.at(0).route,action,11*ms,{true,.01}).y;
    };
    if(std::abs(distance(0)-90)>1e-9||std::abs(distance(3)-180)>1e-9)return 6;
    return 0;
}
