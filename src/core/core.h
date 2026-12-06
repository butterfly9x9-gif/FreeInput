#pragma once
#include "core/mapping/camera_actions.h"
#include "core/composition.h"
#include "core/gyro/simple_pipeline.h"
#include "core/touch/actions.h"

namespace mapper::core {
// Source-driven orchestration. Caller delivers all returned frames, including
// lifecycle releases, through its Output Adapter.
struct MotionDiagnostics {
    std::uint64_t clutch_checks{},clutch_invalid{},clutch_pressed{},clutch_blocked{};
    std::uint64_t aim_samples{},filter_changed_samples{},shaping_changed_samples{};
    double gyro_mouse_counts{},blocked_gyro_mouse_counts{},flick_mouse_counts{};
};
class CoreProcessor {
public:
    explicit CoreProcessor(std::vector<ButtonEventBinding> bindings = {});
    explicit CoreProcessor(BasicProfile);
    explicit CoreProcessor(CompiledPlan);
    UnifiedOutputFrame process(const input::UnifiedPhysicalInputFrame& frame);
    UnifiedOutputFrame process(const input::UnifiedPhysicalInputFrame&, std::uint64_t instance);
    // Input has already prepared one ordered sample. Continuation retains the
    // original report generation so digital edges are not repeated.
    UnifiedOutputFrame process_prepared(const input::UnifiedPhysicalInputFrame& f,std::uint64_t instance=0,bool continuation=false) {
        return process_step(f,instance,continuation,true);
    }
    bool requires_sensor_samples() const {
        const auto& p=plan_.configuration();
        return !p.raw_imu.empty() || !p.quaternion_motions.empty() ||
            std::any_of(p.bindings.begin(),p.bindings.end(),[](const auto& b){return b.enabled &&
                (b.source.kind==SourceKind::Gyro || b.source.kind==SourceKind::Sensor || b.target.kind==TargetKind::Sensor);});
    }
    // Does this report update a sensor actually selected by the mapping plan?
    // Independent collections in one logical device are not interchangeable.
    bool requires_sensor_samples(const input::UnifiedPhysicalInputFrame&,std::uint64_t instance) const;
    UnifiedOutputFrame disconnect(const SourceKey&);
    UnifiedOutputFrame set_binding_enabled(BindingId, bool);
    UnifiedOutputFrame replace_profile(BasicProfile);
    UnifiedOutputFrame replace_profile(CompiledPlan);
    UnifiedOutputFrame reset();
    UnifiedOutputFrame shutdown();
    UnifiedOutputFrame advance_time(std::uint64_t monotonic_ns);
    void confirm_source_liveness(const SourceKey&, std::uint64_t monotonic_ns);
    UnifiedOutputFrame recalibrate_gyro() {calibration_.recalibrate();gyro_.reset_posture();return publish();}
    std::vector<gyro_calibration::Event> take_calibration_events() {return calibration_.take_events();}
    std::optional<std::uint64_t> next_deadline() const noexcept;
    std::uint64_t logical_time_ns() const noexcept { return logical_time_; }
    const InputState& input_state() const noexcept { return state_; }
    const MotionDiagnostics& motion_diagnostics() const noexcept {return motion_diagnostics_;}
    bool stopped() const noexcept {return stopped_;}
    void set_quaternion_diagnostic(quaternion_motion::Config candidate) {
        quaternion_motion::Pipeline::validate_candidate(candidate);
        if(candidate.sensor_frame_verified || !plan_.configuration().bindings.empty() ||
           !plan_.configuration().quaternion_motions.empty())
            throw std::invalid_argument("Quaternion diagnostic requires an unverified candidate and empty output plan");
        diagnostic_quaternion_=std::move(candidate);
    }
    void enable_quaternion_trace() noexcept {quaternion_trace_enabled_=true;}
private:
    UnifiedOutputFrame process_step(const input::UnifiedPhysicalInputFrame&, std::uint64_t, bool, bool);
    UnifiedOutputFrame publish();
    bool gyro_allowed(const SourceKey&) const;
    void update_gyro_clutch(const SourceKey&);
    std::map<SourceKey,gyro_clutch::State> gyro_clutch_;
    void describe_digital_owners(UnifiedOutputFrame&,const std::vector<MappingContribution>&);
    struct DeliveryOwnerState {std::uint64_t owner{},action{},gesture{},generation{};bool pulse{};};
    // Binding zero is reserved for numbered pass-through; its channel is part
    // of the key so unrelated pass-through buttons never share an owner.
    std::map<std::tuple<SourceKey,BindingId,std::uint64_t>,DeliveryOwnerState> delivery_owners_;
    std::uint64_t next_delivery_token_{1};
    MotionDiagnostics motion_diagnostics_; // lifetime totals; no I/O or timing policy
    CompiledPlan plan_;
    InputState state_;
    OutputComposition composer_;
    TemporalState temporal_;
    GyroPipeline gyro_;
    gyro_calibration::ZeroRateBias calibration_;
    quaternion_motion::Pipeline quaternion_motion_;
    std::optional<quaternion_motion::Config> diagnostic_quaternion_;
    bool quaternion_trace_enabled_{};
    struct QuaternionAxisState { TargetReference x,y; std::array<std::int32_t,2> value{}; };
    std::map<std::pair<SourceKey,std::uint64_t>,QuaternionAxisState> quaternion_axes_;
    std::map<std::pair<SourceKey,std::uint64_t>,std::array<double,2>> quaternion_mouse_residual_;
    struct VirtualImuHold {
        quaternion_motion::Config::VirtualImuTargets targets;
        std::array<std::int32_t,3> accel{},gyro{};
        std::array<std::uint64_t,16> intervals_ns{};
        unsigned interval_count{},interval_next{};
        std::uint64_t arrival_ns{},deadline_ns{},source_sequence{};
        bool expired{};
    };
    std::map<std::pair<SourceKey,std::uint64_t>,VirtualImuHold> virtual_imu_;
    BasicMotion basic_motion_;
    CameraActions camera_actions_;
    std::uint64_t sequence_{}, timestamp_{};
    std::uint64_t logical_time_{};
    bool stopped_{};
};


} // namespace mapper::core
