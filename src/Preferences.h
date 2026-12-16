#pragma once
#include <filesystem>
#include <string>

namespace drawdaw {
struct Brush {
    float radius=14, softness=0.65f;
    bool erase=false, pressureOpacity=true;
    float opacity(float pressure) const {return pressureOpacity?pressure:1.0f;}
    float hardness() const {return 1-softness*.5f;}
    void setHardness(float value);
    bool operator==(const Brush&) const = default;
};
struct Preferences {
    Brush drawBrush,eraserBrush{24,0.65f,true};
    bool eraseTool=false,loop=false;
    float volume=.65f,pitchBottom=0,pitchZoom=1,timeStart=0,timeZoom=1;
    int windowWidth=1280,windowHeight=850,windowX=0,windowY=0;
    bool windowPosition=false,maximized=false;
    bool operator==(const Preferences&) const = default;
    static Preferences load(const std::filesystem::path& path);
    bool save(const std::filesystem::path& path,std::string& error) const;
};
}
