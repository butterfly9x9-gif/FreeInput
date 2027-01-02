#include "platform/windows/hidhide/hidhide_host.h"
#include "platform/windows/hidhide/driver_snapshot.h"

#ifdef _WIN32
#define NOMINMAX
#include <Windows.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devpkey.h>
#endif

#include <algorithm>
#include <array>
#include <cwctype>
#include <ranges>
#include <sstream>
#include <thread>
#include <utility>

namespace windows_host::hidhide {
namespace {

std::wstring lowercase(std::wstring value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t character) { return static_cast<wchar_t>(std::towlower(character)); });
    return value;
}

std::wstring trim(std::wstring value)
{
    while (!value.empty() && std::iswspace(value.front())) value.erase(value.begin());
    while (!value.empty() && std::iswspace(value.back())) value.pop_back();
    return value;
}

std::wstring normalize_interface_path(const std::wstring& path)
{
    return lowercase(trim(path));
}

std::wstring normalize_windows_path(std::wstring path)
{
    path = trim(std::move(path));
    std::ranges::replace(path, L'/', L'\\');
    return lowercase(std::filesystem::path(path).lexically_normal().wstring());
}

std::optional<GamingDevice> resolve_physical_interface(const std::wstring& path)
{
#ifdef _WIN32
    if(!lowercase(path).starts_with(L"\\\\?\\hid#"))return std::nullopt;
    wchar_t instance[MAX_DEVICE_ID_LEN]{};
    ULONG bytes=sizeof(instance);DEVPROPTYPE type{};
    if(CM_Get_Device_Interface_PropertyW(path.c_str(),&DEVPKEY_Device_InstanceId,&type,
        reinterpret_cast<PBYTE>(instance),&bytes,0)!=CR_SUCCESS || type!=DEVPROP_TYPE_STRING)
        return std::nullopt;
    if(!lowercase(instance).starts_with(L"hid\\"))return std::nullopt;
    DEVINST node{};
    if(CM_Locate_DevNodeW(&node,instance,CM_LOCATE_DEVNODE_NORMAL)!=CR_SUCCESS)return std::nullopt;
    // Resolve ancestry from the exact HID interface, never by VID/PID or a
    // guessed composite parent. Only this HID instance becomes the hide target.
    for(unsigned depth=0;depth<32;++depth){
        DEVINST parent{};wchar_t parent_id[MAX_DEVICE_ID_LEN]{};
        if(CM_Get_Parent(&parent,node,0)!=CR_SUCCESS ||
           CM_Get_Device_IDW(parent,parent_id,MAX_DEVICE_ID_LEN,0)!=CR_SUCCESS)return std::nullopt;
        const auto id=lowercase(parent_id);
        if(id.starts_with(L"usb\\") || id.starts_with(L"bthenum\\") || id.starts_with(L"bthledevice\\"))
            return GamingDevice{path,instance,parent_id};
        if(id.starts_with(L"root\\") || id.starts_with(L"swd\\"))return std::nullopt;
        node=parent;
    }
#endif
    return std::nullopt;
}

std::wstring widen_ascii(const std::string& value)
{
    return std::wstring(value.begin(), value.end());
}

