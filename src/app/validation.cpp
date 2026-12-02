#include "app/validation.h"
#include "app/basic_profile.h"
#include <set>
#include <algorithm>
#include <iomanip>
#include <cmath>
#include <charconv>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <iostream>

namespace mapper::app {
using output::Status;
std::optional<std::chrono::steady_clock::time_point> session_deadline(
    SessionPolicy policy,std::chrono::steady_clock::time_point start,std::uint32_t duration) {
    if(policy==SessionPolicy::BasicServe) return {};
    if(policy!=SessionPolicy::ControlledTest || !duration || duration>30000)
        throw std::invalid_argument("invalid controlled session duration/policy");
    return start+std::chrono::milliseconds(duration);
}
double parse_gyro_sensitivity(std::string_view text) {
    double value{};
    const auto result=std::from_chars(text.data(),text.data()+text.size(),value,std::chars_format::general);
    if(text.empty() || result.ec!=std::errc{} || result.ptr!=text.data()+text.size() ||
       !std::isfinite(value) || value<0 || text.front()=='-')
        throw std::invalid_argument("gyro sensitivity must be a finite nonnegative decimal counts/radian");
    return value;
}
namespace {
class DesktopBudget final : public output::SessionAdapter {
    std::shared_ptr<output::SessionAdapter> inner_;
    std::shared_ptr<DesktopSafety> safety_;
    std::uint32_t duration_;
public:
    DesktopBudget(std::shared_ptr<output::SessionAdapter> p,std::shared_ptr<DesktopSafety> safety,std::uint32_t duration)
        :inner_(std::move(p)),safety_(std::move(safety)),duration_(duration) {}
    Status open() override {std::lock_guard l(safety_->mutex);safety_->deadline=session_deadline(SessionPolicy::ControlledTest,safety_->now(),duration_);return inner_->open();}
    output::Capabilities capabilities() const override {auto c=inner_->capabilities();c.families=output::family(output::Family::MouseMotion);return c;}
    Status inspect_targets(const std::vector<core::HidOutputValue>& fields) const override {return inner_->inspect_targets(fields);}
    Status submit_delivery(const output::Delivery& d) override {
        // Serializes stop with the synchronous backend call. Once stop returns,
        // no further OS submission can begin; already accepted OS input cannot be recalled.
        std::lock_guard l(safety_->mutex);
        double amount{};
        if(!d.frame.valid || !d.frame.buttons.empty() || !d.frame.axes.empty() || !d.frame.hats.empty()) {
            ++safety_->whitelist_rejections;return Status::Unsupported;
        }
        for(const auto& e:d.frame.events) {
            if(e.kind!=core::EventKind::MouseMotion || e.code || e.pressed || !std::isfinite(e.x) || !std::isfinite(e.y) ||
               std::trunc(e.x)!=e.x || std::trunc(e.y)!=e.y) {++safety_->whitelist_rejections;return Status::Unsupported;}
            amount+=std::abs(double(e.x))+std::abs(double(e.y));
        }
        if(safety_->deadline && safety_->now()>=*safety_->deadline) {safety_->stopped=true;safety_->deadline_expired=true;}
        if(safety_->stopped && amount) {
            for(const auto& e:d.frame.events) if(e.x || e.y) {d.control.suppress(e);++safety_->suppressed_events;++safety_->suppressed_motion_events;}
            // App stop policy consumes queued deltas WITHOUT forwarding them.
            // Runtime drain completion is not OS delivery; suppression is separately logged.
            return Status::Ok;
        }
        if(amount>16 || safety_->reserved_counts+amount>200) {++safety_->limit_hits;safety_->faulted=true;safety_->stopped=true;return Status::Error;}
        safety_->reserved_counts+=amount; // conservatively reserve a partial delivery too
        const auto result=inner_->submit_delivery(d);
        if(result!=Status::Ok) {safety_->faulted=true;safety_->stopped=true;}
        return result;
    }
    Status drain(std::chrono::milliseconds t) override {return inner_->drain(t);}
    void cancel() noexcept override {safety_->stopped=true;inner_->cancel();}
    void close() noexcept override {safety_->stop();inner_->close();}
};
class BasicDesktopGate final : public output::SessionAdapter {
    std::shared_ptr<output::SessionAdapter> inner_;
    std::shared_ptr<DesktopSafety> safety_;
    std::uint32_t duration_;
    std::uint64_t operations_{};
public:
    BasicDesktopGate(std::shared_ptr<output::SessionAdapter> inner,std::shared_ptr<DesktopSafety> safety,
                     const core::BasicProfile& profile,std::uint32_t duration)
        :inner_(std::move(inner)),safety_(std::move(safety)),duration_(duration) {
        for(const auto& b:profile.bindings) {
            if(b.target.kind==core::TargetKind::Keyboard) safety_->allowed.insert({core::EventKind::Keyboard,static_cast<std::uint16_t>(b.target.channel)});
            if(b.target.kind==core::TargetKind::MouseButton) safety_->allowed.insert({core::EventKind::MouseButton,static_cast<std::uint16_t>(b.target.channel)});
        }
    }
    Status open() override {std::lock_guard l(safety_->mutex);safety_->deadline=session_deadline(safety_->policy,safety_->now(),duration_);return inner_->open();}
    output::Capabilities capabilities() const override {return inner_->capabilities();}
    Status inspect_targets(const std::vector<core::HidOutputValue>& fields) const override {return inner_->inspect_targets(fields);}
    Status submit_delivery(const output::Delivery& d) override {
        std::lock_guard l(safety_->mutex);
        if(!d.frame.valid || !d.frame.buttons.empty() || !d.frame.axes.empty() || !d.frame.hats.empty()) return Status::Unsupported;
        double amount{};
        for(const auto& e:d.frame.events) {
            if(e.kind==core::EventKind::MouseMotion||e.kind==core::EventKind::MouseWheel) {
                if(e.code || e.pressed || !std::isfinite(e.x) || !std::isfinite(e.y) || std::trunc(e.x)!=e.x || std::trunc(e.y)!=e.y) return Status::Invalid;
                amount+=std::abs(double(e.x))+std::abs(double(e.y));
            } else if(!safety_->allowed.contains({e.kind,e.code}) || e.x || e.y) {
                ++safety_->whitelist_rejections;return Status::Unsupported;
            }
        }
        if(safety_->deadline && safety_->now()>=*safety_->deadline) {safety_->stopped=true;safety_->deadline_expired=true;}
        const bool test_budget=safety_->policy==SessionPolicy::ControlledTest;
        // Controlled-test movement caps must not terminate ordinary FlickStick sessions.
        // The desktop adapter still validates each count against its native integer range.
        if(!safety_->stopped && test_budget && (amount>1000 ||
            safety_->reserved_counts+amount>10000 || d.frame.events.size()>10000-operations_)) {
            ++safety_->limit_hits;safety_->faulted=true;safety_->stopped=true;return Status::Error;
        }
        auto filtered=d;
        if(safety_->stopped) {
            std::erase_if(filtered.frame.events,[&](const auto& e) {
                const bool discard=e.kind==core::EventKind::MouseMotion || e.kind==core::EventKind::MouseWheel || e.pressed;
                if(discard) {d.control.suppress(e);++safety_->suppressed_events;if(e.kind==core::EventKind::MouseMotion && (e.x || e.y)) ++safety_->suppressed_motion_events;}return discard;
            });
        } else if(test_budget) {safety_->reserved_counts+=amount;operations_+=d.frame.events.size();}
        const auto status=inner_->submit_delivery(filtered);
        if(status!=Status::Ok) {safety_->faulted=true;safety_->stopped=true;}
        return status;
    }
    Status drain(std::chrono::milliseconds t) override {return inner_->drain(t);}
    void cancel() noexcept override {safety_->stopped=true;inner_->cancel();}
    void close() noexcept override {safety_->stop();inner_->close();}
};
class ReadOnlyTransport final : public input::DeviceTransport,
    private input::UsbControlIO, private input::UsbBulkIO {
public:

private:
    std::shared_ptr<input::DeviceTransport> inner_;
    const input::ProtocolDriver* lifecycle_policy_{};
    input::TransportCapabilities required_{};
    const input::ProtocolDriver* feedback_driver_{};
    input::Bus bus_{};
    bool native_feedback_{};
    std::array<bool,256> claimed_{};
public:
    explicit ReadOnlyTransport(std::shared_ptr<input::DeviceTransport> t,
        const input::ProtocolDriver* policy=nullptr,input::TransportCapabilities required=0,
        const input::ProtocolDriver* feedback=nullptr,input::Bus bus={},bool native_feedback=false)
        :inner_(std::move(t)),lifecycle_policy_(policy),required_(required),feedback_driver_(feedback),bus_(bus),native_feedback_(native_feedback) {}
    bool open(const input::PlatformDeviceLocator& l) override {return inner_->open(l);}
    void close() noexcept override {
        for(std::size_t i=0;i<claimed_.size();++i) if(claimed_[i]) release_interface(static_cast<std::uint8_t>(i));
        inner_->close();
    }
    input::TransportCapabilities available_capabilities() const noexcept override {
        auto permitted=input::capability(input::TransportCapability::HidIo) |
            input::capability(input::TransportCapability::NativeState);
        if(lifecycle_policy_) permitted|=input::capability(input::TransportCapability::UsbControlIo) |
            input::capability(input::TransportCapability::UsbBulkIo);
        const auto available=inner_->available_capabilities() & permitted;
        // The App selected a specific lifecycle policy. Do not silently use a
        // lower-priority raw parser when its required setup path is unavailable.
        return (required_ & ~available) ? 0:available;
    }
    input::UsbControlIO* usb_control_io() noexcept override {
        return lifecycle_policy_ && inner_->usb_control_io() ? this : nullptr;
    }
    input::UsbBulkIO* usb_bulk_io() noexcept override {
        return lifecycle_policy_ && inner_->usb_bulk_io() ? this : nullptr;
    }
    bool claim_interface(std::uint8_t number) override {
        auto* io=inner_->usb_control_io();
        if(!io || !lifecycle_policy_ || !lifecycle_policy_->permits_input_usb_interface(number)) return false;
        if(claimed_[number]) return false;
        return claimed_[number]=io->claim_interface(number);
    }
    void release_interface(std::uint8_t number) noexcept override {
        if(!claimed_[number])return;
        claimed_[number]=false;
        if(auto* io=inner_->usb_control_io())io->release_interface(number);
    }
    int control_transfer(std::uint8_t,std::uint8_t,std::uint16_t,std::uint16_t,
        std::span<std::uint8_t>,std::uint32_t) override { return -1; }
    std::vector<input::UsbEndpointInfo> bulk_endpoints() const override {
        auto* io=inner_->usb_control_io();
        if(!io || !lifecycle_policy_)return {};
        auto endpoints=io->bulk_endpoints();
        std::erase_if(endpoints,[&](const auto& e){return !lifecycle_policy_->permits_input_usb_interface(e.interface_number);});
        return endpoints;
    }
    int transfer(std::uint8_t address,std::span<std::uint8_t> bytes,std::uint32_t timeout) override {
        auto* io=inner_->usb_bulk_io();
        if(!io || !lifecycle_policy_)return -1;
        const auto endpoints=bulk_endpoints();
        const auto it=std::find_if(endpoints.begin(),endpoints.end(),[&](const auto& e){return e.address==address;});
        if(it==endpoints.end() || !claimed_[it->interface_number] ||
           !lifecycle_policy_->permits_input_usb_bulk(*it,bytes,timeout))return -1;
        return io->transfer(address,bytes,timeout);
    }
    int get_feature(std::span<std::uint8_t> b) override {return inner_->get_feature(b);}
    int send_feature(std::span<const std::uint8_t>) override {return -1;}
    int write(std::span<const std::uint8_t> b) override {
        if(feedback_driver_ && feedback_driver_->permits_feedback_write(bus_,b))return inner_->write(b);
        return lifecycle_policy_ && lifecycle_policy_->permits_input_lifecycle_write(b) ? inner_->write(b) : -1;
    }
    bool set_native_rumble(std::uint8_t low,std::uint8_t high) override {
        return native_feedback_ && inner_->set_native_rumble(low,high);
    }
    bool start_receiving(void* p,Receive cb) override {return inner_->start_receiving(p,cb);}
    void input_ready() noexcept override {inner_->input_ready();}
    void stop_receiving() noexcept override {inner_->stop_receiving();}
    bool arm_report_wait() override {return inner_->arm_report_wait();}
    input::ReportWaitStatus wait_next_report(input::OwnedRawReport& r,std::uint32_t t) override {return inner_->wait_next_report(r,t);}
    void finish_report_wait() noexcept override {inner_->finish_report_wait();}
    void cancel_report_wait() noexcept override {inner_->cancel_report_wait();}
    // USB remains default-deny; only the selected, explicitly authorized
    // protocol's exact setup policy reaches the underlying platform.
};
class MeasuredSession final : public output::SessionAdapter {
    std::shared_ptr<output::SessionAdapter> inner_;
    std::shared_ptr<ValidationObservation> observation_;
public:
    MeasuredSession(std::shared_ptr<output::SessionAdapter> s,std::shared_ptr<ValidationObservation> o):inner_(std::move(s)),observation_(std::move(o)) {}
    Status open() override {return inner_ ? inner_->open() : Status::Ok;}
    output::Capabilities capabilities() const override {return inner_ ? inner_->capabilities() : output::Capabilities{output::all_families,65536,65536,65536};}
    Status inspect_targets(const std::vector<core::HidOutputValue>& fields) const override {return inner_ ? inner_->inspect_targets(fields) : fields.empty()?Status::Ok:Status::Unsupported;}
    Status submit_delivery(const output::Delivery& d) override {
        const auto begin=observation_now();
        Status result=Status::Error;
        try {result=inner_ ? inner_->submit_delivery(d) : Status::Ok;}
        catch(...) {observation_->submitted(d,begin,observation_now(),Status::Error);throw;}
        observation_->submitted(d,begin,observation_now(),result);return result;
    }
    Status drain(std::chrono::milliseconds t) override {return inner_ ? inner_->drain(t) : Status::Ok;}
    void cancel() noexcept override {if(inner_) inner_->cancel();}
    void close() noexcept override {if(inner_) inner_->close();}
};
}
void DesktopSafety::stop() {stopped=true;std::lock_guard l(mutex);}
void DesktopSafety::print(std::ostream& out) const {
    std::lock_guard l(mutex);
    out<<"desktop_limits_per_delivery_l1=";
    if(basic_policy && policy==SessionPolicy::BasicServe)out<<"NATIVE_INT32";
    else out<<(basic_policy ? 1000 : 16);
    out<<" desktop_limits_session_l1=";
    if(policy==SessionPolicy::BasicServe)out<<"NONE desktop_limits_session_events=NONE session_budget_accounting=DISABLED";
    else out<<(basic_policy ? 10000 : 200);
    out
       <<" desktop_limit_hits="<<limit_hits<<" desktop_whitelist_rejections="<<whitelist_rejections
       <<" desktop_suppressed_after_stop_events="<<suppressed_events<<" desktop_reserved_counts="<<reserved_counts
       <<" desktop_stop_gate_closed="<<stopped<<" desktop_deadline_expired="<<deadline_expired
       <<" desktop_faulted="<<faulted
       <<" desktop_suppressed_after_stop_motion_events="<<suppressed_motion_events<<'\n';
}
std::shared_ptr<output::SessionAdapter> make_desktop_guard(std::shared_ptr<output::SessionAdapter> inner,std::shared_ptr<DesktopSafety> safety,std::uint32_t duration) {
    if(!inner || !safety || safety->policy!=SessionPolicy::ControlledTest || !duration || duration>30000) throw std::invalid_argument("invalid desktop safety session");
    return std::make_shared<DesktopBudget>(std::move(inner),std::move(safety),duration);
}
std::shared_ptr<output::SessionAdapter> make_basic_desktop_guard(std::shared_ptr<output::SessionAdapter> inner,
    std::shared_ptr<DesktopSafety> safety,const core::BasicProfile& profile,std::uint32_t duration) {
    if(!inner || !safety)throw std::invalid_argument("missing Basic session dependencies");
    (void)session_deadline(safety->policy,safety->now(),duration);
    return std::make_shared<BasicDesktopGate>(std::move(inner),std::move(safety),profile,duration);
}
ValidationObservation::ValidationObservation() {
    for(auto& s:series_) s.values.reserve(limit);
    for(auto& s:source_arrivals_)s.intervals.values.reserve(limit);
}
void ValidationObservation::Series::add(std::uint64_t v) noexcept {
    ++count;maximum=std::max(maximum,v);
    if(values.size()<limit)values.push_back(v);
    else values[(count-1)%limit]=v;
}
void ValidationObservation::raw(input::RawReport r) noexcept {
    std::lock_guard l(mutex_);
    if(raw_) {
        if(r.sequence!=sequence_+1) ++gaps_;
        if(r.arrival_timestamp_ns<=last_) ++anomalies_;
        else series_[0].add(r.arrival_timestamp_ns-last_);
    } else {first_=r.arrival_timestamp_ns;min_length_=r.bytes.size();}
    ++raw_;last_=r.arrival_timestamp_ns;sequence_=r.sequence;
    min_length_=std::min(min_length_,r.bytes.size());max_length_=std::max(max_length_,r.bytes.size());
}
void ValidationObservation::source_arrival(std::uint64_t instance,input::RawReport r) noexcept {
    std::lock_guard l(mutex_);
    auto source=std::find_if(source_arrivals_.begin(),source_arrivals_.end(),[&](const auto& s){return s.reports && s.instance==instance;});
    if(source==source_arrivals_.end())source=std::find_if(source_arrivals_.begin(),source_arrivals_.end(),[](const auto& s){return !s.reports;});
    if(source==source_arrivals_.end()){++untracked_sources_;return;}
    if(source->reports) {
        if(r.arrival_timestamp_ns>source->last)source->intervals.add(r.arrival_timestamp_ns-source->last);
        else ++source->nonmonotonic;
    } else {source->instance=instance;source->first=r.arrival_timestamp_ns;}
    ++source->reports;source->last=r.arrival_timestamp_ns;
}
void ValidationObservation::raw_bytes(std::uint64_t instance,input::RawReport r) noexcept {
    std::lock_guard l(mutex_);
    if(raw_capture_dir_.empty() || hid_capture_closed_)return;
    if(raw_capture_.size()>=32768){++raw_capture_dropped_;return;}
    try {raw_capture_.push_back({instance,r.sequence,r.arrival_timestamp_ns,
        std::vector<std::uint8_t>(r.bytes.begin(),r.bytes.end())});}
    catch(...){++raw_capture_dropped_;}
}
void ValidationObservation::input_duration(std::uint64_t n) noexcept {std::lock_guard l(mutex_);series_[1].add(n);}
void ValidationObservation::enable_trace(const std::filesystem::path& path,std::string stage,InputTrace::Kind kind) {
    std::lock_guard l(mutex_);
    if(input_trace_)throw std::logic_error("trace already enabled");
    hid_capture_dir_=path;
    hid_capture_dir_+=".standard-hid";
    raw_capture_dir_=path;
    raw_capture_dir_+=".raw-input";
    if(std::filesystem::exists(hid_capture_dir_))throw std::invalid_argument("standard HID capture already exists");
    if(std::filesystem::exists(raw_capture_dir_))throw std::invalid_argument("raw input capture already exists");
    std::filesystem::create_directory(hid_capture_dir_);
    std::filesystem::create_directory(raw_capture_dir_);
    input_trace_=std::make_unique<InputTrace>(path,std::move(stage),kind);
}
void ValidationObservation::standard_hid(std::uint64_t instance,const input::StandardHidInput& item) noexcept {
    std::lock_guard l(mutex_);
    if(hid_capture_dir_.empty() || hid_capture_closed_)return;
    if(hid_capture_.size()>=32768){++hid_capture_dropped_;return;}
    try {hid_capture_.push_back({instance,item.sequence,item.identity.vendor_id,item.identity.product_id,
        item.identity.bus,item.report_descriptor,item.input_report});}
    catch(...){++hid_capture_dropped_;}
}
bool ValidationObservation::set_trace_stage(std::string stage,InputTrace::Kind kind) {
    std::lock_guard l(mutex_);
    return input_trace_ && input_trace_->set_stage(std::move(stage),kind);
}
InputTrace::Statistics ValidationObservation::close_trace() noexcept {
    std::lock_guard l(mutex_);
    if(!hid_capture_dir_.empty() && !hid_capture_closed_) {
        hid_capture_closed_=true;
        try {
            std::ofstream index(hid_capture_dir_/"index.csv",std::ios::binary);
            index<<"instance,ordinal,sequence,vid,pid,bus,report_bytes\n";
            for(std::size_t i=0;i<hid_capture_.size();++i) {
                const auto& item=hid_capture_[i];
                const auto stem=std::to_string(item.instance);
                const auto descriptor=hid_capture_dir_/(stem+".descriptor");
                if(!std::filesystem::exists(descriptor)) {
                    std::ofstream out(descriptor,std::ios::binary);
                    if(!item.descriptor)throw std::runtime_error("missing standard HID descriptor");
                    out.write(reinterpret_cast<const char*>(item.descriptor->data()),item.descriptor->size());
                    if(!out)throw std::runtime_error("descriptor write failed");
                } else if(!item.descriptor || std::filesystem::file_size(descriptor)!=item.descriptor->size())
                    throw std::runtime_error("descriptor changed in session");
                const auto filename=stem+"-"+std::to_string(i)+".report";
                std::ofstream out(hid_capture_dir_/filename,std::ios::binary);
                out.write(reinterpret_cast<const char*>(item.report.data()),item.report.size());
                if(!out)throw std::runtime_error("report write failed");
                index<<item.instance<<','<<i<<','<<item.sequence<<','<<item.vid<<','<<item.pid<<','
                     <<unsigned(item.bus)<<','<<item.report.size()<<'\n';
            }
            if(!index)throw std::runtime_error("standard HID index write failed");
            std::ofstream status(hid_capture_dir_/"status.txt",std::ios::binary);
            status<<"recorded="<<hid_capture_.size()<<" dropped="<<hid_capture_dropped_<<'\n'
                  <<"complete="<<(hid_capture_dropped_==0)<<'\n';
            if(!status)throw std::runtime_error("standard HID status write failed");
        } catch(...){hid_capture_write_failed_=true;}
        hid_capture_.clear();
        try {
            std::ofstream index(raw_capture_dir_/"index.csv",std::ios::binary);
            index<<"instance,ordinal,sequence,arrival_ns,report_bytes\n";
            for(std::size_t i=0;i<raw_capture_.size();++i) {
                const auto& item=raw_capture_[i];
                std::ofstream out(raw_capture_dir_/(std::to_string(item.instance)+"-"+
                    std::to_string(i)+".report"),std::ios::binary);
                out.write(reinterpret_cast<const char*>(item.report.data()),item.report.size());
                if(!out)throw std::runtime_error("raw report write failed");
                index<<item.instance<<','<<i<<','<<item.sequence<<','<<item.arrival_ns
                     <<','<<item.report.size()<<'\n';
            }
            if(!index)throw std::runtime_error("raw report index write failed");
            std::ofstream status(raw_capture_dir_/"status.txt",std::ios::binary);
            status<<"recorded="<<raw_capture_.size()<<" dropped="<<raw_capture_dropped_<<'\n'
                  <<"complete="<<(raw_capture_dropped_==0)<<'\n';
            if(!status)throw std::runtime_error("raw report status write failed");
        } catch(...){hid_capture_write_failed_=true;}
        raw_capture_.clear();
    }
    return input_trace_ ? input_trace_->close() : InputTrace::Statistics{};
}
void ValidationObservation::native_state(const input::UnifiedPhysicalInputFrame& f) noexcept {
    std::lock_guard l(mutex_);
    if(!native_samples_) native_first_=f.timestamp_ns;
    ++native_samples_;native_last_=f.timestamp_ns;
    if(f.provenance.origin==input::InputOrigin::PolledSnapshot) ++native_polls_;
    else if(f.provenance.origin==input::InputOrigin::NativeUpdate) ++native_updates_;
    if(f.provenance.has_provider_update_id) {
        if(native_counter_known_ && f.provenance.provider_update_id!=native_counter_) ++native_counter_changes_;
        native_counter_=f.provenance.provider_update_id;native_counter_known_=true;
    }
}
void ValidationObservation::Range::add(double v) noexcept {
    if(!seen){seen=true;low=high=v;}else{low=std::min(low,v);high=std::max(high,v);}last=v;
}
void ValidationObservation::unified(const input::UnifiedPhysicalInputFrame& f) noexcept {
    std::lock_guard l(mutex_);++frames_;imu_+=f.sensor_samples.size();
    if(input_trace_)input_trace_->record(f);
    if(f.hid_description){
        ui_input_description_=f.hid_description;
        ++hid_frames_;hid_origin_=f.hid_description->origin;
        hid_declared_fields_=f.hid_description->fields.size();
        hid_sensor_time_values_+=f.hid_sensor_sample_times.size();
        for(const auto& value:f.hid_report_fields){
            if(value.field_index>=f.hid_description->fields.size()){
                ++hid_sensor_invalid_index_;continue;
            }
            const auto& field=f.hid_description->fields[value.field_index];
            if(field.usage_page!=0x20)continue;
            const bool gyro=field.usage>=0x457 && field.usage<=0x459;
            const bool accel=field.usage>=0x453 && field.usage<=0x455;
            if(!gyro&&!accel)continue;
            const auto axis=std::size_t(field.usage-(gyro?0x457:0x453));
            if(!value.valid){++hid_sensor_null_;continue;}
            ++hid_sensor_values_;
            (gyro?hid_gyro_logical_:hid_accel_logical_)[axis].add(double(value.logical_value));
            hid_sensor_unit_[gyro?0:1]=field.unit;
            hid_sensor_exponent_[gyro?0:1]=field.unit_exponent;
        }
    }
    capabilities_=f.capabilities;
    if(f.capabilities.gyro && f.sensor_samples.empty()) ++missing_sensor_batches_;
    if(!f.valid)return;
    ui_sequence_=f.sequence;ui_timestamp_=f.timestamp_ns;
    for(std::size_t i=0;i<std::min(f.hats.size(),ui_hats_.size());++i)ui_hats_[i]=f.hats[i];
    auto digital=[](Digital& s,bool held){if(held&&!s.held)++s.down;if(!held&&s.held)++s.up;s.seen=true;s.held=held;if(held)++s.active;};
    auto range=[&](Range& r,double v){if(std::isfinite(v))r.add(v);else ++input_nonfinite_;};
    observed_buttons_=std::max(observed_buttons_,std::min(f.buttons.size(),input_buttons_.size()));
    observed_axes_=std::max(observed_axes_,std::min(f.axes.size(),input_axes_.size()));
    observed_hats_=std::max(observed_hats_,std::min(f.hats.size(),input_hats_.size()));
    observed_touch_=std::max(observed_touch_,std::min(f.touch.size(),input_touch_.size()));
    if(f.buttons.size()>input_buttons_.size()||f.axes.size()>input_axes_.size()||f.hats.size()>input_hats_.size()||f.touch.size()>input_touch_.size())++input_summary_truncated_;
    for(std::size_t i=0;i<std::min(f.buttons.size(),input_buttons_.size());++i)digital(input_buttons_[i],f.buttons[i]);
    for(std::size_t i=0;i<std::min(f.axes.size(),input_axes_.size());++i)range(input_axes_[i],f.axes[i]);
    for(std::size_t i=0;i<std::min(f.hats.size(),input_hats_.size());++i)if(f.hats[i]<=15)input_hats_[i]|=std::uint16_t(1u<<f.hats[i]);
    for(std::size_t i=0;i<std::min(f.touch.size(),input_touch_.size());++i){
        const auto& t=f.touch[i];auto& s=input_touch_[i];digital(s.state,t.active);
        if(t.active){range(s.x,t.x);range(s.y,t.y);range(s.pressure,t.pressure);}
        if(t.has_contact_id){if(!s.id_seen){s.id_seen=true;s.first_id=t.contact_id;}else if(s.last_id!=t.contact_id)++s.id_changes;s.last_id=t.contact_id;}
    }
    if(!f.sensor_samples.empty()){
        if(!sensor_batches_)batch_min_=f.sensor_samples.size();else batch_min_=std::min<std::uint64_t>(batch_min_,f.sensor_samples.size());
        batch_max_=std::max<std::uint64_t>(batch_max_,f.sensor_samples.size());++sensor_batches_;
        for(const auto& s:f.sensor_samples){
            if(std::size_t(s.timing)<sample_timing_.size())++sample_timing_[std::size_t(s.timing)];
            if(s.source_report_sequence!=f.sequence||s.source_arrival_timestamp_ns!=f.timestamp_ns)++sample_provenance_mismatch_;
            const auto prior=sample_timing_[0]+sample_timing_[1]+sample_timing_[2];
            if(prior==1)sample_first_=s.timestamp_ns;
            const auto same_source=[&](const input::DeviceIdentity& a){
                const auto& b=s.source_identity;
                return a.vendor_id==b.vendor_id && a.product_id==b.product_id && a.version==b.version &&
                    a.usage_page==b.usage_page && a.usage==b.usage &&
                    a.interface_number==b.interface_number && a.bus==b.bus;
            };
            auto it=std::find_if(sample_clocks_.begin(),sample_clocks_.end(),
                                 [&](const SampleClock& c){return c.seen&&same_source(c.source);});
            if(it==sample_clocks_.end()){
                it=std::find_if(sample_clocks_.begin(),sample_clocks_.end(),
                                [](const SampleClock& c){return !c.seen;});
                if(it==sample_clocks_.end())++sample_clock_untracked_;
                else {*it={s.source_identity,s.timestamp_ns,true};}
            } else {
                if(s.timestamp_ns<it->last)++sample_backwards_;
                else if(s.timestamp_ns==it->last)++sample_duplicate_;
                else{const auto dt=s.timestamp_ns-it->last;if(!sample_dt_min_||dt<sample_dt_min_)sample_dt_min_=dt;sample_dt_max_=std::max(sample_dt_max_,dt);}
                it->last=s.timestamp_ns;
            }
            sample_last_=s.timestamp_ns;
            // Consume every native measurement, never the UI polling interval.
            if(!multi_source_ && f.capabilities.gyro && f.capabilities.accel){
                using namespace core::quaternion_motion;
                const Vec3 g{s.gyro[0],s.gyro[1],s.gyro[2]},a{s.accel[0],s.accel[1],s.accel[2]};
                if(!ui_accel_rejected_){
                    try{ui_gravity_evidence_.observe(g,a,s.measurement_time?s.measurement_time->timestamp_ns:s.timestamp_ns,
                        s.measurement_time?s.measurement_time->segment:0,250000000);}
                    catch(const std::invalid_argument&){ui_accel_rejected_=true;}
                }
                if(ui_accel_rejected_ || !s.measurement_time || !finite(g) || !finite(a) || norm(a)<1e-6){
                    ui_attitude_.reset();ui_attitude_valid_=false;ui_attitude_time_=0;
                }else{
                    const auto t=s.measurement_time->timestamp_ns,segment=s.measurement_time->segment;
                    const bool reset=!ui_attitude_valid_ || segment!=ui_attitude_segment_ || s.timing!=ui_attitude_timing_ || t<ui_attitude_time_ || t-ui_attitude_time_>250000000;
                    try{
                        if(reset){ui_attitude_.reset();ui_attitude_.initialize(a);}
                        else if(t>ui_attitude_time_)ui_attitude_.update(g,a,double(t-ui_attitude_time_)*1e-9,2.0);
                        ui_attitude_valid_=true;ui_attitude_time_=t;ui_attitude_segment_=segment;ui_attitude_timing_=s.timing;
                    }catch(...){ui_attitude_.reset();ui_attitude_valid_=false;ui_attitude_time_=0;}
                }
            }

            for(unsigned i=0;i<3;++i){if(f.capabilities.gyro)range(input_gyro_[i],s.gyro[i]);if(f.capabilities.accel)range(input_accel_[i],s.accel[i]);}
        }
    }
    battery_power_mask_|=1u<<unsigned(f.battery.power);
    if(f.battery.valid){++battery_valid_frames_;range(input_battery_,f.battery.level);}
}

std::optional<ValidationObservation::UiSnapshot> ValidationObservation::ui_snapshot() const noexcept {
    std::unique_lock lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock()||!ui_timestamp_||multi_source_)return std::nullopt;
    UiSnapshot s;s.output=ui_output_;s.sequence=ui_sequence_;s.timestamp_ns=ui_timestamp_;s.instance=ui_instance_;
    s.input_description=ui_input_description_;
    s.button_count=observed_buttons_;s.axis_count=observed_axes_;s.hat_count=observed_hats_;s.touch_count=observed_touch_;
    for(std::size_t i=0;i<s.button_count;++i){s.buttons[i]=input_buttons_[i].held;s.presses[i]=input_buttons_[i].down;}
    for(std::size_t i=0;i<s.axis_count;++i)s.axes[i]=input_axes_[i].last;
    s.hats=ui_hats_;s.accel_rejected=ui_accel_rejected_;
    if(capabilities_){s.gyro_supported=capabilities_->gyro;s.accel_supported=capabilities_->accel;}
    const auto q=ui_attitude_.value();s.orientation={q.w,q.x,q.y,q.z};s.orientation_valid=ui_attitude_valid_;
    for(unsigned i=0;i<3;++i){s.gyro[i]=input_gyro_[i].last;s.accel[i]=input_accel_[i].last;}
    for(std::size_t i=0;i<s.touch_count;++i)s.touches[i]={input_touch_[i].state.held,input_touch_[i].x.last,input_touch_[i].y.last};
    return s;
}

