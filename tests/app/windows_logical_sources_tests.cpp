#include "fixtures.h"
#include "app/windows_sources.h"
#include "app/validation.h"
#include "input/protocols/switch_pro.h"
#include "input/protocols/xbox_bluetooth.h"
#include "input/protocols/switch2.h"
#include <deque>
#include <iostream>
using namespace mapper;
using namespace mapper::app::test;
namespace win=mapper::platform::windows::input;
namespace {
struct State {
    std::mutex mutex;std::condition_variable wake;
    std::deque<input::OwnedRawReport> reports;
    bool cancelled{},disconnect{},error{};unsigned opens{},readers{},closes{};
    void push(bool held,std::uint64_t seq) {
        auto bytes=report();bytes[0]=held?1:0;
        std::lock_guard l(mutex);reports.push_back({{bytes.begin(),bytes.end()},seq*ms,seq});wake.notify_all();
    }
    void end(bool fault=false) {std::lock_guard l(mutex);disconnect=!fault;error=fault;wake.notify_all();}
};
struct Endpoint final:win::HidEndpoint {
    std::shared_ptr<State> s;
    explicit Endpoint(std::shared_ptr<State> state):s(std::move(state)){}
    bool begin_read() override {++s->readers;return true;}
    win::NextReportStatus next(input::OwnedRawReport& r) override {
        std::unique_lock l(s->mutex);s->wake.wait(l,[&]{return s->cancelled||s->disconnect||s->error||!s->reports.empty();});
        if(s->cancelled)return win::NextReportStatus::Cancelled;
        if(s->error)return win::NextReportStatus::Error;
        if(s->disconnect)return win::NextReportStatus::Disconnected;
        r=std::move(s->reports.front());s->reports.pop_front();return win::NextReportStatus::Report;
    }
    void cancel_read() noexcept override {std::lock_guard l(s->mutex);s->cancelled=true;s->wake.notify_all();}
    int get_feature(std::span<std::uint8_t>) override {throw std::runtime_error("unexpected feature request");}
    int send_feature(std::span<const std::uint8_t>) override {throw std::runtime_error("unexpected feature write");}
    int write(std::span<const std::uint8_t>) override {throw std::runtime_error("unexpected output write");}
    void close() noexcept override {++s->closes;}
};
struct Api final:win::HidApi {
    std::shared_ptr<State> s=std::make_shared<State>();input::HidInputDescription layout=description();
    std::vector<input::DeviceCandidate> candidates;
    std::vector<input::DeviceCandidate> enumerate() override {
        if(!candidates.empty())return candidates;
        input::DeviceCandidate p;p.identity={0x1234,0x5678,1,1,5,0,input::Bus::Usb};p.locator.opaque="controller-input";
        auto aux=p;aux.identity.usage=2;aux.locator.opaque="controller-aux";return {aux,p};
    }
    bool describe_input(const input::PlatformDeviceLocator&,input::HidInputDescription& d) override {d=layout;return true;}
    std::unique_ptr<win::HidEndpoint> open(const input::PlatformDeviceLocator& p) override {
        check(p.opaque=="controller-input","auxiliary interface must never open");++s->opens;return std::make_unique<Endpoint>(s);
    }
};
template<class Predicate> void wait_for(Predicate p) {
    const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    while(!p()){check(std::chrono::steady_clock::now()<end,"controlled pipeline timed out");std::this_thread::yield();}
}
void production_discovery_lifecycle() {
    Clock clock;input::GenericHidDriver generic;input::ProtocolRegistry registry;registry.add(generic);
    for(unsigned pass=0;pass<4;++pass) {
        Api api;app::ValidationApp validation(registry,clock);app::ValidationRequest request;
        request.input_authorized=true;request.basic_controls=true;
        auto sink=std::make_shared<Sink>();
        if(pass==3){request.mode=app::ValidationMode::Desktop;request.basic_desktop_authorized=true;}
        auto discover=[&]{
            auto found=app::discover_windows_logical_sources(api,clock,registry,{},[](const auto&){return "physical-instance-A";});
            check(found.devices.size()==1 && found.devices[0].interfaces.size()==2,"real discovery grouping entry");
            auto chosen=input::select_logical_device(found.devices,pass ? std::optional<std::string>("physical-instance-A"):std::nullopt);
            return std::vector<app::InputEndpoint>{std::move(found.endpoints[*found.devices[chosen].primary])};
        };
        check(validation.start(request,discover,[&]{return sink;})==output::Status::Ok,"formal App selection/start");
        api.s->push(true,1);
        wait_for([&]{return validation.session().stats().core_frames>=1;});
        check(validation.session().synchronize()==output::Status::Ok,"Core/output synchronized");
        check(api.s->opens==1 && api.s->readers==1,"one physical reader only");
        if(pass==0 || pass==2) {api.s->end(pass==2);wait_for([&]{return validation.observation()->stopped();});}
        if(pass==3) {sink->fail_submit=true;api.s->push(false,2);wait_for([&]{return validation.session().stats().failure!=output::Status::Ok;});}
        validation.stop_desktop_motion();const auto status=validation.session().shutdown();
        if(pass==3)check(status!=output::Status::Ok,"output failures explicitly reported");
        else check(status==output::Status::Ok && validation.session().stats().final_release_delivered,"disconnect/normal final release confirmed");
        if(pass==2)check(validation.session().stats().input_errors==1,"input error counted separately from successful release");
        check(api.s->closes==1,"reader joined and endpoint closed");
    }
}
}
void protocol_metadata_selection() {
    Clock clock;input::GenericHidDriver generic;input::protocols::Ps5DseDriver ps5;
    input::protocols::SwitchProDriver sw;input::ProtocolRegistry registry;
    input::protocols::XboxBluetoothDriver xbox;
    registry.add(generic);registry.add(ps5);registry.add(sw);registry.add(xbox);
    Api api;input::DeviceCandidate pro;
    pro.identity={0x057e,0x2009,1,1,4,0,input::Bus::Usb};pro.locator.opaque="pro-input";
    auto enumerate=[&](std::vector<input::DeviceCandidate> candidates) {
        api.candidates=std::move(candidates);
        return app::discover_windows_logical_sources(api,clock,registry,{},[](const auto& p) {
            return p.opaque=="pro-second" ? "physical-B":"physical-A";
        });
    };
    for(auto usage:{4,5}) {
        pro.identity.usage=static_cast<std::uint16_t>(usage);
        auto found=enumerate({pro});
        check(found.devices.size()==1 && found.devices[0].driver_id==sw.id(),"Windows production metadata -> dedicated Switch Registry candidate");
        check(found.endpoints[0].candidate.device.identity.usage==usage &&
            found.endpoints[0].candidate.device.identity.bus==input::Bus::Usb,"Discovery preserves Usage/Bus");
    }
    auto auxiliary=pro;auxiliary.identity.usage=2;auxiliary.locator.opaque="pro-aux";
    auto found=enumerate({auxiliary,pro});
    check(found.devices.size()==1 && found.devices[0].interfaces.size()==2 && found.devices[0].primary==1,
        "aux interface grouped, controller interface selected");
    auto second=pro;second.locator.opaque="pro-second";found=enumerate({pro,second});
    check(found.devices.size()==2 && found.devices[0].driver_id==sw.id() && found.devices[1].driver_id==sw.id(),
        "identical models remain distinct physical controllers");
    auto overlapping=pro;overlapping.identity.usage=4;overlapping.locator.opaque="pro-other-interface";
    found=enumerate({pro,overlapping});check(!found.devices[0].primary,"equal specialized interfaces remain ambiguous");
    for(auto bus:{input::Bus::Bluetooth,input::Bus::Unknown}) {
        auto incompatible=pro;incompatible.identity.bus=bus;
        found=enumerate({incompatible});check(found.devices[0].driver_id==generic.id(),"wired driver does not guess Bluetooth/unknown bus");
    }
    auto other=pro;other.identity.product_id=0x9999;
    found=enumerate({other});check(found.devices[0].driver_id==generic.id(),"unknown product retains Generic fallback");
    found=enumerate({auxiliary});check(!found.devices[0].primary,"non-controller usage is not forced into a driver");
    auto dse=pro;dse.identity={0x054c,0x0df2,1,1,5,0,input::Bus::Usb};
    found=enumerate({dse});check(found.devices[0].driver_id==ps5.id(),"DSE original specialized match unchanged");
    dse.identity.usage=4;found=enumerate({dse});check(found.devices[0].driver_id==generic.id(),"DSE matching conditions not broadened");
    auto bt=pro;bt.identity={0x045e,0x0b13,1,1,5,0,input::Bus::Bluetooth};
    found=enumerate({bt});check(found.devices[0].driver_id==xbox.id(),"Windows Discovery metadata selects Xbox Bluetooth dedicated protocol");
    bt.identity.bus=input::Bus::Usb;found=enumerate({bt});check(found.devices[0].driver_id==generic.id(),"USB endpoint never forced into Bluetooth parser");
    check(api.s->opens==0 && api.s->readers==0,"listing does not initialize/open protocol sessions");
    input::protocols::Switch2UsbDriver switch2;registry.add(switch2);
    pro.identity.product_id=0x2069;api.candidates={pro};unsigned usb_opens=0;
    found=app::discover_windows_logical_sources(api,clock,registry,{},[](const auto&){return "Nintendo2-physical-A";},{},
        [&](const auto&)->std::unique_ptr<win::UsbCompanion>{++usb_opens;return {};});
    check(found.devices.size()==1&&found.devices[0].driver_id=="switch2-usb","formal Windows discovery selects portable Nintendo2 protocol");
    check(usb_opens==0&&api.s->opens==0,"listing never opens USB or HID transport");
    input::protocols::SwitchGripDriver grip;registry.add(grip);
    auto l=pro;l.identity.product_id=0x200e;l.identity.interface_number=1;l.locator.opaque="grip-left";
    auto r=l;r.identity.interface_number=0;r.locator.opaque="grip-right";
    found=enumerate({r,l});
    check(found.devices.size()==2&&found.devices[0].primary&&found.devices[1].primary,"Windows formal discovery retains two controller slots in one grip container");
    check(found.devices[0].physical_id==found.devices[1].physical_id&&found.devices[0].subdevice_id!=found.devices[1].subdevice_id,"slot grouping does not rewrite physical Container identity");
    check(api.s->opens==0,"grip listing does not perform initialization writes");
}
int main(){try{protocol_metadata_selection();production_discovery_lifecycle();std::cout<<"Windows logical production entry PASS\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
