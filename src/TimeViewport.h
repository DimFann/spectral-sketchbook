#pragma once
#include <algorithm>
#include <limits>
#include <cmath>
#include "Spectrogram.h"
namespace drawdaw {
struct TimeViewport {
    float start=0,zoom=1;
    static constexpr float defaultSpan=2,minZoom=.125f,maxZoom=8;
    static constexpr float maxStart=float(std::numeric_limits<int>::max()/Spectrogram::sampleRate)-defaultSpan/minZoom-1;
    float span() const {return defaultSpan/zoom;}
    void setZoom(float value,float anchor=.5f) {
        float center=timeAt(anchor);
        zoom=std::clamp(value,minZoom,maxZoom);
        start=std::clamp(center-span()*anchor,0.0f,maxStart);
    }
    void scroll(float seconds) {start=std::clamp(start+seconds,0.0f,maxStart);}
    void pan(float dx,float width) {if(width>0) scroll(-dx/width*span());}
    float timeAt(float normalizedX) const {return start+normalizedX*span();}
    float normalizedX(float time) const {return (time-start)/span();}
};
}