bool ValidationObservation::accept_frame(const input::UnifiedPhysicalInputFrame& f) noexcept {
    std::lock_guard l(mutex_);
    return (!require_sensor_batch_ || (f.capabilities.gyro && !f.sensor_samples.empty())) &&
        (multi_source_ || (f.capabilities.button_count>=required_.button_count &&
         f.capabilities.axis_count>=required_.axis_count && f.capabilities.hat_count>=required_.hat_count));
}
bool ValidationObservation::accept_frame(std::uint64_t instance,const input::UnifiedPhysicalInputFrame& f) noexcept {
    std::lock_guard lock(mutex_);
    if(ui_instance_!=instance){ui_gravity_evidence_={};ui_accel_rejected_=false;ui_attitude_.reset();ui_attitude_valid_=false;ui_attitude_time_=0;}
    ui_instance_=instance;
    if(!multi_source_)
        return (!require_sensor_batch_ || (f.capabilities.gyro && !f.sensor_samples.empty())) &&
            f.capabilities.button_count>=required_.button_count &&
            f.capabilities.axis_count>=required_.axis_count && f.capabilities.hat_count>=required_.hat_count;
    if(require_sensor_batch_ && (!f.capabilities.gyro || f.sensor_samples.empty()))return false;
    const auto it=required_by_instance_.find(instance);
    if(it==required_by_instance_.end())return true;
    return f.capabilities.button_count>=it->second.button_count &&
           f.capabilities.axis_count>=it->second.axis_count &&
           f.capabilities.hat_count>=it->second.hat_count;
}
void ValidationObservation::require_controls(const core::BasicProfile& p) {
    input::DeviceCapabilities r;
    std::map<std::uint64_t,input::DeviceCapabilities> by_instance;
    const auto add=[&](const core::SourceReference& s){
        auto* caps=s.instance?&by_instance[*s.instance]:&r;
        auto* count=s.kind==core::SourceKind::Button?&caps->button_count:
            s.kind==core::SourceKind::Axis?&caps->axis_count:
            s.kind==core::SourceKind::Hat?&caps->hat_count:nullptr;
        if(count && !s.hid)*count=std::max(*count,s.channel+1);
    };
    for(const auto& b:p.bindings){add(b.source);for(auto c:b.condition.chord_buttons){
        auto* caps=b.source.instance?&by_instance[*b.source.instance]:&r;
        caps->button_count=std::max(caps->button_count,c+1);
    }}
    for(const auto& l:p.layers)add(l.button);
    std::lock_guard lock(mutex_);required_=r;required_by_instance_=std::move(by_instance);
}
std::optional<input::DeviceCapabilities> ValidationObservation::capabilities() const {std::lock_guard l(mutex_);return capabilities_;}
void ValidationObservation::core_duration(std::uint64_t wait,std::uint64_t work) noexcept {
    const auto now=observation_now();std::lock_guard l(mutex_);
    series_[2].add(wait);series_[3].add(work);
    if(!core_first_complete_)core_first_complete_=now;
    core_last_complete_=now;
}
void ValidationObservation::output_attempt(std::uint64_t seq) noexcept {std::lock_guard l(mutex_);pending_[seq%pending_.size()]={seq,observation_now(),true};}
void ValidationObservation::record_buttons(const core::UnifiedOutputFrame& frame,unsigned stage,std::uint64_t begin,std::uint64_t end) noexcept {
    for(const auto& field:frame.hid_fields) {
        if(field.kind!=core::HidOutputKind::Button)continue;
        auto& watches=button_watches_[stage];
        auto it=std::find_if(watches.begin(),watches.end(),[&](const auto& w){return w.used&&w.target==field.target;});
        if(it==watches.end()) {
            it=std::find_if(watches.begin(),watches.end(),[](const auto& w){return !w.used;});
            if(it==watches.end()){++button_transition_dropped_;continue;}
            try{it->target=field.target;}catch(...){++button_transition_dropped_;continue;}
            it->used=true;
        }
        const bool down=field.value!=0;if(it->down==down)continue;it->down=down;
        if(button_transition_count_==button_transitions_.size()){++button_transition_dropped_;continue;}
        auto& row=button_transitions_[button_transition_count_++];
        row.sequence=frame.sequence;row.source_time=frame.source_timestamp_ns;row.begin=begin;row.end=end;
        row.page=field.target.field.usage_page;row.usage=field.target.field.usage;row.slot=field.target.slot;row.stage=stage;row.down=down;
    }
}
void ValidationObservation::output_motion(const core::UnifiedOutputFrame& frame,bool admitted) noexcept {
    if(!admitted && quaternion_trace_)for(const auto& sample:frame.quaternion_motion_samples) {
        auto diagnostic=sample;
        if(frame.quaternion_motion_samples.size()==1) {
            diagnostic.diagnostic_frame_output=true;
            for(const auto& event:frame.events)if(event.kind==core::EventKind::MouseMotion) {
                diagnostic.diagnostic_frame_mouse_x+=event.x;
                diagnostic.diagnostic_frame_mouse_y+=event.y;
            }
            for(const auto& field:frame.hid_fields)
                if(field.kind==core::HidOutputKind::Axis && field.target.slot==0 &&
                   field.target.field.usage_page==1) {
                    if(field.target.field.usage==0x33)diagnostic.diagnostic_frame_stick_x=field.value;
                    if(field.target.field.usage==0x34)diagnostic.diagnostic_frame_stick_y=field.value;
                }
        }
        quaternion_trace_->record(diagnostic);
    }
    std::lock_guard l(mutex_);auto& stats=admitted ? admitted_motion_ : generated_motion_;
    const auto now=observation_now();record_buttons(frame,admitted?1:0,now,now);
    for(const auto& e:frame.events) if(e.kind==core::EventKind::MouseMotion && (e.x || e.y)) {
        ++stats.nonzero_events;stats.net_x+=e.x;stats.net_y+=e.y;
        stats.absolute_x+=std::abs(double(e.x));stats.absolute_y+=std::abs(double(e.y));
    }
}
void ValidationObservation::enable_quaternion_trace(const std::filesystem::path& path,bool anomaly_only) {
    quaternion_trace_=std::make_unique<QuaternionDiagnosticTrace>(path,anomaly_only);
}
QuaternionDiagnosticTrace::Statistics ValidationObservation::close_quaternion_trace() noexcept {
    if(!quaternion_trace_)return {};
    return quaternion_trace_->close();
}
void ValidationObservation::terminal() noexcept {std::lock_guard l(mutex_);stopped_=true;}
bool ValidationObservation::stopped() const {std::lock_guard l(mutex_);return stopped_;}
std::uint64_t ValidationObservation::samples() const {std::lock_guard l(mutex_);return imu_;}
std::pair<double,double> ValidationObservation::motion() const {std::lock_guard l(mutex_);return {motion_x_,motion_y_};}
MotionStatistics ValidationObservation::motion_statistics() const {std::lock_guard l(mutex_);return motion_stats_;}
void ValidationObservation::submitted(const output::Delivery& d,std::uint64_t begin,std::uint64_t end,Status s) noexcept {
    std::lock_guard l(mutex_);++submits_;series_[5].add(end-begin);
    if(s==Status::Ok){
        record_buttons(d.frame,2,begin,end);
        ui_output_.valid=true;
        // Routes submit independently: desktop-only delivery must not erase
        // the latest gamepad state (and separate HID slots must coexist).
        for(const auto& v:d.frame.hid_fields){
            if(v.kind==core::HidOutputKind::Sensor||v.kind==core::HidOutputKind::RelativeAxis)continue;
            const auto& f=v.target.field;
            const std::array<std::int32_t,6> field={f.usage_page,f.usage,f.report_id,f.occurrence,v.target.slot,v.value};
            std::size_t i=0;
            while(i<ui_output_.count&&!std::equal(field.begin(),field.begin()+5,ui_output_.fields[i].begin()))++i;
            if(i==ui_output_.fields.size())continue;
            ui_output_.fields[i]=field;
            if(i==ui_output_.count)++ui_output_.count;
        }
        for(const auto& e:d.frame.events){
            if(e.kind==core::EventKind::Keyboard&&e.code<ui_output_.keys.size())ui_output_.keys[e.code]=e.pressed;
            if(e.kind==core::EventKind::MouseButton&&e.code<ui_output_.mouse.size())ui_output_.mouse[e.code]=e.pressed;
            if(e.kind==core::EventKind::MouseMotion){ui_output_.mouse_x+=e.x;ui_output_.mouse_y+=e.y;}
        }
    }
    if(!submit_first_complete_)submit_first_complete_=end;
    submit_last_complete_=end;
    if(d.admitted_ns && d.dequeued_ns>=d.admitted_ns)series_[6].add(d.dequeued_ns-d.admitted_ns);
    if(d.source_observed_ns && end>=d.source_observed_ns)series_[7].add(end-d.source_observed_ns);
    if(s==Status::Ok) for(const auto& e:d.frame.events) {
        if(e.kind==core::EventKind::Keyboard) {if(e.pressed) ++keyboard_down_;else ++keyboard_up_;}
        if(e.kind==core::EventKind::MouseButton) {if(e.pressed) ++mouse_down_;else ++mouse_up_;}
    }
    if(s==Status::Ok) for(const auto& e:d.frame.events) if(e.kind==core::EventKind::MouseMotion||e.kind==core::EventKind::MouseWheel) {
        motion_x_+=e.x;motion_y_+=e.y;
        motion_stats_.net_x+=e.x;motion_stats_.net_y+=e.y;
        motion_stats_.absolute_x+=std::abs(double(e.x));motion_stats_.absolute_y+=std::abs(double(e.y));
        if(e.x!=0 || e.y!=0) ++motion_stats_.nonzero_events;
        if(e.x>0) ++motion_stats_.positive_x_events;
        if(e.x<0) ++motion_stats_.negative_x_events;
        if(e.y>0) ++motion_stats_.positive_y_events;
        if(e.y<0) ++motion_stats_.negative_y_events;
    }
    auto& p=pending_[d.frame.sequence%pending_.size()];
    if(p.valid && p.sequence==d.frame.sequence && begin>=p.time) {series_[4].add(begin-p.time);p.valid=false;} else ++unmeasured_;
    if(s!=Status::Ok) stopped_=true;
}
void ValidationObservation::print(std::ostream& out) const {
    std::lock_guard l(mutex_);
    out<<"button_trace clock=std_steady_clock_ns stage0=core_generated stage1=queue_admitted stage2=backend_return_ok consumer_observed=0 dropped="<<button_transition_dropped_<<'\n';
    for(std::size_t i=0;i<button_transition_count_;++i){const auto& r=button_transitions_[i];
        out<<"button_transition stage="<<r.stage<<" sequence="<<r.sequence<<" source_ns="<<r.source_time<<" begin_ns="<<r.begin<<" end_ns="<<r.end<<" slot="<<r.slot<<" page="<<r.page<<" usage="<<r.usage<<" down="<<r.down<<'\n';}
    out<<"input_summary=CANONICAL_BEFORE_CORE last_state_not_output_ownership=1 truncated_frames="<<input_summary_truncated_<<" nonfinite_values="<<input_nonfinite_<<'\n';
    out<<"input_hid frames="<<hid_frames_<<" declared_fields="<<hid_declared_fields_
       <<" origin="<<static_cast<unsigned>(hid_origin_)
       <<" sensor_values="<<hid_sensor_values_<<" sensor_null="<<hid_sensor_null_
       <<" invalid_field_indices="<<hid_sensor_invalid_index_
       <<" sensor_time_records="<<hid_sensor_time_values_<<'\n';
    for(unsigned kind=0;kind<2;++kind)out<<"input_hid_sensor_units kind="<<(kind?"accel":"gyro")
       <<" unit_known="<<hid_sensor_unit_[kind].has_value()
       <<" unit="<<hid_sensor_unit_[kind].value_or(0)
       <<" exponent_known="<<hid_sensor_exponent_[kind].has_value()
       <<" exponent="<<int(hid_sensor_exponent_[kind].value_or(0))<<'\n';
    if(capabilities_)out<<"input_capabilities buttons="<<capabilities_->button_count<<" axes="<<capabilities_->axis_count<<" hats="<<capabilities_->hat_count<<" gyro="<<capabilities_->gyro<<" accel="<<capabilities_->accel<<" touch_contacts="<<capabilities_->touch_contacts<<" battery="<<capabilities_->battery<<'\n';
    auto print_range=[&](const char* kind,std::size_t i,const Range& r){out<<kind<<" channel="<<i<<" observed="<<r.seen<<" min="<<r.low<<" max="<<r.high<<" last="<<r.last<<'\n';};
    for(unsigned i=0;i<3;++i){print_range("input_hid_gyro_logical",i,hid_gyro_logical_[i]);print_range("input_hid_accel_logical",i,hid_accel_logical_[i]);}
    for(std::size_t i=0;i<observed_buttons_;++i){const auto& b=input_buttons_[i];out<<"input_button channel="<<i<<" down="<<b.down<<" up="<<b.up<<" active_frames="<<b.active<<" last_held="<<b.held<<'\n';}
    for(std::size_t i=0;i<observed_axes_;++i)print_range("input_axis",i,input_axes_[i]);
    for(std::size_t i=0;i<observed_hats_;++i)out<<"input_hat channel="<<i<<" observed_value_bitset="<<input_hats_[i]<<'\n';
    for(unsigned i=0;i<3;++i){print_range("input_gyro_rad_s",i,input_gyro_[i]);print_range("input_accel_m_s2",i,input_accel_[i]);}
    out<<"input_sensor batches="<<sensor_batches_<<" batch_min="<<batch_min_<<" batch_max="<<batch_max_<<" timestamp_first_ns="<<sample_first_<<" timestamp_last_ns="<<sample_last_<<" duplicate_timestamps="<<sample_duplicate_<<" backwards_timestamps="<<sample_backwards_<<" dt_min_ns="<<sample_dt_min_<<" dt_max_ns="<<sample_dt_max_<<" clock_scope=physical_source clock_untracked="<<sample_clock_untracked_<<" timing_unspecified="<<sample_timing_[0]<<" timing_device_anchored="<<sample_timing_[1]<<" timing_arrival_estimated="<<sample_timing_[2]<<" provenance_mismatch="<<sample_provenance_mismatch_<<'\n';
    for(std::size_t i=0;i<observed_touch_;++i){const auto& t=input_touch_[i];out<<"input_touch slot="<<i<<" contacts="<<t.state.down<<" releases="<<t.state.up<<" active_frames="<<t.state.active<<" last_active="<<t.state.held<<" native_id_known="<<t.id_seen<<" first_id="<<t.first_id<<" last_id="<<t.last_id<<" id_changes="<<t.id_changes<<'\n';print_range("input_touch_x",i,t.x);print_range("input_touch_y",i,t.y);print_range("input_touch_pressure",i,t.pressure);}
    out<<"input_battery valid_frames="<<battery_valid_frames_<<" power_state_bitset="<<battery_power_mask_<<" level_min="<<input_battery_.low<<" level_max="<<input_battery_.high<<'\n';
    if(required_.button_count || required_.axis_count || required_.hat_count) {
        out<<"profile_required_buttons="<<required_.button_count<<" profile_required_axes="<<required_.axis_count<<" profile_required_hats="<<required_.hat_count;
        if(capabilities_)out<<" device_buttons="<<capabilities_->button_count<<" device_axes="<<capabilities_->axis_count<<" device_hats="<<capabilities_->hat_count;
        out<<" capability_validation=BEFORE_CORE_PROCESS\n";
    }
    out<<"raw_reports="<<raw_<<" unified_frames="<<frames_<<" imu_samples="<<imu_
       <<" sequence_discontinuities="<<gaps_<<" timestamp_anomalies="<<anomalies_
       <<" report_length_min="<<min_length_<<" report_length_max="<<max_length_
       <<" backend_submits="<<submits_<<" output_wait_unmeasured="<<unmeasured_
       <<" gyro_snapshot_without_batch="<<missing_sensor_batches_<<'\n';
    out<<"native_input_samples="<<native_samples_<<" native_poll_snapshots="<<native_polls_
       <<" native_update_readings="<<native_updates_<<" native_observed_update_id_changes="<<native_counter_changes_
       <<" native_sample_window_ns="<<(native_last_>=native_first_ ? native_last_-native_first_:0)
       <<" native_hardware_report_rate=UNKNOWN\n";
    if(native_samples_>1 && native_last_>native_first_) {
        const auto seconds=double(native_last_-native_first_)*1e-9;
        out<<"native_input_samples_per_second="<<(native_samples_-1)/seconds
           <<" native_observed_update_id_changes_per_second="<<native_counter_changes_/seconds
           <<" native_rate_basis=source_sampling_window update_rate_basis=visible_counter_changes_not_hardware\n";
    }
    out<<"accepted_mouse_motion_x="<<motion_x_<<" accepted_mouse_motion_y="<<motion_y_<<'\n';
    out<<"accepted_keyboard_down="<<keyboard_down_<<" accepted_keyboard_up="<<keyboard_up_
       <<" accepted_mouse_down="<<mouse_down_<<" accepted_mouse_up="<<mouse_up_<<" whole_delivery_success_only=1\n";
    for(const auto& entry:{std::pair{"core_generated_motion",&generated_motion_},std::pair{"runtime_admitted_motion",&admitted_motion_}}) {
        const auto& s=*entry.second;out<<entry.first<<" events="<<s.nonzero_events<<" net_x="<<s.net_x<<" net_y="<<s.net_y
            <<" abs_x="<<s.absolute_x<<" abs_y="<<s.absolute_y<<'\n';
    }
    out<<"accepted_mouse_motion_abs_x="<<motion_stats_.absolute_x<<" accepted_mouse_motion_abs_y="<<motion_stats_.absolute_y
       <<" accepted_mouse_motion_nonzero_events="<<motion_stats_.nonzero_events
       <<" accepted_mouse_motion_positive_x_events="<<motion_stats_.positive_x_events
       <<" accepted_mouse_motion_negative_x_events="<<motion_stats_.negative_x_events
       <<" accepted_mouse_motion_positive_y_events="<<motion_stats_.positive_y_events
       <<" accepted_mouse_motion_negative_y_events="<<motion_stats_.negative_y_events<<'\n';
    if(raw_>1 && last_>first_) out<<"arrival_window_reports_per_second="<<(raw_-1)*1e9/(last_-first_)<<'\n';
    out<<"processing_rates core_processed="<<series_[3].count<<" backend_submit_calls="<<submits_
       <<" core_completed_per_second="<<(series_[3].count>1 && core_last_complete_>core_first_complete_
            ? (series_[3].count-1)*1e9/double(core_last_complete_-core_first_complete_) : 0.)
       <<" backend_completed_per_second="<<(submits_>1 && submit_last_complete_>submit_first_complete_
            ? (submits_-1)*1e9/double(submit_last_complete_-submit_first_complete_) : 0.)
       <<" basis=first_to_last_steady_completion not_physical_sensor_rate=1\n";
    for(const auto& source:source_arrivals_)if(source.reports) {
        auto sorted=source.intervals.values;std::sort(sorted.begin(),sorted.end());
        out<<"source_arrival instance="<<source.instance<<" reports="<<source.reports
           <<" interval_count="<<source.intervals.count<<" interval_retained="<<sorted.size()
           <<" nonmonotonic="<<source.nonmonotonic;
        if(!sorted.empty()){for(auto p:{50,95,99})out<<" p"<<p<<"_us="<<sorted[(sorted.size()-1)*p/100]/1000.;out<<" max_us="<<source.intervals.maximum/1000.;}
        if(source.reports>1 && source.last>source.first)
            out<<" observed_reports_per_second="<<(source.reports-1)*1e9/double(source.last-source.first);
        out<<" clock=transport_monotonic_ns independent_source=1 quantiles=last_65536\n";
    }
    out<<"source_arrival_untracked="<<untracked_sources_<<'\n';
    constexpr const char* names[]={"raw_arrival_interval","input_callback_including_publication","app_mailbox_wait","core_process","output_admission_to_submit","backend_submit","output_queue_admission_to_dequeue","app_observation_to_backend_return"};
    for(std::size_t i=0;i<series_.size();++i) {
        auto sorted=series_[i].values;std::sort(sorted.begin(),sorted.end());
        out<<names[i]<<" clock="<<(i==0 ? "transport_monotonic_ns" : "std_steady_clock_ns")
           <<" count="<<series_[i].count<<" retained="<<sorted.size();
        if(!sorted.empty()) {for(auto p:{50,95,99}) out<<" p"<<p<<"_us="<<sorted[(sorted.size()-1)*p/100]/1000.;out<<" max_us="<<series_[i].maximum/1000.;}
        out<<" quantiles=last_65536";
        if(i==0)out<<" scope=all_transport_callbacks_pair_may_interleave_use_source_arrival_for_pair";
        if(i==3)out<<" includes_mapping_processing=1";
        if(i==7)out<<" origin=app_source_callback_or_deadline_return=backend_not_game";
        out<<'\n';
    }
}
ValidationApp::ValidationApp(const input::ProtocolRegistry& r,input::PlatformServices& c,
                             std::function<std::uint64_t()> output_clock,std::shared_ptr<output::WaitSignal> precision_wait)
    :registry_(r),observation_(std::make_shared<ValidationObservation>()),
     session_(r,c,{64,32,std::chrono::milliseconds(1000),observation_,std::move(output_clock),std::move(precision_wait)}) {}
