#pragma once
#include <atomic>
#include <algorithm>
namespace drawdaw {
enum class ImportPhase {Reading,Decoding,Analyzing,Rendering,Complete};
struct ImportCancelled {};
struct ImportControl {
    std::atomic<bool> cancelRequested{false};
    std::atomic<float> progress{0};
    std::atomic<ImportPhase> phase{ImportPhase::Reading};
    void checkpoint() const {if(cancelRequested.load()) throw ImportCancelled{};}
    void report(float value) {progress=std::clamp(value,progress.load(),1.0f);}
};
}
