#define NOMINMAX
#include <Windows.h>
#include <bcrypt.h>
#include "gamepad_backend.h"
#include "controlled_ipc.h"
#include "deployment_preflight.h"
#include "gamepad_packet.h"
#include "owned_swd.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <stdexcept>

namespace mapper::platform::windows::output::sdk {
namespace {
std::wstring new_id() {
    std::uint8_t random[16]{};
    if(!BCRYPT_SUCCESS(BCryptGenRandom(nullptr,random,sizeof(random),BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
        throw std::runtime_error("HIDMaestro session randomness unavailable");
    constexpr wchar_t hex[]=L"0123456789abcdef";
    std::wstring id;id.reserve(32);
    for(auto b:random){id+=hex[b>>4];id+=hex[b&15];}
    return id;
}
SwdRequest request(const std::wstring& id,const std::wstring& inf,Persona p,bool companion) {
    SwdRequest r;
    r.enumerator=L"HIDMaestro";
    r.suffix=(companion?L"XUSB_":L"PAD_")+id;
    r.generation=id;
    r.session_ipc_id=id;
    r.description=companion?L"HIDMaestro controlled XUSB companion":L"HIDMaestro controlled gamepad";
    r.hardware_ids=companion
        ?std::vector<std::wstring>{L"root\\VID_045E&PID_028E&XI_00",L"root\\HIDMaestroXUSB"}
        :std::vector<std::wstring>{L"root\\HIDMaestro"};
    r.expected_published_inf=inf;
    r.runtime_profile=encode_runtime_profile(p);
    return r;
}
class NativeGamepad final : public GamepadApi {
public:
    NativeGamepad(Persona p,std::filesystem::path folder)
        :persona_(p),folder_(std::move(folder)),api_(make_native_swd_api()),main_(api_),companion_(api_) {}
    Status open() override {
        std::lock_guard lock(mutex_);
        if(opened_ || attempted_)return Status::Invalid;
        attempted_=true;cancelled_=false;
        // Coordinates Mapper sessions only. The random IPC identity and the
        // driver binding checks remain necessary; this does not claim to lock
        // uncooperative elevated clients out of a Windows named object.
        lease_=CreateMutexW(nullptr,TRUE,L"Global\\MapperHIDMaestroControlledV2");
        if(!lease_ || GetLastError()==ERROR_ALREADY_EXISTS) {
            if(lease_){CloseHandle(lease_);lease_=nullptr;}
            error_="another controlled Mapper session is active";return Status::Unsupported;
        }
        const auto deployment=check_deployment(folder_,persona_==Persona::Xbox360);
        if(!deployment.ready) {error_=deployment.reason;release();return Status::Unsupported;}
        try {
            id_=new_id();
            if(!ipc_.open(id_,persona_==Persona::Xbox360)) {
                error_="session IPC collision or privilege failure";release();return Status::Invalid;
            }
            const auto timeout=std::chrono::seconds(10);
            auto status=main_.create(request(id_,deployment.binding.main_inf,persona_,false),timeout);
            if(status!=DeviceResult::Ok) {error_="main device create/binding rejected";release();return Status::Invalid;}
            if(persona_==Persona::Xbox360) {
                status=companion_.create(request(id_,deployment.binding.xusb_inf,persona_,true),timeout);
                if(status!=DeviceResult::Ok) {error_="XUSB companion create/binding rejected";release();return Status::Invalid;}
            }
            opened_=true;
            EncodedGamepad neutral{};
            if(!encode_gamepad(persona_,GamepadState{},neutral) || !write(neutral)) {
                error_="initial neutral state rejected";release();return Status::Invalid;
            }
            return Status::Ok;
        } catch(const std::exception& e) {error_=e.what();release();return Status::Invalid;}
    }
    Status submit(const GamepadState& state) override {
        std::lock_guard lock(mutex_);
        if(!opened_)return Status::Closed;
        if(cancelled_)return Status::Cancelled;
        EncodedGamepad packet{};
        if(!encode_gamepad(persona_,state,packet))return Status::Invalid;
        if(!write(packet)) {error_="IPC submit failed";return Status::Invalid;}
        return Status::Ok;
    }
    Status drain(std::chrono::milliseconds) override {
        std::lock_guard lock(mutex_);
        return opened_&&!cancelled_?Status::Ok:Status::Closed;
    }
    void cancel() noexcept override {cancelled_=true;}
    void close() noexcept override {std::lock_guard lock(mutex_);release();}
    std::string diagnostic() const override {std::lock_guard lock(mutex_);return error_;}
    ~NativeGamepad() override {close();}
private:
    bool write(const EncodedGamepad& packet) noexcept {
        return ipc_.submit({packet.hid_data.data(),packet.hid_size},
            packet.has_gip?std::span<const std::uint8_t>(packet.gip_data):std::span<const std::uint8_t>{});
    }
    void release() noexcept {
        if(opened_ && ipc_.active()) {
            EncodedGamepad neutral{};
            if(!encode_gamepad(persona_,GamepadState{},neutral) || !write(neutral))error_="neutral release failed";
        }
        // Only these two OwnedSwd objects can uninstall; each checks the
        // instance's generation property before touching an exact devnode.
        const auto companion_cleanup=companion_.close();
        const auto main_cleanup=main_.close();
        if(companion_cleanup!=DeviceResult::Ok || main_cleanup!=DeviceResult::Ok)
            error_="exact device cleanup requires attention";
        ipc_.close();opened_=false;
        if(lease_) {ReleaseMutex(lease_);CloseHandle(lease_);lease_=nullptr;}
    }
    Persona persona_;
    std::filesystem::path folder_;
    std::shared_ptr<SwdApi> api_;
    OwnedSwd main_,companion_;
    ControlledIpc ipc_;
    mutable std::mutex mutex_;
    std::atomic<bool> cancelled_{};
    bool attempted_{},opened_{};
    std::wstring id_;
    std::string error_;
    HANDLE lease_{};
};
}
std::shared_ptr<GamepadApi> make_hidmaestro_gamepad_api(Persona p,std::filesystem::path folder) {
    return std::make_shared<NativeGamepad>(p,std::move(folder));
}
}
