#include "core/gyro/quaternion_motion/gravity_evidence.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace mapper::core::quaternion_motion {
void GravityEvidence::observe(Vec3 gyro,Vec3 accel,std::uint64_t time,std::uint64_t clock_segment,std::uint64_t max_gap) {
    // Sustained exact component locking is a usability warning, not a claim
    // about the hardware fault. Time is continuous measurement time: duplicate
    // timestamps, held values and reconnect gaps cannot add activity evidence.
    if(finite(accel)){
        const bool restart=!fixed_axis_seen_||fixed_axis_segment_!=clock_segment||
            time<fixed_axis_last_||time-fixed_axis_last_>max_gap;
        if(restart){
            fixed_axis_seen_=true;fixed_axis_segment_=clock_segment;
            fixed_axis_since_.fill(time);other_axis_changes_={};
        }else if(time>fixed_axis_last_){
            const std::array<double,3> current{accel.x,accel.y,accel.z};
            const std::array<double,3> previous{fixed_axis_previous_.x,fixed_axis_previous_.y,fixed_axis_previous_.z};
            for(unsigned axis=0;axis<3;++axis){
                if(current[axis]!=previous[axis]){
                    fixed_axis_since_[axis]=time;other_axis_changes_[axis]={};
                    continue;
                }
                bool others_active=true;
                for(unsigned other=0;other<3;++other)if(other!=axis){
                    auto& changes=other_axis_changes_[axis][other];
                    if(current[other]!=previous[other])changes=std::min(8u,changes+1);
                    others_active=others_active&&changes>=8;
                }
                if(time-fixed_axis_since_[axis]>=3'000'000'000ULL&&others_active){
                    verified=false;
                    throw std::invalid_argument("ACCEL_UNUSABLE: suspected fixed axis for 3 seconds while other axes change");
                }
            }
        }
        if(restart||time>fixed_axis_last_){fixed_axis_previous_=accel;fixed_axis_last_=time;}
    }else fixed_axis_seen_=false;
    // Positive evidence is separate from "no fault yet". A stationary 1g
    // value cannot establish whether gravity responds correctly to tilt.
    if(!verified&&finite(gyro)&&finite(accel)&&norm(accel)>1e-8){
        if(!agreement_seen_||agreement_segment_!=clock_segment||time<agreement_last_||
           time-agreement_last_>max_gap||time-agreement_first_>2'000'000'000ULL){
            agreement_seen_=true;agreement_first_=agreement_last_=time;agreement_segment_=clock_segment;
            agreement_anchor_=unit(accel);agreement_accel_=accel;agreement_rotation_={};
            component_changes_={};previous_accel_=accel;
        }else if(time>agreement_last_){
            for(unsigned i=0;i<3;++i){
                const double current=i==0?accel.x:i==1?accel.y:accel.z;
                const double previous=i==0?previous_accel_.x:i==1?previous_accel_.y:previous_accel_.z;
                if(current!=previous)component_changes_[i]=std::min(8u,component_changes_[i]+1);
            }
            previous_accel_=accel;
            agreement_rotation_=unit(agreement_rotation_*exp_rotation(gyro*(double(time-agreement_last_)*1e-9)));
            agreement_last_=time;
            const auto expected=rotate(conjugate(agreement_rotation_),agreement_anchor_);
            const auto magnitude=norm(accel);
            Vec3 axis{1,0,0};
            if(std::abs(agreement_accel_.y)>std::abs(agreement_accel_.x))axis={0,1,0};
            if(std::abs(agreement_accel_.z)>std::abs(dot(agreement_accel_,axis)))axis={0,0,1};
            const bool responsive=std::all_of(component_changes_.begin(),component_changes_.end(),[](auto count){return count>=8;});
            const bool agrees_with_tilt=dot(agreement_anchor_,expected)<0.866025404&&
                dot(expected,unit(accel))>0.984807753&&std::abs(dot(accel-agreement_accel_,axis))>0.49;
            verified=time-agreement_first_>=750'000'000ULL&&std::abs(magnitude-9.80665)<0.981&&
                (responsive||agrees_with_tilt);
        }
    }
    const bool empty=norm(accel)<1e-8;
    const Vec3 direction=empty?Vec3{}:unit(accel);
    if(seen && segment==clock_segment && time<=last)return;
    constexpr double gravity=9.80665;
    constexpr double cos_one_degree=0.999847695;
    constexpr double cos_thirty_degrees=0.866025404;
    stable_direction=stable_direction && (empty || dot(direction,anchor)>=cos_one_degree);
    stable_component=stable_component && dot(accel,component_axis)==initial_component;
    if(!seen || clock_segment!=segment || time-last>max_gap || time-first>2'000'000'000ULL ||
       empty!=zero || (!stable_direction && !stable_component)) {
        seen=true;
        zero=empty;
        first=last=time;
        segment=clock_segment;
        anchor=direction;
        rotation={};
        stable_direction=true;
        // Some compatibility reports keep exactly one component at 1 g while
        // the other two vary. Track only a dominant, gravity-sized component.
        component_axis={1,0,0};
        if(std::abs(accel.y)>std::abs(accel.x))component_axis={0,1,0};
        if(std::abs(accel.z)>std::abs(dot(accel,component_axis)))component_axis={0,0,1};
        initial_component=dot(accel,component_axis);
        stable_component=std::abs(std::abs(initial_component)-gravity)<0.02*gravity &&
                         std::abs(norm(accel)-gravity)<0.05*gravity;
        return;
    }
    rotation=unit(rotation*exp_rotation(gyro*(double(time-last)*1e-9)));
    last=time;
    if(time-first<750'000'000ULL)return;
    if(empty)throw std::invalid_argument("ACCEL_UNUSABLE: sustained zero acceleration");
    const Vec3 predicted=rotate(conjugate(rotation),anchor);
    if(stable_direction && dot(anchor,predicted)<cos_thirty_degrees)
        throw std::invalid_argument("ACCEL_UNUSABLE: gravity direction unchanged despite measured tilt");
    if(stable_component && std::abs(dot(predicted-anchor,component_axis))>0.20)
        throw std::invalid_argument("ACCEL_UNUSABLE: gravity component locked despite measured tilt");
}
}
