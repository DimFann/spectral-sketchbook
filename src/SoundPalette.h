#pragma once
#include "WaveMix.h"
#include <array>

namespace drawdaw {
enum class ColorVision {Off,Protanopia,Deuteranopia,Tritanopia};
inline constexpr std::array colorVisionNames={"Off (standard colors)","Protanopia / protanomaly (red weakness)",
    "Deuteranopia / deuteranomaly (green weakness)","Tritanopia / tritanomaly (blue weakness)"};
inline constexpr std::array waveformNames={"Sine","Triangle","Square","Sawtooth"};
inline WaveMix pickerWave(int band,float x) {
    WaveMix wave=band==0?WaveMix{0,0,1}:band==1?WaveMix{0,.5f,.5f}:band==2?WaveMix{0,1,0}:WaveMix{1,0,0};
    x=std::clamp(x,0.0f,1.0f);wave.left=1-x;wave.right=x;return wave;
}
inline int waveformBand(WaveMix wave) {
    auto w=wave.weights();std::array weights={w.sine,w.triangle,w.square,w.saw};
    return int(std::max_element(weights.begin(),weights.end())-weights.begin());
}
// These are purpose-built display palettes, never oscillator coefficients.
// Constant luminance across pan keeps the four waveform tiers apart.
// Neutral colors are reserved for the true stereo midpoint in adapted palettes.
inline WaveMix paletteColor(WaveMix wave,ColorVision vision) {
    auto w=wave.weights();
    float tier=w.sine+2.0f/3*w.triangle+1.0f/3*w.square;
    float p=wave.pan(),t=std::abs(p);
    WaveMix left,center,right;
    if(vision==ColorVision::Off) {
        left={.91f,.12f,.23f};center={.61f,.20f,.82f};right={.13f,.38f,.94f};
    } else if(vision==ColorVision::Tritanopia) {
        left={.03f,.66f,.65f};center={.55f,.55f,.55f};right={.91f,.25f,.34f};
    } else if(vision==ColorVision::Protanopia) {
        left={.10f,.43f,.79f};center={.55f,.55f,.55f};right={.94f,.64f,.08f};
    } else {
        left={.08f,.40f,.82f};center={.55f,.55f,.55f};right={.91f,.51f,.08f};
    }
    auto hue=WaveMix::interpolate(center,p<0?left:right,t);
    // Linear luminance normalization keeps band brightness independent of hue.
    auto linear=[](float c) {return c<=.04045f?c/12.92f:std::pow((c+.055f)/1.055f,2.4f);};
    auto srgb=[](float c) {return c<=.0031308f?12.92f*c:1.055f*std::pow(c,1/2.4f)-.055f;};
    float r=linear(hue.r),g=linear(hue.g),b=linear(hue.b);
    float luminance=.2126f*r+.7152f*g+.0722f*b;
    float target=.12f+.48f*tier;
    // Mix toward a neutral of the target luminance to stay in gamut, avoiding
    // clipping that would erase the lightness differences between waveforms.
    float scale=target/std::max(.0001f,luminance);r*=scale;g*=scale;b*=scale;
    float peak=std::max({r,g,b}),chroma=peak> .92f?(.92f-target)/(peak-target):1;
    return {srgb(std::lerp(target,r,chroma)),srgb(std::lerp(target,g,chroma)),srgb(std::lerp(target,b,chroma))};
}
inline WaveMix soundColor(WaveMix wave,ColorVision vision) {
    static const auto table=[] {
        std::array<std::array<std::array<WaveMix,257>,4>,4> colors{};
        for(int mode=0;mode<4;++mode) for(int band=0;band<4;++band) for(int x=0;x<=256;++x)
            colors[mode][band][x]=paletteColor(pickerWave(band,float(x)/256),ColorVision(mode));
        return colors;
    }();
    float x=(wave.pan()+1)*128;int index=std::min(int(x),255);float fraction=x-index;
    auto w=wave.weights();std::array weights={w.sine,w.triangle,w.square,w.saw};WaveMix out{0,0,0};
    const auto& bands=table[size_t(std::clamp(int(vision),0,3))];
    for(int band=0;band<4;++band) {
        auto c=WaveMix::interpolate(bands[band][index],bands[band][index+1],fraction);
        out.r+=c.r*weights[band];out.g+=c.g*weights[band];out.b+=c.b*weights[band];
    }
    return out;
}
}
