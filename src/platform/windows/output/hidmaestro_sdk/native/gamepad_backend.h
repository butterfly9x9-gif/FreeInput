#pragma once
#include "platform/windows/output/pc_session.h"
#include "persona_profile.h"
#include <filesystem>
#include <memory>

namespace mapper::platform::windows::output::sdk {
// Construction is inert. open() performs read-only deployment verification
// before creating either IPC or a software device.
std::shared_ptr<GamepadApi> make_hidmaestro_gamepad_api(
    Persona persona, std::filesystem::path finalized_package);
}
