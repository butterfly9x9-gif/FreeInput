// Offline process-launch fixture; never included in a player payload.
#include <windows.h>
#include <array>
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    std::array<wchar_t,32768> output{},module{};
    if(!GetEnvironmentVariableW(L"FREEINPUT_FIXTURE_RESULT",output.data(),static_cast<DWORD>(output.size()))) return 2;
    auto length=GetModuleFileNameW(nullptr,module.data(),static_cast<DWORD>(module.size()));
    auto file=CreateFileW(output.data(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return 3;
    DWORD written=0;WriteFile(file,module.data(),length*sizeof(wchar_t),&written,nullptr);CloseHandle(file);
    return 0;
}
