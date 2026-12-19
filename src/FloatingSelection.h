#pragma once
#include "SelectionEdit.h"
#include "LassoEdit.h"
#include <memory>

namespace drawdaw {
// Session-only hidden layer. Its source is immutable until Enter commits the
// composed result; Delete commits only the original source hole, while
// cancelling simply discards the float, including pasted material.
struct FloatingSelection {
    std::shared_ptr<const Spectrogram> source;
    std::shared_ptr<const SelectionClip> pasted;
    int layer=0,first=0,last=0,at=0;
    std::shared_ptr<const SelectionRegion> region;
    int rowShift=0;
    double baseRowShift=0;
    uint64_t session=0;
    bool commitRequested=false;
    bool deleteRequested=false;
    bool active() const {return bool(source);}
    int samples() const {return pasted?pasted->samples:last-first;}
    void beginMove(const Spectrogram& image,int target,int begin,int end) {
        static uint64_t serial=0;source=deferredShared<const Spectrogram>(image);pasted.reset();
        layer=target;first=begin;last=end;at=begin;session=++serial;commitRequested=false;deleteRequested=false;region.reset();rowShift=0;baseRowShift=0;
    }
    void beginPaste(const Spectrogram& image,int target,std::shared_ptr<const SelectionClip> clip,int position) {
        beginMove(image,target,0,clip->samples);pasted=std::move(clip);at=std::max(0,position);region=pasted->region;
        if(region) {first=region->firstSample();last=region->lastSample();}
    }
    // Run on an edit worker: remove the captured source, never its destination.
    Spectrogram withoutFloating(ImportControl* control=nullptr) const {
        auto result=*source;
        if(!pasted) {
            if(region) deleteRegionSelection(result.layer(layer),region,control);
            else deleteSelection(result.layer(layer),first,last,control);
        }
        return result;
    }
    void clear() {source.reset();pasted.reset();region.reset();commitRequested=deleteRequested=false;rowShift=0;}
};
}
