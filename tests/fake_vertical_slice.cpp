#include "input/input.h"
#include "core/core.h"
#include "output/output.h"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

struct FakeInput {
    mapper::input::UnifiedPhysicalInputFrame frame(std::uint64_t sequence, bool pressed) const {
        mapper::input::UnifiedPhysicalInputFrame f;
        f.identity = {0x1234, 0x5678, 1, 1, 5, 0, mapper::input::Bus::Usb};
        f.capabilities = {43, 10, 3, true, true, 1};
        f.timestamp_ns = sequence * 1'000'000;
        f.sensor_timestamp_ns = f.timestamp_ns;
        f.sequence = sequence;
        f.valid = true;
        f.buttons.assign(43, false);
        f.buttons[42] = pressed;
        f.axes.assign(10, 0);
        f.axes[9] = 12345;
        f.hats.assign(3, 0);
        f.hats[2] = 2;
        f.gyro = {1.0f, 2.0f, 3.0f};
        f.accel = {4.0f, 5.0f, 6.0f};
        f.touch = {{true, 0.25f, 0.75f, 0.5f}};
        return f;
    }
};

struct FakeOutput final : mapper::output::OutputAdapter {
    std::vector<mapper::core::UnifiedOutputFrame> received;
    bool submit(const mapper::core::UnifiedOutputFrame& frame) override {
        received.push_back(frame);
        return true;
    }
};

} // namespace

int main()
{
    FakeInput source;
    FakeOutput sink;
    mapper::core::CoreProcessor core({{42, mapper::core::EventKind::Keyboard, 30}});
    const auto pressed = source.frame(7, true);
    if (!mapper::input::valid_frame_shape(pressed) ||
        !mapper::output::deliver(core.process(pressed), sink) ||
        sink.received.size() != 1 ||
        sink.received[0].sequence != 7 || sink.received[0].source_timestamp_ns != 7'000'000 ||
        sink.received[0].buttons.size() != 43 || !sink.received[0].buttons[42] ||
        sink.received[0].axes[9] != 12345 || sink.received[0].hats[2] != 2 ||
        sink.received[0].events.size() != 1 || !sink.received[0].events[0].pressed ||
        !mapper::output::deliver(core.process(source.frame(8, false)), sink) ||
        sink.received[1].events.size() != 1 || sink.received[1].events[0].pressed) {
        std::cerr << "fake input -> core -> fake output contract failed\n";
        return 1;
    }
    auto invalid = source.frame(9, false);
    invalid.axes.pop_back();
    try { (void)core.process(invalid); return 1; }
    catch (const std::invalid_argument&) {}
    return 0;
}
