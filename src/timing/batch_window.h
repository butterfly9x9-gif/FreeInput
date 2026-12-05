#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <numeric>
#include <vector>

namespace mapper::timing {
// Consumer inference, never a physical sensor-clock claim. Tokens are exact
// declared values from a coherent sample, not one changing gyro component.
// A constant or quantized value alone supplies no evidence of window overlap.
class BatchWindow {
public:
    using Token=std::vector<std::int64_t>;
    using Batch=std::vector<Token>;
    enum class Mode { Independent, Rolling, Replicated };
    struct Selection {
        std::vector<std::size_t> indices;
        std::uint64_t period_ns{};
        bool changed{},faster{};
        Mode mode{Mode::Independent};
    };
    Mode mode() const noexcept {return mode_;}
    bool faster_than_reports() const {
        return mode_==Mode::Rolling&&!advances_.empty()&&
            std::accumulate(advances_.begin(),advances_.end(),std::size_t{})>advances_.size();
    }
    Selection observe(const Batch& batch,std::uint64_t arrival) {
        if(batch.empty())return {};
        if(!previous_.empty() && (batch.size()!=previous_.size() || arrival<last_arrival_ ||
           arrival-last_arrival_>250'000'000)) *this=BatchWindow{};
        Selection result;
        const bool uniform=std::all_of(batch.begin(),batch.end(),[&](const auto& v){return v==batch.front();});
        const bool prior_uniform=!previous_.empty()&&std::all_of(previous_.begin(),previous_.end(),[&](const auto& v){return v==previous_.front();});
        const bool same=batch==previous_;
        std::size_t overlap=0;
        if(previous_.size()==batch.size())for(std::size_t n=batch.size();n>0;--n)
            if(std::equal(previous_.end()-n,previous_.end(),batch.begin())){overlap=n;break;}
        const auto old_mode=mode_;
        if(!previous_.empty()&&!same&&batch.size()>1) {
            // Several distinct shifted windows are required. One coincidental
            // equality (including all-equal still input) cannot switch policy.
            if(!uniform&&!prior_uniform&&overlap>0&&overlap<batch.size()) {
                rolling_evidence_=std::min(8u,rolling_evidence_+1);replicated_evidence_=contradictions_=0;
                if(rolling_evidence_>=8)mode_=Mode::Rolling;
            } else if(uniform&&prior_uniform) {
                replicated_evidence_=std::min(8u,replicated_evidence_+1);rolling_evidence_=contradictions_=0;
                if(replicated_evidence_>=8)mode_=Mode::Replicated;
            } else if(!uniform) {
                rolling_evidence_=replicated_evidence_=0;
                // A lost packet may break one overlap. Sustained evidence is
                // needed before replacing an established model.
                contradictions_=std::min(8u,contradictions_+1);
                if(contradictions_>=8)mode_=Mode::Independent;
            }
        }
        result.changed=old_mode!=mode_;
        if(result.changed){advances_.clear();intervals_.clear();last_update_=0;last_emit_=0;}
        const auto all=[&]{result.indices.resize(batch.size());std::iota(result.indices.begin(),result.indices.end(),0);};
        const bool uncertain=!same && ((mode_==Mode::Rolling&&overlap==0) ||
                                       (mode_==Mode::Replicated&&!uniform));
        if(mode_==Mode::Independent||uncertain)all();
        else if(mode_==Mode::Rolling) {
            if(!same) {
                const auto begin=overlap<batch.size()?overlap:batch.size()-1;
                for(auto i=begin;i<batch.size();++i)result.indices.push_back(i);
            } else if(uniform) {
                // Once a rolling model is established, a constant window is
                // ambiguous. Preserve its learned time, not 'zero new motion'.
                const auto period=estimated_period();
                const auto due=period&&last_emit_?(arrival-last_emit_)/period:1;
                const auto count=std::min<std::size_t>(batch.size(),due);
                for(auto i=batch.size()-count;i<batch.size();++i)result.indices.push_back(i);
            }
        } else {
            // All slots repeatedly carry one snapshot. Infer its update period
            // from changes, then sample-and-hold on that period when constant.
            if(!same)record_update(arrival,1);
            const auto period=estimated_period();
            if(!last_emit_||!period||arrival-last_emit_>=period)
                result.indices.push_back(batch.size()-1);
        }
        if(mode_==Mode::Rolling&&!same&&!uncertain&&!result.indices.empty())record_update(arrival,result.indices.size());
        if(!result.indices.empty()) {
            const auto period=estimated_period();
            if(period&&last_emit_&&(mode_==Mode::Replicated||(same&&uniform))&&arrival>=last_emit_)
                last_emit_+=((arrival-last_emit_)/period)*period;
            else last_emit_=arrival;
        }
        // A packet that contradicts the learned pattern is never compressed or
        // stretched using the old rate. Retain it under a new estimate segment.
        if(uncertain)last_update_=arrival;
        result.period_ns=uncertain?0:estimated_period();result.mode=mode_;
        result.changed|=uncertain;
        if(mode_==Mode::Rolling&&!uncertain){advances_.push_back(result.indices.size());if(advances_.size()>32)advances_.pop_front();}
        result.faster=faster_than_reports();
        previous_=batch;last_arrival_=arrival;
        return result;
    }
private:
    void record_update(std::uint64_t time,std::size_t count) {
        if(last_update_&&time>last_update_) {
            const auto gap=time-last_update_;
            const auto period=estimated_period();
            // Stillness carries no clock evidence; do not turn a long constant
            // interval into a newly learned low sampling frequency.
            if(!period||gap<=period*std::max<std::size_t>(count,1)*4) {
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
    Mode mode_{Mode::Independent};
    unsigned rolling_evidence_{},replicated_evidence_{},contradictions_{};
    std::uint64_t last_arrival_{},last_update_{},last_emit_{};
    std::deque<std::pair<std::uint64_t,std::size_t>> intervals_;
    std::deque<std::size_t> advances_;
};
}