std::optional<std::string> json_string_field(const std::string& object, const char* name)
{
    const std::string key = std::string{"\""} + name + "\"";
    const auto key_position = object.find(key);
    if (key_position == std::string::npos) return std::nullopt;
    const auto colon = object.find(':', key_position + key.size());
    if (colon == std::string::npos) return std::nullopt;
    const auto quote = object.find('"', colon + 1);
    if (quote == std::string::npos) return std::nullopt;

    std::string value;
    bool escaped = false;
    for (std::size_t index = quote + 1; index < object.size(); ++index) {
        const char character = object[index];
        if (escaped) {
            if (character == 'n') value.push_back('\n');
            else if (character == 'r') value.push_back('\r');
            else if (character == 't') value.push_back('\t');
            else value.push_back(character);
            escaped = false;
        } else if (character == '\\') {
            escaped = true;
        } else if (character == '"') {
            return value;
        } else {
            value.push_back(character);
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> json_object_end(const std::string& text, std::size_t object_start)
{
    std::size_t depth = 0;
    bool quoted = false;
    bool escaped = false;
    for (std::size_t index = object_start; index < text.size(); ++index) {
        const char character = text[index];
        if (quoted) {
            if (escaped) escaped = false;
            else if (character == '\\') escaped = true;
            else if (character == '"') quoted = false;
            continue;
        }
        if (character == '"') quoted = true;
        else if (character == '{') ++depth;
        else if (character == '}' && --depth == 0) return index;
    }
    return std::nullopt;
}

std::vector<GamingDevice> parse_gaming_devices(const std::string& text)
{
    std::vector<GamingDevice> devices;
    std::size_t position = 0;
    while (true) {
        const auto symbolic_key = text.find("\"symbolicLink\"", position);
        if (symbolic_key == std::string::npos) break;
        const auto object_start = text.rfind('{', symbolic_key);
        if (object_start == std::string::npos) break;
        const auto object_end = json_object_end(text, object_start);
        if (!object_end) break;
        const auto object = text.substr(object_start, *object_end - object_start + 1);
        const auto symbolic_link = json_string_field(object, "symbolicLink");
        const auto instance_path = json_string_field(object, "deviceInstancePath");
        if (symbolic_link && instance_path) {
            GamingDevice device;
            device.symbolic_link = widen_ascii(*symbolic_link);
            device.device_instance_path = widen_ascii(*instance_path);
            if (const auto container = json_string_field(object, "baseContainerDeviceInstancePath")) {
                device.base_container_device_instance_path = widen_ascii(*container);
            }
            devices.push_back(std::move(device));
        }
        position = *object_end + 1;
    }
    return devices;
}

std::optional<std::vector<std::wstring>> parse_cli_paths(const std::string& text, const char* verb)
{
    std::vector<std::wstring> paths;
    const std::string prefix = std::string{"--"} + verb + " \"";
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (!line.starts_with(prefix) || line.size() <= prefix.size() || line.back() != '"') return std::nullopt;
        const auto value = line.substr(prefix.size(), line.size() - prefix.size() - 1);
        if (value.find('"') != std::string::npos) return std::nullopt;
        paths.push_back(widen_ascii(value));
    }
    return paths;
}

bool contains_path(const std::vector<std::wstring>& paths, const std::wstring& wanted)
{
    const auto normalized = normalize_windows_path(wanted);
    return std::ranges::any_of(paths, [&](const std::wstring& value) {
        return normalize_windows_path(value) == normalized;
    });
}

std::wstring command_detail(const wchar_t* command, const CommandResult& result)
{
    std::wstring detail = command;
    detail += L" exited with code " + std::to_wstring(result.exit_code);
    if (!result.stdout_text.empty()) detail += L"; stdout: " + widen_ascii(result.stdout_text);
    if (!result.stderr_text.empty()) detail += L"; stderr: " + widen_ascii(result.stderr_text);
    return detail;
}

std::wstring quote_windows_argument(std::wstring_view argument)
{
    const bool needs_quotes = argument.empty() ||
        std::ranges::any_of(argument, [](wchar_t character) { return std::iswspace(character) || character == L'"'; });
    if (!needs_quotes) return std::wstring(argument);

    std::wstring quoted;
    quoted.push_back(L'"');
    std::size_t backslashes = 0;
    for (const wchar_t character : argument) {
        if (character == L'\\') {
            ++backslashes;
        } else if (character == L'"') {
            quoted.append(backslashes * 2 + 1, L'\\');
            quoted.push_back(L'"');
            backslashes = 0;
        } else {
            quoted.append(backslashes, L'\\');
            quoted.push_back(character);
            backslashes = 0;
        }
    }
    quoted.append(backslashes * 2, L'\\');
    quoted.push_back(L'"');
    return quoted;
}

CommandResult unavailable_command(const std::vector<std::wstring>&)
{
    return {.exit_code = -1, .stderr_text = "HidHide command execution is unavailable on this platform"};
}

#ifdef _WIN32
CommandResult execute_process(const std::filesystem::path& executable, const std::vector<std::wstring>& arguments)
{
    std::wstring command = build_cli_command_line(executable, arguments);

    SECURITY_ATTRIBUTES attributes{.nLength = sizeof(attributes), .bInheritHandle = TRUE};
    HANDLE stdout_read = nullptr;
    HANDLE stdout_write = nullptr;
    HANDLE stderr_read = nullptr;
    HANDLE stderr_write = nullptr;
    if (!CreatePipe(&stdout_read, &stdout_write, &attributes, 0) ||
        !CreatePipe(&stderr_read, &stderr_write, &attributes, 0)) {
        if (stdout_read) CloseHandle(stdout_read);
        if (stdout_write) CloseHandle(stdout_write);
        if (stderr_read) CloseHandle(stderr_read);
        if (stderr_write) CloseHandle(stderr_write);
        return {.exit_code = -1, .stderr_text = "CreatePipe failed"};
    }
    SetHandleInformation(stdout_read, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(stderr_read, HANDLE_FLAG_INHERIT, 0);
    // The Mapper UI keeps the App's redirected stdin pipe open for Q_STOP.
    // HidHideCLI detects redirected stdin and enters script mode even with a
    // command-line verb; inheriting that live pipe makes it wait until our
    // ten-second timeout. Give this one-shot child a private immediate EOF.
    HANDLE stdin_eof = CreateFileW(L"NUL", GENERIC_READ,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   &attributes, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (stdin_eof == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        CloseHandle(stdout_read); CloseHandle(stdout_write);
        CloseHandle(stderr_read); CloseHandle(stderr_write);
        return {.exit_code = -1, .stderr_text = "opening NUL stdin failed: " + std::to_string(error)};
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = stdin_eof;
    startup.hStdOutput = stdout_write;
    startup.hStdError = stderr_write;
    PROCESS_INFORMATION process{};
    const bool created = CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                        nullptr, nullptr, &startup, &process);
    CloseHandle(stdin_eof);
    CloseHandle(stdout_write);
    CloseHandle(stderr_write);
    if (!created) {
        const auto error = GetLastError();
        CloseHandle(stdout_read);
        CloseHandle(stderr_read);
        return {.exit_code = -1, .stderr_text = "CreateProcessW failed: " + std::to_string(error)};
    }

    const auto read_output = [](HANDLE pipe) {
        std::string output;
        std::array<char, 4096> buffer{};
        DWORD read = 0;
        while (ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr) && read != 0) {
            if (output.size()<1024*1024)
                output.append(buffer.data(),std::min<std::size_t>(read,1024*1024-output.size()));
        }
        CloseHandle(pipe);
        return output;
    };
    // Drain both pipes while the child runs. Waiting first can deadlock when
    // the CLI fills a redirected pipe, including during an error response.
    std::string stdout_text,stderr_text;
    std::thread stdout_thread([&] {stdout_text=read_output(stdout_read);});
    std::thread stderr_thread([&] {stderr_text=read_output(stderr_read);});
    const DWORD wait=WaitForSingleObject(process.hProcess,10000);
    if (wait!=WAIT_OBJECT_0) TerminateProcess(process.hProcess,124);
    stdout_thread.join();
    stderr_thread.join();
    DWORD exit_code = 0;
    GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return {.exit_code = wait==WAIT_OBJECT_0 ? static_cast<int>(exit_code) : -1,
            .stdout_text = std::move(stdout_text), .stderr_text = std::move(stderr_text)};
}
#endif

} // namespace

std::wstring build_cli_command_line(const std::filesystem::path& executable,
                                    const std::vector<std::wstring>& arguments)
{
    std::wstring command = quote_windows_argument(executable.wstring());
    for (std::size_t index = 0; index < arguments.size(); ++index) {
        command.push_back(L' ');
        // HidHideCLI uses its own raw command-line parser. Its command token
        // must therefore be visible as --verb rather than "--verb".
        command += index == 0 ? arguments[index] : quote_windows_argument(arguments[index]);
    }
    return command;
}

PhysicalDeviceMatch match_physical_gaming_device(const PhysicalInputIdentity& input,
                                                 const std::vector<GamingDevice>& devices)
{
    const auto input_path = normalize_interface_path(input.hid_interface_path);
    if (input_path.empty()) return {.status = MatchStatus::InvalidInput};

    std::vector<const GamingDevice*> matches;
    for (const auto& device : devices) {
        if (!device.device_instance_path.empty() && normalize_interface_path(device.symbolic_link) == input_path) {
            matches.push_back(&device);
        }
    }
    if (matches.empty()) return {.status = MatchStatus::NoMatch};
    if (matches.size() != 1) return {.status = MatchStatus::Ambiguous};
    // HidHide lists virtual gamepads too. A selected HID interface must have
    // a physical USB/Bluetooth container before any visibility change.
    const auto container = lowercase(matches.front()->base_container_device_instance_path);
    if (!(container.starts_with(L"usb\\") || container.starts_with(L"bthenum\\") ||
          container.starts_with(L"bthledevice\\")))
        return {.status = MatchStatus::InvalidInput};
    auto target=matches.front()->device_instance_path;
    if(!input.dedicated_xusb_interface.empty()){
        // Resolve the precise XUSB interface already proven by the adapter.
        // The composite USB parent can also host unrelated keyboard/audio
        // interfaces. Never hide it by following a container ID.
        wchar_t instance[MAX_DEVICE_ID_LEN]{};
        ULONG bytes=sizeof(instance);DEVPROPTYPE type{};
        if(CM_Get_Device_Interface_PropertyW(input.dedicated_xusb_interface.c_str(),&DEVPKEY_Device_InstanceId,&type,
                reinterpret_cast<PBYTE>(instance),&bytes,0)!=CR_SUCCESS || type!=DEVPROP_TYPE_STRING)
            return {.status=MatchStatus::InvalidInput};
        DEVINST node{},ancestor{};
        if(CM_Locate_DevNodeW(&node,target.data(),CM_LOCATE_DEVNODE_NORMAL)!=CR_SUCCESS ||
           CM_Locate_DevNodeW(&ancestor,instance,CM_LOCATE_DEVNODE_NORMAL)!=CR_SUCCESS)
            return {.status=MatchStatus::InvalidInput};
        bool found=false;
        for(unsigned depth=0;depth<32;++depth){
            DEVINST parent{};
            if(CM_Get_Parent(&parent,node,0)!=CR_SUCCESS)break;
            if(parent==ancestor){found=true;break;}
            node=parent;
        }
        if(!found)return {.status=MatchStatus::InvalidInput};
        target=instance;
    }
    if(!input.expected_instance.empty() && lowercase(input.expected_instance)!=lowercase(target))
        return {.status=MatchStatus::InvalidInput};
    return {.status = MatchStatus::Matched, .device_instance_path = target};
}

HidHideHost::HidHideHost(std::filesystem::path cli_path, CommandExecutor executor, PhysicalIdentityResolver resolver)
    : cli_path_(std::move(cli_path)), executor_(std::move(executor)), identity_resolver_(std::move(resolver)), executor_is_injected_(static_cast<bool>(executor_))
{
    if(!identity_resolver_)identity_resolver_=resolve_physical_interface;
    if (!executor_) {
#ifdef _WIN32
        executor_ = [path = cli_path_](const std::vector<std::wstring>& arguments) {
            return execute_process(path, arguments);
        };
#else
        executor_ = unavailable_command;
#endif
    }
}

PhysicalDeviceMatch HidHideHost::match_selected_device(const PhysicalInputIdentity& input,
                                                      const HidHideStatus& status) const
{
    const auto listed=match_physical_gaming_device(input,status.gaming_devices);
    if(listed.status!=MatchStatus::NoMatch)return listed;
    // --dev-gaming omits vendor-defined collections (including old Flydigi
    // receivers). They still have precise, independently verifiable PnP IDs.
    const auto physical=identity_resolver_(input.hid_interface_path);
    return physical?match_physical_gaming_device(input,{*physical}):listed;
}

std::filesystem::path HidHideHost::default_cli_path()
{
#ifdef _WIN32
    // Query both installation registry views; never search the working directory or PATH.
    auto read = [](HKEY key, const wchar_t* name) {
        DWORD type{}, bytes{};
        if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS ||
            (type != REG_SZ && type != REG_EXPAND_SZ) || bytes > 65536) return std::wstring{};
        std::wstring value(bytes / sizeof(wchar_t) + 1, L'\0');
        if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(value.data()), &bytes) != ERROR_SUCCESS) return std::wstring{};
        value.resize(wcslen(value.c_str()));
        if (type == REG_EXPAND_SZ) {
            std::wstring expanded(32768, L'\0');
            auto n = ExpandEnvironmentStringsW(value.c_str(), expanded.data(), static_cast<DWORD>(expanded.size()));
            if (!n || n > expanded.size()) return std::wstring{};
            expanded.resize(n - 1); return expanded;
        }
        return value;
    };
    std::vector<std::filesystem::path> roots;
    // Explicit override supports portable/custom deployments without registry metadata.
    wchar_t configured[32768];
    auto configured_length = GetEnvironmentVariableW(L"FREEINPUT_HIDHIDE_CLI", configured, 32768);
    if (configured_length && configured_length < 32768) {
        std::filesystem::path candidate(configured); std::error_code error;
        if (candidate.is_absolute() && lowercase(candidate.filename().wstring()) == L"hidhidecli.exe" && std::filesystem::is_regular_file(candidate, error)) return candidate;
        return {}; // Do not silently use a different installation when explicitly configured.
    }
    for (auto view : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
        HKEY uninstall{};
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0, KEY_READ | view, &uninstall) != ERROR_SUCCESS) continue;
        for (DWORD index = 0;; ++index) {
            wchar_t name[256]; DWORD length = 256;
            auto status = RegEnumKeyExW(uninstall, index, name, &length, nullptr, nullptr, nullptr, nullptr);
            if (status == ERROR_NO_MORE_ITEMS) break;
            if (status != ERROR_SUCCESS) continue;
            HKEY product{};
            if (RegOpenKeyExW(uninstall, name, 0, KEY_READ | view, &product) != ERROR_SUCCESS) continue;
            if ((lowercase(read(product, L"DisplayName")) == L"hidhide" || lowercase(read(product, L"DisplayName")).starts_with(L"hidhide "))) {
                auto location = read(product, L"InstallLocation");
                if (!location.empty()) roots.emplace_back(location);
            }
            RegCloseKey(product);
        }
        RegCloseKey(uninstall);
    }
    for (auto variable : {L"ProgramW6432", L"ProgramFiles", L"ProgramFiles(x86)"}) {
        wchar_t value[32768]; auto n = GetEnvironmentVariableW(variable, value, 32768);
        if (n && n < 32768) roots.push_back(std::filesystem::path(value) / L"Nefarius Software Solutions" / L"HidHide");
    }
    for (const auto& root : roots) {
        if (!root.is_absolute()) continue;
        for (const auto& candidate : {root / L"x64" / L"HidHideCLI.exe", root / L"HidHideCLI.exe"}) {
            std::error_code error;
            if (std::filesystem::is_regular_file(candidate, error)) return candidate;
        }
    }
    return {};
