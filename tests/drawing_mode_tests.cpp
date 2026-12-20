#include "GridProjectIO.h"
#include "SynthesisCache.h"
#include "PitchViewport.h"
#include "CanvasRaster.h"
#include "SpectralImport.h"
#include "EditHistory.h"
#include <fstream>
#include <chrono>
#include <iostream>
#include <cstdlib>
#include <numbers>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok){std::cerr<<message<<'\n';std::exit(1);}}
double magnitude(const std::vector<float>& samples,double hz) {
    double real=0,imag=0;
    for(size_t i=6000;i+6000<samples.size();++i) {double p=2*std::numbers::pi*hz*i/Spectrogram::sampleRate;real+=samples[i]*std::cos(p);imag+=samples[i]*std::sin(p);}
    return std::hypot(real,imag);
}
int main() {
    // Existing sound, including harmonics and phase, must survive either switch.
    for(bool spectrum:{false,true}) for(WaveMix wave:{WaveMix{0,0,1},WaveMix{0,1,0},WaveMix{1,0,0}}) {
        Spectrogram painted;painted.setSpectralMode(spectrum);painted.lengthSamples=48000;
        float top=float(painted.rowCount()-1),height=float(painted.rowCount());
        float y=height*(1-float(painted.rowForHz(440))/top);
        painted.stamp(40,y,400,height,2,0,.3f,false,0,top,0,2,wave,12345);
        auto pcm=synthesize(painted);EditHistory history;
        history.begin(painted);painted.setSpectralMode(!spectrum);history.commit(painted);
        check(painted.sourcePcm && painted.reference && synthesize(painted)==pcm,"Mode conversion must preserve exact audio, including phase, harmonics and amplitude");
        check(!painted.reference->colors.empty(),"Converted paint must retain its canvas colors");
        auto retained=painted.sourcePcm;
        check(history.undo(painted) && synthesize(painted)==pcm && history.redo(painted) && synthesize(painted)==pcm,"Undo/Redo conversion must preserve exact sound");
        painted.setSpectralMode(spectrum);painted.setSpectralMode(!spectrum);
        check(synthesize(painted)==pcm && painted.sourcePcm==retained,"Repeated conversions must reuse the exact retained audio");
        auto before=painted;
        top=float(painted.rowCount()-1);height=float(painted.rowCount());
        y=height*(1-float(painted.rowForHz(880))/top);
        painted.stamp(140,y,400,height,2,0,.25f,false,0,top,0,2,wave,54321);
        auto added=synthesize(painted);
        Spectrogram newStroke;newStroke.setSpectralMode(painted.spectralMode);newStroke.lengthSamples=painted.lengthSamples;
        newStroke.stamp(140,y,400,height,2,0,.25f,false,0,top,0,2,wave,54321);
        auto newAudio=synthesize(newStroke);
        for(size_t i=0;i<added.size();++i) {
            float expected=std::clamp(pcm[i]+float(std::atanh(double(newAudio[i]))),-1.0f,1.0f);
            check(std::abs(added[i]-expected)<.000003f,"New strokes on converted paint must use the selected mode's renderer");
        }
        check(added!=pcm && painted.sourcePcm==retained,"New strokes must add sound without replacing the retained source");
        for(int i=0;i<16000;++i) check(added[i]==pcm[i],"New strokes must preserve the earlier retained audio exactly");
        painted.setSpectralMode(spectrum);
        check(synthesize(painted)==added,"A later conversion must retain edits in the previous mode exactly");
        auto erased=before;erased.stamp(0,0,400,float(erased.rowCount()),100000,0,1,true,0,float(erased.rowCount()-1),0,2);
        auto quiet=synthesize(erased);
        check(std::all_of(quiet.begin(),quiet.end(),[](float v) {return std::abs(v)<.0000001f;}),"Fully erasing converted paint must silence the retained source");
    }
    {
        Spectrogram legacy;legacy.phaseSeed=12345;legacy.lengthSamples=16000;
        for(int x=30;x<60;++x) legacy.energy[size_t(450)*legacy.width+x]=.3f;
        auto pcm=synthesize(legacy);EditHistory history;history.begin(legacy);legacy.setSpectralMode(true);history.commit(legacy);
        check(synthesize(legacy)==pcm && history.undo(legacy) && legacy.phaseSeed==12345 && synthesize(legacy)==pcm,
              "Undo conversion of older projects must restore legacy phase and exact sound");
    }
    {
        Spectrogram source;source.energy[450*source.width+40]=.4f;auto before=source;
        ImportControl cancelled;cancelled.cancelRequested=true;bool stopped=false;
        try {source.setSpectralMode(true,&cancelled);} catch(const ImportCancelled&) {stopped=true;}
        check(stopped && source==before,"Cancelled conversion must leave the source unchanged");
        ImportControl completed;source.setSpectralMode(true,&completed);
        check(completed.phase==ImportPhase::Complete && completed.progress==1,"Completed conversion must report its finished state");
    }
    auto fixture=std::filesystem::path(__FILE__).parent_path().parent_path()/"test_samples"/"phase_weird.ssk";
    if(std::filesystem::exists(fixture)) {
        auto loaded=loadGridProject(fixture);check(loaded.image.has_value(),"Could not load phase_weird regression sample");
        const auto original=*loaded.image;auto converted=original;
        auto originalAudio=synthesize(original);
        converted.setSpectralMode(!original.spectralMode);
        check(synthesize(converted)==originalAudio,"phase_weird must retain its exact waveform when switching modes");
        converted.setSpectralMode(original.spectralMode);
        check(synthesize(converted)==originalAudio,"phase_weird must retain its exact waveform after a round trip");
        size_t aligned=0,changed=0;
        for(int row=0;row<original.rowCount();++row) for(int x=0;x<original.width;++x) if(original.paintedAt(x,row)>0 && original.seedAt(x,row)==0) {
            ++aligned;if(converted.seedAt(x,row)!=0) ++changed;
        }
        check(aligned>0 && changed==0,"phase_weird round-trip must not randomize originally aligned cells");
        std::cout<<"phase_weird: exact waveform retained across both switches; "<<aligned<<" aligned cells checked.\n";
    }
    PitchViewport view;view.zoom=3;view.bottom=PitchViewport::initialBottom;
    double low=view.frequencyAt(1),high=view.frequencyAt(0);view.setLinear(true);
    check(view.linear && std::abs(view.frequencyAt(1)-low)<.01 && std::abs(view.frequencyAt(0)-high)<.01,"Mode switch must preserve visible Hz bounds when possible");
    double a=view.frequencyAt(.25f),b=view.frequencyAt(.5f),c=view.frequencyAt(.75f);
    check(std::abs((a-b)-(b-c))<.01,"Spectrum vertical positions must have equal Hz spacing");
    for(float y:{0.0f,.25f,.5f,.75f,1.0f}) check(std::abs(view.normalizedY(view.rowAt(y))-y)<.00001f,"Linear scale must round-trip through canonical pitch coordinates");
    auto hz=view.frequencyAt(.3f);view.setZoom(40,.3f);check(std::abs(view.frequencyAt(.3f)-hz)<.01,"Spectrum zoom must anchor frequency");
    view.reset();check(view.frequencyAt(1)==1 && view.frequencyAt(0)==Spectrogram::maxFrequency,"Both scales must reach 1 Hz and Nyquist");
    Spectrogram image;image.setSpectralMode(true);image.phaseSeed=123;image.lengthSamples=48000;
    check(image.rowCount()==4097 && image.energy.size()==size_t(image.width)*4097,"Spectrum layers need native FFT-bin storage");
    constexpr int bin=37;
    for(int x=0;x<image.width;++x) image.energy[size_t(bin)*image.width+x]=.25f;
    auto tone=synthesize(image);double hzTone=image.rowFrequency(bin);
    check(magnitude(tone,hzTone)>magnitude(tone,hzTone+30)*50,"Spectrum paint must synthesize the painted bin frequency");
    check(magnitude(tone,hzTone*3)<magnitude(tone,hzTone)*.005,"Spectrum paint must not add the waveform picker's harmonics");
    check(synthesize(image)==tone,"Spectrum phases must stay stable between renders");
    auto analyzed=analyzeMagnitude(tone);int center=analyzed.width/2,strongest=0;
    for(int r=0;r<analyzed.rowCount();++r) if(analyzed.at(center,r)>analyzed.at(center,strongest)) strongest=r;
    check(std::abs(Spectrogram::frequency(strongest)-hzTone)<Spectrogram::spectrumBinHz,"Rendered spectrogram must place a flat painted tone at its drawn frequency");
    Spectrogram band;band.setSpectralMode(true);band.phaseSeed=123;band.lengthSamples=48000;
    for(int r=4;r<=10;++r) for(int x=0;x<band.width;++x) band.energy[size_t(r)*band.width+x]=.2f;
    auto bandAudio=synthesize(band);auto bandView=analyzeMagnitude(bandAudio);
    double inside=0,outside=0;
    for(int r=0;r<bandView.rowCount();++r) for(int x=40;x<150;++x) {
        double power=double(bandView.at(x,r))*bandView.at(x,r);
        if(Spectrogram::frequency(r)<100) inside+=power;else outside+=power;
    }
    check(outside<inside*.001,"A flat bass band must stay near the painted frequency band without sweeping upper harmonics");
    SynthesisCache cache;
    auto verifyAudio=[&] {auto actual=cache.render(image),expected=synthesize(image);check(actual.size()==expected.size(),"Spectrum cache length differs");for(size_t i=0;i<actual.size();++i) check(std::abs(actual[i]-expected[i])<.000005f,"Spectrum cache must include overlap-add tails after an edit");};
    verifyAudio();
    Brush brush;brush.wave={0,1,0};brush.radius=12;brush.softness=.65f;BrushPreview preview;
    preview.update(image,170,150,600,300,brush,.7f,10,70,0,1);
    auto before=image;image.stamp(170,150,600,300,12,.65f,.7f,false,10,70,0,1,brush.wave);
    check(image.timbre.empty(),"Spectrum brush must ignore waveform shape colors");
    for(int row=10;row<=70;++row) for(int x=0;x<200;++x) check(preview.sample(float(x),row)==image.sample(float(x),row),"Spectrum preview and rasterization must agree");
    verifyAudio();image.stamp(170,150,600,300,8,0,1,true,10,70,0,1);verifyAudio();
    image.truncateAfter(36000);verifyAudio();image.truncateBefore(6000);verifyAudio();
    auto notes=image;notes.setSpectralMode(false);check(!notes.spectralMode && notes.energy.size()==size_t(notes.width)*Spectrogram::rows,"Converting back must restore musical-grid dimensions");
    image.layers.push_back(notes);image.selectedLayer=0;verifyAudio();
    CanvasRaster raster;view.reset();view.setLinear(true);view.zoom=32;view.bottom=0;
    auto color=[](float e,WaveMix,float) {return uint32_t(std::clamp(e,0.0f,1.0f)*255);};
    raster.update(image,nullptr,0,1,view.bottom,view.top(),1,false,color,true,300);
    check(raster.rowCount==300,"Spectrum texture must use the visible pixel range rather than cropped musical rows");
    for(int y=0;y<300;++y) {
        double hz=view.frequencyAt(float(y)/299),lo=view.frequencyAt(float(std::min(y+1,299))/299),hi=view.frequencyAt(float(std::max(y-1,0))/299);
        std::vector<CanvasPitch> pitches;
        for(int i=0;i<image.layerCount();++i) pitches.emplace_back(image.layer(i),(hz+lo)*.5,hz,(hz+hi)*.5);
        for(int x=0;x<Spectrogram::columns;++x) {CanvasColumn column(0,1,x);auto sample=sampleMappedDocument(image,nullptr,pitches,column);check(raster.pixels[size_t(y)*Spectrogram::columns+x]==color(sample.energy,sample.density,sample.baseline),"Mixed-mode canvas must align physical frequencies");}
    }
    auto folder=std::filesystem::temp_directory_path()/("sketchbook-modes-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(folder);auto path=folder/"modes.ssk";std::string error;
    check(saveGridProject(path,image,error),"Saving mixed drawing modes failed");auto loaded=loadGridProject(path);
    check(loaded.image && *loaded.image==image && synthesize(*loaded.image)==synthesize(image),"Project must preserve modes, bin grids, phases, and mix");
    auto source=std::vector<float>(8000,.01f);auto imported=analyzeAudio(source);imported.setSpectralMode(true);
    check(synthesize(imported)==source,"Changing an imported layer's mode must retain original PCM exactly");
    check(saveGridProject(path,imported,error),"Saving converted imported spectrum failed");loaded=loadGridProject(path);
    check(loaded.image && loaded.image->rowCount()==4097 && synthesize(*loaded.image)==source,"Imported spectrum references must preserve native dimensions and source samples");
    Spectrogram legacy;check(saveGridProject(path,legacy,error),"Legacy fixture save failed");
    std::ifstream in(path,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(in)),{});in.close();bytes[8]=4;bytes.erase(68,4);
    {std::ofstream out(path,std::ios::binary);out.write(bytes.data(),bytes.size());}
    loaded=loadGridProject(path);check(loaded.image && !loaded.image->spectralMode && *loaded.image==legacy,"Version 4 projects must remain Notes mode");
    std::filesystem::remove(path);std::filesystem::remove(folder);
    std::cout<<"Drawing-mode checks passed: scales, frequency anchoring, direct FFT energy, no extra harmonics, stable phases, overlap cache, preview, mixed-mode layers, persistence, and legacy compatibility.\n";
}
