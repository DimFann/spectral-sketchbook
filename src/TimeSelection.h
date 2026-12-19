#pragma once
#include "Spectrogram.h"
#include "SelectionRegion.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace drawdaw {
struct TimeSelection {
    enum class Drag {None,Create,Left,Right,Move};
    double start=0,end=0,anchor=0,originalStart=0,originalEnd=0;
    uint64_t layer=0;
    bool floating=false;
    bool lasso=false,spectral=false;
    SelectionRegion outline;
    double timeShift=0,rowShift=0,originalTimeShift=0,originalRowShift=0,anchorRow=0;
    int maxRow=Spectrogram::rows-1;
    Drag drag=Drag::None;
    std::optional<double> droppedAt;
    bool exists() const {return lasso?outline.valid():std::llround((end-start)*Spectrogram::sampleRate)>0;}
    bool active() const {return drag!=Drag::None;}
    static double quantize(double seconds) {
        return std::round(std::clamp(seconds,0.0,2147480000.0/Spectrogram::sampleRate)*Spectrogram::sampleRate)/Spectrogram::sampleRate;
    }
    void clear() {lasso=false;outline.points.clear();timeShift=rowShift=0;floating=false;layer=0;start=end=0;drag=Drag::None;droppedAt.reset();}
    void cancel() {if(lasso && drag==Drag::Create) {clear();return;}if(active()) {start=originalStart;end=originalEnd;timeShift=originalTimeShift;rowShift=originalRowShift;drag=Drag::None;}droppedAt.reset();}
    bool contains(double time,double row) const {return lasso?outline.contains(time-timeShift,row-rowShift):exists() && time>=start && time<=end;}
    std::shared_ptr<const SelectionRegion> region() const {
        if(!lasso || !exists()) return {};
        auto result=std::make_shared<SelectionRegion>(outline);result->spectral=spectral;
        for(auto& p:result->points) {p.time+=timeShift;p.row+=rowShift;}result->bounds();return result;
    }
    void setRegion(const SelectionRegion& region,double position,bool targetSpectral) {
        clear();lasso=true;spectral=targetSpectral;outline=region;
        if(region.spectral!=targetSpectral) for(auto& p:outline.points) {
            double hz=region.spectral?p.row*Spectrogram::spectrumBinHz:Spectrogram::frequency(p.row);
            p.row=targetSpectral?hz/Spectrogram::spectrumBinHz:Spectrogram::rowForFrequency(hz);
        }
        outline.spectral=targetSpectral;outline.bounds();timeShift=position-outline.left;
        start=position;end=position+outline.right-outline.left;maxRow=targetSpectral?Spectrogram::spectrumRows-1:Spectrogram::rows-1;
    }
    void beginLasso(double seconds,double row,bool ctrl,uint64_t identity,bool nativeSpectrum) {
        seconds=quantize(seconds);
        if(layer!=identity) clear();layer=identity;
        if(exists() && ctrl && contains(seconds,row)) {
            originalStart=start;originalEnd=end;originalTimeShift=timeShift;originalRowShift=rowShift;anchor=seconds;anchorRow=row;drag=Drag::Move;return;
        }
        if(floating) {drag=Drag::None;return;}
        clear();layer=identity;lasso=true;spectral=nativeSpectrum;maxRow=spectral?Spectrogram::spectrumRows-1:Spectrogram::rows-1;
        start=end=originalStart=originalEnd=anchor=seconds;anchorRow=row;
        outline.spectral=spectral;outline.points.push_back({seconds,std::clamp(row,0.0,double(maxRow))});outline.bounds();drag=Drag::Create;
    }
    void updateLasso(double seconds,double row) {
        seconds=quantize(seconds);row=std::clamp(row,0.0,double(maxRow));
        if(drag==Drag::Create) {
            if(outline.points.size()<4096 && (outline.points.back().time!=seconds || outline.points.back().row!=row)) outline.points.push_back({seconds,row});
            outline.bounds();start=outline.left;end=outline.right;
        } else if(drag==Drag::Move) {
            double delta=std::round((seconds-anchor)*Spectrogram::columnsPerSecond)/Spectrogram::columnsPerSecond;
            timeShift=std::max(std::ceil(-outline.left*Spectrogram::columnsPerSecond)/Spectrogram::columnsPerSecond,originalTimeShift+delta);
            rowShift=std::clamp(originalRowShift+std::round(row-anchorRow),std::ceil(-outline.bottom),std::floor(double(maxRow)-outline.top));
            start=quantize(outline.left+timeShift);end=quantize(outline.right+timeShift);
        }
    }
    void begin(double seconds,double edgeTolerance,bool ctrl,uint64_t identity) {
        seconds=quantize(seconds);originalStart=start;originalEnd=end;anchor=seconds;droppedAt.reset();
        if(layer!=identity) {clear();originalStart=originalEnd=0;}
        layer=identity;
        if(floating && !(ctrl && seconds>=start && seconds<=end)) {drag=Drag::None;return;}
        if(exists() && ctrl && seconds>=start && seconds<=end) drag=Drag::Move;
        else if(exists() && std::abs(seconds-start)<=edgeTolerance && std::abs(seconds-start)<=std::abs(seconds-end)) drag=Drag::Left;
        else if(exists() && std::abs(seconds-end)<=edgeTolerance) drag=Drag::Right;
        else {drag=Drag::Create;start=end=seconds;}
    }
    void update(double seconds) {
        seconds=quantize(seconds);
        if(drag==Drag::Move) {
            // Move whole time cells so repeated drags cannot resample away paint.
            double delta=std::round((seconds-anchor)*Spectrogram::columnsPerSecond)/Spectrogram::columnsPerSecond;
            delta=std::max(-originalStart,delta);start=quantize(originalStart+delta);end=quantize(start+originalEnd-originalStart);
        }
        else if(drag==Drag::Create) {start=std::min(anchor,seconds);end=std::max(anchor,seconds);}
        else if(drag==Drag::Left) {start=std::min(seconds,originalEnd);end=std::max(seconds,originalEnd);}
        else if(drag==Drag::Right) {start=std::min(originalStart,seconds);end=std::max(originalStart,seconds);}
    }
    void release() {
        if(drag==Drag::Move && start!=originalStart) droppedAt=start;
        drag=Drag::None;
    }
};
}
