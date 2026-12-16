#pragma once
#include <algorithm>
#include <cmath>
namespace drawdaw {
inline float brushFalloff(float distance,float softness) {
    if(distance>1) return 0;
    softness=std::clamp(softness,0.0f,2.0f);
    if(softness<.001f) return 1;
    float edge=std::clamp((1-distance)/std::min(softness,1.0f),0.0f,1.0f);
    float smooth=edge*edge*(3-2*edge);
    return softness<=1?smooth:std::pow(smooth,1+3*(softness-1));
}
}
