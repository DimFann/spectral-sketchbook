#include "Spectrogram.h"
#include "TimeViewport.h"
#include "MusicalGrid.h"
#include "EditHistory.h"
#include "SpectralImport.h"
#include "BrushRaster.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <numbers>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
int main() {
    MusicalGrid grid;
    check(grid.meter==2 && grid.tempo==90,"Musical grid must default to 4/4 at 90 BPM");
    check(std::abs(grid.barSeconds()-8.0/3)<1e-9,"A 4/4 bar at 90 quarter-note BPM must last 8/3 seconds");
    grid.tempo=120;
    auto lines=grid.lines(0,4,1000);
    int bars=0,beats=0,subdivisions=0;
    for(auto line:lines) {
        if(line.weight==MusicalGrid::Weight::Bar) ++bars;
        else if(line.weight==MusicalGrid::Weight::Beat) ++beats;
        else ++subdivisions;
    }
    check(bars==3 && beats==6 && subdivisions==24,"4/4 grid must distinguish bars, quarter-note beats, and sixteenth subdivisions");
    grid.meter=1;check(grid.barSeconds()==1.5,"3/4 must place a bar every three quarter notes");
    grid.meter=6;check(grid.beatSeconds()==.25 && grid.barSeconds()==1.5,"6/8 must use six eighth notes per bar at quarter-note BPM");
    auto panned=grid.lines(1.45,.2,600);
    bool anchored=false;
    for(auto line:panned) if(line.weight==MusicalGrid::Weight::Bar && line.bar==2 && line.seconds==1.5) anchored=true;
    check(anchored,"Panning must preserve bar positions relative to time zero");
    grid.tempo=300;
    auto compressed=grid.lines(0,16,200);
    check(!compressed.empty(),"Compressed grids must retain bars");
    for(auto line:compressed) check(line.weight==MusicalGrid::Weight::Bar,"Compressed grids must hide crowded beats and subdivisions");
    TimeViewport view;view.pan(-200,400);check(view.start==1,"Drag left must reveal later time");
    view.scroll(-100);check(view.start==-99,"Time view must pan freely before zero");
    check(view.zoom==1 && view.span()==2,"Default horizontal scale must remain two seconds at 1x");
    view.start=10;view.setZoom(2);
    check(view.span()==1 && view.timeAt(.5f)==11,"Right-side zoom must spread time while preserving view center");
    view.setZoom(.5f);check(view.span()==4 && view.timeAt(.5f)==11,"Left-side zoom must compress time while preserving view center");
    check(std::abs(view.normalizedX(view.timeAt(.37f))-.37f)<.00001f,"Zoomed time mapping must round-trip");
    view.setZoom(1);check(view.start==10 && view.span()==2,"1x reset must restore the original scale around the same center");
    float anchor=view.timeAt(.23f);view.setZoom(2,.23f);
    check(std::abs(view.timeAt(.23f)-anchor)<.00001f,"Gesture zoom must preserve time under the pointer");
    view.setZoom(100);check(view.zoom==8,"Horizontal zoom must clamp at 8x");
    view.start=0;view.setZoom(.01f);check(view.zoom==.125f && view.start<0,"Zooming out must allow negative time");
    for(float playheadX:{0.0f,.3f,1.0f}) {
        view={-1,1};float playhead=view.timeAt(playheadX);
        for(float zoom:{.125f,.87f,3.0f,8.0f}) {
            view.zoomAtPlayhead(zoom,playhead);
            check(std::abs(view.normalizedX(playhead)-playheadX)<1e-5,"Horizontal zoom must keep the playhead at its screen position, including zero and negative views");
        }
    }
    view={10,1};view.zoomAtPlayhead(.87f,0);
    check(std::abs(view.timeAt(.5f))<1e-6,"Offscreen playheads must return to the center on zoom");
    for(auto line:grid.lines(-2,4,800)) check(line.seconds>=0 && line.bar>=1,"Pre-track space must not invent negative bars");
    Spectrogram negative,blank;
    negative.stamp(50,144,400,288,12,0,1,false,0,288,-2,2);
    check(negative==blank,"Drawing wholly before zero must not edit or extend a clip");
    negative.stamp(200,144,400,288,12,0,1,false,0,288,-1,2);
    check(negative.at(0,144)==1,"Panning must allow painting exactly at time zero inside the canvas");
    Spectrogram image;image.energy[132*image.width+10]=.5f;
    EditHistory history;history.begin(image);
    image.stamp(192,156,383,288,12,.5f,1,false,0,288,4,2);
    check(image.seconds()>5 && image.width>Spectrogram::columns,"Drawing farther right must extend the clip");
    check(image.at(10,132)==.5f && image.sample(5*Spectrogram::columnsPerSecond,132)>.5f,"Growing must preserve existing data and painted pitch/time");
    history.commit(image);auto extended=image;
    auto pcm=synthesize(image);check(pcm.size()==size_t(image.lengthSamples),"Playback must include the extended clip's last sample");
    history.begin(image);image.truncateAfter(4*Spectrogram::sampleRate);history.commit(image);
    check(image.lengthSamples==(4*Spectrogram::sampleRate) && image.sample(5*Spectrogram::columnsPerSecond,132)==0,"Truncate after must delete the tail");
    check(history.undo(image) && image==extended,"Undo truncate must restore duration and all data");
    history.begin(image);image.truncateBefore(4*Spectrogram::sampleRate);history.commit(image);
    check(image.lengthSamples==extended.lengthSamples-(4*Spectrogram::sampleRate),"Truncate before must shorten by the exact sample count");
    check(image.sample(Spectrogram::columnsPerSecond,132)>.4f,"Truncate before must shift retained material to zero");
    check(history.undo(image) && image==extended,"Undo head trim must restore the complete clip");
    check(history.undo(image) && image.width==Spectrogram::columns,"Undo growth must restore original dimensions");
    check(history.redo(image) && image==extended,"Redo must restore the longer clip");
    image.truncateBefore(image.lengthSamples);check(image.lengthSamples==0 && synthesize(image).empty(),"Truncating the whole clip must produce an empty clip");
    for(float v:image.energy) check(v==0,"Empty clip must not retain hidden energy");
    Spectrogram batched,exact;
    int allocations=0,previousWidth=batched.width;
    for(int x=0;x<200;++x) {
        BrushRaster raster(float(x),150,700,320,12,.5f,1,0,288,4,2);
        if(raster.x1>=exact.width) exact.resizeWidth(raster.x1+1);
        batched.stamp(float(x),150,700,320,12,.5f,1,false,0,288,4,2,{1,0,0});
        exact.stamp(float(x),150,700,320,12,.5f,1,false,0,288,4,2,{1,0,0});
        if(batched.width!=previousWidth) {++allocations;previousWidth=batched.width;}
    }
    check(allocations<=2 && batched.width-exact.width<192,"Incremental growth must reserve at most one block of empty columns");
    check(batched.lengthSamples==exact.lengthSamples,"Reserved columns must not extend playback duration");
    for(int row=0;row<Spectrogram::rows;++row) for(int x=0;x<batched.width;++x)
        check(batched.at(x,row)==exact.at(x,row) && batched.colorAt(x,row)==exact.colorAt(x,row),
              "Reserved columns must preserve the same painted energy and color");
    check(synthesize(batched)==synthesize(exact),"Reserved columns must not change rendered audio");
    std::vector<float> source(22050);
    for(size_t i=0;i<source.size();++i) source[i]=.02f*std::sin(2*std::numbers::pi*440*i/Spectrogram::sampleRate);
    auto imported=analyzeAudio(source);check(imported.lengthSamples==int(source.size()),"Import analysis must preserve the exact sample count");
    float strongest=0;int pitch=0;
    for(int row=0;row<Spectrogram::rows;++row) {
        float energy=imported.at(imported.width/2,row);if(energy>strongest) {strongest=energy;pitch=row;}
    }
    check(std::abs(pitch-Spectrogram::rowForMidi(69))<=2 && strongest>.05f,"Imported A4 must appear near the labeled A4 row");
    std::cout<<"Timeline checks passed: growth, retained samples, trims, undo/redo, empty clips, import pitch/duration.\n";
}
