#pragma once

#include <cstdint>
#include <variant>
#include <vector>

namespace mapper::core::processing {

enum class Domain : std::uint8_t { Signed, Unipolar };
struct Scale { double factor{1}; };
struct Offset { double amount{}; };
struct Invert {};
struct Clamp { double minimum{-1}, maximum{1}; };
struct Deadzone { double threshold{}; };
struct Curve { double exponent{1}; }; // supported range [0.1,10]
using Operation = std::variant<Scale, Offset, Invert, Clamp, Deadzone, Curve>;
struct ChainSpec {
    Domain domain{Domain::Signed};
    std::vector<Operation> operations;
};

// Configuration validation happens once at construction. No time, device,
// Mapping or Output dependency, and no allocation during evaluation.
class Chain {
public:
    explicit Chain(ChainSpec);
    Domain domain() const noexcept { return domain_; }
    // Input must be finite and in domain [-1,1] or [0,1]. Operations execute
    // in declaration order. Final saturation keeps the result in that domain.
    double apply(double normalized) const;
    // Input is the shared int16 full-span carrier. Signed splits normalization
    // at zero; Unipolar maps -32768..32767 to 0..1 explicitly.
    // Output: Signed [-32768,32767], Unipolar [0,32767], neutral zero.
    std::int16_t apply_axis(std::int16_t) const;
private:
    Domain domain_;
    std::vector<Operation> operations_;
};

} // namespace mapper::core::processing
