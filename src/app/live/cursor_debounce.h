#pragma once
#include "core/behavior/cursor.h"
#include <cstdint>

namespace mapper::app::live {
// A new observation only moves the deadline when its value changes.
// Brief read failures during a switch must not discard a valid baseline.
class CursorDebounce {
    using State=core::behavior::Cursor;
    State stable_{},candidate_{};
    std::uint64_t due_{};
public:
    static constexpr unsigned settle_ms=30;
    State observe(std::uint64_t now_ms,State value){
        if(value!=candidate_){
            candidate_=value;
            due_=now_ms+settle_ms;
        }
        if(now_ms>=due_)stable_=candidate_;
        return stable_;
    }
    std::uint64_t next_check(std::uint64_t now_ms)const{
        return candidate_==stable_?now_ms+100:due_;
    }
};
}
