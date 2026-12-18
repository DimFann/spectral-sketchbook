#pragma once
#include "Spectrogram.h"
#include "BrushShape.h"
#include <algorithm>
#include <cmath>
namespace drawdaw {
// Enumerates the exact canvas cells a single stamp affects. Painting and preview
// share coordinates, grid clipping, pressure, and falloff through this iterator.
struct BrushRaster {
    float x,y,w,h,radius,softness,pressure,bottom,top,timeStart,timeSpan;
    int x0=0,x1=-1,y0=0,y1=-1;
    BrushRaster(float px,float py,float width,float height,float r,float soft,float p,
                float bottomRow,float topRow,float start,float span,int rowCount=Spectrogram::rows)
        :x(px),y(py),w(width),h(height),radius(r),softness(soft),pressure(std::clamp(p,0.0f,1.0f)),
         bottom(bottomRow),top(topRow),timeStart(start),timeSpan(span) {
        if(w<=0 || h<=0 || radius<=0 || top<=bottom || timeSpan<=0) return;
        // View edges only clip display, never the footprint stored in the track.
        x0=std::max(0,int(std::floor((timeStart+(x-radius)/w*timeSpan)*Spectrogram::columnsPerSecond)));
        x1=int(std::ceil((timeStart+(x+radius)/w*timeSpan)*Spectrogram::columnsPerSecond));
        y0=std::max(0,int(std::floor(top-(y+radius)/h*(top-bottom))));
        y1=std::min(rowCount-1,int(std::ceil(top-(y-radius)/h*(top-bottom))));
    }
    template<class Predicate,class Callback> void visitIf(Predicate accept,Callback apply) const {
        for(int row=y0;row<=y1;++row) {
            float dy=(top-row)/(top-bottom)*h-y;
            for(int col=x0;col<=x1;++col) {
                if(!accept(col,row)) continue;
                float dx=(float(col)/Spectrogram::columnsPerSecond-timeStart)/timeSpan*w-x;
                float d=std::hypot(dx,dy)/radius;
                if(d<=1) apply(col,row,pressure*brushFalloff(d,softness));
            }
        }
    }
    template<class Callback> void visit(Callback apply) const {
        visitIf([](int,int){return true;},apply);
    }
};
inline float compositeBrush(float existing,float opacity,bool erase) {
    if(opacity<=0 || (!erase && opacity<Spectrogram::minimumEnergy)) return existing;
    float result=erase?std::min(existing,1-opacity):std::max(existing,opacity);
    return result<Spectrogram::minimumEnergy?0.0f:result;
}
}
