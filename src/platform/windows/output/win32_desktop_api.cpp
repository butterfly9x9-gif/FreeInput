#include "platform/windows/output/win32_desktop_api.h"
#include <stdexcept>

namespace mapper::platform::windows::output {
namespace {
// MapVirtualKey can return the unprefixed keypad scan for a navigation VK.
// Preserve the physical cluster on both edges, also for virtual-key delivery.
constexpr bool extended_key(WORD vk) {
    switch(vk) {
    case VK_RCONTROL:case VK_RMENU:case VK_INSERT:case VK_DELETE:
    case VK_HOME:case VK_END:case VK_PRIOR:case VK_NEXT:
    case VK_LEFT:case VK_RIGHT:case VK_UP:case VK_DOWN:
    case VK_LWIN:case VK_RWIN:case VK_APPS:
    case VK_NUMLOCK:case VK_DIVIDE:case VK_SNAPSHOT:return true;
    default:return false;
    }
}

KEYBDINPUT keyboard_input(WORD vk,bool down,bool use_scan) {
    KEYBDINPUT key{};
    key.wVk=vk;
    if(!down)key.dwFlags|=KEYEVENTF_KEYUP;
    if(extended_key(vk))key.dwFlags|=KEYEVENTF_EXTENDEDKEY;
    // Pause has an E1 sequence. Print Screen may translate to SysRq (54)
    // instead of its dedicated E0 37 sequence.
    if(use_scan&&vk!=VK_PAUSE){
        const auto scan=vk==VK_SNAPSHOT?0xe037u:MapVirtualKeyW(vk,MAPVK_VK_TO_VSC_EX);
        if(scan){
            key.wVk=0;
            key.wScan=WORD(scan&255);
            key.dwFlags|=KEYEVENTF_SCANCODE;
            if((scan>>8)==0xe0)key.dwFlags|=KEYEVENTF_EXTENDEDKEY;
        }
    }
    return key;
}

class Win32DesktopApi final : public DesktopApi {
    NativeSendInput send_;
    std::uint32_t error_{};
public:
    explicit Win32DesktopApi(NativeSendInput send):send_(std::move(send)) {}
    Status send(const DesktopOperation& o) override {
        INPUT i{};
        if(o.kind==core::EventKind::Keyboard) {
            if(!o.code || o.code>254) return Status::Invalid;
            i.type=INPUT_KEYBOARD;
            i.ki=keyboard_input(o.code,o.pressed,o.scan_code);
        } else if(o.kind==core::EventKind::MouseWheel) {
            if(o.y||o.x < -100||o.x>100)return Status::Invalid;
            if(!o.x)return Status::Ok;
            i.type=INPUT_MOUSE;i.mi.dwFlags=MOUSEEVENTF_WHEEL;i.mi.mouseData=static_cast<DWORD>(o.x*WHEEL_DELTA);
        } else if(o.kind==core::EventKind::MouseMotion) {
            if(!o.x && !o.y) return Status::Ok;
            i.type=INPUT_MOUSE; i.mi.dwFlags=MOUSEEVENTF_MOVE; i.mi.dx=o.x; i.mi.dy=o.y;
        } else if(o.kind==core::EventKind::MouseButton) {
            i.type=INPUT_MOUSE;
            switch(o.code) {
            case 1:i.mi.dwFlags=o.pressed?MOUSEEVENTF_LEFTDOWN:MOUSEEVENTF_LEFTUP;break;
            case 2:i.mi.dwFlags=o.pressed?MOUSEEVENTF_RIGHTDOWN:MOUSEEVENTF_RIGHTUP;break;
            case 3:i.mi.dwFlags=o.pressed?MOUSEEVENTF_MIDDLEDOWN:MOUSEEVENTF_MIDDLEUP;break;
            case 4:case 5:i.mi.dwFlags=o.pressed?MOUSEEVENTF_XDOWN:MOUSEEVENTF_XUP;
                i.mi.mouseData=o.code==4?XBUTTON1:XBUTTON2;break;
            default:return Status::Invalid;
            }
        } else return Status::Unsupported;
        // Zero can include UIPI rejection; never claim delivery/application ack.
        SetLastError(0);
        const auto accepted=send_(1,&i,sizeof(i));
        error_=accepted==1 ? 0 : GetLastError();
        return accepted==1?Status::Ok:Status::Error;
    }
    std::uint32_t last_error() const noexcept override {return error_;}
};
}
std::shared_ptr<DesktopApi> make_win32_desktop_api(NativeSendInput send) {
    if(!send) throw std::invalid_argument("native SendInput function required");
    return std::make_shared<Win32DesktopApi>(std::move(send));
}
std::shared_ptr<DesktopApi> make_win32_desktop_api() {
    return make_win32_desktop_api([](UINT n,LPINPUT p,int size){return SendInput(n,p,size);});
}
}
