#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

namespace mapper::core::chord_condition {
enum class Mode { Held, Unordered, Ordered };
enum class Match { Any, All };
struct Rule {
    Mode mode{Mode::Held};
    Match match{Match::All};
    std::uint64_t window_ns{};
    void validate() const {
        if(mode<Mode::Held||mode>Mode::Ordered||match<Match::Any||match>Match::All||
           (mode==Mode::Held?window_ns!=0:window_ns==0||window_ns>2'000'000'000))
            throw std::invalid_argument("invalid chord rule");
    }
};
struct Sample {bool down{};std::optional<std::uint64_t> pressed;};
struct Result {bool active{};std::vector<std::size_t> participants;};
// Evaluate press-edge timestamps, not time since the last frame. A successful
// combination remains held until its required physical inputs are released.
inline Result evaluate(const Rule& rule,Sample primary,std::span<const Sample> members) {
    Result result;
    if(!primary.down||members.empty())return result;
    auto earliest=primary.pressed.value_or(0),latest=earliest;
    for(std::size_t i=0;i<members.size();++i) {
        const auto& m=members[i];bool eligible=m.down;
        if(rule.mode!=Mode::Held) {
            eligible=eligible&&primary.pressed.has_value()&&m.pressed.has_value();
            if(eligible) {
                const auto a=*primary.pressed,b=*m.pressed;
                eligible=rule.mode==Mode::Ordered?(b>a&&b-a<=rule.window_ns):
                    (std::max(a,b)-std::min(a,b)<=rule.window_ns);
                earliest=std::min(earliest,b);latest=std::max(latest,b);
            }
        }
        if(eligible)result.participants.push_back(i);
        else if(rule.match==Match::All)return {};
    }
    if(rule.match==Match::All&&rule.mode!=Mode::Held&&latest-earliest>rule.window_ns)return {};
    result.active=!result.participants.empty();return result;
}
} // namespace mapper::core::chord_condition
