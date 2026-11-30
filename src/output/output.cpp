#include "output/output.h"

namespace mapper::output {

bool deliver(const core::UnifiedOutputFrame& frame, OutputAdapter& adapter)
{
    return frame.valid && adapter.submit(frame);
}

} // namespace mapper::output
