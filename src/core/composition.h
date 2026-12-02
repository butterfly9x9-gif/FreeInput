#pragma once
#include <set>
#include <tuple>
#include "core/mapping/basic_mapping.h"
namespace mapper::core {
class OutputComposition {
public:
    UnifiedOutputFrame compose(const BasicProfile&, const std::vector<MappingContribution>&,
                               std::uint64_t, std::uint64_t);
    void append_motion(UnifiedOutputFrame&, const std::vector<struct MotionContribution>&) const;
    void swap(OutputComposition&) noexcept;
private:
    struct EventTarget {
        EventKind kind;
        std::uint16_t code;
        bool operator<(const EventTarget&) const noexcept;
    };
    std::map<EventTarget, bool> held_events_;
    std::set<std::tuple<SourceKey,BindingId,std::uint16_t>> held_wheels_;
    std::map<std::pair<HidOutputSelector,HidOutputKind>,std::int32_t> hid_known_;
    std::size_t button_extent_{}, axis_extent_{}, hat_extent_{};
};
}
