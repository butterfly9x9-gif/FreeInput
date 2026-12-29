#pragma once
#include "core/execution/program.h"

namespace mapper::app::filters {
// Catalog changes affect future sessions only. Profiles contain references, never code.
core::execution::Program prepare(core::execution::Program);
std::string command(std::string_view request,const char* directory);
}
