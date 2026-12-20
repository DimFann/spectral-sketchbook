#pragma once
// Frozen pre-optimization Notes renderer. Test oracle only; never linked into the app.
#include "Spectrogram.h"
#include "WaveOscillator.h"
#include "ImportedSynthesis.h"
#include "ImportControl.h"
#include <numbers>
namespace drawdaw {
inline void referenceNoteTones(const Spectrogram& image,std::vector<float>& out,int first,bool imported,ImportControl* control,int channel,bool finalize=true) {
    const int count=image.lengthSamples,end=first+int(out.size());
    const int firstColumn=std::max(0,int(float(first)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate)-1);
    const int lastColumn=std::min(image.width-1,int(float(end)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate)+1);
    for (int row=0; row<Spectrogram::rows; ++row) {
        if(control) {control->checkpoint();control->report((imported?.94f:.85f)+(imported?.04f:.13f)*row/Spectrogram::rows);}
        int activeFirst=lastColumn+1,activeLast=-1;
        for(int x=firstColumn; x<=lastColumn; ++x) {
            float baseline=imported?image.retainedAt(x,row):0;
            if(image.at(x,row)>baseline) {activeFirst=std::min(activeFirst,x);activeLast=x;}
        }
        if(activeLast<0) continue;
        int rowFirst=int(std::clamp(std::floor(double(activeFirst-1)/Spectrogram::columnsPerSecond*Spectrogram::sampleRate)-2,double(first),double(end)));
        int rowEnd=int(std::clamp(std::ceil(double(activeLast+1)/Spectrogram::columnsPerSecond*Spectrogram::sampleRate)+2,double(first),double(end)));
        bool colored=false,panned=false;
        if(!image.timbre.empty()) for(int x=firstColumn;x<=lastColumn;++x) {
            auto mix=image.colorAt(x,row);
            colored|=mix.r>0 || mix.g>0 || mix.triangleDensity>0;panned|=mix.left!=mix.right;
        }
        const auto* bank=colored?&WaveOscillator::instance():nullptr;
        int level=WaveOscillator::levelFor(Spectrogram::frequency(row));
        double offset=double(rowFirst)+(imported?image.sourceOffset:0);
        struct Rotation {double sine,cosine,cycle;};
        std::vector<Rotation> rotations;
        if(!image.phaseSeeds.empty()) {
            rotations.resize(size_t(image.width)+1);
            uint32_t lastSeed=0;int lastRow=-1;Rotation last{};bool haveLast=false;
            for(int x=0;x<=image.width;++x) {
                auto seed=image.seedAt(x,row);
                int origin=image.phaseRowAt(x,row);
                if(!haveLast || seed!=lastSeed || origin!=lastRow) {double cycle=image.phaseAt(x,row);last={std::sin(2*std::numbers::pi*cycle),std::cos(2*std::numbers::pi*cycle),cycle};lastSeed=seed;lastRow=origin;haveLast=true;}
                rotations[size_t(x)]=last;
            }
        }
        double randomPhase=image.phaseSeeds.empty()?Spectrogram::rowPhase(row,image.phaseSeed):0;
        double cycle=std::fmod(Spectrogram::frequency(row)*offset/Spectrogram::sampleRate+randomPhase,1.0);
        double cycleStep=Spectrogram::frequency(row)/Spectrogram::sampleRate;
        const double step = 2*std::numbers::pi*Spectrogram::frequency(row)/Spectrogram::sampleRate;
        // Oscillator recurrence avoids a sin() call per bin per sample.
        const double cs=std::cos(step), sn=std::sin(step);
        double phase=step*offset+2*std::numbers::pi*randomPhase;
        double s=std::sin(phase),c=std::cos(phase);
        for(int i=rowFirst; i<rowEnd; ++i) {
            if(control && (i&4095)==0) control->checkpoint();
            float t=float(i)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate;
            float a=image.sample(t,row);
            if(imported) a=std::max(0.0f,a-image.sampleRetained(t,row));
            auto mix=colored || (channel && panned)?image.sampleColor(t,row):WaveMix{};
            if(channel && panned) a*=mix.channelGain(channel);
            float wave=colored?bank->sample(mix,float(cycle),float(s),level):float(s);
            if(!rotations.empty() && a>0) {
                int x=int(std::floor(t));float fraction=t-x;
                float left=image.paintedAt(x,row)*(1-fraction),right=image.paintedAt(x+1,row)*fraction;
                auto shifted=[&](int column) {
                    if(column<0 || column>=image.width) return 0.0f;
                    const auto& rotation=rotations[size_t(column)];
                    float sine=float(s*rotation.cosine+c*rotation.sine);
                    double shiftedCycle=cycle+rotation.cycle;if(shiftedCycle>=1) shiftedCycle-=1;
                    return colored?bank->sample(mix,float(shiftedCycle),sine,level):sine;
                };
                wave=left+right>0?(left*shifted(x)+right*shifted(x+1))/(left+right):0;
            }
            out[i-first] += wave*a*0.035f;
            if(colored) {cycle+=cycleStep;if(cycle>=1) cycle-=1;}
            double next=s*cs+c*sn; c=c*cs-s*sn; s=next;
        }
    }
    if(!finalize) return;
    for(int i=first;i<end;++i) {
        if(control && (i&4095)==0) {control->checkpoint();control->report(.98f+.02f*float(i)/std::max(count,1));}
        // 5 ms clip-edge fades and a fixed soft limiter; no pressure-destroying normalization.
        float fade=std::min({1.0f,float(i)/(0.005f*Spectrogram::sampleRate),float(count-1-i)/(0.005f*Spectrogram::sampleRate)});
        out[i-first]=imported?std::clamp(out[i-first],-1.0f,1.0f):std::tanh(out[i-first])*fade;
    }
}
inline std::vector<float> referenceNotes(const Spectrogram& image,int channel=0) {
    bool imported=image.sourcePcm && image.reference;
    auto edits=imported?inspectImportedEdits(image,nullptr):ImportedEdits{};
    auto out=imported?renderImportedSource(image,edits.reductions,nullptr,channel):std::vector<float>(image.lengthSamples,0);
    if(!imported || edits.additions) referenceNoteTones(image,out,0,imported,nullptr,channel);
    return out;
}
}
