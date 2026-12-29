#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

namespace mapper::core::workspace {
using Id = std::string;
using Resources = std::set<Id>;
using Requests = std::map<Id, Resources>;
struct Decision {
    Id selected;
    Resources available, rivals;
};
using Decisions = std::map<Id, Decision>;

// The graph contains resources, not parameter variants. Equal claims are never
// broken by the order in which actions were added to a document.
Decisions solve(const Requests&, const Resources& reserved);

// A choice can require several resources (e.g. the four keys in a group).
// The returned indices address the caller's unmodified choices.
using Choices = std::map<Id, std::vector<Resources>>;
enum class Status { Fill, Choice, Conflict, Review };
struct Allocation {
    Status status{};
    std::vector<size_t> eligible;
    Resources rivals;
};
std::map<Id, Allocation> allocate(const Choices&, const Resources& reserved);
}
