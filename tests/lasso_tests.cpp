#include "FloatingSelection.h"
#include "LassoEdit.h"
#include "TimeSelection.h"
#include "SpectralImport.h"
#include "EditHistory.h"
#include <cstdlib>
#include <iostream>
#include <numbers>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
bool close(double a,double b) {return std::abs(a-b)<.00001;}
std::shared_ptr<SelectionRegion> shape(bool spectral=false) {
    auto region=std::make_shared<SelectionRegion>();region->spectral=spectral;
    region->points={{.1,290},{.5,290},{.5,305},{.3,305},{.3,320},{.1,320}};region->bounds();return region;
}
double magnitude(const std::vector<float>& pcm,int first,int last,double hz) {
    double re=0,im=0;for(int i=first;i<last;++i) {double angle=2*std::numbers::pi*hz*i/Spectrogram::sampleRate;re+=pcm[size_t(i)]*std::cos(angle);im+=pcm[size_t(i)]*std::sin(angle);}return std::hypot(re,im);
}
int main() {
    auto region=shape();check(region->contains(.2,310) && !region->contains(.4,310),"Concave lasso must preserve its unselected notch");
    for(int row=285;row<325;++row) {
        auto spans=selectionSpans(*region,row,384);
        for(int x=0;x<384;++x) {
            bool covered=false;for(auto [first,last]:spans) covered|=x>=first && x<last;
            check(covered==region->contains(double(x)/Spectrogram::columnsPerSecond,row),"Scanline mask must match the freeform outline");
        }
    }
    TimeSelection selection;selection.beginLasso(.1,290,false,1,false);
    for(auto p:region->points) selection.updateLasso(p.time,p.row);selection.release();
    check(selection.lasso && selection.exists() && selection.contains(.2,310) && !selection.contains(.4,310),"Freeform input must close and hit-test its actual polygon");
    selection.beginLasso(.2,300,true,1,false);selection.updateLasso(.7,312);selection.release();
    check(close(selection.rowShift,12) && selection.start>.59 && selection.start<.61,"Ctrl lasso drag must move in time and pitch");
    selection.floating=true;auto start=selection.start;selection.beginLasso(1.5,100,false,1,false);selection.updateLasso(1.8,150);selection.release();
    check(selection.start==start,"A plain click must not replace a floating lasso");selection.clear();check(!selection.exists() && !selection.floating,"Deselect must discard lasso and floating state");
    auto fractional=shape();for(auto& point:fractional->points) point.row+=.1;fractional->bounds();
    TimeSelection boundary;boundary.setRegion(*fractional,.1,false);boundary.layer=1;
    boundary.beginLasso(.2,300,true,1,false);boundary.updateLasso(.2,1e6);boundary.release();
    check(boundary.rowShift==std::floor(boundary.rowShift) && boundary.contains(.2,320+boundary.rowShift),
          "Frequency-edge clamping must keep complete selected cells inside their moved outline");

    Spectrogram source;source.enableColor();source.phaseSeeds.reset(source.width,source.rowCount(),0);
    for(int row:{300,310}) for(int x:{40,80}) {
        size_t i=size_t(row)*source.width+x;source.energy[i]=row==300?.25f:.3f;
        source.timbre[i]=WaveMix{0,0,1,1,0,0}.scaled(source.energy[i]);source.phaseSeeds[i]=123;
    }
    source.energy[size_t(312)*source.width+232]=.4f;
    source.timbre[size_t(312)*source.width+232]=WaveMix{0,1,0,0,1,0}.scaled(.4f);
    source.layers.emplace_back();source.layers[0].energy[size_t(300)*source.width+40]=.7f;auto other=source.layers[0];
    auto before=source;auto move=prepareRegionMove(source,region);
    check(close(move.selected.at(40,300),.25) && move.selected.at(80,310)==0 && close(move.remaining.at(80,310),.3),"Lasso extraction must select cells, not its bounding rectangle");
    auto moved=source;int at=int(region->firstSample()+Spectrogram::sampleRate);moveRegionSelection(moved,move,at,12);
    check(moved.at(40,300)==0 && close(moved.at(80,310),.3) && close(moved.at(232,312),.65),"Two-axis move must clear selected source cells and mix at destination");
    check(moved.seedAt(272,312)==123 && moved.colorAt(272,312).pan()==-1 && moved.layers[0]==other,"Lasso move must preserve phase, pan and other layers");
    check(source.sameSnapshot(before),"Preparing or previewing a freeform move must leave original data untouched");
    auto clip=copyRegionSelection(source,region);auto pasted=source;pasteRegionSelection(pasted,clip,at,-10);
    check(close(pasted.at(232,290),.25) && close(pasted.at(40,300),.25),"Lasso paste must support independent pitch movement without clearing its source");
    FloatingSelection floating;floating.beginMove(source,0,region->firstSample(),region->lastSample());
    floating.region=region;floating.at=at;floating.rowShift=12;
    check(floating.withoutFloating()==move.remaining && close(floating.withoutFloating().at(232,312),.4),
          "Deleting a floating lasso must keep the original mask hole and preserve destination material regardless of pitch/time movement");
    auto deleted=source;deleteRegionSelection(deleted,region);
    check(deleted.at(40,300)==0 && close(deleted.at(80,310),.3) && deleted.layers[0]==other,"Cut/delete must respect the polygon and layer isolation");
    EditHistory history;history.begin(source);source=moved;check(history.commit(source) && history.undo(source) && source==before && history.redo(source) && source==moved,"Committed lasso edits must undo and redo exactly");
    constexpr int rate=Spectrogram::sampleRate;std::vector<float> pcm(rate),right(rate);
    for(int i=0;i<rate;++i) {pcm[size_t(i)]=.2f*std::sin(float(2*std::numbers::pi*440*i/rate));right[size_t(i)]=pcm[size_t(i)]*.5f;}
    auto imported=analyzeAudio(pcm);imported.sourceRightPcm=std::make_shared<const std::vector<float>>(right);
    auto audioRegion=std::make_shared<SelectionRegion>();audioRegion->points={{0,300},{1,300},{1,500},{0,500}};audioRegion->bounds();
    auto audioMove=prepareRegionMove(imported,audioRegion);
    for(int i=0;i<rate;++i) {
        check(std::abs((*audioMove.selected.sourcePcm)[size_t(i)]+(*audioMove.remaining.sourcePcm)[size_t(i)]-pcm[size_t(i)])<.000001f,"Separating retained audio must conserve original samples");
    }
    auto shifted=imported;moveRegionSelection(shifted,audioMove,rate,48);
    const auto& output=*shifted.sourcePcm;double target=magnitude(output,rate+rate/5,rate+rate*4/5,880),old=magnitude(output,rate+rate/5,rate+rate*4/5,440);
    check(target>100 && target>old*20,"Pitch-shifted retained audio must sound one octave higher without shortening the selected interval");
    for(int i=rate+rate/5;i<rate+rate*4/5;++i) check(std::abs((*shifted.sourceRightPcm)[size_t(i)]-output[size_t(i)]*.5f)<.00001f,"Retained stereo channels must keep their relative levels during pitch shifts");
    auto spectrum=imported;spectrum.setSpectralMode(true);
    auto bins=std::make_shared<SelectionRegion>();bins->spectral=true;bins->points={{0,50},{1,50},{1,100},{0,100}};bins->bounds();
    auto spectrumMove=prepareRegionMove(spectrum,bins);moveRegionSelection(spectrum,spectrumMove,rate,50);
    double translated=440+50*Spectrogram::spectrumBinHz;
    check(magnitude(*spectrum.sourcePcm,rate+rate/5,rate+rate*4/5,translated)>100 &&
          magnitude(*spectrum.sourcePcm,rate+rate/5,rate+rate*4/5,translated)>20*magnitude(*spectrum.sourcePcm,rate+rate/5,rate+rate*4/5,440),
          "Spectrum lasso movement must translate retained audio by native Hz bins");
    ImportControl cancelled;cancelled.cancelRequested=true;bool stopped=false;
    try {prepareRegionMove(before,region,&cancelled);} catch(const ImportCancelled&) {stopped=true;}
    check(stopped,"Lasso processing must honor cancellation");
}
