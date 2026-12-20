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
            if(a.samples==b.samples) {std::cerr<<info.name<<": "<<option.label<<'\n';check(false,"Every exposed instrument parameter must change the voice");}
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
