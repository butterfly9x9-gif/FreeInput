#include "input/input_description.h"
#include "input/translator_catalog.h"
#include "platform/windows/output/hid_mouse_api.h"
#include "app/validation.h"
#include "app/input_descriptor_telemetry.h"
#include "config/json.h"
#include "app/session_control.h"
#include "input/native_state.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include "platform/windows/platform_services.h"
#include "app/windows_sources.h"
#include "app/input_field_listing.h"
#include "input/protocols/flydigi.h"
#include "input/protocols/gamesir.h"
#include "input/protocols/switch2.h"
#include "input/protocols/xbox360_wireless.h"
#include "input/generic_hid.h"
#include "input/protocols/ps5_dse.h"
#include "input/protocols/ps4.h"
#include "input/protocols/sdl_reports.h"
#include "input/protocols/switch_pro.h"
#include "input/protocols/xbox_bluetooth.h"
#include "input/protocols/xbox360_usb.h"
#include "input/protocols/xbox_gip_usb.h"
#include "platform/windows/hid_field_values.h"
#include "platform/windows/output/pc_session.h"
#include "platform/windows/output/precision_wait.h"
#include "platform/windows/output/hidmaestro_sdk/native/gamepad_backend.h"
#include "platform/windows/output/hidmaestro_sdk/native/deployment_preflight.h"
#include "platform/windows/output/hidmaestro_official/official_session.h"
#include "platform/windows/output/hidmaestro_official/feedback_router.h"
#include "app/windows_control_pipe.h"
#include "input/generic_hid.h"
#include "platform/windows/hidhide/hidhide_host.h"
#include "platform/windows/logical_identity.h"
#include "platform/windows/cadence_cache.h"
#include <atomic>
#include <algorithm>
#include <csignal>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <conio.h>
#include <cstdlib>
#include <memory>
#include <numbers>
#include <cmath>
#include <iterator>

namespace {
mapper::app::SessionControl control;
const char* bus_name(mapper::input::Bus bus) noexcept {
    switch(bus) {
    case mapper::input::Bus::Usb:return "USB";
    case mapper::input::Bus::Bluetooth:return "BLUETOOTH";
    case mapper::input::Bus::Other:return "OTHER";
    default:return "UNKNOWN";
    }
}
void interrupt(int) {control.request(mapper::app::StopRequest::Interrupt);}
BOOL WINAPI console_control(DWORD event) {
    if(event!=CTRL_C_EVENT && event!=CTRL_BREAK_EVENT)return FALSE;
    control.request(mapper::app::StopRequest::Interrupt);return TRUE;
}
unsigned number(const std::string& s,int base) {
    std::size_t used{};const auto n=std::stoul(s,&used,base);
    if(used!=s.size() || n>65535 || s.empty() || s[0]=='-') throw std::invalid_argument("invalid number");
    return static_cast<unsigned>(n);
}
mapper::core::quaternion_motion::Config load_quaternion_candidate(const std::filesystem::path& path) {
    using namespace mapper;
    std::ifstream file(path,std::ios::binary);
    if(!file)throw std::invalid_argument("cannot open Quaternion candidate configuration");
    const std::string source(std::istreambuf_iterator<char>{file},{});
    const auto root=config::json::parse(source);
    const auto& object=std::get<config::json::Value::Object>(root.data);
    const auto& id=std::get<std::string>(object.at("id").data);
    if(id!="candidate-dse-usb" || std::get<bool>(object.at("sensor_frame_verified").data))
        throw std::invalid_argument("diagnostic configuration must identify an unverified DSE USB candidate");
    const auto& q=std::get<config::json::Value::Object>(object.at("sensor_to_body").data);
    const auto value=[](const config::json::Value& v) {
        const auto& text=std::get<config::json::Number>(v.data).text;
        std::size_t used{};const auto n=std::stod(text,&used);
        if(used!=text.size() || !std::isfinite(n))throw std::invalid_argument("invalid diagnostic numeric value");
        return n;
    };
    const auto sign=[&](const char* name){const auto n=value(object.at(name));
        if(n!=1 && n!=-1)throw std::invalid_argument("diagnostic axis sign must be +/-1");return int(n);};
    core::quaternion_motion::Config c{};c.id=1;
    c.gyro_field={0x20,0x457,1,0,{{0x20,118,0}}};
    c.accel_field={0x20,0x453,1,0,{{0x20,115,0}}};
    c.sensor_to_body={value(q.at("w")),value(q.at("x")),value(q.at("y")),value(q.at("z"))};
    const auto angle=value(object.at("max_angle_deg"))*std::numbers::pi/180.0;
    c.laser_pointer=core::quaternion_motion::Config::LaserConfig{
        core::quaternion_motion::Config::LaserConfig::Target::Joystick,angle,angle,
        sign("horizontal_sign"),sign("vertical_sign")};
    core::quaternion_motion::Pipeline::validate_candidate(c);
    return c;
}

// A journal is written before the first HidHide mutation. An unclean exit
// leaves it in place and the next opted-in session refuses to change the
// configuration. Recovery then requires inspecting HidHide's actual state;
// blindly replaying inverse commands could remove another user's entries.
class HidHideLease final {
public:
    HidHideLease() = default;
    HidHideLease(const HidHideLease&) = delete;
    HidHideLease& operator=(const HidHideLease&) = delete;
    ~HidHideLease() { if(active_) restore(); if(owns_mutex_) ReleaseMutex(mutex_); if(mutex_) CloseHandle(mutex_); }

    void start(const std::vector<mapper::app::InputEndpoint>& selected,const std::vector<std::wstring>& authorized_existing) {
        if(active_) throw std::runtime_error("HidHide lease already active");
        mutex_=CreateMutexW(nullptr,FALSE,L"Local\\MapperSelectedHidHideSession");
        if(!mutex_ || WaitForSingleObject(mutex_,0)!=WAIT_OBJECT_0)
            throw std::runtime_error("another Mapper HidHide session is active");
        owns_mutex_=true;
        if(!host_.available()) throw std::runtime_error("HidHide CLI is unavailable; no configuration changed");
        const auto mapper=windows_host::hidhide::HidHideHost::current_mapper_executable_path();
        if(mapper.empty()) throw std::runtime_error("cannot identify Mapper executable for HidHide allow-list");
        std::wstring status_error;
        const auto original=host_.query_status(&status_error);
        if(!original) {
            std::wcerr<<L"HIDHIDE_INITIAL_QUERY_FAILED detail="<<status_error
                      <<L"; no configuration changed\n"<<std::flush;
            throw std::runtime_error("cannot read initial HidHide configuration; see HIDHIDE_INITIAL_QUERY_FAILED; no configuration changed");
        }
        std::vector<windows_host::hidhide::PhysicalInputIdentity> physical;
        std::vector<std::wstring> matched_instances;
        physical.reserve(selected.size());
        for(const auto& endpoint:selected) {
            const std::string raw(mapper::app::hidhide_interface(endpoint));
            if(raw.empty())
                throw std::runtime_error("selected source has no physical HID interface for HidHide (for example an XInput native slot); select a verified physical interface before starting mapping");
            const auto length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,raw.c_str(),-1,nullptr,0);
            if(length<=1) throw std::runtime_error("invalid selected Windows HID interface identity");
            std::wstring path(static_cast<std::size_t>(length),L'\0');
            if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,raw.c_str(),-1,path.data(),length))
                throw std::runtime_error("cannot convert selected Windows HID interface identity");
            path.pop_back();
            physical.push_back({path});
            if(!endpoint.dedicated_xusb_interface.empty())physical.push_back({path,endpoint.dedicated_xusb_interface});
        }
        for(auto& identity:physical){
            const auto assessment=host_.assess_configuration(mapper,identity);
            if(assessment.readiness!=windows_host::hidhide::ConfigurationReadiness::Ready &&
               assessment.readiness!=windows_host::hidhide::ConfigurationReadiness::NeedsConsent){
                std::wcerr<<L"HIDHIDE_IDENTITY_CHECK_FAILED detail="<<assessment.detail<<L'\n'<<std::flush;
                throw std::runtime_error("HidHide selected physical interface did not pass read-only identity checks");
            }
            const auto match=host_.match_selected_device(identity,*original);
            if(match.status!=windows_host::hidhide::MatchStatus::Matched)
                throw std::runtime_error("HidHide exact selected device identity changed during preflight");
            identity.expected_instance=match.device_instance_path;
            matched_instances.push_back(match.device_instance_path);
        }
        const auto local=_wgetenv(L"LOCALAPPDATA");
        if(!local || !*local) throw std::runtime_error("LOCALAPPDATA unavailable for HidHide recovery journal");
        journal_=std::filesystem::path(local)/"Mapper"/"hidhide-active.txt";
        std::filesystem::create_directories(journal_.parent_path());
        HANDLE file=CreateFileW(journal_.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE)
            throw std::runtime_error("HidHide recovery journal already exists or cannot be created; inspect HidHide before another hidden session");
        active_=true;
        const auto utf8=[](const std::wstring& value) {
            const auto size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),nullptr,0,nullptr,nullptr);
            if(size<=0) throw std::runtime_error("cannot encode HidHide journal identity");
            std::string encoded(static_cast<std::size_t>(size),'\0');
            if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),encoded.data(),size,nullptr,nullptr))
                throw std::runtime_error("cannot encode HidHide journal identity");
            return encoded;
        };
        std::string intent="Mapper selected-device HidHide session; review actual HidHide app/device/cloak lists before manual recovery.\r\n";
        try {
            const auto app_path=mapper.wstring();
            const auto existing_app=std::ranges::any_of(original->applications,[&](const auto& item){return _wcsicmp(item.c_str(),app_path.c_str())==0;});
            intent+="mapper_executable="+utf8(app_path)+" preexisting="+(existing_app?"1":"0")+"\r\n";
            intent+=std::string("cloak_preexisting=")+(original->cloak_enabled?"1":"0")+"\r\n";
            for(std::size_t i=0;i<physical.size();++i) {
                const auto existing=std::ranges::any_of(original->hidden_device_instances,[&](const auto& item){return _wcsicmp(item.c_str(),matched_instances[i].c_str())==0;});
                intent+="selected_hid_interface="+utf8(physical[i].hid_interface_path)+"\r\n";
                intent+="hidden_device_instance="+utf8(matched_instances[i])+" preexisting="+(existing?"1":"0")+"\r\n";
            }
            for(const auto& path:original->hidden_device_instances)
                intent+="cloak_existing_device="+utf8(path)+"\r\n";
        } catch(...) {CloseHandle(file);throw;}
        DWORD written{};
        if(intent.size()>65536){CloseHandle(file);throw std::runtime_error("HidHide recovery journal exceeds supported size; no configuration changed");}
        const bool durable=WriteFile(file,intent.data(),static_cast<DWORD>(intent.size()),&written,nullptr) &&
            written==intent.size() && FlushFileBuffers(file);
        CloseHandle(file);
        if(!durable) throw std::runtime_error("HidHide recovery journal could not be flushed; no configuration changed");
        const auto allow=host_.ensure_mapper_allowed(mapper);
        if(!allow.success) {std::wcerr<<L"HIDHIDE_ALLOW_FAILED "<<allow.detail<<L'\n';throw std::runtime_error("HidHide Mapper allow-list failed");}
        for(const auto& identity:physical) {
            const auto hidden=host_.ensure_physical_device_hidden(identity);
            if(!hidden.success) {std::wcerr<<L"HIDHIDE_HIDE_FAILED "<<hidden.detail<<L'\n';throw std::runtime_error("HidHide could not confirm exact selected physical device");}
        }
        const auto cloak=host_.ensure_cloak_enabled(authorized_existing);
        if(!cloak.success) {std::wcerr<<L"HIDHIDE_CLOAK_FAILED "<<cloak.detail<<L'\n';throw std::runtime_error("HidHide cloak could not be verified");}
        std::cout<<"HIDHIDE_SESSION_READY selected_interfaces="<<selected.size()
                 <<" hidden_owned="<<host_.mapper_owned_hidden_devices().size()
                 <<" mapper_allow_owned="<<host_.mapper_owned_applications().size()
                 <<" cloak_preexisting="<<original->cloak_enabled
                 <<" journal="<<journal_.string()<<'\n'<<std::flush;
    }
    bool restore() noexcept {
        if(!active_) return true;
        const auto owned_hidden=host_.mapper_owned_hidden_devices().size();
        const auto owned_app=host_.mapper_owned_applications().size();
        const auto result=host_.restore_owned();
        if(!result.success) {
            std::wcerr<<L"HIDHIDE_RESTORE_DETAIL "<<result.detail<<L'\n';
            std::cerr<<"HIDHIDE_RESTORE_INCOMPLETE: inspect journal "<<journal_.string()<<" and HidHide configuration\n";
            return false;
        }
        std::error_code error;
        std::filesystem::remove(journal_,error);
        if(error) {
            std::cerr<<"HIDHIDE_JOURNAL_REMOVE_FAILED: "<<journal_.string()<<"\n";
            return false;
        }
        active_=false;
        std::cout<<"HIDHIDE_RESTORE_OK hidden_owned="<<owned_hidden
                 <<" mapper_allow_owned="<<owned_app<<" original_entries_preserved=1\n"<<std::flush;
        return true;
    }
