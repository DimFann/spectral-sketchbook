#pragma once
#include "Spectrogram.h"
#include <optional>
namespace drawdaw {
// Keeps only the previous grid and mixed PCM, not a PCM buffer per pitch row.
class SynthesisCache {
    std::optional<Spectrogram> previous;
    std::vector<float> audio;
public:
    std::vector<float> render(const Spectrogram& image);
};
}
