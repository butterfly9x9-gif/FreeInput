#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "platform/windows/logical_identity.h"
#include <Windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <hidsdi.h>
#include <initguid.h>
#include <devpkey.h>
#include <cstring>
#include <sstream>
#include <iomanip>
#include <vector>

namespace mapper::platform::windows {
bool is_virtual_gamepad_devnode(std::wstring_view instance, std::wstring_view service) noexcept {
    constexpr std::wstring_view software_bus=L"SWD\\HIDMaestro\\";
    constexpr std::wstring_view software_persona=L"SWD\\HIDMAESTRO_VID_";
    constexpr std::wstring_view virtual_pad=L"nssvpd";
    return (instance.size()>=software_bus.size() &&
            _wcsnicmp(instance.data(),software_bus.data(),software_bus.size())==0) ||
           (instance.size()>=software_persona.size() &&
            _wcsnicmp(instance.data(),software_persona.data(),software_persona.size())==0) ||
           (service.size()==virtual_pad.size() &&
            _wcsnicmp(service.data(),virtual_pad.data(),virtual_pad.size())==0);
}
bool hid_has_virtual_gamepad_ancestor(const mapper::input::PlatformDeviceLocator& locator) {
    const auto size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,locator.opaque.c_str(),-1,nullptr,0);
    if(size<=1)return false;
    std::wstring path(size,L'\0');
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,locator.opaque.c_str(),-1,path.data(),size))return false;
    GUID hid{};HidD_GetHidGuid(&hid);
    const auto set=SetupDiGetClassDevsW(&hid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if(set==INVALID_HANDLE_VALUE)return false;
    struct Guard {HDEVINFO set;~Guard(){SetupDiDestroyDeviceInfoList(set);}} guard{set};
    SP_DEVICE_INTERFACE_DATA iface{};iface.cbSize=sizeof(iface);
    if(!SetupDiOpenDeviceInterfaceW(set,path.c_str(),0,&iface))return false;
    DWORD required{};SetupDiGetDeviceInterfaceDetailW(set,&iface,nullptr,0,&required,nullptr);
    if(required<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))return false;
    std::vector<std::uint8_t> storage(required);
    auto* detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage.data());
    detail->cbSize=sizeof(*detail);
    SP_DEVINFO_DATA node{};node.cbSize=sizeof(node);
    if(!SetupDiGetDeviceInterfaceDetailW(set,&iface,detail,required,nullptr,&node))return false;
    DEVINST current=node.DevInst;
    for(unsigned depth=0;depth<12;++depth) {
        wchar_t id[MAX_DEVICE_ID_LEN]{};
        if(CM_Get_Device_IDW(current,id,MAX_DEVICE_ID_LEN,0)!=CR_SUCCESS)break;
        // A VirtualPad child presents normal USB and Sony/Microsoft IDs. The
        // PnP bus service belongs to the ancestor, independent of its persona.
        wchar_t service[256]{};
        DEVPROPTYPE type{};
        ULONG bytes=sizeof(service);
        const bool service_read=CM_Get_DevNode_PropertyW(current,&DEVPKEY_Device_Service,&type,
               reinterpret_cast<PBYTE>(service),&bytes,0)==CR_SUCCESS &&
           type==DEVPROP_TYPE_STRING && bytes>=sizeof(wchar_t) && bytes<=sizeof(service) &&
           bytes%sizeof(wchar_t)==0 && service[bytes/sizeof(wchar_t)-1]==0;
        if(is_virtual_gamepad_devnode(id,service_read ? std::wstring_view(service,bytes/sizeof(wchar_t)-1) : std::wstring_view{}))return true;
        DEVINST parent{};
        if(CM_Get_Parent(&parent,current,0)!=CR_SUCCESS)break;
        current=parent;
    }
    return false;
}
std::string hid_physical_instance_id(const mapper::input::PlatformDeviceLocator& locator) {
    const auto size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,locator.opaque.c_str(),-1,nullptr,0);
    if(size<=1) return {};
    std::wstring path(size,L'\0');
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,locator.opaque.c_str(),-1,path.data(),size)) return {};
    GUID hid{};HidD_GetHidGuid(&hid);
    const auto set=SetupDiGetClassDevsW(&hid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if(set==INVALID_HANDLE_VALUE) return {};
    struct Guard {HDEVINFO value;~Guard(){SetupDiDestroyDeviceInfoList(value);}} guard{set};
    SP_DEVICE_INTERFACE_DATA iface{};iface.cbSize=sizeof(iface);
    if(!SetupDiOpenDeviceInterfaceW(set,path.c_str(),0,&iface)) return {};
    DWORD required{};
    SetupDiGetDeviceInterfaceDetailW(set,&iface,nullptr,0,&required,nullptr);
    if(required<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) return {};
    std::vector<std::uint8_t> buffer(required);
    auto* detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.data());
    detail->cbSize=sizeof(*detail);
    SP_DEVINFO_DATA node{};node.cbSize=sizeof(node);
    if(!SetupDiGetDeviceInterfaceDetailW(set,&iface,detail,required,nullptr,&node)) return {};
    GUID container{};DEVPROPTYPE type{};
    if(!SetupDiGetDevicePropertyW(set,&node,&DEVPKEY_Device_ContainerId,&type,
          reinterpret_cast<PBYTE>(&container),sizeof(container),nullptr,0) || type!=DEVPROP_TYPE_GUID) return {};
    const GUID empty{};
    if(std::memcmp(&container,&empty,sizeof(container))==0) return {};
    // Explicit stable string encoding; no native GUID type leaves the platform.
    std::ostringstream out;out<<"container-"<<std::hex<<std::setfill('0')
        <<std::setw(8)<<container.Data1<<'-'<<std::setw(4)<<container.Data2<<'-'<<std::setw(4)<<container.Data3<<'-';
    for(auto b:container.Data4)out<<std::setw(2)<<unsigned(b);
    return out.str();
}
}
