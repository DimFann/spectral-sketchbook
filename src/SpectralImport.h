#pragma once
#include "Spectrogram.h"
#include <span>
#include "ImportControl.h"
namespace drawdaw { Spectrogram analyzeAudio(std::span<const float> pcm,ImportControl* control=nullptr); }
