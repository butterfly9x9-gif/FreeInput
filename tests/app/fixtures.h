#include "input/standard_hid_output.h"
#pragma once
#include "app/orchestrator.h"
#include "input/generic_hid.h"
#include "input/protocols/ps5_dse.h"
#include <atomic>
#include <map>
#include <stdexcept>

namespace mapper::app::test {
inline void check(bool v,const char* message) { if(!v) throw std::runtime_error(message); }
constexpr std::uint64_t ms=1'000'000;
// Virtual time and one-shot callbacks: no sleeps or system clock are used to
// test mapping deadlines/integration. Same PlatformServices API as production.
struct Clock final : input::PlatformServices {
    struct Timer {std::uint64_t at; DeadlineCallback callback;};
    mutable std::mutex mutex;
    std::map<void*,Timer> timers;
    std::uint64_t now{};
    std::uint64_t monotonic_time_ns() const override { std::lock_guard l(mutex); return now; }
    bool arm_one_shot(std::uint64_t at,void* p,DeadlineCallback cb) override {
        std::lock_guard l(mutex); timers.insert_or_assign(p,Timer{at,cb}); return true;
    }
    void cancel_one_shot(void* p) noexcept override { std::lock_guard l(mutex); timers.erase(p); }
    void fire(std::uint64_t at) {
        std::vector<std::pair<void*,DeadlineCallback>> callbacks;
        { std::lock_guard l(mutex); now=at;
          for(auto it=timers.begin();it!=timers.end();) {
              if(it->second.at<=at) { callbacks.push_back({it->first,it->second.callback}); it=timers.erase(it); }
              else ++it;
          } }
        for(auto [p,cb]:callbacks) cb(p);
    }
    bool empty() {std::lock_guard l(mutex);return timers.empty();}
};
struct Transport final : input::DeviceTransport {
    Receive callback{}; void* context{};
    bool opened{}, reading{}, reject_open{};
    unsigned feature_reads{}, feature_writes{}, output_writes{};
    std::array<std::uint8_t,64> calibration{};
    bool has_calibration{};
    bool open(const input::PlatformDeviceLocator&) override {return opened=!reject_open;}
    void close() noexcept override {opened=reading=false;}
    int get_feature(std::span<std::uint8_t> b) override {
        ++feature_reads;if(!has_calibration) return -1;
        const auto n=std::min(b.size(),calibration.size());std::copy_n(calibration.begin(),n,b.begin());return static_cast<int>(n);
    }
    int send_feature(std::span<const std::uint8_t> b) override {++feature_writes;return static_cast<int>(b.size());}
    int write(std::span<const std::uint8_t> b) override {++output_writes;return static_cast<int>(b.size());}
    bool start_receiving(void* p,Receive cb) override {context=p;callback=cb;return reading=true;}
    void stop_receiving() noexcept override {reading=false;}
    bool arm_report_wait() override {return true;}
    input::ReportWaitStatus wait_next_report(input::OwnedRawReport&,std::uint32_t) override {return input::ReportWaitStatus::Timeout;}
    void finish_report_wait() noexcept override {}
    void cancel_report_wait() noexcept override {}
    void emit(std::span<const std::uint8_t> b,std::uint64_t time,std::uint64_t seq) {
        check(reading,"reader not running"); callback(context,{input::TransportEventKind::Report,{b,time,seq}});
    }
    void end(bool error=false) {
        check(reading,"end closed stream"); callback(context,{error ? input::TransportEventKind::Error : input::TransportEventKind::Disconnected,{}});
    }
};
struct Sink final : output::SessionAdapter {
    std::vector<output::Delivery> deliveries;
    std::mutex mutex;
    std::condition_variable changed;
    bool block{}, entered{}, cancelled{}, opened{}, reject_open{}, fail_submit{};
    unsigned closes{};
    output::Status open() override {cancelled=false;return (opened=!reject_open) ? output::Status::Ok : output::Status::Error;}
    output::Capabilities capabilities() const override {output::Capabilities c{output::all_families,128,32,8};c.guarded_events=true;return c;}
    output::Status submit_delivery(const output::Delivery& d) override {
        std::unique_lock l(mutex); entered=true;changed.notify_all();
        changed.wait(l,[&]{return !block || cancelled;});
        if(cancelled) return output::Status::Cancelled;
        if(fail_submit) return output::Status::Error;
        auto forwarded=d;
        std::erase_if(forwarded.frame.events,[&](const auto& e) {auto decision=d.control.before(e);if(decision.status!=output::Status::Ok) throw std::runtime_error("delivery policy failure");if(decision.submit) d.control.complete(e,output::Status::Ok);return !decision.submit;});
        deliveries.push_back(std::move(forwarded));return output::Status::Ok;
    }
    output::Status drain(std::chrono::milliseconds) override {return output::Status::Ok;}
    void cancel() noexcept override {std::lock_guard l(mutex);cancelled=true;changed.notify_all();}
    void close() noexcept override {opened=false;++closes;}
    void wait_entered() {std::unique_lock l(mutex);check(changed.wait_for(l,std::chrono::seconds(3),[&]{return entered;}),"backend did not enter");}
    void unblock() {std::lock_guard l(mutex);block=false;changed.notify_all();}
    std::vector<output::Delivery> copy() {std::lock_guard l(mutex);return deliveries;}
};
inline input::HidInputDescription description() {
    input::HidInputDescription d;d.buttons=43;d.axes=10;d.hats=3;d.report_bits={72};d.input_report_bytes=9;
    for(unsigned i=0;i<43;++i) {
        input::HidInputField f;f.kind=input::HidFieldKind::Button;f.usage_page=9;f.usage=static_cast<std::uint16_t>(i+1);
        f.bit_size=1;f.bit_offset=i;f.logical_max=1;f.control_index=i;f.variable=true;d.fields.push_back(f);
    }
    input::HidInputField a;a.kind=input::HidFieldKind::Axis;a.usage_page=1;a.usage=0x30;
    a.bit_size=16;a.bit_offset=48;a.logical_min=-32768;a.logical_max=32767;a.control_index=9;a.variable=true;d.fields.push_back(a);
    a.kind=input::HidFieldKind::Hat;a.usage=0x39;a.bit_offset=64;a.bit_size=4;a.logical_min=0;a.logical_max=7;a.control_index=2;a.has_null=true;d.fields.push_back(a);
    return d;
}
inline std::array<std::uint8_t,9> report(bool held=false,std::int16_t axis=0,std::uint8_t hat=8) {
    std::array<std::uint8_t,9> r{};r[5]=held ? 4 : 0;
    r[6]=static_cast<std::uint8_t>(axis);r[7]=static_cast<std::uint8_t>(static_cast<std::uint16_t>(axis)>>8);r[8]=hat;return r;
}
inline InputEndpoint endpoint(std::shared_ptr<Transport> t,Clock& c,input::HidInputDescription* d,std::uint64_t instance=1) {
    input::ProtocolCandidate p;p.device.identity={0x1234,0x5678,1,1,5,0,input::Bus::Usb};p.device.locator.opaque="fixture-"+std::to_string(instance);p.hid_description=d;
    return {instance,t,&c,p,{}};
}
inline core::BasicBinding binding(std::uint64_t id,core::SourceKind source,std::size_t n,core::TargetKind target,std::size_t channel) {
    return {id,{source,n},{target,channel}};
}
// Synthetic wire format only for generic sensor-batch pressure testing (1/3/7).
// It is NOT a DSE/Switch implementation or evidence of hardware validation.
struct SensorDevice final : input::ProtocolDevice {
    std::shared_ptr<input::HidInputDescription> hid=[] {
        auto d=input::numbered_controls_description(43,0,0);
        d->collections.push_back({0x20,0x76,UINT16_MAX,0,1});
        d->collections.push_back({0x20,0x73,UINT16_MAX,0,1});
        for(unsigned kind=0;kind<2;++kind)for(unsigned axis=0;axis<3;++axis) {
            input::HidInputField f;f.address=input::HidFieldAddress::Logical;f.report_id=1;f.variable=true;f.has_null=true;
            f.usage_page=0x20;f.usage=f.usage_min=f.usage_max=(kind?0x453:0x457)+axis;
            f.link_collection=kind+1;f.bit_size=32;f.logical_min=-2147483647;f.logical_max=2147483647;
            f.unit=kind?0xE011:0xF012;f.unit_exponent=kind?-4:-6;f.report_count=7;
            d->fields.push_back(f);
        }
        return d;
    }();
    bool initialize(input::ProtocolIO&) override {return true;}
    input::DeviceCapabilities capabilities() const override {return {43,0,0,true,true};}
    bool consume(input::RawReport r,input::UnifiedPhysicalInputFrame& f) override {
        if(r.bytes.size()!=3 || !r.bytes[0] || r.bytes[0]>7 || r.arrival_timestamp_ns<(r.bytes[0]-1)*ms) return false;
        f.valid=true;f.capabilities=capabilities();f.buttons.resize(43);f.buttons[42]=r.bytes[1]!=0;
        f.sequence=r.sequence;f.timestamp_ns=r.arrival_timestamp_ns;
        for(unsigned i=0;i<r.bytes[0];++i) {
            input::SensorSample s;s.timestamp_ns=r.arrival_timestamp_ns-(r.bytes[0]-1-i)*ms;
            // Byte 2 = 0 is an explicit stationary fixture report. Ordinary
            // nonzero reports retain their historical X/Y motion contract.
            s.gyro=r.bytes[2]?std::array<float,3>{static_cast<float>(r.bytes[2]),3,0}
                             :std::array<float,3>{};
            f.sensor_samples.push_back(s);
        }
        f.sensor_timestamp_ns=f.sensor_samples.back().timestamp_ns;
        f.hid_description=hid;
        for(std::uint32_t index=0;index<hid->fields.size();++index) {
            const auto& field=hid->fields[index];
            const auto count=field.usage_page==0x20?f.sensor_samples.size():1;
            for(std::uint16_t sample=0;sample<count;++sample) {
                input::HidReportFieldValue v;
                v.field_index=index;v.usage_page=field.usage_page;v.usage=field.usage;
                v.usage_min=field.usage_min;v.usage_max=field.usage_max;v.report_id=field.report_id;
                v.bit_size=field.bit_size;v.logical_min=field.logical_min;v.logical_max=field.logical_max;
                v.variable=true;v.has_null=field.has_null;v.sample_ordinal=sample;
                v.logical_value=field.usage_page==9?f.buttons[field.control_index]:
                    std::lround(1e6*(field.usage>=0x457?f.sensor_samples[sample].gyro[field.usage-0x457]:f.sensor_samples[sample].accel[field.usage-0x453]));
                f.hid_report_fields.push_back(v);
            }
        }
        for(std::uint16_t sample=0;sample<f.sensor_samples.size();++sample)for(std::uint16_t collection:{1,2})
            f.hid_sensor_sample_times.push_back({collection,sample,f.sensor_samples[sample].timestamp_ns,r.arrival_timestamp_ns,
                input::SensorTiming::DeviceClockAnchored,input::SensorMeasurementTime{f.sensor_samples[sample].timestamp_ns,1}});
        return true;
    }
    void shutdown(input::ProtocolIO&) noexcept override {}
};
struct SensorDriver final : input::ProtocolDriver {
    std::string_view id() const noexcept override {return "synthetic-batch-fixture";}
    int priority() const noexcept override {return 1;}
    bool matches(const input::ProtocolCandidate& p) const noexcept override {return p.device.identity.vendor_id==0xf00d;}
    std::unique_ptr<input::ProtocolDevice> create(const input::ProtocolCandidate&) const override {return std::make_unique<SensorDevice>();}
};
}
