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
    {"Noise / FX","Textures","A sustained filtered noise or pitched/noise blend for wind, hiss and synth effects. Height shifts the noise color; Brightness opens its top end.",true},
    {"Acoustic Piano","Keys","Hammer strike and paired strings that fade while held. Lift to damp.",true},
    {"Organ","Keys","Layered pipe ranks sustain until the end of the stroke.",true},
    {"Picked strings","Strings","A sharp pluck with a hollow, gradually darkening string tone.",true},
    {"Bowed strings","Strings","A sustained bow with pressure-sensitive harmonics and vibrato.",true},
    {"Mallet","Percussion","A rounded strike with high modes that fade before the body.",false},
    {"Cymbal","Percussion","A noisy wash with a cluster of ringing metallic modes.",false},
    {"FM","Synth","A modulated tone whose sidebands settle over time.",true},
    {"Dry Grand","Keys","The earlier grand model with short stereo reflections.",true},
    {"Room Grand","Keys","Previous grand with a uniform release and room reflections.",true},
    {"Bridge Grand","Keys","Earlier release with a short, diffuse damper response.",true},
    {"Stage Grand","Keys","Previous grand with a steadier midrange and extended treble.",true},
    {"Unison Grand","Keys","Earlier grand with lighter upper partials on the wound strings.",true},
    {"Grand Piano","Keys","Hammer, unison strings and a resonant soundboard. Pedal lets the strings ring past the stroke.",true},
    {"C3 Grand","Keys","Pressure sets level. Hammer sets the tone and Expression links it to pressure.",true}}};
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
constexpr InstrumentControl hammer{"Hammer",&InstrumentSettings::character,0,1,"%.2f","Harder strikes bring out upper strings and a sharper attack."};
constexpr InstrumentControl sustain{"Sustain",&InstrumentSettings::decay,.1f,4,"%.2f s","Time scale for natural string decay while the key remains held."};
constexpr InstrumentControl unison{"Unison",&InstrumentSettings::detune,0,1,"%.2f","Spread the tuning of paired strings for a gently beating tone."};
constexpr InstrumentControl impact{"Impact",&InstrumentSettings::noise,0,1,"%.2f","Level of the short burst of noise at the start of a strike."};
constexpr InstrumentControl stops{"Registration",&InstrumentSettings::character,0,1,"%.2f","Blend in higher pipe ranks for a fuller, brighter organ sound."};
constexpr InstrumentControl pick{"Pick position",&InstrumentSettings::character,0,1,"%.2f","Move the pluck from the bridge toward the center, suppressing even harmonics."};
constexpr InstrumentControl bow{"Bow pressure",&InstrumentSettings::character,0,1,"%.2f","Emphasize higher string harmonics for a firmer bow sound."};
constexpr InstrumentControl modes{"Material",&InstrumentSettings::character,0,1,"%.2f","Change the spacing of resonant modes from wood to ringing metal."};
constexpr InstrumentControl indexFM{"Modulation",&InstrumentSettings::character,0,1,"%.2f","Increase the depth of phase modulation for brighter sidebands."};
constexpr InstrumentControl response{"Expression",&InstrumentSettings::punch,0,1,"%.2f","Set how much a light touch softens upper harmonics. Piano and picked strings use the strongest pressure in the stroke."};
constexpr InstrumentControl toneMix{"Barrel mix",&InstrumentSettings::click,0,1,"%.2f","Blend from the natural model toward the waveform chosen on the barrel."};
constexpr InstrumentControl body{"Resonance",&InstrumentSettings::metal,0,1,"%.2f","Blend the soundboard response and ringing undamped strings into the piano."};
constexpr InstrumentControl pedal{"Pedal",&InstrumentSettings::vibrato,0,1,"%.2f","Lift the dampers for this stroke, adding sympathetic ringing and up to three seconds of tail."};
constexpr InstrumentControl width{"Stereo width",&InstrumentSettings::spread,.002f,.04f,"%.3f","Spread the body reflections around the barrel pan. Mic placement and added room width can also affect stereo."};
constexpr std::array grand={brightness,hammer,body,pedal,sustain,release,unison,width,impact,attack,response,toneMix,drive};
constexpr InstrumentControl dynamics{"Expression",&InstrumentSettings::punch,0,1,"%.2f","At zero, pressure sets volume alone. Raise this to make harder strikes brighter. Hammer sets the base tone."};
constexpr std::array c3={hammer,dynamics,body,pedal,brightness,sustain,release,unison,width,impact,attack,toneMix,drive};
constexpr std::array acoustic={brightness,hammer,sustain,release,unison,impact,attack,response,toneMix,drive};
constexpr std::array organ={brightness,stops,attack,release,breath,response,toneMix,drive};
constexpr std::array picked={brightness,pick,sustain,release,impact,attack,response,toneMix,drive};
constexpr std::array bowed={brightness,bow,vibrato,attack,release,breath,response,toneMix,drive};
constexpr std::array mallet={brightness,decay,modes,impact,toneMix,drive};
constexpr std::array cymbal={brightness,decay,metal,impact,toneMix,drive};
constexpr std::array fm={brightness,indexFM,decay,release,attack,response,toneMix,drive};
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
std::span<const InstrumentControl> recordingControls() {
    static constexpr InstrumentControl controls[]={
        {"Mic side",&InstrumentSettings::micSide,-1,1,"%.2f","Negative faces the bass end, positive faces the treble. Zero bypasses microphone placement. The first pitch anchors the whole stroke."},
        {"Distance",&InstrumentSettings::micDistance,.2f,3,"%.2f m","Estimated distance from the near end. Greater distance softens the attack and reduces separation."},
        {"Mic width",&InstrumentSettings::micWidth,0,1,"%.2f","Spread lower and higher notes around the barrel pan. Hard pan still isolates one channel."},
        {"Room mix",&InstrumentSettings::roomMix,0,1,"%.2f","Add damped reflections to this stroke. Zero leaves the preset's own sound intact."},
        {"Room size",&InstrumentSettings::roomSize,2,12,"%.1f m","Approximate room span. Larger spaces increase reflection spacing and tail length."},
        {"Damping",&InstrumentSettings::roomDamping,0,1,"%.2f","Higher absorption softens high reflections and shortens the room tail."},
        {"Room width",&InstrumentSettings::roomWidth,0,1,"%.2f","Stereo separation of the added reflections. Zero keeps the extra room centered."}
    };
    return controls;
}
const InstrumentInfo& instrumentInfo(int preset) {return catalog[size_t(std::clamp(preset,0,instrumentCount-1))];}
std::span<const InstrumentControl> instrumentControls(int preset) {
    switch(InstrumentKind(preset)) {
    case InstrumentKind::DryGrand:case InstrumentKind::RoomGrand:case InstrumentKind::BridgeGrand:case InstrumentKind::CoupledGrand:case InstrumentKind::UnisonGrand:case InstrumentKind::Grand:return grand;
    case InstrumentKind::C3:return c3;
    case InstrumentKind::Piano:return acoustic;
    case InstrumentKind::Organ:return organ;
    case InstrumentKind::Picked:return picked;
    case InstrumentKind::Bowed:return bowed;
    case InstrumentKind::Mallet:return mallet;
    case InstrumentKind::Cymbal:return cymbal;
    case InstrumentKind::FM:return fm;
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
    case InstrumentKind::C3:
        s=defaults(int(InstrumentKind::Grand));s.preset=preset;
        s.brightness=.66f;s.character=.62f;s.metal=.52f;s.noise=.05f;s.punch=.38f;
        s.detune=.45f;s.decay=2.2f;s.spread=.028f;s.vibrato=.24f;break;
    case InstrumentKind::RoomGrand:case InstrumentKind::BridgeGrand:case InstrumentKind::CoupledGrand:case InstrumentKind::UnisonGrand:case InstrumentKind::Grand:
        s.attack=.003f;s.decay=3.9f;s.release=.43f;s.brightness=.54f;s.character=.53f;
        s.metal=.72f;s.noise=.065f;s.detune=.42f;s.click=.012f;s.spread=.029f;s.vibrato=0;break;
    case InstrumentKind::DryGrand:
        s.attack=.002f;s.decay=3.8f;s.release=.26f;s.brightness=.72f;s.character=.62f;
        s.metal=.58f;s.noise=.12f;s.detune=.29f;s.click=.04f;s.spread=.024f;s.vibrato=0;break;
    case InstrumentKind::Piano:s.attack=.003f;s.decay=3.5f;s.noise=.09f;s.character=.65f;s.release=.24f;break;
    case InstrumentKind::Organ:s.attack=.045f;s.noise=.05f;s.character=.75f;break;
    case InstrumentKind::Picked:s.attack=.002f;s.decay=1.8f;s.noise=.14f;s.release=.32f;break;
    case InstrumentKind::Bowed:s.attack=.09f;s.noise=.08f;s.vibrato=.32f;s.release=.26f;break;
    case InstrumentKind::Mallet:s.decay=1.2f;s.noise=.15f;break;
    case InstrumentKind::Cymbal:s.decay=2.4f;s.noise=.38f;s.brightness=.85f;break;
    case InstrumentKind::FM:s.decay=.6f;break;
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

const std::vector<InstrumentPatch>& factoryInstruments() {
    static const auto patches=[] {
        std::vector<InstrumentPatch> list;
        auto add=[&](const char* family,const char* name,InstrumentKind kind)->InstrumentSettings& {
            int id=int(kind);
            list.push_back({family,name,InstrumentSettings::defaults(id),instrumentDefaultWave(id)});
            return list.back().settings;
        };
        using enum InstrumentKind;

        {auto& s=add("Kick","Tight Studio",Kick); s.decay=.2f; s.punch=.7f; s.click=.2f;}
        {auto& s=add("Kick","Acoustic",Kick); s.decay=.38f; s.punch=.34f; s.brightness=.46f; s.click=.07f;}
        {auto& s=add("Kick","Deep 808",Kick); s.decay=1.65f; s.punch=.29f; s.click=.04f; s.drive=.1f;}
        {auto& s=add("Kick","Punchy 909",Kick); s.decay=.52f; s.punch=.6f; s.click=.4f; s.drive=.23f;}
        {auto& s=add("Kick","Hard Dance",Kick); s.decay=.42f; s.punch=.95f; s.click=.85f; s.drive=.78f;}
        {auto& s=add("Kick","Sub Drop",Kick); s.decay=2.8f; s.punch=.13f; s.click=0; s.brightness=.08f;}

        add("Snare","Acoustic",Snare);
        {auto& s=add("Snare","Tight Studio",Snare); s.decay=.14f; s.noise=.66f; s.brightness=.84f;}
        {auto& s=add("Snare","Deep Snare",Snare); s.decay=.46f; s.noise=.46f; s.brightness=.42f;}
        {auto& s=add("Snare","Electronic",Snare); s.decay=.32f; s.noise=.62f; s.punch=.8f;}
        {auto& s=add("Snare","Rimshot",Snare); s.decay=.09f; s.noise=.22f; s.brightness=.92f;}
        {auto& s=add("Snare","Brush",Snare); s.decay=.55f; s.noise=.97f; s.punch=0; s.brightness=.32f;}

        add("Hi-Hat","Tight Closed",ClosedHat);
        {auto& s=add("Hi-Hat","Loose Closed",ClosedHat); s.decay=.16f; s.metal=.51f;}
        {auto& s=add("Hi-Hat","Half Open",OpenHat); s.decay=.31f; s.metal=.58f;}
        add("Hi-Hat","Open",OpenHat);
        {auto& s=add("Hi-Hat","Pedal",ClosedHat); s.decay=.11f; s.brightness=.34f; s.metal=.32f;}
        {auto& s=add("Hi-Hat","Electronic",OpenHat); s.decay=.46f; s.brightness=.98f; s.metal=.93f;}

        add("Cymbal","Ride",Cymbal);
        {auto& s=add("Cymbal","Crash",Cymbal); s.metal=.32f; s.decay=3.6f; s.noise=.74f;}
        {auto& s=add("Cymbal","Splash",Cymbal); s.metal=.45f; s.decay=.76f; s.noise=.68f;}
        {auto& s=add("Cymbal","China",Cymbal); s.metal=.5f; s.brightness=.47f; s.decay=1.83f;}
        {auto& s=add("Cymbal","Ride Bell",Cymbal); s.metal=.95f; s.brightness=.72f; s.decay=1.62f;}

        {auto& s=add("Tom","High Tom",Tom); s.decay=.28f; s.brightness=.75f; s.punch=.38f;}
        add("Tom","Mid Tom",Tom);
        {auto& s=add("Tom","Floor Tom",Tom); s.decay=.85f; s.brightness=.25f; s.punch=.14f;}
        {auto& s=add("Tom","Electronic",Tom); s.drive=.24f; s.punch=.78f; s.decay=.62f;}
        {auto& s=add("Tom","Timpani",Tom); s.decay=2.4f; s.brightness=.19f; s.punch=.06f;}

        add("Percussion","Hand Clap",Clap);
        {auto& s=add("Percussion","Wide Clap",Clap); s.spread=.025f; s.decay=.42f;}
        {auto& s=add("Percussion","Shaker",ClosedHat); s.metal=.03f; s.brightness=.57f; s.decay=.18f;}
        {auto& s=add("Percussion","Tambourine",Cymbal); s.metal=.49f; s.noise=.52f; s.decay=.25f;}
        {auto& s=add("Percussion","Cowbell",Bell); s.character=.87f; s.decay=.36f; s.brightness=.66f;}
        {auto& s=add("Percussion","Bongo",Tom); s.decay=.16f; s.brightness=.87f; s.punch=.16f;}
        {auto& s=add("Percussion","Conga",Tom); s.decay=.38f; s.brightness=.55f; s.punch=.11f;}

        add("Keys","Concert Grand",Grand);
        {auto& s=add("Keys","Studio Grand",Grand); s.brightness=.68f; s.character=.66f; s.metal=.63f; s.detune=.34f; s.decay=3.6f;}
        {
            auto& close=add("Keys","C3 Close",C3);
            close.micSide=1;close.roomMix=.44f;close.roomSize=2.8f;close.roomDamping=.65f;
            auto& hall=add("Keys","C3 Showroom",C3);
            hall.micSide=1;hall.micDistance=3;hall.roomMix=.42f;hall.roomSize=8;
            hall.roomDamping=.32f;hall.roomWidth=.85f;
            auto& treble=add("Keys","C3 Treble End",C3);
            treble.micSide=1;

            // Shared modal grand engine, fitted to three passages of the Model B.
            auto& study=add("Keys","Steinway B",C3);
            study.character=.58f;study.punch=.30f;study.metal=.53f;study.noise=.075f;
            study.brightness=.84f;study.decay=1.65f;study.vibrato=.14f;study.release=.38f;
            study.spread=.039f;study.micSide=1;
            study.roomMix=.55f;study.roomSize=2.8f;study.roomDamping=.65f;study.roomWidth=1;
        }
        {auto& s=add("Keys","Treble End Grand",Grand); s.brightness=.68f; s.character=.66f; s.metal=.63f; s.detune=.34f; s.decay=3.6f;s.micSide=1;}
        {
            auto& s=add("Keys","C3 Study",Grand);
            s.micSide=1;s.roomMix=.38f;s.roomSize=2.8f;s.roomDamping=.65f;s.roomWidth=.7f;
            s.brightness=.66f;s.character=.62f;s.metal=.52f;s.noise=.05f;s.punch=.68f;
            s.detune=.45f;s.decay=2.2f;s.spread=.028f;s.vibrato=.24f;
        }
        {auto& s=add("Keys","Warm Grand",Grand); s.brightness=.42f; s.character=.32f; s.metal=.71f; s.vibrato=.28f;}
        {auto& s=add("Keys","Bright Grand",Grand); s.brightness=.94f; s.character=.94f; s.detune=.36f; s.noise=.18f;}
        {auto& s=add("Keys","Intimate Grand",Grand); s.brightness=.54f; s.noise=.24f; s.spread=.009f; s.metal=.33f; s.decay=2.9f;}
        add("Keys","Unison Grand",UnisonGrand);
        add("Keys","Stage Grand",CoupledGrand);
        add("Keys","Bridge Grand",BridgeGrand);
        add("Keys","Room Grand",RoomGrand);
        add("Keys","Dry Grand",DryGrand);
        add("Keys","Classic Piano",Piano);
        {auto& s=add("Keys","Upright Piano",Piano); s.detune=.49f; s.decay=2.25f; s.character=.76f; s.noise=.17f; s.brightness=.47f;}
        {auto& s=add("Keys","Felt Piano",Piano); s.character=.14f; s.brightness=.16f; s.noise=.12f; s.decay=2.85f; s.attack=.007f;}
        {auto& s=add("Keys","Honky Tonk",Piano); s.detune=.98f; s.character=.94f; s.brightness=.86f; s.decay=2.05f;}
        add("Keys","Electric Piano",ElectricPiano);
        {auto& s=add("Keys","Reed Piano",ElectricPiano); s.character=.13f; s.decay=.87f; s.drive=.24f;}
        {auto& s=add("Keys","Harpsichord",Picked); s.character=.09f; s.brightness=.96f; s.decay=2.6f; s.noise=.27f; s.click=.32f; list.back().wave={1,0,0,.5f,.5f,0};}
        add("Keys","Pipe Organ",Organ);
        {auto& s=add("Keys","Tonewheel Organ",Organ); s.character=.52f; s.noise=.01f; s.attack=.006f; s.drive=.16f; s.release=.05f;}

        add("Guitar","Nylon Acoustic",Picked);
        {auto& s=add("Guitar","Steel Acoustic",Picked); s.brightness=.85f; s.character=.18f; s.noise=.26f; s.decay=2.7f;}
        {auto& s=add("Guitar","Clean Electric",Picked); s.character=.22f; s.noise=.04f; s.decay=3.1f; s.drive=.06f;}
        {auto& s=add("Guitar","Muted Electric",Picked); s.brightness=.34f; s.decay=.42f; s.noise=.21f;}
        {auto& s=add("Guitar","Overdriven Electric",Picked); s.character=.17f; s.drive=.7f; s.decay=3.4f;}

        add("Bass","Synth Bass",Bass);
        {auto& s=add("Bass","Sub Bass",Bass); s.brightness=.14f; s.attack=.012f; list.back().wave={0,0,1,.5f,.5f,0};}
        {auto& s=add("Bass","Electric Bass",Picked); s.character=.48f; s.brightness=.3f; s.decay=2.5f; s.drive=.12f;}
        {auto& s=add("Bass","Upright Bass",Picked); s.character=.82f; s.brightness=.18f; s.noise=.24f; s.decay=1.95f;}
        {auto& s=add("Bass","Picked Bass",Picked); s.character=.29f; s.brightness=.46f; s.noise=.34f; s.decay=1.6f;}
        {auto& s=add("Bass","Acid Bass",Bass); s.brightness=.69f; s.drive=.39f; list.back().wave={1,0,0,.5f,.5f,0};}
        {auto& s=add("Bass","Reese Bass",Lead); s.brightness=.22f; s.detune=.72f; s.vibrato=0; s.drive=.23f;}

        add("Strings","Violin",Bowed);
        {auto& s=add("Strings","Viola",Bowed); s.character=.52f; s.brightness=.45f; s.attack=.12f;}
        {auto& s=add("Strings","Cello",Bowed); s.brightness=.31f; s.character=.65f; s.attack=.16f; s.vibrato=.23f;}
        {auto& s=add("Strings","Double Bass",Bowed); s.brightness=.19f; s.character=.43f; s.attack=.21f; s.vibrato=.13f;}
        {auto& s=add("Strings","String Ensemble",Pad); s.attack=.21f; s.detune=.42f; s.release=.68f; s.brightness=.55f;}
        {auto& s=add("Strings","Pizzicato",Picked); s.decay=.68f; s.character=.56f; s.noise=.08f;}

        {auto& s=add("Woodwind","Flute",Wind); s.character=0; s.noise=.08f; s.brightness=.4f;}
        {auto& s=add("Woodwind","Piccolo",Wind); s.character=.08f; s.noise=.14f; s.brightness=.82f; s.attack=.013f;}
        {auto& s=add("Woodwind","Clarinet",Wind); s.character=.5f; s.noise=.08f; s.brightness=.45f; s.attack=.025f;}
        {auto& s=add("Woodwind","Oboe",Wind); s.character=.67f; s.noise=.16f; s.brightness=.72f; s.attack=.06f; list.back().wave={0,0,0,.5f,.5f,1};}
        {auto& s=add("Woodwind","Bassoon",Wind); s.character=.61f; s.noise=.13f; s.brightness=.28f; s.attack=.09f;}
        {auto& s=add("Woodwind","Alto Sax",Wind); s.character=.9f; s.noise=.3f; s.brightness=.7f; s.attack=.03f;}
        {auto& s=add("Woodwind","Tenor Sax",Wind); s.character=.86f; s.noise=.26f; s.brightness=.46f; s.attack=.048f;}

        {auto& s=add("Brass","Trumpet",Brass); s.character=.9f; s.brightness=.85f; s.attack=.015f;}
        {auto& s=add("Brass","Muted Trumpet",Brass); s.character=.72f; s.brightness=.62f; s.noise=.16f; s.attack=.012f; list.back().wave={0,1,0,.5f,.5f,0};}
        {auto& s=add("Brass","Trombone",Brass); s.character=.5f; s.brightness=.55f; s.attack=.07f;}
        {auto& s=add("Brass","French Horn",Brass); s.character=.1f; s.brightness=.35f; s.attack=.12f;}
        {auto& s=add("Brass","Tuba",Brass); s.character=.23f; s.brightness=.22f; s.attack=.16f;}
        {auto& s=add("Brass","Brass Section",Brass); s.character=.83f; s.brightness=.74f; s.attack=.09f; s.vibrato=.32f; s.release=.38f;}

        add("Bell","Handbell",Bell);
        {auto& s=add("Bell","Church Bell",Bell); s.character=.8f; s.decay=3.95f; s.brightness=.57f;}
        {auto& s=add("Bell","Tubular Bell",Bell); s.character=.43f; s.decay=2.7f; s.brightness=.73f;}
        {auto& s=add("Bell","Music Box",Bell); s.character=.23f; s.decay=.92f; s.brightness=.95f;}
        {auto& s=add("Bell","Glockenspiel",Bell); s.character=.69f; s.decay=1.68f; s.brightness=.91f;}
        {auto& s=add("Bell","Glass Bell",Bell); s.character=.14f; s.decay=2.2f; s.brightness=.74f;}

        add("Mallet","Marimba",Mallet);
        {auto& s=add("Mallet","Xylophone",Mallet); s.character=.07f; s.decay=.42f; s.brightness=.86f; s.noise=.38f;}
        {auto& s=add("Mallet","Vibraphone",Mallet); s.character=.81f; s.decay=3.3f; s.brightness=.72f;}
        {auto& s=add("Mallet","Kalimba",Mallet); s.character=.57f; s.decay=.89f; s.noise=.26f;}
        {auto& s=add("Mallet","Steel Drum",Mallet); s.character=.94f; s.decay=1.53f; s.brightness=.89f;}

        add("Synth Lead","Classic Saw",Lead);
        {auto& s=add("Synth Lead","Square Lead",Lead); s.detune=.03f; list.back().wave={0,1,0,.5f,.5f,0};}
        {auto& s=add("Synth Lead","Soft Mono",Lead); s.detune=0; s.brightness=.29f; s.attack=.046f; list.back().wave={0,0,0,.5f,.5f,1};}
        {auto& s=add("Synth Lead","Wide Saw",Lead); s.detune=.86f; s.drive=.12f; list.back().wave={1,0,0,.5f,.5f,0};}
        add("Synth Lead","FM Lead",FM);

        add("Synth Pad","Warm Analog",Pad);
        {auto& s=add("Synth Pad","Airy",Pad); s.attack=.65f; s.brightness=.74f; s.detune=.43f; list.back().wave={0,0,0,.5f,.5f,1};}
        {auto& s=add("Synth Pad","Choir",Pad); s.attack=.47f; s.brightness=.34f; s.release=1.15f; s.detune=.19f; list.back().wave={0,1,0,.5f,.5f,0};}
        {auto& s=add("Synth Pad","Shimmer",Pad); s.attack=.73f; s.brightness=.88f; s.release=1.8f; s.detune=.64f;}
        {auto& s=add("Synth Pad","Dark Ambient",Pad); s.attack=1.2f; s.brightness=.12f; s.detune=.53f; s.release=3.2f;}

        add("Pluck","Analog Pluck",Pluck);
        {auto& s=add("Pluck","Soft Pluck",Pluck); s.brightness=.32f; s.decay=.48f; list.back().wave={0,0,1,.5f,.5f,0};}
        {auto& s=add("Pluck","Metallic Pluck",Picked); s.character=.06f; s.brightness=.95f; s.decay=1.17f; s.noise=.29f;}
        {auto& s=add("Pluck","Glass Pluck",Pluck); s.brightness=.93f; s.decay=1.25f; list.back().wave={0,1,0,.5f,.5f,0};}
        {auto& s=add("Pluck","FM Pluck",FM); s.character=.82f; s.decay=.28f; s.release=.18f;}

        {auto& s=add("Noise / FX","White Noise",NoiseFx); s.brightness=1; s.character=0; s.attack=.004f;}
        {auto& s=add("Noise / FX","Wind",NoiseFx); s.brightness=.26f; s.character=.05f; s.attack=.68f; s.release=.91f;}
        {auto& s=add("Noise / FX","Ocean",NoiseFx); s.brightness=.18f; s.character=.02f; s.attack=1.7f; s.release=2.1f;}
        {auto& s=add("Noise / FX","Riser",NoiseFx); s.brightness=.79f; s.character=.43f; s.attack=2; s.noise=.82f; list.back().wave={1,0,0,.5f,.5f,0};}
        {auto& s=add("Noise / FX","Hiss",NoiseFx); s.brightness=.94f; s.character=.82f; s.attack=.02f;}
        return list;
    }();
    return patches;
}
}
