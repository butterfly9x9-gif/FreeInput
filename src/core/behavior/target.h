#pragma once
#include "core/behavior/samples.h"
#include "core/behavior/response.h"
#include "core/behavior/turn_timing.h"
#include <variant>

namespace mapper::core::behavior {
struct AxisResponse {
    double scale{100};
    Curve curve;
    double project(double value,double size,double range=1) const;
};
// Only the response math is shared. A pointer speed has no degrees/s
// calibration, and a virtual stick has no counts-per-degree settings.
struct AxisTravel { AxisResponse x,y; };
struct PadTravel { AxisResponse x,y; Vec full{360,360}; };
struct MouseSpeed { AxisResponse x,y; };
struct MouseView {
    Vec counts_per_degree;
    bool follow{true};
    TurnTiming timing;
};
struct FixedTravel { Vec offset; };
struct Route {
    enum class Kind {Digital,Keys,Mouse,Analog,Motion,Touch} kind{};
    std::variant<std::monostate,AxisTravel,PadTravel,MouseSpeed,MouseView,FixedTravel> transfer;
    template<class T> bool is()const{return std::holds_alternative<T>(transfer);}
    enum class Surface {Fixed,Click,Raw,Absolute,Relative,Offset} surface{};
    Slot action{},port{};
    std::array<Slot,4> keys{};
    int slot{-1},space{};
    double radius{.4},limitDps{};
    enum class Projection {Vector,Split,X,Y} projection{};
    bool raw{};
    bool fallback{}; // A default sensor route yields to explicit output ownership.
    Vec point{},sign{1,1};
    Vec project(const Signal&) const;
    Vec project(const ActionSignal&) const;
};
}
