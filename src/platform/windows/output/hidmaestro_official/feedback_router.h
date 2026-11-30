#pragma once
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace mapper::platform::windows::output::official {
// Windows Host feedback delivery. Each bound virtual instance has a bounded
// latest-state worker. SDK callbacks never perform physical writes.
class FeedbackRouter final {
public:
    using Send = std::function<bool(std::uint64_t,const std::array<std::uint8_t,2>&)>;
    explicit FeedbackRouter(Send send):send_(std::move(send)) {}
    ~FeedbackRouter(){stop();}
    FeedbackRouter(const FeedbackRouter&)=delete;
    FeedbackRouter& operator=(const FeedbackRouter&)=delete;
    // Source is the opened physical instance token, never a discovery-list index.
    bool bind(int slot,std::uint64_t source,bool await_input=false) {
        if(slot<0 || !source)return false;
        std::lock_guard lock(mutex_);
        if(routes_.contains(slot))return false;
        auto route=std::make_shared<Route>(source,send_,!await_input);
        route->worker=std::thread([route]{route->run();});
        routes_.emplace(slot,std::move(route));
        return true;
    }
    void start(int slot,std::uint64_t source) {(void)bind(slot,source);} // previous single-route API
    void input_ready() noexcept {
        std::lock_guard lock(mutex_);
        for(auto& [slot,route]:routes_)route->activate();
    }
    void post(int slot,std::uint8_t low,std::uint8_t high) noexcept {
        std::shared_ptr<Route> route;
        {std::lock_guard lock(mutex_);auto it=routes_.find(slot);
            if(it==routes_.end()){++rejected_;return;}route=it->second;}
        route->post(low,high);
    }
    bool unbind(int slot,bool send_zero=true) noexcept {
        std::shared_ptr<Route> route;
        {std::lock_guard lock(mutex_);auto it=routes_.find(slot);
            if(it==routes_.end())return false;route=std::move(it->second);routes_.erase(it);}
        route->stop(send_zero);
        auto history=route->stats();
        if(!send_zero)history.failed=false; // a disconnected physical transport cannot accept a final write
        {std::lock_guard lock(mutex_);add(retired_,history);}
        return true;
    }
    struct Stats {std::uint64_t received{},coalesced{},rejected{},writes{};bool failed{};};
    void stop() noexcept {
        std::map<int,std::shared_ptr<Route>> routes;
        {std::lock_guard lock(mutex_);routes.swap(routes_);}
        for(auto& [slot,route]:routes){(void)slot;route->stop();}
        {std::lock_guard lock(mutex_);for(const auto& [slot,route]:routes){(void)slot;add(retired_,route->stats());}}
    }
    bool failed() const noexcept {return stats().failed;}
    Stats stats() const noexcept {
        std::lock_guard lock(mutex_);auto result=retired_;result.rejected+=rejected_;
        for(const auto& [slot,route]:routes_){(void)slot;add(result,route->stats());}
        return result;
    }
private:
    static void add(Stats& to,const Stats& from) noexcept {
        to.received+=from.received;to.coalesced+=from.coalesced;
        to.rejected+=from.rejected;to.writes+=from.writes;to.failed|=from.failed;
    }
    struct Route {
        explicit Route(std::uint64_t id,const Send& callback,bool active):source(id),send(callback),ready(active) {}
        void activate() noexcept {
            std::lock_guard lock(mutex);
            ready=true;
            changed.notify_one();
        }
        void post(std::uint8_t low,std::uint8_t high) noexcept {
            std::lock_guard lock(mutex);
            if(stopping || failed){++rejected;return;}
            ++received;if(has_pending)++coalesced;
            pending={low,high};received_at=std::chrono::steady_clock::now();has_pending=true;changed.notify_one();
        }
        void stop(bool send_zero=true) noexcept {
            {std::lock_guard lock(mutex);stopping=true;skip_final_write=!send_zero || !ready;pending={0,0};has_pending=true;changed.notify_one();}
            if(worker.joinable())worker.join();
        }
        Stats stats() const noexcept {
            std::lock_guard lock(mutex);return {received,coalesced,rejected,writes,failed};
        }
        void run() noexcept {
            std::unique_lock lock(mutex);
            auto deadline=std::chrono::steady_clock::time_point::max();
            for(;;) {
                if(!ready)changed.wait(lock,[&]{return ready || stopping;});
                if(!has_pending) {
                    if(deadline==std::chrono::steady_clock::time_point::max())
                        changed.wait(lock,[&]{return has_pending;});
                    else if(!changed.wait_until(lock,deadline,[&]{return has_pending;}))
                        {pending={0,0};has_pending=true;}
                }
                auto strength=pending;
                has_pending=false;
                const bool ending=stopping;
                if(ending && skip_final_write)break; // transport is already gone; do not write to a new owner
                deadline=(strength[0] || strength[1]) && !ending ?
                    received_at+std::chrono::seconds(2) :
                    std::chrono::steady_clock::time_point::max();
                if(std::chrono::steady_clock::now()>=deadline){
                    strength={0,0};deadline=std::chrono::steady_clock::time_point::max();
                }
                lock.unlock();
                bool ok=false;
                try {ok=send(source,strength);} catch(...) {}
                lock.lock();++writes;
                if(!ok){failed=true;stopping=true;}
                if(ending || failed) {
                    if(!ending && (strength[0] || strength[1])) {
                        lock.unlock();try {(void)send(source,{0,0});} catch(...) {}
                        lock.lock();++writes;
                    }
                    break;
                }
            }
        }
        const std::uint64_t source;
        const Send send;
        mutable std::mutex mutex;
        std::condition_variable changed;
        std::thread worker;
        std::array<std::uint8_t,2> pending{};
        std::chrono::steady_clock::time_point received_at{};
        bool ready;
        bool has_pending{},stopping{},failed{},skip_final_write{};
        std::uint64_t received{},coalesced{},rejected{},writes{};
    };
    Send send_;
    mutable std::mutex mutex_;
    std::map<int,std::shared_ptr<Route>> routes_;
    Stats retired_{};
    std::uint64_t rejected_{};
};
}