#else
    return {};
#endif
}

std::filesystem::path HidHideHost::current_mapper_executable_path()
{
#ifdef _WIN32
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length == path.size()) return {};
    path.resize(length);
    return path;
#else
    return {};
#endif
}

bool HidHideHost::available() const
{
    return executor_is_injected_ || (!cli_path_.empty() && std::filesystem::is_regular_file(cli_path_));
}

CommandResult HidHideHost::execute(const std::vector<std::wstring>& arguments) const
{
    if (!available()) return {.exit_code = -1, .stderr_text = "HidHideCLI.exe is not installed"};
    return executor_(arguments);
}

bool HidHideStatus::lists_application(const std::filesystem::path& executable) const
{
#ifdef _WIN32
    if(native_image_names){
        const auto image=driver_image_name(executable);
        return std::ranges::any_of(applications,[&](const auto& name){
            return CompareStringOrdinal(name.c_str(),-1,image.c_str(),-1,TRUE)==CSTR_EQUAL;
        });
    }
#endif
    return contains_path(applications,executable.wstring());
}

std::optional<HidHideStatus> HidHideHost::query_status(std::wstring* error) const
{
    if (!available()) {
        if (error) *error = L"HidHideCLI.exe is not installed";
        return std::nullopt;
    }
    auto status=query_settings(error);
    if(!status)return std::nullopt;
    // The driver handle must be closed before starting the exclusive CLI.
    const auto gaming=execute({L"--dev-gaming"});
    if(gaming.exit_code!=0){
        if(error)*error=command_detail(L"--dev-gaming",gaming);
        return std::nullopt;
    }
    status->gaming_devices=parse_gaming_devices(gaming.stdout_text);
    return status;
}

