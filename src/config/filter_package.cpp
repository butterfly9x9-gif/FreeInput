#include "config/filter_package.h"
#include <algorithm>
#include <limits>
namespace mapper::config::filters {
using json::View;
namespace {
void check(bool ok,const char* what){if(!ok)throw std::invalid_argument(what);}
bool name(const std::string& s,size_t max){
    return !s.empty()&&s.size()<=max&&s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-0123456789.")==s.npos
        &&s.front()!='.'&&s.back()!='.'&&s!="__proto__"&&s!="constructor"&&s!="prototype";
}
bool label(const std::string& s,size_t max){
    return !s.empty()&&s.size()<=max&&std::none_of(s.begin(),s.end(),[](unsigned char c){return c<32;});
}
}
Package parse(std::string file){
    if(file.starts_with("\xef\xbb\xbf"))file.erase(0,3);
    check(file.size()<=65536&&file.find('\0')==file.npos,"文件必须是 64 KiB 以内的 UTF-8 文本");
    auto end=file.find("]]");
    check(file.starts_with("--[[")&&end!=file.npos&&end<16384,"文件开头需要 --[[ JSON 清单 ]]");
    Package p;
    p.manifest=json::parse(file.substr(4,end-4),{16384,768,8});
    p.code=file.substr(end+2);p.file=std::move(file);
    View m(p.manifest);
    check(m["apiVersion"].integer()==1,"仅支持 Filter API 1");
    auto id=m["id"].str(),version=m["version"].str();
    check(name(id,56)&&name(version,24),"请检查滤波 ID 和版本号");
    p.key=id+"@"+version;
    check(label(m["name"].str(),72)&&label(m["description"].str("-"),240),"缺少名称或说明过长");
    for(View d:m["dimensions"].list()){
        int n=d.integer();
        check(n>=1&&n<=3,"仅支持 1、2、3 维");
        p.dimensions[n]=true;
    }
    check(p.dimensions[2]||p.dimensions[3],"请声明二维或三维支持");
    check(!m["parameters"].p||m["parameters"].get<json::Value::Array>(),"parameters 应为数组");
    for(View v:m["parameters"].list()){
        const auto key=v["key"].str(),kind=v["type"].str("number");
        check(name(key,40)&&!p.parameters.contains(key)&&p.parameters.size()<16&&key.find('.')==key.npos,"参数名重复、无效或超过 16 个");
        const auto unit=v["unit"].str();
        check(label(v["label"].str(),48)&&(unit.empty()||label(unit,18)),"参数缺少名称或单位过长");
        Parameter a{0,1,v["default"].num(std::numeric_limits<double>::quiet_NaN()),kind=="toggle"};
        if(kind=="number"){
            check(v["min"].get<json::Number>()&&v["max"].get<json::Number>()&&
                  (!v["step"].p||v["step"].get<json::Number>()),"min、max 和 step 必须是数字");
            a.low=v["min"].num();a.high=v["max"].num();
            double step=v["step"].num(1);
            check(a.low<a.high&&a.low>=-1e6&&a.high<=1e6&&step>=.001&&step<=a.high-a.low,"参数范围或步长无效");
        }else if(kind=="choice"){
            auto& choices=v["options"].list();
            check(choices.size()>=2&&choices.size()<=10,"选项须为 2 至 10 个");
            for(View item:choices)check(label(item.str(),48),"选项须为短文本");
            a.high=double(choices.size()-1);
        }else check(a.toggle,"未知参数类型");
        check(a.initial>=a.low&&a.initial<=a.high&&(kind=="number"||std::floor(a.initial)==a.initial),"请设置范围内的数字默认值");
        check(!v["options"].p||kind=="choice","只有 choice 可以提供 options");
        check(!v["unit"].p||v["unit"].get<std::string>(),"单位须为字符串");
        a.integral=kind!="number";
        p.parameters.emplace(key,a);
    }
    return p;
}
}
