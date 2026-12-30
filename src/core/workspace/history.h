#pragma once
#include <algorithm>
#include <set>
#include <string>
#include <vector>
#include <utility>

namespace mapper::core::workspace {
// A base-layer receipt has the empty name. No names means the origin is
// unknown (legacy history or an explicit library suggestion).
using Origins = std::set<std::string>;

// Apply a preference only inside a set that is already safe to use. The
// indices always refer to the original collection, including manual recall.
template<class Matches>
void prefer_matching(std::vector<size_t>& indices, Matches matches) {
    if (std::any_of(indices.begin(),indices.end(),matches))
        std::erase_if(indices,[&](size_t i){return !matches(i);});
}

// Equality belongs to the setting itself, not to where it was used. Keep
// its origin set attached across reordering, deduplication and live edits.
template<class T>
class History {
public:
    struct Entry { T value; Origins origins; };
private:
    std::vector<Entry> entries_;
public:
    const auto& entries() const { return entries_; }
    const T& at(size_t i) const { return entries_.at(i).value; }
    bool empty() const { return entries_.empty(); }
    bool contains(const T& item) const { return std::ranges::find(entries_,item,&Entry::value)!=entries_.end(); }
    void import(T item, Origins origins={}) {
        auto it=std::ranges::find(entries_,item,&Entry::value);
        if (it==entries_.end()) entries_.push_back({std::move(item),std::move(origins)});
        else it->origins.merge(origins);
    }
    void remember(T item, const std::string& origin) {
        Entry next{std::move(item),{origin}};
        auto it=std::ranges::find(entries_,next.value,&Entry::value);
        if (it!=entries_.end()) {
            auto& existing=*it;
            next.origins.merge(existing.origins);
            if (it==entries_.begin()) { existing=std::move(next); return; }
            entries_.erase(it);
        }
        if (!entries_.empty()) std::swap(next,entries_.front());
        entries_.push_back(std::move(next));
    }
    std::vector<size_t> preferred(const std::string& origin) const {
        std::vector<size_t> indices;
        for(size_t i=0;i<entries_.size();++i) indices.push_back(i);
        prefer_matching(indices,[&](size_t i){return entries_[i].origins.contains(origin);});
        return indices;
    }
};
}
