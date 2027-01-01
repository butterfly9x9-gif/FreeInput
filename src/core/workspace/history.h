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

// Empty provenance predates layers. Only the base library owns such records.
inline bool belongs(const Origins& origins,const std::string& key) {
    return origins.empty()?key.empty():origins.contains(key);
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
        else {
            if(origins.empty()!=it->origins.empty())it->origins.insert("");
            it->origins.merge(origins);
        }
    }
    void remember(T item, const std::string& origin) {
        Entry next{std::move(item),{origin}};
        auto it=std::ranges::find(entries_,next.value,&Entry::value);
        if (it!=entries_.end()) {
            auto& existing=*it;
            if(existing.origins.empty())next.origins.insert("");
            next.origins.merge(existing.origins);
            if (it==entries_.begin()) { existing=std::move(next); return; }
            entries_.erase(it);
        }
        if (!entries_.empty()) std::swap(next,entries_.front());
        entries_.push_back(std::move(next));
    }
    bool available(const std::string& key) const {
        return std::ranges::any_of(entries_,[&](const auto& e){return belongs(e.origins,key);});
    }
    std::vector<size_t> local(const std::string& key) const {
        std::vector<size_t> indices;
        for(size_t i=0;i<entries_.size();++i)
            if(belongs(entries_[i].origins,key))indices.push_back(i);
        return indices;
    }
    void forget(const std::string& key) {
        for(auto it=entries_.begin();it!=entries_.end();){
            if(!belongs(it->origins,key)){++it;continue;}
            it->origins.erase(key);
            if(it->origins.empty())it=entries_.erase(it);
            else ++it;
        }
    }
};
}
