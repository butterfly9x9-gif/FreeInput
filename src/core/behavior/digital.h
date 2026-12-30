#pragma once
#include "core/behavior/effects.h"
#include "core/mapping/button_behavior.h"
#include "core/mapping/chord_condition.h"
#include <span>
#include <vector>

namespace mapper::core::behavior {
enum class Gesture : Slot { Press, Release, Hold, Double, Chord, Range, Pulse };

struct Input {
    Slot action, channel;
    Gesture gesture;
    bool exclusive{};
    Time duration{}; // release duration, hold threshold or double-click window
    int lower{}, upper{}; // signed hundredths of a percent
    chord_condition::Rule chord;
    std::vector<Slot> members;
    bool continuous{};
};
struct Plan {
    Slot actions{}, channels{}, targets{};
    std::vector<Input> inputs;
    std::vector<Output> outputs;
};
// One runtime per logical input stream. No profile JSON, labels, device APIs,
// timers or behavior history enter the sample path.
class DigitalRuntime {
public:
    enum class Purpose { Mapping, Observe };
    explicit DigitalRuntime(Plan,Purpose=Purpose::Mapping);
    void select(std::span<const unsigned char> enabled,std::span<const unsigned char> inputs={}){
        enabled_=enabled;selected_=inputs;
    }
    bool range_hit(Slot i,int x)const noexcept {
        const auto& in=plan_.inputs[i];
        return x!=0 && x>=in.lower && (x<in.upper || (x==in.upper && recognizers_[i].include_upper));
    }
    void sample(Time, std::span<const int> values, Sink&);
    void advance(Time, Sink&);
    void disconnect(Time, Sink&);
    // One entry per plan input, after all arbitration and deadline processing.
    bool latched()const noexcept {return effects_.latched(plan_.outputs);}
    std::span<const unsigned char> recognized() const noexcept { return recognized_; }
    std::optional<Time> deadline() const noexcept;
private:
    struct Recognition {
        button_behavior::Engine engine;
        Time pulse_end{};
        bool include_upper{true},blocked{};
        explicit Recognition(button_behavior::Config c):engine(c){}
    };
    std::span<const unsigned char> enabled_,selected_;
    bool enabled(Slot i)const{
        return (selected_.empty()||selected_[i])&&(enabled_.empty()||enabled_[plan_.inputs[i].action]);
    }
    Plan plan_;
    std::vector<Recognition> recognizers_;
    Effects effects_;
    std::vector<chord_condition::Sample> keys_, members_;
    std::vector<unsigned char> recognized_, actions_, completed_, chords_;
    std::vector<int> values_;
    Time clock_{};
    void recognize(Time,bool);
    void step(Time, Sink&,bool sample=false);
    void drain(Time, bool inclusive, Sink&);
};
}
