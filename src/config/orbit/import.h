#pragma once
#include "core/planning/graph.h"
#include <string_view>
#include "config/json.h"

namespace mapper::config::orbit {
// Read-only, offline compilation. UI metadata and migration diagnostics live
// beside the graph. No runtime start, device writer or persistence is exposed.
struct Review {
    core::planning::Compilation compilation;
    std::string device;
    std::map<std::string,std::string> names;
    std::map<std::string,std::vector<core::planning::Issue>> notes;
    // Branch diagnostics retain the original issue and its scope even when
    // no executable action survives. They are not base-action rejections.
    struct LayerDiagnostic {
        std::string layer,label,action;
        core::planning::Issue issue;
        enum class Kind { Note, Rejected, Unavailable } kind;
    };
    std::vector<LayerDiagnostic> layer_diagnostics;
    std::map<std::string,std::string> fields;
    // Source ports admitted to each candidate, before expanding any
    // operation into slots. Consumers must also check graph membership.
    // Copy the effective references while the exact branch that was
    // compiled still exists. Never reconstruct a receipt from editor rows.
    struct Port { std::string name; bool needs_gravity; json::Value settings; std::string owner; };
    struct Ports { std::vector<Port> inputs,outputs; bool implicit{}; };
    using Admitted=std::map<std::string,Ports>;
    // Resolved fallback routes are part of the same inspection as the execution graph.
    json::Value::Object pad_routes;
    Admitted admitted;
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
