#include "Spectrogram.h"
#include "CanvasSampling.h"
#include "GridProjectIO.h"
#include "SelectionEdit.h"
#include "EditHistory.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
int main() {
    Spectrogram image;image.enableColor();int row=int(Spectrogram::rowForMidi(69));
    for(int x=0;x<image.width;++x) {image.energy[size_t(row)*image.width+x]=.8f;image.timbre[size_t(row)*image.width+x]=WaveMix{0,0,1,1,0,0}.scaled(.8f);}
    image.setSpectralMode(true);image.setSpectralMode(false);
    auto converted=image;
    {
        auto grown=converted;grown.resizeWidth(grown.width+7);
        for(int r=0;r<converted.rowCount();++r) for(int x=0;x<converted.width;++x)
            check(grown.at(x,r)==converted.at(x,r),"Growing a vector-backed converted canvas must preserve the original row stride");
        check(synthesize(grown)==synthesize(converted),"Reserving extra canvas width must not move or alter converted audio");
    }
    EditHistory history;history.begin(image);
    image.stamp(192,float(Spectrogram::rows-1-row),383,float(Spectrogram::rows-1),2000,0,1,true);
    check(history.commit(image),"Erasing converted content must be undoable");auto erased=image;history.begin(image);
    check(std::all_of(image.energy.begin(),image.energy.end(),[](float v) {return v==0;}),"The converted blue stroke must be completely erased before repainting");
    image.stamp(192,float(Spectrogram::rows-1-row),383,float(Spectrogram::rows-1),12,0,1,false,0,Spectrogram::rows-1,0,2,WaveMix{1,0,0,0,1,0});
    auto sampled=sampleSingleCanvas(image,nullptr,row,CanvasColumn(0,2,192));
    check(sampled.density.weights().saw>.999f && sampled.density.pan()>.999f,"Repainting must not resurrect erased blue color or its stereo pan");
    auto left=synthesizeLayer(image,nullptr,-1);
    check(std::all_of(left.begin(),left.end(),[](float v) {return std::abs(v)<.000001f;}),"Repainting must not resurrect erased retained audio in its old channel");
    auto painted=image;
    check(history.commit(image) && history.undo(image) && image==erased && history.redo(image) && image==painted,
          "Undo/Redo must restore retained coverage alongside new paint");
    {
        auto covered=converted;
        for(int r=0;r<covered.rowCount();++r) if(converted.reference->at(192,r)>0)
            for(int x=0;x<converted.width;++x) covered.stamp(float(x),float(Spectrogram::rows-1-r),383,float(Spectrogram::rows-1),.5f,0,1,false,0,Spectrogram::rows-1,0,2,WaveMix{1,0,0,0,1,0});
        auto sample=sampleSingleCanvas(covered,nullptr,row,CanvasColumn(0,2,192));
        check(covered.retainedAt(192,row)==0 && sample.density.weights().saw>.999f && sample.density.pan()>.999f,
              "Full-strength paint must cover converted strokes without requiring an erase first");
        auto audio=synthesizeLayer(covered,nullptr,-1);
        check(std::all_of(audio.begin(),audio.end(),[](float v) {return std::abs(v)<.000001f;}),"Painting over retained strokes must replace their old audible contribution");
    }
    {
        auto partial=converted;Brush tool{.5f,0};tool.wave={1,0,0,0,1,0};BrushPreview preview;
        preview.update(partial,192,float(Spectrogram::rows-1-row),383,float(Spectrogram::rows-1),tool,.4f,0,Spectrogram::rows-1,0,2);
        partial.stamp(192,float(Spectrogram::rows-1-row),383,float(Spectrogram::rows-1),.5f,0,.4f,false,0,Spectrogram::rows-1,0,2,tool.wave);
        check(std::abs(partial.retainedAt(192,row)-.4f)<.000001f && std::abs(partial.paintedAt(192,row)-.4f)<.000001f,
              "Partial paint must independently track the surviving source and new brush coverage");
        check(preview.sampleRetained(192,row)==partial.retainedAt(192,row) && preview.sampleColor(192,row)==partial.colorAt(192,row),
              "Live previews must match the stored takeover of retained content");
        auto before=partial;
        check(!partial.stamp(192,float(Spectrogram::rows-1-row),383,float(Spectrogram::rows-1),.5f,0,.4f,false,0,Spectrogram::rows-1,0,2,tool.wave) && partial==before,
              "Repeated paint events must not progressively destroy or revive retained audio");
        check(converted.retainedGain.empty(),"Preview and editing copies must not mutate the original source snapshot");
    }
    for(float pressure:{.01f,.0137f,.137f,.3333f,.4f,.666f,.7999f,.9f}) {
        auto subject=converted;
        subject.stamp(192,float(Spectrogram::rows-1-row),383,float(Spectrogram::rows-1),.5f,0,pressure,false,0,Spectrogram::rows-1,0,2,WaveMix{1,0,0,0,1,0});
        auto before=subject;
        check(!subject.stamp(192,float(Spectrogram::rows-1-row),383,float(Spectrogram::rows-1),.5f,0,pressure,false,0,Spectrogram::rows-1,0,2,WaveMix{1,0,0,0,1,0}) && subject.sameSnapshot(before),
              "Repeated fractional-pressure stamps must not detach unchanged coverage or dirty the document");
    }
    {
        auto trimmed=painted;trimmed.truncateBefore(4000);trimmed.truncateAfter(60000);
        auto audio=synthesizeLayer(trimmed,nullptr,-1);
        check(std::all_of(audio.begin(),audio.end(),[](float v) {return std::abs(v)<.000001f;}),"Trims must preserve erased-source coverage");
        auto moved=painted;moveSelection(moved,0,48000,48000);
        audio=synthesizeLayer(moved,nullptr,-1);
        check(std::all_of(audio.begin(),audio.end(),[](float v) {return std::abs(v)<.000001f;}),"Selection moves must not restore erased retained channels");
        auto switched=painted;switched.setSpectralMode(true);switched.setSpectralMode(false);
        audio=synthesizeLayer(switched,nullptr,-1);
        check(std::all_of(audio.begin(),audio.end(),[](float v) {return std::abs(v)<.000001f;}),"Later mode changes must bake only surviving source and new paint");
    }
    auto path=std::filesystem::temp_directory_path()/("ssk-retained-edit-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".ssk");
    std::string error;check(saveGridProject(path,painted,error),error.c_str());auto loaded=loadGridProject(path);
    check(loaded.image && *loaded.image==painted,"Saved projects must round-trip independent retained coverage");
    left=synthesizeLayer(*loaded.image,nullptr,-1);
    check(std::all_of(left.begin(),left.end(),[](float v) {return std::abs(v)<.000001f;}),"Reopening must not resurrect erased audio");
    auto invalid=painted;invalid.retainedGain[size_t(row)*invalid.width+192]=2;
    check(!saveGridProject(path,invalid,error),"Invalid retained coverage must be rejected");
    loaded=loadGridProject(path);check(loaded.image && *loaded.image==painted,"A rejected save must leave the existing project intact");
    check(saveGridProject(path,converted,error),error.c_str());
    {std::fstream file(path,std::ios::in|std::ios::out|std::ios::binary);file.seekp(8);const char version10[]={10,0,0,0};file.write(version10,4);}
    auto legacy=loadGridProject(path);check(legacy.image && legacy.image->retainedGain.empty(),"Version 10 retained projects must still open");
    legacy.image->stamp(192,float(Spectrogram::rows-1-row),383,float(Spectrogram::rows-1),2000,0,1,true);
    legacy.image->stamp(192,float(Spectrogram::rows-1-row),383,float(Spectrogram::rows-1),12,0,1,false,0,Spectrogram::rows-1,0,2,WaveMix{1,0,0,0,1,0});
    sampled=sampleSingleCanvas(*legacy.image,nullptr,row,CanvasColumn(0,2,192));
    check(sampled.density.weights().saw>.999f && sampled.density.pan()>.999f,"Legacy converted strokes must also stay erased after repainting");
    std::filesystem::remove(path);
}
