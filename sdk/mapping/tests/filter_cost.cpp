// Direct native timing, excluding JSON transport and display work.
#include "app/filters/lua.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

int main(int argc,char** argv){
    using namespace mapper::app::filters;
    using Clock=std::chrono::steady_clock;
    if(argc!=2)return 2;
    std::ifstream file(argv[1],std::ios::binary);
    auto package=mapper::config::filters::parse(std::string(std::istreambuf_iterator<char>(file),{}));
    validate(package);
    auto alarm=std::make_shared<Alarm>();
    for(int count:{1,4}){
        std::vector<std::unique_ptr<Processor>> processors;
        for(int i=0;i<count;i++)processors.push_back(instantiate(package,{},3,alarm));
        double sum=0;
        std::vector<double> times;
        times.reserve(50000);
        for(int i=-500;i<50000;++i){
            Sample s{{double(i%61),-3,4},.001,{0,0,9.81},true};
            auto t=Clock::now();
            for(auto& p:processors)if(!p->process(s))throw std::runtime_error("processor fault");
            auto us=std::chrono::duration<double,std::micro>(Clock::now()-t).count();
            if(i>=0){times.push_back(us);sum+=us;}
        }
        std::sort(times.begin(),times.end());
        std::cout<<count<<"x 3D, samples="<<times.size()<<", mean_us="<<sum/double(times.size())
            <<", p99_us="<<times[times.size()*99/100]<<", max_us="<<times.back()<<'\n';
    }
}
