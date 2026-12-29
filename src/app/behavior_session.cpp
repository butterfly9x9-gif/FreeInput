#include "app/behavior_output.h"
#include "config/behavior_plan.h"
#include <cstring>
#ifdef _WIN32
#define FI_EXPORT extern "C" __declspec(dllexport)
#else
#define FI_EXPORT extern "C"
#endif
namespace {
using namespace mapper::core::behavior;
using mapper::app::DeliveredSession;
struct WireEvent {
    Time at,measurement,segment;
    Slot port;
    int flags,notches,id0,id1,reserved;
    double x,y,gx,gy,gz,ax,ay,az,x0,y0,x1,y1,matched_interval;
};
static_assert(sizeof(WireEvent)==152);
using SinkFn=void(*)(const WireEvent*);
void message(char* out,int size,const char* what){
    if(out&&size>0){
        auto count=std::min(size_t(size-1),std::strlen(what));
        std::memcpy(out,what,count);out[count]=0;
    }
}
}
FI_EXPORT DeliveredSession* fi_session_create_v1(const char* payload,char* error,int size) noexcept{
    if(!payload){message(error,size,"missing behavior plan");return nullptr;}
    try{return new DeliveredSession(mapper::config::compile_behavior(payload));}
    catch(const std::exception& e){message(error,size,e.what());return nullptr;}
    catch(...){return nullptr;}
}
FI_EXPORT void fi_session_close_v1(DeliveredSession* session) noexcept{delete session;}
FI_EXPORT Time fi_session_deadline_v1(DeliveredSession* session) noexcept{return session->deadline();}
FI_EXPORT int fi_session_delivered_v1(DeliveredSession* session,Time at) noexcept{
    try{session->delivered(at);return 1;}catch(...){return 0;}
}
FI_EXPORT int fi_session_step_v1(DeliveredSession* session,Time now,int flags,Time measurement,Time segment,
    const int* keys,int nk,const int* axes,int na,const int* hats,int nh,
    const double* motion,const double* points,int np,const int* manual,int nm,
    SinkFn report,char* error,int size) noexcept{
    try{
        if(!session||!report||nk<0||na<0||nh<0||nm<0||np<0||np>256||!motion||
           (nk&&!keys)||(na&&!axes)||(nh&&!hats)||(np&&!points)||(nm&&!manual))return 0;
        std::array<Finger,256> fingers;
        for(int i=0;i<np;i++)fingers[i]={points[i*3],points[i*3+1],int(points[i*3+2])};
        Observation f{measurement,{keys,size_t(nk)},{axes,size_t(na)},{hats,size_t(nh)},
            {motion[0],motion[1],motion[2]},{motion[3],motion[4],motion[5]},
            {fingers.data(),size_t(np)},(flags&4)!=0,segment};
        session->step(now,(flags&1)?&f:nullptr,{manual,size_t(nm)},flags&2,[&](const Change& e){
            auto a=e.contacts[0].value_or(Finger{0,0,-1}),b=e.contacts[1].value_or(Finger{0,0,-1});
            WireEvent out{e.at,e.measurement,e.segment,e.port,int(e.down)|e.motion<<1|e.surface<<2|e.click<<3,
                e.notches,a.id,b.id,0,e.value.x,e.value.y,e.gyro[0],e.gyro[1],e.gyro[2],e.accel[0],e.accel[1],e.accel[2],
                a.x,a.y,b.x,b.y,e.matched_interval};
            report(&out);
        });
        if(!(flags&8))session->delivered(now); // synchronous replay
        return 1;
    }catch(const std::exception& e){message(error,size,e.what());return 0;}
    catch(...){return 0;}
}
