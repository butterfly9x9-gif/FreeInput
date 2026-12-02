#pragma once
#include "core/mapping/camera_actions.h"
#include "core/composition.h"
#include "core/gyro/simple_pipeline.h"
#include "core/touch/actions.h"
#include "core/gyro/sample_stream.h"

namespace mapper::core {
// Source-driven orchestration. Caller delivers all returned frames, including
// lifecycle releases, through its Output Adapter.
class CoreProcessor {
public:
    explicit CoreProcessor(std::vector<ButtonEventBinding> bindings = {});
    explicit CoreProcessor(BasicProfile);
    explicit CoreProcessor(CompiledPlan);
    UnifiedOutputFrame process(const input::UnifiedPhysicalInputFrame& frame);
    UnifiedOutputFrame process(const input::UnifiedPhysicalInputFrame&, std::uint64_t instance);
    // Production delivery entry. Emit every ordered_prefix before the final
    // frame; these sample states must not be coalesced by Output.
    UnifiedOutputFrame process_ordered(const input::UnifiedPhysicalInputFrame&, std::uint64_t instance = 0);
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
    SensorSampleStream sample_stream_;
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
