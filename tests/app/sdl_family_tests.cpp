#include "fixtures.h"
#include "app/validation.h"
#include "config/profile_document.h"
#include "input/sdl_devices.h"
#include <iostream>
using namespace mapper;
using namespace mapper::app::test;
int main() {try {
    check(std::size(input::sdl_devices)==568,"pinned active unique classifications");
    check(input::sdl_device_type(0x9886,0x0024)=="XInputPS4Controller","legal upstream macro whitespace retained");
    check(input::sdl_device_type(0x0f0d,0x00ed)=="XInputPS4Controller","SDL first-entry-wins duplicate semantics");
    Clock clock;input::protocols::Ps5DseDriver edge;input::protocols::Ps5WiredDriver ds5;
    input::GenericHidDriver generic;input::ProtocolRegistry registry;registry.add(generic);registry.add(edge);registry.add(ds5);
    auto layout=description();auto p=endpoint(std::make_shared<Transport>(),clock,&layout).candidate;
    p.device.identity.vendor_id=0x054c;p.device.identity.product_id=0x0ce6;
    check(registry.select(p).driver==&ds5,"SDL known DS5 family selects shared Sony USB parser");
    p.device.identity.product_id=0x0df2;check(registry.select(p).driver==&edge,"Edge authoritative driver unchanged");
    p.device.identity.product_id=0x0e5f;check(registry.select(p).driver==&generic,"Access does not inherit Sony controller layout");
    p.device.identity.vendor_id=0x1532;p.device.identity.product_id=0x100b;
    check(registry.select(p).driver==&generic,"SDL third-party classification does not certify standard PS5 layout");
    // Independent descriptor-driven devices use the same generic path, not per-brand code.
    for(unsigned vid:{0x0f0du,0x0e6fu,0x2563u,0x2dc8u})for(auto bus:{input::Bus::Usb,input::Bus::Bluetooth}) {
        auto t=std::make_shared<Transport>();auto e=endpoint(t,clock,&layout);
        e.candidate.device.identity.vendor_id=static_cast<std::uint16_t>(vid);e.candidate.device.identity.bus=bus;
        input::DeviceRuntime rt(*t,clock,registry);input::UnifiedPhysicalInputFrame f;
        check(registry.select(e.candidate).driver==&generic,"descriptor generic eligibility independent of VID whitelist");
        check(rt.open(e.candidate,[&](const auto& v){f=v;}),"descriptor common Runtime");
        t->emit(report(true,12345,2),ms,1);check(f.buttons[42]&&f.axes[9]==12345&&f.hats[2]==2,"generic high channels via canonical descriptor");rt.close();
    }
    // Synthetic SDL-format Sony USB records, not DS5 hardware captures.
    auto t=std::make_shared<Transport>();auto sink=std::make_shared<Sink>();auto e=endpoint(t,clock,nullptr);
    e.candidate.device.identity={0x054c,0x0ce6,1,1,5,0,input::Bus::Usb};
    auto document=config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json");
    app::ValidationRequest request;request.input_authorized=true;request.basic_controls=true;
    request.mode=app::ValidationMode::Desktop;request.basic_desktop_authorized=true; // injected Sink, never SendInput
    request.policy=app::SessionPolicy::BasicServe;request.user_profile=std::make_shared<config::ProfileDocument>(document);
    app::ValidationApp app(registry,clock);
    check(app.start(request,[&]{return std::vector{e};},[&]{return sink;})==output::Status::Ok,"DS5 formal typed Profile/App path");
    std::array<std::uint8_t,64> b{};b[0]=1;for(unsigned i=1;i<5;++i)b[i]=128;b[8]=0x28;b[10]=0xf0;
    b[33]=b[37]=128;t->emit(b,ms,1);check(app.session().synchronize()==output::Status::Ok,"DS5 publish");
    auto caps=app.observation()->capabilities();check(caps&&caps->button_count==13&&caps->gyro&&caps->touch_contacts==2,"DS5 no fake Edge buttons; sensors retained");
    check(app.session().stats().active_drivers==std::vector<std::string>{"ps5-wired-dualsense"},"formal selected driver");
    b[8]=8;t->emit(b,2*ms,2);app.session().synchronize();t->end();app.session().synchronize();
    app.stop_desktop_motion();check(app.session().shutdown()==output::Status::Ok,"DS5 final release");
    unsigned down=0,up=0;for(auto& d:sink->copy())for(auto& event:d.frame.events)if(event.kind==core::EventKind::Keyboard&&event.code==32){event.pressed ? ++down:++up;}
    check(down==1&&up==1,"DS5 Core/Fake digital ownership");
    std::cout<<"SDL families: descriptor batch, shared PS5 USB, unchanged DSE; hardware NOT RUN\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
