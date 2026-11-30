#pragma once
#include <filesystem>
#include <string>

namespace mapper::platform::windows::output::sdk {
struct DeploymentBinding {
    std::wstring main_inf;
    std::wstring xusb_inf;
};
struct DeploymentPreflight {
    bool ready{};
    DeploymentBinding binding;
    std::string reason;
};
// Read-only: compare finalized INF/CAT/DLL bytes with their actual Driver
// Store counterparts. A published INF name alone is never accepted.
DeploymentPreflight check_deployment(const std::filesystem::path& finalized,bool require_xusb=true);
}
