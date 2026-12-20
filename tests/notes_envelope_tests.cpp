#include "ReferenceNotes.h"
#include "SynthesisCache.h"
#include "ProjectIO.h"
#include <array>
#include <chrono>
#include <iostream>
#include <cstdlib>
using namespace drawdaw;
float maximumError=0;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
void compare(const std::vector<float>& actual,const std::vector<float>& expected,const char* label) {
    check(actual.size()==expected.size(),"Notes envelope output length changed");
    for(size_t i=0;i<actual.size();++i) {
        check(std::isfinite(actual[i]) && std::isfinite(expected[i]),"Notes envelope output must remain finite");
        float error=std::abs(actual[i]-expected[i]);maximumError=std::max(maximumError,error);
        if(error>.000003f) {std::cerr<<label<<": sample "<<i<<", error "<<error<<'\n';std::exit(1);}
    }
}
void verify(const Spectrogram& image,const char* label) {
    for(int channel:{-1,0,1}) compare(synthesizeLayer(image,nullptr,channel),referenceNotes(image,channel),label);
}
WaveMix panned(WaveMix wave,float pan) {wave.left=(1-pan)*.5f;wave.right=(1+pan)*.5f;return wave;}
int main() {
    constexpr std::array<WaveMix,6> waves={WaveMix{0,0,1,0,0,0},WaveMix{1,0,0,0,0,0},WaveMix{0,1,0,0,0,0},WaveMix{0,0,0,0,0,1},WaveMix{.25f,.25f,.25f,0,0,.25f},WaveMix{0,.5f,.5f}};
    for(auto wave:waves) for(float pan:{-1.0f,-.224325896f,0.0f,.713f,1.0f}) for(int phase:{0,1,2}) {
        Spectrogram image;image.lengthSamples=12000;image.resizeWidth(49);
        if(phase==1) image.phaseSeed=717;
        for(int i=0;i<12;++i) for(double hz:{110.0,1414.21356,7000.0}) {
            auto seed=phase==1?717u:phase==2?uint32_t(i%2?661:4321):0u;
            image.stampProject(.025f+i*.015f,float(image.rowForHz(hz)),.015f,1.6f,.8f,.25f+i*.04f,false,panned(wave,pan),seed);
        }
        verify(image,"wave/pan/phase matrix");
        std::array<SynthesisCache,3> caches={SynthesisCache{-1},SynthesisCache{0},SynthesisCache{1}};
        for(auto& cache:caches) cache.render(image);
        image.stampProject(.14f,float(image.rowForHz(1414)),.012f,1.8f,.3f,1,true,{},0);
        for(int i=0;i<3;++i) compare(caches[i].render(image),referenceNotes(image,i-1),"incremental erased patch");
    }
    for(int variant=0;variant<5;++variant) {
        Spectrogram image;image.lengthSamples=16000;image.resizeWidth(65);image.enableColor();
        for(int row=450;row<456;++row) for(int x=0;x<image.width;++x) {
            float strength=(x%11==0)?0:.1f+.7f*float(x%9)/8;
            float pan=variant==0?-.9f+1.8f*x/float(image.width-1):variant==1?.3f+(x%2)*.0000001f:-.224325896f;
            auto wave=waves[variant>=2?(x/9)%waves.size():0];
            size_t index=size_t(row)*image.width+x;image.energy[index]=strength;
            image.timbre[index]=panned(wave,pan).scaled(strength);
            if(variant==3 && x%11==0) image.timbre[index]=panned(WaveMix{0,0,1},1).scaled(.0000001f);
        }
        verify(image,"gradients, mixed/legacy colors and silent residual densities");
        std::array<SynthesisCache,3> caches={SynthesisCache{-1},SynthesisCache{0},SynthesisCache{1}};
        for(auto& cache:caches) cache.render(image);
        image.stampProject(.2f,float(image.rowForHz(700)),.018f,2,0,1,true,{},0);
        for(int i=0;i<3;++i) compare(caches[i].render(image),referenceNotes(image,i-1),"mixed incremental patch");
    }
    {
        Spectrogram image;image.lengthSamples=5000;image.resizeWidth(22);image.enableColor();
        for(int row=0;row<image.rowCount();++row) for(int x=0;x<image.width;++x) {
            size_t index=size_t(row)*image.width+x;image.energy[index]=1;
            image.timbre[index]=panned(WaveMix{0,0,1,0,0,0},.4f+(x%2)*.00000005f);
        }
        verify(image,"dense rows must respect the global pan error budget");
    }
    Spectrogram project;project.lengthSamples=24000;
    for(int i=0;i<30;++i) project.stampProject(.02f+i*.013f,float(project.rowForHz(1414)),.025f,24,1.18f,.8f,false,panned(waves[0],-.224325896f),0);
    verify(project,"wide panned sine");
    auto original=project;project.setDrawingMode(1);project.setDrawingMode(0);
    project.stampProject(.2f,float(project.rowForHz(1414)),.012f,3,.65f,1,false,panned(waves[4],.5f),55);
    verify(project,"retained-source additions and phase");
    project.stampProject(.25f,float(project.rowForHz(1300)),.02f,6,0,1,true,{},0);
    verify(project,"retained-source spectral erase");
    project.truncateBefore(117);project.truncateAfter(18000);verify(project,"fractional retained trim");
    auto path=std::filesystem::temp_directory_path()/("notes-envelopes-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".ssk");
    std::string error;check(saveProject(path,project,error),error.c_str());auto loaded=loadProject(path);
    check(loaded.image.has_value(),"Optimized retained project must reopen");
    for(int channel:{-1,0,1}) check(synthesizeLayer(project,nullptr,channel)==synthesizeLayer(*loaded.image,nullptr,channel),"Save/reopen must be deterministic");
    std::filesystem::remove(path);
    original.truncateAfter(0);verify(original,"empty clip");
    ImportControl cancelled;cancelled.cancelRequested=true;bool stopped=false;
    try {synthesizeLayer(project,&cancelled);} catch(const ImportCancelled&) {stopped=true;}
    check(stopped,"Optimized rendering must remain cancellable");
    std::cout<<"Notes envelopes: all bases/blends, stereo/gradients, phase, incremental patches, retained edits, dense error budget, deterministic projects. Max reference error="<<maximumError<<'\n';
}
