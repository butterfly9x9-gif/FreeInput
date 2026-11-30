#include <windows.h>
#include <shellapi.h>
#include "policy.h"
#include <array>
namespace fs=std::filesystem;
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    try {
        int count=0;auto argv=CommandLineToArgvW(GetCommandLineW(),&count);
        if(!argv) throw std::runtime_error("Command line unavailable");
        const std::wstring arg=count==2?argv[1]:L"";
        LocalFree(argv);
        if(count>2) throw std::runtime_error("Unexpected arguments");
        auto options=freeinput::desktop::ParseOption(arg);
        std::array<wchar_t,32768> module{};
        auto length=GetModuleFileNameW(nullptr,module.data(),static_cast<DWORD>(module.size()));
        if(!length||length>=module.size()) throw std::runtime_error("Executable path unavailable");
        auto root=fs::path(module.data()).parent_path();
        auto ini=root/L"versions.ini";
        const bool installed=fs::exists(ini);
        if(options.previous&&!installed) throw std::runtime_error("No installed previous version");
        std::array<wchar_t,128> version{};
        if(installed) GetPrivateProfileStringW(L"Versions",options.previous?L"Previous":L"Current",L"",version.data(),static_cast<DWORD>(version.size()),ini.c_str());
        auto host=freeinput::desktop::HostPath(root,installed,version.data());
        // The installed pointer is local and may name only a child version.
        // Reject linked directories before elevation; do not follow a redirected payload.
        for(auto dir=host.parent_path();;dir=dir.parent_path()) {
            auto attr=GetFileAttributesW(dir.c_str());
            if(attr==INVALID_FILE_ATTRIBUTES||(attr&FILE_ATTRIBUTE_REPARSE_POINT)) throw std::runtime_error("Invalid program directory");
            if(dir==root) break;
        }
        auto attr=GetFileAttributesW(host.c_str());
        if(attr==INVALID_FILE_ATTRIBUTES||(attr&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))||!fs::exists(host.parent_path()/L"RELEASE.json")) throw std::runtime_error("Incomplete program package");
        auto working=host.parent_path().wstring();
        SHELLEXECUTEINFOW run{sizeof(run)};
        run.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC;
        run.lpVerb=options.standard?L"open":L"runas";
        run.lpFile=host.c_str();run.lpDirectory=working.c_str();run.nShow=SW_SHOWNORMAL;
        if(!ShellExecuteExW(&run)) {
            if(GetLastError()==ERROR_CANCELLED) return 0;
            throw std::runtime_error("Windows could not start FreeInput");
        }
        if(run.hProcess) CloseHandle(run.hProcess);
        return 0;
    } catch(...) {
        MessageBoxW(nullptr,L"无法启动 FreeInput。请确认程序文件完整。若选择了上一版本，请确认已经安装过两个版本。\n\n可重新运行安装包修复；个人配置不会被删除。",L"FreeInput",MB_OK|MB_ICONERROR);
        return 1;
    }
}
