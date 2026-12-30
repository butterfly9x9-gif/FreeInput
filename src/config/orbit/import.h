#pragma once
#include "core/planning/graph.h"
#include <string_view>

namespace mapper::config::orbit {
// Read-only, offline compilation. UI metadata and migration diagnostics live
// beside the graph. No runtime start, device writer or persistence is exposed.
struct Review {
    core::planning::Compilation compilation;
    std::string device;
    std::map<std::string,std::string> names;
    std::map<std::string,std::vector<core::planning::Issue>> notes;
    std::map<std::string,std::string> fields;
    // Source ports admitted to each candidate, before expanding any
    // operation into slots. Consumers must also check graph membership.
    struct Port { std::string name; bool needs_gravity; };
    using Admitted=std::map<std::string,std::vector<Port>>;
    Admitted input_ports;
    std::map<std::string,Admitted> layer_ports;
    // Display names never participate in resource identity or routing.
    std::map<std::string,std::string> labels;
};
struct SourceLayout {
    std::string key,signature,kind;
    std::vector<std::string> buttons,ports;
    bool gyro{};
    int contacts{};
    bool accel{};
};
Review inspect(std::string_view document,const SourceLayout* source=nullptr);
std::string explain(const Review&);
}
