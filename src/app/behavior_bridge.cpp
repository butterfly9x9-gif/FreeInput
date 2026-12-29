// C interface for the recording host. Everything crosses by value; ownership
// of arrays and event callbacks stays with the caller for the call duration.
#include "core/behavior/digital.h"
#include <algorithm>
namespace {
using namespace mapper::core::behavior;
struct InputRow {
    Slot action, channel, kind, exclusive, duration_ms;
    int lower, upper;
    Slot order, any, member_start, member_count;
};
struct OutputRow {Slot action, target, latch, hz; int notches;};
static_assert(sizeof(InputRow)==44 && sizeof(OutputRow)==20);
using Report = void (*)(Time,Slot,int,int);
struct Recorder final : Sink {
    Report report;
    explicit Recorder(Report callback):report(callback){}
    void emit(Event e) override {report(e.at,e.target,e.down?1:0,e.notches);}
};
}
#ifdef _WIN32
#define FI_API extern "C" __declspec(dllexport)
#else
#define FI_API extern "C"
#endif

FI_API DigitalRuntime* fi_digital_create_v1(Slot actions,Slot channels,Slot targets,
        const InputRow* inputs,Slot ni,const OutputRow* outputs,Slot no,const Slot* members,Slot nm) noexcept {
    if(!inputs || !outputs || !ni || !no || ni>4096 || no>4096 || (nm && !members) || nm>65536)return nullptr;
    try {
        Plan p{actions,channels,targets};
        for(const auto& r:std::span(inputs,ni)){
            if(r.member_start>nm || r.member_count>nm-r.member_start || r.order>2)return nullptr;
            Input in{r.action,r.channel,Gesture(r.kind),r.exclusive!=0,r.duration_ms*ms,r.lower,r.upper};
            in.chord={mapper::core::chord_condition::Mode(r.order),
                r.any?mapper::core::chord_condition::Match::Any:mapper::core::chord_condition::Match::All,
                r.order?in.duration:0};
            if(r.member_count)in.members.assign(members+r.member_start,members+r.member_start+r.member_count);
            p.inputs.push_back(std::move(in));
        }
        for(const auto& r:std::span(outputs,no))p.outputs.push_back({r.action,r.target,r.latch!=0,r.hz,r.notches});
        return new DigitalRuntime(std::move(p));
    }catch(...){return nullptr;}
}
FI_API void fi_digital_destroy_v1(DigitalRuntime* instance) noexcept { delete instance; }
FI_API Time fi_digital_deadline_v1(DigitalRuntime* instance) noexcept {
    return instance->deadline().value_or(0);
}
FI_API int fi_digital_step_v1(DigitalRuntime* instance,Time t,const int* values,Slot count,int stop,Report callback) noexcept {
    if(!instance || !callback || (count && !values))return 0;
    try {
        Recorder sink(callback);
        if(stop)instance->disconnect(t,sink);
        else if(count)instance->sample(t,{values,count},sink);
        else instance->advance(t,sink);
        return 1;
    }catch(...){return 0;}
}

// Keep v1 clients compatible. Continuous outputs also need the individual
// subscriptions when the action stays down but the contributing inputs change.
FI_API int fi_digital_step_v2(DigitalRuntime* instance,Time t,const int* values,Slot count,int stop,
                              Report callback,unsigned char* active,Slot size) noexcept {
    if(!instance || size!=instance->recognized().size() || (size && !active))return 0;
    if(!fi_digital_step_v1(instance,t,values,count,stop,callback))return 0;
    const auto flags=instance->recognized();
    if(size)std::copy(flags.begin(),flags.end(),active);
    return 1;
}
