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
    static constexpr size_t limit=64;
    void begin(const Spectrogram& image) {
        if(!before) before=image;
    }
    bool commit(const Spectrogram& image) {
        if(!before) return false;
        bool changed=*before!=image;
        if(changed) {
            if(past.size()==limit) past.pop_front();
            past.push_back(std::move(*before));
            future.clear();
            auto bytes=[&] {
                size_t count=0;std::unordered_set<const void*> shared;
                for(const auto& s:past) {
                    count+=s.energy.size()*sizeof(float);
                    count+=s.timbre.size()*sizeof(WaveMix);
                    if(s.sourcePcm && shared.insert(s.sourcePcm.get()).second) count+=s.sourcePcm->size()*sizeof(float);
                    if(s.reference && shared.insert(s.reference.get()).second) count+=s.reference->energy.size()*sizeof(float);
                }
                return count;
            };
            while(past.size()>1 && bytes()>128*1024*1024) past.pop_front();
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
    bool restore(Spectrogram& image,Snapshots& from,Snapshots& to) {
        // Callers finish any active transaction before moving through history.
        if(before || from.empty()) return false;
        to.push_back(std::move(image));
        image=std::move(from.back());from.pop_back();
        return true;
    }
};
}
