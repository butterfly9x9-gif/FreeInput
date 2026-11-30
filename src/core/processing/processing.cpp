#include "core/processing/processing.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace mapper::core::processing {
namespace {
double lower(Domain d) { return d == Domain::Signed ? -1.0 : 0.0; }
double finite(double value) {
    if (!std::isfinite(value)) throw std::invalid_argument("non-finite Processing value or configuration");
    return value;
}
void validate(const Operation& op) {
    std::visit([](const auto& p) {
        using T = std::decay_t<decltype(p)>;
        if constexpr (std::is_same_v<T, Scale>) finite(p.factor);
        else if constexpr (std::is_same_v<T, Offset>) finite(p.amount);
        else if constexpr (std::is_same_v<T, Clamp>) {
            if (finite(p.minimum) > finite(p.maximum)) throw std::invalid_argument("reversed clamp bounds");
        } else if constexpr (std::is_same_v<T, Deadzone>) {
            if (finite(p.threshold) < 0 || p.threshold >= 1) throw std::invalid_argument("deadzone requires 0 <= d < 1");
        } else if constexpr (std::is_same_v<T, Curve>) {
            if (finite(p.exponent) < .1 || p.exponent > 10) throw std::invalid_argument("curve exponent requires 0.1 <= e <= 10");
        }
    }, op);
}
double evaluate(double x, const Operation& op, Domain domain) {
    return std::visit([=](const auto& p) mutable -> double {
        using T = std::decay_t<decltype(p)>;
        if constexpr (std::is_same_v<T, Scale>) return x * p.factor;
        else if constexpr (std::is_same_v<T, Offset>) return x + p.amount;
        else if constexpr (std::is_same_v<T, Invert>) return domain == Domain::Signed ? -x : 1 - x;
        else if constexpr (std::is_same_v<T, Clamp>) return std::clamp(x, p.minimum, p.maximum);
        else if constexpr (std::is_same_v<T, Deadzone>) {
            // Deadzone and Curve are normalized-domain operations; saturate
            // their argument explicitly if earlier scale/offset exceeded it.
            x = std::clamp(x, lower(domain), 1.0);
            const auto magnitude = std::abs(x);
            if (magnitude <= p.threshold) return 0;
            return std::copysign((magnitude - p.threshold) / (1 - p.threshold), x);
        } else {
            x = std::clamp(x, lower(domain), 1.0);
            return std::copysign(std::pow(std::abs(x), p.exponent), x);
        }
    }, op);
}
}
Chain::Chain(ChainSpec spec) : domain_(spec.domain), operations_(std::move(spec.operations)) {
    if (domain_ != Domain::Signed && domain_ != Domain::Unipolar) throw std::invalid_argument("unknown numeric domain");
    // Each operation is monotonic (possibly decreasing), so its extrema on the
    // current interval are at the endpoints. Reject intermediate overflow at
    // setup, including overflow that a later clamp would otherwise conceal.
    double lo = lower(domain_), hi = 1;
    for (const auto& op : operations_) {
        validate(op);
        const auto a = finite(evaluate(lo, op, domain_));
        const auto b = finite(evaluate(hi, op, domain_));
        lo = std::min(a, b); hi = std::max(a, b);
    }
}
double Chain::apply(double x) const {
    if (finite(x) < lower(domain_) || x > 1) throw std::invalid_argument("Processing input outside declared domain");
    for (const auto& op : operations_) x = finite(evaluate(x, op, domain_));
    return std::clamp(x, lower(domain_), 1.0);
}
std::int16_t Chain::apply_axis(std::int16_t raw) const {
    const double x = domain_ == Domain::Signed ? (raw < 0 ? raw / 32768.0 : raw / 32767.0)
                                             : (static_cast<double>(raw) + 32768) / 65535.0;
    const auto value = apply(x);
    const auto quantized = std::lround(value * (value < 0 ? 32768.0 : 32767.0));
    return static_cast<std::int16_t>(quantized);
}
} // namespace mapper::core::processing
