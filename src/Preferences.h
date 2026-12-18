#pragma once
#include <filesystem>
#include <string>
#include "WaveMix.h"
#include "PitchViewport.h"
#include "TimeViewport.h"

namespace drawdaw {
struct Brush {
    float radius=14, softness=0.65f;
    bool erase=false, pressureOpacity=true;
    WaveMix wave;
    float opacity(float pressure) const {return pressureOpacity?pressure:1.0f;}
    float hardness() const {return 1-softness*.5f;}
    void setHardness(float value);
    bool operator==(const Brush&) const = default;
};
struct Preferences {
    Brush drawBrush,eraserBrush{24,0.65f,true};
    bool eraseTool=false,loop=false;
    float volume=1,pitchBottom=PitchViewport::initialBottom,pitchZoom=PitchViewport::initialZoom;
    float timeStart=0,timeZoom=TimeViewport::initialZoom,tempo=90;
    int meter=2;
    int windowWidth=1280,windowHeight=850,windowX=0,windowY=0;
    bool windowPosition=false,maximized=false;
    bool operator==(const Preferences&) const = default;
    static Preferences load(const std::filesystem::path& path);
    bool save(const std::filesystem::path& path,std::string& error) const;
};
}
