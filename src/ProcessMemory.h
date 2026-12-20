#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>

namespace drawdaw {
std::optional<uint64_t> residentMemoryBytes();
// Platform queries (including Linux /proc I/O) stay off the input thread.
class ProcessMemory {
    std::atomic<uint64_t> bytes{0};
    std::mutex mutex;std::condition_variable wake;
    bool stopping=false;std::thread worker;
public:
    ProcessMemory();
    ~ProcessMemory();
    std::optional<uint64_t> snapshot() const {
        auto value=bytes.load(std::memory_order_relaxed);
        return value?std::optional<uint64_t>{value}:std::nullopt;
    }
};
}
