#pragma once
#include "WaveMix.h"
#include <array>

namespace drawdaw {
enum class ColorVision {Off,Protanopia,Deuteranopia,Tritanopia};
inline constexpr std::array colorVisionNames={"Off (standard colors)","Protanopia / protanomaly (red weakness)",
    "Deuteranopia / deuteranomaly (green weakness)","Tritanopia / tritanomaly (blue weakness)"};
inline constexpr std::array waveformNames={"Sine","Triangle","Square","Sawtooth"};
inline WaveMix saturateBlend(WaveMix color,float purity) {
    float peak=std::max({color.r,color.g,color.b}),low=std::min({color.r,color.g,color.b}),span=peak-low;
    if(span<=.000001f) return color;
    // Preserve hue and peak brightness; true neutral mixtures remain neutral.
    float amount=.25f*(1-std::clamp(purity,0.0f,1.0f));
    float scale=std::min(peak/span,1+amount);
    return {std::clamp(peak-(peak-color.r)*scale,0.0f,peak),std::clamp(peak-(peak-color.g)*scale,0.0f,peak),std::clamp(peak-(peak-color.b)*scale,0.0f,peak)};
}
inline WaveMix pickerWave(int band,float x) {
    WaveMix wave=band==0?WaveMix{0,0,1}:band==1?WaveMix{0,.5f,.5f}:band==2?WaveMix{0,1,0}:WaveMix{1,0,0};
    x=std::clamp(x,0.0f,1.0f);wave.left=1-x;wave.right=x;return wave;
}
inline int waveformBand(WaveMix wave) {
    auto w=wave.weights();std::array weights={w.sine,w.triangle,w.square,w.saw};
    return int(std::max_element(weights.begin(),weights.end())-weights.begin());
}
// All modes retain blue SIN, teal TRI, amber SQR and rose SAW identities.
// Adaptations shift hue/saturation and value emphasis within those families.
inline WaveMix paletteColor(WaveMix wave,ColorVision vision) {
    auto hsv=[](float h,float s,float v) {
        h-=std::floor(h);float f=h*6;int sector=int(f);f-=sector;
        float p=v*(1-s),q=v*(1-s*f),t=v*(1-s*(1-f));
        switch(sector%6) {
        case 0:return WaveMix{v,t,p};case 1:return WaveMix{q,v,p};case 2:return WaveMix{p,v,t};
        case 3:return WaveMix{p,q,v};case 4:return WaveMix{t,p,v};default:return WaveMix{v,p,q};
        }
    };
    std::array hue={.60f,.47f,.12f,.94f},sat={.99f,.98f,1.0f,.98f},value={.99f,.94f,.99f,.98f};
    if(vision==ColorVision::Protanopia) {
        hue={.60f,.49f,.13f,.90f};sat={.98f,.91f,.99f,.88f};value={1.0f,.84f,1.0f,.94f};
    } else if(vision==ColorVision::Deuteranopia) {
        hue={.61f,.50f,.105f,.90f};sat={.98f,.90f,.99f,.89f};value={.99f,.82f,1.0f,.95f};
    } else if(vision==ColorVision::Tritanopia) {
        hue={.63f,.435f,.095f,.975f};sat={.93f,.99f,.98f,.90f};value={.92f,.98f,1.0f,.99f};
    }
    auto w=wave.weights();std::array weights={w.sine,w.triangle,w.square,w.saw};WaveMix result{0,0,0};
    for(int band=0;band<4;++band) {
        auto c=hsv(hue[band],sat[band],value[band]);
        result.r+=weights[band]*c.r;result.g+=weights[band]*c.g;result.b+=weights[band]*c.b;
    }
    return saturateBlend(result,std::max({w.sine,w.triangle,w.square,w.saw}));
}
inline WaveMix soundColor(WaveMix wave,ColorVision vision) {
    static const auto table=[] {
        std::array<std::array<WaveMix,4>,4> colors{};
        for(int mode=0;mode<4;++mode) for(int band=0;band<4;++band)
            colors[mode][band]=paletteColor(pickerWave(band,.5f),ColorVision(mode));
        return colors;
    }();
    auto w=wave.weights();std::array weights={w.sine,w.triangle,w.square,w.saw};WaveMix out{0,0,0};
    const auto& colors=table[size_t(std::clamp(int(vision),0,3))];
    for(int band=0;band<4;++band) {
        const auto& c=colors[band];out.r+=c.r*weights[band];out.g+=c.g*weights[band];out.b+=c.b*weights[band];
    }
    return saturateBlend(out,std::max({w.sine,w.triangle,w.square,w.saw}));
}
}
