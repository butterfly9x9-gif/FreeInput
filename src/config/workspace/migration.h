#pragma once
#include "config/workspace/model.h"

namespace mapper::config::workspace {
void upgrade_output(const string& port,Value& data);
void upgrade_choices(Array& pending);
Array upgrade_parameters(Value& document);
// Read-only conversion of the previous editor's schema-1 envelope.
Value migrate(View envelope);
}
