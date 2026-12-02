#pragma once
#include "output/wait_signal.h"
#include <memory>
namespace mapper::platform::windows {
std::shared_ptr<mapper::output::WaitSignal> make_output_precision_wait();
}
