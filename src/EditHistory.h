#pragma once
#include "Spectrogram.h"
#include <deque>
#include <optional>
#include <utility>
#include <unordered_set>

namespace drawdaw {
// One transaction per stroke or Clear. Unchanged edits preserve the redo branch.
class EditHistory {
public:
    static constexpr int minimumLimit=16,maximumLimit=512,defaultLimit=128;
    explicit EditHistory(int steps=defaultLimit) {setLimit(steps);}
    int limit() const {return stepLimit;}
    void setLimit(int steps) {
        stepLimit=std::clamp(steps,minimumLimit,maximumLimit);
        while(past.size()>size_t(stepLimit)) past.pop_front();
        while(future.size()>size_t(stepLimit)) future.pop_front();
    }
    bool hasTransaction() const {return before.has_value();}
    void begin(const Spectrogram& image) {
        if(!before) before=image;
    }
    bool commit(const Spectrogram& image) {
        if(!before) return false;
        bool changed=*before!=image;
        if(changed) {
            if(past.size()==size_t(stepLimit)) past.pop_front();
            past.push_back(std::move(*before));
            future.clear();
            auto bytes=[&] {
                size_t count=0;std::unordered_set<const void*> shared;
                for(const auto& s:past) {
                    for(int i=0;i<s.layerCount();++i) {
                        const auto& l=s.layer(i);
                        count+=l.energy.size()*sizeof(float)+l.timbre.size()*sizeof(WaveMix)+l.phaseSeeds.size()*sizeof(uint32_t);
                        if(l.sourcePcm && shared.insert(l.sourcePcm.get()).second) count+=l.sourcePcm->size()*sizeof(float);
                        if(l.reference && shared.insert(l.reference.get()).second) count+=l.reference->energy.size()*sizeof(float);
                    }
                }
                return count;
            };
            while(past.size()>1 && bytes()>512*1024*1024) past.pop_front();
        }
        before.reset();
        return changed;
    }
    bool undo(Spectrogram& image) {return restore(image,past,future);}
    bool redo(Spectrogram& image) {return restore(image,future,past);}
private:
    using Snapshots=std::deque<Spectrogram>;
    Snapshots past,future;
    std::optional<Spectrogram> before;
    int stepLimit=defaultLimit;
    bool restore(Spectrogram& image,Snapshots& from,Snapshots& to) {
        // Callers finish any active transaction before moving through history.
        if(before || from.empty()) return false;
        // Phase is a layer sound setting independent of the paint history.
        // Stable session identities also survive layer renaming.
        auto& restored=from.back();
        for(int i=0;i<restored.layerCount();++i) for(int j=0;j<image.layerCount();++j)
            if(restored.layer(i).layerIdentity==image.layer(j).layerIdentity) restored.layer(i).phaseSeed=image.layer(j).phaseSeed;
        to.push_back(std::move(image));
        image=std::move(from.back());from.pop_back();
        return true;
    }
};
}
