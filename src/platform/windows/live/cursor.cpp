#include "platform/windows/live/output.h"
#include "app/live/cursor_debounce.h"
#include <atomic>
#include <thread>
#include <windows.h>

namespace mapper::platform::windows::live {
namespace {
using State=core::behavior::Cursor;
State sample(){
    CURSORINFO info{sizeof(CURSORINFO)};
    if(!GetCursorInfo(&info))return State::Unavailable;
    if(info.flags==CURSOR_SHOWING)return State::Visible;
    return info.flags==0?State::Hidden:State::Unavailable;
}

// Out-of-context WinEvents are delivered on the registering thread. Hooks
// only request a fresh global reading. Focus changes never reset the baseline.
thread_local bool dirty;
void CALLBACK invalidate(HWINEVENTHOOK,DWORD event,HWND,LONG object,LONG,DWORD,DWORD){
    if(event==EVENT_SYSTEM_FOREGROUND||object==OBJID_CURSOR)dirty=true;
}
class Monitor final:public session::CursorFeed {
    std::atomic<State> state_{State::Unavailable};
    HANDLE stop_=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    std::thread thread_;
    void run()noexcept{
        const auto focus=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,
                                         nullptr,invalidate,0,0,WINEVENT_OUTOFCONTEXT);
        const auto pointer=SetWinEventHook(EVENT_OBJECT_SHOW,EVENT_OBJECT_HIDE,
                                           nullptr,invalidate,0,0,WINEVENT_OUTOFCONTEXT);
        session::CursorDebounce debounce;
        ULONGLONG next=0;
        for(;;){
            const auto now=GetTickCount64();
            if(dirty||now>=next){
                dirty=false;
                state_.store(debounce.observe(now,sample()));
                next=debounce.next_check(now);
            }
            const auto result=MsgWaitForMultipleObjectsEx(1,&stop_,DWORD(next-now),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if(result==WAIT_OBJECT_0||result==WAIT_FAILED)break;
            MSG message;
            while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE))DispatchMessageW(&message);
        }
        if(pointer)UnhookWinEvent(pointer);
        if(focus)UnhookWinEvent(focus);
        state_.store(State::Unavailable);
    }
public:
    Monitor(){
        if(!stop_)throw std::runtime_error("cursor monitor unavailable");
        try{thread_=std::thread([this]{run();});}
        catch(...){CloseHandle(stop_);throw;}
    }
    ~Monitor()override{
        SetEvent(stop_);
        thread_.join();
        CloseHandle(stop_);
    }
    State latest()const noexcept override{return state_.load();}
};
}
std::unique_ptr<session::CursorFeed> Services::watch_cursor(){
    return std::make_unique<Monitor>();
}
}
