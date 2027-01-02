#include "app/live/pump.h"
#include <algorithm>

namespace mapper::app::live {
Pump::Pump(core::execution::Program p,Device device,Clock& clock,Source& s,Environment& e,Writer& w):
    clock_(clock),source_(s),env_(e),device_(std::move(device)),session_(std::make_unique<core::execution::Session>(std::move(p),&holds_)),
    delivery_(w,status_.stats,session_->program().names.ports),sampling_(session_->program().sampling()){
    sensors_.reset(status_.sensors,sampling_.gravity,sampling_.processed);
}
// Pausing has already released all held events. Swap only the signal
// processor, keeping device ownership, calibration and the output ledger.
bool Pump::retune(core::execution::Program program) noexcept{
    if(status_.state!=State::Paused)return false;
    const auto& names=session_->program().names;
    if(names.actions!=program.names.actions||names.ports!=program.names.ports||
       names.targets!=program.names.targets)return false;
    const auto caps=program.sampling();
    if(caps.gravity!=sampling_.gravity||caps.processed!=sampling_.processed||
       (status_.sensors.gravity_blocked()&&!caps.independent))return false;
    try{
        auto next=std::make_unique<core::execution::Session>(std::move(program),&holds_);
        next->set_gravity_available(!status_.sensors.gravity_blocked());
        session_.swap(next);
        sampling_=caps;
        return true;
    }catch(...){return false;}
}
void Pump::check_gravity(){
    const auto& sensors=status_.sensors;
    if(sensors.gravity_blocked()&&!sampling_.independent)
        throw std::runtime_error(sensors.gravity==Gravity::Unconfirmed?
            "ACCEL_UNVERIFIED: insufficient movement or missing samples":"ACCEL_UNUSABLE: gravity unavailable");
    session_->set_gravity_available(!sensors.gravity_blocked());
}
void Pump::start(Authorization auth){
    if(status_.state!=State::Prepared)return;
    auth_=auth;
    try{
        stage_=Reason::Permission;
        delivery_.authorize(auth_);
        connect(false,auth.review_gravity);
    }catch(...){exception();}
}
void Pump::connect(bool paused,bool review){
    stage_=Reason::Lease;
    env_.lock();status_.locked=true;
    stage_=Reason::Input;
    connected_=true; // disconnect also owns a partially opened pair
    switch(source_.connect(device_,auth_.feedback)){
    case Attach::Missing:lost(Reason::Missing);return;
    case Attach::Changed:fail(Reason::Layout);return;
    case Attach::Connected:break;
    }
    sensors_.reset(status_.sensors,sampling_.gravity,sampling_.processed);
    if(!sensors_.verify(status_.sensors,clock_,source_)){lost(Reason::Lost);return;}
    // The first start may wait for a decision. Reconnects verify afresh,
    // without inheriting consent or waiting for an unattended host.
    if(review&&status_.sensors.gravity_blocked()){status_.state=State::Review;return;}
    finish_connect(paused);
}
bool Pump::resolve_gravity(bool allow,bool paused){
    if(status_.state!=State::Review)return false;
    status_.sensors.allow_unverified=allow;
    try{finish_connect(paused);return true;}
    catch(...){exception();return false;}
}
void Pump::finish_connect(bool paused){
    check_gravity();
    ++status_.stats.generation;
    stage_=Reason::Environment;
    if(auth_.hide){hidden_=true;env_.hide();status_.visibilityHeld=true;}
    stage_=Reason::Output;
    delivery_.open(auth_.maintenance);
    sensors_.connected(status_.sensors,clock_.now());
    // Reconnect the monitor even while editing. No mapping reports may
    // enter the session until an explicit resume.
    if(paused)enter_pause();
    else arm();
    status_.retry_at=0;
}
void Pump::enter_pause(){
    stage_=Reason::Input;
    if(status_.sensors.sampling()&&status_.state!=State::Active)source_.arm(true);
    status_.state=State::Paused;
    status_.reason=Reason::None;
}
void Pump::arm(){
    stage_=Reason::Input;
    // During calibration the ordered reader already owns the sensor clock.
    // Resuming must not interrupt its candidate or restart the hardware.
    const bool sampling=status_.state==State::Paused&&status_.sensors.sampling();
    resume_at_=sampling?clock_.now():0;
    if(!sampling)source_.arm(sampling_.ordered);
    if(sampling_.cursor)cursor_feed_=env_.watch_cursor();
    sensors_.resume(clock_.now());
    status_.state=State::Active;
    status_.reason=Reason::None;
}
bool Pump::silence(bool closing)noexcept{
    if(connected_&&(closing||!status_.sensors.sampling()))source_.disarm();
    auto& stats=status_.stats;
    bool done=true;
    if(feedback_){
        feedback_=!attempt(stats,[&]{env_.stop_feedback();});
        done&=!feedback_;
    }
    // The physical ledger is independent of the logical stop: a failed
    // transform or allocation must never prevent key-up or neutralization.
    done&=delivery_.release(closing);
    cursor_feed_.reset();
    cursor_=core::behavior::Cursor::Unavailable;
    done&=attempt(stats,[&]{
        auto now=clock_.now();
        holds_.clear(now);session_->stop(now);
    });
    anchor_=origin_=previous_=healthy_=0;segment_.reset();
    return done;
}
bool Pump::cleanup()noexcept{
    bool done=silence(true);
    if(connected_&&!feedback_){source_.disconnect();connected_=false;}
    if(hidden_){
        hidden_=!attempt(status_.stats,[&]{env_.restore();});
        if(!hidden_)status_.visibilityHeld=false;
        done&=!hidden_;
    }
    if(done&&status_.locked)
        status_.locked=!attempt(status_.stats,[&]{env_.unlock();});
    if(done&&!status_.locked)return true;
    status_.state=State::Cleanup;
    return false;
}
bool Pump::stop()noexcept{
    if(status_.state==State::Stopped)return true;
    status_.retry_at=0;
    if(!cleanup()){status_.reason=Reason::Release;return false;}
    status_.state=State::Stopped;
    return true;
}
void Pump::exception()noexcept{
    status_.stats.record_exception();
    fail(stage_);
}
void Pump::fail(Reason r)noexcept{
    status_.reason=r;++status_.stats.failures;
    status_.retry_at=0;
    if(cleanup())status_.state=State::Failed;
}
void Pump::lost(Reason r){
    sensors_.disconnect(status_.sensors);
    status_.reason=r;
    if(r==Reason::Overflow)++status_.stats.overflows;
    if(r==Reason::Lost)++status_.stats.disconnects;
    if(device_.temporary){fail(Reason::Temporary);return;}
    if(status_.retries>=3){fail(r);return;}
    if(!cleanup())return;
    sensors_.reset(status_.sensors,sampling_.gravity,sampling_.processed);
    status_.state=State::Waiting;
    status_.retry_at=clock_.now()+(1000*ms<<status_.retries++);
}
bool Pump::recalibrate(){
    if(status_.state!=State::Paused||!sampling_.processed||status_.sensors.calibration==Calibration::Collecting)return false;
    try{
        stage_=Reason::Input;
        if(!status_.sensors.sampling())source_.arm(true);
        sensors_.begin(status_.sensors,clock_.now());
        return true;
    }catch(...){exception();return false;}
}
void Pump::collect(){
    Frame f;
    const auto result=source_.read(16,f);
    if(result==Read::Changed){fail(Reason::Layout);return;}
    if(result==Read::Lost||result==Read::Overflow){lost(result==Read::Lost?Reason::Lost:Reason::Overflow);return;}
    sensors_.collect(status_.sensors,result==Read::Sample?&f.data:nullptr,clock_.now(),f.received);
    check_gravity();
    if(!status_.sensors.sampling())source_.disarm();
}
void Pump::pause(bool value){
    if(value&&status_.state==State::Active){
        ++status_.stats.pauses;
        if(!silence(false)){fail(Reason::Release);return;}
        try{enter_pause();}catch(...){exception();}
    }else if(!value&&status_.state==State::Paused){
        try{arm();}catch(...){exception();}
    }
}
void Pump::consume(Frame* f,Time now){
    out::Stamp stamp{};
    if(f){
        if(f->data.keys.size()!=device_.keys||f->data.axes.size()!=device_.axes||f->data.hats.size()!=device_.hats){
            fail(Reason::Layout);return;
        }
        if(!healthy_)healthy_=now;
        if(now-healthy_>=10000*ms)status_.retries=0;
        if(segment_&&*segment_!=f->data.segment){
            holds_.clear(now);
            if(!delivery_.release(false)){fail(Reason::Release);return;}
            // Delivery already neutralized every port. Discard the logical
            // releases here so the next frame cannot issue a second key-up.
            session_->stop(now);
            origin_=0;
        }
        segment_=f->data.segment;
        ++status_.stats.frames;
        stamp={f->arrival,status_.stats.generation,f->sequence,f->basis};
        if(!sampling_.ordered&&f->arrival){
            if(!origin_||f->arrival<origin_){origin_=f->arrival;anchor_=now;}
            now=std::max(previous_,anchor_+std::min(now-anchor_,f->arrival-origin_));
        }
        if(auth_.feedback&&!feedback_){
            stage_=Reason::Environment;
            feedback_=true;env_.start_feedback(0);
        }
    }
    previous_=now;
    holds_.expire(now);
    stage_=Reason::Input;
    const auto changes=session_->step(now,f?&f->data:nullptr,cursor_);
    stage_=Reason::Output;
    delivery_.send(changes,stamp);
    holds_.delivered(clock_.now());
}
void Pump::poll(const std::atomic_bool& cancel,const std::atomic_bool& paused){
    if(cancel)return;
    if(status_.state==State::Paused&&source_.lost()){lost(Reason::Lost);return;}
    pause(paused);
    try{
        if(status_.state==State::Waiting&&clock_.now()>=status_.retry_at)connect(paused.load());
        if(status_.state==State::Paused&&status_.sensors.sampling()){collect();return;}
        if(status_.state!=State::Active||cancel||paused)return;
        auto due=session_->deadline();
        auto hold=holds_.deadline();
        if(hold&&(!due||hold<due))due=hold;
        auto now=clock_.now();
        auto wait=!due?16u:due<=now?0u:unsigned(std::min<Time>(16,(due-now+ms-1)/ms));
        stage_=Reason::Input;
        Frame frame;
        auto result=source_.read(wait,frame);
        if(cancel)return;
        if(result==Read::Changed){fail(Reason::Layout);return;}
        if(result==Read::Lost||result==Read::Overflow){
            lost(result==Read::Lost?Reason::Lost:Reason::Overflow);return;
        }
        if(paused){pause(true);return;}
        now=clock_.now();
        const auto before=status_.sensors.gravity;
        if(sampling_.gravity||sampling_.processed)
            sensors_.feed(status_.sensors,result==Read::Sample?&frame.data:nullptr,now,frame.received);
        const bool changed=before!=status_.sensors.gravity;
        if(changed)check_gravity();
        // Queued, paced IMU reports still count for calibration, but the
        // buttons and motion in an editor report must never reach the game.
        if(result==Read::Sample&&frame.received&&frame.received<resume_at_)return;
        const auto previous_cursor=cursor_;
        if(cursor_feed_)cursor_=cursor_feed_->latest();
        if(result==Read::Sample)consume(&frame,now);
        else if(changed||previous_cursor!=cursor_||(due&&now>=due))consume(nullptr,now);
    }catch(...){exception();}
}
}
