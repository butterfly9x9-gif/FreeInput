#pragma once
#include "output/output.h"
#include "output/digital_delivery.h"
#include "output/sample_pacer.h"
#include "output/cadence.h"
#include "output/tick_timeline.h"
#include "output/wait_signal.h"
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include <array>
#include <string>

namespace mapper::output {
using TargetId = std::uint64_t;
enum class Family : std::uint32_t { Buttons=1, Axes=2, Hats=4, Keyboard=8, MouseButton=16, MouseMotion=32, Action=64, HidFields=128 };
using Families = std::uint32_t;
constexpr Families family(Family f) noexcept { return static_cast<Families>(f); }
constexpr Families all_families = 255;
enum class Status : std::uint8_t { Ok, Invalid, Unsupported, Backpressure, Closed, Error, Disconnected, Cancelled, Timeout };
struct Capabilities {
    Families families{};
    std::size_t buttons{}, axes{}, hats{};
    std::uint16_t keyboard_code_max{65535}, mouse_button_code_max{65535}, action_code_max{65535};
    bool target_requests{};
    bool guarded_events{}; // adapter invokes Delivery.control before EACH native operation
};
// Requests belong to emulated target -> host interaction, NOT physical Input
// feature I/O. App may bridge feedback; Output never imports Input Runtime.
enum class TargetRequestKind : std::uint8_t { Control, Feature, Feedback };
struct TargetRequest { TargetRequestKind kind{}; std::uint8_t report_id{}; std::vector<std::uint8_t> bytes; };
struct TargetResponse { Status status{Status::Unsupported}; std::vector<std::uint8_t> bytes; };
using RequestHandler = std::function<TargetResponse(const TargetRequest&)>;
class OutputRuntime;
struct EventOrigin {
    std::uint64_t time_ns{}, epoch{};
    const OutputRuntime* owner{}; // opaque session-clock token, not a device/platform timestamp
};
struct DeliveryPolicy {
    std::uint64_t relative_motion_budget_ns{}, digital_edge_budget_ns{}; // zero disables this policy
};
struct EventDecision { Status status{Status::Ok}; bool submit{true}; };
struct EventStatistics {
    std::uint64_t motion_accepted{}, motion_submitted{}, motion_expired{}, motion_suppressed{}, motion_failed{},motion_unfinished{},motion_coalesced{};
    double expired_net_x{},expired_net_y{},expired_abs_x{},expired_abs_y{};
    std::uint64_t digital_accepted{},digital_delivered{},digital_failed{},digital_suppressed{},digital_unfinished{};
    std::uint64_t down_accepted{},up_accepted{},down_delivered{},up_delivered{},down_failed{},up_failed{};
    std::uint64_t age_count{},age_retained{},age_p50_ns{},age_p95_ns{},age_p99_ns{},age_max_ns{},clock_errors{};
};
struct PolicyState;
struct DeliveryReceipt {
    std::array<core::OutputEvent,512> successful_digital{};
    std::size_t count{};
    bool overflow{};
};
// Policy implementation lives in portable Output. Adapters only call these hooks
// immediately before/after native operations; they implement no age algorithm.
class DeliveryControl {
public:
    EventDecision before(const core::OutputEvent&,bool native_boundary=true) const;
    void complete(const core::OutputEvent&,Status) const;
    void suppress(const core::OutputEvent&) const;
private:
    friend class OutputRuntime;
    std::shared_ptr<PolicyState> state_;
    DeliveryPolicy policy_;
    std::uint64_t origin_ns_{};
    std::uint64_t pacing_allowance_ns_{};
    std::shared_ptr<DeliveryReceipt> receipt_;
};
struct Delivery {
    std::uint64_t id{}; core::UnifiedOutputFrame frame; DeliveryControl control;
    // Diagnostics only: Output's steady-clock source observation and queue admission.
    // Neither is a device measurement time or a Mapping input.
    std::uint64_t source_observed_ns{}, admitted_ns{}, dequeued_ns{};
};

// Extends the existing single-frame sink with actual session ownership. The
// Runtime calls submit_delivery only on its worker, never from enqueue().
struct SessionAdapter : OutputAdapter {
    virtual Status open() = 0;
    virtual Capabilities capabilities() const = 0;
    virtual Status submit_delivery(const Delivery&) = 0;
    virtual Status drain(std::chrono::milliseconds timeout) = 0;
    // Nonblocking/thread-safe cancellation must unblock any pending backend I/O.
    virtual void cancel() noexcept = 0;
    virtual void close() noexcept = 0;
    // Read-only field check against the already-open target. HID adapters
    // override this with their actual descriptor/SDK capability validation.
    virtual Status inspect_targets(const std::vector<core::HidOutputValue>& fields) const {
        return fields.empty()?Status::Ok:Status::Unsupported;
    }
    virtual bool set_request_handler(RequestHandler) { return false; }
    bool submit(const core::UnifiedOutputFrame& f) final { return submit_delivery({0,f}) == Status::Ok; }
};
struct TargetRoute { TargetId id{}; Families families{}; std::shared_ptr<SessionAdapter> adapter; DeliveryPolicy policy; };
struct TargetProfile { std::vector<TargetRoute> routes; };
enum class WorkerMode : std::uint8_t { Threaded, External }; // same queue/worker logic, portable embedding
enum class FramePolicy : std::uint8_t { Normal, Barrier };
enum class ShutdownMode : std::uint8_t { Drain, Cancel };
struct Admission { Status status{Status::Closed}; std::uint64_t delivery_id{}; };
struct Failure { Status status{Status::Ok}; TargetId target{}; std::uint64_t delivery_id{}; };
struct Stats {
    struct LeaseTrace {TargetId route{};SyntheticHolds::Event event;};
    std::vector<LeaseTrace> lease_trace;
    std::uint64_t lease_trace_dropped{};
    std::uint64_t visibility_deadline_deliveries{};
    std::uint64_t paced_samples{}, pacing_lateness_max_ns{};
    std::uint64_t accepted{}, delivered{}, coalesced{}, backpressure{}, invalid{}, cancelled{}, target_submits{};
    std::size_t depth{}, max_depth{};
    Failure failure;
    EventStatistics events;
};
class OutputRuntime {
public:
    explicit OutputRuntime(std::size_t capacity=32, WorkerMode=WorkerMode::Threaded,
                           std::function<std::uint64_t()> monotonic_clock={},std::uint64_t synthetic_minimum_ns=synthetic_visibility_ns,
                           std::shared_ptr<WaitSignal> precision_wait={});
    ~OutputRuntime();
    OutputRuntime(const OutputRuntime&)=delete;
    OutputRuntime& operator=(const OutputRuntime&)=delete;
    Status start(TargetProfile);
    // A fixed output grid, independent of individual report/sample arrivals.
    // Zero disables this opt-in scheduling policy between sessions only.
    void set_tick_period(std::uint64_t period_ns);
    std::uint64_t tick_period() const;
    Status inspect_candidate(const core::UnifiedOutputFrame&) const;
    const std::string& startup_diagnostic() const noexcept { return startup_diagnostic_; }
    EventOrigin capture_origin() const; // capture at source publication/event generation, preserve on retry
    Admission enqueue(const core::UnifiedOutputFrame&, FramePolicy=FramePolicy::Normal,EventOrigin={});
    // External executor calls this; threaded sessions reject manual pumping.
    bool pump_one();
    Status flush(std::chrono::milliseconds timeout);
    void cancel() noexcept;
    // Caller first quiesces Core's producer. Admit final release as a barrier,
    // drain older work if full, then confirm/drain it before closing adapters.
    Status finish(const core::UnifiedOutputFrame& final_release,
                  std::chrono::milliseconds timeout=std::chrono::seconds(5));
    Status shutdown(ShutdownMode=ShutdownMode::Drain, std::chrono::milliseconds timeout=std::chrono::seconds(5));
    Stats stats() const;
private:
    struct Pending { Delivery delivery; FramePolicy policy{}; EventOrigin origin; std::uint64_t tick_allowance_ns{},ready_ns{}; };
    bool validate(const core::UnifiedOutputFrame&) const;
    bool consume_one();
    void worker();
    void fail(Status,TargetId,std::uint64_t);
    void suppress_pending(); // mutex_ held; classify cancelled relative deltas, never fabricate releases
    const std::size_t capacity_;
    const WorkerMode mode_;
    TargetProfile profile_;
    std::string startup_diagnostic_;
    std::vector<Capabilities> capabilities_;
    mutable std::mutex mutex_;
    std::mutex executor_; // guarantees exactly one backend submit stream
    std::condition_variable wake_;
    std::shared_ptr<WaitSignal> precision_wait_;
    void notify_waiters() noexcept {wake_.notify_all();if(precision_wait_)precision_wait_->notify();}
    std::deque<Pending> queue_;
    std::thread thread_;
    Stats stats_;
    std::uint64_t next_id_{1};
    bool active_{}, accepting_{}, stop_{}, busy_{}, cancelled_{};
    std::function<std::uint64_t()> monotonic_clock_;
    std::shared_ptr<PolicyState> policy_state_;
    std::shared_ptr<DeliveryReceipt> delivery_receipt_;
    std::uint64_t epoch_{};
    std::map<TargetId,DigitalDelivery> digital_delivery_;
    core::UnifiedOutputFrame last_delivery_frame_;
    SamplePacer sample_pacer_;
    bool fixed_tick_{};
    FixedTickClock tick_clock_;
    TickTimeline tick_timeline_;
    std::optional<std::uint64_t> next_delivery_deadline() const;
    std::optional<std::uint64_t> visibility_deadline() const;
    std::uint64_t synthetic_minimum_ns_;
    void collect_lease_trace(TargetId,DigitalDelivery&);
};
} // namespace mapper::output
