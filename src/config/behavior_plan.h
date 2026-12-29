#pragma once
#include "core/behavior/plan.h"
#include <string_view>
namespace mapper::config {
core::behavior::ExecutionPlan compile_behavior(std::string_view payload);
}
