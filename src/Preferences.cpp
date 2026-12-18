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
    std::string line;
    while(std::getline(in,line)) {
        auto split=line.find('=');if(split==std::string::npos) continue;
        auto key=trim(std::string_view(line).substr(0,split));
        auto value=trim(std::string_view(line).substr(split+1));
        if(key=="draw.radius") number(value,p.drawBrush.radius,.5f,512);
        else if(key=="draw.softness") number(value,p.drawBrush.softness,0,2);
        else if(key=="draw.pressure_opacity") boolean(value,p.drawBrush.pressureOpacity);
        else if(key=="draw.wave_r") number(value,p.drawBrush.wave.r,0,1);
        else if(key=="draw.wave_g") number(value,p.drawBrush.wave.g,0,1);
        else if(key=="draw.wave_b") number(value,p.drawBrush.wave.b,0,1);
        else if(key=="eraser.radius") number(value,p.eraserBrush.radius,.5f,512);
        else if(key=="eraser.softness") number(value,p.eraserBrush.softness,0,2);
        else if(key=="eraser.pressure_opacity") boolean(value,p.eraserBrush.pressureOpacity);
        else if(key=="active_eraser") boolean(value,p.eraseTool);
        else if(key=="volume") number(value,p.volume,0,1);
        else if(key=="loop") boolean(value,p.loop);
        else if(key=="pitch_bottom") number(value,p.pitchBottom,0,Spectrogram::rows-1);
        else if(key=="pitch_zoom") number(value,p.pitchZoom,PitchViewport::minZoom,PitchViewport::maxZoom);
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
    float waveTotal=p.drawBrush.wave.r+p.drawBrush.wave.g+p.drawBrush.wave.b;
    if(waveTotal<=0 || std::abs(waveTotal-1)>.000001f) p.drawBrush.wave=p.drawBrush.wave.normalized();
    PitchViewport view;view.zoom=p.pitchZoom;view.bottom=p.pitchBottom;view.scroll(0);p.pitchBottom=view.bottom;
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
       <<"draw.softness="<<drawBrush.softness<<'\n'
       <<"draw.pressure_opacity="<<drawBrush.pressureOpacity<<'\n'
       <<"draw.wave_r="<<drawBrush.wave.r<<'\n'<<"draw.wave_g="<<drawBrush.wave.g<<'\n'<<"draw.wave_b="<<drawBrush.wave.b<<'\n'
       <<"eraser.radius="<<eraserBrush.radius<<'\n'
       <<"eraser.softness="<<eraserBrush.softness<<'\n'
       <<"eraser.pressure_opacity="<<eraserBrush.pressureOpacity<<'\n'
       <<"active_eraser="<<eraseTool<<'\n'
       <<"volume="<<volume<<'\n'<<"loop="<<loop<<'\n'<<"pitch_bottom="<<pitchBottom<<'\n'
       <<"pitch_zoom="<<pitchZoom<<'\n'
       <<"time_start="<<timeStart<<'\n'
       <<"time_zoom="<<timeZoom<<'\n'
       <<"tempo="<<tempo<<'\n'<<"meter="<<meter<<'\n'
       <<"window.width="<<windowWidth<<'\n'<<"window.height="<<windowHeight<<'\n'
       <<"window.x="<<windowX<<'\n'<<"window.y="<<windowY<<'\n'
       <<"window.position="<<windowPosition<<'\n'<<"window.maximized="<<maximized<<'\n';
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
