#include "basic_app_fixtures.h"
#include "config/profile_document.h"
#include "platform/windows/output/hidmaestro_official/official_session.h"
#include <windows.h>
#include <Xinput.h>
#include <fstream>
#include <filesystem>
#include <iostream>
using namespace mapper;
namespace fixture=app::test;
namespace official=platform::windows::output::official;
constexpr std::uint64_t ms=1'000'000;
std::uint64_t ns(){return app::observation_now();}
void require(bool ok,const char* text){if(!ok)throw std::runtime_error(text);}
struct Edge {std::uint64_t time;unsigned state;};
struct Trace:app::Observation {
 struct Row{std::uint64_t time,owner,action,gesture;bool physical,admitted;};
 std::vector<Row> rows;bool overflow{};
 Trace(){rows.reserve(65536);}
 void output_motion(const core::UnifiedOutputFrame& f,bool admitted)noexcept override{
  for(const auto& o:f.digital_owners){if(rows.size()==rows.capacity()){overflow=true;return;}rows.push_back({ns(),o.owner,o.action,o.gesture,o.physical_down,admitted});}
 }
};
struct Recording:output::SessionAdapter {
 std::shared_ptr<output::SessionAdapter> inner;std::vector<Edge> rows;std::mutex mutex;unsigned state{};
 explicit Recording(std::shared_ptr<output::SessionAdapter> s):inner(std::move(s)){rows.reserve(8192);}
 output::Status open()override{return inner->open();}output::Capabilities capabilities()const override{return inner->capabilities();}
 output::Status submit_delivery(const output::Delivery& d)override{
  const auto status=inner->submit_delivery(d);if(status!=output::Status::Ok)return status;
  unsigned next=state;for(const auto& field:d.frame.hid_fields)if(field.target.field.usage_page==9 && field.target.field.usage<=2){const unsigned bit=1u<<(field.target.field.usage-1);next=field.value?next|bit:next&~bit;}
  std::lock_guard lock(mutex);if(state!=next){state=next;rows.push_back({ns(),state});}return status;
 }
 std::vector<Edge> copy(){std::lock_guard lock(mutex);return rows;}
 output::Status drain(std::chrono::milliseconds t)override{return inner->drain(t);}void close()noexcept override{inner->close();}void cancel()noexcept override{inner->cancel();}
 output::Status inspect_targets(const std::vector<core::HidOutputValue>& f)const override{return inner->inspect_targets(f);}
};
int main(int argc,char** argv){
 if(argc!=6||std::string(argv[1])!="--authorize-real-output")return 2;
 std::ofstream log(argv[4]);const std::string gate=argv[5];
 std::vector<Edge> observed;observed.reserve(32768);std::atomic<bool> stop{};std::jthread reader;
 struct Join{std::atomic<bool>& stop;std::jthread& reader;~Join(){stop=true;if(reader.joinable())reader.join();}} guard{stop,reader};
 try{
  auto doc=config::ProfileDocument::load(argv[3]);const auto original=doc.plan().configuration();require(original.bindings.size()==2&&original.bindings[0].source.hid && (original.bindings[0].source.hid->usage==1||original.bindings[0].source.hid->usage==2),"Sony face source contract");
  for(DWORD i=0;i<4;++i){XINPUT_STATE s{};require(XInputGetState(i,&s)!=ERROR_SUCCESS,"preexisting XInput source, refusing ambiguous consumer");}
  auto bridge=std::make_shared<official::Bridge>(argv[2]);std::vector<core::HidOutputValue> fields;for(const auto& b:original.bindings)fields.push_back({*b.target.hid,core::HidOutputKind::Button,0});
  auto adapter=std::make_shared<Recording>(std::make_shared<official::Session>(bridge,"xbox-one-original","",0,true,fields));
  fixture::Clock clock;auto transport=std::make_shared<fixture::Transport>();input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
  app::InputEndpoint endpoint;endpoint.instance=26;endpoint.transport=transport;endpoint.services=&clock;endpoint.candidate.device.identity={0x054c,0x0df2,0x0100,1,5,0,input::Bus::Usb};endpoint.candidate.device.locator.opaque="controlled-original-source-report";endpoint.candidate.physical_id="container-3ea36ecc-48fc-11f0-8e25f020ff80b447";
  auto trace=std::make_shared<Trace>();app::Options options;options.observation=trace;
  app::Orchestrator app(registry,clock,options);app.require_standard_hid();require(app.start_compiled(doc.plan(),{{{1,output::family(output::Family::HidFields),adapter}}},{endpoint})==output::Status::Ok,"App start");
  DWORD slot=0;unsigned count=0;for(DWORD i=0;i<4;++i){XINPUT_STATE s{};if(XInputGetState(i,&s)==ERROR_SUCCESS){slot=i;++count;}}require(count==1,"virtual identity");
  reader=std::jthread([&]{unsigned previous=99;while(!stop){XINPUT_STATE s{};unsigned v=XInputGetState(slot,&s)==ERROR_SUCCESS?((s.Gamepad.wButtons&XINPUT_GAMEPAD_A)?1:0)|((s.Gamepad.wButtons&XINPUT_GAMEPAD_B)?2:0):4;if(v!=previous){if(observed.size()<32768)observed.push_back({ns(),v});previous=v;}std::this_thread::sleep_for(std::chrono::microseconds(200));}});
  std::uint64_t t=ms,seq=0;const auto wait=[](unsigned d){std::this_thread::sleep_for(std::chrono::milliseconds(d));};
  const auto emit=[&](bool down){std::array<std::uint8_t,64> raw{};raw[0]=1;raw[1]=raw[2]=raw[3]=raw[4]=128;raw[8]=std::uint8_t(8|(down?(original.bindings[0].source.hid->usage==1?0x20:0x40):0));raw[33]=raw[37]=0x80;auto tick=std::uint32_t(t/1000*3);for(unsigned i=0;i<4;++i)raw[28+i]=std::uint8_t(tick>>(8*i));clock.fire(t);transport->emit(raw,t,++seq);require(app.synchronize()==output::Status::Ok,"App input/output");log<<"physical down="<<down<<" source_ns="<<t<<" observed_ns="<<ns()<<'\n';};
  emit(false);
  std::ofstream(gate+".ready")<<"virtual Xbox One ready; controlled DSE input; no HidHide or feedback\n";
  log<<"READY controlled_DSE=1 source_usage="<<original.bindings[0].source.hid->usage<<" slot="<<slot<<" ns="<<ns()<<'\n';log.flush();
  const auto limit=ns()+300'000*ms;while(!std::filesystem::exists(gate+".start")){if(ns()>limit)throw std::runtime_error("start gate timeout");wait(50);}
  const auto run=[&](std::string name,const core::BasicProfile& p,const std::vector<std::pair<unsigned,bool>>& events,unsigned expected_a,unsigned expected_b){
   require(app.replace_profile(p)==output::Status::Ok,"Profile switch");t+=ms;emit(false);wait(100);
   auto begin=adapter->copy().size();const auto start=ns();log<<"CASE "<<name<<" begin_ns="<<start<<'\n';log.flush();unsigned previous=0;t+=1000*ms;const auto origin=t;
   const auto wall_origin=ns();
   for(auto [at,down]:events){
    unsigned advanced=previous;
    while(ns()<wall_origin+at*ms){
     const auto elapsed=static_cast<unsigned>((ns()-wall_origin)/ms);
     if(elapsed>advanced&&elapsed<at){advanced=elapsed;clock.fire(origin+elapsed*ms);require(app.synchronize()==output::Status::Ok,"live deadline advance");}
     std::this_thread::yield();
    }
    previous=at;t=origin+at*ms;emit(down);
   }
   t=origin+(previous+300)*ms;clock.fire(t);require(app.synchronize()==output::Status::Ok,"gesture deadlines");wait(name=="ten_rapid_regular"?1600:400);require(app.synchronize()==output::Status::Ok,"sequence completion");
   const auto rows=adapter->copy();unsigned a=0,b=0,state=0,up_a=0,up_b=0;
   for(std::size_t i=begin;i<rows.size();++i){const auto& r=rows[i];if((r.state&1)&&!(state&1))++a;if((r.state&2)&&!(state&2))++b;if(!(r.state&1)&&(state&1))++up_a;if(!(r.state&2)&&(state&2))++up_b;state=r.state;log<<"backend ns="<<r.time<<" state="<<r.state<<'\n';}
   log<<"RESULT down_a="<<a<<" up_a="<<up_a<<" down_b="<<b<<" up_b="<<up_b<<" end_ns="<<ns()<<'\n';log.flush();
   require(a==expected_a&&b==expected_b&&up_a==a&&up_b==b&&state==0,"wrong real output edge sequence");
  };
  for(unsigned duration:{100U,199U,200U,300U})run("original_press_hold_"+std::to_string(duration),original,{{0,true},{duration,false}},duration<200?1:0,duration>=200?1:0);
  for(unsigned gap:{0U,1U,5U,10U,20U,30U,40U,50U,80U,100U})run("original_two_short_gap_"+std::to_string(gap),original,{{0,true},{50,false},{50+gap,true},{100+gap,false}},2,0);
  std::vector<std::pair<unsigned,bool>> rapid;for(unsigned i=0;i<10;++i){rapid.emplace_back(i*55,true);rapid.emplace_back(i*55+50,false);}
  run("ten_rapid_regular",original,rapid,10,0);
  run("original_three_short",original,{{0,true},{50,false},{60,true},{110,false},{120,true},{170,false}},3,0);
  run("original_two_short_then_hold",original,{{0,true},{50,false},{60,true},{110,false},{120,true},{420,false}},2,1);
  auto tap=original;tap.bindings[0].button_behavior->action=core::button_behavior::Action::Tap;tap.bindings[0].button_behavior->interruptible.reset();
  for(unsigned duration:{20U,50U,100U,150U,199U,200U,201U,250U,500U})run("tap_hold_"+std::to_string(duration),tap,{{0,true},{duration,false}},duration<200?1:0,duration>=200?1:0);
  for(unsigned gap:{5U,10U,20U,30U,40U,50U,80U,100U})run("two_taps_gap_"+std::to_string(gap),tap,{{0,true},{20,false},{20+gap,true},{40+gap,false}},2,0);
  auto dbl=tap;auto d=dbl.bindings[0];d.id=3;d.button_behavior->action=core::button_behavior::Action::Double;d.target=dbl.bindings[1].target;dbl.bindings.push_back(d);for(auto& b:dbl.bindings)b.button_behavior->timing.double_ns=190*ms;
  for(unsigned gap:{189U,190U,191U})run("double_gap_"+std::to_string(gap),dbl,{{0,true},{20,false},{20+gap,true},{40+gap,false}},gap>190?2:0,gap<=190?1:0);
  run("double_second_hold",dbl,{{0,true},{20,false},{120,true},{500,false}},0,1);
  run("triple",dbl,{{0,true},{20,false},{60,true},{80,false},{120,true},{140,false}},1,1);
  dbl.bindings[2].target=dbl.bindings[0].target;run("double_same_target",dbl,{{0,true},{20,false},{60,true},{80,false}},1,0);
  auto independent=tap;independent.bindings[0].button_behavior->action=core::button_behavior::Action::Press;for(auto& b:independent.bindings)b.button_behavior->timing.arbitration=core::button_behavior::Arbitration::Independent;
  if(independent.bindings[0].button_behavior->activator_contract)independent.bindings[0].button_behavior->interruptible=false;
  run("independent_short",independent,{{0,true},{100,false}},1,0);run("independent_hold",independent,{{0,true},{300,false}},1,1);
  // Direct backend comparison, same live virtual instance, bypassing gesture and leases.
  for(unsigned duration:{40U,20U,60U}){wait(400);log<<"DIRECT "<<duration<<" begin_ns="<<ns()<<'\n';core::UnifiedOutputFrame f;f.valid=true;f.hid_fields=fields;f.hid_fields[0].value=1;require(adapter->submit_delivery({0,f,{}})==output::Status::Ok,"direct down");wait(duration);f.hid_fields[0].value=0;require(adapter->submit_delivery({0,f,{}})==output::Status::Ok,"direct up");log<<"DIRECT_END ns="<<ns()<<'\n';log.flush();}
  require(app.shutdown()==output::Status::Ok,"final cleanup");stop=true;reader.join();for(auto e:observed)log<<"xinput ns="<<e.time<<" state="<<e.state<<'\n';
  for(const auto& r:app.output_stats().lease_trace){const auto& e=r.event;log<<"lease event="<<unsigned(e.kind)<<" action="<<e.action<<" owner="<<e.owner<<" ns="<<e.time<<" deadline="<<e.deadline<<'\n';}
  for(const auto& r:trace->rows)log<<"ordered ns="<<r.time<<" owner="<<r.owner<<" action="<<r.action<<" gesture="<<r.gesture<<" physical="<<r.physical<<" admitted="<<r.admitted<<'\n';
  require(!trace->overflow,"trace capacity exceeded");log<<"SEQUENCES_REAL_BACKEND_PASS\n";return 0;
 }catch(const std::exception& e){log<<"ERROR "<<e.what()<<'\n';return 1;}
}
