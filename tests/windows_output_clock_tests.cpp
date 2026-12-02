#include "platform/windows/output/precision_wait.h"
#include "output/runtime.h"
#include <iostream>
#include <stdexcept>
#include <algorithm>
using namespace mapper;
struct Sink final:output::SessionAdapter {
    std::vector<std::uint64_t> times;
    output::Status open() override{return output::Status::Ok;}
    output::Capabilities capabilities() const override{return {output::all_families,64,16,4};}
    output::Status submit_delivery(const output::Delivery& d) override{times.push_back(d.dequeued_ns);return output::Status::Ok;}
    output::Status drain(std::chrono::milliseconds) override{return output::Status::Ok;}
    void cancel() noexcept override{}void close() noexcept override{}
};
int main() try {
    for(const auto period:{5'555'556ULL,333'333ULL,41'667ULL}){
        auto sink=std::make_shared<Sink>();
        output::OutputRuntime runtime(32,output::WorkerMode::Threaded,{},output::synthetic_visibility_ns,platform::windows::make_output_precision_wait());
        if(runtime.start({{{1,output::all_families,sink}}})!=output::Status::Ok)throw std::runtime_error("clock start");
        for(unsigned i=0;i<18;++i){core::UnifiedOutputFrame f;f.valid=true;f.sequence=i+1;f.ordered_sensor_step=true;
            f.sensor_delivery_time=core::SensorDeliveryTime{1,1,i*period,period};
            if(runtime.enqueue(f).status!=output::Status::Ok)throw std::runtime_error("clock enqueue");}
        if(runtime.shutdown()!=output::Status::Ok||sink->times.size()!=18)throw std::runtime_error("clock drain");
        std::uint64_t minimum=UINT64_MAX,maximum=0;
        for(unsigned i=1;i<sink->times.size();++i){auto gap=sink->times[i]-sink->times[i-1];minimum=std::min(minimum,gap);maximum=std::max(maximum,gap);}
        if(minimum+1000<period/2)throw std::runtime_error("paced samples were emitted in a burst");
        std::cout<<"Windows precision wait target_ns="<<period<<" min_ns="<<minimum<<" max_ns="<<maximum
                 <<" mean_ns="<<(sink->times.back()-sink->times.front())/(sink->times.size()-1)<<" hardware=NOT_RUN\n";
    }
    auto wait=platform::windows::make_output_precision_wait();
    wait->notify();auto start=std::chrono::steady_clock::now();wait->wait(1'000'000'000);
    if(std::chrono::steady_clock::now()-start>std::chrono::milliseconds(500))throw std::runtime_error("lost notify before wait");
    std::thread notify([&]{std::this_thread::sleep_for(std::chrono::milliseconds(5));wait->notify();});
    start=std::chrono::steady_clock::now();wait->wait(1'000'000'000);notify.join();
    if(std::chrono::steady_clock::now()-start>std::chrono::milliseconds(500))throw std::runtime_error("notify cannot interrupt timer");
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
