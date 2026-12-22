#pragma once
#include "Spectrogram.h"
#include <span>
#include <string>

namespace drawdaw {
enum class InstrumentKind {Bass,Kick,Pluck,ClosedHat,OpenHat,Snare,Clap,Tom,Lead,Pad,Bell,ElectricPiano,Wind,Brass,NoiseFx,Piano,Organ,Picked,Bowed,Mallet,Cymbal,FM,DryGrand,RoomGrand,BridgeGrand,CoupledGrand,UnisonGrand,Grand,C3,Count};
inline constexpr int instrumentCount=int(InstrumentKind::Count);
struct InstrumentSettings {
    int preset=0; // Stable preference IDs; the original Bass/Kick/Pluck remain 0/1/2.
    float attack=.008f,release=.12f,brightness=.55f;
    float decay=.45f,punch=.65f,click=.15f;
    float noise=.5f,metal=.65f,spread=.012f,character=.35f;
    float vibrato=.15f,detune=.25f,drive=0;
    // Zero perspective and room mix preserve the original dry stroke.
    float micSide=0,micDistance=.76f,micWidth=1;
    float roomMix=0,roomSize=4,roomDamping=.55f,roomWidth=.7f;
    bool operator==(const InstrumentSettings&) const = default;
    static InstrumentSettings defaults(int preset);
};
struct InstrumentPatch {
    std::string family,name;
    InstrumentSettings settings;
    WaveMix wave;
    bool operator==(const InstrumentPatch&) const = default;
};
const std::vector<InstrumentPatch>& factoryInstruments();
struct InstrumentInfo {const char* name;const char* category;const char* description;bool sustained;};
struct InstrumentControl {
    const char* label;float InstrumentSettings::*value;
    float minimum,maximum;const char* format;const char* tooltip;
};
const InstrumentInfo& instrumentInfo(int preset);
inline bool usesStrikePressure(int preset) {
    auto kind=InstrumentKind(preset);
    return !instrumentInfo(preset).sustained || kind==InstrumentKind::C3 || kind==InstrumentKind::Grand || kind==InstrumentKind::BridgeGrand || kind==InstrumentKind::CoupledGrand || kind==InstrumentKind::UnisonGrand || kind==InstrumentKind::RoomGrand || kind==InstrumentKind::DryGrand || kind==InstrumentKind::Piano || kind==InstrumentKind::Picked;
}
std::span<const InstrumentControl> instrumentControls(int preset);
std::span<const InstrumentControl> recordingControls();
void resolveMicrophone(InstrumentSettings&,WaveMix&,double hz);
size_t instrumentPathEnd(std::span<const double> values,InstrumentSettings* settings=nullptr);
void appendRoom(std::vector<double>& values,const InstrumentSettings&);
WaveMix instrumentDefaultWave(int preset,float pan=0);
struct InstrumentPoint {double seconds=0,hz=55;float strength=1;};
std::vector<InstrumentPoint> canonicalInstrumentPath(std::span<const InstrumentPoint>);
struct InstrumentVoice {int offset=0;std::vector<float> samples,side;};
InstrumentVoice renderInstrumentVoice(std::span<const InstrumentPoint>,const InstrumentSettings&,WaveMix,uint32_t seed=0);
std::vector<double> instrumentRecipe(const InstrumentSettings&,WaveMix,uint32_t seed);
void replaceInstrumentSound(Spectrogram&,StrokeSource,const InstrumentSettings&,WaveMix,ImportControl* control=nullptr);
// One gesture is one voice. Points are sorted in timeline order; pointer event
// density never retriggers the envelope. All rendering/analysis is worker-only.
bool paintInstrument(Spectrogram& layer,std::span<const InstrumentPoint> points,
                     const InstrumentSettings& settings,WaveMix wave,uint32_t seed=0);
}
