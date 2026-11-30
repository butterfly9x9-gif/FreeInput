#include "app/windows_sources.h"
#include "platform/windows/logical_identity.h"
#include <algorithm>
namespace mapper::app {
std::string_view hidhide_interface(const InputEndpoint& endpoint) noexcept {
    const auto& candidate=endpoint.candidate;
    if(candidate.device_class==input::SourceDeviceClass::Virtual)return {};
    if(candidate.source_kind==input::InputSourceKind::RawReport)return candidate.device.locator.opaque;
    if(candidate.source_kind==input::InputSourceKind::NativeState &&
       candidate.device_class==input::SourceDeviceClass::Physical)return endpoint.visibility_interface;
    return {};
}
namespace {
struct Frontend {
    input::HidInputDescription description;
    std::unique_ptr<input::HidFieldValueSource> values;
};
}
std::vector<InputEndpoint> discover_windows_sources(platform::windows::input::HidApi& api,
    input::PlatformServices& clock,
    std::function<std::unique_ptr<input::HidFieldValueSource>(const input::PlatformDeviceLocator&)> extract,
    std::function<bool(const input::DeviceCandidate&,std::size_t)> select) {
    platform::windows::input::WindowsHidDiscovery discovery(api);
    std::vector<InputEndpoint> result;
    std::uint64_t instance=1;
    for(auto candidate:discovery.enumerate()) {
        const auto current=instance++;
        if(platform::windows::hid_has_virtual_gamepad_ancestor(candidate.locator))continue;
        if(select && !select(candidate,static_cast<std::size_t>(current-1))) continue;
        auto frontend=std::make_shared<Frontend>();
        const bool described=discovery.describe_input(candidate.locator,frontend->description);
        if(described && extract) frontend->values=extract(candidate.locator);
        InputEndpoint e;
        e.instance=current; e.services=&clock;
        e.transport=std::make_shared<platform::windows::input::WindowsHidTransport>(api);
        e.candidate={std::move(candidate),described ? &frontend->description : nullptr,frontend->values.get()};
        e.keepalive=std::move(frontend); result.push_back(std::move(e));
    }
    return result;
}
LogicalSources discover_windows_logical_sources(platform::windows::input::HidApi& api,
    input::PlatformServices& clock,const input::ProtocolRegistry& registry,
    std::function<std::unique_ptr<input::HidFieldValueSource>(const input::PlatformDeviceLocator&)> extract,
    std::function<std::string(const input::PlatformDeviceLocator&)> physical_identity,
    std::shared_ptr<platform::windows::XInputApi> native,
    platform::windows::input::UsbCompanionFactory usb) {
    LogicalSources result;
    result.endpoints=discover_windows_sources(api,clock,std::move(extract));
    std::vector<input::IdentifiedInterface> identities;
    for(auto& endpoint:result.endpoints) {
        endpoint.candidate.physical_id=physical_identity ? physical_identity(endpoint.candidate.device.locator) : std::string{};
        if(endpoint.candidate.physical_id.empty()) {
            endpoint.candidate.physical_id="hid-session-"+std::to_string(endpoint.instance);
            endpoint.candidate.device_class=input::SourceDeviceClass::SessionLogical;
        }
        const auto selected=registry.select(endpoint.candidate);
        if(usb && selected.status==input::MatchStatus::Matched && selected.driver &&
           (selected.driver->required_capabilities() & input::capability(input::TransportCapability::UsbBulkIo)))
            endpoint.transport=platform::windows::input::with_usb_companion(endpoint.transport,usb);
    }
    if(native) {
        std::vector<std::string> bound_physical_ids;
        bool has_unbound_slot=false;
        std::array<bool,4> identified_slots{};
        bool unidentified_alias=false;
        for(auto& bound:native->discover_bound(clock)){
            if(bound.xinput_slot && *bound.xinput_slot<identified_slots.size())identified_slots[*bound.xinput_slot]=true;
            else unidentified_alias=true;
            if(bound.excluded || !bound.transport){
                result.source_diagnostics.push_back("XBOX_NATIVE_SOURCE_EXCLUDED");
                continue;
            }
            bound_physical_ids.push_back(bound.candidate.physical_id);
            result.source_diagnostics.push_back("GAMEINPUT_BOUND physical="+bound.candidate.physical_id+
                " feedback_low_high="+std::to_string(bound.candidate.device.capabilities.feedback_low_high));
            InputEndpoint e;e.services=&clock;e.instance=result.endpoints.empty()?1:result.endpoints.back().instance+1;
            e.candidate=std::move(bound.candidate);e.transport=std::move(bound.transport);
            e.visibility_interface=std::move(bound.visibility_interface);
            e.dedicated_xusb_interface=std::move(bound.dedicated_xusb_interface);
            result.endpoints.push_back(std::move(e));
        }
        for(unsigned slot=0;slot<4;++slot){
            if(identified_slots[slot])continue;
            const auto status=native->available(slot);
            if(status==platform::windows::XInputResult::Disconnected)continue;
            if(status!=platform::windows::XInputResult::Ok){result.source_diagnostics.push_back("XINPUT_SLOT_UNAVAILABLE slot="+std::to_string(slot));continue;}
            if(unidentified_alias){
                result.source_diagnostics.push_back("XINPUT_SLOT_ALIAS_UNVERIFIED slot="+std::to_string(slot));
                continue;
            }
            InputEndpoint e;e.services=&clock;e.instance=result.endpoints.empty()?1:result.endpoints.back().instance+1;
            e.candidate.source_kind=input::InputSourceKind::NativeState;
            has_unbound_slot=true;
            e.candidate.device_class=input::SourceDeviceClass::SessionLogical;
            e.candidate.physical_id="xinput-slot-"+std::to_string(slot);
            e.candidate.device.identity.usage_page=1;e.candidate.device.identity.usage=5;
            e.candidate.device.identity.bus=input::Bus::Unknown;
            e.candidate.device.capabilities=native->capabilities(slot);
            e.candidate.device.locator.opaque=e.candidate.physical_id;
            e.transport=platform::windows::make_xinput_transport(native,slot,e.candidate.device.locator,clock);
            result.endpoints.push_back(std::move(e));
        }
        if(has_unbound_slot || !bound_physical_ids.empty()) {
            // A bound Xbox slot can supersede only its own compatibility HID.
            // Retain the legacy slot policy for anonymous IG collections.
            std::erase_if(result.endpoints,[&](const auto& e){
                if(e.candidate.source_kind!=input::InputSourceKind::RawReport)return false;
                const bool anonymous=e.candidate.device_class==input::SourceDeviceClass::SessionLogical;
                if(!(anonymous && has_unbound_slot) &&
                   std::find(bound_physical_ids.begin(),bound_physical_ids.end(),e.candidate.physical_id)==bound_physical_ids.end())return false;
                const auto match=registry.select(e.candidate);
                return match.driver && match.driver->priority()<0 && platform::windows::hid_is_xinput_collection(e.candidate.device.locator);
            });
        }
    }
    for(const auto& endpoint:result.endpoints)identities.push_back({endpoint.candidate,endpoint.candidate.physical_id});
    result.devices=input::logical_devices(identities,registry);
    return result;
}
}
