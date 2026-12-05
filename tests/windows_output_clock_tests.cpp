#include "platform/windows/output/precision_wait.h"
#include "output/runtime.h"
#include "platform/windows/cadence_cache.h"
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
    const auto cache_path=std::filesystem::temp_directory_path()/(L"FreeInput-cadence-test-"+std::to_wstring(GetCurrentProcessId())+L".txt");
    {platform::windows::CadenceCache cache(cache_path);
     if(!cache.remember("cadence-v1|unit-a|usb",1'000'000)||!cache.remember("cadence-v1|unit-b|usb",5'000'000))throw std::runtime_error("cache save");}
    {platform::windows::CadenceCache cache(cache_path);
     if(cache.values().at("cadence-v1|unit-a|usb")!=1'000'000 || cache.values().at("cadence-v1|unit-b|usb")!=5'000'000)throw std::runtime_error("cache reload separated units");}
    {std::ofstream corrupt(cache_path,std::ios::trunc);corrupt<<"FreeInput-Cadence-1\n\"cadence-v1|bad\" 0\n";}
    if(!platform::windows::CadenceCache(cache_path).values().empty())throw std::runtime_error("invalid cache period accepted");
    std::filesystem::remove(cache_path);
    for(const auto period:{2'666'667ULL,2'000'000ULL,1'000'000ULL,41'667ULL}){
        auto sink=std::make_shared<Sink>();
        output::OutputRuntime runtime(32,output::WorkerMode::Threaded,{},output::synthetic_visibility_ns,platform::windows::make_output_precision_wait());
        runtime.set_tick_period(period);
        if(runtime.start({{{1,output::all_families,sink}}})!=output::Status::Ok)throw std::runtime_error("fixed tick start");
        for(unsigned i=0;i<18;++i){core::UnifiedOutputFrame f;f.valid=true;f.buttons={bool(i%2)};
            if(runtime.enqueue(f).status!=output::Status::Ok)throw std::runtime_error("fixed tick edge enqueue");}
        if(runtime.shutdown()!=output::Status::Ok||sink->times.size()!=18)throw std::runtime_error("fixed tick drain lost digital edges");
        const auto elapsed=sink->times.back()-sink->times.front();
        if(elapsed<period*16)throw std::runtime_error("fixed tick drained edges in a burst");
        std::cout<<"Windows fixed tick target_ns="<<period<<" mean_ns="<<elapsed/17<<" hardware=NOT_RUN\n";
    }
    {
        auto sink=std::make_shared<Sink>();constexpr std::uint64_t period=2'666'667;
        output::OutputRuntime runtime(64,output::WorkerMode::Threaded,{},output::synthetic_visibility_ns,platform::windows::make_output_precision_wait());
        runtime.set_tick_period(period);
        if(runtime.start({{{1,output::all_families,sink}}})!=output::Status::Ok)throw std::runtime_error("sample grid start");
        const auto receipt=runtime.capture_origin();
        for(unsigned i=0;i<30;++i){core::UnifiedOutputFrame f;f.valid=true;f.ordered_sensor_step=true;
            f.sensor_delivery_time=core::SensorDeliveryTime{1,1,i*period,period,i*period,i*period};
            if(runtime.enqueue(f,output::FramePolicy::Barrier,receipt).status!=output::Status::Ok)throw std::runtime_error("sample grid enqueue");}
        if(runtime.shutdown()!=output::Status::Ok||sink->times.size()<2)throw std::runtime_error("sample grid drain");
        if(sink->times.back()-receipt.time_ns<29*period)throw std::runtime_error("future samples collapsed into current tick");
        std::uint64_t minimum=UINT64_MAX,maximum=0;
        for(unsigned i=1;i<sink->times.size();++i){const auto gap=sink->times[i]-sink->times[i-1];minimum=std::min(minimum,gap);maximum=std::max(maximum,gap);}
        std::cout<<"Windows sample grid target_hz=375 samples=30 calls="<<sink->times.size()<<" min_ns="<<minimum<<" max_ns="<<maximum<<" mean_ns="<<(sink->times.back()-sink->times.front())/(sink->times.size()-1)<<" hardware=NOT_RUN\n";
    }
    for(const bool anchored:{false,true})for(const auto period:{5'555'556ULL,333'333ULL,41'667ULL}){
        auto sink=std::make_shared<Sink>();
        output::OutputRuntime runtime(32,output::WorkerMode::Threaded,{},output::synthetic_visibility_ns,platform::windows::make_output_precision_wait());
        if(runtime.start({{{1,output::all_families,sink}}})!=output::Status::Ok)throw std::runtime_error("clock start");
        const auto receipt=runtime.capture_origin();
        for(unsigned i=0;i<18;++i){core::UnifiedOutputFrame f;f.valid=true;f.sequence=i+1;f.ordered_sensor_step=true;
            f.sensor_delivery_time=core::SensorDeliveryTime{1,1,i*period,period};
            if(anchored){f.sensor_delivery_time->batch_offset_ns=i*period;f.sensor_delivery_time->receipt_offset_ns=i*period;}
            if(runtime.enqueue(f,output::FramePolicy::Barrier,receipt).status!=output::Status::Ok)throw std::runtime_error("clock enqueue");}
        if(runtime.shutdown()!=output::Status::Ok||sink->times.size()!=18)throw std::runtime_error("clock drain");
        std::uint64_t minimum=UINT64_MAX,maximum=0;
        for(unsigned i=1;i<sink->times.size();++i){auto gap=sink->times[i]-sink->times[i-1];minimum=std::min(minimum,gap);maximum=std::max(maximum,gap);}
        if(minimum+1000<period/2)throw std::runtime_error("paced samples were emitted in a burst");
        std::cout<<"Windows precision wait anchored="<<anchored<<" target_ns="<<period<<" min_ns="<<minimum<<" max_ns="<<maximum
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
