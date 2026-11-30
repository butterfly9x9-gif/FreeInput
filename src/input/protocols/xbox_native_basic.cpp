#include "input/protocols/xbox_native_basic.h"
#include "input/native_state.h"
#include "input/protocols/xbox_hid_state.h"
#include <array>
#include <cmath>
namespace mapper::input::protocols {
DeviceCapabilities xbox_native_basic_capabilities(bool guide,bool battery,bool feedback) noexcept {
    DeviceCapabilities c;c.button_count=guide ? 11:10;c.axis_count=6;c.hat_count=1;c.battery=battery;
    c.rumble=c.feedback_low_high=feedback;return c;
}
bool normalize_xbox_native_basic(const XboxNativeBasic& v,UnifiedPhysicalInputFrame& out) {
    if(v.hat>15)return false;
    UnifiedPhysicalInputFrame f;f.capabilities=xbox_native_basic_capabilities(v.guide_supported,v.battery_supported,v.feedback_supported);
    f.buttons.assign(v.buttons.begin(),v.buttons.end());f.axes.resize(6);f.hats={v.hat};
    if(v.guide_supported)f.buttons.push_back(v.guide_pressed);
    if(v.battery_supported)f.battery=v.battery;
    for(unsigned i=0;i<4;++i)if(!normalize_native_axis((i==1||i==3)?-v.sticks[i]:v.sticks[i],NativeAxisDomain::Signed,f.axes[i]))return false;
    for(unsigned i=0;i<2;++i)if(!normalize_native_axis(v.triggers[i],NativeAxisDomain::Unipolar,f.axes[4+i]))return false;
    // XInput's normalized LT/RT originate as independent 8-bit readings.
    // This logical HID view does not claim a physical HID descriptor or tick.
    if(!xbox_hid::publish(f,255,{unsigned(std::lround(v.triggers[0]*255.0)),
                                 unsigned(std::lround(v.triggers[1]*255.0))}))return false;
    f.valid=true;out=std::move(f);return true;
}
}
