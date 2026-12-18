#pragma once
#include <algorithm>
#include <limits>
#include <cmath>
#include "Spectrogram.h"
namespace drawdaw {
struct TimeViewport {
    float start=0,zoom=1;
    static constexpr float defaultSpan=2,minZoom=.125f,maxZoom=8;
    static constexpr float initialZoom=.87f;
    static constexpr float maxStart=float(std::numeric_limits<int>::max()/Spectrogram::sampleRate)-defaultSpan/minZoom-1;
    static constexpr float minStart=-maxStart;
    float span() const {return defaultSpan/zoom;}
    void setZoom(float value,float anchor=.5f) {
        float center=timeAt(anchor);
        zoom=std::clamp(value,minZoom,maxZoom);
        start=std::clamp(center-span()*anchor,minStart,maxStart);
    }
    void zoomAtPlayhead(float value,float playhead) {
        float anchor=normalizedX(playhead);
        if(anchor<0 || anchor>1) {start=playhead-span()*.5f;anchor=.5f;}
        setZoom(value,anchor);
    }
    void scroll(float seconds) {start=std::clamp(start+seconds,minStart,maxStart);}
    void pan(float dx,float width) {if(width>0) scroll(-dx/width*span());}
    float timeAt(float normalizedX) const {return start+normalizedX*span();}
    float normalizedX(float time) const {return (time-start)/span();}
};
}
