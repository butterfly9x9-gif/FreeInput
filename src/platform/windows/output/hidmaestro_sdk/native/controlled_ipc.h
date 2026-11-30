#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>

namespace mapper::platform::windows::output::sdk {
// Owned IPC endpoints for one v2 SwDevice. No index lookup or global cleanup.
// Constructing the object is inert; open never attaches to an existing name.
class ControlledIpc final {
public:
    ControlledIpc()=default;
    ~ControlledIpc() {close();}
    ControlledIpc(const ControlledIpc&)=delete;
    ControlledIpc& operator=(const ControlledIpc&)=delete;
    bool open(const std::wstring& session_id,bool xusb_companion=false) noexcept;
    bool submit(std::span<const std::uint8_t> hid_data,
                std::span<const std::uint8_t> gip_data={}) noexcept;
    void close() noexcept;
    bool active() const noexcept {return view_!=nullptr && !faulted_;}
private:
    void* section_{};
    void* event_{};
    void* companion_event_{};
    void* view_{};
    std::uint32_t sequence_{};
    bool faulted_{};
};
}
