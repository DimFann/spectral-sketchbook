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
struct CanvasSample {float energy,column;WaveMix density;};
inline CanvasSample sampleCanvas(const Spectrogram& image,const BrushPreview* preview,int row,const CanvasColumn& column) {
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
    return {energy,best,preview?preview->sampleColor(best,row):image.sampleColor(best,row)};
}
}
