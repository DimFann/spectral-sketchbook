#include "Preferences.h"
#include "PitchViewport.h"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
int main() {
    auto directory=std::filesystem::temp_directory_path()/
        ("drawdaw-preferences-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    check(std::filesystem::create_directory(directory),"Could not create temporary test directory");
    auto path=directory/std::filesystem::path(u8"preferences-\u00e9.ini");
    check(Preferences::load(path)==Preferences{},"Missing preferences must use defaults");
    Preferences prefs;prefs.suppressConversionWarning=true;prefs.showSpectrogram=true;prefs.drawBrush.randomPhase=true;
    prefs.audioBackend=3;
    check(prefs.toolHotkeys==defaultToolHotkeys && prefs.showToolsPanel && !prefs.selectTool,"Tools must start visible with default bindings and brush selected");
    prefs.toolHotkeys={ToolHotkey{'q',2},{'d',0},{'r',4},{'i',0},{'s',0}};
    prefs.selectTool=false;prefs.lassoTool=true;prefs.showToolsPanel=false;
    prefs.pickerSnapNearest=false;prefs.pickerFreeSpin=true;prefs.pickerRotation=5.375f;
    prefs.toolsEdge=3;prefs.toolsX=240;prefs.toolsY=180;
    check(prefs.pitchZoom==3 && prefs.timeZoom==.87f,"New sessions must use 3x canvas zoom and 0.87x horizontal scale");
    prefs.drawBrush.radius=31.75f;prefs.drawBrush.softness=.1357f;prefs.drawBrush.pressureOpacity=false;
    prefs.eraserBrush.radius=57;prefs.eraserBrush.softness=.978f;prefs.eraserBrush.pressureOpacity=true;
    prefs.eraseTool=true;prefs.volume=.12345678f;prefs.loop=true;prefs.pitchBottom=73.2f;
    prefs.timeZoom=2.75f;prefs.timeStart=-1.2f;prefs.pitchZoom=3.25f;prefs.pitchBottom=280;
    prefs.tempo=123.5f;prefs.meter=6;prefs.undoSteps=256;prefs.showBrushPanel=false;prefs.showLayersPanel=false;prefs.showWaveformPanel=false;
    prefs.drawBrush.wave={.2f,.2f,.4f,.25f,.75f,.2f};prefs.colorVision=ColorVision::Tritanopia;
    prefs.spectrumMode=true;prefs.pitchZoom=32;prefs.pitchBottom=8;
    prefs.windowWidth=1600;prefs.windowHeight=1000;prefs.windowX=-1500;prefs.windowY=100;
    prefs.windowPosition=true;prefs.maximized=true;
    std::string error;
    check(prefs.save(path,error),"Could not save preferences");
    check(Preferences::load(path)==prefs,"Preferences must survive exact round-trip including independent tools");
    prefs.eraserBrush.pressureOpacity=false;prefs.drawBrush.pressureOpacity=true;prefs.volume=.75f;
    prefs.drawBrush.radius=512;prefs.eraserBrush.radius=.5f;prefs.drawBrush.softness=2;
    check(prefs.save(path,error),"Atomic overwrite of existing preferences failed");
    check(Preferences::load(path)==prefs,"Replacement must restore the latest session settings");
    {std::ofstream out(path);out<<"draw.radius=999\neraser.radius=-100\ndraw.softness=nan\neraser.softness=inf\n"
        "volume=garbage\nloop=maybe\npitch_bottom=9999\nwindow.width=10\nwindow.height=0\n"
        "draw.pressure_opacity=0\nunknown.future.preference=123\ninvalid line\n";}
    auto safe=Preferences::load(path);
    check(safe.drawBrush.radius==512 && safe.eraserBrush.radius==.5f,"Tool sizes must clamp to valid ranges");
    check(safe.drawBrush.softness==.65f && safe.eraserBrush.softness==.65f,"Nonfinite values must use defaults");
    check(safe.volume==1 && !safe.loop && !safe.drawBrush.pressureOpacity,"Invalid values must not prevent valid preferences loading");
    check(safe.tempo==90 && safe.meter==2,"Missing musical grid settings must default to 4/4 at 90 BPM");
    check(safe.pitchBottom==(Spectrogram::rows-1)-(Spectrogram::rows-1)/PitchViewport::initialZoom && safe.windowWidth==1024 && safe.windowHeight==720,"View and window ranges must clamp");
    {std::ofstream out(path);out<<"pitch_bottom=9999\npitch_zoom=2\n";}
    auto zoomed=Preferences::load(path);
    check(zoomed.pitchZoom==2 && zoomed.pitchBottom==(Spectrogram::rows-1)/2.0f,"Pitch bounds must use the saved zoom regardless of key order");
    {std::ofstream out(path);out<<"pitch_zoom=nan\n";}
    check(Preferences::load(path).pitchZoom==PitchViewport::initialZoom,"Invalid pitch zoom must use the default");
    {std::ofstream out(path);out<<"tempo=9999\nmeter=-4\n";}
    auto timing=Preferences::load(path);
    check(timing.tempo==300 && timing.meter==0,"Musical grid preferences must clamp to supported values");
    check(safe.save(path,error),"Could not restore malformed-data test result");
    check(!prefs.save(directory/"missing"/"prefs.ini",error) && !error.empty(),"Save failure must report an error");
    check(Preferences::load(path)==safe,"A failed save must leave existing preferences intact");
    auto legacyHotkeys=directory/"legacy-hotkeys.ini";
    {std::ofstream file(legacyHotkeys);file<<"hotkey.brush.key=115\n";}
    auto migrated=Preferences::load(legacyHotkeys);
    check(migrated.toolHotkeys[4]==ToolHotkey{'s',0} && migrated.toolHotkeys[1].key==0,"The requested S shortcut must activate Lasso when migrating an older conflicting tool binding");
    std::filesystem::remove(legacyHotkeys);
    std::filesystem::remove(path);std::filesystem::remove(directory);
    std::cout<<"Preferences checks passed: round-trip, overwrite, Unicode path, missing/malformed data, clamping, failed save.\n";
}