private:
    windows_host::hidhide::HidHideHost host_;
    std::filesystem::path journal_;
    HANDLE mutex_{};
    bool active_{},owns_mutex_{};
};
}
int main(int argc,char** argv) {
    using namespace mapper;
    try {
        if(argc>=2 && std::string(argv[1])=="--check-hidmaestro203-targets") {
            if(argc!=5 && argc!=6)
                throw std::invalid_argument("--check-hidmaestro203-targets requires Mapping Profile, official Profile ID, Bridge DLL, and optional custom Profile directory");
            const auto document=config::ProfileDocument::load(argv[2]);
            const std::string spec=argv[3];
            const auto separator=spec.find(':');
            const int slot=separator==std::string::npos?0:static_cast<int>(number(spec.substr(0,separator),10));
            const auto id=separator==std::string::npos?spec:spec.substr(separator+1);
            if(slot>255 || id.empty())throw std::invalid_argument("invalid official target slot/Profile ID");
            auto targets=platform::windows::output::official::required_targets(document.plan());
            std::erase_if(targets,[&](const auto& target){return target.target.slot!=slot;});
            for(const auto& binding:document.plan().configuration().bindings) {
                std::cout<<"official_binding="<<binding.id<<" enabled="<<binding.enabled
                    <<" source_kind="<<int(binding.source.kind)<<" source_channel="<<binding.source.channel
                    <<" target_kind="<<int(binding.target.kind)
                    <<" target_addressed="<<bool(binding.target.hid)
                    <<" consumed="<<binding.enabled<<'\n';
            }
            auto bridge=std::make_shared<platform::windows::output::official::Bridge>(argv[4],argc==6?argv[5]:"");
            auto session=std::make_shared<platform::windows::output::official::Session>(
                bridge,id,argc==6?argv[5]:"",slot,false,targets);
            if(session->inspect()!=output::Status::Ok)
                throw std::invalid_argument("official Profile target validation failed: "+session->diagnostic());
            for(const auto& target:targets) {
                std::cout<<"official_target slot="<<target.target.slot
                    <<" kind="<<int(target.kind)<<" page="<<target.target.field.usage_page
                    <<" usage="<<target.target.field.usage
                    <<" report="<<unsigned(target.target.field.report_id)
                    <<" occurrence="<<target.target.field.occurrence<<" collection=";
                for(const auto& c:target.target.field.collection_path)
                    std::cout<<c.usage_page<<':'<<c.usage<<':'<<c.instance<<'/';
                std::cout<<" sdk_writable=1\n";
            }
            std::cout<<"OFFICIAL_TARGETS_VALIDATED count="<<targets.size()<<" no_device_opened=1\n";
            return 0;
        }
        app::ValidationRequest request;
        bool run{},serve{},m1_capture{},seconds_given{},list{},list_devices{},ui_telemetry{};
        std::optional<std::filesystem::path> quaternion_candidate_path,quaternion_trace_path;
        std::optional<std::string> device_id;
        std::optional<std::string> pair_left_id,pair_right_id;
        bool gyro_desktop{},basic_desktop{},virtual_mouse{};
        std::optional<platform::windows::output::sdk::Persona> gamepad_persona;
        std::optional<std::filesystem::path> hidmaestro_package;
        std::optional<std::filesystem::path> official_bridge,official_custom_dir;
        std::vector<std::pair<int,std::string>> official_profiles;
        bool list_official_profiles{},official_maintenance_authorized{};
        std::optional<std::string> inspect_official_profile;
        unsigned seconds=12;
        std::optional<unsigned> vid,pid,candidate;
        std::optional<std::filesystem::path> profile_path,save_path;
        std::optional<std::filesystem::path> trace_path;
        std::optional<std::filesystem::path> performance_summary_path;
        std::optional<std::filesystem::path> hid_read_diagnostic_path;
        bool hidhide_selected{};
        std::vector<std::wstring> hidhide_authorized_existing;
        bool feedback_selected{};
        bool feedback_manual{};
        std::string trace_stage="manual";
        app::InputTrace::Kind trace_kind=app::InputTrace::Kind::All;
        bool check_profile{};
        config::ProfileService profiles;
        for(int i=1;i<argc;++i) {
            const std::string a=argv[i];
            if(a=="--help") {std::cout<<"Normal startup: mapper_pc_app --serve --authorize-input-read --profile FILE\n"
                <<"--profile FILE: user Basic Controls JSON V1 (Fake unless --desktop-basic explicitly authorized)\n"
                <<"--check-profile FILE: validate without hardware; --profile FILE --save-profile FILE: atomic save without hardware\n"
                <<"During --profile runs: R reloads; during --serve Q requests normal stop (recommended with redirected logs); Ctrl+C also requests stop.\n"
                <<"--serve: long-running Basic session until Q/Ctrl+C/disconnect/failure; Fake by default\n"
                <<"Serve: no duration or cumulative counts/events budget; same single-delivery protection and output freshness. No --seconds/--run/diagnostic candidate selection.\n"
                <<"A unique supported logical controller is selected automatically.\n"
                <<"--list-devices --authorize-input-read; multiple controllers require --device ID from that list.\n"
                <<"Joy-Con pair: --pair-left ID --pair-right ID with controlled Fake --run or authorized --serve --desktop-basic; distinct Bluetooth devices only.\n"
                <<"Controlled test: --run --authorize-input-read --profile FILE --seconds 1..30 (test motion/event budgets remain active)\n"
                <<"Diagnostic selection for --run: --candidate INDEX or --vid HEX --pid HEX; --list --authorize-input-read lists interfaces.\n"
                <<"Gyro-only controlled test: --run --desktop --authorize-desktop-injection (also requires --authorize-input-read)\n"
                <<"--gyro-horizontal-sensitivity VALUE --gyro-vertical-sensitivity VALUE (counts/radian, default 2; finite >= 0)\n"
                <<"--basic-controls: typed Basic Controls Profile -> Fake Output (no Gyro)\n"
                <<"--mouse-output standard|virtual-hid: session-wide mouse backend; virtual HID also requires authorized official bridge/custom profiles (slot 255).\n"
                <<"--desktop-basic --authorize-basic-desktop-injection: REAL keyboard/mouse with owned key release; requires input authorization too\n"
                <<"--hidmaestro xbox360|ds4 --hidmaestro-package DIR --authorize-hidmaestro-output: explicitly selected virtual gamepad; requires --serve, --profile and input authorization. No deployment is performed.\n"
                <<"--hidmaestro203-bridge DLL --list-hidmaestro203-profiles: inspect the official SDK catalog without opening a device.\n"
                <<"--hidmaestro203-profile [SLOT:]ID (repeatable) --hidmaestro203-bridge DLL --authorize-hidmaestro-output --authorize-hidmaestro203-maintenance: official profile output. The SDK may install/upgrade drivers or configure GameInput; explicit authorization is required on every run.\n"
                <<"--hidmaestro203-custom-profiles DIR: load additional official SDK JSON profiles from DIR.\n"
                <<"--desktop-basic with official HIDMaestro: route keyboard/mouse bindings to Desktop; requires --authorize-basic-desktop-injection.\n"
                <<"--relative-motion-max-age-ms VALUE --digital-edge-max-age-ms VALUE (positive integer ms; defaults 8 / 100; output target policy, not a tick)\n"
                <<"--performance-summary FILE: write bounded software timing/counter summary once after session shutdown; FILE must not exist\n"
                <<"Gyro-only Desktop test: default 2 counts/radian; existing motion budget enforced; no keyboard/click bindings.\n"
                <<"Q/R are CLI controls; mapped Q/R sent to the focused launching console can also trigger them.\n"
                <<"--authorize-input-initialization: permit selected protocol's allowlisted HID/USB setup/recovery/close; requires input-read authorization; feature/control writes and driver installation remain denied.\n"
                <<"--input-trace FILE --input-trace-kind buttons|axes|touch|imu|all|capture --input-trace-stage NAME: bounded asynchronous read-only CSV; Fake Output only; refuses existing FILE.\n"
                <<"--m1-capture --seconds 1..1800 --profile FILE --input-trace FILE: bounded Fake-only diagnostic session; redirected stdin accepts STAGE NAME KIND or QUIT.\n"
                <<"--m1-capture --quaternion-candidate FILE --quaternion-trace FILE --input-trace FILE: isolated candidate with Fake output; no production Profile.\n"
                <<"--serve --profile FILE --quaternion-trace FILE: optional bounded production Quaternion anomaly CSV; file must not exist.\n"
                <<"--hid-read-diagnostic FILE: optional bounded Windows HID read timing CSV; M1 Fake-only, one selected Bluetooth Joy-Con; written after shutdown.\n"
                <<"--hidhide-selected: with explicit --device or Joy-Con Pair IDs and authorized Desktop or HIDMaestro serve; changes only selected physical devices; leaves a recovery journal on abnormal exit.\n"
                <<"--feedback-selected: one explicit supported physical motor source and one supported official target; ordinary rumble returns through the selected input transport. No other device receives feedback.\n"
                <<"Input writes otherwise denied. Normal startup never deploys or updates drivers.\n";return 0;}
            if(a=="--run") run=true;
            else if(a=="--serve") {serve=true;request.policy=app::SessionPolicy::BasicServe;}
            else if(a=="--ui-telemetry")ui_telemetry=true;
            else if(a=="--m1-capture") {m1_capture=true;request.policy=app::SessionPolicy::BasicServe;}
            else if(a=="--quaternion-candidate" || a=="--quaternion-trace") {
                if(i+1>=argc)throw std::invalid_argument("missing Quaternion diagnostic path");
                auto& path=a=="--quaternion-candidate"?quaternion_candidate_path:quaternion_trace_path;
                if(path)throw std::invalid_argument("duplicate Quaternion diagnostic path");
                path=argv[++i];
            }
            else if(a=="--profile" || a=="--check-profile" || a=="--save-profile") {
                if(i+1>=argc)throw std::invalid_argument("missing Profile file path");
                if(a=="--save-profile") {if(save_path)throw std::invalid_argument("duplicate save path");save_path=argv[++i];}
                else {if(profile_path)throw std::invalid_argument("duplicate Profile selection");profile_path=argv[++i];check_profile=a=="--check-profile";}
            }
            else if(a=="--list") list=true;
            else if(a=="--list-devices") list_devices=true;
            else if(a=="--hidhide-selected") hidhide_selected=true;
            else if(a=="--hidhide-authorize-existing-hex") {
                if(i+1>=argc || hidhide_authorized_existing.size()>=128)throw std::invalid_argument("missing or excessive HidHide consent entries");
                const std::string hex=argv[++i];
                if(hex.empty()||hex.size()>8192||hex.size()%2)throw std::invalid_argument("invalid HidHide consent encoding");
                std::string utf8;utf8.reserve(hex.size()/2);
                const auto digit=[](char c)->unsigned {if(c>='0'&&c<='9')return c-'0';if(c>='A'&&c<='F')return c-'A'+10;if(c>='a'&&c<='f')return c-'a'+10;throw std::invalid_argument("invalid HidHide consent hex");};
                for(std::size_t j=0;j<hex.size();j+=2)utf8.push_back(static_cast<char>((digit(hex[j])<<4)|digit(hex[j+1])));
                if(utf8.find_first_of(std::string("\0\r\n\"",4))!=std::string::npos)throw std::invalid_argument("invalid HidHide consent path");
                const auto count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),static_cast<int>(utf8.size()),nullptr,0);
                if(count<=0)throw std::invalid_argument("invalid HidHide consent UTF8");
                std::wstring path(count,L'\0');
                if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),static_cast<int>(utf8.size()),path.data(),count))throw std::invalid_argument("invalid HidHide consent path");
                hidhide_authorized_existing.push_back(std::move(path));
            }
            else if(a=="--feedback-selected") feedback_selected=true;
            else if(a=="--feedback-manual") feedback_manual=true;
            else if(a=="--device") {if(i+1>=argc || device_id)throw std::invalid_argument("missing/duplicate logical device ID");device_id=argv[++i];if(device_id->empty())throw std::invalid_argument("empty logical device ID");}
            else if(a=="--pair-left" || a=="--pair-right") {
                if(i+1>=argc)throw std::invalid_argument("missing paired logical device ID");
                auto& slot=a=="--pair-left" ? pair_left_id : pair_right_id;
                if(slot)throw std::invalid_argument("duplicate paired device ID");
                slot=argv[++i];if(slot->empty())throw std::invalid_argument("empty paired device ID");
            }
            else if(a=="--authorize-input-read") request.input_authorized=true;
            else if(a=="--authorize-input-initialization") request.input_initialization_authorized=true;
            else if(a=="--input-trace") {
                if(i+1>=argc || trace_path)throw std::invalid_argument("missing/duplicate input trace path");
                trace_path=argv[++i];
            }
            else if(a=="--performance-summary") {
                if(i+1>=argc || performance_summary_path)throw std::invalid_argument("missing/duplicate performance summary path");
                performance_summary_path=argv[++i];
                if(performance_summary_path->empty() || std::filesystem::exists(*performance_summary_path))
                    throw std::invalid_argument("performance summary requires a new file path");
            }
            else if(a=="--hid-read-diagnostic") {
                if(i+1>=argc || hid_read_diagnostic_path)throw std::invalid_argument("missing/duplicate HID read diagnostic path");
                hid_read_diagnostic_path=argv[++i];
            }
            else if(a=="--input-trace-stage") {
                if(i+1>=argc)throw std::invalid_argument("missing trace stage");
                trace_stage=argv[++i];
                if(trace_stage.empty() || trace_stage.size()>64 ||
                   trace_stage.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)
                    throw std::invalid_argument("trace stage must be 1..64 ASCII letters/digits/_/-");
            }
            else if(a=="--input-trace-kind") {
                if(i+1>=argc)throw std::invalid_argument("missing trace kind");
                const std::string kind=argv[++i];
                if(kind=="buttons")trace_kind=app::InputTrace::Kind::Buttons;
                else if(kind=="axes")trace_kind=app::InputTrace::Kind::Axes;
                else if(kind=="touch")trace_kind=app::InputTrace::Kind::Touch;
                else if(kind=="imu")trace_kind=app::InputTrace::Kind::Imu;
                else if(kind=="all")trace_kind=app::InputTrace::Kind::All;
                else if(kind=="capture")trace_kind=app::InputTrace::Kind::Capture;
                else throw std::invalid_argument("invalid trace kind");
            }
            else if(a=="--desktop") {request.mode=app::ValidationMode::Desktop;gyro_desktop=true;}
            else if(a=="--basic-controls") request.basic_controls=true;
            else if(a=="--mouse-output") {
                if(i+1>=argc)throw std::invalid_argument("missing mouse output mode");
                const std::string mode=argv[++i];
                if(mode!="standard"&&mode!="virtual-hid")throw std::invalid_argument("mouse output must be standard or virtual-hid");
                virtual_mouse=mode=="virtual-hid";
            }
            else if(a=="--desktop-basic") {request.mode=app::ValidationMode::Desktop;request.basic_controls=true;basic_desktop=true;}
            else if(a=="--authorize-basic-desktop-injection") request.basic_desktop_authorized=true;
            else if(a=="--authorize-desktop-injection") request.desktop_authorized=true;
            else if(a=="--hidmaestro") {
                if(i+1>=argc || gamepad_persona)throw std::invalid_argument("missing/duplicate HIDMaestro persona");
                const std::string persona=argv[++i];
                if(persona=="xbox360")gamepad_persona=platform::windows::output::sdk::Persona::Xbox360;
                else if(persona=="ds4")gamepad_persona=platform::windows::output::sdk::Persona::DualShock4;
                else throw std::invalid_argument("HIDMaestro persona must be xbox360 or ds4");
                request.mode=app::ValidationMode::Gamepad;request.basic_controls=true;
            }
            else if(a=="--hidmaestro-package") {
                if(i+1>=argc || hidmaestro_package)throw std::invalid_argument("missing/duplicate finalized HIDMaestro package");
                hidmaestro_package=argv[++i];
            }
            else if(a=="--authorize-hidmaestro-output")request.gamepad_authorized=true;
            else if(a=="--hidmaestro203-bridge") {
                if(i+1>=argc || official_bridge)throw std::invalid_argument("missing/duplicate official bridge DLL");
                official_bridge=argv[++i];
            }
            else if(a=="--hidmaestro203-profile") {
                if(i+1>=argc)throw std::invalid_argument("missing official profile ID");
                const std::string spec=argv[++i];const auto separator=spec.find(':');
                const int slot=separator==std::string::npos?0:static_cast<int>(number(spec.substr(0,separator),10));
                const auto id=separator==std::string::npos?spec:spec.substr(separator+1);
                if(slot>255 || id.empty() || official_profiles.size()>=256 ||
                   std::any_of(official_profiles.begin(),official_profiles.end(),[&](const auto& p){return p.first==slot;}))
                    throw std::invalid_argument("official output slots must be unique 0..255 with nonempty Profile IDs");
                official_profiles.emplace_back(slot,id);
                request.mode=app::ValidationMode::Gamepad;request.basic_controls=true;
            }
            else if(a=="--list-hidmaestro203-profiles")list_official_profiles=true;
            else if(a=="--inspect-hidmaestro203-profile") {
                if(i+1>=argc || inspect_official_profile)throw std::invalid_argument("missing/duplicate official Profile ID");
                inspect_official_profile=argv[++i];
            }
            else if(a=="--hidmaestro203-custom-profiles") {
                if(i+1>=argc || official_custom_dir)throw std::invalid_argument("missing/duplicate custom profile directory");
                official_custom_dir=argv[++i];
            }
            else if(a=="--authorize-hidmaestro203-maintenance")official_maintenance_authorized=true;
            else if(a=="--relative-motion-max-age-ms" || a=="--digital-edge-max-age-ms") {
                if(i+1>=argc) throw std::invalid_argument("missing output age budget");
                const auto n=number(argv[++i],10);if(!n) throw std::invalid_argument("output age budget must be positive");
                if(a=="--relative-motion-max-age-ms") request.desktop_delivery_policy.relative_motion_budget_ns=n*1'000'000ULL;
                else request.desktop_delivery_policy.digital_edge_budget_ns=n*1'000'000ULL;
            }
            else if(a=="--gyro-horizontal-sensitivity" || a=="--gyro-vertical-sensitivity") {
                if(i+1>=argc) throw std::invalid_argument("missing gyro sensitivity");
                const auto value=app::parse_gyro_sensitivity(argv[++i]);
                if(a=="--gyro-horizontal-sensitivity") request.gyro_horizontal_counts_per_radian=value;
                else request.gyro_vertical_counts_per_radian=value;
            }
            else if((a=="--vid" || a=="--pid" || a=="--candidate" || a=="--seconds") && i+1<argc) {
                const auto n=number(argv[++i],a=="--vid" || a=="--pid" ? 16 : 10);
                if(a=="--vid") vid=n;else if(a=="--pid") pid=n;else if(a=="--candidate") candidate=n;else {seconds=n;seconds_given=true;}
            } else throw std::invalid_argument("unknown/incomplete option");
        }
        if(serve && (run || seconds_given || list || list_devices || list_official_profiles || inspect_official_profile || check_profile || save_path || candidate || vid || pid || gyro_desktop ||
                     !profile_path)) throw std::invalid_argument("--serve requires --profile; conflicts with test/check/save/list/diagnostic selection/Gyro-only modes");
        if(gamepad_persona && !official_profiles.empty())throw std::invalid_argument("legacy and official HIDMaestro modes are exclusive");
        if(feedback_selected && (!serve || (!device_id && !profile_path) ||
            official_profiles.empty() || !request.input_authorized ||
            !request.input_initialization_authorized))
            throw std::invalid_argument("--feedback-selected requires an explicit physical source, official virtual profile and authorized serve");
        if(feedback_manual && !feedback_selected)
            throw std::invalid_argument("--feedback-manual requires --feedback-selected");
        if(feedback_selected && std::any_of(official_profiles.begin(),official_profiles.end(),[&](const auto& p){
            return p.second!="xbox-one-original" && p.second!="xbox-360-wired" &&
                   p.second!="dualshock-4-v2" && p.second!="dualsense-edge" &&
                   p.second!="switch-pro-source-follow" &&
                   p.second!="switch-pro" && p.second!="switch2-pro-controller-composite" &&
                   p.second!="switch2-pro-controller-composite-source-follow";}))
            throw std::invalid_argument("ordinary rumble V1 supports virtual Xbox One, Xbox 360, DS4, DSE, Switch Pro and Switch 2 only");
        request.feedback_authorized=feedback_selected;
        if(gamepad_persona.has_value()!=hidmaestro_package.has_value() ||
           (gamepad_persona && (!serve || basic_desktop || m1_capture || !request.gamepad_authorized || !request.input_authorized ||
                                hidmaestro_package->empty())) ||
           (!gamepad_persona && official_profiles.empty() && request.gamepad_authorized))
            throw std::invalid_argument("HIDMaestro requires --serve, --profile, persona, finalized package and explicit output authorization");
        if(!official_profiles.empty() && (!serve || !official_bridge || !request.gamepad_authorized ||
            !request.input_authorized || !official_maintenance_authorized || m1_capture ||
            (basic_desktop && !request.basic_desktop_authorized)))
            throw std::invalid_argument("official HIDMaestro requires serve/profile/bridge and explicit output plus SDK-maintenance authorization");
        if(basic_desktop && !official_profiles.empty()) {
            request.mode=app::ValidationMode::Gamepad;
            request.hybrid_official_desktop=true;
        }
        if(virtual_mouse&&(!serve||!basic_desktop||!request.basic_desktop_authorized||!request.input_authorized||!official_bridge||!official_custom_dir||!official_maintenance_authorized||m1_capture||
            std::any_of(official_profiles.begin(),official_profiles.end(),[](const auto& p){return p.first==255;})))
            throw std::invalid_argument("virtual mouse requires authorized desktop session, official bridge/custom profiles/maintenance and reserved slot 255");
        if((official_bridge || official_custom_dir || official_maintenance_authorized) && official_profiles.empty() && !virtual_mouse && !list_official_profiles && !inspect_official_profile)
            throw std::invalid_argument("official SDK options require a profile or catalog listing");
        if(list_official_profiles || inspect_official_profile) {
            if(!official_bridge || !official_profiles.empty() || run || serve || m1_capture || list || list_devices ||
               request.input_authorized || official_maintenance_authorized)
                throw std::invalid_argument("official catalog listing is read-only and needs only --hidmaestro203-bridge");
            const auto bridge=std::make_shared<platform::windows::output::official::Bridge>(
                *official_bridge,official_custom_dir.value_or(std::filesystem::path{}));
            const auto catalog=bridge->catalog();
            if(inspect_official_profile) {
                const auto it=std::find_if(catalog.begin(),catalog.end(),[&](const auto& p){return p.id==*inspect_official_profile;});
                if(it==catalog.end())throw std::invalid_argument("official Profile ID not found");
                const auto index=static_cast<std::size_t>(it-catalog.begin());
                input::GenericHidLayout layout;const char* error{};
                if(!input::GenericHidLayout::parse(bridge->descriptor(index),layout,&error))
                    throw std::invalid_argument(std::string("official descriptor unavailable: ")+(error?error:"unknown"));
                const auto& description=layout.description();
                std::map<std::tuple<unsigned,unsigned,unsigned,unsigned>,unsigned> instances;
                for(const auto& field:description.fields) {
                    const auto kind=field.usage_page==9 || field.usage_page==7 || field.usage_page==0x0c ? 1 :
                        field.usage_page==1 && field.usage==0x39 ? 3 : 2;
                    const auto repeated=std::count_if(description.fields.begin(),description.fields.end(),[&](const auto& other){
                        return other.usage_page==field.usage_page && other.usage==field.usage;
                    })>1;
                    const auto key=std::make_tuple(field.usage_page,field.usage,field.report_id,field.link_collection);
                    const auto occurrence=instances[key]++;
                    const bool vendor_button=field.usage_page==0xff00 && field.usage==0x21 &&
                        field.variable && !field.relative && field.bit_size==1;
                    const auto capability=vendor_button ? bridge->can_control(index,0xff00,occurrence,5) :
                        repeated?0:bridge->can_control(index,field.usage_page,field.usage,kind);
                    std::vector<std::string> collection_parts;
                    for(auto node=field.link_collection;node!=UINT16_MAX;) {
                        if(node>=description.collections.size())throw std::invalid_argument("invalid Profile Collection path");
                        const auto& c=description.collections[node];
                        collection_parts.push_back(std::to_string(c.usage_page)+":"+std::to_string(c.usage)+":"+std::to_string(c.instance));
                        node=c.parent;
                    }
                    std::reverse(collection_parts.begin(),collection_parts.end());
                    std::string collection_path;
                    for(const auto& part:collection_parts)collection_path+=(collection_path.empty()?"":"/")+part;
                    std::cout<<"field page="<<field.usage_page<<" usage="<<field.usage<<" report="<<unsigned(field.report_id)
                        <<" collection_path="<<collection_path<<" occurrence="<<occurrence
                        <<" relative="<<field.relative<<" sdk_writable="<<(capability==1)<<'\n';
                }
                return 0;
            }
            for(const auto& p:catalog)std::cout<<"official_profile="<<p.id<<" type="<<p.type
                <<" deployable="<<p.deployable<<" backend="<<p.backend<<" buttons="<<p.buttons
                <<" axes="<<p.axes<<" hat="<<p.hat<<" name="<<p.name<<'\n';
            return 0;
        }
        if(serve && !hidhide_selected)throw std::invalid_argument("Mapping requires --hidhide-selected and explicit input authorizations");
        if(!hidhide_authorized_existing.empty() && !hidhide_selected)throw std::invalid_argument("HidHide existing-device consent requires --hidhide-selected");
        if(hidhide_selected && (!serve || !((basic_desktop && request.basic_desktop_authorized) ||
                                       ((gamepad_persona || !official_profiles.empty()) && request.gamepad_authorized)) ||
            !request.input_authorized || !request.input_initialization_authorized ||
            (!device_id && !pair_left_id && !profile_path) || candidate || vid || pid))
            throw std::invalid_argument("--hidhide-selected requires explicitly selected --device or Pair IDs, authorized input initialization and Windows output serve");
        if(ui_telemetry && !serve && !m1_capture)throw std::runtime_error("UI telemetry requires an explicit input session");
        if((quaternion_candidate_path && (!quaternion_trace_path || !m1_capture || profile_path || !device_id || !trace_path ||
             !official_profiles.empty() || gamepad_persona || hidhide_selected || feedback_selected)))
            throw std::invalid_argument("Quaternion candidate requires M1 capture, one selected DSE USB, both traces, and no production output/Profile");
        if(quaternion_trace_path && !quaternion_candidate_path &&
           (!serve || !profile_path || m1_capture))
            throw std::invalid_argument("production Quaternion trace requires a Profile and an authorized serve session");
        if(m1_capture && (run || serve || !seconds_given || (!profile_path && !quaternion_candidate_path) || (!trace_path && !ui_telemetry) || list || list_devices ||
                          check_profile || save_path || candidate || vid || pid || gyro_desktop || basic_desktop ||
                          request.mode!=app::ValidationMode::Fake || seconds>1800))
            throw std::invalid_argument("--m1-capture requires --seconds 1..1800, input trace or UI telemetry, Fake Output and exactly one Profile or Quaternion candidate");
        if(quaternion_candidate_path) {
            request.quaternion_diagnostic=load_quaternion_candidate(*quaternion_candidate_path);
            if(std::filesystem::exists(*quaternion_trace_path))throw std::invalid_argument("quaternion diagnostic trace already exists");
            const auto& q=request.quaternion_diagnostic->sensor_to_body;
            std::cout<<"QUATERNION_CANDIDATE id=candidate-dse-usb UNVERIFIED=1 sensor_to_body="
                <<q.w<<','<<q.x<<','<<q.y<<','<<q.z<<" output=FAKE\n";
        }
        if(hid_read_diagnostic_path && (!m1_capture || !device_id || pair_left_id || pair_right_id ||
            hid_read_diagnostic_path->empty() || std::filesystem::exists(*hid_read_diagnostic_path)))
            throw std::invalid_argument("HID read diagnostic requires M1 capture, one --device and a new output file");
        if(profile_path) {
            profiles.reload(*profile_path,[](const auto&){});
            request.user_profile=std::make_shared<config::ProfileDocument>(*profiles.current());
            request.basic_controls=true;
            std::cout<<"PROFILE_VALIDATED id="<<request.user_profile->id()<<" name="<<request.user_profile->name()<<" schema_version=1\n";
            if(!request.user_profile->input_sources().empty() && (device_id || pair_left_id || pair_right_id))
                throw std::invalid_argument("Profile input_sources cannot be combined with --device or Joy-Con Pair selection");
            if(!check_profile && !request.user_profile->virtual_outputs().empty()) {
                const auto& configured=request.user_profile->virtual_outputs();
                if(configured.size()!=official_profiles.size() ||
                   std::any_of(configured.begin(),configured.end(),[&](const auto& target){
                       return std::none_of(official_profiles.begin(),official_profiles.end(),[&](const auto& selected){
                           return selected.first==target.slot && selected.second==target.profile_id;
                       });}))
                    throw std::invalid_argument("official virtual outputs must match Profile virtual_outputs exactly");
                for(const auto& target:platform::windows::output::official::required_targets(request.user_profile->plan()))
                    if(std::none_of(configured.begin(),configured.end(),[&](const auto& output){
                        return output.slot==target.target.slot;
                    }))throw std::invalid_argument("HID target slot not declared in Profile virtual_outputs");
            }
            if(feedback_selected && !request.user_profile->input_sources().empty() &&
               request.user_profile->feedback_routes().empty())
                throw std::invalid_argument("multi-source feedback requires explicit Profile feedback_routes");
            if(!check_profile && !request.user_profile->feedback_routes().empty() && !feedback_selected)
                throw std::invalid_argument("Profile feedback_routes require explicit --feedback-selected authorization");
            if(!check_profile)for(const auto& route:request.user_profile->feedback_routes())
                if(std::none_of(official_profiles.begin(),official_profiles.end(),
                    [&](const auto& p){return p.first==route.slot;}))
                    throw std::invalid_argument("feedback route refers to an unselected virtual slot");
        }
        if(save_path) {if(!profiles.current())throw std::invalid_argument("--save-profile requires --profile");profiles.save(*save_path);std::cout<<"PROFILE_SAVED\n";}
        if(check_profile) {if(run||list||list_devices)throw std::invalid_argument("--check-profile cannot access hardware");return 0;}
        // Authorization and syntax checked BEFORE constructing an OS discovery/backend.
        if(!run && !serve && !m1_capture && !list && !list_devices) {std::cout<<"SAFE_IDLE: no hardware access; use --help\n";return 0;}
        if(gyro_desktop && (basic_desktop || request.basic_controls)) throw std::invalid_argument("Gyro-only --desktop and Basic Controls are separate modes");
        if(request.basic_controls && request.mode==app::ValidationMode::Desktop && !basic_desktop) throw std::invalid_argument("Basic desktop requires --desktop-basic");
        if(pair_left_id.has_value()!=pair_right_id.has_value() ||
           (pair_left_id && (!(run || m1_capture || (serve && (basic_desktop || gamepad_persona || !official_profiles.empty()))) || !profile_path || !request.input_initialization_authorized ||
                             (request.mode!=app::ValidationMode::Fake && !(serve &&
                                 ((basic_desktop && request.basic_desktop_authorized) || ((gamepad_persona || !official_profiles.empty()) && request.gamepad_authorized)))) ||
                             device_id || candidate || vid || pid || list || list_devices ||
                             *pair_left_id==*pair_right_id)))
            throw std::invalid_argument("pair requires distinct --pair-left/--pair-right, --profile, input initialization authorization, and Fake Output or authorized Basic Desktop serve");
        if(trace_path && (!(run || m1_capture) || (!profile_path && !quaternion_candidate_path) || request.mode!=app::ValidationMode::Fake || list || list_devices || serve))
            throw std::invalid_argument("input trace requires controlled run or M1 capture, --profile and Fake Output only");
        if(!request.input_authorized || (request.mode==app::ValidationMode::Gamepad && !request.gamepad_authorized) ||
           (request.mode==app::ValidationMode::Desktop &&
           !(request.basic_controls ? request.basic_desktop_authorized : request.desktop_authorized))) {
            std::cerr<<"AUTHORIZATION_REQUIRED: no OS/device access performed\n";return 2;
        }
        if(seconds<1 || (!m1_capture && seconds>30) || (run && (list||list_devices)) || (list&&list_devices) || (vid.has_value()!=pid.has_value()) ||
           (candidate && vid) || (device_id && (candidate||vid))) throw std::invalid_argument("selection options conflict; duration 1..30");
        if(gamepad_persona) {
            const auto preflight=platform::windows::output::sdk::check_deployment(
                *hidmaestro_package,*gamepad_persona==platform::windows::output::sdk::Persona::Xbox360);
            if(!preflight.ready)throw std::runtime_error("HIDMaestro read-only deployment check rejected: "+preflight.reason);
        }
        HANDLE m1_input=INVALID_HANDLE_VALUE;
        if(m1_capture) {
            m1_input=GetStdHandle(STD_INPUT_HANDLE);
            if(m1_input==INVALID_HANDLE_VALUE || GetFileType(m1_input)!=FILE_TYPE_PIPE)
                throw std::invalid_argument("M1 capture requires redirected control pipe on stdin");
        }
        const HANDLE serve_input=serve ? GetStdHandle(STD_INPUT_HANDLE) : INVALID_HANDLE_VALUE;
        const bool serve_pipe=serve_input && serve_input!=INVALID_HANDLE_VALUE && GetFileType(serve_input)==FILE_TYPE_PIPE;
        std::optional<app::WindowsControlPipe> serve_control;
        if(serve_pipe)serve_control.emplace(serve_input);
        bool serve_control_error=false;
        std::signal(SIGINT,interrupt); // also retain a stop request made during initialization
        // Handle only Ctrl+C/Break. Callback just sets a lock-free request;
        // owner performs shutdown. This cannot control a parent shell's handler.
        if(!SetConsoleCtrlHandler(nullptr,FALSE) || !SetConsoleCtrlHandler(console_control,TRUE))
            throw std::runtime_error("Console stop handler registration failed");
        auto api=platform::windows::input::make_win32_hid_api();
        platform::windows::SteadyDeadlineServices clock;
        input::TranslatorCatalog translators;
        input::GenericHidDriver generic;
        input::NativeStateDriver native;
        input::ProtocolRegistry registry;
        translators.register_with(registry);
        registry.add(generic);
        registry.add(native);
        auto print_devices=[&registry](const app::LogicalSources& sources) {
            struct PairCandidate {
                std::string id, physical;
                input::ProtocolDriver::PairRole role;
                std::shared_ptr<const input::HidInputDescription> fields;
                bool hide;
                bool feedback;
            };
            std::vector<PairCandidate> pair_members;
            for(const auto& message:sources.source_diagnostics)std::cout<<"platform_input_diagnostic="<<message<<'\n';
            for(const auto& d:sources.devices) {
                std::optional<input::DeviceCapabilities> declared;
                std::shared_ptr<const input::HidInputDescription> logical;
                if(d.primary) {
                    const auto match=registry.select(sources.endpoints[*d.primary].candidate);
                    if(match.driver) {
                        const auto& endpoint=sources.endpoints[*d.primary];
                        const auto snapshot=input::inspect_input(registry,endpoint.candidate);
                        logical=snapshot.hid;
                        if(logical) {
                            declared=snapshot.capabilities;
                            declared->feedback_low_high=input::input_supports_feedback(registry,endpoint.candidate);
                        } else if(endpoint.candidate.source_kind==input::InputSourceKind::NativeState) {
                            // Native API capability query belongs to the host adapter.
                            declared=endpoint.candidate.device.capabilities;
                        }
                        const auto role=match.driver->pair_role(endpoint.candidate);
                        if(logical && !d.physical_id.empty() && d.identity.bus==input::Bus::Bluetooth &&
                           (role==input::ProtocolDriver::PairRole::JoyCon1Left ||
                            role==input::ProtocolDriver::PairRole::JoyCon1Right))
                            pair_members.push_back({d.id,d.physical_id,role,logical,!app::hidhide_interface(endpoint).empty(),declared->feedback_low_high});
                    }
                }
                std::cout<<"logical_device="<<(d.id.empty()?"UNIDENTIFIED":d.id)
                <<" vid="<<std::hex<<d.identity.vendor_id<<" pid="<<d.identity.product_id<<std::dec
                <<" usage="<<d.identity.usage_page<<':'<<d.identity.usage
                <<" bus="<<bus_name(d.identity.bus)<<" interface_number="<<unsigned(d.identity.interface_number)
                <<" interfaces="<<d.interfaces.size()<<" driver="<<d.driver_id
                <<" physical_device="<<d.physical_id<<" subdevice="<<(d.subdevice_id.empty()?"WHOLE_DEVICE":d.subdevice_id)
                <<" driver_kind=STATIC_CANDIDATE initialization=NOT_RUN"
                <<" selectable="<<d.primary.has_value()<<" reason="<<(d.rejection.empty()?"STATIC_REGISTRY_MATCH_RUNTIME_INIT_REQUIRED":d.rejection)
                <<" capabilities="<<(logical?"STANDARD_HID_DECLARED":declared?"HOST_API_DECLARED":"UNKNOWN");
                if(declared) std::cout<<" buttons="<<declared->button_count<<" axes="<<declared->axis_count
                    <<" hats="<<declared->hat_count<<" gyro="<<declared->gyro<<" accel="<<declared->accel
                    <<" touch_contacts="<<declared->touch_contacts
                    <<" feedback_low_high="<<declared->feedback_low_high;
                // Non-Sony PS4 extensions are learned from Feature 03 during
                // initialize(). A zero in the static declaration is unknown,
                // not evidence that the selected device lacks the extension.
                if(d.driver_id=="ps4-hid" && d.identity.vendor_id!=0x054c)
                    std::cout<<" extension_capabilities=INIT_REQUIRED";
                if(d.primary)std::cout<<" hidhide_candidate="<<!app::hidhide_interface(sources.endpoints[*d.primary]).empty();
                std::cout<<'\n';
                if(d.primary) {
                    const auto& candidate=sources.endpoints[*d.primary].candidate;
                    const auto* fields=logical.get();
                    if(fields)
                        for(const auto& row:app::input_field_rows(d.id,*fields))
                            std::cout<<row<<'\n';
                }
            }
            for(const auto& left:pair_members)for(const auto& right:pair_members) {
                if(left.physical==right.physical || !input::compatible_joycon_pair(left.role,right.role))continue;
                const auto fields=input::joycon_pair_description(*left.fields,*right.fields);
                if(!fields)continue;
                const auto id="pair-"+std::to_string(left.id.size())+"-"+left.id+right.id;
                std::cout<<"logical_pair="<<id<<" pair_left="<<left.id<<" pair_right="<<right.id
                         <<" driver=joycon-pair physical_device="<<id<<" subdevice=PAIR selectable=1"
                         <<" bus=BLUETOOTH capabilities=STANDARD_HID_DECLARED buttons="<<fields->buttons
                         <<" axes="<<fields->axes<<" hats="<<fields->hats<<" gyro=1 accel=1 touch_contacts=0"
                         <<" feedback_low_high="<<(left.feedback && right.feedback)<<" hidhide_candidate="<<(left.hide && right.hide)<<'\n';
                for(const auto& row:app::input_field_rows(id,*fields))std::cout<<row<<'\n';
            }
        };
        if(list_devices) {
            auto sources=app::discover_windows_logical_sources(*api,clock,registry,platform::windows::make_hidp_field_values,platform::windows::hid_physical_instance_id,platform::windows::make_win32_xinput_api(),platform::windows::input::win32_usb_companion_factory());
            print_devices(sources);return 0;
        }
        if(list) {
            platform::windows::input::WindowsHidDiscovery discovery(*api);
            std::size_t index{};
            for(const auto& c:discovery.enumerate()) std::cout<<"candidate="<<index++<<" vid="<<std::hex<<c.identity.vendor_id
                <<" pid="<<c.identity.product_id<<" usage="<<c.identity.usage_page<<':'<<c.identity.usage<<std::dec
                <<" bus="<<bus_name(c.identity.bus)<<" interface_number="<<unsigned(c.identity.interface_number)
                <<" input_bytes="<<c.hid.input_report_bytes<<" output_bytes="<<c.hid.output_report_bytes<<'\n';
            return 0;
        }
        std::ofstream session_stage_file;
        if(const auto path=std::getenv("MAPPER_SESSION_STAGE_PATH")) {
            session_stage_file.open(path,std::ios::binary|std::ios::trunc);
            if(!session_stage_file)throw std::runtime_error("cannot open requested session stage log");
        }
        const auto session_stage=[&](const char* name) {
            if(session_stage_file)session_stage_file<<name<<'\n'<<std::flush;
        };
        session_stage("STARTING_INPUT_OUTPUT");
        HidHideLease hidhide_lease;
        app::ValidationApp validation(registry,clock,{},platform::windows::make_output_precision_wait());
        platform::windows::CadenceCache cadence_cache;
        bool cadence_cache_error_logged=false;
        if(ui_telemetry)validation.session().enable_automatic_cadence(cadence_cache.values());
        std::uint64_t feedback_source{};
        std::vector<std::pair<int,std::uint64_t>> feedback_bindings;
        const bool feedback_diag=feedback_selected && std::getenv("MAPPER_FEEDBACK_DIAG")!=nullptr;
        std::atomic<unsigned> feedback_write_diag_count{};
        std::atomic<bool> feedback_stopping{};
        platform::windows::output::official::FeedbackRouter feedback_router([&](std::uint64_t source,
            const std::array<std::uint8_t,2>& strength) {
            const bool ok=validation.session().control_source(source,2,strength);
            if(!ok || (feedback_diag && (feedback_stopping.load() || feedback_write_diag_count.fetch_add(1)<16))) {
                LARGE_INTEGER tick{};QueryPerformanceCounter(&tick);
                std::cerr<<"feedback_physical_write qpc="<<tick.QuadPart<<" source="<<source<<" low="<<unsigned(strength[0])
                         <<" high="<<unsigned(strength[1])<<" success="<<ok<<'\n';
            }
            return ok;
        });
        // The user-facing Windows session must consume its public HID report;
        // legacy synthetic sessions can opt to keep their explicit fallback.

        auto hid_diagnostics = hid_read_diagnostic_path ?
            std::make_shared<platform::windows::input::HidReadDiagnostics>() : nullptr;
        if(trace_path)validation.observation()->enable_trace(*trace_path,trace_stage,trace_kind);
        if(quaternion_trace_path) {
            validation.observation()->enable_quaternion_trace(*quaternion_trace_path,!quaternion_candidate_path);
            if(!quaternion_candidate_path)validation.session().enable_quaternion_trace();
        }
        request.desktop_duration_ms=(serve || m1_capture) ? 0 : seconds*1000;
        std::shared_ptr<platform::windows::output::DesktopSession> desktop_session;
        std::shared_ptr<platform::windows::output::GamepadSession> gamepad_session;
        std::shared_ptr<platform::windows::output::official::GroupSession> official_session;
        std::shared_ptr<platform::windows::output::official::Bridge> official_sdk;
        struct FeedbackSinkGuard {
            std::shared_ptr<platform::windows::output::official::Bridge>& bridge;
            ~FeedbackSinkGuard() {if(bridge)bridge->feedback_sink(nullptr,nullptr);}
        } feedback_sink_guard{official_sdk};
        std::vector<core::HidOutputValue> official_targets;
        if(!official_profiles.empty()) {
            for(const auto& binding:request.user_profile->plan().configuration().bindings) {
                if(!binding.enabled)continue;
                const auto kind=binding.target.kind;
                if((kind==core::TargetKind::Keyboard || kind==core::TargetKind::MouseButton ||
                    kind==core::TargetKind::MouseWheel || kind==core::TargetKind::MouseMotion || kind==core::TargetKind::Action) &&
                    !request.hybrid_official_desktop)
                    throw std::invalid_argument("desktop binding requires --desktop-basic and explicit Desktop authorization");
                if(kind==core::TargetKind::Action && request.hybrid_official_desktop)
                    throw std::invalid_argument("Action binding is not supported by the Windows Desktop backend");
            }
            official_sdk=std::make_shared<platform::windows::output::official::Bridge>(
                *official_bridge,official_custom_dir.value_or(std::filesystem::path{}));
            official_targets=platform::windows::output::official::required_targets(request.user_profile->plan());
            for(const auto& field:official_targets)if(std::none_of(official_profiles.begin(),official_profiles.end(),
                [&](const auto& p){return p.first==field.target.slot;}))
                throw std::invalid_argument("binding references an unselected official virtual output slot");
        }
        const auto make_official_session=[&] {
            // Discovery has bound physical instance IDs. Subscribe before
            // SDK create exposes the virtual device to independent clients.
            // Delay motor writes until validation finishes opening input.
            if(feedback_selected) {
                if(feedback_bindings.empty())feedback_bindings.emplace_back(official_profiles.front().first,feedback_source);
                for(const auto& [slot,source]:feedback_bindings)
                    if(!feedback_router.bind(slot,source,true))throw std::runtime_error("feedback route binding failed");
                official_sdk->feedback_sink([](int slot,std::uint8_t low,std::uint8_t high,void* context) {
                    static_cast<platform::windows::output::official::FeedbackRouter*>(context)->post(slot,low,high);
                },&feedback_router);
            }
            std::vector<std::shared_ptr<platform::windows::output::official::Session>> sessions;
            for(const auto& [slot,id]:official_profiles) {
                std::vector<core::HidOutputValue> fields;
                for(const auto& field:official_targets)if(field.target.slot==slot)fields.push_back(field);
                std::string mapping_detail;
                for(const auto& binding:request.user_profile->plan().configuration().bindings) {
                    if(!binding.enabled || !binding.gyro || !binding.gyro->joystick_mapping ||
                       !binding.target.hid || binding.target.hid->slot!=slot)continue;
                    const auto& j=*binding.gyro->joystick_mapping;
                    mapping_detail="binding="+std::to_string(binding.id)+
                        " min_rad_s="+std::to_string(j.min_rad_s)+
                        " max_rad_s="+std::to_string(j.max_rad_s)+
                        " inner_radius="+std::to_string(j.inner_radius)+
                        " outer_radius="+std::to_string(j.outer_radius)+
                        " acceleration_multiplier="+std::to_string(binding.gyro->shaping.acceleration_max_multiplier);
                }
                sessions.push_back(std::make_shared<platform::windows::output::official::Session>(
                    official_sdk,id,official_custom_dir?official_custom_dir->string():"",slot,
                    official_maintenance_authorized,std::move(fields),std::move(mapping_detail)));
            }
            return std::make_shared<platform::windows::output::official::GroupSession>(std::move(sessions));
        };
        const auto make_desktop_api=[&]() -> std::shared_ptr<platform::windows::output::DesktopApi> {
            if(virtual_mouse)return platform::windows::output::make_official_hid_mouse_api(*official_bridge,*official_custom_dir,255,official_maintenance_authorized);
            return platform::windows::output::make_win32_desktop_api();
        };
        std::cout<<"mouse_output_backend="<<(virtual_mouse?"virtual-hid":"sendinput")<<'\n';
        const auto desktop_route=[&]() -> std::shared_ptr<output::SessionAdapter> {
            desktop_session=std::make_shared<platform::windows::output::DesktopSession>(
                make_desktop_api(),true);
            return desktop_session;
        };
        const auto opened=pair_left_id ? validation.start_paired_observation(request,[&] {
            auto discovered=app::discover_windows_logical_sources(*api,clock,registry,platform::windows::make_hidp_field_values,
                platform::windows::hid_physical_instance_id,platform::windows::make_win32_xinput_api(),platform::windows::input::win32_usb_companion_factory());
            print_devices(discovered);
            const auto li=input::select_logical_device(discovered.devices,pair_left_id);
            const auto ri=input::select_logical_device(discovered.devices,pair_right_id);
            const auto& left=discovered.devices[li];const auto& right=discovered.devices[ri];
            if(li==ri || !left.primary || !right.primary || left.physical_id.empty() ||
               left.physical_id==right.physical_id ||
               left.driver_id!="switch-joycon-left-bt" || right.driver_id!="switch-joycon-right-bt" ||
               left.identity.bus!=input::Bus::Bluetooth || right.identity.bus!=input::Bus::Bluetooth)
                throw std::invalid_argument("pair requires distinct physical Bluetooth Joy-Con 1 left/right protocol candidates");
            std::cout<<"selected_pair_left="<<left.id<<" selected_pair_right="<<right.id
                <<" pair_policy=EXPLICIT_DISTINCT_PHYSICAL_PROTOCOL_ROLES\n";
            std::vector<app::InputEndpoint> selected;
            selected.push_back(std::move(discovered.endpoints[*left.primary]));
            selected.push_back(std::move(discovered.endpoints[*right.primary]));
            feedback_source=std::max(selected[0].instance,selected[1].instance)+1;
            if(hidhide_selected)hidhide_lease.start(selected,hidhide_authorized_existing);
            return selected;
        },[&]() -> std::shared_ptr<output::SessionAdapter> {
            if(!official_profiles.empty()) {
                official_session=make_official_session();
                return official_session;
            }
            if(gamepad_persona) {
                gamepad_session=std::make_shared<platform::windows::output::GamepadSession>(
                    platform::windows::output::sdk::make_hidmaestro_gamepad_api(*gamepad_persona,*hidmaestro_package));
                return gamepad_session;
            }
            desktop_session=std::make_shared<platform::windows::output::DesktopSession>(make_desktop_api(),true);
            return desktop_session;
        },request.hybrid_official_desktop ? app::ValidationApp::DesktopFactory(desktop_route) : app::ValidationApp::DesktopFactory{}) : validation.start(request,[&] {
            if(request.user_profile && !request.user_profile->input_sources().empty()) {
                auto discovered=app::discover_windows_logical_sources(*api,clock,registry,
                    platform::windows::make_hidp_field_values,platform::windows::hid_physical_instance_id,
                    platform::windows::make_win32_xinput_api(),platform::windows::input::win32_usb_companion_factory());
                print_devices(discovered);
                std::vector<app::InputEndpoint> selected;
                for(const auto& wanted:request.user_profile->input_sources()) {
                    const auto matches=std::count_if(discovered.devices.begin(),discovered.devices.end(),
                        [&](const auto& logical){return logical.physical_id==wanted.physical_id &&
                            logical.driver_id==wanted.driver && logical.primary.has_value();});
                    if(matches!=1)throw std::invalid_argument("Profile physical source not uniquely available: "+wanted.physical_id+
                        " driver="+wanted.driver);
                    const auto& logical=*std::find_if(discovered.devices.begin(),discovered.devices.end(),
                        [&](const auto& d){return d.physical_id==wanted.physical_id && d.driver_id==wanted.driver && d.primary;});
                    auto endpoint=std::move(discovered.endpoints[*logical.primary]);
                    endpoint.instance=wanted.instance;
                    std::cout<<"selected_profile_source_instance="<<wanted.instance
                        <<" physical_device="<<wanted.physical_id<<" driver="<<wanted.driver<<'\n';
                    selected.push_back(std::move(endpoint));
                }
                if(feedback_selected)for(const auto& route:request.user_profile->feedback_routes()) {
                    const auto it=std::find_if(selected.begin(),selected.end(),
                        [&](const auto& e){return e.instance==route.source_instance;});
                    if(it==selected.end() || !input::input_supports_feedback(registry,it->candidate))
                        throw std::invalid_argument("feedback route source lacks the selected physical low/high motor executor");
                    feedback_bindings.emplace_back(route.slot,route.source_instance);
                }
                if(hidhide_selected)hidhide_lease.start(selected,hidhide_authorized_existing);
                return selected;
            }
            if(!candidate && !vid) {
                auto discovered=app::discover_windows_logical_sources(*api,clock,registry,platform::windows::make_hidp_field_values,platform::windows::hid_physical_instance_id,platform::windows::make_win32_xinput_api(),platform::windows::input::win32_usb_companion_factory());
                print_devices(discovered);
                const auto chosen=input::select_logical_device(discovered.devices,device_id);
                const auto& logical=discovered.devices[chosen];
                if(hid_diagnostics && (logical.identity.bus!=input::Bus::Bluetooth ||
                   (logical.driver_id!="switch-joycon-left-bt" &&
                    logical.driver_id!="switch-joycon-right-bt")))
                    throw std::invalid_argument("HID read diagnostic requires a Bluetooth Joy-Con 1 protocol candidate");
                if(quaternion_candidate_path && (logical.driver_id!="ps5-wired-dualsense-edge" ||
                   logical.identity.vendor_id!=0x054c || logical.identity.product_id!=0x0df2 ||
                   logical.identity.bus!=input::Bus::Usb))
                    throw std::invalid_argument("Quaternion diagnostic requires the selected physical DSE USB");
                std::cout<<"selected_logical_device="<<logical.id<<" authoritative_protocol_candidate="<<logical.driver_id
                    <<" reconnect_policy=STOP_AND_EXPLICIT_RESTART_ID_REVALIDATED profile_recompiled=1\n";
                std::vector<app::InputEndpoint> selected;
                selected.push_back(std::move(discovered.endpoints[*logical.primary]));
                if(feedback_selected) {
                    if(!input::input_supports_feedback(registry,selected.front().candidate))
                        throw std::invalid_argument("selected physical source lacks the low/high motor executor");
                    feedback_source=selected.front().instance;
                }
                if(hidhide_selected)hidhide_lease.start(selected,hidhide_authorized_existing);
                if(hid_diagnostics) {
                    const auto hid=std::dynamic_pointer_cast<platform::windows::input::WindowsHidTransport>(selected.front().transport);
                    if(!hid)throw std::invalid_argument("HID read diagnostic requires the native Windows HID transport");
                    hid->set_read_diagnostics(hid_diagnostics);
                }
                return selected;
            }
            auto sources=app::discover_windows_sources(*api,clock,platform::windows::make_hidp_field_values,
                [&](const input::DeviceCandidate& c,std::size_t index) {
                    return candidate ? index==*candidate : c.identity.vendor_id==*vid && c.identity.product_id==*pid;
                });
            if(sources.size()!=1) {std::cerr<<"SELECTION_REQUIRES_EXACTLY_ONE_INTERFACE: use --list and --candidate\n";return std::vector<app::InputEndpoint>{};}
            const auto match=registry.select(sources.front().candidate);
            if(!registry.subdevice_id(sources.front().candidate).empty())
                sources.front().candidate.physical_id=platform::windows::hid_physical_instance_id(sources.front().candidate.device.locator);
            if(match.status==input::MatchStatus::Matched && match.driver &&
               (match.driver->required_capabilities() & input::capability(input::TransportCapability::UsbBulkIo)))
                sources.front().transport=platform::windows::input::with_usb_companion(sources.front().transport,
                    platform::windows::input::win32_usb_companion_factory());
            std::cout<<"static_registry_candidate="<<(match.driver ? match.driver->id() : "UNMATCHED")<<" instance="<<sources.front().instance<<'\n';
            return sources;
        },[&]() -> std::shared_ptr<output::SessionAdapter> {
            if(!official_profiles.empty()) {
                official_session=make_official_session();
                return official_session;
            }
            if(gamepad_persona) {
                gamepad_session=std::make_shared<platform::windows::output::GamepadSession>(
                    platform::windows::output::sdk::make_hidmaestro_gamepad_api(*gamepad_persona,*hidmaestro_package));
                return gamepad_session;
            }
            desktop_session=std::make_shared<platform::windows::output::DesktopSession>(make_desktop_api(),request.basic_controls);
            return desktop_session;
        },request.hybrid_official_desktop ? app::ValidationApp::DesktopFactory(desktop_route) : app::ValidationApp::DesktopFactory{});
        if(opened!=output::Status::Ok) {session_stage("INITIALIZATION_FAILED");if(feedback_selected) {
                official_sdk->feedback_sink(nullptr,nullptr);
                feedback_router.stop();
            }
            const auto trace=validation.observation()->close_trace();
            const auto quaternion_trace=validation.observation()->close_quaternion_trace();
            if(quaternion_trace_path)std::cout<<"quaternion_trace_recorded="<<quaternion_trace.recorded
                <<" quaternion_trace_dropped="<<quaternion_trace.dropped
                <<" quaternion_trace_write_failed="<<quaternion_trace.write_failed<<'\n';
            if(hidhide_selected && !hidhide_lease.restore()) std::cerr<<"HIDHIDE_RESTORE_REQUIRED\n";
            if(hid_diagnostics && !hid_diagnostics->write_csv(*hid_read_diagnostic_path))
                std::cerr<<"HID_READ_DIAGNOSTIC_WRITE_FAILED\n";
            std::cout<<"input_trace_recorded="<<trace.recorded<<" input_trace_dropped="<<trace.dropped<<" input_trace_write_failed="<<trace.write_failed<<'\n';
            std::cerr<<"INITIALIZATION_FAILED status="<<static_cast<int>(opened)
            <<" input_lifecycle_authorized="<<request.input_initialization_authorized<<" no automatic repair\n";
            if(request.hybrid_official_desktop)std::cerr<<"HYBRID_OUTPUT_ROUTES target=1 backend=HIDMaestro target=2 backend=Desktop\n";
            if(!validation.session().output_start_diagnostic().empty())
                std::cerr<<"OUTPUT_INITIALIZATION_DETAIL "<<validation.session().output_start_diagnostic()<<'\n';
            if(gamepad_session)std::cerr<<"HIDMAESTRO_INITIALIZATION_DETAIL "<<gamepad_session->diagnostic()<<'\n';
            if(official_session)std::cerr<<"HIDMAESTRO203_INITIALIZATION_DETAIL "<<official_session->diagnostic()<<'\n';
            const auto detail=validation.session().stats().input_initialization_diagnostic;
            std::cout<<"input_initialization_diagnostic="<<(detail.empty()?"UNAVAILABLE_BEFORE_PROTOCOL_INITIALIZE":detail)<<'\n';
            std::cout.flush();validation.observation()->print(std::cout);return 3;}
        if(feedback_selected) {
            feedback_router.input_ready();
            for(const auto& [slot,source]:feedback_bindings) {
                std::cout<<"FEEDBACK_ROUTE_READY slot="<<slot<<" physical_source_instance="<<source<<'\n'<<std::flush;
            }
        }
        session_stage(feedback_selected?"RUNNING_FEEDBACK_SUBSCRIBED":"RUNNING_FEEDBACK_DISABLED");
        std::cout<<"mode="<<(request.mode==app::ValidationMode::Fake ? "REAL_INPUT_FAKE_OUTPUT" :
            request.mode==app::ValidationMode::Gamepad ? "REAL_HIDMAESTRO_GAMEPAD" :
            request.basic_controls ? "REAL_DESKTOP_BASIC_CONTROLS" : "REAL_DESKTOP_GYRO_ONLY")
            <<" session_policy="<<(m1_capture ? "M1_FAKE_CAPTURE" : serve ? "BASIC_SERVE" : "CONTROLLED_TEST")<<" duration_seconds=";
        if(serve)std::cout<<"NONE";else std::cout<<seconds;
        std::cout<<" input_writes="<<(request.input_initialization_authorized ? "PROTOCOL_LIFECYCLE_ALLOWLIST" : "DENIED")
            <<" feature_writes=DENIED\n"<<std::flush;
        std::cout<<"input_authorized="<<request.input_authorized<<" desktop_authorized="<<request.desktop_authorized
            <<" basic_desktop_authorized="<<request.basic_desktop_authorized
            <<" desktop_output="<<(desktop_session ? request.basic_controls ? "REAL_SENDINPUT_BASIC_KEYBOARD_MOUSE" : "REAL_SENDINPUT_MOUSE_MOTION_ONLY" : "NOT_RUN")<<'\n';
        if(gamepad_session)std::cout<<"hidmaestro_output="<<(*gamepad_persona==platform::windows::output::sdk::Persona::Xbox360 ? "XBOX360" : "DS4")
            <<" package_identity=READ_ONLY_PREFLIGHT deployment=NEVER session_scoped_ipc=1\n";
        if(official_session)for(const auto& [slot,id]:official_profiles)
            std::cout<<"hidmaestro_output=OFFICIAL_2_0_3 slot="<<slot<<" profile="<<id
                <<" sdk_maintenance=EXPLICITLY_AUTHORIZED actual_install_or_upgrade=SDK_CONTROLLED\n";
        for(const auto& driver:validation.session().stats().active_drivers) std::cout<<"authoritative_protocol_driver="<<driver<<'\n';
        validation.print_applied_profile(std::cout);std::cout<<std::flush;
        if(serve)std::cout<<"session_controls="<<(serve_pipe ? "Q_STOP_C_GYRO_RECALIBRATE_REDIRECTED_STDIN" : "Q_STOP_R_RELOAD_C_GYRO_RECALIBRATE_CTRL_C_REQUEST")
            <<" focus_launching_console="<<!serve_pipe<<'\n'<<std::flush;
        const auto feedback_baseline_begin=std::chrono::steady_clock::now();
        bool feedback_baseline_done=false,feedback_window_open=false;
        std::optional<std::chrono::steady_clock::time_point> feedback_window_begin;
        const char* feedback_marker_path=feedback_manual?std::getenv("MAPPER_FEEDBACK_MARKERS_PATH"):nullptr;
        auto feedback_marker=[&](const char* phase) {
            LARGE_INTEGER tick{},frequency{};
            QueryPerformanceCounter(&tick);QueryPerformanceFrequency(&frequency);
            const auto sdk=official_sdk->feedback_counts();
            const auto route=feedback_router.stats();
            std::ostringstream marker;
            marker<<"feedback_marker phase="<<phase<<" qpc="<<tick.QuadPart
                <<" qpc_frequency="<<frequency.QuadPart<<" sdk_raw="<<sdk.raw
                <<" sdk_decoded="<<sdk.decoded<<" sdk_converted="<<sdk.converted
                <<" router_received="<<route.received<<" router_coalesced="<<route.coalesced
                <<" router_rejected="<<route.rejected<<" physical_writes="<<route.writes
                <<" physical_failed="<<route.failed;
            std::cout<<marker.str()<<'\n'<<std::flush;
            if(feedback_marker_path && *feedback_marker_path) {
                std::ofstream out(feedback_marker_path,std::ios::app);
                if(out)out<<marker.str()<<'\n';
            }
        };
        if(feedback_manual) {
            feedback_marker("baseline_begin");
            std::cout<<"feedback_manual=1 no_probe=1 wait_5_seconds_then_press_M_to_begin_N_to_end_Q_to_stop\n"<<std::flush;
        }
        if(desktop_session && !request.basic_controls) std::cout<<"desktop_policy=MOUSE_MOTION_ONLY per_delivery_l1_limit=16 session_l1_limit=200"
            <<" no_clipping=1 stop_discards_backlog=1 duration_includes_initialization=1\n"<<std::flush;
        const auto until=m1_capture ? std::optional{std::chrono::steady_clock::now()+std::chrono::seconds(seconds)} :
            app::session_deadline(request.policy,std::chrono::steady_clock::now(),request.desktop_duration_ms);
        std::string m1_command_buffer;
        bool m1_control_error=false;
        bool m1_capabilities_announced=false;
        std::shared_ptr<const input::HidInputDescription> ui_announced_description;
        if(m1_capture)std::cout<<"M1_CAPTURE_READY input_session_initializations=1 output=FAKE control=REDIRECTED_STDIN\n"<<std::flush;
        std::map<core::gyro_calibration::Key,bool> calibration_available;
        const auto print_calibration=[&]{
            for(const auto& event:validation.session().take_calibration_events()){
                const char* status=event.status==core::gyro_calibration::Status::Collecting?"COLLECTING":
                    event.status==core::gyro_calibration::Status::Ready?"READY":
                    event.status==core::gyro_calibration::Status::Recalibrating?"RECALIBRATING":
                    event.status==core::gyro_calibration::Status::Failed?"FAILED":"UNCALIBRATED";
                const auto& key=event.key.parts;
                const bool available=event.bias_available;
                const auto previous=calibration_available.find(event.key);
                if(previous==calibration_available.end() || previous->second!=available) {
                    calibration_available[event.key]=available;
                    if(session_stage_file)session_stage_file<<"GYRO_SOURCE "<<key[7]<<' '
                        <<(available?"READY":"UNCALIBRATED")<<'\n'<<std::flush;
                }
                std::cout<<"GYRO_CALIBRATION status="<<status<<" logical_vid="<<key[0]
                    <<" logical_pid="<<key[1]<<" source_instance="<<key[7]
                    <<" physical_vid="<<key[8]<<" physical_pid="<<key[9]
                    <<" collection="<<key[15]<<" report_id="<<key[16]
                    <<" occurrence="<<key[17]<<" samples="<<event.samples
                    <<" bias_rad_s_x="<<event.bias[0]<<" bias_rad_s_y="<<event.bias[1]
                    <<" bias_rad_s_z="<<event.bias[2]
                    <<" calibrated="<<event.bias_available<<" mapping_available=1"
                    <<" old_bias_retained="<<event.old_bias_retained
                    <<" host_arrival_ns="<<event.host_arrival_ns<<'\n'<<std::flush;
            }
        };
        // Supervisory stop check ONLY; never produces/resamples input or output.
        std::set<int> detached_feedback_slots;
        auto next_ui=std::chrono::steady_clock::now();
        while(control.requested()==app::StopRequest::None && (!until || std::chrono::steady_clock::now()<*until) && !validation.observation()->stopped() && !validation.desktop_stopped()
              && validation.session().stats().failure==output::Status::Ok) {
            for(const auto& [slot,source]:feedback_bindings) {
                if(validation.session().source_terminal(source) && detached_feedback_slots.insert(slot).second) {
                    feedback_router.unbind(slot,false);
                    std::cout<<"feedback_route_unbound slot="<<slot<<" source="<<source
                             <<" reason=physical_source_disconnected\n";
                }
            }
            if(feedback_selected && feedback_router.failed())break;
            print_calibration();
            if(ui_telemetry && std::chrono::steady_clock::now()>=next_ui){
                next_ui=std::chrono::steady_clock::now()+std::chrono::milliseconds(50);
                if(const auto snapshot=validation.observation()->ui_snapshot()){
                    const auto& u=*snapshot;std::ostringstream line;
                    if(u.input_description && ui_announced_description!=u.input_description){
                        std::cout<<app::input_descriptor_telemetry(*u.input_description)<<'\n';
                        ui_announced_description=u.input_description;
                    }
                    line<<"UI_STATE {\"v\":1,\"instance\":"<<u.instance<<",\"sequence\":"<<u.sequence<<",\"timestampNs\":"<<u.timestamp_ns;
                    const auto cadence=validation.session().cadence_status();
                    if(!cadence.empty()){
                        bool confirmed=true,remembered=true;std::uint64_t period=UINT64_MAX;unsigned sample_count=1;
                        for(const auto& state:cadence){
                            confirmed&=state.confirmed;remembered&=state.confirmed||state.remembered;
                            if(state.report_period_ns&&state.report_period_ns<period){period=state.report_period_ns;sample_count=state.samples;}
                            if(state.confirmed&&!state.cache_key.empty()&&!cadence_cache_error_logged&&!cadence_cache.remember(state.cache_key,state.report_period_ns)){
                                cadence_cache_error_logged=true;std::cerr<<"CADENCE_CACHE_WRITE_FAILED\n";
                            }
                        }
                        line<<",\"cadence\":{\"state\":\""<<(confirmed?"confirmed":remembered?"remembered":"detecting")<<'"';
                        if((confirmed||remembered)&&period!=UINT64_MAX)line<<",\"hz\":"<<1e9/double(period)<<",\"reportHz\":"<<1e9/double(period)<<",\"samples\":"<<sample_count;
                        const auto timeline=merged_timeline_cadence(cadence,validation.session().sample_cadence_status());
                        line<<",\"timeline\":{\"state\":\""<<(timeline.confirmed?"confirmed":"detecting")<<'"';
                        if(timeline.confirmed&&timeline.period_ns)line<<",\"hz\":"<<1e9/double(timeline.period_ns);
                        line<<"}}";
                    }
                    auto array=[&](const char* name,const auto& data,std::size_t n){line<<",\""<<name<<"\":[";for(std::size_t i=0;i<n;++i){if(i)line<<',';line<<data[i];}line<<']';};
                    array("buttons",u.buttons,u.button_count);array("presses",u.presses,u.button_count);array("axes",u.axes,u.axis_count);array("hats",u.hats,u.hat_count);array("gyro",u.gyro,3);array("accel",u.accel,3);
                    line<<",\"accelRejected\":"<<(u.accel_rejected?"true":"false")
                        <<",\"accelVerified\":"<<(u.accel_verified?"true":"false")
                        <<",\"accelIssue\":\""<<u.accel_issue<<"\""
                        <<",\"gyroSupported\":"<<(u.gyro_supported?"true":"false")<<",\"accelSupported\":"<<(u.accel_supported?"true":"false");
                    if(u.orientation_valid)array("orientation",u.orientation,4);
                    line<<",\"touches\":[";for(std::size_t i=0;i<u.touch_count;++i){if(i)line<<',';line<<"{\"active\":"<<u.touches[i].active<<",\"x\":"<<u.touches[i].x<<",\"y\":"<<u.touches[i].y<<'}';}line<<']';
                    if(u.output.valid){
                        line<<",\"output\":{\"fields\":[";
                        for(std::size_t i=0;i<u.output.count;++i){if(i)line<<',';line<<'[';for(unsigned j=0;j<6;++j){if(j)line<<',';line<<u.output.fields[i][j];}line<<']';}
                        line<<']';array("keys",u.output.keys,u.output.keys.size());array("mouse",u.output.mouse,u.output.mouse.size());
                        line<<",\"motion\":["<<u.output.mouse_x<<','<<u.output.mouse_y<<"]}";
                    }
                    line<<'}';
                    std::cout<<line.str()<<'\n'<<std::flush;
                }
            }
            if(feedback_manual && !feedback_baseline_done &&
               std::chrono::steady_clock::now()-feedback_baseline_begin>=std::chrono::seconds(5)) {
                feedback_baseline_done=true;feedback_marker("baseline_end");
                std::cout<<"Focus this console and press M to begin, N to end, Q to stop. If M/N are not received, a 30-second observation window starts automatically after 10 seconds.\n"<<std::flush;
            }
            if(feedback_manual && feedback_baseline_done && !feedback_window_begin &&
               std::chrono::steady_clock::now()-feedback_baseline_begin>=std::chrono::seconds(15)) {
                feedback_window_open=true;feedback_window_begin=std::chrono::steady_clock::now();
                feedback_marker("consumer_begin");
                std::cout<<"Automatic consumer window OPEN: trigger Steam vibration now (30 seconds).\n"<<std::flush;
            }
            if(feedback_manual && feedback_window_open && feedback_window_begin &&
               std::chrono::steady_clock::now()-*feedback_window_begin>=std::chrono::seconds(30)) {
                feedback_window_open=false;feedback_marker("consumer_end");
                std::cout<<"Consumer window CLOSED; press Q to stop.\n"<<std::flush;
            }
            if(m1_capture && !m1_capabilities_announced) {
                if(const auto caps=validation.observation()->capabilities()) {
                    std::cout<<"M1_INPUT_CAPABILITIES_READY buttons="<<caps->button_count
                        <<" axes="<<caps->axis_count<<" hats="<<caps->hat_count
                        <<" gyro="<<caps->gyro<<" accel="<<caps->accel
                        <<" touch_contacts="<<caps->touch_contacts<<'\n'<<std::flush;
                    m1_capabilities_announced=true;
                }
            }
            if(m1_capture) {
                DWORD available=0;
                if(!PeekNamedPipe(m1_input,nullptr,0,nullptr,&available,nullptr)) {
                    m1_control_error=true;control.request(app::StopRequest::Quit);break;
                }
                if(available) {
                    char data[256];DWORD read=0;
                    if(!ReadFile(m1_input,data,std::min<DWORD>(available,sizeof(data)),&read,nullptr) || !read) {
                        m1_control_error=true;control.request(app::StopRequest::Quit);break;
                    }
                    m1_command_buffer.append(data,read);
                    if(m1_command_buffer.size()>256) {m1_control_error=true;control.request(app::StopRequest::Quit);break;}
                    for(std::size_t end; (end=m1_command_buffer.find('\n'))!=std::string::npos;) {
                        auto line=m1_command_buffer.substr(0,end);
                        m1_command_buffer.erase(0,end+1);
                        if(!line.empty() && line.back()=='\r')line.pop_back();
                        if(line=="QUIT") {control.request(app::StopRequest::Quit);break;}
                        std::istringstream words(line);std::string op,name,kind,extra;
                        words>>op>>name>>kind>>extra;
                        std::optional<app::InputTrace::Kind> selected;
                        if(kind=="buttons")selected=app::InputTrace::Kind::Buttons;
                        else if(kind=="axes")selected=app::InputTrace::Kind::Axes;
                        else if(kind=="touch")selected=app::InputTrace::Kind::Touch;
                        else if(kind=="imu")selected=app::InputTrace::Kind::Imu;
                else if(kind=="all")selected=app::InputTrace::Kind::All;
                else if(kind=="capture")selected=app::InputTrace::Kind::Capture;
                        if(op!="STAGE" || !selected || name.empty() || name.size()>64 || !extra.empty() ||
                           name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos ||
                           !validation.observation()->set_trace_stage(name,*selected)) {
                            m1_control_error=true;control.request(app::StopRequest::Quit);break;
                        }
                        std::cout<<"M1_STAGE_READY name="<<name<<" kind="<<kind<<'\n'<<std::flush;
                    }
                }
            }
            if(serve_control) {
                std::vector<char> commands;DWORD pipe_error{};
                const auto result=serve_control->poll(commands,pipe_error);
                for(const char command:commands)if(command=='C' || command=='c') {
                    const auto status=validation.session().recalibrate_gyro();
                    std::cout<<"GYRO_RECALIBRATION_REQUEST status="<<int(status)<<'\n'<<std::flush;
                } else if(command=='Q' || command=='q') {
                    std::cout<<"SESSION_CONTROL_RECEIVED command=Q transport=REDIRECTED_STDIN\n"<<std::flush;
                    control.request(app::StopRequest::Quit);
                }
                if(result!=app::WindowsControlPipe::Result::Ready) {
                    serve_control_error=true;
                    std::cerr<<"SESSION_CONTROL_PIPE_FAILED state="<<(result==app::WindowsControlPipe::Result::Closed?"CLOSED":"INVALID")
                             <<" win32_error="<<pipe_error<<'\n'<<std::flush;
                    control.request(app::StopRequest::Quit);
                }
                if(control.requested()!=app::StopRequest::None)break;
            }
            if(profile_path && !m1_capture && !serve_pipe && _kbhit()) {const int key=_getch();
              if(quaternion_trace_path && key>='1' && key<='8') {
                  constexpr const char* stages[]={"stationary","yaw_left","yaw_right","yaw_repeat",
                      "stationary_after_yaw","pitch","roll","compound"};
                  const auto marker="VIRTUAL_IMU_STAGE name="+std::string(stages[key-'1'])+
                      " host_steady_ns="+std::to_string(app::observation_now());
                  std::ofstream stage_file(quaternion_trace_path->string()+".stages.txt",std::ios::app);
                  if(!stage_file || !(stage_file<<marker<<'\n'))
                      throw std::runtime_error("cannot write Virtual IMU movement marker");
                  const auto actions=quaternion_trace_path->parent_path()/"action-markers.csv";
                  const bool new_actions=!std::filesystem::exists(actions);
                  std::ofstream action_file(actions,std::ios::app);
                  if(new_actions)action_file<<"marker_id,marker_name,host_monotonic_ns\n";
                  if(!action_file || !(action_file<<char(key)<<','<<stages[key-'1']<<','
                      <<marker.substr(marker.find("host_steady_ns=")+15)<<'\n'))
                      throw std::runtime_error("cannot write Virtual IMU action marker CSV");
                  std::cout<<marker<<'\n'<<std::flush;
                  continue;
              }
              if(feedback_manual && feedback_baseline_done && !feedback_window_begin && (key=='m'||key=='M')) {
                  feedback_window_open=true;feedback_window_begin=std::chrono::steady_clock::now();feedback_marker("consumer_begin");continue;
              }
              if(feedback_manual && feedback_window_open && (key=='n'||key=='N')) {
                  feedback_window_open=false;feedback_marker("consumer_end");continue;
              }
              if(serve && (key=='c'||key=='C')) {
                  const auto status=validation.session().recalibrate_gyro();
                  std::cout<<"GYRO_RECALIBRATION_REQUEST status="<<int(status)<<'\n'<<std::flush;
                  continue;
              }
              const auto command=app::session_command(key,serve,true);
              if(command==app::SessionCommand::Quit){control.request(app::StopRequest::Quit);break;}
              if(command==app::SessionCommand::Reload) {
                try {profiles.reload(*profile_path,[&](const auto& doc){
                    const auto& old=*profiles.current();
                    const auto& old_sources=old.input_sources();
                    const auto& new_sources=doc.input_sources();
                    const auto& old_routes=old.feedback_routes();
                    const auto& new_routes=doc.feedback_routes();
                    const auto& old_outputs=old.virtual_outputs();
                    const auto& new_outputs=doc.virtual_outputs();
                    if(!old_sources.empty())
                        throw std::invalid_argument("multi-source Profile reload requires a new session for per-device capability validation");
                    if(old_sources.size()!=new_sources.size() || old_routes.size()!=new_routes.size() ||
                       old_outputs.size()!=new_outputs.size() ||
                       !std::equal(old_sources.begin(),old_sources.end(),new_sources.begin(),
                           [](const auto& a,const auto& b){return a.instance==b.instance && a.physical_id==b.physical_id && a.driver==b.driver;}) ||
                       !std::equal(old_routes.begin(),old_routes.end(),new_routes.begin(),
                           [](const auto& a,const auto& b){return a.slot==b.slot && a.source_instance==b.source_instance;}) ||
                       !std::equal(old_outputs.begin(),old_outputs.end(),new_outputs.begin(),
                           [](const auto& a,const auto& b){return a.slot==b.slot && a.profile_id==b.profile_id;}))
                        throw std::invalid_argument("physical input and feedback route changes require a new authorized session");
                    validation.apply_user_profile(doc);
                });std::cout<<"PROFILE_RELOADED\n";validation.print_applied_profile(std::cout);}
                catch(const std::exception& e){std::cerr<<"PROFILE_RELOAD_REJECTED: "<<e.what()<<" last_valid_document_retained=1\n";}
            }}
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        print_calibration();
        if(feedback_manual) {
            if(!feedback_baseline_done)feedback_marker("baseline_interrupted");
            if(feedback_window_open)feedback_marker("consumer_interrupted");
            feedback_marker("session_stop");
        }
        const auto desktop_stop=validation.desktop_stop_state();
        const auto input_terminal=validation.observation()->stopped();
        const auto runtime_failure=validation.session().stats().failure;
        const bool duration_elapsed=until && std::chrono::steady_clock::now()>=*until;
        const auto reason=app::session_stop_reason(control.requested(),input_terminal,desktop_stop,runtime_failure,duration_elapsed);
        std::cout<<"stop_input_terminal="<<input_terminal<<" stop_runtime_failure="<<static_cast<int>(runtime_failure)
            <<" stop_desktop_faulted="<<desktop_stop.faulted<<" stop_desktop_deadline_expired="<<desktop_stop.deadline_expired
            <<" stop_supervisor_duration_elapsed="<<duration_elapsed<<'\n';
        if(feedback_selected) {
            std::cout<<"SESSION_SHUTDOWN_STAGE feedback_stop_begin=1\n"<<std::flush;
            session_stage("STOPPING_FEEDBACK");
            feedback_stopping.store(true);
            official_sdk->feedback_sink(nullptr,nullptr);
            feedback_router.stop();
            session_stage("FEEDBACK_STOPPED");
            std::cout<<"SESSION_SHUTDOWN_STAGE feedback_stop_complete=1\n"<<std::flush;
            const auto stats=feedback_router.stats();
            const auto sdk=official_sdk->feedback_counts();
            std::cout<<"feedback_selected=1 feedback_received="<<stats.received
                <<" feedback_coalesced="<<stats.coalesced<<" feedback_rejected="<<stats.rejected
                <<" feedback_physical_writes="<<stats.writes
                <<" feedback_write_failed="<<stats.failed
                <<" feedback_sdk_raw="<<sdk.raw<<" feedback_sdk_decoded="<<sdk.decoded
                <<" feedback_sdk_converted="<<sdk.converted<<'\n'<<std::flush;
        }
        std::cout<<"SESSION_SHUTDOWN_STAGE input_core_output_begin=1\n"<<std::flush;
        session_stage("STOPPING_INPUT_CORE_OUTPUT");
        const auto closed=app::finish_session(validation,reason,std::cout);
        session_stage("INPUT_CORE_OUTPUT_STOPPED");
        std::cout<<"SESSION_SHUTDOWN_STAGE input_core_output_complete=1\n"<<std::flush;
        if(gamepad_session && !gamepad_session->diagnostic().empty())
            std::cerr<<"HIDMAESTRO_SESSION_DETAIL "<<gamepad_session->diagnostic()<<'\n';
        if(official_session && !official_session->diagnostic().empty())
            std::cerr<<"HIDMAESTRO203_SESSION_DETAIL "<<official_session->diagnostic()<<'\n';
        if(official_session && !official_session->motion_summary().empty())
            std::cout<<"HIDMAESTRO203_SWITCH_MOTION "<<official_session->motion_summary()<<'\n';
        const auto failure_detail=validation.session().stats().core_failure_diagnostic;
        if(!failure_detail.empty())
            std::cerr<<"APP_CORE_FAILURE_DETAIL "<<failure_detail<<'\n';
        std::cout<<"SESSION_SHUTDOWN_STAGE hidhide_restore_begin="<<hidhide_selected<<'\n'<<std::flush;
        session_stage("RESTORING_HIDHIDE");
        const bool hidhide_restored=!hidhide_selected || hidhide_lease.restore();
        session_stage(hidhide_restored?"HIDHIDE_RESTORED":"HIDHIDE_RESTORE_FAILED");
        std::cout<<"SESSION_SHUTDOWN_STAGE hidhide_restore_complete="<<hidhide_restored<<'\n'<<std::flush;
        const bool hid_diagnostic_written = !hid_diagnostics || hid_diagnostics->write_csv(*hid_read_diagnostic_path);
        if(hid_diagnostics)std::cout<<"hid_read_diagnostic_rows="<<hid_diagnostics->recorded()
            <<" hid_read_diagnostic_dropped="<<hid_diagnostics->dropped()
            <<" hid_read_diagnostic_write_failed="<<!hid_diagnostic_written
            <<" hid_read_diagnostic_path="<<hid_read_diagnostic_path->string()<<'\n';
        const auto trace=validation.observation()->close_trace();
        const auto quaternion_trace=validation.observation()->close_quaternion_trace();
        if(quaternion_trace_path)std::cout<<"quaternion_trace_recorded="<<quaternion_trace.recorded
            <<" quaternion_trace_dropped="<<quaternion_trace.dropped
            <<" quaternion_trace_max_queued="<<quaternion_trace.max_queued
            <<" quaternion_trace_write_failed="<<quaternion_trace.write_failed
            <<" quaternion_trace_path="<<quaternion_trace_path->string()
            <<" output_backend_counters=NOT_INSTRUMENTED output_target_submits_scope=runtime_adapter_calls_not_HID_reads\n";
        if(trace_path)std::cout<<"input_trace_recorded="<<trace.recorded<<" input_trace_dropped="<<trace.dropped
            <<" input_trace_max_queued="<<trace.max_queued<<" input_trace_write_failed="<<trace.write_failed
            <<" input_trace_path="<<trace_path->string()<<'\n';
        if(desktop_session) {
            const auto print_duration=[](const char* name,const auto& timing) {
                std::cout<<name<<" count="<<timing.count<<" retained="<<timing.retained
                    <<" p50_us="<<timing.p50_ns/1000.<<" p95_us="<<timing.p95_ns/1000.
                    <<" p99_us="<<timing.p99_ns/1000.<<" max_us="<<timing.max_ns/1000.
                    <<" clock=std_steady_clock_ns quantiles=last_8192\n";
            };
            print_duration("desktop_api_send_call",desktop_session->api_call_timing());
            print_duration("app_observation_to_desktop_api_return",desktop_session->observation_to_api_return_timing());
            const auto timing=desktop_session->mouse_timing();
            std::cout<<"desktop_motion_success_count="<<timing.count<<" desktop_motion_window_ns="<<timing.duration_ns
                <<" desktop_motion_interval_count="<<timing.interval_count<<" desktop_motion_intervals_retained="<<timing.retained_intervals
                <<" desktop_motion_interval_p50_ns="<<timing.p50_ns<<" desktop_motion_interval_p95_ns="<<timing.p95_ns
                <<" desktop_motion_interval_p99_ns="<<timing.p99_ns<<" desktop_motion_interval_max_ns="<<timing.max_ns
                <<" desktop_motion_submissions_per_second="<<timing.submissions_per_second
                <<" desktop_motion_rate_basis=intervals_over_first_to_last_success clock=steady_completion_ns quantiles=last_8192_intervals\n";
            const auto& s=desktop_session->statistics();
            std::cout<<"desktop_operation_attempts="<<s.attempts<<" desktop_operation_successful="<<s.successful
                <<" desktop_operation_failures="<<s.failures<<" desktop_partial_deliveries="<<s.partial_deliveries
                <<" desktop_success_net_x="<<s.net_x<<" desktop_success_net_y="<<s.net_y
                <<" desktop_success_abs_x="<<s.absolute_x<<" desktop_success_abs_y="<<s.absolute_y
                <<" desktop_last_win32_error="<<s.last_error<<" desktop_pending_operations=0 after_worker_join=1\n";
            std::cout<<"desktop_successful_operations_per_second="
                <<(s.successful>1 && s.last_success_return_ns>s.first_success_return_ns
                    ? (s.successful-1)*1e9/double(s.last_success_return_ns-s.first_success_return_ns) : 0.)
                <<" rate_basis=first_to_last_successful_SendInput_return not_game_receipt=1\n";
            std::cout<<"owned_release_attempts="<<s.owned_release_attempts<<" owned_release_successful="<<s.owned_release_successful
                <<" owned_release_failures="<<s.owned_release_failures<<" owned_held_after_close="<<s.owned_held<<'\n';
            std::cout<<"desktop_success_keyboard_down="<<s.keyboard_down<<" desktop_success_keyboard_up="<<s.keyboard_up
                <<" desktop_success_mouse_down="<<s.mouse_down<<" desktop_success_mouse_up="<<s.mouse_up
                <<" delivery_operations_only=1 cleanup_releases_reported_separately=1\n";
            if(s.failures) std::cerr<<"DESKTOP_SEND_FAILED: win32_error="<<s.last_error
                <<" accepted_prefix_not_replayed; UIPI/desktop isolation may reject input without a diagnostic error; no elevation or repair attempted\n";
        }
        const auto a=validation.session().stats();const auto o=validation.session().output_stats();
        std::cout<<"synthetic_visibility minimum_ns="<<output::synthetic_visibility_ns
            <<" deadline_submits="<<o.visibility_deadline_deliveries<<" trace_dropped="<<o.lease_trace_dropped
            <<" clock=output_monotonic_ns event0=request event1=delivered event2=expired event3=cancelled\n";
        for(const auto& row:o.lease_trace){const auto& r=row.event;
            std::cout<<"synthetic_lease route="<<row.route<<" event="<<static_cast<unsigned>(r.kind)
                <<" action="<<r.action<<" owner="<<r.owner<<" target="<<r.target
                <<" time_ns="<<r.time<<" deadline_ns="<<r.deadline<<'\n';}
        std::cout<<"performance_counts input_frames="<<a.input_frames<<" core_frames="<<a.core_frames
            <<" standard_hid_consumed="<<a.standard_hid_consumed<<" output_accepted="<<o.accepted
            <<" output_delivered="<<o.delivered<<" output_state_coalesced="<<o.coalesced
            <<" output_backpressure="<<o.backpressure<<" output_cancelled="<<o.cancelled
            <<" paced_sensor_samples="<<o.paced_samples<<" pacing_max_lateness_ns="<<o.pacing_lateness_max_ns
            <<" output_target_submits="<<o.target_submits<<" input_mailbox_peak="<<a.max_pending
            <<" output_queue_peak="<<o.max_depth<<" counts_are_distinct_stages=1\n";
        const auto& e=o.events;
        std::cout<<"runtime_protocol_work_failures="<<a.runtime_protocol_work_failures<<'\n';
        for(const auto& diagnostic:a.protocol_diagnostics)std::cout<<"protocol_diagnostic "<<diagnostic<<'\n';
        std::cout<<"event_policy_active="<<(request.mode==app::ValidationMode::Desktop)
            <<" relative_motion_budget_ns="<<request.desktop_delivery_policy.relative_motion_budget_ns
            <<" digital_edge_budget_ns="<<request.desktop_delivery_policy.digital_edge_budget_ns
            <<" motion_accepted="<<e.motion_accepted<<" motion_submitted="<<e.motion_submitted<<" motion_expired="<<e.motion_expired
            <<" motion_suppressed="<<e.motion_suppressed<<" motion_failed="<<e.motion_failed<<" motion_unfinished="<<e.motion_unfinished<<" motion_coalesced="<<e.motion_coalesced
            <<" expired_net_x="<<e.expired_net_x<<" expired_net_y="<<e.expired_net_y
            <<" expired_abs_x="<<e.expired_abs_x<<" expired_abs_y="<<e.expired_abs_y
            <<" motion_age_p50_ns="<<e.age_p50_ns<<" motion_age_p95_ns="<<e.age_p95_ns<<" motion_age_p99_ns="<<e.age_p99_ns
            <<" motion_age_max_ns="<<e.age_max_ns<<" motion_age_count="<<e.age_count<<" motion_age_retained="<<e.age_retained
            <<" digital_accepted="<<e.digital_accepted<<" digital_delivered="<<e.digital_delivered<<" digital_failed="<<e.digital_failed
            <<" digital_suppressed="<<e.digital_suppressed<<" digital_unfinished="<<e.digital_unfinished
            <<" down_accepted="<<e.down_accepted<<" up_accepted="<<e.up_accepted
            <<" down_delivered="<<e.down_delivered<<" up_delivered="<<e.up_delivered
            <<" down_failed="<<e.down_failed<<" up_failed="<<e.up_failed
            <<" expiry_reason=AGE_BUDGET clock=output_runtime_monotonic_ns"
            <<" accepted_motion_observation=completed_frame_not_native\n";
        int code=app::session_exit_code(a,closed,desktop_session ? desktop_session->statistics().owned_release_failures:0,
            desktop_session ? desktop_session->statistics().owned_held:0,!serve);
        if(gamepad_session && !gamepad_session->diagnostic().empty() && code==0)code=5;
        if(official_session && !official_session->diagnostic().empty() && code==0)code=5;
        if(feedback_selected && feedback_router.failed() && code==0)code=5;
        if(m1_control_error && code==0)code=5;
        if(serve_control_error && code==0)code=5;
        if(trace_path && (trace.dropped||trace.write_failed) && code==0)code=5;
        if(hid_diagnostics && (!hid_diagnostic_written || hid_diagnostics->dropped()) && code==0)code=5;
        if(!hidhide_restored && code==0)code=5;
        session_stage("SESSION_COMPLETE");
        if(performance_summary_path) {
            std::ofstream summary(*performance_summary_path,std::ios::binary|std::ios::trunc);
            summary<<"measurement_boundary=host_transport_arrival_app_callback_core_output_queue_SendInput_return\n"
                   <<"not_measured=physical_sensor_to_host,OS_or_game_input_receipt\n";
            validation.observation()->print(summary);
            summary<<"input_frames="<<a.input_frames<<" core_frames="<<a.core_frames
                   <<" standard_hid_consumed="<<a.standard_hid_consumed
                   <<" output_accepted="<<o.accepted<<" output_delivered="<<o.delivered
                   <<" output_state_coalesced="<<o.coalesced<<" output_backpressure="<<o.backpressure
                   <<" output_cancelled="<<o.cancelled<<" output_queue_peak="<<o.max_depth
                   <<" input_mailbox_peak="<<a.max_pending<<'\n';
            summary<<"session_failure_status="<<static_cast<int>(a.failure)
                   <<" input_errors="<<a.input_errors
                   <<" runtime_decode_failures="<<a.runtime_decode_failures
                   <<" output_invalid="<<o.invalid
                   <<" core_failure_diagnostic="<<(a.core_failure_diagnostic.empty()?"NONE":a.core_failure_diagnostic)
                   <<" input_initialization_diagnostic="<<(a.input_initialization_diagnostic.empty()?"NONE":a.input_initialization_diagnostic)
                   <<'\n';
            if(desktop_session) {
                const auto api=desktop_session->api_call_timing();
                const auto total=desktop_session->observation_to_api_return_timing();
                const auto& ds=desktop_session->statistics();
                summary<<"SendInput_call count="<<api.count<<" retained="<<api.retained
                       <<" p50_ns="<<api.p50_ns<<" p95_ns="<<api.p95_ns
                       <<" p99_ns="<<api.p99_ns<<" max_ns="<<api.max_ns<<'\n'
                       <<"app_observation_to_SendInput_return count="<<total.count<<" retained="<<total.retained
                       <<" p50_ns="<<total.p50_ns<<" p95_ns="<<total.p95_ns
                       <<" p99_ns="<<total.p99_ns<<" max_ns="<<total.max_ns<<'\n'
                       <<"SendInput_attempts="<<ds.attempts<<" successful="<<ds.successful
                       <<" failures="<<ds.failures<<" owned_release_failures="<<ds.owned_release_failures
                       <<" held_after_close="<<ds.owned_held<<'\n';
            }
            summary<<"shutdown_status="<<static_cast<int>(closed)<<" application_exit_code="<<code<<'\n';
            summary.flush();
            if(!summary) {std::cerr<<"PERFORMANCE_SUMMARY_WRITE_FAILED path="<<performance_summary_path->string()<<'\n';if(code==0)code=5;}
            else std::cout<<"performance_summary_path="<<performance_summary_path->string()<<'\n';
        }
        return app::complete_session_log(code,std::cout,std::cerr);
    } catch(const std::exception& e) {std::cerr<<"ERROR: "<<e.what()<<'\n';return 1;}
}
