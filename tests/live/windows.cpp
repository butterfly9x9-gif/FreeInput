#include "platform/windows/logical_stream.h"
#include "platform/windows/preview_frame.h"
#include "platform/windows/output/win32_desktop_api.h"
#include "platform/windows/live/desktop.h"
#include "platform/windows/live/lease.h"
#include "platform/windows/hidhide/selected_lease.h"
#include "../hidhide_fixture.h"
#include "fakes.h"
#include "platform/windows/live/device_key.h"
#include "platform/windows/live/source.h"
#include "platform/windows/live/output.h"
#include "config/json_view.h"
#include "config/orbit/physical.h"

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
void global_cursor(){
    // Register and dispose the real WinEvent listener without touching hardware.
    using enum core::behavior::Cursor;
    win::live::Input input;
    win::live::Output output;
    win::live::Services services(input,output);
    for(int i=0;i<2;++i){
        auto listener=services.watch_cursor();
        VERIFY(listener);
        // On an interactive desktop a stable global reading must become
        // available even when no game has ever taken focus. No OS input.
        CURSORINFO info{sizeof(CURSORINFO)};
        if(!GetCursorInfo(&info)||(info.flags!=0&&info.flags!=CURSOR_SHOWING))continue;
        const auto initial=info.flags;
        for(int attempt=0;attempt<100;++attempt){
            Sleep(10);
            if(!GetCursorInfo(&info)||info.flags!=initial)break;
            if(listener->latest()==(initial==0?Hidden:Visible))break;
            VERIFY(attempt!=99);
        }
    }
}
// Feed real stream delivery and the live pump without opening a HID device.
class SensorReports final:public Source {
    fi_stream::Stream stream_;
    win::live::ReportReader reader_;
    Host& host_;
    int sequence_{};
public:
    bool missing{};
    int fresh{};
    bool ordered{};
    explicit SensorReports(Host& host):host_(host){stream_.preview=false;}
    Attach connect(const Device&,bool)override{return Attach::Connected;}
    void arm(bool samples)override{ordered=samples;reader_.arm(stream_,samples);}
    void disarm()noexcept override{fi_stream::arm(&stream_,0);}
    bool lost()const noexcept override{return false;}
    void disconnect()noexcept override{}
    Read read(unsigned wait,Frame& frame)override{
        if(missing)return Read::Lost;
        fi_stream::Frame report;
        report.buttons={bool(host_.key)};
        report.sequence=++sequence_;
        report.timestamp_ns=host_.t;
        mapper::input::SensorSample sample;
        sample.timestamp_ns=host_.t;
        sample.timing=mapper::input::SensorTiming::DeviceClockAnchored;
        sample.measurement_time=mapper::input::SensorMeasurementTime{host_.t,7};
        sample.gyro={1,2,3};
        report.sensor_samples.push_back(sample);
        stream_.enqueue(report);
        VERIFY(reader_.read(stream_,wait,frame)==Read::Sample);
        fresh+=frame.data.motion;
        return Read::Sample;
    }
};

