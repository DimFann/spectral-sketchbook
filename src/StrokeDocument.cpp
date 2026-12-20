#include "StrokeDocument.h"
#include "Spectrogram.h"
#include "Instrument.h"
#include "SelectionEdit.h"
#include "LassoEdit.h"
#include <exception>
#include <stdexcept>

namespace drawdaw {
thread_local unsigned strokeRecordingDepth=0;
StrokeOperation::~StrokeOperation() {
    // Long edit chains must not recursively exhaust the thread's stack.
    auto pending=std::move(inputs);
    while(!pending.empty()) {
        auto node=std::move(pending.back());pending.pop_back();
        if(node && node.use_count()==1) {
            auto owned=std::const_pointer_cast<StrokeOperation>(node);
            for(auto& input:owned->inputs) pending.push_back(std::move(input));
            owned->inputs.clear();
        }
    }
}
StrokeState strokeState(const Spectrogram& s) {return {s.width,s.lengthSamples,s.drawingMode(),s.phaseSeed};}
StrokeSource strokeSource(const Spectrogram& s) {
    auto state=strokeState(s);
    if(s.strokes && s.strokes->state==state) return s.strokes;
    auto node=std::make_shared<StrokeOperation>();node->state=state;
    if(s.strokes) {node->kind=StrokeOp::Configure;node->inputs={s.strokes};}
    else if(s.sourcePcm || s.reference || std::any_of(s.energy.begin(),s.energy.end(),[](float x){return x!=0;})) node->kind=StrokeOp::Unsupported;
    return node;
}
void attachStrokeOperation(Spectrogram& s,StrokeOp op,std::vector<double> values,std::vector<StrokeSource> inputs) {
    auto node=std::make_shared<StrokeOperation>();node->kind=op;node->state=strokeState(s);
    node->values=std::move(values);node->inputs=std::move(inputs);s.strokes=std::move(node);
}
StrokeRecording::StrokeRecording(Spectrogram& s,StrokeOp op,std::vector<double> args,std::vector<StrokeSource> extra,bool includeTarget)
    :target(s),kind(op),values(std::move(args)),active(strokeRecordingDepth==0),exceptions(std::uncaught_exceptions()) {
    if(active) {if(includeTarget) inputs.push_back(strokeSource(s));inputs.insert(inputs.end(),extra.begin(),extra.end());}
    ++strokeRecordingDepth;
}
StrokeRecording::~StrokeRecording() noexcept {
    --strokeRecordingDepth;
    if(!active || exceptions!=std::uncaught_exceptions()) return;
    try {attachStrokeOperation(target,kind,std::move(values),std::move(inputs));}
    catch(...) {target.strokes.reset();} // A subsequent save refuses untracked nonempty data.
}
std::vector<double> strokeRegionValues(const SelectionRegion& region) {
    std::vector<double> args{double(region.spectral)};
    for(auto p:region.points) {args.push_back(p.time);args.push_back(p.row);}
    return args;
}
namespace {
std::shared_ptr<SelectionRegion> regionFrom(const std::vector<double>& args,size_t offset=0) {
    if(args.size()<offset+7 || (args.size()-offset-1)%2) throw std::runtime_error("Invalid stroke selection polygon.");
    auto region=std::make_shared<SelectionRegion>();region->spectral=args[offset]!=0;
    for(size_t i=offset+1;i<args.size();i+=2) region->points.push_back({args[i],args[i+1]});
    region->bounds();if(!region->valid()) throw std::runtime_error("Invalid stroke selection bounds.");return region;
}
WaveMix wave(const std::vector<double>& a,size_t i) {return {float(a[i]),float(a[i+1]),float(a[i+2]),float(a[i+3]),float(a[i+4]),float(a[i+5])};}
}
Spectrogram replayStrokeOperation(const StrokeOperation& node,const std::vector<Spectrogram>& inputs,ImportControl* control) {
    StrokeReplayScope scope;
    auto s=inputs.empty()?Spectrogram{}:inputs[0];s.layers.clear();
    const auto& a=node.values;
    auto count=[&](size_t n) {if(a.size()!=n) throw std::runtime_error("Invalid stroke operation parameters.");};
    auto stamp=[&](size_t i) {s.stampProject(float(a[i]),float(a[i+1]),float(a[i+2]),float(a[i+3]),float(a[i+4]),float(a[i+5]),a[i+6]!=0,wave(a,i+7),uint32_t(a[i+13]));};
    switch(node.kind) {
    case StrokeOp::Empty:count(0);break;
    case StrokeOp::Configure:count(0);break;
    case StrokeOp::Stamp:count(14);stamp(0);break;
    case StrokeOp::Stamps:
        if(a.empty() || a.size()%14) throw std::runtime_error("Invalid stroke brush path.");
        for(size_t i=0;i<a.size();i+=14) {if(control) control->checkpoint();stamp(i);}break;
    case StrokeOp::Instrument: {
        if(a.size()<24 || (a.size()-21)%3) throw std::runtime_error("Invalid instrument gesture.");
        InstrumentSettings p;p.preset=int(a[0]);p.attack=float(a[1]);p.release=float(a[2]);p.brightness=float(a[3]);p.decay=float(a[4]);p.punch=float(a[5]);p.click=float(a[6]);p.noise=float(a[7]);p.metal=float(a[8]);p.spread=float(a[9]);p.character=float(a[10]);p.vibrato=float(a[11]);p.detune=float(a[12]);p.drive=float(a[13]);
        std::vector<InstrumentPoint> path;for(size_t i=21;i<a.size();i+=3) path.push_back({a[i],a[i+1],float(a[i+2])});
        paintInstrument(s,path,p,wave(a,14),uint32_t(a[20]));break;
    }
    case StrokeOp::Mode:count(1);s.setDrawingMode(int(a[0]),control);break;
    case StrokeOp::Tail:count(1);s.truncateAfter(int(a[0]));break;
    case StrokeOp::Head:count(1);s.truncateBefore(int(a[0]));break;
    case StrokeOp::DeleteTime:count(2);deleteSelection(s,int(a[0]),int(a[1]),control);break;
    case StrokeOp::PasteTime:count(2);pasteSelection(s,{inputs.at(1),int(a[1])},int(a[0]),control);break;
    case StrokeOp::MoveTime:count(3);moveSelection(s,{inputs.at(0),int(a[0]),int(a[1])},int(a[2]),control);break;
    case StrokeOp::RegionKeep:case StrokeOp::RegionRemove: {
        auto move=prepareRegionMove(s,regionFrom(a),control);s=node.kind==StrokeOp::RegionKeep?std::move(move.selected):std::move(move.remaining);break;
    }
    case StrokeOp::RegionPaste: {
        auto region=regionFrom(a,2);SelectionClip clip{inputs.at(1),region->lastSample()-region->firstSample(),region};
        pasteRegionSelection(s,clip,int(a[0]),int(a[1]),control);break;
    }
    case StrokeOp::Rebase:count(0);s=prepareSelectionMove(s,0,s.lengthSamples,control).source;break;
    default:throw std::runtime_error("This document contains audio without reconstructable strokes. Audio import is not supported by the stroke format.");
    }
    // Explicit clip bounds and phase are document attributes, independent of caches.
    s.setDrawingMode(node.state.mode,control);s.resizeWidth(node.state.width);s.lengthSamples=node.state.length;s.phaseSeed=node.state.phase;
    return s;
}
void compactStroke(Spectrogram& s,const Spectrogram& before) {
    if(strokeRecordingDepth) return;
    auto stop=before.strokes;auto current=s.strokes;
    std::vector<StrokeSource> stamps;
    while(current && current!=stop && current->kind==StrokeOp::Stamp && current->inputs.size()==1) {stamps.push_back(current);current=current->inputs[0];}
    if(stamps.size()<2) return;
    std::vector<double> values;values.reserve(stamps.size()*14);
    for(auto it=stamps.rbegin();it!=stamps.rend();++it) values.insert(values.end(),(*it)->values.begin(),(*it)->values.end());
    attachStrokeOperation(s,StrokeOp::Stamps,std::move(values),{current});
}
}
