#pragma once
#include "config/json.h"
#include <charconv>
#include <cmath>
#include <stdexcept>

namespace mapper::config::json {
// Borrowed lookup. The source tree must outlive every view.
struct View {
    const Value* p{};
    View()=default;
    View(const Value& v):p(&v){}
    template<class T> const T* get()const{return p?std::get_if<T>(&p->data):nullptr;}
    const Value::Object& object()const{
        static const Value::Object empty;
        auto o=get<Value::Object>();return o?*o:empty;
    }
    const Value::Array& list()const{
        static const Value::Array empty;
        auto a=get<Value::Array>();return a?*a:empty;
    }
    View operator[](const std::string& key)const{
        auto& o=object();auto it=o.find(key);
        return it==o.end()?View{}:View(it->second);
    }
    View at(size_t i)const{return i<list().size()?View(list()[i]):View{};}
    std::string str(std::string d="")const{auto s=get<std::string>();return s?*s:d;}
    bool flag(bool d=false)const{auto b=get<bool>();return b?*b:d;}
    double num(double d=0)const{
        auto n=get<json::Number>();if(!n)return d;
        auto& s=n->text;double v;
        auto result=std::from_chars(s.data(),s.data()+s.size(),v);
        if(result.ec!=std::errc{}||!std::isfinite(v))throw std::invalid_argument("invalid number");
        return v;
    }
    int integer(int d=0)const{
        auto v=num(d);
        if(std::abs(v)>2147483647||std::trunc(v)!=v)throw std::invalid_argument("invalid index");
        return int(v);
    }
};
}
