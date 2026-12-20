#pragma once
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <memory>
#include "WorkActivity.h"

namespace drawdaw {
// Releasing old snapshots must not turn an input event into a large destructor.
class DeferredCleanup {
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::function<void()>> jobs;
    RoutineActivity activity;
    bool stopping=false;
    std::thread worker;
    DeferredCleanup():worker([this] {
        for(;;) {
            std::unique_lock lock(mutex);wake.wait(lock,[&]{return stopping || !jobs.empty();});
            if(jobs.empty() && stopping) return;
            auto job=std::move(jobs.front());jobs.pop_front();lock.unlock();RoutineActivity::Completion completed(activity);job();
        }
    }) {}
public:
    ~DeferredCleanup() {{std::lock_guard lock(mutex);stopping=true;}wake.notify_one();worker.join();}
    static DeferredCleanup& instance() {static DeferredCleanup cleanup;return cleanup;}
    void enqueue(std::function<void()> job) {
        {std::lock_guard lock(mutex);if(!stopping) {jobs.push_back(std::move(job));activity.queued();wake.notify_one();return;}}
        job();
    }
    WorkStatus activityStatus() const {return activity.status();}
};
template<class T,class... Args> std::shared_ptr<T> deferredShared(Args&&... args) {
    // Construct the cleanup service before any object using its deleter.
    auto* cleanup=&DeferredCleanup::instance();
    return {new T(std::forward<Args>(args)...),[cleanup](T* value) {cleanup->enqueue([value]{delete value;});}};
}
}
