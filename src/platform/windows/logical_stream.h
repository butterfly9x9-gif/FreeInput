#pragma once
// Single owner for discovery/open/read/close. Transport callbacks publish snapshots
// only. The editor never controls the translator or assigns sample timestamps.
#define NOMINMAX
#include "platform/windows/platform_services.h"
#include "app/windows_sources.h"
#include "app/behavior_delivery.h"
#include "platform/windows/hid_field_values.h"
#include "platform/windows/logical_identity.h"
#undef DeviceCapabilities
#include "input/translator_catalog.h"
#include "input/native_state.h"
#include "input/generic_hid.h"
#include "input/input_description.h"
#include "input/standard_input_session.h"
#include "app/input_transport_policy.h"
#include "input/joycon_pair.h"
#include <atomic>
#include <deque>
#include <sstream>
#include <mutex>
#include <condition_variable>

namespace fi_stream {
using namespace mapper;
namespace win=platform::windows;
using Frame=input::UnifiedPhysicalInputFrame;
struct Choice {
    size_t first;
    std::optional<size_t> second;
};
struct Discovery {
    input::TranslatorCatalog catalog;
    input::NativeStateDriver native;
    input::GenericHidDriver generic;
    input::ProtocolRegistry registry;
    win::SteadyDeadlineServices clock;
    decltype(win::input::make_win32_hid_api()) api=win::input::make_win32_hid_api();
    app::LogicalSources sources;
    std::vector<Choice> choices;
    Discovery(){
        catalog.register_with(registry);
        registry.add(generic);
        registry.add(native);
        sources=app::discover_windows_logical_sources(*api,clock,registry,win::make_hidp_field_values,
            win::hid_physical_instance_id,win::make_win32_xinput_api(),win::input::win32_usb_companion_factory());
        for(size_t i=0;i<sources.devices.size();++i){
            const auto& d=sources.devices[i];
            if(!d.primary)continue;
            // Digitizers and laptop trackpads can also declare multiple axes.
            if(d.driver_id=="generic-hid" && !(d.identity.usage_page==1 &&
                (d.identity.usage==4||d.identity.usage==5||d.identity.usage==8)))continue;
            choices.push_back({i,{}});
        }
        for(size_t i=0;i<sources.devices.size();++i)if(sources.devices[i].primary)
            for(size_t j=0;j<sources.devices.size();++j)if(sources.devices[j].primary &&
                sources.devices[i].physical_id!=sources.devices[j].physical_id &&
                input::compatible_joycon_pair(role(i),role(j)))choices.push_back({i,j});
    }
    auto& endpoint(size_t i) { return sources.endpoints[*sources.devices[i].primary]; }
    input::ProtocolDriver::PairRole role(size_t i){
        auto& c=endpoint(i).candidate;
        auto m=registry.select(c);
        return m.driver?m.driver->pair_role(c):input::ProtocolDriver::PairRole{};
    }
};
using Scan=std::shared_ptr<Discovery>;
struct Stream {
    Scan scan;
    std::mutex lock;
    std::atomic_bool terminal{};
    std::optional<input::JoyConPair> pair;
    // Fail closed on backlog rather than coalescing away a release edge.
    using Clock=std::chrono::steady_clock;
    static std::uint64_t now(){return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();}
    struct Report {Frame frame;std::uint64_t receipt;};
    std::deque<Report> reports,pending;
    // The monitor has an independent consumer. Never collapse physical
    // reports before the recorder and sensor timeline have seen them.
    app::BehaviorDelivery monitor;
    bool gap{};
    std::uint64_t segment{},measurement{};
    std::vector<int> buttons,axes,hats;
    std::vector<double> points;
    double motion[6]{};
    std::unique_ptr<app::BehaviorDelivery> delivery;
    std::condition_variable ready;
    bool armed{},feedback{},overflow{},preview{true};
    void enqueue(const Frame& f){
        if(armed){
            if(reports.size()>=512){armed=false;overflow=true;}
            else reports.push_back({f,now()});
            ready.notify_one();
        }
        if(!preview)return;
        if(pending.size()>=512){
            pending.clear();
            gap=true;
        }
        pending.push_back({f,now()});
    }
    // One reader, independent of arm/disarm and of output pacing.
    int observe(app::BehaviorDelivery::Step& step){
        for(;;){
            Report report;
            {
                std::lock_guard guard(lock);
                if(gap){
                    monitor={};gap=false;
                    segment=measurement=0;
                    return -2;
                }
                if(!monitor.empty())break;
                if(pending.empty())return 0;
                report=std::move(pending.front());
                pending.pop_front();
            }
            monitor.prepare(report.frame,report.receipt);
        }
        auto t=now();
        step=monitor.pop(monitor.due(t),t);
        if(step.fresh){segment=step.segment;measurement=step.measurement;}
        else{step.segment=segment;step.measurement=measurement;}
        return 1;
    }
    std::vector<std::unique_ptr<app::ReadOnlyTransport>> guards;
    std::vector<std::unique_ptr<input::StandardInputSession>> sessions;
    ~Stream(){ for(auto& s:sessions)s->close(); }
    bool start(size_t index){
        auto& e=scan->endpoint(index);
        const auto match=scan->registry.select(e.candidate);
        if(!match.driver||!e.transport)return false;
        auto& guard=guards.emplace_back(std::make_unique<app::ReadOnlyTransport>(e.transport,match.driver,
            match.driver->required_capabilities(),feedback?match.driver:nullptr,
            scan->sources.devices[index].identity.bus,feedback));
        auto& s=sessions.emplace_back(std::make_unique<input::StandardInputSession>(*guard,scan->clock,scan->registry));
        return s->open(e.candidate,[this,id=e.instance](const Frame& f){
            if(!f.valid)return;
            std::lock_guard guard(lock);
            if(!pair){enqueue(f);return;}
            Frame out;
            if(pair->feed(id,f,out)==input::PairFeedStatus::Published)enqueue(out);
        },[this]{terminal=true;ready.notify_all();});
    }
    bool open(Choice c){
        if(c.second){
            auto member=[&](size_t i){
                const auto& d=scan->sources.devices[i];
                return input::PairMember{scan->endpoint(i).instance,d.identity,d.physical_id};
            };
            pair.emplace(member(c.first),member(*c.second),input::DeviceIdentity{.usage_page=1,.usage=5});
            if(!pair->valid())return false;
        }
        return start(c.first)&&(!c.second||start(*c.second));
    }
};
// IDs are opaque bytes. Never put raw device paths in the WebView or workspace.
inline std::string hex(const std::string& id){
    std::string out;
    for(unsigned char c:id){out+="0123456789abcdef"[c>>4];out+="0123456789abcdef"[c&15];}
    return out;
}
inline bool transient(const std::string& id){return id.starts_with("hid-session-")||id.starts_with("xinput-slot-");}
struct Identity {
    std::string key,driver;
    bool temporary;
    int vendor,product,bus;
    mapper::input::DeviceCapabilities caps;
};
inline Identity describe(Discovery& s,Choice c){
    const auto& d=s.sources.devices[c.first];
    const auto& candidate=s.endpoint(c.first).candidate;
    auto desc=input::inspect_input(s.registry,candidate);
    auto caps=desc.hid?desc.capabilities:candidate.device.capabilities;
    auto key=hex(d.id);
    bool slot=transient(d.id);
    if(c.second){
        const auto& r=s.sources.devices[*c.second];
        key+="."+hex(r.id);
        slot|=transient(r.id);
        auto b=input::inspect_input(s.registry,s.endpoint(*c.second).candidate).capabilities;
        caps.button_count+=b.button_count;caps.axis_count+=b.axis_count;caps.hat_count+=b.hat_count;
    }
    return {key,c.second?"joycon-pair":d.driver_id,slot,d.identity.vendor_id,d.identity.product_id,int(d.identity.bus),caps};
}
inline void capabilities(std::ostream& o,const input::DeviceCapabilities& c){
    o<<",\"buttons\":"<<c.button_count<<",\"axes\":"<<c.axis_count<<",\"hats\":"<<c.hat_count
     <<",\"gyro\":"<<(c.gyro?"true":"false")<<",\"accel\":"<<(c.accel?"true":"false")<<",\"contacts\":"<<c.touch_contacts;
}
inline void arm(Stream* s,int enabled){
    std::lock_guard guard(s->lock);
    s->reports.clear();s->overflow=false;
    s->delivery.reset();
    try{if(enabled==2)s->delivery=std::make_unique<app::BehaviorDelivery>();}
    catch(...){enabled=0;}
    s->armed=enabled!=0;
    s->ready.notify_all();
}
inline int read_frame(Stream* s,int wait_ms,Frame& f,app::BehaviorDelivery::Step& step,bool& ordered){
        if(s->terminal)return -1;
        if(wait_ms<0){
            ordered=true;
            auto status=s->observe(step);
            if(status!=1)return status;
            f=std::move(step.frame);
        }else{
            // Arm, wait and disarm are serialized by LiveOutput's single pump.
            auto limit=Stream::Clock::now()+std::chrono::milliseconds(wait_ms);
            ordered=bool(s->delivery);
            for(;;){
                std::unique_lock guard(s->lock);
                if(!s->armed||s->terminal)return -1;
                if(ordered&&!s->delivery->empty()){
                    auto now=Stream::now(),due=s->delivery->due(now);
                    if(due>now){
                        if(Stream::Clock::now()>=limit)return 0;
                        auto until=Stream::Clock::time_point(std::chrono::duration_cast<Stream::Clock::duration>(std::chrono::nanoseconds(due)));
                        s->ready.wait_until(guard,std::min(until,limit),[&]{return !s->armed||s->terminal.load();});
                        continue;
                    }
                    step=s->delivery->pop(due,now);
                    f=std::move(step.frame);
                    break;
                }
                if(!s->ready.wait_until(guard,limit,[&]{return !s->armed||s->terminal.load()||!s->reports.empty();}))return 0;
                if(!s->armed||s->terminal)return -1;
                auto report=std::move(s->reports.front());s->reports.pop_front();
                guard.unlock();
                if(!ordered){f=std::move(report.frame);break;}
                s->delivery->prepare(report.frame,report.receipt);
            }
        }
        return 1;
}

}
