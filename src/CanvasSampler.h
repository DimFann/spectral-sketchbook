#pragma once
#include "CanvasSampling.h"
#include <optional>

namespace drawdaw {
// Read sound densities at the pointer, independent of display palette or zoom.
// Untouched imported audio has no oscillator color and is not sampleable.
inline std::optional<WaveMix> sampleCanvasSound(const Spectrogram& image,float seconds,double hz) {
    if(!std::isfinite(seconds) || seconds<0 || !std::isfinite(hz)) return {};
    CanvasColumn column(0,0,0);column.center=seconds*Spectrogram::columnsPerSecond;
    column.compressed=false;
    WaveMix density{0,0,0};
    for(int i=0;i<image.layerCount();++i) {
        const auto& layer=image.layer(i);
        if(!layer.visible) continue;
        CanvasPitch pitch(layer,hz,hz,hz);
        auto value=sampleMappedLayer(layer,nullptr,pitch,column);
        if(value.energy>0) density=WaveMix::add(density,value.density);
    }
    if(density.total()<=0) return {};
    return density.explicitDensities().normalized();
}
}
