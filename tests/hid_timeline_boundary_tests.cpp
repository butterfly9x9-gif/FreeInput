#include "input/protocols/switch_pro.h"
#include "input/standard_hid_output.h"
#include "input/hid_report_decoder.h"
#include "input/sample_timeline.h"
#include "app/validation.h"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace mapper;
static void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main(int argc,char** argv){try{
 for(unsigned scenario=0;scenario<(argc==2?1u:3u);++scenario){
    input::ProtocolCandidate candidate;candidate.device.identity={0x057e,0x2009,1,1,5,0,input::Bus::Usb};
    auto translator=input::protocols::SwitchProDriver{}.create(candidate);
    std::unique_ptr<input::StandardHidOutput> encoder;
    input::HidReportDecoder decoder;
    input::SensorSampleStream<unsigned> timeline;
    app::ValidationObservation observation;
    std::ifstream capture;if(argc==2)capture.open(argv[1]);
    std::uint64_t count=0,kept=0,first=0,last=0;std::string line;
    for(unsigned n=0;argc==2?bool(std::getline(capture,line)):n<500;++n){
        std::vector<std::uint8_t> wire(64);std::uint64_t time=1'000'000'000ULL+n*8'000'000ULL;
        if(argc==2){
            std::istringstream row(line);std::string hex;if(!(row>>time>>hex))continue;
            wire.clear();for(std::size_t i=0;i+1<hex.size();i+=2)wire.push_back(std::stoul(hex.substr(i,2),nullptr,16));
            if(wire.empty()||wire[0]!=0x30)continue;
        }else{
            wire[0]=0x30;
            for(unsigned slot=0;slot<3;++slot)for(unsigned axis=0;axis<6;++axis){
                const auto identity=scenario==0?n+2-slot:scenario==1?n+(slot==2):n*3+2-slot;
                const int v=axis==2?4096:int(identity)*3+axis+1;
                wire[13+slot*12+axis*2]=v&255;wire[14+slot*12+axis*2]=(v>>8)&255;
            }
        }
        input::UnifiedPhysicalInputFrame private_frame;
        check(translator->consume({wire,time,++count},private_frame),"private decode");
        if(!encoder){encoder=input::StandardHidOutput::create(private_frame);check(bool(encoder),"standard encoder");check(decoder.configure(*encoder->descriptor()),"standard descriptor");}
        freehid::Report public_report;check(encoder->encode(private_frame,public_report),"standard report");
        check(decoder.decode(public_report.bytes,time,count),"standard ingress");
        const auto& f=decoder.frame();
        check(observation.accept_frame(1,f),"monitor input acceptance");observation.unified(f);
        if(count==1){first=time;for(const auto& r:input::normalize_hid_sensors(f))std::cout<<"reading kind="<<int(r.kind)<<" collection="<<r.collection_index<<" slot="<<r.sample_ordinal<<" occurrence="<<r.occurrence<<" values="<<r.logical[0]<<','<<r.logical[1]<<','<<r.logical[2]<<'\n';}
        last=time;
        for(const auto& ready:timeline.ready_reports(f,1))for(const auto& step:timeline.split_steps(ready,1))
            if(time-first>1'000'000'000ULL)++kept;
    }
    const auto rate=kept*1e9/double(last-first-1'000'000'000ULL);
    std::cout<<"packets="<<count<<" prepared_steps="<<kept<<" reconstructed_hz="<<rate<<'\n';
    std::cout<<"preview_accel_rejected="<<observation.ui_snapshot()->accel_rejected<<'\n';
    if(scenario==2)check(rate>350&&rate<400,"public standard HID independent measurements must retain all three samples");
    else check(rate>100&&rate<145,"public standard HID history timeline must retain one new sample, not three");
 }
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
