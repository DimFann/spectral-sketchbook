#pragma once
#include "BrushPreview.h"

namespace drawdaw {
struct CanvasColumn {
    float center,left,right;
    int first,last;
    bool compressed;
    CanvasColumn(float start,float span,int x) {
        center=(start+float(x)/(Spectrogram::columns-1)*span)*Spectrogram::columnsPerSecond;
        float footprint=span*Spectrogram::columnsPerSecond/(Spectrogram::columns-1);
        compressed=footprint>1;
        left=std::max(start*Spectrogram::columnsPerSecond,center-footprint*.5f);
        right=std::min((start+span)*Spectrogram::columnsPerSecond,center+footprint*.5f);
        first=int(std::ceil(left));last=int(std::floor(right));
    }
};
struct CanvasSample {float energy,column;WaveMix density;float baseline=0;};
inline CanvasSample sampleSingleCanvas(const Spectrogram& image,const BrushPreview* preview,int row,const CanvasColumn& column) {
    auto sample=[&](float x) {return preview?preview->sample(x,row):image.sample(x,row);};
    float best=column.center,energy=sample(best);
    auto include=[&](float x,float value) {if(value>energy) {energy=value;best=x;}};
    if(column.compressed) {
        include(column.left,sample(column.left));
        include(column.right,sample(column.right));
        int last=preview?preview->lastColumn(row):image.width-1;
        for(int x=column.first;x<=std::min(column.last,last);++x)
            include(float(x),preview?preview->sampleCell(x,row):image.at(x,row));
    }
    float baseline=image.sourcePcm && image.reference?image.reference->sample(best,row):0;
    auto density=preview?preview->sampleColor(best,row):image.sampleColor(best,row);
    if(image.sourcePcm && image.reference && !image.reference->colors.empty()) {
        float ratio=baseline>0?std::min(energy,baseline)/baseline:0;
        auto original=image.reference->sampleColor(best,row).scaled(ratio);
        if(density.left+density.right+original.left+original.right>0) {density=density.withStereo();original=original.withStereo();}
        density={density.r+original.r,density.g+original.g,density.b+original.b,density.left+original.left,density.right+original.right};
        baseline=image.reference->sampleGray(best,row)*ratio;
    }
    return {energy,best,density,baseline};
}
struct CanvasPitch {
    float row;
    int first,last;
    CanvasPitch(const Spectrogram& image,double low,double center,double high) {
        row=float(image.rowForHz(center));
        first=std::clamp(int(std::ceil(image.rowForHz(low))),0,image.rowCount()-1);
        last=std::clamp(int(std::floor(image.rowForHz(high))),0,image.rowCount()-1);
    }
    bool touches(const BrushPreview& preview) const {
        int lo=std::min(first,int(std::floor(row))),hi=std::max(last,int(std::ceil(row)));
        return preview.hasChanges() && hi>=preview.firstAffectedRow() && lo<=preview.lastAffectedRow();
    }
};
inline CanvasSample sampleMappedLayer(const Spectrogram& image,const BrushPreview* preview,const CanvasPitch& pitch,const CanvasColumn& column) {
    int lower=std::clamp(int(std::floor(pitch.row)),0,image.rowCount()-1),upper=std::min(lower+1,image.rowCount()-1);
    auto a=sampleSingleCanvas(image,preview,lower,column),b=sampleSingleCanvas(image,preview,upper,column);
    float fraction=pitch.row-lower;
    CanvasSample best{std::lerp(a.energy,b.energy,fraction),column.center,WaveMix::interpolate(a.density,b.density,fraction),std::lerp(a.baseline,b.baseline,fraction)};
    for(int row=pitch.first;row<=pitch.last;++row) {
        auto candidate=row==lower?a:row==upper?b:sampleSingleCanvas(image,preview,row,column);
        if(candidate.energy>best.energy) best=candidate;
    }
    return best;
}
inline CanvasSample sampleMappedDocument(const Spectrogram& image,const BrushPreview* preview,const std::vector<CanvasPitch>& pitches,const CanvasColumn& column) {
    CanvasSample out{0,column.center,{0,0,0},0};
    for(int i=0;i<image.layerCount();++i) {
        const auto& layer=image.layer(i);
        if(!layer.visible) continue;
        auto value=sampleMappedLayer(layer,i==image.selectedLayer?preview:nullptr,pitches[size_t(i)],column);
        float gain=1;
        out.energy+=value.energy*gain;out.baseline+=value.baseline*gain;
        if(out.density.left+out.density.right+value.density.left+value.density.right>0) {out.density=out.density.withStereo();value.density=value.density.withStereo();}
        out.density.left+=value.density.left*gain;out.density.right+=value.density.right*gain;
        out.density.r+=value.density.r*gain;out.density.g+=value.density.g*gain;out.density.b+=value.density.b*gain;
    }
    return out;
}
inline CanvasSample sampleCanvas(const Spectrogram& image,const BrushPreview* preview,int row,const CanvasColumn& column) {
    bool mapped=image.spectralMode;
    for(const auto& layer:image.layers) mapped|=layer.spectralMode;
    if(mapped) {
        std::vector<CanvasPitch> pitches;pitches.reserve(image.layerCount());
        for(int i=0;i<image.layerCount();++i) pitches.emplace_back(image.layer(i),Spectrogram::frequency(row-.5),Spectrogram::frequency(row),Spectrogram::frequency(row+.5));
        return sampleMappedDocument(image,preview,pitches,column);
    }
    if(image.layers.empty()) {
        if(!image.visible) return {0,column.center,{0,0,0},0};
        auto value=sampleSingleCanvas(image,preview,row,column);
        return value;
    }
    CanvasSample out{0,column.center,{0,0,0},0};
    for(int i=0;i<image.layerCount();++i) {
        const auto& layer=image.layer(i);
        if(!layer.visible) continue;
        auto value=sampleSingleCanvas(layer,i==image.selectedLayer?preview:nullptr,row,column);
        float gain=1;
        out.energy+=value.energy*gain;out.baseline+=value.baseline*gain;
        if(out.density.left+out.density.right+value.density.left+value.density.right>0) {out.density=out.density.withStereo();value.density=value.density.withStereo();}
        out.density.left+=value.density.left*gain;out.density.right+=value.density.right*gain;
        out.density.r+=value.density.r*gain;out.density.g+=value.density.g*gain;out.density.b+=value.density.b*gain;
    }
    return out;
}
}
