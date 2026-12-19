#pragma once
#include "BrushRaster.h"
#include "Preferences.h"
#include <vector>
namespace drawdaw {
// Copies only cells potentially affected by the stamp. The source must remain
// alive and unchanged until the next update.
class BrushPreview {
public:
    void update(const Spectrogram& document,float x,float y,float w,float h,const Brush& brush,
                float pressure,float bottom,float top,float timeStart,float timeSpan) {
        const auto& image=document.selected();
        source=&image;
        BrushRaster raster(x,y,w,h,brush.radius,brush.softness,brush.opacity(pressure),bottom,top,timeStart,timeSpan,image.rowCount());
        first=raster.x0;firstRow=raster.y0;
        width=std::max(0,raster.x1-raster.x0+1);
        height=std::max(0,raster.y1-raster.y0+1);
        cells.resize(size_t(width)*height);colors.resize(cells.size());retained.resize(cells.size());versions.resize(cells.size(),0);
        if(++generation==0) {std::fill(versions.begin(),versions.end(),0);generation=1;}
        dirtyRows.assign(height,0);dirtyFirst=firstRow+height;dirtyLast=firstRow-1;
        raster.visitIf([&](int col,int row) {return !brush.erase || image.at(col,row)>0;},[&](int col,int row,float opacity) {
            if(brush.erase?opacity<=0:opacity<Spectrogram::minimumEnergy) return;
            float previous=image.at(col,row),value=compositeBrush(previous,opacity,brush.erase);
            if(brush.erase && value==previous) return;
            float oldRetained=image.retainedAt(col,row),newRetained=Spectrogram::retainedAfter(oldRetained,previous,value,opacity,brush.erase);
            auto previousColor=image.colorAt(col,row);
            auto color=image.blendColor(previousColor,previous,value,opacity,image.spectralMode?WaveMix{0,0,1,brush.wave.left,brush.wave.right}:brush.wave,brush.erase,col,row,oldRetained,newRetained);
            if(value==previous && color==previousColor && oldRetained==newRetained) return;
            size_t index=size_t(row-firstRow)*width+(col-first);
            cells[index]=value;colors[index]=color;retained[index]=newRetained;versions[index]=generation;
            dirtyRows[size_t(row-firstRow)]=1;dirtyFirst=std::min(dirtyFirst,row);dirtyLast=std::max(dirtyLast,row);
        });
    }
    bool hasChanges() const {return dirtyFirst<=dirtyLast;}
    int firstAffectedRow() const {return dirtyFirst;}
    int lastAffectedRow() const {return dirtyLast;}
    int lastColumn(int row) const {return std::max(source->width-1,width && row>=firstRow && row-firstRow<height?first+width-1:-1);}
    bool affectsRow(int row) const {return width && row>=firstRow && row-firstRow<height && dirtyRows[size_t(row-firstRow)];}
    float sampleCell(int column,int row) const {return at(column,row);}
    float sample(float column,int row) const {
        int col=int(std::floor(column));float fraction=column-col;
        return std::lerp(at(col,row),at(col+1,row),fraction);
    }
    float sampleRetained(float column,int row) const {
        auto sample=[&](int col) {
            int local=col-first,localRow=row-firstRow;
            return local>=0 && local<width && localRow>=0 && localRow<height && versions[size_t(localRow)*width+local]==generation
                ?retained[size_t(localRow)*width+local]:source->retainedAt(col,row);
        };
        int col=int(std::floor(column));return std::lerp(sample(col),sample(col+1),column-col);
    }
    WaveMix sampleColor(float column,int row) const {
        int col=int(std::floor(column));return WaveMix::interpolate(colorAt(col,row),colorAt(col+1,row),column-col);
    }
private:
    const Spectrogram* source=nullptr;
    int first=0,firstRow=0,width=0,height=0;
    std::vector<float> cells,retained;
    std::vector<WaveMix> colors;
    std::vector<unsigned char> dirtyRows;
    std::vector<uint32_t> versions;uint32_t generation=0;
    int dirtyFirst=1,dirtyLast=0;
    WaveMix colorAt(int col,int row) const {
        int local=col-first,localRow=row-firstRow;
        return local>=0 && local<width && localRow>=0 && localRow<height && versions[size_t(localRow)*width+local]==generation
            ?colors[size_t(localRow)*width+local]:source->colorAt(col,row);
    }
    float at(int col,int row) const {
        int local=col-first,localRow=row-firstRow;
        return local>=0 && local<width && localRow>=0 && localRow<height && versions[size_t(localRow)*width+local]==generation
            ?cells[size_t(localRow)*width+local]:source->at(col,row);
    }
};
}
