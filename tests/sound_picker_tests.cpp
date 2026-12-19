#include "SoundPalette.h"
#include "Spectrogram.h"
#include "SynthesisCache.h"
#include "BrushPreview.h"
#include "EditHistory.h"
#include "ProjectIO.h"
#include "CanvasWorker.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
float luminance(WaveMix c) {
    auto linear=[](float v) {return v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);};
    return .2126f*linear(c.r)+.7152f*linear(c.g)+.0722f*linear(c.b);
}
double power(const std::vector<float>& audio) {double sum=0;for(float v:audio) sum+=v*v;return sum;}
template<class Predicate> void until(Predicate predicate) {
    auto end=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(!predicate() && std::chrono::steady_clock::now()<end) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(predicate(),"Canvas worker did not publish its palette change");
}
int main() {
    for(int mode=0;mode<4;++mode) for(int x=0;x<=256;++x) {
        float previous=1;
        for(int band=0;band<4;++band) {
            auto wave=pickerWave(band,float(x)/256);auto color=soundColor(wave,ColorVision(mode));
            check(waveformBand(wave)==band && std::abs(wave.pan()-(float(x)/128-1))<.00001f,"Picker must retain pure waveforms across every pan position");
            auto weights=wave.weights();std::array w={weights.sine,weights.triangle,weights.square,weights.saw};
            check(w[band]==1,"A picker band must select a pure standard waveform");
            check(std::isfinite(color.r) && std::isfinite(color.g) && std::isfinite(color.b) && std::min({color.r,color.g,color.b})>=0 && std::max({color.r,color.g,color.b})<.98f,"Palette must stay in gamut and avoid white");
            float l=luminance(color);
            check(l>.1f && previous-l>.12f,"Waveform lightness tiers must remain separate across every palette and pan");previous=l;
            if(mode && x==128) check(std::abs(color.r-color.g)<.00001f && std::abs(color.g-color.b)<.00001f,"Adapted palettes reserve neutral gray for centered sound");
        }
    }
    for(bool spectrum:{false,true}) for(int band=0;band<4;++band) {
        Spectrogram image;image.setSpectralMode(spectrum);image.lengthSamples=12000;
        float top=float(image.rowCount()-1),height=float(image.rowCount());
        float y=height*(1-float(image.rowForHz(440))/top);
        auto paint=[&](Spectrogram& target,float x,WaveMix wave,bool erase=false) {return target.stamp(x,y,400,height,12,0,.7f,erase,0,top,0,.25f,wave,12345);};
        paint(image,70,pickerWave(band,0));auto before=image;
        check(!paint(image,70,pickerWave(band,0)) && image==before,"Repeating a panned stamp must be idempotent");
        auto left=synthesize(image,nullptr,-1),right=synthesize(image,nullptr,1);
        check(power(left)>0 && power(right)==0,"Hard-left paint must be silent in the right channel in either synthesis mode");
        SynthesisCache lcache(-1),rcache(1);
        check(lcache.render(image)==left && rcache.render(image)==right,"Stereo caches must match complete rendering");
        EditHistory history;history.begin(image);paint(image,160,pickerWave(band,1));history.commit(image);
        check(history.undo(image) && image==before && history.redo(image),"Undo and redo must retain pan");
        left=synthesize(image,nullptr,-1);right=synthesize(image,nullptr,1);
        check(power(right)>0 && lcache.render(image)==left && rcache.render(image)==right,"Local stereo edits must invalidate both channel caches");
        Brush brush;brush.radius=12;brush.softness=0;brush.wave=pickerWave(band,.75f);
        BrushPreview preview;preview.update(image,250,y,400,height,brush,.7f,0,top,0,.25f);
        auto actual=image;paint(actual,250,brush.wave);
        int row=int(std::round(image.rowForHz(440)));
        check(preview.sampleColor(250.0f/400*.25f*Spectrogram::columnsPerSecond,row)==actual.sampleColor(250.0f/400*.25f*Spectrogram::columnsPerSecond,row),"Brush prediction must retain the same pan as committed paint");
        auto expectedLeft=left,expectedRight=right;
        image.setSpectralMode(!spectrum);
        check(synthesize(image,nullptr,-1)==expectedLeft && synthesize(image,nullptr,1)==expectedRight,"Mode conversion must preserve both stereo channels exactly");
        image.setSpectralMode(spectrum);
        check(synthesize(image,nullptr,-1)==expectedLeft && synthesize(image,nullptr,1)==expectedRight,"Repeated mode conversion must preserve stereo");
        auto path=std::filesystem::temp_directory_path()/("sketchbook-stereo-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".ssk");
        std::string error;check(saveProject(path,image,error),"Stereo project save failed");auto loaded=loadProject(path);
        check(loaded.image && *loaded.image==image && synthesize(*loaded.image,nullptr,-1)==expectedLeft && synthesize(*loaded.image,nullptr,1)==expectedRight,"Projects must preserve stereo audio and retained pan metadata");
        std::filesystem::remove(path);
        image.truncateBefore(1234);image.truncateAfter(7000);
        check(synthesize(image,nullptr,-1).size()==7000 && synthesize(image,nullptr,1).size()==7000,"Trims must keep stereo frame lengths aligned");
    }
    // Opposite pan stamps merge deterministically, without repeated stamps drifting.
    auto a=compositeWave({0,0,0},0,.7f,.7f,pickerWave(0,0),false);
    a=compositeWave(a,.7f,.7f,.7f,pickerWave(0,1),false);
    check(a.pan()==0 && compositeWave(a,.7f,.7f,.7f,pickerWave(0,1),false)==a,"Opposite stereo densities must blend centrally and remain stable");
    auto erased=compositeWave(a,.7f,.35f,.5f,{},true);check(erased.pan()==0,"Erasing must retain stereo ratios");
    // Changing an accessibility preference invalidates cached colors without a document edit.
    Spectrogram image;image.stamp(100,100,400,400,5,0,.7f,false,0,Spectrogram::rows-1,0,2,pickerWave(2,0));auto before=image;
    CanvasWorker worker;CanvasWorker::View view{0,2,0,float(Spectrogram::rows-1),400,false,false};
    worker.request(image,view,{},1);until([&]{return bool(worker.snapshot());});auto frame=worker.snapshot();
    view.colorVision=ColorVision::Deuteranopia;worker.request(image,view,{},1);
    until([&]{return worker.snapshot()->serial!=frame->serial;});
    check(worker.snapshot()->pixels!=frame->pixels && image==before,"A palette switch must recolor existing strokes without editing their audio data");
    check(!CanvasWorker::presentation(*frame,view),"An old palette must not remain visible after changing settings");
    std::cout<<"Sound picker checks passed: palette lightness, pure waves, stereo, cache, preview, history, conversion and projects.\n";
}
