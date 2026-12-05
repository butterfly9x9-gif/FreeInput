#include "input/standard_input_session.h"
#include "input/translator.h"
#include "input/device_runtime.h"
#include "input/hid_report_decoder.h"
#include <atomic>

namespace mapper::input {
namespace {
// Tap the host's existing receive operation. No extra reader, polling clock,
// device query or payload-dependent protocol interpretation.
class ReceiptTransport final : public DeviceTransport {
    DeviceTransport& inner_;
    void* context_{};
    Receive receive_{};
    struct ReceiptContext {const ReceiptTransport* owner;const TransportEvent* event;ReceiptContext* previous;};
    inline static thread_local ReceiptContext* current_{};
public:
    const TransportEvent* current()const noexcept {
        for(auto* p=current_;p;p=p->previous)if(p->owner==this)return p->event;
        return nullptr;
    }
    explicit ReceiptTransport(DeviceTransport& inner):inner_(inner){}
    bool open(const PlatformDeviceLocator& l) override{return inner_.open(l);}
    void close() noexcept override{inner_.close();}
    int get_feature(std::span<std::uint8_t> b) override{return inner_.get_feature(b);}
    int send_feature(std::span<const std::uint8_t> b) override{return inner_.send_feature(b);}
    int write(std::span<const std::uint8_t> b) override{return inner_.write(b);}
    bool set_native_rumble(std::uint8_t l,std::uint8_t h) override{return inner_.set_native_rumble(l,h);}
    TransportCapabilities available_capabilities() const noexcept override{return inner_.available_capabilities();}
    UsbControlIO* usb_control_io() noexcept override{return inner_.usb_control_io();}
    UsbBulkIO* usb_bulk_io() noexcept override{return inner_.usb_bulk_io();}
    bool start_receiving(void* context,Receive receive) override {
        context_=context;receive_=receive;
        return inner_.start_receiving(this,[](void* p,TransportEvent e){
            auto& self=*static_cast<ReceiptTransport*>(p);
            ReceiptContext receipt{&self,&e,current_};current_=&receipt;
            struct Reset {ReceiptContext* previous;~Reset(){current_=previous;}} reset{receipt.previous};
            self.receive_(self.context_,e);
        });
    }
    void input_ready() noexcept override{inner_.input_ready();}
    void stop_receiving() noexcept override{inner_.stop_receiving();}
    bool arm_report_wait() override{return inner_.arm_report_wait();}
    ReportWaitStatus wait_next_report(OwnedRawReport& r,std::uint32_t t) override{return inner_.wait_next_report(r,t);}
    void finish_report_wait() noexcept override{inner_.finish_report_wait();}
    void cancel_report_wait() noexcept override{inner_.cancel_report_wait();}
};
}
struct StandardInputSession::Impl {
    ReceiptTransport transport;
    PlatformServices& services;
    const ProtocolRegistry& registry;
    std::unique_ptr<freehid::Session> translator;
    std::unique_ptr<DeviceRuntime> native;
    HidReportDecoder decoder;
    std::shared_ptr<const std::vector<std::uint8_t>> descriptor;
    std::shared_ptr<const HidInputDescription> description;
    std::unique_ptr<StandardHidOutput> native_encoder;
    Sink sink;
    ReportObserver observe;
    DeviceIdentity identity{};
    std::atomic<std::uint64_t> failures{};
    std::string startup_error;
    bool opened{};
    Impl(DeviceTransport& t,PlatformServices& s,const ProtocolRegistry& r):transport(t),services(s),registry(r){}
    void publish(UnifiedPhysicalInputFrame frame,const HidReceipt& receipt) {
        frame.identity=receipt.identity;frame.sequence=receipt.sequence;
        frame.timestamp_ns=receipt.arrival_ns;frame.provenance=receipt.provenance;
        sink(frame);
    }
    void consume(const freehid::Report& report,const HidReceipt& receipt) {
        if(!report.descriptor){++failures;return;}
        if(descriptor!=report.descriptor){
            if(!decoder.configure(*report.descriptor)){++failures;return;}
            descriptor=report.descriptor;
        }
        if(!decoder.decode(report.bytes,receipt.arrival_ns,receipt.sequence)){++failures;return;}
        if(observe)observe(report,receipt);
        publish(decoder.frame(),receipt);
    }
};
StandardInputSession::StandardInputSession(DeviceTransport& t,PlatformServices& s,const ProtocolRegistry& r)
    :impl_(std::make_unique<Impl>(t,s,r)){}
StandardInputSession::~StandardInputSession(){close();}
bool StandardInputSession::open(const ProtocolCandidate& candidate,Sink sink,std::function<void()> terminal,ReportObserver observer) {
    auto& i=*impl_;
    if(i.opened || !sink)return false;
    // close() preserves diagnostics until the next open, but never leaks a
    // previous descriptor, timestamp unwrap or failure counter into that open.
    i.native.reset();i.translator.reset();i.native_encoder.reset();
    i.decoder=HidReportDecoder{};i.descriptor.reset();i.description.reset();
    i.failures=0;i.startup_error.clear();
    i.identity=candidate.device.identity;i.sink=std::move(sink);i.observe=std::move(observer);
    const auto match=i.registry.select(candidate);
    if(!match.driver){i.startup_error="No unambiguous input source";return false;}
    if(candidate.source_kind==InputSourceKind::NativeState || match.driver->id()=="generic-hid") {
        // Native HID fields and native game-input APIs are host adapters. The
        // latter are encoded here, in FreeInput, never presented as a private
        // protocol translation or admitted to Core as a functional shortcut.
        const bool standard=match.driver->id()=="generic-hid";
        i.native=std::make_unique<DeviceRuntime>(i.transport,i.services,i.registry);
        i.opened=i.native->open(candidate,[&i,standard](const auto& frame){
            const HidReceipt receipt{i.identity,frame.sequence,frame.timestamp_ns,frame.provenance};
            if(standard) {
                if(!frame.hid_description){++i.failures;return;}
                if(i.description!=frame.hid_description){
                    if(!i.decoder.configure(*frame.hid_description)){++i.failures;return;}
                    i.description=frame.hid_description;
                }
                if(!i.decoder.accept_fields(frame)){++i.failures;return;}
                i.publish(i.decoder.frame(),receipt);
            } else {
                if(!i.native_encoder)i.native_encoder=StandardHidOutput::create(frame);
                freehid::Report report;
                if(!i.native_encoder||!i.native_encoder->encode(frame,report)){++i.failures;return;}
                i.consume(report,receipt);
            }
        },std::move(terminal));
        return i.opened;
    }
    i.translator=std::make_unique<freehid::Session>(i.transport,i.services,i.registry);
    const auto result=i.translator->open(candidate,[&i](freehid::Report report){
        // Host arrival metadata comes from the same transport callback. It is
        // never smuggled back through FreeHid's functional output.
        const auto* event=i.transport.current();
        if(!event || event->kind!=TransportEventKind::Report){++i.failures;return;}
        HidReceipt receipt{i.identity,event->report.sequence,event->report.arrival_timestamp_ns,{}};
        i.consume(report,receipt);
    },std::move(terminal));
    i.startup_error=result.diagnostic;
    i.opened=static_cast<bool>(result);
    return i.opened;
}
void StandardInputSession::close() noexcept {if(impl_->native)impl_->native->close();if(impl_->translator)impl_->translator->close();impl_->opened=false;}
bool StandardInputSession::control(std::uint32_t c,std::span<const std::uint8_t> b){return impl_->native?impl_->native->control(c,b):impl_->translator&&impl_->translator->control(c,b);}
std::string_view StandardInputSession::selected_driver() const noexcept{return impl_->native?impl_->native->selected_driver():impl_->translator?impl_->translator->selected_driver():std::string_view{};}
std::string StandardInputSession::initialization_diagnostic() const{return impl_->native?impl_->native->initialization_diagnostic():impl_->startup_error;}
std::string StandardInputSession::protocol_diagnostic() const{return impl_->native?impl_->native->protocol_diagnostic():impl_->translator?impl_->translator->protocol_diagnostic():std::string{};}
std::uint64_t StandardInputSession::accepted_reports() const noexcept{return impl_->native?impl_->native->accepted_reports():impl_->translator?impl_->translator->health().reports:0;}
std::uint64_t StandardInputSession::accepted_native_states() const noexcept{return impl_->native?impl_->native->accepted_native_states():0;}
std::uint64_t StandardInputSession::ingress_failures() const noexcept {return impl_->failures+(impl_->translator?impl_->translator->health().encoding_failures:0);}
std::uint64_t StandardInputSession::decode_failures() const noexcept {
    if(impl_->native)return impl_->failures+impl_->native->decode_failures();
    const auto h=impl_->translator?impl_->translator->health():freehid::SessionHealth{};
    return impl_->failures+h.rejected_reports+h.encoding_failures;
}
std::uint64_t StandardInputSession::protocol_work_failures() const noexcept{return impl_->native?impl_->native->protocol_work_failures():impl_->translator?impl_->translator->health().protocol_failures:0;}
}
