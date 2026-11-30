#pragma once
#include "app/validation.h"
#include <atomic>
namespace mapper::app {
enum class SessionCommand { None, Reload, Quit };
enum class StopRequest { None, Quit, Interrupt };
SessionCommand session_command(int key,bool serve,bool profile_selected) noexcept;
// Request token only; callbacks perform no shutdown, I/O, locks or mapping.
class SessionControl {
public:
    void request(StopRequest reason) noexcept {auto empty=StopRequest::None;reason_.compare_exchange_strong(empty,reason);}
    StopRequest requested() const noexcept {return reason_.load();}
private:
    static_assert(std::atomic<StopRequest>::is_always_lock_free);
    std::atomic<StopRequest> reason_{StopRequest::None};
};
output::Status finish_session(ValidationApp&,const char* reason,std::ostream&);
// Owner-side diagnostic classification only; never changes stop or delivery policy.
const char* session_stop_reason(StopRequest,bool input_terminal,DesktopStopState,
                               output::Status runtime_failure,bool duration_elapsed) noexcept;
int session_exit_code(const AppStats&,output::Status,std::uint64_t release_failures=0,std::size_t held=0,bool require_input=true) noexcept;
int complete_session_log(int exit_code,std::ostream& out,std::ostream& error);
}
