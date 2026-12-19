#include "Spectrogram.h"
#include "EditHistory.h"
#include "PitchViewport.h"
#include "BrushGesture.h"
#include "CanvasSampler.h"
#include "BrushShape.h"
#include "BrushPreview.h"
#include "AudioContent.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <numbers>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
double rms(const std::vector<float>& v) {double sum=0;for(float x:v) {check(std::isfinite(x),"Nonfinite audio");sum+=x*x;}return std::sqrt(sum/v.size());}
double magnitude(const std::vector<float>& v,double hz) {
    double re=0,im=0;for(size_t i=0;i<v.size();++i) {double p=2*std::numbers::pi*hz*i/Spectrogram::sampleRate;re+=v[i]*std::cos(p);im+=v[i]*std::sin(p);}return std::hypot(re,im);
}
int main() {
    check(findContentEnd(std::vector<float>{0,.1f,0,contentSilenceThreshold*.5f})==2,"Quiet trailing samples must not extend playback");
    check(findContentEnd(std::vector<float>{0,contentSilenceThreshold*.5f})==0,"A below-threshold sample must count as empty");
    check(findContentEnd(std::vector<float>{.1f,0,0,.2f})==4,"Internal silence must not shorten content before a later sound");
    check(compositeBrush(0,Spectrogram::minimumEnergy*.5f,false)==0,"Sub-visible brush samples must count as deleted");
    check(compositeBrush(.2f,1-Spectrogram::minimumEnergy*.5f,true)==0,"Sub-visible eraser residue must snap to zero");
    Spectrogram weak,empty;
    weak.stamp(192,144,383,288,12,0,Spectrogram::minimumEnergy*.5f,false,0,288,4,2);
    check(weak==empty,"Sub-visible drawing must not extend the clip or allocate hidden future content");
    check(Spectrogram::sampleRate==48000,"Internal audio must use 48 kHz");
    check(Spectrogram::frequency(0)==1,"Bottom row must be exactly 1 Hz");
    check(std::abs(Spectrogram::frequency(Spectrogram::rowForMidi(69))-440)<1e-6,"A4 row must be 440 Hz");
    check(std::abs(Spectrogram::frequency(49)/Spectrogram::frequency(1)-2)<1e-6,"Interior octaves must double frequency");
    check(Spectrogram::frequency(Spectrogram::rows-1)==Spectrogram::sampleRate/2.0,"Top row must reach exactly Nyquist");
    for(double row=0;row<=Spectrogram::rows-1;row+=.25) {
        check(std::abs(Spectrogram::rowForFrequency(Spectrogram::frequency(row))-row)<1e-8,"Frequency mapping must round-trip, including endpoint intervals");
        if(row>0) check(Spectrogram::frequency(row)>Spectrogram::frequency(row-.25),"Frequency mapping must increase strictly");
    }
    PitchViewport view;
    const float full=Spectrogram::rows-1;
    check(view.bottom==0 && view.top()==full,"Initial viewport must show 1 Hz through Nyquist");
    view.scroll(12);check(view.bottom==0,"Full-range view must stay within the canvas");
    view.setZoom(2,.25f);
    check(view.span()==full/2 && view.rowAt(.25f)==full*.75f,"Pitch zoom must preserve the row under its anchor");
    view.scroll(-10000);
    view.scroll(12);check(view.rowAt(.5f)==12+full/4,"Scroll must move the visible pitch range");
    check(std::abs(view.normalizedY(view.rowAt(.37f))-.37f)<1e-6,"View mapping must round-trip");
    view.pan(100,400);check(view.bottom==12+full/8,"Drag must pan with the zoomed canvas");
    view.scroll(10000);check(view.top()==full,"Scroll must reach Nyquist");
    view.scroll(-10000);check(view.bottom==0,"Scroll must clamp to 1 Hz");
    view.setZoom(.01f);check(view.bottom==0 && view.top()==full,"Zoom out must stop at the full pitch range");
    view.setZoom(100);check(view.zoom==8,"Pitch magnification must clamp at 8x");
    view.reset();check(view.bottom==0 && view.zoom==1 && view.top()==full,"Full range must restore the original pitch scale");
    Spectrogram image;
    auto silence=synthesize(image);check(silence.size()==2*Spectrogram::sampleRate,"Two seconds at 48 kHz");check(rms(silence)==0,"Blank canvas must be silent");
    for(int x=0;x<Spectrogram::columns;++x) image.energy[int(Spectrogram::rowForMidi(69))*Spectrogram::columns+x]=1;
    auto loud=synthesize(image);
    check(magnitude(loud,440)>magnitude(loud,430)*20,"Painted A4 must produce a 440 Hz tone");
    for(float& v:image.energy) v*=0.25f;
    auto light=synthesize(image);
    check(rms(loud)>3.9*rms(light),"Pressure must preserve amplitude without normalization");
    check(loud.front()==0 && loud.back()==0,"Clip edges must fade to zero");
    Spectrogram high;
    for(int x=0;x<Spectrogram::columns;++x) high.energy[(Spectrogram::rows-2)*Spectrogram::columns+x]=1;
    auto highTone=synthesize(high);
    double nearNyquist=Spectrogram::frequency(Spectrogram::rows-2);
    check(nearNyquist>23000 && magnitude(highTone,nearNyquist)>magnitude(highTone,22000)*20,"High rows must synthesize above the old 20 kHz limit");
    Spectrogram low;
    for(int x=0;x<Spectrogram::columns;++x) low.energy[x]=1;
    auto lowTone=synthesize(low);
    check(magnitude(lowTone,1)>magnitude(lowTone,10)*20,"Bottom row must synthesize 1 Hz");
    image.clear();image.stamp(192,144,383,288,12,1,0.25f,false,0,288);
    check(std::abs(image.at(192,144)-0.25f)<1e-5,"Brush center must match pressure");
    check(image.at(198,144)<image.at(192,144) && image.at(198,144)>0,"Soft brush must fall off");
    check(image.at(210,144)==0,"Brush must stay inside radius");
    auto before=image.energy;image.stamp(192,144,383,288,12,1,0.25f,false,0,288);
    check(before==image.energy,"Repeated events must not increase loudness");
    image.stamp(192,144,383,288,12,0,1,true,0,288);check(image.at(192,144)==0,"Eraser must remove energy");
    image.clear();image.stamp(192,144,383,288,12,0,1,false,48,336);
    check(image.at(192,192)==1 && image.at(192,144)==0,"Scrolled painting must use the visible pitch coordinates");
    image.clear();image.stamp(-100,-100,383,288,10,1,1,false);check(rms(image.energy)==0,"Off-canvas strokes must be safe");
    std::fill(image.energy.begin(),image.energy.end(),1.0f);auto dense=synthesize(image);
    for(float v:dense) check(std::abs(v)<=1,"Dense painting must not overflow output");
    check(brushDrag(true,true,false)==BrushDrag::Size && brushDrag(true,false,false)==BrushDrag::Hardness &&
          brushDrag(false,true,false)==BrushDrag::None && brushDrag(true,true,true)==BrushDrag::None,
          "Ctrl+Alt size must precede Ctrl hardness; Alt is reserved for sampling and Space for navigation");
    {
        Spectrogram source;source.enableColor();
        constexpr int row=300,column=100;
        float seconds=column/Spectrogram::columnsPerSecond;
        double hz=source.rowFrequency(row);
        check(!sampleCanvasSound(source,seconds,hz),"Empty canvas must not replace the brush color");
        auto set=[&](Spectrogram& layer,WaveMix wave,float energy) {
            layer.enableColor();layer.energy[size_t(row)*layer.width+column]=energy;
            layer.timbre[size_t(row)*layer.width+column]=wave.scaled(energy);
        };
        set(source,WaveMix{0,0,1,1,0,0},.25f);
        auto sampled=sampleCanvasSound(source,seconds,hz);
        check(sampled && sampled->weights().sine>.999f && sampled->pan()==-1 && sampled->total()==1,
              "Sampling must preserve pan and waveform independently of pressure");
        source.layers.emplace_back();set(source.layers.back(),WaveMix{0,1,0,0,1,0},.75f);
        sampled=sampleCanvasSound(source,seconds,hz);
        check(sampled && std::abs(sampled->weights().square-.75f)<.001f && std::abs(sampled->pan()-.5f)<.001f,
              "Visible overlapping layers must produce density-weighted waveform and pan");
        source.layers.back().visible=false;
        sampled=sampleCanvasSound(source,seconds,hz);
        check(sampled && sampled->pan()==-1,"Hidden layers must not affect sampling");
        check(!sampleCanvasSound(source,-1,hz) && !sampleCanvasSound(source,50000,hz),"Sampling outside stored time must be empty");
    }
    Brush brush;BrushGesture gesture;
    gesture.begin(BrushDrag::Size,100,100,brush);gesture.update(106,108,brush);
    check(brush.radius==5,"Ten pixels of drag must produce ten pixels of diameter");
    gesture.update(90,100,brush);check(brush.radius==5,"Resize distance must work in every direction");
    gesture.update(3000,100,brush);check(brush.radius==512,"Brush diameter must cap at 1024 pixels");
    gesture.update(100,100,brush);check(brush.radius==.5f,"Minimum diameter must be one pixel");
    for(auto delta:{std::pair{40.0f,0.0f},std::pair{0.0f,-40.0f},std::pair{-40.0f,0.0f},std::pair{0.0f,40.0f}}) {
        brush.setHardness(.5f);gesture.begin(BrushDrag::Hardness,100,100,brush);
        gesture.update(100+delta.first,100+delta.second,brush);
        float expected=delta.first>0 || delta.second<0?.7f:.3f;
        check(std::abs(brush.hardness()-expected)<.0001f,"Hardness direction must match right/up and left/down");
    }
    gesture.update(10000,-10000,brush);check(brush.hardness()==1,"Hardness must clamp to one");
    gesture.update(-10000,10000,brush);check(brush.hardness()==0,"Hardness must clamp to zero");
    gesture.update(-9990,10000,brush);check(brush.hardness()>.049f,"Reversing from the hardness cap must respond immediately");
    check(brushFalloff(.5f,2)<brushFalloff(.5f,1)*.2f,"Minimum hardness must be softer than the previous softest brush");
    check(brushFalloff(0,2)==1 && brushFalloff(1,2)==0,"Very soft brushes must preserve center and edge bounds");
    gesture.end();check(!gesture.active(),"Released gestures must stop adjusting");
    Spectrogram previewSource;
    for(int row=0;row<Spectrogram::rows;++row) for(int x=0;x<previewSource.width;++x)
        previewSource.energy[size_t(row)*previewSource.width+x]=float((row+x)%11)/15;
    auto unchangedSource=previewSource;
    BrushPreview preview;
    for(bool erase:{false,true}) for(float radius:{.5f,5.0f,100.0f,512.0f})
    for(float softness:{0.0f,.65f,2.0f}) for(bool pressureEnabled:{false,true}) {
        Brush tool{radius,softness,erase,pressureEnabled};
        constexpr float timeStart=1.137f,bottom=37.25f,top=325.25f,inputPressure=.23f;
        preview.update(previewSource,12,170,700,320,tool,inputPressure,bottom,top,timeStart,2);
        auto stamped=previewSource;
        stamped.stamp(12,170,700,320,radius,softness,tool.opacity(inputPressure),erase,bottom,top,timeStart,2);
        for(int row=0;row<Spectrogram::rows;row+=7) for(int pixel=0;pixel<=700;pixel+=5) {
            float column=(timeStart+float(pixel)/700*2)*Spectrogram::columnsPerSecond;
            check(std::abs(preview.sample(column,row)-stamped.sample(column,row))<.00001f,
                  "Cursor preview must match the actual stamp, including erasing, pressure, grid and viewport");
        }
        check(previewSource==unchangedSource,"Preview must not change canvas data or duration");
    }
    std::cout<<"Preview checks passed: predicted draw/erase equals actual stamps across size, hardness, pressure and scrolled coordinates.\n";
    std::cout<<"Brush checks passed: distance diameter, caps, cardinal hardness gestures, softer falloff.\n";
    EditHistory history;
    image.clear();
    check(!history.undo(image) && !history.redo(image),"Empty history must be harmless");
    history.begin(image);image.energy[0]=0.25f;image.energy[1]=0.5f;
    check(history.commit(image),"Stroke must commit as one edit");
    history.begin(image);image.clear();history.commit(image);
    check(history.undo(image) && image.energy[0]==0.25f && image.energy[1]==0.5f,"Undo Clear must restore the full stroke");
    check(history.undo(image) && rms(image.energy)==0,"Undo must restore pre-stroke state");
    check(!history.undo(image),"Undo must stop at history boundary");
    history.begin(image);check(!history.commit(image),"Unchanged strokes must not create history");
    check(history.redo(image) && image.energy[0]==0.25f,"Unchanged strokes must preserve redo");
    history.begin(image);image.energy[0]=0;history.commit(image);
    check(!history.redo(image),"New erase edits must discard redo branch");
    check(history.undo(image) && image.energy[0]==0.25f,"Undo erase must restore amplitude");
    check(history.redo(image) && image.energy[0]==0,"Redo erase must remove amplitude again");
    EditHistory bounded;
    image.clear();
    for(size_t i=0;i<EditHistory::defaultLimit+4;++i) {bounded.begin(image);image.energy[0]=float(i+1);bounded.commit(image);}
    int undos=0;while(bounded.undo(image)) ++undos;
    check(undos==EditHistory::defaultLimit && image.energy[0]==4,"History must keep the configured most recent edits");
    bounded.setLimit(2);check(bounded.limit()==EditHistory::minimumLimit,"Undo limit must clamp to the minimum");
    bounded.setLimit(10000);check(bounded.limit()==EditHistory::maximumLimit,"Undo limit must clamp to the maximum");
    EditHistory phaseHistory;Spectrogram phased;
    phaseHistory.begin(phased);phased.energy[0]=.5f;phaseHistory.commit(phased);
    phased.phaseSeed=123;
    check(phaseHistory.undo(phased) && phased.energy[0]==0 && phased.phaseSeed==0,"Undo must restore document phase data");
    phased.phaseSeed=0;
    check(phaseHistory.redo(phased) && phased.energy[0]==.5f && phased.phaseSeed==123,"Redo must restore archived document phases");
    phaseHistory.begin(phased);phased.layerName="Renamed";phaseHistory.commit(phased);phased.phaseSeed=456;
    check(phaseHistory.undo(phased) && phased.layerName!="Renamed" && phased.phaseSeed==123,"Undo must restore the saved document phase");
    check(phaseHistory.redo(phased) && phased.layerName=="Renamed" && phased.phaseSeed==456,"Redo must restore the matching document phase");
    std::cout<<"History checks passed: transactions, Clear, erase, redo branching, no-op edits, capacity.\n";
    std::cout<<"DSP checks passed: pitch, duration, pressure, falloff, eraser, silence, limiter.\n";
}
