#include "freeinput/sources.h"
#include "platform/windows/live/calibration_link.h"
#include "platform/windows/live/source.h"
#include "input/active_contacts.h"
#include "platform/windows/preview_frame.h"
#include "app/live/gravity_probe.h"
#include <set>

namespace live=mapper::platform::windows::live;
struct fi_scan_v1 {
    fi_stream::Scan scan=std::make_shared<fi_stream::Discovery>();
    std::vector<live::Entry> entries=live::enumerate(*scan);
    std::string json=live::describe_sources(entries);
};
struct fi_source_v1 : fi_stream::Stream {
    mapper::app::live::GravityProbe gravity;
    mapper::app::live::Device device;
    mapper::app::live::CalibrationRef calibration=std::make_shared<mapper::app::live::ConnectionCalibration>();
    bool accel_rejected{},reading{},gyro{};
};
fi_scan_v1* fi_sources_scan_v1(){
    try{
        auto scan=std::make_unique<fi_scan_v1>();
        std::set<std::string> ids;
        for(const auto& e:scan->entries)if(!ids.insert(e.device.key).second)return nullptr;
        return scan.release();
    }catch(...){return nullptr;}
}
void fi_sources_free_v1(fi_scan_v1* scan){delete scan;}
const char* fi_sources_list_v1(const fi_scan_v1* scan){return scan?scan->json.c_str():nullptr;}
fi_source_v1* fi_sources_open_v1(const fi_scan_v1* scan,const char* key){
    if(!scan||!key)return nullptr;
    try{
        for(const auto& e:scan->entries)if(e.device.key==key){
            auto s=std::make_unique<fi_source_v1>();
            s->device=e.device;
            s->gyro=e.identity.caps.gyro;
            s->scan=scan->scan;
            if(s->open(e.choice))return s.release();
        }
    }catch(...){}
    return nullptr;
}
int fi_sources_calibration_v1(fi_source_v1* s,fi_calibration_v1* c){
    if(!s||!c||s->reading||c->link.use_count()!=1)return 0;
    try{
        c->link->attach(s->device,fi_stream::Stream::now());
        s->calibration=c->link;
        return 1;
    }catch(...){return 0;}
}
int fi_sources_recalibrate_v1(fi_source_v1* s){
    if(!s||!s->gyro||s->terminal||s->calibration->zero.manual())return 0;
    s->calibration->zero.begin(fi_stream::Stream::now());
    return 1;
}
void fi_sources_close_v1(fi_source_v1* s){delete s;}
int fi_sources_arm_v1(fi_source_v1* s,int mode){
    if(!s||mode<FI_DISARM||mode>FI_TIMED_REPORTS)return 0;
    try{
        fi_stream::arm(s,mode);
        return s->armed==(mode!=FI_DISARM);
    }catch(...){return 0;}
}
using fi_stream::Frame;
namespace app=mapper::app;
int fi_sources_poll_v1(fi_source_v1* s,int wait_ms,fi_frame_v1* view){
    if(!s||!view||wait_ms<0)return -1;
    try{
        Frame f;app::BehaviorDelivery::Step step;bool ordered=false;
        int status=read_frame(s,wait_ms,f,step,ordered);
        if(status<=0)return status;
        s->buttons.assign(f.buttons.begin(),f.buttons.end());
        s->axes.assign(f.axes.begin(),f.axes.end());
        s->hats.assign(f.hats.begin(),f.hats.end());
        s->points.clear();
        mapper::input::active_contacts(f.touch,[&](double x,double y,int id){s->points.insert(s->points.end(),{x,y,double(id)});});
        for(int i=0;i<3;i++){s->motion[i]=f.gyro[i];s->motion[i+3]=f.accel[i];}
        *view={f.timestamp_ns,step.measurement,step.segment,f.sequence,!ordered||step.fresh,int(step.basis),
            int(s->buttons.size()),int(s->axes.size()),int(s->hats.size()),int(s->points.size()/3),
            s->buttons.data(),s->axes.data(),s->hats.data(),s->motion,s->points.data()};
        return 1;
    }catch(...){return -1;}
}
const char* fi_sources_read_v1(fi_source_v1* s){
    if(!s)return nullptr;
    try{
        thread_local std::string json;
        Frame f;app::BehaviorDelivery::Step step{};bool ordered=false;
        auto status=read_frame(s,-1,f,step,ordered);
        s->reading=true;
        auto& zero=s->calibration->zero;
        if(status==-2){zero.interrupt();return R"({"discontinuity":true})";}
        if(status<0){zero.disconnect();return nullptr;}
        if(!status){zero.advance(fi_stream::Stream::now());return "";}
        if(f.capabilities.gyro&&step.fresh)
            zero.sample({f.gyro[0],f.gyro[1],f.gyro[2]},
                        {f.accel[0],f.accel[1],f.accel[2]},step.measurement,step.segment,step.receipt);
        if(f.capabilities.gyro&&f.capabilities.accel&&step.fresh&&!s->accel_rejected){
            s->accel_rejected=s->gravity.observe({f.gyro[0],f.gyro[1],f.gyro[2]},
                {f.accel[0],f.accel[1],f.accel[2]},step.measurement,step.segment)==app::live::Gravity::Rejected;
        }
        json=fi_stream::preview_json(f,step,ordered,s->accel_rejected,zero.status());
        return json.c_str();
    }catch(...){return nullptr;}
}
