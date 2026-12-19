#pragma once
#include "Spectrogram.h"
#include "ImportControl.h"
namespace drawdaw {
struct ImportedEdits {bool reductions=false,additions=false;};
ImportedEdits inspectImportedEdits(const Spectrogram&,ImportControl* control=nullptr);
std::vector<float> renderImportedSource(const Spectrogram&,bool filtered,ImportControl* control=nullptr,int channel=0);
}
