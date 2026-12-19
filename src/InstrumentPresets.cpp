#include "Instrument.h"
#include <array>
namespace drawdaw {
namespace {
constexpr std::array<InstrumentInfo,instrumentCount> catalog={{{"Bass","Synths","A sustained low voice. Draw across time to hold a note; draw up/down to slide its pitch.",true},
    {"Kick","Drums","One bass-drum hit per gesture. Height sets the final body pitch; Punch sets the initial downward pitch sweep.",false},
    {"Pluck","Synths","A short, bright picked sound. One gesture starts one note; Decay controls its tail.",false},
    {"Closed Hat","Drums","A short metallic tick. Height transposes both its metallic tones and its noise band; higher strokes sound higher and sharper.",false},
    {"Open Hat","Drums","A longer, sizzling hat. Decay controls the tail; each gesture is an independent hit, without automatic closed-hat choking.",false},
    {"Snare","Drums","A pitched drum body plus a noisy rattle. Height moves both together; Noise balances thump and snare-wire hiss.",false},
    {"Clap","Drums","Several quick noise bursts make one handclap. Height transposes its noisy body; Spread changes burst spacing, and Decay controls the tail.",false},
    {"Tom","Drums","A round pitched drum with a small downward pitch sweep. Draw lower for floor toms or higher for smaller toms.",false},
    {"Lead","Synths","A sustained synth melody voice. Detune adds beating between two oscillators; Vibrato adds regular pitch movement.",true},
    {"Pad","Synths","A slowly swelling synth texture. Draw across time to hold it, with a soft Attack and a long Release.",true},
    {"Bell","Keys & bells","A struck tone with ringing upper partials. Overtones moves from tuned harmonics toward metallic, unevenly spaced partials.",false},
    {"Electric Piano","Keys & bells","A soft struck keyboard tone. Bell amount blends a rounded body with a brighter tine-like attack.",false},
    {"Wind","Wind & brass","A synthesized wind family. Low Reed and Breath suggest flute; middle Reed suggests clarinet; higher Reed and Breath suggest a reedier sax-like tone.",true},
    {"Brass","Wind & brass","A synthesized brass family. Low Bite and softer attacks suggest horn; middle settings suggest trombone; brighter Bite and faster attacks suggest trumpet.",true},
    {"Noise / FX","Textures","A sustained filtered noise or pitched/noise blend for wind, hiss and synth effects. Height shifts the noise color; Brightness opens its top end.",true}}};
constexpr InstrumentControl brightness{"Brightness",&InstrumentSettings::brightness,0,1,"%.2f","Controls how much high-frequency sound is allowed through. Lower is darker and softer; higher is brighter and sharper. The barrel still chooses the tonal waveform."};
constexpr InstrumentControl attack{"Attack",&InstrumentSettings::attack,.001f,2,"%.3f s","Time for the sound to rise from silence to full strength after the note starts. Short gives an immediate onset; long gives a gradual swell. Measured along the drawn timeline, not how slowly you move the pen."};
constexpr InstrumentControl release{"Release",&InstrumentSettings::release,.01f,4,"%.2f s","Time for a held note to fade after the stroke's rightmost endpoint. Larger values leave a longer tail and can extend the sample."};
constexpr InstrumentControl decay{"Decay",&InstrumentSettings::decay,.02f,4,"%.2f s","Approximate time for a triggered hit or note to fade almost to silence. Short is tight and dry; long rings out. One gesture triggers once, regardless of how many pointer events it contains."};
constexpr InstrumentControl punch{"Punch",&InstrumentSettings::punch,0,1,"%.2f","Amount of the fast downward pitch sweep at the start of the drum. Zero stays at the drawn body pitch; more adds a sharper, higher-pitched impact before settling."};
constexpr InstrumentControl click{"Click",&InstrumentSettings::click,0,1,"%.2f","Level of the very short high-pitched tick at the start of the kick. More helps its attack stand out; zero removes the added click."};
constexpr InstrumentControl drive{"Drive",&InstrumentSettings::drive,0,1,"%.2f","Adds soft saturation to the new voice before it is mixed with the layer. More makes the sound denser and rougher and adds harmonics. Zero keeps the unsaturated voice."};
constexpr InstrumentControl noise{"Noise",&InstrumentSettings::noise,0,1,"%.2f","Balances the pitched drum body with filtered noise. Low gives more tonal thump; high gives more snare-wire hiss and rattle."};
constexpr InstrumentControl metal{"Metal",&InstrumentSettings::metal,0,1,"%.2f","Blends noise with unevenly spaced metallic tones. Low is a soft hiss; high is a ringing, metallic tick. The barrel shapes the tonal part, so its effect is subtler at low Metal."};
constexpr InstrumentControl spread{"Spread",&InstrumentSettings::spread,.002f,.04f,"%.3f s","Time between the three initial clap bursts. Small values merge into a tight clap; larger values sound like several hands or a short flam."};
constexpr InstrumentControl detune{"Detune",&InstrumentSettings::detune,0,1,"%.2f","Separates two oscillators by up to 25 cents on either side of the drawn pitch (100 cents is one semitone). Zero is focused; higher settings add slow beating and thickness. This does not change stereo pan."};
constexpr InstrumentControl vibrato{"Vibrato",&InstrumentSettings::vibrato,0,1,"%.2f","Adds a smooth 5.5-times-per-second pitch wobble, fading in after the onset. Zero is steady; full depth reaches about 35 cents on either side of the drawn pitch (less than half a semitone)."};
constexpr InstrumentControl overtones{"Overtones",&InstrumentSettings::character,0,1,"%.2f","Changes the spacing and strength of the bell's ringing partials. Low stays close to whole-number pitch multiples; high becomes more metallic and less like a single tuned note."};
constexpr InstrumentControl bellAmount{"Bell amount",&InstrumentSettings::character,0,1,"%.2f","Adds a bright tine-like upper tone to the electric piano's rounded body. Low is mellow; high has more bell-like bite at the start."};
constexpr InstrumentControl reed{"Reed",&InstrumentSettings::character,0,1,"%.2f","Changes the wind tone from smooth/flute-like at the low end, through a hollow clarinet-like middle, to a buzzier sax-like high end. Try low Breath for flute/clarinet and more Breath for sax. These are synthesized approximations."};
constexpr InstrumentControl bite{"Bite",&InstrumentSettings::character,0,1,"%.2f","Adds stronger upper harmonics and a more pronounced bright attack to the brass tone. Low and slow Attack suggest horn; middle suggests trombone; high with fast Attack suggests trumpet. These are synthesized approximations."};
constexpr InstrumentControl breath{"Breath",&InstrumentSettings::noise,0,1,"%.2f","Level of filtered air noise mixed with the pitched tone. Zero is clean and synthetic; more adds breathiness. The note's pressure and volume envelope also shape the air noise."};
constexpr InstrumentControl noiseMix{"Noise mix",&InstrumentSettings::noise,0,1,"%.2f","Blends the barrel's pitched waveform with filtered noise. Zero is tonal; one is entirely noise. At one, waveform selection has no tonal component to change; pan still applies."};
constexpr InstrumentControl color{"Noise color",&InstrumentSettings::character,0,1,"%.2f","Removes low frequencies from the noise. Low is a fuller wind-like rush; high is a thinner hiss. Combine with Brightness to set how narrow or airy the sound is."};
constexpr std::array bass={brightness,attack,release,drive};
constexpr std::array kick={brightness,decay,punch,click,drive};
constexpr std::array pluck={brightness,decay,drive};
constexpr std::array hat={brightness,decay,metal};
constexpr std::array snare={brightness,decay,noise,punch};
constexpr std::array clap={brightness,decay,spread};
constexpr std::array tom={brightness,decay,punch,drive};
constexpr std::array lead={brightness,attack,release,detune,vibrato,drive};
constexpr std::array pad={brightness,attack,release,detune};
constexpr std::array bell={brightness,decay,overtones};
constexpr std::array piano={brightness,decay,bellAmount,drive};
constexpr std::array wind={brightness,attack,release,reed,breath,vibrato};
constexpr std::array brass={brightness,attack,release,bite,breath,vibrato};
constexpr std::array fx={brightness,attack,release,noiseMix,color};
}
const InstrumentInfo& instrumentInfo(int preset) {return catalog[size_t(std::clamp(preset,0,instrumentCount-1))];}
std::span<const InstrumentControl> instrumentControls(int preset) {
    switch(InstrumentKind(preset)) {
    case InstrumentKind::Kick:return kick;case InstrumentKind::Pluck:return pluck;
    case InstrumentKind::ClosedHat:case InstrumentKind::OpenHat:return hat;
    case InstrumentKind::Snare:return snare;case InstrumentKind::Clap:return clap;case InstrumentKind::Tom:return tom;
    case InstrumentKind::Lead:return lead;case InstrumentKind::Pad:return pad;case InstrumentKind::Bell:return bell;case InstrumentKind::ElectricPiano:return piano;
    case InstrumentKind::Wind:return wind;case InstrumentKind::Brass:return brass;case InstrumentKind::NoiseFx:return fx;default:return bass;
    }
}
InstrumentSettings InstrumentSettings::defaults(int preset) {
    InstrumentSettings s;s.preset=std::clamp(preset,0,instrumentCount-1);
    switch(InstrumentKind(s.preset)) {
    case InstrumentKind::Kick:s.brightness=.25f;break;
    case InstrumentKind::Pluck:s.brightness=.75f;s.decay=.65f;s.release=.08f;break;
    case InstrumentKind::ClosedHat:s.brightness=.8f;s.decay=.09f;s.metal=.65f;break;
    case InstrumentKind::OpenHat:s.brightness=.85f;s.decay=.65f;s.metal=.65f;break;
    case InstrumentKind::Snare:s.brightness=.65f;s.decay=.25f;s.noise=.75f;s.punch=.25f;break;
    case InstrumentKind::Clap:s.brightness=.65f;s.decay=.3f;s.spread=.012f;break;
    case InstrumentKind::Tom:s.brightness=.35f;s.decay=.5f;s.punch=.25f;break;
    case InstrumentKind::Lead:s.brightness=.7f;s.attack=.01f;s.release=.16f;s.detune=.15f;break;
    case InstrumentKind::Pad:s.brightness=.4f;s.attack=.35f;s.release=.8f;s.detune=.35f;break;
    case InstrumentKind::Bell:s.brightness=.85f;s.decay=1.4f;s.character=.55f;break;
    case InstrumentKind::ElectricPiano:s.brightness=.65f;s.decay=1.1f;s.character=.35f;break;
    case InstrumentKind::Wind:s.brightness=.55f;s.attack=.04f;s.release=.15f;s.character=.25f;s.noise=.12f;break;
    case InstrumentKind::Brass:s.brightness=.65f;s.attack=.06f;s.release=.15f;s.character=.55f;s.noise=.06f;break;
    case InstrumentKind::NoiseFx:s.brightness=.65f;s.attack=.08f;s.release=.3f;s.noise=1;s.character=.3f;break;
    default:break;
    }
    return s;
}
WaveMix instrumentDefaultWave(int preset,float pan) {
    WaveMix wave{0,0,1,0,0,0};
    switch(InstrumentKind(preset)) {
    case InstrumentKind::Bass:wave={.65f,0,.35f,0,0,0};break;
    case InstrumentKind::Pluck:wave={0,0,.25f,0,0,.75f};break;
    case InstrumentKind::ClosedHat:case InstrumentKind::OpenHat:wave={0,.8f,.2f,0,0,0};break;
    case InstrumentKind::Lead:case InstrumentKind::Pad:wave={.8f,0,.2f,0,0,0};break;
    case InstrumentKind::Wind:wave={0,0,.6f,0,0,.4f};break;
    case InstrumentKind::Brass:wave={.85f,0,.15f,0,0,0};break;
    default:break;
    }
    pan=std::clamp(pan,-1.0f,1.0f);wave.left=(1-pan)*.5f;wave.right=(1+pan)*.5f;return wave;
}
}
