#pragma once
#include "Spectrogram.h"
#include <span>

namespace drawdaw {
enum class InstrumentKind {Bass,Kick,Pluck,ClosedHat,OpenHat,Snare,Clap,Tom,Lead,Pad,Bell,ElectricPiano,Wind,Brass,NoiseFx,Count};
inline constexpr int instrumentCount=int(InstrumentKind::Count);
struct InstrumentSettings {
    int preset=0; // Stable preference IDs; the original Bass/Kick/Pluck remain 0/1/2.
    float attack=.008f,release=.12f,brightness=.55f;
    float decay=.45f,punch=.65f,click=.15f;
    float noise=.5f,metal=.65f,spread=.012f,character=.35f;
    float vibrato=.15f,detune=.25f,drive=0;
    bool operator==(const InstrumentSettings&) const = default;
    static InstrumentSettings defaults(int preset);
};
struct InstrumentInfo {const char* name;const char* category;const char* description;bool sustained;};
struct InstrumentControl {
    const char* label;float InstrumentSettings::*value;
    float minimum,maximum;const char* format;const char* tooltip;
};
const InstrumentInfo& instrumentInfo(int preset);
std::span<const InstrumentControl> instrumentControls(int preset);
WaveMix instrumentDefaultWave(int preset,float pan=0);
struct InstrumentPoint {double seconds=0,hz=55;float strength=1;};
std::vector<InstrumentPoint> canonicalInstrumentPath(std::span<const InstrumentPoint>);
struct InstrumentVoice {int offset=0;std::vector<float> samples;};
InstrumentVoice renderInstrumentVoice(std::span<const InstrumentPoint>,const InstrumentSettings&,WaveMix,uint32_t seed=0);
// One gesture is one voice. Points are sorted in timeline order; pointer event
// density never retriggers the envelope. All rendering/analysis is worker-only.
bool paintInstrument(Spectrogram& layer,std::span<const InstrumentPoint> points,
                     const InstrumentSettings& settings,WaveMix wave,uint32_t seed=0);
}
