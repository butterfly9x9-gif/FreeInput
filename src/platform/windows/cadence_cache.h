#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <string>

namespace mapper::platform::windows {
// Desktop persistence only. No filesystem work on Input/Core/Output threads.
class CadenceCache {
    std::filesystem::path path_;
    std::map<std::string,std::uint64_t> values_;
    static bool valid(std::uint64_t n){return n>=100'000&&n<=100'000'000;}
public:
    explicit CadenceCache(std::filesystem::path path={}):path_(std::move(path)){
        wchar_t root[32768]{};
        if(path_.empty()){
            auto n=GetEnvironmentVariableW(L"FREEINPUT_CADENCE_CACHE_PATH",root,32768);
            if(n&&n<32768)path_=root;
            else {n=GetEnvironmentVariableW(L"APPDATA",root,32768);if(n&&n<32768)path_=std::filesystem::path(root)/L"MapperFrontendV02"/L"device-cadence-v1.txt";}
        }
        if(path_.empty())return;
        std::error_code ec;const auto size=std::filesystem::file_size(path_,ec);if(ec||size>131072)return;
        std::ifstream in(path_);std::string magic;std::getline(in,magic);if(magic!="FreeInput-Cadence-1")return;
        std::string key;std::uint64_t period{};
        while(values_.size()<128 && in>>std::quoted(key)>>period)
            if(key.starts_with("cadence-v1|")&&key.size()<1024&&valid(period))values_[key]=period;
    }
    const auto& values()const{return values_;}
    bool remember(const std::string& key,std::uint64_t period){
        if(path_.empty()||key.empty()||key.size()>=1024||!valid(period))return true;
        if(const auto it=values_.find(key);it!=values_.end()&&it->second==period)return true;
        if(values_.size()>=128&&!values_.contains(key))return false;
        auto next=values_;next[key]=period;
        std::error_code ec;std::filesystem::create_directories(path_.parent_path(),ec);if(ec)return false;
        auto temp=path_;temp+=L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
        {std::ofstream out(temp,std::ios::trunc);if(!out)return false;out<<"FreeInput-Cadence-1\n";
         for(const auto& [name,n]:next)out<<std::quoted(name)<<' '<<n<<'\n';out.flush();if(!out)return false;}
        if(!MoveFileExW(temp.c_str(),path_.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
            std::filesystem::remove(temp,ec);return false;
        }
        values_=std::move(next);return true;
    }
};
}
