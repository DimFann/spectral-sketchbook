#pragma once
#include <algorithm>
#include <cmath>

namespace drawdaw {
// Also used for amplitude-weighted color densities in the canvas.
struct WaveMix {
    float r=0,g=0,b=1;
    // Independent stereo densities; both zero denotes legacy centered paint.
    float left=0,right=0;
    float pan() const {return left+right>0?std::clamp((right-left)/(right+left),-1.0f,1.0f):0;}
    float channelGain(int channel) const {
        float p=pan();return channel<0?1-std::max(0.0f,p):channel>0?1+std::min(0.0f,p):1;
    }
    bool operator==(const WaveMix&) const = default;
    WaveMix normalized() const {
        float sum=r+g+b;
        return sum>0?WaveMix{r/sum,g/sum,b/sum,left/sum,right/sum}:WaveMix{};
    }
    WaveMix display() const {
        float peak=std::max({r,g,b});
        return peak>0?WaveMix{r/peak,g/peak,b/peak}:WaveMix{};
    }
    WaveMix scaled(float amount) const {return {r*amount,g*amount,b*amount,left*amount,right*amount};}
    static WaveMix interpolate(WaveMix a,WaveMix b,float t) {
        if(a.left+a.right+b.left+b.right>0) {a=a.withStereo();b=b.withStereo();}
        return {std::lerp(a.r,b.r,t),std::lerp(a.g,b.g,t),std::lerp(a.b,b.b,t),std::lerp(a.left,b.left,t),std::lerp(a.right,b.right,t)};
    }
    WaveMix withStereo() const {
        auto copy=*this;if(left+right==0) copy.left=copy.right=(r+g+b)*.5f;return copy;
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
    if(existing.left+existing.right+incoming.left+incoming.right>0) {existing=existing.withStereo();incoming=incoming.withStereo();}
    return {std::max(existing.r,incoming.r),std::max(existing.g,incoming.g),std::max(existing.b,incoming.b),
            std::max(existing.left,incoming.left),std::max(existing.right,incoming.right)};
}
}
