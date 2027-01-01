#pragma once
#include "config/json_view.h"
#include "core/filters/contract.h"

namespace mapper::config::filters {
// Identical constraints for a manifest default and an edited profile.
inline core::filters::CurveSpec read_curve(json::View value){
    if(!value["nodes"].get<json::Value::Array>()||value["nodes"].list().size()>12)
        throw std::invalid_argument("曲线需要 nodes 数组，最多 12 个内部节点");
    for(auto flag:{"smooth","inverse"})if(value[flag].p&&!value[flag].get<bool>())
        throw std::invalid_argument("曲线选项需要布尔值");
    core::filters::CurveSpec curve{{},value["smooth"].flag(),value["inverse"].flag()};
    double lastX=0,lastY=0;
    for(json::View n:value["nodes"].list()){
        double x=n["x"].num(-1),y=n["y"].num(-1);
        if(x-lastX<.00001||x>.99999||y<0||y>1||
            (curve.inverse&&(y-lastY<.00001||y>.99999)))
            throw std::invalid_argument("曲线坐标应在 0 到 1 内，横坐标须递增，反转时纵坐标也须递增");
        curve.nodes.push_back({x,y});
        lastX=x;lastY=y;
    }
    return curve;
}
}
