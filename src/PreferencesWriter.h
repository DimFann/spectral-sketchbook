#pragma once
#include "Preferences.h"
#include "WorkActivity.h"
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

namespace drawdaw {
class PreferencesWriter {
public:
    struct Result {Preferences preferences;bool success;std::string error;};
private:
    std::filesystem::path path;
    std::mutex mutex;std::condition_variable wake;
    std::optional<Preferences> pending;std::optional<Result> result;
    WorkActivity activity;
    bool stopping=false;std::thread worker;
public:
    explicit PreferencesWriter(std::filesystem::path target):path(std::move(target)),worker([this] {
        for(;;) {
            std::unique_lock lock(mutex);wake.wait(lock,[&]{return stopping || pending.has_value();});
            if(!pending && stopping) return;
            auto preferences=std::move(*pending);pending.reset();lock.unlock();
            WorkActivity::Completion completed(activity);
            std::string error;bool success=preferences.save(path,error);
            lock.lock();result=Result{std::move(preferences),success,std::move(error)};
        }
    }) {}
    ~PreferencesWriter() {{std::lock_guard lock(mutex);stopping=true;}wake.notify_one();worker.join();}
    void submit(const Preferences& preferences) {{std::lock_guard lock(mutex);if(!pending) activity.queued();pending=preferences;}wake.notify_one();}
    std::optional<Result> poll() {std::lock_guard lock(mutex);auto value=std::move(result);result.reset();return value;}
    WorkStatus activityStatus() const {return activity.status();}
};
}
