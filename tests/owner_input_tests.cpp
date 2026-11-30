#include "input/device_runtime.h"
#include <array>
#include <iostream>
#include <stdexcept>
#include <future>
#include <thread>
#include <cstdlib>
#include <filesystem>
#include <fstream>

using namespace mapper::input;
namespace {
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
struct Clock final:PlatformServices {std::uint64_t monotonic_time_ns()const override{return 123;}};
struct Wire final:DeviceTransport {
    Receive receive{};void* context{};std::uint64_t sequence{};bool opened{};
    bool open(const PlatformDeviceLocator&)override{return opened=true;}
    void close()noexcept override{opened=false;}
    int get_feature(std::span<std::uint8_t>)override{return -1;}
    int send_feature(std::span<const std::uint8_t>)override{return -1;}
    int write(std::span<const std::uint8_t>)override{return -1;}
    bool start_receiving(void* p,Receive cb)override{context=p;receive=cb;return true;}
    void stop_receiving()noexcept override{receive=nullptr;}
    bool arm_report_wait()override{return false;}
    ReportWaitStatus wait_next_report(OwnedRawReport&,std::uint32_t)override{return ReportWaitStatus::Busy;}
    void finish_report_wait()noexcept override{}
    void cancel_report_wait()noexcept override{}
    void emit(std::uint8_t value){const std::array<std::uint8_t,1> bytes{value};++sequence;receive(context,{TransportEventKind::Report,{bytes,sequence*125'000,sequence}});}
};
struct Plan {bool bad_stamp{},duplicate{},block{};unsigned closes{};std::promise<void> waiting;};
struct Device final:ProtocolDevice {
    Plan& plan;explicit Device(Plan& p):plan(p){}
    bool initialize(ProtocolIO&)override{return true;}
    DeviceCapabilities capabilities()const override{DeviceCapabilities c;c.button_count=1;return c;}
    bool owner_driven()const noexcept override{return true;}
    bool consume(RawReport,UnifiedPhysicalInputFrame&)override{throw std::runtime_error("owner invoked on source");}
    bool process_input(ProtocolIO& io)override{
        if(plan.block){plan.waiting.set_value();OwnedRawReport report;return io.next_source_report(report,10'000)==ReportWaitStatus::Cancelled;}
        for(;;){OwnedRawReport report;const auto status=io.next_source_report(report,0);
            if(status==ReportWaitStatus::Timeout)return true;
            if(status!=ReportWaitStatus::Report)return false;
            if(report.bytes[0]==0xaa)continue; // protocol-owned ACK, not a physical state
            UnifiedPhysicalInputFrame frame;frame.valid=true;frame.capabilities=capabilities();
            frame.sequence=report.sequence;frame.timestamp_ns=report.arrival_timestamp_ns+(plan.bad_stamp?1:0);
            frame.buttons={report.bytes[0]!=0};
            if(!io.publish_source_frame(frame))return false;
            if(plan.duplicate&&!io.publish_source_frame(frame))return false;
        }
    }
    void shutdown(ProtocolIO&)noexcept override{++plan.closes;}
};
struct Driver final:ProtocolDriver {
    Plan& plan;explicit Driver(Plan& p):plan(p){}
    std::string_view id()const noexcept override{return "owner-contract-fixture";}
    int priority()const noexcept override{return 1;}
    bool matches(const ProtocolCandidate&)const noexcept override{return true;}
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&)const override{return std::make_unique<Device>(plan);}
};
void run(unsigned scenario){
    Plan plan;plan.bad_stamp=scenario==2;plan.duplicate=scenario==3;
    Driver driver(plan);ProtocolRegistry registry;registry.add(driver);Wire wire;Clock clock;
    DeviceRuntime runtime(wire,clock,registry);std::vector<UnifiedPhysicalInputFrame> frames;
    unsigned wakes{},terminals{};
    auto sink=[&](const auto& f){frames.push_back(f);};
    if(scenario==0){check(!runtime.open({},sink),"missing owner hook accepted");return;}
    auto wake=[&]{++wakes;if(scenario==5)runtime.process_input();};
    check(runtime.open({},sink,[&]{++terminals;},wake),"owner open failed");
    if(scenario==7){const auto before=wakes;wire.receive(wire.context,{TransportEventKind::Disconnected,{}});
        check(!runtime.active()&&wakes==before+1,"idle owner not woken on disconnect");
        runtime.close();check(plan.closes==1&&runtime.protocol_work_failures()==0,"disconnect misreported as protocol failure");return;}
    if(scenario==6){plan.block=true;auto waiting=plan.waiting.get_future();std::thread owner([&]{runtime.process_input();});
        if(waiting.wait_for(std::chrono::seconds(2))!=std::future_status::ready){runtime.close();owner.join();throw std::runtime_error("owner did not start wait");}
        runtime.close();owner.join();check(plan.closes==1&&frames.empty()&&!wire.opened,"close failed to cancel/wake owner");return;}
    if(scenario==4){for(unsigned i=0;i<65;++i)wire.emit(1);check(!runtime.process_input()&&!runtime.active()&&frames.empty(),"overflow not terminal");}
    else if(scenario==5){wire.emit(1);check(!runtime.active()&&frames.empty(),"inline owner execution allowed");}
    else if(scenario==2||scenario==3){wire.emit(1);check(!runtime.process_input()&&!runtime.active(),"invalid publication not terminal");
        check(frames.size()==(scenario==3?1u:0u),"duplicate or mistimed frame delivered");}
    else {
        wire.emit(1);wire.emit(1);wire.emit(0xaa);wire.emit(0);
        check(frames.empty()&&wakes>=4,"source callback parsed owner input");
        check(runtime.process_input()&&runtime.accepted_reports()==3&&runtime.decode_failures()==0,"owner drain failed");
        check(frames[0].buttons[0]&&frames[1].buttons[0]&&!frames[2].buttons[0],"digital order/held state lost");
        check(frames[0].sequence==1&&frames[1].sequence==2&&frames[2].sequence==4&&frames[2].timestamp_ns==500'000,"source metadata or ACK semantics changed");
    }
    runtime.close();runtime.close();check(plan.closes==1&&!wire.opened,"owner close repeated or leaked");
    if(scenario>=2)check(terminals==1&&runtime.protocol_work_failures()>0,"owner failure not reported");
}
void standard_hid_only_consumer(){
    Plan plan;Driver driver(plan);ProtocolRegistry registry;registry.add(driver);
    Wire wire;Clock clock;DeviceRuntime runtime(wire,clock,registry);
    std::vector<StandardHidInput> reports;
    unsigned wakes{};
    check(!runtime.open({}, {}, {}, [&]{++wakes;}),"session without any sink accepted");
    check(runtime.open({}, {}, {}, [&]{++wakes;},
        [&](const StandardHidInput& report){reports.push_back(report);}),
        "standard HID-only session failed to open");
    wire.emit(1);wire.emit(0xaa);wire.emit(0);
    check(runtime.process_input(),"standard HID-only session failed to process reports");
    check(runtime.accepted_reports()==2 && runtime.standard_hid_failures()==0 && reports.size()==2,
          "standard HID-only publication failed");
    check(reports[0].report_descriptor && !reports[0].report_descriptor->empty() &&
          reports[0].report_descriptor==reports[1].report_descriptor,
          "standard HID declaration changed within one session");
    check(!reports[0].input_report.empty() && !reports[1].input_report.empty() &&
          reports[0].input_report!=reports[1].input_report,
          "standard HID press/release reports missing");
    check(reports[0].sequence==1 && reports[1].sequence==3 &&
          reports[0].host_arrival_ns==125'000 && reports[1].host_arrival_ns==375'000,
          "public input timing or sequence lost");
    if(const char* folder=std::getenv("MAPPER_HID_WITNESS_DIR")){
        const auto base=std::filesystem::path(folder);
        std::filesystem::create_directories(base);
        const auto write=[&](const char* name,const std::vector<std::uint8_t>& bytes){
            std::ofstream out(base/name,std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
            check(bool(out),"cannot write Input-only HID witness");
        };
        write("input-only.descriptor",*reports[0].report_descriptor);
        write("input-only.report",reports[0].input_report);
        write("input-only.released.report",reports[1].input_report);
    }
    runtime.close();
    check(plan.closes==1 && !wire.opened,"standard HID-only session did not close");
}
}
int main(){try{for(unsigned i=0;i<8;++i)run(i);standard_hid_only_consumer();std::cout<<"owner source/publication/lifecycle contract checked\n";return 0;}
catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
