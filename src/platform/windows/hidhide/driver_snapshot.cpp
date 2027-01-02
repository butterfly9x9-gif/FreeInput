#define NOMINMAX
#include "platform/windows/hidhide/driver_snapshot.h"
#include <Windows.h>
#include <winioctl.h>
#include <algorithm>
#include <memory>
#include <stdexcept>
#include <system_error>

namespace windows_host::hidhide {
namespace {
// HidHide's public GET operations (HidHideCLI/src/FilterDriverProxy.cpp).
constexpr DWORD apps=CTL_CODE(0x8001,2048,METHOD_BUFFERED,FILE_READ_DATA);
constexpr DWORD devices=CTL_CODE(0x8001,2050,METHOD_BUFFERED,FILE_READ_DATA);
constexpr DWORD active=CTL_CODE(0x8001,2052,METHOD_BUFFERED,FILE_READ_DATA);
constexpr DWORD inverse=CTL_CODE(0x8001,2054,METHOD_BUFFERED,FILE_READ_DATA);

[[noreturn]] void fail(const char* operation){
    throw std::system_error(static_cast<int>(GetLastError()),std::system_category(),operation);
}
DWORD read(HANDLE handle,DWORD code,void* destination,DWORD size){
    DWORD bytes{};
    if(!DeviceIoControl(handle,code,nullptr,0,destination,size,&bytes,nullptr))fail("HidHide read");
    return bytes;
}
bool flag(HANDLE handle,DWORD code){
    BOOLEAN value{};
    if(read(handle,code,&value,sizeof(value))!=sizeof(value)||value>1)
        throw std::runtime_error("Invalid HidHide flag");
    return value!=0;
}
std::vector<std::wstring> paths(HANDLE handle,DWORD code){
    const auto bytes=read(handle,code,nullptr,0);
    if(!bytes||bytes>1024*1024||bytes%sizeof(wchar_t))
        throw std::runtime_error("Invalid HidHide list size");
    std::vector<wchar_t> buffer(bytes/sizeof(wchar_t));
    if(read(handle,code,buffer.data(),bytes)!=bytes)
        throw std::runtime_error("Incomplete HidHide list");
    return decode_driver_list(buffer);
}
}

std::vector<std::wstring> decode_driver_list(std::span<const wchar_t> data){
    // The empty list can be a single NUL. Some drivers pad with extra NULs.
    std::vector<std::wstring> result;
    while(!data.empty()&&data.front()){
        const auto end=std::ranges::find(data,L'\0');
        if(end==data.end())throw std::runtime_error("Unterminated HidHide path");
        const auto size=static_cast<size_t>(end-data.begin());
        auto& path=result.emplace_back(data.data(),size);
        if(path.find_first_of(L"\r\n\"")!=std::wstring::npos||
           !WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path.data(),static_cast<int>(size),nullptr,0,nullptr,nullptr))
            throw std::runtime_error("Invalid HidHide path");
        data=data.subspan(size+1);
    }
    if(data.empty()||std::ranges::any_of(data,[](wchar_t c){return c!=0;}))
        throw std::runtime_error("Malformed HidHide list");
    return result;
}

HidHideStatus read_driver_snapshot(){
    const auto file=CreateFileW(LR"(\\.\HidHide)",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                                nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)fail("HidHide open");
    const std::unique_ptr<void,decltype(&CloseHandle)> handle(file,CloseHandle);
    HidHideStatus state;
    state.applications=paths(file,apps);
    state.hidden_device_instances=paths(file,devices);
    state.cloak_enabled=flag(file,active);
    state.inverse_app_list_enabled=flag(file,inverse);
    state.native_image_names=true;
    state.available=true;
    return state;
}

std::wstring driver_image_name(const std::filesystem::path& executable){
    // The driver stores an NT image name. Resolve just the requested path,
    // so a stale entry on an unmounted volume cannot invalidate the others.
    const auto path=executable.lexically_normal().wstring();
    std::vector<wchar_t> mount(32768),volume(128),device(32768);
    if(!executable.is_absolute())throw std::invalid_argument("HidHide requires an absolute image path");
    if(!GetVolumePathNameW(path.c_str(),mount.data(),static_cast<DWORD>(mount.size())))fail("HidHide volume path");
    if(!GetVolumeNameForVolumeMountPointW(mount.data(),volume.data(),static_cast<DWORD>(volume.size())))fail("HidHide volume");
    const std::wstring_view prefix(mount.data());
    std::wstring guid(volume.data());
    if(!guid.starts_with(LR"(\\?\Volume{)")||guid.back()!=L'\\'||path.size()<=prefix.size()||
       _wcsnicmp(path.c_str(),prefix.data(),prefix.size())!=0)
        throw std::runtime_error("Unknown HidHide volume");
    guid.pop_back();
    if(!QueryDosDeviceW(guid.c_str()+4,device.data(),static_cast<DWORD>(device.size())))fail("HidHide volume identity");
    return std::wstring(device.data())+L"\\"+path.substr(prefix.size());
}
}
