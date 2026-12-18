#pragma once
#include "Spectrogram.h"
#include <span>
#include "ImportControl.h"
namespace drawdaw {
Spectrogram analyzeMagnitude(std::span<const float> pcm,ImportControl* control=nullptr,bool linearBins=false);
Spectrogram analyzeAudio(std::span<const float> pcm,ImportControl* control=nullptr);
// Worker-owned cache: only FFT windows overlapping changed PCM are analyzed.
// Results remain immutable so the UI can keep displaying the previous snapshot.
class MagnitudeCache {
    std::shared_ptr<const std::vector<float>> previousPcm;
    std::shared_ptr<const Spectrogram> previousImage;
    size_t transformed=0;
public:
    std::shared_ptr<const Spectrogram> analyze(std::shared_ptr<const std::vector<float>> pcm,ImportControl* control=nullptr);
    size_t transformedColumns() const {return transformed;}
};
}
