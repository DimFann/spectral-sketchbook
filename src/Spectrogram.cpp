#include "Spectrogram.h"
#include "BrushShape.h"
#include "BrushRaster.h"
#include "ImportControl.h"
#include "ImportedSynthesis.h"
#include "WaveOscillator.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace drawdaw {
double Spectrogram::frequency(double row) {
    row=std::clamp(row,0.0,double(rows-1));
    if(row==0) return minFrequency;
    if(row==rows-1) return maxFrequency;
    double hz=440.0 * std::exp2((lowMidi + row * 0.25 - 69.0)/12.0);
    if(row<1) return std::exp2(row*std::log2(frequency(1)));
    if(row>rows-2) return frequency(rows-2)*std::exp2((row-(rows-2))*std::log2(maxFrequency/frequency(rows-2)));
    return hz;
}
double Spectrogram::rowForFrequency(double hz) {
    hz=std::clamp(hz,minFrequency,maxFrequency);
    if(hz<frequency(1)) return std::log2(hz)/std::log2(frequency(1));
    if(hz>frequency(rows-2)) return rows-2+std::log2(hz/frequency(rows-2))/std::log2(maxFrequency/frequency(rows-2));
    return 4*(69+12*std::log2(hz/440)-lowMidi);
}
void Spectrogram::clear() {
    std::fill(energy.begin(), energy.end(), 0.0f);
    timbre.clear();
    sourcePcm.reset();reference.reset();sourceOffset=0;sourceEnd=0;
}
float Spectrogram::sample(float column,int row) const {
    if(column<0 || column>=width) return 0;
    int x=int(column);return std::lerp(at(x,row),at(x+1,row),column-x);
}
WaveMix Spectrogram::sampleColor(float column,int row) const {
    if(column<0 || column>=width) return {0,0,0};
    int x=int(column);return WaveMix::interpolate(colorAt(x,row),colorAt(x+1,row),column-x);
}
void Spectrogram::enableColor() {
    if(!timbre.empty()) return;
    timbre.resize(energy.size());
    for(int row=0;row<rows;++row) for(int x=0;x<width;++x) timbre[size_t(row)*width+x]={0,0,paintedAt(x,row)};
}
WaveMix Spectrogram::blendColor(WaveMix existing,float previous,float next,float opacity,WaveMix paint,bool erase,int x,int row) const {
    float baseline=sourcePcm && reference?reference->at(x,row):0;
    return compositeWave(existing,std::max(0.0f,previous-baseline),std::max(0.0f,next-baseline),
                         std::max(0.0f,opacity-baseline),paint,erase);
}
bool Spectrogram::operator==(const Spectrogram& other) const {
    if(width!=other.width || lengthSamples!=other.lengthSamples || energy!=other.energy || sourcePcm!=other.sourcePcm ||
       reference!=other.reference || sourceOffset!=other.sourceOffset || sourceEnd!=other.sourceEnd) return false;
    if(timbre.empty() && other.timbre.empty()) return true;
    for(int row=0;row<rows;++row) for(int x=0;x<width;++x) if(colorAt(x,row)!=other.colorAt(x,row)) return false;
    return true;
}
void Spectrogram::resizeWidth(int count) {
    count=std::max(1,count);if(count==width) return;
    std::vector<float> next(size_t(count)*rows,0.0f);
    std::vector<WaveMix> nextTimbre;
    if(!timbre.empty()) {
        nextTimbre.assign(size_t(count)*rows,{0,0,0});
        for(int row=0;row<rows;++row) std::copy_n(timbre.begin()+size_t(row)*width,std::min(width,count),nextTimbre.begin()+size_t(row)*count);
    }
    for(int row=0;row<rows;++row) std::copy_n(energy.begin()+size_t(row)*width,std::min(width,count),next.begin()+size_t(row)*count);
    width=count;energy=std::move(next);timbre=std::move(nextTimbre);
}
void Spectrogram::truncateAfter(int cut) {
    if(cut>=lengthSamples) return;
    lengthSamples=std::clamp(cut,0,lengthSamples);
    if(sourcePcm) sourceEnd=int(std::min<long long>(sourceEnd,static_cast<long long>(sourceOffset)+lengthSamples));
    resizeWidth(int(std::ceil(seconds()*columnsPerSecond))+1);
    for(int x=0;x<width;++x) if(float(x)/columnsPerSecond>=seconds())
        for(int row=0;row<rows;++row) {energy[size_t(row)*width+x]=0;if(!timbre.empty()) timbre[size_t(row)*width+x]={0,0,0};}
    if(reference) {
        auto next=std::make_shared<SpectralReference>();next->width=width;next->energy.resize(energy.size());
        for(int row=0;row<rows;++row) for(int x=0;x<width;++x)
            next->energy[size_t(row)*width+x]=float(x)/columnsPerSecond<seconds()?reference->at(x,row):0;
        reference=std::move(next);
    }
}
void Spectrogram::truncateBefore(int cut) {
    cut=std::clamp(cut,0,lengthSamples);if(!cut) return;
    Spectrogram next;next.lengthSamples=lengthSamples-cut;
    next.resizeWidth(int(std::ceil(next.seconds()*columnsPerSecond))+1);
    float offset=float(cut)/sampleRate*columnsPerSecond;
    for(int row=0;row<rows;++row) for(int x=0;x<next.width;++x)
        next.energy[size_t(row)*next.width+x]=next.lengthSamples?sample(x+offset,row):0.0f;
    if(!timbre.empty()) {
        next.timbre.resize(next.energy.size());
        for(int row=0;row<rows;++row) for(int x=0;x<next.width;++x)
            next.timbre[size_t(row)*next.width+x]=next.lengthSamples?sampleColor(x+offset,row):WaveMix{0,0,0};
    }
    next.sourcePcm=sourcePcm;next.sourceOffset=sourceOffset+cut;next.sourceEnd=sourceEnd;
    if(reference) {
        auto baseline=std::make_shared<SpectralReference>();baseline->width=next.width;baseline->energy.resize(next.energy.size());
        for(int row=0;row<rows;++row) for(int x=0;x<next.width;++x)
            baseline->energy[size_t(row)*next.width+x]=next.lengthSamples?reference->sample(x+offset,row):0;
        next.reference=std::move(baseline);
    }
    if(!next.timbre.empty() && next.reference && next.sourcePcm) {
        // Interpolating across an erased/imported boundary can cancel the
        // signed amplitude delta; keep interpolated color inside the remainder.
        for(int row=0;row<rows;++row) for(int x=0;x<next.width;++x) {
            auto& density=next.timbre[size_t(row)*next.width+x];
            float amplitude=next.paintedAt(x,row),peak=std::max({density.r,density.g,density.b});
            if(amplitude<=0) density={0,0,0};
            else if(peak>amplitude) density=density.scaled(amplitude/peak);
        }
    }
    *this=std::move(next);
}
void Spectrogram::stamp(float x, float y, float w, float h, float r, float soft, float p, bool erase, float bottomRow, float topRow,float timeStart,float timeSpan,WaveMix paint) {
    BrushRaster raster(x,y,w,h,r,soft,p,bottomRow,topRow,timeStart,timeSpan);
    if(!erase && raster.pressure<minimumEnergy) return;
    if(!erase && raster.pressure>0 && raster.x1>=width) {
        constexpr int block=192;
        auto required=static_cast<long long>(raster.x1)+1;
        auto grown=((required+block-1)/block)*block;
        resizeWidth(int(std::min(grown,static_cast<long long>(std::numeric_limits<int>::max()))));
    }
    raster.x1=std::min(raster.x1,width-1);
    if(!erase && (paint.r>0 || paint.g>0)) enableColor();
    raster.visit([&](int col,int row,float opacity) {
        float& v = energy[size_t(row)*width+col];
        float previous=v;
        // Max compositing preserves pressure regardless of event rate or slow strokes.
        v=compositeBrush(v,opacity,erase);
        if(!timbre.empty() && (erase?opacity>0:opacity>=minimumEnergy)) {
            auto& density=timbre[size_t(row)*width+col];
            density=blendColor(density,previous,v,opacity,paint,erase,col,row);
        }
        if(!erase && raster.pressure>0 && v>0) lengthSamples=std::max(lengthSamples,int(std::ceil(float(col)/columnsPerSecond*sampleRate))+1);
    });
}
std::vector<float> synthesize(const Spectrogram& image,ImportControl* control) {
    if(control) {control->checkpoint();control->phase=ImportPhase::Rendering;control->report(.85f);}
    const int count = image.lengthSamples;
    bool imported=image.sourcePcm && image.reference;
    auto edits=imported?inspectImportedEdits(image,control):ImportedEdits{};
    std::vector<float> out=imported?renderImportedSource(image,edits.reductions,control):std::vector<float>(count,0.0f);
    if(imported && !edits.additions) {
        if(control) {control->checkpoint();control->report(1);control->phase=ImportPhase::Complete;}
        return out;
    }
    for (int row=0; row<Spectrogram::rows; ++row) {
        if(control) {control->checkpoint();control->report((imported?.94f:.85f)+(imported?.04f:.13f)*row/Spectrogram::rows);}
        bool active=false;
        for(int x=0; x<image.width; ++x) {
            float baseline=imported?image.reference->at(x,row):0;
            if(image.at(x,row)>baseline) {active=true;break;}
        }
        if (!active) continue;
        bool colored=false;
        if(!image.timbre.empty()) for(int x=0;x<image.width;++x) {
            auto mix=image.colorAt(x,row);
            if(mix.r>0 || mix.g>0) {colored=true;break;}
        }
        const auto* bank=colored?&WaveOscillator::instance():nullptr;
        int level=WaveOscillator::levelFor(Spectrogram::frequency(row));
        double cycle=imported?std::fmod(Spectrogram::frequency(row)*image.sourceOffset/Spectrogram::sampleRate,1.0):0;
        double cycleStep=Spectrogram::frequency(row)/Spectrogram::sampleRate;
        const double step = 2*std::numbers::pi*Spectrogram::frequency(row)/Spectrogram::sampleRate;
        // Oscillator recurrence avoids a sin() call per bin per sample.
        const double cs=std::cos(step), sn=std::sin(step);
        double phase=imported?step*image.sourceOffset:0;
        double s=std::sin(phase),c=std::cos(phase);
        for(int i=0; i<count; ++i) {
            if(control && (i&4095)==0) control->checkpoint();
            float t=float(i)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate;
            float a=image.sample(t,row);
            if(imported) a=std::max(0.0f,a-image.reference->sample(t,row));
            float wave=colored?bank->sample(image.sampleColor(t,row),float(cycle),float(s),level):float(s);
            out[i] += wave*a*0.035f;
            if(colored) {cycle+=cycleStep;if(cycle>=1) cycle-=1;}
            double next=s*cs+c*sn; c=c*cs-s*sn; s=next;
        }
    }
    for(int i=0;i<count;++i) {
        if(control && (i&4095)==0) {control->checkpoint();control->report(.98f+.02f*float(i)/std::max(count,1));}
        // 5 ms clip-edge fades and a fixed soft limiter; no pressure-destroying normalization.
        float fade=std::min({1.0f,float(i)/(0.005f*Spectrogram::sampleRate),float(count-1-i)/(0.005f*Spectrogram::sampleRate)});
        out[i]=imported?std::clamp(out[i],-1.0f,1.0f):std::tanh(out[i])*fade;
    }
    if(control) {control->checkpoint();control->report(1);control->phase=ImportPhase::Complete;}
    return out;
}
} // namespace drawdaw
