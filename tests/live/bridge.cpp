#include "platform/windows/live/output.h"
#include "fakes.h"
extern "C" __declspec(dllimport) const char* live_test_events();
extern "C" __declspec(dllimport) void live_test_fail();
extern "C" __declspec(dllimport) void live_test_miss_close();
using namespace test;
namespace win=mapper::platform::windows;
int main(){
    auto dll=win::live::module_directory()/L"live_bridge_fixture.dll";
    auto bridge=std::make_unique<win::output::official::Bridge>(dll);
    win::live::Output writer(std::move(bridge));
    Host h;
    Pump p(program({"pad/xbox/a","pad/dse/b"}),h.device,h,h,h,writer);
    p.start(allowed);
    VERIFY(std::string(live_test_events())=="XxDd");
    h.tick(p,1);
    VERIFY(std::string(live_test_events())=="XxDdAB");
    live_test_fail();
    h.tick(p,0);
    VERIFY(p.status().state==State::Failed&&p.status().reason==Reason::Output);
    VERIFY(std::string(p.status().stats.detail.data()).find("mock")!=std::string::npos);
    VERIFY(std::string(live_test_events())=="XxDdABABxd12");
    h.clean();VERIFY(p.stop());
    Host retry;
    Pump next(program({"pad/xbox/a"}),retry.device,retry,retry,retry,writer);
    next.start(allowed);
    retry.tick(next,1);
    live_test_miss_close();
    VERIFY(!next.stop());
    VERIFY(std::string(live_test_events()).ends_with("XxAx"));
    VERIFY(next.stop());
    VERIFY(std::string(live_test_events()).ends_with("XxAx1"));
    retry.clean();
}
