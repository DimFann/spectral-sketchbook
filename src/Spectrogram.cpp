#include "Spectrogram.h"
#include "BrushShape.h"
#include "BrushRaster.h"
#include "ImportControl.h"
#include "ImportedSynthesis.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace drawdaw {
double Spectrogram::frequency(double row) {
    return std::min(20000.0,440.0 * std::exp2((lowMidi + row * 0.25 - 69.0)/12.0));
}
void Spectrogram::clear() {
    std::fill(energy.begin(), energy.end(), 0.0f);
    sourcePcm.reset();reference.reset();sourceOffset=0;sourceEnd=0;
}
float Spectrogram::sample(float column,int row) const {
    if(column<0 || column>=width) return 0;
    int x=int(column);return std::lerp(at(x,row),at(x+1,row),column-x);
}
void Spectrogram::resizeWidth(int count) {
    count=std::max(1,count);if(count==width) return;
    std::vector<float> next(size_t(count)*rows,0.0f);
    for(int row=0;row<rows;++row) std::copy_n(energy.begin()+size_t(row)*width,std::min(width,count),next.begin()+size_t(row)*count);
    width=count;energy=std::move(next);
}
void Spectrogram::truncateAfter(int cut) {
    if(cut>=lengthSamples) return;
    lengthSamples=std::clamp(cut,0,lengthSamples);
    if(sourcePcm) sourceEnd=int(std::min<long long>(sourceEnd,static_cast<long long>(sourceOffset)+lengthSamples));
    resizeWidth(int(std::ceil(seconds()*columnsPerSecond))+1);
    for(int x=0;x<width;++x) if(float(x)/columnsPerSecond>=seconds())
        for(int row=0;row<rows;++row) energy[size_t(row)*width+x]=0;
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
    next.sourcePcm=sourcePcm;next.sourceOffset=sourceOffset+cut;next.sourceEnd=sourceEnd;
    if(reference) {
        auto baseline=std::make_shared<SpectralReference>();baseline->width=next.width;baseline->energy.resize(next.energy.size());
        for(int row=0;row<rows;++row) for(int x=0;x<next.width;++x)
            baseline->energy[size_t(row)*next.width+x]=next.lengthSamples?reference->sample(x+offset,row):0;
        next.reference=std::move(baseline);
    }
    *this=std::move(next);
}
void Spectrogram::stamp(float x, float y, float w, float h, float r, float soft, float p, bool erase, float bottomRow, float topRow,float timeStart,float timeSpan) {
    BrushRaster raster(x,y,w,h,r,soft,p,bottomRow,topRow,timeStart,timeSpan);
    if(!erase && raster.pressure<minimumEnergy) return;
    if(!erase && raster.pressure>0 && raster.x1>=width) resizeWidth(raster.x1+1);
    raster.x1=std::min(raster.x1,width-1);
    raster.visit([&](int col,int row,float opacity) {
        float& v = energy[size_t(row)*width+col];
        // Max compositing preserves pressure regardless of event rate or slow strokes.
        v=compositeBrush(v,opacity,erase);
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
            out[i] += float(s)*a*0.035f;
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