std::optional<HidHideStatus> HidHideHost::query_settings(std::wstring* error) const
{
#ifdef _WIN32
    if(!executor_is_injected_){
        try{return read_driver_snapshot();}
        catch(const std::exception&){
            if(error)*error=L"Cannot read HidHide settings. Close its configuration client and retry.";
            return std::nullopt;
        }
    }
#endif
    // An explicitly supplied command transport owns all reads and writes.
    const auto checked=[&](const wchar_t* verb) -> std::optional<CommandResult> {
        auto result=execute({verb});
        if(result.exit_code!=0) {
            if(error)*error=command_detail(verb,result);
            return std::nullopt;
        }
        return result;
    };
    const auto apps=checked(L"--app-list");if(!apps)return std::nullopt;
    const auto hidden=checked(L"--dev-list");if(!hidden)return std::nullopt;
    const auto cloak=checked(L"--cloak-state");if(!cloak)return std::nullopt;
    const auto inverse=checked(L"--inv-state");if(!inverse)return std::nullopt;
    HidHideStatus status;
    status.available = true;
    const auto applications = parse_cli_paths(apps->stdout_text, "app-reg");
    const auto hidden_devices = parse_cli_paths(hidden->stdout_text, "dev-hide");
    if (!applications || !hidden_devices) {
        if (error) *error = L"HidHide CLI returned malformed application or hidden-device list output";
        return std::nullopt;
    }
    status.applications = *applications;
    status.hidden_device_instances = *hidden_devices;
    const auto state_line=[](std::string value) {
        while(!value.empty() && (value.back()=='\r' || value.back()=='\n'))value.pop_back();
        return value;
    };
    const auto cloak_state=state_line(cloak->stdout_text);
    const auto inverse_state=state_line(inverse->stdout_text);
    if((cloak_state!="--cloak-on" && cloak_state!="--cloak-off") ||
       (inverse_state!="--inv-on" && inverse_state!="--inv-off")) {
        if(error)*error=L"HidHide CLI returned malformed cloak or inverse state output";
        return std::nullopt;
    }
    status.cloak_enabled = cloak_state=="--cloak-on";
    status.inverse_app_list_enabled = inverse_state=="--inv-on";
    return status;
}

