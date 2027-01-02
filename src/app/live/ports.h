#pragma once
#include "core/behavior/samples.h"
#include "core/behavior/cursor.h"
#include <memory>
#include "output/live/pad.h"
#include <string>
#include <exception>

namespace mapper::app::live {
using core::behavior::Time;
using core::behavior::ms;
namespace out=mapper::output::live;

struct Authorization {
    bool desktop{},pads{},maintenance{},feedback{},hide{},review_gravity{};
};
struct Device {
    std::string key,layout;
    bool temporary{};
    size_t keys{},axes{},hats{};
    bool operator==(const Device&)const=default;
};
struct Frame {
    core::behavior::Observation data;
    Time arrival{},sequence{};
    std::uint8_t basis{};
    // Receipt on Clock, independent of device time and paced delivery.
    Time received{};
};
enum class Read { Idle,Sample,Lost,Overflow,Changed };
enum class Attach { Connected,Missing,Changed };
struct Source {
    virtual Attach connect(const Device&,bool feedback)=0;
    virtual void arm(bool ordered)=0;
    virtual void disarm()noexcept=0;
    virtual bool lost()const noexcept=0;
    virtual Read read(unsigned wait_ms,Frame&)=0;
    virtual void disconnect()noexcept=0;
    virtual ~Source()=default;
};
struct CursorFeed {
    virtual core::behavior::Cursor latest()const noexcept=0;
    virtual ~CursorFeed()=default;
};
struct Environment {
    virtual std::unique_ptr<CursorFeed> watch_cursor(){return {};}
    virtual void lock()=0;
    virtual void unlock()=0;
    virtual void hide()=0;
    virtual void restore()=0;
    virtual void start_feedback(int slot)=0;
    virtual void stop_feedback()=0;
    virtual ~Environment()=default;
};
struct Writer {
    virtual void desktop(out::DesktopEvent)=0;
    virtual void preflight(bool maintenance)const=0;
    virtual void open(int slot,const contracts::VirtualModel&,bool maintenance)=0;
    virtual void submit(int slot,const out::Report&)=0;
    virtual void close(int slot)=0;
    virtual ~Writer()=default;
};
struct Clock {
    virtual Time now()const noexcept=0;
    virtual ~Clock()=default;
};
struct Statistics {
    Time generation{},frames{},desktop_events{},reports{},samples{},discarded_moves{};
    Time disconnects{},overflows{},failures{},cleanup_errors{},pauses{};
    std::array<char,256> detail{};
    void record_exception()noexcept{
        const char* message="unknown failure";
        try{throw;}
        catch(const std::exception& e){message=e.what();}
        catch(...){}
        size_t i=0;
        for(;i+1<detail.size()&&message[i];++i)detail[i]=message[i];
        detail[i]=0;
    }
};
template<class F> bool attempt(Statistics& stats,F&& f)noexcept{
    try{f();return true;}catch(...){stats.record_exception();++stats.cleanup_errors;return false;}
}
}
