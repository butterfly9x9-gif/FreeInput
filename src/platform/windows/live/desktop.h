#pragma once
#include "output/live/targets.h"
#include "platform/windows/output/pc_session.h"

namespace mapper::platform::windows::live {
void submit(output::DesktopApi&,mapper::output::live::DesktopEvent);
}
