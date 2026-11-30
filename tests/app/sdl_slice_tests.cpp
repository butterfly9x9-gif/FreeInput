#include "fixtures.h"
#include "app/validation.h"
#include "input/protocols/sdl_reports.h"
#include "input/protocols/sdl_report_bridge.h"
#include "input/protocols/ps4.h"
#include "config/profile_document.h"
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <iostream>
using namespace mapper;using namespace mapper::app::test;
namespace {
using Family=input::protocols::SdlReportFamily;
struct Wire final:input::DeviceTransport {
    Receive callback{};void* context{};bool active{},reject_write{};
    unsigned starts{},writes{},closes{};std::vector<std::uint8_t> last_write;
    bool open(const input::PlatformDeviceLocator&) override{return true;}
    void close() noexcept override{active=false;++closes;}
    int get_feature(std::span<std::uint8_t>) override{return -1;}
    int send_feature(std::span<const std::uint8_t>) override{return -1;}
    int write(std::span<const std::uint8_t> b) override{++writes;last_write.assign(b.begin(),b.end());return reject_write ? -1:int(b.size());}
    bool start_receiving(void* p,Receive cb) override{context=p;callback=cb;active=true;++starts;return true;}
    void stop_receiving() noexcept override{active=false;}
    bool arm_report_wait() override{return true;}
    input::ReportWaitStatus wait_next_report(input::OwnedRawReport&,std::uint32_t) override{return input::ReportWaitStatus::Timeout;}
    void finish_report_wait() noexcept override{}
    void cancel_report_wait() noexcept override{}
    void emit(std::span<const std::uint8_t> b,std::uint64_t at,std::uint64_t seq){check(active,"single reader live");callback(context,{input::TransportEventKind::Report,{b,at,seq}});}
    void end(){callback(context,{input::TransportEventKind::Disconnected,{}});}
};
input::ProtocolCandidate candidate(Family f,input::Bus bus) {
    input::ProtocolCandidate c;
    const auto vid=f==Family::Stadia ? 0x18d1:bus==input::Bus::Usb ? 0x1949:0x0171;
    c.device.identity={std::uint16_t(vid),std::uint16_t(f==Family::Stadia ? 0x9400:0x0419),1,1,4,0,bus};
    c.device.locator.opaque="sdl-slice-fixture";c.physical_id="sdl-slice-fixture";return c;
}
// Synthetic records based on original SDL functions, not hardware captures.
std::vector<std::uint8_t> neutral(Family f,input::Bus bus,bool fw11=false) {
    if(f==Family::Stadia){std::vector<std::uint8_t> b(fw11 ? 11:10);b[0]=3;b[1]=8;for(unsigned i=4;i<8;++i)b[i]=128;return b;}
    if(bus==input::Bus::Usb){std::vector<std::uint8_t> b(10);b[0]=1;b[3]=8;for(unsigned i=4;i<8;++i)b[i]=127;return b;}
    std::vector<std::uint8_t> b(17);b[0]=1;for(unsigned i:{2u,4u,6u,8u})b[i]=127;return b;
}
void parse(Family f,input::Bus bus,bool fw11=false) {
    Clock clock;Wire wire;input::protocols::SdlReportDriver driver(f);input::GenericHidDriver generic;
    input::ProtocolRegistry registry;registry.add(generic);registry.add(driver);auto c=candidate(f,bus);
    check(registry.select(c).driver==&driver,"generated identity selects specialized path before generic");
    input::DeviceRuntime runtime(wire,clock,registry);std::vector<input::UnifiedPhysicalInputFrame> frames;std::vector<input::StandardHidInput> binary;
    check(runtime.open(c,[&](const auto& v){frames.push_back(v);},{},{},[&](const auto& v){binary.push_back(v);}),"real sliced functions in DeviceRuntime");
    check(wire.starts==1,"one reader");
    check(wire.writes==(f==Family::Stadia ? 1u:0u),"protocol init probe, no artificial Luna init");
    if(f==Family::Stadia)check(wire.last_write==std::vector<std::uint8_t>({5,0,0,0,0}),"original initialization bytes");
    auto b=neutral(f,bus,fw11);
    if(f==Family::Stadia){b[1]=0;b[3]=0x40;b[4]=255;b[8]=255;}
    else if(bus==input::Bus::Usb){b[1]=1;b[3]=0;b[4]=255;b[8]=255;}
    else {b[13]=1;b[14]=1;b[2]=255;b[9]=255;b[10]=3;}
    wire.emit(b,ms,1);check(frames.size()==1,"one source report one canonical frame");
    check(binary.size()==1 && binary.front().report_descriptor && !binary.front().input_report.empty() &&
          runtime.standard_hid_failures()==0,"SDL-derived numbered source publishes standard HID bytes");
    if(const char* directory=std::getenv("MAPPER_HID_WITNESS_DIR")) {
        const auto stem=std::string(directory)+"/legacy-"+std::to_string(int(f))+"-"+
                        std::to_string(int(bus));
        const auto write=[&](const char* suffix,const auto& bytes){
            std::ofstream out(stem+suffix,std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
            if(!out)throw std::runtime_error("cannot write legacy standard HID witness");
        };
        write(".descriptor",*binary.front().report_descriptor);
        write(".report",binary.front().input_report);
    }
    auto frame=frames.back();check(frame.buttons[0]&&frame.hats[0]==1,"first snapshot includes zero-coded hat/up");
    check(frame.axes[0]==32767&&frame.axes[4]==32767&&frame.axes[5]==-32768,"original scaling, independent trigger endpoints");
    check(frame.timestamp_ns==ms&&frame.sequence==1,"report source time/order retained");
    wire.emit(b,2*ms,2);check(frames.back().buttons[0]&&frames.back().hats[0]==1,"unchanged digital fields persist");
    std::uint64_t sequence=2;
    if(f==Family::Luna&&bus==input::Bus::Bluetooth){
        const std::array<std::uint8_t,2> guide{2,1},battery{4,128};
        wire.emit(guide,3*ms,++sequence);check(frames.back().buttons[10]&&frames.back().buttons[0],"dedicated Guide preserves other report state");
        wire.emit(battery,4*ms,++sequence);check(frames.back().battery.valid&&frames.back().battery.level==.5f,"original rounded battery percentage");
        check(frames.back().buttons[10]&&frames.back().axes[0]==32767,"battery does not erase full snapshot");
    }
    auto release=neutral(f,bus,fw11);wire.emit(release,5*ms,++sequence);
    if(frames.back().buttons[0]||frames.back().axes[0]!=0||frames.back().axes[4]!=-32768)
        std::cerr<<"release family="<<int(f)<<" bus="<<int(bus)<<" button="<<frames.back().buttons[0]<<" axis="<<frames.back().axes[0]<<" trigger="<<frames.back().axes[4]<<'\n';
    check(!frames.back().buttons[0]&&frames.back().axes[0]==0&&frames.back().axes[4]==-32768,"release and center normalized");
    check(binary.size()==frames.size() && binary.back().report_descriptor==binary.front().report_descriptor &&
          runtime.standard_hid_failures()==0,"released state uses the immutable standard HID declaration");
    if(const char* directory=std::getenv("MAPPER_HID_WITNESS_DIR")) {
        const auto path=std::string(directory)+"/legacy-"+std::to_string(int(f))+"-"+
                        std::to_string(int(bus))+".released.report";
        std::ofstream out(path,std::ios::binary);
        const auto& bytes=binary.back().input_report;
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
        if(!out)throw std::runtime_error("cannot write released standard HID witness");
    }
    auto half=release;if(f==Family::Stadia||bus==input::Bus::Usb)half[8]=128;else half[10]=2;
    wire.emit(half,6*ms,++sequence);check(frames.back().axes[4]==(bus==input::Bus::Bluetooth&&f==Family::Luna ? 31:128),"exact half-range conversion: trunc(65535*512/1023-32768)=31");
    const auto before=frames.size();const std::array<std::uint8_t,1> bad{1};wire.emit(bad,7*ms,++sequence);
    check(frames.size()==before&&runtime.decode_failures()==1,"malformed rejected without state publication");
    wire.end();check(runtime.disconnected(),"disconnect propagated");runtime.close();check(!wire.active,"reader stopped");
    // Wrong physical bus/vendor association must not inherit another layout.
    c.device.identity.bus=input::Bus::Other;check(!driver.matches(c),"unknown bus rejected");
    c=candidate(f,bus);c.device_class=input::SourceDeviceClass::Virtual;check(!driver.matches(c),"virtual device excluded");
    if(f==Family::Stadia){
        Wire failure;failure.reject_write=true;input::DeviceRuntime optional(failure,clock,registry);
        check(optional.open(candidate(f,bus),[](const auto&){}),"original optional output probe failure does not reject input");
        check(failure.writes==1,"failed write really attempted, not fake success");optional.close();
        check(!driver.permits_input_lifecycle_write(std::array<std::uint8_t,5>{5,1,0,0,0}),"nonzero output never authorized as initialization");
    }
}
void formal_app(Family f,input::Bus bus,bool authorize_init=true,bool disconnect_held=false) {
    Clock clock;input::protocols::SdlReportDriver driver(f);input::ProtocolRegistry registry;registry.add(driver);
    auto wire=std::make_shared<Wire>();auto sink=std::make_shared<Sink>();auto c=candidate(f,bus);
    app::InputEndpoint ep{1,wire,&clock,c,{}};
    app::ValidationRequest request;request.input_authorized=true;request.input_initialization_authorized=authorize_init;request.basic_controls=true;request.policy=app::SessionPolicy::BasicServe;
    request.user_profile=std::make_shared<config::ProfileDocument>(config::ProfileDocument::load(std::filesystem::path(MAPPER_SOURCE_DIR)/"tests/fixtures/profiles/basic-desktop-v1.json"));
    request.mode=app::ValidationMode::Desktop;request.basic_desktop_authorized=true; // Sink only, no native injection
    app::ValidationApp mapper(registry,clock);
    check(mapper.start(request,[&]{return std::vector{ep};},[&]{return sink;})==output::Status::Ok,"formal App/typed compiler/output path");
    auto b=neutral(f,bus);if(f==Family::Stadia)b[3]=0x40;else if(bus==input::Bus::Usb)b[1]=1;else b[14]=1;
    b[6]=255; // Right X at maximum for all selected source layouts.
    for(unsigned i=1;i<=101;++i){wire->emit(b,i*ms,i);check(mapper.session().synchronize()==output::Status::Ok,"continuous hold accepted");}
    check(mapper.session().stats().active_drivers==std::vector<std::string>{std::string(driver.id())},"App authoritative selected protocol");
    if(!disconnect_held){
        wire->emit(neutral(f,bus),102*ms,102);mapper.session().synchronize();
        wire->emit(neutral(f,bus),103*ms,103);mapper.session().synchronize();
    }
    wire->end();mapper.session().synchronize();
    mapper.stop_desktop_motion();check(mapper.session().shutdown()==output::Status::Ok,"formal final release");
    unsigned down=0,up=0;std::int64_t dx=0,dy=0;
    for(auto& d:sink->copy())for(auto& e:d.frame.events){
        if(e.kind==core::EventKind::Keyboard&&e.code==32){e.pressed ? ++down:++up;}
        if(e.kind==core::EventKind::MouseMotion){dx+=e.x;dy+=e.y;}
    }
    check(down==1&&up==1,"no repeated Down, complete Up through existing Core/Output");
    check(dx==10&&dy==0,"100ms held stick at existing Profile 100 counts/s integrates exactly 10, center stops");
    if(f==Family::Stadia)check(wire->writes==(authorize_init ? 1u:0u),"formal initialization authorization not bypassed");
}
}
int main(){try {
    {
        input::protocols::sdl_slice::ReportState publication;
        publication.frame.buttons.resize(1);
        input::protocols::sdl_slice::SDL_SendJoystickButton(0,&publication,1,true);
        check(publication.invalid&&!publication.frame.buttons[0],"invalid retained SDL publication fails without exception or out-of-bounds write");
    }
    for(auto bus:{input::Bus::Usb,input::Bus::Bluetooth}){parse(Family::Luna,bus);parse(Family::Stadia,bus);formal_app(Family::Luna,bus);formal_app(Family::Stadia,bus);}
    parse(Family::Stadia,input::Bus::Usb,true);
    formal_app(Family::Stadia,input::Bus::Usb,false);
    formal_app(Family::Luna,input::Bus::Usb,true,true);
    std::cout<<"SDL function slices: Luna USB/BT, Stadia 10/11-byte reports; synthetic fixtures, hardware NOT RUN\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
