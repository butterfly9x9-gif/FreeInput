#pragma once
#include "config/json_view.h"

namespace mapper::config::workspace {
// The OCR adapter supplies positioned cells. Parsing never invokes a screen
// capture, assumes a particular active application or writes any bindings.
json::Value table_rows(json::View command);
}
