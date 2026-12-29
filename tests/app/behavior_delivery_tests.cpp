#include "app/behavior_delivery.h"
#include <iostream>

using namespace mapper;
int main(){
    app::BehaviorDelivery stream;
    input::UnifiedPhysicalInputFrame report;
    report.valid=true;report.buttons={true,false};
    for(unsigned packet=0;packet<3;packet++){
        report.timestamp_ns=100'000'000+15'000'000*packet;
        report.sequence=packet+1;
        report.sensor_samples.clear();
        for(unsigned i=0;i<3;i++){
            input::SensorSample s;
            s.timestamp_ns=report.timestamp_ns+5'000'000*i;
            s.timing=input::SensorTiming::DeviceClockAnchored;
            s.measurement_time=input::SensorMeasurementTime{1'000'000+15'000'000*packet+5'000'000*i,1};
            s.gyro={1,2,3};s.accel={4,5,6};
            report.sensor_samples.push_back(s);
        }
        stream.prepare(report,report.timestamp_ns);
        auto now=report.timestamp_ns;
        for(unsigned i=0;i<3;i++){
            if(stream.empty())return 1;
            auto due=stream.due(now);
            if(due!=report.timestamp_ns+5'000'000*i)return 2;
            auto part=stream.pop(due,due);
            if(!part.fresh||part.measurement!=report.sensor_samples[i].measurement_time->timestamp_ns||
               part.segment!=1||part.frame.sensor_samples.size()!=1||part.frame.gyro[2]!=3||
               part.frame.buttons!=report.buttons)return 3;
            now=due;
        }
        if(!stream.empty())return 4;
    }
    report.sensor_samples.clear();report.timestamp_ns+=15'000'000;report.sequence++;
    stream.prepare(report,report.timestamp_ns);
    if(stream.empty()||stream.pop(0,0).fresh)return 5;
    std::cout<<"PASS: three batches, nine equal samples, ordered delivery, no synthetic motion\n";
}
