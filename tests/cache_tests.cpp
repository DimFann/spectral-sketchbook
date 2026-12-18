#include "SynthesisCache.h"
#include "CanvasRaster.h"
#include "SpectralImport.h"
#include <iostream>
#include <cstdlib>
#include <numbers>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
int main() {
    Spectrogram image;SynthesisCache audio;
    auto verifyAudio=[&](const char* message) {
        auto actual=audio.render(image),expected=synthesize(image);
        check(actual.size()==expected.size(),"Cached audio length differs");
        for(size_t i=0;i<actual.size();++i) check(std::abs(actual[i]-expected[i])<.000003f,message);
    };
    verifyAudio("Blank cached audio differs");
    image.stamp(160,100,600,300,14,.65f,.6f,false,233,466,0,2,{0,.5f,.5f});
    verifyAudio("First colored stroke differs");
    auto original=image;
    image.stamp(170,105,600,300,14,.65f,.8f,false,233,466,0,2,{1,0,0});
    verifyAudio("Overlapping color edit differs");
    image.stamp(165,100,600,300,8,0,1,true,233,466,0,2);
    verifyAudio("Erased interpolation interval differs");
    image=original;verifyAudio("Undo differs");
    image.enableColor();
    for(size_t i=0;i<image.energy.size();++i) if(image.energy[i]>0) image.timbre[i]={0,image.energy[i],0};
    verifyAudio("Color-only edit differs");
    image.stamp(500,100,600,300,14,.65f,.6f,false,233,466,2,2,{0,.5f,.5f});
    verifyAudio("Growth or old end fade differs");
    image.truncateAfter(Spectrogram::sampleRate);verifyAudio("Tail trim fade differs");
    image.lengthSamples=2*Spectrogram::sampleRate;verifyAudio("Length-only regrowth differs");
    image.truncateBefore(1234);verifyAudio("Head trim differs");
    image.truncateAfter(0);verifyAudio("Empty clip differs");
    std::vector<float> source(4000);
    for(size_t i=0;i<source.size();++i) source[i]=float(.04*std::sin(2*std::numbers::pi*440*i/Spectrogram::sampleRate));
    image=analyzeAudio(source);verifyAudio("Imported source fallback differs");
    image.stamp(30,100,600,300,14,.65f,.6f,false,233,466,0,.1f,{1,0,0});
    verifyAudio("Imported additions differ");
    image=original;verifyAudio("New painted document after import differs");
    CanvasRaster raster;BrushPreview preview;Brush brush;brush.wave={1,0,0};
    unsigned revision=1;size_t calls=0;
    auto color=[&](float energy,WaveMix density,float baseline) {
        ++calls;return uint32_t(energy*255)|(uint32_t(density.r*255)<<8)|(uint32_t(baseline*255)<<16);
    };
    auto verifyCanvas=[&](const BrushPreview* stamp,float start,float span,float bottom,float top,bool force=false) {
        raster.update(image,stamp,start,span,bottom,top,revision,force,color);
        for(int y=raster.firstRow;y<raster.firstRow+raster.rowCount;++y) for(int x=0;x<Spectrogram::columns;++x) {
            int row=Spectrogram::rows-1-y;CanvasColumn column(start,span,x);
            auto sample=sampleCanvas(image,stamp && stamp->affectsRow(row)?stamp:nullptr,row,column);
            float base=image.sourcePcm && image.reference?image.reference->sample(sample.column,row):0;
            check(raster.pixels[size_t(y)*Spectrogram::columns+x]==color(sample.energy,sample.density,base),"Cached canvas differs from uncached rendering");
        }
    };
    verifyCanvas(nullptr,0,2,233,466);
    calls=0;raster.update(image,nullptr,0,2,233,466,revision,false,color);
    check(calls==0,"Unchanged canvas must reuse its pixels");
    for(float y:{25.0f,180.0f,290.0f}) {
        preview.update(image,200,y,600,300,brush,.7f,233,466,0,2);
        verifyCanvas(&preview,0,2,233,466);
    }
    verifyCanvas(nullptr,0,2,233,466); // Moving off canvas removes the old preview.
    image.clear();++revision;verifyCanvas(nullptr,0,2,233,466);
    image=original;verifyCanvas(nullptr,0,2,233,466,true); // Active stroke without a queued render.
    ++revision;verifyCanvas(nullptr,-.4f,8,0,Spectrogram::rows-1);
    verifyCanvas(nullptr,.5f,.25f,450,650);
    image=analyzeAudio(source);++revision;verifyCanvas(nullptr,0,.1f,233,466);
    std::cout<<"Cache checks passed: audio matches full synthesis; canvas matches uncached pixels, previews, invalidation, zoom, and imports.\n";
}
