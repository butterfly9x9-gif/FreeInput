#pragma once
#include <filesystem>
#include <stdexcept>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>

namespace mapper::platform::windows::live {
inline std::filesystem::path local_data(){
    wchar_t path[MAX_PATH]{};
    if(FAILED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,path)))
        throw std::runtime_error("LocalApplicationData unavailable");
    return path;
}
class OutputLease {
    HANDLE file_=INVALID_HANDLE_VALUE;
public:
    OutputLease()=default;
    OutputLease(const OutputLease&)=delete;
    ~OutputLease(){if(file_!=INVALID_HANDLE_VALUE)CloseHandle(file_);}
    void acquire(const std::filesystem::path& root){
        if(file_!=INVALID_HANDLE_VALUE)throw std::logic_error("lease held");
        auto directory=root/L"freeinput"/L"leases";
        std::filesystem::create_directories(directory);
        file_=CreateFileW((directory/L"game-output.lock").c_str(),GENERIC_READ|GENERIC_WRITE,0,
                          nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file_==INVALID_HANDLE_VALUE)throw std::runtime_error("output lease unavailable");
    }
    void release(){
        if(file_!=INVALID_HANDLE_VALUE&&!CloseHandle(file_))throw std::runtime_error("output lease not released");
        file_=INVALID_HANDLE_VALUE;
    }
};
}
