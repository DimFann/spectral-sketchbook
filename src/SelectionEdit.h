#pragma once
#include "Spectrogram.h"
#include "ImportControl.h"
#include "SelectionRegion.h"

namespace drawdaw {
struct SelectionClip {Spectrogram layer;int samples=0;std::shared_ptr<const SelectionRegion> region;};
struct SelectionMove {Spectrogram source;int first=0,last=0;};
SelectionMove prepareSelectionMove(const Spectrogram& layer,int first,int last,ImportControl* control=nullptr);
void moveSelection(Spectrogram& layer,const SelectionMove& move,int at,ImportControl* control=nullptr);
SelectionClip copySelection(const Spectrogram& layer,int first,int last,ImportControl* control=nullptr);
void deleteSelection(Spectrogram& layer,int first,int last,ImportControl* control=nullptr);
void keepSelection(Spectrogram& layer,int first,int last,ImportControl* control=nullptr);
void pasteSelection(Spectrogram& layer,const SelectionClip& clip,int at,ImportControl* control=nullptr);
void moveSelection(Spectrogram& layer,int first,int last,int at,ImportControl* control=nullptr);
}
