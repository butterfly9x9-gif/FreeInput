#pragma once
#include "config/workspace/model.h"

namespace mapper::config::workspace {
// UI rows are editable projections. Storage, history and execution continue
// to use the first-class operation/slot references understood by every client.
Value project_editor(Value document);
void collect_editor(Value& document);
void project_choices(Array&);
}
