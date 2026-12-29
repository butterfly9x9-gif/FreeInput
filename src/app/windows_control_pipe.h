#pragma once
#include <windows.h>
#include <algorithm>
#include <string>
#include <vector>

namespace mapper::app {
// Nonblocking control for a redirected --serve session. The caller owns the
// pipe; a console session continues to use its existing keyboard controls.
class WindowsControlPipe {
public:
    explicit WindowsControlPipe(HANDLE handle):handle_(handle) {}
    enum class Result { Ready, Closed, Invalid };
    static bool closed_error(DWORD error) noexcept {
        return error==ERROR_BROKEN_PIPE || error==ERROR_NO_DATA || error==ERROR_PIPE_NOT_CONNECTED;
    }
    Result poll(std::vector<char>& commands,DWORD& error) {
        error=ERROR_SUCCESS;
        DWORD available{};
        if(!PeekNamedPipe(handle_,nullptr,0,nullptr,&available,nullptr)) {
            error=GetLastError();return closed_error(error) ? Result::Closed : Result::Invalid;
        }
        while(available) {
            char bytes[128];DWORD received{};
            if(!ReadFile(handle_,bytes,std::min<DWORD>(available,sizeof(bytes)),&received,nullptr)) {
                error=GetLastError();return closed_error(error) ? Result::Closed : Result::Invalid;
            }
            if(!received)return Result::Closed;
            pending_.append(bytes,received);
            if(pending_.size()>256){error=ERROR_BUFFER_OVERFLOW;return Result::Invalid;}
            std::size_t end{};
            while((end=pending_.find('\n'))!=std::string::npos) {
                auto line=pending_.substr(0,end);
                pending_.erase(0,end+1);
                if(!line.empty() && line.back()=='\r')line.pop_back();
                if(line.size()!=1 || (line[0]!='Q' && line[0]!='q' && line[0]!='C' && line[0]!='c' && line[0]!='R' && line[0]!='r' && line[0]!='P' && line[0]!='p')) {
                    error=ERROR_INVALID_DATA;return Result::Invalid;
                }
                commands.push_back(line[0]);
            }
            if(!PeekNamedPipe(handle_,nullptr,0,nullptr,&available,nullptr)) {
                error=GetLastError();return closed_error(error) ? Result::Closed : Result::Invalid;
            }
        }
        return Result::Ready;
    }
private:
    HANDLE handle_;
    std::string pending_;
};
}
