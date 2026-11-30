#pragma once
#ifdef DeviceCapabilities
#undef DeviceCapabilities // Win32 macro must not rewrite portable Input type names.
#endif
#include "input/protocol.h"
#include "input/protocols/xbox_native_basic.h"
#include <memory>
namespace mapper::platform::windows {
enum class XInputResult { Ok, Disconnected, Error };
struct XInputSample {mapper::input::protocols::XboxNativeBasic state;std::uint32_t update_id{};};
struct BoundXboxSource {
    mapper::input::ProtocolCandidate candidate;
    std::shared_ptr<mapper::input::DeviceTransport> transport;
    bool excluded{};
    std::string visibility_interface;
    std::wstring dedicated_xusb_interface;
    std::optional<unsigned> xinput_slot;
};
class XInputApi {
public:
    virtual ~XInputApi()=default;
    virtual std::vector<BoundXboxSource> discover_bound(mapper::input::PlatformServices&) {return {};}
    virtual XInputResult available(unsigned slot)=0;
    virtual XInputResult read(unsigned slot,XInputSample&)=0;
    virtual XInputResult set_vibration(unsigned,std::uint8_t,std::uint8_t) {return XInputResult::Error;}
    virtual mapper::input::DeviceCapabilities capabilities(unsigned) const {return mapper::input::protocols::xbox_native_basic_capabilities();}
};
// No native calls on construction. Windows implementations perform only reads.
std::shared_ptr<XInputApi> make_win32_xinput_api();
std::shared_ptr<mapper::input::DeviceTransport> make_xinput_transport(
    std::shared_ptr<XInputApi>,unsigned slot,mapper::input::PlatformDeviceLocator,
    mapper::input::PlatformServices&);
// Windows synthetic XUSB collection marker; NOT physical device identity proof.
bool hid_is_xinput_collection(const mapper::input::PlatformDeviceLocator&);
}
