#include "input/translator.h"
#include "input/translator_catalog.h"
#include "input/device_runtime.h"

namespace freehid {
using namespace mapper::input;
std::shared_ptr<const std::vector<std::uint8_t>> describe_input(
    const ProtocolRegistry& registry,const ProtocolCandidate& candidate) {
    if(candidate.source_kind==InputSourceKind::NativeState)return {};
    const auto match=registry.select(candidate);
    if(match.status!=MatchStatus::Matched || !match.driver || match.driver->id()=="generic-hid")return {};
    const auto device=match.driver->create(candidate);
    if(!device)return {};
    UnifiedPhysicalInputFrame declaration;
    declaration.hid_description=device->declared_hid_description();
    if(!declaration.hid_description)return {};
    declaration.capabilities=device->capabilities();
    declaration.buttons.resize(declaration.capabilities.button_count);
    declaration.axes.resize(declaration.capabilities.axis_count);
    declaration.hats.resize(declaration.capabilities.hat_count);
    declaration.valid=true;
    const auto encoder=StandardHidOutput::create(declaration);
    return encoder?encoder->descriptor():nullptr;
}
std::shared_ptr<const std::vector<std::uint8_t>> describe_input(const ProtocolCandidate& candidate) {
    TranslatorCatalog catalog;ProtocolRegistry registry;catalog.register_with(registry);
    return describe_input(registry,candidate);
}
bool supports_low_high_feedback(const ProtocolRegistry& registry,const ProtocolCandidate& candidate) {
    if(candidate.source_kind==InputSourceKind::NativeState)return false;
    const auto match=registry.select(candidate);
    if(match.status!=MatchStatus::Matched || !match.driver || match.driver->id()=="generic-hid")return false;
    const auto device=match.driver->create(candidate);
    return device && device->capabilities().feedback_low_high;
}
struct Session::Impl {
    TranslatorCatalog catalog;
    ProtocolRegistry registry;
    const ProtocolRegistry* selected_registry;
    DeviceRuntime runtime;
    Impl(DeviceTransport& transport,PlatformServices& services):selected_registry(&registry),runtime(transport,services,registry) {
        catalog.register_with(registry);
    }
    Impl(DeviceTransport& transport,PlatformServices& services,const ProtocolRegistry& external)
        :selected_registry(&external),runtime(transport,services,external) {}
};
Session::Session(DeviceTransport& transport,PlatformServices& services):impl_(std::make_unique<Impl>(transport,services)) {}
Session::Session(DeviceTransport& transport,PlatformServices& services,const ProtocolRegistry& registry)
    :impl_(std::make_unique<Impl>(transport,services,registry)) {}
Session::~Session()=default;
SupportResult Session::query(const ProtocolCandidate& candidate) const {
    if(candidate.source_kind==InputSourceKind::NativeState)return {};
    const auto match=impl_->selected_registry->select(candidate);
    if(match.driver && match.driver->id()=="generic-hid")return {};
    if(match.status==MatchStatus::NoMatch)return {};
    if(match.status==MatchStatus::Ambiguous)return {Support::Ambiguous,{},{}};
    return {Support::Supported,std::string(match.driver->id()),match.driver->required_capabilities()};
}
OpenResult Session::open(const ProtocolCandidate& candidate,std::function<void(Report)> sink,
                        std::function<void()> terminal,std::function<void()> work_ready) {
    if(impl_->runtime.active())return {OpenStatus::AlreadyOpen,"Close the current session before opening another device"};
    if(!sink)return {OpenStatus::InvalidCallback,"A standard HID report callback is required"};
    const auto support=query(candidate);
    if(support.status==Support::Unsupported)return {OpenStatus::Unsupported,"No private-protocol translator matches this interface"};
    if(support.status==Support::Ambiguous)return {OpenStatus::Ambiguous,"Multiple private-protocol translators match this interface"};
    const bool opened=impl_->runtime.open(candidate,{},std::move(terminal),std::move(work_ready),
        [sink=std::move(sink)](const Report& input){sink(input);});
    if(!opened) {
        auto diagnostic=impl_->runtime.initialization_diagnostic();
        if(diagnostic.empty())diagnostic="Translator initialization failed; check transport capabilities and owner dispatch";
        return {OpenStatus::InitializationFailed,std::move(diagnostic)};
    }
    return {OpenStatus::Opened,{}};
}
bool Session::process_input(){return impl_->runtime.process_input();}
SessionHealth Session::health() const {
    const auto& r=impl_->runtime;
    return {r.active(),r.disconnected(),r.accepted_reports(),r.decode_failures(),r.standard_hid_failures(),r.protocol_work_failures()};
}
std::string_view Session::selected_driver() const noexcept {return impl_->runtime.selected_driver();}
std::string Session::initialization_diagnostic() const {return impl_->runtime.initialization_diagnostic();}
std::string Session::protocol_diagnostic() const {return impl_->runtime.protocol_diagnostic();}
bool Session::control(std::uint32_t command,std::span<const std::uint8_t> payload) {return impl_->runtime.control(command,payload);}
void Session::close() noexcept {impl_->runtime.close();}
}
