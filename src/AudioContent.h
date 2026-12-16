#pragma once
#include <cmath>
#include <span>
namespace drawdaw {
// -80 dBFS before master gain: zero-crossings and internal silences are retained;
// only the trailing below-threshold region is excluded from playback/looping.
inline constexpr float contentSilenceThreshold=.0001f;
inline int findContentEnd(std::span<const float> audio) {
    for(size_t i=audio.size();i>0;--i) if(std::abs(audio[i-1])>=contentSilenceThreshold) return int(i);
    return 0;
}
}
