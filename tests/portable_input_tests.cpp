#include "core/core.h"
#include "app/input_field_listing.h"
#include "input/device_runtime.h"
#include "input/generic_hid.h"
#include "input/hid_sensor_encoding.h"
#include "input/protocols/ps5_dse.h"
#include "input/protocols/switch_pro.h"
#include "input/report_router.h"
#include "output/output.h"

#include <array>
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace mapper;

namespace {
struct Clock final : input::PlatformServices {
    std::uint64_t now_ns{9'000'000};
    std::uint64_t deadline{};
    void* context{};
    DeadlineCallback callback{};
    std::uint64_t monotonic_time_ns() const override { return now_ns; }
    bool arm_one_shot(std::uint64_t at, void* ctx, DeadlineCallback cb) override {
        deadline = at; context = ctx; callback = cb; return true;
    }
    void cancel_one_shot(void* ctx) noexcept override {
        if (context == ctx) { deadline = 0; context = nullptr; callback = nullptr; }
    }
    void fire(std::uint64_t at) {
        now_ns = at;
        if (!deadline || at < deadline) return;
        const auto cb = callback; auto* ctx = context;
        deadline = 0; context = nullptr; callback = nullptr;
        cb(ctx);
    }
};
struct NoTimerClock final : input::PlatformServices {
    std::uint64_t monotonic_time_ns() const override { return 9'000'000; }
};

struct FakeTransport final : input::DeviceTransport {
    input::ReportRouter router;
    Receive callback{};
    void* context{};
    bool opened{};
    bool reading{};
    bool reply_on_write{};
    std::uint64_t next_sequence{1};
    bool switch_emulation{};
    bool switch_replies_enabled{true};
    bool switch_invalid_replies{};
    int switch_subcommands{};
    int feature_requests{};
    int writes{};
    std::vector<std::uint8_t> last_write;
    input::UsbControlIO* optional_usb_control{};
    input::UsbBulkIO* optional_usb_bulk{};
    bool open(const input::PlatformDeviceLocator&) override { return opened = true; }
    void close() noexcept override { stop_receiving(); opened = false; }
    int get_feature(std::span<std::uint8_t> bytes) override {
        ++feature_requests;
        if (bytes.size() >= 35 && bytes[0] == 0x05) {
            const auto put = [&](unsigned at, std::int16_t value) {
                bytes[at] = static_cast<std::uint8_t>(value);
                bytes[at + 1] = static_cast<std::uint8_t>(static_cast<std::uint16_t>(value) >> 8);
            };
            for (unsigned at : {7u, 11u, 15u}) { put(at, 16000); put(at + 2, -16000); }
            put(19, 500); put(21, 500);
            for (unsigned at : {23u, 27u, 31u}) { put(at, 8192); put(at + 2, -8192); }
            return 35;
        }
        if (bytes.size() < 2 || bytes[0] != 0x07) return -1;
        bytes[1] = 0x2a;
        return 2;
    }
    int send_feature(std::span<const std::uint8_t>) override { return 1; }
    input::TransportCapabilities available_capabilities() const noexcept override {
        auto result = input::capability(input::TransportCapability::HidIo);
        if (optional_usb_control) result |= input::capability(input::TransportCapability::UsbControlIo);
        if (optional_usb_bulk) result |= input::capability(input::TransportCapability::UsbBulkIo);
        return result;
    }
    input::UsbControlIO* usb_control_io() noexcept override { return optional_usb_control; }
    input::UsbBulkIO* usb_bulk_io() noexcept override { return optional_usb_bulk; }
    int write(std::span<const std::uint8_t> bytes) override {
        ++writes;
        last_write.assign(bytes.begin(), bytes.end());
        if (switch_emulation && switch_replies_enabled && bytes.size() == 64) {
            std::array<std::uint8_t, 64> reply{};
            if (bytes[0] == 0x80 && bytes[1] != 0x04) {
                reply[0] = 0x81; reply[1] = switch_invalid_replies ? 0xff : bytes[1];
                emit(reply, 8'000'000, next_sequence);
            } else if (bytes[0] == 0x01) {
                ++switch_subcommands;
                reply[0] = 0x21; reply[13] = 0x80;
                reply[14] = switch_invalid_replies ? 0xff : bytes[10];
                if (bytes[10] == 0x10) {
                    std::copy(bytes.begin() + 11, bytes.begin() + 16, reply.begin() + 15);
                    const auto address = static_cast<std::uint32_t>(bytes[11]) |
                        (static_cast<std::uint32_t>(bytes[12]) << 8);
                    const auto put12 = [&](std::size_t at, int first, int second) {
                        reply[at] = static_cast<std::uint8_t>(first);
                        reply[at + 1] = static_cast<std::uint8_t>((first >> 8) | (second << 4));
                        reply[at + 2] = static_cast<std::uint8_t>(second >> 4);
                    };
                    if (address == 0x603d) {
                        for (unsigned stick = 0; stick < 2; ++stick) {
                            const auto at = 20 + stick * 9;
                            put12(at, 1600, 1600);
                            put12(at + 3, 2048, 2048);
                            put12(at + 6, 1600, 1600);
                        }
                    } else if (address == 0x6020) {
                        for (unsigned i = 0; i < 3; ++i) {
                            // SDL's 24-byte SPI layout is accel raw[0..5],
                            // accel sensitivity[6..11], gyro raw[12..17],
                            // gyro sensitivity[18..23].
                            for (const unsigned at : {6u + i * 2, 18u + i * 2}) {
                                reply[20 + at] = 0x00;
                                reply[20 + at + 1] = 0x40;
                            }
                        }
                    }
                }
                emit(reply, 8'000'000, next_sequence);
            }
        }
        if (reply_on_write) {
            const std::array<std::uint8_t, 2> reply{0x21, 0x79};
            emit(reply, 8'000'000, next_sequence);
        }
        return static_cast<int>(bytes.size());
    }
    bool start_receiving(void* ctx, Receive cb) override {
        if (!opened || reading || !cb) return false;
        context = ctx; callback = cb; reading = true; router.reset();
        next_sequence = 1;
        return true;
    }
    void stop_receiving() noexcept override { reading = false; router.cancel(); }
    bool arm_report_wait() override { return reading && router.arm(); }
    input::ReportWaitStatus wait_next_report(input::OwnedRawReport& report,
                                             std::uint32_t timeout_ms) override {
        return router.wait_next(report, timeout_ms);
    }
    void finish_report_wait() noexcept override { router.finish(); }
    void cancel_report_wait() noexcept override { router.cancel(); }
    void emit(std::span<const std::uint8_t> bytes, std::uint64_t timestamp, std::uint64_t sequence) {
        assert(reading);
        next_sequence = std::max(next_sequence, sequence + 1);
        router.publish(bytes, timestamp, sequence);
        callback(context, {input::TransportEventKind::Report, {bytes, timestamp, sequence}});
    }
    void disconnect() {
        router.disconnect();
        callback(context, {input::TransportEventKind::Disconnected, {}});
    }
};

struct FakeOutput final : output::OutputAdapter {
    std::vector<core::UnifiedOutputFrame> frames;
    bool submit(const core::UnifiedOutputFrame& frame) override {
        frames.push_back(frame); return true;
    }
};

struct FakeFieldValues final : input::HidFieldValueSource {
    bool malformed{};
    bool extract(std::span<const std::uint8_t> report,
                 const input::HidInputDescription& description,
                 std::vector<input::HidFieldValue>& values) override {
        if (report.size() != 3 || description.fields.size() != 3 || report[0] != 7)
            return false;
        values = {{0, static_cast<std::int32_t>(report[1] & 1)},
                  {1, static_cast<std::int32_t>(static_cast<std::int8_t>(report[2]))},
                  {2, static_cast<std::int32_t>((report[1] >> 1) & 15)}};
        if (malformed) values[0].field_index = 99;
        return true;
    }
};

struct CommandDevice final : input::ProtocolDevice {
    static inline int scheduled_runs{};
    bool initialize(input::ProtocolIO& io) override {
        std::array<std::uint8_t, 2> feature{0x07, 0};
        if (io.get_feature(feature) != 2 || feature[1] != 0x2a || !io.arm_reply_wait()) return false;
        const std::array<std::uint8_t, 2> command{0x20, 0x11};
        if (io.write(command) != 2) { io.finish_reply_wait(); return false; }
        input::OwnedRawReport reply;
        const auto status = io.wait_report(reply, 2);
        io.finish_reply_wait();
        const bool good = status == input::ReportWaitStatus::Report && reply.bytes ==
            std::vector<std::uint8_t>{0x21, 0x79};
        return good && io.schedule_work_at(10'000'000);
    }
    input::DeviceCapabilities capabilities() const override { return {1, 0, 0, true, true, 1}; }
    bool consume(input::RawReport report, input::UnifiedPhysicalInputFrame& out) override {
        if (report.bytes.size() != 2 || report.bytes[0] != 0x30) return false;
        out.capabilities = capabilities();
        out.timestamp_ns = report.arrival_timestamp_ns;
        out.sensor_timestamp_ns = out.timestamp_ns;
        out.sequence = report.sequence;
        out.valid = true;
        out.buttons = {(report.bytes[1] & 1) != 0};
        out.gyro = {1, 2, 3};
        out.accel = {4, 5, 6};
        out.touch = {{true, .25f, .75f, .5f}};
        return true;
    }
    bool control(std::uint32_t command, std::span<const std::uint8_t>,
                 input::ProtocolIO& io) override {
        if (command == 1) { io.cancel_scheduled_work(); return true; }
        if (command == 2) { io.schedule_work_at(20'000'000); return true; }
        return false;
    }
    void shutdown(input::ProtocolIO&) noexcept override {}
    void on_scheduled_work(input::ProtocolIO& io) override {
        ++scheduled_runs;
        io.schedule_work_at(20'000'000);
    }
};
struct CommandDriver final : input::ProtocolDriver {
    std::string_view id() const noexcept override { return "command-sample"; }
    int priority() const noexcept override { return 100; }
    bool matches(const input::ProtocolCandidate& c) const noexcept override {
        return c.device.identity.vendor_id == 0x4321;
    }
    std::unique_ptr<input::ProtocolDevice> create(const input::ProtocolCandidate&) const override {
        return std::make_unique<CommandDevice>();
    }
};
struct RejectingProbeDriver final : input::ProtocolDriver {
    std::string_view id() const noexcept override { return "probe-reject"; }
    int priority() const noexcept override { return 200; }
    bool matches(const input::ProtocolCandidate& c) const noexcept override {
        return c.device.identity.vendor_id == 0x4321;
    }
    bool probe(const input::ProtocolCandidate&, input::ProtocolIO& io) const override {
        std::array<std::uint8_t, 2> feature{0x07, 0};
        return io.get_feature(feature) == 2 && feature[1] == 0xff;
    }
    std::unique_ptr<input::ProtocolDevice> create(const input::ProtocolCandidate&) const override {
        return nullptr;
    }
};
struct FakeUsbControl final : input::UsbControlIO {
    int transfers{};
    bool claim_interface(std::uint8_t number) override { return number == 1; }
    void release_interface(std::uint8_t) noexcept override {}
    int control_transfer(std::uint8_t, std::uint8_t, std::uint16_t, std::uint16_t,
                         std::span<std::uint8_t> data, std::uint32_t) override {
        ++transfers;
        return static_cast<int>(data.size());
    }
    std::vector<input::UsbEndpointInfo> bulk_endpoints() const override {
        return {{1, 0x01, 64}, {1, 0x81, 64}};
    }
};
struct FakeUsbBulk final : input::UsbBulkIO {
    int transfers{};
    int transfer(std::uint8_t endpoint, std::span<std::uint8_t> data,
                 std::uint32_t) override {
        if (endpoint != 0x01) return -1;
        ++transfers;
        return static_cast<int>(data.size());
    }
};
struct UsbCapabilityDevice final : input::ProtocolDevice {
    bool initialize(input::ProtocolIO& io) override {
        auto* control = io.usb_control_io();
        auto* bulk = io.usb_bulk_io();
        if (!control || !bulk || !control->claim_interface(1) ||
            control->bulk_endpoints().size() != 2) return false;
        std::array<std::uint8_t, 1> packet{0x23};
        const bool okay = control->control_transfer(0x21, 11, 1, 0, packet, 100) == 1 &&
                          bulk->transfer(0x01, packet, 100) == 1;
        control->release_interface(1);
        return okay;
    }
    input::DeviceCapabilities capabilities() const override { return {}; }
    bool consume(input::RawReport, input::UnifiedPhysicalInputFrame&) override { return false; }
    void shutdown(input::ProtocolIO&) noexcept override {}
};
struct UsbCapabilityDriver final : input::ProtocolDriver {
    std::string_view id() const noexcept override { return "usb-capability-contract-test"; }
    int priority() const noexcept override { return 100; }
    input::TransportCapabilities required_capabilities() const noexcept override {
        return input::capability(input::TransportCapability::HidIo) |
               input::capability(input::TransportCapability::UsbControlIo) |
               input::capability(input::TransportCapability::UsbBulkIo);
    }
    bool matches(const input::ProtocolCandidate& c) const noexcept override {
        return c.device.identity.vendor_id == 0x7777;
    }
    std::unique_ptr<input::ProtocolDevice> create(const input::ProtocolCandidate&) const override {
        return std::make_unique<UsbCapabilityDevice>();
    }
};

bool lossless_generic_hid_fixture()
{
    // Two report IDs: 20-bit absolute X, 12-bit relative Y, a button,
    // a vendor-defined byte and a Hat. Relative Y must not become an axis.
    const std::vector<std::uint8_t> descriptor{
        0x05,0x01,0x09,0x04,0xa1,0x01,
        0x85,0x01,0x09,0x30,0x15,0x00,0x27,0xff,0xff,0x0f,0x00,
        0x75,0x14,0x95,0x01,0x81,0x02,
        0x09,0x31,0x16,0x00,0xf8,0x26,0xff,0x07,
        0x75,0x0c,0x81,0x06,
        0x85,0x02,0x05,0x09,0x09,0x01,0x15,0x00,0x25,0x01,
        0x75,0x01,0x95,0x01,0x81,0x02,
        0x75,0x07,0x81,0x03,
        0x06,0x00,0xff,0x09,0x20,0x25,0xff,
        0x75,0x08,0x81,0x02,
        0x05,0x01,0x09,0x39,0x25,0x07,
        0x75,0x04,0x81,0x42,
        0x75,0x04,0x81,0x03,0xc0
    };
    input::GenericHidLayout layout;
    if (!input::GenericHidLayout::parse(descriptor, layout)) return false;
    const auto info = layout.description();
    if (info.axes != 1 || info.buttons != 1 || info.hats != 1 ||
        info.fields.size() != 5 || !info.fields.back().has_null ||
        info.raw_report_descriptor != descriptor ||
        info.origin != input::HidInputDescription::Origin::DeviceDescriptor) return false;
    input::UnifiedPhysicalInputFrame frame;
    frame.buttons.resize(info.buttons);
    frame.axes.resize(info.axes);
    frame.hats.resize(info.hats);
    const std::array<std::uint8_t, 5> movement{1,0x45,0x23,0xe1,0xff};
    if (!layout.decode(movement, frame, 1'000, 1) ||
        frame.hid_report_fields.size() != 2 ||
        frame.hid_report_fields[0].logical_value != 0x12345 ||
        frame.hid_report_fields[0].logical_max != 0xfffff ||
        frame.hid_report_fields[0].bit_size != 20 ||
        frame.hid_report_fields[0].usage != 0x30 ||
        frame.hid_report_fields[1].logical_value != -2 ||
        frame.hid_report_fields[1].raw_bits != 0xffe ||
        !frame.hid_report_fields[1].relative) return false;
    frame.hid_description=std::make_shared<const input::HidInputDescription>(info);
    frame.capabilities.button_count=info.buttons;
    frame.capabilities.axis_count=info.axes;
    frame.capabilities.hat_count=info.hats;
    std::string hid_error;
    auto standard=input::StandardHidOutput::create(frame,&hid_error);
    freehid::Report movement_binary;
    if(!standard || !standard->encode(frame,movement_binary,&hid_error) ||
       !movement_binary.descriptor || movement_binary.bytes.empty())return false;
    const auto original_value=frame.hid_report_fields[0].logical_value;
    frame.hid_report_fields[0].logical_value=0x100000;
    freehid::Report rejected;
    if(standard->encode(frame,rejected,&hid_error) || hid_error.empty())return false;
    frame.hid_report_fields[0].logical_value=original_value;
    const std::array<std::uint8_t, 4> button_vendor_hat{2,1,0xab,2};
    if(const char* directory=std::getenv("MAPPER_HID_WITNESS_DIR")) {
        const auto stem=std::string(directory)+"/generic";
        const auto write=[&](const char* suffix,const auto& bytes){
            std::ofstream out(stem+suffix,std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
            if(!out)throw std::runtime_error("cannot write Generic HID witness");
        };
        write(".descriptor",descriptor);
        write("-1.report",movement);
        write("-2.report",button_vendor_hat);
    }
    if (!layout.decode(button_vendor_hat, frame, 2'000, 2) ||
        !frame.buttons[0] || frame.hats[0] != 2 ||
        frame.hid_report_fields.size() != 3 ||
        frame.hid_report_fields[1].usage_page != 0xff00 ||
        frame.hid_report_fields[1].logical_value != 0xab ||
        frame.hid_report_fields[1].report_id != 2) return false;
    freehid::Report button_binary;
    if(!standard->encode(frame,button_binary,&hid_error) ||
       button_binary.descriptor!=movement_binary.descriptor)return false;
    if(const char* directory=std::getenv("MAPPER_HID_WITNESS_DIR")) {
        const auto stem=std::string(directory)+"/generic-production";
        const auto write=[&](const char* suffix,const auto& bytes){
            std::ofstream out(stem+suffix,std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
            if(!out)throw std::runtime_error("cannot write production Generic HID witness");
        };
        write(".descriptor",*movement_binary.descriptor);
        write("-1.report",movement_binary.bytes);
        write("-2.report",button_binary.bytes);
    }
    if (layout.decode(std::span(button_vendor_hat).first(2), frame, 3'000, 3)) return false;
    const std::array<std::uint8_t, 4> released{2,0,0,8};
    if (!layout.decode(released, frame, 4'000, 4) || frame.buttons[0] ||
        frame.hid_report_fields.size() != 3) return false;
    // A full-width unsigned logical maximum must not wrap to -1 when the
    // descriptor is parsed or when the raw report is published.
    const std::array<std::uint8_t, 22> wide_descriptor{
        0x05,0x01,0x09,0x05,0xa1,0x01,0x09,0x30,0x15,0x00,
        0x27,0xff,0xff,0xff,0xff,0x75,0x20,0x95,0x01,0x81,0x02,0xc0};
    input::GenericHidLayout wide;
    if(!input::GenericHidLayout::parse(wide_descriptor,wide))return false;
    input::UnifiedPhysicalInputFrame wide_frame;
    wide_frame.axes.resize(wide.description().axes);
    const std::array<std::uint8_t,4> full_width{0x01,0x00,0x00,0x80};
    if(!wide.decode(full_width,wide_frame,5'000,5) ||
       wide_frame.hid_report_fields.size()!=1 ||
       wide_frame.hid_report_fields[0].logical_max!=0xffffffffLL ||
       wide_frame.hid_report_fields[0].logical_value!=0x80000001LL ||
       wide_frame.hid_report_fields[0].raw_bits!=0x80000001U) return false;
    return true;
}

bool hid_core_consumer_fixture()
{
    // One joystick application, two same-Usage physical collections and one
    // non-gamepad Consumer item. Report 2 carries a relative delta only.
    const std::vector<std::uint8_t> descriptor{
        0x05,0x01,0x09,0x04,0xa1,0x01,0x85,0x01,
        0x09,0x30,0xa1,0x00,
        0x05,0x09,0x09,0x01,0x15,0x00,0x25,0x01,0x75,0x01,0x95,0x01,0x81,0x02,
        0x75,0x07,0x81,0x03,
        0x05,0x01,0x09,0x30,0x15,0x81,0x25,0x7f,0x35,0x00,0x45,0x64,
        0x55,0x0e,0x65,0x11,0x75,0x08,0x81,0x02,0xc0,
        0x05,0x01,0x09,0x30,0xa1,0x00,
        0x05,0x09,0x09,0x01,0x15,0x00,0x25,0x01,0x75,0x01,0x81,0x02,
        0x75,0x07,0x81,0x03,
        0x05,0x01,0x09,0x30,0x15,0x81,0x25,0x7f,0x75,0x08,0x81,0x02,0xc0,
        0x05,0x0c,0x09,0xe9,0x15,0x00,0x25,0x01,0x75,0x01,0x81,0x02,
        0x75,0x07,0x81,0x03,
        0x85,0x02,0x05,0x01,0x09,0x31,0x15,0x81,0x25,0x7f,
        0x75,0x08,0x81,0x06,0xc0
    };
    input::GenericHidLayout layout;
    if (!input::GenericHidLayout::parse(descriptor, layout)) return false;
    auto description=std::make_shared<const input::HidInputDescription>(layout.description());
    if (description->fields.size()!=6 || description->collections.size()!=3 ||
        description->collections[1].instance!=0 || description->collections[2].instance!=1 ||
        description->fields[1].physical_min!=0 || description->fields[1].physical_max!=100 ||
        description->fields[1].unit_exponent!=-2 || description->fields[1].unit!=0x11 ||
        !description->fields[5].relative) return false;

    const auto root=core::HidCollectionSelector{1,4,0};
    const auto physical1=core::HidCollectionSelector{1,0x30,1};
    auto selector=[&](std::uint16_t page,std::uint16_t usage,std::uint8_t report,
                      std::vector<core::HidCollectionSelector> path){
        return core::HidFieldSelector{page,usage,report,0,std::move(path)};
    };
    core::BasicProfile profile;
    core::BasicBinding second_button;
    second_button.id=1;second_button.source.kind=core::SourceKind::Button;
    second_button.source.hid=selector(9,1,1,{root,physical1});
    second_button.target={core::TargetKind::Keyboard,70};
    profile.bindings.push_back(second_button);
    core::BasicBinding consumer=second_button;
    consumer.id=2;consumer.source.hid=selector(0x0c,0xe9,1,{root});
    consumer.target.channel=71;profile.bindings.push_back(consumer);
    core::BasicBinding axis=second_button;
    axis.id=3;axis.source.kind=core::SourceKind::Axis;
    axis.source.hid=selector(1,0x30,1,{root,physical1});
    axis.target={core::TargetKind::Axis,0};profile.bindings.push_back(axis);
    core::BasicBinding relative=second_button;
    relative.id=4;relative.source.kind=core::SourceKind::Axis;
    relative.source.hid=selector(1,0x31,2,{root});
    relative.target={core::TargetKind::MouseMotion,0};
    relative.hid_relative_motion=core::HidRelativeMotionConfig{true,1,1};
    profile.bindings.push_back(relative);
    core::CoreProcessor processor(std::move(profile));
    input::UnifiedPhysicalInputFrame frame;
    frame.identity={0x1234,0x5678,0,1,4,0,input::Bus::Usb};
    frame.capabilities={1,2,0};
    frame.buttons.resize(1);frame.axes.resize(2);
    frame.hid_description=description;
    auto step=[&](std::span<const std::uint8_t> bytes,std::uint64_t sequence){
        if(!layout.decode(bytes,frame,sequence*1'000'000,sequence))
            return core::UnifiedOutputFrame{};
        return processor.process(frame);
    };
    const std::array<std::uint8_t,6> press{1,0,0,1,64,1};
    if(const char* directory=std::getenv("MAPPER_HID_WITNESS_DIR")) {
        const auto stem=std::string(directory)+"/generic-rich";
        const auto write=[&](const char* suffix,const auto& bytes){
            std::ofstream out(stem+suffix,std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
            if(!out)throw std::runtime_error("cannot write rich Generic HID witness");
        };
        write(".descriptor",descriptor);write("-1.report",press);
        constexpr std::array<std::uint8_t,2> relative_report{2,5};
        write("-2.report",relative_report);
    }
    const auto first=step(press,1);
    if(!first.valid || first.axes.size()!=1 ||
       first.axes[0]!=input::normalize_hid_axis(64,-127,127) ||
       first.events.size()!=2 || first.events[0].code!=70 ||
       first.events[1].code!=71 || !first.events[0].pressed || !first.events[1].pressed)
        return false;
    // A malformed partial report must not keep a value from the previous
    // report with the same ID. A different Report ID remains independent.
    const core::SourceState probe{frame,{}};
    const auto button_index=probe.field_index(*second_button.source.hid);
    if(!button_index)return false;
    core::InputState partial_state;
    partial_state.update({frame.identity,0},frame);
    auto missing=frame;
    missing.sequence=2;missing.timestamp_ns+=1'000'000;
    std::erase_if(missing.hid_report_fields,[&](const auto& v){return v.field_index==*button_index;});
    const auto& after_missing=partial_state.update({frame.identity,0},missing);
    if(after_missing.channel(second_button.source).valid)return false;
    core::BasicProfile partial_profile;
    partial_profile.bindings.push_back(second_button);
    core::CoreProcessor partial_processor(partial_profile);
    const auto partial_down=partial_processor.process(frame);
    const auto partial_up=partial_processor.process(missing);
    if(partial_down.events.size()!=1 || !partial_down.events[0].pressed ||
       partial_up.events.size()!=1 || partial_up.events[0].pressed ||
       partial_up.events[0].code!=70)return false;
    auto invalid_version=frame;
    auto newer=std::make_shared<input::HidInputDescription>(*description);
    newer->semantic_extension_version=2;
    invalid_version.hid_description=newer;
    try { partial_state.update({frame.identity,0},invalid_version);return false; }
    catch(const std::invalid_argument&) {}
    const std::array<std::uint8_t,2> move{2,5};
    const auto second=step(move,2);
    if(!second.valid || second.events.size()!=1 ||
       second.events[0].kind!=core::EventKind::MouseMotion ||
       second.events[0].y!=5) return false;
    const std::array<std::uint8_t,2> reverse{2,0xfd};
    const auto third=step(reverse,3);
    if(!third.valid || third.events.size()!=1 || third.events[0].y!=-3) return false;
    const std::array<std::uint8_t,6> release{1,0,0,0,64,0};
    const auto fourth=step(release,4);
    if(!fourth.valid || fourth.events.size()!=2 ||
       fourth.events[0].code!=70 || fourth.events[1].code!=71 ||
       fourth.events[0].pressed || fourth.events[1].pressed) return false;
    auto malformed=frame;
    malformed.hid_description.reset();
    core::InputState malformed_state;
    bool rejected{};
    try { malformed_state.update({malformed.identity,0},malformed); }
    catch(const std::invalid_argument&) { rejected=true; }
    if(!rejected) return false;
    return processor.shutdown().events.empty();
}
bool hid_array_usage_fixture(bool sparse=false)
{
    std::vector<std::uint8_t> descriptor{
        0x05,0x01,0x09,0x04,0xa1,0x01,
        0x05,0x07,0x19,0x00,0x29,0x05,0x15,0x00,0x25,0x05,
        0x75,0x08,0x95,0x02,0x81,0x00,0xc0};
    if(sparse)descriptor={0x05,1,0x09,4,0xa1,1,
        0x05,7,0x09,0,0x09,2,0x09,5,0x15,10,0x25,12,
        0x75,8,0x95,2,0x81,0x40,0xc0};
    input::GenericHidLayout layout;
    if(!input::GenericHidLayout::parse(descriptor,layout))return false;
    auto desc=std::make_shared<const input::HidInputDescription>(layout.description());
    if(desc->fields.size()!=2 || desc->fields[0].variable ||
       desc->fields[0].report_count!=2)return false;
    const auto listed=app::input_field_rows("array",*desc);
    if(listed.size()!=(sparse?2:5) || std::none_of(listed.begin(),listed.end(),[](const auto& row){return row.find("usage=5 ")!=std::string::npos;}))return false;
    core::BasicBinding binding{};binding.id=1;binding.source.kind=core::SourceKind::Button;
    binding.source.hid=core::HidFieldSelector{7,5,0,0,{{1,4,0}}};
    binding.target={core::TargetKind::Keyboard,70};
    core::BasicProfile profile;profile.bindings.push_back(binding);
    core::CoreProcessor processor(profile);
    input::UnifiedPhysicalInputFrame f;f.identity={0x1234,0x5678,0,1,4,0,input::Bus::Usb};
    f.hid_description=desc;
    auto step=[&](std::array<std::uint8_t,2> report,unsigned sequence){
        if(!layout.decode(report,f,sequence*1'000'000,sequence))return core::UnifiedOutputFrame{};
        return processor.process(f);
    };
    const auto down=sparse?step({255,12},1):step({0,5},1);
    const auto hold=sparse?step({12,10},2):step({5,0},2);
    const auto up=sparse?step({10,10},3):step({0,0},3);
    return down.valid && down.events.size()==1 && down.events[0].pressed &&
        hold.valid && hold.events.empty() && up.valid && up.events.size()==1 &&
        !up.events[0].pressed;
}

bool hid_non_gamepad_sensor_touch_fixture()
{
    // Standards-shaped descriptor: two sibling Gyrometer applications,
    // Accelerometer, and Touch Pad with two Finger collections. No Gamepad or
    // Joystick collection, and no numbered legacy controls.
    std::vector<std::uint8_t> descriptor;
    const auto append=[&](std::initializer_list<std::uint8_t> items){
        descriptor.insert(descriptor.end(),items.begin(),items.end());
    };
    for(unsigned sensor=0;sensor<3;++sensor) {
        const bool gyro=sensor<2;
        append({0x06,0x20,0x00,0x09,static_cast<std::uint8_t>(gyro?0x76:0x73),
                0xa1,0x01,0x85,0x01,0x16,0x18,0xfc,0x26,0xe8,0x03,
                0x55,0x0e,0x66,static_cast<std::uint8_t>(gyro?0x12:0x11),
                static_cast<std::uint8_t>(gyro?0xf0:0xe0),0x75,0x10,0x95,0x03});
        for(unsigned axis=0;axis<3;++axis)
            append({0x0a,static_cast<std::uint8_t>((gyro?0x457:0x453)+axis),0x04});
        append({0x81,0x02,0xc0});
    }
    append({0x05,0x0d,0x09,0x05,0xa1,0x01,0x85,0x01,0x65,0x00,0x55,0x00});
    for(unsigned finger=0;finger<2;++finger) {
        append({0x05,0x0d,0x09,0x22,0xa1,0x02,
                0x09,0x42,0x15,0x00,0x25,0x01,0x75,0x01,0x95,0x01,0x81,0x02,
                0x75,0x07,0x81,0x03,
                0x09,0x51,0x25,0x7f,0x75,0x08,0x81,0x02,
                0x05,0x01,0x09,0x30,0x09,0x31,0x26,0xff,0x0f,
                0x75,0x10,0x95,0x02,0x81,0x02,0xc0});
    }
    append({0xc0});
    input::GenericHidLayout layout;
    if(!input::GenericHidLayout::parse(descriptor,layout))return false;
    auto description=std::make_shared<const input::HidInputDescription>(layout.description());
    if(description->buttons || description->axes || description->hats ||
       description->collections.size()!=6 || description->fields.size()!=17 ||
       description->collections[1].instance!=1 ||
       description->collections[5].instance!=1)return false;
    const auto gyro_path=core::HidCollectionSelector{0x20,0x76,1};
    const auto pad=core::HidCollectionSelector{0x0d,0x05,0};
    const auto finger_path=core::HidCollectionSelector{0x0d,0x22,1};
    core::BasicBinding gyro{};
    gyro.id=1;gyro.source.kind=core::SourceKind::Gyro;
    gyro.source.hid=core::HidFieldSelector{0x20,0x457,1,0,{gyro_path}};
    gyro.target={core::TargetKind::MouseMotion,0};gyro.gyro=core::GyroConfig{};
    gyro.gyro->horizontal_axis=0;gyro.gyro->vertical_axis=1;
    gyro.gyro->horizontal_counts_per_radian=10'000;
    gyro.gyro->vertical_counts_per_radian=10'000;
    core::BasicBinding tip{};tip.id=2;tip.source.kind=core::SourceKind::Button;
    tip.source.hid=core::HidFieldSelector{0x0d,0x42,1,0,{pad,finger_path}};
    tip.target={core::TargetKind::Keyboard,70};
    core::BasicBinding x{};x.id=3;x.source.kind=core::SourceKind::Axis;
    x.source.hid=core::HidFieldSelector{0x01,0x30,1,0,{pad,finger_path}};
    x.target={core::TargetKind::Axis,0};
    core::BasicProfile profile;profile.bindings={gyro,tip,x};
    for(unsigned axis=0;axis<6;++axis) {
        const bool angular=axis>=3;
        const auto usage=static_cast<std::uint16_t>((angular?0x457:0x453)+(axis%3));
        const auto source_path=angular?gyro_path:core::HidCollectionSelector{0x20,0x73,0};
        core::BasicBinding sensor{};sensor.id=4+axis;sensor.source.kind=core::SourceKind::Sensor;
        sensor.source.hid=core::HidFieldSelector{0x20,usage,1,0,{source_path}};
        sensor.target.kind=core::TargetKind::Sensor;
        sensor.target.hid=core::HidOutputSelector{0,{0x20,usage,0,0,
            {{0x20,static_cast<std::uint16_t>(angular?0x76:0x73),0}}}};
        profile.bindings.push_back(sensor);
    }
    core::CoreProcessor processor(profile);
    input::UnifiedPhysicalInputFrame frame;
    frame.identity={0x1234,0x5678,0,0x20,0x76,0,input::Bus::Usb};
    frame.hid_description=description;
    const auto packet=[&](bool second_finger_down,bool stationary=false){
        std::vector<std::uint8_t> bytes{1};
        const auto word=[&](int n){bytes.push_back(static_cast<std::uint8_t>(n));
                                 bytes.push_back(static_cast<std::uint8_t>(n>>8));};
        for(const auto n:{100,200,300,-100,-200,-300,100,200,300})word(stationary?0:n);
        bytes.push_back(1);bytes.push_back(7);word(1024);word(2048);
        bytes.push_back(second_finger_down?1:0);bytes.push_back(9);
        word(second_finger_down?4095:2048);word(1024);
        return bytes;
    };
    const auto still_packet=packet(false,true);
    for(std::uint64_t seq=1;seq<=10001;++seq){
        if(!layout.decode(still_packet,frame,seq*1'000'000,seq))return false;
        processor.process(frame);
    }
    auto first_packet=packet(false);
    if(!layout.decode(first_packet,frame,10'002'000'000,10002))return false;
    const auto first=processor.process(frame);
    const auto* source=processor.input_state().find({frame.identity,0});
    if(!source || !first.valid || !first.events.empty() || first.hid_fields.size()!=6)return false;
    for(const auto& value:first.hid_fields) {
        const bool angular=value.target.field.usage>=0x457;
        const auto axis=value.target.field.usage-(angular?0x457:0x453);
        if(value.kind!=core::HidOutputKind::Sensor || axis>=3 ||
           value.value!=static_cast<int>(axis+1)*(angular?-1'000'000:10'000))return false;
    }
    // A private normalized companion must not override the standard HID
    // Digitizers logical X range, even when both are present.
    auto companion_frame=frame;
    auto with_extension=std::make_shared<input::HidInputDescription>(*description);
    with_extension->semantic_extension_version=1;
    companion_frame.hid_description=with_extension;
    for(auto& value:companion_frame.hid_report_fields) {
        if(value.usage_page==0x01 && value.usage==0x30) {
            value.engineering_value=0.99;
            value.engineering_unit=input::HidReportFieldValue::EngineeringUnit::Normalized;
        } else if(value.usage_page==0x20 && value.usage==0x457) {
            value.engineering_value=9999.0;
            value.engineering_unit=input::HidReportFieldValue::EngineeringUnit::RadiansPerSecond;
        }
    }
    core::InputState companion_state;
    const auto& companion_source=companion_state.update({frame.identity,0},companion_frame);
    const auto companion_touch=companion_source.touch_readings();
    if(companion_touch.size()!=2 || !companion_touch[0].x ||
       std::abs(*companion_touch[0].x-1024.0/4095.0)>0.00001)return false;
    const auto sensors=source->sensor_readings();
    const auto companion_sensors=companion_source.sensor_readings();
    if(companion_sensors.size()!=sensors.size())return false;
    for(std::size_t i=0;i<sensors.size();++i)
        if(companion_sensors[i].si!=sensors[i].si)return false;
    const auto touch=source->touch_readings();
    if(sensors.size()!=3 || sensors[0].collection_index==sensors[1].collection_index ||
       sensors[0].kind!=core::HidSensorReading::Kind::Gyro ||
       sensors[1].kind!=core::HidSensorReading::Kind::Gyro ||
       sensors[2].kind!=core::HidSensorReading::Kind::Accel ||
       sensors[0].si[0]<=0 || sensors[1].si[0]>=0 ||
       sensors[0].timing!=input::SensorTiming::Unspecified ||
       touch.size()!=2 || touch[0].collection_index==touch[1].collection_index ||
       !touch[0].active || touch[1].active || !touch[1].has_contact_id ||
       touch[1].contact_id!=9 || !touch[1].x)return false;
    auto second_packet=packet(true);
    if(!layout.decode(second_packet,frame,10'003'000'000,10003))return false;
    const auto second=processor.process(frame);
    bool down{},negative_motion{};
    for(const auto& e:second.events){
        down|=e.kind==core::EventKind::Keyboard && e.code==70 && e.pressed;
        negative_motion|=e.kind==core::EventKind::MouseMotion && e.x<0 && e.y<0;
    }
    if(!second.valid || !down || !negative_motion || second.axes.size()!=1 ||
       second.axes[0]!=32767)return false;
    auto third_packet=packet(false);
    if(!layout.decode(third_packet,frame,10'004'000'000,10004))return false;
    const auto third=processor.process(frame);
    bool up{};for(const auto& e:third.events)
        up|=e.kind==core::EventKind::Keyboard && e.code==70 && !e.pressed;
    return up && processor.disconnect({frame.identity,0}).valid;
}
}

int main()
{
    if(input::hid_sensor_micro_units(1.234567)!=1'234'567 ||
       input::hid_sensor_micro_units(-1.25)!=-1'250'000 ||
       input::hid_sensor_micro_units(2148.0) ||
       input::hid_sensor_micro_units(std::numeric_limits<double>::quiet_NaN()))return 104;
    if (!lossless_generic_hid_fixture()) return 100;
    if (!hid_core_consumer_fixture()) return 101;
    if (!hid_array_usage_fixture() || !hid_array_usage_fixture(true)) return 102;
    if (!hid_non_gamepad_sensor_touch_fixture()) return 103;
    // Fixture adapted from old project's generic_hid_tests.cpp; synthetic HID
    // joystick descriptor, not a physical-device validation.
    const std::vector<std::uint8_t> descriptor{
        0x05,0x01,0x09,0x04,0xa1,0x01,
        0x05,0x09,0x19,0x01,0x29,0x03,0x15,0x00,0x25,0x01,0x75,0x01,0x95,0x03,0x81,0x02,
        0x75,0x05,0x95,0x01,0x81,0x03,
        0x05,0x01,0x09,0x30,0x09,0x31,0x15,0x81,0x25,0x7f,0x75,0x08,0x95,0x02,0x81,0x02,
        0x09,0x39,0x15,0x00,0x25,0x07,0x75,0x04,0x95,0x01,0x81,0x02,
        0x75,0x04,0x95,0x01,0x81,0x03,0xc0
    };
    input::GenericHidLayout layout;
    if (!input::GenericHidLayout::parse(descriptor, layout)) return 1;
    const auto description = layout.description();
    input::GenericHidDriver generic;
    input::protocols::Ps5DseDriver dse;
    input::protocols::SwitchProDriver switch_pro;
    CommandDriver command;
    RejectingProbeDriver rejecting_probe;
    UsbCapabilityDriver usb_driver;
    input::ProtocolRegistry registry;
    registry.add(generic);
    registry.add(dse);
    registry.add(switch_pro);
    registry.add(command);
    registry.add(rejecting_probe);
    registry.add(usb_driver);
    input::ProtocolCandidate candidate;
    candidate.device.identity = {0x1234, 0x5678, 1, 1, 4, 0, input::Bus::Usb};
    candidate.device.locator.opaque = "fake-interface";
    candidate.hid_description = &description;
    if (registry.select(candidate).driver != &generic) return 2;
    Clock clock;
    FakeTransport transport;
    FakeOutput output_sink;
    core::CoreProcessor processor({{0, core::EventKind::Keyboard, 30}});
    input::DeviceRuntime runtime(transport, clock, registry);
    if (!runtime.open(candidate, [&](const auto& frame) {
        output::deliver(processor.process(frame), output_sink);
    })) return 3;
    const std::array<std::uint8_t, 4> pressed{0x05, 0x81, 0x7f, 0x03};
    const std::array<std::uint8_t, 4> released{0, 0, 0, 0};
    transport.emit(pressed, 1'000'000, 1);
    transport.emit(released, 2'000'000, 2);
    const std::array<std::uint8_t, 2> truncated{0, 0};
    transport.emit(truncated, 3'000'000, 3);
    if (output_sink.frames.size() != 2 || !output_sink.frames[0].buttons[0] ||
        !output_sink.frames[0].buttons[2] || output_sink.frames[0].axes[0] != -32768 ||
        output_sink.frames[0].axes[1] != 32767 || output_sink.frames[0].hats[0] != 6 ||
        output_sink.frames[0].source_timestamp_ns != 1'000'000 ||
        output_sink.frames[0].events.size() != 1 ||
        output_sink.frames[1].buttons[0] || output_sink.frames[1].events.size() != 1 ||
        runtime.accepted_reports() != 2 || runtime.decode_failures() != 1) return 4;
    runtime.close();
    if (transport.opened || transport.reading) return 5;

    // A platform-native HID frontend can supply exactly the same portable
    // field model; no Windows HidP data type crosses this boundary.
    input::HidInputDescription platform_fields;
    platform_fields.buttons = 43;
    platform_fields.axes = 10;
    platform_fields.hats = 3;
    platform_fields.numbered_reports = true;
    platform_fields.report_bits = {0, 1, 4, 16};
    input::HidInputField button;
    button.kind = input::HidFieldKind::Button;
    button.report_id = 1;
    button.bit_size = 1;
    button.logical_max = 1;
    button.control_index = 42;
    button.variable = true;
    input::HidInputField hat;
    hat.kind = input::HidFieldKind::Hat;
    hat.report_id = 2;
    hat.bit_size = 4;
    hat.logical_max = 7;
    hat.control_index = 2;
    input::HidInputField axis;
    axis.kind = input::HidFieldKind::Axis;
    axis.report_id = 3;
    axis.bit_size = 16;
    axis.logical_min = -32768;
    axis.logical_max = 32767;
    axis.control_index = 9;
    platform_fields.fields = {button, hat, axis};
    candidate.hid_description = &platform_fields;
    core::CoreProcessor high_index_core({{42, core::EventKind::Keyboard, 31}});
    FakeOutput high_index_output;
    input::DeviceRuntime high_index_runtime(transport, clock, registry);
    if (!high_index_runtime.open(candidate, [&](const auto& frame) {
        output::deliver(high_index_core.process(frame), high_index_output);
    })) return 12;
    const std::array<std::uint8_t, 2> button42{1, 1};
    const std::array<std::uint8_t, 2> hat2{2, 2};
    const std::array<std::uint8_t, 3> axis9{3, 0xff, 0x7f};
    transport.emit(button42, 4'000'000, 1);
    transport.emit(hat2, 5'000'000, 2);
    transport.emit(axis9, 6'000'000, 3);
    if (high_index_output.frames.size() != 3 ||
        high_index_output.frames[0].events.size() != 1 ||
        !high_index_output.frames[1].buttons[42] ||
        high_index_output.frames[1].hats[2] != 2 ||
        high_index_output.frames[2].axes[9] != 32767) return 13;
    high_index_runtime.close();
    // A reopened same-identity device is a new report sequence. The Core
    // lifecycle must retire the preceding source before reconnecting it.
    output::deliver(high_index_core.disconnect({candidate.device.identity, 0}), high_index_output);

    // Platform-native extraction yields canonical field values. Its data
    // indices are never treated as raw bit offsets by Generic HID.
    input::HidInputDescription native_fields;
    native_fields.input_report_bytes = 3;
    native_fields.numbered_reports = true;
    native_fields.buttons = 43;
    native_fields.axes = 10;
    native_fields.hats = 3;
    auto native_button = button;
    native_button.report_id = 7;
    native_button.address = input::HidFieldAddress::DataIndex;
    native_button.data_index = 91;
    native_button.variable = false; // platform has already resolved array usage
    auto native_axis = axis;
    native_axis.report_id = 7;
    native_axis.address = input::HidFieldAddress::DataIndex;
    native_axis.data_index = 92;
    native_axis.bit_size = 8;
    native_axis.logical_min = -128;
    native_axis.logical_max = 127;
    auto native_hat = hat;
    native_hat.report_id = 7;
    native_hat.address = input::HidFieldAddress::DataIndex;
    native_hat.data_index = 93;
    native_hat.has_null = true;
    native_fields.fields = {native_button, native_axis, native_hat};
    input::GenericHidLayout should_reject_native;
    if (input::GenericHidLayout::from_description(native_fields, should_reject_native)) return 16;
    FakeFieldValues field_values;
    candidate.hid_description = &native_fields;
    candidate.hid_values = &field_values;
    FakeOutput native_output;
    std::vector<input::UnifiedPhysicalInputFrame> native_frames;
    input::DeviceRuntime native_runtime(transport, clock, registry);
    if (!native_runtime.open(candidate, [&](const auto& frame) {
        native_frames.push_back(frame);
        output::deliver(high_index_core.process(frame), native_output);
    })) return 17;
    const std::array<std::uint8_t, 3> native_press{7, 3, 127};
    const std::array<std::uint8_t, 3> native_release{7, 0, 128};
    const std::array<std::uint8_t, 3> native_null_hat{7, 16, 0};
    transport.emit(native_press, 7'000'000, 1);
    transport.emit(native_release, 8'000'000, 2);
    transport.emit(native_null_hat, 9'000'000, 3);
    field_values.malformed = true;
    transport.emit(native_press, 10'000'000, 4);
    if (native_output.frames.size() != 3 || !native_output.frames[0].buttons[42] ||
        native_output.frames[0].axes[9] != 32767 || native_output.frames[0].hats[2] != 3 ||
        native_output.frames[1].buttons[42] || native_output.frames[1].axes[9] != -32768 ||
        native_output.frames[1].source_timestamp_ns != 8'000'000 ||
        native_output.frames[2].hats[2] != 0 ||
        native_frames.size() != 3 ||
        native_frames[0].hid_report_fields.size() != 3 ||
        native_frames[1].hid_report_fields.size() != 3 ||
        native_frames[2].hid_report_fields.size() != 3 ||
        native_frames[1].hid_report_fields[0].logical_value != 0 ||
        native_runtime.accepted_reports() != 3 || native_runtime.decode_failures() != 1)
        return 18;
    native_runtime.close();
    candidate.hid_values = nullptr;

    candidate.device.identity.vendor_id = 0x4321;
    if (registry.select(candidate).driver != &rejecting_probe) return 6;
    transport.reply_on_write = true;
    input::DeviceRuntime command_runtime(transport, clock, registry);
    if (!command_runtime.open(candidate, [&](const auto& frame) {
        if (!frame.capabilities.gyro || !frame.capabilities.accel || frame.touch.size() != 1)
            throw std::runtime_error("lost special capability");
    })) return 7;
    if (command_runtime.selected_driver() != command.id()) return 29;
    if (command_runtime.next_deadline_ns() != 10'000'000 ||
        clock.deadline != 10'000'000 ||
        command_runtime.service_due(9'999'999)) return 28;
    clock.fire(10'000'000);
    if (
        command_runtime.next_deadline_ns() != 20'000'000 || CommandDevice::scheduled_runs != 1)
        return 28;
    if (!command_runtime.control(1, {}) || command_runtime.next_deadline_ns() != 0 ||
        clock.deadline != 0 ||
        !command_runtime.control(2, {}) ||
        command_runtime.next_deadline_ns() != 20'000'000) return 33;
    const std::array<std::uint8_t, 2> report{0x30, 1};
    transport.emit(report, 10'000'000, 2);
    if (transport.feature_requests != 2 || transport.writes != 1 ||
        command_runtime.accepted_reports() != 1) return 8;
    transport.disconnect();
    if (!command_runtime.disconnected() || command_runtime.active() ||
        command_runtime.next_deadline_ns() != 0 ||
        command_runtime.service_due(30'000'000)) return 9;
    clock.fire(30'000'000);
    if (CommandDevice::scheduled_runs != 1) return 34;
    command_runtime.close();
    transport.reply_on_write = false;
    if (command_runtime.open(candidate, [](const auto&) {})) return 10; // reply timeout
    if (transport.opened || transport.reading) return 11;
    NoTimerClock no_timer_clock;
    transport.reply_on_write = true;
    input::DeviceRuntime no_timer_runtime(transport, no_timer_clock, registry);
    if (no_timer_runtime.open(candidate, [](const auto&) {}) ||
        transport.opened || transport.reading) return 35;
    transport.reply_on_write = false;
    if (!transport.open(candidate.device.locator) ||
        !transport.start_receiving(nullptr, [](void*, input::TransportEvent) {}) ||
        !transport.arm_report_wait()) return 14;
    transport.cancel_report_wait();
    input::OwnedRawReport cancelled;
    if (transport.wait_next_report(cancelled, 1) != input::ReportWaitStatus::Cancelled) return 15;
    transport.close();

    // Synthetic 64-byte wired Edge fixture from the read-only old project's
    // tests/controller_compat/ps5_sdl_derived_tests.cpp, not a new hardware run.
    candidate.device.identity = {0x054c, 0x0df2, 1, 1, 5, 3, input::Bus::Usb};
    candidate.hid_description = nullptr;
    if (registry.select(candidate).driver != &dse) return 19;
    input::DeviceRuntime dse_runtime(transport, clock, registry);
    FakeOutput dse_output;
    core::CoreProcessor dse_core;
    input::UnifiedPhysicalInputFrame last_dse_input;
    if (!dse_runtime.open(candidate, [&](const auto& frame) {
        last_dse_input = frame;
        output::deliver(dse_core.process(frame), dse_output);
    })) return 20;
    std::array<std::uint8_t, 64> dse_report{};
    dse_report[0] = 0x01;
    dse_report[1] = 0xff; dse_report[2] = 0x00;
    dse_report[3] = 0x80; dse_report[4] = 0x80;
    dse_report[5] = 0xff; dse_report[6] = 0x00;
    dse_report[8] = 0x21; dse_report[9] = 0x03; dse_report[10] = 0xff;
    dse_report[16] = 0x00; dse_report[17] = 0x04;
    dse_report[28] = 0x30; dse_report[29] = 0x75;
    dse_report[33] = 0x00; dse_report[34] = 0x34;
    dse_report[35] = 0x12; dse_report[36] = 0x56;
    transport.emit(dse_report, 11'000'000, 1);
    const std::array<std::uint8_t, 3> led{10, 20, 30};
    const std::array<std::uint8_t,2> motors{180,100};
    if(!(dse_runtime.control(2,motors) && transport.last_write.size()==48 &&
          transport.last_write[0]==0x02 && transport.last_write[1]==0x03 &&
          transport.last_write[3]==50 && transport.last_write[4]==90)) return 101;
    const std::array<std::uint8_t,2> stopped_motors{};
    if(!(dse_runtime.control(2,stopped_motors) && transport.last_write[1]==0x01 &&
          transport.last_write[3]==0 && transport.last_write[4]==0)) return 102;
    if (!dse_runtime.control(1, led) || dse_output.frames.size() != 1 ||
        dse_output.frames[0].buttons.size() != 17 ||
        dse_output.frames[0].axes.size() != 6 ||
        !dse_output.frames[0].buttons[0] || !dse_output.frames[0].buttons[16] ||
        dse_output.frames[0].axes[4] != 32767 || dse_output.frames[0].hats[0] != 3 ||
        !last_dse_input.capabilities.gyro ||
        last_dse_input.touch.size() != 2 ||
        !last_dse_input.touch[0].active ||
        dse_output.frames[0].source_timestamp_ns != 11'000'000 ||
        transport.last_write.size() != 48 || transport.last_write[0] != 0x02 ||
        transport.last_write[45] != 10 || dse_runtime.accepted_reports() != 1)
        return 21;
    dse_runtime.close();
    // Wired Switch Pro fixture is protocol data from the old project's
    // switch_pro_lifecycle/input_0x30.hex; replies below are deterministic
    // test-endpoint responses, not a mapper-next hardware validation.
    candidate.device.identity = {0x057e, 0x2009, 1, 1, 5, 0, input::Bus::Usb};
    if (registry.select(candidate).driver != &switch_pro) return 22;
    transport.switch_emulation = true;
    FakeOutput switch_output;
    core::CoreProcessor switch_core({{8, core::EventKind::Keyboard, 42}});
    input::DeviceRuntime switch_runtime(transport, clock, registry);
    input::UnifiedPhysicalInputFrame last_switch_input;
    std::vector<input::UnifiedPhysicalInputFrame> switch_inputs;
    if (!switch_runtime.open(candidate, [&](const auto& frame) {
        last_switch_input = frame;
        switch_inputs.push_back(frame);
        output::deliver(switch_core.process(frame), switch_output);
    })) return 23;
    std::array<std::uint8_t, 49> switch_report{};
    switch_report[0] = 0x30; switch_report[3] = 0x04; switch_report[4] = 0x04;
    switch_report[5] = 0x06;
    switch_report[6] = 0xb8; switch_report[7] = 0x0b; switch_report[8] = 0x80;
    switch_report[9] = 0x00; switch_report[10] = 0x08; switch_report[11] = 0x80;
    // SDL's three IMU slots are emitted in reverse packet order. Give each
    // slot distinct values so dropping/reordering either middle sample fails.
    switch_report[13] = 1; switch_report[15] = 2; switch_report[17] = 3;
    switch_report[19] = 4; switch_report[21] = 5; switch_report[23] = 6;
    switch_report[25] = 7; switch_report[27] = 8; switch_report[29] = 9;
    switch_report[31] = 10; switch_report[33] = 11; switch_report[35] = 12;
    switch_report[37] = 0x10; switch_report[39] = 0x20; switch_report[41] = 0x30;
    switch_report[43] = 0x10; switch_report[45] = 0x20; switch_report[47] = 0x30;
    const auto switch_initial_deadline = switch_runtime.next_deadline_ns();
    if (switch_initial_deadline < 100'000'000) return 41;
    const auto first_switch_arrival = switch_initial_deadline - 98'000'000;
    const auto first_switch_sequence = transport.next_sequence;
    transport.emit(switch_report, first_switch_arrival, first_switch_sequence);
    const std::array<std::uint8_t, 1> lights{1};
    if (!switch_runtime.control(1, lights) ||
        switch_output.frames.size() != 1 || !last_switch_input.buttons[0] ||
        last_switch_input.buttons.size() != 12 ||
        last_switch_input.capabilities.button_count != 12 ||
        last_switch_input.buttons[7] || !last_switch_input.buttons[8] ||
        last_switch_input.hats[0] != 3 || !last_switch_input.capabilities.gyro ||
        !last_switch_input.capabilities.accel ||
        last_switch_input.sequence != first_switch_sequence ||
        switch_runtime.accepted_reports() != 1 || switch_runtime.decode_failures() != 0 ||
        last_switch_input.sensor_samples.size() != 3 ||
        last_switch_input.sensor_samples[0].timestamp_ns != first_switch_arrival ||
        last_switch_input.sensor_samples[1].timestamp_ns != first_switch_arrival ||
        last_switch_input.sensor_samples[2].timestamp_ns != first_switch_arrival ||
        last_switch_input.sensor_samples[0].measurement_time ||
        last_switch_input.sensor_samples[0].timing != input::SensorTiming::Unspecified ||
        last_switch_input.sensor_samples[0].source_identity.vendor_id != 0x057e ||
        last_switch_input.sensor_samples[0].source_report_sequence != first_switch_sequence ||
        last_switch_input.sensor_samples[0].source_arrival_timestamp_ns != first_switch_arrival ||
        std::abs(last_switch_input.sensor_samples[0].gyro[0] -
                 (-936.f / 16384.f * 3.14159265358979323846f / 180.f * 32.f)) > 0.00001f ||
        std::abs(last_switch_input.sensor_samples[1].gyro[0] -
                 (-936.f / 16384.f * 3.14159265358979323846f / 180.f * 11.f)) > 0.00001f ||
        std::abs(last_switch_input.gyro[0] -
                 (-936.f / 16384.f * 3.14159265358979323846f / 180.f * 5.f)) > 0.00001f ||
        std::abs(last_switch_input.sensor_samples[0].accel[0] -
                 (-4.f / 16384.f * 9.80665f * 32.f)) > 0.00001f ||
        transport.switch_subcommands < 6 || transport.last_write[10] != 0x30)
        return 24;
    auto invalid_batch = last_switch_input;
    invalid_batch.sensor_samples[1].timestamp_ns = first_switch_arrival + 1;
    if (input::valid_frame_shape(invalid_batch)) return 45;
    invalid_batch = last_switch_input;
    invalid_batch.sensor_samples[1].timestamp_ns =
        invalid_batch.sensor_samples[0].timestamp_ns - 1;
    if (input::valid_frame_shape(invalid_batch)) return 46;
    const auto second_switch_sequence = transport.next_sequence;
    transport.emit(switch_report, first_switch_arrival + 15'000'000,
                   second_switch_sequence);
    auto released_switch = switch_report;
    released_switch[4] = 0;
    const auto third_switch_sequence = transport.next_sequence;
    transport.emit(released_switch, first_switch_arrival + 30'000'000,
                   third_switch_sequence);
    if (switch_inputs.size() != 3 || switch_output.frames.size() != 3 ||
        switch_runtime.accepted_reports() != 3 || switch_runtime.decode_failures() != 0 ||
        switch_inputs[1].sensor_samples.size() != 3 ||
        switch_inputs[1].sensor_samples[0].timestamp_ns != first_switch_arrival + 15'000'000 ||
        switch_inputs[1].sensor_samples[1].timestamp_ns != first_switch_arrival + 15'000'000 ||
        switch_inputs[1].sensor_samples[2].timestamp_ns != first_switch_arrival + 15'000'000 ||
        switch_inputs[1].sequence != second_switch_sequence ||
        switch_inputs[2].sequence != third_switch_sequence ||
        switch_output.frames[0].events.size() != 1 ||
        !switch_output.frames[0].events[0].pressed ||
        !switch_output.frames[1].events.empty() ||
        switch_output.frames[2].events.size() != 1 ||
        switch_output.frames[2].events[0].pressed) return 44;
    // SDL's wired idle ForceUSB recovery is now an event/deadline action,
    // never a fixed-rate input update. A recent report defers that deadline.
    clock.fire(switch_initial_deadline);
    if (clock.deadline != switch_initial_deadline + 32'000'000 ||
        transport.last_write[10] != 0x30) return 41;
    clock.fire(switch_initial_deadline + 32'000'000);
    if (transport.last_write.size() != 64 || transport.last_write[0] != 0x80 ||
        transport.last_write[1] != 0x04 ||
        clock.deadline != switch_initial_deadline + 132'000'000)
        return 42;
    switch_runtime.close();
    if (transport.last_write.size() != 64 || transport.last_write[0] != 0x01 ||
        transport.last_write[10] != 0x03 || transport.last_write[11] != 0x3f)
        return 47; // normal close restores SDL's simple report mode
    const int writes_after_close = transport.writes;
    clock.fire(300'000'000);
    if (transport.writes != writes_after_close || clock.deadline != 0) return 43;
    if (transport.opened || transport.reading) return 25;
    if (!switch_runtime.open(candidate, [](const auto&) {})) return 48;
    transport.disconnect();
    if (!switch_runtime.disconnected() || switch_runtime.active() ||
        switch_runtime.next_deadline_ns() != 0 || clock.deadline != 0)
        return 49;
    switch_runtime.close();
    if (transport.opened || transport.reading) return 50;
    transport.switch_replies_enabled = false;
    if (switch_runtime.open(candidate, [](const auto&) {})) return 26;
    if (transport.opened || transport.reading) return 27;
    transport.switch_replies_enabled = true;
    transport.switch_invalid_replies = true;
    if (switch_runtime.open(candidate, [](const auto&) {}) ||
        transport.opened || transport.reading) return 40;
    transport.switch_invalid_replies = false;
    candidate.device.identity.vendor_id = 0x7777;
    candidate.device.identity.product_id = 1;
    input::DeviceRuntime usb_runtime(transport, clock, registry);
    if (usb_runtime.open(candidate, [](const auto&) {}) || transport.opened ||
        transport.reading) return 30; // unsupported capability: no instance
    FakeUsbControl usb_control;
    FakeUsbBulk usb_bulk;
    transport.optional_usb_control = &usb_control;
    transport.optional_usb_bulk = &usb_bulk;
    if (!usb_runtime.open(candidate, [](const auto&) {}) ||
        usb_runtime.selected_driver() != usb_driver.id() ||
        usb_control.transfers != 1 || usb_bulk.transfers != 1) return 31;
    usb_runtime.close();
    if (transport.opened || transport.reading) return 32;

    // The existing FrameSink is the optional composition seam: two independent
    // physical runtimes can feed a single portable publisher without changing
    // ProtocolDevice, DeviceRuntime, the frame contract, or Core. This test's
    // concatenation policy is deliberately test-only, not a Joy-Con protocol.
    FakeTransport left_transport, right_transport;
    input::DeviceRuntime left_runtime(left_transport, clock, registry);
    input::DeviceRuntime right_runtime(right_transport, clock, registry);
    input::ProtocolCandidate left_candidate = candidate;
    left_candidate.device.identity = {0x1234, 0x1001, 1, 1, 4, 0, input::Bus::Usb};
    left_candidate.hid_description = &description;
    input::ProtocolCandidate right_candidate = left_candidate;
    right_candidate.device.identity.product_id = 0x1002;
    std::array<input::UnifiedPhysicalInputFrame, 2> parts;
    std::array<bool, 2> have_part{};
    std::uint64_t composed_sequence{};
    FakeOutput composed_output;
    core::CoreProcessor composed_core;
    input::UnifiedPhysicalInputFrame composed_input;
    const auto accept_part = [&](std::size_t index, const input::UnifiedPhysicalInputFrame& frame) {
        parts[index] = frame;
        input::SensorSample sample;
        sample.timestamp_ns = frame.timestamp_ns;
        sample.source_identity = frame.identity;
        sample.source_report_sequence = frame.sequence;
        sample.source_arrival_timestamp_ns = frame.timestamp_ns;
        sample.gyro[0] = static_cast<float>(index + 1);
        parts[index].sensor_samples.push_back(sample); // test-only composition policy
        have_part[index] = true;
        if (!have_part[0] || !have_part[1]) return;
        auto combined = parts[0];
        combined.identity.product_id = 0x2000; // test-only logical identity
        combined.buttons.insert(combined.buttons.end(), parts[1].buttons.begin(), parts[1].buttons.end());
        combined.axes.insert(combined.axes.end(), parts[1].axes.begin(), parts[1].axes.end());
        combined.hats.insert(combined.hats.end(), parts[1].hats.begin(), parts[1].hats.end());
        combined.capabilities.button_count = combined.buttons.size();
        combined.capabilities.axis_count = combined.axes.size();
        combined.capabilities.hat_count = combined.hats.size();
        combined.timestamp_ns = std::max(parts[0].timestamp_ns, parts[1].timestamp_ns);
        combined.sequence = ++composed_sequence;
        combined.sensor_samples.insert(combined.sensor_samples.end(),
                                       parts[1].sensor_samples.begin(),
                                       parts[1].sensor_samples.end());
        std::stable_sort(combined.sensor_samples.begin(), combined.sensor_samples.end(),
            [](const auto& a, const auto& b) { return a.timestamp_ns < b.timestamp_ns; });
        combined.sensor_timestamp_ns = combined.sensor_samples.back().timestamp_ns;
        combined.gyro = combined.sensor_samples.back().gyro;
        combined.capabilities.gyro = true;
        composed_input = combined;
        if (!input::valid_frame_shape(combined) ||
            !output::deliver(composed_core.process(combined), composed_output))
            throw std::runtime_error("composition seam lost a frame");
        have_part = {};
    };
    if (!left_runtime.open(left_candidate, [&](const auto& frame) { accept_part(0, frame); }) ||
        !right_runtime.open(right_candidate, [&](const auto& frame) { accept_part(1, frame); }))
        return 36;
    left_transport.emit(pressed, 40'000'000, 1);
    if (!composed_output.frames.empty()) return 37;
    right_transport.emit(released, 41'000'000, 1);
    if (composed_output.frames.size() != 1 ||
        composed_output.frames[0].buttons.size() != 6 ||
        !composed_output.frames[0].buttons[0] || composed_output.frames[0].buttons[3] ||
        composed_output.frames[0].source_timestamp_ns != 41'000'000 ||
        composed_input.sensor_samples.size() != 2 ||
        composed_input.sensor_samples[0].source_identity.product_id != 0x1001 ||
        composed_input.sensor_samples[1].source_identity.product_id != 0x1002 ||
        composed_input.sensor_samples[0].source_report_sequence != 1 ||
        composed_input.sensor_samples[1].source_report_sequence != 1 ||
        composed_input.sensor_samples[0].timestamp_ns != 40'000'000 ||
        composed_input.sensor_samples[1].timestamp_ns != 41'000'000 ||
        left_runtime.accepted_reports() != 1 || right_runtime.accepted_reports() != 1)
        return 38;
    left_runtime.close();
    right_runtime.close();
    if (left_transport.opened || right_transport.opened) return 39;
    return 0;
}
