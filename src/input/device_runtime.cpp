#include "input/device_runtime.h"

#include <algorithm>
#include <stdexcept>
#include <chrono>
#include <map>
#include <mutex>
#if defined(PICO_ON_DEVICE)
#include "pico/time.h"
#else
#include <thread>
#endif

namespace mapper::input {
struct ProtocolRegistry::Ownership {
    RuntimeMutex mutex;
    std::map<std::pair<std::string,std::string>,const void*> sources;
};
ProtocolRegistry::ProtocolRegistry() : owners_(std::make_unique<Ownership>()) {}
ProtocolRegistry::~ProtocolRegistry() = default;
namespace {
thread_local DeviceRuntime* source_runtime{};
struct SourceScope {
    DeviceRuntime* previous;
    explicit SourceScope(DeviceRuntime* runtime):previous(source_runtime){source_runtime=runtime;}
    ~SourceScope(){source_runtime=previous;}
};
bool source_eligible(const ProtocolDriver& driver,const ProtocolCandidate& candidate) {
    if(candidate.device_class==SourceDeviceClass::Virtual) return false;
    const bool native=(driver.required_capabilities() & capability(TransportCapability::NativeState))!=0;
    return native==(candidate.source_kind==InputSourceKind::NativeState) &&
        (!native || ((candidate.device_class==SourceDeviceClass::Physical || candidate.device_class==SourceDeviceClass::SessionLogical) && !candidate.physical_id.empty()));
}
}

bool ProtocolRegistry::claim_source(const std::string& key,const std::string& child,const void* owner) const {
    if(key.empty()) return true;
    std::lock_guard lock(owners_->mutex);
    for(const auto& [scope,existing]:owners_->sources)
        if(source_scopes_overlap(key,child,scope.first,scope.second))return false;
    return owners_->sources.emplace(std::make_pair(key,child),owner).second;
}
void ProtocolRegistry::release_source(const std::string& key,const std::string& child,const void* owner) const noexcept {
    if(key.empty()) return;
    std::lock_guard lock(owners_->mutex);
    const auto it=owners_->sources.find({key,child});
    if(it!=owners_->sources.end() && it->second==owner) owners_->sources.erase(it);
}

std::string_view ProtocolRegistry::subdevice_id(const ProtocolCandidate& c) const noexcept {
    const auto match=select(c);
    return match.status==MatchStatus::Matched ? match.driver->subdevice_id(c):std::string_view{};
}

void ProtocolRegistry::add(const ProtocolDriver& driver) { drivers_.push_back(&driver); }

DriverSelection ProtocolRegistry::select(const ProtocolCandidate& candidate) const noexcept
{
    const ProtocolDriver* selected = nullptr;
    int priority = 0;
    bool tied = false;
    for (const auto* driver : drivers_) {
        if (!source_eligible(*driver,candidate) || !driver->matches(candidate)) continue;
        if (!selected || driver->priority() > priority) {
            selected = driver;
            priority = driver->priority();
            tied = false;
        } else if (driver->priority() == priority) tied = true;
    }
    if (!selected) return {};
    return tied ? DriverSelection{MatchStatus::Ambiguous, nullptr}
                : DriverSelection{MatchStatus::Matched, selected};
}

std::vector<const ProtocolDriver*> ProtocolRegistry::matching(const ProtocolCandidate& candidate) const
{
    std::vector<const ProtocolDriver*> result;
    for (const auto* driver : drivers_)
        if (source_eligible(*driver,candidate) && driver->matches(candidate)) result.push_back(driver);
    std::stable_sort(result.begin(), result.end(), [](const auto* a, const auto* b) {
        return a->priority() > b->priority();
    });
    return result;
}

DeviceRuntime::DeviceRuntime(DeviceTransport& transport, PlatformServices& services,
                             const ProtocolRegistry& registry)
    : transport_(transport), services_(services), registry_(registry) {}
DeviceRuntime::~DeviceRuntime() { close(); }

bool DeviceRuntime::open(const ProtocolCandidate& candidate, FrameSink sink, std::function<void()> protocol_terminal,
                         std::function<void()> work_ready, StandardHidSink standard_hid_sink)
{
    close();
    initialization_diagnostic_.clear();
    protocol_diagnostic_.clear();
    standard_hid_diagnostic_.clear();
    const auto matches = registry_.matching(candidate);
    if (matches.empty() || (!sink && !standard_hid_sink)) return false;
    owned_physical_id_=candidate.physical_id;
    owned_subdevice_id_=registry_.subdevice_id(candidate);
    if((!owned_subdevice_id_.empty() && owned_physical_id_.empty()) ||
       !registry_.claim_source(owned_physical_id_,owned_subdevice_id_,this)) {
        owned_physical_id_.clear();owned_subdevice_id_.clear();return false;
    }
    if(!transport_.open(candidate.device.locator)) {initialization_diagnostic_="INPUT_OPEN_FAILED: device disconnected, access denied, or input endpoint already owned";close();return false;}
    identity_ = candidate.device.identity;
    source_kind_=candidate.source_kind;
    sink_ = std::move(sink);
    standard_hid_sink_ = std::move(standard_hid_sink);
    standard_hid_output_.reset();
    standard_hid_failures_.store(0);
    protocol_terminal_ = std::move(protocol_terminal);
    work_ready_ = std::move(work_ready);
    owner_reports_.reset();owner_sequence_=owner_timestamp_=0;owner_published_=owner_fault_=false;
    closing_.store(false, std::memory_order_release);
    disconnected_.store(false);
    accepted_.store(0);
    native_accepted_.store(0);
    failures_.store(0);
    work_failures_.store(0);
    deadline_ns_.store(0);
    last_sequence_ = 0;
    last_native_timestamp_ = 0;
    const auto available = transport_.available_capabilities();
    if(source_kind_==InputSourceKind::NativeState &&
       (available & capability(TransportCapability::NativeState))==0) {close();return false;}
    if (((available & capability(TransportCapability::UsbControlIo)) != 0 &&
         transport_.usb_control_io() == nullptr) ||
        ((available & capability(TransportCapability::UsbBulkIo)) != 0 &&
         transport_.usb_bulk_io() == nullptr)) {
        close();
        return false;
    }
    if (!transport_.start_receiving(this, &DeviceRuntime::receive_callback)) {
        initialization_diagnostic_="INPUT_READER_START_FAILED: endpoint opened but input reader could not start";
        close();
        return false;
    }
    // Probe and initialize with the sole reader live. Until ready, reports
    // can reach a bounded command waiter but cannot publish input frames.
    const ProtocolDriver* selected = nullptr;
    for (const auto* driver : matches) {
        if (selected && driver->priority() < selected->priority()) break;
        const auto required = driver->required_capabilities();
        if ((required & ~available) != 0) {
            if(initialization_diagnostic_.empty())initialization_diagnostic_="INPUT_TRANSPORT_CAPABILITY_MISSING driver="+std::string(driver->id())+" required="+std::to_string(required)+" available="+std::to_string(available);
            continue;
        }
        bool accepted = false;
#if defined(__cpp_exceptions)
        try { accepted = driver->probe(candidate, *this); }
        catch (...) { accepted = false; }
#else
        accepted = driver->probe(candidate, *this);
#endif
        if (!accepted) continue;
        if (selected && selected->priority() == driver->priority()) {
            close(); // ambiguous active match at equal priority
            return false;
        }
        selected = driver;
    }
    if (!selected) {
        if(initialization_diagnostic_.empty())initialization_diagnostic_="NO_PROTOCOL_WITH_AVAILABLE_TRANSPORT_CAPABILITIES_OR_SUCCESSFUL_PROBE";
        close(); return false;
    }
    driver_ = selected;
    initialization_diagnostic_.clear();
    if(selected->subdevice_id(candidate)!=owned_subdevice_id_) {
        initialization_diagnostic_="PROTOCOL_SUBDEVICE_SCOPE_CHANGED";close();return false;
    }
#if defined(__cpp_exceptions)
    try { device_ = selected->create(candidate); }
    catch (...) { close(); return false; }
#else
    device_ = selected->create(candidate);
#endif
    if (!device_) { close(); return false; }
    if(device_->owner_driven()) {
        if(source_kind_!=InputSourceKind::RawReport || !work_ready_ || !owner_reports_.arm()) {
            initialization_diagnostic_="OWNER_PROTOCOL_REQUIRES_RAW_SOURCE_AND_WORK_NOTIFICATION";close();return false;
        }
        owner_mode_.store(true,std::memory_order_release);
    }
    bool initialized = false;
#if defined(__cpp_exceptions)
    try { initialized = device_->initialize(*this); }
    catch (const std::exception& e) {
        initialization_diagnostic_=std::string(e.what()).substr(0,1024);
        std::replace(initialization_diagnostic_.begin(),initialization_diagnostic_.end(),'\n',' ');
        std::replace(initialization_diagnostic_.begin(),initialization_diagnostic_.end(),'\r',' ');
        initialized = false;
    }
    catch (...) { initialization_diagnostic_="INITIALIZE_UNKNOWN_EXCEPTION";initialized = false; }
#else
    initialized = device_->initialize(*this);
#endif
    if (!initialized || disconnected_.load()) {
        if(!initialized && initialization_diagnostic_.empty()) {
#if defined(__cpp_exceptions)
            try {initialization_diagnostic_=device_->diagnostic_summary();}catch(...) {}
#else
            initialization_diagnostic_=device_->diagnostic_summary();
#endif
        }
        if(initialization_diagnostic_.empty())initialization_diagnostic_=disconnected_.load() ? "DISCONNECTED_DURING_INITIALIZE":"INITIALIZE_RETURNED_FALSE";
        close();
        return false;
    }
    ready_.store(true, std::memory_order_release);
    transport_.input_ready();
    if(owner_mode_.load()) {
#if defined(__cpp_exceptions)
        try {work_ready_();} catch(...) {owner_failure();close();return false;}
#else
        work_ready_();
#endif
    }
    return true;
}

void DeviceRuntime::close() noexcept
{
    closing_.store(true, std::memory_order_release);
    ready_.store(false, std::memory_order_release);
    deadline_ns_.store(0);
    services_.cancel_one_shot(this);
    cancel_reply_wait();
    owner_reports_.cancel(); // wake owner before waiting for its execution lock
    services_.quiesce_one_shot(this);
    { std::lock_guard lock(callback_mutex_); }
    std::lock_guard operation_lock(operation_mutex_);
    if (device_) {
#if defined(__cpp_exceptions)
        try { protocol_diagnostic_ = device_->diagnostic_summary(); }
        catch (...) { protocol_diagnostic_.clear(); } // diagnostics cannot change shutdown semantics
#else
        protocol_diagnostic_ = device_->diagnostic_summary();
#endif
        device_->shutdown(*this);
    }
    transport_.stop_receiving();
    transport_.close();
    device_.reset();
    owner_mode_.store(false,std::memory_order_release);owner_reports_.reset();
    deadline_ns_.store(0, std::memory_order_release);
    driver_ = nullptr;
    sink_ = {};
    standard_hid_sink_ = {};
    standard_hid_output_.reset();
    protocol_terminal_ = {};
    work_ready_ = {};
    registry_.release_source(owned_physical_id_,owned_subdevice_id_,this);
    owned_physical_id_.clear();
    owned_subdevice_id_.clear();
}

bool DeviceRuntime::active() const noexcept { return ready_.load() && !disconnected_.load(); }
std::string_view DeviceRuntime::selected_driver() const noexcept
{ return driver_ ? driver_->id() : std::string_view{}; }
std::uint64_t DeviceRuntime::accepted_reports() const noexcept { return accepted_.load(); }
std::uint64_t DeviceRuntime::accepted_native_states() const noexcept { return native_accepted_.load(); }
std::uint64_t DeviceRuntime::decode_failures() const noexcept { return failures_.load(); }
std::uint64_t DeviceRuntime::protocol_work_failures() const noexcept { return work_failures_.load(); }
std::uint64_t DeviceRuntime::standard_hid_failures() const noexcept { return standard_hid_failures_.load(); }
bool DeviceRuntime::disconnected() const noexcept { return disconnected_.load(); }

bool DeviceRuntime::control(std::uint32_t command, std::span<const std::uint8_t> payload)
{
    if (!active()) return false;
    std::lock_guard lock(operation_mutex_);
    return active() && device_->control(command, payload, *this);
}

std::uint64_t DeviceRuntime::next_deadline_ns() const noexcept { return deadline_ns_.load(); }

bool DeviceRuntime::service_due(std::uint64_t now_ns)
{
    if (!active()) return false;
    std::lock_guard lock(operation_mutex_);
    auto deadline = deadline_ns_.load();
    if (!active() || !deadline || now_ns < deadline) return false;
    if (!deadline_ns_.compare_exchange_strong(deadline, 0)) return false;
#if defined(__cpp_exceptions)
    try { device_->on_scheduled_work(*this); }
    catch (...) { ++failures_; ++work_failures_; return false; }
#else
    device_->on_scheduled_work(*this);
#endif
    return true;
}

void DeviceRuntime::receive_callback(void* context, TransportEvent event)
{ static_cast<DeviceRuntime*>(context)->receive(event); }

void DeviceRuntime::deadline_callback(void* context)
{
    auto* runtime = static_cast<DeviceRuntime*>(context);
    runtime->service_due(runtime->monotonic_time_ns());
}

void DeviceRuntime::receive(TransportEvent event)
{
    SourceScope source(this);
    if(event.kind==TransportEventKind::Liveness) {
        if(source_kind_!=InputSourceKind::NativeState)++failures_;
        return; // liveness is not a report and must never signal disconnect
    }
    if (event.kind != TransportEventKind::Report && event.kind != TransportEventKind::NativeState) {
        if(event.kind!=TransportEventKind::Disconnected && event.kind!=TransportEventKind::Error) ++failures_;
        mark_disconnected();
        if(owner_mode_.load()) {
            std::lock_guard lock(callback_mutex_);
            if(!closing_.load()) {
#if defined(__cpp_exceptions)
                try {work_ready_();}catch(...) {owner_failure();}
#else
                work_ready_();
#endif
            }
        }
        return;
    }
    if(owner_mode_.load(std::memory_order_acquire)) {
        std::lock_guard lock(callback_mutex_);
        if(closing_.load() || disconnected_.load())return;
        if(event.kind!=TransportEventKind::Report ||
           (last_sequence_ && event.report.sequence!=last_sequence_+1)) {owner_failure();return;}
        last_sequence_=event.report.sequence;
        owner_reports_.publish(event.report.bytes,event.report.arrival_timestamp_ns,event.report.sequence);
        if(ready_.load()) {
#if defined(__cpp_exceptions)
            try {work_ready_();}catch(...) {owner_failure();}
#else
            work_ready_();
#endif
        }
        return;
    }
    if (!ready_.load(std::memory_order_acquire)) return;
    std::lock_guard lock(callback_mutex_);
    if (!ready_.load(std::memory_order_acquire)) return;
    if(source_kind_==InputSourceKind::NativeState) {
#if defined(__cpp_exceptions)
        try {
#endif
            const auto* state=event.native_state;
            if(event.kind!=TransportEventKind::NativeState || !state || !state->sequence ||
               (state->provenance.origin!=InputOrigin::NativeUpdate && state->provenance.origin!=InputOrigin::PolledSnapshot) ||
               (last_sequence_ && (state->sequence!=last_sequence_+1 || state->timestamp_ns<last_native_timestamp_ ||
                (state->timestamp_ns==last_native_timestamp_ && state->provenance.origin==InputOrigin::PolledSnapshot)))) {
                ++failures_;return;
            }
            UnifiedPhysicalInputFrame frame;
            if(!device_->consume_native(*state,frame) || frame.sequence!=state->sequence ||
               frame.timestamp_ns!=state->timestamp_ns || !valid_frame_shape(frame)) {++failures_;return;}
            frame.identity=identity_;
            for(auto& sample:frame.sensor_samples) {
                sample.source_identity=identity_;
                sample.source_report_sequence=0; // not a HID report
                sample.provenance=state->provenance;
            }
            last_sequence_=state->sequence;last_native_timestamp_=state->timestamp_ns;
            {
                std::lock_guard publication_lock(publication_mutex_);
                if (!ready_.load(std::memory_order_acquire)) return;
                publish_standard_hid(frame);
                if(sink_) sink_(frame);
                ++native_accepted_;
            }
#if defined(__cpp_exceptions)
        } catch(...) {++failures_;}
#endif
        return;
    }
    if(event.kind!=TransportEventKind::Report) {++failures_;return;}
    if (last_sequence_ && event.report.sequence != last_sequence_ + 1) {
        ++failures_;
        last_sequence_ = event.report.sequence;
        return;
    }
    last_sequence_ = event.report.sequence;
#if defined(__cpp_exceptions)
    try {
#endif
        if (device_->is_auxiliary_report(event.report)) {
            if (!device_->handle_auxiliary_report(event.report, *this) && !disconnected_.load()) ++failures_;
            return;
        }
        UnifiedPhysicalInputFrame frame;
        const bool decoded = device_->consume(event.report, frame);
        if (!ready_.load(std::memory_order_acquire)) return;
        if (!decoded || !frame.valid ||
            frame.sequence != event.report.sequence ||
            frame.timestamp_ns != event.report.arrival_timestamp_ns) {
            if (!disconnected_.load()) ++failures_;
            return;
        }
        frame.identity = identity_;
        for (auto& sample : frame.sensor_samples) {
            sample.source_identity = identity_;
            sample.source_report_sequence = event.report.sequence;
            sample.source_arrival_timestamp_ns = event.report.arrival_timestamp_ns;
        }
        if (!valid_frame_shape(frame)) {
            ++failures_;
            return;
        }
        {
            std::lock_guard publication_lock(publication_mutex_);
            if (!ready_.load(std::memory_order_acquire)) return;
            publish_standard_hid(frame);
            if (sink_) sink_(frame);
            ++accepted_;
        }
#if defined(__cpp_exceptions)
    } catch (...) { ++failures_; }
#endif
}

bool DeviceRuntime::notify_device_disconnected() noexcept
{
    std::lock_guard publication_lock(publication_mutex_);
    if(mark_disconnected() && protocol_terminal_) {
#if defined(__cpp_exceptions)
        try { protocol_terminal_(); } catch(...) { ++failures_; }
#else
        protocol_terminal_();
#endif
    }
    return true;
}

bool DeviceRuntime::report_protocol_work_failure() noexcept
{
    ++failures_;
    ++work_failures_;
    return notify_device_disconnected();
}

bool DeviceRuntime::mark_disconnected() noexcept
{
    const bool first=!disconnected_.exchange(true, std::memory_order_acq_rel);
    ready_.store(false, std::memory_order_release);
    deadline_ns_.store(0, std::memory_order_release);
    services_.cancel_one_shot(this);
    cancel_reply_wait();
    owner_reports_.disconnect();
    return first;
}

void DeviceRuntime::owner_failure() noexcept
{
    ++failures_;++work_failures_;
    notify_device_disconnected(); // existing terminal/error lifecycle, no close in callback
}

bool DeviceRuntime::process_input()
{
    if(!owner_mode_.load() || !active() || closing_.load())return false;
    if(source_runtime==this) {owner_failure();return false;}
    std::lock_guard lock(operation_mutex_);
    if(!active() || closing_.load())return false;
    bool ok=false;
#if defined(__cpp_exceptions)
    try {ok=device_->process_input(*this) && !owner_fault_;}catch(...) {ok=false;}
#else
    ok=device_->process_input(*this) && !owner_fault_;
#endif
    if(!ok && !closing_.load() && !disconnected_.load())owner_failure();
    return ok;
}

ReportWaitStatus DeviceRuntime::next_source_report(OwnedRawReport& report,std::uint32_t ms)
{
    if(!owner_mode_.load() || source_runtime==this)return ReportWaitStatus::Busy;
    if(closing_.load())return ReportWaitStatus::Cancelled;
    const auto status=owner_reports_.wait_next(report,ms);
    if(status==ReportWaitStatus::Report) {
        owner_sequence_=report.sequence;owner_timestamp_=report.arrival_timestamp_ns;owner_published_=false;
    }else if(status==ReportWaitStatus::Overflow)owner_fault_=true;
    return status;
}

bool DeviceRuntime::publish_source_frame(const UnifiedPhysicalInputFrame& input)
{
    if(!owner_mode_.load() || source_runtime==this || !ready_.load() || closing_.load())return false;
    if(!owner_sequence_ || owner_published_ || input.sequence!=owner_sequence_ ||
       input.timestamp_ns!=owner_timestamp_ || !input.valid) {owner_fault_=true;return false;}
    auto frame=input;frame.identity=identity_;
    for(auto& sample:frame.sensor_samples) {
        sample.source_identity=identity_;sample.source_report_sequence=owner_sequence_;
        sample.source_arrival_timestamp_ns=owner_timestamp_;
    }
    if(!valid_frame_shape(frame)) {owner_fault_=true;return false;}
    std::lock_guard lock(publication_mutex_);
    if(!ready_.load() || closing_.load())return false;
    publish_standard_hid(frame);
    if(sink_)sink_(frame);
    owner_published_=true;++accepted_;return true;
}

void DeviceRuntime::publish_standard_hid(const UnifiedPhysicalInputFrame& frame)
{
    if(!standard_hid_sink_)return;
    // The host already owns standard descriptor fields for native HID. The
    // translator byte bridge is exclusively needed for private/native APIs.
    if(selected_driver()=="generic-hid")return;
#if defined(__cpp_exceptions)
    try {
#endif
        std::string reason;
        if(!standard_hid_output_)
            standard_hid_output_=StandardHidOutput::create(frame,&reason);
        freehid::Report encoded;
        if(!standard_hid_output_ || !standard_hid_output_->encode(frame,encoded,&reason)) {
            ++standard_hid_failures_;
            standard_hid_diagnostic_=reason.empty()?"HID_STANDARD_OUTPUT_UNAVAILABLE":reason;
            return;
        }
        standard_hid_sink_(encoded);
#if defined(__cpp_exceptions)
    } catch (const std::exception& e) {
        ++standard_hid_failures_;
        standard_hid_diagnostic_=e.what();
    } catch (...) {
        ++standard_hid_failures_;
        standard_hid_diagnostic_="HID_STANDARD_OUTPUT_EXCEPTION";
    }
#endif
}

int DeviceRuntime::get_feature(std::span<std::uint8_t> bytes) { return transport_.get_feature(bytes); }
int DeviceRuntime::send_feature(std::span<const std::uint8_t> bytes) { return transport_.send_feature(bytes); }
int DeviceRuntime::write(std::span<const std::uint8_t> bytes) { return transport_.write(bytes); }
bool DeviceRuntime::set_native_rumble(std::uint8_t low,std::uint8_t high) {return transport_.set_native_rumble(low,high);}
UsbControlIO* DeviceRuntime::usb_control_io() noexcept { return transport_.usb_control_io(); }
UsbBulkIO* DeviceRuntime::usb_bulk_io() noexcept { return transport_.usb_bulk_io(); }
bool DeviceRuntime::arm_reply_wait() { return transport_.arm_report_wait(); }
ReportWaitStatus DeviceRuntime::wait_report(OwnedRawReport& out, std::uint32_t timeout_ms)
{ return transport_.wait_next_report(out, timeout_ms); }
void DeviceRuntime::finish_reply_wait() noexcept { transport_.finish_report_wait(); }
void DeviceRuntime::cancel_reply_wait() noexcept { transport_.cancel_report_wait(); }
std::uint64_t DeviceRuntime::monotonic_time_ns() const { return services_.monotonic_time_ns(); }
void DeviceRuntime::delay_ms(std::uint32_t milliseconds)
{
#if defined(PICO_ON_DEVICE)
    sleep_ms(milliseconds);
#else
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
#endif
}
bool DeviceRuntime::schedule_work_at(std::uint64_t monotonic_ns)
{
    if (closing_.load(std::memory_order_acquire) ||
        disconnected_.load(std::memory_order_acquire)) return false;
    deadline_ns_.store(monotonic_ns, std::memory_order_release);
    if (!services_.arm_one_shot(monotonic_ns, this, &DeviceRuntime::deadline_callback)) {
        deadline_ns_.store(0, std::memory_order_release);
        return false;
    }
    if (closing_.load(std::memory_order_acquire) ||
        disconnected_.load(std::memory_order_acquire)) {
        cancel_scheduled_work();
        return false;
    }
    return true;
}
void DeviceRuntime::cancel_scheduled_work() noexcept
{
    deadline_ns_.store(0, std::memory_order_release);
    services_.cancel_one_shot(this);
}

} // namespace mapper::input
