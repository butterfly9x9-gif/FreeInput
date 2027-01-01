#include "app/filters/library.h"
#include "app/filters/lua.h"
#include <filesystem>
#include <fstream>
#include <mutex>
#include <chrono>

namespace mapper::app::filters {
namespace {
namespace fs=std::filesystem;
using namespace config::json;
using Object=Value::Object;
using Array=Value::Array;
struct Entry {
    Package package;
    std::shared_ptr<Alarm> alarm=std::make_shared<Alarm>();
};
struct Catalog final:Factory {
    std::map<std::string,Entry> entries;
    std::shared_ptr<Alarm> absent=std::make_shared<Alarm>();
    std::unique_ptr<Processor> create(const Request& request,int dim)const override{
        auto it=entries.find(request.key);
        if(it==entries.end()){*absent=Failure::Missing;return {};}
        const auto& e=it->second;
        const bool allowed=request.target==core::filters::Target::Stick?e.package.stick&&dim==2:e.package.gyro;
        if(!allowed||!e.package.dimensions[dim]){
            if(dim!=1)*e.alarm=Failure::Invalid;
            return {};
        }
        try{return instantiate(e.package,request.values,dim,e.alarm,request.curves);}
        catch(const std::exception&){*e.alarm=Failure::Invalid;return {};}
    }
};
// One explicitly opened catalog per SDK module. No disk access from signal processing.
std::mutex lock;
std::shared_ptr<const Catalog> current=std::make_shared<Catalog>();
void check(bool ok,const char* msg){if(!ok)throw std::invalid_argument(msg);}
fs::path location(const fs::path& dir,const std::string& key){
    return dir/("filter-"+key+".fifilter");
}
std::string read(const fs::path& path){
    auto size=fs::file_size(path);
    check(size<=65536,"文件超过 64 KiB");
    std::string data(size_t(size),'\0');
    std::ifstream f(path,std::ios::binary);
    check(bool(f.read(data.data(),std::streamsize(size))),"读取整形脚本失败");
    return data;
}
void store(const fs::path& dir,const Package& pkg){
    fs::create_directories(dir);
    auto dest=location(dir,pkg.key);
    check(!fs::exists(dest),"同版本已安装，更新请使用新版本号");
    auto temp=dir/("pending-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::ofstream f(temp,std::ios::binary);
    f.write(pkg.file.data(),pkg.file.size());
    f.close();
    check(bool(f),"保存整形脚本失败");
    std::error_code ec;
    fs::rename(temp,dest,ec);
    if(ec){fs::remove(temp,ec);throw std::runtime_error("安装整形脚本失败");}
}
Value info(const Package& p){
    auto result=View(p.manifest).object();
    result["key"]=Value{p.key};
    return Value{result};
}
Value alarms(const Catalog& c){
    constexpr const char* reasons[]={"","脚本运行错误","输出无效或超限","内存超限","指令超限","未安装所需版本","参数或维度不匹配"};
    Array out;
    auto add=[&](const std::string& name,Alarm& a){
        auto reason=a.exchange(Failure::None);
        if(reason!=Failure::None)out.push_back(Value{name+" · "+reasons[int(reason)]});
    };
    add("自定义整形",*c.absent);
    for(auto& [k,e]:c.entries)add(k,*e.alarm);
    return Value{Object{{"issues",Value{out}}}};
}
}
core::execution::Program prepare(core::execution::Program p){
    std::lock_guard guard(lock);
    p.custom_filters=current;
    return p;
}
std::string command(std::string_view input,const char* directory){
    auto parsed=config::json::parse(input,{524288,64,4});
    View req(parsed);
    auto op=req["action"].str(),key=req["key"].str();
    std::lock_guard guard(lock);
    if(op=="issues")return compact(alarms(*current));
    if(op=="export"){
        auto e=current->entries.find(key);
        check(e!=current->entries.end(),"没有该整形脚本");
        return compact(Value{Object{{"file",Value{e->second.package.file}}}});
    }
    Array warnings;
    if(op!="list"){
        const bool probe=op=="check";
        check(probe||(directory&&*directory),"需要指定整形脚本目录");
        auto dir=fs::u8path(directory?directory:"");
        auto next=std::make_shared<Catalog>();
        if(!probe&&fs::is_directory(dir)){
            for(const auto& file:fs::directory_iterator(dir)){
                auto path=file.path();
                if(path.extension()!=".fifilter"||file.is_symlink()||!file.is_regular_file())continue;
                try{
                    check(next->entries.size()<64,"最多安装 64 个整形脚本");
                    auto pkg=config::filters::parse(read(path));
                    check(location(dir,pkg.key)==path,"文件名与清单不匹配");
                    auto old=current->entries.find(pkg.key);
                    if(old!=current->entries.end()&&old->second.package.file==pkg.file)
                        next->entries.emplace(pkg.key,old->second);
                    else{
                        validate(pkg);
                        auto id=pkg.key;
                        next->entries.emplace(id,Entry{std::move(pkg)});
                    }
                }catch(const std::exception& e){warnings.push_back(Value{std::string("已跳过整形脚本文件 · ")+e.what()});}
            }
        }
        if(op=="install"||probe){
            auto p=config::filters::parse(req["file"].str());
            validate(p);
            if(probe)return compact(Value{Object{{"filter",info(p)}}});
            check(next->entries.size()<64,"最多安装 64 个整形脚本");
            store(dir,p);
            auto id=p.key;
            next->entries.emplace(id,Entry{std::move(p)});
        }else if(op=="remove"){
            check(next->entries.contains(key),"未找到已安装整形脚本");
            check(fs::remove(location(dir,key)),"删除失败");
            next->entries.erase(key);
        }else check(op=="load","不支持的脚本操作");
        current=next;
    }
    Array items;
    for(auto& [k,e]:current->entries)items.push_back(info(e.package));
    return compact(Value{Object{{"filters",Value{items}},{"warnings",Value{warnings}}}});
}
}
