#pragma once
#include "config/json_view.h"
#include "core/filters/contract.h"
namespace mapper::config::filters {
struct Parameter {
    double low,high,initial;
    bool toggle;
    bool integral{};
};
struct Package {
    std::string key,code,file;
    json::Value manifest;
    std::map<std::string,Parameter> parameters;
    bool dimensions[4]{};
};
Package parse(std::string file);
}
