#include "SynthesisCache.h"
#include "ImportedSynthesis.h"
#include "SpectralImport.h"
#include "GridProjectIO.h"
#include "StrokeWorker.h"
#include "CanvasWorker.h"
#include <chrono>
#include <cstdlib>
#include <future>
#include <iostream>
#include <numbers>
#include <thread>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
void equalAudio(const std::vector<float>& actual,const std::vector<float>& expected,const char* message) {
    check(actual.size()==expected.size(),"Cached audio length differs");
    float error=0;for(size_t i=0;i<actual.size();++i) error=std::max(error,std::abs(actual[i]-expected[i]));
    if(error>.000003f) {std::cerr<<message<<": max error "<<error<<'\n';std::exit(1);}
}
template<class Predicate> void until(Predicate done,const char* message) {
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);
    while(!done()) {check(std::chrono::steady_clock::now()<deadline,message);std::this_thread::sleep_for(std::chrono::milliseconds(2));}
}
int main() {
    std::vector<float> original(96000),right(96000);
    for(size_t i=0;i<original.size();++i) {
        original[i]=float(.12*std::sin(2*std::numbers::pi*110*i/Spectrogram::sampleRate));
        right[i]=float(.08*std::sin(2*std::numbers::pi*330*i/Spectrogram::sampleRate));
    }
    for(int mode:{0,1,2}) {
        auto image=analyzeAudio(original);image.sourceRightPcm=std::make_shared<const std::vector<float>>(right);image.setDrawingMode(mode);
        SynthesisCache left(-1),rightCache(1);
        auto verify=[&](const char* message) {
            equalAudio(left.render(image),synthesize(image,nullptr,-1),message);
            equalAudio(rightCache.render(image),synthesize(image,nullptr,1),message);
        };
        auto stamp=[&](float time,bool erase=false,WaveMix wave=WaveMix{.5f,0,.5f,.2f,.8f,0},uint32_t seed=1234) {
            float top=float(image.rowCount()-1),height=float(image.rowCount());
            float y=height*(1-float(image.rowForHz(110))/top);
            return image.stamp(time/2*1000,y,1000,height,4,0,.8f,erase,0,top,0,2,wave,seed);
        };
        verify("Retained initial render");verify("Retained unchanged render");
        check(left.lastWork().toneSamples==0 && left.lastWork().retainedSamples==0,"Unchanged retained audio must skip synthesis and filtering");
        stamp(.6f);verify("First paint over retained stereo");
        stamp(.62f);verify("Local retained paint");
        check(left.lastWork().toneSamples<size_t(image.lengthSamples/2) && left.lastWork().retainedSamples<size_t(image.lengthSamples/2),"Small retained edits must only reconstruct a bounded sample interval");
        auto painted=image;
        stamp(.62f,false,WaveMix{0,1,0,.9f,.1f,0},67890);verify("Waveform, pan and phase edit");
        stamp(.63f,true);verify("Retained and painted erasure");
        auto erased=image;
        image=painted;verify("Undo retained edit");image=erased;verify("Redo retained edit");
        // A retained-only edit must invalidate the source even if the total
        // amplitude, waveform and phase grids are all shared with the cache.
        for(int row=0;row<image.rowCount();++row) for(int x=90;x<95;++x) if(image.retainedAt(x,row)>0) {
            if(image.retainedGain.empty()) image.retainedGain.reset(image.width,image.rowCount(),-1);
            image.retainedGain[size_t(row)*image.width+x]=0;
        }
        verify("Retained-gain-only edit");
        auto edits=inspectImportedEdits(image);
        for(int channel:{-1,1}) {
            auto full=renderImportedSource(image,edits.reductions,nullptr,channel);
            for(auto bounds:{std::pair{0,123},std::pair{17123,18999},std::pair{47000,54000},std::pair{95001,96000}}) {
                auto patch=renderImportedSource(image,edits.reductions,nullptr,channel,bounds.first,bounds.second);
                check(std::equal(patch.begin(),patch.end(),full.begin()+bounds.first),"Retained range filtering must be sample-exact at arbitrary patch boundaries");
            }
        }
        // Remove only additions. Global source clamping must disappear too.
        for(int row=0;row<image.rowCount();++row) for(int x=0;x<image.width;++x) image.energy[size_t(row)*image.width+x]=image.retainedAt(x,row);
        image.timbre.clear();verify("Removing the last painted addition");
        auto retainedOnly=image;
        image.energy.reset(image.width,image.rowCount(),0);
        image.retainedGain.reset(image.width,image.rowCount(),0);
        verify("Erasing the final retained contribution");
        image=retainedOnly;verify("Restoring retained source after complete erasure");
        image.lengthSamples+=12000;verify("Length-only retained growth");
        image.truncateAfter(70001);verify("Retained tail trim");
        image.truncateBefore(1234);verify("Retained head trim");
        image.setDrawingMode((mode+1)%3);verify("Retained mode conversion");
        image.clear();verify("Retained Clear");
    }
    // Full-scale retained data exercises the renderer's conditional limiter.
    auto hot=analyzeAudio(std::vector<float>(16000,1.2f));SynthesisCache hotCache;
    equalAudio(hotCache.render(hot),synthesize(hot),"Above-full-scale retained source");
    hot.stamp(40,300,1000,700,2,0,.8f,false,0,699,0,1,WaveMix{1,0,0});
    equalAudio(hotCache.render(hot),synthesize(hot),"Adding the first tone must enable source clamping everywhere");
    for(int row=0;row<hot.rowCount();++row) for(int x=0;x<hot.width;++x) hot.energy[size_t(row)*hot.width+x]=hot.retainedAt(x,row);
    hot.timbre.clear();equalAudio(hotCache.render(hot),synthesize(hot),"Removing all tones must restore unclamped retained source");

    // Reproduce the user's dense converted project if the local fixture exists.
    auto file=std::filesystem::path(SPECTRAL_TEST_SAMPLES)/"probably_complicated.ssk";
    if(std::filesystem::exists(file)) {
        auto loaded=loadGridProject(file);check(loaded.image.has_value(),"Dense retained fixture must load");
        auto image=*loaded.image;SynthesisCache left(-1),rightCache(1);
        left.render(image);rightCache.render(image);
        auto edit=image;float top=float(edit.rowCount()-1),height=float(edit.rowCount());
        float y=height*(1-float(edit.rowForHz(110))/top);
        edit.stamp(300,y,1000,height,6,.65f,.8f,false,0,top,0,3,WaveMix{.5f,0,.5f});
        equalAudio(left.render(edit),synthesize(edit,nullptr,-1),"Dense retained fixture left edit");
        equalAudio(rightCache.render(edit),synthesize(edit,nullptr,1),"Dense retained fixture right edit");
        check(left.lastWork().toneSamples<size_t(edit.lengthSamples/4) && left.lastWork().retainedSamples<size_t(edit.lengthSamples/4),"Dense retained fixture edit must avoid full-clip work");
        left.render(edit);check(left.lastWork().toneSamples==0 && left.lastWork().retainedSamples==0,"Unchanged dense fixture must reuse PCM");

        // Normal paint canvas updates and queued stamps must publish while an
        // independent cold audio render is still running. No Spectrogram view.
        auto rendering=std::async(std::launch::async,[image] {return synthesize(image);});
        StrokeWorker strokes;CanvasWorker canvas;Brush brush;brush.radius=6;
        strokes.begin(image);strokes.point({300,y,1000,height,1,0,top,0,3,brush,42});
        bool live=false;unsigned revision=1;std::shared_ptr<const Spectrogram> liveImage;
        until([&] {
            for(auto& result:strokes.poll()) if(!result.complete && result.changed) {live=true;liveImage=result.image;}
            return live;
        },"Normal paint must publish a live stroke while retained audio is rendering");
        CanvasWorker::View view{0,3,0,top,700,false,false};canvas.request(*liveImage,view,{},revision);
        until([&] {auto frame=canvas.snapshot();return frame && frame->revision==revision;},"Normal paint view must publish the stroke independently of audio");
        check(!canvas.snapshot()->view.spectrum,"Live canvas regression must exercise normal paint view");
        strokes.end();until([&] {strokes.poll();return !strokes.busy();},"Live retained stroke must complete");
        rendering.get();
    }
    std::cout<<"Retained cache checks passed: local paint/erase, range filtering, stereo, phase, history, conversion, boundaries and independent normal paint updates.\n";
}
