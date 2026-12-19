#include "SelectionEdit.h"
#include "FloatingSelection.h"
#include "TimeSelection.h"
#include "EditHistory.h"
#include <cstdlib>
#include <iostream>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
bool close(float a,float b) {return std::abs(a-b)<.0001f;}
constexpr int rate=Spectrogram::sampleRate,row=300;
Spectrogram painted() {
    Spectrogram image;image.enableColor();image.phaseSeed=71;
    for(int x=0;x<image.width;++x) {
        size_t i=size_t(row)*image.width+x;image.energy[i]=.25f;
        image.timbre[i]=WaveMix{0,0,1,1,0,0}.scaled(.25f);
    }
    return image;
}
Spectrogram imported() {
    Spectrogram image;
    image.sourcePcm=std::make_shared<const std::vector<float>>(2*rate,.1f);
    image.sourceRightPcm=std::make_shared<const std::vector<float>>(2*rate,.2f);
    image.sourceEnd=2*rate;
    auto ref=std::make_shared<SpectralReference>();ref->width=image.width;ref->energy.resize(image.energy.size());
    for(int x=0;x<image.width;++x) image.energy[size_t(row)*image.width+x]=ref->energy[size_t(row)*image.width+x]=.3f;
    image.reference=std::move(ref);return image;
}
int main() {
    TimeSelection selection;selection.begin(1,.01,false,42);selection.update(.25);selection.release();
    check(selection.exists() && selection.start==.25 && selection.end==1,"Selection must work in either drag direction");
    selection.begin(.25,.01,false,42);selection.update(.5);selection.release();
    check(selection.start==.5 && selection.end==1,"Left edge must resize without changing the right edge");
    selection.begin(1,.01,false,42);selection.update(1.5);selection.release();
    check(selection.end==1.5,"Right edge must resize");
    selection.begin(.75,.01,true,42);selection.update(1.25);selection.release();
    check(std::abs(selection.start-1)<=.5/Spectrogram::columnsPerSecond && selection.end-selection.start==1 && selection.droppedAt==selection.start,"Ctrl drag must preserve duration and issue one drop");
    selection.begin(1.2,.01,true,42);selection.update(-4);selection.release();
    check(selection.start==0 && selection.end==1,"Moving before zero must clamp the whole interval");
    selection.begin(.5,.01,true,42);selection.update(1);selection.cancel();
    check(selection.start==0 && selection.end==1 && !selection.droppedAt,"Cancelled moves must restore selection bounds");
    selection.begin(.25,.01,false,99);selection.update(.5);selection.release();
    check(selection.layer==99 && selection.start==.25 && selection.end==.5,"A new layer must not inherit another layer's edges");

    {
        Spectrogram spike;spike.enableColor();spike.phaseSeed=71;
        spike.energy[size_t(row)*spike.width+40]=.25f;
        spike.timbre[size_t(row)*spike.width+40]=WaveMix{0,0,1,1,0,0}.scaled(.25f);
        auto originalSpike=spike;
        for(int i=0;i<20;++i) {
            moveSelection(spike,0,rate/2,rate);
            moveSelection(spike,rate,rate+rate/2,0);
        }
        check(spike==originalSpike,"Repeated fractional-column moves must not smear, weaken or lose isolated painted cells");
    }
    {
        // A mark at the last selected time cell used to be clipped by the
        // cropped intermediate, especially after several non-grid-aligned moves.
        Spectrogram edge;edge.enableColor();
        edge.energy[size_t(row)*edge.width+95]=.6f;
        edge.timbre[size_t(row)*edge.width+95]=WaveMix{.2f,.1f,.2f,.15f,.35f,.1f};
        edge.phaseSeeds.reset(edge.width,edge.rowCount(),0);
        edge.phaseSeeds[size_t(row)*edge.width+95]=123;
        edge.phaseRows.reset(edge.width,edge.rowCount(),0);
        edge.phaseRows[size_t(row)*edge.width+95]=77;
        auto wave=edge.colorAt(95,row);
        moveSelection(edge,0,rate/2,rate);
        check(close(edge.at(287,row),.6f) && edge.colorAt(287,row)==wave && edge.seedAt(287,row)==123 && edge.phaseRowAt(287,row)==77,
              "Moving a boundary cell must preserve its complete waveform, amplitude and phase metadata");
        double sum=0;for(float value:edge.energy) sum+=value;
        check(std::abs(sum-.6)<.00001,"A move must transfer all selected cell energy without duplication or loss");
    }
    {
        auto isolated=imported();
        auto reference=std::make_shared<SpectralReference>(*isolated.reference);
        for(int x=0;x<isolated.width;++x) if(x<48 || x>=144) isolated.energy[size_t(row)*isolated.width+x]=reference->energy[size_t(row)*isolated.width+x]=0;
        isolated.reference=reference;
        auto left=std::make_shared<std::vector<float>>(2*rate,0.0f),right=std::make_shared<std::vector<float>>(2*rate,0.0f);
        for(int i=rate/4;i<3*rate/4;++i) {(*left)[i]=float(i%101)/1010;(*right)[i]=-float(i%79)/790;}
        isolated.sourcePcm=left;isolated.sourceRightPcm=right;
        auto beforeLeft=*left,beforeRight=*right;
        for(int i=0;i<6;++i) {
            moveSelection(isolated,rate/4,3*rate/4,7*rate/8);
            moveSelection(isolated,7*rate/8,11*rate/8,rate/4);
        }
        check(*isolated.sourcePcm==beforeLeft && *isolated.sourceRightPcm==beforeRight,
              "Repeated selection moves must preserve imported stereo samples bit for bit");
    }
    selection.floating=true;auto floatingStart=selection.start,floatingEnd=selection.end;
    selection.begin(1.5,.01,false,99);selection.update(2);selection.release();
    check(selection.start==floatingStart && selection.end==floatingEnd,"Floating selections must not be replaced or edge-resized by plain clicks");
    selection.clear();check(!selection.floating && !selection.exists(),"Clearing selection must also clear floating state");
    auto original=painted();auto clip=copySelection(original,0,rate/2);
    check(clip.samples==rate/2 && clip.layer.lengthSamples==rate/2 && original==painted(),"Copy must retain exact selected duration without editing source");
    {
        auto document=original;document.layers.push_back(painted());auto before=document;
        FloatingSelection floating;floating.beginMove(document,0,0,rate/2);floating.at=rate/4;
        auto expected=before;deleteSelection(expected,0,rate/2);
        EditHistory history;history.begin(document);document=floating.withoutFloating();
        check(document==expected && document.layers==before.layers,"Deleting a floating move must remove only its original source, preserving overlapping destinations and other layers");
        auto deleted=document;
        check(history.commit(document) && history.undo(document) && document==before && history.redo(document) && document==deleted,"Floating deletion must undo and redo as one edit");
        floating.beginPaste(deleted,0,std::make_shared<const SelectionClip>(clip),rate);
        check(floating.withoutFloating()==deleted,"Deleting a floating paste must keep the committed source hole unchanged");
    }
    auto image=original;pasteSelection(image,clip,rate);
    check(close(image.at(240,row),.5f) && close(image.at(100,row),.25f),"Paste must add to existing content and leave other times unchanged");
    check(image.colorAt(240,row).pan()==-1 && image.colorAt(240,row).weights().sine==1 && image.seedAt(240,row)==71,"Paste must preserve waveform, stereo and phase metadata");
    auto square=painted();for(int x=0;x<square.width;++x) square.timbre[size_t(row)*square.width+x]=WaveMix{0,1,0,0,1,0}.scaled(.25f);
    pasteSelection(image,copySelection(square,0,rate/2),rate);
    check(close(image.at(240,row),.75f) && close(image.colorAt(240,row).weights().square,1.0f/3) && close(image.colorAt(240,row).pan(),-1.0f/3),"Overlaps must mix waveform and pan densities rather than replace them");
    auto moved=original;moveSelection(moved,0,rate,rate/2);
    check(moved.at(40,row)==0 && close(moved.at(140,row),.25f) && close(moved.at(240,row),.5f),"Overlapping moves must remove the source before mixing at destination");
    auto removed=original;deleteSelection(removed,rate/2,rate);
    check(removed.at(140,row)==0 && close(removed.at(40,row),.25f) && close(removed.at(240,row),.25f) && removed.lengthSamples==2*rate,"Delete must leave a gap without shifting later content");
    auto kept=original;keepSelection(kept,rate/2,rate);
    check(kept.lengthSamples==rate/2 && close(kept.at(20,row),.25f),"Keep must crop and shift the interval to zero");
    auto layered=original;layered.layers.push_back(painted());auto other=layered.layers[0];
    deleteSelection(layered,0,rate);check(layered.layers[0]==other,"Selection edits must affect only their target layer");
    keepSelection(layered,0,rate/2);check(layered.layers[0]==other,"Keeping root selection must preserve other layers");
    auto later=original;pasteSelection(later,clip,3*rate);
    check(later.lengthSamples==3*rate+rate/2 && close(later.sample(3.2f*Spectrogram::columnsPerSecond,row),.25f),"Paste beyond current duration must extend the layer");

    auto audio=imported();auto audioClip=copySelection(audio,rate/4,3*rate/4);auto mixed=audio;
    pasteSelection(mixed,audioClip,rate);
    check(close((*mixed.sourcePcm)[rate+100],.2f) && close((*mixed.sourceRightPcm)[rate+100],.4f),"Imported stereo PCM must be mixed without losing either channel");
    check(close(mixed.reference->sample(1.2f*Spectrogram::columnsPerSecond,row),.6f),"Imported baseline must follow the mixed PCM");
    deleteSelection(audio,rate/4,3*rate/4);
    check((*audio.sourcePcm)[rate/2]==0 && (*audio.sourceRightPcm)[rate/2]==0 && close((*audio.sourcePcm)[rate],.1f),"Imported deletion must remove exact PCM samples and preserve the rest");
    auto audioMoved=imported();moveSelection(audioMoved,rate/2,rate,3*rate/4);
    check((*audioMoved.sourcePcm)[rate/2+100]==0 && close((*audioMoved.sourcePcm)[rate-100],.1f) && close((*audioMoved.sourcePcm)[rate+100],.2f),"Overlapping imported moves must mix after removing their original range");
    auto audioKept=imported();keepSelection(audioKept,rate/4,3*rate/4);
    check(audioKept.lengthSamples==rate/2 && audioKept.sourceOffset==rate/4 && audioKept.sourceEnd==3*rate/4,"Keep must preserve imported retained source boundaries");
    auto erased=imported();erased.energy.reset(erased.width,erased.rowCount(),0);
    auto erasedClip=copySelection(erased,0,rate/2);pasteSelection(erased,erasedClip,rate);
    check(std::all_of(erased.sourcePcm->begin(),erased.sourcePcm->end(),[](float value) {return value==0;}),
          "Pasting previously erased imported material must not resurrect its original PCM");
    Spectrogram spectrum;spectrum.spectralMode=true;spectrum.energy.reset(spectrum.width,spectrum.rowCount(),0);
    pasteSelection(spectrum,copySelection(original,0,rate/8),0);
    check(spectrum.spectralMode && spectrum.sourcePcm && spectrum.sourceRightPcm &&
          std::any_of(spectrum.sourcePcm->begin(),spectrum.sourcePcm->end(),[](float value) {return std::abs(value)>.001f;}) &&
          std::all_of(spectrum.sourceRightPcm->begin(),spectrum.sourceRightPcm->end(),[](float value) {return std::abs(value)<.00001f;}),
          "Cross-mode paste must preserve audible sound and stereo channel isolation");
    EditHistory importedHistory;auto retained=imported();auto beforeRetained=retained;importedHistory.begin(retained);
    pasteSelection(retained,audioClip,rate);auto afterRetained=retained;
    check(importedHistory.commit(retained) && importedHistory.undo(retained) && retained==beforeRetained &&
          importedHistory.redo(retained) && retained==afterRetained,"Imported PCM, references and stereo data must undo and redo exactly");

    for(int action=0;action<4;++action) {
        EditHistory history;auto document=original;history.begin(document);
        if(action==0) deleteSelection(document,0,rate);
        if(action==1) keepSelection(document,rate/2,rate);
        if(action==2) pasteSelection(document,clip,rate);
        if(action==3) moveSelection(document,0,rate/2,rate);
        auto changed=document;
        check(history.commit(document) && history.undo(document) && document==original && history.redo(document) && document==changed,"Every destructive selection action must undo and redo as one transaction");
    }
    ImportControl cancelled;cancelled.cancelRequested=true;
    bool stopped=false;try {copySelection(original,0,rate,&cancelled);} catch(const ImportCancelled&) {stopped=true;}
    check(stopped,"Background selection work must honor cancellation");
}
