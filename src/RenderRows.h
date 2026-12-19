#pragma once
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

namespace drawdaw {
// Shared bounded CPU pool, used only by background canvas workers.
class RenderRows {
    std::mutex mutex;std::condition_variable wake;
    std::deque<std::function<void()>> jobs;bool stopping=false;
    std::vector<std::thread> workers;
    RenderRows() {
        unsigned count=std::clamp(std::thread::hardware_concurrency()/2,1u,4u)-1;
        for(unsigned i=0;i<count;++i) workers.emplace_back([this] {
            for(;;) {
                std::unique_lock lock(mutex);wake.wait(lock,[&]{return stopping || !jobs.empty();});
                if(stopping && jobs.empty()) return;
                auto job=std::move(jobs.front());jobs.pop_front();lock.unlock();job();
            }
        });
    }
public:
    ~RenderRows() {{std::lock_guard lock(mutex);stopping=true;}wake.notify_all();for(auto& thread:workers) thread.join();}
    static RenderRows& instance() {static RenderRows pool;return pool;}
    template<class Function> void run(int first,int last,Function function,bool parallel) {
        unsigned parts=parallel && last-first>=64?unsigned(workers.size()+1):1;
        std::vector<std::future<void>> completed;
        for(unsigned part=1;part<parts;++part) {
            auto task=std::make_shared<std::packaged_task<void()>>([=] {for(int row=first+int(part);row<=last;row+=int(parts)) function(row);});
            completed.push_back(task->get_future());
            {std::lock_guard lock(mutex);jobs.push_back([task]{(*task)();});}wake.notify_one();
        }
        for(int row=first;row<=last;row+=int(parts)) function(row);
        for(auto& done:completed) done.get();
    }
};
}
