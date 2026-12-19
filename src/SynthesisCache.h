#pragma once
#include "Spectrogram.h"
#include <optional>
namespace drawdaw {
// Keeps only the previous grid and mixed PCM, not a PCM buffer per pitch row.
class SynthesisCache {
    int channel=0;
    std::optional<Spectrogram> previous;
    std::vector<float> audio;
    std::vector<std::unique_ptr<SynthesisCache>> layerCaches;
    std::vector<float> renderLayer(const Spectrogram& image);
public:
    explicit SynthesisCache(int outputChannel=0):channel(outputChannel) {}
    std::vector<float> render(const Spectrogram& image);
};
}
