#pragma once
#include "CanvasSampling.h"
#include <cstdint>
#include <limits>
namespace drawdaw {
// Cache unchanged pixels, rasterize only visible pitch rows, then composite the
// temporary brush preview. Grid geometry and audio/history remain independent.
class CanvasRaster {
    std::vector<uint32_t> base=std::vector<uint32_t>(Spectrogram::columns*Spectrogram::rows);
    std::vector<CanvasColumn> columns;
    float start=0,span=0;
    unsigned revision=std::numeric_limits<unsigned>::max();
    int cachedFirst=-1,cachedLast=-1;
public:
    std::vector<uint32_t> pixels=std::vector<uint32_t>(Spectrogram::columns*Spectrogram::rows);
    int firstRow=0,rowCount=0;
    template<class Color> void update(const Spectrogram& image,const BrushPreview* preview,
                                      float timeStart,float timeSpan,float bottom,float top,
                                      unsigned contentRevision,bool force,Color color) {
        firstRow=std::clamp(int(std::floor(Spectrogram::rows-1-top))-1,0,Spectrogram::rows-1);
        int last=std::clamp(int(std::ceil(Spectrogram::rows-1-bottom))+1,0,Spectrogram::rows-1);
        rowCount=last-firstRow+1;
        bool timeChanged=columns.empty() || start!=timeStart || span!=timeSpan;
        if(timeChanged) {
            columns.clear();columns.reserve(Spectrogram::columns);
            for(int x=0;x<Spectrogram::columns;++x) columns.emplace_back(timeStart,timeSpan,x);
        }
        auto rasterRow=[&](int y,const BrushPreview* stamp,std::vector<uint32_t>& target) {
            int row=Spectrogram::rows-1-y;
            for(int x=0;x<Spectrogram::columns;++x) {
                auto sample=sampleCanvas(image,stamp,row,columns[x]);
                float baseline=image.sourcePcm && image.reference?image.reference->sample(sample.column,row):0;
                target[size_t(y)*Spectrogram::columns+x]=color(sample.energy,sample.density,baseline);
            }
        };
        if(force || timeChanged || revision!=contentRevision || cachedFirst!=firstRow || cachedLast!=last) {
            for(int y=firstRow;y<=last;++y) rasterRow(y,nullptr,base);
        }
        auto first=size_t(firstRow)*Spectrogram::columns,count=size_t(rowCount)*Spectrogram::columns;
        std::copy_n(base.begin()+first,count,pixels.begin()+first);
        if(preview) for(int y=firstRow;y<=last;++y)
            if(preview->affectsRow(Spectrogram::rows-1-y)) rasterRow(y,preview,pixels);
        start=timeStart;span=timeSpan;revision=contentRevision;cachedFirst=firstRow;cachedLast=last;
    }
};
}
