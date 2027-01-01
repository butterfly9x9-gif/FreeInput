#pragma once
#include "app/live/ports.h"
#include "core/gyro/calibration.h"
#include "app/live/gravity_probe.h"
#include "core/geometry/vector.h"
#include <stdexcept>

namespace mapper::app::live {
enum class Calibration { Unavailable,Idle,Collecting,Ready,Failed };
struct SensorStatus {
    Gravity gravity{};
    Calibration calibration{};
    size_t samples{};
    bool has_bias{};
    bool allow_unverified{};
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
    core::gyro_calibration::ZeroRateBias zero_;
    std::optional<core::behavior::Triple> bias_;
    Time last_sample_{},started_{};
    static constexpr Time verification_limit=4000*ms;
public:
    void reset(SensorStatus& status,bool gravity,bool processed){
        evidence_={};zero_.clear();bias_.reset();
        status={gravity?Gravity::Checking:Gravity::Unused,processed?Calibration::Idle:Calibration::Unavailable};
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
    void feed(SensorStatus& status,Observation* f,Time now){
        if(f){
            observe(status,*f,now);
            if(status.allow_unverified&&f->motion){
                using namespace core::quaternion_motion;
                if(!finite(Vec3{f->gyro[0],f->gyro[1],f->gyro[2]}))
                    throw std::invalid_argument("GYRO_UNUSABLE: nonfinite sample");
                // An invalid vector cannot enter the estimator or user filters.
                if(!finite(Vec3{f->accel[0],f->accel[1],f->accel[2]}))f->accel={};
            }
            f->gyro_bias=bias_;
        }
        if(status.gravity==Gravity::Verified&&now-last_sample_>=verification_limit){
            status.gravity=Gravity::Rejected;
        }
    }
    void begin(SensorStatus& status,Time now){
        zero_.clear();zero_.recalibrate();started_=now;
        status.calibration=Calibration::Collecting;
    }
    void collect(SensorStatus& status,const Observation* f,Time now){
        if(now-started_>=5000*ms){status.calibration=Calibration::Failed;return;}
        if(!f||!f->motion)return;
        observe(status,*f,now);
        const auto& v=f->gyro;
        zero_.consume({}, {float(v[0]),float(v[1]),float(v[2])},
            input::SensorMeasurementTime{f->measurement,f->sensor_segment()},now,1,0);
        for(const auto& event:zero_.take_events()){
            using State=core::gyro_calibration::Status;
            if(event.status==State::Ready){
                bias_=event.bias;
                for(auto& rate:*bias_)rate/=core::geometry::rad;
                status.samples=event.samples;
                status.has_bias=true;
                status.calibration=Calibration::Ready;
            }else if(event.status!=State::Recalibrating)status.calibration=Calibration::Failed;
        }
    }
};
}
