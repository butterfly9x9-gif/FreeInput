#include "core/gyro/calibration.h"
#include "core/core.h"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
using mapper::core::gyro_calibration::ZeroRateBias;
using mapper::core::gyro_calibration::Key;
using mapper::core::gyro_calibration::Status;
namespace {
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
constexpr std::uint64_t ms=1'000'000;
auto sample(ZeroRateBias& c,const Key& key,std::array<float,3> rate,
            std::uint64_t time,std::uint64_t segment=1){
    return c.consume(key,rate,mapper::input::SensorMeasurementTime{time,segment},time,1,0);
}
void rate_and_bias(unsigned hz){
    ZeroRateBias c;Key key{};key.parts[0]=hz;
    const std::array<float,3> bias{.012f,-.023f,.031f};
    bool ready=false;
    for(unsigned i=0;i<=10*hz;++i){
        const auto result=sample(c,key,bias,std::uint64_t(i)*1'000'000'000/hz);
        check(result.corrected.has_value() || result.bias_switched,"initial calibration passes raw gyro until bias switch");
        ready|=result.bias_switched;
    }
    check(ready,"ten second stationary window reaches Ready");
    const auto result=sample(c,key,{bias[0]+.1f,bias[1]-.05f,bias[2]+.07f},
                             10'000'000'000ULL+1'000'000'000/hz);
    check(result.corrected && std::abs((*result.corrected)[0]-.1f)<1e-5f &&
          std::abs((*result.corrected)[1]+.05f)<1e-5f &&
          std::abs((*result.corrected)[2]-.07f)<1e-5f,
          "three independent biases removed without scaling real motion");
    const auto events=c.take_events();
    check(events.size()>=2&&events.back().status==Status::Ready&&
          std::abs(events.back().bias[1]+.023)<1e-5,"Ready event records XYZ bias");
}
void manual_before_bias(){
    for(bool before_first:{false,true}) {
        ZeroRateBias c;Key key{};
        if(!before_first)sample(c,key,{1,0,0},0);
        c.recalibrate();bool switched=false;
        for(unsigned i=0;i<=750;++i) {
            const auto r=sample(c,key,{.01f,0,0},(4+i*4)*ms);
            check(r.corrected.has_value()||r.bias_switched,"manual initial calibration keeps raw rates");
            switched|=r.bias_switched;
        }
        check(switched,"manual calibration before bias uses three-second window");
        check(c.take_events().back().bias_available,"calibration status records bias availability");
    }
}
void lifecycle(){
    ZeroRateBias c;Key a{},b{};a.parts[0]=1;b.parts[0]=2;
    for(unsigned i=0;i<=2500;++i){
        sample(c,a,{.01f,.02f,-.03f},std::uint64_t(i)*4*ms);
        sample(c,b,{-.04f,.05f,.06f},std::uint64_t(i)*4*ms);
    }
    auto x=sample(c,a,{.11f,.02f,-.03f},10004*ms);
    auto y=sample(c,b,{-.04f,.15f,.06f},10004*ms);
    check(x.corrected&&y.corrected&&std::abs((*x.corrected)[0]-.1f)<1e-5f&&
          std::abs((*y.corrected)[1]-.1f)<1e-5f,"physical sources own separate bias");
    c.recalibrate();
    for(unsigned i=0;i<20;++i){
        const auto r=sample(c,a,{.02f,.01f,-.04f},(10008+i*4)*ms);
        check(r.corrected.has_value(),"old bias stays live while recalibrating");
    }
    const auto failed=sample(c,a,{1,0,0},10100*ms);
    check(failed.corrected && std::abs((*failed.corrected)[0]-.99f)<1e-5f,
          "failed recalibration preserves the old bias");
    c.recalibrate();
    bool switched=false;
    for(unsigned i=0;i<=750;++i){
        const auto r=sample(c,a,{.02f,.01f,-.04f},(10104+i*4)*ms);
        switched|=r.bias_switched;
    }
    check(switched,"manual recalibration replaces bias only after valid window");
    x=sample(c,a,{.12f,.01f,-.04f},13108*ms);
    check(x.corrected && std::abs((*x.corrected)[0]-.1f)<1e-5f,
          "new bias is used after switch without changing motion gain");
    const std::array<std::uint64_t,8> prefix{1,0,0,0,0,0,0,0};
    c.erase_prefix(prefix);
    check(sample(c,a,{.02f,.01f,-.04f},0,2).corrected.has_value(),
          "disconnect/reconnect begins a fresh calibration");
    check(sample(c,b,{-.04f,.05f,.06f},13108*ms).corrected.has_value(),
          "disconnecting one source leaves the other bias intact");
}
void time_and_motion_rejection(){
    ZeroRateBias c;Key key{};
    check(sample(c,key,{.5f,0,0},0).corrected.has_value(),"startup motion remains usable while calibration fails");
    check(c.take_events().back().status==Status::Failed,"motion has explicit Failed status");
    for(unsigned i=0;i<50;++i)sample(c,key,{.01f,0,0},std::uint64_t(i)*4*ms);
    check(!sample(c,key,{.01f,0,0},196*ms).corrected,"duplicate measurement time ignored");
    check(!sample(c,key,{.01f,0,0},100*ms).corrected,"backward time cannot advance candidate");
    check(sample(c,key,{.01f,0,0},500*ms).corrected.has_value(),"long gap restarts candidate");
    check(sample(c,key,{.01f,0,0},504*ms,2).corrected.has_value(),"clock segment switch restarts candidate");
    for(unsigned i=1;i<=2500;++i)sample(c,key,{.01f,0,0},(504+i*4)*ms,2);
    check(sample(c,key,{.11f,0,0},10508*ms,2).corrected.has_value(),"stable new time segment can calibrate");
}
void recalibration_deadline_keeps_old_bias(){
    ZeroRateBias c;Key key{};
    for(unsigned i=0;i<=2500;++i)
        sample(c,key,{.01f,0,0},std::uint64_t(i)*4*ms);
    check(c.take_events().back().status==Status::Ready,"initial ten-second bias ready");
    c.recalibrate();c.take_events();
    for(unsigned i=0;i<=30;++i){
        const auto r=sample(c,key,{.02f,0,0},(10004+100*i)*ms);
        check(r.corrected && std::abs((*r.corrected)[0]-.01f)<1e-5f,
              "old bias remains active while recalibration has too few samples");
    }
    const auto events=c.take_events();
    check(!events.empty() && events.back().status==Status::Failed &&
          events.back().old_bias_retained,"three-second incomplete recalibration cancels without replacing bias");
    const auto next=sample(c,key,{.11f,0,0},13104*ms);
    check(next.corrected && std::abs((*next.corrected)[0]-.1f)<1e-5f,
          "cancelled recalibration keeps previous correction");
}
void core_simple_integration(){
    namespace core=mapper::core;
    core::BasicBinding binding{};
    binding.id=1;binding.source.kind=core::SourceKind::Gyro;
    binding.target={core::TargetKind::MouseMotion,0};binding.gyro=core::GyroConfig{};
    binding.gyro->horizontal_axis=0;binding.gyro->vertical_axis=1;
    binding.gyro->horizontal_counts_per_radian=1000;
    core::BasicProfile profile{};profile.bindings.push_back(binding);
    core::CoreProcessor processor(profile);
    const mapper::input::DeviceIdentity device{0x1234,0x5678,1,1,5,0,mapper::input::Bus::Usb};
    auto send=[&](unsigned sequence,std::uint64_t time,float x){
        mapper::input::UnifiedPhysicalInputFrame frame{};
        frame.valid=true;frame.identity=device;frame.capabilities.gyro=true;
        frame.sequence=sequence;frame.timestamp_ns=time;frame.sensor_timestamp_ns=time;
        mapper::input::SensorSample sample{};sample.source_identity=device;
        sample.source_report_sequence=sequence;sample.source_arrival_timestamp_ns=time;
        sample.timestamp_ns=time;sample.gyro={x,-.02f,.03f};
        sample.timing=mapper::input::SensorTiming::DeviceClockAnchored;
        sample.measurement_time=mapper::input::SensorMeasurementTime{time,1};
        frame.sensor_samples.push_back(sample);
        return processor.process(frame);
    };
    bool raw_motion_seen=false;
    for(unsigned i=0;i<=2500;++i){
        const auto out=send(i+1,std::uint64_t(i)*4*ms,.01f);
        raw_motion_seen|=!out.events.empty();
    }
    check(raw_motion_seen,"raw startup rates must reach motion output before calibration");
    check(processor.take_calibration_events().back().status==Status::Ready,
          "Core Simple uses shared calibration and reaches Ready");
    send(2502,10004*ms,.01f); // establish a corrected integration reference
    const auto still=send(2503,10014*ms,.01f);
    check(still.events.empty(),"stationary residual does not drift the mouse");
    const auto moving=send(2504,10024*ms,1.01f);
    check(std::abs(processor.input_state().find({device,0})->current.sensor_samples[0].gyro[0]-1.01f)<1e-6f,
          "Core retains the unmodified physical source sample");
    bool correct_motion=false;
    for(const auto& event:moving.events)
        if(event.kind==core::EventKind::MouseMotion && event.x>=9 && event.x<=11)
            correct_motion=true;
    check(correct_motion,"real rotation keeps its magnitude after bias subtraction");
    profile.bindings[0].gyro->horizontal_counts_per_radian=2000;
    processor.replace_profile(profile);
    send(2505,10034*ms,.01f);
    check(send(2506,10044*ms,.01f).events.empty(),"hot parameter change retains nonzero sensor bias");
    check(processor.take_calibration_events().empty(),"hot edit does not restart zero-rate calibration");
    processor.recalibrate_gyro();
    const auto during=send(2507,10054*ms,1.01f);
    check(!during.events.empty(),"manual recalibration keeps the old bias active");
    processor.disconnect({device,0});
    check(send(1,0,.01f).events.empty(),"reconnect cannot reuse a previous bias");
}
void batch_bias_boundary(){
    namespace core=mapper::core;
    core::BasicBinding binding{};binding.id=1;binding.source.kind=core::SourceKind::Gyro;
    binding.target={core::TargetKind::MouseMotion,0};binding.gyro=core::GyroConfig{};
    binding.gyro->horizontal_axis=0;binding.gyro->horizontal_counts_per_radian=1000;
    core::BasicProfile profile;profile.bindings.push_back(binding);core::CoreProcessor processor(profile);
    mapper::input::UnifiedPhysicalInputFrame frame{};frame.valid=true;frame.sequence=1;frame.capabilities.gyro=true;
    frame.timestamp_ns=frame.sensor_timestamp_ns=10010*ms;
    for(unsigned i=0;i<=1001;++i){
        mapper::input::SensorSample s{};s.timestamp_ns=std::uint64_t(i)*10*ms;
        s.source_arrival_timestamp_ns=frame.timestamp_ns;s.source_report_sequence=1;
        s.timing=mapper::input::SensorTiming::DeviceClockAnchored;
        s.measurement_time=mapper::input::SensorMeasurementTime{s.timestamp_ns,1};
        s.gyro={i==1001?.11f:.01f,0,0};frame.sensor_samples.push_back(s);
    }
    const auto out=processor.process(frame);
    check(out.events.empty(),"bias switch must not replay earlier raw batch into fresh integration baseline");
    const auto& accepted=*processor.input_state().find({})->calibrated_legacy_samples;
    check(accepted.size()==1 && accepted[0].timestamp_ns==10010*ms && std::abs(accepted[0].gyro[0]-.1f)<1e-5,
          "only post-switch corrected measurements survive batch cutover");
    auto next=frame.sensor_samples.back();next.timestamp_ns+=10*ms;next.source_arrival_timestamp_ns=next.timestamp_ns;
    next.measurement_time->timestamp_ns=next.timestamp_ns;next.source_report_sequence=2;
    frame.sequence=2;frame.timestamp_ns=frame.sensor_timestamp_ns=next.timestamp_ns;frame.sensor_samples={next};
    const auto motion=processor.process(frame);
    check(motion.events.size()==1 && motion.events[0].kind==core::EventKind::MouseMotion && motion.events[0].x==1,
          "post-switch measurement interval and corrected gain stay exact");
}

}
int main(){try{for(unsigned hz:{250,500,1000})rate_and_bias(hz);lifecycle();time_and_motion_rejection();recalibration_deadline_keeps_old_bias();
    core_simple_integration();manual_before_bias();batch_bias_boundary();
    std::cout<<"Shared Gyro zero-rate calibration PASS\n";return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
