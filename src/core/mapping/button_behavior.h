#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <stdexcept>

namespace mapper::core::button_behavior {
// One physical press cycle, driven only by source edges and Core deadlines.
// The coordinator supplies a completed chord decision before calling update.
enum class Action { Press, Release, Tap, Double, Hold, Chord };
enum class Arbitration { Independent, Exclusive };
struct Config {
    Arbitration arbitration{Arbitration::Independent};
    std::uint64_t hold_ns{250'000'000}, double_ns{250'000'000}, chord_ns{50'000'000};
    bool tap{}, double_click{}, hold{}, chord{};
    bool double_held{}; // activator contract; legacy profiles retain pulse behavior
    void validate() const {
        if (!hold_ns || !double_ns || !chord_ns || hold_ns>10'000'000'000ULL ||
            double_ns>10'000'000'000ULL || chord_ns>10'000'000'000ULL ||
            (arbitration!=Arbitration::Independent && arbitration!=Arbitration::Exclusive))
            throw std::invalid_argument("invalid button behavior timing/arbitration");
    }
};
struct Output { bool press{}, release{}, tap{}, double_click{}, hold{}, chord{}, single{}; };

class Engine {
public:
    explicit Engine(Config config = {}) : config_(config) { config_.validate(); }
    // Pulse actions are acknowledged by the owning coordinator after they have
    // been delivered. The engine never runs a timer or calls an output backend.
    void finish_pulses() noexcept {
        output_.release=output_.tap=output_.single=false;
        if(!config_.double_held)output_.double_click=false;
    }
    void reset() noexcept { *this=Engine(config_); }
    const Output& output() const noexcept { return output_; }
    // Monotonic within this physical-control engine. Every fresh physical
    // Down starts a new gesture even while an older synthetic output action is
    // still queued or visible in the Output worker.
    std::uint64_t generation() const noexcept { return generation_; }
    void consume_cycle() noexcept {
        consumed_=true;waiting_=false;hold_fired_=false;second_=false;double_pending_=false;
        output_.press=output_.tap=output_.single=output_.double_click=output_.hold=false;
    }
    void update(bool valid, bool down, bool chord_won, bool chord_held, std::uint64_t now) {
        if (!valid || (observed_ && now<observation_time_)) { reset(); return; }
        observed_=true;observation_time_=now;
        // Edge at a deadline is resolved first: a release at hold threshold is
        // a hold, and a second press at the double deadline belongs to the pair.
        const bool pressed=down&&!down_, released=!down&&down_;
        if (pressed && waiting_ && now<=double_deadline_) second_=true;
        // Output already owns any previously emitted short occurrence. Clear
        // only that stale Core pulse before deadline processing; advance() may
        // now legitimately resolve an expired first click at this same Down.
        if (pressed) finish_pulses();
        advance(now,pressed&&second_);
        if (pressed) {
            if (generation_ != UINT64_MAX) ++generation_;
            down_=true; pressed_at_=now; consumed_=second_; hold_fired_=false;direct_executed_=false;
            if (second_) {
                waiting_=false;
                double_pending_=config_.chord && config_.arbitration==Arbitration::Exclusive;
                output_.double_click=config_.double_click&&!double_pending_;
            }
        }
        if (chord_won && config_.chord) {
            chord_latched_=true;
            if(config_.arbitration==Arbitration::Exclusive){consumed_=true;waiting_=false;second_=false;double_pending_=false;output_.double_click=false;}
        }
        // Winning a chord consumes the entire cycle; releasing a member must
        // not re-enable the original key while the other member is still held.
        output_.chord=chord_latched_&&chord_held;
        if (released) {
            if(double_pending_){output_.double_click=true;double_pending_=false;}
            output_.release=true;
            if(config_.arbitration==Arbitration::Independent && !hold_fired_ && !second_)output_.tap=config_.tap;
            if (!consumed_ && !hold_fired_ && !second_) {
                if (config_.double_click) {
                    waiting_=true; double_deadline_=add(now,config_.double_ns);
                } else if(config_.arbitration==Arbitration::Exclusive)single();
            }
            down_=false; output_.hold=false; second_=false;
            if(config_.double_held)output_.double_click=false;
            if (!chord_held) chord_latched_=false;
        }
        if (!down && !chord_held) chord_latched_=false;
        refresh(now);
    }
    void advance(std::uint64_t now) { advance(now,false); }
    std::optional<std::uint64_t> next_deadline() const noexcept {
        std::optional<std::uint64_t> result;
        auto take=[&](std::uint64_t d){if(d>time_ && (!result || d<*result))result=d;};
        if(waiting_)take(add(double_deadline_,1));
        if(double_pending_)take(add(add(pressed_at_,config_.chord_ns),1));
        if(down_&&!consumed_&&!hold_fired_) {
            if(config_.hold||config_.tap)take(add(pressed_at_,config_.hold_ns));
            if(config_.chord)take(add(add(pressed_at_,config_.chord_ns),1));
        }
        return result;
    }
private:
    static std::uint64_t add(std::uint64_t a,std::uint64_t b) noexcept { return a>UINT64_MAX-b?UINT64_MAX:a+b; }
    void advance(std::uint64_t now,bool defer_double) {
        // A different source may have advanced the shared Core deadline clock.
        // A valid, ordered edge from this source is not a clock regression.
        // Already delivered actions cannot be undone, but the edge must still
        // release its owner; never reset a held cycle solely for that reason.
        if(initialized_&&now<time_)return;
        initialized_=true;time_=now;
        if(double_pending_&&now-pressed_at_>config_.chord_ns){output_.double_click=true;double_pending_=false;}
        if(waiting_&&now>double_deadline_&&!defer_double) {
            waiting_=false;if(config_.arbitration==Arbitration::Exclusive)single();
        }
        if(down_&&!consumed_&&!hold_fired_&&(config_.hold||config_.tap) && now-pressed_at_>=config_.hold_ns) {
            hold_fired_=true;waiting_=false;
        }
        refresh(now);
    }
    void refresh(std::uint64_t now) {
        output_.hold=config_.hold&&down_&&hold_fired_&&(!chord_latched_||config_.arbitration==Arbitration::Independent);
        output_.press=down_;
        if(config_.arbitration==Arbitration::Exclusive) {
            output_.press=down_&&!consumed_&&!hold_fired_&&!config_.hold&&!config_.double_click&&!config_.tap &&
                (!config_.chord || now-pressed_at_>config_.chord_ns);
        }
        if(output_.press)direct_executed_=true;
    }
    void single() noexcept {
        output_.tap=config_.tap;
        // One Short decision may have several target subscribers. An explicit
        // Tap row must not silently remove the ordinary row's short fallback.
        output_.single=!direct_executed_ && config_.arbitration==Arbitration::Exclusive &&
            (config_.tap || config_.double_click || config_.hold || config_.chord);
    }
    Config config_;
    Output output_;
    bool initialized_{},observed_{},down_{},waiting_{},second_{},consumed_{},hold_fired_{},chord_latched_{},double_pending_{},direct_executed_{};
    std::uint64_t time_{},observation_time_{},pressed_at_{},double_deadline_{},generation_{};
};
} // namespace mapper::core::button_behavior
