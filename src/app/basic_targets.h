#pragma once
#include "core/core.h"

namespace mapper::app {
// The same compiled-plan target selection is used by the App, read-only
// validation, and offline tests. Disabled bindings never own output fields.
std::vector<core::HidOutputValue> required_targets(const core::CompiledPlan& plan);
}
