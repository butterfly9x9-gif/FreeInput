#pragma once
#include "app/live/ports.h"
#include "app/live/calibration.h"
#include "app/live/gravity_probe.h"
#include "core/geometry/vector.h"
#include <stdexcept>

namespace mapper::app::live {
struct SensorStatus {
    Gravity gravity{};
    Calibration calibration{};
    size_t samples{};
    bool has_bias{};
    bool allow_unverified{};
    std::optional<core::behavior::Triple> offset;
    bool sampling()const{
        return calibration==Calibration::Collecting||calibration==Calibration::Observing||
               calibration==Calibration::Idle||(calibration==Calibration::Failed&&!has_bias);
    }
    bool gravity_blocked()const{return gravity_warning()&&!allow_unverified;}
    bool gravity_warning()const{
        return gravity==Gravity::Rejected||gravity==Gravity::Unconfirmed;
    }
};

// One logical stream selects one physical gyro. Every connection gets a
// separate baseline, including reconnects to a device with the same key.
class SensorSession {
    using Observation=core::behavior::Observation;
    GravityProbe evidence_;
    CalibrationRef connection_=std::make_shared<ConnectionCalibration>();
    Time last_sample_{};
    static constexpr Time verification_limit=4000*ms;
    void publish(SensorStatus& status)const{
        if(status.calibration==Calibration::Unavailable)return;
        const auto& state=connection_->zero.status();
        status.calibration=state.phase;
        status.offset=state.offset;
        status.has_bias=state.offset.has_value();
        status.samples=state.samples;
    }
public:
    void attach(CalibrationRef shared,const Device& device,Time now){
        shared->attach(device,now);
        connection_=std::move(shared);
    }
    void disconnect(SensorStatus& status){
        connection_->zero.disconnect();
        publish(status);
    }
    void connected(SensorStatus& status,Time now){
        if(status.calibration==Calibration::Collecting)begin(status,now);
    }
    void reset(SensorStatus& status,bool gravity,bool processed){
        evidence_={};
        status={gravity?Gravity::Checking:Gravity::Unused,processed?Calibration::Idle:Calibration::Unavailable};
        publish(status);
    }
    void observe(SensorStatus& status,const Observation& f,Time now){
        if(!f.motion||status.gravity==Gravity::Unused||status.gravity_warning())return;
        using namespace core::quaternion_motion;
        Vec3 g{f.gyro[0],f.gyro[1],f.gyro[2]},a{f.accel[0],f.accel[1],f.accel[2]};
        auto result=evidence_.observe(g,a,f.measurement,f.sensor_segment());
        last_sample_=now;
        if(result!=Gravity::Checking)status.gravity=result;
    }
    // Finish the gravity check before acquiring visibility or creating devices.
    // Only a lost connection interrupts verification. No probe frame reaches a binding.
    bool verify(SensorStatus& status,Clock& clock,Source& source){
        if(status.gravity==Gravity::Unused)return true;
        source.arm(true);
        const auto begin=clock.now();
        while(clock.now()-begin<verification_limit){
            Frame f;
            auto read=source.read(16,f);
            if(read==Read::Idle)continue;
            if(read==Read::Lost||read==Read::Overflow)return false;
            if(read!=Read::Sample)throw std::runtime_error("sensor layout changed");
            observe(status,f.data,clock.now());
            if(status.gravity!=Gravity::Checking)break;
        }
        source.disarm();
        if(status.gravity==Gravity::Checking)status.gravity=Gravity::Unconfirmed;
        return true;
    }
    void resume(Time now){last_sample_=now;}
    void feed(SensorStatus& status,Observation* f,Time now,Time received=0){
        collect(status,f,now,received);
        if(f){
            if(status.allow_unverified&&f->motion){
                using namespace core::quaternion_motion;
                if(!finite(Vec3{f->gyro[0],f->gyro[1],f->gyro[2]}))
                    throw std::invalid_argument("GYRO_UNUSABLE: nonfinite sample");
                // An invalid vector cannot enter the estimator or user filters.
                if(!finite(Vec3{f->accel[0],f->accel[1],f->accel[2]}))f->accel={};
            }
            f->gyro_bias=status.offset;
        }
        if(status.gravity==Gravity::Verified&&now-last_sample_>=verification_limit){
            status.gravity=Gravity::Rejected;
        }
    }
    void begin(SensorStatus& status,Time now){
        connection_->zero.begin(now);
        publish(status);
    }
    void collect(SensorStatus& status,const Observation* f,Time now,Time received=0){
        if(f)observe(status,*f,now);
        if(status.calibration==Calibration::Unavailable)return;
        auto& zero=connection_->zero;
        if(f&&f->motion)zero.sample(f->gyro,f->accel,f->measurement,f->sensor_segment(),received?received:now);
        else zero.advance(now);
        publish(status);
    }
};
}
