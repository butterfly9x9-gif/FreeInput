#include "app/live/worker.h"

namespace mapper::app::live {
Status Worker::status()const{
    std::lock_guard guard(mutex_);
    return published_;
}
void Worker::request(std::unique_lock<std::mutex>& lock){
    pending_=true;
    changed_.notify_all();
    changed_.wait(lock,[this]{return !pending_;});
}
bool Worker::start(Authorization auth,bool paused){
    std::lock_guard serialize(commands_);
    std::unique_lock lock(mutex_);
    if(thread_.joinable()||finished_)return false;
    paused_=paused;
    thread_=std::thread([this,auth]{run(auth);});
    request(lock);
    return published_.state==(paused?State::Paused:State::Active)||published_.state==State::Waiting||published_.state==State::Review;
}
bool Worker::resolve_gravity(bool allow){
    std::lock_guard serialize(commands_);
    std::unique_lock lock(mutex_);
    if(!thread_.joinable()||stopping_||published_.state!=State::Review)return false;
    gravity_decision_=allow;
    request(lock);
    return accepted_;
}
bool Worker::pause(bool value){
    std::lock_guard serialize(commands_);
    std::unique_lock lock(mutex_);
    if(!thread_.joinable()||stopping_||published_.state==State::Review)return false;
    paused_=value;
    request(lock);
    auto state=published_.state;
    return state==State::Waiting||state==(value?State::Paused:State::Active);
}
bool Worker::retune(core::execution::Program program){
    std::lock_guard serialize(commands_);
    std::unique_lock lock(mutex_);
    if(!thread_.joinable()||stopping_||published_.state!=State::Paused)return false;
    replacement_.emplace(std::move(program));
    request(lock);
    return accepted_;
}
bool Worker::recalibrate(){
    std::lock_guard serialize(commands_);
    std::unique_lock lock(mutex_);
    if(!thread_.joinable()||stopping_||published_.state!=State::Paused)return false;
    calibrate_=true;
    request(lock);
    return accepted_;
}
bool Worker::stop(){
    std::lock_guard serialize(commands_);
    std::unique_lock lock(mutex_);
    if(!thread_.joinable()){
        if(!finished_){published_.state=State::Stopped;finished_=true;}
        return true;
    }
    stopping_=true;
    request(lock);
    if(!finished_)return false;
    lock.unlock();
    thread_.join();
    return true;
}
Worker::~Worker(){
    // Public owners must retain the handle when stop fails. This path only
    // protects stack unwinding in native hosts.
    if(thread_.joinable()&&!stop()){
        {std::lock_guard lock(mutex_);finished_=true;}
        changed_.notify_all();
        thread_.join();
    }
}
void Worker::run(Authorization auth){
    pump_.start(auth);
    std::unique_lock lock(mutex_);
    for(;;){
        if(finished_)return;
        if(pending_){
            lock.unlock();
            if(stopping_)pump_.stop();
            else if(gravity_decision_){
                accepted_=pump_.resolve_gravity(*gravity_decision_,paused_);
                gravity_decision_.reset();
            }
            else if(replacement_){
                accepted_=pump_.retune(std::move(*replacement_));
                replacement_.reset();
            }
            else if(calibrate_){accepted_=pump_.recalibrate();calibrate_=false;}
            else pump_.pause(paused_);
            lock.lock();
            pending_=false;
            finished_=pump_.status().state==State::Stopped;
            changed_.notify_all();
        }
        published_=pump_.status();
        if(finished_)return;
        auto wake=[this]{return pending_||finished_;};
        if(published_.state==State::Paused){
            // Only an explicit calibration reads the armed sensor while paused.
            if(published_.sensors.calibration!=Calibration::Collecting&&
                changed_.wait_for(lock,std::chrono::milliseconds(100),wake))continue;
        }else if(published_.state==State::Waiting){
            if(changed_.wait_for(lock,std::chrono::milliseconds(16),wake))continue;
        }else if(published_.state!=State::Active){
            changed_.wait(lock,wake);
            continue;
        }
        lock.unlock();
        pump_.poll(stopping_,paused_);
        lock.lock();
    }
}
}
