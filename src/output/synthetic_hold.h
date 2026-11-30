#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <array>
#include <span>

namespace mapper::output {
// Internal completed-action visibility, independent of physical Hold timing.
// 100ms follows the documented AntiMicroX release-action press-time baseline;
// the previous 40ms policy missed ordinary slower consumer phases in real output tests.
inline constexpr std::uint64_t synthetic_visibility_ns=100'000'000;
// Keep the existing released-state separation; increasing down visibility must
// not also increase the neutral interval between queued occurrences.
inline constexpr std::uint64_t synthetic_release_visibility_ns=40'000'000;
// Delivery-side bookkeeping, with no clock reads, sleeps or backend operations.
// IDs must include source/session generation and one distinct gesture occurrence.
// Overlapping occurrences merge their visible down state, not their ownership.
// The integration layer submits only changes in the union of physical and lease
// owners. A new occurrence is retained even when the target is already down.
class SyntheticHolds {
public:
    using Id=std::uint64_t;
    struct Lease { Id source{},target{}; std::optional<std::uint64_t> until; };
    enum class EventKind { Requested, Delivered, Expired, Cancelled };
    struct Event { EventKind kind{};Id action{},owner{},target{};std::uint64_t time{},deadline{}; };
    explicit SyntheticHolds(std::uint64_t minimum_ns=synthetic_visibility_ns):minimum_(minimum_ns) {
        if(!minimum_)throw std::invalid_argument("zero synthetic visibility interval");
    }
    void request(Id occurrence,Id source,Id target,std::uint64_t now=0) {
        const auto [it,inserted]=leases_.emplace(occurrence,Lease{source,target,{}});
        if(!inserted && (it->second.source!=source || it->second.target!=target))
            throw std::invalid_argument("synthetic occurrence identity reused");
        if(inserted)record(EventKind::Requested,occurrence,it->second,now);
    }
    // Called ONLY after the route successfully submits down. Repeated complete
    // frames must not extend an already acknowledged lease.
    void delivered(Id occurrence,std::uint64_t now) {
        auto it=leases_.find(occurrence);if(it==leases_.end())return;
        if(it->second.until)return;
        if(now>UINT64_MAX-minimum_)throw std::overflow_error("synthetic deadline overflow");
        it->second.until=now+minimum_;
        record(EventKind::Delivered,occurrence,it->second,now);
    }
    void expire(std::uint64_t now) {
        std::erase_if(leases_,[&](const auto& item){if(!item.second.until || now<*item.second.until)return false;record(EventKind::Expired,item.first,item.second,now);return true;});
    }
    bool holds(Id target) const {
        return std::any_of(leases_.begin(),leases_.end(),[&](const auto& item){return item.second.target==target;});
    }
    std::optional<std::uint64_t> deadline() const {
        std::optional<std::uint64_t> result;
        for(const auto& [id,lease]:leases_)if(lease.until&&(!result||*lease.until<*result))result=lease.until;
        return result;
    }
    void cancel_source(Id source,std::uint64_t now=0) {std::erase_if(leases_,[&](const auto& item){if(item.second.source!=source)return false;record(EventKind::Cancelled,item.first,item.second,now);return true;});}
    void cancel(Id occurrence,std::uint64_t now=0) {auto it=leases_.find(occurrence);if(it!=leases_.end()){record(EventKind::Cancelled,occurrence,it->second,now);leases_.erase(it);}}
    void clear(std::uint64_t now=0) noexcept {for(const auto& [id,lease]:leases_)record(EventKind::Cancelled,id,lease,now);leases_.clear();}
    std::span<const Event> trace()const{return {trace_.data(),trace_size_};}
    std::uint64_t trace_dropped()const{return trace_dropped_;}
    void reset_trace(){trace_size_=0;trace_dropped_=0;}
    std::size_t size() const noexcept {return leases_.size();}
    bool contains(Id id) const {return leases_.contains(id);}
    const Lease* find(Id id)const{auto it=leases_.find(id);return it==leases_.end()?nullptr:&it->second;}
private:
    void record(EventKind kind,Id action,const Lease& lease,std::uint64_t now)noexcept {
        if(trace_size_==trace_.size()){++trace_dropped_;return;}
        trace_[trace_size_++]={kind,action,lease.source,lease.target,now,lease.until.value_or(0)};
    }
    std::array<Event,256> trace_{};
    std::size_t trace_size_{};
    std::uint64_t trace_dropped_{};
    std::uint64_t minimum_;
    std::map<Id,Lease> leases_;
};
}
