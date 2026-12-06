#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace mapper::timing {
// Bounded observations of opaque sample identities. No controller, quantity,
// batch size, slot permutation or sampling frequency is a policy constant.
// Value equality supplies evidence, never proof of a physical sampling clock.
class BatchWindow {
public:
    using Token=std::vector<std::int64_t>;
    using Batch=std::vector<Token>;
    enum class Mode { Independent, Reconstructed };
    struct Selection {
        std::vector<std::size_t> indices;
        std::uint64_t period_ns{};
        bool changed{},faster{};
        Mode mode{Mode::Independent};
    };
    Mode mode() const noexcept {return reconstructed_?Mode::Reconstructed:Mode::Independent;}
    bool confirmed() const noexcept {return confirmed_;}
    bool faster_than_reports() const {
        return confirmed_&&!advances_.empty()&&
            std::accumulate(advances_.begin(),advances_.end(),std::size_t{})>advances_.size();
    }
    Selection observe(const Batch& batch,std::uint64_t arrival) {
        if(batch.empty())return {};
        if(batch.size()>64)throw std::invalid_argument("sample window exceeds bounded identity tracker");
        if(!previous_.empty()&&(batch.size()!=previous_.size()||arrival<last_arrival_||arrival-last_arrival_>250'000'000))*this=BatchWindow{};
        const auto size=batch.size();
        if(aliases_.empty())aliases_.resize(size*size);
        const bool same=batch==previous_;
        bool relation_changed=false;
        // Learn slot equivalence only as complete values change together.
        // A stationary equality earns no evidence. Contradictory values remove
        // the relation immediately, so prior inference cannot discard them.
        for(std::size_t i=0;i<size;++i)for(std::size_t j=0;j<i;++j){
            auto& evidence=aliases_[i*size+j];const bool before=evidence>=required_evidence;
            if(batch[i]!=batch[j])evidence=0;
            else if(!previous_.empty()&&batch[i]!=previous_[i]&&batch[j]!=previous_[j])
                evidence=std::min(required_evidence,evidence+1);
            relation_changed|=before!=(evidence>=required_evidence);
        }
        std::vector<std::size_t> positions;
        for(std::size_t i=0;i<size;++i){
            const bool alias=std::any_of(positions.begin(),positions.end(),[&](auto j){return aliases_[i*size+j]>=required_evidence;});
            if(!alias)positions.push_back(i);
        }
        std::vector<std::size_t> advanced;
        for(auto i:positions)if(std::find(previous_.begin(),previous_.end(),batch[i])==previous_.end())advanced.push_back(i);
        const bool shared=advanced.size()<positions.size();
        const bool equivalent=positions.size()<size;
        const bool proposal=shared||equivalent;
        const bool was_confirmed=confirmed_,was_reconstructed=reconstructed_;
        if(!previous_.empty()&&!same){
            if(proposal!=candidate_){candidate_=proposal;evidence_=0;}
            evidence_=std::min(required_evidence,evidence_+1);
            if(evidence_>=required_evidence){confirmed_=true;reconstructed_=candidate_;}
        }
        Selection result;
        result.changed=relation_changed||was_confirmed!=confirmed_||was_reconstructed!=reconstructed_;
        if(result.changed){advances_.clear();intervals_.clear();last_update_=last_emit_=0;}
        const auto all=[&]{result.indices.resize(size);std::iota(result.indices.begin(),result.indices.end(),0);};
        const bool one_state=confirmed_&&reconstructed_&&positions.size()==1;
        if(one_state&&!same)record_update(arrival,1);
        if(!confirmed_) {
            // No confirmed sample clock: use one current observation without
            // asserting that each declared slot is a new time instant. Raw
            // descriptor/report data is never changed by this consumer view.
            result.indices.push_back(size-1);
        }else if(!reconstructed_)all();
        else if(one_state){
            const auto period=estimated_period();
            if(!last_emit_||!period||arrival-last_emit_>=period)result.indices=positions;
        }
        else if(!advanced.empty())result.indices=advanced;
        else if(std::all_of(batch.begin(),batch.end(),[&](const auto& v){return v==batch.front();})){
            const auto period=estimated_period();
            if(!last_emit_||!period||arrival-last_emit_>=period)result.indices.push_back(positions.back());
        }
        if(confirmed_&&!same&&!one_state&&!result.indices.empty()&&(!reconstructed_||!advanced.empty()))record_update(arrival,result.indices.size());
        if(!result.indices.empty()){
            const auto period=estimated_period();
            if((same||one_state)&&period&&last_emit_&&arrival>=last_emit_)last_emit_+=((arrival-last_emit_)/period)*period;
            else last_emit_=arrival;
        }
        if(confirmed_){advances_.push_back(result.indices.size());if(advances_.size()>32)advances_.pop_front();}
        result.period_ns=confirmed_?estimated_period():0;result.mode=mode();result.faster=faster_than_reports();
        previous_=batch;last_arrival_=arrival;
        return result;
    }
private:
    static constexpr unsigned required_evidence=8;
    void record_update(std::uint64_t time,std::size_t count) {
        if(last_update_&&time>last_update_){
            const auto gap=time-last_update_,period=estimated_period();
            if(!period||gap<=period*std::max<std::size_t>(count,1)*4){
                intervals_.push_back({gap,count});if(intervals_.size()>32)intervals_.pop_front();
            }
        }
        last_update_=time;
    }
    std::uint64_t estimated_period() const {
        std::uint64_t elapsed=0,count=0;
        for(const auto& r:intervals_){elapsed+=r.first;count+=r.second;}
        return count?std::max<std::uint64_t>(1,elapsed/count):0;
    }
    Batch previous_;
    std::vector<unsigned> aliases_;
    unsigned evidence_{};
    bool candidate_{},confirmed_{},reconstructed_{};
    std::uint64_t last_arrival_{},last_update_{},last_emit_{};
    std::deque<std::pair<std::uint64_t,std::size_t>> intervals_;
    std::deque<std::size_t> advances_;
};
}
