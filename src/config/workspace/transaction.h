#pragma once
#include "core/workspace/store.h"

namespace mapper::config::workspace {
std::string transact(std::string_view request, core::workspace::Lease* store=nullptr);
}
