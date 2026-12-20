#include "Spectrogram.h"
#include "SynthesisCache.h"
#include "BrushShape.h"
#include "BrushRaster.h"
#include "ImportControl.h"
#include "ImportedSynthesis.h"
#include "WaveOscillator.h"
#include "Fft.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <cstring>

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
    strokes.reset();
    energy.reset(width,rowCount(),0.0f);
    timbre.clear();retainedGain.clear();phaseSeeds.clear();phaseRows.clear();
    sourcePcm.reset();sourceRightPcm.reset();reference.reset();sourceOffset=0;sourceEnd=0;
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
    timbre.reset(width,rowCount(),{0,0,0});
}
WaveMix Spectrogram::blendColor(WaveMix existing,float previous,float next,float opacity,WaveMix paint,bool erase,int x,int row,float oldRetained,float newRetained) const {
    if(oldRetained<0) oldRetained=retainedAt(x,row);
    if(newRetained<0) newRetained=retainedAfter(oldRetained,previous,next,opacity,erase);
    return compositeWave(existing,std::max(0.0f,previous-oldRetained),std::max(0.0f,next-newRetained),opacity,paint,erase);
}
bool Spectrogram::operator==(const Spectrogram& other) const {
    if(spectralMode!=other.spectralMode || instrumentMode!=other.instrumentMode || layers!=other.layers || layerName!=other.layerName || layerGain!=other.layerGain || muted!=other.muted || visible!=other.visible || phaseSeed!=other.phaseSeed) return false;
    if(retainedGain!=other.retainedGain) return false;
    if(phaseSeeds!=other.phaseSeeds || phaseRows!=other.phaseRows) return false;
    if(width!=other.width || lengthSamples!=other.lengthSamples || energy!=other.energy ||
       sourceOffset!=other.sourceOffset || sourceEnd!=other.sourceEnd) return false;
    if(sourcePcm!=other.sourcePcm && (!sourcePcm || !other.sourcePcm || *sourcePcm!=*other.sourcePcm)) return false;
    if(sourceRightPcm!=other.sourceRightPcm && (!sourceRightPcm || !other.sourceRightPcm || *sourceRightPcm!=*other.sourceRightPcm)) return false;
    if(reference!=other.reference && (!reference || !other.reference || reference->width!=other.reference->width ||
       reference->energy!=other.reference->energy || reference->colors!=other.reference->colors || reference->gray!=other.reference->gray)) return false;
    if(timbre.empty() && other.timbre.empty()) return true;
    if(timbre.shares(other.timbre)) return true;
    for(int row=0;row<rowCount();++row) for(int x=0;x<width;++x) if(colorAt(x,row)!=other.colorAt(x,row)) return false;
    return true;
}
bool Spectrogram::sameSnapshot(const Spectrogram& other) const {
    if(width!=other.width || lengthSamples!=other.lengthSamples || spectralMode!=other.spectralMode || instrumentMode!=other.instrumentMode || layerName!=other.layerName ||
       layerGain!=other.layerGain || muted!=other.muted || visible!=other.visible || phaseSeed!=other.phaseSeed ||
       sourcePcm!=other.sourcePcm || sourceRightPcm!=other.sourceRightPcm || reference!=other.reference || sourceOffset!=other.sourceOffset || sourceEnd!=other.sourceEnd ||
       !energy.shares(other.energy) || !retainedGain.shares(other.retainedGain) || !timbre.shares(other.timbre) || !phaseSeeds.shares(other.phaseSeeds) || !phaseRows.shares(other.phaseRows) || layers.size()!=other.layers.size()) return false;
    for(size_t i=0;i<layers.size();++i) if(!layers[i].sameSnapshot(other.layers[i])) return false;
    return true;
}
size_t Spectrogram::retainedBytesComparedTo(const Spectrogram& next) const {
    size_t bytes=sizeof(Spectrogram)+energy.retainedBytesComparedTo(next.energy)+retainedGain.retainedBytesComparedTo(next.retainedGain)+timbre.retainedBytesComparedTo(next.timbre)+
        phaseSeeds.retainedBytesComparedTo(next.phaseSeeds)+phaseRows.retainedBytesComparedTo(next.phaseRows);
    if(strokes && strokes!=next.strokes) bytes+=sizeof(StrokeOperation)+strokes->values.size()*sizeof(double)+strokes->inputs.size()*sizeof(StrokeSource);
    if(sourcePcm && sourcePcm!=next.sourcePcm) bytes+=sourcePcm->size()*sizeof(float);
    if(sourceRightPcm && sourceRightPcm!=next.sourceRightPcm) bytes+=sourceRightPcm->size()*sizeof(float);
    if(reference && reference!=next.reference) bytes+=reference->energy.size()*sizeof(float)+reference->colors.size()*sizeof(WaveMix)+reference->gray.size()*sizeof(float);
    for(size_t i=0;i<layers.size();++i) bytes+=layers[i].retainedBytesComparedTo(i<next.layers.size()?next.layers[i]:Spectrogram{});
    return bytes;
}
void Spectrogram::resizeWidth(int count) {
    count=std::max(1,count);
    // Vector-backed converted/imported payloads start in linear storage. Lay
    // them out at the OLD stride before changing width, or rows are misplaced.
    energy.reshape(width,rowCount());
    if(!timbre.empty()) timbre.reshape(width,rowCount());
    if(!retainedGain.empty()) retainedGain.reshape(width,rowCount());
    if(!phaseSeeds.empty()) phaseSeeds.reshape(width,rowCount());
    if(!phaseRows.empty()) phaseRows.reshape(width,rowCount());
    if(count==width) return;
    energy.reshape(count,rowCount());
    if(!timbre.empty()) timbre.reshape(count,rowCount());
    if(!retainedGain.empty()) retainedGain.reshape(count,rowCount());
    if(!phaseSeeds.empty()) phaseSeeds.reshape(count,rowCount());
    if(!phaseRows.empty()) phaseRows.reshape(count,rowCount());
    width=count;
}
void Spectrogram::truncateAfter(int cut) {
    for(auto& l:layers) l.truncateAfter(cut);
    StrokeRecording record(*this,StrokeOp::Tail,{double(cut)});
    if(cut>=lengthSamples) return;
    lengthSamples=std::clamp(cut,0,lengthSamples);
    if(sourcePcm) sourceEnd=int(std::min<long long>(sourceEnd,static_cast<long long>(sourceOffset)+lengthSamples));
    resizeWidth(int(std::ceil(seconds()*columnsPerSecond))+1);
    for(int x=0;x<width;++x) if(float(x)/columnsPerSecond>=seconds())
        for(int row=0;row<rowCount();++row) {energy[size_t(row)*width+x]=0;if(!timbre.empty()) timbre[size_t(row)*width+x]={0,0,0};}
    if(reference) {
        auto next=std::make_shared<SpectralReference>();next->width=width;next->energy.resize(energy.size());
        for(int row=0;row<rowCount();++row) for(int x=0;x<width;++x)
            next->energy[size_t(row)*width+x]=float(x)/columnsPerSecond<seconds()?reference->at(x,row):0;
        if(!reference->colors.empty()) {
            next->colors.resize(next->energy.size(),WaveMix{0,0,0});next->gray.resize(next->energy.size());
            for(int row=0;row<rowCount();++row) for(int x=0;x<width;++x) if(float(x)/columnsPerSecond<seconds()) {
                next->colors[size_t(row)*width+x]=reference->colorAt(x,row);next->gray[size_t(row)*width+x]=reference->grayAt(x,row);
            }
        }
        reference=std::move(next);
    }
}
void Spectrogram::truncateBefore(int cut) {
    cut=std::clamp(cut,0,mixedLength());if(!cut) return;
    // Children have their own procedural roots.
    for(auto& l:layers) l.truncateBefore(cut);
    StrokeRecording record(*this,StrokeOp::Head,{double(cut)});
    Spectrogram next;next.spectralMode=spectralMode;next.instrumentMode=instrumentMode;next.lengthSamples=std::max(0,lengthSamples-cut);
    next.layers=std::move(layers);next.selectedLayer=selectedLayer;
    next.layerIdentity=layerIdentity;next.layerName=layerName;next.layerGain=layerGain;next.muted=muted;next.visible=visible;next.phaseSeed=phaseSeed;
    next.resizeWidth(int(std::ceil(next.seconds()*columnsPerSecond))+1);
    float offset=float(cut)/sampleRate*columnsPerSecond;
    for(int row=0;row<rowCount();++row) for(int x=0;x<next.width;++x)
        next.energy[size_t(row)*next.width+x]=next.lengthSamples?sample(x+offset,row):0.0f;
    if(!timbre.empty()) {
        next.timbre.resize(next.energy.size());
        for(int row=0;row<rowCount();++row) for(int x=0;x<next.width;++x)
            next.timbre[size_t(row)*next.width+x]=next.lengthSamples?sampleColor(x+offset,row):WaveMix{0,0,0};
    }
    if(!phaseSeeds.empty()) {
        next.phaseSeeds.resize(next.energy.size());
        for(int row=0;row<rowCount();++row) for(int x=0;x<next.width;++x)
            next.phaseSeeds[size_t(row)*next.width+x]=seedAt(int(std::round(x+offset)),row);
    }
    if(!phaseRows.empty()) {
        next.phaseRows.resize(next.energy.size());
        for(int row=0;row<rowCount();++row) for(int x=0;x<next.width;++x)
            next.phaseRows[size_t(row)*next.width+x]=uint32_t(phaseRowAt(int(std::round(x+offset)),row));
    }
    next.sourcePcm=sourcePcm;next.sourceRightPcm=sourceRightPcm;next.sourceOffset=sourceOffset+cut;next.sourceEnd=sourceEnd;
    if(reference) {
        auto baseline=std::make_shared<SpectralReference>();baseline->width=next.width;baseline->energy.resize(next.energy.size());
        for(int row=0;row<rowCount();++row) for(int x=0;x<next.width;++x)
            baseline->energy[size_t(row)*next.width+x]=next.lengthSamples?reference->sample(x+offset,row):0;
        if(!reference->colors.empty()) {
            baseline->colors.resize(baseline->energy.size(),WaveMix{0,0,0});baseline->gray.resize(baseline->energy.size());
            for(int row=0;row<rowCount();++row) for(int x=0;x<next.width;++x) if(next.lengthSamples) {
                baseline->colors[size_t(row)*next.width+x]=reference->sampleColor(x+offset,row);
                baseline->gray[size_t(row)*next.width+x]=reference->sampleGray(x+offset,row);
            }
        }
        next.reference=std::move(baseline);
    }
    if(!retainedGain.empty() && next.reference && next.sourcePcm) {
        next.retainedGain.reset(next.width,next.rowCount(),-1);
        for(int row=0;row<next.rowCount();++row) for(int x=0;x<next.width;++x) {
            float base=next.reference->at(x,row),kept=next.lengthSamples?sampleRetained(x+offset,row):0;
            next.retainedGain[size_t(row)*next.width+x]=base>0?std::clamp(kept/base,0.0f,1.0f):0;
        }
    }
    if(!next.timbre.empty() && next.reference && next.sourcePcm) {
        // Interpolating across an erased/imported boundary can cancel the
        // signed amplitude delta; keep interpolated color inside the remainder.
        for(int row=0;row<rowCount();++row) for(int x=0;x<next.width;++x) {
            auto& density=next.timbre[size_t(row)*next.width+x];
            float amplitude=next.paintedAt(x,row),peak=std::max({density.r,density.g,density.b,density.triangleDensity});
            if(amplitude<=0) density={0,0,0};
            else if(peak>amplitude) density=density.scaled(amplitude/peak);
        }
    }
    *this=std::move(next);
}
bool Spectrogram::stamp(float x, float y, float w, float h, float r, float soft, float p, bool erase, float bottomRow, float topRow,float timeStart,float timeSpan,WaveMix paint,uint32_t strokeSeed) {
    if(w<=0 || h<=0 || topRow<=bottomRow || timeSpan<=0 || r<=0) return false;
    return stampProject(timeStart+x/w*timeSpan,topRow-y/h*(topRow-bottomRow),r/w*timeSpan,r/h*(topRow-bottomRow),soft,p,erase,paint,strokeSeed);
}
bool Spectrogram::stampProject(float seconds,float row,float timeRadius,float pitchRadius,float soft,float p,bool erase,WaveMix paint,uint32_t strokeSeed) {
    StrokeRecording record(*this,StrokeOp::Stamp,{seconds,row,timeRadius,pitchRadius,soft,p,double(erase),paint.r,paint.g,paint.b,paint.left,paint.right,paint.triangleDensity,double(strokeSeed)});
    if(spectralMode) paint={0,0,1,paint.left,paint.right};
    BrushRaster raster(seconds,row,timeRadius,pitchRadius,soft,p,rowCount());
    if(!erase && raster.pressure<minimumEnergy) return false;
    bool changed=false;int previousWidth=width,previousLength=lengthSamples;
    if(!erase && raster.pressure>0 && raster.x1>=width) {
        constexpr int block=192;
        auto required=static_cast<long long>(raster.x1)+1;
        auto grown=((required+block-1)/block)*block;
        resizeWidth(int(std::min(grown,static_cast<long long>(std::numeric_limits<int>::max()))));
    }
    raster.x1=std::min(raster.x1,width-1);
    bool coloredPaint=!erase && (paint.r>0 || paint.g>0 || paint.left>0 || paint.right>0 || paint.triangleDensity>=0);
    raster.visitIf([&](int col,int row) {return !erase || at(col,row)>0;},[&](int col,int row,float opacity) {
        size_t index=size_t(row)*width+col;
        float previous=at(col,row),v=previous,oldRetained=retainedAt(col,row);auto previousColor=colorAt(col,row);
        // Max compositing preserves pressure regardless of event rate or slow strokes.
        v=compositeBrush(v,opacity,erase);changed|=v!=previous;
        float newRetained=retainedAfter(oldRetained,previous,v,opacity,erase);
        const auto& gains=retainedGain;
        float oldGain=gains.empty()?-1:gains[index];
        bool freezeLegacy=v!=previous && oldGain<0;
        if(sourcePcm && reference && reference->at(col,row)>0 && (newRetained!=oldRetained || freezeLegacy) && (erase?opacity>0:opacity>=minimumEnergy)) {
            float gain=std::clamp(newRetained/reference->at(col,row),0.0f,1.0f);
            if(retainedGain.empty()) retainedGain.reset(width,rowCount(),-1);
            if(oldGain!=gain) {retainedGain[index]=gain;changed=true;}
        }
        if(v!=previous) energy[index]=v;
        if((!timbre.empty() || coloredPaint) && (erase?opacity>0:opacity>=minimumEnergy)) {
            auto next=blendColor(previousColor,previous,v,opacity,paint,erase,col,row,oldRetained,newRetained);
            if(previousColor!=next) {changed=true;if(timbre.empty()) enableColor();timbre[index]=next;}
        }
        if(!erase && opacity>=minimumEnergy && paintedAt(col,row)>0 && (opacity>=previous || previousColor!=colorAt(col,row))) {
            if(phaseSeeds.empty() && strokeSeed!=phaseSeed) phaseSeeds.reset(width,rowCount(),phaseSeed);
            if(!phaseSeeds.empty() && seedAt(col,row)!=strokeSeed) {changed=true;phaseSeeds[index]=strokeSeed;}
            if(!phaseRows.empty()) {auto& origin=phaseRows[size_t(row)*width+col];changed|=origin!=uint32_t(row);origin=uint32_t(row);}
        }
        if(!erase && raster.pressure>0 && v>0) lengthSamples=std::max(lengthSamples,int(std::ceil(float(col)/columnsPerSecond*sampleRate))+1);
    });
    return changed || width!=previousWidth || lengthSamples!=previousLength;
}
void Spectrogram::setSpectralMode(bool enabled,ImportControl* control) {
    setDrawingMode(enabled?1:0,control);
}
void Spectrogram::setDrawingMode(int mode,ImportControl* control) {
    if(control) {control->checkpoint();control->phase=ImportPhase::Rendering;}
    if(drawingMode()==mode) return;
    StrokeRecording record(*this,StrokeOp::Mode,{double(mode)});
    const bool enabled=mode==1;
    const auto& existingEnergy=energy;
    if(!reference && std::none_of(existingEnergy.begin(),existingEnergy.end(),[](float value) {return value>0;})) {
        spectralMode=enabled;instrumentMode=mode==2;energy.assign(size_t(width)*rowCount(),0);retainedGain.clear();timbre.clear();phaseSeeds.clear();phaseRows.clear();return;
    }
    const bool oldMode=spectralMode;
    const int oldRows=rowCount(),newRows=enabled?spectrumRows:rows;
    auto oldRow=[&](double hz) {return oldMode?std::clamp(hz/spectrumBinHz,0.0,double(oldRows-1)):rowForFrequency(std::max(hz,minFrequency));};
    auto convert=[&](const auto& source,int sourceWidth) {
        if(oldMode==enabled) return std::vector<float>(source.begin(),source.end());
        std::vector<float> target(size_t(newRows)*sourceWidth,0);
        for(int row=enabled?1:0;row<newRows;++row) {
            if(control) control->checkpoint();
            double low=enabled?(row-.5)*spectrumBinHz:frequency(std::max(0.0,row-.5));
            double high=enabled?(row+.5)*spectrumBinHz:frequency(std::min(double(rows-1),row+.5));
            int first=std::clamp(int(std::floor(oldRow(low))),0,oldRows-1);
            int last=std::clamp(int(std::ceil(oldRow(high))),0,oldRows-1);
            for(int r=first;r<=last;++r) for(int x=0;x<sourceWidth;++x)
                target[size_t(row)*sourceWidth+x]=std::max(target[size_t(row)*sourceWidth+x],source[size_t(r)*sourceWidth+x]);
        }
        return target;
    };
    // Preserve the rendered signal before changing the painting model. Only
    // additions after this conversion are synthesized using the new model.
    bool retained=sourcePcm && reference;
    auto edits=retained?inspectImportedEdits(*this,control):ImportedEdits{};
    auto preserved=retained && !edits.additions && !edits.reductions?sourcePcm:
        std::make_shared<const std::vector<float>>(synthesizeLayer(*this,control,-1));
    auto preservedRight=!hasStereo()?nullptr:retained && !edits.additions && !edits.reductions?sourceRightPcm:
        std::make_shared<const std::vector<float>>(synthesizeLayer(*this,control,1));
    if(preservedRight && *preservedRight==*preserved) preservedRight.reset();
    if(control) {control->checkpoint();control->phase=ImportPhase::Analyzing;}
    int preservedOffset=retained && !edits.additions && !edits.reductions?sourceOffset:0;
    int preservedEnd=retained && !edits.additions && !edits.reductions?sourceEnd:lengthSamples;
    bool colored=!retained || !timbre.empty() || (reference && !reference->colors.empty());
    std::vector<WaveMix> canvasColors;
    std::vector<float> canvasGray;
    if(colored) {
        canvasColors.resize(energy.size());canvasGray.resize(energy.size());
        for(int row=0;row<oldRows;++row) for(int x=0;x<width;++x) {
            if(control && x==0) control->checkpoint();
            float base=retained?reference->at(x,row):0;
            float ratio=base>0?retainedAt(x,row)/base:0;
            auto added=colorAt(x,row),original=retained?reference->colorAt(x,row).scaled(ratio):WaveMix{0,0,0};
            canvasColors[size_t(row)*width+x]=WaveMix::add(added,original);
            canvasGray[size_t(row)*width+x]=retained?reference->grayAt(x,row)*ratio:0;
        }
    }
    auto converted=convert(energy,width);
    auto baseline=std::make_shared<SpectralReference>();baseline->width=width;baseline->energy=converted;
    if(colored) {
        baseline->colors.resize(converted.size());baseline->gray=convert(canvasGray,width);
        bool explicitColors=std::any_of(canvasColors.begin(),canvasColors.end(),[](WaveMix c) {return c.triangleDensity>=0;});
        if(explicitColors) {for(auto& c:canvasColors) c=c.explicitDensities();for(auto& c:baseline->colors) c.triangleDensity=0;}
        for(int channel=0;channel<(explicitColors?4:3);++channel) {
            if(control) control->checkpoint();
            std::vector<float> component(canvasColors.size());
            for(size_t i=0;i<component.size();++i) component[i]=channel==0?canvasColors[i].r:channel==1?canvasColors[i].g:channel==2?canvasColors[i].b:canvasColors[i].triangleDensity;
            auto values=convert(component,width);
            for(size_t i=0;i<values.size();++i) {
                if(channel==0) baseline->colors[i].r=values[i];else if(channel==1) baseline->colors[i].g=values[i];else if(channel==2) baseline->colors[i].b=values[i];else baseline->colors[i].triangleDensity=values[i];
            }
        }
    }
    if(colored) {
        for(int row=enabled?1:0;row<newRows;++row) {
            if(control) control->checkpoint();
            double low=enabled?(row-.5)*spectrumBinHz:frequency(std::max(0.0,row-.5));
            double high=enabled?(row+.5)*spectrumBinHz:frequency(std::min(double(rows-1),row+.5));
            int first=std::clamp(int(std::floor(oldRow(low))),0,oldRows-1),last=std::clamp(int(std::ceil(oldRow(high))),0,oldRows-1);
            for(int x=0;x<width;++x) {
                int best=first;for(int r=first+1;r<=last;++r) if(at(x,r)>at(x,best)) best=r;
                auto original=canvasColors[size_t(best)*width+x];auto& target=baseline->colors[size_t(row)*width+x];
                float total=target.total(),pan=original.pan();
                if(original.left+original.right>0) {target.left=total*(1-pan)*.5f;target.right=total*(1+pan)*.5f;}
            }
        }
    }
    if(control) control->checkpoint();
    energy=std::move(converted);retainedGain.clear();timbre.clear();phaseSeed=0;phaseSeeds.clear();phaseRows.clear();spectralMode=enabled;instrumentMode=mode==2;
    sourcePcm=std::move(preserved);sourceRightPcm=std::move(preservedRight);sourceOffset=preservedOffset;sourceEnd=preservedEnd;reference=std::move(baseline);
    if(control) {control->phase=ImportPhase::Complete;control->report(1);}
}
namespace {
void finishRange(const Spectrogram& image,std::vector<float>& out,int first,bool imported,ImportControl* control) {
    int count=image.lengthSamples;
    for(size_t j=0;j<out.size();++j) {
        int i=first+int(j);
        if(control && (i&4095)==0) control->checkpoint();
        float fade=std::min({1.0f,float(i)/(.005f*Spectrogram::sampleRate),float(count-1-i)/(.005f*Spectrogram::sampleRate)});
        out[j]=imported?std::clamp(out[j],-1.0f,1.0f):std::tanh(out[j])*fade;
    }
}
// Magnitude painting uses exact, evenly spaced FFT bins, with no oscillator
// overtones. Global bin phases and overlap-add keep stationary bands stationary.
void renderSpectrum(const Spectrogram& image,std::vector<float>& out,int first,bool imported,ImportControl* control,int channel,bool finalize=true) {
    if(gpuSpectrum(image,out,first,imported,control,channel,finalize)) return;
    constexpr int n=Spectrogram::spectrumSize,hop=256;
    int end=first+int(out.size());
    std::vector<float> window(n);
    for(int i=0;i<n;++i) window[i]=float((.5-.5*std::cos(2*std::numbers::pi*i/n))/(n/(2.0*hop)));
    std::vector<int> active;
    int x0=std::max(0,int((first-n/2)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate)-1);
    int x1=std::min(image.width-1,int((end+n/2)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate)+1);
    for(int row=1;row<image.rowCount();++row) for(int x=x0;x<=x1;++x)
        if(image.paintedAt(x,row)>0) {active.push_back(row);break;}
    std::vector<std::complex<float>> bins(n);
    for(int center=int(std::floor(double(first-n/2)/hop))*hop;center<end+n/2;center+=hop) {
        if(control) control->checkpoint();
        float column=float(center)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate;
        std::fill(bins.begin(),bins.end(),std::complex<float>{});bool any=false;
        for(int row:active) {
            float base=imported?image.sampleRetained(column,row):0;
            float amplitude=std::max(0.0f,image.sample(column,row)-base)*.035f;
            if(channel) amplitude*=image.sampleColor(column,row).channelGain(channel);
            if(amplitude<=0) continue;
            double phase=2*std::numbers::pi*(double(row)*(double(center)-n/2+(imported?image.sourceOffset:0))/n+Spectrogram::rowPhase(row,image.phaseSeed));
            std::complex<float> rotation{1,0};
            if(!image.phaseSeeds.empty()) {
                int x=int(std::floor(column));float fraction=column-x;
                float a=image.paintedAt(x,row)*(1-fraction),b=image.paintedAt(x+1,row)*fraction;
                if(a+b>0) rotation=(a*std::polar(1.0f,float(2*std::numbers::pi*image.phaseAt(x,row)))+
                    b*std::polar(1.0f,float(2*std::numbers::pi*image.phaseAt(x+1,row))))/(a+b);
                phase-=2*std::numbers::pi*Spectrogram::rowPhase(row,image.phaseSeed);
            }
            if(row==n/2) bins[row]={amplitude*n*(image.phaseSeeds.empty()?float(std::cos(phase)):(std::polar(1.0f,float(phase))*rotation).real()),0};
            else {bins[row]=std::polar(amplitude*n*.5f,float(std::remainder(phase-std::numbers::pi/2,2*std::numbers::pi)))*rotation;bins[n-row]=std::conj(bins[row]);}
            any=true;
        }
        if(!any) continue;
        fft(bins,true);
        int lo=std::max(first,center-n/2),hi=std::min(end,center+n/2);
        for(int i=lo;i<hi;++i) out[size_t(i-first)]+=bins[i-center+n/2].real()*window[i-center+n/2];
    }
    if(finalize) finishRange(image,out,first,imported,control);
}
}
namespace {
void renderTones(const Spectrogram& image,std::vector<float>& out,int first,bool imported,ImportControl* control,int channel,bool finalize=true) {
    if(!image.spectralMode && gpuNotes(image,out,first,imported,control,channel,finalize)) return;
    if(image.spectralMode) {renderSpectrum(image,out,first,imported,control,channel,finalize);return;}
    const int count=image.lengthSamples,end=first+int(out.size());
    const int firstColumn=std::max(0,int(float(first)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate)-1);
    const int lastColumn=std::min(image.width-1,int(float(end)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate)+1);
    // Compile only the requested time span of one row at a time. These small
    // contiguous envelopes are disposable working memory, never project data.
    std::vector<float> energy(size_t(image.width)+1,0),retained(imported?size_t(image.width)+1:0,0);
    std::vector<WaveMix> colors(size_t(image.width)+1,WaveMix{0,0,0});
    struct Rotation {double sine,cosine,cycle;};
    std::vector<Rotation> rotations(image.phaseSeeds.empty()?0:size_t(image.width)+1);
    double panErrorBudget=.000001; // Conservative pre-limiter sum across rows.
    for (int row=0; row<Spectrogram::rows; ++row) {
        if(control) {control->checkpoint();control->report((imported?.94f:.85f)+(imported?.04f:.13f)*row/Spectrogram::rows);}
        int activeFirst=lastColumn+1,activeLast=-1;float peak=0;
        for(int x=firstColumn; x<=lastColumn; ++x) {
            float baseline=imported?image.retainedAt(x,row):0;
            energy[x]=image.at(x,row);if(imported) retained[x]=baseline;
            if(energy[x]>baseline) {activeFirst=std::min(activeFirst,x);activeLast=x;peak=std::max(peak,energy[x]-baseline);}
        }
        if(activeLast<0) continue;
        int rowFirst=int(std::clamp(std::floor(double(activeFirst-1)/Spectrogram::columnsPerSecond*Spectrogram::sampleRate)-2,double(first),double(end)));
        int rowEnd=int(std::clamp(std::ceil(double(activeLast+1)/Spectrogram::columnsPerSecond*Spectrogram::sampleRate)+2,double(first),double(end)));
        bool colored=false,panned=false,havePan=false;float minPan=1,maxPan=-1;
        for(int x=firstColumn;!image.timbre.empty() && x<=lastColumn;++x) {
            auto mix=image.colorAt(x,row);colors[x]=mix;
            colored|=mix.r>0 || mix.g>0 || mix.triangleDensity>0;panned|=mix.left!=mix.right;
            // Include silent cells with residual densities, and implicit center
            // pan, because they can affect interpolation at a stroke boundary.
            if(mix.total()>0 || mix.left+mix.right>0) {
                float pan=mix.pan();minPan=std::min(minPan,pan);maxPan=std::max(maxPan,pan);havePan=true;
            }
        }
        double panError=.035*peak*(double(maxPan-minPan)+4*std::numeric_limits<float>::epsilon());
        bool fixedPan=!imported && rotations.empty() && !colored && channel && panned && havePan &&
            maxPan-minPan<=.0000001f && panError<=panErrorBudget;
        float pan=(minPan+maxPan)*.5f;
        float fixedGain=channel<0?1-std::max(0.0f,pan):1+std::min(0.0f,pan);
        if(fixedPan) panErrorBudget-=panError;
        const auto* bank=colored?&WaveOscillator::instance():nullptr;
        int level=WaveOscillator::levelFor(Spectrogram::frequency(row));
        double offset=double(rowFirst)+(imported?image.sourceOffset:0);
        if(!rotations.empty()) {
            uint32_t lastSeed=0;int lastRow=-1;Rotation last{};bool haveLast=false;
            for(int x=firstColumn;x<=lastColumn;++x) {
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
            int x=int(t);float fraction=t-x;bool inside=t>=0 && t<image.width;
            float a=inside?std::lerp(energy[x],energy[x+1],fraction):0;
            if(imported) a=std::max(0.0f,a-(inside?std::lerp(retained[x],retained[x+1],fraction):0));
            WaveMix mix;
            if(colored || (channel && panned && !fixedPan)) mix=inside?WaveMix::interpolate(colors[x],colors[x+1],fraction):WaveMix{0,0,0};
            if(channel && panned) a*=fixedPan?fixedGain:mix.channelGain(channel);
            float wave=colored?bank->sample(mix,float(cycle),float(s),level):float(s);
            if(!rotations.empty() && a>0) {
                auto painted=[&](int column) {return column>=0 && column<image.width?std::max(0.0f,energy[column]-(imported?retained[column]:0)):0.0f;};
                float left=painted(x)*(1-fraction),right=painted(x+1)*fraction;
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
}
std::vector<float> synthesizeLayer(const Spectrogram& image,ImportControl* control,int channel) {
    if(control) {control->checkpoint();control->phase=ImportPhase::Rendering;control->report(.85f);}
    const int count = image.lengthSamples;
    bool imported=image.sourcePcm && image.reference;
    auto edits=imported?inspectImportedEdits(image,control):ImportedEdits{};
    std::vector<float> out=imported?renderImportedSource(image,edits.reductions,control,channel):std::vector<float>(count,0.0f);
    if(imported && !edits.additions) {
        if(control) {control->checkpoint();control->report(1);control->phase=ImportPhase::Complete;}
        return out;
    }
    renderTones(image,out,0,imported,control,channel);
    if(control) {control->checkpoint();control->report(1);control->phase=ImportPhase::Complete;}
    return out;
}
std::vector<float> synthesize(const Spectrogram& image,ImportControl* control,int channel) {
    auto out=synthesizeLayer(image,control,channel);
    if(image.layers.empty() && image.layerGain==1 && !image.muted) return out;
    if(audioBackend()!=AudioBackend::CPU) {
        std::vector<std::vector<float>> buffers;buffers.push_back(out);
        std::vector<float> gains{image.muted?0:image.layerGain};
        for(const auto& layer:image.layers) {if(control) control->checkpoint();if(layer.muted||layer.layerGain==0) continue;buffers.push_back(synthesizeLayer(layer,control,channel));gains.push_back(layer.layerGain);}
        std::vector<AudioMixInput> inputs;for(size_t i=0;i<buffers.size();++i) inputs.push_back({buffers[i],gains[i]});
        if(gpuMix(inputs,image.mixedLength(),out,control)) return out;
        out.assign(image.mixedLength(),0);for(size_t l=0;l<buffers.size();++l) for(size_t i=0;i<buffers[l].size();++i) out[i]+=buffers[l][i]*gains[l];for(auto& v:out) v=std::clamp(v,-1.0f,1.0f);return out;
    }
    out.resize(image.mixedLength(),0);
    for(auto& value:out) value=image.muted?0:value*image.layerGain;
    for(const auto& layer:image.layers) {
        if(control) control->checkpoint();
        if(layer.muted || layer.layerGain==0) continue;
        auto samples=synthesizeLayer(layer,control,channel);
        for(size_t i=0;i<samples.size();++i) out[i]+=samples[i]*layer.layerGain;
    }
    for(auto& value:out) value=std::clamp(value,-1.0f,1.0f);
    return out;
}
std::vector<float> SynthesisCache::renderLayer(const Spectrogram& image,ImportControl* control) {
    auto revision=audioBackendRevision();if(backendRevision!=revision) {previous.reset();backendRevision=revision;}
    work={};
    const bool imported=image.sourcePcm && image.reference;
    auto remember=[&] {previous=image;previous->layers.clear();};
    if(!previous || previous->phaseSeed!=image.phaseSeed || previous->spectralMode!=image.spectralMode ||
       previous->sourcePcm!=image.sourcePcm || previous->sourceRightPcm!=image.sourceRightPcm ||
       previous->reference!=image.reference || previous->sourceOffset!=image.sourceOffset || previous->sourceEnd!=image.sourceEnd) {
        retainedAudio.clear();mixedAudio.clear();retainedAdditions=false;
        if(imported) {
            auto edits=inspectImportedEdits(image,control);
            retainedAudio=renderImportedSource(image,edits.reductions,control,channel);
            work.retainedSamples=retainedAudio.size();mixedAudio=retainedAudio;retainedAdditions=edits.additions;
            retainedReductions=edits.reductions;retainedPresent=edits.retained;
            if(edits.additions) {renderTones(image,mixedAudio,0,true,control,channel,false);work.toneSamples=mixedAudio.size();}
            audio=mixedAudio;
            if(edits.additions) for(auto& value:audio) value=std::clamp(value,-1.0f,1.0f);
        } else {audio=synthesizeLayer(image,control,channel);work.toneSamples=audio.size();}
        remember();return audio;
    }
    const auto& before=*previous;
    bool sameEnergy=before.energy.shares(image.energy),sameColors=before.timbre.shares(image.timbre);
    bool sameGain=before.retainedGain.shares(image.retainedGain),sameSeeds=before.phaseSeeds.shares(image.phaseSeeds),sameRows=before.phaseRows.shares(image.phaseRows);
    if(before.width==image.width && before.lengthSamples==image.lengthSamples && sameEnergy && sameColors && sameGain && sameSeeds && sameRows) {
        remember();return audio;
    }
    int firstColumn=std::max(before.width,image.width),lastColumn=-1;
    int sourceFirstColumn=firstColumn,sourceLastColumn=-1;
    for(int row=0;row<image.rowCount();++row) {
        if(control) control->checkpoint();
        for(int x=0;x<std::max(before.width,image.width);) {
            // Painting detaches only its touched time pages. Shared pages need
            // neither value reads nor repeated color/phase hash calculations.
            if(before.width==image.width) {
                size_t index=size_t(row)*image.width+x,skip=size_t(image.width-x);
                if(!sameEnergy) skip=std::min(skip,before.energy.sharedSpan(image.energy,index));
                if(!sameColors) skip=std::min(skip,before.timbre.sharedSpan(image.timbre,index));
                if(!sameGain) skip=std::min(skip,before.retainedGain.sharedSpan(image.retainedGain,index));
                if(!sameSeeds) skip=std::min(skip,before.phaseSeeds.sharedSpan(image.phaseSeeds,index));
                if(!sameRows) skip=std::min(skip,before.phaseRows.sharedSpan(image.phaseRows,index));
                if(skip) {x+=int(skip);continue;}
            }
            float oldRetained=before.retainedAt(x,row),newRetained=image.retainedAt(x,row);
            bool sourceChanged=oldRetained!=newRetained;
            bool tonesChanged=before.at(x,row)-oldRetained!=image.at(x,row)-newRetained || before.colorAt(x,row)!=image.colorAt(x,row) ||
                ((before.paintedAt(x,row)>0 || image.paintedAt(x,row)>0) && before.phaseAt(x,row)!=image.phaseAt(x,row));
            if(tonesChanged) {firstColumn=std::min(firstColumn,x);lastColumn=std::max(lastColumn,x);}
            if(sourceChanged) {sourceFirstColumn=std::min(sourceFirstColumn,x);sourceLastColumn=std::max(sourceLastColumn,x);}
            ++x;
        }
    }
    auto interval=[&](int lo,int hi) {
        int first=image.lengthSamples,end=0;
        if(hi>=lo) {
            first=int(std::clamp(std::floor(double(lo-1)/Spectrogram::columnsPerSecond*Spectrogram::sampleRate)-2,0.0,double(image.lengthSamples)));
            end=int(std::clamp(std::ceil(double(hi+1)/Spectrogram::columnsPerSecond*Spectrogram::sampleRate)+2,0.0,double(image.lengthSamples)));
        }
        return std::pair{first,end};
    };
    auto [first,end]=interval(firstColumn,lastColumn);
    auto [sourceFirst,sourceEnd]=interval(sourceFirstColumn,sourceLastColumn);
    if(before.lengthSamples!=image.lengthSamples) {
        int edge=std::max(0,std::min(before.lengthSamples,image.lengthSamples)-Spectrogram::sampleRate/200-2);
        first=std::min(first,edge);end=image.lengthSamples;
        // The retained filter's zero padding and overlap normalization also
        // change near an old/new clip boundary, even without grid edits.
        sourceFirst=std::min(sourceFirst,edge);sourceEnd=image.lengthSamples;
    }
    if(image.spectralMode && end>first) {
        first=std::max(0,first-Spectrogram::spectrumSize/2-512);
        end=std::min(image.lengthSamples,end+Spectrogram::spectrumSize/2+512);
    }
    int toneFirst=first,toneEnd=end;
    if(imported) {
        auto edits=inspectImportedEdits(image,control);
        retainedAudio.resize(image.lengthSamples,0);
        mixedAudio.resize(image.lengthSamples,0);
        // These full-render switches have global meaning: entering/leaving
        // filtering includes tiny pre-existing masks, and erasing the last
        // retained cell silences even source bins outside the analysis grid.
        if(retainedReductions!=edits.reductions || (edits.reductions && retainedPresent!=edits.retained)) {
            sourceFirst=0;sourceEnd=image.lengthSamples;
        }
        retainedReductions=edits.reductions;retainedPresent=edits.retained;
        if(sourceEnd>sourceFirst) {
            constexpr int margin=4096/2+256;
            sourceFirst=std::max(0,sourceFirst-margin);sourceEnd=std::min(image.lengthSamples,sourceEnd+margin);
            auto patch=renderImportedSource(image,edits.reductions,control,channel,sourceFirst,sourceEnd);
            for(size_t i=0;i<patch.size();++i) {
                size_t sample=size_t(sourceFirst)+i;
                mixedAudio[sample]+=patch[i]-retainedAudio[sample];retainedAudio[sample]=patch[i];
            }
            work.retainedSamples=patch.size();first=std::min(first,sourceFirst);end=std::max(end,sourceEnd);
        }
        // Full synthesis skips limiting when there are no painted additions.
        // Crossing that boundary must update the whole mix, including sources
        // above full scale, while ordinary edits remain local.
        if(retainedAdditions!=edits.additions) {first=0;end=image.lengthSamples;}
        retainedAdditions=edits.additions;
        if(!retainedAdditions) mixedAudio=retainedAudio;
        else if(toneEnd>toneFirst) {
            std::vector<float> patch(retainedAudio.begin()+toneFirst,retainedAudio.begin()+toneEnd);
            renderTones(image,patch,toneFirst,true,control,channel,false);work.toneSamples=patch.size();
            std::copy(patch.begin(),patch.end(),mixedAudio.begin()+toneFirst);
        }
    }
    audio.resize(image.lengthSamples,0);
    if(end>first) {
        std::vector<float> patch(size_t(end-first),0);
        if(imported) {
            std::copy(mixedAudio.begin()+first,mixedAudio.begin()+end,patch.begin());
            if(retainedAdditions) for(auto& value:patch) value=std::clamp(value,-1.0f,1.0f);
        } else {renderTones(image,patch,first,false,control,channel);work.toneSamples=patch.size();}
        std::copy(patch.begin(),patch.end(),audio.begin()+first);
    }
    remember();return audio;
}
std::vector<float> SynthesisCache::render(const Spectrogram& image,ImportControl* control) {
    if(control) {control->checkpoint();control->phase=ImportPhase::Rendering;control->report(.85f);}
    auto out=renderLayer(image,control);
    Work total=work;
    layerCaches.resize(image.layers.size());
    if(image.layers.empty() && image.layerGain==1 && !image.muted) {
        if(control) {control->checkpoint();control->report(1);control->phase=ImportPhase::Complete;}
        return out;
    }
    if(audioBackendStatus().resolved==AudioBackend::CPU) {
        out.resize(image.mixedLength(),0);for(auto& value:out) value=image.muted?0:value*image.layerGain;
        for(size_t l=0;l<image.layers.size();++l) {
            if(!layerCaches[l]) layerCaches[l]=std::make_unique<SynthesisCache>(channel);
            const auto& layer=image.layers[l];auto samples=layerCaches[l]->renderLayer(layer,control);
            total.toneSamples+=layerCaches[l]->work.toneSamples;total.retainedSamples+=layerCaches[l]->work.retainedSamples;
            if(!layer.muted) for(size_t i=0;i<samples.size();++i) out[i]+=samples[i]*layer.layerGain;
        }
        for(auto& value:out) value=std::clamp(value,-1.0f,1.0f);
        if(control) {control->checkpoint();control->report(1);control->phase=ImportPhase::Complete;}
        work=total;return out;
    }
    out.resize(image.mixedLength(),0);
    std::vector<std::vector<float>> buffers;buffers.push_back(std::move(out));std::vector<float> gains{image.muted?0:image.layerGain};
    for(size_t l=0;l<image.layers.size();++l) {
        if(!layerCaches[l]) layerCaches[l]=std::make_unique<SynthesisCache>(channel);
        const auto& layer=image.layers[l];auto samples=layerCaches[l]->renderLayer(layer,control);
        total.toneSamples+=layerCaches[l]->work.toneSamples;total.retainedSamples+=layerCaches[l]->work.retainedSamples;
        buffers.push_back(std::move(samples));gains.push_back(layer.muted?0:layer.layerGain);
    }
    std::vector<AudioMixInput> inputs;for(size_t i=0;i<buffers.size();++i) inputs.push_back({buffers[i],gains[i]});
    if(!gpuMix(inputs,image.mixedLength(),out,control)) {
        out.assign(image.mixedLength(),0);for(size_t l=0;l<buffers.size();++l) for(size_t i=0;i<buffers[l].size();++i) out[i]+=buffers[l][i]*gains[l];for(auto& v:out) v=std::clamp(v,-1.0f,1.0f);
    }
    if(control) {control->checkpoint();control->report(1);control->phase=ImportPhase::Complete;}
    work=total;return out;
}
} // namespace drawdaw
