#include "Instrument.h"
#include "Preferences.h"
#include "GridProjectIO.h"
#include "SelectionEdit.h"
#include "StrokeWorker.h"
#include "SynthesisCache.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
double power(const std::vector<float>& pcm,int first=0,int last=-1) {
    if(last<0) last=int(pcm.size());double value=0;
    for(int i=first;i<std::min(last,int(pcm.size()));++i) value+=double(pcm[i])*pcm[i];return value;
}
int main() {
    for(int mode:{0,1}) {
        Spectrogram existing;existing.setDrawingMode(mode);
        float height=float(existing.rowCount()),top=height-1;
        float y=height*(1-float(existing.rowForHz(220))/top);
        existing.stamp(40,y,400,height,2,0,.3f,false,0,top,0,2,WaveMix{1,0,0,.2f,.8f,0},1234);
        auto l=synthesize(existing,nullptr,-1),r=synthesize(existing,nullptr,1);
        existing.setDrawingMode(2);
        check(synthesize(existing,nullptr,-1)==l && synthesize(existing,nullptr,1)==r,"Entering Instrument from either existing synthesis model must preserve exact stereo PCM");
    }
    std::vector<InstrumentPoint> path{{.2,55,.7f},{.5,55,.7f}};
    WaveMix wave{.6f,0,.4f,1,0,0};
    Spectrogram instrument;instrument.setDrawingMode(2);
    auto empty=instrument;EditHistory history;history.begin(instrument);
    check(paintInstrument(instrument,path,InstrumentSettings{},wave,1234),"Bass stroke must render");
    check(history.commit(instrument),"Instrument stroke must be undoable");
    auto left=synthesize(instrument,nullptr,-1),right=synthesize(instrument,nullptr,1);
    check(power(left)>1 && power(right)==0,"Instrument barrel pan must isolate channels");
    check(power(left,0,9600)==0,"Instrument onset must follow timeline position");
    check(history.undo(instrument) && instrument==empty && history.redo(instrument),"Instrument Undo/Redo must restore one complete voice");
    for(int mode:{0,1,2,1,0,2}) {
        instrument.setDrawingMode(mode);
        check(synthesize(instrument,nullptr,-1)==left && synthesize(instrument,nullptr,1)==right,"All mode switches must preserve exact stereo PCM");
    }
    SynthesisCache cache(-1);check(cache.render(instrument)==left,"Cached instrument playback must agree with export");
    auto old=instrument;
    std::vector<InstrumentPoint> second{{.8,110,.3f}};
    check(paintInstrument(instrument,second,InstrumentSettings::defaults(2),WaveMix{0,0,1}),"Overlapping presets must be supported");
    auto mixed=synthesize(instrument,nullptr,-1);
    check(std::equal(left.begin(),left.begin()+36000,mixed.begin()),"New instruments must preserve earlier PCM before onset");
    check(synthesize(old,nullptr,-1)==left,"Instrument edits must not mutate shared history sources");
    check(cache.render(instrument)==mixed,"Instrument cache must invalidate retained PCM edits");
    auto pathOnDisk=std::filesystem::temp_directory_path()/("instrument-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".ssk");
    std::string error;check(saveGridProject(pathOnDisk,instrument,error),error.c_str());
    auto loaded=loadGridProject(pathOnDisk);check(loaded.image && loaded.image->drawingMode()==2 && synthesize(*loaded.image,nullptr,-1)==mixed,"Instrument project must restore mode and exact sound");
    std::filesystem::remove(pathOnDisk);
    auto trimmed=instrument;trimmed.truncateBefore(4800);check(trimmed.instrumentMode,"Trims must preserve instrument mode");
    auto clip=copySelection(instrument,0,instrument.lengthSamples);check(clip.layer.instrumentMode,"Selection copies must retain instrument mode");
    auto erased=instrument;erased.clear();check(power(synthesize(erased))==0 && erased.instrumentMode,"Clear must silence instruments without changing mode");
    auto masked=instrument;
    for(float& value:masked.energy) value=0;
    check(power(synthesize(masked))==0,"Erasing the complete spectral mask must silence retained instrument audio");
    auto edited=instrument;
    for(int row=0;row<edited.rowCount();++row) for(int x=0;x<edited.width;++x) {
        if(edited.rowFrequency(row)>200) edited.energy[size_t(row)*edited.width+x]*=.5f;
    }
    auto afterErase=synthesize(edited,nullptr,-1);edited.setDrawingMode(1);edited.setDrawingMode(2);
    check(synthesize(edited,nullptr,-1)==afterErase,"Switching after spectral erasing must retain the edited instrument sound exactly");
    // Event density must not retrigger a voice; repeated taps at the same
    // timeline point have the same envelope, waveform and deterministic phase.
    for(int preset=0;preset<3;++preset) {
        auto settings=InstrumentSettings::defaults(preset);
        Spectrogram sparse,dense;sparse.setDrawingMode(2);dense.setDrawingMode(2);
        std::vector<InstrumentPoint> one{{.1,55,.8f}},many(20,one[0]);
        paintInstrument(sparse,one,settings,WaveMix{0,0,1});paintInstrument(dense,many,settings,WaveMix{0,0,1});
        check(synthesize(sparse)==synthesize(dense),"Repeated input must not retrigger instruments");
        Spectrogram released;released.setDrawingMode(2);many.push_back({.1,55,0});
        paintInstrument(released,many,settings,WaveMix{0,0,1});
        check(synthesize(sparse)==synthesize(released),"Zero pressure on lift must not cancel a stationary instrument tap");
        check(power(synthesize(sparse))>0,"Every preset must produce audible samples");
        if(preset>0) check(power(synthesize(sparse),10000,14000)>power(synthesize(sparse),26000,30000)*10,"Percussion must decay");
    }
    Spectrogram soft,loud;soft.setDrawingMode(2);loud.setDrawingMode(2);
    std::vector<InstrumentPoint> a{{.1,110,.2f}},b{{.1,110,.8f}};
    paintInstrument(soft,a,InstrumentSettings{},WaveMix{});paintInstrument(loud,b,InstrumentSettings{},WaveMix{});
    check(std::abs(power(synthesize(loud))/power(synthesize(soft))-16)<.001,"Pressure must control amplitude without normalization");
    auto sine=synthesize(loud);Spectrogram saw;saw.setDrawingMode(2);paintInstrument(saw,b,InstrumentSettings{},WaveMix{1,0,0});
    check(synthesize(saw)!=sine,"The retained barrel must audibly change instrument waveform");
    // Exercise the real queued stroke route, including completion and a second
    // immediately queued gesture. Each gets a distinct envelope, never stamps.
    StrokeWorker worker;Spectrogram queued;queued.setDrawingMode(2);Brush brush;brush.instrument=InstrumentSettings::defaults(1);
    StrokeWorker::Point p{40,300,400,700,1,0,float(Spectrogram::rows-1),0,2,brush,42};
    worker.begin(queued);worker.point(p);worker.point(p);worker.end();
    worker.begin(queued);p.x=160;worker.point(p);worker.end();
    int complete=0;bool previewDamage=false;auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);
    while(worker.busy() && std::chrono::steady_clock::now()<deadline) {
        for(auto& result:worker.poll()) {
            if(!result.complete && result.changed && result.damage) previewDamage=true;
            if(result.complete) {++complete;queued=*result.image;check(result.before.has_value(),"Each instrument gesture needs an Undo snapshot");}
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(!worker.busy() && complete==2 && power(synthesize(queued))>0,"Queued instrument gestures must finish and retain sound");
    check(previewDamage,"Instrument previews must invalidate canvas and live audio before release");
    // Drive the input worker so pressure resolution is tested before the
    // timeline sort, path reduction, and recording of a new instrument stroke.
    auto strike=[&](InstrumentKind kind,std::array<float,4> pressure,bool reverse=false,bool enabled=true) {
        Spectrogram blank;blank.setDrawingMode(2);
        auto point=p;
        point.brush.instrument=InstrumentSettings::defaults(int(kind));
        point.brush.pressureOpacity=enabled;
        worker.begin(blank);
        for(int i=0;i<4;++i) {
            point.x=40.f+(reverse?3-i:i)*20.f;
            point.pressure=pressure[i];
            worker.point(point);
        }
        worker.end();
        auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while(std::chrono::steady_clock::now()<limit) {
            for(auto& result:worker.poll()) if(result.complete) return synthesize(*result.image);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        check(false,"Timed out waiting for instrument pressure stroke");
        return std::vector<float>{};
    };
    for(int id=0;id<instrumentCount;++id) {
        auto kind=InstrumentKind(id);
        if(instrumentInfo(id).sustained && kind!=InstrumentKind::Piano && kind!=InstrumentKind::RoomGrand && kind!=InstrumentKind::BridgeGrand && kind!=InstrumentKind::CoupledGrand && kind!=InstrumentKind::UnisonGrand && kind!=InstrumentKind::DryGrand && kind!=InstrumentKind::Grand && kind!=InstrumentKind::C3 && kind!=InstrumentKind::Picked) {
            auto full=strike(kind,{1,1,1,1});
            auto dynamic=strike(kind,{.25f,.55f,1,.35f});
            check(power(dynamic)>0 && power(dynamic)<power(full),"Continuous voices must follow pressure changes");
            check(strike(kind,{0,.25f,.2f,0},false,false)==full,"Disabled pressure must bypass continuous dynamics");
            continue;
        }
        auto mouse=strike(kind,{1,1,1,1});
        check(power(mouse)>0 && strike(kind,{.25f,.55f,1,0})==mouse,"Pen ramp must reach mouse strength");
        check(strike(kind,{.02f,1,.4f,.01f},true)==mouse,"Reverse strokes must keep peak strength");
        check(strike(kind,{.05f,.25f,.2f,0})==strike(kind,{.25f,.25f,.25f,.25f}),"Soft strikes must retain their dynamics");
        check(strike(kind,{.03f,.25f,.2f,0},false,false)==mouse,"Disabled pressure must play at full strength");
    }
    Preferences preferences;preferences.instrumentMode=true;preferences.drawBrush.instrument=InstrumentSettings::defaults(2);preferences.drawBrush.instrument.decay=1.3f;
    auto prefPath=pathOnDisk;prefPath+=".ini";
    check(preferences.save(prefPath,error) && Preferences::load(prefPath)==preferences,"Instrument settings must persist as brush preferences");
    std::filesystem::remove(prefPath);
    std::cout<<"Instrument checks passed: presets, gesture onset, pressure, pan, history, mode preservation, cache, persistence and queued input.\n";
}
