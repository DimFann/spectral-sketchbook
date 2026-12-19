#pragma once
#include "Preferences.h"
#include <algorithm>
#include <cmath>
namespace drawdaw {
enum class BrushDrag {None,Size,Hardness};
inline BrushDrag brushDrag(bool ctrl,bool alt,bool space) {
    return !space && ctrl?(alt?BrushDrag::Size:BrushDrag::Hardness):BrushDrag::None;
}
struct BrushGesture {
    BrushDrag mode=BrushDrag::None;
    float originX=0,originY=0,x=0,y=0;
    bool active() const {return mode!=BrushDrag::None;}
    void begin(BrushDrag kind,float px,float py,const Brush&) {
        mode=kind;originX=x=px;originY=y=py;
    }
    void update(float px,float py,Brush& brush) {
        float dx=px-x,dy=py-y;x=px;y=py;
        if(mode==BrushDrag::Size) brush.radius=std::clamp(std::hypot(x-originX,y-originY),1.0f,1024.0f)*.5f;
        else if(mode==BrushDrag::Hardness) brush.setHardness(brush.hardness()+(dx-dy)/200.0f);
    }
    void end() {mode=BrushDrag::None;}
};
}
