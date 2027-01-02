#pragma once
#include "config/workspace/model.h"
#include "config/orbit/parameters.h"

namespace mapper::config::workspace {
// UI rows are editable projections. Storage, history and execution continue
// to use the first-class operation/slot references understood by every client.
// Editor projection contract, also published on editor loads. Only direct
// fields of named editors have this meaning, never script parameters.
void describe_editor(Object& response);
using orbit::omit_editor_view;
bool editor_change(View path);
Value project_editor(Value document);
void collect_editor(Value& document);
void project_choices(Array&);
void collect_input(Value&,const string& port,const string& action);
}
