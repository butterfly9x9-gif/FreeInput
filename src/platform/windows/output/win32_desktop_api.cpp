#include "platform/windows/output/win32_desktop_api.h"
#include <stdexcept>

namespace mapper::platform::windows::output {
namespace {
class Win32DesktopApi final : public DesktopApi {
    NativeSendInput send_;
    std::uint32_t error_{};
public:
    explicit Win32DesktopApi(NativeSendInput send):send_(std::move(send)) {}
    Status send(const DesktopOperation& o) override {
        INPUT i{};
        if(o.kind==core::EventKind::Keyboard) {
            if(!o.code || o.code>254) return Status::Invalid;
            i.type=INPUT_KEYBOARD; i.ki.wVk=o.code;
            i.ki.dwFlags=o.pressed?0:KEYEVENTF_KEYUP;
            if(o.scan_code){
                const auto scan=MapVirtualKeyW(o.code,MAPVK_VK_TO_VSC_EX);
                if(scan&&o.code!=VK_PAUSE){
                    i.ki.wVk=0;i.ki.wScan=WORD(scan&255);
                    i.ki.dwFlags|=KEYEVENTF_SCANCODE;
                    if((scan>>8)==0xe0)i.ki.dwFlags|=KEYEVENTF_EXTENDEDKEY;
                }
            }else switch(o.code) {
            case VK_RCONTROL:case VK_RMENU:case VK_INSERT:case VK_DELETE:
            case VK_HOME:case VK_END:case VK_PRIOR:case VK_NEXT:
            case VK_LEFT:case VK_RIGHT:case VK_UP:case VK_DOWN:
            case VK_NUMLOCK:case VK_DIVIDE:case VK_SNAPSHOT:
                i.ki.dwFlags|=KEYEVENTF_EXTENDEDKEY; break;
            }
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
