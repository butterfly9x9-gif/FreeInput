#pragma once
#include "platform/windows/hidhide/selection.h"
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <windows.h>

namespace mapper::app {
// A journal is written before the first HidHide mutation. An unclean exit
// leaves it in place and the next opted-in session refuses to change the
// configuration. Recovery then requires inspecting HidHide's actual state;
// blindly replaying inverse commands could remove another user's entries.
class HidHideLease final {
public:
    HidHideLease() = default;
    HidHideLease(windows_host::hidhide::HidHideHost host,std::filesystem::path journal,std::wstring mutex_name)
        :host_(std::move(host)),journal_(std::move(journal)),mutex_name_(std::move(mutex_name)){}
    static std::filesystem::path recovery_path(){
        const auto local=_wgetenv(L"LOCALAPPDATA");
        if(!local || !*local) throw std::runtime_error("LOCALAPPDATA unavailable for HidHide recovery journal");
        return std::filesystem::path(local)/"Mapper"/"hidhide-active.txt";
    }
    HidHideLease(const HidHideLease&) = delete;
    HidHideLease& operator=(const HidHideLease&) = delete;
    ~HidHideLease() { if(active_) restore(); if(owns_mutex_) ReleaseMutex(mutex_); if(mutex_) CloseHandle(mutex_); }

    void start_selected(const std::vector<InputEndpoint>& selected){acquire(selected,nullptr);}
    void start(const std::vector<InputEndpoint>& selected,const std::vector<std::wstring>& reviewed){
        acquire(selected,&reviewed);
    }
private:
    void acquire(const std::vector<InputEndpoint>& selected,const std::vector<std::wstring>* reviewed){
        if(active_) throw std::runtime_error("HidHide lease already active");
        // A rejected preflight may retain the mutex without acquiring a lease.
        if(owns_mutex_){ReleaseMutex(mutex_);owns_mutex_=false;}
        if(mutex_){CloseHandle(mutex_);mutex_=nullptr;}
        mutex_=CreateMutexW(nullptr,FALSE,mutex_name_.c_str());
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
        const auto selection=windows_host::hidhide::resolve_selection(host_,*original,selected);
        if(!selection)throw std::runtime_error("HidHide selected physical interface did not pass read-only identity checks");
        const auto& physical=selection->interfaces;
        const auto& matched_instances=selection->instances;
        // The live SDK grant covers the exact selection even when already
        // listed. The legacy CLI supplies its own explicit reviewed list.
        const auto& approved=reviewed?*reviewed:matched_instances;
        if(!selection->permits(*original,approved))
            throw std::runtime_error("HIDHIDE_EXISTING_DEVICES_CHANGED: existing devices need explicit consent");
        if(journal_.empty())journal_=recovery_path();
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
        const auto cloak=host_.ensure_cloak_enabled(approved);
        if(!cloak.success) {std::wcerr<<L"HIDHIDE_CLOAK_FAILED "<<cloak.detail<<L'\n';throw std::runtime_error("HidHide cloak could not be verified");}
        std::cout<<"HIDHIDE_SESSION_READY selected_interfaces="<<selected.size()
                 <<" hidden_owned="<<host_.mapper_owned_hidden_devices().size()
                 <<" mapper_allow_owned="<<host_.mapper_owned_applications().size()
                 <<" cloak_preexisting="<<original->cloak_enabled
                 <<" journal="<<journal_name()<<'\n'<<std::flush;
    }
public:
    bool restore() noexcept try {
        if(!active_) return true;
        const auto owned_hidden=host_.mapper_owned_hidden_devices().size();
        const auto owned_app=host_.mapper_owned_applications().size();
        const auto result=host_.restore_owned();
        if(!result.success) {
            std::wcerr<<L"HIDHIDE_RESTORE_DETAIL "<<result.detail<<L'\n';
            std::cerr<<"HIDHIDE_RESTORE_INCOMPLETE: inspect journal "<<journal_name()<<" and HidHide configuration\n";
            return false;
        }
        std::error_code error;
        std::filesystem::remove(journal_,error);
        if(error) {
            std::cerr<<"HIDHIDE_JOURNAL_REMOVE_FAILED: "<<journal_name()<<"\n";
            return false;
        }
        active_=false;
        if(owns_mutex_){ReleaseMutex(mutex_);owns_mutex_=false;}
        if(mutex_){CloseHandle(mutex_);mutex_=nullptr;}
        std::cout<<"HIDHIDE_RESTORE_OK hidden_owned="<<owned_hidden
                 <<" mapper_allow_owned="<<owned_app<<" original_entries_preserved=1\n"<<std::flush;
        return true;
    } catch(...) {
        // Retain the recovery journal and ownership for the next stop attempt.
        return false;
    }
private:
    std::string journal_name() const {
        const auto bytes=journal_.u8string();
        return {bytes.begin(),bytes.end()};
    }
    windows_host::hidhide::HidHideHost host_;
    std::filesystem::path journal_;
    std::wstring mutex_name_=L"Local\\MapperSelectedHidHideSession";
    HANDLE mutex_{};
    bool active_{},owns_mutex_{};
};
 }
