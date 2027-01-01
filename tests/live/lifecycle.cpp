#include "fakes.h"

using namespace test;
void reconnect(){
    Host h;
    Pump p(program(),h.device,h,h,h,h);
    p.start(allowed);
    VERIFY(h.slots.size()==2&&h.reports.size()==2);
    h.tick(p,1);VERIFY(h.desktop_log.size()==2&&h.reports.size()==5);
    h.read_state=Read::Idle;h.tick(p,1);
    VERIFY(h.desktop_log.size()==2&&h.connected);
    h.read_state=Read::Lost;h.tick(p,1);
    h.clean();
    VERIFY(p.status().state==State::Waiting&&p.status().stats.disconnects==1);
    VERIFY(h.desktop_log.size()==4&&!h.desktop_log.back().down);
    VERIFY(h.reports[5].second.reset&&h.reports[6].second.reset);
    h.read_state=Read::Sample;
    h.tick(p,0,999);VERIFY(!h.connected);
    h.tick(p,0);VERIFY(h.connected&&p.status().stats.generation==2&&h.desktop_log.size()==4);
    h.tick(p,1);
    h.read_state=Read::Overflow;h.tick(p,0);
    VERIFY(p.status().stats.overflows==1&&p.status().retry_at==h.t+2000*ms);
    h.read_state=Read::Sample;h.tick(p,0,2000);h.tick(p,0,10000);
    VERIFY(!p.status().retries);
    h.tick(p,1);h.bad_shape=true;h.tick(p,0);
    VERIFY(p.status().reason==Reason::Layout&&p.status().state==State::Failed);
    h.clean();VERIFY(p.stop());
}
void paused_disconnect(){
    Host h;Pump p(program(),h.device,h,h,h,h);
    p.start(allowed);h.tick(p,1);
    h.paused=true;h.tick(p,1);
    VERIFY(p.status().state==State::Paused&&h.desktop_log.size()==4);
    h.read_state=Read::Lost;h.tick(p,1);h.clean();
    VERIFY(p.status().state==State::Waiting);
    h.read_state=Read::Sample;h.tick(p,1,3000);
    VERIFY(p.status().state==State::Paused&&p.status().stats.generation==2);
    VERIFY(h.connected&&!h.armed&&h.desktop_log.size()==4);
    h.tick(p,1);VERIFY(!h.armed&&h.desktop_log.size()==4);
    h.paused=false;h.tick(p,0);
    VERIFY(p.status().stats.generation==2&&h.desktop_log.size()==4);
    VERIFY(p.stop());h.clean();
}
void recovery_limit(){
    Host h;
    h.availability=Attach::Missing;
    Pump p(program(),h.device,h,h,h,h);
    p.start(allowed);
    for(int delay:{1000,2000,4000}){
        VERIFY(p.status().retry_at==h.t+delay*ms);
        h.tick(p,0,delay);
    }
    VERIFY(p.status().state==State::Failed&&!p.status().retry_at);h.clean();
    h.device.temporary=true;h.availability=Attach::Connected;
    Pump temp(program(),h.device,h,h,h,h);
    temp.start(allowed);h.tick(temp,1);
    h.read_state=Read::Lost;h.tick(temp,0);
    VERIFY(temp.status().reason==Reason::Temporary&&temp.status().state==State::Failed);h.clean();
    h.device.temporary=false;h.availability=Attach::Changed;
    Pump changed(program(),h.device,h,h,h,h);
    changed.start(allowed);VERIFY(changed.status().reason==Reason::Layout);h.clean();
}
void partial(){
    for(auto error:{"lock","connect","open0","zero0","open1","zero1","arm","down2","send1"}){
        Host h;h.errors.insert(error);
        Pump p(program(),h.device,h,h,h,h);p.start(allowed);h.tick(p,1);
        VERIFY(std::string(p.status().stats.detail.data())==error);
        if(p.status().state==State::Cleanup){
            VERIFY(h.locked&&p.status().stats.cleanup_errors>0);
            h.errors.clear();VERIFY(p.stop());
        }else VERIFY(p.status().state==State::Failed);
        h.clean();
        if(!h.desktop_log.empty())VERIFY(!h.desktop_log.back().down);
    }
    Host h;
    Pump p(program(),h.device,h,h,h,h);p.start(allowed);h.tick(p,1);
    h.errors={"up4","close0","zero1"};
    VERIFY(!p.stop()&&p.status().state==State::Cleanup&&p.status().stats.cleanup_errors==3);
    VERIFY(h.locked&&h.slots.size()==2&&!h.connected&&!h.desktop_log.back().down);
    const auto n=h.desktop_log.size();
    h.errors.clear();VERIFY(p.stop());h.clean();
    VERIFY(h.desktop_log.size()==n+1&&!h.desktop_log.back().down);
    VERIFY(p.stop()&&h.desktop_log.size()==n+1);
}
void environments(){
    for(auto auth:{Authorization{},Authorization{true},Authorization{true,true},Authorization{false,true,true},
                   Authorization{true,true,true,true}}){
        Host h;Pump p(program(),h.device,h,h,h,h);
        p.start(auth);VERIFY(p.status().reason==Reason::Permission&&h.log.empty());
    }
    Host h;
    Pump p(program({"keyboard/4","pad/dse/x"}),h.device,h,h,h,h);
    p.start({true,true,true,true,true});h.tick(p,1);
    VERIFY(h.feedback&&h.hidden);
    p.pause(true);
    VERIFY(!h.feedback&&!h.armed&&h.locked&&h.hidden&&!h.desktop_log.back().down);
    p.pause(false);h.tick(p,0);VERIFY(h.feedback&&h.desktop_log.size()==2);
    h.errors={"mute","restore"};
    VERIFY(!p.stop()&&h.locked&&h.connected&&h.hidden);
    h.errors.clear();VERIFY(p.stop());h.clean();
    h.errors={"hide"};
    Pump failed(program(),h.device,h,h,h,h);failed.start({true,true,true,false,true});
    VERIFY(failed.status().state==State::Failed);h.clean();
}
void visibility(){
    Host h;
    Pump p(program({"keyboard/4"},G::Double),h.device,h,h,h,h);
    p.start(allowed);
    h.tick(p,1);h.tick(p,0,10);
    h.latency=75*ms;h.tick(p,1,10);
    VERIFY(h.desktop_log.size()==1&&h.desktop_log.front().down);
    h.latency=0;h.tick(p,0,99);VERIFY(h.desktop_log.size()==1);
    h.read_state=Read::Idle;h.tick(p,0);
    VERIFY(h.desktop_log.size()==2&&!h.desktop_log.back().down);VERIFY(p.stop());
    h.read_state=Read::Sample;
    Pump second(program({"keyboard/4"},G::Double),h.device,h,h,h,h);
    second.start(allowed);h.tick(second,1);h.tick(second,0,5);h.tick(second,1,5);
    VERIFY(h.desktop_log.back().down);
    auto count=h.desktop_log.size();
    ++h.segment;h.tick(second,0);VERIFY(!h.desktop_log.back().down);
    VERIFY(h.desktop_log.size()==count+1);
    VERIFY(second.stop());h.clean();
}
void selected_visibility(){
    // Mouse/keyboard-only plans need hiding too. Editing pauses output but
    // keeps the same lease. Reconnect must acquire a fresh verified lease.
    Host h;
    Pump p(program({"keyboard/4"}),h.device,h,h,h,h);
    p.start({true,false,false,false,true});
    VERIFY(p.status().visibilityHeld&&h.hidden&&h.slots.empty());
    h.paused=true;h.tick(p,0);
    VERIFY(h.hidden&&p.status().state==State::Paused);
    h.read_state=Read::Lost;h.tick(p,0);
    VERIFY(!p.status().visibilityHeld&&p.status().state==State::Waiting);h.clean();
    h.read_state=Read::Sample;h.tick(p,0,1000);
    VERIFY(p.status().visibilityHeld&&h.hidden&&!h.armed);
    VERIFY(std::count(h.log.begin(),h.log.end(),"hide")==2);
    h.errors={"restore"};
    VERIFY(!p.stop()&&p.status().visibilityHeld&&h.locked);
    h.errors.clear();
    VERIFY(p.stop()&&!p.status().visibilityHeld);h.clean();
    Host bad;
    bad.errors={"open0"};
    Pump failed(program(),bad.device,bad,bad,bad,bad);
    failed.start({true,true,true,false,true});
    VERIFY(failed.status().state==State::Failed&&!failed.status().visibilityHeld);
    VERIFY(std::count(bad.log.begin(),bad.log.end(),"restore")==1);
    bad.clean();
}
void retune(){
    Host h;
    Pump p(program({"keyboard/4"}),h.device,h,h,h,h);
    p.start(allowed);
    h.tick(p,1);
    VERIFY(!p.retune(program({"keyboard/4"},G::Double)));
    p.pause(true);
    VERIFY(h.desktop_log.size()==2&&!h.desktop_log.back().down);
    const auto generation=p.status().stats.generation;
    VERIFY(!p.retune(program({"keyboard/5"},G::Double)));
    VERIFY(p.retune(program({"keyboard/4"},G::Double)));
    VERIFY(p.status().stats.generation==generation&&p.status().state==State::Paused);
    p.pause(false);
    h.tick(p,1);h.tick(p,0,10);
    VERIFY(h.desktop_log.size()==2);
    h.tick(p,1,10);
    VERIFY(h.desktop_log.size()==3&&h.desktop_log.back().down);
    VERIFY(p.stop());VERIFY(!h.desktop_log.back().down);h.clean();
}
void start_paused(){
    Host h;
    Pump p(program(),h.device,h,h,h,h);
    Worker w(p);
    VERIFY(w.start(allowed,true));
    VERIFY(w.status().state==State::Paused&&w.status().stats.frames==0);
    VERIFY(!h.armed&&h.desktop_log.empty());
    VERIFY(!w.retune(program({"keyboard/4"}))&&w.retune(program()));
    VERIFY(w.stop());h.clean();
}
void worker(){
    Host h;h.read_state=Read::Idle;
    Pump p(program(),h.device,h,h,h,h);
    Worker w(p);
    VERIFY(w.start(allowed));VERIFY(w.pause(true));VERIFY(w.status().state==State::Paused);
    VERIFY(w.pause(false));VERIFY(w.pause(true));
    h.errors={"close1"};VERIFY(!w.stop());VERIFY(w.status().state==State::Cleanup);
    h.errors.clear();VERIFY(w.stop());VERIFY(w.stop());h.clean();
}
core::execution::Program mixed_gravity(){
    using namespace core;
    auto motion=std::make_shared<behavior::Motion>();
    motion->mode=behavior::Motion::Mode::Space;
    auto gyro=std::make_shared<planning::Processor>();
    gyro->owner="aim";gyro->endpoint="sensor/imu";
    gyro->channel.type=behavior::Channel::Type::Signal;
    gyro->channel.motion=motion;
    planning::Action aim;
    aim.id="aim";
    auto& input=aim.inputs.emplace_back();
    input.processor=gyro;input.signal=planning::Signal::AngularRate;input.binding="gyro";
    input.rule.gesture=G::Press;
    auto& target=aim.outputs.emplace_back();
    target.endpoint=target.binding="pad/dse/RS";
    target.transfer=planning::Transfer::Continuous;
    target.route.kind=behavior::Route::Kind::Analog;
    target.route.transfer=behavior::PadTravel{};
    auto compiled=planning::compile("profile",{key_action({"keyboard/4"}),aim});
    VERIFY(compiled.rejected.empty());
    return execution::lower(compiled.graph);
}
void review_gravity(){
    auto auth=allowed;
    auth.review_gravity=true;auth.hide=true;
    for(bool accept:{true,false})for(bool timeout:{false,true}){
        Host h;
        if(timeout)h.read_state=Read::Idle;
        else h.measurement=[&](Frame& f){h.t+=10*ms;f.data.motion=true;};
        Pump p(mixed_gravity(),h.device,h,h,h,h);
        p.start(auth);
        VERIFY(p.status().state==State::Review&&!h.armed&&!h.hidden&&h.slots.empty());
        VERIFY(p.status().sensors.gravity_blocked());
        VERIFY(p.resolve_gravity(accept,false)&&!p.resolve_gravity(!accept,false));
        VERIFY(p.status().state==State::Active&&h.hidden);
        VERIFY(p.status().sensors.gravity==(timeout?Gravity::Unconfirmed:Gravity::Rejected));
        VERIFY(p.status().sensors.gravity_blocked()==!accept);
        p.pause(true);
        VERIFY(p.retune(mixed_gravity())&&p.status().sensors.gravity_blocked()==!accept);
        p.pause(false);
        h.read_state=Read::Sample;
        h.measurement=[](Frame& f){f.data.motion=true;f.data.gyro={0,2,0};f.data.accel[0]=NAN;};
        auto neutral=h.reports.size();
        h.tick(p,1);h.tick(p,1);h.tick(p,0);
        VERIFY((h.reports.size()>neutral)==accept);
        VERIFY(h.desktop_log.size()==2&&!h.desktop_log.back().down);
        h.read_state=Read::Lost;h.tick(p,0);h.clean();
        h.read_state=Read::Sample;h.tick(p,0,1000);
        VERIFY(p.status().state==State::Active&&p.status().sensors.gravity_blocked());
        VERIFY(p.stop());h.clean();
    }
    for(bool cancel:{false,true}){
        Host h;
        h.measurement=[&](Frame& f){h.t+=10*ms;f.data.motion=true;};
        Pump p(mixed_gravity(),h.device,h,h,h,h);
        Worker worker(p);
        VERIFY(worker.start(auth,true)&&worker.status().state==State::Review);
        VERIFY(!worker.pause(false));
        if(!cancel){
            VERIFY(worker.resolve_gravity(true)&&worker.status().state==State::Paused);
            VERIFY(!worker.status().sensors.gravity_blocked()&&!worker.resolve_gravity(false));
        }
        VERIFY(worker.stop());h.clean();
    }
}
void partial_gravity(){
    // Independent button -> keyboard and quaternion -> virtual right stick.
    for(bool timeout:{false,true}){
        Host h;
        if(timeout)h.read_state=Read::Idle;
        else h.measurement=[&](Frame& f){h.t+=10*ms;f.data.motion=true;};
        Pump p(mixed_gravity(),h.device,h,h,h,h);
        p.start(allowed);
        VERIFY(p.status().state==State::Active);
        VERIFY(p.status().sensors.gravity==(timeout?Gravity::Unconfirmed:Gravity::Rejected));
        h.read_state=Read::Sample;
        h.measurement=[](Frame& f){f.data.motion=true;f.data.gyro={0,2,0};};
        const auto neutral=h.reports.size();
        h.tick(p,1);h.tick(p,1);h.tick(p,0);
        VERIFY(h.reports.size()==neutral);
        VERIFY(h.desktop_log.size()==2&&h.desktop_log[0].down&&!h.desktop_log[1].down);
        VERIFY(p.stop());h.clean();
    }
    for(bool timeout:{false,true}){
        Host h;
        h.measurement=[&](Frame& f){
            h.t+=10*ms;f.data.motion=true;
            double jitter=double(h.t/ms%53)*.0001;
            f.data.accel={jitter,9.8+jitter,jitter};
        };
        Pump p(mixed_gravity(),h.device,h,h,h,h);
        p.start(allowed);
        VERIFY(p.status().sensors.gravity==Gravity::Verified);
        auto good=h.measurement;
        h.measurement=[&](Frame& f){good(f);f.data.gyro={0,2,0};};
        auto neutral=h.reports.size();
        h.tick(p,1);h.tick(p,1);
        VERIFY(h.reports.size()>neutral);
        const auto moving=h.reports.size();
        if(timeout){
            h.read_state=Read::Idle;h.measurement={};h.tick(p,1,4001);
        }else{
            h.measurement=[](Frame& f){f.data.motion=true;f.data.accel[0]=NAN;};
            h.tick(p,1);
        }
        VERIFY(p.status().state==State::Active&&p.status().sensors.gravity==Gravity::Rejected);
        VERIFY(h.desktop_log.size()==1&&h.desktop_log.front().down);
        VERIFY(h.reports.size()>moving);
        int axes=0;
        for(auto& field:h.reports.back().second.fields)
            if(field.page==1&&(field.usage==50||field.usage==53)){VERIFY(field.normalized==.5f);++axes;}
        VERIFY(axes==2);
        h.read_state=Read::Sample;h.measurement={};h.tick(p,0);
        VERIFY(h.desktop_log.size()==2&&!h.desktop_log.back().down);
        h.read_state=Read::Lost;h.tick(p,0);
        h.read_state=Read::Sample;h.measurement=good;h.tick(p,0,1001);
        VERIFY(p.status().state==State::Active&&p.status().sensors.gravity==Gravity::Verified);
        VERIFY(p.stop());h.clean();
    }
}
void sensor_protection(){
    using Motion=core::behavior::Motion;
    auto with_gyro=[](Motion::Mode mode){
        auto plan=program({"keyboard/4"});
        auto motion=std::make_shared<Motion>();motion->mode=mode;
        plan.processors[0].motion=motion;
        return plan;
    };
    Host raw;
    Pump passthrough(with_gyro(Motion::Mode::Raw),raw.device,raw,raw,raw,raw);
    passthrough.start(allowed);
    VERIFY(passthrough.status().state==State::Active&&passthrough.status().sensors.gravity==Gravity::Unused);
    passthrough.pause(true);VERIFY(!passthrough.recalibrate());
    VERIFY(passthrough.stop());raw.clean();
    for(auto mode:{Motion::Mode::Gravity,Motion::Mode::Space,Motion::Mode::Ray}){
        Host h;
        h.measurement=[&](Frame& f){h.t+=10*ms;f.data.motion=true;};
        Pump p(with_gyro(mode),h.device,h,h,h,h);
        p.start({true,false,false,false,true});
        VERIFY(p.status().state==State::Failed&&p.status().sensors.gravity==Gravity::Rejected);
        VERIFY(h.desktop_log.empty()&&std::count(h.log.begin(),h.log.end(),"hide")==0);
        h.clean();
        for(bool accept:{false,true}){
            Pump pending(with_gyro(mode),h.device,h,h,h,h);
            pending.start({true,false,false,false,true,true});
            VERIFY(pending.status().state==State::Review&&!h.hidden);
            VERIFY(pending.resolve_gravity(accept,true)==accept);
            VERIFY(pending.status().state==(accept?State::Paused:State::Failed));
            VERIFY(h.hidden==accept);
            VERIFY(pending.stop());h.clean();
        }
    }
    Host h;
    h.measurement=[&](Frame& f){
        h.t+=10*ms;f.data.motion=true;
        double jitter=double(h.t/ms%53)*.0001;
        f.data.accel={jitter,9.8+jitter,jitter};
    };
    Pump p(with_gyro(Motion::Mode::Space),h.device,h,h,h,h);
    auto review=allowed;review.review_gravity=true;
    p.start(review);
    VERIFY(p.status().sensors.gravity==Gravity::Verified&&p.status().state==State::Active);
    VERIFY(p.status().stats.frames==0);
    p.pause(true);p.pause(false);
    h.measurement=[](Frame& f){f.data.motion=true;};
    for(int i=0;i<100&&p.status().state==State::Active;i++)h.tick(p,0,10);
    VERIFY(p.status().state==State::Failed&&p.status().sensors.gravity==Gravity::Rejected);
    h.clean();
    Host idle;idle.read_state=Read::Idle;
    Pump wait(with_gyro(Motion::Mode::Space),idle.device,idle,idle,idle,idle);
    wait.start(allowed);
    VERIFY(wait.status().sensors.gravity==Gravity::Unconfirmed&&wait.status().state==State::Failed);
    idle.clean();
    for(auto mode:{Motion::Mode::Simple,Motion::Mode::Pose}){
        Host pad;
        Pump session(with_gyro(mode),pad.device,pad,pad,pad,pad);
        session.start(allowed);
        VERIFY(session.status().state==State::Active&&!session.recalibrate());
        pad.paused=true;session.pause(true);
        VERIFY(session.recalibrate()&&!session.recalibrate());
        pad.measurement=[](Frame& f){f.data.motion=true;f.data.gyro={.03,.01,0};};
        for(int i=0;i<305;++i)pad.tick(session,0,10);
        VERIFY(session.status().sensors.calibration==Calibration::Ready&&!pad.armed);
        VERIFY(session.status().sensors.has_bias&&session.status().sensors.samples>=300);
        VERIFY(session.status().stats.frames==0&&pad.desktop_log.empty());
        VERIFY(session.recalibrate());
        pad.measurement=[](Frame& f){f.data.motion=true;f.data.gyro={1,0,0};};
        pad.tick(session,0);
        VERIFY(session.status().sensors.calibration==Calibration::Failed&&session.status().sensors.has_bias);
        pad.read_state=Read::Lost;pad.tick(session,0);
        VERIFY(!session.status().sensors.has_bias);
        VERIFY(session.stop());pad.clean();
    }
}
int main(){
    sensor_protection();partial_gravity();review_gravity();
    selected_visibility();reconnect();paused_disconnect();recovery_limit();partial();environments();visibility();worker();start_paused();retune();
}
