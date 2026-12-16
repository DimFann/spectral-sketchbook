#pragma once
#include "BrushRaster.h"
#include "Preferences.h"
#include <vector>
namespace drawdaw {
// Copies only cells potentially affected by the stamp. The source must remain
// alive and unchanged until the next update.
class BrushPreview {
public:
    void update(const Spectrogram& image,float x,float y,float w,float h,const Brush& brush,
                float pressure,float bottom,float top,float timeStart,float timeSpan) {
        source=&image;
        BrushRaster raster(x,y,w,h,brush.radius,brush.softness,brush.opacity(pressure),bottom,top,timeStart,timeSpan);
        first=raster.x0;firstRow=raster.y0;
        width=std::max(0,raster.x1-raster.x0+1);
        height=std::max(0,raster.y1-raster.y0+1);
        cells.resize(size_t(width)*height);
        colors.resize(cells.size());
        for(int row=0;row<height;++row) for(int col=0;col<width;++col) {
            cells[size_t(row)*width+col]=image.at(first+col,firstRow+row);
            colors[size_t(row)*width+col]=image.colorAt(first+col,firstRow+row);
        }
        raster.visit([&](int col,int row,float opacity) {
            size_t index=size_t(row-firstRow)*width+(col-first);
            auto& v=cells[index];float previous=v;v=compositeBrush(v,opacity,brush.erase);
            if(brush.erase?opacity>0:opacity>=Spectrogram::minimumEnergy) {
                auto& mix=colors[index];
                mix=image.blendColor(mix,previous,v,opacity,brush.wave,brush.erase,col,row);
            }
        });
    }
    int lastColumn(int row) const {return std::max(source->width-1,width && row>=firstRow && row-firstRow<height?first+width-1:-1);}
    bool affectsRow(int row) const {return width && row>=firstRow && row-firstRow<height;}
    float sampleCell(int column,int row) const {return at(column,row);}
    float sample(float column,int row) const {
        int col=int(std::floor(column));float fraction=column-col;
        return std::lerp(at(col,row),at(col+1,row),fraction);
    }
    WaveMix sampleColor(float column,int row) const {
        int col=int(std::floor(column));return WaveMix::interpolate(colorAt(col,row),colorAt(col+1,row),column-col);
    }
private:
    const Spectrogram* source=nullptr;
    int first=0,firstRow=0,width=0,height=0;
    std::vector<float> cells;
    std::vector<WaveMix> colors;
    WaveMix colorAt(int col,int row) const {
        int local=col-first,localRow=row-firstRow;
        return local>=0 && local<width && localRow>=0 && localRow<height
            ?colors[size_t(localRow)*width+local]:source->colorAt(col,row);
    }
    float at(int col,int row) const {
        int local=col-first,localRow=row-firstRow;
        return local>=0 && local<width && localRow>=0 && localRow<height
            ?cells[size_t(localRow)*width+local]:source->at(col,row);
    }
};
}
