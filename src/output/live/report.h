#pragma once
#include <cstdint>
#include <vector>

namespace mapper::output::live {
struct Field { std::uint16_t page{},usage{};std::int32_t kind{},value{};float normalized{}; };
struct SensorSample {
    std::uint16_t page{},usage{};
    std::int32_t micro_si{};
    std::uint64_t timestamp_ns{},host_arrival_ns{},measurement_ns{},segment{};
    std::uint64_t source_lo{},source_hi{},source_instance{},report_sequence{};
    std::uint16_t ordinal{};
    std::uint8_t basis{};
    double matched_si{},matched_interval{};
    std::uint64_t motion_id{},trajectory_segment{};
};
struct Report {
    std::vector<Field> fields;
    std::vector<SensorSample> samples;
    bool reset{};
};
}
