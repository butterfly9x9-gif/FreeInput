#include "input/logical_devices.h"
#include <map>
#include <limits>
#include <stdexcept>

namespace mapper::input {
std::vector<LogicalDevice> logical_devices(const std::vector<IdentifiedInterface>& inputs,
                                         const ProtocolRegistry& registry) {
    std::vector<LogicalDevice> result;
    std::map<std::pair<std::string,std::string>,std::size_t> groups;
    for(std::size_t i=0;i<inputs.size();++i) {
        const auto& item=inputs[i];
        if(item.candidate.source_kind==InputSourceKind::NativeState &&
           (item.candidate.physical_id!=item.physical_id || (item.candidate.device_class!=SourceDeviceClass::Physical && item.candidate.device_class!=SourceDeviceClass::SessionLogical))) {
            result.push_back({{},item.candidate.device.identity,{}, {i}, {}, "NATIVE_PHYSICAL_ID_UNVERIFIED"});
            continue;
        }
        if(item.physical_id.empty()) {
            result.push_back({{},item.candidate.device.identity,{}, {i}, {}, "PHYSICAL_ID_UNAVAILABLE"});
            continue;
        }
        const std::string child(registry.subdevice_id(item.candidate));
        if(!child.empty() && item.candidate.physical_id!=item.physical_id) {
            result.push_back({{},item.candidate.device.identity,{}, {i}, {}, "SUBDEVICE_PHYSICAL_ID_UNVERIFIED"});
            continue;
        }
        auto [it,added]=groups.emplace(std::make_pair(item.physical_id,child),result.size());
        if(added) {
            const auto id=child.empty() ? item.physical_id : item.physical_id+"#subdevice="+child;
            result.push_back({id,item.candidate.device.identity,{},{},{},{},item.physical_id,child});
        }
        result[it->second].interfaces.push_back(i);
    }
    for(auto& device:result) {
        if(!device.rejection.empty()) continue;
        int priority=std::numeric_limits<int>::min(); bool tie=false,ambiguous=false;
        for(auto i:device.interfaces) {
            if(inputs[i].candidate.device.identity.vendor_id!=device.identity.vendor_id ||
               inputs[i].candidate.device.identity.product_id!=device.identity.product_id) {ambiguous=true;continue;}
            const auto match=registry.select(inputs[i].candidate);
            if(match.status==MatchStatus::Ambiguous) {ambiguous=true;continue;}
            if(!match.driver) continue;
            if(match.driver->priority()>priority) {
                priority=match.driver->priority();device.primary=i;
                device.driver_id=std::string(match.driver->id());tie=false;
            } else if(match.driver->priority()==priority) tie=true;
        }
        if(ambiguous || tie) {device.primary.reset();device.rejection="AMBIGUOUS_INPUT_INTERFACES_OR_DRIVERS";}
        else if(!device.primary) device.rejection="NO_SUPPORTED_PROTOCOL";
        else device.identity=inputs[*device.primary].candidate.device.identity;
    }
    // Do not advertise a generic whole-attachment publisher alongside explicit
    // child slots. Inconsistent physical metadata or ID collisions fail closed.
    for(std::size_t a=0;a<result.size();++a)for(std::size_t b=a+1;b<result.size();++b) {
        auto& x=result[a];auto& y=result[b];
        if(x.id.empty() || y.id.empty())continue;
        if(x.id==y.id || (x.physical_id==y.physical_id &&
           (x.identity.vendor_id!=y.identity.vendor_id || x.identity.product_id!=y.identity.product_id))) {
            x.primary.reset();y.primary.reset();x.rejection=y.rejection="AMBIGUOUS_PHYSICAL_OR_LOGICAL_IDENTITY";
        } else if(x.physical_id==y.physical_id) {
            if(x.subdevice_id.empty()){x.primary.reset();x.rejection="WHOLE_DEVICE_OVERLAPS_SUBDEVICES";}
            if(y.subdevice_id.empty()){y.primary.reset();y.rejection="WHOLE_DEVICE_OVERLAPS_SUBDEVICES";}
        }
    }
    return result;
}
std::size_t select_logical_device(const std::vector<LogicalDevice>& devices,
                                  const std::optional<std::string>& id) {
    std::optional<std::size_t> selected;
    for(std::size_t i=0;i<devices.size();++i) {
        if(id && devices[i].id!=*id) continue;
        if(!devices[i].primary) {
            if(id && devices[i].id==*id) throw std::invalid_argument("LOGICAL_DEVICE_UNSUPPORTED: "+devices[i].rejection);
            continue;
        }
        if(selected) throw std::invalid_argument("MULTIPLE_LOGICAL_CONTROLLERS: use --list-devices and --device ID");
        selected=i;
    }
    if(!selected) throw std::invalid_argument(id ? "LOGICAL_DEVICE_NOT_PRESENT_OR_UNSUPPORTED" : "NO_SUPPORTED_LOGICAL_CONTROLLER: use --list-devices for reasons");
    return *selected;
}
}
