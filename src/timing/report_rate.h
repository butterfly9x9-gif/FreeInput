#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace mapper::timing {
// Estimates report arrivals, never UI snapshots or repeated channel values.
// Confirmation is a one-way transition for this connection. A remembered
// value may be used immediately, but is checked with fresh observations.
class ReportRateDetector {
public:
    explicit ReportRateDetector(std::uint64_t remembered=0,std::uint64_t minimum=100'000)
        :remembered_(valid(remembered)?remembered:0),minimum_(minimum) {gaps_.reserve(4096);}
    static bool valid(std::uint64_t ns){return ns>=100'000 && ns<=100'000'000;}
    void observe(std::uint64_t arrival) {
        if(confirmed_)return;
        if(!seen_){last_=arrival;seen_=true;return;}
        if(arrival<last_){last_=arrival;reset_window();windows_=0;return;}
        const auto gap=arrival-last_;last_=arrival;
        if(gap>250'000'000){reset_window();windows_=0;return;}
        if(gaps_.size()==16384){reset_window();windows_=0;}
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
        auto period=count?sum/count:0;
        bool good=usable(period)&&outliers*10<=sorted.size()&&
            sorted[sorted.size()/10]*2>=median&&sorted[sorted.size()*9/10]<=median*3/2;
        // Some transports deliver a stable mixture of short and longer gaps
        // (for example Bluetooth connection intervals). That is evidence of
        // an observed mean report rate, not of a faster hidden hardware rate.
        // Keep burst/coalesced reads ineligible; use longer independent windows
        // and require their mean rates to agree before confirming this case.
        bool averaged=false;
        if(!good && usable(median) && sorted.front()>=median/2) {
            if(elapsed_<1'000'000'000)return;
            const auto regular=std::count_if(sorted.begin(),sorted.end(),[&](auto n){
                const auto multiple=(n+median/2)/median;
                return multiple>=1 && multiple<=4 &&
                    std::abs(double(n)-double(multiple*median))<=median*.15;
            });
            if(regular*10>=sorted.size()*9) {
                period=elapsed_/gaps_.size();good=usable(period);averaged=true;
            }
        }
        if(!good){windows_=0;reset_window();return;}
        if(windows_ && (averaged!=averaged_ || std::abs(double(period)-double(sum_/windows_))>double(sum_/windows_)*(averaged?.03:.015)))windows_=0;
        averaged_=averaged;
        if(!windows_)sum_=0;
        sum_+=period;++windows_;
        if(windows_>=3){confirmed_=true;period_=sum_/windows_;}
        reset_window();
    }
    bool confirmed()const{return confirmed_;}
    bool remembered()const{return remembered_&&!confirmed_;}
    std::uint64_t report_period()const{return confirmed_?period_:remembered_;}
private:
    bool usable(std::uint64_t period)const{return period>=minimum_ && period<=100'000'000;}
    void reset_window(){gaps_.clear();elapsed_=0;}
    std::vector<std::uint64_t> gaps_;
    std::uint64_t last_{},elapsed_{},sum_{},period_{},remembered_{};
    std::uint64_t minimum_{100'000};
    unsigned windows_{};bool confirmed_{},seen_{},averaged_{};
};

}
