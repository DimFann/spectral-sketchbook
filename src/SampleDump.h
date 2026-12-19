#pragma once
#include "Spectrogram.h"
#include "ImportControl.h"
#include <filesystem>

namespace drawdaw {
struct SampleDumpContext {
    std::string projectPath,lastStatus;
    bool modified=false,floatingSelection=false;
    unsigned documentRevision=0,audioRevision=0;
    std::shared_ptr<const std::vector<float>> playbackMono;
};
struct SampleDumpResult {
    bool success=false,cancelled=false;
    size_t invalidValues=0;
    std::string error;
};
// Diagnostic-only text export. Never normalizes, validates away, or synthesizes
// document data. Nonfinite/out-of-range values retain their exact IEEE bits.
SampleDumpResult dumpSampleValues(const std::filesystem::path&,const Spectrogram&,
                                 const SampleDumpContext& context={},ImportControl* control=nullptr);
}
