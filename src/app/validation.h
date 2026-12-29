#pragma once
#include "app/orchestrator.h"
#include "config/profile_document.h"
#include "app/input_trace.h"
#include "app/standard_motion_preview.h"
#include "app/quaternion_diagnostic_trace.h"
#include <array>
#include "core/gyro/quaternion_motion/pipeline.h"
#include <map>
#include <ostream>
#include <set>

namespace mapper::app {
enum class ValidationMode { Fake, Desktop, Gamepad };
enum class SessionPolicy { ControlledTest, BasicServe };
using SafetyClock = std::function<std::chrono::steady_clock::time_point()>;
std::optional<std::chrono::steady_clock::time_point> session_deadline(
    SessionPolicy, std::chrono::steady_clock::time_point start, std::uint32_t duration_ms);
struct ValidationRequest {
    ValidationMode mode{ValidationMode::Fake};
    bool input_authorized{}, desktop_authorized{};
    bool gamepad_authorized{}; // explicit Windows virtual-controller activation
    double gyro_horizontal_counts_per_radian{2}, gyro_vertical_counts_per_radian{2};
    std::uint32_t desktop_duration_ms{5000};
    bool basic_controls{}, basic_desktop_authorized{};
    bool hybrid_official_desktop{};
    output::DeliveryPolicy desktop_delivery_policy{8'000'000,100'000'000};
    std::shared_ptr<const config::ProfileDocument> user_profile;
    SessionPolicy policy{SessionPolicy::ControlledTest};
    SafetyClock safety_clock; // optional controlled clock; production uses steady_clock
    bool input_initialization_authorized{}; // independent device lifecycle writes, default deny
    bool feedback_authorized{}; // selected supported physical motor, default deny
    std::optional<core::quaternion_motion::Config> quaternion_diagnostic; // Fake only; no production Profile
};
struct DesktopStopState {
    bool stopped{}, deadline_expired{}, faulted{};
};
struct DesktopSafety {
    mutable std::mutex mutex;
    std::atomic<bool> stopped{};
    bool deadline_expired{};
    bool faulted{}; // diagnostic: limits/backend failure, distinct from duration stop
    std::uint64_t limit_hits{},whitelist_rejections{},suppressed_events{};
    std::uint64_t suppressed_motion_events{};
    double reserved_counts{};
    bool basic_policy{};
    std::set<std::pair<core::EventKind,std::uint16_t>> allowed;
    std::optional<std::chrono::steady_clock::time_point> deadline;
    SessionPolicy policy{SessionPolicy::ControlledTest};
    SafetyClock clock;
    std::chrono::steady_clock::time_point now() const {return clock ? clock() : std::chrono::steady_clock::now();}
    void stop();
    void print(std::ostream&) const;
};
std::shared_ptr<output::SessionAdapter> make_desktop_guard(std::shared_ptr<output::SessionAdapter>,std::shared_ptr<DesktopSafety>,std::uint32_t duration_ms);
std::shared_ptr<output::SessionAdapter> make_basic_desktop_guard(std::shared_ptr<output::SessionAdapter>,
    std::shared_ptr<DesktopSafety>, const core::BasicProfile&, std::uint32_t duration_ms);
// Strict decimal CLI syntax; Core's existing contract permits finite >= 0.
double parse_gyro_sensitivity(std::string_view);
struct MotionStatistics {
    double net_x{}, net_y{}, absolute_x{}, absolute_y{};
    std::uint64_t nonzero_events{}, positive_x_events{}, negative_x_events{}, positive_y_events{}, negative_y_events{};
};
// One explicitly selected source, bounded samples; no per-report log flushing.
class ValidationObservation final : public Observation {
public:
    ValidationObservation();
    void raw(input::RawReport) noexcept override;
    void source_arrival(std::uint64_t,input::RawReport) noexcept override;
    void raw_bytes(std::uint64_t,input::RawReport) noexcept override;
    void native_state(const input::UnifiedPhysicalInputFrame&) noexcept override;
    void input_duration(std::uint64_t) noexcept override;
    void enable_trace(const std::filesystem::path&,std::string stage,InputTrace::Kind);
    bool set_trace_stage(std::string stage,InputTrace::Kind kind);
    InputTrace::Statistics close_trace() noexcept;
    void enable_quaternion_trace(const std::filesystem::path& path,bool anomaly_only=false);
    QuaternionDiagnosticTrace::Statistics close_quaternion_trace() noexcept;
    void unified(const input::UnifiedPhysicalInputFrame&) noexcept override;
    void standard_hid(std::uint64_t,const freehid::Report&,const input::HidReceipt&) noexcept override;
    bool accept_frame(const input::UnifiedPhysicalInputFrame&) noexcept override;
    bool accept_frame(std::uint64_t,const input::UnifiedPhysicalInputFrame&) noexcept override;
    void require_sensor_batch(bool value) noexcept {require_sensor_batch_=value;} // before readers start
    void core_duration(std::uint64_t, std::uint64_t) noexcept override;
    void output_attempt(std::uint64_t) noexcept override;
    void output_motion(const core::UnifiedOutputFrame&,bool admitted) noexcept override;
    void terminal() noexcept override;
    void submitted(const output::Delivery&, std::uint64_t begin, std::uint64_t end, output::Status) noexcept;
    bool stopped() const;
    void print(std::ostream&) const; // after shutdown only
    // UI obtains a bounded value copy. No HID reports or per-sample UI queue.
    struct UiOutput {
        bool valid{};
        std::array<std::array<std::int32_t,6>,128> fields{};
        std::size_t count{};
        std::array<bool,256> keys{};
        std::array<bool,6> mouse{};
        double mouse_x{},mouse_y{};
    };
    struct UiSnapshot {
        std::shared_ptr<const input::HidInputDescription> input_description;
        UiOutput output;
        std::uint64_t sequence{},timestamp_ns{},instance{};
        std::array<bool,256> buttons{};
        std::array<std::uint64_t,256> presses{};
        std::array<double,64> axes{};
        std::array<unsigned,16> hats{};
        std::array<double,3> gyro{},accel{};
        std::array<double,4> orientation{};
        bool orientation_valid{},accel_rejected{},accel_verified{},gyro_supported{},accel_supported{};
        std::string accel_issue;
        struct Touch {bool active{};double x{},y{};};
        std::array<Touch,8> touches{};
        std::size_t button_count{},axis_count{},hat_count{},touch_count{};
    };
    std::optional<UiSnapshot> ui_snapshot() const noexcept;
    std::uint64_t samples() const;
    std::pair<double,double> motion() const;
    MotionStatistics motion_statistics() const;
    void require_controls(const core::BasicProfile&);
    bool profile_inputs_available(const core::BasicProfile&) const;
    void allow_multi_source(bool enabled) noexcept {std::lock_guard lock(mutex_);multi_source_=enabled;}
    std::optional<input::DeviceCapabilities> capabilities() const;
private:
    struct ButtonTransition { std::uint64_t sequence{}, source_time{}, begin{}, end{}; std::uint16_t page{},usage{}; int slot{}; unsigned stage{}; bool down{}; };
    struct ButtonWatch { bool used{},down{}; core::HidOutputSelector target{}; };
    std::array<std::array<ButtonWatch,64>,3> button_watches_{};
    std::array<ButtonTransition,4096> button_transitions_{};
    std::size_t button_transition_count_{};
    std::uint64_t button_transition_dropped_{};
    void record_buttons(const core::UnifiedOutputFrame&,unsigned,std::uint64_t,std::uint64_t) noexcept;
    static constexpr std::size_t limit=65536;
    struct Series { std::vector<std::uint64_t> values; std::uint64_t count{}, maximum{}; void add(std::uint64_t) noexcept; };
    struct Pending { std::uint64_t sequence{}, time{}; bool valid{}; };
    UiOutput ui_output_;
    mutable std::mutex mutex_;
    std::unique_ptr<InputTrace> input_trace_;
    std::unique_ptr<QuaternionDiagnosticTrace> quaternion_trace_;
    struct HidBytes {std::uint64_t instance{},sequence{};std::uint16_t vid{},pid{};input::Bus bus{};
        std::shared_ptr<const std::vector<std::uint8_t>> descriptor;std::vector<std::uint8_t> report;};
    std::filesystem::path hid_capture_dir_;
    std::vector<HidBytes> hid_capture_;
    struct RawBytes {std::uint64_t instance{},sequence{},arrival_ns{};std::vector<std::uint8_t> report;};
    std::filesystem::path raw_capture_dir_;
    std::vector<RawBytes> raw_capture_;
    std::uint64_t raw_capture_dropped_{};
    std::uint64_t hid_capture_dropped_{};
    bool hid_capture_closed_{},hid_capture_write_failed_{};
    std::array<Series,8> series_;
    struct SourceArrival { std::uint64_t instance{}, reports{}, first{}, last{}, nonmonotonic{}; Series intervals; };
    std::array<SourceArrival,4> source_arrivals_{};
    std::uint64_t untracked_sources_{};
    std::array<Pending,128> pending_{};
    std::uint64_t raw_{}, frames_{}, imu_{}, gaps_{}, anomalies_{}, first_{}, last_{}, sequence_{}, submits_{}, unmeasured_{};
    std::uint64_t core_first_complete_{},core_last_complete_{},submit_first_complete_{},submit_last_complete_{};
    std::uint64_t native_samples_{},native_polls_{},native_updates_{},native_counter_changes_{},native_first_{},native_last_{},native_counter_{};
    bool native_counter_known_{};
    std::size_t min_length_{}, max_length_{};
    bool stopped_{};
    bool multi_source_{};
    bool require_sensor_batch_{};
    input::DeviceCapabilities required_;
    core::BasicProfile required_profile_;
    std::map<core::SourceKey,std::pair<std::shared_ptr<const input::HidInputDescription>,bool>> validated_descriptions_;
    std::map<std::uint64_t,input::DeviceCapabilities> required_by_instance_;
    std::optional<input::DeviceCapabilities> capabilities_;
    std::uint64_t ui_instance_{},ui_sequence_{},ui_timestamp_{};
    std::shared_ptr<const input::HidInputDescription> ui_input_description_;
    StandardMotionPreview ui_motion_;
    core::quaternion_motion::Attitude ui_attitude_;
    std::uint64_t ui_attitude_time_{},ui_attitude_segment_{};
    input::SensorTiming ui_attitude_timing_{};
    bool ui_attitude_valid_{},ui_accel_rejected_{};
    std::string ui_accel_issue_;
    core::quaternion_motion::GravityEvidence ui_gravity_evidence_;
    std::array<unsigned,16> ui_hats_{};
    std::uint64_t missing_sensor_batches_{};
    // Diagnostic bounds only, never input capability limits. No per-frame IO/allocation.
    struct Range { bool seen{}; double low{},high{},last{}; void add(double) noexcept; };
    struct Digital { bool seen{},held{}; std::uint64_t down{},up{},active{}; };
    struct TouchSummary { Digital state; Range x,y,pressure; bool id_seen{}; std::uint32_t first_id{},last_id{}; std::uint64_t id_changes{}; };
    std::array<Digital,256> input_buttons_{};
    std::array<Range,64> input_axes_{};
    std::array<std::uint16_t,16> input_hats_{};
    std::array<TouchSummary,8> input_touch_{};
    std::array<Range,3> input_gyro_{},input_accel_{};
    std::array<Range,3> hid_gyro_logical_{},hid_accel_logical_{};
    std::uint64_t hid_frames_{},hid_sensor_values_{},hid_sensor_null_{},hid_sensor_invalid_index_{};
    std::uint64_t hid_sensor_time_values_{};
    std::size_t hid_declared_fields_{};
    input::HidInputDescription::Origin hid_origin_{input::HidInputDescription::Origin::DeviceDescriptor};
    std::array<std::optional<std::uint32_t>,2> hid_sensor_unit_{};
    std::array<std::optional<std::int8_t>,2> hid_sensor_exponent_{};
    Range input_battery_;
    std::size_t observed_buttons_{},observed_axes_{},observed_hats_{},observed_touch_{};
    std::uint64_t input_summary_truncated_{},input_nonfinite_{},sensor_batches_{},batch_min_{},batch_max_{};
    std::uint64_t sample_first_{},sample_last_{},sample_duplicate_{},sample_backwards_{},sample_dt_min_{},sample_dt_max_{};
    struct SampleClock { input::DeviceIdentity source{}; std::uint64_t last{}; bool seen{}; };
    std::array<SampleClock,4> sample_clocks_{};
    std::uint64_t sample_clock_untracked_{};
    std::array<std::uint64_t,3> sample_timing_{};
    std::uint64_t sample_provenance_mismatch_{},battery_valid_frames_{};
    unsigned battery_power_mask_{};
    double motion_x_{},motion_y_{};
    MotionStatistics motion_stats_;
    MotionStatistics generated_motion_,admitted_motion_;
    std::uint64_t keyboard_down_{},keyboard_up_{},mouse_down_{},mouse_up_{};
};
// The production bootstrap is injectable ONLY at discovery/backend edges.
// Default denies device writes. Separately authorized input lifecycle reports
// use only the selected protocol's allowlist; feature writes remain denied.
class ValidationApp final {
public:
    using Discover = std::function<std::vector<InputEndpoint>()>;
    using DesktopFactory = std::function<std::shared_ptr<output::SessionAdapter>()>;
    ValidationApp(const input::ProtocolRegistry&, input::PlatformServices&,
                  std::function<std::uint64_t()> output_clock = {},std::shared_ptr<output::WaitSignal> precision_wait = {});
    ~ValidationApp();
    output::Status start(ValidationRequest, Discover, DesktopFactory = {}, DesktopFactory desktop_route = {});
    // Explicitly selected Joy-Con pair, through the existing combined HID path.
    output::Status start_paired_observation(ValidationRequest, Discover, DesktopFactory = {}, DesktopFactory desktop_route = {});
    Orchestrator& session() { return session_; }
    std::shared_ptr<ValidationObservation> observation() const { return observation_; }
    void print_applied_profile(std::ostream&) const;
    void pause_mapping(); // neutral outputs, retain the input stream and calibration
    void apply_user_profile(const config::ProfileDocument&); // owner thread; no disk/JSON in callbacks
    void stop_desktop_motion(); // owner thread before shutdown; queued motion never injected
    bool desktop_stopped() const;
    DesktopStopState desktop_stop_state() const;
    void print_desktop_safety(std::ostream&) const;
private:
    const input::ProtocolRegistry& registry_;
    std::shared_ptr<ValidationObservation> observation_;
    Orchestrator session_;
    bool attempted_{}; // validation run objects are single-use, including failed opens
    std::optional<core::BasicBinding> applied_gyro_;
    bool applied_basic_{};
    std::optional<config::ProfileDocument> applied_user_;
    std::shared_ptr<DesktopSafety> desktop_safety_;
};
}
