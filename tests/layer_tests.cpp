#include "GridProjectIO.h"
#include "SynthesisCache.h"
#include "SpectrumView.h"
#include "EditHistory.h"
#include "CanvasSampling.h"
#include <fstream>
#include <iostream>
#include <cstdlib>
#include <chrono>
#include <numbers>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
Spectrogram tone(int note) {
    Spectrogram s;s.lengthSamples=12000;int row=int(Spectrogram::rowForMidi(float(note)));
    s.enableColor();for(int x=0;x<48;++x) {s.energy[size_t(row)*s.width+x]=.3f;s.timbre[size_t(row)*s.width+x]={0,.3f,0};}
    return s;
}
int main() {
    Spectrogram fresh;check(fresh.visible && !fresh.muted,"New layers must start visible and unmuted");
    auto visual=tone(69);visual.layers.push_back(tone(81));visual.layers[0].layerName="Upper";
    CanvasColumn column(0,.25f,96);int upperRow=int(Spectrogram::rowForMidi(81));
    for(bool spectrum:{false,true}) {
        auto shown=visual;shown.setSpectralMode(spectrum);shown.layers[0].setSpectralMode(spectrum);
        auto visible=sampleCanvas(shown,nullptr,upperRow,column);
        check(visible.energy>0,"A visible layer must contribute paint in either drawing mode");
        shown.layers[0].muted=true;
        check(sampleCanvas(shown,nullptr,upperRow,column).energy==visible.energy,"Muting audio must not dim or hide paint");
        shown.layers[0].muted=false;
        auto pcm=synthesize(shown);SynthesisCache visibilityCache;auto warm=visibilityCache.render(shown);
        shown.layers[0].visible=false;
        check(sampleCanvas(shown,nullptr,upperRow,column).energy==0,"The eye must hide only its layer's strokes");
        check(sampleCanvas(shown,nullptr,int(Spectrogram::rowForMidi(69)),column).energy>0,"Hiding an upper layer must preserve lower paint");
        check(synthesize(shown)==pcm && visibilityCache.render(shown)==warm,"Hiding strokes must leave synthesized and cached audio unchanged");
        shown.visible=false;
        check(sampleCanvas(shown,nullptr,upperRow,column).energy==0,"All hidden layers must produce a blank paint canvas");
    }
    auto hiddenSingle=tone(69);hiddenSingle.visible=false;
    check(sampleCanvas(hiddenSingle,nullptr,int(Spectrogram::rowForMidi(69)),column).energy==0,"Single-layer visibility must bypass the canvas fast path");
    auto image=tone(69),aligned=image;image.phaseSeed=12345;
    auto first=synthesize(image),second=synthesize(image),old=synthesize(aligned);
    check(first==second && first!=old,"Random phase must be deterministic, audible, and saved independently of timbre");
    check(image.energy==aligned.energy && image.timbre==aligned.timbre,"Phase must not change paint/color data");
    image.layers.push_back(tone(81));image.layers.back().layerName="Upper";image.layers.back().layerGain=.6f;
    image.layers.back().phaseSeed=6789;image.layerGain=.7f;
    auto upper=synthesizeLayer(image.layers.back()),lower=synthesizeLayer(image),mixed=synthesize(image);
    for(size_t i=0;i<mixed.size();++i) check(mixed[i]==std::clamp(lower[i]*.7f+upper[i]*.6f,-1.0f,1.0f),"Layers must sum with independent gains and phases");
    SynthesisCache cache;
    auto compare=[&] {auto actual=cache.render(image),expected=synthesize(image);check(actual.size()==expected.size(),"Layered cache length differs");for(size_t i=0;i<actual.size();++i) check(std::abs(actual[i]-expected[i])<.000003f,"Layered cache differs from full mix");};
    compare();image.layers.back().phaseSeed=17;compare();image.layers.back().muted=true;compare();
    mixed=synthesize(image);for(size_t i=0;i<mixed.size();++i) check(mixed[i]==lower[i]*.7f,"Mute must retain independent lower audio");
    image.layers.back().muted=false;image.selectedLayer=1;auto before=image;
    image.selected().stamp(170,150,600,300,8,0,.5f,false,233,466,0,.25f,{1,0,0});
    check(image.energy==before.energy && image.layers.back().energy!=before.layers.back().energy,"Painting a selected layer must leave other layers intact");compare();
    EditHistory history;history.begin(image);image.layers.back().muted=true;history.commit(image);
    check(history.undo(image) && !image.layers.back().muted && history.redo(image) && image.layers.back().muted,"Layer settings must support undo/redo");
    image.truncateAfter(10000);compare();image.truncateBefore(1234);compare();
    auto selected=image;selected.selectedLayer=0;check(selected==image,"Layer selection must not dirty a document");
    auto folder=std::filesystem::temp_directory_path()/("sketchbook-layer-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(folder);auto path=folder/"layers.ssk";std::string error;
    image.visible=false;image.layers[0].visible=false;
    check(saveGridProject(path,image,error),"Layered save failed");auto loaded=loadGridProject(path);
    check(loaded.image && *loaded.image==image && synthesize(*loaded.image)==synthesize(image),"Layered project must preserve exact phases, mix, and settings");
    check(saveGridProject(path,aligned,error),"Single-layer save failed");
    std::ifstream in(path,std::ios::binary);std::string data((std::istreambuf_iterator<char>(in)),{});in.close();
    auto legacy=data;legacy[8]=3;legacy.erase(48,24+aligned.layerName.size());
    {std::ofstream out(path,std::ios::binary);out.write(legacy.data(),legacy.size());}
    loaded=loadGridProject(path);check(loaded.image && loaded.image->visible && *loaded.image==aligned && synthesize(*loaded.image)==old,"Version 3 projects must open with their original aligned phases");
    auto invalidFlags=data;invalidFlags[28]=char(static_cast<unsigned char>(invalidFlags[28])|64);
    {std::ofstream out(path,std::ios::binary);out.write(invalidFlags.data(),invalidFlags.size());}
    check(!loadGridProject(path).image,"Unknown project flag bits must still be rejected");
    auto invalid=data;invalid[64]=16;
    {std::ofstream out(path,std::ios::binary);out.write(invalid.data(),invalid.size());}
    check(!loadGridProject(path).image,"Invalid layer counts must be rejected");
    auto square=synthesize(aligned);aligned.timbre.clear();auto sine=synthesize(aligned);
    auto squareGrid=analyzeMagnitude(square),sineGrid=analyzeMagnitude(sine);
    int third=int(std::round(Spectrogram::rowForFrequency(1320)));float squarePeak=0,sinePeak=0;
    for(int r=third-3;r<=third+3;++r) for(int x=0;x<squareGrid.width;++x) {squarePeak=std::max(squarePeak,squareGrid.at(x,r));sinePeak=std::max(sinePeak,sineGrid.at(x,r));}
    check(squarePeak>sinePeak*5,"Rendered spectrogram must show actual square-wave harmonics");
    check(!squareGrid.sourcePcm && !squareGrid.reference,"Display analysis must not allocate imported source copies");
    SpectrumView view;view.request(std::make_shared<const std::vector<float>>(square));
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(4);
    while(!view.snapshot().image && std::chrono::steady_clock::now()<deadline) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    auto display=view.snapshot();check(display.image && display.image->lengthSamples==int(square.size()),"Background spectrogram must publish the analyzed snapshot");
    auto displayDoc=visual;displayDoc.layers[0].visible=false;
    auto playback=std::make_shared<const std::vector<float>>(synthesize(displayDoc));
    auto beforeDisplay=displayDoc;auto revision=display.revision;
    view.requestVisible(displayDoc,playback,1);
    deadline=std::chrono::steady_clock::now()+std::chrono::seconds(4);
    while((view.snapshot().revision<=revision || view.snapshot().updating) && std::chrono::steady_clock::now()<deadline) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    display=view.snapshot();auto filtered=displayDoc;filtered.layers[0].muted=true;
    auto expected=analyzeMagnitude(synthesize(filtered),nullptr,true);
    check(display.revision>revision && display.image && display.image->energy.size()==expected.energy.size(),"Hidden-layer spectrum analysis must publish a display-only mix");
    for(size_t i=0;i<expected.energy.size();++i) check(std::abs(display.image->energy[i]-expected.energy[i])<.00001f,"Hidden layers must not leak into the displayed spectrum");
    check(displayDoc==beforeDisplay && synthesize(displayDoc)==*playback,"Display visibility must not alter playback or the input document");
    view.requestVisible(displayDoc,playback,1);check(!view.snapshot().updating,"Repeated visible-mix requests must coalesce without extra FFT work");
    revision=display.revision;view.request(playback);
    deadline=std::chrono::steady_clock::now()+std::chrono::seconds(4);
    while((view.snapshot().revision<=revision || view.snapshot().updating) && std::chrono::steady_clock::now()<deadline) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(view.snapshot().revision>revision,"Restoring all-visible analysis must accept the same playback snapshot");
    Spectrogram shorter=tone(69);shorter.lengthSamples=3000;auto longer=tone(81);longer.lengthSamples=12000;
    shorter.layers.push_back(longer);shorter.truncateBefore(6000);
    check(shorter.lengthSamples==0 && shorter.layers[0].lengthSamples==6000,"Shared timeline trims must handle a layer longer than the base track");
    std::filesystem::remove(path);std::filesystem::remove(folder);
    std::cout<<"Layer checks passed: phase stability, mixing, independent paint, mute/gain, history, cache, v4 persistence, v3 compatibility, and actual-audio spectrogram.\n";
}
