#pragma once
#include "platform/windows/logical_stream.h"
#include "input/active_contacts.h"

namespace fi_stream {
inline std::string preview_json(const Frame& f,const app::BehaviorDelivery::Step& step,bool ordered,bool accelRejected=false){
    std::ostringstream o;
    o.precision(9);
    o<<"{\"sequence\":"<<f.sequence<<",\"timeNs\":"<<f.timestamp_ns;
    if(ordered)o<<",\"ageNs\":"<<(Stream::now()-step.receipt)<<",\"motionSample\":"<<(step.fresh?"true":"false")
        <<",\"measurementNs\":"<<step.measurement<<",\"segment\":"<<step.segment
        <<",\"basis\":"<<int(step.basis);
    capabilities(o,f.capabilities);
    if(accelRejected)o<<",\"accelRejected\":true";
    auto values=[&](const char* id,const auto& items){
        o<<",\""<<id<<"\":[";
        for(size_t i=0;i<items.size();++i){if(i)o<<',';o<<+items[i];}
        o<<']';
    };
    values("keys",f.buttons);values("values",f.axes);values("directions",f.hats);
    values("angular",f.gyro);values("gravity",f.accel);
    o<<",\"touch\":[";
    bool first=true;
    input::active_contacts(f.touch,[&](double x,double y,int id){
        if(!first)o<<',';
        first=false;
        o<<'['<<x<<','<<y<<','<<id<<']';
    });
    o<<"]}";
    return o.str();
}
}
