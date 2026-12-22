#include <sstream>
#include "Preferences.h"
#include "PitchViewport.h"
#include "TimeViewport.h"
#include "MusicalGrid.h"
#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <string_view>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace drawdaw {
void Brush::setHardness(float value) {softness=2*(1-std::clamp(value,0.0f,1.0f));}
namespace {
bool readControls(std::istream& row,InstrumentSettings& settings,std::span<const InstrumentControl> controls) {
    for(auto& c:controls) {
        float v;
        if(!(row>>v) || !(v>=c.minimum && v<=c.maximum)) return false;
        settings.*c.value=v;
    }
    return true;
}
std::string_view trim(std::string_view s) {
    auto first=s.find_first_not_of(" \t\r\n");
    if(first==std::string_view::npos) return {};
    return s.substr(first,s.find_last_not_of(" \t\r\n")-first+1);
}
template<class T> bool parse(std::string_view text,T& value) {
    if(text.empty()) return false;
    T parsed{};
    auto result=std::from_chars(text.data(),text.data()+text.size(),parsed);
    if(result.ec!=std::errc{} || result.ptr!=text.data()+text.size()) return false;
    value=parsed;return true;
}
void number(std::string_view text,float& value,float low,float high) {
    float v;if(parse(text,v) && std::isfinite(v)) value=std::clamp(v,low,high);
}
void integer(std::string_view text,int& value,int low,int high) {
    int v;if(parse(text,v)) value=std::clamp(v,low,high);
}
void boolean(std::string_view text,bool& value) {
    if(text=="0") value=false;
    else if(text=="1") value=true;
}
}
Preferences Preferences::load(const std::filesystem::path& path) {
    Preferences p;
    std::ifstream in(path);
    std::string line;bool lassoKeySeen=false;
    while(std::getline(in,line)) {
        auto split=line.find('=');if(split==std::string::npos) continue;
        auto key=trim(std::string_view(line).substr(0,split));
        auto value=trim(std::string_view(line).substr(split+1));
        if(key=="draw.radius") number(value,p.drawBrush.radius,.5f,512);
        else if(key=="audio.backend") integer(value,p.audioBackend,0,4);
        else if(key=="picker.snap_nearest") boolean(value,p.pickerSnapNearest);
        else if(key=="picker.free_spin") boolean(value,p.pickerFreeSpin);
        else if(key=="picker.rotation") number(value,p.pickerRotation,0,8);
        else if(key=="draw.wave_triangle") number(value,p.drawBrush.wave.triangleDensity,-1,1);
        else if(key=="ui.color_vision") {int mode=0;integer(value,mode,0,3);p.colorVision=ColorVision(mode);}
        else if(key=="draw.wave_left") number(value,p.drawBrush.wave.left,0,1);
        else if(key=="draw.wave_right") number(value,p.drawBrush.wave.right,0,1);
        else if(key=="draw.softness") number(value,p.drawBrush.softness,0,2);
        else if(key=="draw.pressure_opacity") boolean(value,p.drawBrush.pressureOpacity);
        else if(key=="draw.random_phase") boolean(value,p.drawBrush.randomPhase);
        else if(key=="instrument.choice" || key=="instrument.favorite") {
            if(value=="Keys/Steinway B Study") value="Keys/Steinway B";
            if(key=="instrument.choice") p.instrumentChoice=value;
            else p.instrumentFavorites.emplace_back(value);
        }
        else if(key=="instrument.custom") {
            std::istringstream row{std::string(value)};
            row.imbue(std::locale::classic());
            InstrumentPatch patch;
            auto& w=patch.wave;
            int id;
            if(!(row>>std::quoted(patch.family)>>std::quoted(patch.name)>>id>>w.r>>w.g>>w.b>>w.triangleDensity)
                || id<0 || id>=instrumentCount || patch.name.empty() || patch.name.size()>63
                || !(w.r>=0 && w.g>=0 && w.b>=0 && w.triangleDensity>=-1 && std::abs(w.total()-1)<.0001f)) continue;
            patch.settings=InstrumentSettings::defaults(id);
            bool valid=false;
            for(auto& factory:factoryInstruments())
                if(factory.family==patch.family && factory.settings.preset==id) valid=true;
            if(!readControls(row,patch.settings,instrumentControls(id))) continue;
            row>>std::ws;
            if(!row.eof() && !readControls(row,patch.settings,recordingControls())) continue;
            if(valid) p.customInstruments.push_back(std::move(patch));
        }
        else if(key=="instrument.recording") {
            std::istringstream row{std::string(value)};
            row.imbue(std::locale::classic());
            auto settings=p.drawBrush.instrument;
            if(readControls(row,settings,recordingControls())) p.drawBrush.instrument=settings;
        }
        else if(key=="instrument.preset") integer(value,p.drawBrush.instrument.preset,0,instrumentCount-1);
        else if(key=="instrument.attack") number(value,p.drawBrush.instrument.attack,.001f,2);
        else if(key=="instrument.release") number(value,p.drawBrush.instrument.release,.01f,4);
        else if(key=="instrument.brightness") number(value,p.drawBrush.instrument.brightness,0,1);
        else if(key=="instrument.decay") number(value,p.drawBrush.instrument.decay,.02f,4);
        else if(key=="instrument.punch") number(value,p.drawBrush.instrument.punch,0,1);
        else if(key=="instrument.click") number(value,p.drawBrush.instrument.click,0,1);
        else if(key=="instrument.noise") number(value,p.drawBrush.instrument.noise,0,1);
        else if(key=="instrument.metal") number(value,p.drawBrush.instrument.metal,0,1);
        else if(key=="instrument.spread") number(value,p.drawBrush.instrument.spread,.002f,.04f);
        else if(key=="instrument.character") number(value,p.drawBrush.instrument.character,0,1);
        else if(key=="instrument.vibrato") number(value,p.drawBrush.instrument.vibrato,0,1);
        else if(key=="instrument.detune") number(value,p.drawBrush.instrument.detune,0,1);
        else if(key=="instrument.drive") number(value,p.drawBrush.instrument.drive,0,1);
        else if(key=="ui.suppress_mode_conversion_warning") boolean(value,p.suppressConversionWarning);
        else if(key=="ui.undo_steps") integer(value,p.undoSteps,EditHistory::minimumLimit,EditHistory::maximumLimit);
        else if(key=="ui.show_brush_panel") boolean(value,p.showBrushPanel);
        else if(key=="ui.show_waveform_panel") boolean(value,p.showWaveformPanel);
        else if(key=="ui.show_layers_panel") boolean(value,p.showLayersPanel);
        else if(key=="view.spectrum_mode") boolean(value,p.spectrumMode);
        else if(key=="view.instrument_mode") boolean(value,p.instrumentMode);
        else if(key=="view.show_spectrogram") boolean(value,p.showSpectrogram);
        else if(key=="draw.wave_r") number(value,p.drawBrush.wave.r,0,1);
        else if(key=="draw.wave_g") number(value,p.drawBrush.wave.g,0,1);
        else if(key=="draw.wave_b") number(value,p.drawBrush.wave.b,0,1);
        else if(key=="eraser.radius") number(value,p.eraserBrush.radius,.5f,512);
        else if(key=="eraser.softness") number(value,p.eraserBrush.softness,0,2);
        else if(key=="eraser.pressure_opacity") boolean(value,p.eraserBrush.pressureOpacity);
        else if(key=="active_eraser") boolean(value,p.eraseTool);
        else if(key=="active_select") boolean(value,p.selectTool);
        else if(key=="active_lasso") boolean(value,p.lassoTool);
        else if(key=="ui.show_tools_panel") boolean(value,p.showToolsPanel);
        else if(key=="ui.tools_edge") integer(value,p.toolsEdge,-1,3);
        else if(key=="ui.tools_x") number(value,p.toolsX,0,16384);
        else if(key=="ui.tools_y") number(value,p.toolsY,0,16384);
        else if(key.starts_with("hotkey.")) {
            if(key=="hotkey.lasso.key") lassoKeySeen=true;
            constexpr std::array names={"select","brush","erase","sample","lasso"};
            for(size_t i=0;i<names.size();++i) {
                if(key==std::string("hotkey.")+names[i]+".key") {
                    uint32_t parsed=0;if(parse(value,parsed) && parsed<=0x7fffffffu) p.toolHotkeys[i].key=parsed;
                }
                if(key==std::string("hotkey.")+names[i]+".modifiers") integer(value,p.toolHotkeys[i].modifiers,0,7);
            }
        }
        else if(key=="volume") number(value,p.volume,0,1);
        else if(key=="loop") boolean(value,p.loop);
        else if(key=="pitch_bottom") number(value,p.pitchBottom,0,Spectrogram::rows-1);
        else if(key=="pitch_zoom") number(value,p.pitchZoom,PitchViewport::minZoom,PitchViewport::spectrumMaxZoom);
        else if(key=="time_start") number(value,p.timeStart,TimeViewport::minStart,TimeViewport::maxStart);
        else if(key=="time_zoom") number(value,p.timeZoom,TimeViewport::minZoom,TimeViewport::maxZoom);
        else if(key=="tempo") number(value,p.tempo,MusicalGrid::minTempo,MusicalGrid::maxTempo);
        else if(key=="meter") integer(value,p.meter,0,int(MusicalGrid::meters.size())-1);
        else if(key=="window.width") integer(value,p.windowWidth,1024,16384);
        else if(key=="window.height") integer(value,p.windowHeight,720,16384);
        else if(key=="window.x") integer(value,p.windowX,-100000,100000);
        else if(key=="window.y") integer(value,p.windowY,-100000,100000);
        else if(key=="window.position") boolean(value,p.windowPosition);
        else if(key=="window.maximized") boolean(value,p.maximized);
    }
    if(!lassoKeySeen) for(size_t i=0;i<4;++i) if(p.toolHotkeys[i]==p.toolHotkeys[4]) p.toolHotkeys[i].key=0;
    if(p.drawBrush.wave.triangleDensity<0) p.drawBrush.wave.triangleDensity=-1;
    float waveTotal=p.drawBrush.wave.total();
    if(waveTotal<=0 || std::abs(waveTotal-1)>.000001f) p.drawBrush.wave=p.drawBrush.wave.normalized();
    if(p.spectrumMode) p.instrumentMode=false;
    PitchViewport view;view.linear=p.spectrumMode;view.zoom=std::clamp(p.pitchZoom,PitchViewport::minZoom,view.maximumZoom());view.bottom=p.pitchBottom;view.scroll(0);p.pitchBottom=view.bottom;p.pitchZoom=view.zoom;
    return p;
}
bool Preferences::save(const std::filesystem::path& path,std::string& error) const {
    error.clear();
    static std::atomic<unsigned> serial{0};
    auto temp=path;
    temp+=".tmp-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(serial++);
    std::ofstream out(temp,std::ios::trunc);
    out.imbue(std::locale::classic());out<<std::setprecision(std::numeric_limits<float>::max_digits10);
    out<<"# Spectral Sketchbook preferences. Canvas/audio data is not stored here.\nversion=1\n"
       <<"draw.radius="<<drawBrush.radius<<'\n'
       <<"audio.backend="<<audioBackend<<'\n'
       <<"picker.snap_nearest="<<pickerSnapNearest<<'\n'
       <<"picker.free_spin="<<pickerFreeSpin<<'\n'
       <<"picker.rotation="<<pickerRotation<<'\n'
       <<"draw.wave_triangle="<<drawBrush.wave.triangleDensity<<'\n'
       <<"ui.color_vision="<<int(colorVision)<<'\n'
       <<"draw.wave_left="<<drawBrush.wave.left<<'\n'<<"draw.wave_right="<<drawBrush.wave.right<<'\n'
       <<"draw.softness="<<drawBrush.softness<<'\n'
       <<"draw.pressure_opacity="<<drawBrush.pressureOpacity<<'\n'
       <<"draw.random_phase="<<drawBrush.randomPhase<<'\n'
       <<"instrument.preset="<<drawBrush.instrument.preset<<'\n'
       <<"instrument.attack="<<drawBrush.instrument.attack<<'\n'
       <<"instrument.release="<<drawBrush.instrument.release<<'\n'
       <<"instrument.brightness="<<drawBrush.instrument.brightness<<'\n'
       <<"instrument.decay="<<drawBrush.instrument.decay<<'\n'
       <<"instrument.punch="<<drawBrush.instrument.punch<<'\n'
       <<"instrument.click="<<drawBrush.instrument.click<<'\n'
       <<"instrument.noise="<<drawBrush.instrument.noise<<'\n'
       <<"instrument.metal="<<drawBrush.instrument.metal<<'\n'
       <<"instrument.spread="<<drawBrush.instrument.spread<<'\n'
       <<"instrument.character="<<drawBrush.instrument.character<<'\n'
       <<"instrument.vibrato="<<drawBrush.instrument.vibrato<<'\n'
       <<"instrument.detune="<<drawBrush.instrument.detune<<'\n'
       <<"instrument.drive="<<drawBrush.instrument.drive<<'\n'
       <<"ui.suppress_mode_conversion_warning="<<suppressConversionWarning<<'\n'
       <<"ui.undo_steps="<<undoSteps<<'\n'
       <<"ui.show_brush_panel="<<showBrushPanel<<'\n'
       <<"ui.show_waveform_panel="<<showWaveformPanel<<'\n'
       <<"ui.show_layers_panel="<<showLayersPanel<<'\n'
       <<"view.spectrum_mode="<<spectrumMode<<'\n'
       <<"view.instrument_mode="<<instrumentMode<<'\n'
       <<"view.show_spectrogram="<<showSpectrogram<<'\n'
       <<"draw.wave_r="<<drawBrush.wave.r<<'\n'<<"draw.wave_g="<<drawBrush.wave.g<<'\n'<<"draw.wave_b="<<drawBrush.wave.b<<'\n'
       <<"eraser.radius="<<eraserBrush.radius<<'\n'
       <<"eraser.softness="<<eraserBrush.softness<<'\n'
       <<"eraser.pressure_opacity="<<eraserBrush.pressureOpacity<<'\n'
       <<"active_eraser="<<eraseTool<<'\n'
       <<"active_select="<<selectTool<<'\n'
        <<"active_lasso="<<lassoTool<<'\n'
       <<"ui.show_tools_panel="<<showToolsPanel<<'\n'
       <<"ui.tools_edge="<<toolsEdge<<'\n'
       <<"ui.tools_x="<<toolsX<<'\n'<<"ui.tools_y="<<toolsY<<'\n'
       <<"volume="<<volume<<'\n'<<"loop="<<loop<<'\n'<<"pitch_bottom="<<pitchBottom<<'\n'
       <<"pitch_zoom="<<pitchZoom<<'\n'
       <<"time_start="<<timeStart<<'\n'
       <<"time_zoom="<<timeZoom<<'\n'
       <<"tempo="<<tempo<<'\n'<<"meter="<<meter<<'\n'
       <<"window.width="<<windowWidth<<'\n'<<"window.height="<<windowHeight<<'\n'
       <<"window.x="<<windowX<<'\n'<<"window.y="<<windowY<<'\n'
       <<"window.position="<<windowPosition<<'\n'<<"window.maximized="<<maximized<<'\n';
    constexpr std::array names={"select","brush","erase","sample","lasso"};
    for(size_t i=0;i<names.size();++i) out<<"hotkey."<<names[i]<<".key="<<toolHotkeys[i].key<<'\n'
        <<"hotkey."<<names[i]<<".modifiers="<<toolHotkeys[i].modifiers<<'\n';
    out<<"instrument.recording=";
    for(auto& c:recordingControls()) out<<' '<<drawBrush.instrument.*c.value;
    out<<'\n';
    out<<"instrument.choice="<<instrumentChoice<<'\n';
    for(auto& favorite:instrumentFavorites) out<<"instrument.favorite="<<favorite<<'\n';
    for(auto& patch:customInstruments) {
        auto& w=patch.wave;
        out<<"instrument.custom="<<std::quoted(patch.family)<<' '<<std::quoted(patch.name)<<' '<<patch.settings.preset
           <<' '<<w.r<<' '<<w.g<<' '<<w.b<<' '<<w.triangleDensity;
        for(auto& control:instrumentControls(patch.settings.preset)) out<<' '<<patch.settings.*control.value;
        for(auto& c:recordingControls()) out<<' '<<patch.settings.*c.value;
        out<<'\n';
    }
    out.close();
    bool ok=out.good();
    if(ok) {
#ifdef _WIN32
        ok=MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
#else
        std::error_code ec;std::filesystem::rename(temp,path,ec);ok=!ec;
#endif
    }
    if(!ok) {
        auto utf8=path.u8string();
        error="Could not save preferences to "+std::string(utf8.begin(),utf8.end());
        std::error_code ec;std::filesystem::remove(temp,ec);
    }
    return ok;
}
}
