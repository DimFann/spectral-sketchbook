#include "AudioCompute.h"
#include "GpuDevice.h"
#include "AudioKernels.h"
#include "Spectrogram.h"
#include "SpectralImport.h"
#include "WaveOscillator.h"
#include "Instrument.h"
#include <atomic>
#include <condition_variable>
#include <thread>
#include <numbers>

namespace drawdaw {
namespace {
struct Manager {
    std::mutex mutex;std::condition_variable ready;std::jthread discovery;
    AudioBackendStatus status;std::vector<std::shared_ptr<gpu::Device>> devices;
    std::atomic<AudioBackend> preference{AudioBackend::CPU};std::atomic<uint64_t> revision{0};
    std::array<std::atomic<uint64_t>,9> counts{};bool started=false;
    ~Manager() {if(discovery.joinable()) discovery.join();}
    void start() {
        std::lock_guard lock(mutex);if(started) return;started=true;status.discovering=true;
        discovery=std::jthread([this] {
            for(auto backend:{AudioBackend::CUDA,AudioBackend::HIP,AudioBackend::OpenCL}) {
                AudioBackendDevice info{backend,"","",false};std::shared_ptr<gpu::Device> device;
                try {
                    device=backend==AudioBackend::OpenCL?gpu::openClDevice(gpu::kernels):gpu::cudaDevice(gpu::kernels,backend==AudioBackend::HIP);
                    gpu::Task probe(*device);std::vector<float> signal{.25f,-.5f,2,-2},gains{.5f},result(4);std::vector<int> lengths{4};
                    auto input=probe.input(signal),length=probe.input(lengths),gain=probe.input(gains),out=probe.bytes(4*sizeof(float));
                    probe.run("mixAudio",4,{gpu::Arg::memory(input),gpu::Arg::memory(length),gpu::Arg::memory(gain),gpu::Arg::memory(out),gpu::Arg::scalar(4),gpu::Arg::scalar(1)});probe.output(out,std::span(result));probe.finish();
                    if(result!=std::vector<float>{.125f,-.25f,1,-1}) throw std::runtime_error("GPU numerical startup check failed");
                    info.name=device->name;info.available=true;
                }
                catch(const std::exception& e) {device.reset();info.detail=e.what();}
                std::lock_guard guard(mutex);status.devices.push_back(std::move(info));if(device) devices.push_back(std::move(device));
            }
            {std::lock_guard guard(mutex);status.discovering=false;++revision;}ready.notify_all();
        });
    }
    std::shared_ptr<gpu::Device> selected(size_t work) {
        auto p=preference.load();if(p==AudioBackend::CPU) return {};
        if(p==AudioBackend::Automatic&&work<16384) return {};
        std::lock_guard guard(mutex);for(auto& d:devices) if(p==AudioBackend::Automatic||p==d->backend) return d;return {};
    }
    void failed(const std::shared_ptr<gpu::Device>& d,const std::exception& e) {
        std::lock_guard lock(mutex);status.error=std::string(audioBackendName(d->backend))+": "+e.what();
        for(auto& info:status.devices) if(info.backend==d->backend) {info.available=false;info.detail=e.what();}
        std::erase(devices,d);++revision;++counts[8];
    }
};
Manager& manager() {static Manager m;return m;}
using gpu::Arg;using gpu::Buffer;using gpu::Task;
Arg mem(Buffer b) {return Arg::memory(b);}
template<class T> Arg scalar(T value) {return Arg::scalar(value);}
Buffer fftTask(Task& task,Buffer input,int n,int batches,bool inverse) {
    std::vector<std::complex<float>> twiddles;for(int length=2;length<=n;length*=2) {auto step=std::polar(1.0f,(inverse?2:-2)*std::numbers::pi_v<float>/length);std::complex<float> phase=1;for(int i=0;i<length/2;++i) {twiddles.push_back(phase);phase*=step;}}
    auto output=task.bytes(size_t(n)*batches*sizeof(std::complex<float>)),twiddle=task.input(twiddles);
    task.run("reverseBits",size_t(n)*batches,{mem(input),mem(output),scalar(n),scalar(batches),scalar(0)});
    int offset=0;for(int length=2;length<=n;length*=2) {task.run("butterfly",size_t(n)/2*batches,{mem(output),mem(twiddle),scalar(n),scalar(batches),scalar(length),scalar(offset)});offset+=length/2;}
    return output;
}
template<class Function> bool dispatch(size_t work,int counter,ImportControl* control,Function function) {
    auto& m=manager();auto d=m.selected(work);if(!d) return false;if(control) control->checkpoint();
    try {std::lock_guard lock(d->mutex);Task task(*d);function(task);task.finish();++m.counts[counter];}
    catch(const std::exception& e) {m.failed(d,e);return false;}
    if(control) control->checkpoint();return true;
}
}
const char* audioBackendName(AudioBackend b) {switch(b) {case AudioBackend::Automatic:return "Automatic";case AudioBackend::CPU:return "CPU";case AudioBackend::OpenCL:return "OpenCL";case AudioBackend::CUDA:return "NVIDIA CUDA";case AudioBackend::HIP:return "AMD HIP";}return "CPU";}
void discoverAudioBackends() {manager().start();}
void setAudioBackend(AudioBackend b) {auto& m=manager();if(b!=AudioBackend::CPU) m.start();if(m.preference.exchange(b)!=b) ++m.revision;}
AudioBackend audioBackend() {return manager().preference;}
uint64_t audioBackendRevision() {return manager().revision;}
AudioBackendStatus audioBackendStatus() {auto& m=manager();std::lock_guard lock(m.mutex);auto s=m.status;s.preferred=m.preference;s.resolved=AudioBackend::CPU;for(auto& d:m.devices) if(s.preferred==AudioBackend::Automatic||s.preferred==d->backend) {s.resolved=d->backend;break;}return s;}
AudioComputeStats audioComputeStats() {auto& c=manager().counts;return {c[0],c[1],c[2],c[3],c[4],c[5],c[6],c[7],c[8]};}
bool waitForAudioBackend(unsigned timeout) {auto& m=manager();std::unique_lock lock(m.mutex);return m.ready.wait_for(lock,std::chrono::milliseconds(timeout),[&]{return !m.status.discovering;});}
bool gpuFftBatch(std::span<std::complex<float>> data,int n,bool inverse,ImportControl* control) {
    if(n<2||(n&(n-1))||data.empty()||data.size()%n||!manager().selected(data.size())) return false;std::vector<std::complex<float>> result(data.size());
    bool ok=dispatch(data.size(),2,control,[&](Task& task) {
        auto input=task.input(std::span<const std::complex<float>>(data)),output=fftTask(task,input,n,int(data.size()/n),inverse);
        task.output(output,std::span(result));if(inverse) for(auto& v:result) v/=float(n);
    });if(ok) std::copy(result.begin(),result.end(),data.begin());return ok;
}
bool gpuNotes(const Spectrogram& image,std::vector<float>& output,int first,bool imported,ImportControl* control,int channel,bool finalize) {
    if(image.spectralMode||output.empty()||!manager().selected(output.size())) return false;std::vector<float> result(output.size());
    bool ok=dispatch(output.size(),0,control,[&](Task& task) {
        int width=image.width+1;std::vector<float> energy,retained;std::vector<WaveMix> colors;std::vector<double> phases,frequencies;std::vector<int> levels;
        bool cellPhase=!image.phaseSeeds.empty();int lo=std::max(0,int(float(first)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate)-1),hi=std::min(image.width-1,int(float(first+int(output.size()))*Spectrogram::columnsPerSecond/Spectrogram::sampleRate)+1);
        for(int row=0;row<Spectrogram::rows;++row) {
            if(control) control->checkpoint();bool active=false;for(int x=lo;x<=hi;++x) if(image.paintedAt(x,row)>0) {active=true;break;}if(!active) continue;
            for(int x=0;x<width;++x) {energy.push_back(x<image.width?image.at(x,row):0);retained.push_back(imported&&x<image.width?image.retainedAt(x,row):0);colors.push_back(x<image.width?image.colorAt(x,row):WaveMix{0,0,0});if(cellPhase) phases.push_back(x<image.width?image.phaseAt(x,row):0);}
            if(!cellPhase) phases.push_back(Spectrogram::rowPhase(row,image.phaseSeed));frequencies.push_back(Spectrogram::frequency(row));levels.push_back(WaveOscillator::levelFor(frequencies.back()));
        }
        auto out=task.input(output),e=task.input(energy),r=task.input(retained),c=task.input(colors),p=task.input(phases),f=task.input(frequencies),l=task.input(levels),t=task.input(WaveOscillator::instance().exportTables());
        for(size_t begin=0;begin<output.size();begin+=32768) {
            if(control) control->checkpoint();
            task.run("notes",std::min(size_t(32768),output.size()-begin),{mem(out),mem(e),mem(r),mem(c),mem(p),mem(f),mem(l),mem(t),scalar(width),scalar(int(frequencies.size())),scalar(int(output.size())),scalar(first),scalar(imported?image.sourceOffset:0),scalar(int(imported)),scalar(channel),scalar(int(cellPhase)),scalar(int(finalize)),scalar(image.lengthSamples),scalar(float(Spectrogram::columnsPerSecond)),scalar(int(begin))});task.finish();
        }task.output(out,std::span(result));
    });if(ok) output.swap(result);return ok;
}
bool gpuSpectrum(const Spectrogram& image,std::vector<float>& output,int first,bool imported,ImportControl* control,int channel,bool finalize) {
    if(audioBackend()==AudioBackend::CPU||!manager().selected(output.size())) return false;
    constexpr int n=Spectrogram::spectrumSize,hop=256;int end=first+int(output.size());std::vector<float> result=output,window(n);
    for(int i=0;i<n;++i) window[i]=float((.5-.5*std::cos(2*std::numbers::pi*i/n))/(n/(2.0*hop)));
    std::vector<int> active;int x0=std::max(0,int((first-n/2)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate)-1),x1=std::min(image.width-1,int((end+n/2)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate)+1);
    for(int row=1;row<image.rowCount();++row) for(int x=x0;x<=x1;++x) if(image.paintedAt(x,row)>0) {active.push_back(row);break;}
    int center=int(std::floor(double(first-n/2)/hop))*hop;
    do {
        std::vector<int> centers;std::vector<std::complex<float>> bins;
        for(;center<end+n/2&&centers.size()<64;center+=hop) {
            if(control) control->checkpoint();float column=float(center)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate;
            std::vector<std::complex<float>> frame(n);bool any=false;
            for(int row:active) {
                float base=imported?image.sampleRetained(column,row):0,amplitude=std::max(0.0f,image.sample(column,row)-base)*.035f;if(channel) amplitude*=image.sampleColor(column,row).channelGain(channel);if(amplitude<=0) continue;
                double phase=2*std::numbers::pi*(double(row)*(double(center)-n/2+(imported?image.sourceOffset:0))/n+Spectrogram::rowPhase(row,image.phaseSeed));std::complex<float> rotation{1,0};
                if(!image.phaseSeeds.empty()) {int x=int(std::floor(column));float fraction=column-x,a=image.paintedAt(x,row)*(1-fraction),b=image.paintedAt(x+1,row)*fraction;
                    if(a+b>0) rotation=(a*std::polar(1.0f,float(2*std::numbers::pi*image.phaseAt(x,row)))+b*std::polar(1.0f,float(2*std::numbers::pi*image.phaseAt(x+1,row))))/(a+b);phase-=2*std::numbers::pi*Spectrogram::rowPhase(row,image.phaseSeed);}
                if(row==n/2) frame[row]={amplitude*n*(image.phaseSeeds.empty()?float(std::cos(phase)):(std::polar(1.0f,float(phase))*rotation).real()),0};
                else {frame[row]=std::polar(amplitude*n*.5f,float(std::remainder(phase-std::numbers::pi/2,2*std::numbers::pi)))*rotation;frame[n-row]=std::conj(frame[row]);}any=true;
            }
            if(any) {centers.push_back(center);bins.insert(bins.end(),frame.begin(),frame.end());}
        }
        bool last=center>=end+n/2;
        if(!dispatch(std::max(output.size(),bins.size()),1,control,[&](Task& task) {
            auto out=task.input(result);if(!centers.empty()) {auto in=task.input(bins),w=task.input(window),c=task.input(centers),transformed=fftTask(task,in,n,int(centers.size()),true);
                task.run("overlap",result.size(),{mem(transformed),mem(w),mem(c),mem(out),scalar(n),scalar(int(centers.size())),scalar(first),scalar(int(result.size()))});}
            if(last&&finalize) task.run("finishAudio",result.size(),{mem(out),scalar(first),scalar(int(result.size())),scalar(image.lengthSamples),scalar(int(imported))});task.output(out,std::span(result));
        })) return false;
    } while(center<end+n/2);
    output.swap(result);return true;
}
bool gpuAnalyze(std::span<const float> pcm,Spectrogram& image,std::span<const int> columns,ImportControl* control) {
    if(audioBackend()==AudioBackend::CPU||!manager().selected(pcm.size())) return false;
    constexpr int n=8192;std::vector<float> window(n),fraction(n/2+1);std::vector<int> mapping(n/2+1,-1);
    for(int i=0;i<n;++i) window[i]=.5f-.5f*std::cos(2*std::numbers::pi_v<float>*i/(n-1));
    for(int bin=1;bin<=n/2;++bin) {float hz=float(bin)*Spectrogram::sampleRate/n;if(hz<Spectrogram::minFrequency||hz>Spectrogram::maxFrequency) continue;float row=float(Spectrogram::rowForFrequency(hz));int r=int(row);if(r<0||r>=Spectrogram::rows) continue;mapping[bin]=r;fraction[bin]=row-r;}
    std::vector<int> ranges(size_t(image.rowCount())*2);for(int row=0;row<image.rowCount();++row) {ranges[2*row]=n;ranges[2*row+1]=0;}
    for(int bin=1;bin<=n/2;++bin) if(mapping[bin]>=0) for(int row=mapping[bin];row<=mapping[bin]+1&&row<image.rowCount();++row) {ranges[2*row]=std::min(ranges[2*row],bin);ranges[2*row+1]=std::max(ranges[2*row+1],bin);}
    // Commit only after all batches succeed, so CPU fallback sees an unchanged grid.
    std::vector<float> values(columns.size()*image.rowCount());
    for(size_t start=0;start<columns.size();start+=32) {
        if(control) {control->checkpoint();control->report(.25f+.60f*float(start)/std::max(size_t(1),columns.size()));}
        int frames=int(std::min(size_t(32),columns.size()-start));std::vector<int> centers;for(int i=0;i<frames;++i) centers.push_back(int(float(columns[start+i])/Spectrogram::columnsPerSecond*Spectrogram::sampleRate));
        if(!dispatch(size_t(n)*frames,3,control,[&](Task& task) {
            auto source=task.input(pcm),w=task.input(window),c=task.input(centers),input=task.bytes(size_t(n)*frames*sizeof(std::complex<float>));
            task.run("windowFrames",size_t(n)*frames,{mem(source),mem(w),mem(c),mem(input),scalar(int(pcm.size())),scalar(n),scalar(frames)});
            auto bins=fftTask(task,input,n,frames,false),map=task.input(mapping),frac=task.input(fraction),range=task.input(ranges),output=task.bytes(size_t(frames)*image.rowCount()*sizeof(float));
            task.run("magnitude",size_t(frames)*image.rowCount(),{mem(bins),mem(map),mem(frac),mem(range),mem(output),scalar(n),scalar(frames),scalar(image.rowCount()),scalar(int(image.spectralMode))});task.output(output,std::span(values).subspan(start*image.rowCount(),size_t(frames)*image.rowCount()));
        })) return false;
    }
    for(size_t i=0;i<columns.size();++i) for(int row=0;row<image.rowCount();++row) image.energy[size_t(row)*image.width+columns[i]]=values[i*image.rowCount()+row];return true;
}
bool gpuFilter(const Spectrogram& image,bool filtered,int channel,int first,int last,std::vector<float>& output,ImportControl* control) {
    if(!filtered||!image.sourcePcm||!image.reference||!manager().selected(size_t(last-first))) return false;
    constexpr int n=4096,hop=256;int count=image.lengthSamples;std::vector<float> source(count),result(last-first),normalization(last-first),window(n),pitch(n/2+1,-1);
    long long sourceEnd=std::min<long long>(image.sourceEnd,static_cast<long long>(image.sourcePcm->size()));
    for(int i=0;i<count;++i) {long long at=static_cast<long long>(image.sourceOffset)+i;if(at<0||at>=sourceEnd) continue;float l=(*image.sourcePcm)[size_t(at)],r=image.sourceRightPcm?(*image.sourceRightPcm)[size_t(at)]:l;source[i]=channel<0?l:channel>0?r:(l+r)*.5f;}
    for(int i=0;i<n;++i) window[i]=.5f-.5f*std::cos(2*std::numbers::pi_v<float>*i/(n-1));
    for(int bin=1;bin<=n/2;++bin) {float hz=float(bin)*Spectrogram::sampleRate/n;if(hz>=Spectrogram::minFrequency&&hz<=Spectrogram::maxFrequency) pitch[bin]=float(image.rowForHz(hz));}
    int center=std::max(0,int(std::floor(double(first-n/2)/hop))*hop);
    while(center<std::min(count+n/2,last+n/2)) {
        std::vector<int> centers,changed;std::vector<float> masks;
        for(;center<std::min(count+n/2,last+n/2)&&centers.size()<64;center+=hop) {
            if(control) control->checkpoint();centers.push_back(center);float column=float(center)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate;bool any=false;masks.push_back(1);
            auto gain=[&](int row) {if(row<0||row>=image.rowCount()) return 1.0f;float base=image.reference->sample(column,row);return base>.0000001f?std::clamp(image.sampleRetained(column,row)/base,0.0f,1.0f):1.0f;};
            for(int bin=1;bin<=n/2;++bin) {float amount=1;if(pitch[bin]>=0) {int row=int(pitch[bin]);amount=std::lerp(gain(row),gain(row+1),pitch[bin]-row);}masks.push_back(amount);any|=amount<.9999999f;}changed.push_back(int(any));
        }
        if(!dispatch(size_t(n)*centers.size(),4,control,[&](Task& task) {
            int frames=int(centers.size());auto pcm=task.input(source),w=task.input(window),c=task.input(centers),change=task.input(changed),mask=task.input(masks),in=task.bytes(size_t(n)*frames*sizeof(std::complex<float>)),out=task.input(result),norm=task.input(normalization);
            task.run("windowFrames",size_t(n)*frames,{mem(pcm),mem(w),mem(c),mem(in),scalar(count),scalar(n),scalar(frames)});auto bins=fftTask(task,in,n,frames,false);
            task.run("applyMask",size_t(n)*frames,{mem(bins),mem(mask),scalar(n),scalar(frames)});auto inverse=fftTask(task,bins,n,frames,true);
            task.run("overlapNormalized",result.size(),{mem(inverse),mem(w),mem(c),mem(change),mem(pcm),mem(out),mem(norm),scalar(n),scalar(frames),scalar(first),scalar(int(result.size())),scalar(1)});task.output(out,std::span(result));task.output(norm,std::span(normalization));
        })) return false;
    }
    for(int i=first;i<last;++i) {size_t j=size_t(i-first);result[j]=static_cast<long long>(image.sourceOffset)+i<sourceEnd?source[i]+(normalization[j]>.000001f?result[j]/normalization[j]:0):0;}output.swap(result);return true;
}
bool gpuTranspose(std::span<const float> pcm,int shift,bool spectral,std::vector<float>& output,ImportControl* control) {
    if(!shift||pcm.empty()||!manager().selected(pcm.size())) return false;
    constexpr int n=4096,hop=256;std::vector<float> result(pcm.size()),normalization(pcm.size()),window(n);std::vector<double> state(2*(n/2+1),0);
    for(int i=0;i<n;++i) window[i]=.5f-.5f*std::cos(float(2*std::numbers::pi*i/(n-1)));double ratio=spectral?1:std::exp2(double(shift)/48),offset=spectral?shift*Spectrogram::spectrumBinHz:0;
    int center=0;while(center<int(pcm.size())+n/2) {
        bool first=center==0;std::vector<int> centers;for(;center<int(pcm.size())+n/2&&centers.size()<64;center+=hop) centers.push_back(center);
        if(!dispatch(size_t(n)*centers.size(),5,control,[&](Task& task) {
            int frames=int(centers.size());auto source=task.input(pcm),w=task.input(window),c=task.input(centers),st=task.input(state),in=task.bytes(size_t(n)*frames*sizeof(std::complex<float>)),rotated=task.bytes(size_t(n/2+1)*frames*sizeof(std::complex<float>)),mapped=task.bytes(size_t(n)*frames*sizeof(std::complex<float>)),out=task.input(result),norm=task.input(normalization);
            task.run("windowFrames",size_t(n)*frames,{mem(source),mem(w),mem(c),mem(in),scalar(int(pcm.size())),scalar(n),scalar(frames)});auto bins=fftTask(task,in,n,frames,false);
            task.run("vocoder",n/2+1,{mem(bins),mem(st),mem(rotated),scalar(n),scalar(frames),scalar(int(first)),scalar(ratio),scalar(offset)});
            task.run("remapBins",size_t(n)*frames,{mem(rotated),mem(mapped),scalar(n),scalar(frames),scalar(ratio),scalar(offset)});auto inverse=fftTask(task,mapped,n,frames,true);
            task.run("overlapNormalized",result.size(),{mem(inverse),mem(w),mem(c),mem(c),mem(source),mem(out),mem(norm),scalar(n),scalar(frames),scalar(0),scalar(int(result.size())),scalar(0)});task.output(out,std::span(result));task.output(norm,std::span(normalization));task.output(st,std::span(state));
        })) return false;
    }
    for(size_t i=0;i<result.size();++i) result[i]=normalization[i]>1e-8f?result[i]/normalization[i]:0;output.swap(result);return true;
}
bool gpuMix(std::span<const AudioMixInput> layers,int count,std::vector<float>& output,ImportControl* control) {
    if(count<=0||layers.empty()||!manager().selected(size_t(count)*layers.size())) return false;std::vector<float> result(count);
    bool ok=dispatch(size_t(count)*layers.size(),7,control,[&](Task& task) {
        std::vector<float> input(size_t(count)*layers.size()),gains;std::vector<int> lengths;for(size_t l=0;l<layers.size();++l) {auto n=std::min(size_t(count),layers[l].samples.size());std::copy_n(layers[l].samples.begin(),n,input.begin()+l*count);gains.push_back(layers[l].gain);lengths.push_back(int(n));}
        auto in=task.input(input),lens=task.input(lengths),gain=task.input(gains),out=task.bytes(result.size()*sizeof(float));task.run("mixAudio",count,{mem(in),mem(lens),mem(gain),mem(out),scalar(count),scalar(int(layers.size()))});task.output(out,std::span(result));
    });if(ok) output.swap(result);return ok;
}
bool gpuAddVoice(std::vector<float>& left,std::vector<float>& right,std::span<const float> voice,int offset,float pan) {
    if(offset<0||size_t(offset)+voice.size()>left.size()||left.size()!=right.size()||!manager().selected(voice.size())) return false;std::vector<float> l(left.size()),r(right.size());
    bool ok=dispatch(voice.size(),7,nullptr,[&](Task& task) {auto lb=task.input(left),rb=task.input(right),v=task.input(voice);task.run("addVoice",voice.size(),{mem(lb),mem(rb),mem(v),scalar(offset),scalar(int(voice.size())),scalar(pan>0?1-pan:1),scalar(pan<0?1+pan:1)});task.output(lb,std::span(l));task.output(rb,std::span(r));});if(ok) {left.swap(l);right.swap(r);}return ok;
}
bool gpuInstrument(std::span<const InstrumentPoint> path,const InstrumentSettings& settings,WaveMix wave,uint32_t seed,int /*offset*/,int count,std::vector<float>& output,std::span<const float> strings) {
    // A single stateful voice has no useful parallelism; Automatic keeps this on CPU.
    if(audioBackend()==AudioBackend::CPU||audioBackend()==AudioBackend::Automatic||path.empty()) return false;std::vector<float> result(count);
    bool ok=dispatch(count,6,nullptr,[&](Task& task) {
        std::vector<double> times,pitches;std::vector<float> strengths;for(auto p:path) {times.push_back(p.seconds);pitches.push_back(p.hz);strengths.push_back(p.strength);}
        std::vector<float> s{settings.attack,settings.release,settings.brightness,settings.decay,settings.punch,settings.click,settings.noise,settings.metal,settings.spread,settings.character,settings.vibrato,settings.detune,settings.drive};
        std::vector<double> state(13,0);state[0]=state[1]=seed?double(seed)/4294967296.0:0;state[12]=seed?double(seed):double(0x6d2b79f5u);
        auto t=task.input(times),p=task.input(pitches),v=task.input(strengths),params=task.input(s),tables=task.input(WaveOscillator::instance().exportTables()),st=task.input(state),out=strings.empty()?task.bytes(size_t(count)*sizeof(float)):task.input(strings);
        int kind=std::clamp(settings.preset,0,instrumentCount-1);bool sustained=instrumentInfo(kind).sustained;double held=std::max(.04,path.back().seconds-path.front().seconds);
        for(int first=0;first<count;first+=1024) {task.run("instrumentVoice",1,{mem(t),mem(p),mem(v),scalar(int(path.size())),mem(params),scalar(wave),mem(tables),mem(st),mem(out),scalar(count),scalar(first),scalar(1024),scalar(kind),scalar(int(sustained)),scalar(held),scalar(path.front().seconds)});task.finish();}
        task.output(out,std::span(result));
    });if(ok) output.swap(result);return ok;
}
}
