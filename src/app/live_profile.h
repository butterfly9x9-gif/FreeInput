#pragma once
#include "config/profile_document.h"
#include <algorithm>
#include <stdexcept>
namespace mapper::app {
inline void require_same_resources(const config::ProfileDocument& old,const config::ProfileDocument& next) {
 const auto& a=old.input_sources();const auto& b=next.input_sources();
 const auto& c=old.virtual_outputs();const auto& d=next.virtual_outputs();
 const auto& e=old.feedback_routes();const auto& f=next.feedback_routes();
 if(a.size()!=b.size()||c.size()!=d.size()||e.size()!=f.size()||
 !std::equal(a.begin(),a.end(),b.begin(),[](const auto& x,const auto& y){return x.instance==y.instance&&x.physical_id==y.physical_id&&x.driver==y.driver;})||
 !std::equal(c.begin(),c.end(),d.begin(),[](const auto& x,const auto& y){return x.slot==y.slot&&x.profile_id==y.profile_id;})||
 !std::equal(e.begin(),e.end(),f.begin(),[](const auto& x,const auto& y){return x.slot==y.slot&&x.source_instance==y.source_instance;}))
 throw std::invalid_argument("RESTART_REQUIRED: physical input or output resources changed");
}
}
