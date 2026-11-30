#pragma once

#include "contracts/output_frame.h"

namespace mapper::output {

struct OutputAdapter {
    virtual ~OutputAdapter() = default;
    virtual bool submit(const core::UnifiedOutputFrame&) = 0;
};

bool deliver(const core::UnifiedOutputFrame& frame, OutputAdapter& adapter);

} // namespace mapper::output
