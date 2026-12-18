#pragma once
#include "Spectrogram.h"
#include <algorithm>
namespace drawdaw {
// View coordinates stay in 0..699, while the transform selects musical pitch
// or linear Hz. Stored layer rows remain independent of the view resolution.
struct PitchViewport {
    static constexpr float defaultSpan=Spectrogram::rows-1;
    static constexpr float minZoom=1,maxZoom=8,spectrumMaxZoom=64;
    static constexpr float initialZoom=3,initialBottom=(defaultSpan-defaultSpan/initialZoom)*.5f;
    float bottom=0,zoom=1;
    bool linear=false;
    float maximumZoom() const {return linear?spectrumMaxZoom:maxZoom;}
    float span() const {return std::min(defaultSpan,defaultSpan/zoom);}
    float maxBottom() const {return defaultSpan-span();}
    float top() const {return bottom+span();}
    double frequencyAt(float normalizedY) const {
        double axis=std::clamp(double(top()-normalizedY*span()),0.0,double(defaultSpan));
        return linear?Spectrogram::minFrequency+axis/defaultSpan*(Spectrogram::maxFrequency-Spectrogram::minFrequency):Spectrogram::frequency(axis);
    }
    float axisForFrequency(double hz) const {
        return linear?float((hz-Spectrogram::minFrequency)/(Spectrogram::maxFrequency-Spectrogram::minFrequency)*defaultSpan):float(Spectrogram::rowForFrequency(hz));
    }
    void setLinear(bool value) {
        if(value==linear) return;
        double low=frequencyAt(1),high=frequencyAt(0);linear=value;
        float a=axisForFrequency(low),b=axisForFrequency(high);
        zoom=std::clamp(defaultSpan/std::max(.00001f,b-a),minZoom,maximumZoom());
        bottom=std::clamp((a+b-span())*.5f,0.0f,maxBottom());
    }
    void setZoom(float value,float anchor=.5f) {
        float axis=top()-anchor*span();
        zoom=std::clamp(value,minZoom,maximumZoom());
        bottom=std::clamp(axis-(1-anchor)*span(),0.0f,maxBottom());
    }
    void setDefaultZoom() {
        bool mode=linear;setLinear(false);setZoom(initialZoom);setLinear(mode);
    }
    void scroll(float rows) {bottom=std::clamp(bottom+rows,0.0f,maxBottom());}
    void pan(float dy,float height) {if(height>0) scroll(dy/height*span());}
    void reset() {bottom=0;zoom=1;}
    float rowAt(float normalizedY) const {return linear?float(Spectrogram::rowForFrequency(frequencyAt(normalizedY))):top()-normalizedY*span();}
    float normalizedY(float row) const {return linear?(top()-axisForFrequency(Spectrogram::frequency(row)))/span():(top()-row)/span();}
};
}
