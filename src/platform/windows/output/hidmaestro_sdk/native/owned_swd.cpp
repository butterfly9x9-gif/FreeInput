// PORT_ADAPT of MIT HIDMaestro driver/hmswd/hmswd.c creation mechanism.
// Original SHA256 B812F2BDB643118554DB54C87A082C017076FB4648429D400211BC58FFD34679.
// See LICENSE.HIDMaestro.txt and provenance.md in this directory.
#define NOMINMAX
#include <windows.h>
#include <swdevice.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <newdev.h>
#include "owned_swd.h"
#include "hm_runtime_profile.h"
#include <cstddef>
#include <cstring>
#include <stdexcept>

namespace mapper::platform::windows::output::sdk {
namespace {
const DEVPROPKEY generation_key={{0x85464521,0xf113,0x4b8a,{0xb1,0x57,0x62,0xa5,0xb5,0x85,0x0a,0xdb}},2};
const DEVPROPKEY session_ipc_key={{0x947d28bc,0xb6e1,0x49dc,{0x8e,0xc5,0x28,0x77,0x21,0x60,0x44,0x35}},3};
const DEVPROPKEY runtime_profile_key={{0x947d28bc,0xb6e1,0x49dc,{0x8e,0xc5,0x28,0x77,0x21,0x60,0x44,0x35}},4};
struct DeviceInfo {
    HDEVINFO set{SetupDiCreateDeviceInfoList(nullptr,nullptr)};
    SP_DEVINFO_DATA data{sizeof(SP_DEVINFO_DATA)};
    ~DeviceInfo() { if(set!=INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(set); }
    bool open(const std::wstring& id) { return set!=INVALID_HANDLE_VALUE && SetupDiOpenDeviceInfoW(set,id.c_str(),nullptr,0,&data); }
};
bool owns(DeviceInfo& d,const std::wstring& generation) {
    DEVPROPTYPE type{}; DWORD bytes{};
    wchar_t value[128]{};
    return SetupDiGetDevicePropertyW(d.set,&d.data,&generation_key,&type,
        reinterpret_cast<BYTE*>(value),sizeof(value),&bytes,0) &&
        type==DEVPROP_TYPE_STRING && bytes>=sizeof(wchar_t) && bytes<=sizeof(value) &&
        value[bytes/sizeof(wchar_t)-1]==0 && generation==value;
}
bool has_session_identity(DeviceInfo& d,const std::wstring& session) {
    DEVPROPTYPE type{};DWORD bytes{};
    wchar_t value[64]{};
    return SetupDiGetDevicePropertyW(d.set,&d.data,&session_ipc_key,&type,
        reinterpret_cast<BYTE*>(value),sizeof(value),&bytes,0) &&
        type==DEVPROP_TYPE_STRING && bytes==(session.size()+1)*sizeof(wchar_t) &&
        value[session.size()]==0 && session==value;
}
class NativeApi final : public SwdApi {
    // Callback forwarding state is held until SwDeviceClose synchronizes it.
    struct Forward { CreatedCallback cb; void* context; };
    std::mutex mutex_;
    std::vector<std::pair<SwdHandle,std::unique_ptr<Forward>>> callbacks_;
    static void WINAPI created(HSWDEVICE,HRESULT hr,PVOID ctx,PCWSTR id) noexcept {
        auto* f=static_cast<Forward*>(ctx);
        try { f->cb(f->context,SUCCEEDED(hr),id?std::wstring(id):std::wstring{}); }
        catch(...) { try { f->cb(f->context,false,{}); } catch(...) { } }
    }
public:
    DeviceResult create(const SwdRequest& r,CreatedCallback cb,void* ctx,SwdHandle& out) override {
        out=0;
        // Collision rejection is NOT evidence of ownership; the OS callback is.
        auto prospective=L"SWD\\"+r.enumerator+L"\\"+r.suffix;
        DEVINST existing{};
        if(CM_Locate_DevNodeW(&existing,prospective.data(),CM_LOCATE_DEVNODE_PHANTOM)==CR_SUCCESS)
            return DeviceResult::NotOwner;
        std::wstring ids;
        for(const auto& id:r.hardware_ids) { ids+=id; ids.push_back(0); }
        ids.push_back(0);
        SW_DEVICE_CREATE_INFO ci{};
        ci.cbSize=sizeof(ci); ci.pszInstanceId=r.suffix.c_str(); ci.pszzHardwareIds=ids.c_str();
        ci.pszDeviceDescription=r.description.c_str();
        ci.CapabilityFlags=SWDeviceCapabilitiesSilentInstall|SWDeviceCapabilitiesNoDisplayInUI|SWDeviceCapabilitiesDriverRequired;
        DEVPROPERTY properties[3]{};
        properties[0].CompKey.Key=generation_key; properties[0].CompKey.Store=DEVPROP_STORE_SYSTEM;
        properties[0].Type=DEVPROP_TYPE_STRING;
        properties[0].BufferSize=static_cast<ULONG>((r.generation.size()+1)*sizeof(wchar_t));
        properties[0].Buffer=const_cast<wchar_t*>(r.generation.c_str());
        properties[1].CompKey.Key=session_ipc_key; properties[1].CompKey.Store=DEVPROP_STORE_SYSTEM;
        properties[1].Type=DEVPROP_TYPE_STRING;
        properties[1].BufferSize=static_cast<ULONG>((r.session_ipc_id.size()+1)*sizeof(wchar_t));
        properties[1].Buffer=const_cast<wchar_t*>(r.session_ipc_id.c_str());
        properties[2].CompKey.Key=runtime_profile_key; properties[2].CompKey.Store=DEVPROP_STORE_SYSTEM;
        properties[2].Type=DEVPROP_TYPE_BINARY;
        properties[2].BufferSize=static_cast<ULONG>(r.runtime_profile.size());
        properties[2].Buffer=const_cast<std::uint8_t*>(r.runtime_profile.data());
        auto f=std::make_unique<Forward>(Forward{cb,ctx});
        // Allocate callback ownership before creating anything. Keep this lock
        // through initiation; the OS callback only touches OwnedSwd, not this
        // map. Thus no allocation failure can free a live callback context.
        std::unique_lock ownership_lock(mutex_);
        callbacks_.reserve(callbacks_.size()+1);
        HSWDEVICE handle{};
        auto hr=SwDeviceCreate(r.enumerator.c_str(),L"HTREE\\ROOT\\0",&ci,3,properties,created,f.get(),&handle);
        if(handle) {
            // Never promote lifetime to ParentPresent; retain the real handle.
            // SwDeviceClose may be needed even when initiation reports failure.
            out=reinterpret_cast<SwdHandle>(handle);
            callbacks_.emplace_back(out,std::move(f));
        }
        return SUCCEEDED(hr)?DeviceResult::Ok:DeviceResult::CreateFailed;
    }
    void unplug(SwdHandle h) noexcept override {
        SwDeviceClose(reinterpret_cast<HSWDEVICE>(h));
        // Documented guarantee: no further callback after Close returns.
        std::lock_guard lock(mutex_);
        for(auto i=callbacks_.begin();i!=callbacks_.end();++i)
            if(i->first==h) { callbacks_.erase(i); break; }
    }
    DeviceResult verify(const std::wstring& id,const SwdRequest& r) override {
        DeviceInfo d;
        if(!d.open(id) || !owns(d,r.generation) || !has_session_identity(d,r.session_ipc_id))
            return DeviceResult::NotOwner;
        ULONG status{},problem{};
        if(CM_Get_DevNode_Status(&status,&problem,d.data.DevInst,0)!=CR_SUCCESS || !(status&DN_STARTED) || problem)
            return DeviceResult::WrongBinding;
        HKEY key=SetupDiOpenDevRegKey(d.set,&d.data,DICS_FLAG_GLOBAL,0,DIREG_DRV,KEY_READ);
        if(key==reinterpret_cast<HKEY>(INVALID_HANDLE_VALUE)) return DeviceResult::WrongBinding;
        wchar_t inf[260]{}; DWORD bytes=sizeof(inf),type{};
        auto result=RegQueryValueExW(key,L"InfPath",nullptr,&type,reinterpret_cast<BYTE*>(inf),&bytes);
        RegCloseKey(key);
        return result==ERROR_SUCCESS && type==REG_SZ && bytes>=sizeof(wchar_t) && bytes<=sizeof(inf) &&
            inf[bytes/sizeof(wchar_t)-1]==0 && _wcsicmp(inf,r.expected_published_inf.c_str())==0
            ?DeviceResult::Ok:DeviceResult::WrongBinding;
    }
    DeviceResult uninstall(const std::wstring& id,const std::wstring& generation) override {
        DeviceInfo d;
        if(!d.open(id)) {
            DEVINST node{};
            // SwDeviceClose can already have removed the exact node. A
            // confirmed absence is complete; every other lookup failure is
            // retained for explicit recovery instead of guessed cleanup.
            return CM_Locate_DevNodeW(&node,const_cast<wchar_t*>(id.c_str()),CM_LOCATE_DEVNODE_PHANTOM)==CR_NO_SUCH_DEVNODE
                ?DeviceResult::Ok:DeviceResult::CleanupFailed;
        }
        if(!owns(d,generation)) return DeviceResult::NotOwner;
        BOOL reboot{};
        // Exact devinfo element, flags=0: do not delete a package from Driver Store.
        if(!DiUninstallDevice(nullptr,d.set,&d.data,0,&reboot)) return DeviceResult::CleanupFailed;
        return reboot?DeviceResult::RebootRequired:DeviceResult::Ok;
    }
};
}
std::shared_ptr<SwdApi> make_native_swd_api() { return std::make_shared<NativeApi>(); }
OwnedSwd::OwnedSwd(std::shared_ptr<SwdApi> a):api_(std::move(a)) {
    if(!api_) throw std::invalid_argument("SWD API required");
}
OwnedSwd::~OwnedSwd() { close(); }
void OwnedSwd::callback(void* ctx,bool success,const std::wstring& id) {
    auto& self=*static_cast<OwnedSwd*>(ctx);
    { std::lock_guard lock(self.mutex_); self.actual_id_=id; self.callback_ok_=success; self.done_=true; }
    self.cv_.notify_all();
}
DeviceResult OwnedSwd::create(SwdRequest r,std::chrono::milliseconds timeout) {
    const auto valid_ipc=[](const std::wstring& value) {
        if(value.size()!=32) return false;
        for(const auto c:value) if(!((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f')||(c>=L'A'&&c<=L'F'))) return false;
        return true;
    };
    const auto valid_profile=[](const std::vector<std::uint8_t>& bytes) {
        constexpr auto header=offsetof(HM_RUNTIME_PROFILE,Descriptor);
        if(bytes.size()<header || bytes.size()>sizeof(HM_RUNTIME_PROFILE))return false;
        HM_RUNTIME_PROFILE profile{};
        std::memcpy(&profile,bytes.data(),header);
        if(profile.Magic!=HM_RUNTIME_PROFILE_MAGIC || profile.Version!=HM_RUNTIME_PROFILE_VERSION ||
           !profile.VendorId || !profile.ProductId || !profile.DescriptorSize ||
           profile.DescriptorSize>HM_RUNTIME_DESCRIPTOR_CAPACITY || bytes.size()!=header+profile.DescriptorSize ||
           profile.InputReportByteLength<2 || profile.InputReportByteLength>256)return false;
        std::size_t n{};while(n<HM_RUNTIME_PRODUCT_CHARS && profile.ProductString[n])++n;
        return n>0 && n<HM_RUNTIME_PRODUCT_CHARS;
    };
    if(attempted_ || timeout.count()<0 || r.enumerator.empty() || r.suffix.empty() ||
       r.generation.empty() || r.generation.size()>100 || !valid_ipc(r.session_ipc_id) || !valid_profile(r.runtime_profile) ||
       r.hardware_ids.empty() || r.expected_published_inf.empty())
        return DeviceResult::Invalid;
    attempted_=true; request_=std::move(r);
    DeviceResult result;
    try { result=api_->create(request_,callback,this,handle_); }
    catch(...) { had_handle_=handle_!=0; close(); throw; }
    had_handle_=handle_!=0;
    if(result!=DeviceResult::Ok || !handle_) { close(); return result==DeviceResult::Ok?DeviceResult::CreateFailed:result; }
    { std::unique_lock lock(mutex_);
      if(!cv_.wait_for(lock,timeout,[this]{return done_;})) { lock.unlock(); close(); return DeviceResult::Timeout; } }
    if(!callback_ok_ || actual_id_.empty()) { close(); return actual_id_.empty()?DeviceResult::IdentityMissing:DeviceResult::CreateFailed; }
    try { result=api_->verify(actual_id_,request_); }
    catch(...) { close(); throw; }
    if(result!=DeviceResult::Ok) close();
    return result;
}
DeviceResult OwnedSwd::close() noexcept {
    if(!attempted_ || cleanup_complete_) return cleanup_;
    if(handle_) { api_->unplug(handle_); handle_=0; }
    // Unplug is not uninstall. Without callback evidence, never guess the ID.
    if(actual_id_.empty()) {
        cleanup_=had_handle_?DeviceResult::IdentityMissing:DeviceResult::Ok;
        cleanup_complete_=true; return cleanup_;
    }
    try { cleanup_=api_->uninstall(actual_id_,request_.generation); }
    catch(...) { cleanup_=DeviceResult::CleanupFailed; }
    cleanup_complete_=cleanup_==DeviceResult::Ok || cleanup_==DeviceResult::NotOwner;
    // Keep exact identity after cleanup failure/reboot request for explicit retry.
    return cleanup_;
}
}
