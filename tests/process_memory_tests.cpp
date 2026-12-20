#include "ProcessMemory.h"
#include <chrono>
#include <thread>
#include <iostream>
#include <cstdlib>
using namespace drawdaw;
int main() {
    auto direct=residentMemoryBytes();
    if(!direct || *direct<1024*1024) {std::cerr<<"Resident memory query must return bytes for the current process\n";return 1;}
    ProcessMemory memory;auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    while(!memory.snapshot() && std::chrono::steady_clock::now()<deadline) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    auto sampled=memory.snapshot();
    if(!sampled || *sampled<1024*1024) {std::cerr<<"Background memory sampling did not publish resident bytes\n";return 1;}
    std::cout<<"Process memory: resident bytes queried and published asynchronously ("<<*sampled<<" bytes).\n";
}
