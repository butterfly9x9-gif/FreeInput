#include "platform/windows/logical_stream.h"
#include "platform/windows/output/win32_desktop_api.h"
#include "platform/windows/live/desktop.h"
#include "platform/windows/live/lease.h"
#include "platform/windows/hidhide/selected_lease.h"
#include "../hidhide_fixture.h"
#include "fakes.h"
#include "platform/windows/live/device_key.h"
#include "platform/windows/live/source.h"
#include "config/json_view.h"

using namespace test;
namespace win=mapper::platform::windows;
// A fake CLI/resolver must never reach an installed driver.
void selection_scope(){
    using namespace windows_host::hidhide;
    HidHideHost host({},[](const auto&)->CommandResult{throw std::logic_error("unexpected command");},
        [](const auto& path)->std::optional<GamingDevice>{
            return GamingDevice{path,path.ends_with(L"left")?L"HID\\A":L"HID\\B",L"USB\\PAD"};
        });
    mapper::app::InputEndpoint left,right;
    left.candidate.device.locator.opaque=R"(\\?\hid#left)";
    right.candidate.device.locator.opaque=R"(\\?\hid#right)";
    left.candidate.source_kind=right.candidate.source_kind=mapper::input::InputSourceKind::RawReport;
    HidHideStatus status{};
    status.hidden_device_instances={L"hid\\a"};
    auto one=resolve_selection(host,status,{left});
    VERIFY(one&&one->all_listed&&one->permits(status,one->instances));
    auto other=resolve_selection(host,status,{right});
    VERIFY(other&&!other->all_listed&&!other->permits(status,other->instances));
    auto pair=resolve_selection(host,status,{left,right});
    VERIFY(pair&&pair->interfaces.size()==2&&!pair->all_listed&&pair->permits(status,pair->instances));
    status.hidden_device_instances.push_back(L"HID\\THIRD");
    VERIFY(!pair->permits(status,pair->instances));
    status.cloak_enabled=true;
    VERIFY(pair->permits(status,pair->instances));
    status.inverse_app_list_enabled=true;
    VERIFY(!resolve_selection(host,status,{left}));
    status.inverse_app_list_enabled=false;
    right.candidate.device_class=mapper::input::SourceDeviceClass::Virtual;
    VERIFY(!resolve_selection(host,status,{left,right}));
    VERIFY(!resolve_selection(host,status,{}));
}
void visibility_session(){
    using namespace windows_host::hidhide;
    HidHideFixture cli;
    auto id=std::to_wstring(GetCurrentProcessId());
    const auto journal=std::filesystem::current_path()/"lease-test"/(L"visibility-"+id+L".txt");
    HidHideHost host({},[&](const auto& args){return cli.run(args);},
        [](const auto& path)->std::optional<GamingDevice>{
            return GamingDevice{path,L"HID\\A",L"USB\\PAD"};
        });
    mapper::app::HidHideLease lease(std::move(host),journal,L"Local\\FreeInputTestVisibility"+id);
    mapper::app::InputEndpoint pad;
    pad.candidate.source_kind=mapper::input::InputSourceKind::RawReport;
    pad.candidate.device.locator.opaque=R"(\\?\hid#left)";
    auto rejected=[&]{
        try{lease.start_selected({pad});VERIFY(false);}catch(const std::runtime_error&){}
    };
    rejected(); // Dormant unrelated entries must not be activated.
    VERIFY(cli.writes==0&&!std::filesystem::exists(journal));
    cli.hidden.clear();
    lease.start_selected({pad});
    VERIFY(std::filesystem::exists(journal)&&cli.cloak&&cli.app==HidHideHost::current_mapper_executable_path().wstring());
    VERIFY(cli.hidden==std::vector<std::wstring>{L"HID\\A"});
    cli.fail_release=true;
    VERIFY(!lease.restore()&&std::filesystem::exists(journal));
    cli.fail_release=false;
    VERIFY(lease.restore()&&cli.app.empty()&&cli.hidden.empty()&&!cli.cloak&&!std::filesystem::exists(journal));
    cli.fail_cloak=true;
    rejected();
    VERIFY(cli.cloak&&lease.restore()&&!cli.cloak&&cli.hidden.empty()&&cli.app.empty());
    cli.fail_cloak=false;
    cli.hidden={L"HID\\A"};
    cli.app=HidHideHost::current_mapper_executable_path().wstring();
    lease.start_selected({pad});
    VERIFY(cli.cloak&&lease.restore()&&!cli.cloak&&cli.hidden.size()==1&&!cli.app.empty());
    VERIFY(!std::filesystem::exists(journal));
}
// Explicit read-only hardware check. No output writer, device visibility,
// feedback, profile writes or virtual device setup are involved.
int read_sensors(){
    fi_stream::Discovery scan;
    const auto entries=win::live::enumerate(scan);
    if(entries.size()!=1||!entries.front().identity.caps.gyro||!entries.front().identity.caps.accel)return 2;
    win::live::Input source;
    if(source.connect(entries.front().device,false)!=Attach::Connected)return 3;
    SensorSession session;
    SensorStatus status;
    session.reset(status,true,true);
    try{
        if(!session.verify(status,source,source)||status.gravity!=Gravity::Verified)return 4;
        std::cout<<"Gravity verified from ordered samples\n";
        source.arm(true);
        session.begin(status,source.now());
        while(status.calibration==Calibration::Collecting){
            Frame f;
            auto read=source.read(16,f);
            if(read!=Read::Sample&&read!=Read::Idle)return 5;
            session.collect(status,read==Read::Sample?&f.data:nullptr,source.now());
        }
        source.disarm();
        source.disconnect();
        std::cout<<"Calibrated "<<status.samples<<" fresh samples, in memory only\n";
        return status.has_bias?0:6;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 7;}
}
int main(int argc,char** argv){
    if(argc==2&&std::string_view(argv[1])=="--read-sensors")return read_sensors();
    selection_scope();
    visibility_session();
    VERIFY(win::live::device_key("abc")=="pad-BA7816BF8F01CFEA414140DE5DAE2223");
    VERIFY(win::live::device_key("616263")!=win::live::device_key("abc"));
    fi_stream::Identity mock{"raw-id","ps5-wired-dualsense-edge",false,0x54c,0xdf2,1,{}};
    mock.caps.button_count=17; mock.caps.axis_count=6; mock.caps.touch_contacts=2; mock.caps.gyro=true;
    auto dse=win::live::describe_source({},mock);
    auto json=win::live::describe_sources({dse});
    VERIFY(json.find("raw-id")==std::string::npos);
    auto data=mapper::config::json::parse(json);
    auto info=mapper::config::json::View(data).at(0);
    VERIFY(info["kind"].str()=="DSE"&&info["order"].at(15).str()=="BackL"&&info["gyro"].flag());
    auto stable=win::live::select_source({dse},info["key"].str());
    auto older=win::live::select_source({dse},mock.key);
    VERIFY(stable.layout.key==stable.device.key&&older.layout.key==mock.key&&older.device==stable.device);
    bool rejected=false;
    try{win::live::select_source({dse,dse},stable.device.key);}catch(const std::invalid_argument&){rejected=true;}
    VERIFY(rejected);
    fi_stream::Stream stream;stream.preview=false;
    fi_stream::Frame frame;frame.buttons={true};
    mapper::app::BehaviorDelivery::Step step;
    bool ordered=false;
    fi_stream::arm(&stream,1);
    stream.enqueue(frame);
    fi_stream::arm(&stream,0);fi_stream::arm(&stream,1);
    VERIFY(fi_stream::read_frame(&stream,0,frame,step,ordered)==0);
    for(int i=0;i<513;++i)stream.enqueue(frame);
    VERIFY(stream.overflow&&stream.pending.empty());
    VERIFY(fi_stream::read_frame(&stream,0,frame,step,ordered)==-1);
    fi_stream::arm(&stream,2);
    stream.terminal=true;
    VERIFY(fi_stream::read_frame(&stream,0,frame,step,ordered)==-1);
    fi_stream::Stream editor;
    frame.touch={{true,.1f,.5f}};
    for(int i=0;i<3;++i){
        frame.sequence=i+1;
        frame.timestamp_ns=(i+1)*10'000'000;
        frame.touch[0].x=i==1?.9f:.1f;
        frame.axes={i==1?16000:0};
        editor.enqueue(frame);
    }
    for(int i=0;i<3;++i){
        VERIFY(fi_stream::read_frame(&editor,-1,frame,step,ordered)==1&&ordered);
        VERIFY(frame.sequence==i+1&&frame.touch[0].x==(i==1?.9f:.1f)&&frame.axes[0]==(i==1?16000:0));
    }
    for(unsigned i=0;i<3;++i){
        mapper::input::SensorSample sample;
        sample.timestamp_ns=frame.timestamp_ns+i*2'000'000;
        sample.timing=mapper::input::SensorTiming::DeviceClockAnchored;
        sample.measurement_time=mapper::input::SensorMeasurementTime{10'000'000+i*2'000'000,7};
        sample.gyro={1,2,3};
        frame.sensor_samples.push_back(sample);
    }
    editor.enqueue(frame);
    frame.sensor_samples.clear();
    frame.timestamp_ns+=10'000'000;
    ++frame.sequence;
    editor.enqueue(frame);
    for(int i=0;i<4;++i){
        VERIFY(fi_stream::read_frame(&editor,-1,frame,step,ordered)==1);
        VERIFY(step.fresh==(i<3)&&step.segment==7&&step.measurement==10'000'000+std::min(i,2)*2'000'000);
    }
    for(int i=0;i<513;++i)editor.enqueue(frame);
    VERIFY(fi_stream::read_frame(&editor,-1,frame,step,ordered)==-2);
    VERIFY(fi_stream::read_frame(&editor,-1,frame,step,ordered)==1&&step.segment==0);
    std::vector<INPUT> calls;
    bool accept=true;
    auto api=win::output::make_win32_desktop_api([&](UINT n,LPINPUT p,int){
        VERIFY(n==1);calls.push_back(*p);return UINT(accept);
    });
    auto send=[&](out::DesktopEvent e){win::live::submit(*api,e);return calls.back();};
    auto key=send({K::Key,228,true});
    VERIFY(!key.ki.wVk&&key.ki.wScan==0x1d&&key.ki.dwFlags==(KEYEVENTF_SCANCODE|KEYEVENTF_EXTENDEDKEY));
    VERIFY(send({K::Key,228,false}).ki.dwFlags&KEYEVENTF_KEYUP);
    VERIFY(send({K::Key,72,true}).ki.wVk==VK_PAUSE);
    VERIFY(send({K::Mouse,5,false}).mi.mouseData==XBUTTON2);
    VERIFY(send({K::Wheel,0,false,0,0,-2}).mi.mouseData==DWORD(-240));
    VERIFY(send({K::Move,0,true,-24,42}).mi.dx==-24);
    accept=false;
    try{send({K::Mouse,1,true});VERIFY(false);}catch(const std::runtime_error&){}
    const auto dir=std::filesystem::current_path()/"lease-test";
    win::live::OutputLease a,b;
    a.acquire(dir);
    auto path=dir/"freeinput"/"leases"/"game-output.lock";
    VERIFY(std::filesystem::exists(path));
    try{b.acquire(dir);VERIFY(false);}catch(const std::runtime_error&){}
    a.release();b.acquire(dir);b.release();
}
