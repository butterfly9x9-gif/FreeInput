#include "platform/windows/output/win32_desktop_api.h"
#include "platform/windows/live/desktop.h"
#include <stdexcept>

namespace mapper::platform::windows::live {
namespace {
unsigned short vk(unsigned id){
    if(id>=4&&id<=29)return static_cast<unsigned short>('A'+id-4);
    if(id>=30&&id<=39)return static_cast<unsigned short>('0'+(id-29)%10);
    if(id>=58&&id<=69)return static_cast<unsigned short>(VK_F1+id-58);
    if(id==101)return VK_APPS;
    constexpr unsigned short text[]{VK_RETURN,VK_ESCAPE,VK_BACK,VK_TAB,VK_SPACE,VK_OEM_MINUS,
        VK_OEM_PLUS,VK_OEM_4,VK_OEM_6,VK_OEM_5,0,VK_OEM_1,VK_OEM_7,VK_OEM_3,VK_OEM_COMMA,
        VK_OEM_PERIOD,VK_OEM_2,VK_CAPITAL};
    constexpr unsigned short nav[]{VK_SNAPSHOT,VK_SCROLL,VK_PAUSE,VK_INSERT,VK_HOME,VK_PRIOR,
        VK_DELETE,VK_END,VK_NEXT,VK_RIGHT,VK_LEFT,VK_DOWN,VK_UP};
    constexpr unsigned short modifiers[]{VK_LCONTROL,VK_LSHIFT,VK_LMENU,VK_LWIN,
        VK_RCONTROL,VK_RSHIFT,VK_RMENU,VK_RWIN};
    if(id>=40&&id<=57)return text[id-40];
    if(id>=70&&id<=82)return nav[id-70];
    if(id>=224&&id<=231)return modifiers[id-224];
    throw std::invalid_argument("invalid keyboard usage");
}
}
void submit(output::DesktopApi& api,mapper::output::live::DesktopEvent e){
    using K=mapper::output::live::Kind;
    using E=core::EventKind;
    output::DesktopOperation op{};
    switch(e.kind){
    case K::Key:op={E::Keyboard,vk(e.code),e.down,0,0,true};break;
    case K::Mouse:op={E::MouseButton,std::uint16_t(e.code),e.down};break;
    case K::Move:op={E::MouseMotion,0,false,e.x,e.y};break;
    case K::Wheel:op={E::MouseWheel,0,false,e.notches,0};break;
    default:throw std::invalid_argument("invalid desktop operation");
    }
    if(api.send(op)!=mapper::output::Status::Ok)
        throw std::runtime_error("desktop output failed: "+std::to_string(api.last_error()));
}
}
