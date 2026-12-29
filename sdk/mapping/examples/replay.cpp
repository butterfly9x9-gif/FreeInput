#include <freeinput/mapping.h>
#include <charconv>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {
constexpr char example[]=R"({
  "schema":1, "buttons":["A"],
  "actions":[{"id":"jump","name":"跳跃","inputs":[{"button":"A","gesture":"press"}],"keys":[44]}]
})";

void record(void* context,const fi_key_event_v1* event){
    if(context)static_cast<std::vector<fi_key_event_v1>*>(context)->push_back(*event);
    std::cout<<event->time_ns<<" ns  HID "<<event->usage
             <<(event->usage==44?" (Space)":"")<<(event->down?" down":" up")<<'\n';
}
}

#ifdef _MSC_VER
int wmain(int argc,wchar_t** argv){
#else
int main(int argc,char** argv){
#endif
    const std::string mode=argc>1?std::filesystem::path(argv[1]).string():"--demo";
    const bool exporting=mode=="--export";
    const bool reviewMode=mode=="--inspect"||mode=="--trace"||mode=="--edit"||exporting;
    const bool persisted=mode=="--edit"&&argc==4;
    if(!persisted&&(argc>3||(reviewMode&&argc!=3)||(!reviewMode&&mode!="--save"&&mode!="--explain"&&mode!="--demo"&&mode!="--replay"))){
        std::cerr<<"freeinput_replay [--save|--explain|--demo|--replay|--inspect|--trace] [document.json]\n"
                 <<"freeinput_replay --edit request.json [workspace-directory]\n"
                 <<"freeinput_replay --export workspace-directory\n";
        return 2;
    }
    std::string document=example;
    if(exporting)document=R"({"load":true})";
    else if(argc>2){
        std::ifstream stream(std::filesystem::path(argv[2]),std::ios::binary|std::ios::ate);
        const int limit=mode=="--edit"?32:4;
        if(!stream||stream.tellg()<0||stream.tellg()>limit*1024*1024){
            std::cerr<<"Cannot read mapping or file exceeds "<<limit<<" MiB\n";return 2;
        }
        stream.seekg(0);
        document.assign(std::istreambuf_iterator<char>(stream),{});
    }
    char error[512]{};
    if(reviewMode){
        std::string directory;
        if(persisted||exporting){
            auto path=std::filesystem::path(argv[argc-1]).u8string();
            directory.assign(path.begin(),path.end());
        }
        std::unique_ptr<fi_review_v1,decltype(&fi_review_close_v1)> report(
            (mode=="--edit"||exporting)?fi_workspace_edit_v1(document.data(),static_cast<uint32_t>(document.size()),
                persisted||exporting?directory.c_str():nullptr,error,sizeof error):
            mode=="--trace"?fi_orbit_trace_v1(document.data(),static_cast<uint32_t>(document.size()),error,sizeof error):
            fi_orbit_inspect_v1(document.data(),static_cast<uint32_t>(document.size()),error,sizeof error),
            fi_review_close_v1);
        if(!report){std::cerr<<error<<'\n';return 1;}
        std::cout<<fi_review_json_v1(report.get());
        return 0;
    }
    std::unique_ptr<fi_mapping_v1,decltype(&fi_mapping_close_v1)> plan(
        fi_mapping_open_v1(document.data(),static_cast<uint32_t>(document.size()),error,sizeof error),
        fi_mapping_close_v1);
    if(!plan){std::cerr<<error<<'\n';return 1;}
    if(mode=="--save"){std::cout<<fi_mapping_document_v1(plan.get());return 0;}
    if(mode=="--explain"){std::cout<<fi_mapping_explain_v1(plan.get());return 0;}
    std::vector<uint8_t> state(fi_mapping_button_count_v1(plan.get()));
    std::unique_ptr<fi_replay_v1,decltype(&fi_replay_close_v1)> run(
        fi_replay_start_v1(plan.get(),error,sizeof error),fi_replay_close_v1);
    if(!run){std::cerr<<error<<'\n';return 1;}
    plan.reset();
    std::vector<fi_key_event_v1> events;
    events.reserve(2);
    auto step=[&](uint64_t ns,uint32_t kind){
        const bool frame=kind==FI_FRAME_V1;
        int rc=fi_replay_step_v1(run.get(),ns,kind,frame?state.data():nullptr,
            frame?static_cast<uint32_t>(state.size()):0,record,argc==1?&events:nullptr);
        if(rc)std::cerr<<"Step failed ("<<rc<<") at "<<ns<<" ns\n";
        return rc==FI_OK_V1;
    };
    if(mode=="--replay"){
        uint64_t now=0;
        std::string timestamp,bits;
        while(std::cin>>timestamp){
            const auto last=timestamp.data()+timestamp.size();
            const auto parsed=std::from_chars(timestamp.data(),last,now);
            if(parsed.ec!=std::errc{}||parsed.ptr!=last||!(std::cin>>bits))return 2;
            if(bits=="timer"){
                if(!step(now,FI_TIMER_V1))return 1;
            }else{
                if(bits.size()!=state.size()||bits.find_first_not_of("01")!=std::string::npos)return 2;
                for(size_t i=0;i<state.size();++i)state[i]=bits[i]-'0';
                if(!step(now,FI_FRAME_V1))return 1;
            }
        }
        return std::cin.eof()&&step(now,FI_STOP_V1)?0:1;
    }
    state.front()=1;
    if(!step(1000000,FI_FRAME_V1))return 1;
    state.front()=0;
    if(!step(20000000,FI_FRAME_V1)||!step(21000000,FI_STOP_V1))return 1;
    if(argc>2)return 0;
    return events.size()==2&&events[0].usage==44&&events[0].down==1&&
        events[1].usage==44&&events[1].down==0?0:1;
}
