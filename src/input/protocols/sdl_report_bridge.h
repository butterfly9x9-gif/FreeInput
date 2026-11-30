#pragma once
#include "input/protocol.h"
#include <algorithm>
#include <cmath>
#include <cstring>

// Private publication vocabulary for mechanically retained protocol functions.
// This is not SDL_Joystick state/lifecycle or an SDL event queue. Each call
// updates the current canonical snapshot owned by the one ProtocolDevice.
namespace mapper::input::protocols::sdl_slice {
using Uint8=std::uint8_t;using Uint16=std::uint16_t;using Uint64=std::uint64_t;
using Sint16=std::int16_t;
constexpr int USB_PACKET_LENGTH=64,SDL_MIN_SINT16=-32768,SDL_MAX_SINT16=32767;
// SDL source labels are translated once into local numbered channels. No
// Gamepad API or fixed layout is imposed on the public Input/Core contract.
constexpr int SDL_GAMEPAD_BUTTON_SOUTH=0,SDL_GAMEPAD_BUTTON_EAST=1,
    SDL_GAMEPAD_BUTTON_WEST=2,SDL_GAMEPAD_BUTTON_NORTH=3,
    SDL_GAMEPAD_BUTTON_LEFT_SHOULDER=4,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER=5,
    SDL_GAMEPAD_BUTTON_BACK=6,SDL_GAMEPAD_BUTTON_START=7,
    SDL_GAMEPAD_BUTTON_LEFT_STICK=8,SDL_GAMEPAD_BUTTON_RIGHT_STICK=9,
    SDL_GAMEPAD_BUTTON_GUIDE=10;
constexpr int SDL_GAMEPAD_AXIS_LEFTX=0,SDL_GAMEPAD_AXIS_LEFTY=1,
    SDL_GAMEPAD_AXIS_RIGHTX=2,SDL_GAMEPAD_AXIS_RIGHTY=3,
    SDL_GAMEPAD_AXIS_LEFT_TRIGGER=4,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER=5;
constexpr Uint8 SDL_HAT_CENTERED=0,SDL_HAT_UP=1,SDL_HAT_RIGHT=2,
    SDL_HAT_DOWN=4,SDL_HAT_LEFT=8,SDL_HAT_RIGHTUP=3,SDL_HAT_RIGHTDOWN=6,
    SDL_HAT_LEFTDOWN=12,SDL_HAT_LEFTUP=9;
constexpr int SDL_POWERSTATE_ON_BATTERY=1;
struct ReportState {UnifiedPhysicalInputFrame frame;Uint64 timestamp_ns{};bool invalid{};};
using SDL_Joystick=ReportState;
struct IoDevice {ProtocolIO* dev;};
inline void SDL_SendJoystickButton(Uint64,ReportState* s,int n,bool value) {
    if(n<0 || std::size_t(n)>=s->frame.buttons.size()){s->invalid=true;return;}
    s->frame.buttons[n]=value;
}
inline void SDL_SendJoystickAxis(Uint64,ReportState* s,int n,Sint16 value) {
    if(n<0 || std::size_t(n)>=s->frame.axes.size()){s->invalid=true;return;}
    s->frame.axes[n]=value;
}
inline void SDL_SendJoystickHat(Uint64,ReportState* s,int n,Uint8 value) {
    if(n<0 || std::size_t(n)>=s->frame.hats.size() || value>15){s->invalid=true;return;}
    s->frame.hats[n]=value;
}
inline void SDL_SendJoystickPowerInfo(ReportState* s,int power,int percent) {
    if(power!=SDL_POWERSTATE_ON_BATTERY || percent<0 || percent>100){s->invalid=true;return;}
    s->frame.battery={true,BatteryPowerState::Discharging,percent/100.f};
}
inline int SDL_hid_write(ProtocolIO* io,const Uint8* data,std::size_t size) {return io->write({data,size});}
inline float SDL_roundf(float value){return std::round(value);}
inline void* SDL_memcpy(void* dst,const void* src,std::size_t size){return std::memcpy(dst,src,size);}
template<class A,class B>constexpr auto SDL_min(A a,B b){return a<b ? a:b;}
}
