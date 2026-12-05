#include "input/sample_timeline.h"
#include "app/ordered_input.h"
#include "config/profile_document.h"
#include <iostream>
#include <stdexcept>
#include <fstream>
#include <array>
using namespace mapper::input;
static void check(bool ok,const char* text){if(!ok)throw std::runtime_error(text);}
static void window_models() {
    using W=mapper::timing::BatchWindow;
    const auto batch=[](std::initializer_list<int> values){W::Batch b;for(auto v:values)b.push_back({v,v*3+1,v*7-2});return b;};
    W rolling,fresh,replicated,stationary;
    for(int n=0;n<100;++n) {
        const auto t=1'000'000'000ULL+n*8'000'000;
        const auto r=rolling.observe(batch({n,n+1,n+2}),t);
        const auto f=fresh.observe(batch({n*3,n*3+1,n*3+2}),t);
        const auto a=replicated.observe(batch({n,n,n}),t);
        const auto c=stationary.observe(batch({7,7,7}),t);
        if(n>10){check(r.indices.size()==1&&r.indices[0]==2&&r.period_ns==8'000'000,"125Hz rolling window must append one sample");check(a.indices.size()==1,"replicated snapshots do not triple rate");}
        check(f.indices.size()==3&&c.indices.size()==3,"independent or uninformative equal samples must be retained");
    }
    for(unsigned size:{2u,4u,7u}) {
        W arbitrary;
        for(unsigned n=0;n<40;++n){W::Batch b;for(unsigned i=0;i<size;++i)b.push_back({static_cast<int>(n+i),static_cast<int>(n+i)*7});
            const auto r=arbitrary.observe(b,1'000'000'000ULL+n*4'000'000ULL);if(n>10)check(r.indices.size()==1&&r.indices.front()==size-1,"window mechanism is independent of three-slot protocols");}
        W::Batch changed;for(unsigned i=0;i<size;++i)changed.push_back({999+static_cast<int>(i),888+static_cast<int>(i)});
        check(arbitrary.observe(changed,1'200'000'000ULL).indices.size()==size,"unexpected packet contents must not inherit a stale compression policy");
    }
    W repeated;unsigned selected=0;
    for(int n=0;n<1100;++n) {
        const int update=n/10*2+(n%10>=6);
        const auto r=repeated.observe(batch({update,update+1,update+2}),1'000'000'000ULL+n*1'000'000);
        if(n>=100)selected+=r.indices.size();
    }
    check(selected==200,"1000Hz transport with repeated windows reconstructs 200Hz, not 3000Hz");
    W snapshots;selected=0;
    for(int n=0;n<1100;++n){const int update=n/10*2+(n%10>=6);const auto r=snapshots.observe(batch({update,update,update}),1'000'000'000ULL+n*1'000'000);if(n>=100)selected+=r.indices.size();}
    check(selected>=198&&selected<=202,"repeated snapshots keep learned cadence without a brand or rate constant");
    // No-value-change input must not switch a previously learned motion clock off.
    for(int n=100;n<130;++n){const auto r=rolling.observe(batch({101,101,101}),1'000'000'000ULL+n*8'000'000);check(!r.indices.empty(),"constant motion keeps a learned timeline");}
    std::cout<<"window models: 125 rolling, 200 over 1000, fresh batches, replicated and constant values passed\n";
}
static UnifiedPhysicalInputFrame window_frame(std::uint64_t sequence,std::uint64_t time,const std::array<int,3>& values) {
    auto d=std::make_shared<HidInputDescription>();d->collections={{0x20,0x76,UINT16_MAX,0,1},{0x20,0x73,UINT16_MAX,0,1}};
    UnifiedPhysicalInputFrame f;f.valid=true;f.sequence=sequence;f.timestamp_ns=time;f.hid_description=d;
    for(unsigned kind=0;kind<2;++kind)for(unsigned axis=0;axis<3;++axis) {
        HidInputField field;field.usage_page=0x20;field.usage=(kind?0x453:0x457)+axis;field.report_id=1;field.link_collection=kind;
        field.variable=true;field.report_count=3;field.logical_min=-32768;field.logical_max=32767;field.bit_size=16;field.unit=kind?0xE011:0xF012;
        d->fields.push_back(field);
        for(unsigned ordinal=0;ordinal<3;++ordinal){HidReportFieldValue v;v.field_index=d->fields.size()-1;v.usage_page=field.usage_page;v.usage=field.usage;
            v.report_id=1;v.sample_ordinal=ordinal;v.logical_value=values[ordinal]+axis+kind;v.valid=true;f.hid_report_fields.push_back(v);}
    }
    HidInputField delta;delta.relative=true;delta.variable=true;delta.usage_page=1;delta.usage=0x30;d->fields.push_back(delta);
    HidReportFieldValue v;v.field_index=6;v.relative=true;v.valid=true;v.usage_page=1;v.usage=0x30;v.logical_value=7;f.hid_report_fields.push_back(v);
    return f;
}
static void integrated_windows() {
    for(unsigned type=0;type<5;++type) {
        SensorSampleStream<unsigned> stream;unsigned samples=0,relative=0,packets=0;std::uint64_t prior=0,dt=0,prior_deadline=0;
        const unsigned count=type==4?5100:1100;
        for(unsigned n=0;n<count;++n){const int v=type==1?n/10*2+(n%10>=6):type==2?n*3:type==4?n*8/5:n;
            const auto step=type==1?1'000'000ULL:8'000'000ULL;
            auto f=window_frame(n+1,1'000'000'000ULL+n*step,{v,v+1,v+2});
            if(type==3)for(unsigned c=0;c<2;++c)for(unsigned i=0;i<3;++i)f.hid_sensor_sample_times.push_back({static_cast<std::uint16_t>(c),static_cast<std::uint16_t>(i),f.timestamp_ns,f.timestamp_ns,SensorTiming::DeviceClockAnchored,SensorMeasurementTime{f.timestamp_ns+i*2'000'000,1}});
            for(const auto& ready:stream.ready_reports(f,1))for(const auto& part:stream.split_steps(ready,1)) {
                ++packets;
                for(const auto& field:part.frame.hid_report_fields)relative+=field.relative;
                const auto r=normalize_hid_sensors(part.frame);
                if(n>=100&&type==1)check(!stream.delivery_time(part.frame,1,false,part.offset_ns),"slow reconstructed sensors must not throttle ordinary packets");
                if(n>=100&&type==4){
                    const auto schedule=stream.delivery_time(part.frame,1,false,part.offset_ns);
                    check(schedule&&schedule->receipt_offset_ns.has_value(),"faster reconstructed stream keeps its clock even on one-sample packets");
                    const auto deadline=part.frame.timestamp_ns+*schedule->receipt_offset_ns;
                    if(prior_deadline)check(deadline>prior_deadline&&deadline-prior_deadline>=4'700'000&&deadline-prior_deadline<=5'300'000,"output deadlines follow reconstructed 200Hz phase across 125Hz packets");
                    check(*schedule->receipt_offset_ns<25'000'000,"reconstructed output cannot accumulate latency");
                    prior_deadline=deadline;
                }
                check(r.empty()||r.size()==2,"gyro and accel coherent sample pairing");
                if(n>=100&&!r.empty()){++samples;check(r[0].measurement_time->timestamp_ns==r[1].measurement_time->timestamp_ns && r[0].measurement_time->segment==r[1].measurement_time->segment,"inferred paired time must match");const auto t=r[0].measurement_time->timestamp_ns;if(prior){check(t>prior,"reconstructed clock cannot go backwards");dt+=t-prior;}prior=t;}
            }
        }
        check(relative==count,"relative controls retained once even on repeated sensor windows");
        std::cout<<"integration type="<<type<<" samples="<<samples<<" dt="<<dt<<" packets="<<packets<<"\n";
        check(samples==(type==1?200:type==4?8000:type>=2?3000:1000),"prepared stream uses reconstructed sample count");
        if(type==0)check(dt==999*8'000'000ULL,"rolling sample time is 8ms, not 8/3ms");
        if(type==1)check(dt>990'000'000&&dt<1'010'000'000,"200Hz reconstructed timeline covers actual second");
    }
    std::cout<<"standard HID integration: raw reports unchanged, paired IMU and controls preserved, measured clock authoritative passed\n";
}
static void interrupted_window_phase() {
    SensorSampleStream<unsigned> stream;
    std::uint64_t arrival=1'000'000'000,previous_time=0,previous_segment=0;
    unsigned recovered=0;
    for(unsigned n=0;n<4000;++n) {
        const bool interrupted=n>0&&n%600==0;
        arrival+=interrupted?170'000'000:8'000'000;
        auto f=window_frame(n+1,arrival,{int(n),int(n)+1,int(n)+2});
        for(const auto& ready:stream.ready_reports(f,1))for(const auto& part:stream.split_steps(ready,1)) {
            const auto readings=normalize_hid_sensors(part.frame);
            if(n<100||readings.empty())continue;
            const auto time=*readings.front().measurement_time;
            check(readings.size()==2&&time.timestamp_ns==readings.back().measurement_time->timestamp_ns&&time.segment==readings.back().measurement_time->segment,"rebase keeps coherent sensors together");
            check(time.timestamp_ns>previous_time,"interruption recovery is monotonic");
            check(arrival>=time.timestamp_ns&&arrival-time.timestamp_ns<32'000'000,"periodic interruption must not accumulate sample-clock lag");
            if(interrupted){check(time.segment!=previous_segment,"unknown interruption starts a new segment rather than integrating missing motion");++recovered;}
            previous_time=time.timestamp_ns;previous_segment=time.segment;
        }
    }
    check(recovered==6,"all periodic interruptions exercised");
    SensorSampleStream<unsigned> fast;
    std::uint64_t fast_segment=0;
    for(unsigned n=0;n<1200;++n) {
        // A 2ms host delay is not a sensor restart, even at 8kHz. Arrival
        // spacing recovers over the following reports without going backwards.
        const auto jitter=n>=400&&n<432?(432-n)*62'500ULL:0;
        auto f=window_frame(n+1,1'000'000'000ULL+n*125'000ULL+jitter,{int(n),int(n)+1,int(n)+2});
        for(const auto& ready:fast.ready_reports(f,1))for(const auto& part:fast.split_steps(ready,1)){
            if(n<100)continue;
            const auto r=normalize_hid_sensors(part.frame);
            if(r.empty())continue;
            const auto segment=r.front().measurement_time->segment;
            if(fast_segment)check(segment==fast_segment,"normal host jitter must not reset high-rate inferred streams");
            fast_segment=segment;
        }
    }
}
static void replay_windows(const char* path) {
    std::ifstream in(path);check(bool(in),"open local evidence");SensorSampleStream<unsigned> stream;
    std::uint64_t t=0,first=0,last=0,kept=0,packets=0,first_sample=0,last_sample=0,relative=0;
    while(in>>t){std::array<std::array<int,6>,3> values{};for(auto& token:values)for(auto& v:token)in>>v;check(bool(in),"complete evidence row");
        if(!first)first=t;last=t;++packets;
        auto f=window_frame(packets,t,{0,0,0});
        for(auto& v:f.hid_report_fields)if(v.field_index<6){const auto field=v.field_index;v.logical_value=values[v.sample_ordinal][field<3?field+3:field-3];}
        for(const auto& ready:stream.ready_reports(f,1))for(const auto& step:stream.split_steps(ready,1)){
            for(const auto& v:step.frame.hid_report_fields)relative+=v.relative;
            const auto samples=normalize_hid_sensors(step.frame);if(samples.empty()||ready.timestamp_ns-first<1'000'000'000)continue;
            check(samples.size()==2,"recorded gyro and accel remain paired");
            const auto stamp=samples[0].measurement_time->timestamp_ns;
            if(last_sample)check(stamp>last_sample,"recorded sample clock regressed");else first_sample=stamp;
            last_sample=stamp;++kept;
        }
    }
    check(relative==packets,"evidence replay lost packet-relative input");
    const auto seconds=double(last-first)/1e9;
    std::cout<<"evidence packets="<<packets<<" seconds="<<seconds<<" retained_after_1s="<<kept
        <<" estimated_hz="<<kept/(seconds-1)<<" clock_hz="<<(kept-1)*1e9/(last_sample-first_sample)<<'\n';
}
static void replay_core_windows(const char* profile,const char* path) {
    auto cfg=mapper::config::ProfileDocument::load(profile).plan().configuration();
    cfg.bindings.clear();cfg.gyro_clutch.reset();
    mapper::app::OrderedInputProcessor core(cfg);core.enable_quaternion_trace();
    std::shared_ptr<const HidInputDescription> stable;
    std::ifstream in(path);std::uint64_t time=0,seq=0,prior=0;unsigned bucket=0,frames=0,moving=0,events=0;double mindt=1,maxdt=0,rawmax=0,filteredmax=0;
    while(in>>time){std::array<std::array<int,6>,3> values{};for(auto& a:values)for(auto& v:a)in>>v;
        auto f=window_frame(++seq,time,{0,0,0});
        auto d=std::make_shared<HidInputDescription>(*f.hid_description);
        for(unsigned i=0;i<6;++i){auto& field=d->fields[i];field.bit_size=32;field.physical_min=field.logical_min=-2147483647;field.physical_max=field.logical_max=2147483647;field.unit_exponent=i<3?-6:-4;}
        if(!stable)stable=d;f.hid_description=stable;
        std::erase_if(f.hid_report_fields,[](const auto& v){return v.field_index>=6;});
        for(auto& v:f.hid_report_fields){const auto& field=d->fields[v.field_index];v.logical_min=field.logical_min;v.logical_max=field.logical_max;v.bit_size=field.bit_size;v.variable=field.variable;}
        for(auto& v:f.hid_report_fields)if(v.field_index<6){const auto i=v.field_index;const auto axis=i%3;const auto raw=values[v.sample_ordinal][(i<3?3:0)+(axis==0?1:axis==1?2:0)];
            v.logical_value=std::llround(raw*(axis==1?1:-1)*(i<3?3.141592653589793/180/14.2842:9.80665/4096)*1e6);}
        const auto out=core.process_ordered(f,1);
        const auto inspect=[&](const auto& output){for(const auto& e:output.events)if(e.kind==mapper::core::EventKind::MouseMotion)++events;
            for(const auto& sample:output.quaternion_motion_samples){++frames;const auto dt=sample.interval_seconds;if(dt>0){mindt=std::min(mindt,dt);maxdt=std::max(maxdt,dt);}const auto raw=std::hypot(sample.aim_filter_input[0],sample.aim_filter_input[1]);rawmax=std::max(rawmax,raw);filteredmax=std::max(filteredmax,std::hypot(sample.aim_filter_output[0],sample.aim_filter_output[1]));moving+=raw>.1;}};
        for(const auto& p:out.ordered_prefix)inspect(p);inspect(out);
        if(!prior)prior=time;
        if(time-prior>=1'000'000'000){std::cout<<"bucket="<<bucket++<<" frames="<<frames<<" moving="<<moving<<" events="<<events<<" dt="<<mindt<<":"<<maxdt<<" raw_max="<<rawmax<<" filtered_max="<<filteredmax<<'\n';prior=time;frames=moving=events=0;mindt=1;maxdt=rawmax=filteredmax=0;}
    }
}
int main(int argc,char** argv){try{
    if(argc==4&&std::string_view(argv[1])=="--core-window-replay"){replay_core_windows(argv[2],argv[3]);return 0;}
    if(argc==3&&std::string_view(argv[1])=="--window-replay"){replay_windows(argv[2]);return 0;}
    window_models();integrated_windows();interrupted_window_phase();
    UnifiedPhysicalInputFrame f;f.valid=true;f.sequence=1;f.timestamp_ns=1'000'000'000;
    auto d=std::make_shared<HidInputDescription>();
    d->collections={{0x20,0x76,UINT16_MAX,0,1},{0x20,0x73,UINT16_MAX,0,1}};
    for(unsigned group=0;group<2;++group)for(unsigned axis=0;axis<3;++axis){
        HidInputField field;field.usage_page=0x20;field.usage=(group?0x453:0x457)+axis;
        field.report_id=1;field.link_collection=group;field.variable=true;
        field.logical_min=-32768;field.logical_max=32767;field.bit_size=16;
        field.report_count=group?2:3;field.unit=group?0xE011:0xF012;
        d->fields.push_back(field);
        for(unsigned ordinal=0;ordinal<(group?2:3);++ordinal){
            HidReportFieldValue v;v.field_index=d->fields.size()-1;v.usage_page=field.usage_page;
            v.usage=field.usage;v.report_id=1;v.sample_ordinal=ordinal;v.logical_value=1;v.valid=true;
            f.hid_report_fields.push_back(v);
        }
    }
    // Independent origins and rates: gyro 100/105/110 ms, accel 900/907 ms.
    for(unsigned group=0;group<2;++group)for(unsigned n=0;n<(group?2:3);++n)
        f.hid_sensor_sample_times.push_back({static_cast<std::uint16_t>(group),static_cast<std::uint16_t>(n),
            f.timestamp_ns,f.timestamp_ns,SensorTiming::DeviceClockAnchored,
            SensorMeasurementTime{(group?900'000'000:100'000'000)+n*(group?7'000'000ull:5'000'000ull),1}});
    HidInputField relative;relative.relative=true;relative.variable=true;relative.usage_page=1;relative.usage=0x30;
    d->fields.push_back(relative);HidReportFieldValue delta;delta.field_index=6;delta.relative=true;delta.valid=true;
    delta.usage_page=1;delta.usage=0x30;delta.logical_value=7;f.hid_report_fields.push_back(delta);
    f.hid_description=d;
    SensorSampleStream<unsigned> stream;
    check(stream.ready_reports(f,1).size()==1,"measured batches do not wait for cadence inference");
    const auto steps=stream.split_steps(f,1);
    check(steps.size()==4,"different sample clocks must merge by time, not ordinal");
    check(steps[0].offset_ns==0&&steps[1].offset_ns==5'000'000&&steps[2].offset_ns==7'000'000&&steps[3].offset_ns==10'000'000,"independent clock offsets");
    unsigned gyro{},accel{},relative_count{};
    for(const auto& step:steps){
        for(const auto& r:normalize_hid_sensors(step.frame))(r.kind==HidSensorReading::Kind::Gyro?gyro:accel)++;
        for(const auto& v:step.frame.hid_report_fields)relative_count+=v.relative;
    }
    check(gyro==3&&accel==2&&relative_count==1,"equal samples retained, packet delta delivered once");
    stream.erase(1);f.hid_sensor_sample_times.clear();
    check(stream.ready_reports(f,1).empty(),"unknown batch clock waits for an observed interval");
    f.sequence=2;f.timestamp_ns+=8'000'000;
    const auto ready=stream.ready_reports(f,1);
    check(ready.size()==2,"startup retains all samples");
    const auto estimated=stream.split_steps(ready.front(),1);
    check(estimated.size()==4,"two and three samples have independent estimated cadence");
    for(const auto& step:estimated)for(const auto& r:normalize_hid_sensors(step.frame))
        check(r.timing==SensorTiming::ArrivalEstimated&&r.measurement_time.has_value(),"estimates never claim a device clock");
    std::cout<<"independent stream clocks, equal samples, relative impulses and estimated provenance passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
