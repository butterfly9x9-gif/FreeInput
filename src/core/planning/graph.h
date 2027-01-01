#pragma once
#include "core/behavior/plan.h"
#include "core/planning/conversion.h"
#include <map>
#include <string>

namespace mapper::core::planning {
using std::string;
enum class Operation { Direct, Gestures, Ranges, Sectors, Posture };

// The unit of shared processing. No editor document, display label or history
// is retained. A direct binding always owns a private processor.
struct Processor {
    string owner,endpoint;
    Operation operation{};
    behavior::Channel channel;
    std::vector<string> dependencies;
};

struct Input {
    string binding,slot;
    std::shared_ptr<const Processor> processor;
    Signal signal{};
    behavior::Input rule{};
    std::vector<string> members;
    std::optional<behavior::Motion::GestureRule> pose;
    std::optional<geometry::Region> region;
    std::vector<behavior::Source> member_sources;
    unsigned swipe_mask{};
};
struct Output {
    string binding,endpoint;
    std::vector<string> resources;
    Transfer transfer{};
    behavior::Route route;
    behavior::Output effect{};
    bool scalar{};
};
struct Edge {
    size_t input,output;
    Conversion conversion;
};
struct Action {
    string id;
    std::vector<Input> inputs;
    std::vector<Output> outputs;
    std::vector<Edge> edges;
    unsigned layer{};
};
// Index zero always denotes the base. Rules are ordered highest priority first.
struct Layer {
    string id,label;
    struct Trigger {
        string endpoint,motion_owner;
        behavior::ConditionSource condition;
    };
    std::vector<Trigger> triggers;
    // Only admitted actions may override. A deliberate mute has no action.
    std::vector<string> overrides,disabled;
    // Recompiled neighbours of a shared operation keep base priority.
    std::vector<string> peers;
};
struct Graph {
    string profile;
    std::vector<Action> actions;
    std::map<string,std::shared_ptr<const Processor>> processors;
    std::vector<Layer> layers;
};
struct Issue {
    string code,field,detail;
    string reason{};
};

// Validate all pairs before admitting any part of an action. Resource collisions
// are checked across candidates, so document iteration order cannot pick a winner.
struct Compilation {
    Graph graph;
    std::map<string,Issue> rejected;
};
Compilation compile(string profile,std::vector<Action> candidates);
}
