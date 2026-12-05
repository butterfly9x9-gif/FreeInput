#include "input/device_runtime.h"
#include "app/ordered_input.h"
#include "fixtures.h"
#include "../core/gyro_calibration_fixture.h"
#include "dse_capture_fixture.h"
#include "hid_standard_roundtrip.h"
#include "ps5_bluetooth_fixture.h"
#include "app/validation.h"
#include "config/profile_document.h"
#include <cmath>
#include <chrono>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <new>
#include <sstream>
#include <tuple>
// Test-only ordinary allocation counter. It is not a production allocator or
// a claim about aligned/custom allocations in every future platform runtime.
namespace { std::atomic<std::uint64_t> ordinary_new_calls{}, ordinary_new_bytes{}; }
void* operator new(std::size_t n) {
    if(void* p=std::malloc(n?n:1)) {ordinary_new_calls.fetch_add(1,std::memory_order_relaxed);
        ordinary_new_bytes.fetch_add(n?n:1,std::memory_order_relaxed);return p;}
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    if(void* p=std::malloc(n?n:1)) {ordinary_new_calls.fetch_add(1,std::memory_order_relaxed);
        ordinary_new_bytes.fetch_add(n?n:1,std::memory_order_relaxed);return p;}
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete[](void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
void operator delete[](void* p,std::size_t) noexcept {std::free(p);}
using namespace mapper;
using namespace app::test;
namespace {
void near(double actual,double expected,double tolerance=1e-6) {check(std::abs(actual-expected)<=tolerance,"calibrated sensor numeric mismatch");}
void captured_protocol() {
    Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();t->has_calibration=true;t->calibration=dse::bytes(dse::calibration_hex);
    auto candidate=dse::endpoint(t,clock).candidate;
    input::DeviceRuntime runtime(*t,clock,registry);std::vector<input::UnifiedPhysicalInputFrame> frames;app::ValidationObservation observation;
    check(runtime.open(candidate,[&](const auto& f){frames.push_back(f);observation.unified(f);}),"actual DSE Runtime initializes with captured calibration");
    unsigned seq{};
    for(const auto& record:dse::capture) t->emit(dse::bytes(record.hex),record.arrival,++seq);
    check(frames.size()==10 && runtime.accepted_reports()==10 && t->feature_reads==1,"ten captured reports, ten frames, one feature read");
    hid_standard_roundtrip(frames.front());
    for(unsigned i=0;i<10;++i) {
        const auto& f=frames[i];check(f.sensor_samples.size()==1,"no previous sample appended");const auto& s=f.sensor_samples[0];
        check(s.raw_device_tick.has_value() && s.raw_device_tick_bits==32,
              "DSE raw device tick retained independently of host and measurement clocks");
        const auto wire=dse::bytes(dse::capture[i].hex);
        check(f.hid_description && f.hid_description==frames.front().hid_description &&
              f.hid_description->semantic_extension_version==1 &&
              f.hid_description->fields.size()==44 && f.hid_report_fields.size()==44 &&
              f.hid_description->collections.size()==6 &&
              f.hid_sensor_sample_times.size()==2,
              "one immutable DSE logical HID declaration and sensor timing per session");
        for(unsigned axis=0;axis<3;++axis) {
            const auto& gyro=f.hid_report_fields[24+axis];
            const auto& accel=f.hid_report_fields[27+axis];
            check(!gyro.engineering_value && !accel.engineering_value &&
                  f.hid_description->fields[24+axis].unit==0xF012 &&
                  f.hid_description->fields[27+axis].unit==0xE011 &&
                  f.hid_description->fields[24+axis].unit_exponent==-6 &&
                  f.hid_report_fields[38+axis].usage_page==0xff00 &&
                  f.hid_report_fields[41+axis].usage_page==0xff00,
                  "standard SI sensors and vendor-defined lossless counts remain distinct");
            near(gyro.logical_value*1e-6,s.gyro[axis]);
            near(accel.logical_value*1e-6,s.accel[axis]);
            const auto raw=[&](unsigned offset){return static_cast<std::int16_t>(
                std::uint16_t(wire[offset]) | (std::uint16_t(wire[offset+1])<<8));};
            check(f.hid_report_fields[38+axis].logical_value==raw(16+axis*2) &&
                  f.hid_report_fields[41+axis].logical_value==raw(22+axis*2),
                  "vendor HID fields retain exact signed DSE wire counts");
        }
        for(unsigned finger=0;finger<2;++finger) {
            const auto offset=30+finger*4;
            const auto& x=f.hid_report_fields[offset+2];
            const auto& y=f.hid_report_fields[offset+3];
            check((f.hid_report_fields[offset].logical_value!=0)==f.touch[finger].active &&
                  f.hid_report_fields[offset+1].logical_value==f.touch[finger].contact_id &&
                  !x.engineering_value && !y.engineering_value &&
                  x.valid==(x.logical_value<=1919) &&
                  y.valid==(y.logical_value<=1079),
                  "touch identity and native coordinates use declared HID surface bounds");
            if(x.valid)near(x.logical_value/1919.0,f.touch[finger].x);
            if(y.valid)near(y.logical_value/1079.0,f.touch[finger].y);
        }
        check(s.gyro==f.gyro && s.accel==f.accel && s.timestamp_ns==f.sensor_timestamp_ns,"batch and snapshot exact agreement");
        check(s.timing==input::SensorTiming::DeviceClockAnchored&&f.touch[0].has_contact_id&&f.touch[1].has_contact_id,"native contact IDs and device-clock timing retained");
        check(s.source_identity.vendor_id==0x054c && s.source_identity.product_id==0x0df2 &&
              s.source_report_sequence==i+1 && s.source_arrival_timestamp_ns==dse::capture[i].arrival,"physical source provenance from Runtime");
        check(s.timestamp_ns<=f.timestamp_ns && (!i || s.timestamp_ns>=frames[i-1].sensor_timestamp_ns),"sample clock monotonic and not in future");
        check(f.buttons.size()==17 && f.axes.size()==6 && f.hats.size()==1 && f.touch.size()==2,"complete control capacities unchanged");
    }
    check(frames.front().sensor_timestamp_ns==dse::capture.front().arrival,"device epoch anchored to first host arrival");
    std::ostringstream summary;observation.print(summary);const auto text=summary.str();
    check(text.find("input_capabilities buttons=17 axes=6 hats=1 gyro=1 accel=1 touch_contacts=2 battery=1")!=std::string::npos&&
          text.find("input_sensor batches=10 batch_min=1 batch_max=1")!=std::string::npos&&text.find("timing_device_anchored=10")!=std::string::npos&&
          text.find("provenance_mismatch=0")!=std::string::npos&&text.find("input_touch slot=0")!=std::string::npos&&
          text.find("input_hid frames=10 declared_fields=44 origin=2 sensor_values=60 sensor_null=0 invalid_field_indices=0 sensor_time_records=20")!=std::string::npos&&
          text.find("input_hid_sensor_units kind=gyro unit_known=1 unit=61458 exponent_known=1 exponent=-6")!=std::string::npos,
          "captured Runtime -> existing App input diagnostics");
    constexpr double pi=3.14159265358979323846;
    near(frames[0].gyro[0],-32.*1080./17705.*pi/180.);near(frames[0].gyro[1],2.*1080./17705.*pi/180.);near(frames[0].gyro[2],0);
    near(frames[0].accel[0],216.*2*9.80665/16386.);near(frames[0].accel[1],7980.*2*9.80665/16394.);near(frames[0].accel[2],1641.*2*9.80665/16396.);
    // The Sony protocol adapter owns axis order, sign, SI scaling and raw
    // preservation. Compare symmetric wire samples after factory calibration;
    // this does not claim that a captured stationary controller moved.
    auto axis_transport=std::make_shared<Transport>();
    axis_transport->has_calibration=true;axis_transport->calibration=dse::bytes(dse::calibration_hex);
    input::DeviceRuntime axis_runtime(*axis_transport,clock,registry);
    std::vector<input::UnifiedPhysicalInputFrame> axis_frames;
    check(axis_runtime.open(dse::endpoint(axis_transport,clock).candidate,
          [&](const auto& f){axis_frames.push_back(f);}),"axis test opens independent DSE protocol session");
    const auto last=dse::bytes(dse::capture.front().hex);
    const auto native_tick=[&]{return std::uint32_t(last[28]) | (std::uint32_t(last[29])<<8) |
        (std::uint32_t(last[30])<<16) | (std::uint32_t(last[31])<<24);};
    for(unsigned sample=0;sample<2;++sample) {
        auto report=last;
        for(unsigned axis=0;axis<3;++axis) {
            dse::put16(report,16+axis*2,sample?std::int16_t(-1000):std::int16_t(1000));
            dse::put16(report,22+axis*2,sample?std::int16_t(-1000):std::int16_t(1000));
        }
        dse::put_tick(report,native_tick()+(sample+1)*3000);
        axis_transport->emit(report,dse::capture.front().arrival+(sample+1)*1'000'000,sample+1);
    }
    check(axis_frames.size()==2,"symmetric DSE reports accepted through DeviceRuntime");
    for(unsigned axis=0;axis<3;++axis) {
        const auto& positive=axis_frames[0],&negative=axis_frames[1];
        check(positive.gyro[axis]>negative.gyro[axis] && positive.accel[axis]>negative.accel[axis] &&
              positive.hid_report_fields[38+axis].logical_value==1000 &&
              negative.hid_report_fields[38+axis].logical_value==-1000 &&
              positive.hid_report_fields[41+axis].logical_value==1000 &&
              negative.hid_report_fields[41+axis].logical_value==-1000 &&
              positive.sensor_samples[0].gyro[axis]==positive.gyro[axis] &&
              negative.sensor_samples[0].accel[axis]==negative.accel[axis],
              "each DSE wire axis maps monotonically to the same standardized body axis");
    }
    axis_runtime.close();
    check(frames[0].axes[0]==642 && frames[0].axes[1]==-129 && frames[0].hats[0]==0 && !frames[0].touch[0].active,"captured controls/touch unchanged");
    const auto root=core::HidCollectionSelector{1,5,0};
    const auto pad=core::HidCollectionSelector{0x0d,5,0};
    auto bind=[&](unsigned id,core::SourceKind kind,unsigned channel,core::TargetKind target,unsigned code){
        core::BasicBinding b{};b.id=id;b.source.kind=kind;b.source.channel=channel;b.target={target,code};return b;
    };
    core::BasicProfile old_profile,new_profile;
    auto button=bind(1,core::SourceKind::Button,0,core::TargetKind::Keyboard,70);
    auto axis=bind(2,core::SourceKind::Axis,0,core::TargetKind::Axis,0);
    auto trigger=bind(3,core::SourceKind::Axis,4,core::TargetKind::Axis,1);
    auto hat=bind(4,core::SourceKind::Hat,0,core::TargetKind::Keyboard,71);
    old_profile.bindings={button,axis,trigger,hat};
    button.source.hid=core::HidFieldSelector{9,1,1,0,{root}};
    axis.source.hid=core::HidFieldSelector{1,0x30,1,0,{root}};
    trigger.source.hid=core::HidFieldSelector{1,0x32,1,0,{root}};
    hat.source.hid=core::HidFieldSelector{1,0x39,1,0,{root}};
    new_profile.bindings={button,axis,trigger,hat};
    auto touch=bind(5,core::SourceKind::Button,0,core::TargetKind::Keyboard,72);
    touch.source.hid=core::HidFieldSelector{0x0d,0x42,1,0,{pad,{0x0d,0x22,0}}};
    new_profile.bindings.push_back(touch);
    app::OrderedInputProcessor old_core(old_profile),hid_core(new_profile);
    for(const auto& f:frames) {
        const auto old=old_core.process(f),now=hid_core.process(f);
        check(old.valid && now.valid && old.axes==now.axes &&
              now.events.size()>=old.events.size(),"DSE numbered and HID paths both process each report");
        for(std::size_t i=0;i<old.events.size();++i)
            check(old.events[i].kind==now.events[i].kind && old.events[i].code==now.events[i].code &&
                  old.events[i].pressed==now.events[i].pressed,"DSE HID and numbered digital edges match");
        const auto* state=hid_core.input_state().find({f.identity,0});
        check(state!=nullptr,"DSE HID source remains owned by Core");
        const auto sensors=state->sensor_readings();
        check(sensors.size()==2 && sensors[0].kind==core::HidSensorReading::Kind::Gyro &&
              sensors[1].kind==core::HidSensorReading::Kind::Accel &&
              sensors[0].collection_index!=sensors[1].collection_index,
              "DSE Gyro and Accel discovered as distinct HID sensor instances");
        for(unsigned axis=0;axis<3;++axis){
            check(sensors[0].present[axis] && sensors[1].present[axis],"all DSE sensor axes present");
            near(sensors[0].si[axis],f.sensor_samples[0].gyro[axis]);
            near(sensors[1].si[axis],f.sensor_samples[0].accel[axis]);
        }
        check(sensors[0].timestamp_ns==f.sensor_samples[0].timestamp_ns &&
              sensors[0].measurement_time && f.sensor_samples[0].measurement_time &&
              sensors[0].measurement_time->timestamp_ns==
                  f.sensor_samples[0].measurement_time->timestamp_ns &&
              sensors[0].measurement_time->segment==
                  f.sensor_samples[0].measurement_time->segment,
              "HID sensor consumer retains DSE device-clock timing");
        const auto contacts=state->touch_readings();
        check(contacts.size()==2 && contacts[0].collection_index!=contacts[1].collection_index,
              "two independent DSE Finger collections");
        for(unsigned finger=0;finger<2;++finger){
            const auto& c=contacts[finger];
            check(c.active==f.touch[finger].active && c.has_contact_id &&
                  c.contact_id==f.touch[finger].contact_id && c.x && c.y,
                  "DSE HID touch state and identity match legacy projection");
            near(*c.x,f.touch[finger].x);near(*c.y,f.touch[finger].y);
        }
    }
    auto gyro_binding=bind(6,core::SourceKind::Gyro,0,core::TargetKind::MouseMotion,0);
    gyro_binding.gyro=core::GyroConfig{};
    gyro_binding.gyro->horizontal_counts_per_radian=10'000;
    gyro_binding.gyro->vertical_counts_per_radian=10'000;
    core::BasicProfile gyro_profile;gyro_profile.bindings.push_back(gyro_binding);
    app::OrderedInputProcessor legacy_gyro(gyro_profile),hid_gyro(gyro_profile);
    mapper::test::calibrate_legacy_replay(legacy_gyro,frames.front());
    mapper::test::calibrate_hid_replay(hid_gyro,frames.front());
    for(const auto& original:frames){
        auto legacy=original;
        legacy.hid_description.reset();legacy.hid_report_fields.clear();
        legacy.hid_sensor_sample_times.clear();
        auto semantic=original;
        semantic.sensor_samples.clear();semantic.gyro={};semantic.accel={};
        const auto a=legacy_gyro.process(legacy),b=hid_gyro.process(semantic);
        check(a.events.size()==b.events.size(),"HID gyro emits the same number of motion events without legacy sensor values");
        for(std::size_t i=0;i<a.events.size();++i)
            check(a.events[i].kind==b.events[i].kind && a.events[i].x==b.events[i].x &&
                  a.events[i].y==b.events[i].y,"DSE HID gyro integration equals established algorithm");
    }
    // One logical report can carry several ordered samples. The HID values
    // are authoritative; the versioned sideband carries clocks only.
    auto batch=frames.front();
    auto batch_description=std::make_shared<input::HidInputDescription>(*batch.hid_description);
    for(unsigned index=24;index<30;++index)batch_description->fields[index].report_count=3;
    for(unsigned index=38;index<44;++index)batch_description->fields[index].report_count=3;
    batch.hid_description=batch_description;
    batch.sequence=100;batch.timestamp_ns=10'000'000;
    batch.sensor_timestamp_ns=batch.timestamp_ns;
    batch.sensor_samples.clear();batch.hid_sensor_sample_times.clear();
    const auto original_fields=batch.hid_report_fields;
    batch.hid_report_fields.clear();
    for(const auto& value:original_fields)
        if(value.field_index<24)batch.hid_report_fields.push_back(value);
    for(std::uint16_t ordinal=0;ordinal<3;++ordinal){
        const auto time=std::uint64_t(ordinal)*5'000'000;
        input::SensorSample legacy{};legacy.timestamp_ns=time;
        legacy.source_identity=batch.identity;legacy.source_report_sequence=batch.sequence;
        legacy.source_arrival_timestamp_ns=batch.timestamp_ns;
        legacy.gyro={1,2,3};legacy.accel={0,0,9.80665f};
        legacy.timing=input::SensorTiming::DeviceClockAnchored;
        legacy.measurement_time=input::SensorMeasurementTime{time,1};
        batch.sensor_samples.push_back(legacy);
        for(unsigned group=0;group<2;++group){
            const auto collection=batch.hid_description->fields[24+group*3].link_collection;
            batch.hid_sensor_sample_times.push_back({collection,ordinal,time,batch.timestamp_ns,
                input::SensorTiming::DeviceClockAnchored,input::SensorMeasurementTime{time,1}});
        }
    }
    for(unsigned group=0;group<2;++group)for(unsigned axis=0;axis<3;++axis)
        for(std::uint16_t ordinal=0;ordinal<3;++ordinal) {
            auto value=original_fields[24+group*3+axis];
            value.sample_ordinal=ordinal;
            value.logical_value=std::llround((group?(axis==2?9.80665:0):double(axis+1))*1'000'000);
            value.engineering_value.reset();
            batch.hid_report_fields.push_back(value);
        }
    for(unsigned index=30;index<38;++index)batch.hid_report_fields.push_back(original_fields[index]);
    for(unsigned index=38;index<44;++index)for(std::uint16_t ordinal=0;ordinal<3;++ordinal) {
        auto value=original_fields[index];value.sample_ordinal=ordinal;
        batch.hid_report_fields.push_back(value);
    }
    hid_standard_roundtrip(batch);
    auto legacy_batch=batch;legacy_batch.hid_description.reset();
    legacy_batch.hid_report_fields.clear();legacy_batch.hid_sensor_sample_times.clear();
    auto hid_batch=batch;hid_batch.sensor_samples.clear();hid_batch.gyro={};hid_batch.accel={};
    app::OrderedInputProcessor legacy_batch_core(gyro_profile),hid_batch_core(gyro_profile);
    mapper::test::calibrate_legacy_replay(legacy_batch_core,legacy_batch);
    mapper::test::calibrate_hid_replay(hid_batch_core,hid_batch);
    const auto old_batch=legacy_batch_core.process(legacy_batch);
    const auto new_batch=hid_batch_core.process(hid_batch);
    if(old_batch.events.size()!=1 || new_batch.events.size()!=1 ||
       (old_batch.events.size()==1 &&
        (old_batch.events[0].x!=200 || old_batch.events[0].y!=100)) ||
       old_batch.events[0].x!=new_batch.events[0].x ||
       old_batch.events[0].y!=new_batch.events[0].y)
        std::cerr<<"multi_sample_compare old_events="<<old_batch.events.size()
                 <<" new_events="<<new_batch.events.size()
                 <<" old_xy="<<(old_batch.events.empty()?0:old_batch.events[0].x)<<","
                 <<(old_batch.events.empty()?0:old_batch.events[0].y)
                 <<" new_xy="<<(new_batch.events.empty()?0:new_batch.events[0].x)<<","
                 <<(new_batch.events.empty()?0:new_batch.events[0].y)<<'\n';
    check(old_batch.events.size()==1 && new_batch.events.size()==1 &&
          old_batch.events[0].x==200 && old_batch.events[0].y==100 &&
          new_batch.events[0].x==old_batch.events[0].x &&
          new_batch.events[0].y==old_batch.events[0].y,
          "three ordered HID IMU samples integrate once with independent device timing");
    const auto* batch_state=hid_batch_core.input_state().find({hid_batch.identity,0});
    check(batch_state && batch_state->sensor_readings().size()==6,
          "three Gyro and three Accel readings retain sample and collection identity");
    core::BasicProfile mapped_motion;
    for(unsigned group=0;group<2;++group)for(unsigned axis=0;axis<3;++axis) {
        const auto& field=batch_description->fields[24+group*3+axis];
        std::vector<core::HidCollectionSelector> path;
        auto node=field.link_collection;
        while(node!=UINT16_MAX) {
            const auto& c=batch_description->collections[node];
            path.insert(path.begin(),{c.usage_page,c.usage,c.instance});node=c.parent;
        }
        core::BasicBinding binding{};binding.id=200+group*3+axis;
        binding.source.kind=core::SourceKind::Sensor;
        binding.source.hid=core::HidFieldSelector{field.usage_page,field.usage,field.report_id,0,path};
        binding.target.kind=core::TargetKind::Sensor;
        binding.target.hid=core::HidOutputSelector{0,{0x20,field.usage,0,0,
            {{0x20,group?std::uint16_t{0x73}:std::uint16_t{0x76},0}}}};
        mapped_motion.bindings.push_back(binding);
    }
    app::OrderedInputProcessor mapped_motion_core(mapped_motion);
    const auto mapped_batch=mapped_motion_core.process(hid_batch);
    check(mapped_batch.hid_sensor_samples.size()==18 && mapped_batch.hid_fields.size()==6,
          "Core must publish all six axes of all three real samples after Mapping");
    for(const auto& sample:mapped_batch.hid_sensor_samples) {
        check(sample.source_report_sequence==hid_batch.sequence && sample.sample_ordinal<3 &&
              sample.timestamp_ns==std::uint64_t(sample.sample_ordinal)*5'000'000 &&
              sample.time_basis==core::OutputSampleTimeBasis::DeviceClock &&
              sample.measurement_time && sample.measurement_time->first==1,
              "mapped sensor history lost ABC order or device-clock provenance");
    }
    check(mapped_motion_core.advance_time(10'000'001).hid_sensor_samples.empty(),
          "a timer publish must not repeat old IMU measurements");
    // Ordered production delivery keeps complete intermediate target states,
    // not only their final held state or a sum of three mouse movements.
    {
        app::OrderedInputProcessor ordered(mapped_motion);
        auto result=ordered.process_ordered(hid_batch);
        check(result.ordered_prefix.size()==2,"three IMU samples yield three independent states");
        std::vector<core::UnifiedOutputFrame> steps=std::move(result.ordered_prefix);
        result.ordered_prefix.clear();steps.push_back(std::move(result));
        for(unsigned i=0;i<3;++i) {
            check(steps[i].ordered_sensor_step && steps[i].hid_sensor_samples.size()==6,
                  "raw IMU keeps all six fields per sample without queue coalescing");
            for(const auto& sample:steps[i].hid_sensor_samples)
                check(sample.sample_ordinal==i && sample.source_report_sequence==hid_batch.sequence,
                      "ordered output retains original packet sequence and sample ordinal");
        }
        bool rejected=false;try{ordered.process_ordered(hid_batch);}catch(const std::invalid_argument&){rejected=true;}
        check(rejected,"a second physical packet with the same sequence is not a continuation");
        app::OrderedInputProcessor mouse(gyro_profile);
        mapper::test::calibrate_hid_replay(mouse,hid_batch);
        auto movement=mouse.process_ordered(hid_batch);
        check(movement.ordered_prefix.size()==2,"mouse retains sample boundaries including zero-count samples");
        double x{},y{};unsigned events{};
        const auto sum=[&](const auto& step){for(const auto& e:step.events)if(e.kind==core::EventKind::MouseMotion){x+=e.x;y+=e.y;++events;}};
        for(const auto& step:movement.ordered_prefix)sum(step);sum(movement);
        check(x==200 && y==100 && events==2,"two measured intervals emit separately without changing total counts");
    }
    // The same public HID values remain usable when no device/sample clock
    // exists. Core estimates only from observed report cadence, never by
    // claiming a synthetic hardware timestamp.
    auto clockless=hid_batch;clockless.hid_sensor_sample_times.clear();
    app::OrderedInputProcessor arrival_core(gyro_profile);
    mapper::test::calibrate_hid_replay(arrival_core,clockless);
    check(arrival_core.process(clockless).events.empty(),
          "first unclocked HID batch cannot claim a prior physical interval");
    clockless.sequence=101;clockless.timestamp_ns=20'000'000;
    const auto estimated=arrival_core.process(clockless);
    check(estimated.events.size()==1 && estimated.events[0].x==200 && estimated.events[0].y==100,
          "Core distributes a known Host report interval across all three unclocked HID samples");
    clockless.sequence=102;clockless.timestamp_ns=1'000'000'000;
    check(arrival_core.process(clockless).events.empty(),
          "a long receive gap cannot become invented Gyro movement");
    clockless.sequence=103;clockless.timestamp_ns=1'010'000'000;
    const auto resumed=arrival_core.process(clockless);
    check(resumed.events.size()==1 && resumed.events[0].x==200 && resumed.events[0].y==100,
          "unclocked HID cadence resumes without losing the sensor collection");
    // Measure the same three-sample report through the formal Core path.
    // Frame preparation is outside the timed section; this is CPU replay,
    // not a physical-device report-rate or end-to-end latency measurement.
    app::OrderedInputProcessor batch_cost_core(gyro_profile);
    std::vector<std::uint64_t> batch_ns,batch_alloc,batch_bytes;
    batch_ns.reserve(1000);batch_alloc.reserve(1000);batch_bytes.reserve(1000);
    auto measured_batch=hid_batch;
    for(unsigned i=0;i<1000;++i) {
        const auto shift=std::uint64_t(i)*10'000'000;
        measured_batch.sequence=100+i;
        measured_batch.timestamp_ns=hid_batch.timestamp_ns+shift;
        for(std::size_t n=0;n<measured_batch.hid_sensor_sample_times.size();++n) {
            auto& stamp=measured_batch.hid_sensor_sample_times[n];
            stamp.timestamp_ns=hid_batch.hid_sensor_sample_times[n].timestamp_ns+shift;
            stamp.source_arrival_timestamp_ns=measured_batch.timestamp_ns;
            if(stamp.measurement_time) stamp.measurement_time->timestamp_ns=stamp.timestamp_ns;
        }
        const auto before_alloc=ordinary_new_calls.load(std::memory_order_relaxed);
        const auto before_bytes=ordinary_new_bytes.load(std::memory_order_relaxed);
        const auto start=std::chrono::steady_clock::now();
        const auto output=batch_cost_core.process(measured_batch);
        const auto end=std::chrono::steady_clock::now();
        check(output.valid,"three-sample Core replay remains valid");
        batch_ns.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(end-start).count());
        batch_alloc.push_back(ordinary_new_calls.load(std::memory_order_relaxed)-before_alloc);
        batch_bytes.push_back(ordinary_new_bytes.load(std::memory_order_relaxed)-before_bytes);
    }
    const auto percentile=[](std::vector<std::uint64_t> values,unsigned p) {
        std::sort(values.begin(),values.end());return values[(values.size()-1)*p/100];
    };
    std::cout<<"hid_three_sample_core_replay p50_ns="<<percentile(batch_ns,50)
             <<" p95_ns="<<percentile(batch_ns,95)
             <<" p99_ns="<<percentile(batch_ns,99)
             <<" ordinary_new_p50="<<percentile(batch_alloc,50)
             <<" ordinary_new_p95="<<percentile(batch_alloc,95)
             <<" ordinary_new_p99="<<percentile(batch_alloc,99)
             <<" ordinary_new_bytes_p50="<<percentile(batch_bytes,50)
             <<" ordinary_new_bytes_p95="<<percentile(batch_bytes,95)
             <<" scope=Core_fixture_not_hardware\n";
    check(old_core.shutdown().valid && hid_core.shutdown().valid,"both DSE Core paths release");
    // 1 ms logical source spacing, measured as CPU-facing replay work. This is
    // not hardware latency, USB throughput, or an RP2350 board measurement.
    auto replay=[&](core::BasicProfile profile){
        app::OrderedInputProcessor processor(std::move(profile));auto sample=frames.front();
        const auto start=std::chrono::steady_clock::now();
        for(unsigned i=0;i<1000;++i){sample.sequence=i+1;sample.timestamp_ns=frames.front().timestamp_ns+i*ms;
            check(processor.process(sample).valid,"1kHz logical Core replay");}
        const auto elapsed=std::chrono::steady_clock::now()-start;
        return std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()/1000;
    };
    const auto legacy_ns=replay(old_profile),hid_ns=replay(new_profile);
    const auto& desc=*frames.front().hid_description;
    std::cout<<"dse_core_1khz_logical_replay legacy_wall_ns_per_frame="<<legacy_ns
             <<" hid_wall_ns_per_frame="<<hid_ns
             <<" hid_report_value_storage_bytes="<<frames.front().hid_report_fields.capacity()*sizeof(input::HidReportFieldValue)
             <<" hid_description_storage_bytes="<<(desc.fields.capacity()*sizeof(input::HidInputField)+
                 desc.collections.capacity()*sizeof(input::HidCollectionNode))
             <<" measurement_scope=Core_fixture_not_hardware\n";
    auto digital_trigger=dse::bytes(dse::capture[0].hex);
    digital_trigger[5]=0;digital_trigger[9]|=0x04;
    t->emit(digital_trigger,dse::capture.back().arrival+ms,11);
    check(frames.size()==11 && frames.back().axes[4]==32767 &&
          frames.back().hid_report_fields[21].logical_value==255 &&
          frames.back().hid_report_fields[21].protocol_value_before_projection==0,
          "DSE digital trigger fallback preserves original analog byte");
    auto short_report=dse::bytes(dse::capture[0].hex);t->emit(std::span(short_report).first(63),dse::capture.back().arrival+2*ms,12);
    short_report[0]=0x31;t->emit(short_report,dse::capture.back().arrival+3*ms,13);
    check(frames.size()==11 && runtime.decode_failures()==2,"invalid/truncated reports never publish fake sensor samples");
    runtime.close();
    check(runtime.protocol_diagnostic().find("PS5_FACTORY_CALIBRATION feature05_count=64 applied=1")!=std::string::npos &&
          runtime.protocol_diagnostic().find("gyro_bias_0_counts=")!=std::string::npos &&
          runtime.protocol_diagnostic().find("gyro_sensitivity_0=")!=std::string::npos,
          "DSE close retains read/applied factory calibration evidence for real App summary");
    check(!t->output_writes && !t->feature_writes,"capture replay no output or feature mutation");
}
void touch_surface_boundaries() {
    Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();t->has_calibration=true;t->calibration=dse::bytes(dse::calibration_hex);
    input::DeviceRuntime runtime(*t,clock,registry);
    std::vector<input::UnifiedPhysicalInputFrame> frames;
    check(runtime.open(dse::endpoint(t,clock).candidate,[&](const auto& f){frames.push_back(f);}),
          "DSE touch boundary fixture opens actual protocol");
    auto put_contact=[](auto& b,unsigned finger,bool active,unsigned id,unsigned x,unsigned y) {
        const unsigned at=finger?37:33;
        b[at]=static_cast<std::uint8_t>((active?0:0x80)|(id&0x7f));
        b[at+1]=static_cast<std::uint8_t>(x);
        b[at+2]=static_cast<std::uint8_t>(((x>>8)&15)|((y&15)<<4));
        b[at+3]=static_cast<std::uint8_t>(y>>4);
    };
    const auto send=[&](unsigned sequence,bool a,unsigned ax,unsigned ay,bool b,unsigned bx,unsigned by) {
        auto wire=dse::bytes(dse::capture.front().hex);
        dse::put_tick(wire,10'000+sequence*3'000);
        put_contact(wire,0,a,11,ax,ay);put_contact(wire,1,b,19,bx,by);
        t->emit(wire,1'000'000'000ULL+sequence*1'000'000ULL,sequence);
        check(frames.size()==sequence,"touch boundary report published once");
        hid_standard_roundtrip(frames.back());
    };
    send(1,true,0,0,false,4095,4095);
    send(2,true,1918,1071,false,4095,4095);
    send(3,true,1919,1079,true,1919,1079);
    send(4,true,1920,1080,true,0,0); // null coordinates, not a global validity bypass
    send(5,false,4095,4095,true,0,0);
    send(6,false,4095,4095,false,4095,4095);
    const auto acceptance=config::ProfileDocument::load(
        std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/hidmaestro203-acceptance-dualsense-edge.json");
    const auto& bindings=acceptance.plan().configuration().bindings;
    const auto source_usage=[&](unsigned id) {
        const auto it=std::find_if(bindings.begin(),bindings.end(),[&](const auto& b){return b.id==id;});
        check(it!=bindings.end() && it->source.hid.has_value(),"DSE semantic button binding missing");
        return it->source.hid->usage;
    };
    check(source_usage(5)==10 && source_usage(6)==11 && // physical L1/R1
          source_usage(7)==5 && source_usage(8)==7 &&  // Share/Options
          source_usage(17)==8 && source_usage(18)==9, // L3/R3
          "DSE physical shoulder/menu/stick-click semantic source binding changed");
    app::OrderedInputProcessor acceptance_core(acceptance.plan());
    for(const auto& frame:frames)
        check(acceptance_core.process(frame).valid,"formal DSE acceptance bindings consume continuous HID reports");
    auto acceptance_transport=std::make_shared<Transport>();
    acceptance_transport->has_calibration=true;
    acceptance_transport->calibration=dse::bytes(dse::calibration_hex);
    auto acceptance_sink=std::make_shared<Sink>();
    app::Orchestrator acceptance_session(registry,clock);

    check(acceptance_session.start_compiled(acceptance.plan(),{{{1,output::all_families,acceptance_sink}}},
              {dse::endpoint(acceptance_transport,clock)})==output::Status::Ok,
          "formal DSE acceptance Profile opens the standard HID App session");
    for(unsigned i=0;i<dse::capture.size();++i) {
        acceptance_transport->emit(dse::bytes(dse::capture[i].hex),dse::capture[i].arrival,i+1);
        check(acceptance_session.synchronize()==output::Status::Ok,
              "formal DSE acceptance Profile processes each source report");
    }
    check(acceptance_session.stats().core_frames==dse::capture.size() &&
          acceptance_session.stats().core_failure_diagnostic.empty(),
          "formal DSE acceptance Profile reaches Core output without startup failure");
    const auto accepted=acceptance_sink->copy();
    check(!accepted.empty() && std::count_if(accepted.front().frame.hid_fields.begin(),
          accepted.front().frame.hid_fields.end(),[](const auto& field){
              return field.kind==core::HidOutputKind::Sensor;
          })==6,"formal DSE Profile delivers all six mapped physical IMU fields");
    check(acceptance_session.shutdown()==output::Status::Ok,
          "formal DSE acceptance Profile stops without a device or driver");
    auto bad_profile=acceptance.plan().configuration();
    bad_profile.bindings[16].source.hid->usage_page=1; // original startup typo
    auto rejected_transport=std::make_shared<Transport>();
    rejected_transport->has_calibration=true;
    rejected_transport->calibration=dse::bytes(dse::calibration_hex);
    app::Orchestrator rejected_session(registry,clock);

    check(rejected_session.start(bad_profile,{{{1,output::all_families,std::make_shared<Sink>()}}},
              {dse::endpoint(rejected_transport,clock)})==output::Status::Ok,
          "bad selector starts before the first input report");
    rejected_transport->emit(dse::bytes(dse::capture.front().hex),dse::capture.front().arrival,1);
    check(rejected_session.synchronize()==output::Status::Error &&
          rejected_session.stats().core_failure_diagnostic.find("bindings=17")!=std::string::npos,
          "first Core rejection retains the exact failing binding for the acceptance log");
    rejected_session.shutdown();
    const auto& d=*frames.front().hid_description;
    check(d.fields[32].logical_max==1919 && d.fields[33].logical_max==1079 &&
          d.fields[36].logical_max==1919 && d.fields[37].logical_max==1079 &&
          d.fields[32].has_null && d.fields[33].has_null,
          "Sony 1920x1080 surface has faithful 0..1919 / 0..1079 HID logical bounds");
    app::OrderedInputProcessor core(core::BasicProfile{});
    for(unsigned i=0;i<frames.size();++i) {
        const auto& f=frames[i];
        check(core.process(f).valid,"Core consumes each DSE touch HID frame");
        const auto* state=core.input_state().find({f.identity,0});
        check(state!=nullptr,"Core owns touch input source");
        const auto contacts=state->touch_readings();
        check(contacts.size()==2 && contacts[0].contact_id==11 && contacts[1].contact_id==19 &&
              contacts[0].active==(i<4) && contacts[1].active==(i==2||i==3||i==4),
              "independent contact identities and staged releases retained");
        if(i==0)check(f.hid_report_fields[32].valid && f.hid_report_fields[33].valid &&
                      *contacts[0].x==0 && *contacts[0].y==0,"active minimum coordinate valid");
        if(i==1)check(f.hid_report_fields[32].valid && f.hid_report_fields[33].valid &&
                      contacts[0].y && *contacts[0].y>0.99,"active 1071 no longer invalid");
        if(i==2)check(f.hid_report_fields[32].valid && f.hid_report_fields[33].valid &&
                      contacts[0].x && contacts[0].y && *contacts[0].x==1 && *contacts[0].y==1 &&
                      contacts[1].x && contacts[1].y && *contacts[1].x==1 && *contacts[1].y==1,
                      "both active contacts reach true surface maxima");
        if(i==3)check(!f.hid_report_fields[32].valid && !f.hid_report_fields[33].valid &&
                      !contacts[0].x && !contacts[0].y && contacts[0].active,
                      "genuine out-of-range coordinates remain null without losing tip state");
        if(i==5)check(!contacts[0].active && !contacts[1].active &&
                      !contacts[0].x && !contacts[1].y,
                      "inactive out-of-range coordinates cannot leave an active contact");
    }
    core::BasicProfile touch_profile;
    for(unsigned finger=0;finger<2;++finger) {
        core::BasicBinding tip{};tip.id=finger+1;
        tip.source.kind=core::SourceKind::Button;
        tip.source.hid=core::HidFieldSelector{0x0d,0x42,1,0,
            {{0x0d,5,0},{0x0d,0x22,static_cast<std::uint16_t>(finger)}}};
        tip.target={core::TargetKind::MouseButton,static_cast<std::size_t>(finger+1)};
        touch_profile.bindings.push_back(tip);
    }
    app::OrderedInputProcessor touch_core(touch_profile);
    std::vector<std::pair<unsigned,bool>> contact_edges;
    for(const auto& f:frames)for(const auto& e:touch_core.process(f).events)
        if(e.kind==core::EventKind::MouseButton)contact_edges.emplace_back(e.code,e.pressed);
    check(contact_edges==std::vector<std::pair<unsigned,bool>>{{1,true},{2,true},{1,false},{2,false}},
          "two Finger Collection bindings preserve independent contact start and release");
    core::BasicProfile virtual_touch;
    for(unsigned finger=0;finger<2;++finger) {
        for(const auto [part,page,usage]:std::array<std::tuple<unsigned,unsigned,unsigned>,4>{
            {{0,0x0d,0x42},{1,0x0d,0x51},{2,1,0x30},{3,1,0x31}}}) {
            core::BasicBinding binding{};binding.id=100+finger*4+part;
            binding.source.kind=part==0?core::SourceKind::Button:core::SourceKind::Axis;
            binding.source.hid=core::HidFieldSelector{static_cast<std::uint16_t>(page),
                static_cast<std::uint16_t>(usage),1,0,
                {{0x0d,5,0},{0x0d,0x22,static_cast<std::uint16_t>(finger)}}};
            binding.target.kind=part==0?core::TargetKind::Button:core::TargetKind::Axis;
            binding.target.hid=core::HidOutputSelector{0,{static_cast<std::uint16_t>(page),
                static_cast<std::uint16_t>(usage),0,0,
                {{0x0d,5,0},{0x0d,0x22,static_cast<std::uint16_t>(finger)}}}};
            virtual_touch.bindings.push_back(binding);
        }
    }
    app::OrderedInputProcessor virtual_core(virtual_touch);
    for(unsigned i=0;i<frames.size();++i) {
        const auto output=virtual_core.process(frames[i]);
        const auto value=[&](unsigned finger,unsigned page,unsigned usage) {
            const auto found=std::find_if(output.hid_fields.begin(),output.hid_fields.end(),[&](const auto& field){
                const auto& identity=field.target.field;
                return identity.usage_page==page && identity.usage==usage &&
                    identity.collection_path.back().instance==finger;
            });
            check(found!=output.hid_fields.end(),"mapped touch field missing");
            return found->value;
        };
        check(output.hid_fields.size()==8 && value(0,0x0d,0x42)==(i<4?1:0) &&
              value(1,0x0d,0x42)==((i==2||i==3||i==4)?1:0),
              "both mapped touch identities must follow their own tip lifecycles");
        if(i==2)check(value(0,1,0x30)==32767 && value(0,1,0x31)==32767 &&
                      value(1,1,0x30)==32767 && value(1,1,0x31)==32767 &&
                      value(0,0x0d,0x51)!=value(1,0x0d,0x51),
                      "DSE full-range movement or two contact IDs were merged");
    }
    auto timed_profile=touch_profile;
    timed_profile.bindings[0].condition.mode=core::TemporalMode::Tap;
    timed_profile.bindings[0].condition.threshold_ns=10*ms;
    timed_profile.bindings[1].condition.mode=core::TemporalMode::Hold;
    timed_profile.bindings[1].condition.threshold_ns=2*ms;
    app::OrderedInputProcessor timed_core(timed_profile);
    std::vector<std::pair<unsigned,bool>> timed_edges;
    for(const auto& f:frames) for(const auto& e:timed_core.process(f).events)
        if(e.kind==core::EventKind::MouseButton) timed_edges.emplace_back(e.code,e.pressed);
    check(timed_edges==std::vector<std::pair<unsigned,bool>>{{2,true},{1,true},{1,false},{2,false}},
          "HID Finger instances support distinct Tap/Hold deadlines and preserve release order");
    core.disconnect({frames.back().identity,0});
    check(core.input_state().sources().empty(),"touch source erased on disconnect");
    runtime.close();
}
void input_summary_cases() {
    app::ValidationObservation o;input::UnifiedPhysicalInputFrame f;f.valid=true;f.capabilities={43,10,3,true,true,2,true};
    f.buttons.resize(43);f.axes.resize(10);f.hats.resize(3);f.touch.resize(2);f.buttons[42]=true;f.axes[9]=-32768;f.hats[2]=9;
    f.touch[0]={true,.2f,.8f,1,true,7};f.battery={true,input::BatteryPowerState::Charging,.7f};f.sequence=1;f.timestamp_ns=300;
    for(unsigned i=0;i<3;++i){input::SensorSample s;s.timestamp_ns=100+i*100;s.source_report_sequence=1;s.source_arrival_timestamp_ns=300;s.timing=input::SensorTiming::ArrivalEstimated;s.gyro={float(i),-float(i),0};s.accel={0,9.8f,0};f.sensor_samples.push_back(s);}o.unified(f);
    f.sequence=2;f.timestamp_ns=600;f.buttons[42]=false;f.axes[9]=32767;f.touch[0]={false,.2f,.8f,0,true,7};f.sensor_samples.clear();o.unified(f);
    std::ostringstream out;o.print(out);const auto text=out.str();
    check(text.find("input_button channel=42 down=1 up=1 active_frames=1 last_held=0")!=std::string::npos&&text.find("input_axis channel=9 observed=1 min=-32768 max=32767")!=std::string::npos,"high controls and transitions observed once per frame, not per IMU");
    check(text.find("batch_min=3 batch_max=3")!=std::string::npos&&text.find("dt_min_ns=100 dt_max_ns=100")!=std::string::npos&&text.find("timing_arrival_estimated=3")!=std::string::npos,"all sample times summarized without fake timing");
    check(text.find("input_touch slot=0 contacts=1 releases=1 active_frames=1 last_active=0 native_id_known=1 first_id=7 last_id=7 id_changes=0")!=std::string::npos,"native touch identity and release preserved");
    f.buttons.resize(257);o.unified(f);std::ostringstream truncated;o.print(truncated);check(truncated.str().find("truncated_frames=1")!=std::string::npos,"diagnostic bound explicit, no input rejection");
}
void device_clock_cases() {
    Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto a=std::make_shared<Transport>(),b=std::make_shared<Transport>();
    input::DeviceRuntime ra(*a,clock,registry),rb(*b,clock,registry);
    std::vector<input::UnifiedPhysicalInputFrame> fa,fb;
    check(ra.open(dse::endpoint(a,clock,1).candidate,[&](const auto& f){fa.push_back(f);}) &&
          rb.open(dse::endpoint(b,clock,2).candidate,[&](const auto& f){fb.push_back(f);}),"same-model instances isolated");
    auto r=dse::bytes(dse::capture[0].hex);
    dse::put_tick(r,0xfffffff0U);a->emit(r,1'000'000'000,1);
    dse::put_tick(r,0x20);a->emit(r,1'000'500'000,2);
    check(fa[1].sensor_timestamp_ns-fa[0].sensor_timestamp_ns==16'000,"wrap delta 48 ticks = 16us, not arrival interval");
    check(fa[1].sensor_samples[0].measurement_time->timestamp_ns==16'000&&fa[1].sensor_samples[0].measurement_time->segment==1,"device wrap preserves independent measurement segment");
    dse::put_tick(r,100);b->emit(r,9'000'000'000,1);
    dse::put_tick(r,6100);b->emit(r,9'003'000'000,2);
    check(fb[1].sensor_timestamp_ns-fb[0].sensor_timestamp_ns==2*ms,"nonfixed device interval 2ms, arrival interval 3ms");
    dse::put_tick(r,6100);b->emit(r,9'004'000'000,3);
    check(fb[2].sensor_timestamp_ns==fb[1].sensor_timestamp_ns && fb[2].sensor_samples.size()==1,"duplicate device timestamp no manufactured dt or stale appended batch");
    dse::put_tick(r,12100);b->emit(r,9'004'500'000,4); // predicted device time 4ms fits arrival
    check(fb[3].sensor_timestamp_ns==9'004'000'000,"keep device interval despite jitter");
    dse::put_tick(r,18100);b->emit(r,9'005'000'000,5); // device estimate ahead by 1ms
    check(fb[4].sensor_timestamp_ns==9'005'000'000,"arrival bound reanchors, never future timestamp");
    check(fb[4].sensor_samples[0].measurement_time->timestamp_ns==6*ms&&fb[4].sensor_samples[0].measurement_time->segment==1,"arrival clamp never changes the 6ms measurement interval");
    dse::put_tick(r,10);b->emit(r,9'006'000'000,6);
    check(fb[5].sensor_timestamp_ns==9'006'000'000,"backward device clock reset rebases safely");
    check(fb[5].sensor_samples[0].measurement_time->timestamp_ns==0&&fb[5].sensor_samples[0].measurement_time->segment==2,"device reset initializes new measurement segment");
    b->emit(r,9'005'000'000,7);check(fb.size()==6 && rb.decode_failures()==1,"regressed host arrival rejected");
    ra.close();rb.close();
    check(ra.open(dse::endpoint(a,clock).candidate,[&](const auto& f){fa.push_back(f);}),"reconnect fresh device instance");
    a->emit(r,100,1);check(fa.back().sensor_timestamp_ns==100,"reconnect discards device-time origin");ra.close();
}
std::vector<output::Delivery> full_app_replay(bool negative=false) {
    Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();
    core::BasicProfile profile;
    auto gyro=binding(1,core::SourceKind::Gyro,0,core::TargetKind::MouseMotion,0);gyro.gyro=core::GyroConfig{};
    gyro.gyro->horizontal_counts_per_radian=1000;gyro.gyro->vertical_counts_per_radian=500;
    gyro.condition.chord_buttons={0};gyro.condition.layer=1;
    profile.layers.push_back({1,{core::SourceKind::Button,4},core::LayerMode::Momentary});
    profile.bindings={gyro,binding(2,core::SourceKind::Button,0,core::TargetKind::Keyboard,65)};
    app::Orchestrator session(registry,clock);

    check(session.start(profile,{{{1,output::all_families,sink}}},{dse::endpoint(t,clock)})==output::Status::Ok,"real App/DSE driver/Core/Output path");
    auto still=dse::bytes(dse::capture[0].hex);
    still[8]=8;still[9]=0;
    dse::put16(still,16,0);dse::put16(still,18,0);dse::put16(still,20,0);
    for(unsigned i=0;i<=2500;++i){dse::put_tick(still,i*12000);
        t->emit(still,(100+4*i)*ms,i+1);
        check(session.synchronize()==output::Status::Ok,"DSE formal App stationary calibration");}
    auto r=dse::bytes(dse::capture[0].hex); // documented mutations of real wire fixture, not new hardware
    dse::put16(r,16,negative ? -1024 : 1024);dse::put16(r,18,negative ? -1024 : 1024);dse::put16(r,20,0);
    r[8]=0x28;r[9]=0x10; // Button0 chord held; Button4 momentary layer held
    constexpr std::array<unsigned,10> ticks{0,3000,9000,12000,21000,24000,30000,33000,39000,42000};
    for(unsigned i=0;i<10;++i) {
        dse::put_tick(r,30'012'000+ticks[i]);t->emit(r,10104*ms+ticks[i]*1000ULL/3, i+2502);
        check(session.synchronize()==output::Status::Ok,"DSE sample delivered once in source order");
        if(!i) check(sink->copy()[2501].frame.events.size()==1 && sink->copy()[2501].frame.events[0].kind==core::EventKind::Keyboard,"first sensor sample no impulse, digital edge once");
    }
    double x{},y{};unsigned presses{};for(const auto& d:sink->copy()) for(const auto& e:d.frame.events) {
        if(e.kind==core::EventKind::MouseMotion) {x+=e.x;y+=e.y;}else if(e.kind==core::EventKind::Keyboard && e.pressed) ++presses;
    }
    // Nominal 1024 => 64 degrees/s, 14ms device time, counts/radian 1000 / 500.
    check(x==(negative ? -15 : 15) && y==(negative ? -7 : 7) && presses==1,"nonuniform device dt, sensitivity, residual and digital edge count");
    r[9]=0;dse::put_tick(r,30'057'000);t->emit(r,10119*ms,2512);check(session.synchronize()==output::Status::Ok,"layer disable");
    check(sink->copy().back().frame.events.empty(),"inactive gyro cannot move");
    r[9]=0x10;dse::put_tick(r,30'060'000);t->emit(r,10120*ms,2513);check(session.synchronize()==output::Status::Ok,"layer re-enable");
    check(sink->copy().back().frame.events.empty(),"re-enable first sample no downtime impulse");
    t->end();check(session.synchronize()==output::Status::Ok,"disconnect drains ordered release");
    check(session.shutdown()==output::Status::Ok && session.stats().final_release_delivered,"DSE app final release");
    const auto deliveries=sink->copy();check(deliveries.size()==2501+14,"stationary calibration + 12 source reports + disconnect + final release, no duplicate");
    for(std::size_t i=0;i<deliveries.size();++i) check(deliveries[i].id==i+1,"ordered unique Delivery IDs");
    check(session.stats().runtime_accepted==2501+12 && session.stats().runtime_decode_failures==0 &&
          session.stats().standard_hid_consumed==2501+12 && session.stats().standard_hid_consumed>0,
          "all DSE reports use binary HID fields and the public sensor-clock sideband");return deliveries;
}
void readiness_and_missing_guard() {
    Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    app::ValidationApp app(registry,clock);auto t=std::make_shared<Transport>();
    check(app.start({app::ValidationMode::Fake,true,false},[&]{return std::vector{dse::endpoint(t,clock)};})==output::Status::Ok,"actual readiness bootstrap");
    auto r=dse::bytes(dse::capture[0].hex);dse::put16(r,18,16384);dse::put16(r,16,8192);
    auto still=dse::bytes(dse::capture[0].hex);
    dse::put16(still,16,0);dse::put16(still,18,0);
    for(unsigned i=0;i<=10000;++i){dse::put_tick(still,i*3000);
        t->emit(still,(100+i)*ms,i+1);
        check(app.session().synchronize()==output::Status::Ok,"DSE stationary calibration");}
    const auto before=app.observation()->samples();
    for(unsigned i=0;i<10;++i) {dse::put_tick(r,(10001+i)*3000);t->emit(r,(10101+i)*ms,10002+i);check(app.session().synchronize()==output::Status::Ok,"ten report former-bug E2E");}
    check(app.observation()->samples()==before+10 && app.observation()->motion()==std::pair<double,double>{0,0},"small motion residual not rounded per report");
    for(unsigned i=10;i<40;++i) {dse::put_tick(r,(10001+i)*3000);t->emit(r,(10101+i)*ms,10002+i);check(app.session().synchronize()==output::Status::Ok,"residual continues");}
    check(app.observation()->motion()==std::pair<double,double>{1,0},"DSE residual accumulates through actual Core to measured Fake");
    check(app.session().shutdown()==output::Status::Ok,"readiness final release");
    app::ValidationObservation observer;observer.require_sensor_batch(true);
    input::UnifiedPhysicalInputFrame missing;missing.capabilities.gyro=true;
    check(!observer.accept_frame(missing),"missing batch detection retained");
    app::ValidationApp recorded(registry,clock);auto captured=std::make_shared<Transport>();
    captured->has_calibration=true;captured->calibration=dse::bytes(dse::calibration_hex);
    check(recorded.start({app::ValidationMode::Fake,true,false},[&]{return std::vector{dse::endpoint(captured,clock)};})==output::Status::Ok,"captured full App initialization");
    unsigned seq{};for(const auto& record:dse::capture) {captured->emit(dse::bytes(record.hex),record.arrival,++seq);check(recorded.session().synchronize()==output::Status::Ok,"exact capture through full App");}
    check(recorded.session().shutdown()==output::Status::Ok && recorded.observation()->samples()==10 &&
          recorded.session().stats().runtime_accepted==10 && recorded.session().stats().core_frames==10 &&
          recorded.session().output_stats().delivered==11,"10 exact reports through Runtime/Core/Output plus final release");
}
void configured_sensitivity_full_app() {
    // Real captured packet layout with explicitly mutated rate/tick fields.
    // Nominal conversion: horizontal=1024 deg/s, vertical=512 deg/s.
    // 39 one-ms intervals: 2 counts/rad -> (1,0); 100 -> (69,-34).
    // The PC Profile alone inverts pitch; both directions use the real DSE
    // protocol, compiler, Core integration and OutputRuntime, with Fake output.
    auto prepare=[](auto& app,const auto& transport){
        auto still=dse::bytes(dse::capture[0].hex);
        dse::put16(still,16,0);dse::put16(still,18,0);dse::put16(still,20,0);
        for(unsigned i=0;i<=10000;++i){dse::put_tick(still,i*3000);
            transport->emit(still,(100+i)*ms,i+1);
            check(app.session().synchronize()==output::Status::Ok,"DSE sensitivity stationary calibration");}
    };
    for(const double sensitivity:{0.,2.,100.}) for(const int direction:{1,-1}) {
        Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
        app::ValidationApp app(registry,clock);auto t=std::make_shared<Transport>();
        app::ValidationRequest request{app::ValidationMode::Fake,true,false};
        request.gyro_horizontal_counts_per_radian=sensitivity;request.gyro_vertical_counts_per_radian=sensitivity;
        check(app.start(request,[&]{return std::vector{dse::endpoint(t,clock)};})==output::Status::Ok,"configured Profile applies through real App compiler");
        std::ostringstream config;app.print_applied_profile(config);
        check(config.str().find("gyro_binding_id=1 enabled=1 activation=Direct layer=NONE chord=NONE")!=std::string::npos &&
              config.str().find("horizontal_counts_per_radian="+std::to_string(static_cast<int>(sensitivity)))!=std::string::npos &&
              config.str().find("horizontal_axis=1 horizontal_sign=1 vertical_axis=0 vertical_sign=-1")!=std::string::npos,
              "successful applied profile, not input echo");
        auto r=dse::bytes(dse::capture[0].hex);
        dse::put16(r,18,direction*16384);dse::put16(r,16,direction*8192);dse::put16(r,20,0);
        prepare(app,t);
        for(unsigned i=0;i<40;++i) {dse::put_tick(r,(10001+i)*3000);t->emit(r,(10101+i)*ms,10002+i);check(app.session().synchronize()==output::Status::Ok,"configured DSE Runtime/Core/Output delivery");}
        const double x=direction*(sensitivity==100 ? 69 : sensitivity==2 ? 1 : 0);
        const double y=-direction*(sensitivity==100 ? 34 : 0);
        auto stats=app.observation()->motion_statistics();
        check(stats.net_x==x && stats.net_y==y && stats.absolute_x==std::abs(x) && stats.absolute_y==std::abs(y),"exact sensitivity and independent axes with retained fractions");
        check(stats.nonzero_events==(sensitivity==100 ? 39 : sensitivity==2 ? 1 : 0),"exact nonzero event count, not merely motion present");
        check(stats.positive_x_events==(direction>0 ? stats.nonzero_events : 0) && stats.negative_x_events==(direction<0 ? stats.nonzero_events : 0) &&
              stats.positive_y_events==(direction<0 ? static_cast<unsigned>(std::abs(y)) : 0) &&
              stats.negative_y_events==(direction>0 ? static_cast<unsigned>(std::abs(y)) : 0),"positive pitch moves desktop up; negative pitch moves down; horizontal unchanged");
        if(sensitivity==100) {
            dse::put16(r,18,-direction*16384);dse::put16(r,16,-direction*8192);
            for(unsigned i=40;i<79;++i) {dse::put_tick(r,(10001+i)*3000);t->emit(r,(10101+i)*ms,10002+i);check(app.session().synchronize()==output::Status::Ok,"reverse motion succeeds");}
            stats=app.observation()->motion_statistics();
            check(stats.net_x==0 && stats.net_y==0 && stats.absolute_x==138 && stats.absolute_y==68 && stats.nonzero_events==78,
                  "opposite rotation cancels net but not absolute motion");
        }
        check(app.session().shutdown()==output::Status::Ok && !t->output_writes && !t->feature_writes,"normal release and no device mutations");
    }
    for(const double horizontal:{100.,1e300}) {
        Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
        app::ValidationApp app(registry,clock);auto t=std::make_shared<Transport>();
        app::ValidationRequest request{app::ValidationMode::Fake,true,false};
        request.gyro_horizontal_counts_per_radian=horizontal;request.gyro_vertical_counts_per_radian=50;
        check(app.start(request,[&]{return std::vector{dse::endpoint(t,clock)};})==output::Status::Ok,"independent per-axis configuration");
        auto r=dse::bytes(dse::capture[0].hex);dse::put16(r,18,16384);dse::put16(r,16,-8192);dse::put16(r,20,0);
        prepare(app,t);
        for(unsigned i=0;i<40;++i) {dse::put_tick(r,(10001+i)*3000);t->emit(r,(10101+i)*ms,10002+i);check(app.session().synchronize()==output::Status::Ok,"asymmetric sensitivity fixture");}
        if(horizontal==100) {
            const auto stats=app.observation()->motion_statistics();
            check(stats.net_x==69 && stats.net_y==17 && stats.absolute_x==69 && stats.absolute_y==17 &&
                  stats.positive_x_events==39 && stats.positive_y_events==17,"independent sensitivities and PC vertical direction");
        } else {
            check(app.observation()->motion()==std::pair<double,double>{0,0},"extreme finite setting follows existing whole-sample accumulator guard, never silently defaults");
        }
        check(app.session().shutdown()==output::Status::Ok,"asymmetric fixture release");
    }
}
struct MissingDevice final : input::ProtocolDevice {
    SensorDevice inner;
    bool initialize(input::ProtocolIO& io) override {return inner.initialize(io);}
    input::DeviceCapabilities capabilities() const override {return inner.capabilities();}
    bool consume(input::RawReport r,input::UnifiedPhysicalInputFrame& f) override {if(!inner.consume(r,f)) return false;f.sensor_samples.clear();f.hid_sensor_sample_times.clear();for(auto& v:f.hid_report_fields)if(v.usage_page==0x20)v.valid=false;return true;}
    void shutdown(input::ProtocolIO& io) noexcept override {inner.shutdown(io);}
};
struct MissingDriver final : input::ProtocolDriver {
    std::string_view id() const noexcept override {return "missing-batch-fixture";}
    int priority() const noexcept override {return 1;}
    bool matches(const input::ProtocolCandidate&) const noexcept override {return true;}
    std::unique_ptr<input::ProtocolDevice> create(const input::ProtocolCandidate&) const override {return std::make_unique<MissingDevice>();}
};
void missing_batch_fails_formally() {
    Clock clock;MissingDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::ValidationApp validation(registry,clock);
    check(validation.start({app::ValidationMode::Desktop,true,true},[&]{return std::vector{endpoint(t,clock,nullptr)};},[&]{return sink;})==output::Status::Ok,"missing-batch rig");
    const std::array<std::uint8_t,3> r{1,0,2};t->emit(r,ms,1);
    check(validation.session().synchronize()==output::Status::Unsupported,"Runtime/App rejects missing IMU before desktop");
    check(validation.session().shutdown()==output::Status::Unsupported && sink->copy().empty(),"no false successful desktop or release");
}
void dse_backpressure_and_deadline() {
    Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    {
        auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();sink->block=true;
        app::Orchestrator session(registry,clock,{64,1,std::chrono::milliseconds(1000)});
        core::BasicProfile p;p.bindings={binding(1,core::SourceKind::Button,0,core::TargetKind::Keyboard,65)};
        check(session.start(p,{{{1,output::all_families,sink}}},{dse::endpoint(t,clock)})==output::Status::Ok,"DSE pressure start");
        auto r=dse::bytes(dse::capture[0].hex);r[8]=0x28;
        dse::put_tick(r,0);t->emit(r,100*ms,1);sink->wait_entered();
        for(unsigned i=1;i<10;++i) {dse::put_tick(r,i*3000);t->emit(r,(100+i)*ms,i+1);}
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        while(session.stats().core_frames<10 && std::chrono::steady_clock::now()<until) std::this_thread::yield();
        check(session.stats().input_frames==10 && session.stats().core_frames==10,
              "DSE reader and Core consume every report despite blocked backend");
        sink->unblock();check(session.synchronize()==output::Status::Ok && session.shutdown()==output::Status::Ok,"pressure drains and final release");
        const auto delivered=sink->copy();const auto output_stats=session.output_stats();
        check(delivered.size()==3 && output_stats.coalesced==8 && output_stats.accepted==11 &&
              output_stats.delivered==3 && delivered[0].frame.sequence==1 && delivered[1].frame.sequence==10,
              "DSE pressure keeps first and latest state plus final release; only stale output snapshots coalesce");
        unsigned press{},release{};for(unsigned i=0;i<delivered.size();++i) {
            if(i)check(delivered[i].id>delivered[i-1].id,"pressure unique ordered IDs");
            for(const auto& e:delivered[i].frame.events) if(e.kind==core::EventKind::Keyboard) {if(e.pressed) ++press;else ++release;}
        }
        check(press==1 && release==1,"pressure no duplicate digital edges");
    }
    {
        auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();app::Orchestrator session(registry,clock);
        auto hold=binding(1,core::SourceKind::Button,0,core::TargetKind::Keyboard,66);hold.condition.mode=core::TemporalMode::Hold;hold.condition.threshold_ns=10*ms;
        core::BasicProfile p;p.bindings={hold};
        check(session.start(p,{{{1,output::all_families,sink}}},{dse::endpoint(t,clock)})==output::Status::Ok,"DSE hold/deadline start");
        auto r=dse::bytes(dse::capture[0].hex);r[8]=0x28;dse::put_tick(r,0);t->emit(r,100*ms,1);
        check(session.synchronize()==output::Status::Ok,"deadline armed after actual DSE frame");
        clock.fire(110*ms);check(session.synchronize()==output::Status::Ok && session.stats().deadlines==1,"DSE deadline without additional input/resampling");
        r[8]=8;dse::put_tick(r,33000);t->emit(r,111*ms,2);
        check(session.synchronize()==output::Status::Ok && session.shutdown()==output::Status::Ok && clock.empty(),"DSE release and timer teardown");
        const auto delivered=sink->copy();check(delivered.size()==4 && delivered[1].frame.events.size()==1 && delivered[1].frame.events[0].pressed &&
            delivered[2].frame.events.size()==1 && !delivered[2].frame.events[0].pressed,"deadline press then source release exactly once");
    }
}

void hid_replay_cost() {
    constexpr unsigned count=1000;
    Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto transport=std::make_shared<Transport>();
    transport->has_calibration=true;transport->calibration=dse::bytes(dse::calibration_hex);
    input::DeviceRuntime runtime(*transport,clock,registry);
    std::vector<input::UnifiedPhysicalInputFrame> frames;frames.reserve(count);
    check(runtime.open(dse::endpoint(transport,clock).candidate,
        [&](const auto& frame){frames.push_back(frame);}),"1kHz DSE replay opens formal Input Runtime");
    std::vector<std::uint64_t> input_ns,input_alloc,input_bytes;
    input_ns.reserve(count);input_alloc.reserve(count);input_bytes.reserve(count);
    auto packet=dse::bytes(dse::capture[0].hex);
    for(unsigned i=0;i<count;++i){
        dse::put_tick(packet,i*3000);
        const auto before_alloc=ordinary_new_calls.load(std::memory_order_relaxed);
        const auto before_bytes=ordinary_new_bytes.load(std::memory_order_relaxed);
        const auto start=std::chrono::steady_clock::now();
        transport->emit(packet,dse::capture[0].arrival+std::uint64_t(i)*1'000'000,i+1);
        const auto finish=std::chrono::steady_clock::now();
        input_ns.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(finish-start).count());
        input_alloc.push_back(ordinary_new_calls.load(std::memory_order_relaxed)-before_alloc);
        input_bytes.push_back(ordinary_new_bytes.load(std::memory_order_relaxed)-before_bytes);
    }
    check(frames.size()==count && runtime.decode_failures()==0,
          "1kHz logical Input replay publishes every HID-semantic frame");
    runtime.close();
    core::BasicBinding gyro{};gyro.id=1;gyro.source.kind=core::SourceKind::Gyro;
    gyro.target={core::TargetKind::MouseMotion,0};gyro.gyro=core::GyroConfig{};
    gyro.gyro->horizontal_counts_per_radian=100;gyro.gyro->vertical_counts_per_radian=100;
    core::BasicProfile profile;profile.bindings.push_back(gyro);
    std::vector<input::UnifiedPhysicalInputFrame> legacy;legacy.reserve(count);
    for(const auto& frame:frames){auto old=frame;old.hid_description.reset();
        old.hid_report_fields.clear();old.hid_sensor_sample_times.clear();legacy.push_back(std::move(old));}
    const auto inspect_component=[&](const auto& samples,bool read_sensor){
        core::InputState state;
        std::vector<std::uint64_t> ns,alloc,bytes;
        ns.reserve(samples.size());alloc.reserve(samples.size());bytes.reserve(samples.size());
        for(const auto& sample:samples){
            const auto before_alloc=ordinary_new_calls.load(std::memory_order_relaxed);
            const auto before_bytes=ordinary_new_bytes.load(std::memory_order_relaxed);
            const auto start=std::chrono::steady_clock::now();
            const auto& source=state.update({sample.identity,0},sample);
            if(read_sensor) {
                const auto sensor=source.sensor_readings();
                check(!sensor.empty(),"HID sensor consumer retains readings");
            }
            const auto finish=std::chrono::steady_clock::now();
            ns.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(finish-start).count());
            alloc.push_back(ordinary_new_calls.load(std::memory_order_relaxed)-before_alloc);
            bytes.push_back(ordinary_new_bytes.load(std::memory_order_relaxed)-before_bytes);
        }
        return std::tuple(std::move(ns),std::move(alloc),std::move(bytes));
    };
    const auto [legacy_state_ns,legacy_state_alloc,legacy_state_bytes]=inspect_component(legacy,false);
    const auto [hid_state_ns,hid_state_alloc,hid_state_bytes]=inspect_component(frames,false);
    const auto [hid_sensor_ns,hid_sensor_alloc,hid_sensor_bytes]=inspect_component(frames,true);
    const auto run_core=[&](const auto& samples){
        app::OrderedInputProcessor processor(profile);
        std::vector<std::uint64_t> ns,alloc,bytes;
        ns.reserve(samples.size());alloc.reserve(samples.size());bytes.reserve(samples.size());
        for(const auto& sample:samples){
            const auto before_alloc=ordinary_new_calls.load(std::memory_order_relaxed);
            const auto before_bytes=ordinary_new_bytes.load(std::memory_order_relaxed);
            const auto start=std::chrono::steady_clock::now();
            const auto output=processor.process(sample);
            const auto finish=std::chrono::steady_clock::now();
            check(output.valid,"1kHz logical Core replay publishes every frame");
            ns.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(finish-start).count());
            alloc.push_back(ordinary_new_calls.load(std::memory_order_relaxed)-before_alloc);
            bytes.push_back(ordinary_new_bytes.load(std::memory_order_relaxed)-before_bytes);
        }
        return std::tuple(std::move(ns),std::move(alloc),std::move(bytes));
    };
    const auto [legacy_ns,legacy_alloc,legacy_bytes]=run_core(legacy);
    const auto [hid_ns,hid_alloc,hid_bytes]=run_core(frames);
    const auto percentile=[](std::vector<std::uint64_t> values,unsigned p){
        std::sort(values.begin(),values.end());return values[(values.size()-1)*p/100];
    };
    const auto print=[&](const char* stage,const auto& ns,const auto& alloc,const auto& bytes){
        std::cout<<"hid_1khz_offline stage="<<stage
                 <<" p50_ns="<<percentile(ns,50)<<" p95_ns="<<percentile(ns,95)
                 <<" p99_ns="<<percentile(ns,99)<<" max_ns="<<*std::max_element(ns.begin(),ns.end())
                 <<" ordinary_new_p50="<<percentile(alloc,50)
                 <<" ordinary_new_p95="<<percentile(alloc,95)
                 <<" ordinary_new_max="<<*std::max_element(alloc.begin(),alloc.end())
                 <<" ordinary_new_bytes_p50="<<percentile(bytes,50)
                 <<" ordinary_new_bytes_p95="<<percentile(bytes,95)<<'\n';
    };
    print("input_runtime_decode_and_capture",input_ns,input_alloc,input_bytes);
    print("legacy_state_update",legacy_state_ns,legacy_state_alloc,legacy_state_bytes);
    print("hid_state_update",hid_state_ns,hid_state_alloc,hid_state_bytes);
    print("hid_state_and_sensor",hid_sensor_ns,hid_sensor_alloc,hid_sensor_bytes);
    print("core_legacy_gyro",legacy_ns,legacy_alloc,legacy_bytes);
    print("core_hid_gyro",hid_ns,hid_alloc,hid_bytes);
    const auto& frame=frames.front();const auto& description=*frame.hid_description;
    std::cout<<"hid_storage_per_device_description_bytes="
             <<description.fields.capacity()*sizeof(input::HidInputField)+
               description.collections.capacity()*sizeof(input::HidCollectionNode)+
               description.raw_report_descriptor.capacity()
             <<" per_frame_field_used_bytes="<<frame.hid_report_fields.size()*sizeof(input::HidReportFieldValue)
             <<" per_frame_field_bytes="<<frame.hid_report_fields.capacity()*sizeof(input::HidReportFieldValue)
             <<" per_frame_clock_used_bytes="<<frame.hid_sensor_sample_times.size()*sizeof(input::HidSensorSampleTime)
             <<" per_frame_clock_bytes="<<frame.hid_sensor_sample_times.capacity()*sizeof(input::HidSensorSampleTime)
             <<" scope=offline_fixture_not_hardware_or_total_process_memory\n";
}
}
void pair_source_clock_diagnostics() {
    app::ValidationObservation observation;
    input::UnifiedPhysicalInputFrame frame;
    frame.valid=true;frame.capabilities.gyro=true;
    const auto emit=[&](std::uint16_t pid,std::uint64_t sample_time) {
        frame.sequence++;frame.timestamp_ns+=10;
        input::SensorSample sample;
        sample.timestamp_ns=sample_time;
        sample.source_identity.vendor_id=0x057e;sample.source_identity.product_id=pid;
        sample.source_report_sequence=frame.sequence;
        sample.source_arrival_timestamp_ns=frame.timestamp_ns;
        frame.sensor_samples={sample};observation.unified(frame);
    };
    emit(0x2006,100);emit(0x2007,50);emit(0x2006,110);emit(0x2007,60);
    std::ostringstream before;observation.print(before);
    check(before.str().find("backwards_timestamps=0")!=std::string::npos &&
          before.str().find("clock_scope=physical_source clock_untracked=0")!=std::string::npos,
          "pair cross-source clocks are not compared as one clock");
    emit(0x2006,90);
    std::ostringstream after;observation.print(after);
    check(after.str().find("backwards_timestamps=1")!=std::string::npos,
          "real same-source regression remains visible");
}
int main() {try {
    pair_source_clock_diagnostics();
    app::test::ps5bt::run();
    captured_protocol();touch_surface_boundaries();input_summary_cases();device_clock_cases();readiness_and_missing_guard();configured_sensitivity_full_app();missing_batch_fails_formally();dse_backpressure_and_deadline();
    const auto a=full_app_replay(),b=full_app_replay();full_app_replay(true);
    check(a.size()==b.size(),"deterministic replay size");
    for(unsigned i=0;i<a.size();++i) {
        check(a[i].id==b[i].id && a[i].frame.sequence==b[i].frame.sequence && a[i].frame.source_timestamp_ns==b[i].frame.source_timestamp_ns && a[i].frame.events.size()==b[i].frame.events.size(),"deterministic replay metadata");
        for(unsigned n=0;n<a[i].frame.events.size();++n) {const auto& x=a[i].frame.events[n];const auto& y=b[i].frame.events[n];check(x.kind==y.kind && x.code==y.code && x.pressed==y.pressed && x.x==y.x && x.y==y.y,"deterministic replay exact motion and events");}
    }
    hid_replay_cost();
    std::cout<<"DSE sensor batch / full App fixture PASS; real hardware NOT RUN\n";return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}}