std::optional<bool> HidHideHost::mapper_is_allowed(const std::filesystem::path& mapper_executable,
                                                    std::wstring* error) const
{
    const auto status = query_status(error);
    if (!status) return std::nullopt;
    return status->lists_application(mapper_executable);
}

ConfigurationAssessment HidHideHost::assess_configuration(const std::filesystem::path& mapper_executable,
                                                           const PhysicalInputIdentity& input) const
{
    if (!available()) return {.readiness = ConfigurationReadiness::Unavailable,
                              .detail = L"HidHideCLI.exe is not installed"};
    std::wstring error;
    const auto status = query_status(&error);
    if (!status) return {.readiness = ConfigurationReadiness::QueryFailed, .detail = error};
    if (status->inverse_app_list_enabled)
        return {.readiness = ConfigurationReadiness::UnsafeIdentity,
                .detail = L"HidHide inverse application list is active; Mapper allow-list would not grant access"};
    const auto match = match_selected_device(input, *status);
    if (match.status != MatchStatus::Matched) {
        return {.readiness = ConfigurationReadiness::UnsafeIdentity,
                .detail = L"Selected HID interface could not be verified as one physical Windows device"};
    }

    ConfigurationAssessment assessment;
    assessment.mapper_allowed = status->lists_application(mapper_executable);
    assessment.physical_device_hidden = contains_path(status->hidden_device_instances, match.device_instance_path);
    assessment.cloak_enabled = status->cloak_enabled;
    assessment.readiness = assessment.mapper_allowed && assessment.physical_device_hidden && assessment.cloak_enabled
        ? ConfigurationReadiness::Ready
        : ConfigurationReadiness::NeedsConsent;
    return assessment;
}

