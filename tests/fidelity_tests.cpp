#include "Spectrogram.h"
#include "SpectralImport.h"
#include "EditHistory.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <future>
#include <chrono>
#include <iostream>
#include <numbers>
#include <thread>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
double magnitude(const std::vector<float>& v,double hz) {
    double re=0,im=0;
    // Ignore FFT-mask edge transients in the attenuation measurement.
    for(size_t i=4410;i+4410<v.size();++i) {
        double phase=2*std::numbers::pi*hz*i/Spectrogram::sampleRate;
        re+=v[i]*std::cos(phase);im+=v[i]*std::sin(phase);
    }
    return std::hypot(re,im);
}
int main() {
    std::vector<float> source(Spectrogram::sampleRate);
    for(size_t i=0;i<source.size();++i) source[i]=float(.08*std::sin(2*std::numbers::pi*440*i/Spectrogram::sampleRate)+
        .06*std::sin(2*std::numbers::pi*880*i/Spectrogram::sampleRate)+.03*std::sin(2*std::numbers::pi*40*i/Spectrogram::sampleRate)+
        .02*std::sin(2*std::numbers::pi*22000*i/Spectrogram::sampleRate));
    // Include transients that a magnitude-only oscillator bank cannot reproduce.
    source[1000]+=.25f;source[20000]-=.2f;
    auto image=analyzeAudio(source);auto pristine=image;
    check(synthesize(image)==source,"Untouched import must retain original phase, pitch, transients and amplitude exactly");
    for(double hz:{40.0,22000.0}) {
        auto edited=pristine;
        int center=int(std::round(Spectrogram::rowForFrequency(hz)));
        float baseline=0;
        // Cover the low-frequency FFT bins on both sides of the 40 Hz tone.
        int radius=hz<100?24:8;
        for(int row=std::max(0,center-radius);row<=std::min(Spectrogram::rows-1,center+radius);++row) for(int x=0;x<edited.width;++x) {
            baseline=std::max(baseline,edited.at(x,row));
            edited.energy[size_t(row)*edited.width+x]=0;
        }
        check(baseline>.05f,"Imports must populate frequencies below C2 and above 20 kHz");
        auto rendered=synthesize(edited);
        check(magnitude(rendered,hz)<magnitude(source,hz)*.15,"Expanded-range erasing must attenuate the selected frequency");
        check(magnitude(rendered,440)>magnitude(source,440)*.97,"Expanded-range erasing must preserve A4");
    }
    EditHistory history;history.begin(image);
    for(int row=int(Spectrogram::rowForMidi(69))-8;row<=int(Spectrogram::rowForMidi(69))+8;++row) for(int x=0;x<image.width;++x) image.energy[size_t(row)*image.width+x]=0;
    history.commit(image);auto erased=synthesize(image);
    check(magnitude(erased,440)<magnitude(source,440)*.08,"Spectral erasing must attenuate the selected frequency");
    check(magnitude(erased,880)>magnitude(source,880)*.97,"Spectral erasing must preserve distant frequencies");
    check(magnitude(erased,40)>magnitude(source,40)*.97,"Distant imported bass must remain intact");
    check(history.undo(image) && image==pristine && synthesize(image)==source,"Undo must restore original source fidelity");
    auto local=pristine;
    for(int row=int(Spectrogram::rowForMidi(69))-8;row<=int(Spectrogram::rowForMidi(69))+8;++row) for(int x=0;x<local.width;++x) {
        float time=float(x)/Spectrogram::columnsPerSecond;
        if(time>=.4f && time<=.5f) local.energy[size_t(row)*local.width+x]=0;
    }
    auto localized=synthesize(local);
    for(size_t i=0;i<source.size();++i) if(i<13230 || i>30870)
        check(localized[i]==source[i],"A local eraser edit must leave distant samples exactly unchanged");
    image.truncateBefore(1234);auto shortened=synthesize(image);
    check(shortened==std::vector<float>(source.begin()+1234,source.end()),"Trim before must retain exact source samples");
    image.truncateAfter(10000);auto tail=synthesize(image);
    check(tail==std::vector<float>(source.begin()+1234,source.begin()+11234),"Trim after must retain exact source samples");
    auto verifyRegrowth=[&](Spectrogram clip,const char* message) {
        int retained=clip.lengthSamples;
        clip.stamp(300,88,800,288,16,0,.4f,false,0,288,0,2); // New tone around 0.75 s.
        check(clip.lengthSamples>retained,"Regression setup must grow the trimmed clip");
        auto actual=synthesize(clip);
        auto paintOnly=clip;
        paintOnly.sourcePcm=std::make_shared<const std::vector<float>>(source.size(),0.0f);
        auto expected=synthesize(paintOnly);
        for(size_t i=size_t(retained);i<actual.size();++i) check(actual[i]==expected[i],message);
    };
    auto cropped=pristine;EditHistory trims;trims.begin(cropped);cropped.truncateAfter(11025);trims.commit(cropped);
    check(trims.undo(cropped) && synthesize(cropped)==source,"Undo must restore the removed imported source range");
    check(trims.redo(cropped),"Redo must restore the imported source trim");
    verifyRegrowth(cropped,"Drawing after Truncate after revived deleted imported samples");
    cropped.truncateBefore(2205);
    verifyRegrowth(cropped,"Drawing after sequential head/tail trims revived deleted imported samples");
    cropped=pristine;cropped.truncateBefore(int(source.size()));
    verifyRegrowth(cropped,"Drawing after deleting the entire import revived original audio");
    cropped=pristine;cropped.truncateAfter(0);
    verifyRegrowth(cropped,"Drawing after truncating the entire tail revived original audio");
    cropped=pristine;cropped.truncateBefore(33075);
    verifyRegrowth(cropped,"Drawing after Truncate before revived deleted imported samples");
    cropped=pristine;
    for(int row=int(Spectrogram::rowForMidi(69))-8;row<=int(Spectrogram::rowForMidi(69))+8;++row) for(int x=0;x<cropped.width;++x) cropped.energy[size_t(row)*cropped.width+x]=0;
    cropped.truncateAfter(11025);
    verifyRegrowth(cropped,"Spectral eraser processing leaked imported audio past the retained source cut");
    image=pristine;
    int row=200;for(int x=0;x<image.width;++x) image.energy[size_t(row)*image.width+x]=1;
    auto added=synthesize(image);
    check(magnitude(added,Spectrogram::frequency(row))>magnitude(source,Spectrogram::frequency(row))*10,"Painting must add the selected tone to imported audio");
    check(magnitude(added,440)>magnitude(source,440)*.98,"Painted additions must keep the underlying source");
    image.clear();check(!image.sourcePcm && !image.reference,"Clear must discard the original source layer");
    for(float v:synthesize(image)) check(v==0,"Clear must silence imported audio");
    // Exercise cooperative cancellation in the edited, phase-preserving renderer.
    auto longSource=source;longSource.resize(Spectrogram::sampleRate*12,.01f);
    image=analyzeAudio(longSource);
    for(int x=0;x<image.width;++x) image.energy[int(Spectrogram::rowForMidi(69))*image.width+x]=0;
    auto control=std::make_shared<ImportControl>();
    auto job=std::async(std::launch::async,[&] {
        try {synthesize(image,control.get());return false;}catch(const ImportCancelled&) {return true;}
    });
    auto begin=std::chrono::steady_clock::now();
    while(control->progress<.86f && job.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready &&
          std::chrono::steady_clock::now()-begin<std::chrono::seconds(4)) std::this_thread::yield();
    control->cancelRequested=true;
    check(job.wait_for(std::chrono::seconds(2))==std::future_status::ready && job.get(),"Edited import rendering must cancel promptly");
    std::cout<<"Fidelity checks passed: exact untouched audio, phase-preserving eraser, additive drawing, trims, undo, Clear, cancellation.\n";
}
