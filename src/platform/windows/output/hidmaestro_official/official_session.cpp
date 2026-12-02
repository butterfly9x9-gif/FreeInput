#define NOMINMAX
#include <Windows.h>
#include "platform/windows/output/hidmaestro_official/official_session.h"
#include "core/core.h"
#include "input/generic_hid.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>
#include <stdexcept>

namespace mapper::platform::windows::output::official {
std::vector<core::HidOutputValue> required_targets(const core::CompiledPlan& plan) {
    const auto add=[&](const core::BasicBinding& binding,const core::TargetReference& target) {
        if(!target.hid)
            throw std::invalid_argument("official Profile output binding "+std::to_string(binding.id)+
                " requires a profile-addressed HID target; numbered/desktop target found");
    };
    for(const auto& binding:plan.configuration().bindings) {
        if(!binding.enabled)continue;
        if(binding.target.kind==core::TargetKind::Keyboard || binding.target.kind==core::TargetKind::MouseButton ||
           binding.target.kind==core::TargetKind::MouseWheel || binding.target.kind==core::TargetKind::MouseMotion || binding.target.kind==core::TargetKind::Action) {
            if(binding.target.hid)throw std::invalid_argument("desktop binding has a HID target");
        } else add(binding,binding.target);
        if(binding.gyro && binding.gyro->joystick_mapping)
            add(binding,binding.gyro->joystick_y_target);
    }
    const auto demand=core::target_requirement_frame(plan);
    if(!demand.buttons.empty() || !demand.axes.empty() || !demand.hats.empty())
        throw std::invalid_argument("official Profile output requires profile-addressed HID targets");
    return demand.hid_fields;
}
namespace {
bool unsigned_stick_field(std::string_view profile,std::uint16_t page,std::uint16_t usage) {
    if(page!=1)return false;
    const bool sony=profile=="dualsense-edge" || profile=="dualshock-4-v2";
    const bool switch2=profile=="switch2-pro-controller-composite" ||
        profile=="switch2-pro-controller-composite-source-follow";
    const bool xbox_or_switch=profile=="xbox-360-wired" || profile=="xbox-one-original" ||
        profile=="switch-pro" || profile=="switch-pro-source-follow";
    return (switch2 && (usage==0x30 || usage==0x31 || usage==0x33 || usage==0x35)) ||
           (sony && (usage==0x30 || usage==0x31 || usage==0x32 || usage==0x35)) ||
           (xbox_or_switch && (usage==0x30 || usage==0x31 || usage==0x33 || usage==0x34));
}
template<class T> T symbol(HMODULE module,const char* name) {
    auto p=GetProcAddress(module,name);
    if(!p)throw std::runtime_error(std::string("official SDK bridge export missing: ")+name);
    return reinterpret_cast<T>(p);
}
std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> parts;std::istringstream in(s);std::string part;
    while(std::getline(in,part,'|'))parts.push_back(std::move(part));
    return parts;
}
std::vector<core::HidCollectionSelector> path(const mapper::input::HidInputDescription& d,std::uint16_t link) {
    std::vector<core::HidCollectionSelector> result;
    for(std::size_t guard=0;link!=UINT16_MAX && guard<d.collections.size();++guard) {
        if(link>=d.collections.size())throw std::invalid_argument("target HID collection chain invalid");
        const auto& c=d.collections[link];result.push_back({c.usage_page,c.usage,c.instance});link=c.parent;
    }
    std::reverse(result.begin(),result.end());return result;
}
}
Bridge::Bridge(const std::filesystem::path& dll,const std::filesystem::path& custom_dir) {
    const auto module=LoadLibraryW(dll.c_str());
    if(!module)throw std::runtime_error("official HIDMaestro NativeAOT bridge could not load");
    try {
        const auto version=symbol<int(*)()>(module,"mapper_hm203_version");
        if(version()!=20009)throw std::runtime_error("official HIDMaestro bridge ABI/version mismatch");
        count_=symbol<decltype(count_)>(module,"mapper_hm203_count");
        catalog_directory_=symbol<decltype(catalog_directory_)>(module,"mapper_hm203_catalog_directory");
        entry_=symbol<decltype(entry_)>(module,"mapper_hm203_entry");
        descriptor_=symbol<decltype(descriptor_)>(module,"mapper_hm203_descriptor");
        can_control_=symbol<decltype(can_control_)>(module,"mapper_hm203_can_control");
        open_=symbol<decltype(open_)>(module,"mapper_hm203_open");
        submit_=symbol<decltype(submit_)>(module,"mapper_hm203_submit");
        close_=symbol<decltype(close_)>(module,"mapper_hm203_close");
        last_error_=symbol<decltype(last_error_)>(module,"mapper_hm203_last_error");
        motion_status_=symbol<decltype(motion_status_)>(module,"mapper_hm203_motion_status");
        feedback_sink_=symbol<decltype(feedback_sink_)>(module,"mapper_hm203_feedback_sink");
        feedback_snapshot_=symbol<decltype(feedback_snapshot_)>(module,"mapper_hm203_feedback_snapshot");
        module_=module;
        const auto directory=custom_dir.u8string();
        const auto text=std::string(directory.begin(),directory.end());
        if(catalog_directory_(text.empty()?nullptr:text.c_str())!=0)
            throw std::runtime_error("official/custom Profile directory rejected by SDK");
    }catch(...) {FreeLibrary(module);throw;}
}
Bridge::~Bridge(){if(module_)FreeLibrary(static_cast<HMODULE>(module_));}
void Bridge::feedback_sink(void (*sink)(int,std::uint8_t,std::uint8_t,void*),void* context) const {
    feedback_sink_(sink,context);
}
Bridge::FeedbackCounts Bridge::feedback_counts() const {
    FeedbackCounts counts;
    if(feedback_snapshot_(&counts.raw,&counts.decoded,&counts.converted)!=0)
        throw std::runtime_error("official SDK feedback snapshot failed");
    return counts;
}
std::vector<CatalogEntry> Bridge::catalog() const {
    const int n=count_();if(n<0 || n>10000)throw std::runtime_error("official profile catalog unavailable");
    std::vector<CatalogEntry> result;result.reserve(n);
    for(int i=0;i<n;++i) {
        char bytes[1024]{};const int size=entry_(i,bytes,sizeof(bytes));
        if(size<=0 || size>=sizeof(bytes))throw std::runtime_error("official profile entry unavailable");
        const auto v=split({bytes,static_cast<std::size_t>(size)});
        if(v.size()!=8)throw std::runtime_error("official profile entry format invalid");
        result.push_back({v[0],v[1],v[3],v[7],v[2]=="1",static_cast<unsigned>(std::stoul(v[4])),
            static_cast<unsigned>(std::stoul(v[5])),v[6]=="1"});
    }
    return result;
}
std::vector<std::uint8_t> Bridge::descriptor(std::size_t index) const {
    if(index>10000)throw std::invalid_argument("profile index out of range");
    const int size=descriptor_(static_cast<int>(index),nullptr,0);
    if(size<=0 || size>65535)throw std::runtime_error("profile has no usable HID descriptor");
    std::vector<std::uint8_t> bytes(size);
    if(descriptor_(static_cast<int>(index),bytes.data(),size)!=size)
        throw std::runtime_error("profile HID descriptor changed during read");
    return bytes;
}
int Bridge::can_control(std::size_t index,std::uint16_t page,std::uint16_t usage,int kind) const {
    if(index>10000)return -1;
    return can_control_(static_cast<int>(index),page,usage,kind);
}
int Bridge::open(int slot,const std::string& id,const std::string& custom_dir,bool authorized) const {
    return open_(slot,id.c_str(),custom_dir.empty()?nullptr:custom_dir.c_str(),authorized?1:0);
}
int Bridge::submit(int slot,const std::vector<Field>& fields,const std::vector<SensorSample>& samples,bool reset_motion_history) const {
    return submit_(slot,fields.data(),static_cast<int>(fields.size()),samples.data(),static_cast<int>(samples.size()),reset_motion_history?1:0);
}
int Bridge::close(int slot) const {return close_(slot);}
std::string Bridge::last_error() const {
    char bytes[2048]{};const int size=last_error_(bytes,sizeof(bytes));
    return size>=0 && size<sizeof(bytes) ? std::string(bytes,static_cast<std::size_t>(size)) : "SDK error unavailable";
}
std::string Bridge::motion_status(int slot) const {
    char bytes[512]{};const int size=motion_status_(slot,bytes,sizeof(bytes));
    return size>=0 && size<static_cast<int>(sizeof(bytes))?std::string(bytes):std::string{};
}
Session::Session(std::shared_ptr<Bridge> bridge,std::string profile,std::string custom_dir,int slot,bool authorized,
                 std::vector<core::HidOutputValue> required_targets,std::string mapping_detail)
    :bridge_(std::move(bridge)),profile_(std::move(profile)),custom_dir_(std::move(custom_dir)),slot_(slot),
     authorized_(authorized),required_targets_(std::move(required_targets)),mapping_detail_(std::move(mapping_detail)) {
    if(!bridge_ || profile_.empty())throw std::invalid_argument("official profile and bridge required");
}
mapper::output::Status Session::inspect() {
    try {
        const auto entries=bridge_->catalog();
        const auto it=std::find_if(entries.begin(),entries.end(),[&](const auto& e){return e.id==profile_;});
        if(it==entries.end() || !it->deployable) {error_="profile missing or not deployable";return mapper::output::Status::Unsupported;}
        type_=it->type;
        catalog_index_=static_cast<std::size_t>(it-entries.begin());
        mapper::input::GenericHidLayout layout;const char* parse_error{};
        const auto bytes=bridge_->descriptor(static_cast<std::size_t>(it-entries.begin()));
        if(!mapper::input::GenericHidLayout::parse(bytes,layout,&parse_error)) {
            error_=std::string("profile descriptor cannot be addressed: ")+(parse_error?parse_error:"unknown");
            return mapper::output::Status::Unsupported;
        }
        description_=layout.description();
        core::UnifiedOutputFrame neutral;neutral.valid=true;neutral.hid_fields=required_targets_;
        (void)convert(neutral); // reject impossible field bindings before SDK CreateController
        return mapper::output::Status::Ok;
    }catch(const std::exception& e) {error_=e.what();return mapper::output::Status::Unsupported;}
}
mapper::output::Status Session::open() {
    if(opened_)return mapper::output::Status::Invalid;
    if(!authorized_) {error_="official SDK system-maintenance authorization missing";return mapper::output::Status::Unsupported;}
    const auto inspected=inspect();if(inspected!=mapper::output::Status::Ok)return inspected;
    try {
        const int result=bridge_->open(slot_,profile_,custom_dir_,authorized_);
        if(result) {error_="official SDK CreateController refused, code="+std::to_string(result)+" "+bridge_->last_error();return mapper::output::Status::Error;}
        opened_=true;cancelled_=false;return mapper::output::Status::Ok;
    }catch(const std::exception& e) {error_=e.what();return mapper::output::Status::Error;}
}
mapper::output::Capabilities Session::capabilities() const {
    return {mapper::output::family(mapper::output::Family::HidFields),65536,65536,65536};
}
std::vector<Bridge::Field> Session::convert(const core::UnifiedOutputFrame& frame) const {
    if(!frame.valid || !frame.buttons.empty() || !frame.axes.empty() || !frame.hats.empty() || !frame.events.empty())
        throw std::invalid_argument("official profile route contains fields outside selected HID target family");
    std::vector<Bridge::Field> result;result.reserve(frame.hid_fields.size());
    for(const auto& target:frame.hid_fields) {
        if(target.target.slot!=slot_)throw std::invalid_argument("virtual profile slot mismatch");
        const auto& touch=target.target.field;
        if(touch.report_id==0 && touch.occurrence==0 && touch.collection_path.size()==2 &&
           touch.collection_path[0]==core::HidCollectionSelector{0x0d,0x05,0} &&
           touch.collection_path[1].usage_page==0x0d && touch.collection_path[1].usage==0x22 &&
           touch.collection_path[1].instance<=1 &&
           ((touch.usage_page==0x0d && touch.usage==0x42 && target.kind==core::HidOutputKind::Button) ||
            (target.kind==core::HidOutputKind::Axis &&
             ((touch.usage_page==0x0d && touch.usage==0x51) ||
              (touch.usage_page==0x01 && (touch.usage==0x30 || touch.usage==0x31)))))) {
            // Sony's touch packet is not declared as writable descriptor
            // fields. This is an explicit SDK capability, addressed by
            // standard Digitizers/Generic Desktop identities per finger.
            const int kind=6+touch.collection_path[1].instance;
            if(bridge_->can_control(catalog_index_,touch.usage_page,touch.usage,kind)!=1)
                throw std::invalid_argument("official SDK cannot control this touch component");
            const float normalized=target.kind==core::HidOutputKind::Button ?
                (target.value?1.f:0.f) : float((double(target.value)+32768.)/65535.);
            if(!std::isfinite(normalized) || normalized<0 || normalized>1)
                throw std::invalid_argument("touch component outside normalized range");
            result.push_back({touch.usage_page,touch.usage,kind,target.value,normalized});
            continue;
        }
        if(target.kind==core::HidOutputKind::Sensor) {
            // Calibrated SDK motion is an output capability, not a field in
            // the virtual controller's HID Report Descriptor. Keep that
            // distinction explicit and reject every other synthetic target.
            const auto& f=target.target.field;
            const bool gyro=f.usage>=0x457 && f.usage<=0x459;
            const bool accel=f.usage>=0x453 && f.usage<=0x455;
            if(f.usage_page!=0x20 || (!gyro && !accel) || f.report_id || f.occurrence ||
               f.collection_path!=std::vector<core::HidCollectionSelector>{{0x20,gyro?std::uint16_t{0x76}:std::uint16_t{0x73},0}} ||
               bridge_->can_control(catalog_index_,f.usage_page,f.usage,4)!=1)
                throw std::invalid_argument("official SDK cannot control this calibrated motion component");
            result.push_back({f.usage_page,f.usage,4,target.value,float(double(target.value)/1'000'000.0)});
            continue;
        }
        std::uint16_t occurrence=0;const mapper::input::HidInputField* found{};
        for(const auto& f:description_.fields) {
            if(f.usage_page!=target.target.field.usage_page || f.usage!=target.target.field.usage ||
               f.report_id!=target.target.field.report_id || path(description_,f.link_collection)!=target.target.field.collection_path)
                continue;
            if(occurrence++==target.target.field.occurrence){found=&f;break;}
        }
        if(!found)throw std::invalid_argument("virtual HID field identity not in selected descriptor");
        if(target.kind==core::HidOutputKind::Button && found->usage_page==0xff00 &&
           found->usage==0x21 && found->variable && !found->relative && found->bit_size==1) {
            // The SDK ButtonMap explicitly maps semantic button bits into
            // this descriptor's repeated vendor bit run (DSE paddles/Fn).
            const auto ordinal=target.target.field.occurrence;
            if(bridge_->can_control(catalog_index_,0xff00,ordinal,5)!=1)
                throw std::invalid_argument("official SDK cannot control this vendor button instance");
            result.push_back({0xff00,ordinal,5,target.value,target.value?1.f:0.f});
            continue;
        }
        if(std::count_if(description_.fields.begin(),description_.fields.end(),[&](const auto& field){
            return field.usage_page==found->usage_page && field.usage==found->usage;
        })>1)
            throw std::invalid_argument("official high-level Submit API cannot distinguish repeated Usage across Report IDs/Collections");
        const auto kind=target.kind==core::HidOutputKind::Button?1:target.kind==core::HidOutputKind::Hat?3:2;
        if((target.kind==core::HidOutputKind::RelativeAxis)!=found->relative && kind==2)
            throw std::invalid_argument("relative/absolute target HID axis kind mismatch");
        if(type_=="mouse") {
            if(!((kind==1 && found->usage_page==9 && found->usage<=32) ||
                 (kind==2 && found->usage_page==1 && (found->usage==0x30 || found->usage==0x31 || found->usage==0x38))))
                throw std::invalid_argument("official mouse SubmitMouse cannot address this descriptor field");
        } else if(type_=="keyboard") {
            if(kind!=1 || !((found->usage_page==7 && found->usage>=4 && found->usage<=231) || found->usage_page==0x0c))
                throw std::invalid_argument("official keyboard/consumer API cannot address this descriptor field");
        } else if(!((kind==1 && found->usage_page==9 && found->usage<=32) ||
                    (kind==2 && (found->usage_page==1 || found->usage_page==2) && !found->relative) ||
                    (kind==3 && found->usage_page==1 && found->usage==0x39)))
            throw std::invalid_argument("official SubmitState cannot address this descriptor field");
        if(kind==1 && found->usage_page==9 && found->usage>32)
            throw std::invalid_argument("official 32-bit button mask cannot address this button");
        if(bridge_->can_control(catalog_index_,found->usage_page,found->usage,kind)!=1)
            throw std::invalid_argument("official SDK cannot control this Profile field");
        std::int32_t value=target.value;
        if(kind==3) {
            // Core Hats are 4-bit direction masks. The SDK's HatRaw is the
            // descriptor's octant value; zero in Core means neutral, not up.
            constexpr std::array<std::uint8_t,8> masks{1,3,2,6,4,12,8,9};
            if(!value) {
                if(!found->has_null || found->logical_max>=((std::int64_t{1}<<found->bit_size)-1))
                    throw std::invalid_argument("virtual Hat has no representable neutral value");
                value=static_cast<std::int32_t>(found->logical_max+1);
            } else {
                const auto it=std::find(masks.begin(),masks.end(),value);
                if(it==masks.end() || found->logical_max-found->logical_min+1!=8)
                    throw std::invalid_argument("virtual Hat cannot represent Core direction mask");
                value=static_cast<std::int32_t>(found->logical_min+(it-masks.begin()));
            }
        }
        // Core expresses every stick as signed displacement around zero.
        // The five official personas expose unsigned stick fields; their
        // zero Core value must submit SDK center, never SDK minimum. Trigger
        // fields retain their independent unipolar conversion.
        const bool unsigned_stick=kind==2 && type_=="gamepad" && found->logical_min==0 &&
            unsigned_stick_field(profile_,found->usage_page,found->usage);
        const auto normalized=(found->logical_min<0 || unsigned_stick) ?
            float((double(value)+32768.)/65535.) : float(double(value)/32767.);
        if(unsigned_stick && (value<-32768 || value>32767))
            throw std::invalid_argument("virtual stick Core value outside signed axis range: profile="+profile_+
                " slot="+
                std::to_string(slot_)+" usage="+std::to_string(found->usage)+
                " core_value="+std::to_string(value)+" mapping="+mapping_detail_);
        if(kind==2 && type_!="mouse" && (!std::isfinite(normalized) || normalized<0 || normalized>1))
            throw std::invalid_argument("target axis value outside normalized SDK range: profile="+profile_+
                " slot="+std::to_string(slot_)+" page="+std::to_string(found->usage_page)+
                " usage="+std::to_string(found->usage)+" report="+std::to_string(found->report_id)+
                " core_value="+std::to_string(value)+" sdk_normalized="+std::to_string(normalized)+
                " sdk_range=[0,1] descriptor_range=["+std::to_string(found->logical_min)+","+
                std::to_string(found->logical_max)+"] mapping="+mapping_detail_);
        result.push_back({found->usage_page,found->usage,kind,value,normalized});
    }
    return result;
}
std::vector<Bridge::SensorSample> Session::convert_samples(const core::UnifiedOutputFrame& frame) const {
    std::vector<Bridge::SensorSample> result;result.reserve(frame.hid_sensor_samples.size());
    for(const auto& sample:frame.hid_sensor_samples) {
        if(sample.target.slot!=slot_ || sample.source_id[6]>3 ||
           std::none_of(frame.hid_fields.begin(),frame.hid_fields.end(),[&](const auto& field){
               return field.target==sample.target && field.kind==core::HidOutputKind::Sensor;
           })) throw std::invalid_argument("timed sensor sample has no mapped target field");
        const auto& s=sample.source_id;
        const auto lo=std::uint64_t(s[0])|(std::uint64_t(s[1])<<16)|
                      (std::uint64_t(s[2])<<32)|(std::uint64_t(s[3])<<48);
        const auto hi=std::uint64_t(s[4])|(std::uint64_t(s[5])<<16)|(std::uint64_t(s[6])<<32);
        const auto measurement=sample.measurement_time;
        result.push_back({sample.target.field.usage_page,sample.target.field.usage,sample.micro_si,
            sample.timestamp_ns,sample.host_arrival_ns,measurement?measurement->second:0,
            measurement?measurement->first:0,lo,hi,sample.source_instance,
            sample.source_report_sequence,sample.sample_ordinal,
            static_cast<std::uint8_t>(sample.time_basis),sample.matched_si,sample.matched_interval,
            sample.motion_id,sample.trajectory_segment});
    }
    return result;
}
mapper::output::Status Session::submit_delivery(const mapper::output::Delivery& d) {
    if(!opened_)return mapper::output::Status::Closed;
    if(cancelled_)return mapper::output::Status::Cancelled;
    try {
        const auto fields=convert(d.frame);
        const auto samples=convert_samples(d.frame);
        const auto& resets=d.frame.reset_sensor_history_slots;
        const bool reset=std::find(resets.begin(),resets.end(),slot_)!=resets.end();
        const auto result=bridge_->submit(slot_,fields,samples,reset);
        if(result) {error_="official SDK Submit rejected, code="+std::to_string(result)+" "+bridge_->last_error();return mapper::output::Status::Error;}
        return mapper::output::Status::Ok;
    }catch(const std::exception& e) {error_=e.what();return mapper::output::Status::Unsupported;}
}
mapper::output::Status Session::inspect_targets(const std::vector<core::HidOutputValue>& fields) const {
    if(!opened_)return mapper::output::Status::Closed;
    try {
        core::UnifiedOutputFrame neutral;neutral.valid=true;neutral.hid_fields=fields;
        (void)convert(neutral);
        return mapper::output::Status::Ok;
    }catch(...) {return mapper::output::Status::Unsupported;}
}
mapper::output::Status Session::drain(std::chrono::milliseconds) {return opened_?mapper::output::Status::Ok:mapper::output::Status::Closed;}
void Session::cancel() noexcept {cancelled_=true;}
void Session::close() noexcept {
    if(!opened_)return;
    try {motion_summary_=bridge_->motion_status(slot_);}catch(...) {}
    const auto result=bridge_->close(slot_);
    if(result)error_="official SDK neutral/close failed, code="+std::to_string(result)+" "+bridge_->last_error();
    opened_=false;
}
GroupSession::GroupSession(std::vector<std::shared_ptr<Session>> sessions):sessions_(std::move(sessions)) {
    if(sessions_.empty())throw std::invalid_argument("official output group needs at least one profile");
    std::vector<int> slots;
    for(const auto& s:sessions_) {if(!s || std::find(slots.begin(),slots.end(),s->slot())!=slots.end())
        throw std::invalid_argument("duplicate official output slot");slots.push_back(s->slot());}
}
mapper::output::Status GroupSession::open() {
    if(opened_)return mapper::output::Status::Invalid;
    for(const auto& s:sessions_)if(const auto status=s->open();status!=mapper::output::Status::Ok) {
        for(const auto& prior:sessions_) {if(prior==s)break;prior->close();}
        return status;
    }
    opened_=true;return mapper::output::Status::Ok;
}
mapper::output::Capabilities GroupSession::capabilities() const {
    return {mapper::output::family(mapper::output::Family::HidFields),65536,65536,65536};
}
mapper::output::Status GroupSession::submit_delivery(const mapper::output::Delivery& d) {
    if(!opened_)return mapper::output::Status::Closed;
    for(const auto& field:d.frame.hid_fields) {
        if(std::none_of(sessions_.begin(),sessions_.end(),[&](const auto& s){return s->slot()==field.target.slot;}))
            return mapper::output::Status::Unsupported;
    }
    for(const auto& sample:d.frame.hid_sensor_samples)
        if(std::none_of(sessions_.begin(),sessions_.end(),[&](const auto& s){return s->slot()==sample.target.slot;}))
            return mapper::output::Status::Unsupported;
    for(const auto& s:sessions_) {
        auto split=d;split.frame.hid_fields.clear();split.frame.hid_sensor_samples.clear();
        for(const auto& field:d.frame.hid_fields)if(field.target.slot==s->slot())split.frame.hid_fields.push_back(field);
        for(const auto& sample:d.frame.hid_sensor_samples)if(sample.target.slot==s->slot())split.frame.hid_sensor_samples.push_back(sample);
        const auto status=s->submit_delivery(split);
        if(status!=mapper::output::Status::Ok)return status;
    }
    return mapper::output::Status::Ok;
}
mapper::output::Status GroupSession::inspect_targets(const std::vector<core::HidOutputValue>& fields) const {
    if(!opened_)return mapper::output::Status::Closed;
    for(const auto& field:fields)if(std::none_of(sessions_.begin(),sessions_.end(),
        [&](const auto& session){return session->slot()==field.target.slot;}))
        return mapper::output::Status::Unsupported;
    for(const auto& session:sessions_) {
        std::vector<core::HidOutputValue> selected;
        for(const auto& field:fields)if(field.target.slot==session->slot())selected.push_back(field);
        const auto status=session->inspect_targets(selected);
        if(status!=mapper::output::Status::Ok)return status;
    }
    return mapper::output::Status::Ok;
}
mapper::output::Status GroupSession::drain(std::chrono::milliseconds timeout) {
    for(const auto& s:sessions_)if(const auto status=s->drain(timeout);status!=mapper::output::Status::Ok)return status;
    return mapper::output::Status::Ok;
}
void GroupSession::cancel() noexcept {for(const auto& s:sessions_)s->cancel();}
void GroupSession::close() noexcept {
    for(auto it=sessions_.rbegin();it!=sessions_.rend();++it)(*it)->close();opened_=false;
}
std::string GroupSession::diagnostic() const {
    std::string text;
    for(const auto& s:sessions_)if(!s->diagnostic().empty())text+="slot="+std::to_string(s->slot())+" "+s->diagnostic()+";";
    return text;
}
std::string GroupSession::motion_summary() const {
    std::string text;
    for(const auto& s:sessions_)if(!s->motion_summary().empty())text+=s->motion_summary()+";";
    return text;
}
}
