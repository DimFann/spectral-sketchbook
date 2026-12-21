#pragma once
#include "Instrument.h"
#include "ImportControl.h"
#include <string_view>

namespace drawdaw {
struct ScoreNote {double start,end,hz;float strength;};
std::vector<ScoreNote> parseScore(std::string_view text);
std::string layerScore(const Spectrogram& layer);
void paintScore(Spectrogram& layer,std::span<const ScoreNote> notes,const InstrumentSettings& settings,
                WaveMix wave,bool replace,ImportControl* control=nullptr);
}
