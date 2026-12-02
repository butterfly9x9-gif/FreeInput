#pragma once
#include "platform/windows/output/pc_session.h"
#include <filesystem>

namespace mapper::platform::windows::output {
// Windows transport only: mappings, fractional counts and pacing stay upstream.
struct HidMouseReport { std::uint8_t buttons{}; std::int32_t x{},y{},wheel{}; };
struct HidMouseTransport {
    virtual ~HidMouseTransport()=default;
    virtual Status open()=0;
    virtual Status submit(const HidMouseReport&)=0;
    virtual void close() noexcept=0;
};
std::shared_ptr<DesktopApi> make_hid_mouse_api(std::shared_ptr<HidMouseTransport>,std::shared_ptr<DesktopApi> keyboard);
// Opens only during DesktopSession::open, after explicit session consent.
std::shared_ptr<DesktopApi> make_official_hid_mouse_api(const std::filesystem::path& bridge,
    const std::filesystem::path& profiles,int slot,bool authorized);
}
