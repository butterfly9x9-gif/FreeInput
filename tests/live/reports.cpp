#include "fakes.h"
#include <limits>

using namespace test;
using Change=core::behavior::Change;
const out::Field* find(const out::Report& r,int page,int usage){
    for(auto& f:r.fields)if(f.page==page&&f.usage==usage)return &f;
    return nullptr;
}
void models(){
    for(auto name:{"pad/dse/touch","pad/ds4/touch"}){
        out::Targets t({name});
        out::Pad pad(*t.devices[0]);
        pad.contact(0,true,21,.2,.6);
        pad.contact(1,true,22,.8,.9);
        auto& r=pad.encode();
        VERIFY(find(r,13,0x42)&&find(r,13,0x51));
        int points=0;
        for(auto& f:r.fields)if(f.page==13&&f.usage==0x42){
            VERIFY(f.kind==6+points);
            ++points;
        }
        VERIFY(points==2);
        pad.center();
        VERIFY(!find(pad.encode(),13,0x42));
    }
    struct Profile{std::string id;int rx,ry,trigger,a,up;};
    for(auto model:{Profile{"xbox",51,52,50,1,1},Profile{"ds4",50,53,51,2,0},
            Profile{"dse",50,53,51,2,0},Profile{"switch1",51,52,0,2,0},Profile{"switch2",51,53,0,2,-1}}){
        auto p="pad/"+model.id+"/";
        out::Targets t({p+"LS",p+"RS",p+"a",p+"up",p+"right",p+(model.trigger?"LT":"zl")});
        VERIFY(t.devices.size()==1&&!t.desktop);
        out::Pad pad(*t.devices[0]);
        pad.set(t.ports[0],true,-1,1);
        pad.set(t.ports[1],true,.5,-.5);
        pad.set(t.ports[2],true,0,0);
        pad.set(t.ports[3],true,0,0);
        pad.set(t.ports[5],true,.625,0);
        auto& r=pad.encode();
        VERIFY(find(r,1,48)->normalized==0&&find(r,1,49)->normalized==1);
        VERIFY(find(r,1,model.rx)->normalized==.75&&find(r,1,model.ry)->normalized==.25);
        VERIFY(find(r,9,model.a)->kind==1);
        if(model.trigger)VERIFY(find(r,1,model.trigger)->normalized==.625);
        else VERIFY(find(r,9,model.up<0?14:7));
        if(model.up<0)VERIFY(!find(r,1,57)&&find(r,9,12));
        else{
            VERIFY(find(r,1,57)->value==model.up);
            pad.set(t.ports[4],true,0,0);
            VERIFY(find(pad.encode(),1,57)->value==model.up+1);
        }
        pad.center();auto& neutral=pad.encode();
        VERIFY(neutral.reset&&!find(neutral,9,model.a)&&!find(neutral,1,57));
        VERIFY(find(neutral,1,48)->normalized==.5&&find(neutral,1,model.rx)->normalized==.5);
        if(model.trigger)VERIFY(find(neutral,1,model.trigger)->normalized==0);
    }
    for(auto s:{"pad/switch1/LT","pad/xbox/imu","keyboard/50","mouse/0","pad/xbox/touch","pad/ds4/mute"}){
        try{out::Targets t({s});VERIFY(false);}catch(const std::invalid_argument&){}
    }
}
void samples(){
    Host h;
    Statistics stats;
    Delivery d(h,stats,{"pad/dse/imu","pad/dse/fn-l","pad/dse/mute","pad/dse/back-r","pad/ds4/imu"});
    h.lock();d.open(true);
    Change imu{1,0,true};imu.motion=true;imu.measurement=91;imu.segment=3;imu.matched_interval=.001;
    imu.gyro={.123456,-.75,1};imu.accel={1,2,3};
    const Change key{1,1,true};
    Change first[]{imu,key};
    d.send(first,{99,7,8,2});
    VERIFY(h.reports.size()==3&&stats.samples==1);
    auto r=h.reports.back().second;
    VERIFY(find(r,0xff00,1)->kind==5&&r.samples.size()==6);
    const auto& m=r.samples[3];
    VERIFY(m.usage==0x457&&m.micro_si==123456&&m.measurement_ns==91&&m.segment==3);
    VERIFY(m.ordinal==0&&m.basis==2&&m.report_sequence==8&&m.host_arrival_ns==99&&m.source_instance==7);
    VERIFY(m.matched_interval==.001&&m.matched_si==imu.gyro[0]);
    Change more[]{{2,2,true},{2,3,true}};
    d.send(more,{});
    r=h.reports.back().second;
    VERIFY(find(r,9,15)&&find(r,0xff00,4)&&r.samples.empty()&&find(r,32,0x457));
    imu.measurement++;
    d.send({&imu,1},{99,7,8,2});
    VERIFY(h.reports.back().second.samples[0].ordinal==1);
    imu.measurement++;imu.matched_interval=0;imu.accel[2]=std::numeric_limits<double>::infinity();
    d.send({&imu,1},{99,7,9,2});
    r=h.reports.back().second;
    VERIFY(r.samples[0].micro_si==0&&r.samples[1].micro_si==0&&r.samples[2].micro_si==0);
    VERIFY(r.samples[3].micro_si==123456);
    const Change off{3,0,false};
    d.send({&off,1},{});
    r=h.reports.back().second;
    VERIFY(r.reset&&r.samples.empty()&&!find(r,32,0x457)&&find(r,9,15));
    imu.gyro[1]=std::numeric_limits<double>::infinity();
    try{d.send({&imu,1},{});VERIFY(false);}catch(const std::range_error&){}
    VERIFY(d.release(true)&&h.slots.empty()&&h.reports.back().second.samples.empty());
    h.unlock();
}
void invalid_pointer(){
    Host h;Statistics stats;
    h.lock();
    Delivery d(h,stats,{"mouse/move","mouse/1","mouse/wheel/down"});
    Change e[]{{1,1,true},{1,0,true,0,{1e16,0}},{1,2,false,-3},{1,1,false}};
    d.send(e,{});
    VERIFY(stats.discarded_moves==1&&h.desktop_log.size()==3);
    VERIFY(h.desktop_log[1].notches==-3&&!h.desktop_log.back().down);
    VERIFY(d.release(true));h.unlock();
}
int main(){models();samples();invalid_pointer();}
