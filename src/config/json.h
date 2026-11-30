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
Value parse(std::string_view);
std::string write(const Value&);
}
