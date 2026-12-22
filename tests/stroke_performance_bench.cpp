#include "StrokeScore.h"
#include <fstream>
#include "Spectrogram.h"
#include "AudioCompute.h"
#include "SynthesisCache.h"
#include "StrokeWorker.h"
#include "ProjectIO.h"
#include "Preferences.h"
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
// A listening fixture made exclusively from gestures. Open and verify the
// project before reporting its size, including both channels and every seed.
int pianoComparison(const std::filesystem::path& file) {
    if(std::filesystem::exists(file)) {std::cerr<<"Choose a new project filename.\n";return 4;}
    Spectrogram song;song.setDrawingMode(2);
    struct Note {double time,hz,end;float velocity;};
    constexpr Note phrase[]={{0,110,1.92,.65f},{.25,220,1.86,.6f},{.5,329.628,1.8,.58f},
                             {.75,493.883,1.12,.74f},{1.13,523.251,1.68,.82f},{1.68,659.255,2.56,.63f}};
    int index=0;
    for(auto name:{"Classic Piano","Concert Grand","Studio Grand"}) {
        auto& presets=factoryInstruments();
        auto patch=std::find_if(presets.begin(),presets.end(),[&](auto& item){return item.family=="Keys" && item.name==name;});
        if(patch==presets.end()) return 4;
        double start=3.*index++;
        for(auto note:phrase) {
            InstrumentPoint line[]={{start+note.time,note.hz,note.velocity},{start+note.end,note.hz,note.velocity}};
            if(!paintInstrument(song,line,patch->settings,patch->wave,12345)) return 4;
        }
    }
    std::string error;
    if(!saveProject(file,song,error)) {std::cerr<<error;return 4;}
    auto opened=loadProject(file);
    if(!opened.image) {std::cerr<<opened.error;return 4;}
    for(int channel:{-1,1}) if(synthesize(*opened.image,nullptr,channel)!=synthesize(song,nullptr,channel)) return 4;
    std::cout<<"Verified 18 strokes, "<<std::filesystem::file_size(file)<<" bytes\n";
    return 0;
}
// Audition the same voicing from the old and new models, including the
// released sound. The WAV is a listening export, never a project dependency.
int pianoTexture(const std::filesystem::path& stem,const char* score=nullptr,const char* preset=nullptr,double clipSeconds=0,
                 std::string_view perspective={},const InstrumentPatch* custom=nullptr) {
    auto project=stem;project+=".ssk";
    auto wav=stem;wav+=".wav";
    if(std::filesystem::exists(project) || std::filesystem::exists(wav)) return 4;
    Spectrogram song;song.setDrawingMode(2);
    size_t strokes=21;
    if(score) {
        std::ifstream in(score);
        if(!in) throw std::runtime_error("Cannot open stroke list.");
        auto notes=parseScore(std::string(std::istreambuf_iterator<char>(in),{}));
        auto patch=custom;
        if(!patch) {
            for(auto& factory:factoryInstruments()) if(factory.name==preset) {patch=&factory;break;}
            if(!patch) throw std::runtime_error("Unknown factory preset.");
        }
        song.layerName=patch->name;
        if(perspective.empty()) paintScore(song,notes,patch->settings,patch->wave,false);
        else {
            // Listening experiments only. Use existing editable stroke controls so the
            // projects reopen with the unmodified instrument engine.
            const bool angled=perspective=="angled";
            bool place=perspective=="placement" || perspective=="both";
            bool depth=perspective=="depth" || perspective=="both";
            if(patch->name!="Studio Grand" || (!place && !depth && !angled))
                throw std::runtime_error("Studio Grand perspective must be placement, depth, both or angled.");
            for(auto& note:notes) {
                auto s=patch->settings;
                auto wave=patch->wave;
                float position=std::clamp(float(std::log2(note.hz/160.)/2.5),0.f,1.f);
                float nearKey=position*position*(3-2*position);
                if(place) {
                    float pan=.18f*nearKey;
                    wave.left=.5f*(1-pan);
                    wave.right=.5f*(1+pan);
                    s.spread=.005f+.029f*nearKey;
                }
                if(depth) {
                    s.character=.47f+.29f*nearKey;
                    s.metal=.79f-.34f*nearKey;
                    s.noise=.035f+.045f*nearKey;
                    s.attack=.007f-.005f*nearKey;
                }
                if(angled) s.micSide=1;
                InstrumentPoint path[]={{note.start,note.hz,note.strength},{note.end,note.hz,note.strength}};
                if(!paintInstrument(song,path,s,wave,0)) throw std::runtime_error("Could not render stroke.");
            }
        }
        strokes=notes.size();
        if(clipSeconds>0 && clipSeconds<song.seconds()) song.truncateAfter(int(std::round(clipSeconds*Spectrogram::sampleRate)));
    } else {
        struct Note {double time,hz,end;float velocity;};
        constexpr Note phrase[]={{0,146.83,3.45,.44f},{.09,174.61,3.53,.6f},{.36,220,3.55,.57f},
            {.56,440,3.18,.48f},{1.45,587.33,2.88,.36f},{1.74,880,3.03,.34f},{2.02,1760,3.65,.28f}};
        int index=0;
        for(auto name:{"Dry Grand","Concert Grand","Studio Grand"}) {
            auto& presets=factoryInstruments();
            auto patch=std::find_if(presets.begin(),presets.end(),[&](auto& item){return item.family=="Keys" && item.name==name;});
            if(patch==presets.end()) return 4;
            double start=5.*index++;
            for(auto note:phrase) {
                InstrumentPoint line[]={{start+note.time,note.hz,note.velocity},{start+note.end,note.hz,note.velocity}};
                if(!paintInstrument(song,line,patch->settings,patch->wave,0)) return 4;
            }
        }
    }
    std::string error;
    if(!saveProject(project,song,error)) {std::cerr<<error;return 4;}
    auto opened=loadProject(project);
    if(!opened.image) return 4;
    auto left=synthesize(*opened.image,nullptr,-1),right=synthesize(*opened.image,nullptr,1);
    if(left!=synthesize(song,nullptr,-1) || right!=synthesize(song,nullptr,1)) return 4;
    constexpr int rate=Spectrogram::sampleRate;int frames=score?song.lengthSamples:rate*15;
    left.resize(frames);right.resize(frames);
    std::ofstream out(wav,std::ios::binary);
    auto u16=[&](uint16_t v){char b[]={char(v),char(v>>8)};out.write(b,2);};
    auto u32=[&](uint32_t v){u16(uint16_t(v));u16(uint16_t(v>>16));};
    out.write("RIFF",4);u32(36+frames*4);out.write("WAVEfmt ",8);u32(16);u16(1);u16(2);
    u32(rate);u32(rate*4);u16(4);u16(16);out.write("data",4);u32(frames*4);
    for(int i=0;i<frames;++i) for(float v:{left[i],right[i]}) u16(uint16_t(int16_t(std::clamp(v,-1.f,1.f)*32767)));
    std::cout<<"Verified "<<strokes<<" strokes, "<<std::filesystem::file_size(project)<<" bytes\n";
    return out.good()?0:4;
}
InstrumentPatch adjustedPatch(std::string_view name,int argc,char** argv,int first) {
    auto& all=factoryInstruments();
    auto patch=std::find_if(all.begin(),all.end(),[&](auto& p){return p.name==name;});
    if(patch==all.end()) throw std::runtime_error("Unknown preset.");
    auto result=*patch;
    auto& settings=result.settings;
    for(int i=first;i<argc;i+=2) {
        bool found=false;
        float value=std::stof(argv[i+1]);
        for(auto controls:{instrumentControls(settings.preset),recordingControls()})
            for(auto& c:controls) if(std::string_view(argv[i])==c.label) {
                if(!(value>=c.minimum && value<=c.maximum)) throw std::runtime_error("Control out of range.");
                settings.*c.value=value;
                found=true;
            }
        if(!found) throw std::runtime_error("Unknown control.");
    }
    return result;
}
// Evaluate settings without rebuilding the editor's retained stroke caches.
// The winning preset must still pass --score and its save/reopen check.
int previewScore(int argc,char** argv) {
    std::ifstream in(argv[2]);
    if(!in) throw std::runtime_error("Cannot open stroke list.");
    auto notes=parseScore(std::string(std::istreambuf_iterator<char>(in),{}));
    auto patch=adjustedPatch(argv[3],argc,argv,6);
    auto settings=patch.settings;
    double seconds=std::stod(argv[5]);
    if(!(seconds>0 && seconds<=120)) throw std::runtime_error("Invalid duration.");
    int length=int(std::round(seconds*Spectrogram::sampleRate));
    std::vector<float> mix(2*length);
    for(auto& n:notes) {
        InstrumentPoint path[]={{n.start,n.hz,n.strength},{n.end,n.hz,n.strength}};
        auto s=settings;
        auto wave=patch.wave;
        resolveMicrophone(s,wave,n.hz);
        auto voice=renderInstrumentVoice(path,s,wave);
        for(int i=0;i<int(voice.samples.size()) && voice.offset+i<length;++i) {
            float side=voice.side.empty()?0:voice.side[i];
            auto out=mix.data()+2*(voice.offset+i);
            out[0]=std::clamp(out[0]+(voice.samples[i]+side)*wave.channelGain(-1),-1.f,1.f);
            out[1]=std::clamp(out[1]+(voice.samples[i]-side)*wave.channelGain(1),-1.f,1.f);
        }
    }
    if(std::filesystem::exists(argv[4])) throw std::runtime_error("Preview already exists.");
    std::ofstream out(argv[4],std::ios::binary);
    out.write(reinterpret_cast<const char*>(mix.data()),mix.size()*sizeof(float));
    return out?0:4;
}
int main(int argc,char** argv) {
    // Exercise the same serializer and loader as Save as in the instrument panel.
    // The fitter supplies a new, temporary preferences path.
    if(argc>=2 && std::string_view(argv[1])=="--write-preset") {
        try {
            if(argc<5 || argc%2==0 || std::filesystem::exists(argv[4])) return 4;
            auto patch=adjustedPatch(argv[2],argc,argv,5);
            patch.name=argv[3];
            if(patch.name.empty() || patch.name.size()>63 || patch.name.find_first_of("\r\n")!=std::string::npos)
                throw std::runtime_error("Invalid preset name.");
            Preferences prefs;
            prefs.customInstruments.push_back(patch);
            std::string error;
            if(!prefs.save(argv[4],error)) throw std::runtime_error(error);
            auto loaded=Preferences::load(argv[4]);
            if(loaded.customInstruments.size()!=1) throw std::runtime_error("Preset did not reload.");
            auto& copy=loaded.customInstruments.front();
            if(copy.family!=patch.family || copy.name!=patch.name || copy.settings.preset!=patch.settings.preset)
                throw std::runtime_error("Preset identity changed.");
            for(auto controls:{instrumentControls(patch.settings.preset),recordingControls()})
                for(auto& c:controls) if(copy.settings.*c.value!=patch.settings.*c.value)
                    throw std::runtime_error("Preset control changed.");
            return 0;
        } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 4;}
    }
    if(argc>=2 && std::string_view(argv[1])=="--preset-score") {
        try {
            if(argc!=6) return 4;
            auto prefs=Preferences::load(argv[3]);
            if(prefs.customInstruments.size()!=1) throw std::runtime_error("Expected one custom preset.");
            return pianoTexture(argv[4],argv[2],nullptr,std::stod(argv[5]),{},&prefs.customInstruments.front());
        } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 4;}
    }
    if(argc>=6 && argc%2==0 && std::string_view(argv[1])=="--preview-score") {
        try {return previewScore(argc,argv);}
        catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 4;}
    }
    if(argc>=5 && argc<=7 && std::string(argv[1])=="--score") {
        try {return pianoTexture(argv[4],argv[2],argv[3],argc>=6?std::stod(argv[5]):0,argc==7?argv[6]:"");}
        catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 4;}
    }
    if(argc==3 && std::string(argv[1])=="--piano-texture") return pianoTexture(argv[2]);
    if(argc==3 && std::string(argv[1])=="--piano-comparison") return pianoComparison(argv[2]);
    if(argc>3) {
        auto name=std::string(argv[3]);AudioBackend backend=name=="cuda"?AudioBackend::CUDA:name=="opencl"?AudioBackend::OpenCL:name=="hip"?AudioBackend::HIP:name=="auto"?AudioBackend::Automatic:AudioBackend::CPU;
        setAudioBackend(backend);if(!waitForAudioBackend(60000)) return 3;
        auto status=audioBackendStatus();std::cerr<<"Backend: "<<audioBackendName(status.resolved)<<'\n';
        if(backend!=AudioBackend::CPU&&status.resolved==AudioBackend::CPU) return 3;
    }
    int repetitions=argc>1?std::max(1,std::atoi(argv[1])):3;
    if(argc>2 && std::string(argv[2])=="piano") {
        std::cout<<"case,median_ms,min_ms,max_ms\n";
        for(auto kind:{InstrumentKind::UnisonGrand,InstrumentKind::Grand}) {
            auto settings=InstrumentSettings::defaults(int(kind));
            auto wave=instrumentDefaultWave(int(kind),.22f);
            struct Gesture {const char* label;double hz,endHz,seconds;};
            for(auto g:{Gesture{"_bass",49,49,1},Gesture{"_level",220,220,1},Gesture{"_glide",220,330,1},Gesture{"_treble",1760,1760,.11}}) {
                InstrumentPoint path[]={{0,g.hz,.8f},{g.seconds,g.endHz,.8f}};
                std::string name=kind==InstrumentKind::Grand?"grand":"unison";
                name+=g.label;
                Measurements voice{name+"/voice"},paint{name+"/paint_stereo"};
                for(int i=-1;i<repetitions;++i) {
                    auto start=Clock::now();
                    auto audio=renderInstrumentVoice(path,settings,wave,123);
                    if(audio.samples.empty()) return 4;
                    if(i>=0) voice.add(elapsed(start));
                    Spectrogram layer;layer.setDrawingMode(2);
                    start=Clock::now();
                    if(!paintInstrument(layer,path,settings,wave,123)) return 4;
                    auto left=synthesize(layer,nullptr,-1),right=synthesize(layer,nullptr,1);
                    if(left==right) return 4;
                    if(i>=0) paint.add(elapsed(start));
                }
                voice.print();paint.print();
            }
        }
        return 0;
    }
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
