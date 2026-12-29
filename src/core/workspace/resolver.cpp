#include "core/workspace/resolver.h"
#include <algorithm>
#include <stdexcept>

namespace mapper::core::workspace {
namespace {
using Matching = std::map<Id, Id>;
bool augment(const Requests& graph, const Id& row, Matching& match, Resources& seen,
             const Id& skipped = {}, const Id& blocked = {}) {
    for (const auto& key : graph.at(row)) {
        if ((row == skipped && key == blocked) || !seen.insert(key).second) continue;
        auto owner = match.find(key);
        if (owner == match.end() || augment(graph, owner->second, match, seen, skipped, blocked)) {
            match[key] = row;
            return true;
        }
    }
    return false;
}
Resources except(const Resources& options, const Resources& taken) {
    Resources result;
    for (const auto& key : options) if (!taken.contains(key)) result.insert(key);
    return result;
}
}

Decisions solve(const Requests& requests, const Resources& reserved) {
    Decisions result;
    Resources taken = reserved;
    Requests singles, graph;
    for (const auto& [row, options] : requests) {
        if (row.empty() || options.contains("")) throw std::invalid_argument("empty graph id");
        if (options.size() == 1) singles[*options.begin()].insert(row);
    }
    for (const auto& [key, rows] : singles) {
        const bool free = taken.insert(key).second;
        for (const auto& row : rows) {
            auto& d = result[row];
            d.rivals = rows;
            d.rivals.erase(row);
            if (free) d.available.insert(key);
            if (free && rows.size() == 1) d.selected = key;
        }
    }
    Matching match;
    for (const auto& [row, options] : requests) {
        if (options.size() == 1) continue;
        graph[row] = except(options, taken);
        Resources seen;
        augment(graph, row, match, seen);
    }
    // Delete each matched edge in turn. An equally large matching might
    // start with ANY previously unmatched row, not only the displaced row.
    Resources waiting;
    for (const auto& [row, _] : graph) waiting.insert(row);
    for (const auto& [_, row] : match) waiting.erase(row);
    for (const auto& [key, row] : match) {
        auto trial = match;
        trial.erase(key);
        Resources seen;
        if (augment(graph, row, trial, seen, row, key)) continue;
        if (std::any_of(waiting.begin(), waiting.end(), [&](const auto& other) {
            return augment(graph, other, trial, seen, row, key);
        })) continue;
        result[row] = {key, {key}, {}};
        taken.insert(key);
    }
    Requests users;
    for (const auto& [row, options] : graph) {
        // Rival reporting describes all contenders at the start of the solve,
        // including a row whose other edge was subsequently forced.
        for (const auto& key : options) if (!taken.contains(key)) users[key].insert(row);
        if (!result.contains(row)) result[row].available = except(options, taken);
    }
    for (const auto& [key, rows] : users) for (const auto& row : rows) {
        if (!result[row].selected.empty()) continue;
        auto& rivals = result[row].rivals;
        rivals.insert(rows.begin(), rows.end());
        rivals.erase(row);
    }
    return result;
}

std::map<Id, Allocation> allocate(const Choices& choices, const Resources& reserved) {
    std::map<Resources, Id> keys;
    Requests requests, users;
    Resources blocked, review;
    for (const auto& [row, variants] : choices) {
        auto& options = requests[row];
        for (const auto& bundle : variants) {
            if (bundle.empty()) throw std::invalid_argument("empty resource set");
            auto key = keys.try_emplace(bundle, std::to_string(keys.size())).first->second;
            options.insert(key);
            for (const auto& member : bundle) if (reserved.contains(member)) blocked.insert(key);
        }
    }
    // Partially overlapping bundles cannot safely be solved as atomic keys.
    // Identical sets still compete normally. A reserved member blocks a set.
    Requests by_member;
    for (const auto& [bundle, key] : keys) if (!blocked.contains(key))
        for (const auto& member : bundle) by_member[member].insert(key);
    for (const auto& [row, options] : requests)
        for (const auto& key : options) users[key].insert(row);
    for (const auto& [_, group] : by_member) {
        if (group.size() < 2) continue;
        Resources rows;
        for (const auto& key : group) rows.insert(users[key].begin(), users[key].end());
        if (rows.size() > 1) review.insert(rows.begin(), rows.end());
    }
    for (const auto& row : review) requests.erase(row);
    auto decisions = solve(requests, blocked);
    std::map<Id, Allocation> result;
    for (const auto& [row, variants] : choices) {
        auto& a = result[row];
        auto& d = decisions[row];
        for (size_t i = 0; i < variants.size(); ++i) {
            const auto& key = keys.at(variants[i]);
            if (review.contains(row) ? !blocked.contains(key) : d.available.contains(key))
                a.eligible.push_back(i);
        }
        a.rivals = d.rivals;
        if (review.contains(row)) a.status = Status::Review;
        else if (!d.selected.empty() && a.eligible.size() == 1) a.status = Status::Fill;
        else if (a.eligible.empty() || (d.available.size() == 1 && !d.rivals.empty())) a.status = Status::Conflict;
        else a.status = Status::Choice;
    }
    return result;
}
}
