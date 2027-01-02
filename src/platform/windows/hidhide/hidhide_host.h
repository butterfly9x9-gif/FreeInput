#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace windows_host::hidhide {

// Windows Host HID interface path of the selected physical controller.
// This is not a VID/PID or protocol-derived identity.
struct PhysicalInputIdentity {
    std::wstring hid_interface_path;
    // For the additional XInput open path only; set by the platform adapter.
    std::wstring dedicated_xusb_interface;
    std::wstring expected_instance; // pin the result used in the recovery journal

};

struct GamingDevice {
    std::wstring symbolic_link;
    std::wstring device_instance_path;
    std::wstring base_container_device_instance_path;
};
// Read-only Windows resolution for a selected vendor-defined HID collection.
using PhysicalIdentityResolver = std::function<std::optional<GamingDevice>(const std::wstring&)>;

enum class MatchStatus { Matched, NoMatch, Ambiguous, InvalidInput };

struct PhysicalDeviceMatch {
    MatchStatus status = MatchStatus::InvalidInput;
    std::wstring device_instance_path;
};

// Compares only normalized HID interface paths. It never falls back to
// VID/PID, product names, or a first matching device.
PhysicalDeviceMatch match_physical_gaming_device(const PhysicalInputIdentity& input,
                                                 const std::vector<GamingDevice>& devices);

struct CommandResult {
    int exit_code = -1;
    std::string stdout_text;
    std::string stderr_text;
};

using CommandExecutor = std::function<CommandResult(const std::vector<std::wstring>& arguments)>;

// Builds the raw command line expected by HidHideCLI's command-line parser.
// argv0 is present, the command token remains unquoted, and only value
// arguments use Windows command-line quoting.
std::wstring build_cli_command_line(const std::filesystem::path& executable,
                                    const std::vector<std::wstring>& arguments);

enum class EntryOwnership { External, MapperOwned };

struct EnsureResult {
    bool success = false;
    EntryOwnership ownership = EntryOwnership::External;
    std::wstring detail;
};

struct RestoreResult {
    bool success = false;
    std::wstring detail;
};

struct HidHideStatus {
    bool available = false;
    bool cloak_enabled = false;
    bool inverse_app_list_enabled = false;
    std::vector<std::wstring> applications;
    std::vector<std::wstring> hidden_device_instances;
    std::vector<GamingDevice> gaming_devices;
    bool native_image_names = false;
    bool lists_application(const std::filesystem::path& executable) const;
};

enum class ConfigurationReadiness { Unavailable, QueryFailed, UnsafeIdentity, Ready, NeedsConsent };

struct ConfigurationAssessment {
    ConfigurationReadiness readiness = ConfigurationReadiness::Unavailable;
    bool mapper_allowed = false;
    bool physical_device_hidden = false;
    bool cloak_enabled = false;
    std::wstring detail;
};

class HidHideHost {
public:
    // Production callers use the installed CLI path and process executor;
    // tests inject a fake executor and never invoke HidHide.
    explicit HidHideHost(std::filesystem::path cli_path = default_cli_path(),
                         CommandExecutor executor = {}, PhysicalIdentityResolver resolver = {});

    static std::filesystem::path default_cli_path();
    static std::filesystem::path current_mapper_executable_path();

    bool available() const;
    std::optional<HidHideStatus> query_status(std::wstring* error = nullptr) const;
    PhysicalDeviceMatch match_selected_device(const PhysicalInputIdentity& input,
                                              const HidHideStatus& status) const;
    std::optional<bool> mapper_is_allowed(const std::filesystem::path& mapper_executable,
                                          std::wstring* error = nullptr) const;
    ConfigurationAssessment assess_configuration(const std::filesystem::path& mapper_executable,
                                                 const PhysicalInputIdentity& input) const;
    EnsureResult ensure_mapper_allowed(const std::filesystem::path& mapper_executable);
    EnsureResult ensure_physical_device_hidden(const PhysicalInputIdentity& input);
    // Exact existing entries explicitly approved by the player for this session.
    EnsureResult ensure_cloak_enabled(const std::vector<std::wstring>& authorized_existing = {});
    // Explicit normal-stop cleanup. Each undo is exact and verified; no
    // cleanup runs from the destructor after an uncertain partial failure.
    RestoreResult restore_owned();

    // These lists contain only entries that this HidHideHost instance added.
    // No automatic cleanup is performed in this phase.
    const std::vector<std::wstring>& mapper_owned_applications() const;
    const std::vector<std::wstring>& mapper_owned_hidden_devices() const;

private:
    std::optional<HidHideStatus> query_settings(std::wstring* error) const;
    CommandResult execute(const std::vector<std::wstring>& arguments) const;

    std::filesystem::path cli_path_;
    CommandExecutor executor_;
    PhysicalIdentityResolver identity_resolver_;
    bool executor_is_injected_ = false;
    std::vector<std::wstring> mapper_owned_applications_;
    std::vector<std::wstring> mapper_owned_hidden_devices_;
    bool mapper_owned_cloak_ = false;
    std::vector<std::wstring> authorized_existing_at_cloak_;
};

} // namespace windows_host::hidhide
