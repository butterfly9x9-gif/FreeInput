// Copyright (c) 2026 SHUxBUTTERFLY
// Copyright (c) 2026 freeinput contributors
// SPDX-License-Identifier: MIT
#pragma once
#include "contracts/motion_types.h"
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace mapper::core::quaternion_motion {

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
inline Vec3 operator*(Vec3 a, double s) { return {a.x*s,a.y*s,a.z*s}; }
inline Vec3 operator/(Vec3 a, double s) { return a*(1.0/s); }
inline double dot(Vec3 a, Vec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
inline double norm(Vec3 a) { return std::sqrt(dot(a,a)); }

inline Vec3 unit(Vec3 a) { const auto n=norm(a); if(!(n>0)||!std::isfinite(n)) throw std::invalid_argument("zero or nonfinite vector"); return a/n; }

inline Quat operator-(Quat q) { return {-q.w,-q.x,-q.y,-q.z}; }
inline Quat conjugate(Quat q) { return {q.w,-q.x,-q.y,-q.z}; }
inline Quat operator*(Quat a, Quat b) { return {
 a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z,
 a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,
 a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
 a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w}; }
inline double dot(Quat a,Quat b) { return a.w*b.w+a.x*b.x+a.y*b.y+a.z*b.z; }
inline Quat unit(Quat q) { const auto n=std::sqrt(dot(q,q)); if(!(n>0)||!std::isfinite(n)) throw std::invalid_argument("invalid quaternion"); return {q.w/n,q.x/n,q.y/n,q.z/n}; }
inline Vec3 rotate(Quat q, Vec3 v) { q=unit(q); const Vec3 u{q.x,q.y,q.z}; return v + cross(u,v)*(2*q.w) + cross(u,cross(u,v))*2; }
// Full rotation vector in radians, shortest representative; body-local when log(conj(q0)*q1).
inline Vec3 log_rotation(Quat q) { q=unit(q); if(q.w<0)q=-q; const Vec3 v{q.x,q.y,q.z};const auto s=norm(v);return s<1e-12?v*2:v*(2*std::atan2(s,q.w)/s); }
inline Quat exp_rotation(Vec3 v) { const auto a=norm(v); if(!std::isfinite(a))throw std::invalid_argument("nonfinite rotation");const auto k=a<1e-12?0.5:std::sin(a/2)/a;return unit({std::cos(a/2),v.x*k,v.y*k,v.z*k}); }
inline Quat from_to(Vec3 a,Vec3 b) { a=unit(a);b=unit(b);const auto d=dot(a,b);if(d>1-1e-12)return {}; if(d< -1+1e-12){Vec3 axis=std::abs(a.x)<0.9?cross(a,{1,0,0}):cross(a,{0,1,0});return exp_rotation(unit(axis)*std::numbers::pi);}const auto c=cross(a,b);return unit({1+d,c.x,c.y,c.z}); }
}
