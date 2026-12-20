#include "ProcessMemory.h"
#include <chrono>
#include <limits>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define PSAPI_VERSION 2
#include <windows.h>
#include <psapi.h>
#elif defined(__linux__)
#include <fstream>
#include <unistd.h>
#endif

namespace drawdaw {
std::optional<uint64_t> residentMemoryBytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    if(K32GetProcessMemoryInfo(GetCurrentProcess(),&counters,sizeof(counters))) return uint64_t(counters.WorkingSetSize);
#elif defined(__linux__)
    std::ifstream input("/proc/self/statm");uint64_t virtualPages=0,residentPages=0;
    auto pageSize=sysconf(_SC_PAGESIZE);
    if(input>>virtualPages>>residentPages && pageSize>0 && residentPages<=std::numeric_limits<uint64_t>::max()/uint64_t(pageSize))
        return residentPages*uint64_t(pageSize);
#endif
    return {};
}
ProcessMemory::ProcessMemory():worker([this] {
    for(;;) {
        bytes.store(residentMemoryBytes().value_or(0),std::memory_order_relaxed);
        std::unique_lock lock(mutex);
        if(wake.wait_for(lock,std::chrono::seconds(1),[&]{return stopping;})) return;
    }
}) {}
ProcessMemory::~ProcessMemory() {{std::lock_guard lock(mutex);stopping=true;}wake.notify_one();worker.join();}
}
