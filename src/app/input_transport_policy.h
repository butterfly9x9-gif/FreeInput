#pragma once
#include "input/protocol.h"
#include <algorithm>
#include <array>
namespace mapper::app {
class ReadOnlyTransport final : public input::DeviceTransport,
    private input::UsbControlIO, private input::UsbBulkIO {
    std::shared_ptr<input::DeviceTransport> inner_;
    const input::ProtocolDriver* lifecycle_policy_{};
    input::TransportCapabilities required_{};
    const input::ProtocolDriver* feedback_driver_{};
    input::Bus bus_{};
    bool native_feedback_{};
    std::array<bool,256> claimed_{};
public:
    explicit ReadOnlyTransport(std::shared_ptr<input::DeviceTransport> t,
        const input::ProtocolDriver* policy=nullptr,input::TransportCapabilities required=0,
        const input::ProtocolDriver* feedback=nullptr,input::Bus bus={},bool native_feedback=false)
        :inner_(std::move(t)),lifecycle_policy_(policy),required_(required),feedback_driver_(feedback),bus_(bus),native_feedback_(native_feedback) {}
    bool open(const input::PlatformDeviceLocator& l) override {return inner_->open(l);}
    void close() noexcept override {
        for(std::size_t i=0;i<claimed_.size();++i) if(claimed_[i]) release_interface(static_cast<std::uint8_t>(i));
        inner_->close();
    }
    input::TransportCapabilities available_capabilities() const noexcept override {
        auto permitted=input::capability(input::TransportCapability::HidIo) |
            input::capability(input::TransportCapability::NativeState);
        if(lifecycle_policy_) permitted|=input::capability(input::TransportCapability::UsbControlIo) |
            input::capability(input::TransportCapability::UsbBulkIo);
        const auto available=inner_->available_capabilities() & permitted;
        // The App selected a specific lifecycle policy. Do not silently use a
        // lower-priority raw parser when its required setup path is unavailable.
        return (required_ & ~available) ? 0:available;
    }
    input::UsbControlIO* usb_control_io() noexcept override {
        return lifecycle_policy_ && inner_->usb_control_io() ? this : nullptr;
    }
    input::UsbBulkIO* usb_bulk_io() noexcept override {
        return lifecycle_policy_ && inner_->usb_bulk_io() ? this : nullptr;
    }
    bool claim_interface(std::uint8_t number) override {
        auto* io=inner_->usb_control_io();
        if(!io || !lifecycle_policy_ || !lifecycle_policy_->permits_input_usb_interface(number)) return false;
        if(claimed_[number]) return false;
        return claimed_[number]=io->claim_interface(number);
    }
    void release_interface(std::uint8_t number) noexcept override {
        if(!claimed_[number])return;
        claimed_[number]=false;
        if(auto* io=inner_->usb_control_io())io->release_interface(number);
    }
    int control_transfer(std::uint8_t,std::uint8_t,std::uint16_t,std::uint16_t,
        std::span<std::uint8_t>,std::uint32_t) override { return -1; }
    std::vector<input::UsbEndpointInfo> bulk_endpoints() const override {
        auto* io=inner_->usb_control_io();
        if(!io || !lifecycle_policy_)return {};
        auto endpoints=io->bulk_endpoints();
        std::erase_if(endpoints,[&](const auto& e){return !lifecycle_policy_->permits_input_usb_interface(e.interface_number);});
        return endpoints;
    }
    int transfer(std::uint8_t address,std::span<std::uint8_t> bytes,std::uint32_t timeout) override {
        auto* io=inner_->usb_bulk_io();
        if(!io || !lifecycle_policy_)return -1;
        const auto endpoints=bulk_endpoints();
        const auto it=std::find_if(endpoints.begin(),endpoints.end(),[&](const auto& e){return e.address==address;});
        if(it==endpoints.end() || !claimed_[it->interface_number] ||
           !lifecycle_policy_->permits_input_usb_bulk(*it,bytes,timeout))return -1;
        return io->transfer(address,bytes,timeout);
    }
    int get_feature(std::span<std::uint8_t> b) override {return inner_->get_feature(b);}
    int send_feature(std::span<const std::uint8_t>) override {return -1;}
    int write(std::span<const std::uint8_t> b) override {
        if(feedback_driver_ && feedback_driver_->permits_feedback_write(bus_,b))return inner_->write(b);
        return lifecycle_policy_ && lifecycle_policy_->permits_input_lifecycle_write(b) ? inner_->write(b) : -1;
    }
    bool set_native_rumble(std::uint8_t low,std::uint8_t high) override {
        return native_feedback_ && inner_->set_native_rumble(low,high);
    }
    bool start_receiving(void* p,Receive cb) override {return inner_->start_receiving(p,cb);}
    void input_ready() noexcept override {inner_->input_ready();}
    void stop_receiving() noexcept override {inner_->stop_receiving();}
    bool arm_report_wait() override {return inner_->arm_report_wait();}
    input::ReportWaitStatus wait_next_report(input::OwnedRawReport& r,std::uint32_t t) override {return inner_->wait_next_report(r,t);}
    void finish_report_wait() noexcept override {inner_->finish_report_wait();}
    void cancel_report_wait() noexcept override {inner_->cancel_report_wait();}
    // USB remains default-deny; only the selected, explicitly authorized
    // protocol's exact setup policy reaches the underlying platform.
};
}
