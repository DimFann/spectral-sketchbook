#pragma once
#include "Spectrogram.h"
#include <algorithm>

namespace drawdaw {
// The default viewport shows the complete 1 Hz to Nyquist range.
struct PitchViewport {
    static constexpr float defaultSpan=Spectrogram::rows-1;
    static constexpr float minZoom=defaultSpan/(Spectrogram::rows-1),maxZoom=8;
    static constexpr float initialZoom=3,initialBottom=(defaultSpan-defaultSpan/initialZoom)*.5f;
    float bottom=0,zoom=1;
    float span() const {return std::min(float(Spectrogram::rows-1),defaultSpan/zoom);}
    float maxBottom() const {return Spectrogram::rows-1-span();}
    float top() const {return bottom+span();}
    void setZoom(float value,float anchor=.5f) {
        float row=rowAt(anchor);
        zoom=std::clamp(value,minZoom,maxZoom);
        bottom=std::clamp(row-(1-anchor)*span(),0.0f,maxBottom());
    }
    void scroll(float rows) {bottom=std::clamp(bottom+rows,0.0f,maxBottom());}
    void pan(float dy,float height) {if(height>0) scroll(dy/height*span());}
    void reset() {bottom=0;zoom=1;}
    float rowAt(float normalizedY) const {return top()-normalizedY*span();}
    float normalizedY(float row) const {return (top()-row)/span();}
};
}
