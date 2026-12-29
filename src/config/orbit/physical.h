#pragma once
#include "config/orbit/import.h"
#include "config/json_view.h"

namespace mapper::config::orbit {
// The physical report order is supplied by the protocol, never by the
// order in which controls happen to appear on a board.
struct Physical {
    std::string key,driver;
    int vendor{},product{};
    unsigned buttons{},axes{},hats{},contacts{};
    bool gyro{},accel{};
};
SourceLayout describe(const Physical&);
SourceLayout read_physical(json::View);
// An untagged profile accepts the current source. Tagged profiles may be
// edited offline, but a different device cannot supply their capabilities.
const char* source_mismatch(json::View profile,const SourceLayout&);
}
