#pragma once
#include "core/mapping/basic_motion.h"
#include "core/state/temporal.h"
#include <memory>

namespace mapper::core {
class GyroPipeline {
public:
    static void validate(const BasicProfile&);
    std::vector<MotionContribution> consume(const BasicProfile&, const SourceKey&, const SourceState&, const TemporalState&, std::vector<quaternion_motion::Result>&);
    std::vector<MappingContribution> axis_contributions(const BasicProfile&) const;
    std::optional<std::uint64_t> next_deadline() const noexcept;
    void advance(std::uint64_t now);
    void reset_posture();
    std::uint64_t posture_generation(const SourceKey&,BindingId) const;
    void reconcile(const BasicProfile&, const InputState&, const TemporalState&);
    void erase(const SourceKey&, bool preserve_posture=false);
    void clear() noexcept { history_.clear(); cadence_.clear(); }
    void swap(GyroPipeline& other) noexcept { history_.swap(other.history_); cadence_.swap(other.cadence_); }
private:
    struct Key {
        SourceKey logical;
        BindingId binding{};
        input::DeviceIdentity sensor;
        std::uint16_t collection_index{UINT16_MAX};
        std::uint8_t report_id{};
        bool operator<(const Key&) const noexcept;
    };
    struct History {
        posture::State posture;
        gyro_filter::Engine filter; quaternion_motion::MatchedTrajectory matched; std::uint64_t time{}; bool initialized{}; double x{}, y{};
        std::array<std::int32_t,2> stick{};
        bool measurement_clock{};std::uint64_t segment{};
        input::SensorTiming timing{input::SensorTiming::Unspecified};
        // Filter history is large. Reset in place rather than materializing an
        // aggregate temporary on the sample callback's limited worker stack.
        void reset() {std::destroy_at(this);std::construct_at(this);}
    };
    std::map<Key, History> history_;
    std::map<Key, ArrivalCadence> cadence_;
};

} // namespace mapper::core
