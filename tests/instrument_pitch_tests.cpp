#include "Instrument.h"
#include "StrokeWorker.h"
#include "PitchViewport.h"
#include "Fft.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <numbers>
#include <thread>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
struct Spectrum {double peak=0,centroid=0;};
Spectrum spectrum(const std::vector<float>& pcm) {
    size_t n=1;while(n<pcm.size()*2) n*=2;
    std::vector<std::complex<float>> bins(n);
    for(size_t i=0;i<pcm.size();++i) bins[i]=pcm[i];
    fft(bins);double peak=0,sum=0,weighted=0;size_t best=0;
    for(size_t bin=1;bin<n/2;++bin) {
        double power=std::norm(bins[bin]),hz=double(bin)*Spectrogram::sampleRate/n;
        if(power>peak) {peak=power;best=bin;}
        sum+=power;weighted+=power*hz;
    }
    return {double(best)*Spectrogram::sampleRate/n,sum>0?weighted/sum:0};
}
InstrumentVoice voice(int preset,double hz) {
    auto settings=InstrumentSettings::defaults(preset);
    settings.punch=0;settings.click=0;settings.vibrato=0;settings.detune=0;
    if(preset==int(InstrumentKind::Snare) || preset==int(InstrumentKind::NoiseFx)) settings.noise=0;
    std::vector<InstrumentPoint> points{{0,hz,.8f},{.4,hz,.8f}};
    return renderInstrumentVoice(points,settings,instrumentDefaultWave(preset),0);
}
int main() {
    for(int preset=0;preset<instrumentCount;++preset) {
        if(preset==int(InstrumentKind::ClosedHat) || preset==int(InstrumentKind::OpenHat) || preset==int(InstrumentKind::Clap)) continue;
        for(double hz:{220.0,440.0,880.0}) {
            auto actual=spectrum(voice(preset,hz).samples);
            if(std::abs(actual.peak/hz-1)>.03) {std::cerr<<instrumentInfo(preset).name<<" target="<<hz<<" peak="<<actual.peak<<'\n';check(false,"Pitched instruments must follow drawing frequency");}
        }
    }
    // Noise-based sounds have a band rather than one note. Its center must
    // move substantially with the stroke, not leave a fixed hiss above a tiny tone.
    for(auto kind:{InstrumentKind::ClosedHat,InstrumentKind::OpenHat,InstrumentKind::Snare,InstrumentKind::Clap,InstrumentKind::NoiseFx}) {
        int preset=int(kind);auto settings=InstrumentSettings::defaults(preset);auto wave=instrumentDefaultWave(preset);
        auto render=[&](double hz) {std::vector<InstrumentPoint> points{{0,hz,1}};return renderInstrumentVoice(points,settings,wave,1234);};
        double anchor=kind==InstrumentKind::Snare?180:440;
        auto low=spectrum(render(anchor/4).samples),mid=spectrum(render(anchor).samples),high=spectrum(render(anchor*2).samples);
        if(!(mid.centroid>low.centroid*1.5 && high.centroid>mid.centroid*1.15)) {
            std::cerr<<instrumentInfo(preset).name<<" noise centers="<<low.centroid<<", "<<mid.centroid<<", "<<high.centroid<<'\n';
            check(false,"Noise instrument bands must audibly move with drawing height");
        }
        if(kind==InstrumentKind::ClosedHat || kind==InstrumentKind::OpenHat) {
            check(render(4).samples!=render(16).samples && render(4400).samples!=render(8800).samples,"Hat tuning must not clamp broad low/high canvas regions to the same sound");
        }
    }
    for(auto kind:{InstrumentKind::Wind,InstrumentKind::Clap}) for(float zoom:{1.0f,3.0f,6.0f}) {
        double previousCenter=0;
        for(double hz:{440.0,880.0}) {
            PitchViewport view;view.zoom=zoom;
            view.bottom=std::clamp(float(Spectrogram::rowForFrequency(hz))-view.span()*.5f,0.0f,view.maxBottom());
            float y=view.normalizedY(float(Spectrogram::rowForFrequency(hz)))*500;
            Spectrogram image;image.layers.emplace_back();image.selectedLayer=1;image.selected().setDrawingMode(2);
            Brush brush;brush.instrument=InstrumentSettings::defaults(int(kind));brush.instrument.vibrato=0;brush.instrument.noise=0;brush.wave=instrumentDefaultWave(brush.instrument.preset);
            StrokeWorker worker;worker.begin(image);worker.point({100,y,1000,500,1,view.bottom,view.top(),0,2,brush,0});worker.end();
            bool complete=false;auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
            while(!complete && std::chrono::steady_clock::now()<deadline) {
                for(auto& result:worker.poll()) if(result.complete) {image=*result.image;complete=true;}
                if(!complete) std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            check(complete,"Instrument stroke worker must finish");
            auto actual=spectrum(synthesize(image.selected()));
            if(kind==InstrumentKind::Wind) check(std::abs(actual.peak/hz-1)<.03,"Cursor-to-worker pitch mapping must remain correct through pitch zoom/scroll and layer selection");
            else if(previousCenter>0) check(actual.centroid>previousCenter*1.15,"Clap paint must move its actual audio band through the complete zoomed/scrolled stroke path");
            previousCenter=actual.centroid;
        }
    }
    std::cout<<"Instrument pitch checks passed: tonal tuning, noise-band transposition, unclamped hat ranges, and zoomed/scrolled worker input.\n";
}
