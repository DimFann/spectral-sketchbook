#pragma once
#include <memory>
#include <vector>
#include <cstdint>

namespace drawdaw {
struct Spectrogram;
struct ImportControl;
enum class StrokeOp : uint8_t { Empty, Configure, Stamp, Instrument, Mode, Tail, Head, DeleteTime, PasteTime, MoveTime, RegionKeep, RegionRemove, RegionPaste, Unsupported, Stamps, Rebase };
struct SelectionRegion;
std::vector<double> strokeRegionValues(const SelectionRegion&);
struct StrokeState {
    int width=384,length=96000,mode=0;
    uint32_t phase=0;
    bool operator==(const StrokeState&) const=default;
};
struct StrokeOperation {
    ~StrokeOperation();
    StrokeOp kind=StrokeOp::Empty;
    StrokeState state;
    std::vector<std::shared_ptr<const StrokeOperation>> inputs;
    std::vector<double> values;
};
using StrokeSource=std::shared_ptr<const StrokeOperation>;
StrokeState strokeState(const Spectrogram&);
StrokeSource strokeSource(const Spectrogram&);
// Runtime grids/PCM are compiled caches. Only this immutable graph is saved.
void attachStrokeOperation(Spectrogram&,StrokeOp,std::vector<double>,std::vector<StrokeSource>);
extern thread_local unsigned strokeRecordingDepth;
class StrokeRecording {
    Spectrogram& target;
    StrokeOp kind;
    std::vector<double> values;
    std::vector<StrokeSource> inputs;
    bool active;
    int exceptions;
public:
    StrokeRecording(Spectrogram&,StrokeOp,std::vector<double> values={},std::vector<StrokeSource> extra={},bool includeTarget=true);
    ~StrokeRecording() noexcept;
};
struct StrokeReplayScope {StrokeReplayScope(){++strokeRecordingDepth;} ~StrokeReplayScope(){--strokeRecordingDepth;}};
Spectrogram replayStrokeOperation(const StrokeOperation&,const std::vector<Spectrogram>&,ImportControl*);
void compactStroke(Spectrogram&,const Spectrogram& before);
}
