#pragma once
#include "BrushRaster.h"
#include "Preferences.h"
#include <vector>
namespace drawdaw {
// A small visible-window copy, independent of project duration. Never changes
// the project, its length, history, or published audio.
class BrushPreview {
public:
    void update(const Spectrogram& image,float x,float y,float w,float h,const Brush& brush,
                float pressure,float bottom,float top,float timeStart,float timeSpan) {
        first=std::max(0,int(std::floor(timeStart*Spectrogram::columnsPerSecond)));
        width=int(std::ceil((timeStart+timeSpan)*Spectrogram::columnsPerSecond))-first+2;
        cells.resize(size_t(width)*Spectrogram::rows);
        colors.resize(cells.size());
        for(int row=0;row<Spectrogram::rows;++row) for(int col=0;col<width;++col) {
            cells[size_t(row)*width+col]=image.at(first+col,row);
            colors[size_t(row)*width+col]=image.colorAt(first+col,row);
        }
        BrushRaster raster(x,y,w,h,brush.radius,brush.softness,brush.opacity(pressure),bottom,top,timeStart,timeSpan);
        raster.visit([&](int col,int row,float opacity) {
            int local=col-first;if(local<0 || local>=width) return;
            auto& v=cells[size_t(row)*width+local];float previous=v;v=compositeBrush(v,opacity,brush.erase);
            if(brush.erase?opacity>0:opacity>=Spectrogram::minimumEnergy) {
                auto& mix=colors[size_t(row)*width+local];
                mix=image.blendColor(mix,previous,v,opacity,brush.wave,brush.erase,col,row);
            }
        });
    }
    float sample(float column,int row) const {
        int col=int(std::floor(column));float fraction=column-col;
        return std::lerp(at(col,row),at(col+1,row),fraction);
    }
    WaveMix sampleColor(float column,int row) const {
        int col=int(std::floor(column));return WaveMix::interpolate(colorAt(col,row),colorAt(col+1,row),column-col);
    }
private:
    int first=0,width=0;
    std::vector<float> cells;
    std::vector<WaveMix> colors;
    WaveMix colorAt(int col,int row) const {
        col-=first;return col>=0 && col<width?colors[size_t(row)*width+col]:WaveMix{0,0,0};
    }
    float at(int col,int row) const {
        col-=first;return col>=0 && col<width?cells[size_t(row)*width+col]:0.0f;
    }
};
}
