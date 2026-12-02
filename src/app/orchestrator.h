#pragma once
#include "input/device_runtime.h"
#include "input/generic_hid.h"
#include "input/joycon_pair.h"
#include "core/core.h"
#include "output/runtime.h"
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <set>
#include <thread>
#include <variant>

namespace mapper::app {
// Optional bounded diagnostic observer. Callbacks must not throw or do I/O.
struct Observation {
    virtual ~Observation() = default;
    virtual void raw(input::RawReport) noexcept {}
    virtual void source_arrival(std::uint64_t,input::RawReport) noexcept {}
    virtual void raw_bytes(std::uint64_t,input::RawReport) noexcept {}
    virtual void native_state(const input::UnifiedPhysicalInputFrame&) noexcept {}
    virtual void input_duration(std::uint64_t) noexcept {}
    virtual void unified(const input::UnifiedPhysicalInputFrame&) noexcept {}
    virtual void standard_hid(std::uint64_t,const input::StandardHidInput&) noexcept {}
    virtual bool accept_frame(const input::UnifiedPhysicalInputFrame&) noexcept {return true;}
    virtual bool accept_frame(std::uint64_t,const input::UnifiedPhysicalInputFrame& frame) noexcept {return accept_frame(frame);}
    virtual void core_duration(std::uint64_t, std::uint64_t) noexcept {}
    virtual void output_attempt(std::uint64_t) noexcept {}
    virtual void output_motion(const core::UnifiedOutputFrame&,bool admitted) noexcept {}
    virtual void terminal() noexcept {}
};
inline std::uint64_t observation_now() noexcept {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}
// Dependencies outlive the session; keepalive owns optional description/frontends.
struct InputEndpoint {
    std::uint64_t instance{};
    std::shared_ptr<input::DeviceTransport> transport;
    input::PlatformServices* services{};
    input::ProtocolCandidate candidate;
    std::shared_ptr<void> keepalive;
    // Optional exact platform interface for visibility management when a
    // system input API uses a different locator to open the same device.
    std::string visibility_interface;
    std::wstring dedicated_xusb_interface;
};
struct Options {
    std::size_t input_capacity{64}, output_capacity{32};
    std::chrono::milliseconds delivery_timeout{1000};
    std::shared_ptr<Observation> observation;
    // Empty selects OutputRuntime's host monotonic clock. Device timestamps
    // remain in their original namespace.
    std::function<std::uint64_t()> output_monotonic_clock{};
    std::shared_ptr<output::WaitSignal> output_precision_wait;
};
struct AppStats {
    std::uint64_t input_frames{}, core_frames{}, deadlines{}, retries{}, cancelled_events{}, input_errors{};
    std::uint64_t standard_hid_consumed{}; // descriptor/report decoded before Core admission
    std::uint64_t legacy_input_fallback_frames{}; // explicit compatibility for sessions not requiring standard HID
    std::size_t max_pending{};
    output::Status failure{output::Status::Ok};
    bool final_release_delivered{};
    std::uint64_t runtime_accepted{}, runtime_decode_failures{}; // finalized after readers join
    std::uint64_t runtime_protocol_work_failures{}; // subset of decode_failures, not added twice
    std::string input_initialization_diagnostic; // copied before failed source teardown
    std::string core_failure_diagnostic; // first serial executor exception, if any
    std::uint64_t runtime_native_accepted{}; // not physical report count
    // Diagnostic evidence for the serial Core executor, not an output claim.
    std::uint64_t core_disconnects{}, core_held_buttons_before_disconnect{};
    std::uint64_t core_disconnect_sources_removed{}, core_disconnect_release_edges{};
    bool core_shutdown_called{};
    std::size_t core_sources_after_shutdown{};
    std::vector<std::string> active_drivers; // actual post-probe selection
    std::vector<std::string> protocol_diagnostics; // finalized after input quiesces, not per-frame text
};
// Single serial Core executor, existing asynchronous Output worker. Transport
// callbacks only copy into a bounded mailbox; they never wait on a backend.
class Orchestrator final {
public:
    Orchestrator(const input::ProtocolRegistry&, input::PlatformServices&, Options = {});
    ~Orchestrator();
    output::Status start(core::BasicProfile, output::TargetProfile, std::vector<InputEndpoint>);
    output::Status start_compiled(core::CompiledPlan, output::TargetProfile, std::vector<InputEndpoint>);
    void set_quaternion_diagnostic(core::quaternion_motion::Config candidate);
    void enable_quaternion_trace();
    // Explicit two-source session composition; ordinary start is unchanged.
    output::Status start_paired(core::CompiledPlan, output::TargetProfile,
                                std::vector<InputEndpoint>, input::DeviceIdentity logical_identity,
                                std::uint64_t logical_instance);
    void require_decode_success(); // owner, before start; serve policy, no protocol interpretation
    void require_standard_hid(); // owner, before start; reject missing/mismatched public HID reports
    output::Status replace_profile(core::BasicProfile); // compile before admission
    output::Status replace_profile(core::CompiledPlan); // already compiled by configuration service
    output::Status inspect_profile_routes(const core::CompiledPlan&) const;
    output::Status recalibrate_gyro(); // serialized with input frames; selected session only
    std::vector<core::gyro_calibration::Event> take_calibration_events();
    output::Status synchronize(std::chrono::milliseconds = std::chrono::seconds(5));
    void cancel(); // nonjoining fail-stop request; owner still calls shutdown
    output::Status shutdown(); // owner thread only, idempotent; never from callback
    AppStats stats() const;
    bool source_terminal(std::uint64_t instance) const;
    bool control_source(std::uint64_t instance, std::uint32_t command, std::span<const std::uint8_t> payload);
    output::Stats output_stats() const { return output_.stats(); }
    const std::string& output_start_diagnostic() const noexcept { return output_.startup_diagnostic(); }
private:
    class ObservedTransport;
    struct Source;
    struct Frame { input::UnifiedPhysicalInputFrame value; std::uint64_t instance; std::uint64_t enqueued{}; output::EventOrigin origin; };
    struct Disconnect { core::SourceKey source; bool error{}; };
    struct Deadline { std::uint64_t time{}, generation{}; output::EventOrigin origin; };
    struct Liveness { core::SourceKey source; std::uint64_t time{}; output::EventOrigin origin; };
    struct RecalibrateGyro {};
    struct ProfileUpdate { core::CompiledPlan plan; std::promise<output::Status> completion; };
    using Event = std::variant<Frame, Disconnect, Deadline, Liveness, ProfileUpdate, RecalibrateGyro>;
    bool post(Event);
    void run() noexcept;
    bool deliver(const core::UnifiedOutputFrame&,output::EventOrigin={});
    void fail(output::Status);
    void rearm();
    static void wake_deadline(void*);
    const input::ProtocolRegistry& registry_;
    input::PlatformServices& clock_;
    const Options options_;
    bool stop_on_decode_failure_{};
    bool require_standard_hid_{};
    std::optional<core::quaternion_motion::Config> quaternion_diagnostic_;
    bool quaternion_trace_enabled_{};
    output::OutputRuntime output_;
    std::unique_ptr<core::CoreProcessor> core_;
    std::unique_ptr<input::JoyConPair> pair_;
    std::unique_ptr<input::StandardHidOutput> pair_hid_output_;
    input::GenericHidLayout pair_standard_layout_;
    std::shared_ptr<const std::vector<std::uint8_t>> pair_standard_descriptor_;
    std::shared_ptr<const input::HidInputDescription> pair_standard_description_;
    input::UnifiedPhysicalInputFrame pair_standard_fields_;
    std::uint64_t paired_instance_{};
    std::vector<std::unique_ptr<Source>> sources_;
    std::set<std::uint64_t> processed_terminal_instances_;
    std::size_t expected_source_count_{};
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<Event> events_;
    std::thread executor_;
    AppStats stats_;
    std::vector<core::gyro_calibration::Event> calibration_events_;
    bool accepting_{}, active_{}, stopping_{}, busy_{};
    std::atomic<std::uint64_t> deadline_{}, generation_{};
    output::Status last_close_{output::Status::Closed};
};
} // namespace mapper::app
