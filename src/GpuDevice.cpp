#include "GpuDevice.h"
#include <filesystem>
#include <cstdlib>
#include <map>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace drawdaw::gpu {
namespace {
class Library {
    void* handle=nullptr;
public:
    explicit Library(const std::vector<std::filesystem::path>& paths) {
        for(const auto& path:paths) {
#ifdef _WIN32
            handle=LoadLibraryExW(path.c_str(),nullptr,path.is_absolute()?LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS:LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
#else
            handle=dlopen(path.c_str(),RTLD_NOW|RTLD_LOCAL);
#endif
            if(handle) break;
        }
        if(!handle) throw std::runtime_error("Runtime library is not installed");
    }
    ~Library() {
#ifdef _WIN32
        if(handle) FreeLibrary(static_cast<HMODULE>(handle));
#else
        if(handle) dlclose(handle);
#endif
    }
    template<class T> T get(const char* name) {
#ifdef _WIN32
        auto p=GetProcAddress(static_cast<HMODULE>(handle),name);
#else
        auto p=dlsym(handle,name);
#endif
        if(!p) throw std::runtime_error(std::string("Missing runtime function: ")+name);
        return reinterpret_cast<T>(p);
    }
};
void check(int code,const char* operation) {if(code) throw std::runtime_error(std::string(operation)+" failed ("+std::to_string(code)+")");}
struct ClDevice final:Device {
#ifdef _WIN32
    Library lib{{L"OpenCL.dll"}};
#else
    Library lib{{"libOpenCL.so.1","libOpenCL.so"}};
#endif
    void *context=nullptr,*queue=nullptr,*program=nullptr;
    std::map<std::string,void*> kernels;
    using Handle=void*;
    // OpenCL has a stable C ABI; no SDK or driver import library is required.
    decltype(lib.get<int(*)(unsigned,Handle*,unsigned*)>("clGetPlatformIDs")) platforms=lib.get<int(*)(unsigned,Handle*,unsigned*)>("clGetPlatformIDs");
    decltype(lib.get<int(*)(Handle,uint64_t,unsigned,Handle*,unsigned*)>("clGetDeviceIDs")) devices=lib.get<int(*)(Handle,uint64_t,unsigned,Handle*,unsigned*)>("clGetDeviceIDs");
    template<class T> T fn(const char* n) {return lib.get<T>(n);}
    ClDevice(const char* source) {
        backend=AudioBackend::OpenCL;
        try {
            unsigned count=0;check(platforms(0,nullptr,&count),"OpenCL platforms");std::vector<Handle> ps(count);check(platforms(count,ps.data(),nullptr),"OpenCL platforms");
            Handle selected=nullptr;
            for(auto p:ps) {unsigned n=0;if(devices(p,4,0,nullptr,&n)) continue;std::vector<Handle> ds(n);if(devices(p,4,n,ds.data(),nullptr)) continue;
                for(auto d:ds) {uint64_t fp64=0;auto info=fn<int(*)(Handle,unsigned,size_t,void*,size_t*)>("clGetDeviceInfo");
                    if(!info(d,0x1032,sizeof(fp64),&fp64,nullptr)&&fp64) {selected=d;break;}}if(selected) break;}
            if(!selected) throw std::runtime_error("No OpenCL GPU with double precision support");
            char label[512]{};check(fn<int(*)(Handle,unsigned,size_t,void*,size_t*)>("clGetDeviceInfo")(selected,0x102b,sizeof(label),label,nullptr),"OpenCL device name");name=label;
            int error=0;context=fn<Handle(*)(const intptr_t*,unsigned,const Handle*,void*,void*,int*)>("clCreateContext")(nullptr,1,&selected,nullptr,nullptr,&error);check(error,"OpenCL context");
            queue=fn<Handle(*)(Handle,Handle,uint64_t,int*)>("clCreateCommandQueue")(context,selected,0,&error);check(error,"OpenCL queue");
            program=fn<Handle(*)(Handle,unsigned,const char**,const size_t*,int*)>("clCreateProgramWithSource")(context,1,&source,nullptr,&error);check(error,"OpenCL program");
            error=fn<int(*)(Handle,unsigned,const Handle*,const char*,void*,void*)>("clBuildProgram")(program,1,&selected,"-cl-std=CL1.2",nullptr,nullptr);
            if(error) {size_t size=0;auto log=fn<int(*)(Handle,Handle,unsigned,size_t,void*,size_t*)>("clGetProgramBuildInfo");log(program,selected,0x1183,0,nullptr,&size);std::string message(size,'\0');log(program,selected,0x1183,size,message.data(),nullptr);throw std::runtime_error(message);}
        } catch(...) {clean();throw;}
    }
    void clean() noexcept {try {for(auto [n,k]:kernels) fn<int(*)(Handle)>("clReleaseKernel")(k);if(program) fn<int(*)(Handle)>("clReleaseProgram")(program);if(queue) fn<int(*)(Handle)>("clReleaseCommandQueue")(queue);if(context) fn<int(*)(Handle)>("clReleaseContext")(context);}catch(...) {}}
    ~ClDevice() override {clean();}
    void activate() override {}
    Buffer allocate(size_t size,const void* data) override {int error=0;auto b=fn<Handle(*)(Handle,uint64_t,size_t,void*,int*)>("clCreateBuffer")(context,1|(data?32:0),size,const_cast<void*>(data),&error);check(error,"OpenCL allocation");return reinterpret_cast<Buffer>(b);}
    void release(Buffer b) noexcept override {try {fn<int(*)(Handle)>("clReleaseMemObject")(reinterpret_cast<Handle>(b));}catch(...) {}}
    void launch(const char* kernelName,size_t items,std::span<const Arg> args) override {
        auto& kernel=kernels[kernelName];if(!kernel) {int e=0;kernel=fn<Handle(*)(Handle,const char*,int*)>("clCreateKernel")(program,kernelName,&e);check(e,"OpenCL kernel");}
        for(unsigned i=0;i<args.size();++i) check(fn<int(*)(Handle,unsigned,size_t,const void*)>("clSetKernelArg")(kernel,i,args[i].size,args[i].value.data()),"OpenCL arguments");
        check(fn<int(*)(Handle,Handle,unsigned,const size_t*,const size_t*,const size_t*,unsigned,const Handle*,Handle*)>("clEnqueueNDRangeKernel")(queue,kernel,1,nullptr,&items,nullptr,0,nullptr,nullptr),"OpenCL launch");
    }
    void read(Buffer b,void* out,size_t size) override {check(fn<int(*)(Handle,Handle,unsigned,size_t,size_t,void*,unsigned,const Handle*,Handle*)>("clEnqueueReadBuffer")(queue,reinterpret_cast<Handle>(b),1,0,size,out,0,nullptr,nullptr),"OpenCL read");}
    void finish() override {check(fn<int(*)(Handle)>("clFinish")(queue),"OpenCL finish");}
};
std::filesystem::path runtimeRoot(bool hip) {
#ifdef _WIN32
    char* value=nullptr;size_t size=0;_dupenv_s(&value,&size,hip?"HIP_PATH":"CUDA_PATH");std::filesystem::path result=value?value:"";std::free(value);return result;
#else
    auto value=std::getenv(hip?"HIP_PATH":"CUDA_PATH");return value?value:"";
#endif
}
std::vector<std::filesystem::path> driverPaths(bool hip) {
#ifdef _WIN32
    if(!hip) return {"nvcuda.dll"};std::vector<std::filesystem::path> paths;auto root=runtimeRoot(true);if(!root.empty()) paths.push_back(root/"bin"/"amdhip64.dll");paths.emplace_back("amdhip64.dll");return paths;
#else
    return hip?std::vector<std::filesystem::path>{"libamdhip64.so","/opt/rocm/lib/libamdhip64.so"}:std::vector<std::filesystem::path>{"libcuda.so.1"};
#endif
}
std::vector<std::filesystem::path> compilerPaths(bool hip) {
    std::vector<std::filesystem::path> result;
#ifdef _WIN32
    auto root=runtimeRoot(hip);
    std::vector<std::string> names=hip?std::vector<std::string>{"hiprtc.dll","hiprtc0600.dll","hiprtc0700.dll"}:std::vector<std::string>{"nvrtc64_130_0.dll","nvrtc64_120_0.dll","nvrtc64_112_0.dll"};
    if(!root.empty()) for(auto dir:{"bin/x64","bin"}) {
        for(const auto& n:names) result.emplace_back(root/dir/n);
        std::error_code error;for(const auto& entry:std::filesystem::directory_iterator(root/dir,error)) {
            auto filename=entry.path().filename().string();
            if(entry.path().extension()==".dll"&&filename.starts_with(hip?"hiprtc":"nvrtc64_")&&filename.find("builtins")==std::string::npos) result.push_back(entry.path());
        }
    }
    for(auto n:names) result.emplace_back(n);
#else
    if(hip) result={"libhiprtc.so","/opt/rocm/lib/libhiprtc.so"};else result={"libnvrtc.so","libnvrtc.so.13","libnvrtc.so.12","/usr/local/cuda/lib64/libnvrtc.so"};
#endif
    return result;
}
struct CudaDevice final:Device {
    bool hip;Library driver,compiler;void *context=nullptr,*module=nullptr;int ordinal=0;
    std::map<std::string,void*> kernels;
    template<class T> T fn(const char* cuda,const char* amd) {return driver.get<T>(hip?amd:cuda);}
    template<class T> T rtc(const char* suffix) {return compiler.get<T>((std::string(hip?"hiprtc":"nvrtc")+suffix).c_str());}
    CudaDevice(const char* source,bool h):hip(h),driver(driverPaths(h)),compiler(compilerPaths(h)) {
        backend=hip?AudioBackend::HIP:AudioBackend::CUDA;
        try {
            check(fn<int(*)(unsigned)>("cuInit","hipInit")(0),"GPU initialization");int count=0;check(fn<int(*)(int*)>("cuDeviceGetCount","hipGetDeviceCount")(&count),"GPU count");if(!count) throw std::runtime_error("No supported GPU");
            char label[512]{};check(fn<int(*)(char*,int,int)>("cuDeviceGetName","hipDeviceGetName")(label,sizeof(label),ordinal),"GPU name");name=label;
            check(fn<int(*)(void**,int)>("cuDevicePrimaryCtxRetain","hipDevicePrimaryCtxRetain")(&context,ordinal),"GPU context");activate();
            void* program=nullptr;check(rtc<int(*)(void**,const char*,const char*,int,const char*const*,const char*const*)>("CreateProgram")(&program,source,"audio.cu",0,nullptr,nullptr),"GPU compiler program");
            struct Guard {CudaDevice& d;void*&p;~Guard(){d.rtc<int(*)(void**)>("DestroyProgram")(&p);}} guard{*this,program};
            std::vector<std::string> options; if(!hip) {int major=0,minor=0;check(fn<int(*)(int*,int*,int)>("cuDeviceComputeCapability","")(&major,&minor,ordinal),"CUDA architecture");options={"--gpu-architecture=sm_"+std::to_string(major)+std::to_string(minor),"--fmad=false","--ftz=false"};}
            else options={"-ffp-contract=off"};
            std::vector<const char*> opts;for(auto& o:options) opts.push_back(o.c_str());
            int error=rtc<int(*)(void*,int,const char*const*)>("CompileProgram")(program,int(opts.size()),opts.data());
            if(error) {size_t n=0;rtc<int(*)(void*,size_t*)>("GetProgramLogSize")(program,&n);std::string message(n,'\0');rtc<int(*)(void*,char*)>("GetProgramLog")(program,message.data());throw std::runtime_error(message);}
            size_t size=0;check(rtc<int(*)(void*,size_t*)>(hip?"GetCodeSize":"GetCUBINSize")(program,&size),"GPU compiled size");std::vector<char> code(size);check(rtc<int(*)(void*,char*)>(hip?"GetCode":"GetCUBIN")(program,code.data()),"GPU compiled code");
            check(fn<int(*)(void**,const void*)>("cuModuleLoadData","hipModuleLoadData")(&module,code.data()),"GPU module");
        } catch(...) {clean();throw;}
    }
    void clean() noexcept {try {if(context) activate();if(module) fn<int(*)(void*)>("cuModuleUnload","hipModuleUnload")(module);if(context) fn<int(*)(int)>("cuDevicePrimaryCtxRelease_v2","hipDevicePrimaryCtxRelease")(ordinal);}catch(...) {}}
    ~CudaDevice() override {clean();}
    void activate() override {check(fn<int(*)(void*)>("cuCtxSetCurrent","hipCtxSetCurrent")(context),"GPU current context");}
    Buffer allocate(size_t size,const void* data) override {Buffer b=0;check(fn<int(*)(Buffer*,size_t)>("cuMemAlloc_v2","hipMalloc")(&b,size),"GPU allocation");if(data) {int e=fn<int(*)(Buffer,const void*,size_t)>("cuMemcpyHtoD_v2","hipMemcpyHtoD")(b,data,size);if(e) {release(b);check(e,"GPU upload");}}return b;}
    void release(Buffer b) noexcept override {try {fn<int(*)(Buffer)>("cuMemFree_v2","hipFree")(b);}catch(...) {}}
    void launch(const char* kernelName,size_t items,std::span<const Arg> args) override {
        auto& kernel=kernels[kernelName];if(!kernel) check(fn<int(*)(void**,void*,const char*)>("cuModuleGetFunction","hipModuleGetFunction")(&kernel,module,kernelName),"GPU kernel");
        std::vector<void*> params;for(const auto& a:args) params.push_back(const_cast<unsigned char*>(a.value.data()));
        check(fn<int(*)(void*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,void*,void**,void**)>("cuLaunchKernel","hipModuleLaunchKernel")(kernel,unsigned((items+127)/128),1,1,128,1,1,0,nullptr,params.data(),nullptr),"GPU launch");
    }
    void read(Buffer b,void* out,size_t size) override {check(fn<int(*)(void*,Buffer,size_t)>("cuMemcpyDtoH_v2","hipMemcpyDtoH")(out,b,size),"GPU read");}
    void finish() override {check(fn<int(*)()>("cuCtxSynchronize","hipDeviceSynchronize")(),"GPU finish");}
};
}
std::unique_ptr<Device> openClDevice(const char* source) {return std::make_unique<ClDevice>(source);}
std::unique_ptr<Device> cudaDevice(const char* source,bool hip) {return std::make_unique<CudaDevice>(source,hip);}
}
