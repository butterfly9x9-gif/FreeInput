#pragma once
#include "core/behavior/motion_types.h"
#include <memory>
#include <optional>
#include "core/gyro/quaternion_motion/attitude.h"

namespace mapper::core::behavior {
// Rates are body X (pitch), Y (yaw), Z (roll) in degrees/second.
// Only aim modes populate plane. No slot or behavior owns these filters.
struct MotionSample {
    bool enabled{},fresh{};
    double seconds{};
    Triple body{},spatial{},shaped{};
    Vec plane{},projected{};
};
class MotionPipeline {
    quaternion_motion::Attitude pose;
    gyro_filter::Engine space,flat;
    std::unique_ptr<gyro_filter::Engine> depth,roll;
    struct Gate {
        bool down{},latched{};
        bool open(const Motion&,const Observation&);
    } gate;
    bool enabled{};
    filters::Chain spatial,planar,banking;
public:
    void readings(auto emit)const{
        emit(3,spatial);emit(2,planar);emit(1,banking);
    }
    void prepare(const Motion&,const filters::Factory*);
    void reset_measurement();
    void disconnect(){gate={};reset_measurement();}
    bool activation(const Motion& c,const Observation& f){return gate.open(c,f);}
    MotionSample process_enabled(const Motion&,const Observation&,double,const filters::Controls&,bool active);
    MotionSample process(const Motion&,const Observation&,double,const filters::Controls& controls={});
};
}
