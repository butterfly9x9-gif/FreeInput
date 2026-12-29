// Instrumented ABI 20009 peer. Never linked to the runtime or a device SDK.
#include "output/live/report.h"
#include <string>
#include <cstring>
using namespace mapper::output::live;
#define API extern "C" __declspec(dllexport)
namespace {
std::string events;
bool fail{},miss_close{};
bool open[2]{};
}
API const char* live_test_events(){return events.c_str();}
API void live_test_miss_close(){miss_close=true;}
API void live_test_fail(){fail=true;}
API int mapper_hm203_version(){return 20009;}
API int mapper_hm203_count(){return 0;}
API int mapper_hm203_catalog_directory(const char*){return 0;}
API int mapper_hm203_entry(int,char*,int){return -1;}
API int mapper_hm203_descriptor(int,std::uint8_t*,int){return -1;}
API int mapper_hm203_can_control(int,std::uint16_t,std::uint16_t,int){return -1;}
API int mapper_hm203_feedback_sink(void(*)(int,std::uint8_t,std::uint8_t,void*),void*){return 0;}
API int mapper_hm203_feedback_snapshot(std::int64_t*,std::int64_t*,std::int64_t*){return 0;}
API int mapper_hm203_last_error(char* bytes,int capacity){
    if(capacity<5)return -1;
    std::memcpy(bytes,"mock",4);return 4;
}
API int mapper_hm203_motion_status(int,char*,int){return 0;}
API int mapper_hm203_open(int i,const char* name,const char*,int consent){
    if(consent!=1||i<0||i>1||open[i]||std::strcmp(name,i?"dualsense-edge":"xbox-one-original"))return -2;
    open[i]=true;events+=i?"D":"X";return 0;
}
API int mapper_hm203_submit(int i,const Field* fields,int n,const SensorSample*,int samples,int reset){
    if(i<0||i>1||!open[i]||samples)return -4;
    if(reset){
        if(n!=6)return -5;
        for(int j=0;j<n;++j)if(fields[j].kind!=2||fields[j].normalized!=(j<4?.5f:0.f))return -6;
        events+=i?"d":"x";return 0;
    }
    events+=i?"B":"A";
    if(fail&&i){fail=false;return -7;}
    if(n==6)return 0;
    return n==7&&fields[6].page==9&&fields[6].usage==(i?3:1)?0:-8;
}
API int mapper_hm203_close(int i){
    if(i<0||i>1||!open[i])return -3;
    if(miss_close){miss_close=false;return -3;}
    open[i]=false;events+=i?"2":"1";return 0;
}
