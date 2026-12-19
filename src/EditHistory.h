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
        while(past.size()>size_t(stepLimit)) dropOldest(past);
        while(future.size()>size_t(stepLimit)) dropOldest(future);
    }
    bool hasTransaction() const {return before.has_value();}
    void begin(const Spectrogram& image) {
        if(!before) before=image;
    }
    bool commit(const Spectrogram& image,std::optional<bool> knownChanged=std::nullopt) {
        if(!before) return false;
        bool changed=knownChanged.value_or(false);
        if(!knownChanged) changed=*before!=image;
        if(changed) {
            if(past.size()==size_t(stepLimit)) dropOldest(past);
            size_t bytes=before->retainedBytesComparedTo(image);retainedBytes+=bytes;
            past.push_back({std::move(*before),bytes});
            if(!future.empty()) {
                for(const auto& entry:future) retainedBytes-=entry.bytes;
                DeferredCleanup::instance().enqueue([retired=std::move(future)]() mutable {retired.clear();});future.clear();
            }
            while(past.size()>1 && retainedBytes>512*1024*1024) dropOldest(past);
        }
        before.reset();
        return changed;
    }
    bool undo(Spectrogram& image) {return restore(image,past,future);}
    bool redo(Spectrogram& image) {return restore(image,future,past);}
private:
    struct Entry {Spectrogram image;size_t bytes=0;};
    using Snapshots=std::deque<Entry>;
    Snapshots past,future;
    std::optional<Spectrogram> before;
    int stepLimit=defaultLimit;
    size_t retainedBytes=0;
    void dropOldest(Snapshots& snapshots) {
        retainedBytes-=snapshots.front().bytes;
        DeferredCleanup::instance().enqueue([retired=std::move(snapshots.front())]() mutable {});
        snapshots.pop_front();
    }
    bool restore(Spectrogram& image,Snapshots& from,Snapshots& to) {
        // Callers finish any active transaction before moving through history.
        if(before || from.empty()) return false;
        // Stored phases and retained audio are document data. The brush's
        // randomization checkbox is outside these snapshots.
        to.push_back({std::move(image),from.back().bytes});
        image=std::move(from.back().image);from.pop_back();
        return true;
    }
};
}
