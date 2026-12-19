#include "SynthesisCache.h"
#include "CanvasRaster.h"
#include "PitchViewport.h"
#include "SpectralImport.h"
#include "EditHistory.h"
#include <iostream>
#include <cstdlib>
#include <numbers>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
int main() {
    for(bool spectrum:{false,true}) {
        Spectrogram strokes;strokes.setSpectralMode(spectrum);strokes.lengthSamples=48000;
        SynthesisCache cache;
        float top=float(strokes.rowCount()-1),height=float(strokes.rowCount());
        float y=height*(1-float(strokes.rowForHz(440))/top);
        auto stamp=[&](float x,uint32_t seed,WaveMix wave=WaveMix{0,.5f,.5f}) {return strokes.stamp(x,y,400,height,2,0,.5f,false,0,top,0,2,wave,seed);};
        stamp(40,0);auto aligned=synthesize(strokes);cache.render(strokes);
        EditHistory history;history.begin(strokes);stamp(140,12345);history.commit(strokes);
        auto randomized=synthesize(strokes);
        check(!strokes.phaseSeeds.empty(),"A randomized stroke must persist its own phase seeds");
        for(int i=0;i<16000;++i) check(std::abs(randomized[i]-aligned[i])<.0000001f,"A later random stroke must preserve earlier audio");
        int verification=0;
        auto verify=[&] {
            ++verification;
            auto actual=cache.render(strokes),expected=synthesize(strokes);
            for(size_t i=0;i<expected.size();++i) if(std::abs(actual[i]-expected[i])>=.000003f) {
                std::cerr<<"Mode "<<spectrum<<", edit "<<verification<<", sample "<<i<<", error "<<actual[i]-expected[i]<<'\n';
                check(false,"Per-stroke cached audio must match full synthesis");
            }
        };
        verify();auto before=strokes;
        check(!stamp(140,12345) && strokes==before,"Repeated stamps in one stroke must keep phase stable");
        check(stamp(140,67890),"A different stroke phase must count as an audio edit even at unchanged magnitude");verify();
        check(history.undo(strokes) && strokes.phaseSeeds.empty(),"Undo must restore the previous stroke phase data");verify();
        check(history.redo(strokes),"Redo must restore a randomized stroke");verify();
        auto randomizedSeeds=strokes.phaseSeeds;
        stamp(190,0);verify();
        int oldColumn=int(140.0f/400*2*Spectrogram::columnsPerSecond);
        int row=int(std::round(strokes.rowForHz(440)));
        check(strokes.seedAt(oldColumn,row)==randomizedSeeds[size_t(row)*strokes.width+oldColumn],"Turning randomization off for a later stroke must preserve earlier seeds");
        strokes.truncateAfter(42000);verify();strokes.truncateBefore(1500);verify();
        strokes.setSpectralMode(!spectrum);verify();
    }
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
            float base=sample.baseline;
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
    for(bool spectrum:{false,true}) {
        // Changing the viewport must not change the physical brush footprint.
        for(float x:{0.0f,200.0f,400.0f}) for(float y:{0.0f,100.0f,200.0f}) {
            Spectrogram cropped,expanded;cropped.setSpectralMode(spectrum);expanded.setSpectralMode(spectrum);
            float bottom=spectrum?1000.0f:200.0f,top=bottom+200;
            Brush tool{24,.65f,false,false};BrushPreview edgePreview;
            edgePreview.update(cropped,x,y,400,200,tool,1,bottom,top,1,2);
            cropped.stamp(x,y,400,200,24,.65f,1,false,bottom,top,1,2);
            expanded.stamp(x+200,y+100,800,400,24,.65f,1,false,bottom-100,top+100,0,4);
            check(cropped.width==expanded.width,"View-edge painting must grow the track by the full brush footprint");
            for(int row=0;row<cropped.rowCount();++row) for(int col=0;col<cropped.width;++col) {
                check(std::abs(cropped.at(col,row)-expanded.at(col,row))<.00001f,"Brush footprints must not crop to the visible time or frequency range");
                check(std::abs(edgePreview.sampleCell(col,row)-cropped.at(col,row))<.00001f,"Offscreen preview and stored brush footprint must agree");
            }
            cropped.stamp(x,y,400,200,24,.65f,1,true,bottom,top,1,2);
            expanded.stamp(x+200,y+100,800,400,24,.65f,1,true,bottom-100,top+100,0,4);
            for(size_t i=0;i<cropped.energy.size();++i)
                check(std::abs(cropped.energy[i]-expanded.energy[i])<.00001f,"Erasing must also reach beyond viewport edges");
        }
        auto subject=original;subject.setSpectralMode(spectrum);
        PitchViewport view;view.zoom=3;view.bottom=PitchViewport::initialBottom;view.setLinear(spectrum);
        CanvasRaster partial,fresh;size_t rasterCalls=0;
        auto rgba=[&](float value,WaveMix mix,float base) {++rasterCalls;return uint32_t(std::clamp(value,0.0f,1.0f)*255)|(uint32_t(mix.r*255)<<8)|(uint32_t(base*255)<<16);};
        partial.update(subject,nullptr,0,2,view.bottom,view.top(),0,false,rgba,spectrum,300);
        float bottom=spectrum?float(subject.rowForHz(view.frequencyAt(1))):view.bottom;
        float top=spectrum?float(subject.rowForHz(view.frequencyAt(0))):view.top();
        float y=view.normalizedY(466-233.0f/3)*300;
        check(subject.stamp(160,y,600,300,10,.65f,1,true,bottom,top,0,2),"Erasing painted cells must report a mutation");
        auto damage=std::pair{subject.rowFrequency(std::floor(top-(y+10)/300*(top-bottom))-1),subject.rowFrequency(std::ceil(top-(y-10)/300*(top-bottom))+1)};
        rasterCalls=0;partial.update(subject,nullptr,0,2,view.bottom,view.top(),1,false,rgba,spectrum,300,&damage);size_t changedCalls=rasterCalls;
        rasterCalls=0;fresh.update(subject,nullptr,0,2,view.bottom,view.top(),1,true,rgba,spectrum,300);
        check(changedCalls<rasterCalls/2,"An eraser edit must not rerasterize the whole visible canvas");
        for(int row=partial.firstRow;row<partial.firstRow+partial.rowCount;++row) for(int x=0;x<Spectrogram::columns;++x)
            check(partial.pixels[size_t(row)*Spectrogram::columns+x]==fresh.pixels[size_t(row)*Spectrogram::columns+x],"Partial eraser refresh must match a full redraw");
        check(!subject.stamp(160,y,600,300,10,.65f,1,true,bottom,top,0,2),"Repeated unchanged erasing must report no mutation");
        Brush eraser{10,.65f,true,false};BrushPreview probe;probe.update(subject,160,y,600,300,eraser,1,bottom,top,0,2);
        check(!probe.hasChanges(),"An already-applied eraser preview must not create dirty rows");
        rasterCalls=0;partial.update(subject,&probe,0,2,view.bottom,view.top(),1,false,rgba,spectrum,300);
        check(rasterCalls==0,"Unchanged erasing must reuse base pixels and skip preview composition");
        Spectrogram blank;blank.setSpectralMode(spectrum);eraser.radius=512;
        probe.update(blank,300,150,600,300,eraser,1,bottom,top,0,2);
        check(!probe.hasChanges() && probe.sample(100,int((bottom+top)*.5f))==0,"A large sparse eraser preview must not retain old changed-cell data");
    }
    MagnitudeCache analysis;
    auto pcm=std::make_shared<std::vector<float>>(4*Spectrogram::sampleRate,0);
    for(size_t i=0;i<pcm->size();++i) (*pcm)[i]=float(.02*std::sin(2*std::numbers::pi*440*i/Spectrogram::sampleRate));
    auto verifyAnalysis=[&](const char* message) {
        auto actual=analysis.analyze(pcm);auto expected=analyzeMagnitude(*pcm,nullptr,true);
        check(actual->energy==expected.energy && actual->width==expected.width && actual->lengthSamples==expected.lengthSamples,message);
        return actual;
    };
    auto firstAnalysis=verifyAnalysis("First cached FFT analysis must match full analysis exactly");
    check(analysis.transformedColumns()==size_t(firstAnalysis->width),"Initial analysis must compute every FFT window");
    pcm=std::make_shared<std::vector<float>>(*pcm);
    verifyAnalysis("Equal PCM in a new snapshot must preserve exact FFT magnitudes");
    check(analysis.transformedColumns()==0,"Identical PCM must not recompute FFT windows");
    pcm=std::make_shared<std::vector<float>>(*pcm);(*pcm)[48000]+=.01f;
    verifyAnalysis("A local PCM edit must refresh every overlapping FFT window");
    check(analysis.transformedColumns()>0 && analysis.transformedColumns()<size_t(firstAnalysis->width/4),"Small edits must reuse most FFT windows");
    pcm=std::make_shared<std::vector<float>>(*pcm);pcm->resize(pcm->size()+17000,.01f);
    verifyAnalysis("Audio growth must refresh padded tail windows and new columns");
    pcm=std::make_shared<std::vector<float>>(*pcm);pcm->resize(72000);
    verifyAnalysis("Trimming must remove stale tail energy from overlapping windows");
    pcm=std::make_shared<std::vector<float>>();verifyAnalysis("Empty audio must remove all cached spectral energy");
    std::cout<<"Cache checks passed: audio matches full synthesis; canvas matches uncached pixels, previews, invalidation, zoom, and imports.\n";
}
