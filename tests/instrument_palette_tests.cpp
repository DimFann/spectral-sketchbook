#include "Instrument.h"
#include "Preferences.h"
#include "GridProjectIO.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <set>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
double power(const std::vector<float>& samples) {double p=0;for(auto v:samples) p+=double(v)*v;return p;}
int main() {
    auto folder=std::filesystem::temp_directory_path()/("instrument-palette-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(folder);
    std::vector<InstrumentPoint> note{{.1,220,.7f},{.55,220,.7f}};
    std::set<std::string> ids,families;
    Preferences library;
    for(auto patch:factoryInstruments()) {
        auto id=patch.family+"/"+patch.name;
        families.insert(patch.family);
        check(ids.insert(id).second,"Duplicate factory sound");
        for(auto& c:instrumentControls(patch.settings.preset))
            check(patch.settings.*c.value>=c.minimum && patch.settings.*c.value<=c.maximum,"Invalid factory control");
        auto voice=renderInstrumentVoice(note,patch.settings,patch.wave,42);
        check(power(voice.samples)>.001,"Silent factory preset");
        patch.wave.left=patch.wave.right=0;
        library.customInstruments.push_back(patch);
    }
    check(families.size()>=18 && ids.contains("Keys/Concert Grand") && ids.contains("Keys/Pipe Organ") &&
          ids.contains("Keys/Harpsichord") && ids.contains("Hi-Hat/Open"),"Missing core sounds");
    check(ids.contains("Keys/C3 Close") && ids.contains("Keys/C3 Showroom") &&
          ids.contains("Keys/Steinway B"),"Missing fitted grand piano presets");
    library.instrumentChoice="Keys/Steinway B Study";
    library.instrumentFavorites={library.instrumentChoice};
    std::string migrationError;
    check(library.save(folder/"prefs.ini",migrationError),"Save former piano selection");
    auto migrated=Preferences::load(folder/"prefs.ini");
    check(migrated.instrumentChoice=="Keys/Steinway B" &&
          migrated.instrumentFavorites==std::vector<std::string>{"Keys/Steinway B"},"Restore renamed piano");
    library.instrumentChoice="Keys/Concert Grand";
    library.instrumentFavorites={"Keys/Concert Grand","Hi-Hat/Open"};
    auto& recording=library.drawBrush.instrument;
    recording.micSide=-.68f;recording.micWidth=.52f;recording.micDistance=1.25f;
    recording.roomMix=.33f;recording.roomSize=5.7f;recording.roomDamping=.8f;recording.roomWidth=.42f;
    for(auto& c:recordingControls()) library.customInstruments.front().settings.*c.value=recording.*c.value;
    std::string libraryError;
    check(library.save(folder/"prefs.ini",libraryError) && Preferences::load(folder/"prefs.ini")==library,"Instrument library must round trip");
    for(auto kind:{InstrumentKind::C3,InstrumentKind::Grand,InstrumentKind::Piano,InstrumentKind::Picked}) {
        auto settings=InstrumentSettings::defaults(int(kind));
        auto wave=instrumentDefaultWave(int(kind));
        auto touch=note;
        touch.front().strength=0;
        auto normal=renderInstrumentVoice(note,settings,wave).samples;
        check(renderInstrumentVoice(touch,settings,wave).samples==normal,"Zero-pressure contact must still play");
        touch=note;touch.back().strength=0;
        check(renderInstrumentVoice(touch,settings,wave).samples==normal,"Strike strength must survive pressure release");
    }
    // With Expression off the pen scales a fixed hammer strike, even on
    // wound strings. Test the stereo path including the extra room.
    for(double hz:{49.,392.,1320.}) {
        auto s=InstrumentSettings::defaults(int(InstrumentKind::C3));
        s.punch=0;s.roomMix=.6f;s.micSide=1;
        auto wave=instrumentDefaultWave(s.preset);
        auto play=[&](float pressure) {
            InstrumentPoint points[]={{0,hz,pressure},{.2,hz,pressure}};
            return renderInstrumentVoice(points,s,wave,42);
        };
        auto full=play(1),half=play(.5f);
        for(size_t i=0;i<full.samples.size();++i)
            check(std::abs(half.samples[i]*2-full.samples[i])<1e-6f &&
                  std::abs(half.side[i]*2-full.side[i])<1e-6f,"C3 pressure must scale a fixed strike");
    }
    // Long low-mid notes should keep their body after the attack, with a
    // repeatable stereo field distinct from the dry instrument.
    for(double hz:{146.83,174.61,220.}) {
        InstrumentPoint held[]={{0,hz,.7f},{3,hz,.7f}};
        auto render=[&](InstrumentKind kind) {
            int id=int(kind);
            return renderInstrumentVoice(held,InstrumentSettings::defaults(id),instrumentDefaultWave(id),0);
        };
        auto dry=render(InstrumentKind::DryGrand),grand=render(InstrumentKind::Grand);
        auto energy=[](const InstrumentVoice& v,int start,int end) {
            double sum=0;
            for(int i=start;i<end;++i) sum+=double(v.samples[i])*v.samples[i];
            return sum;
        };
        auto tail=[&](const InstrumentVoice& v){return energy(v,96000,120000)/energy(v,0,24000);};
        check(tail(grand)>.035,"Grand body faded too quickly");
        check(grand.side==render(InstrumentKind::Grand).side && power(grand.side)>0,"Room reflections must be deterministic");
        check(grand.samples!=dry.samples,"New grand should differ from the original recipe");
    }
    {
        // At release, energy should spread on both sides of the partial.
        // Compare against the previous uniform fade with identical input.
        InstrumentPoint line[]={{0,440,.8f},{1,440,.8f}};
        auto spread=[&](InstrumentKind kind,int start) {
            int id=int(kind);
            auto voice=renderInstrumentVoice(line,InstrumentSettings::defaults(id),instrumentDefaultWave(id));
            double center=0,side=0;
            for(int hz=360;hz<=520;hz+=5) {
                double real=0,imag=0;
                for(int i=0;i<7200;++i) {
                    double w=.5-.5*std::cos(6.283185307179586*i/7199);
                    double a=6.283185307179586*hz*i/48000;
                    double v=w*voice.samples.at(start+i);
                    real+=v*std::cos(a);imag+=v*std::sin(a);
                }
                (std::abs(hz-440)<=20?center:side)+=real*real+imag*imag;
            }
            check(center>0 && voice.samples.back()==0,"Piano release must ring out then reach zero");
            return side/center;
        };
        check(spread(InstrumentKind::BridgeGrand,51840)>3*spread(InstrumentKind::RoomGrand,51840),"Bridge Grand release lost its sidebands");
        // Check the held portion separately so a louder key-up cannot
        // disguise the return of an isolated midrange tone.
        double current=0,previous=0;
        for(int start:{7200,16800,26400,36000}) {
            current+=spread(InstrumentKind::Grand,start);
            previous+=spread(InstrumentKind::CoupledGrand,start);
        }
        check(current>previous && current<.15,"Unexpected sustained midrange spread");
    }
    {
        // Keep the pitch audible between quick treble strikes.
        InstrumentPoint tap[]={{0,1760,.75f},{.11,1760,.75f}};
        auto ringing=[](const InstrumentVoice& voice) {
            double sum=0;
            for(int i=14400;i<19200;++i) sum+=double(voice.samples.at(i))*voice.samples.at(i);
            return sum;
        };
        auto play=[&](InstrumentKind kind) {
            int id=int(kind);
            return renderInstrumentVoice(tap,InstrumentSettings::defaults(id),instrumentDefaultWave(id));
        };
        auto old=play(InstrumentKind::BridgeGrand),now=play(InstrumentKind::Grand);
        auto previous=play(InstrumentKind::CoupledGrand);
        auto unison=play(InstrumentKind::UnisonGrand);
        check(unison.samples==previous.samples && unison.side==previous.side,"Midrange response changed high notes");
        check(std::abs(ringing(now)/ringing(unison)-1)<.05,"Hammer changed treble release energy");
        check(now.samples.size()>old.samples.size() && now.samples.back()==0,"Treble release duration");
        check(ringing(now)>3*ringing(old),"Treble tail faded too quickly");
    }
    {
        // A low, softly struck string should continue to drive the board
        // well above its fundamental after the hammer has fallen away.
        InstrumentPoint bass[]={{0,49,.25f},{1,49,.25f}};
        auto upperBody=[&](InstrumentKind kind) {
            int id=int(kind);
            auto voice=renderInstrumentVoice(bass,InstrumentSettings::defaults(id),instrumentDefaultWave(id));
            double energy=0;
            for(int hz=450;hz<=1050;hz+=5) {
                double re=0,im=0;
                for(int i=0;i<9600;++i) {
                    double angle=6.283185307179586*i/48000;
                    double v=voice.samples.at(12000+i)*(.5-.5*std::cos(5*angle));
                    re+=v*std::cos(hz*angle);im+=v*std::sin(hz*angle);
                }
                energy+=re*re+im*im;
            }
            return energy;
        };
        check(upperBody(InstrumentKind::Grand)>2*upperBody(InstrumentKind::UnisonGrand),
              "Bass lost sustained upper partials");
    }
    std::set<std::string> names;
    std::vector<std::vector<float>> rendered;
    for(int preset=0;preset<instrumentCount;++preset) {
        const auto& info=instrumentInfo(preset);auto settings=InstrumentSettings::defaults(preset);auto wave=instrumentDefaultWave(preset,-1);
        check(names.insert(info.name).second && info.description[0] && info.category[0],"Every instrument needs a distinct name and useful description");
        auto voice=renderInstrumentVoice(note,settings,wave,12345);
        check(voice.offset==4800 && power(voice.samples)>.00001,"Every preset must create an audible voice at the drawn time");
        for(auto value:voice.samples) check(std::isfinite(value) && std::abs(value)<2,"Instrument output must be finite and bounded");
        check(voice.samples==renderInstrumentVoice(note,settings,wave,12345).samples,"Noise and tonal presets must replay deterministically");
        rendered.push_back(voice.samples);
        std::set<std::string> labels;
        for(const auto& option:instrumentControls(preset)) {
            check(option.tooltip && std::char_traits<char>::length(option.tooltip)>40 && labels.insert(option.label).second,"Every exposed control needs a unique label and explanatory tooltip");
            check(settings.*option.value>=option.minimum && settings.*option.value<=option.maximum,"Preset defaults must fit their controls");
            auto low=settings,high=settings;low.*option.value=option.minimum;high.*option.value=option.maximum;
            auto a=renderInstrumentVoice(note,low,wave,12345),b=renderInstrumentVoice(note,high,wave,12345);
            if(a.samples==b.samples && a.side==b.side) {std::cerr<<info.name<<": "<<option.label<<'\n';check(false,"Every exposed instrument parameter must change the voice");}
            for(auto value:a.samples) check(std::isfinite(value),"Minimum control values must remain finite");
            for(auto value:b.samples) check(std::isfinite(value),"Maximum control values must remain finite");
        }
        // Noisy presets must be gesture-based, not pointer-event-based.
        std::vector<InstrumentPoint> repeated(20,note.front());
        auto one=renderInstrumentVoice(std::span(note.data(),1),settings,wave,12345);
        check(one.samples==renderInstrumentVoice(repeated,settings,wave,12345).samples,"Pointer event density must not retrigger or randomize a voice");
        Spectrogram layer;layer.setDrawingMode(2);
        check(paintInstrument(layer,note,settings,wave,12345),"Every preset must paint retained audio");
        auto left=synthesize(layer,nullptr,-1),right=synthesize(layer,nullptr,1);
        check(power(left)>0 && power(right)==0,"Every preset must respect barrel pan");
        auto path=folder/(std::to_string(preset)+".ssk");std::string error;
        check(saveGridProject(path,layer,error),error.c_str());auto loaded=loadGridProject(path);
        check(loaded.image && synthesize(*loaded.image,nullptr,-1)==left,"Every preset must retain exact project audio");
        layer.setDrawingMode(1);layer.setDrawingMode(0);layer.setDrawingMode(2);
        check(synthesize(layer,nullptr,-1)==left && power(synthesize(layer,nullptr,1))==0,"All presets must preserve stereo sound across mode switches");
        Preferences preferences;preferences.instrumentMode=true;preferences.drawBrush.instrument=settings;preferences.drawBrush.wave=wave;
        auto pref=folder/"prefs.ini";check(preferences.save(pref,error) && Preferences::load(pref)==preferences,"Every preset and its controls must persist");
        std::filesystem::remove(path);
    }
    for(size_t a=0;a<rendered.size();++a) for(size_t b=a+1;b<rendered.size();++b)
        check(rendered[a]!=rendered[b],"Presets must create distinct sounds");
    auto closed=renderInstrumentVoice(std::span(note.data(),1),InstrumentSettings::defaults(int(InstrumentKind::ClosedHat)),instrumentDefaultWave(int(InstrumentKind::ClosedHat)));
    auto open=renderInstrumentVoice(std::span(note.data(),1),InstrumentSettings::defaults(int(InstrumentKind::OpenHat)),instrumentDefaultWave(int(InstrumentKind::OpenHat)));
    check(open.samples.size()>closed.samples.size()*4,"Open hats must ring longer than closed hats by default");
    auto kick=InstrumentSettings::defaults(int(InstrumentKind::Kick));check(kick.preset==1,"Legacy Kick preference ID must stay stable");
    auto noise=InstrumentSettings::defaults(int(InstrumentKind::Snare));
    check(renderInstrumentVoice(note,noise,WaveMix{},1).samples!=renderInstrumentVoice(note,noise,WaveMix{},2).samples,"Stroke randomization must change noisy voices");
    for(int preset:{int(InstrumentKind::Bell),int(InstrumentKind::Wind),int(InstrumentKind::Brass),int(InstrumentKind::ClosedHat)}) {
        auto settings=InstrumentSettings::defaults(preset);std::vector<InstrumentPoint> high{{0,22000,1}};
        for(float value:renderInstrumentVoice(high,settings,instrumentDefaultWave(preset)).samples) check(std::isfinite(value),"High notes and metallic partial limits must remain finite");
    }
    std::filesystem::remove(folder/"prefs.ini");std::filesystem::remove(folder);
    std::cout<<"Instrument palette checks passed: all presets, audible controls, tooltip coverage, deterministic noise, pressure/pan, persistence and conversion.\n";
}
