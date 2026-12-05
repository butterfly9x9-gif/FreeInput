#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace mapper::timing {
// Mapper consumer policy for reports without a trustworthy sensor clock.
// One observation is one Host report arrival, not a physical sample time.
struct ArrivalCadence {
    // Startup reference only; replaced as soon as Host cadence is observed.
    std::uint64_t last_arrival{}, timeline{}, interval{5'000'000}, remainder{},gap_sum{}, arrival_sum{}, long_sum{};
    std::array<std::uint64_t,4> gaps{};
    std::array<std::uint64_t,32> arrivals{};
    std::size_t gap_count{},gap_next{},arrival_count{},arrival_next{};
    unsigned long_count{};
    unsigned fast_count{};
    std::uint64_t fast_sum{};
    bool fast_confirmed{};
    bool slow_confirmed{},started{};
    std::uint64_t observe(std::uint64_t arrival,std::size_t samples);
};
inline std::uint64_t ArrivalCadence::observe(std::uint64_t arrival,std::size_t samples) {
    if(!started) { started=true; last_arrival=arrival; return 0; }
    if(arrival<=last_arrival || !samples) return interval;
    const auto gap=arrival-last_arrival;
    last_arrival=arrival;
    // After a genuine long interruption, there is no evidence for how many
    // physical samples were taken or retained. Rebase this report without
    // turning the silence into movement; learn the new cadence thereafter.
    if(gap>250'000'000) {
        arrival_count=arrival_next=gap_count=gap_next=0;
        arrival_sum=gap_sum=long_sum=remainder=0;
        long_count=fast_count=0;fast_sum=0;fast_confirmed=false;slow_confirmed=false;interval=5'000'000;
        return 0;
    }
    if(arrival_count==arrivals.size()) arrival_sum-=arrivals[arrival_next];
    else ++arrival_count;
    arrivals[arrival_next]=gap;arrival_sum+=gap;
    arrival_next=(arrival_next+1)%arrivals.size();
    const auto record=[&](std::uint64_t accepted) {
        if(gap_count==gaps.size()) gap_sum-=gaps[gap_next];
        else ++gap_count;
        gaps[gap_next]=accepted;gap_sum+=accepted;
        gap_next=(gap_next+1)%gaps.size();
        const auto report_period=gap_sum/gap_count;
        interval=report_period/samples;
        remainder=report_period%samples;
    };
    if(gap<500'000) {
        // Stable high-rate reports are not USB backlog merely because their
        // interval is below 0.5 ms (8 kHz is 125 us). Confirm repeated cadence
        // before switching from a slower learned rate to a fast one.
        const auto cadence_matches=[](std::uint64_t a,std::uint64_t b){return (a>b?a-b:b-a)<=std::max<std::uint64_t>(a/3,2'000);};
        if(fast_confirmed&&cadence_matches(samples*interval,gap))record(gap);
        else {
            if(!fast_count||!cadence_matches(fast_sum/fast_count,gap)){fast_count=0;fast_sum=0;}
            ++fast_count;fast_sum+=gap;
            if(fast_count==3){const auto period=fast_sum/3;gaps.fill(period);gap_sum=period*gaps.size();gap_count=gaps.size();gap_next=0;
                interval=period/samples;remainder=period%samples;fast_confirmed=true;fast_count=0;fast_sum=0;}
        }
        long_count=0;long_sum=0;
    } else if(gap<=30'000'000) {
        fast_count=0;fast_sum=0;fast_confirmed=false;
        long_count=0;long_sum=0;slow_confirmed=false;record(gap);
    } else if(gap>30'000'000 && gap<=std::numeric_limits<std::uint64_t>::max()/4) {
        const auto cadence_matches=[](std::uint64_t a,std::uint64_t b) {
            const auto difference=a>b?a-b:b-a;
            return difference<=std::max<std::uint64_t>(a/2,2'000'000);
        };
        if(slow_confirmed && interval && cadence_matches(samples*interval,gap)) {
            long_count=0;long_sum=0;record(gap);
        } else {
            if(!long_count || !cadence_matches(long_sum/long_count,gap)) {long_count=0;long_sum=0;}
            ++long_count;long_sum+=gap;
            if(long_count==3) {
                const auto period=long_sum/3;
                gaps.fill(period);gap_sum=period*gaps.size();
                gap_count=gaps.size();gap_next=0;
                interval=period/samples;remainder=period%samples;slow_confirmed=true;
                long_count=0;long_sum=0;
            }
        }
    } else { long_count=0;long_sum=0; }
    unsigned long_gaps=0,short_gaps=0;
    std::uint64_t long_excess=0,short_deficit=0;
    const auto window_period=arrival_count?arrival_sum/arrival_count:0;
    for(std::size_t i=0;i<arrival_count;++i) {
        const auto observed=arrivals[i];
        if(observed>30'000'000) {++long_gaps;if(observed>window_period)long_excess+=observed-window_period;}
        if(observed<2'000'000) {++short_gaps;if(observed<window_period)short_deficit+=window_period-observed;}
    }
    if(arrival_count>=16 && long_gaps && short_gaps && long_excess<=3*short_deficit) {
        interval=window_period/samples;
        remainder=window_period%samples;
    }
    return interval;
}

} // namespace mapper::timing