EnsureResult HidHideHost::ensure_mapper_allowed(const std::filesystem::path& mapper_executable)
{
    std::wstring error;
    const auto status = query_status(&error);
    const auto mapper_path = mapper_executable.wstring();
    if (!status || mapper_path.empty()) return {.detail = error.empty() ? L"Mapper executable path is empty" : error};
    if (status->inverse_app_list_enabled)
        return {.detail = L"HidHide inverse application list is active; refusing to change the allow-list"};
    if (status->lists_application(mapper_path)) return {.success = true, .ownership = EntryOwnership::External};
    // Record the exact attempted mutation before invoking the CLI. A command
    // may apply the change yet fail verification or return an error.
    mapper_owned_applications_.push_back(mapper_path);
    const auto result = execute({L"--app-reg", mapper_path});
    if (result.exit_code != 0) return {.detail = command_detail(L"HidHide --app-reg", result)};
    const auto verified = query_status(&error);
    if (!verified) {
        return {.detail = L"HidHide allow-list could not be verified after --app-reg: " + error + L"; " +
                          command_detail(L"HidHide --app-reg", result)};
    }
    if (!verified->lists_application(mapper_path)) {
        return {.detail = L"HidHide --app-reg did not satisfy its fresh --app-list postcondition: exact Mapper path still missing: " +
                          mapper_path + L"; " + command_detail(L"HidHide --app-reg", result)};
    }
    return {.success = true, .ownership = EntryOwnership::MapperOwned};
}

