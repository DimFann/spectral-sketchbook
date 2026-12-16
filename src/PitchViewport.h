#pragma once
#include "Spectrogram.h"
#include <algorithm>

namespace drawdaw {
// The initial six-octave viewport preserves C2-C8 at its existing scale.
struct PitchViewport {
    static constexpr float span=288;
    static constexpr float maxBottom=Spectrogram::rows-1-span;
    float bottom=0;
    float top() const {return bottom+span;}
    void scroll(float rows) {bottom=std::clamp(bottom+rows,0.0f,maxBottom);}
    void pan(float dy,float height) {if(height>0) scroll(dy/height*span);}
    void reset() {bottom=0;}
    float rowAt(float normalizedY) const {return top()-normalizedY*span;}
    float normalizedY(float row) const {return (top()-row)/span;}
};
}
