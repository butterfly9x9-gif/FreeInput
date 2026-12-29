#pragma once
#include "app/sample_schedule.h"
#include "output/sample_pacer.h"
#include <deque>

namespace mapper::app {
// One logical device per armed session. Producer queues raw standard reports;
// this object runs on the output worker, outside the UI polling path.
class BehaviorDelivery {
    using Frame=input::UnifiedPhysicalInputFrame;
    using Time=std::uint64_t;
    using Timing=std::optional<core::SensorDeliveryTime>;
public:
    struct Step {
        Frame frame;
        Timing schedule;
        Time receipt{},measurement{},segment{};
        bool fresh{};
        input::SensorTiming basis{};
    };
private:
    input::SensorSampleStream<unsigned> timeline_;
    output::SamplePacer pacer_;
    std::deque<Step> steps_;
    std::optional<std::pair<unsigned,unsigned>> selected_;
    std::array<float,3> gravity_{};
    void extract(Step& next){
        auto& f=next.frame;
        auto readings=input::normalize_hid_sensors(f);
        for(const auto& r:readings){
            if(!std::ranges::all_of(r.present,[](bool v){return v;}))continue;
            if(r.kind==input::HidSensorReading::Kind::Accel){gravity_=r.si;continue;}
            std::pair<unsigned,unsigned> key{r.collection_index,r.report_id};
            if(!selected_)selected_=key;
            if(key!=*selected_||next.fresh)continue;
            f.gyro=r.si;next.fresh=true;next.basis=r.timing;
            next.measurement=r.measurement_time?r.measurement_time->timestamp_ns:r.timestamp_ns;
            next.segment=r.measurement_time?r.measurement_time->segment:0;
        }
        if(next.fresh)f.accel=gravity_;
        else if(readings.empty()&&!f.sensor_samples.empty()){
            auto& sample=f.sensor_samples.front();
            next.fresh=true;next.basis=sample.timing;
            next.measurement=sample.measurement_time?sample.measurement_time->timestamp_ns:sample.timestamp_ns;
            next.segment=sample.measurement_time?sample.measurement_time->segment:0;
        }
    }
public:
    bool empty()const{return steps_.empty();}
    void prepare(const Frame& f,Time receipt){
        if(!empty())throw std::logic_error("undelivered motion steps");
        for(auto& report:timeline_.ready_reports(f,0)){
            auto parts=timeline_.split_steps(report,0);
            if(parts.empty()){steps_.push_back({report,{},receipt});continue;}
            Timing previous;
            for(auto& part:parts){
                auto timing=delivery_schedule(timeline_,0u,part,parts.size()>1,f.timestamp_ns-report.timestamp_ns,previous);
                auto& next=steps_.emplace_back(Step{std::move(part.frame),timing,receipt});
                extract(next);
                previous=timing;
            }
        }
    }
    Time due(Time now)const{
        const auto& item=steps_.front();
        return item.schedule?pacer_.deadline(*item.schedule,now,item.receipt):now;
    }
    Step pop(Time due,Time now){
        auto value=std::move(steps_.front());steps_.pop_front();
        if(value.schedule)pacer_.commit(*value.schedule,due,now);
        return value;
    }
};
}
