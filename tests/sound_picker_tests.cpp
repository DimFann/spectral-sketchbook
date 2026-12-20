#include "SoundPalette.h"
#include "BarrelPicker.h"
#include "WaveOscillator.h"
#include "Spectrogram.h"
#include "SynthesisCache.h"
#include "BrushPreview.h"
#include "EditHistory.h"
#include "GridProjectIO.h"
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
    for(int mode=0;mode<4;++mode) for(int band=0;band<4;++band) {
        auto color=soundColor(pickerWave(band,.5f),ColorVision(mode));
        check(std::isfinite(color.r) && std::isfinite(color.g) && std::isfinite(color.b) && std::min({color.r,color.g,color.b})>=0 && std::max({color.r,color.g,color.b})<=1,"Adapted palette must remain in gamut");
        check(std::max({color.r,color.g,color.b})>.65f && std::max({color.r,color.g,color.b})-std::min({color.r,color.g,color.b})>.25f,"Waveform landmarks must remain chromatic and avoid black/white");
        float peak=std::max({color.r,color.g,color.b}),low=std::min({color.r,color.g,color.b});
        check((peak-low)/peak>=(mode==0?.97f:.879f),"The brighter palette must retain strong saturation in normal and adapted modes");
        check(soundColor(pickerWave(band,0),ColorVision(mode))==soundColor(pickerWave(band,1),ColorVision(mode)),"Pan must not replace waveform color");
        if(band==0) check(color.b>color.r && color.b>color.g,"SIN must retain its blue identity in every mode");
        if(band==1) check(color.g>color.r && color.b>color.r,"TRI must retain its teal identity in every mode");
        if(band==2) check(color.r>color.b && color.g>color.b,"SQR must retain its amber identity in every mode");
        if(band==3) check(color.r>color.g && color.b>color.g,"SAW must retain its rose identity in every mode");
    }
    bool pairs[4][4]{};
    for(int i=0;i<8;++i) {
        int a=BarrelPicker::route[i],b=BarrelPicker::route[(i+1)%8];pairs[std::min(a,b)][std::max(a,b)]=true;
        auto middle=BarrelPicker::wave(i+.5,0,false);auto w=middle.weights();std::array weights={w.sine,w.triangle,w.square,w.saw};
        check(std::abs(weights[a]-.5f)<.00001f && std::abs(weights[b]-.5f)<.00001f,"Every route interval must literally blend its two endpoints");
        for(float pan:{-1.0f,0.0f,1.0f}) check(std::abs(BarrelPicker::wave(i+.5,pan,false).pan()-pan)<.00001f,"All blends must support the entire stereo range");
        check(BarrelPicker::wave(i+.1,0,true)==BarrelPicker::wave(i,0,false),"Snap nearest must lock close selections to a pure waveform");
        check(BarrelPicker::wave(i+.16,0,true)!=BarrelPicker::wave(i,0,false) && BarrelPicker::wave(i+.1,0,false)!=BarrelPicker::wave(i,0,false),"Snapping must preserve deliberate blends and be optional");
    }
    for(int a=0;a<4;++a) for(int b=a+1;b<4;++b) check(pairs[a][b],"Repeated route must expose all six pairs");
    check(BarrelPicker::wave(4,0,false)==BarrelPicker::wave(0,0,false),"Duplicate landmarks must select identical waveforms");
    auto direct=BarrelPicker::wave(4.5,0,false);auto directWeights=direct.weights();
    check(directWeights.sine==.5f && directWeights.square==.5f && directWeights.triangle==0,"Direct sine/square must not turn into triangle");
    const auto& oscillator=WaveOscillator::instance();int level=WaveOscillator::levelFor(220);
    float actual=oscillator.sample(direct,.125f,.70710678f,level);
    float expected=.5f*oscillator.sample(pickerWave(0,.5f),.125f,.70710678f,level)+.5f*oscillator.sample(pickerWave(2,.5f),.125f,.70710678f,level);
    check(std::abs(actual-expected)<.000001f,"Oscillator output must be the actual weighted pair");
    BarrelPicker::Geometry geometry{150,30,120,100,7};
    for(double x=-1.8;x<1.81;x+=.2) for(float v=.05f;v<1;v+=.1f) {
        auto p=geometry.project(x,v);auto hit=geometry.pick(p.x,p.y);
        check(hit && std::abs(hit->first-x)<.001 && std::abs(hit->second-v)<.001f,"Surface hit testing must invert the curved projection");
    }
    check(!geometry.pick(0,80) && !geometry.pick(150,20),"Caps and space outside the barrel must not select paint");
    for(float x:{-1000.0f,0.0f,100.0f,150.0f,200.0f,300.0f,1000.0f})
        for(float y:{-1000.0f,20.0f,60.0f,100.0f,160.0f,1000.0f}) {
            auto hit=geometry.closest(x,y);auto p=geometry.project(hit.first,hit.second);
            check(hit.first>=-2 && hit.first<=2 && hit.second>=0 && hit.second<=1 && geometry.pick(p.x,p.y).has_value(),
                "Captured drags outside any edge or corner must resolve to a valid visible surface point");
            if(y<geometry.top) check(hit.second==0,"Dragging above the surface must reach hard left");
            if(y>geometry.top+geometry.height+geometry.rim) check(hit.second==1,"Dragging below the surface must reach hard right");
        }
    auto leftEdge=geometry.closest(-1000,55),rightEdge=geometry.closest(1000,105);
    check(std::abs(leftEdge.first+2)<.00001 && std::abs(rightEdge.first-2)<.00001 && rightEdge.second>leftEdge.second,
        "Dragging along an outside side edge must keep updating pan at the clamped waveform position");
    BarrelPicker spin;spin.freeSpin=true;spin.drag(.4,.016f);double rotation=spin.rotation;
    spin.advance(.016f);check(spin.rotation>rotation && spin.velocity>0,"Flick must carry momentum when Free spin is enabled");
    for(int i=0;i<500;++i) spin.advance(.016f);check(spin.velocity==0,"Flick momentum must decay to rest");
    spin.freeSpin=false;spin.rotation=3.08;spin.velocity=4;spin.advance(.016f);
    check(spin.rotation==3 && spin.velocity==0,"Without Free spin, rotation must stop and nearby landmarks may snap");
    spin.rotation=5;check(spin.frontFacing(5) && !spin.frontFacing(1),"Back-facing waveform labels must be culled");
    auto trajectory=[](float dt,int steps) {BarrelPicker p;p.snapNearest=false;p.freeSpin=true;p.rotation=2;p.velocity=4;for(int i=0;i<steps;++i) p.advance(dt);return p.rotation;};
    check(std::abs(trajectory(.01f,100)-trajectory(.02f,50))<.0001,"Momentum should be independent of rendering frame rate");
    for(bool spectrum:{false,true}) for(int band=0;band<4;++band) {
        Spectrogram image;image.setSpectralMode(spectrum);image.lengthSamples=12000;
        float top=float(image.rowCount()-1),height=float(image.rowCount());
        float y=height*(1-float(image.rowForHz(440))/top);
        auto paint=[&](Spectrogram& target,float x,WaveMix wave,bool erase=false) {return target.stamp(x,y,400,height,12,0,.7f,erase,0,top,0,.25f,wave,12345);};
        auto waveform=[&](int selected,float x) {return spectrum?pickerWave(selected,x):pickerWave(selected,x).explicitDensities();};
        paint(image,70,waveform(band,0));auto before=image;
        check(!paint(image,70,waveform(band,0)) && image==before,"Repeating a panned stamp must be idempotent");
        auto left=synthesize(image,nullptr,-1),right=synthesize(image,nullptr,1);
        check(power(left)>0 && power(right)==0,"Hard-left paint must be silent in the right channel in either synthesis mode");
        SynthesisCache lcache(-1),rcache(1);
        check(lcache.render(image)==left && rcache.render(image)==right,"Stereo caches must match complete rendering");
        EditHistory history;history.begin(image);paint(image,160,waveform(band,1));history.commit(image);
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
        std::string error;check(saveGridProject(path,image,error),"Stereo project save failed");auto loaded=loadGridProject(path);
        check(loaded.image && *loaded.image==image && synthesize(*loaded.image,nullptr,-1)==expectedLeft && synthesize(*loaded.image,nullptr,1)==expectedRight,"Projects must preserve stereo audio and retained pan metadata");
        std::filesystem::remove(path);
        image.truncateBefore(1234);image.truncateAfter(7000);
        check(synthesize(image,nullptr,-1).size()==7000 && synthesize(image,nullptr,1).size()==7000,"Trims must keep stereo frame lengths aligned");
    }
    {
        Spectrogram pair;pair.lengthSamples=12000;pair.stamp(100,100,400,400,12,0,.7f,false,0,Spectrogram::rows-1,0,.25f,direct);
        auto path=std::filesystem::temp_directory_path()/("sketchbook-pair-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".ssk");
        std::string error;check(saveGridProject(path,pair,error),"Saving editable literal weights failed");auto loaded=loadGridProject(path);
        check(loaded.image && *loaded.image==pair && synthesize(*loaded.image)==synthesize(pair),"Editable four-waveform densities must round-trip exactly");
        auto invalid=pair;invalid.timbre[100*invalid.width+12].triangleDensity=-.5f;check(!saveGridProject(path,invalid,error),"Invalid literal-weight sentinels must reject saving");
        std::filesystem::remove(path);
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
