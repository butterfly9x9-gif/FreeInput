#pragma once
#include "app/live/worker.h"
#include <iostream>
#include <set>
#include <functional>
#include <stdexcept>
#include <cstdlib>

#define VERIFY(x) do {if(!(x)){std::cerr<<__FILE__<<":"<<__LINE__<<" "<<#x<<"\n";std::exit(1);}}while(false)
namespace test {
using namespace mapper::app::live;
namespace core=mapper::core;
using K=out::Kind;
using G=core::behavior::Gesture;
constexpr Authorization allowed{true,true,true,false,false};
inline core::planning::Action key_action(std::vector<std::string> names,G gesture=G::Press){
    using namespace core;
    auto owner=std::make_shared<planning::Processor>();
    owner->owner="operation";owner->operation=planning::Operation::Gestures;
    owner->channel.source.parts[0].field=behavior::Field::Button;
    planning::Action a;
    a.id="jump";
    planning::Input input{};
    input.processor=owner;input.binding="input";input.slot="press";
    input.rule.gesture=gesture;input.rule.duration=120*ms;
    a.inputs.push_back(input);
    for(auto name:names){
        planning::Output target{};
        target.binding=target.endpoint=name;
        a.outputs.push_back(target);
    }
    return a;
}
inline core::execution::Program program(std::vector<std::string> names={"keyboard/4","mouse/2","pad/xbox/a","pad/dse/fn-l","pad/dse/b"},G gesture=G::Press){
    using namespace core;
    auto compiled=planning::compile("profile",{key_action(std::move(names),gesture)});
    VERIFY(compiled.rejected.empty());
    return execution::lower(compiled.graph);
}
struct Host final:Source,Writer,Environment,Clock {
    Time t=ms,latency{};
    Device device{"source","layout",false,1};
    std::atomic_bool cancel{},paused{};
    bool locked{},connected{},armed{},hidden{},feedback{},bad_shape{};
    int key=0;
    Time segment=1;
    std::vector<std::string> log;
    std::vector<out::DesktopEvent> desktop_log;
    std::vector<std::pair<int,out::Report>> reports;
    std::set<int> slots;
    std::set<std::string> errors;
    std::function<void(Frame&)> measurement;
    std::function<std::unique_ptr<CursorFeed>()> monitor;
    std::unique_ptr<CursorFeed> watch_cursor()override{return monitor?monitor():nullptr;}
    Read read_state=Read::Sample;
    Attach availability=Attach::Connected;
    void record(std::string s){
        log.push_back(s);
        if(errors.contains(s))throw std::runtime_error(s);
    }
    Time now()const noexcept override{return t;}
    void lock()override{VERIFY(!locked);record("lock");locked=true;}
    void unlock()override{VERIFY(slots.empty()&&!hidden&&!connected&&!feedback);record("unlock");locked=false;}
    void hide()override{hidden=true;record("hide");}
    void restore()override{record("restore");hidden=false;}
    void start_feedback(int slot)override{VERIFY(slot==0&&connected&&armed);feedback=true;record("feedback");}
    void stop_feedback()override{VERIFY(connected);record("mute");feedback=false;}
    Attach connect(const Device& selection,bool)override{
        VERIFY(locked&&selection==device);record("connect");connected=true;return availability;
    }
    void arm(bool)override{VERIFY(connected);armed=true;record("arm");}
    void disarm()noexcept override{armed=false;}
    bool lost()const noexcept override{return read_state==Read::Lost;}
    void disconnect()noexcept override{VERIFY(!armed&&!feedback);connected=false;}
    Read read(unsigned wait,Frame& f)override{
        VERIFY(wait<=16&&armed);
        if(read_state==Read::Idle)t+=wait*ms;
        f.arrival=f.data.measurement=t;f.data.segment=segment;
        if(!bad_shape)f.data.keys={&key,1};
        f.data.motion=false;
        if(measurement)measurement(f);
        return read_state;
    }
    void desktop(out::DesktopEvent e)override{
        VERIFY(locked);
        record(std::string(e.down?"down":"up")+std::to_string(e.code));
        desktop_log.push_back(e);
        t+=latency;
    }
    void preflight(bool maintenance)const override{
        if(!maintenance)throw std::invalid_argument("missing consent");
    }
    void open(int slot,const mapper::contracts::VirtualModel&,bool maintenance)override{
        VERIFY(locked&&maintenance);record("open"+std::to_string(slot));VERIFY(slots.insert(slot).second);
    }
    void submit(int slot,const out::Report& r)override{
        VERIFY(slots.contains(slot));record(std::string(r.reset?"zero":"send")+std::to_string(slot));
        reports.emplace_back(slot,r);
    }
    void close(int slot)override{record("close"+std::to_string(slot));VERIFY(slots.erase(slot)==1);}
    void tick(Pump& p,int value,int advance=1){
        key=value;t+=advance*ms;p.poll(cancel,paused);
    }
    void clean()const{VERIFY(!locked&&!connected&&!armed&&!feedback&&!hidden&&slots.empty());}
};
}
