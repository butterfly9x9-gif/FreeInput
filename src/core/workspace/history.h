#pragma once
#include <algorithm>
#include <vector>

namespace mapper::core::workspace {
// Newest first. The codec supplies effective equality, keeping this policy
// independent of how a client represents settings or persistent identifiers.
template<class T>
class History {
    std::vector<T> entries_;
public:
    const auto& entries() const { return entries_; }
    bool empty() const { return entries_.empty(); }
    bool contains(const T& item) const {
        return std::find(entries_.begin(), entries_.end(), item) != entries_.end();
    }
    void import(const T& item) {
        if (!contains(item)) entries_.push_back(item);
    }
    void remember(const T& item) {
        if (entries_.empty()) { entries_.push_back(item); return; }
        T previous = std::move(entries_.front());
        entries_.front() = item;
        if (item == previous) return;
        std::erase_if(entries_, [&](const T& old) { return &old != &entries_.front() && old == item; });
        entries_.push_back(std::move(previous));
    }
};
}