ValidationApp::~ValidationApp() {stop_desktop_motion();}
Status ValidationApp::start(ValidationRequest request,Discover discover,DesktopFactory desktop,DesktopFactory desktop_route) {
    if(request.quaternion_diagnostic &&
       (request.mode!=ValidationMode::Fake || desktop_route || request.user_profile ||
        request.feedback_authorized || request.hybrid_official_desktop))return Status::Unsupported;
    if(request.hybrid_official_desktop && (request.mode!=ValidationMode::Gamepad ||
       !request.basic_desktop_authorized || !desktop_route || !request.user_profile))return Status::Unsupported;
    if(!request.input_authorized || (request.mode==ValidationMode::Gamepad && !request.gamepad_authorized) ||
       (request.mode==ValidationMode::Desktop &&
       !(request.basic_controls ? request.basic_desktop_authorized : request.desktop_authorized))) return Status::Unsupported;
    if(!discover || (request.mode!=ValidationMode::Fake && !desktop)) return Status::Invalid;
    if(request.policy==SessionPolicy::BasicServe) {
        if(!request.quaternion_diagnostic && (!request.basic_controls || !request.user_profile)) return Status::Invalid;
    } else if(request.policy!=SessionPolicy::ControlledTest) return Status::Invalid;
    if(request.policy==SessionPolicy::ControlledTest && request.mode==ValidationMode::Desktop &&
        (!request.desktop_duration_ms || request.desktop_duration_ms>30000)) return Status::Invalid;
    core::BasicProfile profile;profile.numbered_passthrough=request.mode==ValidationMode::Fake;
    core::BasicBinding gyro;gyro.id=1;gyro.source.kind=core::SourceKind::Gyro;gyro.target.kind=core::TargetKind::MouseMotion;
    gyro.gyro=core::GyroConfig{};
    // PC validation policy: positive pitch maps to negative (upward) desktop Y.
    // Input sensor coordinates and the Core's generic transform remain unchanged.
    gyro.gyro->vertical_sign=-1;
    gyro.gyro->horizontal_counts_per_radian=request.gyro_horizontal_counts_per_radian;
    gyro.gyro->vertical_counts_per_radian=request.gyro_vertical_counts_per_radian;
    profile.bindings.push_back(gyro);
    if(request.basic_controls) profile=basic_controls_profile();
    if(request.user_profile) {
        if(!request.basic_controls) return Status::Invalid;
        profile=request.user_profile->plan().configuration();
        observation_->require_controls(profile);
    }
    if(request.quaternion_diagnostic)profile={}; // no mappings or target declarations
    // Reuse the validated document plan; compile built-ins once before factories.
    std::optional<core::CompiledPlan> plan;
    try {plan=request.user_profile ? request.user_profile->plan() : core::compile_profile(profile);}
    catch(...) {return Status::Invalid;}
    if(attempted_) return Status::Invalid;
    attempted_=true;
    if(request.quaternion_diagnostic)session_.set_quaternion_diagnostic(*request.quaternion_diagnostic);
    if(request.policy==SessionPolicy::BasicServe)session_.require_decode_success();
    observation_->require_sensor_batch(request.mode==ValidationMode::Desktop && !request.basic_controls);
    auto endpoints=discover();
    if(endpoints.empty() || endpoints.size()>8) return Status::Invalid;
    observation_->allow_multi_source(endpoints.size()>1);
    bool feedback_capable=false;
    for(auto& endpoint:endpoints) {
        if(!endpoint.transport)return Status::Invalid;
        const auto selected=registry_.select(endpoint.candidate);
        if(request.input_initialization_authorized && selected.status!=input::MatchStatus::Matched) return Status::Invalid;
        // Validate against the protocol's complete logical declaration, never
        // against the fields present in one particular input report.
        bool supports_feedback=false;
        if (selected.driver) {
            auto probe=selected.driver->create(endpoint.candidate);
            supports_feedback=probe && probe->capabilities().feedback_low_high;
            auto description=probe ? probe->declared_hid_description() : nullptr;
            if (description) {
                core::SourceState source{};
                source.current.hid_description=std::move(description);
                const core::SourceKey key{endpoint.candidate.device.identity,endpoint.instance};
                bool missing=false;
                if(profile.gyro_clutch && profile.gyro_clutch->source.matches(key) && profile.gyro_clutch->source.hid) {
                    const auto index=source.field_index(*profile.gyro_clutch->source.hid);
                    if(!index || source.current.hid_description->fields[*index].relative) {
                        missing=true;std::cerr<<"PROFILE_INPUT_UNAVAILABLE reason=gyro_clutch_input\n";
                    }
                }

                for (const auto& binding:profile.bindings) {
                    if(binding.enabled && (binding.source.kind==core::SourceKind::TouchRegion ||
                       binding.source.kind==core::SourceKind::TouchClickRegion) &&
                       binding.source.matches(key)) {
                        const auto& fields=source.current.hid_description->fields;
                        const bool contact=std::any_of(fields.begin(),fields.end(),[](const auto& f){
                            return f.usage_page==0x0d && f.usage==0x42;
                        });
                        const auto& collections=source.current.hid_description->collections;
                        const auto touch_axis=[&](std::uint16_t usage){return std::any_of(fields.begin(),fields.end(),[&](const auto& f){
                            if(f.usage_page!=1 || f.usage!=usage)return false;
                            auto node=f.link_collection;
                            while(node<collections.size()){
                                const auto& collection=collections[node];
                                if(collection.usage_page==0x0d && collection.usage==0x22)return true;
                                node=collection.parent;
                            }
                            return false;
                        });};
                        if(!contact || (binding.source.touch_zone!=core::TouchZone::Any && !touch_axis(0x30)) ||
                           (binding.touch_action && (!touch_axis(0x30)||!touch_axis(0x31)))){
                            missing=true;
                            std::cerr<<"PROFILE_INPUT_UNAVAILABLE instance="<<endpoint.instance
                                <<" driver="<<selected.driver->id()<<" binding="<<binding.id
                                <<" reason=touch_region_not_declared\n";
                        }
                    }
                    if (!binding.enabled || !binding.source.hid || !binding.source.matches(key)) continue;
                    const auto& field=*binding.source.hid;
                    const auto index=source.field_index(field);
                    if (index && source.current.hid_description->fields[*index].relative == binding.hid_relative_motion.has_value()) continue;
                    missing=true;
                    std::cerr<<"PROFILE_INPUT_UNAVAILABLE instance="<<endpoint.instance
                        <<" driver="<<selected.driver->id()<<" binding="<<binding.id
                        <<" usage_page="<<field.usage_page<<" usage="<<field.usage
                        <<" report_id="<<unsigned(field.report_id)<<" occurrence="<<field.occurrence
                        <<" reason="<<(index ? "relative_mismatch" : "field_not_declared")<<'\n';
                }
                if (missing) return Status::Invalid;
            }
        }
        const auto required=selected.driver ? selected.driver->required_capabilities():0;
        if((required & input::capability(input::TransportCapability::UsbBulkIo)) &&
           !request.input_initialization_authorized)return Status::Invalid;
        feedback_capable |= supports_feedback;
        const bool authorized=request.feedback_authorized && supports_feedback;
        endpoint.transport=std::make_shared<ReadOnlyTransport>(endpoint.transport,
            request.input_initialization_authorized ? selected.driver : nullptr,required,
            authorized ? selected.driver : nullptr,endpoint.candidate.device.identity.bus,
            authorized && endpoint.candidate.source_kind==input::InputSourceKind::NativeState);
    }
    if(request.feedback_authorized && !feedback_capable)return Status::Unsupported;
    auto backend=request.mode!=ValidationMode::Fake ? desktop() : nullptr;
    if(request.mode!=ValidationMode::Fake && !backend) return Status::Invalid;
    auto sink=std::make_shared<MeasuredSession>(backend,observation_);
    std::shared_ptr<output::SessionAdapter> target=sink;
    if(backend && request.mode==ValidationMode::Desktop) {
        desktop_safety_=std::make_shared<DesktopSafety>();
        desktop_safety_->basic_policy=request.basic_controls;
        desktop_safety_->policy=request.policy;desktop_safety_->clock=request.safety_clock;
        target=request.basic_controls ? make_basic_desktop_guard(sink,desktop_safety_,profile,request.desktop_duration_ms)
                                      : make_desktop_guard(sink,desktop_safety_,request.desktop_duration_ms);
    }
    const auto desktop_families=output::family(output::Family::Keyboard)|output::family(output::Family::MouseButton)|
        output::family(output::Family::MouseMotion);
    output::TargetProfile routes{{{1,request.hybrid_official_desktop ? output::family(output::Family::HidFields) :
        request.mode==ValidationMode::Desktop && request.policy==SessionPolicy::BasicServe ?
            desktop_families : target->capabilities().families,target,
        request.mode==ValidationMode::Desktop ? request.desktop_delivery_policy : output::DeliveryPolicy{}}}};
    if(request.hybrid_official_desktop) {
        auto desktop_sink=std::make_shared<MeasuredSession>(desktop_route(),observation_);
        desktop_safety_=std::make_shared<DesktopSafety>();
        desktop_safety_->basic_policy=true;desktop_safety_->policy=request.policy;desktop_safety_->clock=request.safety_clock;
        auto guarded=make_basic_desktop_guard(desktop_sink,desktop_safety_,profile,request.desktop_duration_ms);
        const auto families=output::family(output::Family::Keyboard)|output::family(output::Family::MouseButton)|
            output::family(output::Family::MouseMotion);
        routes.routes.push_back({2,families,guarded,request.desktop_delivery_policy});
    }
    const auto status=session_.start_compiled(std::move(*plan),std::move(routes),std::move(endpoints));
    if(status==Status::Ok) {if(request.basic_controls) applied_basic_=true;else applied_gyro_=gyro;if(request.user_profile)applied_user_=*request.user_profile;}
    return status;
}
Status ValidationApp::start_paired_observation(ValidationRequest request,Discover discover,DesktopFactory desktop,DesktopFactory desktop_route) {
    if(request.hybrid_official_desktop && (!request.basic_desktop_authorized || !desktop_route))return Status::Unsupported;
    if(attempted_ || !request.input_authorized || !request.input_initialization_authorized ||
       (request.mode==ValidationMode::Desktop && (!request.basic_desktop_authorized || !desktop)) ||
       (request.mode==ValidationMode::Gamepad && (!request.gamepad_authorized || !desktop)) ||
       (request.mode!=ValidationMode::Fake && request.mode!=ValidationMode::Desktop && request.mode!=ValidationMode::Gamepad) ||
       (request.policy!=SessionPolicy::ControlledTest && request.policy!=SessionPolicy::BasicServe) ||
       !request.basic_controls || !request.user_profile || !discover) return Status::Invalid;
    attempted_=true;
    auto endpoints=discover();
    if(request.feedback_authorized && (request.mode!=ValidationMode::Gamepad || !request.gamepad_authorized))return Status::Unsupported;
    if(endpoints.size()!=2 || !endpoints[0].transport || !endpoints[1].transport ||
       endpoints[0].instance==endpoints[1].instance ||
       endpoints[0].instance==UINT64_MAX || endpoints[1].instance==UINT64_MAX) return Status::Invalid;
    const auto left=registry_.select(endpoints[0].candidate);
    const auto right=registry_.select(endpoints[1].candidate);
    if(left.status!=input::MatchStatus::Matched || right.status!=input::MatchStatus::Matched ||
       !left.driver || !right.driver ||
       !input::compatible_joycon_pair(left.driver->pair_role(endpoints[0].candidate),
                                      right.driver->pair_role(endpoints[1].candidate))) return Status::Invalid;
    const auto drivers=std::array{left.driver,right.driver};
    for(std::size_t i=0;i<2;++i) {
        const auto required=drivers[i]->required_capabilities();
        endpoints[i].transport=std::make_shared<ReadOnlyTransport>(endpoints[i].transport,drivers[i],required,
            request.feedback_authorized ? drivers[i] : nullptr,endpoints[i].candidate.device.identity.bus);
    }
    auto backend=request.mode!=ValidationMode::Fake ? desktop() : nullptr;
    if(request.mode!=ValidationMode::Fake && !backend)return Status::Invalid;
    auto sink=std::make_shared<MeasuredSession>(backend,observation_);
    std::shared_ptr<output::SessionAdapter> target=sink;
    if(backend && request.mode==ValidationMode::Desktop) {
        desktop_safety_=std::make_shared<DesktopSafety>();
        desktop_safety_->basic_policy=true;
        desktop_safety_->policy=request.policy;desktop_safety_->clock=request.safety_clock;
        target=make_basic_desktop_guard(sink,desktop_safety_,request.user_profile->plan().configuration(),request.desktop_duration_ms);
    }
    input::DeviceIdentity logical{};
    logical.bus=input::Bus::Bluetooth;
    logical.usage_page=1;logical.usage=5;
    const auto logical_instance=std::max(endpoints[0].instance,endpoints[1].instance)+1;
    if(request.policy==SessionPolicy::BasicServe)session_.require_decode_success();
    output::TargetProfile routes{{{1,request.hybrid_official_desktop ? output::family(output::Family::HidFields) : target->capabilities().families,
        target,request.mode==ValidationMode::Desktop ? request.desktop_delivery_policy : output::DeliveryPolicy{}}}};
    if(request.hybrid_official_desktop) {
        auto desktop_sink=std::make_shared<MeasuredSession>(desktop_route(),observation_);
        desktop_safety_=std::make_shared<DesktopSafety>();desktop_safety_->basic_policy=true;
        desktop_safety_->policy=request.policy;desktop_safety_->clock=request.safety_clock;
        auto guarded=make_basic_desktop_guard(desktop_sink,desktop_safety_,request.user_profile->plan().configuration(),request.desktop_duration_ms);
        const auto families=output::family(output::Family::Keyboard)|output::family(output::Family::MouseButton)|
            output::family(output::Family::MouseMotion);
        routes.routes.push_back({2,families,guarded,request.desktop_delivery_policy});
    }
    const auto status=session_.start_paired(request.user_profile->plan(),std::move(routes),
        std::move(endpoints),logical,logical_instance);
    if(status==Status::Ok){applied_basic_=true;applied_user_=*request.user_profile;}
    return status;
}
void ValidationApp::apply_user_profile(const config::ProfileDocument& d) {
    if(!applied_basic_)throw std::invalid_argument("User Basic Profile requires Basic Controls session");
    const auto caps=observation_->capabilities();if(!caps)throw std::invalid_argument("Device capabilities not yet available; retry after first input frame");
    d.validate_capabilities(*caps);
    if(session_.inspect_profile_routes(d.plan())!=Status::Ok)
        throw std::invalid_argument("replacement Profile requires an unavailable or unwritable output target; stop and restart with authorized routes");
    auto candidate=d; // allocate metadata before applying
    std::set<std::pair<core::EventKind,std::uint16_t>> old_allowed;
    if(desktop_safety_) {
        std::lock_guard l(desktop_safety_->mutex);
        if(desktop_safety_->stopped)throw std::invalid_argument("Desktop session stopped");
        old_allowed=desktop_safety_->allowed;
        // Keep old target grants until old releases drain; Core alone creates events.
        for(const auto& b:d.plan().configuration().bindings) {
            if(!b.enabled)continue;
            if(b.target.kind==core::TargetKind::Keyboard)desktop_safety_->allowed.insert({core::EventKind::Keyboard,static_cast<std::uint16_t>(b.target.channel)});
            if(b.target.kind==core::TargetKind::MouseButton)desktop_safety_->allowed.insert({core::EventKind::MouseButton,static_cast<std::uint16_t>(b.target.channel)});
        }
    }
    if(session_.replace_profile(d.plan())!=Status::Ok) {
        if(desktop_safety_){std::lock_guard l(desktop_safety_->mutex);desktop_safety_->allowed=std::move(old_allowed);}
        throw std::runtime_error("Profile replacement admission failed");
    }
    if(session_.synchronize()!=Status::Ok) {session_.cancel();throw std::runtime_error("Profile apply/delivery failed; session stopped, not claimed applied");}
    observation_->require_controls(d.plan().configuration());applied_user_=std::move(candidate);
}
void ValidationApp::stop_desktop_motion() {if(desktop_safety_) desktop_safety_->stop();}
bool ValidationApp::desktop_stopped() const {if(!desktop_safety_) return false;std::lock_guard l(desktop_safety_->mutex);return desktop_safety_->stopped;}
DesktopStopState ValidationApp::desktop_stop_state() const {
    if(!desktop_safety_) return {};
    std::lock_guard l(desktop_safety_->mutex);
    return {desktop_safety_->stopped.load(),desktop_safety_->deadline_expired,desktop_safety_->faulted};
}
void ValidationApp::print_desktop_safety(std::ostream& out) const {if(desktop_safety_) desktop_safety_->print(out);}
void ValidationApp::print_applied_profile(std::ostream& out) const {
    if(applied_user_) {
        const auto& profile=applied_user_->plan().configuration();
        const auto precision=out.precision();
        out<<std::setprecision(std::numeric_limits<double>::max_digits10);
        out<<"profile_id="<<applied_user_->id()<<" profile_name="<<applied_user_->name()
           <<" schema_version=1 typed_compiler=APPLIED bindings="<<profile.bindings.size()
           <<" simple_gyro="<<std::count_if(profile.bindings.begin(),profile.bindings.end(),[](const auto& b){return b.enabled&&b.gyro.has_value();})
           <<" quaternion_motion="<<profile.quaternion_motions.size()<<'\n';
        const auto curve=[](core::gyro_motion::Curve c){return c==core::gyro_motion::Curve::Linear?"linear":c==core::gyro_motion::Curve::Convex?"convex":"concave";};
        const auto shape=[&](const core::gyro_motion::Shaping& s){
            constexpr double degrees=180/std::numbers::pi;
            out<<" deadzone_deg_s="<<s.deadzone_rad_s*degrees
               <<" reduction_end_deg_s="<<s.reduction_end_rad_s*degrees
               <<" acceleration_min_deg_s="<<s.acceleration_min_rad_s*degrees
               <<" acceleration_max_deg_s="<<s.acceleration_max_rad_s*degrees
               <<" acceleration_max_multiplier="<<s.acceleration_max_multiplier
               <<" acceleration_curve="<<curve(s.curve)<<" acceleration_curve_strength="<<s.curve_strength;
            if(s.control_point)out<<" acceleration_control_x="<<(*s.control_point)[0]<<" acceleration_control_y="<<(*s.control_point)[1];
        };
        const auto aim=[&](const auto& cfg){
            if(!cfg.aim_shaping){
                out<<" aim_mode=circular legacy_sensitivity="<<(cfg.mouse_mapping?cfg.mouse_mapping->natural_sensitivity:1);
                shape(cfg.shaping);
                return;
            }
            const auto& a=*cfg.aim_shaping;
            using core::gyro_motion::AimMode;
            out<<" aim_mode="<<(a.mode==AimMode::Circular?"circular":a.mode==AimMode::PerAxis?"per_axis":"elliptical")
               <<" sensitivity_h="<<a.sensitivity[0]<<" sensitivity_v="<<a.sensitivity[1];
            if(a.mode!=AimMode::Circular)
                out<<" deadzone_h_deg_s="<<a.deadzone[0]*180/std::numbers::pi
                   <<" deadzone_v_deg_s="<<a.deadzone[1]*180/std::numbers::pi
                   <<" reduction_end_h_deg_s="<<a.end[0]*180/std::numbers::pi
                   <<" reduction_end_v_deg_s="<<a.end[1]*180/std::numbers::pi;
            shape(a.common);
        };
        const auto mouse=[&](const std::optional<core::gyro_motion::MouseMapping>& m){
            if(m)out<<" game_counts_per_360="<<m->game_counts_per_360
                    <<" natural_sensitivity="<<m->natural_sensitivity;
            else out<<" mouse_mapping=UNCONFIGURED";
        };
        const auto joystick=[&](const std::optional<core::gyro_motion::JoystickMapping>& j){
            if(j)out<<" joystick_min_deg_s="<<j->min_rad_s*180/std::numbers::pi
                    <<" joystick_max_deg_s="<<j->max_rad_s*180/std::numbers::pi
                    <<" joystick_inner_radius="<<j->inner_radius
                    <<" joystick_outer_radius="<<j->outer_radius;
            else out<<" joystick_mapping=UNCONFIGURED";
        };
        for(const auto& b:profile.bindings)if(b.gyro){
            out<<"effective_gyro mode=simple binding_id="<<b.id<<" enabled="<<b.enabled
               <<" target="<<(b.target.kind==core::TargetKind::MouseMotion?"mouse":
                              b.target.kind==core::TargetKind::Axis?"joystick":"OTHER");
            aim(*b.gyro);mouse(b.gyro->mouse_mapping);joystick(b.gyro->joystick_mapping);
            out<<" legacy_counts_per_radian_x="<<b.gyro->horizontal_counts_per_radian
               <<" legacy_counts_per_radian_y="<<b.gyro->vertical_counts_per_radian<<'\n';
        }
        for(const auto& q:profile.quaternion_motions){
            out<<"effective_gyro mode=quaternion stream_id="<<q.id
               <<" sensor_frame=protocol_standardized";
            if(q.laser_pointer && q.laser_pointer->gravity_ray_mouse)aim(q);
            else shape(q.shaping);
            mouse(q.mouse_mapping);joystick(q.joystick_mapping);
            out<<" native_imu_rotation_multiplier="<<q.native_imu_rotation_multiplier
               <<" virtual_imu="<<(q.virtual_imu?"enabled":"disabled")
               <<" legacy_motion_sensitivity="<<q.motion_processing.sensitivity
               <<" legacy_rotation_gain="<<q.rotation_gain
               <<" legacy_mouse_counts_per_radian="<<q.mouse_counts_per_radian<<'\n';
        }
        out.precision(precision);
        return;
    }
    if(applied_basic_) {
        out<<"profile=BASIC_CONTROLS gyro=DISABLED typed_compiler=APPLIED\n"
           <<"buttons=Button[0]:Space,Button[1]:E,Button[2]:MouseLeft,Button[3]:MouseRight\n"
           <<"triggers=Axis[4]:MouseLeft,Axis[5]:MouseRight domain=Unipolar press>=0.55 release<0.55\n"
           <<"directions=Hat[0]:W/D/S/A,Axis[0/1]:W/D/S/A signed_threshold=0.35 neutral_releases=1\n"
           <<"stick_mouse=Axis[2]:X,Axis[3]:Y sign=+1 speed=100_counts_per_second deadzone=0.2_rescaled first_sample_no_impulse=1 max_gap_ns=100000000 residual_clear_on_center=1\n";
        return;
    }
    if(!applied_gyro_) {out<<"gyro_profile=NOT_APPLIED\n";return;}
    const auto& b=*applied_gyro_;const auto& g=*b.gyro;
    const auto precision=out.precision();out<<std::setprecision(std::numeric_limits<double>::max_digits10);
    out<<"gyro_binding_id="<<b.id<<" enabled="<<b.enabled
       <<" activation=Direct layer=NONE chord=NONE source=ANY_GYRO_CAPABLE"
       <<" horizontal_axis="<<g.horizontal_axis<<" horizontal_sign="<<g.horizontal_sign
       <<" vertical_axis="<<g.vertical_axis<<" vertical_sign="<<g.vertical_sign
       <<" horizontal_counts_per_radian="<<g.horizontal_counts_per_radian
       <<" vertical_counts_per_radian="<<g.vertical_counts_per_radian<<'\n'
       <<"gyro_numeric_policy=finite_nonnegative zero_disables_motion no_fixed_sensitivity_ceiling"
       <<" core_accumulator_guard_counts=1000000 extreme_motion_may_be_discarded\n";
    out.precision(precision);
}
}
