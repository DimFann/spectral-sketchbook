#pragma once
#include "BrushShape.h"
#include <array>
#include <numbers>

namespace drawdaw {
// A bounded screen-space footprint uses the latest pointer, not a worker's
// completed cursor snapshot. Cost stays constant even for the largest brush.
struct BrushCursor {
    struct Vertex {float x,y,opacity;};
    static constexpr int segments=96,featherSteps=24;
    template<class Draw> static void visit(float x,float y,float radius,float softness,float opacity,Draw draw) {
        if(radius<=0 || opacity<=0) return;
        opacity=std::clamp(opacity,0.0f,1.0f);softness=std::clamp(softness,0.0f,2.0f);
        static const auto circle=[] {
            std::array<std::pair<float,float>,segments+1> points{};
            for(int i=0;i<=segments;++i) {float angle=2*std::numbers::pi_v<float>*i/segments;points[i]={std::cos(angle),std::sin(angle)};}
            return points;
        }();
        auto ring=[&](float inner,float innerOpacity,float outer,float outerOpacity) {
            for(int i=0;i<segments;++i) {
                const auto [ax,ay]=circle[i];const auto [bx,by]=circle[i+1];
                draw(std::array{Vertex{x+ax*inner,y+ay*inner,innerOpacity*opacity},Vertex{x+bx*inner,y+by*inner,innerOpacity*opacity},
                    Vertex{x+bx*outer,y+by*outer,outerOpacity*opacity},Vertex{x+ax*outer,y+ay*outer,outerOpacity*opacity}});
            }
        };
        if(softness<.001f) {
            float solid=std::max(0.0f,radius-.5f);ring(0,1,solid,1);ring(solid,1,radius+.5f,0);return;
        }
        float hard=radius*(1-std::min(softness,1.0f)),last=hard,lastOpacity=1;
        if(hard>0) ring(0,1,hard,1);
        for(int i=1;i<=featherSteps;++i) {
            float r=std::lerp(hard,radius,float(i)/featherSteps),weight=brushFalloff(r/radius,softness);
            ring(last,lastOpacity,r,weight);last=r;lastOpacity=weight;
        }
    }
};
}
