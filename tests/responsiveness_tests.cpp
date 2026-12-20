#include "StrokeWorker.h"
#include "CanvasWorker.h"
#include "FloatingSelection.h"
#include "BrushCursor.h"
#include "PreferencesWriter.h"
#include "EditHistory.h"
#include <chrono>
#include <iostream>
#include <cstdlib>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
template<class Predicate> void until(Predicate ready,const char* message) {
    auto end=std::chrono::steady_clock::now()+std::chrono::seconds(8);
    while(!ready() && std::chrono::steady_clock::now()<end) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    check(ready(),message);
}
int main() {
    {
        RoutineActivity housekeeping;
        housekeeping.queued();check(!housekeeping.status().busy,"A tiny cleanup queue must stay quiet");
        {RoutineActivity::Completion completed(housekeeping);}
        for(int i=0;i<16;++i) housekeeping.queued();
        check(housekeeping.status().busy,"A cleanup backlog must remain visible");
        for(int i=0;i<16;++i) {RoutineActivity::Completion completed(housekeeping);}
        check(!housekeeping.status().busy,"Drained cleanup must return to idle");
        auto revision=housekeeping.status().revision;housekeeping.queued();
        {RoutineActivity::Completion completed(housekeeping);std::this_thread::sleep_for(std::chrono::milliseconds(12));
         check(housekeeping.status().busy,"A slow cleanup job must remain visible");}
        check(!housekeeping.status().busy && housekeeping.status().revision>revision,"A completed slow cleanup must remain observable between UI frames");
    }
    // A late/mismatched worker frame must never hide the current live footprint.
    CanvasWorker::Frame late;late.view={0,2,0,float(Spectrogram::rows-1),400,false,false};
    late.cursor.visible=true;late.cursor.x=20;late.cursor.y=30;late.cursor.brush.radius=14;
    for(float radius:{.5f,14.0f,512.0f}) for(float softness:{0.0f,.02f,.65f,1.0f,2.0f}) for(int frame=1;frame<=20;++frame) {
        auto current=late.cursor;current.x+=frame*5;current.y+=frame*3;
        check(!CanvasWorker::canPresentPreview(late,late.view,current),"Regression setup must reproduce an unmatched cursor frame");
        int quads=0;float peak=0,extent=0,pressure=frame%2?.3f:1.0f;
        BrushCursor::visit(current.x,current.y,radius,softness,pressure,[&](const auto& vertices) {
            ++quads;for(auto v:vertices) {
                float distance=std::hypot(v.x-current.x,v.y-current.y);
                check(std::isfinite(v.x) && std::isfinite(v.y) && v.opacity>=0 && v.opacity<=pressure+.00001f,"Cursor geometry and pressure must remain bounded");
                extent=std::max(extent,distance);peak=std::max(peak,v.opacity);
                // Subpixel, very hard brushes amplify float coordinate rounding.
                float tolerance=.0002f+.00003f/(radius*std::max(.02f,softness));
                if(softness>=.001f) check(std::abs(v.opacity-brushFalloff(distance/radius,softness)*pressure)<tolerance,"Live footprint must preserve brush hardness and pressure falloff");
            }
        });
        check(quads>0 && quads<=(BrushCursor::featherSteps+1)*BrushCursor::segments && std::abs(peak-pressure)<.00001f,
            "The live tip must appear every moving frame with bounded work, even for the largest brush");
        check(extent<=radius+.501f,"The footprint must follow the current cursor at its screen-space size");
    }
    for(bool linear:{false,true}) {
        CanvasWorker::Frame cached;cached.view={-.5f,4,50,650,300,linear,false};cached.rowCount=linear?300:602;
        cached.cursor.visible=true;cached.cursor.x=90;cached.cursor.y=110;
        auto verifyPoint=[&](CanvasWorker::View current,float time,float axis) {
            auto placement=CanvasWorker::presentation(cached,current);check(placement.has_value(),"Overlapping cached views must remain drawable during navigation");
            float sourceU=(.5f+(time-cached.view.start)/cached.view.span*(Spectrogram::columns-1))/Spectrogram::columns;
            float sourceV=linear?(.5f+(cached.view.top-axis)/(cached.view.top-cached.view.bottom)*(cached.rowCount-1))/Spectrogram::rows:
                (Spectrogram::rows-.5f-axis)/Spectrogram::rows;
            float x=std::lerp(placement->left,placement->right,(sourceU-placement->u0)/(placement->u1-placement->u0));
            float y=std::lerp(placement->top,placement->bottom,(sourceV-placement->v0)/(placement->v1-placement->v0));
            check(std::abs(x-(time-current.start)/current.span)<.00001f && std::abs(y-(current.top-axis)/(current.top-current.bottom))<.00001f,
                "Cached strokes must follow the current time/pitch transform before a new worker frame arrives");
        };
        auto pan=cached.view;pan.start+=.8f;pan.bottom+=40;pan.top+=40;verifyPoint(pan,1.2f,350);
        constexpr float anchorX=.37f,anchorY=.63f;
        float anchorTime=cached.view.start+anchorX*cached.view.span,anchorAxis=cached.view.top-anchorY*(cached.view.top-cached.view.bottom);
        auto zoom=cached.view;zoom.span=1.3f;zoom.start=anchorTime-anchorX*zoom.span;zoom.top=anchorAxis+anchorY*211;zoom.bottom=zoom.top-211;zoom.height=600;
        verifyPoint(zoom,anchorTime,anchorAxis);verifyPoint(cached.view,1.2f,350);
        check(!CanvasWorker::canPresentPreview(cached,pan,cached.cursor) && !CanvasWorker::canPresentPreview(cached,zoom,cached.cursor),
            "Cached cursor stamps must not be translated or stretched during pan/zoom");
        check(CanvasWorker::canPresentPreview(cached,cached.view,cached.cursor),"A matching preview must remain visible");
        auto moved=cached.cursor;moved.x+=1;check(!CanvasWorker::canPresentPreview(cached,cached.view,moved),"A stale cursor position must not leave a ghost stamp");
        auto outside=cached.view;outside.start=100;check(!CanvasWorker::presentation(cached,outside),"Nonoverlapping views must not repeat old paint");
        auto mode=cached.view;mode.linear=!mode.linear;check(!CanvasWorker::presentation(cached,mode),"Changing axis type must not stretch incompatible pixels");
    }
    PagedGrid<float> grid(10000,4097,0);auto original=grid;
    grid[10000*2000+4]=.5f;
    check(original[10000*2000+4]==0 && grid[10000*2000+4]==.5f,"Page writes must isolate snapshots");
    check(grid.retainedBytesComparedTo(original)<100000,"A single-cell edit must not copy a large grid");
    grid.reshape(20000,4097);check(grid[20000*2000+4]==.5f,"Growing time must preserve row coordinates");
    grid.reshape(3,4097);grid.reshape(20000,4097);check(grid[20000*2000+4]==0,"Growing after a trim must not resurrect cells");
    for(bool spectrum:{false,true}) {
        Spectrogram base;base.setSpectralMode(spectrum);base.lengthSamples=24000;
        StrokeWorker worker;Brush brush;brush.radius=5;brush.softness=.65f;brush.wave={0,1,0};
        float top=float(base.rowCount()-1),height=float(base.rowCount());
        float y=height*(1-float(base.rowForHz(440))/top);
        StrokeWorker::Point first{40,y,400,height,.4f,0,top,0,2,brush,12345};
        auto last=first;last.x=60;last.pressure=.8f;
        worker.begin(base);worker.point(first);worker.point(last);worker.end();
        // A second press can arrive before the first result reaches the UI.
        worker.begin(base);auto second=first;second.x=100;second.seed=67890;worker.point(second);worker.end();
        int completions=0;Spectrogram result;EditHistory history;
        until([&] {
            for(auto& next:worker.poll()) if(next.complete) {check(next.before.has_value(),"Each stroke must publish its Undo source");history.begin(*next.before);result=*next.image;history.commit(result,next.changed);++completions;}
            return completions==2;
        },"Queued strokes did not complete");
        auto expected=base;
        expected.stamp(first.x,first.y,400,height,5,.65f,.4f,false,0,top,0,2,brush.wave,12345);
        int steps=std::max(1,int(std::ceil(20.0f/std::max(1.0f,brush.radius*.2f))));
        for(int i=1;i<=steps;++i) {float t=float(i)/steps;expected.stamp(std::lerp(40.0f,60.0f,t),y,400,height,5,.65f,std::lerp(.4f,.8f,t),false,0,top,0,2,brush.wave,12345);}
        expected.stamp(second.x,y,400,height,5,.65f,.4f,false,0,top,0,2,brush.wave,67890);
        check(result==expected && !worker.busy(),"Queued strokes must preserve interpolation, pressure, phase and order");
        auto undone=result;
        check(history.undo(undone) && undone.seedAt(int(100.0f/400*2*Spectrogram::columnsPerSecond),int(std::round(base.rowForHz(440))))==0,"Rapid strokes must keep separate Undo boundaries");
        check(history.undo(undone) && undone==base,"Undoing both queued strokes must restore the original document");
        CanvasWorker canvas;CanvasWorker::View view{0,2,spectrum?0.0f:233.0f,spectrum?float(999.0/23999*(Spectrogram::rows-1)):466.0f,300,spectrum,false};CanvasWorker::Cursor cursor;
        canvas.request(result,view,cursor,1);
        until([&] {auto frame=canvas.snapshot();return frame && frame->revision==1;},"Canvas worker did not publish");
        until([&] {return !canvas.activityStatus().busy;},"Canvas activity must finish after publication");
        auto activityRevision=canvas.activityStatus().revision;
        check(activityRevision>0,"Completed canvas jobs must remain observable between UI frames");
        auto firstFrame=canvas.snapshot();canvas.request(result,view,cursor,1);
        check(canvas.snapshot()==firstFrame,"Unchanged canvas requests must reuse the published pixels");
        check(canvas.activityStatus().revision==activityRevision && !canvas.activityStatus().busy,"Unchanged canvas requests must not report background work");
        auto changed=result;changed.stamp(50,y,400,height,5,0,1,true,0,top,0,2);
        canvas.request(changed,view,cursor,2);canvas.request(result,view,cursor,3);
        until([&] {auto frame=canvas.snapshot();return frame && frame->revision==3;},"Latest coalesced canvas state did not publish");
        check(canvas.snapshot()->pixels==firstFrame->pixels,"Coalescing must not retain stale erased pixels");
        cursor.visible=true;cursor.x=200;cursor.y=150;cursor.w=400;cursor.h=300;cursor.brush=brush;
        cursor.bottom=spectrum?float(base.rowForHz(1)):233;
        cursor.top=spectrum?float(base.rowForHz(1000)):466;
        canvas.request(result,view,cursor,4);
        until([&] {auto frame=canvas.snapshot();return frame && frame->revision==4;},"Canvas preview did not publish");
        auto preview=canvas.snapshot();
        check(!preview->basePixels.empty() && preview->basePixels!=preview->pixels,"Preview frames must retain a clean base image for navigation");
        check(preview->cursor==cursor,"Published previews must retain their exact cursor transform");
    }
    {
        Spectrogram source;source.enableColor();
        for(int x=40;x<80;++x) {
            source.energy[size_t(300)*source.width+x]=.25f;
            source.timbre[size_t(300)*source.width+x]=WaveMix{0,0,1,1,0,0}.scaled(.25f);
        }
        for(int x=230;x<260;++x) {
            source.energy[size_t(300)*source.width+x]=.2f;
            source.timbre[size_t(300)*source.width+x]=WaveMix{0,1,0,0,1,0}.scaled(.2f);
        }
        source.layers.emplace_back();source.layers.back().energy[size_t(350)*source.width+60]=.3f;
        auto unchanged=source;
        CanvasWorker canvas,expectedWorker;CanvasWorker::View view{0,2,0,float(Spectrogram::rows-1),400,false,false};CanvasWorker::Cursor cursor;
        canvas.request(source,view,cursor,1);
        until([&] {return bool(canvas.snapshot());},"Initial selection preview canvas did not publish");
        auto initial=canvas.snapshot();
        CanvasWorker::Move move{true,0,0,Spectrogram::sampleRate/2,Spectrogram::sampleRate};
        canvas.request(source,view,cursor,1,false,nullptr,&move);
        move.at+=4800;canvas.request(source,view,cursor,1,false,nullptr,&move);
        until([&] {auto frame=canvas.snapshot();return frame && frame->move==move;},"Latest selection drag must publish without a document revision");
        auto expected=source;moveSelection(expected,move.first,move.last,move.at);
        expectedWorker.request(expected,view,cursor,1);
        until([&] {return bool(expectedWorker.snapshot());},"Expected selection move did not render");
        check(canvas.snapshot()->pixels==expectedWorker.snapshot()->pixels &&
              canvas.snapshot()->panField.directions==expectedWorker.snapshot()->panField.directions,
              "Drag preview must remove source, mix destination and preserve other layers/pan exactly like the drop");
        check(source.sameSnapshot(unchanged),"Selection drag preview must never mutate the source document");
        check(canvas.snapshot()->document && *canvas.snapshot()->document==expected && canvas.snapshot()->documentChanged,
              "A floating frame must publish a separate composed document for playback and explicit commit");
        auto clipboard=std::make_shared<const SelectionClip>(copySelection(source,0,Spectrogram::sampleRate/2));
        FloatingSelection floating;floating.beginPaste(source,0,clipboard,Spectrogram::sampleRate);
        CanvasWorker::Move paste{true,0,0,clipboard->samples,floating.at};paste.pasted=clipboard;paste.session=floating.session;
        canvas.request(*floating.source,view,cursor,1,false,nullptr,&paste);
        until([&] {return canvas.snapshot()->move==paste;},"Floating paste must publish a separately mixed document");
        auto pasted=source;pasteSelection(pasted,*clipboard,paste.at);
        check(canvas.snapshot()->document && *canvas.snapshot()->document==pasted && source.sameSnapshot(unchanged),
              "Floating paste must mix only into its temporary layer and leave the original untouched");
        floating.clear();check(!floating.active() && source.sameSnapshot(unchanged),"Cancelling a float must discard the temporary layer without undoing another edit");
        floating.beginMove(source,0,0,Spectrogram::sampleRate/2);
        check(floating.active() && floating.source->sameSnapshot(source) && !floating.pasted,"A new move must capture its immutable original layer");
        floating.clear();

        move.at=move.first;canvas.request(source,view,cursor,1,false,nullptr,&move);
        until([&] {return canvas.snapshot()->move==move;},"Returning the drag to its origin must publish");
        check(canvas.snapshot()->pixels==initial->pixels,"A stationary move must retain the original pixels");
        canvas.request(source,view,cursor,1);
        until([&] {return !canvas.snapshot()->move.enabled;},"Cancelling a drag must discard the preview without changing the document revision");
        check(canvas.snapshot()->pixels==initial->pixels,"Ending a preview must restore the clean canvas");
    }
    auto path=std::filesystem::temp_directory_path()/("sketchbook-preference-worker-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".ini");
    Preferences latest;latest.drawBrush.radius=63;
    {PreferencesWriter writer(path);writer.submit(Preferences{});writer.submit(latest);
     until([&] {return !writer.activityStatus().busy;},"Preference activity must finish after coalesced saves");
     check(writer.activityStatus().revision>0,"Fast preference saves must remain observable between UI frames");}
    check(Preferences::load(path)==latest,"Preference shutdown must finish the latest queued save");std::filesystem::remove(path);
    std::cout<<"Responsiveness checks passed: isolated pages, sparse growth, ordered strokes, canvas coalescing and background preference persistence.\n";
}
