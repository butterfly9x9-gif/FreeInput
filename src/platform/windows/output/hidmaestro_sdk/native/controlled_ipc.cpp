#define NOMINMAX
#include <Windows.h>
#include <sddl.h>
#include "controlled_ipc.h"
#include <atomic>
#include <cstring>

namespace mapper::platform::windows::output::sdk {
namespace {
constexpr std::size_t section_size=362;
bool valid_id(const std::wstring& id) {
    if(id.size()!=32)return false;
    for(const auto c:id)if(!((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f')||(c>=L'A'&&c<=L'F')))return false;
    return true;
}
}
bool ControlledIpc::open(const std::wstring& id,bool companion) noexcept {
    if(section_ || event_ || companion_event_ || view_ || !valid_id(id))return false;
    // The controlled app requires Global namespace creation privileges. The
    // driver runs as LocalService; other ordinary users get no access. The
    // randomized name is collision avoidance, not a cryptographic lease.
    PSECURITY_DESCRIPTOR sd{};
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"D:P(A;;GA;;;SY)(A;;GA;;;LS)(A;;GA;;;BA)",SDDL_REVISION_1,&sd,nullptr))return false;
    SECURITY_ATTRIBUTES sa{sizeof(sa),sd,FALSE};
    const auto mapping=L"Global\\HIDMaestroInput_"+id;
    const auto doorbell=L"Global\\HIDMaestroInputEvent_"+id;
    const auto companion_name=L"Global\\HIDMaestroCompanionInputEvent_"+id;
    auto map=CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE,0,
                                static_cast<DWORD>(section_size),mapping.c_str());
    const auto collision=map && GetLastError()==ERROR_ALREADY_EXISTS;
    if(!map || collision) {
        if(map)CloseHandle(map);LocalFree(sd);return false;
    }
    auto event=CreateEventW(&sa,FALSE,FALSE,doorbell.c_str());
    const auto event_collision=event && GetLastError()==ERROR_ALREADY_EXISTS;
    if(!event || event_collision) {
        LocalFree(sd);if(event)CloseHandle(event);CloseHandle(map);return false;
    }
    HANDLE companion_event{};
    if(companion) {
        companion_event=CreateEventW(&sa,FALSE,FALSE,companion_name.c_str());
        if(!companion_event || GetLastError()==ERROR_ALREADY_EXISTS) {
            LocalFree(sd);if(companion_event)CloseHandle(companion_event);
            CloseHandle(event);CloseHandle(map);return false;
        }
    }
    LocalFree(sd);
    auto view=MapViewOfFile(map,FILE_MAP_READ|FILE_MAP_WRITE,0,0,section_size);
    if(!view) {if(companion_event)CloseHandle(companion_event);CloseHandle(event);CloseHandle(map);return false;}
    // CreateFileMapping refused an existing name, so this is newly zeroed.
    section_=map;event_=event;companion_event_=companion_event;view_=view;sequence_=0;faulted_=false;
    return true;
}
bool ControlledIpc::submit(std::span<const std::uint8_t> data,
                           std::span<const std::uint8_t> gip) noexcept {
    if(!active() || data.empty() || data.size()>256 || (!gip.empty()&&gip.size()!=14))return false;
    auto* base=static_cast<std::uint8_t*>(view_);
    auto& word=*reinterpret_cast<std::uint32_t*>(base);
    std::atomic_ref<std::uint32_t> seq(word);
    seq.store(sequence_+1,std::memory_order_release);
    const auto size=static_cast<std::uint32_t>(data.size());
    std::memcpy(base+4,&size,4);
    std::memcpy(base+8,data.data(),data.size());
    if(!gip.empty())std::memcpy(base+264,gip.data(),14);
    const std::uint32_t no_extended=0;
    std::memcpy(base+278,&no_extended,4);
    sequence_+=2;
    seq.store(sequence_,std::memory_order_release);
    if(!SetEvent(static_cast<HANDLE>(event_))) {faulted_=true;return false;}
    if(companion_event_ && !gip.empty() && !SetEvent(static_cast<HANDLE>(companion_event_))) {
        faulted_=true;return false;
    }
    return true;
}
void ControlledIpc::close() noexcept {
    if(view_){UnmapViewOfFile(view_);view_=nullptr;}
    if(event_){CloseHandle(static_cast<HANDLE>(event_));event_=nullptr;}
    if(companion_event_){CloseHandle(static_cast<HANDLE>(companion_event_));companion_event_=nullptr;}
    if(section_){CloseHandle(static_cast<HANDLE>(section_));section_=nullptr;}
    sequence_=0;faulted_=false;
}
}
