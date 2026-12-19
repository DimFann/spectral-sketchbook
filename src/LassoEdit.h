#pragma once
#include "SelectionEdit.h"
#include "SelectionRegion.h"

namespace drawdaw {
struct RegionMove {Spectrogram selected,remaining;std::shared_ptr<const SelectionRegion> region;};
RegionMove prepareRegionMove(const Spectrogram&,std::shared_ptr<const SelectionRegion>,ImportControl* control=nullptr);
SelectionClip copyRegionSelection(const Spectrogram&,std::shared_ptr<const SelectionRegion>,ImportControl* control=nullptr);
void deleteRegionSelection(Spectrogram&,std::shared_ptr<const SelectionRegion>,ImportControl* control=nullptr);
void moveRegionSelection(Spectrogram&,const RegionMove&,int at,int rowShift,ImportControl* control=nullptr);
void pasteRegionSelection(Spectrogram&,const SelectionClip&,int at,int rowShift,ImportControl* control=nullptr);
}
