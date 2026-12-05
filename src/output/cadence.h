#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace mapper::output {
// Estimates report arrivals, never UI snapshots or repeated channel values.
// Confirmation is a one-way transition for this connection. A remembered
// value may be used immediately, but is checked with fresh observations.
class CadenceDetector {
public:
    explicit CadenceDetector(std::uint64_t remembered=0):remembered_(valid(remembered)?remembered:0) {gaps_.reserve(4096);}
    static bool valid(std::uint64_t ns){return ns>=100'000 && ns<=100'000'000;}
    void observe(std::uint64_t arrival) {
        if(confirmed_)return;
        if(!seen_){last_=arrival;seen_=true;return;}
        if(arrival<last_){last_=arrival;reset_window();windows_=0;return;}
        const auto gap=arrival-last_;last_=arrival;
        if(gap>250'000'000){reset_window();windows_=0;return;}
        if(gaps_.size()==4096){reset_window();windows_=0;}
        gaps_.push_back(gap);elapsed_+=gap;
        if(gaps_.size()<32 || elapsed_<250'000'000)return;
        auto sorted=gaps_;std::sort(sorted.begin(),sorted.end());
        const auto median=sorted[sorted.size()/2];
        const auto outliers=std::count_if(sorted.begin(),sorted.end(),[&](auto n){return n<median/2 || n>median*3/2;});
        // Occasional missing reports / delayed reads must not permanently
        // lower the fixed clock. Estimate the ordinary arrival interval,
        // and require agreement across independent windows. Frequent bursts
        // (including equal-timestamp reads) are insufficient evidence.
        std::uint64_t sum=0,count=0;
        for(const auto n:sorted)if(n>=median/2&&n<=median*3/2){sum+=n;++count;}
        const auto period=count?sum/count:0;
        const bool good=valid(period)&&outliers*10<=sorted.size()&&
            sorted[sorted.size()/10]*2>=median&&sorted[sorted.size()*9/10]<=median*3/2;
        if(!good){windows_=0;reset_window();return;}
        if(windows_ && std::abs(double(period)-double(sum_/windows_))>double(sum_/windows_)*.015)windows_=0;
        if(!windows_)sum_=0;
        sum_+=period;++windows_;
        if(windows_>=3){confirmed_=true;period_=sum_/windows_;}
        reset_window();
    }
    bool confirmed()const{return confirmed_;}
    bool remembered()const{return remembered_&&!confirmed_;}
    std::uint64_t report_period()const{return confirmed_?period_:remembered_;}
private:
    void reset_window(){gaps_.clear();elapsed_=0;}
    std::vector<std::uint64_t> gaps_;
    std::uint64_t last_{},elapsed_{},sum_{},period_{},remembered_{};
    unsigned windows_{};bool confirmed_{},seen_{};
};

// A phase-locked grid. Waking late never redefines the period/phase. Skipped
// empty slots do not manufacture measurements or repeat relative movement.
class FixedTickClock {
public:
    void reset(std::uint64_t now,std::uint64_t period=2'000'000){period_=period;next_=now+period;}
    void set_period(std::uint64_t period){if(period)period_=period;}
    std::uint64_t period()const{return period_;}
    std::uint64_t deadline()const{return next_;}
    std::uint64_t at_or_after(std::uint64_t time)const{
        if(time<=next_)return next_;
        const auto delta=time-next_;
        return next_+(delta/period_+(delta%period_!=0))*period_;
    }
    std::uint64_t latest_due(std::uint64_t now)const{
        return now<next_?next_:next_+(now-next_)/period_*period_;
    }
    void advance(std::uint64_t now){if(now>=next_)next_+=((now-next_)/period_+1)*period_;}
private:
    std::uint64_t period_{2'000'000},next_{};
};
}
