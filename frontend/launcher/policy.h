#pragma once
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
namespace freeinput::desktop {
struct Options { bool standard=false, previous=false; };
inline Options ParseOption(std::wstring_view arg) {
    if(arg.empty()) return {};
    if(arg==L"--standard") return {true,false};
    if(arg==L"--previous") return {false,true};
    if(arg==L"--previous-standard") return {true,true};
    throw std::runtime_error("Unknown startup option");
}
inline bool ValidVersion(std::wstring_view value) {
    if(value.empty()||value.size()>96||value.front()==L'.'||value.back()==L'.') return false;
    if(value.find(L"..")!=value.npos) return false;
    for(auto c:value) if(!((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'z')||(c>=L'A'&&c<=L'Z')||c==L'.'||c==L'-')) return false;
    return true;
}
inline std::filesystem::path HostPath(const std::filesystem::path& root,bool installed,std::wstring_view version) {
    if(installed&&!ValidVersion(version)) throw std::runtime_error("Invalid installed version");
    const auto dir=installed?root/L"versions"/version:root;
    const auto orbit=dir/L"FreeInput.Orbit.exe";
    const auto legacy=dir/L"Mapper.Frontend.exe";
    if(!std::filesystem::exists(orbit))return legacy;
    if(std::filesystem::exists(legacy))throw std::runtime_error("Ambiguous desktop package");
    return orbit;
}
}
