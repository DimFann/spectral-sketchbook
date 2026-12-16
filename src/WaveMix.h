#pragma once
#include <algorithm>
#include <cmath>

namespace drawdaw {
// Also used for amplitude-weighted color densities in the canvas.
struct WaveMix {
    float r=0,g=0,b=1;
    bool operator==(const WaveMix&) const = default;
    WaveMix normalized() const {
        float sum=r+g+b;
        return sum>0?WaveMix{r/sum,g/sum,b/sum}:WaveMix{};
    }
    WaveMix display() const {
        float peak=std::max({r,g,b});
        return peak>0?WaveMix{r/peak,g/peak,b/peak}:WaveMix{};
    }
    WaveMix scaled(float amount) const {return {r*amount,g*amount,b*amount};}
    static WaveMix interpolate(WaveMix a,WaveMix b,float t) {
        return {std::lerp(a.r,b.r,t),std::lerp(a.g,b.g,t),std::lerp(a.b,b.b,t)};
    }
    static WaveMix triangle(float x,float y) {
        float red=1-y,green=x-red*.5f,blue=1-red-green;
        return WaveMix{std::max(0.0f,red),std::max(0.0f,green),std::max(0.0f,blue)}.normalized();
    }
    struct Weights {float saw,square,sine,triangle;};
    Weights weights() const {
        auto n=normalized();
        return {n.r,std::max(0.0f,n.g-n.b),std::max(0.0f,n.b-n.g),2*std::min(n.g,n.b)};
    }
};
// A max operation on each color density is order-independent and idempotent:
// more input events from the same stamp cannot change its loudness or hue.
inline WaveMix compositeWave(WaveMix existing,float oldEnergy,float newEnergy,float opacity,WaveMix paint,bool erase) {
    if(newEnergy<=0) return {0,0,0};
    if(erase) return oldEnergy>0?existing.scaled(newEnergy/oldEnergy):WaveMix{0,0,0};
    auto incoming=paint.normalized().scaled(opacity);
    return {std::max(existing.r,incoming.r),std::max(existing.g,incoming.g),std::max(existing.b,incoming.b)};
}
}
