#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <Xinput.h>
#include "platform/windows/xinput_source.h"
#include <algorithm>
#include <cctype>
namespace mapper::platform::windows {
std::vector<BoundXboxSource> discover_gameinput_sources(mapper::input::PlatformServices&, unsigned);
namespace {
XInputResult status(DWORD e){return e==ERROR_SUCCESS?XInputResult::Ok:e==ERROR_DEVICE_NOT_CONNECTED?XInputResult::Disconnected:XInputResult::Error;}
class Api final:public XInputApi {
    using StateEx=DWORD(WINAPI*)(DWORD,XINPUT_STATE*);
    using Battery=DWORD(WINAPI*)(DWORD,BYTE,XINPUT_BATTERY_INFORMATION*);
    StateEx state_ex_{};Battery battery_{};
    std::array<mapper::input::BatteryState,4> batteries_{};
    std::array<ULONGLONG,4> battery_time_{};
    std::array<bool,4> battery_read_{};
    std::array<bool,4> feedback_supported_{};
public:
    std::vector<BoundXboxSource> discover_bound(mapper::input::PlatformServices& clock) override {
        unsigned occupied_slots=0;
        for(unsigned slot=0;slot<4;++slot)
            if(available(slot)==XInputResult::Ok)occupied_slots|=1u<<slot;
        return discover_gameinput_sources(clock,occupied_slots);
    }
    XInputResult available(unsigned slot) override {
        if(slot>=4)return XInputResult::Error;
        // SDL's optional ordinal-100 Guide path; use only the already-loaded
        // system DLL, never install/update anything or add a runtime package.
        if(auto dll=GetModuleHandleW(L"xinput1_4.dll")){
            state_ex_=reinterpret_cast<StateEx>(GetProcAddress(dll,MAKEINTRESOURCEA(100)));
            battery_=reinterpret_cast<Battery>(GetProcAddress(dll,"XInputGetBatteryInformation"));
        }
        XINPUT_CAPABILITIES caps{};auto s=status(XInputGetCapabilities(slot,XINPUT_FLAG_GAMEPAD,&caps));
        // XInput alone cannot distinguish a replaced physical controller or
        // a newly created virtual controller occupying the same slot. Never
        // send motors until a device-bound identity is actually verified.
        // The mock-backed native actuator remains available for integration
        // work, but a slot/capability flag is not ownership evidence.
        feedback_supported_[slot]=false;
        if(s!=XInputResult::Ok)return s;
        return caps.Type==XINPUT_DEVTYPE_GAMEPAD ? XInputResult::Ok:XInputResult::Error;
    }
    mapper::input::DeviceCapabilities capabilities(unsigned slot) const override {
        return mapper::input::protocols::xbox_native_basic_capabilities(state_ex_!=nullptr,battery_!=nullptr,
            slot<feedback_supported_.size() && feedback_supported_[slot]);
    }
    XInputResult set_vibration(unsigned slot,std::uint8_t low,std::uint8_t high) override {
        if(slot>=feedback_supported_.size() || !feedback_supported_[slot])return XInputResult::Error;
        XINPUT_VIBRATION value{static_cast<WORD>(unsigned(low)*257u),static_cast<WORD>(unsigned(high)*257u)};
        return status(XInputSetState(slot,&value));
    }
    XInputResult read(unsigned slot,XInputSample& out) override {
        if(slot>=4)return XInputResult::Error;
        XINPUT_STATE v{};auto s=status(state_ex_ ? state_ex_(slot,&v):XInputGetState(slot,&v));if(s!=XInputResult::Ok){battery_read_[slot]=false;return s;}
        XInputSample next;next.update_id=v.dwPacketNumber;
        next.state.feedback_supported=feedback_supported_[slot];
        constexpr std::array<WORD,10> masks{XINPUT_GAMEPAD_A,XINPUT_GAMEPAD_B,XINPUT_GAMEPAD_X,XINPUT_GAMEPAD_Y,XINPUT_GAMEPAD_LEFT_SHOULDER,XINPUT_GAMEPAD_RIGHT_SHOULDER,XINPUT_GAMEPAD_BACK,XINPUT_GAMEPAD_START,XINPUT_GAMEPAD_LEFT_THUMB,XINPUT_GAMEPAD_RIGHT_THUMB};
        for(unsigned i=0;i<10;++i)next.state.buttons[i]=(v.Gamepad.wButtons&masks[i])!=0;
        next.state.guide_supported=state_ex_!=nullptr;next.state.guide_pressed=(v.Gamepad.wButtons&0x0400)!=0;
        next.state.battery_supported=battery_!=nullptr;
        const auto now=GetTickCount64();
        if(battery_&&(!battery_read_[slot]||now-battery_time_[slot]>=60'000)){
            XINPUT_BATTERY_INFORMATION info{};batteries_[slot]={};
            if(battery_(slot,BATTERY_DEVTYPE_GAMEPAD,&info)==ERROR_SUCCESS){
                if(info.BatteryType==BATTERY_TYPE_WIRED)batteries_[slot]={false,mapper::input::BatteryPowerState::Wired,0}; // no invented battery percentage
                else if((info.BatteryType==BATTERY_TYPE_ALKALINE||info.BatteryType==BATTERY_TYPE_NIMH)&&info.BatteryLevel<=BATTERY_LEVEL_FULL){
                    constexpr float levels[]{.1f,.4f,.7f,1.f};batteries_[slot]={true,mapper::input::BatteryPowerState::Discharging,levels[info.BatteryLevel]};
                }
            }
            battery_read_[slot]=true;battery_time_[slot]=now;
        }
        next.state.battery=batteries_[slot];
        std::array<SHORT,4> sticks{v.Gamepad.sThumbLX,v.Gamepad.sThumbLY,v.Gamepad.sThumbRX,v.Gamepad.sThumbRY};
        for(unsigned i=0;i<4;++i)next.state.sticks[i]=double(sticks[i])/(sticks[i]<0?32768.:32767.);
        next.state.triggers={v.Gamepad.bLeftTrigger/255.,v.Gamepad.bRightTrigger/255.};
        constexpr std::array<WORD,4> directions{XINPUT_GAMEPAD_DPAD_UP,XINPUT_GAMEPAD_DPAD_RIGHT,XINPUT_GAMEPAD_DPAD_DOWN,XINPUT_GAMEPAD_DPAD_LEFT};
        for(unsigned i=0;i<4;++i)if(v.Gamepad.wButtons&directions[i])next.state.hat|=std::uint8_t(1u<<i);
        out=next;return XInputResult::Ok;
    }
};
}
std::shared_ptr<XInputApi> make_win32_xinput_api(){return std::make_shared<Api>();}
bool hid_is_xinput_collection(const mapper::input::PlatformDeviceLocator& p) {
    auto path=p.opaque;std::transform(path.begin(),path.end(),path.begin(),[](unsigned char c){return std::toupper(c);});
    return path.find("IG_")!=std::string::npos; // SDL's Windows XUSB compatibility marker
}
}
