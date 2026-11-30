#include "platform/windows/input/usb_companion.h"
#include <stdexcept>

namespace mapper::platform::windows::input {
namespace {
class Transport final : public mapper::input::DeviceTransport {
    std::shared_ptr<mapper::input::DeviceTransport> hid_;
    UsbCompanionFactory factory_;
    std::unique_ptr<UsbCompanion> usb_;
public:
    Transport(std::shared_ptr<mapper::input::DeviceTransport> hid,UsbCompanionFactory f)
        :hid_(std::move(hid)),factory_(std::move(f)) {
        if(!hid_)throw std::invalid_argument("missing HID transport");
    }
    ~Transport() override {close();}
    bool open(const mapper::input::PlatformDeviceLocator& l) override {
        close();
        if(!hid_->open(l))return false;
        try {if(factory_)usb_=factory_(l);}
        catch(...) {hid_->close();throw;}
        // Absence is not an HID failure. A protocol requiring USB capabilities
        // is rejected by the existing Runtime before initialization/publication.
        return true;
    }
    void close() noexcept override {hid_->stop_receiving();usb_.reset();hid_->close();}
    mapper::input::TransportCapabilities available_capabilities() const noexcept override {
        using namespace mapper::input;
        return hid_->available_capabilities() | (usb_ ?
            capability(TransportCapability::UsbControlIo)|capability(TransportCapability::UsbBulkIo) : 0);
    }
    mapper::input::UsbControlIO* usb_control_io() noexcept override {return usb_.get();}
    mapper::input::UsbBulkIO* usb_bulk_io() noexcept override {return usb_.get();}
    int get_feature(std::span<std::uint8_t> b) override {return hid_->get_feature(b);}
    int send_feature(std::span<const std::uint8_t> b) override {return hid_->send_feature(b);}
    int write(std::span<const std::uint8_t> b) override {return hid_->write(b);}
    bool start_receiving(void* c,Receive r) override {return hid_->start_receiving(c,r);}
    void stop_receiving() noexcept override {hid_->stop_receiving();}
    bool arm_report_wait() override {return hid_->arm_report_wait();}
    mapper::input::ReportWaitStatus wait_next_report(mapper::input::OwnedRawReport& r,std::uint32_t t) override {return hid_->wait_next_report(r,t);}
    void finish_report_wait() noexcept override {hid_->finish_report_wait();}
    void cancel_report_wait() noexcept override {hid_->cancel_report_wait();}
};
}
std::shared_ptr<mapper::input::DeviceTransport> with_usb_companion(
    std::shared_ptr<mapper::input::DeviceTransport> h,UsbCompanionFactory f) {
    return std::make_shared<Transport>(std::move(h),std::move(f));
}
}
