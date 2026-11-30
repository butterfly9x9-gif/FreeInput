#include "basic_app_fixtures.h"
#include "config/profile_document.h"
#include "platform/windows/output/pc_session.h"
#include "platform/windows/output/hidmaestro_official/official_session.h"
#include <windows.h>
#include <Xinput.h>
#include <fstream>
#include <iostream>
#include <atomic>
using namespace mapper;
namespace fixture=app::test;
namespace desktop=platform::windows::output;
namespace official=desktop::official;
constexpr std::uint64_t ms=1'000'000;
std::uint64_t now_ns(){return app::observation_now();}
LRESULT CALLBACK capture(HWND w,UINT m,WPARAM a,LPARAM b){
 if(m==WM_XBUTTONDOWN||m==WM_XBUTTONUP||m==WM_APPCOMMAND)return TRUE;
 if(m==WM_KEYDOWN||m==WM_KEYUP)return 0;
 return DefWindowProcW(w,m,a,b);
}
struct Recorded final:output::SessionAdapter {
 struct Row{std::uint64_t begin,end;bool a,b;output::Status status;};
 std::shared_ptr<output::SessionAdapter> inner;unsigned family;std::atomic<bool> a{},b{};std::vector<Row> rows;std::mutex mutex;
 std::vector<Row> copy(){std::lock_guard lock(mutex);return rows;}
 Recorded(std::shared_ptr<output::SessionAdapter> s,unsigned f):inner(std::move(s)),family(f){rows.reserve(4096);}
 output::Status open()override{return inner->open();}
 output::Capabilities capabilities()const override{return inner->capabilities();}
 output::Status submit_delivery(const output::Delivery& d)override {
  bool next_a=a,next_b=b;
  if(!family)for(const auto& v:d.frame.hid_fields){if(v.target.field.usage_page==9&&v.kind==core::HidOutputKind::Button){if(v.target.field.usage==1)next_a=v.value!=0;if(v.target.field.usage==2)next_b=v.value!=0;}}
  else for(const auto& e:d.frame.events){if(e.code==(family==1?VK_F24:5))next_a=e.pressed;if(e.code==(family==1?VK_F23:4))next_b=e.pressed;}
  const auto start=now_ns();const auto status=inner->submit_delivery(d);const auto end=now_ns();
  {std::lock_guard lock(mutex);if(rows.size()<4096 && (next_a!=a||next_b!=b||status!=output::Status::Ok))rows.push_back({start,end,next_a,next_b,status});}
  if(status==output::Status::Ok){a=next_a;b=next_b;}return status;
 }
 output::Status drain(std::chrono::milliseconds t)override{return inner->drain(t);}
 void cancel()noexcept override{inner->cancel();}void close()noexcept override{inner->close();}
 output::Status inspect_targets(const std::vector<core::HidOutputValue>& f)const override{return inner->inspect_targets(f);}
};
void check(bool b,const char* message){if(!b)throw std::runtime_error(message);}
int main(int argc,char** argv){
 if(argc!=5||std::string(argv[1])!="--authorize-real-output")return 2;
 std::ofstream log(argv[4]);log<<"controlled_DSE_reports=1 real_physical_capture=0 production_parser_app_core_worker_backend=1\n";
 WNDCLASSW wc{};wc.lpfnWndProc=capture;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"MapperProfileOutputCapture";RegisterClassW(&wc);
 HWND window=CreateWindowExW(WS_EX_TOPMOST,wc.lpszClassName,L"Mapper automatic output verification",WS_OVERLAPPEDWINDOW|WS_VISIBLE,250,250,600,300,nullptr,nullptr,wc.hInstance,nullptr);
 ShowWindow(window,SW_SHOW);UpdateWindow(window);SetForegroundWindow(window);POINT old{},inside{60,60};GetCursorPos(&old);ClientToScreen(window,&inside);SetCursorPos(inside.x,inside.y);
 const auto pump=[&](unsigned duration){const auto end=now_ns()+duration*ms;while(now_ns()<end){MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}std::this_thread::yield();}};
 int result=0;
 try{
 auto doc=config::ProfileDocument::load(argv[3]);check(doc.plan().configuration().bindings.size()==2,"expected original two-binding Profile");
 auto bridge=std::make_shared<official::Bridge>(argv[2]);
 for(unsigned family=0;family<3;++family)for(unsigned independent=0;independent<2;++independent){
  check(GetForegroundWindow()==window,"owned capture lost foreground");
  auto profile=doc.plan().configuration();
  check(profile.bindings[0].source.hid && profile.bindings[0].source.hid->usage==2,"replay raw bit requires original usage 2");
  for(unsigned i=0;i<2;++i){auto& b=profile.bindings[i];check(b.id==i+1&&b.button_behavior.has_value(),"original binding identity");
   check(b.button_behavior->timing.hold_ns==200*ms,"original 200ms contract");
   if(independent)b.button_behavior->timing.arbitration=core::button_behavior::Arbitration::Independent;
   if(family)b.target={family==1?core::TargetKind::Keyboard:core::TargetKind::MouseButton,std::size_t(family==1?(i?VK_F23:VK_F24):(i?4:5))};
  }
  auto plan=core::compile_profile(profile);std::vector<core::HidOutputValue> fields;
  if(!family)for(const auto& b:profile.bindings)fields.push_back({*b.target.hid,core::HidOutputKind::Button,0});
  std::shared_ptr<output::SessionAdapter> backend;
  if(!family){for(DWORD i=0;i<4;++i){XINPUT_STATE s{};check(XInputGetState(i,&s)!=ERROR_SUCCESS,"preexisting XInput device; ambiguous identity");}
   backend=std::make_shared<official::Session>(bridge,"xbox-one-original","",0,true,fields);
  }else backend=std::make_shared<desktop::DesktopSession>(desktop::make_win32_desktop_api(),true);
  auto recorded=std::make_shared<Recorded>(backend,family);fixture::Clock clock;auto transport=std::make_shared<fixture::Transport>();
  input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
  app::InputEndpoint endpoint;endpoint.instance=26;endpoint.transport=transport;endpoint.services=&clock;
  endpoint.candidate.device.identity={0x054c,0x0df2,0x0100,1,5,0,input::Bus::Usb};
  endpoint.candidate.device.locator.opaque="controlled-original-session-report-replay";
  endpoint.candidate.physical_id="container-3ea36ecc-48fc-11f0-8e25f020ff80b447";
  app::Orchestrator session(registry,clock);session.require_standard_hid();
  check(session.start_compiled(plan,{{{1,family?desktop::desktop_families:output::family(output::Family::HidFields),recorded}}},{endpoint})==output::Status::Ok,"production App start");
  DWORD slot=0;if(!family){unsigned count=0;for(DWORD i=0;i<4;++i){XINPUT_STATE s{};if(XInputGetState(i,&s)==ERROR_SUCCESS){slot=i;++count;}}check(count==1,"created virtual target identity");}
  struct Observed{std::uint64_t time;unsigned state;};std::vector<Observed> observed;observed.reserve(4096);std::atomic<bool> stop{};
  std::jthread reader([&]{unsigned previous=99;while(!stop.load()){unsigned state=0;if(!family){XINPUT_STATE s{};if(XInputGetState(slot,&s)==ERROR_SUCCESS)state=((s.Gamepad.wButtons&XINPUT_GAMEPAD_A)?1:0)|((s.Gamepad.wButtons&XINPUT_GAMEPAD_B)?2:0);}else state=((GetAsyncKeyState(family==1?VK_F24:VK_XBUTTON2)&0x8000)?1:0)|((GetAsyncKeyState(family==1?VK_F23:VK_XBUTTON1)&0x8000)?2:0);if(state!=previous&&observed.size()<4096){observed.push_back({now_ns(),state});previous=state;}std::this_thread::yield();}});
  // RAII joins the reader before captured buffers are destroyed on any failure.
  struct StopReader{std::atomic<bool>& stop;std::jthread& reader;~StopReader(){stop=true;if(reader.joinable())reader.join();}} guard{stop,reader};
  std::uint64_t seq=0,t=ms;
  const auto emit=[&](bool down,std::uint64_t time){std::array<std::uint8_t,64> raw{};raw[0]=1;raw[1]=raw[2]=raw[3]=raw[4]=128;raw[8]=down?0x48:0x08;raw[33]=raw[37]=0x80;const auto tick=static_cast<std::uint32_t>(time/1000*3);for(unsigned i=0;i<4;++i)raw[28+i]=std::uint8_t(tick>>(i*8));clock.fire(time);transport->emit(raw,time,++seq);check(session.synchronize()==output::Status::Ok,"production report delivery");};
  emit(false,t);pump(10);
  for(unsigned duration:{100U,150U,199U,200U,250U,300U}){
   POINT p{};GetCursorPos(&p);check(GetForegroundWindow()==window&&GetAncestor(WindowFromPoint(p),GA_ROOT)==window,"owned capture moved; stop desktop injection");
   const auto row_begin=recorded->copy().size();t+=1000*ms;const auto begin=now_ns();emit(true,t);
   if(independent)check(recorded->a,"independent press not immediate");
   else check(!recorded->a&&!recorded->b,"exclusive emitted early press");
   if(duration>=200){pump(200);clock.fire(t+200*ms);check(session.synchronize()==output::Status::Ok,"hold deadline");check(recorded->b,"hold missing at threshold");pump(duration-200);}else pump(duration);
   emit(false,t+duration*ms);
   if(independent)check(!recorded->a&&!recorded->b,"physical release incorrectly extended");
   else if(duration<200)check(recorded->a&&!recorded->b,"short action missing");
   else check(!recorded->a&&!recorded->b,"hold release or duplicate short action");
   pump(100);check(session.synchronize()==output::Status::Ok,"expiry synchronization");
   check(!recorded->a&&!recorded->b,"output stuck after expiry");
   log<<"case family="<<family<<" independent="<<independent<<" hold_ms="<<duration<<" begin_ns="<<begin<<" end_ns="<<now_ns()<<" PASS\n";
   const auto rows=recorded->copy();for(std::size_t i=row_begin;i<rows.size();++i){auto r=rows[i];log<<"submit begin="<<r.begin<<" end="<<r.end<<" a="<<r.a<<" b="<<r.b<<" status="<<unsigned(r.status)<<'\n';}log.flush();
  }
  check(session.shutdown()==output::Status::Ok,"production App shutdown");pump(10);stop=true;reader.join();
  for(const auto& r:observed)log<<"consumer family="<<family<<" independent="<<independent<<" time="<<r.time<<" state="<<r.state<<'\n';
  for(const auto& row:session.output_stats().lease_trace){const auto& e=row.event;log<<"lease event="<<unsigned(e.kind)<<" action="<<e.action<<" owner="<<e.owner<<" time="<<e.time<<" deadline="<<e.deadline<<'\n';}
  check(session.stats().final_release_delivered,"final release missing");
 }
 log<<"PROFILE_APP_REAL_BACKENDS_PASS\n";
 }catch(const std::exception& e){log<<"ERROR "<<e.what()<<'\n';result=1;}
 DestroyWindow(window);SetCursorPos(old.x,old.y);return result;
}
