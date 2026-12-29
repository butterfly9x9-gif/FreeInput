// Public SDK only. This example never starts a session or requests writes.
#include "freeinput/runtime.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

int main(int argc,char** argv){
    auto show=[](const char* result){
        if(!result){std::cerr<<fi_runtime_error_v1()<<"\n";return 1;}
        std::cout<<result<<"\n";
        return 0;
    };
    if(argc==1)return show(fi_runtime_environment_v1());
    if(argc==2&&std::string(argv[1])=="--sources")return show(fi_runtime_sources_v1());
    if(argc!=3){
        std::cerr<<"freeinput_inspect [--sources | document.json source-key]\n";
        return 2;
    }
    std::ifstream file(argv[1],std::ios::binary);
    if(!file)return 2;
    std::string document{std::istreambuf_iterator<char>(file),{}};
    auto* session=fi_runtime_prepare_v1(document.c_str(),argv[2]);
    if(!session)return show(nullptr);
    int rc=show(fi_runtime_status_v1(session));
    return fi_runtime_close_v1(&session)?rc:1;
}
