#pragma once
#include <string_view>

namespace mapper::contracts {
struct VirtualModel {
    std::string_view name,profile;
    double gyro_scale;
};
inline constexpr VirtualModel virtual_models[]={
    {"xbox","xbox-one-original",0},
    {"ds4","dualshock-4-v2",16},
    {"dse","dualsense-edge",16},
    {"switch1","switch-pro-source-follow",13371./936},
    {"switch2","switch2-pro-controller-composite-source-follow",16.433679195430518}
};
inline const VirtualModel* virtual_model(std::string_view name){
    for(auto& model:virtual_models)if(model.name==name)return &model;
    return nullptr;
}
}
