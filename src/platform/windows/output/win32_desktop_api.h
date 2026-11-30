#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <functional>
#include "platform/windows/output/pc_session.h"

namespace mapper::platform::windows::output {
// Win32 types are confined to the Windows edge. Test injection exercises the
// actual native encoder WITHOUT calling SendInput or creating any devices.
using NativeSendInput = std::function<UINT(UINT,LPINPUT,int)>;
std::shared_ptr<DesktopApi> make_win32_desktop_api(NativeSendInput);
}
