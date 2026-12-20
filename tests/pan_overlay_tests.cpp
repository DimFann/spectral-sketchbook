#include "PanOverlay.h"
#include "CanvasWorker.h"
#include "PanOverlayWorker.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
bool near(float a,float b,float tolerance=.001f) {return std::abs(a-b)<tolerance;}
float length(PanOverlay::Point a,PanOverlay::Point b) {return std::hypot(a.x-b.x,a.y-b.y);}
template<class Predicate> void until(Predicate ready) {
    auto end=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(!ready() && std::chrono::steady_clock::now()<end) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(ready(),"Pan mask worker did not publish");
}
int main() {
    // Reconstruct the embedded icon exactly, including its hard alpha edges.
    std::array<unsigned char,1024> reconstructed{};
    for(const auto& patch:PanOverlay::patches()) for(int y=int(patch.top);y<int(patch.bottom);++y)
        for(int x=int(patch.left);x<int(patch.right);++x) reconstructed[size_t(y)*32+x]=patch.alpha;
    check(reconstructed==layer_icons::chevronAlpha,"Overlay geometry must preserve the supplied icon's exact alpha");
    check(PanOverlay::patches().size()==2,"The binary source icon should need only two opaque rectangles");
    for(float radius:{.5f,14.0f,23.0f,512.0f}) for(float pan:{-1.0f,-.5f,0.0f,.5f,1.0f}) {
        int count=0;
        PanOverlay::visitPreview({200,200},radius,{0,0,400,400,0,0,1,1},pan,.7,[&](const auto& glyph) {
            auto quad=PanOverlay::quad(glyph,{0,0,32,32,255});
            check(near(length(quad[0],quad[1]),PanOverlay::iconSize) && near(length(quad[1],quad[2]),PanOverlay::iconSize),
                "Live-tip and panel-preview icons must retain the canvas icon's fixed size and aspect");
            ++count;
        });
        check(count>0 && count<2000,"Uniform brush previews must emit bounded geometry without scanning the document mask");
    }
    PanOverlay::Field field;field.resize(size_t(Spectrogram::columns)*Spectrogram::rows);
    for(int index:{0,4,8,12,16}) {
        std::fill(field.mask.begin(),field.mask.end(),0xffffffffu);
        std::fill(field.directions.begin(),field.directions.end(),int8_t(std::round(float(index-8)*127/8)));
        field.scan(0,Spectrogram::rows);check(field.bins==(1u<<index),"Only occupied pan directions should be animated");
        auto d=PanOverlay::direction(index);
        if(index==0) check(near(d.x,-1) && near(d.y,0),"Hard-left chevrons must march left");
        if(index==8) check(near(d.x,0) && near(d.y,-1),"Centered chevrons must march vertically upward");
        if(index==16) check(near(d.x,1) && near(d.y,0),"Hard-right chevrons must march right");
        for(auto map:std::array{PanOverlay::Mapping{0,0,240,180,0,0,1,1},
                    PanOverlay::Mapping{0,0,960,720,.2f,.3f,.4f,.5f},PanOverlay::Mapping{35,19,160,800,.1f,.2f,.9f,.8f}}) {
            int count=0;
            PanOverlay::visit(field,map,.7,[&](const PanOverlay::Glyph& glyph,const auto&,int bin) {
                check(bin==index,"Glyph direction must follow its stored pan");
                auto q=PanOverlay::quad(glyph,{0,0,32,32,255});
                check(near(length(q[0],q[1]),PanOverlay::iconSize) && near(length(q[1],q[2]),PanOverlay::iconSize),
                    "Icon size and aspect must stay fixed under unequal time/pitch zoom and viewport resizing");
                ++count;
            });check(count>0,"Painted content should produce chevrons at every zoom");
        }
        PanOverlay::Mapping map{0,0,240,180,0,0,1,1};
        auto centers=[&](double time) {
            std::vector<PanOverlay::Point> points;
            PanOverlay::visit(field,map,time,[&](const auto& glyph,const auto&,int) {points.push_back(glyph.center);});return points;
        };
        auto first=centers(0),later=centers(.5),period=centers(PanOverlay::spacing/PanOverlay::speed);
        bool moved=false;
        for(auto p:first) for(auto q:later) if(near(q.x-p.x,d.x*3) && near(q.y-p.y,d.y*3)) moved=true;
        check(moved,"Chevron movement must advance exactly six screen pixels per second in the pan direction");
        check(first.size()==period.size(),"Animation must wrap seamlessly for diagonal directions too");
        for(size_t i=0;i<first.size();++i) check(length(first[i],period[i])<.002f,"Animation phase wrap must preserve the rotated lattice");
    }
    std::fill(field.mask.begin(),field.mask.end(),0x00ffffffu);field.scan(0,Spectrogram::rows);
    int empty=0;PanOverlay::visit(field,{0,0,300,300,0,0,1,1},1,[&](const auto&,const auto&,int) {++empty;});
    check(empty==0 && field.bins==0,"Blank and imported-only regions must not display chevrons");
    // Animation consumes immutable masks without scheduling another canvas job.
    Spectrogram image;CanvasWorker worker;
    CanvasWorker::View view{0,2,0,float(Spectrogram::rows-1),400,false,false};
    CanvasWorker::Cursor cursor;cursor.visible=true;cursor.x=100;cursor.y=100;cursor.w=cursor.h=400;
    cursor.bottom=0;cursor.top=Spectrogram::rows-1;cursor.brush.radius=12;cursor.brush.wave=pickerWave(0,0);
    worker.request(image,view,cursor,1);until([&]{return bool(worker.snapshot());});auto frame=worker.snapshot();
    check(frame->panField.bins==1 && frame->basePanField.bins==0,"Preview masks must include brush pan while the clean base remains unpainted");
    auto before=frame->panField.mask;
    for(int i=0;i<60;++i) PanOverlay::visit(frame->panField,{0,0,400,400,0,0,1,1},double(i)/60,[](const auto&,const auto&,int) {});
    check(worker.snapshot()==frame && frame->panField.mask==before,"Animation must neither rerasterize nor mutate the cached document mask");
    PanOverlayWorker overlay;
    check(overlay.request(frame,{0,0,400,400,0,0,1,1},0,true),"The first overlay job must be queued");
    until([&]{return bool(overlay.snapshot());});auto mesh=overlay.snapshot();
    check(!mesh->quads.empty() && mesh->sourceSerial==frame->serial,"Overlay geometry must be produced from the immutable worker mask");
    for(const auto& quad:mesh->quads) check(near(std::hypot(quad.velocity.x,quad.velocity.y),PanOverlay::speed),"Cached geometry must retain the same screen-space motion speed");
    check(!overlay.request(frame,{0,0,400,400,0,0,1,1},.01,true) && overlay.snapshot()==mesh,"UI frames must reuse cached geometry between bounded-rate publications");
    check(overlay.request(frame,{0,0,400,400,0,0,1,1},.2,false),"A clean-base overlay update must be queueable");
    until([&]{return overlay.snapshot()->serial!=mesh->serial;});
    check(overlay.snapshot()->quads.empty(),"The clean base must never inherit a preview's cached chevrons");
    until([&]{return !overlay.activityStatus().busy;});
    auto quietRevision=overlay.activityStatus().revision;auto quietSerial=overlay.snapshot()->serial;
    check(overlay.request(frame,{0,0,400,400,0,0,1,1},.3,false),"Idle animation must keep refreshing its mesh");
    until([&]{return overlay.snapshot()->serial!=quietSerial && !overlay.activityStatus().busy;});
    if(overlay.snapshot()->milliseconds<7) check(overlay.activityStatus().revision==quietRevision,"Fast animation-only refreshes must not blink the pan activity dot");
    quietRevision=overlay.activityStatus().revision;quietSerial=overlay.snapshot()->serial;
    overlay.request(frame,{1,0,401,400,0,0,1,1},.4,false);
    until([&]{return overlay.snapshot()->serial!=quietSerial && !overlay.activityStatus().busy;});
    check(overlay.activityStatus().revision>quietRevision,"A view change must still report a pan rebuild");
    auto transitions=std::make_shared<CanvasWorker::Frame>();transitions->serial=99;
    transitions->panField.resize(size_t(Spectrogram::columns)*Spectrogram::rows);
    for(int y=0;y<Spectrogram::rows;++y) for(int x=0;x<Spectrogram::columns;++x) {
        size_t i=size_t(y)*Spectrogram::columns+x;transitions->panField.mask[i]=0x80ffffffu;
        transitions->panField.directions[i]=int8_t(std::round(std::sin(float(x)/13+float(y)/17)*127));
    }
    transitions->panField.scan(0,Spectrogram::rows);
    check(transitions->panField.bins==0x1ffffu,"Transition stress must exercise all seventeen pan directions");
    overlay.request(transitions,{0,0,960,720,0,0,1,1},1);
    until([&]{return overlay.snapshot()->sourceSerial==99;});
    check(!overlay.snapshot()->quads.empty(),"Mixed-pan visibility and geometry must also be generated asynchronously");
    cursor.visible=false;worker.request(image,view,cursor,1);until([&]{return worker.snapshot()->serial!=frame->serial;});
    check(worker.snapshot()->panField.bins==0,"Hiding a preview must remove its pan overlay");
    std::cout<<"Pan overlay checks passed: source icon, fixed geometry, slow motion, diagonal wrap, masks and cache reuse.\n";
}
