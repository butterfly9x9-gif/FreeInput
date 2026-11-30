#include "input/native_state.h"
#include <cmath>

namespace mapper::input {
bool normalize_native_axis(double value,NativeAxisDomain domain,std::int16_t& out) noexcept {
    if(!std::isfinite(value)) return false;
    double scaled;
    if(domain==NativeAxisDomain::Signed) {
        if(value < -1 || value > 1) return false;
        scaled=value*(value<0 ? 32768.0 : 32767.0);
    } else if(domain==NativeAxisDomain::Unipolar) {
        if(value<0 || value>1) return false;
        scaled=value*65535.0-32768.0;
    } else return false;
    out=static_cast<std::int16_t>(std::lround(scaled));return true;
}
namespace {
class NativeDevice final : public ProtocolDevice {
    DeviceCapabilities caps_;
public:
    explicit NativeDevice(DeviceCapabilities caps):caps_(caps) {}
    bool initialize(ProtocolIO&) override {return true;}
    DeviceCapabilities capabilities() const override {return caps_;}
    bool consume(RawReport,UnifiedPhysicalInputFrame&) override {return false;}
    bool consume_native(const UnifiedPhysicalInputFrame& state,UnifiedPhysicalInputFrame& out) override {
        const auto& c=state.capabilities;
        if(!valid_frame_shape(state) || c.button_count!=caps_.button_count || c.axis_count!=caps_.axis_count ||
           c.hat_count!=caps_.hat_count || c.touch_contacts!=caps_.touch_contacts || c.gyro!=caps_.gyro ||
           c.accel!=caps_.accel || c.battery!=caps_.battery || c.rumble!=caps_.rumble || c.led!=caps_.led) return false;
        for(auto hat:state.hats) if(hat>15) return false;
        for(float v:state.gyro) if(!std::isfinite(v)) return false;
        for(float v:state.accel) if(!std::isfinite(v)) return false;
        for(const auto& s:state.sensor_samples) {
            for(float v:s.gyro) if(!std::isfinite(v)) return false;
            for(float v:s.accel) if(!std::isfinite(v)) return false;
        }
        for(const auto& t:state.touch) if(!std::isfinite(t.x) || !std::isfinite(t.y) || !std::isfinite(t.pressure) ||
            t.x<0 || t.x>1 || t.y<0 || t.y>1 || t.pressure<0 || t.pressure>1) return false;
        if(state.battery.valid && (!caps_.battery || !std::isfinite(state.battery.level) || state.battery.level<0 || state.battery.level>1)) return false;
        out=state;return true;
    }
    bool control(std::uint32_t command,std::span<const std::uint8_t> strength,ProtocolIO& io) override {
        if(command!=2 || !caps_.feedback_low_high || strength.size()!=2)return false;
        return io.set_native_rumble(strength[0],strength[1]);
    }
    void shutdown(ProtocolIO&) noexcept override {}
};
}
bool NativeStateDriver::matches(const ProtocolCandidate& c) const noexcept {
    return c.source_kind==InputSourceKind::NativeState && (c.device_class==SourceDeviceClass::Physical || c.device_class==SourceDeviceClass::SessionLogical) &&
        !c.physical_id.empty();
}
std::unique_ptr<ProtocolDevice> NativeStateDriver::create(const ProtocolCandidate& c) const {
    if(!matches(c)) return {};
    return std::make_unique<NativeDevice>(c.device.capabilities);
}
}
