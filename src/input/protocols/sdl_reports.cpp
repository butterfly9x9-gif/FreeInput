#include "input/protocols/sdl_reports.h"
#include "input/standard_hid_output.h"
#include "input/protocols/sdl_report_bridge.h"
#include "input/protocols/sdl_report_slices.h"
#include <array>
#include <cstring>

namespace mapper::input::protocols {
namespace {
namespace slice=sdl_slice;
class Device final:public ProtocolDevice {
    SdlReportFamily family_;Bus bus_;
    slice::ReportState state_;
    slice::SDL_DriverLuna_Context luna_{};
    slice::SDL_DriverStadia_Context stadia_{};
    bool first_state_{true};
public:
    Device(SdlReportFamily f,Bus bus):family_(f),bus_(bus){}
    std::shared_ptr<const HidInputDescription> declared_hid_description() const override {
        const auto caps=capabilities();
        auto description=numbered_controls_description(caps.button_count,caps.axis_count,caps.hat_count);
        constexpr const char* buttons[]{"face_a","face_b","face_x","face_y","L1","R1","back","start",
                                        "left_stick_click","right_stick_click","guide"};
        constexpr const char* axes[]{"left_stick_x","left_stick_y","right_stick_x","right_stick_y","LT_analog","RT_analog"};
        for(auto& field:description->fields){
            if(field.kind==HidFieldKind::Button && field.control_index<std::size(buttons))field.editor_semantic=buttons[field.control_index];
            if(field.kind==HidFieldKind::Axis)field.editor_semantic=axes[field.control_index];
            if(field.kind==HidFieldKind::Hat)field.editor_semantic="dpad_hat";
        }
        return description;
    }
    DeviceCapabilities capabilities() const override {
        DeviceCapabilities c;c.button_count=family_==SdlReportFamily::Luna ? 12:13;
        c.axis_count=6;c.hat_count=1;c.battery=family_==SdlReportFamily::Luna && bus_==Bus::Bluetooth;
        // The optional Stadia probe is retained, but device controls are not
        // exposed by this input-only batch. Do not advertise unimplemented rumble.
        return c;
    }
    bool initialize(ProtocolIO& io) override {
        state_={};luna_={};stadia_={};first_state_=true;
        state_.frame.capabilities=capabilities();
        state_.frame.buttons.resize(capabilities().button_count);
        state_.frame.axes={0,0,0,0,-32768,-32768};state_.frame.hats.resize(1);
        if(family_==SdlReportFamily::Stadia){slice::IoDevice device{&io};slice::Stadia_ProbeOutput(&device,&stadia_);}
        return true; // Neither selected input protocol requires a positive setup reply.
    }
    bool consume(RawReport report,UnifiedPhysicalInputFrame& out) override {
        auto b=report.bytes;
        if(b.empty() || b.size()>slice::USB_PACKET_LENGTH)return false;
        bool full=false;
        if(family_==SdlReportFamily::Luna) {
            if(bus_==Bus::Usb){if(b.size()!=10)return false;full=true;}
            else if(b[0]==1){if(b.size()<17)return false;full=true;}
            else if(b[0]==2 || b[0]==4){
                if(b.size()<2 || !std::all_of(b.begin()+2,b.end(),[](auto v){return v==0;}))return false;
            } else return false;
        } else {
            if(b.size()<10 || b[0]!=3)return false;
            // SDL's specified Stadia stick range starts at 0x01. Reject 0,
            // rather than casting an out-of-range float to Sint16.
            if(std::any_of(b.begin()+4,b.begin()+8,[](auto v){return v==0;}))return false;
            full=true;
        }
        std::array<std::uint8_t,slice::USB_PACKET_LENGTH> bytes{};
        std::copy(b.begin(),b.end(),bytes.begin());
        // SDL handlers publish changed digital fields only. Force the first
        // complete snapshot, so a zero-coded Hat/up is not mistaken for the
        // default centered state. Auxiliary Guide/Battery reports do not consume
        // this priming step. Subsequent reports preserve their original history.
        if(full && first_state_) {
            auto* last=family_==SdlReportFamily::Luna ? luna_.last_state:stadia_.last_state;
            for(std::size_t i=0;i<b.size();++i)last[i]=std::uint8_t(~bytes[i]);
            first_state_=false;
        }
        state_.timestamp_ns=report.arrival_timestamp_ns;
        state_.invalid=false;
        if(family_==SdlReportFamily::Stadia)
            slice::HIDAPI_DriverStadia_HandleStatePacket(&state_,&stadia_,bytes.data(),int(b.size()));
        else if(bus_==Bus::Usb)
            slice::HIDAPI_DriverLuna_HandleUSBStatePacket(&state_,&luna_,bytes.data(),int(b.size()));
        else slice::HIDAPI_DriverLuna_HandleBluetoothStatePacket(&state_,&luna_,bytes.data(),int(b.size()));
        if(state_.invalid)return false;
        state_.frame.valid=true;state_.frame.sequence=report.sequence;state_.frame.timestamp_ns=report.arrival_timestamp_ns;
        out=state_.frame;return true;
    }
    void shutdown(ProtocolIO&) noexcept override {state_={};luna_={};stadia_={};first_state_=true;}
};
}
std::string_view SdlReportDriver::id() const noexcept {return family_==SdlReportFamily::Luna ? "sdl-luna-hid":"sdl-stadia-hid";}
bool SdlReportDriver::matches(const ProtocolCandidate& c) const noexcept {
    const auto& i=c.device.identity;
    if(c.source_kind!=InputSourceKind::RawReport || c.device_class==SourceDeviceClass::Virtual ||
       i.usage_page!=1 || (i.usage!=4 && i.usage!=5))return false;
    if(family_==SdlReportFamily::Stadia)
        return (i.bus==Bus::Usb || i.bus==Bus::Bluetooth) && slice::SDL_IsJoystickGoogleStadiaController(i.vendor_id,i.product_id);
    return (i.bus==Bus::Usb && i.vendor_id==slice::USB_VENDOR_AMAZON &&
            slice::SDL_IsJoystickAmazonLunaController(i.vendor_id,i.product_id)) ||
           (i.bus==Bus::Bluetooth && i.vendor_id==slice::BLUETOOTH_VENDOR_AMAZON &&
            slice::SDL_IsJoystickAmazonLunaController(i.vendor_id,i.product_id));
}
bool SdlReportDriver::permits_input_lifecycle_write(std::span<const std::uint8_t> b) const noexcept {
    // Original Stadia optional, zero-strength initialization probe only.
    return family_==SdlReportFamily::Stadia && b.size()==5 && b[0]==5 &&
        std::all_of(b.begin()+1,b.end(),[](auto v){return v==0;});
}
std::unique_ptr<ProtocolDevice> SdlReportDriver::create(const ProtocolCandidate& c) const {
    return matches(c) ? std::make_unique<Device>(family_,c.device.identity.bus):nullptr;
}
}
