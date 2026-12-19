#pragma once
#include "Spectrogram.h"
#include <algorithm>
#include <memory>

namespace drawdaw {
struct SelectionPoint {double time=0,row=0;bool operator==(const SelectionPoint&) const=default;};
struct SelectionRegion {
    std::vector<SelectionPoint> points;
    bool spectral=false;
    double left=0,right=0,bottom=0,top=0;
    void bounds() {
        if(points.empty()) {left=right=bottom=top=0;return;}
        left=right=points[0].time;bottom=top=points[0].row;
        for(auto p:points) {left=std::min(left,p.time);right=std::max(right,p.time);bottom=std::min(bottom,p.row);top=std::max(top,p.row);}
    }
    bool valid() const {return points.size()>=3 && right>left && top>bottom;}
    int firstSample() const {return std::max(0,int(std::llround(left*Spectrogram::sampleRate)));}
    int lastSample() const {return std::max(firstSample()+1,int(std::llround(right*Spectrogram::sampleRate)));}
    bool contains(double time,double row) const {
        if(points.size()<3 || time<left || time>right || row<bottom || row>top) return false;
        bool inside=false;
        for(size_t i=0,j=points.size()-1;i<points.size();j=i++) {
            auto a=points[i],b=points[j];
            if((a.row>row)!=(b.row>row) && time<(b.time-a.time)*(row-a.row)/(b.row-a.row)+a.time) inside=!inside;
        }
        return inside;
    }
};
// Scanline spans avoid running a point-in-polygon query for every canvas cell.
inline std::vector<std::pair<int,int>> selectionSpans(const SelectionRegion& region,int row,int width) {
    std::vector<double> crossings;
    if(region.points.size()<3 || row<region.bottom || row>region.top) return {};
    for(size_t i=0,j=region.points.size()-1;i<region.points.size();j=i++) {
        auto a=region.points[i],b=region.points[j];
        if((a.row>row)!=(b.row>row)) crossings.push_back((a.time+(b.time-a.time)*(row-a.row)/(b.row-a.row))*Spectrogram::columnsPerSecond);
    }
    std::sort(crossings.begin(),crossings.end());std::vector<std::pair<int,int>> spans;
    for(size_t i=0;i+1<crossings.size();i+=2) {
        int first=std::clamp(int(std::ceil(crossings[i])),0,width),last=std::clamp(int(std::ceil(crossings[i+1])),0,width);
        if(last>first) spans.emplace_back(first,last);
    }
    return spans;
}
}
