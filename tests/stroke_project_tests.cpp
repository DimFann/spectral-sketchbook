#include "StrokeScore.h"
#include "ProjectIO.h"
#include "Instrument.h"
#include "LassoEdit.h"
#include "StrokeWorker.h"
#include <fstream>
#include <iostream>
#include <chrono>
#include <cstdlib>
using namespace drawdaw;
void check(bool ok,const std::string& text) {if(!ok) {std::cerr<<text<<'\n';std::exit(1);}}
int main() {
    auto folder=std::filesystem::temp_directory_path()/("stroke-project-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(folder);auto path=folder/std::filesystem::path(u8"strokes \u00e9.ssk");
    uintmax_t largest=0;
    auto roundtrip=[&](const Spectrogram& s,const char* label) {
        std::string error;check(saveProject(path,s,error),std::string(label)+": "+error);
        auto opened=loadProject(path);check(opened.image.has_value(),std::string(label)+": "+opened.error);
        check(*opened.image==s,std::string(label)+": reconstructed canvas differs");
        for(int channel:{-1,1}) check(synthesize(*opened.image,nullptr,channel)==synthesize(s,nullptr,channel),std::string(label)+": stereo sound differs");
        largest=std::max(largest,std::filesystem::file_size(path));return *opened.image;
    };
    {
        auto notes=parseScore("0 .22 C4 .7\n0,.25,Eb4,.5\n.1 .28 440 .62\n");
        check(notes.size()==3 && std::abs(notes[1].hz-311.12698)<.001,"Score pitch parsing");
        for(auto bad:{"","1 0 C4 1","0 1 X2 1","0 1 200 2","0 2 0 .5","0 1 C4 .5 junk"}) {
            bool failed=false;
            try {parseScore(bad);} catch(const std::exception&) {failed=true;}
            check(failed,"Rejected invalid stroke list");
        }
        auto settings=InstrumentSettings::defaults(int(InstrumentKind::Grand));
        auto wave=instrumentDefaultWave(settings.preset);
        Spectrogram layer;layer.setDrawingMode(2);
        paintScore(layer,notes,settings,wave,false);
        auto loaded=roundtrip(layer,"single-preset score");
        auto text=layerScore(loaded);
        paintScore(loaded,parseScore(text),settings,wave,true);
        check(synthesize(layer,nullptr,-1)==synthesize(loaded,nullptr,-1),"Read and replace score");
        ImportControl stop;stop.cancelRequested=true;
        try {paintScore(layer,notes,settings,wave,true,&stop);} catch(const ImportCancelled&) {}
        check(layerScore(layer)==text,"Cancellation must preserve original gestures");
    }
    {
        auto s=InstrumentSettings::defaults(int(InstrumentKind::Bell));
        auto wave=instrumentDefaultWave(s.preset);
        auto notes=parseScore("0 .16 220 .55");
        Spectrogram layer;layer.setDrawingMode(2);
        paintScore(layer,notes,s,wave,false);
        auto dry=synthesize(layer,nullptr,-1);
        auto text=layerScore(layer);
        s.roomMix=.45f;s.roomSize=3.7f;s.roomWidth=.85f;s.roomDamping=.76f;
        replaceInstrumentSound(layer,layer.strokes,s,wave);
        auto wet=roundtrip(layer,"room on original strike");
        check(layerScore(wet)==text && wet.strokes->values.size()==32,"Room must keep the score readable");
        check(synthesize(wet,nullptr,-1)!=dry && synthesize(wet,nullptr,-1)!=synthesize(wet,nullptr,1),"Stereo reflections missing");
        auto broken=wet.strokes->values;broken[28]=0;
        bool rejected=false;
        try {instrumentPathEnd(broken);} catch(const std::exception&) {rejected=true;}
        check(rejected,"Invalid room size must be rejected");
        s.roomMix=0;
        replaceInstrumentSound(wet,wet.strokes,s,wave);
        check(wet.strokes->values.size()==27 && synthesize(wet,nullptr,-1)==dry,"Disabling room must restore dry recipe");
        s.micSide=1;s.roomMix=.5f;
        paintScore(layer,notes,s,instrumentDefaultWave(s.preset,1),true);
        auto silent=synthesize(layer,nullptr,-1);
        check(std::all_of(silent.begin(),silent.end(),[](float v){return v==0;}),"Microphone must respect hard barrel pan");
        roundtrip(layer,"positioned room");
    }
    Spectrogram blank;roundtrip(blank,"blank");check(std::filesystem::file_size(path)<100,"Blank projects should be tiny");
    Spectrogram paint;paint.lengthSamples=24000;
    auto before=paint;
    for(int i=0;i<100;++i) paint.stampProject(.01f+i*.004f,float(paint.rowForHz(220))+i*.01f,.012f,1,.65f,.6f,false,{.3f,.2f,.5f,.2f,.8f,0},1234);
    compactStroke(paint,before);roundtrip(paint,"brush stroke");
    auto brushBytes=std::filesystem::file_size(path);check(brushBytes<4000,"A simple stroke exceeded its few-KB budget");
    for(int mode:{2,1,0}) {
        auto left=synthesize(paint,nullptr,-1),right=synthesize(paint,nullptr,1);
        paint.setDrawingMode(mode);check(synthesize(paint,nullptr,-1)==left && synthesize(paint,nullptr,1)==right,"Switching mode changed existing sound");
        roundtrip(paint,"mode switch");
    }
    for(int preset=0;preset<instrumentCount;++preset) {
        Spectrogram s;s.lengthSamples=24000;s.setDrawingMode(2);
        auto settings=InstrumentSettings::defaults(preset);settings.decay=.12f;settings.release=.03f;
        std::vector<InstrumentPoint> gesture{{.02,220,.7f},{.08,330,.8f},{.12,260,.6f}};
        check(paintInstrument(s,gesture,settings,instrumentDefaultWave(preset,.4f),444),"Instrument did not render");
        roundtrip(s,"instrument");check(std::filesystem::file_size(path)<1024,"Instrument recipe contains excessive data");
        if(preset==0) {
            s.stampProject(.06f,float(s.rowForHz(330)),.01f,8,0,1,true,{},0);roundtrip(s,"spectral instrument erase");
            auto tail=s;tail.truncateAfter(6000);roundtrip(tail,"trim instrument tail");
            tail.truncateBefore(517);roundtrip(tail,"trim instrument head");
        }
    }
    {
        Spectrogram chord;chord.setDrawingMode(2);
        auto grand=InstrumentSettings::defaults(int(InstrumentKind::Grand));
        grand.vibrato=.45f;
        auto wave=instrumentDefaultWave(grand.preset);
        for(double hz:{110.,164.81,220.}) {
            InstrumentPoint line[]={{.03,hz,.82f},{.31,hz,.82f}};
            check(paintInstrument(chord,line,grand,wave,7182),"Grand chord stroke");
        }
        auto loaded=roundtrip(chord,"grand pedal chord");
        auto left=synthesize(loaded,nullptr,-1);
        check(left!=synthesize(loaded,nullptr,1),"Grand needs stereo body reflections");
        auto target=loaded.strokes->inputs.front();
        auto old=target->values;
        loaded.stampProject(.1f,float(loaded.rowForHz(220)),.01f,6,0,.5f,true,{},0);
        auto erased=roundtrip(loaded,"grand spectral erase");
        auto original=synthesize(erased,nullptr,-1);
        grand.character=.1f;grand.metal=.92f;
        replaceInstrumentSound(loaded,target,grand,wave);
        check(original!=synthesize(loaded,nullptr,-1),"Changing a past strike must change the sound");
        auto edited=loaded.strokes->inputs.front()->inputs.front();
        check(target->values==old && std::equal(old.begin()+20,old.end(),edited->values.begin()+20),"Editing must keep seed, path and previous version");
        roundtrip(loaded,"edited grand chord");
        check(std::filesystem::file_size(path)<2048,"Grand recipes should stay compact");
    }
    {
        std::vector<InstrumentPoint> dense;
        for(int i=0;i<2000;++i) dense.push_back({i*.0005,220*std::exp2(i*.0001),.7f});
        auto compact=canonicalInstrumentPath(dense);check(compact.size()==2,"A smooth instrument gesture retained redundant input points");
        auto again=canonicalInstrumentPath(compact);check(again.size()==compact.size(),"Instrument canonicalization must be stable");
        Spectrogram s;s.setDrawingMode(2);paintInstrument(s,dense,InstrumentSettings{},WaveMix{},42);
        roundtrip(s,"dense instrument gesture");check(std::filesystem::file_size(path)<512,"Pointer event density inflated instrument storage");
        auto empty=s;check(!paintInstrument(empty,{},InstrumentSettings{},WaveMix{},0),"Empty gesture should be a no-op");roundtrip(empty,"empty instrument gesture");
    }
    auto edited=paint;deleteSelection(edited,1000,2000);roundtrip(edited,"time delete");
    auto clip=copySelection(paint,333,7000);pasteSelection(edited,clip,10000);roundtrip(edited,"time paste");
    auto move=prepareSelectionMove(edited,111,6000);moveSelection(edited,move,15000);roundtrip(edited,"time move");
    keepSelection(edited,700,22000);roundtrip(edited,"keep selection");
    auto region=std::make_shared<SelectionRegion>();double row=paint.rowForHz(220);
    region->points={{.03,row-5},{.22,row-5},{.22,row+5},{.03,row+5}};region->bounds();
    auto captured=prepareRegionMove(paint,region);roundtrip(captured.selected,"lasso selected");roundtrip(captured.remaining,"lasso remaining");
    edited=paint;deleteRegionSelection(edited,region);roundtrip(edited,"lasso delete");
    moveRegionSelection(edited,captured,12000,2);roundtrip(edited,"lasso move");
    auto regionClip=copyRegionSelection(paint,region);pasteRegionSelection(edited,regionClip,18000,-2);roundtrip(edited,"lasso paste");
    edited.layers.push_back(paint);edited.layers[0].layerName="Other layer";edited.layers[0].layerGain=.4f;edited.layers[0].visible=false;
    roundtrip(edited,"layers");
    auto shared=paint;shared.layers.push_back(paint);auto restoredShared=roundtrip(shared,"shared geometry layers");
    check(restoredShared.layerIdentity!=restoredShared.layers[0].layerIdentity,"Loaded layers must retain independent editing identities");
    auto feathered=paint;feathered.stampProject(.2f,float(paint.rowForHz(220)),.04f,4,1.9f,.8f,false,{},0);roundtrip(feathered,"soft brush");
    auto cleared=edited;cleared.clear();cleared.layers.clear();roundtrip(cleared,"clear drops geometry");check(std::filesystem::file_size(path)<100,"Clear kept old strokes");
    // Exercise actual worker interpolation and its stroke grouping.
    StrokeWorker worker;Spectrogram workerImage;workerImage.lengthSamples=24000;worker.begin(workerImage);
    Brush brush;brush.radius=2;
    for(int i=0;i<60;++i) worker.point({float(i*2+20),100,400,300,.7f,200,400,0,.5f,brush,991});
    worker.end();
    while(worker.busy()) {for(auto& result:worker.poll()) if(result.complete) workerImage=*result.image;std::this_thread::yield();}
    roundtrip(workerImage,"worker path");check(workerImage.strokes->kind==StrokeOp::Stamps,"Worker did not group brush geometry");
    auto workerBytes=std::filesystem::file_size(path);check(workerBytes<4096,"Worker stroke exceeded a few KB");
    Spectrogram beat;beat.lengthSamples=Spectrogram::sampleRate*3;beat.setDrawingMode(2);
    for(int i=0;i<8;++i) {
        int preset=i%2?int(InstrumentKind::ClosedHat):int(InstrumentKind::Kick);
        std::vector<InstrumentPoint> hit{{.1+i*.3,i%2?440.0:55.0,.75f}};
        paintInstrument(beat,hit,InstrumentSettings::defaults(preset),instrumentDefaultWave(preset),uint32_t(i+1));
    }
    roundtrip(beat,"three second drum pattern");auto beatBytes=std::filesystem::file_size(path);
    check(beatBytes<4096,"A short eight-hit drum pattern exceeded a few KB");
    std::string error;Spectrogram unsupported;unsupported.energy[123]=.5f;
    check(!saveProject(path,unsupported,error) && loadProject(path).image.has_value(),"Untracked audio must fail without replacing a saved project");
    auto bytes=[&] {std::ifstream in(path,std::ios::binary);return std::string((std::istreambuf_iterator<char>(in)),{}); }();
    auto corrupt=folder/"bad.ssk";
    for(size_t length:{size_t(0),size_t(8),bytes.size()-1}) {std::ofstream out(corrupt,std::ios::binary);out.write(bytes.data(),std::streamsize(length));out.close();check(!loadProject(corrupt).image,"Truncated stroke project accepted");}
    {std::ofstream out(corrupt,std::ios::binary);out<<"SSKPROJ\0legacy";}check(!loadProject(corrupt).image,"Legacy grid project accepted");
    {std::ofstream out(corrupt,std::ios::binary);out<<bytes<<'x';}check(!loadProject(corrupt).image,"Trailing bytes accepted");
    ImportControl cancelled;cancelled.cancelRequested=true;check(loadProject(path,&cancelled).cancelled,"Open must support cancellation");
    std::filesystem::remove_all(folder);
    std::cout<<"Stroke projects: exact stereo/canvas reconstruction, all instruments, modes, worker input, edits, layers, validation. Brush="<<brushBytes<<" bytes; worker="<<workerBytes<<" bytes; three-second beat="<<beatBytes<<" bytes; largest fixture="<<largest<<" bytes.\n";
}
