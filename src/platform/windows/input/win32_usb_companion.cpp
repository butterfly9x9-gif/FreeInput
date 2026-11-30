#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "platform/windows/input/usb_companion.h"
#include <Windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <hidsdi.h>
#include <winusb.h>
#include <usbspec.h>
#include <objbase.h>
#include <array>
#include <algorithm>
#include <cwctype>
#include <set>

namespace mapper::platform::windows::input {
namespace {
std::mutex ownership_mutex;
std::set<std::wstring> owned_paths;
struct Set {
    HDEVINFO h{INVALID_HANDLE_VALUE};
    ~Set(){if(h!=INVALID_HANDLE_VALUE)SetupDiDestroyDeviceInfoList(h);}
};
std::wstring usb_parent(DEVINST node) {
    // A composite MI child and a HID collection are not the physical USB
    // identity. Require the real ancestor USB VID/PID instance (including its
    // instance suffix), never a VID/PID-only or container-only comparison.
    for(unsigned depth=0;depth<32;++depth) {
        std::array<wchar_t,MAX_DEVICE_ID_LEN> id{};
        if(CM_Get_Device_IDW(node,id.data(),static_cast<ULONG>(id.size()),0)!=CR_SUCCESS)return {};
        std::wstring s=id.data();
        std::transform(s.begin(),s.end(),s.begin(),[](wchar_t c){return std::towupper(c);});
        if(s.starts_with(L"USB\\VID_") && s.find(L"&MI_")==std::wstring::npos)return s;
        DEVINST parent{};
        if(CM_Get_Parent(&parent,node,0)!=CR_SUCCESS)return {};
        node=parent;
    }
    return {};
}
bool interface_node(HDEVINFO set,const wchar_t* path,SP_DEVINFO_DATA& node) {
    SP_DEVICE_INTERFACE_DATA iface{sizeof(iface)};
    if(!SetupDiOpenDeviceInterfaceW(set,path,0,&iface))return false;
    DWORD bytes{};SetupDiGetDeviceInterfaceDetailW(set,&iface,nullptr,0,&bytes,nullptr);
    if(bytes<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))return false;
    std::vector<std::uint8_t> storage(bytes);
    auto* detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage.data());
    detail->cbSize=sizeof(*detail);node.cbSize=sizeof(node);
    return SetupDiGetDeviceInterfaceDetailW(set,&iface,detail,bytes,nullptr,&node)!=FALSE;
}
class Companion final : public UsbCompanion {
    HANDLE file_{INVALID_HANDLE_VALUE};
    WINUSB_INTERFACE_HANDLE handle_{};
    std::vector<mapper::input::UsbEndpointInfo> endpoints_;
    std::uint8_t interface_{};
    bool claimed_{};
    std::wstring path_;
public:
    ~Companion() override {
        if(handle_)WinUsb_Free(handle_);
        if(file_!=INVALID_HANDLE_VALUE)CloseHandle(file_);
        if(!path_.empty()){std::lock_guard lock(ownership_mutex);owned_paths.erase(path_);}
    }
    bool open(const wchar_t* path) {
        path_=path;
        std::transform(path_.begin(),path_.end(),path_.begin(),[](wchar_t c){return std::towupper(c);});
        {std::lock_guard lock(ownership_mutex);if(!owned_paths.insert(path_).second){path_.clear();return false;}}
        file_=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,0,
            nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OVERLAPPED,nullptr);
        if(file_==INVALID_HANDLE_VALUE || !WinUsb_Initialize(file_,&handle_))return false;
        USB_INTERFACE_DESCRIPTOR description{};
        if(!WinUsb_QueryInterfaceSettings(handle_,0,&description))return false;
        // Do not change alternate settings/configuration or detach a driver.
        UCHAR current{};
        if(!WinUsb_GetCurrentAlternateSetting(handle_,&current) || current!=0)return false;
        interface_=description.bInterfaceNumber;
        for(UCHAR index=0;index<description.bNumEndpoints;++index) {
            WINUSB_PIPE_INFORMATION pipe{};
            if(!WinUsb_QueryPipe(handle_,0,index,&pipe))return false;
            if(pipe.PipeType==UsbdPipeTypeBulk)
                endpoints_.push_back({interface_,pipe.PipeId,pipe.MaximumPacketSize});
        }
        return std::any_of(endpoints_.begin(),endpoints_.end(),[](const auto& e){return e.address&0x80;}) &&
            std::any_of(endpoints_.begin(),endpoints_.end(),[](const auto& e){return !(e.address&0x80);});
    }
    bool claim_interface(std::uint8_t n) override {
        if(n!=interface_ || claimed_)return false;
        claimed_=true;return true; // WinUSB handle already owns this interface.
    }
    void release_interface(std::uint8_t n) noexcept override {if(n==interface_)claimed_=false;}
    int control_transfer(std::uint8_t,std::uint8_t,std::uint16_t,std::uint16_t,
        std::span<std::uint8_t>,std::uint32_t) override {return -1;}
    std::vector<mapper::input::UsbEndpointInfo> bulk_endpoints() const override {return endpoints_;}
    int transfer(std::uint8_t address,std::span<std::uint8_t> bytes,std::uint32_t timeout) override {
        if(!claimed_ || bytes.empty() || bytes.size()>65536 || !timeout || timeout>1000 ||
            std::none_of(endpoints_.begin(),endpoints_.end(),[&](const auto& e){return e.address==address;}))return -1;
        ULONG ms=timeout,done{};
        if(!WinUsb_SetPipePolicy(handle_,address,PIPE_TRANSFER_TIMEOUT,sizeof(ms),&ms))return -1;
        const BOOL ok=(address&0x80) ? WinUsb_ReadPipe(handle_,address,bytes.data(),static_cast<ULONG>(bytes.size()),&done,nullptr) :
            WinUsb_WritePipe(handle_,address,bytes.data(),static_cast<ULONG>(bytes.size()),&done,nullptr);
        return ok ? static_cast<int>(done) : -1;
    }
};
std::unique_ptr<UsbCompanion> open_companion(const mapper::input::PlatformDeviceLocator& hid) {
    const auto length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,hid.opaque.c_str(),-1,nullptr,0);
    if(length<=1)return {};
    std::wstring path(length,L'\0');
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,hid.opaque.c_str(),-1,path.data(),length))return {};
    GUID hid_guid{};HidD_GetHidGuid(&hid_guid);
    Set hid_set{SetupDiGetClassDevsW(&hid_guid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE)};
    if(hid_set.h==INVALID_HANDLE_VALUE)return {};
    SP_DEVINFO_DATA hid_node{};
    if(!interface_node(hid_set.h,path.c_str(),hid_node))return {};
    const auto physical=usb_parent(hid_node.DevInst);
    if(physical.empty())return {};
    Set all{SetupDiGetClassDevsW(nullptr,nullptr,nullptr,DIGCF_ALLCLASSES|DIGCF_PRESENT)};
    if(all.h==INVALID_HANDLE_VALUE)return {};
    std::set<std::wstring> paths;
    for(DWORD index=0;;++index) {
        SP_DEVINFO_DATA node{sizeof(node)};
        if(!SetupDiEnumDeviceInfo(all.h,index,&node))break;
        std::array<wchar_t,128> service{};DWORD type{};
        if(!SetupDiGetDeviceRegistryPropertyW(all.h,&node,SPDRP_SERVICE,&type,
            reinterpret_cast<BYTE*>(service.data()),static_cast<DWORD>(sizeof(service)),nullptr) ||
            _wcsicmp(service.data(),L"WinUSB")!=0 || usb_parent(node.DevInst)!=physical)continue;
        // Query only already registered interface GUIDs. Never install/register
        // one, claim another device, probe arbitrary USB paths or replace drivers.
        HKEY key=SetupDiOpenDevRegKey(all.h,&node,DICS_FLAG_GLOBAL,0,DIREG_DEV,KEY_QUERY_VALUE);
        if(key==INVALID_HANDLE_VALUE)continue;
        HKEY parameters{};
        if(RegOpenKeyExW(key,L"Device Parameters",0,KEY_QUERY_VALUE,&parameters)==ERROR_SUCCESS) {
            RegCloseKey(key);key=parameters;
        }
        std::array<wchar_t,4096> values{};DWORD bytes=sizeof(values);
        const auto result=RegQueryValueExW(key,L"DeviceInterfaceGUIDs",nullptr,&type,
            reinterpret_cast<BYTE*>(values.data()),&bytes);RegCloseKey(key);
        if(result!=ERROR_SUCCESS || type!=REG_MULTI_SZ || bytes<4 || bytes>sizeof(values))continue;
        const auto count=bytes/sizeof(wchar_t);
        if(values[count-1]!=0 || values[count-2]!=0)continue;
        for(std::size_t offset=0;offset+1<count && values[offset];) {
            const auto* text=values.data()+offset;
            const auto size=wcslen(text);offset+=size+1;
            GUID guid{};if(FAILED(IIDFromString(text,&guid)))continue;
            Set interfaces{SetupDiGetClassDevsW(&guid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE)};
            if(interfaces.h==INVALID_HANDLE_VALUE)continue;
            for(DWORD i=0;;++i) {
                SP_DEVICE_INTERFACE_DATA iface{sizeof(iface)};
                if(!SetupDiEnumDeviceInterfaces(interfaces.h,nullptr,&guid,i,&iface))break;
                DWORD required{};SetupDiGetDeviceInterfaceDetailW(interfaces.h,&iface,nullptr,0,&required,nullptr);
                if(required<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))continue;
                std::vector<BYTE> storage(required);
                auto* detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage.data());detail->cbSize=sizeof(*detail);
                SP_DEVINFO_DATA owner{sizeof(owner)};
                if(SetupDiGetDeviceInterfaceDetailW(interfaces.h,&iface,detail,required,nullptr,&owner) &&
                    owner.DevInst==node.DevInst && usb_parent(owner.DevInst)==physical)paths.insert(detail->DevicePath);
            }
        }
    }
    // Ambiguity fails closed, even if one of several interfaces might open.
    if(paths.size()!=1)return {};
    auto result=std::make_unique<Companion>();
    if(!result->open(paths.begin()->c_str()))return {};
    return result;
}
}
UsbCompanionFactory win32_usb_companion_factory() {return open_companion;}
}
