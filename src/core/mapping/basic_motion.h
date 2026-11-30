#pragma once
#include "core/mapping/basic_mapping.h"
namespace mapper::core {
struct MotionContribution { SourceKey source; BindingId binding{}; double x{}, y{}; };
class BasicMotion {
public:
    static void validate(const BasicProfile&);
    std::vector<MotionContribution> consume(const BasicProfile&, const SourceKey&, const SourceState&, const TemporalState&);
    void reconcile(const BasicProfile&, const InputState&, const TemporalState&);
    void confirm_liveness(const BasicProfile&, const SourceKey&, std::uint64_t);
    std::optional<std::uint64_t> next_deadline(const BasicProfile&) const noexcept;
    std::vector<MotionContribution> advance(const BasicProfile&, std::uint64_t);
    void erase(const SourceKey& k) { history_.erase(k); flicks_.erase(k); }
    void clear() noexcept { history_.clear(); flicks_.clear(); }
    void swap(BasicMotion& other) noexcept {history_.swap(other.history_); flicks_.swap(other.flicks_);}
private:
    struct History {std::uint64_t time{};bool initialized{};double residual{},value{};
        std::uint64_t confirmed{};bool live{};};
    std::map<SourceKey,std::map<BindingId,History>> history_;
    struct FlickHistory {flick_stick::Engine engine;double residual{};std::optional<std::uint64_t> time;};
    std::map<SourceKey,std::map<BindingId,FlickHistory>> flicks_;
};
}
