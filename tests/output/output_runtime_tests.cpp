#include "output/runtime.h"
#include "core/core.h"
#include "../core/gyro_calibration_fixture.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace mapper;
using namespace mapper::output;
using namespace mapper::core;
namespace {
constexpr std::uint64_t ms=1'000'000;
void check(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
struct Fake final: SessionAdapter {
    Capabilities caps{all_families,64,16,4};
    Status open_result{Status::Ok}, submit_result{Status::Ok}, drain_result{Status::Ok};
    std::vector<Delivery> deliveries;
    std::vector<char> lifecycle;
    RequestHandler requests;
    std::mutex mutex;
    std::condition_variable wake;
    bool gate{}, entered{}, released{}, cancelled{};
    std::thread::id submit_thread;
    Status open() override { lifecycle.push_back('o'); return open_result; }
    Capabilities capabilities() const override { return caps; }
    Status submit_delivery(const Delivery& d) override {
        std::unique_lock lock(mutex); submit_thread=std::this_thread::get_id(); entered=true; wake.notify_all();
        if(gate) wake.wait(lock,[&]{return released || cancelled;});
        if(cancelled) return Status::Cancelled;
        if(submit_result!=Status::Ok) return submit_result;
        deliveries.push_back(d); lifecycle.push_back('s'); return Status::Ok;
    }
    Status drain(std::chrono::milliseconds) override { lifecycle.push_back('d'); return drain_result; }
    void cancel() noexcept override { std::lock_guard lock(mutex); cancelled=true; wake.notify_all(); }
    void close() noexcept override { lifecycle.push_back('c'); }
    bool set_request_handler(RequestHandler r) override {
        if(!caps.target_requests) return false; requests=std::move(r); return true;
    }
    void wait_entered() { std::unique_lock lock(mutex); check(wake.wait_for(lock,std::chrono::seconds(3),[&]{return entered;}),"worker failed to enter adapter"); }
    void release() { std::lock_guard lock(mutex); released=true; wake.notify_all(); }
};
TargetProfile target(const std::shared_ptr<Fake>& a,Families mask=all_families) { return {{{1,mask,a}}}; }
Admission send(OutputRuntime& r,const UnifiedOutputFrame& f,FramePolicy policy=FramePolicy::Normal) {
    auto a=r.enqueue(f,policy); check(a.status==Status::Ok && a.delivery_id,"frame not admitted"); return a;
}
input::UnifiedPhysicalInputFrame input_frame(std::uint64_t seq,std::uint64_t time,bool held=true) {
    input::UnifiedPhysicalInputFrame f; f.identity={0x1234,0x5678,1,1,5,0,input::Bus::Usb};
    f.valid=true; f.sequence=seq; f.timestamp_ns=time; f.capabilities={43,10,3,true,true,0};
    f.buttons.assign(43,false); for(auto b:{3,7,42}) f.buttons[b]=held;
    f.axes.assign(10,0); f.axes[9]=20000; f.hats.assign(3,0); f.hats[2]=held?2:0;
    input::SensorSample s; s.timestamp_ns=time; s.source_identity=f.identity;
    s.source_report_sequence=seq; s.source_arrival_timestamp_ns=time; s.gyro={1,0,0};
    f.sensor_samples={s}; f.sensor_timestamp_ns=time; return f;
}
BasicBinding button(BindingId id,std::size_t source,TargetKind kind,std::size_t target) { return {id,{SourceKind::Button,source},{kind,target}}; }
bool event(const UnifiedOutputFrame& f,EventKind k,std::uint16_t code,bool pressed) {
    return std::any_of(f.events.begin(),f.events.end(),[&](auto e){return e.kind==k && e.code==code && e.pressed==pressed;});
}
double motion_x(const std::vector<Delivery>& ds) {
    double x{}; for(const auto& d:ds) for(auto e:d.frame.events) if(e.kind==EventKind::MouseMotion) x+=e.x; return x;
}
void core_integration() {
    auto a=std::make_shared<Fake>(); OutputRuntime r(16,WorkerMode::External); check(r.start(target(a))==Status::Ok,"start");
    BasicProfile p{{},{},{button(1,42,TargetKind::Button,4),{2,{SourceKind::Axis,9},{TargetKind::Axis,2}},
        button(3,42,TargetKind::Keyboard,30),button(4,7,TargetKind::Keyboard,30),
        button(5,7,TargetKind::MouseButton,1),{6,{SourceKind::Hat,2},{TargetKind::Hat,0}}}};
    CoreProcessor c(p);
    send(r,c.process(input_frame(1,0),1));
    auto f=input_frame(2,ms); f.buttons[42]=false; send(r,c.process(f,1));
    f=input_frame(3,2*ms,false); send(r,c.process(f,1));
    check(r.finish(c.shutdown())==Status::Ok,"final release admission/drain");
    check(a->deliveries.size()==4 && a->lifecycle.back()=='c' && a->lifecycle[a->lifecycle.size()-2]=='d',"final delivered before close");
    auto& ds=a->deliveries;
    check(ds[0].frame.buttons[4] && ds[0].frame.axes[2]==20000 && ds[0].frame.hats[0]==2,"state routing");
    check(event(ds[0].frame,EventKind::Keyboard,30,true) && event(ds[0].frame,EventKind::MouseButton,1,true),"desktop press");
    check(!event(ds[1].frame,EventKind::Keyboard,30,false),"Output reimplemented ownership");
    check(event(ds[2].frame,EventKind::Keyboard,30,false) && event(ds[2].frame,EventKind::MouseButton,1,false),"ordered releases");
    check(!ds.back().frame.buttons[4] && ds.back().frame.axes[2]==0,"final virtual release");
    for(std::size_t i=0;i<ds.size();++i) check(ds[i].id==i+1,"delivery order");
}
void lifecycle_core_frames() {
    auto a=std::make_shared<Fake>(); OutputRuntime r(16,WorkerMode::External); r.start(target(a));
    auto gated=button(1,42,TargetKind::Keyboard,20); gated.condition.layer=1;
    BasicProfile p{{},{},{gated,button(2,42,TargetKind::Button,0)},false,{{1,{SourceKind::Button,7},LayerMode::Momentary}}};
    CoreProcessor c(p); send(r,c.process(input_frame(1,0),1));
    auto f=input_frame(2,ms); f.buttons[7]=false; send(r,c.process(f,1));
    send(r,c.set_binding_enabled(2,false),FramePolicy::Barrier);
    send(r,c.replace_profile({{},{},{button(3,42,TargetKind::Keyboard,21)}}),FramePolicy::Barrier);
    send(r,c.disconnect({f.identity,1}),FramePolicy::Barrier);
    send(r,c.reset(),FramePolicy::Barrier); send(r,c.shutdown(),FramePolicy::Barrier);
    check(r.shutdown()==Status::Ok && a->deliveries.size()==7,"lifecycle frames lost");
    check(event(a->deliveries[1].frame,EventKind::Keyboard,20,false),"Layer release");
    check(!a->deliveries[2].frame.buttons[0],"binding disable release");
    check(event(a->deliveries[3].frame,EventKind::Keyboard,21,true) && event(a->deliveries[4].frame,EventKind::Keyboard,21,false),"replacement/disconnect events");
}
void temporal_gyro() {
    auto a=std::make_shared<Fake>(); OutputRuntime r(8,WorkerMode::External); r.start(target(a));
    auto tap=button(1,3,TargetKind::Keyboard,10); tap.condition.mode=TemporalMode::Tap;
    auto hold=button(2,3,TargetKind::Keyboard,11); hold.condition.mode=TemporalMode::Hold;
    BasicBinding g{3,{SourceKind::Gyro,0},{TargetKind::MouseMotion,0}}; g.gyro=GyroConfig{{},{},0,1,1,1,100,100,100*ms};
    CoreProcessor c(BasicProfile{{},{},{tap,hold,g}});
    mapper::test::calibrate_stationary(c,[](auto seq,auto time){
        auto still=input_frame(seq,time,false);still.sensor_samples[0].gyro={};return still;
    },1,0,10*ms,1);
    constexpr auto base=1001*ms;
    send(r,c.process(input_frame(102,base),1)); send(r,c.process(input_frame(103,base+5*ms),1));
    send(r,c.process(input_frame(104,base+10*ms,false),1)); // 1 count, plus whole short click
    send(r,c.process(input_frame(105,base+20*ms),1)); // another count
    send(r,c.advance_time(base+270*ms)); send(r,c.process(input_frame(106,base+280*ms,false),1));
    send(r,c.shutdown(),FramePolicy::Barrier); check(r.shutdown()==Status::Ok,"temporal drain");
    unsigned taps{},tapUps{},down{},up{};bool held{};
    for(const auto& delivery:a->deliveries) {
        const auto& f=delivery.frame;
        if(event(f,EventKind::Keyboard,10,true))++taps;
        if(event(f,EventKind::Keyboard,10,false))++tapUps;
        for(const auto& e:f.events)if(e.kind==EventKind::Keyboard && e.code==11) {
            check(e.pressed!=held,"Hold reordered or duplicated");held=e.pressed;
            ++(e.pressed?down:up);
        }
    }
    check(taps==1 && tapUps==1 && down==1 && up==1 && !held,"Tap or Hold lost");
    check(motion_x(a->deliveries)==2,"relative delta lost / residual lost / timer reintegrated");
}
UnifiedOutputFrame state(std::uint64_t seq,std::int16_t axis,bool button=false,std::uint8_t hat=0) {
    UnifiedOutputFrame f; f.valid=true; f.sequence=seq; f.source_timestamp_ns=seq*ms;
    f.buttons={button}; f.axes={axis}; f.hats={hat}; return f;
}
void queue_policy() {
    auto a=std::make_shared<Fake>(); OutputRuntime r(3,WorkerMode::External); r.start(target(a));
    send(r,state(1,10)); send(r,state(2,20));
    check(r.stats().depth==1 && r.stats().coalesced==1,
          "stale undelivered analog state coalesces before queue capacity");
    send(r,state(3,30)); send(r,state(4,40)); check(r.stats().depth==1 && r.stats().coalesced==3,"newest-state tail collapse");
    send(r,state(5,50,true)); send(r,state(6,60,true)); send(r,state(7,70,true));
    check(r.stats().depth==2,"digital boundary crossed");
    auto click=state(8,80,true); click.events={{EventKind::Keyboard,9,true,0,0},{EventKind::Keyboard,9,false,0,0}};
    send(r,click);
    auto motion=state(9,90,true); motion.events={{EventKind::MouseMotion,0,false,.25f,-.5f}};
    check(r.enqueue(motion).status==Status::Backpressure,"full relative motion silently lost");
    check(r.pump_one(),"worker pump"); send(r,motion);
    check(r.enqueue(state(10,100,false)).status==Status::Backpressure,"digital release silently accepted/dropped");
    check(r.pump_one(),"second pump"); send(r,state(10,100,false),FramePolicy::Barrier);
    check(r.shutdown()==Status::Ok,"queue drain");
    auto& ds=a->deliveries;
    check(ds.size()==5 && ds[0].frame.sequence==4 && ds[1].frame.sequence==7 && ds[2].frame.events.size()==2,"queue order");
    check(ds[3].frame.events[0].x==.25f && ds[3].frame.events[0].y==-.5f && !ds[4].frame.buttons[0],"motion/release overwritten");
    auto s=r.stats(); check(s.accepted==10 && s.delivered==5 && s.coalesced==5 && s.cancelled==0 && s.backpressure==2,"accounting");
    auto b=std::make_shared<Fake>(); OutputRuntime barriers(1,WorkerMode::External); barriers.start(target(b));
    send(barriers,state(1,1),FramePolicy::Barrier);
    check(barriers.enqueue(state(2,2)).status==Status::Backpressure,"barrier coalesced");
    check(barriers.shutdown()==Status::Ok && b->deliveries.size()==1,"barrier drain");
    auto last=std::make_shared<Fake>(); OutputRuntime final(1,WorkerMode::External); final.start(target(last));
    send(final,state(1,1,true));
    check(final.finish(state(1,0,false))==Status::Ok && last->deliveries.size()==2 && !last->deliveries.back().frame.buttons[0],
          "full queue lost final release before close"); // repeated source sequence is valid lifecycle metadata
}
void routing_capabilities() {
    auto pad=std::make_shared<Fake>(),desktop=std::make_shared<Fake>();
    auto virtuals=family(Family::Buttons)|family(Family::Axes)|family(Family::Hats);
    pad->caps.families=virtuals; desktop->caps.families=all_families^virtuals;
    OutputRuntime r(2,WorkerMode::External); check(r.start({{{10,virtuals,pad},{20,all_families^virtuals,desktop}}})==Status::Ok,"routing start");
    auto f=state(1,10,true); f.events={{EventKind::Action,50,true,0,0},{EventKind::Keyboard,3,true,0,0},{EventKind::MouseMotion,0,false,1,2}};
    send(r,f); check(r.shutdown()==Status::Ok,"multi-route drain");
    check(pad->deliveries[0].frame.events.empty() && desktop->deliveries[0].frame.buttons.empty() && desktop->deliveries[0].frame.events.size()==3,"family leak");
    check(pad->deliveries[0].id==desktop->deliveries[0].id,"lost complete boundary across routes");
    auto unsupported=std::make_shared<Fake>(); unsupported->caps.families=virtuals;
    OutputRuntime bad; check(bad.start(target(unsupported))==Status::Unsupported && unsupported->lifecycle.back()=='c',"cap mismatch accepted");
    auto openfail=std::make_shared<Fake>(); openfail->open_result=Status::Error;
    auto good=std::make_shared<Fake>(); OutputRuntime rollback;
    check(rollback.start({{{1,virtuals,good},{2,all_families^virtuals,openfail}}})==Status::Error && good->lifecycle.back()=='c',"partial start not rolled back");
    OutputRuntime limited(2,WorkerMode::External); auto only=std::make_shared<Fake>(); limited.start(target(only,virtuals));
    check(limited.enqueue(f).status==Status::Invalid,"unrouted event ignored");
    auto invalid=state(1,10); invalid.hats[0]=16; check(limited.enqueue(invalid).status==Status::Invalid,"bad Hat");
    invalid=state(1,10); invalid.buttons.resize(65); check(limited.enqueue(invalid).status==Status::Invalid,"capacity truncation");
    limited.shutdown();
    OutputRuntime split;
    check(split.start({{{1,family(Family::Keyboard),std::make_shared<Fake>()},
                        {2,family(Family::MouseMotion),std::make_shared<Fake>()}}})==Status::Unsupported,
          "cross-adapter ordered events accepted/reordered");
    auto feedback=std::make_shared<Fake>(); feedback->caps.target_requests=true;
    check(feedback->set_request_handler([](const TargetRequest& q) { return TargetResponse{Status::Ok,q.bytes}; }),"feedback seam");
    check(feedback->requests({TargetRequestKind::Feature,1,{2,3}}).bytes==std::vector<std::uint8_t>{2,3},"target protocol request");
    // The same Runtime can replace adapters without changing Core configuration.
    auto substitute=std::make_shared<Fake>(); OutputRuntime replaced(2,WorkerMode::External);
    check(replaced.start(target(substitute))==Status::Ok,"alternate adapter start");
    send(replaced,f); check(replaced.shutdown()==Status::Ok && substitute->deliveries[0].frame.events.size()==3,"alternate adapter data");
}
void backend_errors() {
    for(auto error:{Status::Error,Status::Disconnected}) {
        auto a=std::make_shared<Fake>(); a->submit_result=error; OutputRuntime r(3,WorkerMode::External); r.start(target(a));
        send(r,state(1,1)); send(r,state(2,2),FramePolicy::Barrier);
        check(r.flush(std::chrono::seconds(1))==error,"backend failure hidden");
        check(r.enqueue(state(3,3)).status==error && r.stats().failure.delivery_id==1 && r.stats().delivered==0,"continued after failed submit");
        check(r.shutdown()==error && a->deliveries.empty(),"release falsely confirmed");
    }
    auto a=std::make_shared<Fake>(); a->drain_result=Status::Error; OutputRuntime r(1,WorkerMode::External); r.start(target(a));
    send(r,state(1,0),FramePolicy::Barrier); check(r.shutdown()==Status::Error,"drain failure hidden");
    auto cancelled=std::make_shared<Fake>(); OutputRuntime stop(2,WorkerMode::External); stop.start(target(cancelled));
    send(stop,state(1,1)); send(stop,state(2,0),FramePolicy::Barrier);
    check(stop.shutdown(ShutdownMode::Cancel)==Status::Cancelled && stop.stats().cancelled==2 && cancelled->deliveries.empty(),"cancel pretended delivered");
    // Cross-target transaction cannot be physically rolled back: report exact
    // failed target/ticket, stop, and never retry the already submitted prefix.
    auto pad=std::make_shared<Fake>(),desktop=std::make_shared<Fake>(); desktop->submit_result=Status::Disconnected;
    auto virtuals=family(Family::Buttons)|family(Family::Axes)|family(Family::Hats);
    OutputRuntime partial(2,WorkerMode::External); partial.start({{{1,virtuals,pad},{2,all_families^virtuals,desktop}}});
    auto f=state(1,1); f.events={{EventKind::Keyboard,1,true,0,0}}; send(partial,f);
    check(partial.shutdown()==Status::Disconnected && pad->deliveries.size()==1 && desktop->deliveries.empty() &&
          partial.stats().failure.target==2 && partial.stats().failure.delivery_id==1,"partial target failure hidden/retried");
    auto lost=std::make_shared<Fake>(); lost->submit_result=Status::Disconnected;
    OutputRuntime final(1,WorkerMode::External); final.start(target(lost)); send(final,state(1,1,true));
    check(final.finish(state(2,0,false))==Status::Disconnected && lost->deliveries.empty(),"finish falsely confirmed lost release");
}
void deterministic_delivery() {
    const auto replay=[] {
        auto a=std::make_shared<Fake>(); OutputRuntime r(2,WorkerMode::External); r.start(target(a));
        for(std::uint64_t i=1;i<=8;++i) {
            auto f=state(i,std::int16_t(i),i%2);
            f.events={{EventKind::Keyboard,7,i%2!=0,0,0},{EventKind::MouseMotion,0,false,float(i)/4,-float(i)/8}};
            send(r,f); r.pump_one();
        }
        r.shutdown(); return a->deliveries;
    };
    const auto a=replay(),b=replay(); check(a.size()==b.size(),"replay delivery count");
    for(std::size_t i=0;i<a.size();++i) {
        check(a[i].id==b[i].id && a[i].frame.buttons==b[i].frame.buttons && a[i].frame.axes==b[i].frame.axes,"replay state");
        for(std::size_t j=0;j<a[i].frame.events.size();++j) check(a[i].frame.events[j].pressed==b[i].frame.events[j].pressed &&
            a[i].frame.events[j].x==b[i].frame.events[j].x && a[i].frame.events[j].y==b[i].frame.events[j].y,"replay event/delta");
    }
}
void real_worker() {
    auto a=std::make_shared<Fake>(); a->gate=true; OutputRuntime r(1); r.start(target(a));
    send(r,state(1,10)); a->wait_entered();
    send(r,state(2,0),FramePolicy::Barrier);
    check(r.enqueue(state(3,1)).status==Status::Backpressure,"threaded backlog unbounded");
    check(r.flush(std::chrono::milliseconds(0))==Status::Timeout,"in-flight flush falsely ready");
    a->release(); check(r.shutdown()==Status::Ok && a->deliveries.size()==2,"thread drain/join");
    check(a->submit_thread!=std::this_thread::get_id(),"backend submitted on producer");
    auto blocked=std::make_shared<Fake>(); blocked->gate=true; OutputRuntime cancel(1); cancel.start(target(blocked));
    send(cancel,state(1,0)); blocked->wait_entered();
    check(cancel.shutdown(ShutdownMode::Drain,std::chrono::milliseconds(0))==Status::Timeout,"timeout not reported");
    check(blocked->deliveries.empty() && cancel.stats().delivered==0 && blocked->lifecycle.back()=='c',"cancelled worker not joined/closed");
}
void hid_field_queue() {
    auto sink=std::make_shared<Fake>();sink->caps.families=family(Family::HidFields);
    OutputRuntime r(2,WorkerMode::External);
    check(r.start(target(sink,family(Family::HidFields)))==Status::Ok,"HID field route start");
    const HidOutputSelector button{0,{0x09,1,1,0,{{0x01,0x05,0}}}};
    const HidOutputSelector axis{0,{0x01,0x30,2,0,{{0x01,0x05,0}}}};
    const HidOutputSelector sensor{0,{0x20,0x457,0,0,{{0x20,0x76,0}}}};
    const auto frame=[&](std::uint64_t sequence,int analog,int digital){
        UnifiedOutputFrame f;f.valid=true;f.sequence=sequence;
        f.hid_fields={{axis,HidOutputKind::Axis,analog},{button,HidOutputKind::Button,digital},
                      {sensor,HidOutputKind::Sensor,analog*1000}};
        return f;
    };
    send(r,frame(1,10,0));send(r,frame(2,20,0));
    check(r.stats().coalesced==1,"old profile axis state queued without coalescing");
    send(r,frame(3,30,1));
    check(r.enqueue(frame(4,40,0)).status==Status::Backpressure,"profile button release crossed queue boundary");
    check(r.pump_one(),"profile state pump");send(r,frame(4,40,0));
    check(r.shutdown()==Status::Ok && sink->deliveries.size()==3 &&
          sink->deliveries[0].frame.hid_fields[0].value==20 &&
          sink->deliveries[0].frame.hid_fields[2].value==20000 &&
          sink->deliveries[1].frame.hid_fields[1].value==1 &&
          sink->deliveries[2].frame.hid_fields[1].value==0,
          "profile field state or digital edge lost");
    auto touch_sink=std::make_shared<Fake>();touch_sink->caps.families=family(Family::HidFields);
    OutputRuntime touch(2,WorkerMode::External);
    check(touch.start(target(touch_sink,family(Family::HidFields)))==Status::Ok,"touch route start");
    const HidOutputSelector contact_id{0,{0x0d,0x51,0,0,{{0x0d,0x05,0},{0x0d,0x22,0}}}};
    const HidOutputSelector position{0,{1,0x30,0,0,{{0x0d,0x05,0},{0x0d,0x22,0}}}};
    auto touch_frame=[&](int id,int x){
        UnifiedOutputFrame f;f.valid=true;
        f.hid_fields={{contact_id,HidOutputKind::Axis,id},{position,HidOutputKind::Axis,x}};
        return f;
    };
    send(touch,touch_frame(100,1));send(touch,touch_frame(100,2));
    check(touch.stats().coalesced==1,"touch position could not coalesce within one contact");
    send(touch,touch_frame(200,3));
    check(touch.shutdown()==Status::Ok && touch_sink->deliveries.size()==2 &&
          touch_sink->deliveries[0].frame.hid_fields[0].value==100 &&
          touch_sink->deliveries[1].frame.hid_fields[0].value==200,
          "new touch contact identity was coalesced away");
}
void timed_sensor_history_queue() {
    auto sink=std::make_shared<Fake>();sink->caps.families=family(Family::HidFields);
    OutputRuntime r(2,WorkerMode::External);
    check(r.start(target(sink,family(Family::HidFields)))==Status::Ok,"sensor route start");
    const HidOutputSelector sensor{0,{0x20,0x457,0,0,{{0x20,0x76,0}}}};
    const HidOutputSelector button{0,{9,1,1,0,{{1,5,0}}}};
    const auto frame=[&](int seq,int pressed) {
        UnifiedOutputFrame f;f.valid=true;f.sequence=seq;
        f.hid_fields={{sensor,HidOutputKind::Sensor,seq},{button,HidOutputKind::Button,pressed}};
        HidOutputSensorSample sample{};sample.target=sensor;sample.micro_si=seq;
        sample.timestamp_ns=std::uint64_t(seq)*ms;sample.host_arrival_ns=sample.timestamp_ns;
        f.hid_sensor_samples.push_back(sample);
        quaternion_motion::Result q{};q.timestamp_ns=sample.timestamp_ns;q.host_arrival_ns=sample.host_arrival_ns;
        q.clock_segment=1;q.trajectory_segment=1;q.motion_id=1;q.imu.gyro_rad_s.x=seq;f.quaternion_motion_samples.push_back(q);return f;
    };
    send(r,frame(1,0));send(r,frame(2,0));
    check(r.stats().depth==1 && r.stats().coalesced==1,"sensor history blocks absolute-state coalescing");
    send(r,frame(3,1));
    check(r.enqueue(frame(4,0)).status==Status::Backpressure,"sensor history crossed button edge");
    check(r.pump_one(),"sensor pump");send(r,frame(4,0));
    check(r.shutdown()==Status::Ok && sink->deliveries.size()==3 &&
          sink->deliveries[0].frame.hid_sensor_samples.size()==2 &&
          sink->deliveries[0].frame.quaternion_motion_samples.size()==2 &&
          sink->deliveries[0].frame.quaternion_motion_samples[0].imu.gyro_rad_s.x==1 &&
          sink->deliveries[0].frame.quaternion_motion_samples[1].imu.gyro_rad_s.x==2 &&
          sink->deliveries[0].frame.hid_sensor_samples[0].micro_si==1 &&
          sink->deliveries[0].frame.hid_sensor_samples[1].micro_si==2 &&
          sink->deliveries[1].frame.hid_fields[1].value==1 &&
          sink->deliveries[2].frame.hid_fields[1].value==0,
          "sensor history order or button edge lost");
    auto bounded_sink=std::make_shared<Fake>();bounded_sink->caps.families=family(Family::HidFields);
    OutputRuntime bounded(1,WorkerMode::External);
    check(bounded.start(target(bounded_sink,family(Family::HidFields)))==Status::Ok,"bounded sensor route start");
    for(int i=1;i<=96;++i)send(bounded,frame(i,0));
    check(bounded.enqueue(frame(97,0)).status==Status::Backpressure,
          "full IMU history silently discarded or crossed capacity");
    check(bounded.pump_one(),"bounded sensor pump");
    send(bounded,frame(97,0));
    check(bounded.shutdown()==Status::Ok && bounded_sink->deliveries.size()==2 &&
          bounded_sink->deliveries[0].frame.quaternion_motion_samples.size()==96 &&
          bounded_sink->deliveries[0].frame.hid_sensor_samples.size()==96 &&
          bounded_sink->deliveries[1].frame.quaternion_motion_samples.size()==1 &&
          bounded_sink->deliveries[1].frame.quaternion_motion_samples[0].imu.gyro_rad_s.x==97,
          "bounded IMU history lost samples during explicit retry");
}
}
void paced_age_policy() {
    struct Guarded final:SessionAdapter {
        unsigned moves{};
        Status open() override{return Status::Ok;}
        Capabilities capabilities() const override{auto c=Capabilities{all_families,64,16,4};c.guarded_events=true;return c;}
        Status submit_delivery(const Delivery& d) override{for(const auto& e:d.frame.events){auto decision=d.control.before(e);if(decision.status!=Status::Ok)return decision.status;if(decision.submit){++moves;d.control.complete(e,Status::Ok);}}return Status::Ok;}
        Status drain(std::chrono::milliseconds) override{return Status::Ok;}
        void cancel() noexcept override{}void close() noexcept override{}
    };
    auto sink=std::make_shared<Guarded>();std::uint64_t now=1'000'000'000;
    OutputRuntime runtime(6,WorkerMode::External,[&]{return now;});
    check(runtime.start({{{1,all_families,sink,{8*ms,100*ms}}}})==Status::Ok,"paced motion budget starts");
    for(unsigned i=0;i<3;++i){UnifiedOutputFrame f;f.valid=true;f.sequence=i+1;f.ordered_sensor_step=true;
        f.sensor_delivery_time=SensorDeliveryTime{1,1,i*50'000'000ULL/9,50'000'000/9,i*50'000'000ULL/9};f.events.push_back({EventKind::MouseMotion,0,false,1,0});
        check(runtime.enqueue(f,FramePolicy::Normal,runtime.capture_origin()).status==Status::Ok,"paced motion admitted with real origin");}
    for(unsigned i=0;i<3;++i){now=1'000'000'000+i*50'000'000ULL/9;check(runtime.pump_one(),"paced motion deadline");}
    check(sink->moves==3&&runtime.stats().events.motion_expired==0,"intentional 11 ms batch wait does not expire third mouse sample");
    UnifiedOutputFrame late;late.valid=true;late.sequence=4;late.ordered_sensor_step=true;
    late.sensor_delivery_time=SensorDeliveryTime{1,1,50'000'000/3,50'000'000/9,0};late.events.push_back({EventKind::MouseMotion,0,false,1,0});
    now=1'000'000'000+50'000'000/3;check(runtime.enqueue(late,FramePolicy::Normal,runtime.capture_origin()).status==Status::Ok,"late fixture admitted");
    now+=30*ms;check(runtime.pump_one()&&sink->moves==3&&runtime.stats().events.motion_expired==1,"real excess queue delay still expires stale motion");
    check(runtime.shutdown()==Status::Ok,"paced budget drains");
}
void paced_samples() {
    auto sink=std::make_shared<Fake>();std::uint64_t now=1'000'000'000;
    OutputRuntime runtime(12,WorkerMode::External,[&]{return now;});
    check(runtime.start(target(sink))==Status::Ok,"paced output starts");
    const auto sample=[&](unsigned n){UnifiedOutputFrame f;f.valid=true;f.sequence=n+1;f.ordered_sensor_step=true;
        f.sensor_delivery_time=SensorDeliveryTime{7,1,n*50'000'000ULL/9,50'000'000/9};return f;};
    for(unsigned n=0;n<3;++n)send(runtime,sample(n));
    check(runtime.pump_one()&&!runtime.pump_one(),"first sample only; no immediate triple submit");
    for(unsigned n=1;n<9;++n){
        if(n%3==0)for(unsigned j=n;j<n+3;++j)send(runtime,sample(j));
        now=1'000'000'000+n*50'000'000ULL/9-1;
        check(!runtime.pump_one(),"sample not sent before its clock deadline");
        ++now;check(runtime.pump_one()&&!runtime.pump_one(),"one sample exactly at each 180 Hz deadline");
    }
    check(sink->deliveries.size()==9&&runtime.stats().paced_samples==9,"all three batches retain independent timed output");
    for(unsigned i=1;i<9;++i)check(sink->deliveries[i].dequeued_ns-sink->deliveries[i-1].dequeued_ns>=5'555'555&&sink->deliveries[i].dequeued_ns-sink->deliveries[i-1].dequeued_ns<=5'555'556,"steady 60-to-180 Hz conversion, including batch boundaries");
    for(unsigned n=9;n<12;++n)send(runtime,sample(n));
    now+=50*ms;check(runtime.pump_one()&&!runtime.pump_one(),"delayed worker does not burst overdue samples");
    now+=50'000'000/9+1;check(runtime.pump_one()&&!runtime.pump_one(),"re-anchored stream resumes sample cadence");
    check(runtime.shutdown(ShutdownMode::Cancel)==Status::Cancelled,"stop cancels a future scheduled sample");
    check(sink->deliveries.size()==11&&runtime.stats().cancelled==1,"cancelled sample is never submitted later");
    auto threaded=std::make_shared<Fake>();OutputRuntime real(8);
    check(real.start(target(threaded))==Status::Ok,"real paced worker starts");
    for(unsigned n=0;n<6;++n)send(real,sample(n));
    check(real.shutdown()==Status::Ok&&threaded->deliveries.size()==6,"real worker drains timed samples");
    std::uint64_t minimum=UINT64_MAX,maximum=0;
    for(unsigned n=1;n<6;++n){const auto gap=threaded->deliveries[n].dequeued_ns-threaded->deliveries[n-1].dequeued_ns;minimum=std::min(minimum,gap);maximum=std::max(maximum,gap);}
    check(minimum>=2'777'777,"real worker never drains queued samples in an immediate burst");
    std::cout<<"paced_worker target_hz=180 min_gap_ns="<<minimum<<" max_gap_ns="<<maximum<<" real_hardware=NOT_RUN\n";
}
int main() {
    try { paced_age_policy(); paced_samples(); core_integration(); lifecycle_core_frames(); temporal_gyro(); queue_policy(); routing_capabilities(); backend_errors(); deterministic_delivery(); real_worker(); hid_field_queue(); timed_sensor_history_queue();
        std::cout<<"Output Foundation PASS: Core -> bounded Runtime -> Session Adapter, order/events/drain/cancel\n"; return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
