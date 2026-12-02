#include "app/orchestrator.h"
#include "input/generic_hid.h"
#include <set>
#include <algorithm>
#include <iterator>
#include <limits>
#include <stdexcept>

namespace mapper::app {
using output::Status;
namespace {
bool same_collection_path(const input::HidInputDescription& a,std::uint16_t left,
                          const input::HidInputDescription& b,std::uint16_t right) {
    while(left!=UINT16_MAX && right!=UINT16_MAX) {
        if(left>=a.collections.size() || right>=b.collections.size())return false;
        const auto& x=a.collections[left];const auto& y=b.collections[right];
        if(x.usage_page!=y.usage_page || x.usage!=y.usage ||
           x.instance!=y.instance || x.type!=y.type)return false;
        left=x.parent;right=y.parent;
    }
    return left==UINT16_MAX && right==UINT16_MAX;
}
// Project the public Digitizer/Finger items into the Mapper touch state. The
// protocol-private frame is not a substitute for the formal HID input stream.
bool project_standard_touch(const input::HidInputDescription& description,
                            const std::vector<std::uint16_t>& fingers,
                            const std::vector<input::HidReportFieldValue>& values,
                            std::vector<input::TouchContact>& contacts) {
    if(fingers.size()!=contacts.size())return false;
    struct Update {
        std::optional<bool> active;
        std::optional<std::uint32_t> id;
        float x{std::numeric_limits<float>::quiet_NaN()};
        float y{std::numeric_limits<float>::quiet_NaN()};
    };
    std::vector<Update> updates(fingers.size());
    for(const auto& value:values) {
        if(value.field_index>=description.fields.size())return false;
        const auto& field=description.fields[value.field_index];
        if(field.relative || !field.variable)continue;
        auto node=field.link_collection;
        auto found=fingers.end();
        while(node<description.collections.size()) {
            found=std::find(fingers.begin(),fingers.end(),node);
            if(found!=fingers.end())break;
            node=description.collections[node].parent;
        }
        if(found==fingers.end())continue;
        auto& update=updates[static_cast<std::size_t>(found-fingers.begin())];
        if(field.usage_page==0x0d && field.usage==0x42)
            update.active=value.valid && value.logical_value!=0;
        else if(field.usage_page==0x0d && field.usage==0x51 && value.valid && value.logical_value>=0)
            update.id=static_cast<std::uint32_t>(value.logical_value);
        else if(field.usage_page==0x01 && (field.usage==0x30 || field.usage==0x31)) {
            float normalized=std::numeric_limits<float>::quiet_NaN();
            if(value.valid && field.logical_max>field.logical_min)
                normalized=static_cast<float>(double(value.logical_value-field.logical_min)/
                    double(field.logical_max-field.logical_min));
            (field.usage==0x30?update.x:update.y)=normalized;
        }
    }
    for(std::size_t i=0;i<updates.size();++i)if(updates[i].active) {
        auto& contact=contacts[i];
        contact.active=*updates[i].active;
        contact.x=updates[i].x;contact.y=updates[i].y;
        contact.pressure=contact.active?1.f:0.f;
        contact.has_contact_id=updates[i].id.has_value();
        contact.contact_id=updates[i].id.value_or(0);
    }
    return true;
}
bool adopt_standard_fields(input::UnifiedPhysicalInputFrame& frame,
                           const std::shared_ptr<const input::HidInputDescription>& description,
                           std::vector<input::HidReportFieldValue> fields,
                           const input::UnifiedPhysicalInputFrame* decoded_controls) {
    if(!description)return false;
    const auto original=frame.hid_description;
    frame.hid_description=description;
    frame.hid_report_fields=std::move(fields);
    if(decoded_controls) {
        // Strict sessions derive their legacy Profile compatibility projection
        // from the public report parser, never from a protocol-private frame.
        frame.buttons=decoded_controls->buttons;
        frame.axes=decoded_controls->axes;
        frame.hats=decoded_controls->hats;
        frame.capabilities.button_count=frame.buttons.size();
        frame.capabilities.axis_count=frame.axes.size();
        frame.capabilities.hat_count=frame.hats.size();
        frame.touch=decoded_controls->touch;
        frame.capabilities.touch_contacts=frame.touch.size();
        frame.sensor_samples.clear();frame.sensor_timestamp_ns=0;
        frame.gyro={};frame.accel={};
    }
    for(auto& stamp:frame.hid_sensor_sample_times) {
        std::uint16_t translated=UINT16_MAX;
        if(original)for(std::uint16_t index=0;index<description->collections.size();++index)
            if(same_collection_path(*original,stamp.collection_index,*description,index)) {
                translated=index;break;
            }
        if(translated==UINT16_MAX)return false;
        stamp.collection_index=translated;
    }
    return true;
}
bool project_pair_buttons(input::UnifiedPhysicalInputFrame& frame,
                          const std::shared_ptr<const input::HidInputDescription>& legacy_description) {
    if(!frame.hid_description || !legacy_description)return false;
    const auto& d=*frame.hid_description;
    // Only the historical numbered Profile adapter needs this mapping. Match
    // each public field to one legacy declaration by its complete Collection
    // path and occurrence; equal Usage on either side (or in one Collection)
    // must never collapse into a single button slot.
    std::vector<std::size_t> slots(d.fields.size(),SIZE_MAX);
    std::vector<bool> matched(legacy_description->fields.size());
    for(std::size_t i=0;i<d.fields.size();++i) {
        const auto& field=d.fields[i];
        if(field.kind!=input::HidFieldKind::Button || !field.variable)continue;
        bool found{};
        for(std::size_t j=0;j<legacy_description->fields.size();++j) {
            const auto& old=legacy_description->fields[j];
            if(matched[j] || old.kind!=input::HidFieldKind::Button || !old.variable ||
               old.usage_page!=field.usage_page || old.usage!=field.usage ||
               old.report_id!=field.report_id ||
               !same_collection_path(d,field.link_collection,*legacy_description,old.link_collection))continue;
            if(old.control_index>=legacy_description->buttons)return false;
            slots[i]=old.control_index;matched[j]=true;found=true;break;
        }
        if(!found)return false;
    }
    std::vector<bool> buttons(legacy_description->buttons);
    for(const auto& value:frame.hid_report_fields) {
        if(value.field_index>=d.fields.size())return false;
        const auto& f=d.fields[value.field_index];
        if(f.kind!=input::HidFieldKind::Button || !f.variable)continue;
        if(slots[value.field_index]>=buttons.size())return false;
        buttons[slots[value.field_index]]=value.valid && value.logical_value!=0;
    }
    frame.buttons=std::move(buttons);
    frame.capabilities.button_count=frame.buttons.size();
    return true;
}
}
// Observes terminal events on the SAME stream, after DeviceRuntime has seen
// them. This adds no reader and interprets no report bytes or device identity.
class Orchestrator::ObservedTransport final : public input::DeviceTransport {
public:
    ObservedTransport(std::shared_ptr<input::DeviceTransport> t, std::uint64_t instance, std::function<void(bool)> ended,
                      std::shared_ptr<Observation> observer,std::function<void()> checked,std::function<void(std::uint64_t)> alive)
        : inner(std::move(t)), instance(instance), ended(std::move(ended)), observer(std::move(observer)),checked(std::move(checked)),alive(std::move(alive)) {}
    bool open(const input::PlatformDeviceLocator& l) override { return inner->open(l); }
    void close() noexcept override { inner->close(); }
    int get_feature(std::span<std::uint8_t> b) override { return inner->get_feature(b); }
    int send_feature(std::span<const std::uint8_t> b) override { return inner->send_feature(b); }
    int write(std::span<const std::uint8_t> b) override { return inner->write(b); }
    bool set_native_rumble(std::uint8_t low,std::uint8_t high) override {return inner->set_native_rumble(low,high);}
    input::TransportCapabilities available_capabilities() const noexcept override { return inner->available_capabilities(); }
    input::UsbControlIO* usb_control_io() noexcept override { return inner->usb_control_io(); }
    input::UsbBulkIO* usb_bulk_io() noexcept override { return inner->usb_bulk_io(); }
    bool start_receiving(void* c, Receive cb) override {
        context=c; callback=cb;
        return inner->start_receiving(this, [](void* p,input::TransportEvent e) {
            auto& self=*static_cast<ObservedTransport*>(p);
            const auto begin=observation_now();
            if(e.kind==input::TransportEventKind::Liveness) {self.callback(self.context,e);self.alive(e.liveness_ns);return;}
            if(self.observer && e.kind==input::TransportEventKind::Report) {
                self.observer->raw(e.report);
                self.observer->source_arrival(self.instance,e.report);
                self.observer->raw_bytes(self.instance,e.report);
            }
            if(self.observer && e.kind==input::TransportEventKind::NativeState && e.native_state) self.observer->native_state(*e.native_state);
            self.callback(self.context,e);
            const bool state=e.kind==input::TransportEventKind::Report || e.kind==input::TransportEventKind::NativeState;
            if(state) self.checked();
            if(self.observer && state) self.observer->input_duration(observation_now()-begin);
            if(!state)
                self.ended(e.kind!=input::TransportEventKind::Disconnected);
        });
    }
    void input_ready() noexcept override {inner->input_ready();}
    void stop_receiving() noexcept override { inner->stop_receiving(); }
    bool arm_report_wait() override { return inner->arm_report_wait(); }
    input::ReportWaitStatus wait_next_report(input::OwnedRawReport& r,std::uint32_t t) override { return inner->wait_next_report(r,t); }
    void finish_report_wait() noexcept override { inner->finish_report_wait(); }
    void cancel_report_wait() noexcept override { inner->cancel_report_wait(); }
private:
    std::shared_ptr<input::DeviceTransport> inner;
    std::uint64_t instance{};
    std::function<void(bool)> ended;
    std::shared_ptr<Observation> observer;
    std::function<void()> checked;
    std::function<void(std::uint64_t)> alive;
    void* context{};
    Receive callback{};
};
struct Orchestrator::Source {
    InputEndpoint endpoint;
    ObservedTransport transport;
    input::DeviceRuntime runtime;
    input::GenericHidLayout standard_layout;
    std::shared_ptr<const std::vector<std::uint8_t>> standard_descriptor;
    std::shared_ptr<const input::HidInputDescription> standard_description;
    std::vector<std::uint16_t> standard_fingers;
    input::UnifiedPhysicalInputFrame standard_fields;
    std::vector<input::HidSensorSampleTime> standard_sample_times;
    std::uint64_t standard_host_arrival_ns{};
    input::InputProvenance standard_provenance{};
    std::atomic<bool> terminal_posted{};
    void ended(Orchestrator& app,bool error) {
        if(terminal_posted.exchange(true))return;
        try { app.post(Disconnect{{endpoint.candidate.device.identity,endpoint.instance},error}); }
        catch(...) { app.fail(Status::Error); }
    }
    Source(InputEndpoint e, Orchestrator& app)
        : endpoint(std::move(e)), transport(endpoint.transport,endpoint.instance,[this,&app](bool error) {
            ended(app,error);
        },app.options_.observation,[this,&app] {
            if((app.stop_on_decode_failure_ || endpoint.candidate.source_kind==input::InputSourceKind::NativeState) && runtime.decode_failures()) app.fail(Status::Error);
        },[this,&app](std::uint64_t time) {
            if(endpoint.candidate.source_kind!=input::InputSourceKind::NativeState) {app.fail(Status::Error);return;}
            if(!terminal_posted.load())app.post(Liveness{{endpoint.candidate.device.identity,endpoint.instance},time,app.output_.capture_origin()});
        }), runtime(transport,*endpoint.services,app.registry_) {}
};
Orchestrator::Orchestrator(const input::ProtocolRegistry& r,input::PlatformServices& c,Options o)
    : registry_(r),clock_(c),options_(o),output_(o.output_capacity,output::WorkerMode::Threaded,o.output_monotonic_clock,output::synthetic_visibility_ns,o.output_precision_wait) {
    if(!o.input_capacity || !o.output_capacity || o.delivery_timeout.count()<=0)
        throw std::invalid_argument("invalid App bounds");
}
Orchestrator::~Orchestrator() { shutdown(); }
void Orchestrator::require_decode_success() {
    if(active_)throw std::logic_error("input failure policy must precede start");
    stop_on_decode_failure_=true;
}
void Orchestrator::require_standard_hid() {
    if(active_)throw std::logic_error("standard HID policy must precede start");
    require_standard_hid_=true;
}
void Orchestrator::set_quaternion_diagnostic(core::quaternion_motion::Config candidate) {
    if(active_)throw std::logic_error("diagnostic configuration must precede session start");
    core::quaternion_motion::Pipeline::validate_candidate(candidate);
    quaternion_diagnostic_=std::move(candidate);
}
void Orchestrator::enable_quaternion_trace() {
    if(active_)throw std::logic_error("Quaternion trace must precede session start");
    quaternion_trace_enabled_=true;
}
Status Orchestrator::start(core::BasicProfile profile,output::TargetProfile target,std::vector<InputEndpoint> endpoints) {
    try {return start_compiled(core::compile_profile(std::move(profile)),std::move(target),std::move(endpoints));}
    catch(...) {return Status::Invalid;}
}
Status Orchestrator::start_paired(core::CompiledPlan profile,output::TargetProfile target,
                                  std::vector<InputEndpoint> endpoints,input::DeviceIdentity logical_identity,
                                  std::uint64_t logical_instance) {
    if(active_ || pair_ || endpoints.size()!=2 || !logical_instance)
        return Status::Invalid;
    const auto left=registry_.select(endpoints[0].candidate);
    const auto right=registry_.select(endpoints[1].candidate);
    if(!left.driver || !right.driver ||
       !input::compatible_joycon_pair(left.driver->pair_role(endpoints[0].candidate),
                                      right.driver->pair_role(endpoints[1].candidate)))
        return Status::Invalid;
    auto pair=std::make_unique<input::JoyConPair>(
        input::PairMember{endpoints[0].instance,endpoints[0].candidate.device.identity,endpoints[0].candidate.physical_id},
        input::PairMember{endpoints[1].instance,endpoints[1].candidate.device.identity,endpoints[1].candidate.physical_id},
        logical_identity);
    if(!pair->valid())return Status::Invalid;
    pair_=std::move(pair);pair_hid_output_.reset();paired_instance_=logical_instance;
    const auto status=start_compiled(std::move(profile),std::move(target),std::move(endpoints));
    if(status!=Status::Ok){pair_.reset();pair_hid_output_.reset();paired_instance_=0;}
    return status;
}
Status Orchestrator::start_compiled(core::CompiledPlan profile,output::TargetProfile target,std::vector<InputEndpoint> endpoints) {
    if(active_) return Status::Invalid;
    std::set<std::uint64_t> instances;
    std::set<std::string> locators;
    std::vector<std::pair<std::string,std::string>> physical;
    const bool native=std::any_of(endpoints.begin(),endpoints.end(),[](const auto& e){return e.candidate.source_kind==input::InputSourceKind::NativeState;});
    for(const auto& e:endpoints) {
        const std::string child(registry_.subdevice_id(e.candidate));
        if(!e.instance || !e.transport || !e.services ||
           (native && e.candidate.physical_id.empty()) ||
           (!child.empty() && e.candidate.physical_id.empty()) ||
           std::any_of(physical.begin(),physical.end(),[&](const auto& p){return input::source_scopes_overlap(e.candidate.physical_id,child,p.first,p.second);}) ||
           !instances.insert(e.instance).second || !locators.insert(e.candidate.device.locator.opaque).second)
            return Status::Invalid;
        physical.emplace_back(e.candidate.physical_id,child);
    }
    try { core_=std::make_unique<core::CoreProcessor>(std::move(profile));
          if(quaternion_diagnostic_)core_->set_quaternion_diagnostic(*quaternion_diagnostic_);
          if(quaternion_trace_enabled_)core_->enable_quaternion_trace(); }
    catch(...) { return Status::Invalid; }
    const auto opened=output_.start(std::move(target));
    if(opened!=Status::Ok) { core_.reset(); return opened; }
    { std::lock_guard l(mutex_); stats_={}; events_.clear(); processed_terminal_instances_.clear(); expected_source_count_=endpoints.size(); accepting_=active_=true; stopping_=busy_=false; }
    try {
        // Process an already-ready source while another device initializes;
        // a slow handshake must not fill the mailbox before the executor exists.
        executor_=std::thread(&Orchestrator::run,this);
        for(auto& e:endpoints) {
            auto s=std::make_unique<Source>(std::move(e),*this);
            const auto instance=s->endpoint.instance;
            if(!s->runtime.open(s->endpoint.candidate,[this,instance,source=s.get()](const auto& f) {
                try {
                    const auto origin=output_.capture_origin();
                    if(options_.observation) options_.observation->unified(f);
                    // A Pair Profile addresses the combined Collection layout.
                    // A member alone cannot satisfy right-side numbered slots.
                    if(options_.observation && !pair_ && !options_.observation->accept_frame(instance,f)) {fail(Status::Unsupported);return;}
                    auto consumed=f;
                    if(!pair_ && source->standard_fields.valid && source->standard_fields.sequence==f.sequence) {
                        // The Host observation belongs to this exact public
                        // report, not to a sensor measurement clock or a
                        // separately reconstructed protocol frame.
                        if(f.timestamp_ns!=source->standard_host_arrival_ns) {fail(Status::Error);return;}
                        consumed.timestamp_ns=source->standard_host_arrival_ns;
                        consumed.provenance=source->standard_provenance;
                        consumed.hid_sensor_sample_times=std::move(source->standard_sample_times);
                        if(!adopt_standard_fields(consumed,source->standard_description,
                            std::move(source->standard_fields.hid_report_fields),
                            require_standard_hid_?&source->standard_fields:nullptr)) {fail(Status::Error);return;}
                        source->standard_fields.valid=false;
                        {std::lock_guard l(mutex_);++stats_.standard_hid_consumed;}
                    } else if(!pair_) {
                        // Legacy test/adaptor sessions may still use their
                        // explicit internal projection. Formal sessions fail
                        // instead of silently bypassing the public HID input.
                        if(require_standard_hid_) {fail(Status::Error);return;}
                        {std::lock_guard l(mutex_);++stats_.legacy_input_fallback_frames;}
                    }
                    post(Frame{std::move(consumed),instance,observation_now(),origin});
                } catch(...) { fail(Status::Error); }
            },[this,source=s.get()] { source->ended(*this,false); },{},
            [this,instance,source=s.get()](const input::StandardHidInput& item) {
                if(options_.observation)options_.observation->standard_hid(instance,item);
                // Pair publishes its own combined standard HID report; member
                // reports must retain their source layout until composition.
                if(pair_)return;
                if(!item.report_descriptor) {fail(Status::Error);return;}
                if(source->standard_descriptor!=item.report_descriptor) {
                    input::GenericHidLayout layout;
                    const char* error{};
                    if(!input::GenericHidLayout::parse(*item.report_descriptor,layout,&error)) {
                        fail(Status::Error);return;
                    }
                    source->standard_layout=std::move(layout);
                    auto parsed=std::make_shared<input::HidInputDescription>(source->standard_layout.description());
                    parsed->semantic_extension_version=1;
                    source->standard_description=std::move(parsed);
                    source->standard_descriptor=item.report_descriptor;
                    source->standard_fingers.clear();
                    const auto& collections=source->standard_description->collections;
                    for(std::uint16_t index=0;index<collections.size();++index) {
                        const auto& finger=collections[index];
                        if(finger.usage_page!=0x0d || finger.usage!=0x22 || finger.parent>=collections.size())continue;
                        const auto& parent=collections[finger.parent];
                        if(parent.usage_page==0x0d && parent.usage==0x05)
                            source->standard_fingers.push_back(index);
                    }
                    source->standard_fields.touch.assign(source->standard_fingers.size(),{});
                }
                auto& decoded=source->standard_fields;
                decoded.buttons.resize(source->standard_description->buttons);
                decoded.axes.resize(source->standard_description->axes);
                decoded.hats.resize(source->standard_description->hats);
                if(!source->standard_layout.decode(item.input_report,decoded,item.host_arrival_ns,item.sequence) ||
                   !project_standard_touch(*source->standard_description,source->standard_fingers,
                       decoded.hid_report_fields,decoded.touch))
                    fail(Status::Error);
                else {
                    source->standard_sample_times=item.sensor_sample_times;
                    source->standard_host_arrival_ns=item.host_arrival_ns;
                    source->standard_provenance=item.provenance;
                }
            })) {
                {std::lock_guard l(mutex_);stats_.input_initialization_diagnostic=s->runtime.initialization_diagnostic();}
                fail(Status::Error); shutdown(); return Status::Error;
            }
            {std::lock_guard l(mutex_);stats_.active_drivers.emplace_back(s->runtime.selected_driver());sources_.push_back(std::move(s));}
        }
        const auto startup_failure=stats().failure;
        if(startup_failure!=Status::Ok) { fail(startup_failure); shutdown(); return startup_failure; }
    } catch(...) { fail(Status::Error); shutdown(); return Status::Error; }
    return Status::Ok;
}
bool Orchestrator::post(Event event) {
    std::lock_guard l(mutex_);
    if(!accepting_ || stats_.failure!=Status::Ok) return false;
    if(auto* live=std::get_if<Liveness>(&event); live && !events_.empty()) {
        if(auto* previous=std::get_if<Liveness>(&events_.back()); previous &&
           previous->source.instance==live->source.instance) {
            if(live->time>previous->time)*previous=*live;
            return true;
        }
    }
    if(events_.size()==options_.input_capacity) {
        stats_.failure=Status::Backpressure; accepting_=false;
        stats_.cancelled_events+=events_.size()+1; events_.clear(); changed_.notify_all(); return false;
    }
    if(std::holds_alternative<Frame>(event)) ++stats_.input_frames;
    events_.push_back(std::move(event));
    stats_.max_pending=std::max(stats_.max_pending,events_.size()); changed_.notify_all(); return true;
}
void Orchestrator::fail(Status s) {
    std::lock_guard l(mutex_);
    if(stats_.failure==Status::Ok) stats_.failure=s;
    accepting_=false; stats_.cancelled_events+=events_.size(); events_.clear(); changed_.notify_all();
}
bool Orchestrator::deliver(const core::UnifiedOutputFrame& frame,output::EventOrigin origin) {
    if(frame.deferred)return true;
    if(!frame.ordered_prefix.empty()) {
        for(const auto& preceding:frame.ordered_prefix)if(!deliver(preceding,origin))return false;
        auto final=frame;final.ordered_prefix.clear();return deliver(final,origin);
    }
    // Core has already consumed every source frame (including all IMU samples).
    // Eventless output is absolute state: under backpressure Output may replace
    // older analog snapshots only across identical button/hat state. Events,
    // digital transitions, per-sample sensor states and lifecycle releases remain ordered barriers.
    const auto policy=(frame.events.empty() && !frame.sensor_expiry_barrier && !frame.ordered_sensor_step) ?
        output::FramePolicy::Normal : output::FramePolicy::Barrier;
    if(options_.observation) {options_.observation->output_motion(frame,false);options_.observation->output_attempt(frame.sequence);}
    if(!origin.owner) origin=output_.capture_origin();
    auto admission=output_.enqueue(frame,policy,origin);
    if(admission.status==Status::Backpressure) {
        { std::lock_guard l(mutex_); ++stats_.retries; }
        const auto flushed=output_.flush(options_.delivery_timeout);
        if(flushed!=Status::Ok) { fail(flushed); return false; }
        if(options_.observation) options_.observation->output_attempt(frame.sequence);
        admission=output_.enqueue(frame,policy,origin);
    }
    if(admission.status!=Status::Ok) { fail(admission.status); return false; }
    if(options_.observation) options_.observation->output_motion(frame,true);
    return true;
}
void Orchestrator::wake_deadline(void* p) {
    auto& app=*static_cast<Orchestrator*>(p);
    try { app.post(Deadline{std::max(app.deadline_.load(),app.clock_.monotonic_time_ns()),app.generation_.load(),app.output_.capture_origin()}); }
    catch(...) { app.fail(Status::Error); }
}
void Orchestrator::rearm() {
    clock_.cancel_one_shot(this);
    // Join a prior callback before changing its immutable deadline token.
    clock_.quiesce_one_shot(this);
    ++generation_;
    const auto next=core_->next_deadline();
    deadline_=next.value_or(0);
    if(next && !clock_.arm_one_shot(*next,this,&Orchestrator::wake_deadline)) fail(Status::Unsupported);
}
void Orchestrator::run() noexcept {
    for(;;) {
        Event event;
        { std::unique_lock l(mutex_); changed_.wait(l,[&] { return stopping_ || stats_.failure!=Status::Ok || !events_.empty(); });
          if(stats_.failure!=Status::Ok) { l.unlock(); output_.cancel(); return; }
          if(events_.empty() && stopping_) return;
          event=std::move(events_.front()); events_.pop_front(); busy_=true; }
        try {
            std::optional<core::UnifiedOutputFrame> result;
            auto origin=output_.capture_origin();
            if(auto* f=std::get_if<Frame>(&event)) {
                origin=f->origin;
                const auto begin=observation_now();
                if(pair_) {
                    input::UnifiedPhysicalInputFrame paired;
                    const auto status=pair_->feed(f->instance,f->value,paired);
                    if(status==input::PairFeedStatus::InvalidSource || status==input::PairFeedStatus::OutOfOrder)
                        throw std::invalid_argument("invalid paired input source/order");
                    if(status==input::PairFeedStatus::Published) {
                        std::string error;
                        if(!pair_hid_output_)pair_hid_output_=input::StandardHidOutput::create(paired,&error);
                        input::StandardHidInput item;
                        if(!pair_hid_output_ || !pair_hid_output_->encode(paired,item,&error) ||
                           !item.report_descriptor)
                            throw std::runtime_error("paired standard HID encoding failed: "+error);
                        if(options_.observation)options_.observation->standard_hid(paired_instance_,item);
                        if(pair_standard_descriptor_!=item.report_descriptor) {
                            input::GenericHidLayout layout;
                            const char* parse_error{};
                            if(!input::GenericHidLayout::parse(*item.report_descriptor,layout,&parse_error))
                                throw std::runtime_error("paired standard HID declaration invalid");
                            pair_standard_layout_=std::move(layout);
                            auto parsed=std::make_shared<input::HidInputDescription>(pair_standard_layout_.description());
                            parsed->semantic_extension_version=1;
                            pair_standard_description_=std::move(parsed);
                            pair_standard_descriptor_=item.report_descriptor;
                        }
                        pair_standard_fields_.buttons.resize(pair_standard_description_->buttons);
                        pair_standard_fields_.axes.resize(pair_standard_description_->axes);
                        pair_standard_fields_.hats.resize(pair_standard_description_->hats);
                        paired.hid_sensor_sample_times=item.sensor_sample_times;
                        const auto legacy_description=paired.hid_description;
                        if(!pair_standard_layout_.decode(item.input_report,pair_standard_fields_,
                                                         item.host_arrival_ns,item.sequence) ||
                           !adopt_standard_fields(paired,pair_standard_description_,
                               std::move(pair_standard_fields_.hid_report_fields),&pair_standard_fields_) ||
                           !project_pair_buttons(paired,legacy_description))
                            throw std::runtime_error("paired standard HID report could not be consumed");
                        if(options_.observation && !options_.observation->accept_frame(paired))
                            throw std::runtime_error("paired profile capabilities not satisfied by combined HID report");
                        {std::lock_guard l(mutex_);++stats_.standard_hid_consumed;}
                        result=core_->process_ordered(paired,paired_instance_);
                    }
                } else result=core_->process_ordered(f->value,f->instance);
                if(options_.observation) options_.observation->core_duration(begin-f->enqueued,observation_now()-begin);
            }
            else if(auto* d=std::get_if<Disconnect>(&event)) {
                const auto key=pair_ ? core::SourceKey{pair_->logical_identity(),paired_instance_} : d->source;
                const auto* held=core_->input_state().find(key);
                const auto held_count=held ? std::count(held->current.buttons.begin(),held->current.buttons.end(),true) : 0;
                if(pair_) {
                    if(pair_->disconnect(d->source.instance)) {
                        pair_hid_output_.reset();
                        pair_standard_descriptor_.reset();pair_standard_description_.reset();pair_standard_fields_={};
                        result=core_->disconnect(key);
                    }
                } else result=core_->disconnect(d->source);
                // DeviceRuntime has isolated this terminal source. Preserve its
                // release through Output and allow other devices to continue.
                bool all_terminal=false;
                {
                    std::lock_guard l(mutex_);
                    processed_terminal_instances_.insert(d->source.instance);
                    if(pair_)processed_terminal_instances_.insert(paired_instance_);
                    all_terminal=pair_ || processed_terminal_instances_.size()==expected_source_count_;
                    if(result) {
                        ++stats_.core_disconnects;
                        stats_.core_held_buttons_before_disconnect+=held_count;
                        stats_.core_disconnect_sources_removed+=!core_->input_state().find(key);
                        stats_.core_disconnect_release_edges+=std::count_if(result->events.begin(),result->events.end(),[](const auto& e){
                            return !e.pressed && (e.kind==core::EventKind::Keyboard || e.kind==core::EventKind::MouseButton);
                        });
                    }
                    if(d->error) ++stats_.input_errors;
                }
                if(all_terminal && options_.observation)options_.observation->terminal();
            } else if(auto* t=std::get_if<Deadline>(&event)) {
                origin=t->origin;
                if(t->generation==generation_.load() && core_->next_deadline() &&
                   *core_->next_deadline()<=t->time && t->time>=core_->logical_time_ns()) {
                    result=core_->advance_time(t->time);
                    std::lock_guard l(mutex_); ++stats_.deadlines;
                }
            } else if(auto* live=std::get_if<Liveness>(&event)) {
                origin=live->origin;
                if(live->time>=core_->logical_time_ns()) {
                    if(const auto due=core_->next_deadline();due && *due<=live->time)result=core_->advance_time(live->time);
                    core_->confirm_source_liveness(live->source,live->time);
                }
            } else if(auto* profile=std::get_if<ProfileUpdate>(&event)) {
                try {
                    result=core_->replace_profile(std::move(profile->plan));
                    profile->completion.set_value(Status::Ok);
                } catch(const std::exception&) {
                    // Candidate preparation failed before Core's container swap.
                    // This is a Profile rejection, not a backend/session fault.
                    profile->completion.set_value(Status::Invalid);
                }
            }
            else result=core_->recalibrate_gyro();
            auto calibration_events=core_->take_calibration_events();
            if(!calibration_events.empty()){
                std::lock_guard l(mutex_);
                if(calibration_events_.size()+calibration_events.size()>256)
                    calibration_events_.erase(calibration_events_.begin(),
                        calibration_events_.begin()+std::min(calibration_events_.size(),calibration_events.size()));
                calibration_events_.insert(calibration_events_.end(),
                    std::make_move_iterator(calibration_events.begin()),
                    std::make_move_iterator(calibration_events.end()));
            }
            if(result) { { std::lock_guard l(mutex_); ++stats_.core_frames; } deliver(*result,origin); }
            rearm();
        } catch(const std::exception& e) {
            { std::lock_guard l(mutex_); stats_.core_failure_diagnostic=e.what(); }
            fail(Status::Error);
        } catch(...) {
            { std::lock_guard l(mutex_); stats_.core_failure_diagnostic="unknown serial executor exception"; }
            fail(Status::Error);
        }
        { std::lock_guard l(mutex_); busy_=false; changed_.notify_all(); }
    }
}
Status Orchestrator::replace_profile(core::BasicProfile p) {
    try { return replace_profile(core::compile_profile(std::move(p))); }
    catch(...) { return Status::Invalid; }
}
Status Orchestrator::replace_profile(core::CompiledPlan p) {
    ProfileUpdate update{std::move(p),{}};
    auto completion=update.completion.get_future();
    if(!post(std::move(update)))return Status::Closed;
    try {return completion.get();}
    catch(const std::future_error&) {return Status::Closed;}
}
Status Orchestrator::inspect_profile_routes(const core::CompiledPlan& plan) const {
    try {return output_.inspect_candidate(core::target_requirement_frame(plan));}
    catch(...) {return Status::Invalid;}
}
Status Orchestrator::recalibrate_gyro() {return post(RecalibrateGyro{}) ? Status::Ok : Status::Closed;}
std::vector<core::gyro_calibration::Event> Orchestrator::take_calibration_events() {
    std::lock_guard l(mutex_);
    auto events=std::move(calibration_events_);calibration_events_.clear();return events;
}
bool Orchestrator::control_source(std::uint64_t instance,std::uint32_t command,
                                  std::span<const std::uint8_t> payload) {
    if(pair_ && instance==paired_instance_ && command==2 && payload.size()==2) {
        bool ok=sources_.size()==2;
        const bool detached=std::any_of(sources_.begin(),sources_.end(),[](const auto& s){return s->terminal_posted.load();});
        const std::array<std::uint8_t,2> zero{};
        for(auto& source:sources_) {
            if(source->terminal_posted.load()){ok=false;continue;}
            if(!source->runtime.control(command,detached ? std::span<const std::uint8_t>(zero):payload))ok=false;
        }
        if(!ok && !detached && (payload[0] || payload[1]))
            for(auto& source:sources_)if(!source->terminal_posted.load())source->runtime.control(command,zero);
        return ok;
    }
    for(auto& source:sources_)
        if(source->endpoint.instance==instance && !source->terminal_posted.load())
            return source->runtime.control(command,payload);
    return false;
}
void Orchestrator::cancel() {
    {std::lock_guard l(mutex_);if(!active_) return;}
    fail(Status::Cancelled);
    // Close Output's native-operation gate now, not only after Input/Core join.
    // An already entered native call may finish; its pending suffix must not run.
    output_.cancel();
}
Status Orchestrator::synchronize(std::chrono::milliseconds timeout) {
    if(timeout.count()<0) return Status::Invalid;
    { std::unique_lock l(mutex_);
      if(!active_) return last_close_;
      if(!changed_.wait_for(l,timeout,[&] { return (!busy_ && events_.empty()) || stats_.failure!=Status::Ok; })) return Status::Timeout;
      if(stats_.failure!=Status::Ok) return stats_.failure; }
    const auto result=output_.flush(timeout);
    // Timeout here is an observation, not permission to replay an accepted
    // frame. Backend errors are terminal; the Output worker owns its prefix.
    if(result!=Status::Ok && result!=Status::Timeout) fail(result);
    return result;
}
Status Orchestrator::shutdown() {
    if(!active_) return last_close_;
    { std::lock_guard l(mutex_); accepting_=false; }
    // Reader and protocol timers quiesce before Core's last release.
    for(auto& s:sources_) {
        s->runtime.close();
        std::lock_guard l(mutex_);
        stats_.runtime_accepted+=s->runtime.accepted_reports();
        stats_.runtime_native_accepted+=s->runtime.accepted_native_states();
        stats_.runtime_decode_failures+=s->runtime.decode_failures();
        stats_.runtime_protocol_work_failures+=s->runtime.protocol_work_failures();
        if(!s->runtime.protocol_diagnostic().empty())
            stats_.protocol_diagnostics.push_back("source_instance="+std::to_string(s->endpoint.instance)+" "+s->runtime.protocol_diagnostic());
    }
    clock_.cancel_one_shot(this); clock_.quiesce_one_shot(this); ++generation_;
    { std::lock_guard l(mutex_); stopping_=true; changed_.notify_all(); }
    if(executor_.joinable()) executor_.join();
    clock_.cancel_one_shot(this); clock_.quiesce_one_shot(this); ++generation_; deadline_=0;
    const auto failure=stats().failure;
    if(failure!=Status::Ok){std::lock_guard l(mutex_);stats_.failure=failure;}
    if(failure==Status::Ok) {
        try {
            auto final=core_->shutdown();
            { std::lock_guard l(mutex_); stats_.core_shutdown_called=true;
              stats_.core_sources_after_shutdown=core_->input_state().sources().size(); }
            last_close_=output_.finish(std::move(final),options_.delivery_timeout);
        }
        catch(...) { last_close_=Status::Error; output_.shutdown(output::ShutdownMode::Cancel,options_.delivery_timeout); }
    } else { output_.shutdown(output::ShutdownMode::Cancel,options_.delivery_timeout); last_close_=failure; }
    // Publish removal under the stats lock; destroy already-closed sources outside it.
    decltype(sources_) retired;
    { std::lock_guard l(mutex_); stats_.final_release_delivered=last_close_==Status::Ok; active_=false;retired=std::move(sources_); }
    processed_terminal_instances_.clear();expected_source_count_=0;core_.reset();pair_.reset();pair_hid_output_.reset();pair_standard_descriptor_.reset();
    pair_standard_description_.reset();pair_standard_fields_={};paired_instance_=0; return last_close_;
}
bool Orchestrator::source_terminal(std::uint64_t instance) const {
    std::lock_guard lock(mutex_);
    return processed_terminal_instances_.contains(instance);
}
AppStats Orchestrator::stats() const {
    std::lock_guard l(mutex_);
    auto snapshot=stats_;
    // Input maintenance can fail while the report stream is silent. Let the
    // existing owner/supervisor observe it without waiting for another report.
    for(const auto& s:sources_)if(s->runtime.protocol_work_failures()&&snapshot.failure==Status::Ok)snapshot.failure=Status::Error;
    // The asynchronous Runtime may fail after enqueue returned Ok. Expose
    // that terminal result even while input is quiet; never call it delivered.
    const auto backend=output_.stats().failure.status;
    if(snapshot.failure==Status::Ok && backend!=Status::Ok) snapshot.failure=backend;
    return snapshot;
}
} // namespace mapper::app
