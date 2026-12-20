#pragma once
#include "Spectrogram.h"
#include "WaveOscillator.h"
#include <numbers>

namespace drawdaw {
// Benchmark-only experiment, NOT the application's renderer. Tests whether
// compiling each active row's envelopes once avoids per-sample paged lookups.
// Limited to fresh Notes paint without per-cell randomized phases.
// The optional uniform-pan path accepts <=1e-6 per-cell pan variation and is
// checked against a 3e-6 sample-error bound by the benchmark. It is a separate
// experiment from the exact dense-envelope path, not a general sound recipe.
inline std::vector<float> denseNotesProbe(const Spectrogram& image,int channel,bool uniformPanFastPath=false) {
    std::vector<float> out(size_t(image.lengthSamples),0),amplitude(size_t(image.width)+1);
    std::vector<WaveMix> colors(size_t(image.width)+1,WaveMix{0,0,0});
    int count=image.lengthSamples;
    for(int row=0;row<Spectrogram::rows;++row) {
        int activeFirst=image.width,activeLast=-1;
        for(int x=0;x<image.width;++x) {
            amplitude[x]=image.at(x,row);
            if(amplitude[x]>0) {activeFirst=std::min(activeFirst,x);activeLast=x;}
        }
        if(activeLast<0) continue;
        int rowFirst=int(std::clamp(std::floor(double(activeFirst-1)/Spectrogram::columnsPerSecond*Spectrogram::sampleRate)-2,0.0,double(count)));
        int rowEnd=int(std::clamp(std::ceil(double(activeLast+1)/Spectrogram::columnsPerSecond*Spectrogram::sampleRate)+2,0.0,double(count)));
        bool colored=false,panned=false;
        bool uniformPan=true,havePan=false;float fixedPan=0;
        if(!image.timbre.empty()) for(int x=0;x<image.width;++x) {
            auto mix=image.colorAt(x,row);colors[x]=mix;
            colored|=mix.r>0 || mix.g>0 || mix.triangleDensity>0;panned|=mix.left!=mix.right;
            if(uniformPanFastPath && amplitude[x]>0) {
                float pan=mix.pan();
                if(!havePan) {fixedPan=pan;havePan=true;}else uniformPan&=std::abs(pan-fixedPan)<=.000001f;
            }
        }
        bool fixedGain=uniformPanFastPath && !colored && panned && channel && uniformPan && havePan;
        float gain=channel<0?1-std::max(0.0f,fixedPan):1+std::min(0.0f,fixedPan);
        const auto* bank=colored?&WaveOscillator::instance():nullptr;
        int level=WaveOscillator::levelFor(Spectrogram::frequency(row));
        double randomPhase=Spectrogram::rowPhase(row,image.phaseSeed);
        double cycle=std::fmod(Spectrogram::frequency(row)*double(rowFirst)/Spectrogram::sampleRate+randomPhase,1.0);
        double cycleStep=Spectrogram::frequency(row)/Spectrogram::sampleRate;
        const double step=2*std::numbers::pi*Spectrogram::frequency(row)/Spectrogram::sampleRate;
        const double cs=std::cos(step),sn=std::sin(step);
        double phase=step*double(rowFirst)+2*std::numbers::pi*randomPhase;
        double s=std::sin(phase),c=std::cos(phase);
        for(int i=rowFirst;i<rowEnd;++i) {
            float t=float(i)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate;
            int x=int(t);float fraction=t-x;
            float a=t>=0 && t<image.width?std::lerp(amplitude[x],amplitude[x+1],fraction):0;
            WaveMix mix;
            if(colored || (channel && panned && !fixedGain)) mix=t>=0 && t<image.width?WaveMix::interpolate(colors[x],colors[x+1],fraction):WaveMix{0,0,0};
            if(channel && panned) a*=fixedGain?gain:mix.channelGain(channel);
            float wave=colored?bank->sample(mix,float(cycle),float(s),level):float(s);
            out[i]+=wave*a*.035f;
            if(colored) {cycle+=cycleStep;if(cycle>=1) cycle-=1;}
            double next=s*cs+c*sn;c=c*cs-s*sn;s=next;
        }
    }
    for(int i=0;i<count;++i) {
        float fade=std::min({1.0f,float(i)/(.005f*Spectrogram::sampleRate),float(count-1-i)/(.005f*Spectrogram::sampleRate)});
        out[i]=std::tanh(out[i])*fade;
    }
    return out;
}
}
