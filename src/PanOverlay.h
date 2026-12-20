#pragma once
#include "Spectrogram.h"
#include "LayerIconData.h"
#include <array>
#include <cstdint>
#include <numbers>
#include <vector>

namespace drawdaw {
// Only the mask belongs to document/view space. Glyph geometry and movement are
// generated in screen pixels, so zoom never stretches the chevrons.
struct PanOverlay {
    static constexpr float spacing=28,speed=6,iconSize=12;
    struct Point {float x,y;};
    struct Glyph {Point center,direction;};
    struct Patch {float left,top,right,bottom;unsigned char alpha;};
    // Compile the supplied icon's alpha runs to rectangles. The current binary
    // up-right icon becomes two crisp rectangles, with no runtime image decode
    // or resampling of its shape. Partial-alpha pixels remain supported.
    static const std::vector<Patch>& patches() {
        static const auto data=[] {
            std::vector<Patch> result;
            for(int y=0;y<layer_icons::size;++y) for(int x=0;x<layer_icons::size;) {
                auto alpha=layer_icons::chevronAlpha[size_t(y)*layer_icons::size+x];
                if(!alpha) {++x;continue;}
                int first=x++;
                while(x<layer_icons::size && layer_icons::chevronAlpha[size_t(y)*layer_icons::size+x]==alpha) ++x;
                bool merged=false;
                for(auto& patch:result) if(patch.left==first && patch.right==x && patch.bottom==y && patch.alpha==alpha) {
                    patch.bottom=float(y+1);merged=true;break;
                }
                if(!merged) result.push_back({float(first),float(y),float(x),float(y+1),alpha});
            }
            return result;
        }();
        return data;
    }
    static Point project(const Glyph& shape,float x,float y) {
        constexpr float diagonal=.7071067811865475f;
        float cs=diagonal*(shape.direction.x-shape.direction.y),sn=diagonal*(shape.direction.x+shape.direction.y);
        x=(x/layer_icons::size-.5f)*iconSize;y=(y/layer_icons::size-.5f)*iconSize;
        return {shape.center.x+cs*x-sn*y,shape.center.y+sn*x+cs*y};
    }
    static std::array<Point,4> quad(const Glyph& shape,const Patch& patch) {
        return {project(shape,patch.left,patch.top),project(shape,patch.right,patch.top),
            project(shape,patch.right,patch.bottom),project(shape,patch.left,patch.bottom)};
    }
    struct Field {
        std::vector<uint32_t> mask;
        std::vector<int8_t> directions;
        uint32_t bins=0;
        void resize(size_t size) {mask.resize(size);directions.resize(size);}
        void scan(int firstRow,int rowCount) {
            bins=0;size_t first=size_t(firstRow)*Spectrogram::columns,last=std::min(mask.size(),first+size_t(rowCount)*Spectrogram::columns);
            for(size_t i=first;i<last;++i) if((mask[i]>>24)>3) bins|=1u<<bin(directions[i]);
        }
    };
    struct Mapping {
        float left,top,right,bottom,u0,v0,u1,v1;
        bool operator==(const Mapping&) const=default;
        Point uv(Point p) const {return {std::lerp(u0,u1,(p.x-left)/(right-left)),std::lerp(v0,v1,(p.y-top)/(bottom-top))};}
    };
    static int bin(int8_t direction) {return std::clamp(int(std::round(float(direction)*8/127))+8,0,16);}
    static Point direction(int index) {
        double angle=(index-8)*std::numbers::pi/16;
        return {float(std::sin(angle)),float(-std::cos(angle))};
    }
    static Glyph glyph(Point center,Point d) {return {center,d};}
    template<class Draw> static void visitPreview(Point center,float radius,const Mapping& clip,float pan,double seconds,Draw draw) {
        if(radius<=0 || clip.right<=clip.left || clip.bottom<=clip.top) return;
        Point d=direction(bin(int8_t(std::round(std::clamp(pan,-1.0f,1.0f)*127)))),side{-d.y,d.x};
        // Keep at least one readable icon in a small tip without shrinking it.
        float localSpacing=std::min(spacing,std::max(iconSize+2,radius*1.1f));
        float phase=float(std::fmod(seconds*speed,double(localSpacing)));
        float left=std::max(clip.left,center.x-radius),right=std::min(clip.right,center.x+radius);
        float top=std::max(clip.top,center.y-radius),bottom=std::min(clip.bottom,center.y+radius);
        if(right<=left || bottom<=top) return;
        std::array corners={Point{left-center.x,top-center.y},Point{right-center.x,top-center.y},
            Point{right-center.x,bottom-center.y},Point{left-center.x,bottom-center.y}};
        float loAcross=1e20f,hiAcross=-1e20f,loAlong=1e20f,hiAlong=-1e20f;
        for(auto p:corners) {
            float across=p.x*side.x+p.y*side.y,along=p.x*d.x+p.y*d.y;
            loAcross=std::min(loAcross,across);hiAcross=std::max(hiAcross,across);loAlong=std::min(loAlong,along);hiAlong=std::max(hiAlong,along);
        }
        int x0=int(std::floor(loAcross/localSpacing))-1,x1=int(std::ceil(hiAcross/localSpacing))+1;
        int y0=int(std::floor((loAlong-phase)/localSpacing))-1,y1=int(std::ceil((hiAlong-phase)/localSpacing))+1;
        float extent=radius+iconSize;
        for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x) {
            float across=x*localSpacing,along=y*localSpacing+phase+((x&1)?localSpacing*.5f:0);
            Point p{center.x+side.x*across+d.x*along,center.y+side.y*across+d.y*along};
            if((p.x-center.x)*(p.x-center.x)+(p.y-center.y)*(p.y-center.y)<=extent*extent) draw(glyph(p,d));
        }
    }
    static bool matches(const Field& field,const Mapping& map,Point p,int index) {
        if(p.x<map.left || p.x>map.right || p.y<map.top || p.y>map.bottom) return false;
        auto uv=map.uv(p);int x=int(std::floor(uv.x*Spectrogram::columns)),y=int(std::floor(uv.y*Spectrogram::rows));
        if(x<0 || x>=Spectrogram::columns || y<0 || y>=Spectrogram::rows) return false;
        size_t offset=size_t(y)*Spectrogram::columns+x;
        return offset<field.mask.size() && offset<field.directions.size() && (field.mask[offset]>>24)>3 && bin(field.directions[offset])==index;
    }
    template<class Draw> static void visit(const Field& field,const Mapping& map,double seconds,Draw draw) {
        if(!field.bins || map.right<=map.left || map.bottom<=map.top) return;
        Point origin{(map.left+map.right)*.5f,(map.top+map.bottom)*.5f};
        float phase=float(std::fmod(seconds*speed,double(spacing)));
        std::array corners={Point{map.left-origin.x,map.top-origin.y},Point{map.right-origin.x,map.top-origin.y},
            Point{map.right-origin.x,map.bottom-origin.y},Point{map.left-origin.x,map.bottom-origin.y}};
        for(int index=0;index<=16;++index) {
            if(!(field.bins&(1u<<index))) continue;
            Point d=direction(index),side{-d.y,d.x};
            float loAcross=1e20f,hiAcross=-1e20f,loAlong=1e20f,hiAlong=-1e20f;
            for(auto p:corners) {
                float across=p.x*side.x+p.y*side.y,along=p.x*d.x+p.y*d.y;
                loAcross=std::min(loAcross,across);hiAcross=std::max(hiAcross,across);
                loAlong=std::min(loAlong,along);hiAlong=std::max(hiAlong,along);
            }
            int firstX=int(std::floor(loAcross/spacing))-1,lastX=int(std::ceil(hiAcross/spacing))+1;
            int firstY=int(std::floor((loAlong-phase)/spacing))-1,lastY=int(std::ceil((hiAlong-phase)/spacing))+1;
            for(int y=firstY;y<=lastY;++y) for(int x=firstX;x<=lastX;++x) {
                // Stagger neighboring columns so a narrow horizontal stroke
                // does not lose every centered chevron at the same instant.
                float across=x*spacing,along=y*spacing+phase+((x&1)?spacing*.5f:0);
                Point center{origin.x+side.x*across+d.x*along,origin.y+side.y*across+d.y*along};
                auto shape=glyph(center,d);bool visible=false;
                // A thin stroke need not cover the icon center. Sample its
                // opaque patches; the texture supplies exact stroke-edge clipping.
                for(const auto& patch:patches()) {
                    int nx=std::max(1,int(std::ceil((patch.right-patch.left)*iconSize/layer_icons::size/2)));
                    int ny=std::max(1,int(std::ceil((patch.bottom-patch.top)*iconSize/layer_icons::size/2)));
                    for(int iy=0;iy<=ny && !visible;++iy) for(int ix=0;ix<=nx && !visible;++ix)
                        visible=matches(field,map,project(shape,std::lerp(patch.left,patch.right,float(ix)/nx),std::lerp(patch.top,patch.bottom,float(iy)/ny)),index);
                }
                if(visible) draw(shape,map,index);
            }
        }
    }
};
}