EnsureResult HidHideHost::ensure_physical_device_hidden(const PhysicalInputIdentity& input)
{
    std::wstring error;
    const auto status = query_status(&error);
    if (!status) return {.detail = error};
    if (status->inverse_app_list_enabled)
        return {.detail = L"HidHide inverse application list is active; refusing to hide a device"};
    const auto match = match_selected_device(input, *status);
    if (match.status != MatchStatus::Matched) return {.detail = L"Selected HID interface could not be verified as one physical Windows device"};
    if (contains_path(status->hidden_device_instances, match.device_instance_path)) {
        return {.success = true, .ownership = EntryOwnership::External};
    }
    mapper_owned_hidden_devices_.push_back(match.device_instance_path);
    const auto result = execute({L"--dev-hide", match.device_instance_path});
    if (result.exit_code != 0) return {.detail = command_detail(L"HidHide --dev-hide", result)};
    const auto verified = query_status(&error);
    if (!verified) return {.detail = L"HidHide hidden-device list could not be verified after --dev-hide: " + error};
    if (!contains_path(verified->hidden_device_instances, match.device_instance_path)) {
        return {.detail = L"HidHide --dev-hide did not satisfy its fresh --dev-list postcondition: " +
                          command_detail(L"HidHide --dev-hide", result)};
    }
    return {.success = true, .ownership = EntryOwnership::MapperOwned};
}

