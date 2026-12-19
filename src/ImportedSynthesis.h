#pragma once
#include "Spectrogram.h"
#include "ImportControl.h"
namespace drawdaw {
struct ImportedEdits {bool reductions=false,additions=false,retained=false;};
ImportedEdits inspectImportedEdits(const Spectrogram&,ImportControl* control=nullptr);
// Range rendering includes every overlapping FFT window, preserving the same
// normalization and phase as a full render at both patch boundaries.
std::vector<float> renderImportedSource(const Spectrogram&,bool filtered,ImportControl* control=nullptr,int channel=0,int first=0,int last=-1);
}
