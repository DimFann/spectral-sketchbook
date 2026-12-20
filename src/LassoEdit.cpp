#include "LassoEdit.h"
#include "ImportedSynthesis.h"
#include "Fft.h"
#include <limits>
#include <stdexcept>

namespace drawdaw {
namespace {
void check(ImportControl* control) {if(control) control->checkpoint();}
std::shared_ptr<SpectralReference> emptyReference(const Spectrogram& source) {
    if(!source.reference) return {};
    auto ref=std::make_shared<SpectralReference>();ref->width=source.width;ref->energy.resize(source.energy.size());
    if(!source.reference->colors.empty()) {ref->colors.resize(source.energy.size(),WaveMix{0,0,0});ref->gray.resize(source.energy.size());}
    return ref;
}
// Phase-vocoder frequency mapping keeps retained audio's duration unchanged.
// Notes transpose by musical ratio; Spectrum translates by native FFT-bin Hz.
std::vector<float> transpose(const std::vector<float>& pcm,int shift,bool spectral,ImportControl* control) {
    if(!shift) return pcm;
    std::vector<float> accelerated;
    if(gpuTranspose(pcm,shift,spectral,accelerated,control)) return accelerated;
    constexpr int n=4096,hop=256;constexpr double tau=2*std::numbers::pi;
    double ratio=spectral?1:std::exp2(double(shift)/48),offset=spectral?shift*Spectrogram::spectrumBinHz:0;
    std::vector<float> out(pcm.size()),norm(pcm.size()),window(n);
    std::vector<double> previous(n/2+1),phase(n/2+1);
    std::vector<std::complex<float>> input(n),output(n);
    for(int i=0;i<n;++i) window[i]=.5f-.5f*std::cos(float(tau*i/(n-1)));
    bool first=true;
    for(int center=0;center<int(pcm.size())+n/2;center+=hop) {
        check(control);
        for(int j=0;j<n;++j) {int i=center+j-n/2;input[j]=(i>=0 && i<int(pcm.size())?pcm[size_t(i)]:0)*window[j];}
        fft(input);std::fill(output.begin(),output.end(),std::complex<float>{});
        for(int bin=0;bin<=n/2;++bin) {
            double angle=std::arg(input[bin]),omega=tau*bin/n;
            double deviation=std::remainder(angle-previous[bin]-omega*hop,tau);previous[bin]=angle;
            double target=(omega+(first?0:deviation/hop))*ratio+tau*offset/Spectrogram::sampleRate;
            if(first) phase[bin]=angle;else phase[bin]=std::remainder(phase[bin]+target*hop,tau);
            int destination=int(std::round((double(bin)*Spectrogram::sampleRate/n*ratio+offset)*n/Spectrogram::sampleRate));
            if(destination>=0 && destination<=n/2) output[size_t(destination)]+=std::polar(std::abs(input[bin]),float(phase[bin]));
        }
        first=false;output[0]={output[0].real(),0};output[n/2]={output[n/2].real(),0};
        for(int bin=1;bin<n/2;++bin) output[n-bin]=std::conj(output[bin]);
        fft(output,true);
        for(int j=0;j<n;++j) {int i=center+j-n/2;if(i>=0 && i<int(pcm.size())) {out[size_t(i)]+=output[j].real()*window[j];norm[size_t(i)]+=window[j]*window[j];}}
    }
    for(size_t i=0;i<out.size();++i) out[i]=norm[i]>1e-8f?out[i]/norm[i]:0;
    return out;
}
void pasteCaptured(Spectrogram& target,const Spectrogram& captured,const SelectionRegion& region,int at,int rowShift,ImportControl* control) {
    auto args=strokeRegionValues(region);args.insert(args.begin(),{double(at),double(rowShift)});
    StrokeRecording record(target,StrokeOp::RegionPaste,std::move(args),{strokeSource(captured)});
    int first=region.firstSample(),count=region.lastSample()-first;at=std::max(0,at);
    if(at>std::numeric_limits<int>::max()-count-4096) throw std::runtime_error("Selection exceeds the supported timeline.");
    auto source=captured;source.layers.clear();
    if(source.spectralMode!=target.spectralMode) source.setSpectralMode(target.spectralMode,control);
    // Canonicalize the destination's retained edits before adding another source.
    auto original=prepareSelectionMove(target,0,target.lengthSamples,control).source;
    auto result=original;result.lengthSamples=std::max(result.lengthSamples,at+count);
    int shift=int(std::llround(double(at-first)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate));
    int x0=std::clamp(int(std::ceil(double(first)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate)),0,source.width);
    int x1=std::clamp(int(std::ceil(double(region.lastSample())*Spectrogram::columnsPerSecond/Spectrogram::sampleRate)),x0,source.width);
    result.resizeWidth(std::max({result.width,int(std::ceil(double(result.lengthSamples)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate))+1,x1+shift}));
    result.enableColor();
    bool phases=!source.phaseSeeds.empty() || source.phaseSeed!=result.phaseSeed;
    if(phases && result.phaseSeeds.empty()) result.phaseSeeds.reset(result.width,result.rowCount(),result.phaseSeed);
    if(!source.phaseRows.empty() && result.phaseRows.empty()) {
        result.phaseRows.reset(result.width,result.rowCount(),0);
        for(int row=0;row<result.rowCount();++row) for(int x=0;x<result.width;++x) result.phaseRows[size_t(row)*result.width+x]=uint32_t(row);
    }
    bool imported=original.sourcePcm || source.sourcePcm;
    auto ref=imported?std::make_shared<SpectralReference>():nullptr;
    if(ref) {
        ref->width=result.width;ref->energy.resize(result.energy.size());ref->colors.resize(result.energy.size(),WaveMix{0,0,0});ref->gray.resize(result.energy.size());
        if(original.reference) for(int row=0;row<result.rowCount();++row) {
            check(control);
            for(int x=0;x<result.width;++x) {size_t i=size_t(row)*result.width+x;ref->energy[i]=original.reference->at(x,row);ref->colors[i]=original.reference->colorAt(x,row);ref->gray[i]=original.reference->grayAt(x,row);}
        }
        result.reference=ref;
    }
    for(int row=0;row<source.rowCount();++row) {
        check(control);int destRow=row+rowShift;if(destRow<0 || destRow>=result.rowCount()) continue;
        for(int x=x0;x<x1;++x) {
            float energy=source.at(x,row);if(energy<=0) continue;
            int destX=x+shift;if(destX<0 || destX>=result.width) continue;
            size_t i=size_t(destRow)*result.width+destX;float existing=result.at(destX,destRow);auto density=result.colorAt(destX,destRow);
            result.energy[i]=existing+energy;result.timbre[i]=WaveMix::add(density,source.colorAt(x,row));
            if(energy>=existing) {
                if(!result.phaseSeeds.empty()) result.phaseSeeds[i]=source.seedAt(x,row);
                if(!result.phaseRows.empty()) result.phaseRows[i]=uint32_t(source.phaseRowAt(x,row));
            }
            if(ref && source.reference) {ref->energy[i]+=source.reference->at(x,row);ref->colors[i]=WaveMix::add(ref->colors[i],source.reference->colorAt(x,row));ref->gray[i]+=source.reference->grayAt(x,row);}
        }
    }
    if(imported) {
        auto mix=[&](bool right) {
            auto out=std::make_shared<std::vector<float>>(result.lengthSamples,0.0f);
            auto old=right && original.sourceRightPcm?original.sourceRightPcm:original.sourcePcm;
            if(old) std::copy_n(old->begin(),std::min(old->size(),out->size()),out->begin());
            auto audio=right && source.sourceRightPcm?source.sourceRightPcm:source.sourcePcm;
            if(audio) {
                auto shifted=rowShift?transpose(*audio,rowShift,result.spectralMode,control):std::vector<float>{};
                const auto& values=rowShift?shifted:*audio;
                for(int i=0;i<count && first+i<int(values.size());++i) {if((i&4095)==0) check(control);(*out)[size_t(at)+i]+=values[size_t(first)+i];}
            }
            return out;
        };
        result.sourcePcm=mix(false);result.sourceRightPcm=original.sourceRightPcm || source.sourceRightPcm?mix(true):nullptr;
        result.sourceOffset=0;result.sourceEnd=result.lengthSamples;
    }
    target=std::move(result);
}
}
RegionMove prepareRegionMove(const Spectrogram& layer,std::shared_ptr<const SelectionRegion> region,ImportControl* control) {
    bool recording=strokeRecordingDepth==0;auto origin=recording?strokeSource(layer):StrokeSource{};
    StrokeReplayScope scope;
    auto source=prepareSelectionMove(layer,0,layer.lengthSamples,control).source;
    RegionMove move{source,source,std::move(region)};auto& selected=move.selected;auto& remaining=move.remaining;selected.layers.clear();
    selected.energy.reset(source.width,source.rowCount(),0);selected.timbre.clear();
    if(!source.timbre.empty()) selected.timbre.reset(source.width,source.rowCount(),WaveMix{0,0,0});
    auto keptRef=emptyReference(source),leftRef=source.reference?std::make_shared<SpectralReference>(*source.reference):nullptr;
    for(int row=0;row<source.rowCount();++row) {
        check(control);
        for(auto [first,last]:selectionSpans(*move.region,row,source.width)) for(int x=first;x<last;++x) {
            size_t i=size_t(row)*source.width+x;selected.energy[i]=source.at(x,row);remaining.energy[i]=0;
            if(!source.timbre.empty()) {selected.timbre[i]=source.colorAt(x,row);remaining.timbre[i]={0,0,0};}
            if(keptRef) {
                keptRef->energy[i]=source.reference->at(x,row);leftRef->energy[i]=0;
                if(!keptRef->colors.empty()) {keptRef->colors[i]=source.reference->colorAt(x,row);keptRef->gray[i]=source.reference->grayAt(x,row);leftRef->colors[i]={0,0,0};leftRef->gray[i]=0;}
            }
        }
    }
    if(source.sourcePcm && source.reference) {
        auto extract=[&](bool right) {
            auto audio=renderImportedSource(selected,true,control,right?1:-1);
            int first=std::min(move.region->firstSample(),int(audio.size())),last=std::min(move.region->lastSample(),int(audio.size()));
            std::fill(audio.begin(),audio.begin()+first,0.0f);std::fill(audio.begin()+last,audio.end(),0.0f);
            return std::make_shared<const std::vector<float>>(std::move(audio));
        };
        selected.sourcePcm=extract(false);if(source.sourceRightPcm) selected.sourceRightPcm=extract(true);
        auto subtract=[&](const auto& original,const auto& captured) {
            auto audio=std::make_shared<std::vector<float>>(*original);
            for(size_t i=0;i<audio->size();++i) {if((i&4095)==0) check(control);(*audio)[i]-=(*captured)[i];}return audio;
        };
        remaining.sourcePcm=subtract(source.sourcePcm,selected.sourcePcm);
        if(source.sourceRightPcm) remaining.sourceRightPcm=subtract(source.sourceRightPcm,selected.sourceRightPcm);
    }
    selected.reference=std::move(keptRef);remaining.reference=std::move(leftRef);
    if(recording) {
        auto args=strokeRegionValues(*move.region);
        attachStrokeOperation(selected,StrokeOp::RegionKeep,args,{origin});
        attachStrokeOperation(remaining,StrokeOp::RegionRemove,std::move(args),{origin});
    }
    return move;
}
SelectionClip copyRegionSelection(const Spectrogram& layer,std::shared_ptr<const SelectionRegion> region,ImportControl* control) {
    auto move=prepareRegionMove(layer,region,control);return {std::move(move.selected),region->lastSample()-region->firstSample(),std::move(region)};
}
void deleteRegionSelection(Spectrogram& layer,std::shared_ptr<const SelectionRegion> region,ImportControl* control) {
    layer=std::move(prepareRegionMove(layer,std::move(region),control).remaining);
}
void moveRegionSelection(Spectrogram& layer,const RegionMove& move,int at,int rowShift,ImportControl* control) {
    auto result=move.remaining;pasteCaptured(result,move.selected,*move.region,at,rowShift,control);layer=std::move(result);
}
void pasteRegionSelection(Spectrogram& layer,const SelectionClip& clip,int at,int rowShift,ImportControl* control) {
    pasteCaptured(layer,clip.layer,*clip.region,at,rowShift,control);
}
}
