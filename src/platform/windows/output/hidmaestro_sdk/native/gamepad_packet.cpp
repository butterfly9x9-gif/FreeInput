#include "gamepad_packet.h"
#include "platform/windows/output/pc_session.h"
#include <algorithm>
#include <cmath>

namespace mapper::platform::windows::output::sdk {
namespace {
std::uint8_t byte(float value) {
    return static_cast<std::uint8_t>(std::lround(value*255.0f));
}
std::uint16_t word(float value) {
    return static_cast<std::uint16_t>(std::lround(value*65535.0f));
}
void le16(std::uint8_t* out,std::uint16_t v) {
    out[0]=static_cast<std::uint8_t>(v);out[1]=static_cast<std::uint8_t>(v>>8);
}
}
bool encode_gamepad(Persona persona,const GamepadState& s,EncodedGamepad& out) noexcept {
    if(s.hat>8 || s.buttons&~0x3ffu)return false;
    for(const float v:s.axes)if(!std::isfinite(v)||v<0||v>1)return false;
    out={};
    if(persona==Persona::DualShock4) {
        // Byte offsets and lifted contacts match the historical Bridge's
        // FillDs4Report: 63 data bytes after USB Report ID 0x01.
        out.hid_size=63;
        auto* p=out.hid_data.data();
        p[0]=byte(s.axes[0]);p[1]=byte(s.axes[1]);
        p[2]=byte(s.axes[2]);p[3]=byte(s.axes[3]);
        const auto b=s.buttons;
        p[4]=static_cast<std::uint8_t>((s.hat?s.hat-1:8) |
            ((b&(1u<<2))?0x10:0) | ((b&1u)?0x20:0) |
            ((b&(1u<<1))?0x40:0) | ((b&(1u<<3))?0x80:0));
        p[5]=static_cast<std::uint8_t>(((b&(1u<<4))?1:0) |
            ((b&(1u<<5))?2:0) | (s.axes[4]>0?4:0) |
            (s.axes[5]>0?8:0) | ((b&(1u<<6))?0x10:0) |
            ((b&(1u<<7))?0x20:0) | ((b&(1u<<8))?0x40:0) |
            ((b&(1u<<9))?0x80:0));
        p[7]=byte(s.axes[4]);p[8]=byte(s.axes[5]);
        p[32]=1;p[34]=0x80;p[38]=0x80;
        return true;
    }
    if(persona==Persona::Xbox360) {
        // Historical xbox-360-wired descriptor: X/Y/Rx/Ry, combined Z,
        // split Vx/Vy, ten buttons and a four-bit hat. The SDK's
        // HidReportBuilder synthesizes Z = .5 + (RT-LT)*.5.
        out.hid_size=18;out.has_gip=true;
        auto* p=out.hid_data.data();
        for(std::size_t i=0;i<4;++i)le16(p+i*2,word(s.axes[i]));
        le16(p+8,word(std::clamp(0.5f+(s.axes[5]-s.axes[4])*0.5f,0.0f,1.0f)));
        le16(p+10,word(s.axes[4]));le16(p+12,word(s.axes[5]));
        p[14]=static_cast<std::uint8_t>(s.buttons);
        p[15]=static_cast<std::uint8_t>(((s.buttons>>8)&3u)|((s.hat&15u)<<2));
        auto* g=out.gip_data.data();
        for(std::size_t i=0;i<4;++i)le16(g+i*2,word(s.axes[i]));
        le16(g+8,static_cast<std::uint16_t>(std::lround(s.axes[4]*1023.0f)));
        le16(g+10,static_cast<std::uint16_t>(std::lround(s.axes[5]*1023.0f)));
        const auto b=s.buttons;
        g[12]=static_cast<std::uint8_t>((b&15u)|((b&(1u<<4))?0x10:0)|
            ((b&(1u<<5))?0x20:0)|((b&(1u<<8))?0x40:0)|((b&(1u<<9))?0x80:0));
        g[13]=static_cast<std::uint8_t>(((b&(1u<<6))?1:0)|((b&(1u<<7))?2:0)|((s.hat&15u)<<2));
        return true;
    }
    return false;
}
}
