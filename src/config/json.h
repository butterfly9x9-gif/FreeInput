#pragma once
#include <map>
#include <string>
#include <variant>
#include <vector>
namespace mapper::config::json {
struct Number {std::string text;};
struct Value {
    using Object=std::map<std::string,Value>;using Array=std::vector<Value>;
    std::variant<std::nullptr_t,bool,Number,std::string,Object,Array> data;
};
struct Limits {
    size_t bytes{4*1024*1024}, nodes{100000}, depth{32};
};
Value parse(std::string_view, Limits limits={});
std::string compact(const Value&);
std::string write(const Value&);
}
