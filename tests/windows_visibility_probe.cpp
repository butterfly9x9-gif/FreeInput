#include "platform/windows/output/pc_session.h"
#include "platform/windows/output/hidmaestro_official/official_session.h"
#define NOMINMAX
#include <windows.h>
#include <Xinput.h>
#include <fstream>
#include <thread>
#include <iostream>
using namespace mapper;
namespace desktop=platform::windows::output;
namespace official=desktop::official;
std::uint64_t ticks(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
LRESULT CALLBACK capture_window(HWND w,UINT msg,WPARAM a,LPARAM b){
 if(msg==WM_XBUTTONDOWN||msg==WM_XBUTTONUP||msg==WM_APPCOMMAND)return TRUE;
 if(msg==WM_KEYDOWN||msg==WM_KEYUP)return 0;
 return DefWindowProcW(w,msg,a,b);
}
int main(int argc,char** argv){
 if((argc!=4&&argc!=5)||std::string(argv[1])!="--authorize-real-output"){std::cerr<<"Requires --authorize-real-output BRIDGE CSV; creates virtual Xbox and sends F24/X2 only into owned test window.\n";return 2;}
 const bool virtual_only=argc==5&&std::string(argv[4])=="--virtual-only";
 WNDCLASSW wc{};wc.lpfnWndProc=capture_window;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"MapperVisibilityCapture";RegisterClassW(&wc);
 auto window=virtual_only?nullptr:CreateWindowExW(WS_EX_TOPMOST,wc.lpszClassName,L"Mapper bounded output verification",WS_OVERLAPPEDWINDOW|WS_VISIBLE,200,200,700,400,nullptr,nullptr,wc.hInstance,nullptr);
 // Explicitly show the owned interactive capture even when the UAC helper was
 // launched hidden; its startup show flag otherwise overrides WS_VISIBLE.
 if(window){ShowWindow(window,SW_SHOW);UpdateWindow(window);}
 POINT old{};GetCursorPos(&old);if(window){SetForegroundWindow(window);POINT center{50,50};ClientToScreen(window,&center);SetCursorPos(center.x,center.y);}
 std::ofstream csv(argv[3]);csv<<"backend,minimum_ms,trial,observed_down_ns,observed_up_ns,hold_ns,max_poll_gap_ns,samples\n";
 std::ofstream phases(std::string(argv[3])+".phases.csv");phases<<"backend,minimum_ms,trial,hz,phase,observed\n";
 std::ofstream leases(std::string(argv[3])+".leases.csv");leases<<"backend,minimum_ms,event,action,owner,target,time_ns,deadline_ns\n";
 int result=0;
 try{
 auto bridge=std::make_shared<official::Bridge>(argv[2]);
 for(unsigned backend=0;backend<(virtual_only?1U:3U);++backend)for(unsigned duration:{1U,4U,8U,12U,16U,20U,24U,32U,40U,100U}){
  if(window&&GetForegroundWindow()!=window)throw std::runtime_error("test window lost foreground; no desktop injection");
  core::DigitalDeliveryTarget target;std::shared_ptr<output::SessionAdapter> sink;
  if(!backend){target.kind=core::DigitalDeliveryTarget::Kind::Button;target.hid=core::HidOutputSelector{};target.hid->field.usage_page=9;target.hid->field.usage=1;target.hid->field.collection_path={{1,5,0}};
   sink=std::make_shared<official::Session>(bridge,"xbox-one-original","",0,true,std::vector<core::HidOutputValue>{{*target.hid,core::HidOutputKind::Button,0}});
  }else {target.kind=backend==1?core::DigitalDeliveryTarget::Kind::Keyboard:core::DigitalDeliveryTarget::Kind::MouseButton;target.channel=backend==1?VK_F24:5;sink=std::make_shared<desktop::DesktopSession>(desktop::make_win32_desktop_api(),true);}
  const auto families=backend?desktop::desktop_families:output::family(output::Family::HidFields);
  if(!backend)for(DWORD slot=0;slot<4;++slot){XINPUT_STATE state{};if(XInputGetState(slot,&state)==ERROR_SUCCESS)throw std::runtime_error("preexisting XInput device; refusing ambiguous consumer identity");}
  output::OutputRuntime runtime(32,output::WorkerMode::Threaded,{},duration*1'000'000ULL);
  if(runtime.start({{{1,families,sink}}})!=output::Status::Ok)throw std::runtime_error(runtime.startup_diagnostic());
  core::UnifiedOutputFrame frame;frame.valid=true;frame.digital_ownership_valid=true;if(!backend)frame.hid_fields={{*target.hid,core::HidOutputKind::Button,0}};
  frame.digital_owners={{1,0,target,false}};runtime.enqueue(frame);runtime.flush(std::chrono::seconds(2));
  for(unsigned trial=1;trial<=8;++trial){
   POINT cursor{};GetCursorPos(&cursor);RECT rect{};GetWindowRect(window,&rect);
   if(window&&(GetForegroundWindow()!=window||!PtInRect(&rect,cursor)||GetAncestor(WindowFromPoint(cursor),GA_ROOT)!=window)){csv<<"FOCUS,"<<reinterpret_cast<std::uintptr_t>(window)<<','<<reinterpret_cast<std::uintptr_t>(GetForegroundWindow())<<','<<reinterpret_cast<std::uintptr_t>(WindowFromPoint(cursor))<<','<<cursor.x<<','<<cursor.y<<'\n';throw std::runtime_error("owned desktop capture lost; stop injection");}
   DWORD selected_slot=0;if(!backend){unsigned connected=0;for(DWORD slot=0;slot<4;++slot){XINPUT_STATE state{};if(XInputGetState(slot,&state)==ERROR_SUCCESS){selected_slot=slot;++connected;}}if(connected!=1)throw std::runtime_error("ambiguous or missing created XInput consumer");}
   frame.digital_owners[0].action=trial;runtime.enqueue(frame);
   std::uint64_t down=0,up=0;const auto start=ticks();bool cleared=false;
   std::uint64_t previous=start,max_gap=0,sample_count=0;
   constexpr unsigned rates[]={20,30,60,120,240,500,1000};bool seen[7][16]{};std::uint64_t next[7][16]{};
   for(unsigned f=0;f<7;++f)for(unsigned p=0;p<16;++p)next[f][p]=start+(1'000'000'000ULL*p)/(rates[f]*16);
   const auto read=[&]{bool held=false;if(!backend){XINPUT_STATE state{};if(XInputGetState(selected_slot,&state)==ERROR_SUCCESS)held=(state.Gamepad.wButtons&XINPUT_GAMEPAD_A)!=0;}else held=(GetAsyncKeyState(backend==1?VK_F24:VK_XBUTTON2)&0x8000)!=0;return held;};
   while(ticks()-start<(2ULL*duration+80ULL)*1'000'000){
    MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
    const bool held=read();
    const auto now=ticks();max_gap=std::max(max_gap,now-previous);previous=now;++sample_count;
    if(held&&!down)down=now;if(!held&&down&&!up)up=now;
    // All phase observers consume this independently-read OS state at this
    // instant; do not issue 80 serial queries with one stale scheduling time.
    for(unsigned f=0;f<7;++f)for(unsigned p=0;p<16;++p)if(now>=next[f][p]){seen[f][p]|=held;const auto period=1'000'000'000ULL/rates[f];next[f][p]+=((now-next[f][p])/period+1)*period;}
    if(!cleared&&now-start>1'000'000){frame.digital_owners[0].action=0;runtime.enqueue(frame);cleared=true;}
    std::this_thread::yield();
   }
   csv<<backend<<','<<duration<<','<<trial<<','<<down<<','<<up<<','<<(up&&down?up-down:0)<<','<<max_gap<<','<<sample_count<<'\n';csv.flush();
   for(unsigned f=0;f<7;++f)for(unsigned p=0;p<16;++p)phases<<backend<<','<<duration<<','<<trial<<','<<rates[f]<<','<<p<<','<<seen[f][p]<<'\n';phases.flush();
   if(!down||!up)result=1;
  }
  if(duration==40||duration==100){
   // Three independent owners on the real backend. The two overlapping short
   // actions expire separately while a physical owner keeps the target held.
   frame.digital_owners={{11,900,target,false},{12,0,target,false},{13,0,target,false}};
   runtime.enqueue(frame);runtime.flush(std::chrono::seconds(2));
   const auto start=ticks();unsigned step=0;bool observed_held=false,observed_release=false,observed_queued=false,released_boundary=false;DWORD slot=0;
   if(!backend)for(DWORD i=0;i<4;++i){XINPUT_STATE state{};if(XInputGetState(i,&state)==ERROR_SUCCESS)slot=i;}
   bool last_state=false;
   while(ticks()-start<1'000'000'000){
    MSG message;while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
    const auto elapsed=ticks()-start;
    if(step==0&&elapsed>=5'000'000){frame.digital_owners[1].action=901;runtime.enqueue(frame);++step;}
    if(step==1&&elapsed>=10'000'000){frame.digital_owners[2].physical_down=true;runtime.enqueue(frame);++step;}
    if(step==2&&elapsed>=15'000'000){frame.digital_owners[0].action=frame.digital_owners[1].action=0;runtime.enqueue(frame);++step;}
    if(step==3&&elapsed>=80'000'000){frame.digital_owners[2].physical_down=false;runtime.enqueue(frame);++step;}
    bool held=false;if(!backend){XINPUT_STATE state{};held=XInputGetState(slot,&state)==ERROR_SUCCESS&&(state.Gamepad.wButtons&XINPUT_GAMEPAD_A);}else held=(GetAsyncKeyState(backend==1?VK_F24:VK_XBUTTON2)&0x8000)!=0;
    if(elapsed>=20'000'000&&elapsed<75'000'000&&held)observed_held=true;
    if(held!=last_state){leases<<"owner_observation,"<<backend<<','<<duration<<','<<elapsed<<','<<held<<'\n';last_state=held;}
    if(step==4&&observed_held&&!held)released_boundary=true;
    if(released_boundary&&held)observed_queued=true;
    if(observed_queued&&!held){observed_release=true;break;}
    std::this_thread::yield();
   }
   leases.flush();
   if(!observed_held||!observed_queued||!observed_release)throw std::runtime_error("real three-owner union/release observation failed");
  }
  if(runtime.finish({.valid=true})!=output::Status::Ok)throw std::runtime_error("output finish failed");
  for(const auto& row:runtime.stats().lease_trace){const auto& e=row.event;leases<<backend<<','<<duration<<','<<unsigned(e.kind)<<','<<e.action<<','<<e.owner<<','<<e.target<<','<<e.time<<','<<e.deadline<<'\n';}leases.flush();
 }
 }catch(const std::exception& e){csv<<"ERROR,"<<e.what()<<'\n';result=3;}
 if(window){DestroyWindow(window);SetCursorPos(old.x,old.y);}return result;
}
