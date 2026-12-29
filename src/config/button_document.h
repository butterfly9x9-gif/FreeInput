#pragma once
#include "core/execution/program.h"
#include <string>
#include <string_view>
#include <vector>

namespace mapper::config {
// A portable, button-only document. No Orbit field names, display labels,
// platform identifiers or UI-selected device order enter the execution plan.
struct ButtonProgram {
    core::execution::Program plan;
    std::vector<std::string> buttons;
    std::vector<unsigned> usages;
    std::string document, explanation;
};
ButtonProgram compile_buttons(std::string_view json);
}
