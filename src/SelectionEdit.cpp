#include "SelectionEdit.h"
#include "ImportedSynthesis.h"
#include <limits>
#include <stdexcept>

namespace drawdaw {
namespace {
void checkpoint(ImportControl* control) {if(control) control->checkpoint();}
float columnFor(int sample) {return float(double(sample)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate);}
// Bake existing imported attenuation before combining independent retained sources.
// Added oscillators and their colors stay editable in their original grids.
void rebase(Spectrogram& layer,ImportControl* control) {
    if(!layer.sourcePcm || !layer.reference) return;
    StrokeRecording record(layer,StrokeOp::Rebase);
    auto old=layer.reference;bool filtered=inspectImportedEdits(layer,control).reductions;
    auto left=renderImportedSource(layer,filtered,control,-1);
    auto right=layer.sourceRightPcm?renderImportedSource(layer,filtered,control,1):std::vector<float>{};
    auto ref=std::make_shared<SpectralReference>();ref->width=layer.width;ref->energy.resize(layer.energy.size());
    if(!old->colors.empty()) {ref->colors.resize(ref->energy.size());ref->gray.resize(ref->energy.size());}
    for(int row=0;row<layer.rowCount();++row) {
        checkpoint(control);
        for(int x=0;x<layer.width;++x) {
            size_t i=size_t(row)*layer.width+x;float base=old->at(x,row),kept=layer.retainedAt(x,row);
            ref->energy[i]=kept;
            if(!ref->colors.empty()) {float ratio=base>0?kept/base:0;ref->colors[i]=old->colorAt(x,row).scaled(ratio);ref->gray[i]=old->grayAt(x,row)*ratio;}
        }
    }
    layer.sourcePcm=std::make_shared<const std::vector<float>>(std::move(left));
    layer.sourceRightPcm=right.empty()?nullptr:std::make_shared<const std::vector<float>>(std::move(right));
    layer.sourceOffset=0;layer.sourceEnd=layer.lengthSamples;layer.reference=std::move(ref);layer.retainedGain.clear();
}
}
SelectionClip copySelection(const Spectrogram& layer,int first,int last,ImportControl* control) {
    first=std::max(0,first);last=std::max(first,last);checkpoint(control);
    SelectionClip clip{layer,last-first};clip.layer.layers.clear();clip.layer.selectedLayer=0;
    // Silence beyond the layer remains part of the selected interval.
    clip.layer.lengthSamples=std::max(clip.layer.lengthSamples,last);
    clip.layer.truncateAfter(last);checkpoint(control);clip.layer.truncateBefore(first);checkpoint(control);
    return clip;
}
void deleteSelection(Spectrogram& layer,int first,int last,ImportControl* control) {
    StrokeRecording record(layer,StrokeOp::DeleteTime,{double(first),double(last)});
    first=std::clamp(first,0,layer.lengthSamples);last=std::clamp(last,first,layer.lengthSamples);
    if(first==last) return;
    rebase(layer,control);
    int x0=std::clamp(int(std::ceil(columnFor(first))),0,layer.width),x1=std::clamp(int(std::ceil(columnFor(last))),0,layer.width);
    auto ref=layer.reference?std::make_shared<SpectralReference>(*layer.reference):nullptr;
    for(int row=0;row<layer.rowCount();++row) {
        checkpoint(control);
        for(int x=x0;x<x1;++x) {
            size_t i=size_t(row)*layer.width+x;layer.energy[i]=0;
            if(!layer.timbre.empty()) layer.timbre[i]={0,0,0};
            if(ref) {ref->energy[i]=0;if(!ref->colors.empty()) ref->colors[i]={0,0,0};if(!ref->gray.empty()) ref->gray[i]=0;}
        }
    }
    if(layer.sourcePcm) {
        auto silence=[&](const std::shared_ptr<const std::vector<float>>& pcm) {
            auto copy=std::make_shared<std::vector<float>>(*pcm);std::fill(copy->begin()+first,copy->begin()+last,0.0f);return copy;
        };
        layer.sourcePcm=silence(layer.sourcePcm);if(layer.sourceRightPcm) layer.sourceRightPcm=silence(layer.sourceRightPcm);
        layer.reference=std::move(ref);
    }
}
void keepSelection(Spectrogram& layer,int first,int last,ImportControl* control) {
    auto clip=copySelection(layer,first,last,control);auto children=std::move(layer.layers);int selected=layer.selectedLayer;
    layer=std::move(clip.layer);layer.layers=std::move(children);layer.selectedLayer=selected;
}
void pasteSelection(Spectrogram& layer,const SelectionClip& clip,int at,ImportControl* control) {
    StrokeRecording record(layer,StrokeOp::PasteTime,{double(at),double(clip.samples)},{strokeSource(clip.layer)});
    if(clip.samples<=0) return;
    at=std::max(0,at);
    if(at>std::numeric_limits<int>::max()-clip.samples-4096) throw std::runtime_error("Selection would exceed the supported timeline.");
    Spectrogram incoming=clip.layer;incoming.layers.clear();
    if(incoming.spectralMode!=layer.spectralMode) incoming.setSpectralMode(layer.spectralMode,control);
    rebase(layer,control);rebase(incoming,control);
    Spectrogram original=layer;
    int end=at+clip.samples;layer.lengthSamples=std::max(layer.lengthSamples,end);
    layer.resizeWidth(std::max(layer.width,int(std::ceil(columnFor(end)))+1));layer.enableColor();
    bool phases=!incoming.phaseSeeds.empty() || incoming.phaseSeed!=original.phaseSeed;
    if(phases && layer.phaseSeeds.empty()) layer.phaseSeeds.reset(layer.width,layer.rowCount(),layer.phaseSeed);
    bool phaseRows=!incoming.phaseRows.empty();
    if(phaseRows && layer.phaseRows.empty()) {
        layer.phaseRows.reset(layer.width,layer.rowCount(),0);
        for(int row=0;row<layer.rowCount();++row) for(int x=0;x<layer.width;++x) layer.phaseRows[size_t(row)*layer.width+x]=uint32_t(row);
    }
    bool imported=original.sourcePcm || incoming.sourcePcm;
    auto ref=imported?std::make_shared<SpectralReference>():nullptr;
    if(ref) {ref->width=layer.width;ref->energy.resize(layer.energy.size());ref->colors.resize(layer.energy.size(),WaveMix{0,0,0});ref->gray.resize(layer.energy.size());}
    float offset=columnFor(at),limit=columnFor(end);
    for(int row=0;row<layer.rowCount();++row) {
        checkpoint(control);
        for(int x=0;x<layer.width;++x) {
            float local=float(x)-offset;bool inside=float(x)>=offset && float(x)<limit;
            float added=inside?incoming.sample(local,row):0;size_t i=size_t(row)*layer.width+x;
            if(added>0) {
                layer.energy[i]=original.at(x,row)+added;
                layer.timbre[i]=WaveMix::add(original.colorAt(x,row),incoming.sampleColor(local,row));
                int sourceX=int(std::round(local));
                if(added>=original.at(x,row)) {
                    if(!layer.phaseSeeds.empty()) layer.phaseSeeds[i]=incoming.seedAt(sourceX,row);
                    if(!layer.phaseRows.empty()) layer.phaseRows[i]=uint32_t(incoming.phaseRowAt(sourceX,row));
                }
            }
            if(ref) {
                auto a=original.reference,b=incoming.reference;float newBase=inside && b?b->sample(local,row):0;
                ref->energy[i]=(a?a->at(x,row):0)+newBase;
                ref->colors[i]=WaveMix::add(a?a->colorAt(x,row):WaveMix{0,0,0},inside && b?b->sampleColor(local,row):WaveMix{0,0,0});
                ref->gray[i]=(a?a->grayAt(x,row):0)+(inside && b?b->sampleGray(local,row):0);
            }
        }
    }
    if(imported) {
        bool stereo=original.sourceRightPcm || incoming.sourceRightPcm;
        auto mix=[&](bool right) {
            auto pcm=std::make_shared<std::vector<float>>(layer.lengthSamples,0.0f);
            auto add=[&](const Spectrogram& source,int offsetSamples) {
                auto values=right && source.sourceRightPcm?source.sourceRightPcm:source.sourcePcm;if(!values) return;
                int count=std::min(source.lengthSamples,layer.lengthSamples-offsetSamples);
                for(int i=0;i<count;++i) {if((i&4095)==0) checkpoint(control);(*pcm)[size_t(i)+offsetSamples]+=(*values)[size_t(i)];}
            };
            add(original,0);add(incoming,at);return pcm;
        };
        layer.sourcePcm=mix(false);layer.sourceRightPcm=stereo?mix(true):nullptr;
        layer.sourceOffset=0;layer.sourceEnd=layer.lengthSamples;layer.reference=std::move(ref);
    }
}
SelectionMove prepareSelectionMove(const Spectrogram& layer,int first,int last,ImportControl* control) {
    SelectionMove move{layer,std::max(0,first),std::max(std::max(0,first),last)};
    rebase(move.source,control);return move;
}
void moveSelection(Spectrogram& layer,const SelectionMove& move,int at,ImportControl* control) {
    StrokeRecording record(layer,StrokeOp::MoveTime,{double(move.first),double(move.last),double(at)},{strokeSource(move.source)},false);
    const auto& source=move.source;int count=move.last-move.first;at=std::max(0,at);
    if(count<=0) return;
    if(at>std::numeric_limits<int>::max()-count-4096) throw std::runtime_error("Selection would exceed the supported timeline.");
    // Copy and clear the exact same cells. Never interpolate into a cropped
    // intermediate grid: repeated fractional shifts used to erase short marks.
    int first=std::clamp(int(std::ceil(columnFor(move.first))),0,source.width);
    int last=std::clamp(int(std::ceil(columnFor(move.last))),first,source.width);
    int shift=int(std::llround(double(at-move.first)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate));
    Spectrogram result=source;
    result.lengthSamples=std::max(source.lengthSamples,at+count);
    if(last>first) {
        int finalColumn=last-1+shift;
        if(finalColumn>=0) result.lengthSamples=std::max(result.lengthSamples,int(std::ceil(double(finalColumn)*Spectrogram::sampleRate/Spectrogram::columnsPerSecond))+1);
    }
    result.resizeWidth(std::max({source.width,int(std::ceil(columnFor(result.lengthSamples)))+1,last+shift}));
    result.enableColor();
    auto ref=source.reference?std::make_shared<SpectralReference>():nullptr;
    if(ref) {
        ref->width=result.width;ref->energy.resize(result.energy.size());
        if(!source.reference->colors.empty()) {ref->colors.resize(result.energy.size(),WaveMix{0,0,0});ref->gray.resize(result.energy.size());}
        result.reference=ref;
    }
    for(int row=0;row<source.rowCount();++row) {
        checkpoint(control);
        if(ref) for(int x=0;x<result.width;++x) {
            size_t i=size_t(row)*result.width+x;
            ref->energy[i]=source.reference->at(x,row);
            if(!ref->colors.empty()) {ref->colors[i]=source.reference->colorAt(x,row);ref->gray[i]=source.reference->grayAt(x,row);}
        }
        for(int x=first;x<last;++x) {
            size_t i=size_t(row)*result.width+x;result.energy[i]=0;result.timbre[i]={0,0,0};
            if(ref) {ref->energy[i]=0;if(!ref->colors.empty()) {ref->colors[i]={0,0,0};ref->gray[i]=0;}}
        }
        for(int x=first;x<last;++x) {
            int destination=x+shift;if(destination<0) continue;
            size_t i=size_t(row)*result.width+destination;
            float added=source.at(x,row),existing=result.at(destination,row);
            auto density=result.colorAt(destination,row);
            if(added>0) {
                result.energy[i]=existing+added;
                result.timbre[i]=WaveMix::add(density,source.colorAt(x,row));
                if(added>=existing) {
                    if(!result.phaseSeeds.empty()) result.phaseSeeds[i]=source.seedAt(x,row);
                    if(!result.phaseRows.empty()) result.phaseRows[i]=uint32_t(source.phaseRowAt(x,row));
                }
            }
            if(ref) {
                ref->energy[i]+=source.reference->at(x,row);
                if(!ref->colors.empty()) {ref->colors[i]=WaveMix::add(ref->colors[i],source.reference->colorAt(x,row));ref->gray[i]+=source.reference->grayAt(x,row);}
            }
        }
    }
    if(source.sourcePcm) {
        auto mix=[&](const std::shared_ptr<const std::vector<float>>& pcm) {
            auto output=std::make_shared<std::vector<float>>(*pcm);output->resize(result.lengthSamples,0.0f);
            int cutFirst=std::min(move.first,source.lengthSamples),cutLast=std::min(move.last,source.lengthSamples);
            std::fill(output->begin()+cutFirst,output->begin()+cutLast,0.0f);
            for(int i=0;i<count && move.first+i<source.lengthSamples;++i) {
                if((i&4095)==0) checkpoint(control);
                (*output)[size_t(at)+i]+=(*pcm)[size_t(move.first)+i];
            }
            return output;
        };
        result.sourcePcm=mix(source.sourcePcm);
        result.sourceRightPcm=source.sourceRightPcm?mix(source.sourceRightPcm):nullptr;
        result.sourceOffset=0;result.sourceEnd=result.lengthSamples;
    }
    layer=std::move(result);
}
void moveSelection(Spectrogram& layer,int first,int last,int at,ImportControl* control) {
    if(first==at || last<=first) return;
    auto move=prepareSelectionMove(layer,first,last,control);moveSelection(layer,move,at,control);
}
}
