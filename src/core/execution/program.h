#pragma once
#include "core/planning/graph.h"

namespace mapper::core::execution {
using behavior::Slot;
using behavior::Time;
using behavior::Vec;

// Only the lowering pass resolves identities. Runtime arrays have the same
// stable indices in the recorder, the preview and the execution path.
struct Subscription {
    Slot processor;
    planning::Signal type;
    std::optional<posture::Config> pose;
    geometry::Regions regions;
    unsigned swipe_mask{};
    bool restrict_contact{};
};
struct Link {
    Slot input;
    planning::Conversion conversion;
};
struct Destination {
    behavior::Route route;
    bool scalar{};
    std::vector<Link> links;
};
struct Names {
    std::vector<std::string> actions,owners,bindings,slots,targets,ports,layers;
};
struct Program {
    std::shared_ptr<const filters::Factory> custom_filters;
    Names names;
    behavior::Plan timeline;
    std::vector<behavior::Channel> processors;
    std::vector<std::pair<Slot,behavior::Source>> dependencies;
    std::vector<Subscription> subscriptions;
    std::vector<Destination> destinations;
    struct Selector {
        behavior::Source trigger;
        double enter,leave;
        bool toggle;
        std::vector<Slot> groups,peers;
    };
    std::vector<Selector> layers;
    std::vector<Slot> action_groups,action_layers;
    // Numeric domains and priorities only, computed once at lowering.
    struct Claim { Slot domain,rank; bool spatial; };
    std::vector<Claim> claims;
    Slot domain_count{};
};
Program lower(const planning::Graph&);
}
