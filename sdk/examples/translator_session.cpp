// Copyright (c) 2026 SHUxBUTTERFLY
// SPDX-License-Identifier: MIT
#include "input/translator.h"
#include <array>
#include <iostream>
#include <stdexcept>

using namespace mapper::input;
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
// Deterministic transport fixture. Replace this adapter with platform I/O;
// the application below does not select or include any private protocol class.
struct Wire final:DeviceTransport {
    Receive receiver{};void* context{};unsigned opens{},closes{};bool fail_open{};
    bool open(const PlatformDeviceLocator&) override {++opens;return !fail_open;}
    void close() noexcept override {++closes;}
    int get_feature(std::span<std::uint8_t>) override{return -1;}
    int send_feature(std::span<const std::uint8_t>) override{return -1;}
    int write(std::span<const std::uint8_t> b) override{return static_cast<int>(b.size());}
    bool start_receiving(void* p,Receive r) override{context=p;receiver=r;return true;}
    void stop_receiving() noexcept override{receiver=nullptr;}
    bool arm_report_wait() override{return false;}
    ReportWaitStatus wait_next_report(OwnedRawReport&,std::uint32_t) override{return ReportWaitStatus::Timeout;}
    void finish_report_wait() noexcept override{}
    void cancel_report_wait() noexcept override{}
    void emit(std::span<const std::uint8_t> b,std::uint64_t sequence) {
        receiver(context,{TransportEventKind::Report,{b,sequence*1'000'000,sequence}});
    }
};
struct Clock final:PlatformServices {std::uint64_t monotonic_time_ns() const override{return 1;}};
int main(){try {
    Wire wire;Clock clock;freehid::Session session(wire,clock);
    ProtocolCandidate candidate;
    candidate.device.identity={0x1949,0x0419,1,1,5,0,Bus::Usb};
    check(session.query(candidate).status==freehid::Support::Supported,"known protocol not offered");
    auto unknown=candidate;unknown.device.identity.vendor_id=0xffff;
    check(session.query(unknown).status==freehid::Support::Unsupported,"unknown interface claimed");
    check(session.open(unknown,[](auto){}).status==freehid::OpenStatus::Unsupported && !wire.opens,
          "unsupported query opened the device");
    check(session.open(candidate,{}).status==freehid::OpenStatus::InvalidCallback,"missing callback accepted");
    const auto declaration=freehid::describe_input(candidate);
    check(declaration && !wire.opens,"descriptor query must be available without opening transport");
    std::vector<freehid::Report> reports;
    check(bool(session.open(candidate,[&](auto report){reports.push_back(std::move(report));})),"open failed");
    check(session.open(candidate,[](auto){}).status==freehid::OpenStatus::AlreadyOpen,"live session replaced");
    std::array<std::uint8_t,10> report{0,1,0,8,127,127,127,127,0,0};
    wire.emit(report,1);report[1]=0;wire.emit(report,2);
    std::array<std::uint8_t,1> invalid{};wire.emit(invalid,3);
    check(reports.size()==2 && session.health().rejected_reports==1,"report error handling failed");
    // Only standard bytes cross the public boundary. No identity, aliases,
    // timing companions or protocol frames are available to this consumer.
    const auto& [descriptor_only,bytes_only]=reports[0]; // compile fails if sideband members return
    check(descriptor_only && !bytes_only.empty(),"two-part output contract");
    check(*declaration==*descriptor_only,"pre-open and live standard declarations differ");
    check(reports[0].descriptor && !reports[0].descriptor->empty() &&
          reports[0].descriptor==reports[1].descriptor,"stable standard descriptor missing");
    check(!reports[0].bytes.empty() && reports[0].bytes!=reports[1].bytes,"press/release reports missing");
    // Feed these descriptor/report bytes to YOUR HID parser. This example
    // deliberately builds without any FreeInput parser or mapping code.
    session.close();check(!session.health().active,"close did not stop session");
    wire.fail_open=true;
    check(session.open(candidate,[](auto){}).status==freehid::OpenStatus::InitializationFailed,"transport failure hidden");
    std::cout<<"Library integration: support query, protocol initialization, standard reports, errors and close passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
