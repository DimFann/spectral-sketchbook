#include "Spectrogram.h"
#include "AudioCompute.h"
#include "SynthesisCache.h"
#include "StrokeWorker.h"
#include "ProjectIO.h"
#include "WaveOscillator.h"
#include "DenseNotesProbe.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <thread>
using namespace drawdaw;
using Clock=std::chrono::steady_clock;
namespace {
double elapsed(Clock::time_point start) {return std::chrono::duration<double,std::milli>(Clock::now()-start).count();}
float sampleError(const std::vector<float>& a,const std::vector<float>& b) {
    if(a.size()!=b.size()) {std::cerr<<"Probe length differs\n";std::exit(2);}
    float error=0;
    for(size_t i=0;i<a.size();++i) {
        if(!std::isfinite(a[i]) || !std::isfinite(b[i])) {std::cerr<<"Nonfinite probe output\n";std::exit(2);}
        error=std::max(error,std::abs(a[i]-b[i]));
    }
    return error;
}
struct Geometry {
    float bottom,top,row,radius,y;
    explicit Geometry(const Spectrogram& image) {
        bottom=float(image.rowForHz(500));top=float(image.rowForHz(3000));
        row=float(image.rowForHz(image.spectralMode?1500:std::sqrt(2000000.0)));
        radius=float(image.rowForHz(2000)-image.rowForHz(1000))*.5f/(top-bottom)*600;
        y=(top-row)/(top-bottom)*600;
    }
    float x(int i) const {return radius+(1000-2*radius)*i/239;}
};
struct Measurements {
    std::string name;std::vector<double> values;
    void add(double ms) {values.push_back(ms);}
    void print() {
        std::sort(values.begin(),values.end());double median=values[values.size()/2];
        std::cout<<name<<','<<median<<','<<values.front()<<','<<values.back()<<'\n'<<std::flush;
    }
};
void paint(Spectrogram& image,WaveMix wave,uint32_t seed=0,int first=0,int last=240) {
    Geometry g(image);
    for(int i=first;i<last;++i) image.stamp(g.x(i),g.y,1000,600,g.radius,1.18f,.8f,false,g.bottom,g.top,0,5,wave,seed);
}
Spectrogram blank(bool linear) {
    Spectrogram s;s.setSpectralMode(linear);s.lengthSamples=5*Spectrogram::sampleRate;
    s.resizeWidth(int(std::ceil(5*Spectrogram::columnsPerSecond))+1);return s;
}
void scenario(const std::string& name,bool linear,WaveMix wave,int repetitions,bool extras,uint32_t seed=0) {
    Measurements raster{name+"/raster"},cold{name+"/cold_audio"},dense{name+"/dense_probe_audio"},constantPan{name+"/uniform_pan_probe_audio"},unchanged{name+"/unchanged_audio"},small{name+"/small_edit_audio"},erase{name+"/large_erase_audio"},worker{name+"/stroke_worker"};
    Spectrogram final;
    for(int run=0;run<repetitions;++run) {
        auto image=blank(linear);auto start=Clock::now();paint(image,wave,seed);raster.add(elapsed(start));
        SynthesisCache left(-1),right(1);
        auto render=[&] {auto l=left.render(image);if(image.hasStereo()) {auto r=right.render(image);if(r.size()!=l.size()) std::abort();}return l;};
        start=Clock::now();auto pcm=render();cold.add(elapsed(start));
        if(!linear && image.phaseSeeds.empty()) {
            start=Clock::now();auto probe=denseNotesProbe(image,-1);
            std::vector<float> other;if(image.hasStereo()) other=denseNotesProbe(image,1);
            dense.add(elapsed(start));float error=sampleError(probe,pcm);
            if(image.hasStereo()) error=std::max(error,sampleError(other,right.render(image)));
            if(error>.000003f) {std::cerr<<"Dense probe differs: "<<name<<' '<<error<<'\n';std::exit(2);}
            if(run==0) std::cerr<<name<<" dense-probe max sample error="<<error<<'\n';
            if(image.hasStereo() && wave.r==0 && wave.g==0 && wave.triangleDensity<=0) {
                start=Clock::now();probe=denseNotesProbe(image,-1,true);other=denseNotesProbe(image,1,true);constantPan.add(elapsed(start));
                error=std::max(sampleError(probe,pcm),sampleError(other,right.render(image)));
                if(error>.000003f) {std::cerr<<"Uniform pan probe differs: "<<error<<'\n';std::exit(2);}
                if(run==0) std::cerr<<name<<" uniform-pan-probe max sample error="<<error<<'\n';
            }
        }
        start=Clock::now();pcm=render();unchanged.add(elapsed(start));
        Geometry g(image);
        image.stamp(500,g.y,1000,600,8,.65f,1,false,g.bottom,g.top,0,5,wave,seed);
        start=Clock::now();pcm=render();small.add(elapsed(start));
        for(int i=0;i<240;++i) image.stamp(g.x(i),g.y,1000,600,g.radius,1.18f,1,true,g.bottom,g.top,0,5,wave,seed);
        start=Clock::now();pcm=render();erase.add(elapsed(start));
        final=std::move(image);
        if(extras) {
            StrokeWorker painter;auto initial=blank(linear);Geometry geometry(initial);Brush brush;
            brush.radius=geometry.radius;brush.softness=1.18f;brush.wave=wave;
            start=Clock::now();painter.begin(initial);
            for(int i=0;i<240;++i) painter.point({geometry.x(i),geometry.y,1000,600,.8f,geometry.bottom,geometry.top,0,5,brush,seed});
            painter.end();
            while(painter.busy()) {for(auto& result:painter.poll()) if(result.complete) final=*result.image;std::this_thread::sleep_for(std::chrono::milliseconds(1));}
            worker.add(elapsed(start));
        }
    }
    raster.print();cold.print();if(!dense.values.empty()) dense.print();if(!constantPan.values.empty()) constantPan.print();unchanged.print();small.print();erase.print();if(extras) worker.print();
    if(!extras) return;
    // Measure warm live updates, then a layer whose existing sound was retained
    // by a mode switch. These use the same geometry and synthesis entry points.
    auto image=blank(linear);auto strokeBefore=image;SynthesisCache left(-1),right(1);left.render(image);if(image.hasStereo()) right.render(image);
    double total=0,worst=0;
    for(int i=0;i<12;++i) {
        paint(image,wave,seed,i*20,(i+1)*20);
        auto start=Clock::now();left.render(image);if(image.hasStereo()) right.render(image);double time=elapsed(start);
        total+=time;worst=std::max(worst,time);
    }
    std::cout<<name<<"/live_12_updates_total,"<<total<<",0,0\n"<<name<<"/live_update_worst,"<<worst<<",0,0\n";
#ifdef STROKE_BENCH_DOCUMENT
    compactStroke(image,strokeBefore);
#endif
    auto start=Clock::now();image.setSpectralMode(!linear);image.setSpectralMode(linear);
    std::cout<<name<<"/mode_roundtrip,"<<elapsed(start)<<",0,0\n";
    SynthesisCache converted(-1);start=Clock::now();converted.render(image);
    std::cout<<name<<"/retained_cold_channel,"<<elapsed(start)<<",0,0\n";
    Geometry g(image);image.stamp(500,g.y,1000,600,8,0,1,false,g.bottom,g.top,0,5,wave,seed);
    start=Clock::now();converted.render(image);
    std::cout<<name<<"/retained_small_edit_channel,"<<elapsed(start)<<",0,0\n";
    auto path=std::filesystem::temp_directory_path()/("stroke-timing-"+std::to_string(Clock::now().time_since_epoch().count())+".ssk");
    std::string error;start=Clock::now();bool saved=saveProject(path,final,error);
    if(!saved) {std::cerr<<error<<'\n';std::exit(1);}
    std::cout<<name<<"/save,"<<elapsed(start)<<",0,0\n";
    start=Clock::now();auto loaded=loadProject(path);double loadTime=elapsed(start);
    if(!loaded.image) {std::cerr<<loaded.error<<'\n';std::exit(1);}
    std::cout<<name<<"/load_reconstruction,"<<loadTime<<",0,0\n";
    SynthesisCache opened(-1);start=Clock::now();opened.render(*loaded.image);
    std::cout<<name<<"/opened_cold_channel,"<<elapsed(start)<<",0,0\n";
    start=Clock::now();saved=saveProject(path,image,error);
    if(!saved) {std::cerr<<error<<'\n';std::exit(1);}
    std::cout<<name<<"/retained_save,"<<elapsed(start)<<",0,0\n";
    std::cerr<<name<<" retained project bytes="<<std::filesystem::file_size(path)<<'\n';
    start=Clock::now();loaded=loadProject(path);loadTime=elapsed(start);
    if(!loaded.image) {std::cerr<<loaded.error<<'\n';std::exit(1);}
    std::cout<<name<<"/retained_load_reconstruction,"<<loadTime<<",0,0\n";
    SynthesisCache openedRetained(-1);start=Clock::now();openedRetained.render(*loaded.image);
    std::cout<<name<<"/opened_retained_cold_channel,"<<elapsed(start)<<",0,0\n";
    std::filesystem::remove(path);
    std::cout<<std::flush;
}
}
int main(int argc,char** argv) {
    if(argc>3) {
        auto name=std::string(argv[3]);AudioBackend backend=name=="cuda"?AudioBackend::CUDA:name=="opencl"?AudioBackend::OpenCL:name=="hip"?AudioBackend::HIP:name=="auto"?AudioBackend::Automatic:AudioBackend::CPU;
        setAudioBackend(backend);if(!waitForAudioBackend(60000)) return 3;
        auto status=audioBackendStatus();std::cerr<<"Backend: "<<audioBackendName(status.resolved)<<'\n';
        if(backend!=AudioBackend::CPU&&status.resolved==AudioBackend::CPU) return 3;
    }
    int repetitions=argc>1?std::max(1,std::atoi(argv[1])):3;
    bool focus=argc>2 && std::string(argv[2])=="focus";
    bool probe=argc>2 && std::string(argv[2])=="probe";
    if(argc>2 && std::string(argv[2])=="linear") {
        std::cout<<std::fixed<<std::setprecision(3)<<"case,median_ms,min_ms,max_ms\n";
        scenario("spectrum_center",true,{0,0,1,0,0,0},repetitions,true);
        scenario("spectrum_pan",true,{0,0,1,.612162948f,.387837052f,0},repetitions,true);
        return 0;
    }
    // Exclude one-time harmonic-table construction from steady-state timings.
    auto start=Clock::now();WaveOscillator::instance();
    std::cout<<std::fixed<<std::setprecision(3)<<"case,median_ms,min_ms,max_ms\noscillator_startup,"<<elapsed(start)<<",0,0\n";
    scenario("notes_sine_center",false,{0,0,1,0,0,0},repetitions,!probe);
    scenario("notes_sine_pan",false,{0,0,1,.612162948f,.387837052f,0},repetitions,!probe);
    if(focus || probe) return 0;
    scenario("notes_saw_center",false,{1,0,0,0,0,0},repetitions,false);
    scenario("notes_square_center",false,{0,1,0,0,0,0},repetitions,false);
    scenario("notes_triangle_center",false,{0,0,0,0,0,1},repetitions,false);
    scenario("notes_blend_center",false,{.25f,.25f,.25f,0,0,.25f},repetitions,false);
    scenario("notes_saw_pan",false,{1,0,0,.612162948f,.387837052f,0},repetitions,false);
    scenario("notes_square_pan",false,{0,1,0,.612162948f,.387837052f,0},repetitions,false);
    scenario("notes_triangle_pan",false,{0,0,0,.612162948f,.387837052f,1},repetitions,false);
    scenario("notes_blend_pan",false,{.25f,.25f,.25f,.612162948f,.387837052f,.25f},repetitions,false);
    scenario("notes_sine_random_phase",false,{0,0,1,.612162948f,.387837052f,0},repetitions,false,12345);
    scenario("spectrum_center",true,{0,0,1,0,0,0},repetitions,true);
    scenario("spectrum_pan",true,{0,0,1,.612162948f,.387837052f,0},repetitions,true);
}
