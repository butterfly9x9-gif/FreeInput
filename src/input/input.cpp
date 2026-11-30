#include "input/input.h"

namespace mapper::input {

bool valid_frame_shape(const UnifiedPhysicalInputFrame& frame) noexcept
{
    if (!frame.valid || frame.buttons.size() != frame.capabilities.button_count ||
        frame.axes.size() != frame.capabilities.axis_count ||
        frame.hats.size() != frame.capabilities.hat_count ||
        frame.touch.size() != frame.capabilities.touch_contacts) return false;
    std::uint64_t previous{};
    for (const auto& sample : frame.sensor_samples) {
        if(sample.measurement_time && (!sample.measurement_time->segment ||
           (sample.timing!=SensorTiming::DeviceClockAnchored &&
            sample.timing!=SensorTiming::ArrivalEstimated)))return false;
        if (sample.timestamp_ns < previous ||
            sample.timestamp_ns > sample.source_arrival_timestamp_ns ||
            sample.source_arrival_timestamp_ns > frame.timestamp_ns)
            return false;
        previous = sample.timestamp_ns;
    }
    return frame.sensor_samples.empty() ||
           frame.sensor_timestamp_ns == frame.sensor_samples.back().timestamp_ns;
}

} // namespace mapper::input
