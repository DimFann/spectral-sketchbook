#pragma once
#include "CanvasSampling.h"
#include "RenderRows.h"
#include "PanOverlay.h"
#include <cstdint>
#include <limits>
#include <type_traits>
namespace drawdaw {
// Cache unchanged pixels, rasterize only visible pitch rows, then composite the
// temporary brush preview. Grid geometry and audio/history remain independent.
class CanvasRaster {
    std::vector<uint32_t> base=std::vector<uint32_t>(Spectrogram::columns*Spectrogram::rows);
    std::vector<CanvasColumn> columns;
    float start=0,span=0;
    unsigned revision=std::numeric_limits<unsigned>::max();
    int cachedFirst=-1,cachedLast=-1;
    bool linear=false;float lowAxis=0,highAxis=0;
    bool cachedPan=false;
    PanOverlay::Field basePan;
public:
    const std::vector<uint32_t>& basePixels() const {return base;}
    const PanOverlay::Field& basePanField() const {return basePan;}
    PanOverlay::Field panField;
    std::vector<uint32_t> pixels=std::vector<uint32_t>(Spectrogram::columns*Spectrogram::rows);
    int firstRow=0,rowCount=0;
    template<class Color> void update(const Spectrogram& image,const BrushPreview* preview,
                                      float timeStart,float timeSpan,float bottom,float top,
                                      unsigned contentRevision,bool force,Color color,bool linearDisplay=false,float pixelHeight=0,const std::pair<double,double>* damageHz=nullptr,bool parallel=false,bool panData=false) {
        firstRow=std::clamp(int(std::floor(Spectrogram::rows-1-top))-1,0,Spectrogram::rows-1);
        int last=std::clamp(int(std::ceil(Spectrogram::rows-1-bottom))+1,0,Spectrogram::rows-1);
        if(linearDisplay) {firstRow=0;last=std::clamp(int(std::ceil(pixelHeight)),2,Spectrogram::rows)-1;}
        rowCount=last-firstRow+1;
        bool viewChanged=linear!=linearDisplay || cachedPan!=panData || (linearDisplay && (lowAxis!=bottom || highAxis!=top));
        if(panData) {basePan.resize(base.size());panField.resize(base.size());}
        bool mapped=linearDisplay || image.spectralMode;
        for(const auto& layer:image.layers) mapped|=layer.spectralMode;
        auto pitchAt=[&](int y) {
            double row=Spectrogram::rows-1-y;
            if(linearDisplay) row=top-double(y)/(rowCount-1)*(top-bottom);
            return linearDisplay?Spectrogram::minFrequency+row/(Spectrogram::rows-1)*(Spectrogram::maxFrequency-Spectrogram::minFrequency):Spectrogram::frequency(row);
        };
        auto pitchesAt=[&](int y) {
            double center=pitchAt(y),low=pitchAt(std::min(last,y+1)),high=pitchAt(std::max(firstRow,y-1));
            if(linearDisplay) {low=(center+low)*.5;high=(center+high)*.5;}
            else {double row=Spectrogram::rows-1-y;low=Spectrogram::frequency(row-.5);high=Spectrogram::frequency(row+.5);}
            std::vector<CanvasPitch> pitches;pitches.reserve(image.layerCount());
            for(int i=0;i<image.layerCount();++i) pitches.emplace_back(image.layer(i),low,center,high);
            return pitches;
        };
        bool timeChanged=columns.empty() || start!=timeStart || span!=timeSpan;
        if(timeChanged) {
            columns.clear();columns.reserve(Spectrogram::columns);
            for(int x=0;x<Spectrogram::columns;++x) columns.emplace_back(timeStart,timeSpan,x);
        }
        auto rasterRow=[&](int y,const BrushPreview* stamp,std::vector<uint32_t>& target,PanOverlay::Field* pan) {
            int row=Spectrogram::rows-1-y;
            auto pitches=mapped?pitchesAt(y):std::vector<CanvasPitch>{};
            for(int x=0;x<Spectrogram::columns;++x) {
                auto sample=mapped?sampleMappedDocument(image,stamp,pitches,columns[x]):sampleCanvas(image,stamp,row,columns[x]);
                float baseline=sample.baseline;
                if(pan) {
                    size_t offset=size_t(y)*Spectrogram::columns+x;
                    float energy=std::clamp(sample.energy,0.0f,1.0f),gray=sample.energy>1?baseline/sample.energy:baseline;
                    float painted=std::clamp(energy-std::min(energy,gray),0.0f,1.0f);
                    pan->mask[offset]=0x00ffffffu|(uint32_t(std::round(painted*255))<<24);
                    pan->directions[offset]=int8_t(std::round(sample.density.pan()*127));
                }
                if constexpr(std::is_invocable_v<Color,float,WaveMix,float,int,int>)
                    target[size_t(y)*Spectrogram::columns+x]=color(sample.energy,sample.density,baseline,x,y);
                else target[size_t(y)*Spectrogram::columns+x]=color(sample.energy,sample.density,baseline);
            }
        };
        bool full=force || viewChanged || timeChanged || cachedFirst!=firstRow || cachedLast!=last;
        if(full || revision!=contentRevision) RenderRows::instance().run(firstRow,last,[&](int y) {
            if(!full && damageHz && (pitchAt(std::max(firstRow,y-1))<damageHz->first || pitchAt(std::min(last,y+1))>damageHz->second)) return;
            rasterRow(y,nullptr,base,panData?&basePan:nullptr);
        },parallel);
        auto first=size_t(firstRow)*Spectrogram::columns,count=size_t(rowCount)*Spectrogram::columns;
        std::copy_n(base.begin()+first,count,pixels.begin()+first);
        if(panData) {
            std::copy_n(basePan.mask.begin()+first,count,panField.mask.begin()+first);
            std::copy_n(basePan.directions.begin()+first,count,panField.directions.begin()+first);
        }
        if(preview && preview->hasChanges()) RenderRows::instance().run(firstRow,last,[&](int y) {
            bool touches=mapped?pitchesAt(y)[size_t(std::clamp(image.selectedLayer,0,image.layerCount()-1))].touches(*preview):preview->affectsRow(Spectrogram::rows-1-y);
            if(touches) rasterRow(y,preview,pixels,panData?&panField:nullptr);
        },parallel);
        if(panData) {basePan.scan(firstRow,rowCount);panField.scan(firstRow,rowCount);}
        cachedPan=panData;
        start=timeStart;span=timeSpan;revision=contentRevision;cachedFirst=firstRow;cachedLast=last;linear=linearDisplay;lowAxis=bottom;highAxis=top;
    }
};
}