EnsureResult HidHideHost::ensure_cloak_enabled(const std::vector<std::wstring>& authorized_existing)
{
    std::wstring error;
    const auto status = query_status(&error);
    if (!status) return {.detail = error};
    if(status->inverse_app_list_enabled)return {.detail=L"HidHide inverse application list changed; refusing to enable global cloak"};
    if (status->cloak_enabled) return {.success = true, .ownership = EntryOwnership::External};
    // Enabling a global cloak would also newly hide every preexisting entry.
    if (std::ranges::any_of(status->hidden_device_instances,[&](const std::wstring& path) {
            return !contains_path(mapper_owned_hidden_devices_,path) && !contains_path(authorized_existing,path);
        }))
        return {.detail = L"HIDHIDE_EXISTING_DEVICES_CHANGED: existing hidden devices require fresh player confirmation; global cloak was not enabled"};
    authorized_existing_at_cloak_.clear();
    for(const auto& path:status->hidden_device_instances)
        if(!contains_path(mapper_owned_hidden_devices_,path))authorized_existing_at_cloak_.push_back(path);
    mapper_owned_cloak_ = true;
    const auto result = execute({L"--cloak-on"});
    if (result.exit_code != 0) return {.detail = command_detail(L"HidHide --cloak-on", result)};
    const auto verified = query_status(&error);
    if (!verified) return {.detail = L"HidHide cloak state could not be verified after --cloak-on: " + error};
    if (!verified->cloak_enabled) {
        return {.detail = L"HidHide --cloak-on did not satisfy its fresh --cloak-state postcondition: " +
                          command_detail(L"HidHide --cloak-on", result)};
    }
    return {.success = true, .ownership = EntryOwnership::MapperOwned};
}

RestoreResult HidHideHost::restore_owned()
{
    std::wstring error;
    auto status = query_status(&error);
    if (!status) return {.detail = L"Cannot read HidHide state before restore: " + error};
    // Only undo entries this object added. Re-read after every operation so a
    // concurrent change never turns an old snapshot into an erase command.
    for (auto it=mapper_owned_hidden_devices_.rbegin();it!=mapper_owned_hidden_devices_.rend();) {
        if (contains_path(status->hidden_device_instances,*it)) {
            const auto result=execute({L"--dev-unhide",*it});
            if (result.exit_code!=0) return {.detail=command_detail(L"HidHide --dev-unhide",result)};
            status=query_status(&error);
            if (!status || contains_path(status->hidden_device_instances,*it))
                return {.detail=L"HidHide device unhide could not be verified: " + error};
        }
        it=decltype(it){mapper_owned_hidden_devices_.erase(std::next(it).base())};
    }
    for (auto it=mapper_owned_applications_.rbegin();it!=mapper_owned_applications_.rend();) {
        if (status->lists_application(*it)) {
            const auto result=execute({L"--app-unreg",*it});
            if (result.exit_code!=0) return {.detail=command_detail(L"HidHide --app-unreg",result)};
            status=query_status(&error);
            if (!status || status->lists_application(*it))
                return {.detail=L"HidHide application unregister could not be verified: " + error};
        }
        it=decltype(it){mapper_owned_applications_.erase(std::next(it).base())};
    }
    if (mapper_owned_cloak_) {
        if(status->inverse_app_list_enabled)return {.detail=L"Global cloak left unchanged because inverse application mode changed"};
        if (std::ranges::any_of(status->hidden_device_instances,[&](const auto& path){return !contains_path(authorized_existing_at_cloak_,path);}))
            return {.detail=L"Global cloak left enabled because other hidden devices now exist"};
        if (status->cloak_enabled) {
            const auto result=execute({L"--cloak-off"});
            if (result.exit_code!=0) return {.detail=command_detail(L"HidHide --cloak-off",result)};
            status=query_status(&error);
            if (!status || status->cloak_enabled)
                return {.detail=L"HidHide cloak-off could not be verified: " + error};
        }
        mapper_owned_cloak_=false;
        authorized_existing_at_cloak_.clear();
    }
    return {.success=true};
}

const std::vector<std::wstring>& HidHideHost::mapper_owned_applications() const { return mapper_owned_applications_; }
const std::vector<std::wstring>& HidHideHost::mapper_owned_hidden_devices() const { return mapper_owned_hidden_devices_; }

} // namespace windows_host::hidhide
