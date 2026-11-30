#include "platform/windows/xinput_source.h"
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <thread>
#include <atomic>
#include <optional>
#include <cstdio>
namespace mapper::platform::windows {
namespace {
class Source final:public mapper::input::DeviceTransport {
    std::shared_ptr<XInputApi> api_;
    unsigned slot_;
    mapper::input::PlatformDeviceLocator locator_;
    mapper::input::PlatformServices& clock_;
    std::jthread worker_;
    HANDLE timer_{},stop_event_{};
    bool open_{};
    uint64_t successful_queries_{},first_query_ns_{},last_query_ns_{};
    std::atomic<bool> ready_{};
public:
    Source(std::shared_ptr<XInputApi> api,unsigned slot,mapper::input::PlatformDeviceLocator locator,mapper::input::PlatformServices& clock)
      :api_(std::move(api)),slot_(slot),locator_(std::move(locator)),clock_(clock){}
    ~Source(){close();}
    bool open(const mapper::input::PlatformDeviceLocator& p) override {
        if(open_||p.opaque!=locator_.opaque)return false;
        return open_=api_->available(slot_)==XInputResult::Ok;
    }
    void close() noexcept override {stop_receiving();open_=false;}
    void input_ready() noexcept override {ready_.store(true,std::memory_order_release);}
    mapper::input::TransportCapabilities available_capabilities() const noexcept override {return mapper::input::capability(mapper::input::TransportCapability::NativeState);}
    int get_feature(std::span<std::uint8_t>) override{return -1;}
    int send_feature(std::span<const std::uint8_t>) override{return -1;}
    int write(std::span<const std::uint8_t>) override{return -1;}
    bool set_native_rumble(std::uint8_t low,std::uint8_t high) override {
        return open_ && api_->set_vibration(slot_,low,high)==XInputResult::Ok;
    }
    bool arm_report_wait() override{return false;}
    mapper::input::ReportWaitStatus wait_next_report(mapper::input::OwnedRawReport&,std::uint32_t) override{return mapper::input::ReportWaitStatus::Cancelled;}
    void finish_report_wait() noexcept override{}
    void cancel_report_wait() noexcept override{}
    bool start_receiving(void* context,Receive receive) override {
        if(!open_||!receive||worker_.joinable())return false;
        stop_event_=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        timer_=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        if(!stop_event_||!timer_){stop_receiving();return false;}
        try {worker_=std::jthread([this,context,receive](std::stop_token stop){
            std::stop_callback cancel(stop,[this]{SetEvent(stop_event_);});
            std::uint64_t seq=0,last_time=0;
            std::optional<mapper::input::protocols::XboxNativeBasic> previous;
            const auto same=[](const auto& a,const auto& b){
                return a.buttons==b.buttons && a.sticks==b.sticks && a.triggers==b.triggers && a.hat==b.hat &&
                    a.guide_supported==b.guide_supported && a.guide_pressed==b.guide_pressed &&
                    a.battery_supported==b.battery_supported && a.feedback_supported==b.feedback_supported &&
                    a.battery.valid==b.battery.valid && a.battery.power==b.battery.power && a.battery.level==b.battery.level;
            };
            auto terminal=[&](XInputResult status){if(!stop.stop_requested())receive(context,{status==XInputResult::Disconnected ? mapper::input::TransportEventKind::Disconnected:mapper::input::TransportEventKind::Error});};
            while(!stop.stop_requested()) {
                try {
                    XInputSample sample;
                    auto result=api_->read(slot_,sample);
                    if(result!=XInputResult::Ok){terminal(result);return;}
                    const auto fetched=clock_.monotonic_time_ns(); // host acquisition completion, not hardware time
                    if(!successful_queries_++)first_query_ns_=fetched;
                    last_query_ns_=fetched;
                    mapper::input::UnifiedPhysicalInputFrame f;
                    if(!mapper::input::protocols::normalize_xbox_native_basic(sample.state,f)){terminal(XInputResult::Error);return;}
                    const auto now=fetched;
                    if(now>last_time&&!stop.stop_requested() && ready_.load(std::memory_order_acquire)) {
                        if(!previous || !same(*previous,sample.state)) {
                            f.timestamp_ns=now;f.sequence=++seq;
                            f.provenance={mapper::input::InputOrigin::PolledSnapshot,true,sample.update_id};
                            receive(context,{mapper::input::TransportEventKind::NativeState,{},&f});
                            previous=sample.state;
                        } else {
                            // Successful host snapshot: liveness only, not a new hardware report.
                            receive(context,{mapper::input::TransportEventKind::Liveness,{},nullptr,now});
                        }
                        last_time=now;
                    }
                } catch(...) {terminal(XInputResult::Error);return;}
                // Input acquisition only. XInput
                // exposes snapshots, not the physical HID report cadence.
                LARGE_INTEGER due;due.QuadPart=-40'000; // relative 4 ms, 100 ns units
                if(!SetWaitableTimer(timer_,&due,0,nullptr,nullptr,FALSE)){terminal(XInputResult::Error);return;}
                const HANDLE handles[]{stop_event_,timer_};const auto wait=WaitForMultipleObjects(2,handles,FALSE,INFINITE);
                if(wait==WAIT_OBJECT_0)return;
                if(wait!=WAIT_OBJECT_0+1){terminal(XInputResult::Error);return;}
            }
        });return true;}catch(...){stop_receiving();return false;}
    }
    void stop_receiving() noexcept override {
        ready_.store(false,std::memory_order_release);
        if(worker_.joinable()){worker_.request_stop();worker_.join();
            std::printf("XINPUT_ACQUISITION slot=%u successful_queries=%llu host_query_window_ns=%llu hardware_rate=unknown\n",
                        slot_,static_cast<unsigned long long>(successful_queries_),
                        static_cast<unsigned long long>(last_query_ns_-first_query_ns_));
            successful_queries_=first_query_ns_=last_query_ns_=0;}
        if(timer_){CancelWaitableTimer(timer_);CloseHandle(timer_);timer_=nullptr;}
        if(stop_event_){CloseHandle(stop_event_);stop_event_=nullptr;}
    }
};
}
std::shared_ptr<mapper::input::DeviceTransport> make_xinput_transport(std::shared_ptr<XInputApi> api,unsigned slot,mapper::input::PlatformDeviceLocator p,mapper::input::PlatformServices& clock) {
    return std::make_shared<Source>(std::move(api),slot,std::move(p),clock);
}
}
