#pragma once
#include <atomic>
#include <cstdint>
#include <chrono>

namespace drawdaw {
struct WorkStatus {bool busy=false;uint64_t revision=0;};
// Count queued and running jobs together. Replacing a pending job does not
// enqueue another unit; completion guards also cover cancellation/error paths.
class WorkActivity {
    std::atomic<unsigned> outstanding{0};
    std::atomic<uint64_t> submitted{0};
public:
    void queued() {outstanding.fetch_add(1,std::memory_order_relaxed);submitted.fetch_add(1,std::memory_order_relaxed);}
    WorkStatus status() const {return {outstanding.load(std::memory_order_relaxed)!=0,submitted.load(std::memory_order_relaxed)};}
    class Completion {
        WorkActivity& activity;
    public:
        explicit Completion(WorkActivity& owner):activity(owner) {}
        Completion(const Completion&)=delete;
        ~Completion() {activity.outstanding.fetch_sub(1,std::memory_order_relaxed);}
    };
};
// Routine animation/housekeeping is normally quiet. Surface it when a job
// takes a noticeable part of a frame, or when outstanding work builds up.
class RoutineActivity {
    using Clock=std::chrono::steady_clock;
    static int64_t ticks() {return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();}
    static constexpr int64_t slowJob=8000000;
    std::atomic<unsigned> outstanding{0};
    std::atomic<int64_t> activeSince{0};
    std::atomic<uint64_t> slowCompletions{0};
public:
    void queued() {outstanding.fetch_add(1,std::memory_order_relaxed);}
    WorkStatus status() const {
        auto start=activeSince.load(std::memory_order_relaxed);
        return {outstanding.load(std::memory_order_relaxed)>=16 || (start && ticks()-start>=slowJob),slowCompletions.load(std::memory_order_relaxed)};
    }
    class Completion {
        RoutineActivity& activity;int64_t start;
    public:
        explicit Completion(RoutineActivity& owner):activity(owner),start(ticks()) {activity.activeSince.store(start,std::memory_order_relaxed);}
        Completion(const Completion&)=delete;
        ~Completion() {
            if(ticks()-start>=slowJob) activity.slowCompletions.fetch_add(1,std::memory_order_relaxed);
            activity.activeSince.store(0,std::memory_order_relaxed);activity.outstanding.fetch_sub(1,std::memory_order_relaxed);
        }
    };
};
}
