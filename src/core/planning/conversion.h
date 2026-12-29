#pragma once
#include <string_view>

namespace mapper::core::planning {
// Capabilities describe a signal and a requested transfer, never a device pair.
enum class Signal { Button, Direction, Scalar, Vector, AngularRate, Posture, SixAxis,
                    TouchButton, TouchVector, Contacts, Position, Delta };
enum class Transfer { Button, Wheel, Directions, Fixed, Speed, Continuous, Angle,
                      Relative, RawMotion, Match, RawTouch, Absolute, Offset };
enum class Conversion { Reject, NeedProjection, Edge, Hold, Impulse, DirectionBits,
    FixedValue, DirectionToTurn, Normalize, Velocity, Integrate,
    RelativeDelta, Passthrough, MatchSpace, AbsolutePoint, OffsetPoint, DisplacementToTurn, PressTravel };

inline constexpr Conversion convert(Signal signal,Transfer target,bool scalar_target=false,
                                    bool projection_selected=false) noexcept {
    using S=Signal;
    using T=Transfer;
    using C=Conversion;
    if(signal==S::Contacts)return target==T::RawTouch?C::Passthrough:C::Reject;
    if(signal==S::SixAxis)return target==T::RawMotion?C::Passthrough:C::Reject;
    if(signal==S::Posture)return target==T::Button?C::Edge:C::Reject;
    const bool touch=signal==S::TouchVector||signal==S::Position||signal==S::Delta;
    const bool angular=signal==S::AngularRate;
    const bool plane=signal==S::Vector||signal==S::Direction||touch||angular;
    switch(target){
    case T::Button:return touch||angular?C::Reject:C::Hold;
    case T::Wheel:return touch||angular?C::Reject:C::Impulse;
    case T::Fixed:return touch||angular?C::Reject:C::FixedValue;
    case T::Speed:
        // Velocity consumes normalized travel. Converting degrees/s to
        // counts requires the calibrated angle transfer.
        return angular||signal==S::TouchButton?C::Reject:C::Velocity;
    case T::Continuous:
        // A scalar output owns no angular calibration. Selecting an axis
        // alone cannot turn degrees/s into normalized travel.
        if(signal==S::TouchButton||(angular&&scalar_target))return C::Reject;
        // Discrete directions carry a bit for directional consumers and a
        // pressed level for one-sided travel. Only genuine planes need X/Y.
        if(scalar_target&&(signal==S::Button||signal==S::Direction))return C::PressTravel;
        if(plane&&scalar_target&&!projection_selected)return C::NeedProjection;
        return C::Normalize;
    case T::Directions:return plane&&!angular?C::DirectionBits:C::Reject;
    case T::Angle:
        if(angular)return C::Integrate;
        if(signal==S::Delta)return C::DisplacementToTurn;
        return signal==S::Vector||signal==S::Direction||signal==S::TouchVector?C::DirectionToTurn:C::Reject;
    case T::Match:
        return signal==S::Vector||signal==S::Direction||signal==S::Scalar||
               signal==S::TouchVector||angular?C::MatchSpace:C::Reject;
    case T::Offset:return (plane&&!angular)||signal==S::Scalar?C::OffsetPoint:C::Reject;
    case T::Absolute:return signal==S::Position?C::AbsolutePoint:C::Reject;
    case T::Relative:return signal==S::Delta?C::RelativeDelta:C::Reject;
    default:return C::Reject;
    }
}
}