void sensor_only_layer(){
    auto plan=[](std::string trigger){
        auto doc=std::string(R"({"names":["jump"],"actionIds":["jump"],"profile":0,"profiles":[{
            "controller":{"kind":"DSE","ports":["A","B","陀螺仪"],"gyro":true},
            "bindings":{"0":{"in":["A"],"out":["键盘 / Q"]}},
            "behaviorLayers":[{"id":"scope","name":"sensor","conditions":[{"port":")")+trigger+
            R"(","event":"hold"}],"rows":{"jump":{"in":["A"],"out":["键盘 / E"]}}}]}]})";
        return core::execution::lower(mapper::config::orbit::inspect(doc).compilation.graph);
    };
    Host h;
    SensorReports reports(h);
    Pump pump(plan("陀螺仪"),h.device,h,reports,h,h);
    pump.start(allowed);
    for(int key:{0,1,0}){h.t+=10*ms;h.key=key;pump.poll(h.cancel,h.paused);}
    VERIFY(reports.fresh==3);
    VERIFY(h.desktop_log.size()==2&&h.desktop_log[0].down&&!h.desktop_log[1].down);
    VERIFY(h.desktop_log[0].code==8&&h.desktop_log[1].code==8);
    for(auto trigger:{"B","陀螺仪"}){
        h.paused=true;pump.poll(h.cancel,h.paused);
        VERIFY(pump.retune(plan(trigger)));
        h.paused=false;h.t+=10*ms;pump.poll(h.cancel,h.paused);
        VERIFY(reports.ordered==(std::string_view(trigger)!="B"));
    }
    reports.missing=true;
    pump.poll(h.cancel,h.paused);
    VERIFY(pump.status().state==State::Waiting);
    reports.missing=false;
    h.t=pump.status().retry_at;
    pump.poll(h.cancel,h.paused);
    VERIFY(reports.ordered&&pump.status().stats.generation==2);
    h.key=1;h.t+=10*ms;pump.poll(h.cancel,h.paused);
    VERIFY(h.desktop_log.back().code==8&&h.desktop_log.back().down);
    VERIFY(pump.stop());
}

int main(int argc,char** argv){
    if(argc==2&&std::string_view(argv[1])=="--read-sensors")return read_sensors();
    {
        fi_stream::Frame f;
        f.capabilities.gyro=true;
        f.gyro[1]=float(6*core::geometry::rad);
        f.axes={0,0,0,0,-1,0}; // both display as 50%, only one reaches half
        auto serialized=fi_stream::preview_json(f,{},true,false,
            {Calibration::Ready,core::behavior::Triple{0,1,0},301});
        auto obj=mapper::config::json::parse(serialized);
        auto v=mapper::config::json::View(obj);
        VERIFY(v["gyroActive"].flag()&&v["triggerActive"].at(0).integer()==0&&v["triggerActive"].at(1).integer()==1);
        VERIFY(v["gyroBiasDps"].at(1).num()==1&&v["calibrationSamples"].integer()==301);
        VERIFY(std::abs(v["angular"].at(1).num()-6*core::geometry::rad)<1e-6);
    }
    sensor_only_layer();
    selection_scope();
    global_cursor();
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
    // Inspect the actual INPUT records without sending keys to the desktop.
    // Without E0, the dedicated arrows and navigation block hit the number pad.
    struct PhysicalKey { unsigned short usage, scan; bool extended; };
    constexpr PhysicalKey physical[]{
        {80,0x4b,true},{79,0x4d,true},{81,0x50,true},{82,0x48,true},
        {73,0x52,true},{74,0x47,true},{75,0x49,true},{76,0x53,true},
        {77,0x4f,true},{78,0x51,true},{70,0x37,true},{101,0x5d,true},
        {224,0x1d,false},{228,0x1d,true},{226,0x38,false},{230,0x38,true},
        {225,0x2a,false},{229,0x36,false},{227,0x5b,true},{231,0x5c,true},
        {40,0x1c,false},{56,0x35,false},{33,0x05,false}
    };
    for(auto [usage,scan,extended]:physical)for(bool down:{true,false}){
        auto k=send({K::Key,usage,down}).ki;
        VERIFY(!k.wVk&&k.wScan==scan);
        VERIFY(k.dwFlags==DWORD(KEYEVENTF_SCANCODE|(extended?KEYEVENTF_EXTENDEDKEY:0)|(down?0:KEYEVENTF_KEYUP)));
    }
    for(bool down:{true,false}){
        VERIFY(api->send({mapper::core::EventKind::Keyboard,VK_NUMPAD4,down,0,0,true})==mapper::output::Status::Ok);
        auto k=calls.back().ki;
        VERIFY(k.wScan==0x4b&&!(k.dwFlags&KEYEVENTF_EXTENDEDKEY));
    }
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
