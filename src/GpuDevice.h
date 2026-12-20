#pragma once
#include "AudioCompute.h"
#include <array>
#include <cstring>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <algorithm>

namespace drawdaw::gpu {
using Buffer=uint64_t;
struct Arg {
    std::array<unsigned char,32> value{};size_t size=0;bool buffer=false;
    template<class T> static Arg scalar(T v) {static_assert(sizeof(T)<=32);Arg a;a.size=sizeof(T);std::memcpy(a.value.data(),&v,sizeof(T));return a;}
    static Arg memory(Buffer v) {auto a=scalar(v);a.buffer=true;return a;}
};
class Device {
public:
    std::mutex mutex;std::string name;AudioBackend backend;
    virtual ~Device()=default;
    virtual void activate()=0;
    virtual Buffer allocate(size_t,const void*)=0;
    virtual void release(Buffer) noexcept=0;
    virtual void launch(const char*,size_t,std::span<const Arg>)=0;
    virtual void read(Buffer,void*,size_t)=0;
    virtual void finish()=0;
};
class Task {
    Device& device;std::vector<Buffer> buffers;
public:
    explicit Task(Device& d):device(d) {device.activate();}
    ~Task() {for(auto buffer:buffers) device.release(buffer);}
    Buffer bytes(size_t n,const void* data=nullptr) {auto b=device.allocate(std::max(size_t(1),n),data);buffers.push_back(b);return b;}
    template<class T> Buffer input(std::span<const T> data) {if(data.empty()) return bytes(8);return bytes(data.size_bytes(),data.data());}
    template<class T> Buffer input(const std::vector<T>& data) {return input(std::span<const T>(data));}
    void run(const char* kernel,size_t items,std::initializer_list<Arg> args) {if(items) device.launch(kernel,items,{args.begin(),args.size()});}
    template<class T> void output(Buffer b,std::span<T> out) {if(!out.empty()) device.read(b,out.data(),out.size_bytes());}
    void finish() {device.finish();}
};
std::unique_ptr<Device> openClDevice(const char* source);
std::unique_ptr<Device> cudaDevice(const char* source,bool hip=false);
}
