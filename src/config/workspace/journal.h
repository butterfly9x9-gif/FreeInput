#pragma once
#include "config/workspace/model.h"

namespace mapper::config::workspace {
// Document and transport limits are independent. The envelope can also carry
// a complete pre-session history, pending choices and the bounded undo log.
inline constexpr json::Limits storage_limits{16*1024*1024,400000,48};
inline constexpr json::Limits request_limits{32*1024*1024,800000,56};
void record(Array& journal, Object transaction);
Array changes(const Value& before,const Value& after);
void apply_draft(Value& document,View edits);
void revert(Value& document,View delta);
}
