#include "platform/windows/output/hidmaestro_official/feedback_router.h"

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <vector>

using mapper::platform::windows::output::official::FeedbackRouter;

namespace {

struct Write { std::uint64_t source{}; std::array<std::uint8_t,2> strength{}; };

struct Sink {
    bool send(std::uint64_t source,const std::array<std::uint8_t,2>& strength) {
        std::lock_guard lock(mutex);writes.push_back({source,strength});changed.notify_all();return succeed;
    }
    bool wait(std::size_t count) {
        std::unique_lock lock(mutex);
        return changed.wait_for(lock,std::chrono::seconds(1),[&]{return writes.size()>=count;});
    }
    std::vector<Write> snapshot() {std::lock_guard lock(mutex);return writes;}
    std::mutex mutex;std::condition_variable changed;std::vector<Write> writes;bool succeed{true};
};

bool expect(bool value,const char* message) {
    if(!value)std::cerr<<"FAIL: "<<message<<'\n';return value;
}

}

int main()
{
    bool ok=true;
    {
        Sink sink;
        FeedbackRouter router([&](auto source,const auto& strength){return sink.send(source,strength);});
        ok&=expect(router.bind(0,26,true),"bind selected physical instance");
        router.post(0,180,80);
        ok&=expect(!sink.wait(1),"feedback waits until selected input is ready");
        router.input_ready();
        ok&=expect(sink.wait(1),"pending feedback delivered after input opens");
        router.stop();
        ok&=expect(sink.wait(2),"stop delivers final zero");
        const auto writes=sink.snapshot();
        ok&=expect(writes.size()==2,"one motor update plus one stop");
        ok&=expect(writes[0].source==26 && writes[0].strength==std::array<std::uint8_t,2>{180,80},
                   "motors route to selected physical instance");
        ok&=expect(writes[1].source==26 && writes[1].strength==std::array<std::uint8_t,2>{0,0},
                   "stop clears selected physical instance");
    }
    {
        Sink sink;
        FeedbackRouter router([&](auto source,const auto& strength){return sink.send(source,strength);});
        ok&=expect(router.bind(0,100),"bind slot zero");
        ok&=expect(router.bind(1,200),"bind slot one");
        router.post(1,7,9);
        ok&=expect(sink.wait(1),"slot one feedback delivered");
        ok&=expect(router.unbind(1,false),"disconnect unbind succeeds");
        router.stop();
        ok&=expect(sink.wait(2),"remaining route stops");
        const auto writes=sink.snapshot();
        ok&=expect(writes[0].source==200 && writes[0].strength==std::array<std::uint8_t,2>{7,9},
                   "slot one uses its own physical source");
        ok&=expect(writes.size()==2 && writes[1].source==100 && writes[1].strength==std::array<std::uint8_t,2>{0,0},
                   "disconnect never sends stale zero to reused source");
    }
    {
        Sink sink;sink.succeed=false;
        FeedbackRouter router([&](auto source,const auto& strength){return sink.send(source,strength);});
        router.start(0,55);router.post(0,90,40);
        ok&=expect(sink.wait(2),"failed nonzero write attempts safety zero");
        router.stop();
        const auto writes=sink.snapshot();
        ok&=expect(writes[0].strength==std::array<std::uint8_t,2>{90,40} &&
                   writes[1].strength==std::array<std::uint8_t,2>{0,0},
                   "write failure safety cleanup");
        ok&=expect(router.failed(),"write failure is observable");
    }
    if(ok)std::cout<<"feedback_router_lifecycle=PASS\n";
    return ok?0:1;
}
