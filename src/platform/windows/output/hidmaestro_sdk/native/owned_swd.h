#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace mapper::platform::windows::output::sdk {
// Internal SDK creation-layer adaptation, NOT the completed GamepadApi factory.
// No index assignment, IPC/profile provisioning, deployment or global cleanup.
enum class DeviceResult { Ok, Invalid, CreateFailed, Timeout, WrongBinding,
    IdentityMissing, NotOwner, CleanupFailed, RebootRequired };
struct SwdRequest {
    std::wstring enumerator, suffix, generation, description, expected_published_inf;
    // HIDMaestro runtime ABI 2: exactly 32 hexadecimal characters. The
    // driver reads this property before opening any named IPC object.
    std::wstring session_ipc_id;
    // Exact HM_RUNTIME_PROFILE header plus DescriptorSize bytes; immutable
    // SwDevice property. The driver rejects a scoped session without it.
    std::vector<std::uint8_t> runtime_profile;
    std::vector<std::wstring> hardware_ids;
};
using SwdHandle=std::uintptr_t;
using CreatedCallback=void(*)(void*,bool,const std::wstring&);
// OS seam only. Never substitutes a second Output Runtime or Session.
struct SwdApi {
    virtual ~SwdApi()=default;
    virtual DeviceResult create(const SwdRequest&,CreatedCallback,void*,SwdHandle&)=0;
    // Must quiesce callback before returning, including timeout/partial failure.
    virtual void unplug(SwdHandle) noexcept=0;
    virtual DeviceResult verify(const std::wstring& actual_id,const SwdRequest&)=0;
    // Must recheck generation at the exact ID; never remove by HWID or index.
    virtual DeviceResult uninstall(const std::wstring& actual_id,const std::wstring& generation)=0;
};
std::shared_ptr<SwdApi> make_native_swd_api(); // inert construction
class OwnedSwd final {
public:
    explicit OwnedSwd(std::shared_ptr<SwdApi>);
    ~OwnedSwd();
    OwnedSwd(const OwnedSwd&)=delete;
    OwnedSwd& operator=(const OwnedSwd&)=delete;
    DeviceResult create(SwdRequest,std::chrono::milliseconds timeout);
    DeviceResult close() noexcept;
    const std::wstring& actual_instance_id() const noexcept { return actual_id_; }
    DeviceResult last_cleanup() const noexcept { return cleanup_; }
private:
    static void callback(void*,bool,const std::wstring&);
    std::shared_ptr<SwdApi> api_;
    SwdRequest request_;
    std::mutex mutex_;
    std::condition_variable cv_;
    SwdHandle handle_{};
    std::wstring actual_id_;
    bool attempted_{},done_{},callback_ok_{},had_handle_{},cleanup_complete_{};
    DeviceResult cleanup_{DeviceResult::Ok};
};
}
