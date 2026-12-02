#include "platform/windows/output/precision_wait.h"
#define NOMINMAX
#include <Windows.h>
#include <stdexcept>

namespace mapper::platform::windows {
namespace {
class PrecisionWait final:public mapper::output::WaitSignal {
    HANDLE event_{},timer_{};
public:
    PrecisionWait(){
        event_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        timer_=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        if(!timer_&&GetLastError()==ERROR_INVALID_PARAMETER)timer_=CreateWaitableTimerExW(nullptr,nullptr,0,TIMER_ALL_ACCESS);
        if(!event_||!timer_){if(event_)CloseHandle(event_);if(timer_)CloseHandle(timer_);throw std::runtime_error("cannot create output timing wait");}
    }
    ~PrecisionWait() override{CloseHandle(timer_);CloseHandle(event_);}
    void notify() noexcept override{SetEvent(event_);}
    void wait(std::optional<std::uint64_t> duration) override{
        DWORD result;
        // Windows' high-resolution waitable timer still has a practical
        // sub-millisecond floor. A bounded short tail avoids turning a
        // 333 us sample interval into a succession of 0.5-1 ms sleeps.
        // No global timer-resolution or process-priority changes are made.
        if(duration && *duration<=400'000){
            LARGE_INTEGER frequency,start,current;QueryPerformanceFrequency(&frequency);QueryPerformanceCounter(&start);
            const auto ticks=static_cast<LONGLONG>((*duration*frequency.QuadPart+999'999'999)/1'000'000'000);
            do{
                result=WaitForSingleObject(event_,0);
                if(result==WAIT_OBJECT_0)return;
                if(result==WAIT_FAILED)throw std::runtime_error("output timing wait failed");
                YieldProcessor();QueryPerformanceCounter(&current);
            }while(current.QuadPart-start.QuadPart<ticks);
            return;
        }
        if(duration){
            LARGE_INTEGER due;due.QuadPart=-static_cast<LONGLONG>(*duration/100+1);
            if(!SetWaitableTimerEx(timer_,&due,0,nullptr,nullptr,nullptr,0))throw std::runtime_error("cannot arm output timing wait");
            HANDLE handles[]{event_,timer_};result=WaitForMultipleObjects(2,handles,FALSE,INFINITE);CancelWaitableTimer(timer_);
        }else result=WaitForSingleObject(event_,INFINITE);
        if(result==WAIT_FAILED)throw std::runtime_error("output timing wait failed");
    }
};
}
std::shared_ptr<mapper::output::WaitSignal> make_output_precision_wait(){return std::make_shared<PrecisionWait>();}
}
