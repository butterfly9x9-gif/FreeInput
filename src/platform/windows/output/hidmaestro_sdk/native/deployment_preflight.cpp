#define NOMINMAX
#include <Windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <bcrypt.h>
#include <winver.h>
#include "deployment_preflight.h"
#include <array>
#include <cstdint>
#include <cwchar>
#include <fstream>
#include <vector>
#include <stdexcept>

namespace mapper::platform::windows::output::sdk {
namespace {
using Digest=std::array<std::uint8_t,32>;
Digest sha256(const std::filesystem::path& file) {
    std::ifstream stream(file,std::ios::binary|std::ios::ate);
    if(!stream)throw std::runtime_error("finalized or installed payload cannot be read");
    const auto length=stream.tellg();
    if(length<0 || length>64*1024*1024)throw std::runtime_error("invalid HIDMaestro payload length");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(length));
    stream.seekg(0);
    if(!stream.read(reinterpret_cast<char*>(data.data()),length))throw std::runtime_error("short HIDMaestro payload read");
    BCRYPT_ALG_HANDLE algorithm{};
    if(!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)))
        throw std::runtime_error("SHA-256 provider unavailable");
    Digest digest{};
    const auto status=BCryptHash(algorithm,nullptr,0,data.data(),static_cast<ULONG>(data.size()),digest.data(),digest.size());
    BCryptCloseAlgorithmProvider(algorithm,0);
    if(!BCRYPT_SUCCESS(status))throw std::runtime_error("SHA-256 failed");
    return digest;
}
bool version_181(const std::filesystem::path& file) {
    DWORD dummy{};
    const auto size=GetFileVersionInfoSizeW(file.c_str(),&dummy);
    if(!size)return false;
    std::vector<std::uint8_t> data(size);
    if(!GetFileVersionInfoW(file.c_str(),0,size,data.data()))return false;
    VS_FIXEDFILEINFO* info{};UINT length{};
    return VerQueryValueW(data.data(),L"\\",reinterpret_cast<void**>(&info),&length) &&
        length>=sizeof(*info) && info->dwSignature==0xfeef04bd &&
        HIWORD(info->dwFileVersionMS)==1 && LOWORD(info->dwFileVersionMS)==8 &&
        HIWORD(info->dwFileVersionLS)==1;
}
std::wstring original_name(const std::filesystem::path& published) {
    DWORD required{};
    SetupGetInfInformationW(published.c_str(),INFINFO_INF_NAME_IS_ABSOLUTE,nullptr,0,&required);
    if(!required || required>1024*1024)return {};
    std::vector<std::uint8_t> bytes(required);
    auto* inf=reinterpret_cast<SP_INF_INFORMATION*>(bytes.data());
    if(!SetupGetInfInformationW(published.c_str(),INFINFO_INF_NAME_IS_ABSOLUTE,inf,required,nullptr))return {};
    SP_ORIGINAL_FILE_INFO_W info{sizeof(info)};
    if(!SetupQueryInfOriginalFileInformationW(inf,0,nullptr,&info))return {};
    return info.OriginalInfName;
}
std::filesystem::path stored_inf(const std::filesystem::path& published) {
    DWORD required{};
    SetupGetInfDriverStoreLocationW(published.c_str(),nullptr,nullptr,nullptr,0,&required);
    if(!required || required>32768)return {};
    std::wstring path(required,L'\0');
    if(!SetupGetInfDriverStoreLocationW(published.c_str(),nullptr,nullptr,path.data(),required,nullptr))return {};
    path.resize(wcslen(path.c_str()));
    return path;
}
std::wstring one_package(const std::filesystem::path& folder,const std::filesystem::path& inf_dir,
                         const wchar_t* inf,const wchar_t* cat,const wchar_t* dll) {
    const auto expected_inf=folder/inf;
    if(!std::filesystem::is_regular_file(expected_inf) ||
       !std::filesystem::is_regular_file(folder/cat) ||
       !std::filesystem::is_regular_file(folder/dll) || !version_181(folder/dll))
        throw std::runtime_error("finalized v1.8.1 INF/CAT/DLL package unavailable");
    std::wstring found;
    for(const auto& entry:std::filesystem::directory_iterator(inf_dir)) {
        if(!entry.is_regular_file() || _wcsnicmp(entry.path().filename().c_str(),L"oem",3)!=0 ||
           _wcsicmp(entry.path().extension().c_str(),L".inf")!=0)continue;
        if(_wcsicmp(original_name(entry.path()).c_str(),inf)!=0)continue;
        if(!found.empty())throw std::runtime_error("multiple HIDMaestro published packages");
        const auto store=stored_inf(entry.path());
        if(store.empty() || sha256(expected_inf)!=sha256(store) ||
           sha256(folder/cat)!=sha256(store.parent_path()/cat) ||
           sha256(folder/dll)!=sha256(store.parent_path()/dll) ||
           !version_181(store.parent_path()/dll))
            throw std::runtime_error("Driver Store payload differs from finalized v1.8.1 package");
        found=entry.path().filename().wstring();
    }
    if(found.empty())throw std::runtime_error("HIDMaestro package is not in Driver Store");
    return found;
}
void reject_existing_virtual_instances() {
    const auto devices=SetupDiGetClassDevsW(nullptr,nullptr,nullptr,DIGCF_ALLCLASSES|DIGCF_PRESENT);
    if(devices==INVALID_HANDLE_VALUE)throw std::runtime_error("cannot enumerate existing HIDMaestro devices");
    bool conflict=false;
    for(DWORD i=0;;++i) {
        SP_DEVINFO_DATA data{sizeof(data)};
        if(!SetupDiEnumDeviceInfo(devices,i,&data)) {
            if(GetLastError()!=ERROR_NO_MORE_ITEMS)conflict=true;
            break;
        }
        wchar_t ids[2048]{};DWORD kind{},bytes{};
        if(!SetupDiGetDeviceRegistryPropertyW(devices,&data,SPDRP_HARDWAREID,&kind,
            reinterpret_cast<BYTE*>(ids),sizeof(ids),&bytes)) {
            if(GetLastError()==ERROR_INSUFFICIENT_BUFFER){conflict=true;break;}
            continue;
        }
        if(kind!=REG_MULTI_SZ || bytes>sizeof(ids)) {conflict=true;break;}
        for(const wchar_t* id=ids;*id;id+=wcslen(id)+1)
            if(_wcsicmp(id,L"root\\HIDMaestro")==0 || _wcsicmp(id,L"root\\HIDMaestroXUSB")==0 ||
               _wcsicmp(id,L"root\\VID_045E&PID_028E&XI_00")==0)
                conflict=true;
        if(conflict)break;
    }
    SetupDiDestroyDeviceInfoList(devices);
    if(conflict)throw std::runtime_error("existing HIDMaestro instance or unverified PnP enumeration");
}
}
DeploymentPreflight check_deployment(const std::filesystem::path& finalized,bool require_xusb) {
    try {
        wchar_t windows[MAX_PATH]{};
        if(!GetWindowsDirectoryW(windows,MAX_PATH))throw std::runtime_error("Windows directory unavailable");
        const auto inf_dir=std::filesystem::path(windows)/L"INF";
        DeploymentBinding b;
        b.main_inf=one_package(finalized,inf_dir,L"hidmaestro.inf",L"hidmaestro.cat",L"HIDMaestro.dll");
        if(require_xusb)b.xusb_inf=one_package(finalized,inf_dir,L"hidmaestro_xusb.inf",L"hidmaestro_xusb.cat",L"HMXInput.dll");
        reject_existing_virtual_instances();
        return {true,std::move(b),{}};
    } catch(const std::exception& e) {return {false,{},e.what()};}
}
}
