#pragma once
#include <filesystem>
#include <string>
#include <array>
#include <cstdint>
#include "WaveMix.h"
#include "SoundPalette.h"
#include "PitchViewport.h"
#include "TimeViewport.h"
#include "EditHistory.h"
#include "Instrument.h"

namespace drawdaw {
struct ToolHotkey {
    uint32_t key=0;
    int modifiers=0; // Ctrl=1, Shift=2, Alt=4; independent of the window backend.
    bool operator==(const ToolHotkey&) const = default;
};
inline constexpr std::array<ToolHotkey,5> defaultToolHotkeys={ToolHotkey{'v',0},{'b',0},{'e',0},{0,0},{'s',0}};
struct Brush {
    float radius=14, softness=0.65f;
    bool erase=false, pressureOpacity=true;
    WaveMix wave;
    bool randomPhase=false;
    InstrumentSettings instrument;
    float opacity(float pressure) const {return pressureOpacity?pressure:1.0f;}
    float hardness() const {return 1-softness*.5f;}
    void setHardness(float value);
    bool operator==(const Brush&) const = default;
};
struct Preferences {
    int audioBackend=0; // Automatic; machine preference, never project data.
    ColorVision colorVision=ColorVision::Off;
    bool pickerSnapNearest=true,pickerFreeSpin=false;
    float pickerRotation=0;
    Brush drawBrush,eraserBrush{24,0.65f,true};
    bool eraseTool=false,loop=false,showSpectrogram=false,spectrumMode=false,suppressConversionWarning=false;
    bool instrumentMode=false;
    std::string instrumentChoice;
    std::vector<std::string> instrumentFavorites;
    std::vector<InstrumentPatch> customInstruments;
    bool selectTool=false,lassoTool=false,showToolsPanel=true;
    int toolsEdge=0;
    float toolsX=80,toolsY=80;
    std::array<ToolHotkey,5> toolHotkeys=defaultToolHotkeys;
    float volume=1,pitchBottom=PitchViewport::initialBottom,pitchZoom=PitchViewport::initialZoom;
    float timeStart=0,timeZoom=TimeViewport::initialZoom,tempo=90;
    int meter=2;
    int undoSteps=EditHistory::defaultLimit;
    bool showBrushPanel=true,showLayersPanel=true,showWaveformPanel=true;
    int windowWidth=1280,windowHeight=850,windowX=0,windowY=0;
    bool windowPosition=false,maximized=false;
    bool operator==(const Preferences&) const = default;
    static Preferences load(const std::filesystem::path& path);
    bool save(const std::filesystem::path& path,std::string& error) const;
};
}
