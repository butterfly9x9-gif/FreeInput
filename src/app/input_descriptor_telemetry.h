#pragma once
#include "app/input_field_listing.h"
#include "config/json.h"
#include <algorithm>

namespace mapper::app {
// Stdout is a line protocol. The profile JSON writer pretty-prints containers;
// literal newlines in strings are already escaped by that writer.
inline std::string input_descriptor_telemetry(const input::HidInputDescription& description) {
    config::json::Value::Array rows;
    for(const auto& row:input_field_rows("active",description))rows.push_back({row});
    auto payload=config::json::write({rows});
    std::erase(payload,'\n');
    std::erase(payload,'\r');
    return "UI_DESCRIPTOR "+payload;
}
}
