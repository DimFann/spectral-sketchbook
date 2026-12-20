#pragma once
#include "Spectrogram.h"
#include <optional>
namespace drawdaw {
// Keeps only the previous grid and mixed PCM, not a PCM buffer per pitch row.
class SynthesisCache {
    int channel=0;
    uint64_t backendRevision=0;
    std::optional<Spectrogram> previous;
    std::vector<float> audio;
    std::vector<float> retainedAudio;
    // Unclipped source + tones, so a source-filter patch need not regenerate
    // unrelated oscillators throughout the filter's overlap margin.
    std::vector<float> mixedAudio;
    bool retainedAdditions=false;
    bool retainedReductions=false,retainedPresent=false;
    std::vector<std::unique_ptr<SynthesisCache>> layerCaches;
    std::vector<float> renderLayer(const Spectrogram& image,ImportControl* control);
public:
    struct Work {size_t toneSamples=0,retainedSamples=0;};
private:
    Work work;
public:
    explicit SynthesisCache(int outputChannel=0):channel(outputChannel) {}
    std::vector<float> render(const Spectrogram& image,ImportControl* control=nullptr);
    Work lastWork() const {return work;}
};
struct StereoSynthesisCache {SynthesisCache left{-1},right{1};};
}
