#include "AudioEngine.h"
#include "EditHistory.h"
#include "PitchViewport.h"
#include "PenUiBridge.h"
#include "PenHistory.h"
#include "Preferences.h"
#include "TimeViewport.h"
#include "MusicalGrid.h"
#include "WaveOscillator.h"
#include "AudioFiles.h"
#include "BrushGesture.h"
#include "BrushShape.h"
#include "BrushPreview.h"
#include "CanvasSampling.h"
#include "CanvasRaster.h"
#include "ProjectIO.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
#include <future>
#include <fstream>
#include <array>
#include <functional>

using namespace drawdaw;
namespace {
constexpr ImU32 ink=IM_COL32(97,226,201,255), muted=IM_COL32(133,150,169,255);
enum class DocumentAction {None,New,Open,Exit};
std::filesystem::path filePath(const std::string& text) {return std::filesystem::path(std::u8string(text.begin(),text.end()));}
std::string fileText(const std::filesystem::path& path) {auto text=path.u8string();return {text.begin(),text.end()};}
struct Rect {
    ImVec2 min{},max{};
    float w() const {return max.x-min.x;} float h() const {return max.y-min.y;}
    bool contains(float x,float y) const {return x>=min.x && x<=max.x && y>=min.y && y<=max.y;}
};
std::string nearestNoteLabel(float row) {
    static const char* notes[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    int note=int(std::round(Spectrogram::midiForRow(std::clamp(row,0.0f,float(Spectrogram::rows-1)))));
    return std::string(notes[(note%12+12)%12])+std::to_string(int(std::floor(note/12.0))-1);
}
void drawCursorNote(ImVec2 tip,float radius,const Rect& canvas,const PitchViewport& view) {
    float row=view.rowAt(std::clamp((tip.y-canvas.min.y)/canvas.h(),0.0f,1.0f));
    char frequency[32];std::snprintf(frequency,sizeof(frequency)," / %.1f Hz",Spectrogram::frequency(row));
    std::string label=nearestNoteLabel(row)+frequency;
    ImVec2 size=ImGui::CalcTextSize(label.c_str());
    // Fit the text inside a large brush; keep small brush tips unobscured.
    bool inside=radius>=std::hypot(size.x,size.y)*.5f+5;
    ImVec2 pos{inside?tip.x-size.x*.5f:tip.x+radius+8,tip.y-size.y*.5f};
    if(!inside && pos.x+size.x>canvas.max.x-2) pos.x=tip.x-radius-8-size.x;
    pos.x=std::clamp(pos.x,canvas.min.x+2,canvas.max.x-size.x-2);
    pos.y=std::clamp(pos.y,canvas.min.y+2,canvas.max.y-size.y-2);
    auto* overlay=ImGui::GetForegroundDrawList();
    overlay->AddText(pos,IM_COL32(255,255,255,255),label.c_str());
}
// Pen and mouse are routed separately: SDL synthetic pen mouse events never paint.
struct PointerInput {
    EditHistory history;
    PitchViewport view;
    TimeViewport time;
    BrushGesture gesture;
    SDL_Keymod modifiers=SDL_KMOD_NONE;
    float x=0,y=0,pressure=0,lastX=0,lastY=0,lastPressure=0;
    bool pen=false,down=false,stroke=false,modified=false,captured=false;
    SDL_PenID activePen=0;
    Uint32 pendingNativePen=0,activeNativePen=0;
    bool spaceHeld=false,spaceDragged=false,panning=false,zooming=false;
    bool noteLocked=false;
    float lockedRow=0;
    float canvasY(const Rect& area) const {return noteLocked?area.min.y+view.normalizedY(lockedRow)*area.h():y;}
    void updateNoteLock(const Rect& area) {
        bool requested=(modifiers&SDL_KMOD_SHIFT) && !(modifiers&(SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_GUI)) &&
            !spaceHeld && !panning && !zooming && !gesture.active();
        if(!requested || area.h()<=0 || (!area.contains(x,y) && !captured && !stroke)) {noteLocked=false;return;}
        if(!noteLocked) {
            float row=view.rowAt((y-area.min.y)/area.h());
            lockedRow=Spectrogram::rowForMidi(std::clamp(std::round(Spectrogram::midiForRow(row)),
                std::ceil(Spectrogram::midiForRow(view.bottom)),std::floor(Spectrogram::midiForRow(view.top()))));
            noteLocked=true;
            // Engaging Shift mid-stroke starts a level segment at the snapped pitch.
            if(stroke) lastY=canvasY(area);
        }
    }
    float lastPanX=0,lastPanY=0;
    float zoomOriginX=0,zoomOrigin=1,zoomAnchorX=.5f,zoomAnchorY=.5f;
    void setCanvasZoom(float value,float playhead,float anchorY=.5f) {
        float previous=view.zoom;
        view.setZoom(value,anchorY);
        time.zoomAtPlayhead(time.zoom*view.zoom/previous,playhead);
    }
    void setCanvasZoomAtCursor(float value,float anchorX,float anchorY) {
        float previous=view.zoom;
        view.setZoom(value,anchorY);
        time.setZoom(time.zoom*view.zoom/previous,anchorX);
    }
    Uint64 lastLiveRender=0;
    void updateAudio(AudioEngine& audio,const Spectrogram& image) {
        Uint64 now=SDL_GetTicks();
        if(stroke && modified && now-lastLiveRender>=50) {
            audio.requestRender(image);lastLiveRender=now;modified=false;
        }
    }
    void finish(AudioEngine& audio,const Spectrogram& image) {
        if(history.commit(image)) audio.requestRender(image);
        stroke=false; modified=false;captured=false;panning=false;zooming=false;gesture.end();
    }
    void paint(Spectrogram& image,const Rect& area,const Brush& brush) {
        if(!down || !captured) return;
        float paintY=canvasY(area);
        if(!stroke) {
            if(!area.contains(x,paintY)) return;
            history.begin(image);
            lastX=x; lastY=paintY; lastPressure=pressure; stroke=true;
        }
        float dx=x-lastX,dy=paintY-lastY;
        int steps=std::max(1,int(std::ceil(std::sqrt(dx*dx+dy*dy)/std::max(1.0f,brush.radius*0.2f))));
        for(int i=1;i<=steps;++i) {
            float t=float(i)/steps;
            image.stamp(std::lerp(lastX,x,t)-area.min.x,std::lerp(lastY,paintY,t)-area.min.y,
                        area.w(),area.h(),brush.radius,brush.softness,brush.opacity(std::lerp(lastPressure,pressure,t)),brush.erase,view.bottom,view.top(),time.start,time.span(),brush.wave);
        }
        lastX=x;lastY=paintY;lastPressure=pressure;modified=true;
    }
    void event(const SDL_Event& e,Spectrogram& image,const Rect& area,Brush& brush,AudioEngine& audio) {
        bool move=false,release=false;
        switch(e.type) {
        case SDL_EVENT_PEN_PROXIMITY_IN:
            activePen=e.pproximity.which; pen=true; pressure=0; break;
        case SDL_EVENT_PEN_PROXIMITY_OUT:
            if(e.pproximity.which!=activePen) break;
            down=false;release=true;pen=false;activePen=0;activeNativePen=0;pressure=0;break;
        case SDL_EVENT_PEN_AXIS:
            if(activePen && activePen!=e.paxis.which) break;
            pen=true;activePen=e.paxis.which;x=e.paxis.x;y=e.paxis.y;
            if(e.paxis.axis==SDL_PEN_AXIS_PRESSURE) {pressure=std::clamp(e.paxis.value,0.0f,1.0f);move=true;}
            break;
        case SDL_EVENT_PEN_DOWN:
        case SDL_EVENT_PEN_UP:
            if(activePen && activePen!=e.ptouch.which) {
                if(e.type==SDL_EVENT_PEN_DOWN) pendingNativePen=0;
                break;
            }
            pen=true;activePen=e.ptouch.which;x=e.ptouch.x;y=e.ptouch.y;
            down=e.type==SDL_EVENT_PEN_DOWN;
            if(down) {activeNativePen=pendingNativePen;pendingNativePen=0;} else activeNativePen=0;
            captured=down && area.contains(x,y);move=down;release=!down;break;
        case SDL_EVENT_PEN_MOTION:
            if(activePen && activePen!=e.pmotion.which) break;
            pen=true;activePen=e.pmotion.which;x=e.pmotion.x;y=e.pmotion.y;move=true;break;
        case SDL_EVENT_MOUSE_MOTION:
            if(e.motion.which==SDL_PEN_MOUSEID || e.motion.which==SDL_TOUCH_MOUSEID || pen) break;
            x=e.motion.x;y=e.motion.y;pressure=1;move=true;break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if(e.button.which==SDL_PEN_MOUSEID || e.button.which==SDL_TOUCH_MOUSEID || pen || e.button.button!=SDL_BUTTON_LEFT) break;
            x=e.button.x;y=e.button.y;pressure=1;
            down=e.type==SDL_EVENT_MOUSE_BUTTON_DOWN;captured=down && area.contains(x,y);move=down;release=!down;break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            down=false;release=true;pen=false;activePen=0;activeNativePen=0;pendingNativePen=0;spaceHeld=false;modifiers=SDL_KMOD_NONE;break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            modifiers=e.key.mod;
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            modifiers=SDL_GetModState();break;
        case SDL_EVENT_MOUSE_WHEEL:
            if(area.contains(x,y) && !down) {
                if(SDL_GetModState()&SDL_KMOD_SHIFT) time.scroll(-e.wheel.y*time.span()/8);
                else view.scroll(e.wheel.y*12);
                time.scroll(e.wheel.x*time.span()/8);
            }
            break;
        default:break;
        }
        if(spaceHeld && (modifiers&SDL_KMOD_CTRL)) spaceDragged=true;
        updateNoteLock(area);
        BrushDrag requested=(!spaceHeld && (modifiers&SDL_KMOD_ALT))?((modifiers&SDL_KMOD_CTRL)?BrushDrag::Size:BrushDrag::Hardness):BrushDrag::None;
        if(gesture.active() && requested!=gesture.mode) finish(audio,image);
        if(!gesture.active() && down && (captured || stroke) && requested!=BrushDrag::None && area.contains(x,y)) {
            finish(audio,image);gesture.begin(requested,x,y,brush);
        }
        if(gesture.active()) {
            if(move) gesture.update(x,y,brush);
            if(release) finish(audio,image);
            return;
        }
        if(move && down && captured && spaceHeld && !stroke && !panning && !zooming) {
            zooming=(modifiers&SDL_KMOD_CTRL)!=0;panning=!zooming;
            captured=false;lastPanX=x;lastPanY=y;spaceDragged=true;
            zoomOriginX=x;zoomOrigin=view.zoom;
            zoomAnchorX=std::clamp((x-area.min.x)/area.w(),0.0f,1.0f);
            zoomAnchorY=std::clamp((y-area.min.y)/area.h(),0.0f,1.0f);
        }
        if(move && zooming && down) setCanvasZoomAtCursor(zoomOrigin*std::exp2(std::clamp((x-zoomOriginX)/200.0f,-16.0f,16.0f)),zoomAnchorX,zoomAnchorY);
        else if(move && panning && down) {view.pan(y-lastPanY,area.h());time.pan(x-lastPanX,area.w());lastPanX=x;lastPanY=y;}
        else if(move) paint(image,area,brush);
        if(release) finish(audio,image);
    }
    void historySamples(const std::vector<PenHistory::Sample>& samples,Spectrogram& image,const Rect& area,Brush& brush,AudioEngine& audio) {
        if(!activePen || !down) return;
        for(const auto& sample:samples) {
            SDL_Event e{};
            if(sample.hasPressure) {
                e.type=SDL_EVENT_PEN_AXIS;e.paxis.which=activePen;e.paxis.axis=SDL_PEN_AXIS_PRESSURE;
                e.paxis.x=sample.x;e.paxis.y=sample.y;e.paxis.value=sample.pressure;
            } else {
                e.type=SDL_EVENT_PEN_MOTION;e.pmotion.which=activePen;e.pmotion.x=sample.x;e.pmotion.y=sample.y;
            }
            event(e,image,area,brush,audio);
        }
    }
    void historyPacket(const PenHistory::Packet& packet,bool enabled,Spectrogram& image,const Rect& area,Brush& brush,AudioEngine& audio) {
        if(packet.down) pendingNativePen=packet.pointer;
        else if(enabled && packet.pointer==activeNativePen && activeNativePen)
            historySamples(packet.samples,image,area,brush,audio);
    }
};
ImU32 canvasColor(float v,WaveMix mix,float baseline=0) {
    v=std::clamp(v,0.0f,1.0f);
    auto rgb=mix.display();float original=std::min(v,baseline),painted=v-original;
    return IM_COL32(int(14*(1-v)+180*original+255*painted*rgb.r),
                    int(21*(1-v)+180*original+255*painted*rgb.g),
                    int(33*(1-v)+180*original+255*painted*rgb.b),255);
}
ImU32 color(float v,WaveMix mix={}) {return canvasColor(v,mix);}
bool drawWavePicker(WaveMix& selected,Rect& picker,Rect& waveform) {
    bool changed=false;ImGui::BeginGroup();
    ImVec2 origin=ImGui::GetCursorScreenPos();
    ImVec2 red{origin.x+72,origin.y+20},blue{origin.x+12,origin.y+117},green{origin.x+132,origin.y+117};
    ImGui::InvisibleButton("Waveform color",{145,142});
    picker={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
    if(ImGui::IsItemActive() && ImGui::IsMouseDown(0)) {
        auto p=ImGui::GetIO().MousePos;
        selected=WaveMix::triangle(std::clamp((p.x-blue.x)/120,0.0f,1.0f),std::clamp((p.y-red.y)/97,0.0f,1.0f));
        ImVec2 cyan{(blue.x+green.x)*.5f,blue.y};
        auto nearPoint=[&](ImVec2 point) {return std::hypot(p.x-point.x,p.y-point.y)<=6;};
        if(nearPoint(red) || (p.y<red.y && std::abs(p.x-red.x)<25)) selected={1,0,0};
        else if(nearPoint(blue)) selected={0,0,1};
        else if(nearPoint(green)) selected={0,1,0};
        else if(nearPoint(cyan)) selected={0,.5f,.5f};
        else if(p.y>blue.y+2) selected=p.x<origin.x+35?WaveMix{0,0,1}:p.x>origin.x+103?WaveMix{0,1,0}:WaveMix{0,.5f,.5f};
        changed=true;
    }
    if(ImGui::IsItemHovered()) ImGui::SetTooltip("Red: sawtooth / Green: square / Blue: sine\nCyan midpoint: triangle. Drag to blend timbres.\nPressure and opacity control volume separately.");
    auto* dl=ImGui::GetWindowDrawList();
    auto vertex=[&](WaveMix mix) {return ImVec2{red.x*mix.r+green.x*mix.g+blue.x*mix.b,red.y*mix.r+green.y*mix.g+blue.y*mix.b};};
    auto tri=[&](WaveMix a,WaveMix b,WaveMix c) {
        auto uv=ImGui::GetFontTexUvWhitePixel();
        dl->PrimReserve(3,3);
        auto index=dl->_VtxCurrentIdx;
        dl->PrimWriteIdx(ImDrawIdx(index));dl->PrimWriteIdx(ImDrawIdx(index+1));dl->PrimWriteIdx(ImDrawIdx(index+2));
        dl->PrimWriteVtx(vertex(a),uv,color(1,a));dl->PrimWriteVtx(vertex(b),uv,color(1,b));dl->PrimWriteVtx(vertex(c),uv,color(1,c));
    };
    constexpr int divisions=24;
    auto mixAt=[](int i,int j) {float r=float(i)/divisions,g=float(j)/divisions;return WaveMix{r,g,std::max(0.0f,1-r-g)};};
    for(int i=0;i<divisions;++i) for(int j=0;j<divisions-i;++j) {
        tri(mixAt(i,j),mixAt(i+1,j),mixAt(i,j+1));
        if(i+j+1<divisions) tri(mixAt(i+1,j),mixAt(i+1,j+1),mixAt(i,j+1));
    }
    dl->AddTriangle(red,blue,green,IM_COL32(180,195,210,255),1);
    auto marker=vertex(selected.normalized());
    dl->AddCircle(marker,5,IM_COL32(0,0,0,255),24,3);dl->AddCircle(marker,5,IM_COL32(255,255,255,255),24,1.5f);
    dl->AddText({red.x-10,origin.y+1},IM_COL32(255,155,155,255),"Saw");
    dl->AddText(ImGui::GetFont(),11,{origin.x+1,origin.y+123},IM_COL32(145,175,255,255),"Sine");
    dl->AddText(ImGui::GetFont(),11,{origin.x+45,origin.y+123},IM_COL32(150,255,255,255),"Triangle");
    dl->AddText(ImGui::GetFont(),11,{origin.x+110,origin.y+123},IM_COL32(150,255,160,255),"Square");
    ImGui::SameLine();ImVec2 chart=ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("Wave shape",{125,142});
    waveform={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
    auto weights=selected.weights();
    const char* name=weights.saw>.999f?"Sawtooth":weights.square>.999f?"Square":weights.sine>.999f?"Sine":weights.triangle>.999f?"Triangle":"Blend";
    dl->AddText(chart,muted,name);
    ImVec2 graphMin{chart.x,chart.y+22},graphMax{chart.x+122,chart.y+110};
    dl->AddRectFilled(graphMin,graphMax,IM_COL32(9,15,24,255),4);
    dl->AddRect(graphMin,graphMax,IM_COL32(94,128,150,180),4);
    float middle=(graphMin.y+graphMax.y)*.5f;
    dl->AddLine({graphMin.x,middle},{graphMax.x,middle},IM_COL32(100,120,140,90));
    std::array<float,241> samples;float peak=.01f;
    const auto& bank=WaveOscillator::instance();int level=WaveOscillator::levelFor(220);
    for(int i=0;i<=240;++i) {
        float phase=std::fmod(float(i)/120,1.0f);
        samples[i]=bank.sample(selected,phase,std::sin(2*std::numbers::pi_v<float>*phase),level);
        peak=std::max(peak,std::abs(samples[i]));
    }
    for(int i=1;i<=240;++i) dl->AddLine(
        {graphMin.x+3+116*float(i-1)/240,middle-samples[i-1]/peak*35},
        {graphMin.x+3+116*float(i)/240,middle-samples[i]/peak*35},IM_COL32(240,245,250,255),1.5f);
    char ratios[48];auto n=selected.normalized();std::snprintf(ratios,sizeof(ratios),"R %.0f G %.0f B %.0f",n.r*100,n.g*100,n.b*100);
    dl->AddText({chart.x,chart.y+123},muted,ratios);
    ImGui::EndGroup();return changed;
}
void theme() {
    ImGui::StyleColorsDark();
    auto& s=ImGui::GetStyle();
    s.WindowRounding=0;s.FrameRounding=5;s.GrabRounding=5;s.FramePadding={10,7};s.ItemSpacing={12,10};
    s.Colors[ImGuiCol_WindowBg]={0.055f,0.073f,0.105f,1};
    s.Colors[ImGuiCol_FrameBg]={0.11f,0.15f,0.20f,1};
    s.Colors[ImGuiCol_Button]={0.13f,0.23f,0.28f,1};
    s.Colors[ImGuiCol_ButtonHovered]={0.17f,0.37f,0.40f,1};
    s.Colors[ImGuiCol_SliderGrab]={0.38f,0.87f,0.77f,1};
    s.Colors[ImGuiCol_CheckMark]={0.38f,0.87f,0.77f,1};
}
int run(bool smoke,bool performance=false) {
    SDL_SetHint(SDL_HINT_PEN_MOUSE_EVENTS,"0"); // PenUiBridge owns pen-to-UI routing.
    SDL_SetHint(SDL_HINT_PEN_TOUCH_EVENTS,"0");
    if(!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_AUDIO)) {SDL_Log("%s",SDL_GetError());return 1;}
    SDL_SetEventEnabled(SDL_EVENT_DROP_FILE,true);
    std::filesystem::path preferencesPath;
    if(!smoke && !performance) {
        if(char* directory=SDL_GetPrefPath("SpectralSketchbook","SpectralSketchbook")) {
            std::string_view utf8(directory);
            preferencesPath=std::filesystem::path(std::u8string(utf8.begin(),utf8.end()))/"preferences.ini";
            SDL_free(directory);
        } else SDL_Log("Preference storage unavailable: %s",SDL_GetError());
    }
    Preferences savedPreferences=preferencesPath.empty()?Preferences{}:Preferences::load(preferencesPath);
    if(smoke) {savedPreferences.pitchZoom=1;savedPreferences.pitchBottom=0;savedPreferences.timeZoom=1;}
    if(!preferencesPath.empty() && !std::filesystem::exists(preferencesPath)) {
        if(char* legacyDirectory=SDL_GetPrefPath("DrawDAW","Demo")) {
            auto legacy=filePath(legacyDirectory)/"preferences.ini";SDL_free(legacyDirectory);
            if(std::filesystem::exists(legacy)) {savedPreferences=Preferences::load(legacy);std::string error;savedPreferences.save(preferencesPath,error);}
        }
    }
    SDL_Window* window=SDL_CreateWindow("Spectral Sketchbook",savedPreferences.windowWidth,savedPreferences.windowHeight,SDL_WINDOW_RESIZABLE);
    if(!window) {SDL_Log("%s",SDL_GetError());SDL_Quit();return 1;}
    SDL_SetWindowMinimumSize(window,1024,720);
    if(savedPreferences.windowPosition) {
        int count=0;SDL_DisplayID* displays=SDL_GetDisplays(&count);
        for(int i=0;displays && i<count;++i) {
            SDL_Rect bounds{};
            if(SDL_GetDisplayUsableBounds(displays[i],&bounds) &&
               savedPreferences.windowX+64>bounds.x && savedPreferences.windowX<bounds.x+bounds.w-64 &&
               savedPreferences.windowY>=bounds.y && savedPreferences.windowY<bounds.y+bounds.h-32) {
                SDL_SetWindowPosition(window,savedPreferences.windowX,savedPreferences.windowY);break;
            }
        }
        SDL_free(displays);
    }
    if(savedPreferences.maximized) SDL_MaximizeWindow(window);
    SDL_Renderer* renderer=SDL_CreateRenderer(window,nullptr);
    if(!renderer) {SDL_Log("%s",SDL_GetError());SDL_DestroyWindow(window);SDL_Quit();return 1;}
    SDL_SetRenderVSync(renderer,1);
    IMGUI_CHECKVERSION();ImGui::CreateContext();theme();
    ImGui::GetIO().Fonts->AddFontDefault();
    ImFontConfig smallConfig;smallConfig.SizePixels=10;smallConfig.OversampleH=2;smallConfig.OversampleV=2;
    ImFont* smallAxisFont=ImGui::GetIO().Fonts->AddFontDefault(&smallConfig);
    ImGui::GetIO().IniFilename=nullptr;
    ImGui_ImplSDL3_InitForSDLRenderer(window,renderer);ImGui_ImplSDLRenderer3_Init(renderer);
    SDL_Texture* texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,Spectrogram::columns,Spectrogram::rows);
    if(!texture) {SDL_Log("%s",SDL_GetError());return 1;}
    SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_LINEAR);
    int result=0;
    {
    Spectrogram image; AudioEngine audio;
    Brush drawBrush=savedPreferences.drawBrush,eraserBrush=savedPreferences.eraserBrush;
    bool eraseTool=savedPreferences.eraseTool;
    audio.gain=savedPreferences.volume;audio.loop=savedPreferences.loop;
    MusicalGrid musicalGrid;musicalGrid.tempo=savedPreferences.tempo;musicalGrid.meter=savedPreferences.meter;
    float tempoDraft=musicalGrid.tempo;
    auto activeBrush=[&]() -> Brush& {return eraseTool?eraserBrush:drawBrush;};
    PointerInput pointer;PenUiBridge penUi;PenHistory penHistory(window);Rect canvas;
    pointer.view.bottom=savedPreferences.pitchBottom;
    pointer.view.zoom=savedPreferences.pitchZoom;
    pointer.time.start=savedPreferences.timeStart;
    pointer.time.zoom=savedPreferences.timeZoom;
    Preferences observedPreferences=savedPreferences;
    Uint64 preferencesChangedAt=0,lastSaveAttempt=0;
    auto capturePreferences=[&]() {
        Preferences next=observedPreferences;
        next.drawBrush=drawBrush;next.eraserBrush=eraserBrush;next.eraseTool=eraseTool;
        next.volume=audio.gain;next.loop=audio.loop;next.pitchBottom=pointer.view.bottom;
        next.pitchZoom=pointer.view.zoom;
        next.timeStart=pointer.time.start;
        next.timeZoom=pointer.time.zoom;
        next.tempo=musicalGrid.tempo;next.meter=musicalGrid.meter;
        auto flags=SDL_GetWindowFlags(window);
        if(!(flags&SDL_WINDOW_MINIMIZED)) next.maximized=(flags&SDL_WINDOW_MAXIMIZED)!=0;
        if(!(flags&(SDL_WINDOW_MAXIMIZED|SDL_WINDOW_MINIMIZED))) {
            SDL_GetWindowSize(window,&next.windowWidth,&next.windowHeight);
            next.windowPosition=SDL_GetWindowPosition(window,&next.windowX,&next.windowY);
        }
        return next;
    };
    Rect radiusControl,pressureControl,centerControl,defaultScaleControl,volumeControl,importCancelControl,zoomControl,zoomResetControl,canvasZoomControl,unsavedCancelControl;
    Rect meterControl,tempoControl,tempoInputControl,rulerControl,timeViewControl,seekControl,playbackControl,canvasResetControl;
    Rect colorPickerControl,waveformControl;
    std::array<Rect,MusicalGrid::meters.size()> meterOptions;
    std::vector<float> smokePainted;
    std::vector<float> smokeGestureImage;Brush smokeGestureBrush;
    bool smokePlayback=false,smokePlaybackStarted=false,smokeDefaultScaleVerified=false;
    unsigned smokeRenderCount=0;
    CanvasRaster canvasRaster;
    BrushPreview cursorPreview;
    Uint64 performanceStart=SDL_GetTicksNS(),rasterNs=0;
    bool running=true;int frames=0;std::string status="Draw a sound. Press Space to listen.";
    SDL_Process* encoder=nullptr;
    FilePicker picker;std::future<ImportResult> importJob;
    std::shared_ptr<ImportControl> importControl;
    std::string importName;bool resumeAfterImport=false,importIsProject=false,exitAfterImport=false;
    std::filesystem::path projectFile;
    Spectrogram savedImage=image;
    DocumentAction pendingAction=DocumentAction::None;
    std::string pendingOpenPath,titleCache;
    bool saveThenContinue=false;
    int smokeProjectStage=0,smokeProjectFrame=0;
    bool smokeProjectVerified=false;
    std::optional<Spectrogram> smokeProjectImage;
    bool draggingFile=false,dropSelected=false;
    bool smokeDropStarted=false,smokeDropVerified=false;
    bool smokeCancelVerified=false,smokeImportCaptured=false;
    int smokeCancelStage=0,smokeCancelFrame=0;
    std::optional<Spectrogram> smokeBeforeCancel;
    Brush smokeBeforeCancelBrush;
    std::optional<Spectrogram> smokeBeforeDrop;
    std::optional<Spectrogram> smokeBeforeTimbre,smokeColored;
    auto startImport=[&](const std::string& path,bool project=false) {
        if(!project && !isAudioImportPath(path)) {status="Drop an MP3, WAV, or .ssk project file.";return false;}
        if(importJob.valid() || picker.busy() || encoder) {status="A file operation is already in progress. Try again when it finishes.";return false;}
        pointer.finish(audio,image);status="Importing audio into editable spectrogram...";
        pointer.down=false;pointer.pen=false;pointer.activePen=0;pointer.spaceHeld=false;
        pointer.modifiers=SDL_KMOD_NONE;
        resumeAfterImport=audio.playing;if(resumeAfterImport) audio.toggle();
        importControl=std::make_shared<ImportControl>();importName=path;importIsProject=project;
        // Copy the path now: SDL owns drop.data only for the current event.
        importJob=std::async(std::launch::async,project?openProjectAudio:importAudio,std::string(path),importControl);return true;
    };
    auto dirty=[&] {return image!=savedImage;};
    std::function<void()> applyPending;
    auto saveNow=[&](std::filesystem::path path) {
        if(!path.has_extension()) path+=".ssk";
        std::string error;
        if(!saveProject(path,image,error)) {status="Save failed: "+error;saveThenContinue=false;pendingAction=DocumentAction::None;return;}
        projectFile=path;savedImage=image;status="Project saved.";
        if(saveThenContinue) {saveThenContinue=false;applyPending();}
    };
    auto saveDocument=[&](bool as) {
        if(importJob.valid() || picker.busy()) return;
        pointer.finish(audio,image);
        if(as || projectFile.empty()) picker.show(window,FileAction::SaveProject);
        else saveNow(projectFile);
    };
    applyPending=[&] {
        auto action=pendingAction;auto path=pendingOpenPath;
        pendingAction=DocumentAction::None;pendingOpenPath.clear();saveThenContinue=false;
        if(action==DocumentAction::New) {
            pointer.finish(audio,image);image=Spectrogram{};pointer.history=EditHistory{};
            audio.installImport(std::vector<float>(Spectrogram::sampleCount,0));pointer.time.start=0;
            projectFile.clear();savedImage=image;status="New project.";
        } else if(action==DocumentAction::Open) {
            if(path.empty()) picker.show(window,FileAction::OpenProject);
            else startImport(path,true);
        } else if(action==DocumentAction::Exit) running=false;
    };
    auto requestAction=[&](DocumentAction action,std::string path=std::string{}) {
        if(picker.busy() || (encoder && action!=DocumentAction::Exit) || pendingAction!=DocumentAction::None) return;
        pointer.finish(audio,image);pendingAction=action;pendingOpenPath=std::move(path);
        if(!dirty()) applyPending();
    };
    std::filesystem::path encoderTemp;
    auto exportAudio=[&](const FileChoice& choice) {
        std::u8string utf8(choice.path.begin(),choice.path.end());std::filesystem::path output(utf8);
        bool mp3=choice.action==FileAction::ExportMp3;
        if(!output.has_extension()) output+=mp3?".mp3":".wav";
        if(!mp3) {status=audio.exportWav(output)?"WAV exported.":"Could not write WAV to selected location.";return;}
        encoderTemp=std::filesystem::temp_directory_path()/("spectral-sketchbook-export-"+std::to_string(SDL_GetTicksNS())+".wav");
        if(!audio.exportWav(encoderTemp)) {status="Could not create temporary WAV for MP3 export.";return;}
        auto inBytes=encoderTemp.u8string(),outBytes=output.u8string();
        std::string input(inBytes.begin(),inBytes.end()),destination(outBytes.begin(),outBytes.end());
        std::string sampleRate=std::to_string(Spectrogram::sampleRate);
        const char* args[]={"ffmpeg","-nostdin","-y","-loglevel","error","-i",input.c_str(),"-ar",sampleRate.c_str(),"-codec:a","libmp3lame","-b:a","320k",destination.c_str(),nullptr};
        encoder=SDL_CreateProcess(args,false);
        status=encoder?"Encoding MP3 at 320 kbps...":"MP3 export needs FFmpeg on PATH.";
        if(!encoder) {std::error_code ec;std::filesystem::remove(encoderTemp,ec);encoderTemp.clear();}
    };
    auto shortcut=[&](const SDL_Event& e) {
        if(e.type==SDL_EVENT_KEY_UP && e.key.key==SDLK_SPACE && pointer.spaceHeld) {
            pointer.spaceHeld=false;
            if(!pointer.spaceDragged) audio.toggle();
            pointer.finish(audio,image);
            return;
        }
        if(e.type!=SDL_EVENT_KEY_DOWN || e.key.repeat) return;
        auto mod=e.key.mod;
        if(mod & (SDL_KMOD_ALT|SDL_KMOD_GUI)) return;
        if(mod&SDL_KMOD_CTRL) {
            if(e.key.key==SDLK_S) {saveDocument((mod&SDL_KMOD_SHIFT)!=0);return;}
            if(e.key.key==SDLK_N) {requestAction(DocumentAction::New);return;}
            if(e.key.key==SDLK_O) {requestAction(DocumentAction::Open);return;}
        }
        if(ImGui::GetIO().WantTextInput) return;
        if(e.key.key==SDLK_ESCAPE) {
            pointer.finish(audio,image);pointer.view.setZoom(1);
            return;
        }
        if(e.key.key==SDLK_SPACE) {
            pointer.finish(audio,image);pointer.spaceHeld=true;pointer.spaceDragged=(mod&SDL_KMOD_CTRL)!=0;
            return;
        }
        if((mod & SDL_KMOD_CTRL) && (e.key.key==SDLK_Z || e.key.key==SDLK_Y)) {
            // End a held stroke so Undo cannot be overwritten by its next motion.
            pointer.finish(audio,image);
            bool changed=e.key.key==SDLK_Z?pointer.history.undo(image):pointer.history.redo(image);
            if(changed) audio.requestRender(image);
        } else if(!(mod & SDL_KMOD_CTRL)) {
            if(e.key.key==SDLK_B || e.key.key==SDLK_E) {
                pointer.finish(audio,image);
                eraseTool=e.key.key==SDLK_E;
            }
        }
    };
    auto dispatch=[&](const SDL_Event& e) {
        PenHistory::Packet penPacket;
        if(penHistory.take(e,penPacket)) {
            pointer.historyPacket(penPacket,!importJob.valid() && pendingAction==DocumentAction::None && !picker.busy(),
                                  image,canvas,activeBrush(),audio);
            return;
        }
        if(e.type>=SDL_EVENT_DROP_FILE && e.type<=SDL_EVENT_DROP_POSITION) {
            if(importJob.valid() || pendingAction!=DocumentAction::None || picker.busy()) {if(e.type==SDL_EVENT_DROP_COMPLETE) draggingFile=false;return;}
            if(e.drop.windowID && e.drop.windowID!=SDL_GetWindowID(window)) return;
            if(e.type==SDL_EVENT_DROP_BEGIN) {draggingFile=true;dropSelected=false;}
            else if(e.type==SDL_EVENT_DROP_POSITION) draggingFile=true;
            else if(e.type==SDL_EVENT_DROP_FILE && e.drop.data && !dropSelected) {
                if(isProjectPath(e.drop.data)) {requestAction(DocumentAction::Open,e.drop.data);dropSelected=true;}
                else dropSelected=startImport(e.drop.data);
            }
            else if(e.type==SDL_EVENT_DROP_COMPLETE) {draggingFile=false;dropSelected=false;}
            return;
        }
        // Reserve Space for canvas panning/tap playback, avoiding focused-widget activation.
        if(!((e.type==SDL_EVENT_KEY_DOWN || e.type==SDL_EVENT_KEY_UP) && e.key.key==SDLK_SPACE && !ImGui::GetIO().WantTextInput)) penUi.process(e);
        if(importJob.valid()) {
            if(e.type==SDL_EVENT_KEY_DOWN && e.key.key==SDLK_ESCAPE && !e.key.repeat) importControl->cancelRequested=true;
            return;
        }
        if(pendingAction!=DocumentAction::None || picker.busy()) return;
        shortcut(e);pointer.event(e,image,canvas,activeBrush(),audio);
    };
    if(performance) {
        image.enableColor();
        for(int row=380;row<460;++row) for(int x=40;x<340;++x) {
            image.energy[size_t(row)*image.width+x]=.4f;
            image.timbre[size_t(row)*image.width+x]={0,.2f,.2f};
        }
        audio.requestRender(image);
    }
    while(running) {
        if(smoke && frames==1) {
            {
                PointerInput input;Spectrogram curved;Brush tool;tool.radius=3;tool.softness=0;
                Rect area{{0,0},{383,288}};
                SDL_Event down{};down.type=SDL_EVENT_PEN_DOWN;down.ptouch.which=999;
                down.ptouch.x=40;down.ptouch.y=200;input.pressure=.5f;
                input.historyPacket({42,true,{}},true,curved,area,tool,audio);
                input.event(down,curved,area,tool,audio);
                input.historyPacket({43,false,{{120,70,.9f,true}}},true,curved,area,tool,audio);
                if(input.x!=40 || input.y!=200) {SDL_Log("Foreign pen history was not ignored");result=3;running=false;}
                input.historyPacket({42,false,{{120,70,.7f,true},{200,200,.4f,true},{210,190,0,false}}},true,curved,area,tool,audio);
                if(curved.at(120,int(std::round(input.view.rowAt(70.0f/288))))<.69f || curved.at(120,int(std::round(input.view.rowAt(200.0f/288))))>0 || input.x!=210 || std::abs(input.pressure-.4f)>.001f) {
                    SDL_Log("Coalesced pen history routing failed");result=3;running=false;
                }
            }
            // Exercise the real input router with synthetic native pen events.
            SDL_Event test{};
            test.type=SDL_EVENT_PEN_AXIS;test.paxis.which=1;test.paxis.axis=SDL_PEN_AXIS_PRESSURE;
            test.paxis.value=.2f;test.paxis.x=canvas.min.x+80;test.paxis.y=canvas.min.y+canvas.h()*2/3;
            pointer.event(test,image,canvas,activeBrush(),audio);
            float sx=test.paxis.x,sy=test.paxis.y;
            test={};test.type=SDL_EVENT_PEN_DOWN;test.ptouch.which=1;test.ptouch.x=sx;test.ptouch.y=sy;
            pointer.event(test,image,canvas,activeBrush(),audio);
            for(int i=1;i<=60;++i) {
                test={};test.type=SDL_EVENT_PEN_AXIS;test.paxis.which=1;test.paxis.axis=SDL_PEN_AXIS_PRESSURE;
                test.paxis.value=.2f+.6f*i/60;test.paxis.x=sx+canvas.w()*.7f*i/60;
                test.paxis.y=sy-std::sin(i/60.0f*3.14159f)*canvas.h()/3;
                pointer.event(test,image,canvas,activeBrush(),audio);
            }
            float ex=test.paxis.x,ey=test.paxis.y;
            // The synthetic mouse counterpart must not replace pressure with 100%.
            test={};test.type=SDL_EVENT_MOUSE_BUTTON_DOWN;test.button.which=SDL_PEN_MOUSEID;
            test.button.button=SDL_BUTTON_LEFT;test.button.x=ex;test.button.y=ey;
            pointer.event(test,image,canvas,activeBrush(),audio);
            test={};test.type=SDL_EVENT_PEN_UP;test.ptouch.which=1;test.ptouch.x=ex;test.ptouch.y=ey;
            pointer.event(test,image,canvas,activeBrush(),audio);
            float peak=*std::max_element(image.energy.begin(),image.energy.end());
            if(peak<.7f || peak>.801f) {SDL_Log("Pen pressure routing failed: %f",peak);result=3;running=false;}
            auto painted=image.energy;
            auto key=[&](SDL_Keycode code,SDL_Keymod mods=SDL_KMOD_NONE) {
                SDL_Event k{};k.type=SDL_EVENT_KEY_DOWN;k.key.key=code;k.key.mod=mods;shortcut(k);
            };
            key(SDLK_E);
            bool toolsOk=eraseTool && activeBrush().erase;
            activeBrush().radius=37;activeBrush().softness=.2f;activeBrush().pressureOpacity=false;
            key(SDLK_B);
            toolsOk=toolsOk && !eraseTool && activeBrush().radius==14 && activeBrush().softness==.65f && activeBrush().pressureOpacity;
            key(SDLK_E);
            toolsOk=toolsOk && activeBrush().radius==37 && activeBrush().softness==.2f && !activeBrush().pressureOpacity;
            key(SDLK_B);key(SDLK_Z,SDL_KMOD_CTRL);
            bool undoOk=std::all_of(image.energy.begin(),image.energy.end(),[](float v){return v==0;});
            key(SDLK_Y,SDL_KMOD_CTRL);
            if(!toolsOk || !undoOk || image.energy!=painted) {
                SDL_Log("Shortcut/history smoke check failed");result=4;running=false;
            }
            // Check low-pressure drawing and erasing through the actual stamp router.
            for(bool erase:{false,true}) for(bool usePressure:{false,true}) {
                Spectrogram probe;
                if(erase) std::fill(probe.energy.begin(),probe.energy.end(),1.0f);
                PointerInput input;
                input.down=true;input.captured=true;input.pressure=.25f;
                input.x=(canvas.min.x+canvas.max.x)/2;input.y=(canvas.min.y+canvas.max.y)/2;
                Brush tool{14,0,erase,usePressure};
                input.paint(probe,canvas,tool);
                float actual=erase?*std::min_element(probe.energy.begin(),probe.energy.end()):*std::max_element(probe.energy.begin(),probe.energy.end());
                float expected=erase?(usePressure?.75f:0.0f):(usePressure?.25f:1.0f);
                if(std::abs(actual-expected)>.0001f) {SDL_Log("Pressure opacity smoke check failed");result=5;running=false;}
            }
            audio.loop=true;
            smokePainted=image.energy;smokePlayback=true;
        }
        if(smoke && frames>=2 && !smokePlaybackStarted && !audio.rendering && audio.contentDuration()>0) {
            if(!audio.playing) audio.toggle();smokePlaybackStarted=true;
        }
        if(smoke && frames>=9 && frames<=174) {
            // Multi-frame pen interactions exercise actual ImGui widgets, not just routing.
            SDL_Event t{};
            auto penEvent=[&](SDL_EventType type,float x,float y) {
                SDL_Event p{};p.type=type;
                if(type==SDL_EVENT_PEN_MOTION) {p.pmotion.which=777;p.pmotion.windowID=SDL_GetWindowID(window);p.pmotion.x=x;p.pmotion.y=y;}
                else {p.ptouch.which=777;p.ptouch.windowID=SDL_GetWindowID(window);p.ptouch.x=x;p.ptouch.y=y;}
                dispatch(p);
            };
            auto space=[&](bool held) {SDL_Event k{};k.type=held?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;k.key.key=SDLK_SPACE;dispatch(k);};
            auto mouse=[&](SDL_EventType type,float y,float x=-1) {
                if(x<0) x=canvas.min.x+250;
                SDL_Event m{};m.type=type;
                if(type==SDL_EVENT_MOUSE_MOTION) {m.motion.windowID=SDL_GetWindowID(window);m.motion.x=x;m.motion.y=y;}
                else {m.button.windowID=SDL_GetWindowID(window);m.button.button=SDL_BUTTON_LEFT;m.button.x=x;m.button.y=y;}
                dispatch(m);
            };
            auto verify=[&](bool ok,const char* message) {if(!ok) {SDL_Log("%s",message);result=6;running=false;}};
            float py=(pressureControl.min.y+pressureControl.max.y)/2;
            float ry=(radiusControl.min.y+radiusControl.max.y)/2;
            float cy=(canvas.min.y+canvas.max.y)/2;
            if(frames==9) {
                t.type=SDL_EVENT_PEN_PROXIMITY_OUT;t.pproximity.which=1;dispatch(t);
                penEvent(SDL_EVENT_PEN_MOTION,pressureControl.min.x+12,py);
                penEvent(SDL_EVENT_PEN_DOWN,pressureControl.min.x+12,py);
            }
            if(frames==12) {
                penEvent(SDL_EVENT_PEN_UP,pressureControl.min.x+12,py);
                t.type=SDL_EVENT_PEN_PROXIMITY_OUT;t.pproximity.which=777;dispatch(t);
            }
            if(frames==16) {
                verify(!drawBrush.pressureOpacity,"Native pen checkbox did not toggle");
                penEvent(SDL_EVENT_PEN_DOWN,radiusControl.min.x+25,ry);
            }
            if(frames==18 || frames==22) penEvent(SDL_EVENT_PEN_MOTION,radiusControl.min.x+150,ry);
            if(frames==24) penEvent(SDL_EVENT_PEN_UP,radiusControl.min.x+150,ry);
            if(frames==28) {
                pointer.view.setZoom(2);pointer.view.scroll(-10000);
                verify(drawBrush.radius>48,"Native pen slider did not retain its drag position");
                verify(image.energy==smokePainted,"Pen widget gestures modified the canvas");
                space(true);penEvent(SDL_EVENT_PEN_DOWN,canvas.min.x+250,cy);
            }
            if(frames==29) penEvent(SDL_EVENT_PEN_MOTION,canvas.min.x+250,cy+80);
            if(frames==30) {penEvent(SDL_EVENT_PEN_UP,canvas.min.x+250,cy+80);space(false);}
            if(frames==32) {
                verify(pointer.view.bottom>0 && audio.playing==smokePlayback,"Pen pan failed or toggled playback");
                t.type=SDL_EVENT_PEN_PROXIMITY_OUT;t.pproximity.which=777;dispatch(t);
                space(true);mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,cy);
            }
            if(frames==33) mouse(SDL_EVENT_MOUSE_MOTION,cy-40);
            if(frames==34) {mouse(SDL_EVENT_MOUSE_BUTTON_UP,cy-40);space(false);}
            if(frames==36) {
                verify(pointer.view.bottom>0 && pointer.view.bottom<80/canvas.h()*pointer.view.span(),"Mouse pan did not move the viewport");
                verify(image.energy==smokePainted && audio.playing==smokePlayback,"Panning painted audio or toggled transport");
                t.type=SDL_EVENT_MOUSE_WHEEL;t.wheel.y=100;dispatch(t);
                verify(pointer.view.top()==Spectrogram::rows-1,"Wheel did not reach Nyquist");
            }
            float centerX=(centerControl.min.x+centerControl.max.x)/2;
            float centerY=(centerControl.min.y+centerControl.max.y)/2;
            if(frames==37) penEvent(SDL_EVENT_PEN_DOWN,centerX,centerY);
            if(frames==39) penEvent(SDL_EVENT_PEN_UP,centerX,centerY);
            if(frames==42) {
                verify(pointer.view.bottom==0,"Native pen Center button did not reset the viewport");
                t.type=SDL_EVENT_PEN_PROXIMITY_OUT;t.pproximity.which=777;dispatch(t);
                drawBrush.radius=14;drawBrush.pressureOpacity=true;
            }
            if(frames==43) {smokeRenderCount=audio.renderedCount();mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,cy);}
            if(frames==44) mouse(SDL_EVENT_MOUSE_MOTION,cy-20);
            if(frames==51) {
                Uint64 deadline=SDL_GetTicks()+4000;
                while(audio.renderedCount()==smokeRenderCount && SDL_GetTicks()<deadline) SDL_Delay(2);
                verify(pointer.stroke && audio.renderedCount()>smokeRenderCount,"Active stroke did not update playback before release");
                verify(audio.playing==smokePlayback && image.energy!=smokePainted,"Live drawing stopped playback or did not paint");
            }
            if(frames==52) mouse(SDL_EVENT_MOUSE_BUTTON_UP,cy-20);
            float volumeY=(volumeControl.min.y+volumeControl.max.y)/2;
            if(frames==54) penEvent(SDL_EVENT_PEN_DOWN,volumeControl.min.x+20,volumeY);
            if(frames==56) penEvent(SDL_EVENT_PEN_MOTION,volumeControl.min.x+120,volumeY);
            if(frames==58) penEvent(SDL_EVENT_PEN_UP,volumeControl.min.x+120,volumeY);
            if(frames==62) {
                verify(audio.gain>.7f && audio.playing==smokePlayback,"Pen volume adjustment failed during playback");
                t.type=SDL_EVENT_PEN_PROXIMITY_OUT;t.pproximity.which=777;dispatch(t);audio.gain=1;
            }
            auto modifiers=[&](SDL_Keymod mod,bool held) {
                SDL_Event k{};k.type=held?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;k.key.key=SDLK_LALT;k.key.mod=mod;dispatch(k);
            };
            float gx=canvas.min.x+300;
            if(frames==65) {
                smokeGestureImage=image.energy;smokeGestureBrush=drawBrush;
                modifiers(SDL_KMOD_CTRL|SDL_KMOD_ALT,true);penEvent(SDL_EVENT_PEN_DOWN,gx,cy);
            }
            if(frames==66) penEvent(SDL_EVENT_PEN_MOTION,gx+6,cy+8);
            if(frames==68) {
                verify(pointer.gesture.active() && drawBrush.radius==5,"Ctrl+Alt pen drag did not map ten pixels to ten pixels diameter");
                penEvent(SDL_EVENT_PEN_MOTION,gx+120,cy+160);
                verify(drawBrush.radius==100,"Resize preview did not track the larger drag");
            }
            if(frames==70) penEvent(SDL_EVENT_PEN_UP,gx+6,cy+8);
            if(frames==71) modifiers(SDL_KMOD_NONE,false);
            if(frames==73) {modifiers(SDL_KMOD_ALT,true);penEvent(SDL_EVENT_PEN_DOWN,gx,cy);}
            if(frames==74) penEvent(SDL_EVENT_PEN_MOTION,gx-40,cy+40);
            if(frames==75) verify(drawBrush.hardness()<smokeGestureBrush.hardness(),"Alt left/down did not reduce hardness");
            if(frames==76) penEvent(SDL_EVENT_PEN_MOTION,gx+40,cy-40);
            if(frames==77) verify(drawBrush.hardness()>smokeGestureBrush.hardness(),"Alt right/up did not increase hardness");
            if(frames==78) penEvent(SDL_EVENT_PEN_UP,gx+40,cy-40);
            if(frames==79) modifiers(SDL_KMOD_NONE,false);
            if(frames==81) {
                verify(image.energy==smokeGestureImage && !pointer.gesture.active(),"Brush adjustment painted the canvas or stayed active");
                drawBrush=smokeGestureBrush;
                t.type=SDL_EVENT_PEN_PROXIMITY_OUT;t.pproximity.which=777;dispatch(t);
            }
            float zy=(zoomControl.min.y+zoomControl.max.y)/2;
            if(frames==82) penEvent(SDL_EVENT_PEN_DOWN,zoomControl.min.x+170,zy);
            if(frames==83) penEvent(SDL_EVENT_PEN_MOTION,zoomControl.min.x+180,zy);
            if(frames==84) penEvent(SDL_EVENT_PEN_UP,zoomControl.min.x+180,zy);
            if(frames==87) verify(pointer.time.zoom>1 && image.energy==smokeGestureImage && audio.playing==smokePlayback,
                                 "Horizontal zoom did not magnify the view or changed content/playback");
            float resetX=(zoomResetControl.min.x+zoomResetControl.max.x)/2;
            float resetY=(zoomResetControl.min.y+zoomResetControl.max.y)/2;
            if(frames==89) penEvent(SDL_EVENT_PEN_DOWN,resetX,resetY);
            if(frames==91) penEvent(SDL_EVENT_PEN_UP,resetX,resetY);
            if(frames==94) {
                verify(pointer.time.zoom==1 && pointer.time.span()==2,"Horizontal 1x reset did not restore the original scale");
                t.type=SDL_EVENT_PEN_PROXIMITY_OUT;t.pproximity.which=777;dispatch(t);
                auto canvasKey=[&](SDL_Keycode key,bool down,SDL_Keymod mod) {
                    SDL_Event k{};k.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;k.key.key=key;k.key.mod=mod;dispatch(k);
                };
                canvasKey(SDLK_SPACE,true,SDL_KMOD_CTRL);
                canvasKey(SDLK_SPACE,false,SDL_KMOD_CTRL);
                verify(audio.playing==smokePlayback,"Ctrl+Space tap must not toggle playback");
                float anchorX=.4f,anchorY=.5f;
                float zx=canvas.min.x+canvas.w()*anchorX;
                float timeAnchor=pointer.time.timeAt(anchorX),pitchAnchor=pointer.view.rowAt(anchorY);
                canvasKey(SDLK_SPACE,true,SDL_KMOD_CTRL);
                mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,cy,zx);
                mouse(SDL_EVENT_MOUSE_MOTION,cy+20,zx+200);
                verify(pointer.zooming && pointer.view.zoom==2 && pointer.time.zoom==2,"Ctrl+Space mouse drag must zoom both axes");
                verify(std::abs(pointer.time.timeAt(anchorX)-timeAnchor)<.0001f &&
                       std::abs(pointer.view.rowAt(anchorY)-pitchAnchor)<.0001f,"Canvas gesture must anchor time and pitch to the initial cursor position");
                mouse(SDL_EVENT_MOUSE_MOTION,cy-20,zx);
                verify(pointer.view.zoom==1 && pointer.time.zoom==1,"Dragging left must reverse canvas zoom");
                canvasKey(SDLK_SPACE,false,SDL_KMOD_NONE);
                mouse(SDL_EVENT_MOUSE_MOTION,cy,zx+30);
                mouse(SDL_EVENT_MOUSE_BUTTON_UP,cy,zx+30);
                verify(!pointer.zooming && image.energy==smokeGestureImage && audio.playing==smokePlayback,
                       "Releasing zoom keys during a drag must not paint or toggle playback");
                // Pen follows the same shortcut; focus loss must end the gesture.
                canvasKey(SDLK_SPACE,true,SDL_KMOD_CTRL);
                penEvent(SDL_EVENT_PEN_DOWN,zx,cy);penEvent(SDL_EVENT_PEN_MOTION,zx+200,cy);
                verify(pointer.zooming && pointer.view.zoom==2,"Ctrl+Space pen drag must zoom");
                t.type=SDL_EVENT_WINDOW_FOCUS_LOST;dispatch(t);
                verify(!pointer.zooming && !pointer.spaceHeld && !pointer.down,"Focus loss must cancel canvas zoom");
                canvasKey(SDLK_ESCAPE,true,SDL_KMOD_NONE);
                canvasKey(SDLK_ESCAPE,false,SDL_KMOD_NONE);
                verify(pointer.view.zoom==1 && pointer.time.zoom==2,"Escape must reset vertical zoom without changing horizontal zoom");
                pointer.view.reset();pointer.time=TimeViewport{};
                // Compare wobbly Shift drags with unconstrained, perfectly level strokes.
                AudioEngine snapAudio;
                Rect snapArea{{0,0},{600,400}};
                for(float scale:{1.0f,2.3f}) for(bool usePen:{false,true}) for(bool erase:{false,true}) {
                    PointerInput snapped,straight;
                    snapped.view.zoom=straight.view.zoom=scale;
                    snapped.view.bottom=straight.view.bottom=53;
                    Spectrogram actual,expected;
                    if(erase) {std::fill(actual.energy.begin(),actual.energy.end(),.75f);expected=actual;}
                    Brush snapBrush;snapBrush.radius=8;snapBrush.pressureOpacity=false;snapBrush.erase=erase;
                    auto sendPointer=[&](PointerInput& input,Spectrogram& target,int phase,float px,float py) {
                        SDL_Event event{};
                        if(usePen) {
                            event.type=phase==0?SDL_EVENT_PEN_MOTION:phase==1?SDL_EVENT_PEN_DOWN:SDL_EVENT_PEN_UP;
                            if(phase==0) {event.pmotion.which=888;event.pmotion.x=px;event.pmotion.y=py;}
                            else {event.ptouch.which=888;event.ptouch.x=px;event.ptouch.y=py;}
                        } else {
                            event.type=phase==0?SDL_EVENT_MOUSE_MOTION:phase==1?SDL_EVENT_MOUSE_BUTTON_DOWN:SDL_EVENT_MOUSE_BUTTON_UP;
                            if(phase==0) {event.motion.x=px;event.motion.y=py;}
                            else {event.button.button=SDL_BUTTON_LEFT;event.button.x=px;event.button.y=py;}
                        }
                        input.event(event,target,snapArea,snapBrush,snapAudio);
                    };
                    sendPointer(snapped,actual,0,100,180);
                    SDL_Event shift{};shift.type=SDL_EVENT_KEY_DOWN;shift.key.key=SDLK_LSHIFT;shift.key.mod=SDL_KMOD_SHIFT;
                    snapped.event(shift,actual,snapArea,snapBrush,snapAudio);
                    float row=Spectrogram::rowForMidi(std::round(Spectrogram::midiForRow(straight.view.rowAt(.45f))));
                    float level=straight.view.normalizedY(row)*400;
                    verify(snapped.noteLocked && snapped.lockedRow==row,"Shift must snap hover to the nearest note");
                    sendPointer(snapped,actual,1,100,180);sendPointer(straight,expected,1,100,level);
                    sendPointer(snapped,actual,0,180,120);sendPointer(straight,expected,0,180,level);
                    sendPointer(snapped,actual,0,300,300);sendPointer(straight,expected,0,300,level);
                    verify(actual==expected && std::abs(snapped.lastY-level)<.0001f,
                           "Shift mouse/pen drawing and erasing must match a straight note-aligned stroke at every zoom");
                    shift.type=SDL_EVENT_KEY_UP;shift.key.mod=SDL_KMOD_NONE;
                    snapped.event(shift,actual,snapArea,snapBrush,snapAudio);
                    sendPointer(snapped,actual,0,310,280);
                    verify(!snapped.noteLocked && snapped.lastY==280,"Releasing Shift mid-stroke must resume free drawing");
                    sendPointer(snapped,actual,2,310,280);sendPointer(straight,expected,2,300,level);
                    shift.type=SDL_EVENT_KEY_DOWN;shift.key.mod=SDL_KMOD_SHIFT;
                    snapped.event(shift,actual,snapArea,snapBrush,snapAudio);
                    SDL_Event lost{};lost.type=SDL_EVENT_WINDOW_FOCUS_LOST;
                    snapped.event(lost,actual,snapArea,snapBrush,snapAudio);
                    verify(!snapped.noteLocked,"Focus loss must release the note lock");
                }
            }
            float czy=(canvasZoomControl.min.y+canvasZoomControl.max.y)/2;
            if(frames==96) penEvent(SDL_EVENT_PEN_DOWN,canvasZoomControl.min.x+145,czy);
            if(frames==98) penEvent(SDL_EVENT_PEN_MOTION,canvasZoomControl.min.x+155,czy);
            if(frames==99) penEvent(SDL_EVENT_PEN_UP,canvasZoomControl.min.x+155,czy);
            if(frames==102) {
                verify(pointer.view.zoom>1 && std::abs(pointer.time.zoom-pointer.view.zoom)<.0001f,
                       "Canvas zoom slider must scale time and note spacing together");
                verify(image.energy==smokeGestureImage && audio.playing==smokePlayback,"Canvas zoom slider must preserve audio and playback");
                t.type=SDL_EVENT_PEN_PROXIMITY_OUT;t.pproximity.which=777;dispatch(t);
                pointer.view.reset();pointer.time=TimeViewport{};
            }
            if(frames==103) {
                mouse(SDL_EVENT_MOUSE_MOTION,cy+2);
                SDL_Event shift{};shift.type=SDL_EVENT_KEY_DOWN;shift.key.key=SDLK_LSHIFT;shift.key.mod=SDL_KMOD_SHIFT;dispatch(shift);
                float lockedY=pointer.canvasY(canvas);
                mouse(SDL_EVENT_MOUSE_MOTION,cy+65,canvas.min.x+350);
                verify(pointer.noteLocked && pointer.canvasY(canvas)==lockedY,"Shift cursor must stay on its note while hovering");
            }
            if(frames==105) {
                SDL_Event shift{};shift.type=SDL_EVENT_KEY_UP;shift.key.key=SDLK_LSHIFT;dispatch(shift);
                verify(!pointer.noteLocked,"Shift release must unlock the cursor");
                verify(canvasResetControl.max.y<canvas.min.y && zoomControl.max.y<canvas.min.y && canvasZoomControl.max.y<canvas.min.y,
                       "Reset and zoom controls must be above the canvas");
                verify(meterControl.max.y<canvas.min.y && tempoControl.max.y<canvas.min.y && tempoInputControl.max.y<canvas.min.y,
                       "Meter and tempo controls must be above the canvas");
                verify(rulerControl.max.y<timeViewControl.min.y && timeViewControl.max.y<seekControl.min.y && seekControl.max.y<playbackControl.min.y,
                       "Timeline, time-view slider, playback slider, and playback buttons must appear in that order");
            }
            auto tapPen=[&](const Rect& control,bool down) {
                penEvent(down?SDL_EVENT_PEN_DOWN:SDL_EVENT_PEN_UP,(control.min.x+control.max.x)*.5f,(control.min.y+control.max.y)*.5f);
            };
            if(frames==108) tapPen(meterControl,true);
            if(frames==109) tapPen(meterControl,false);
            if(frames==111) tapPen(meterOptions[1],true);
            if(frames==112) tapPen(meterOptions[1],false);
            if(frames==115) verify(musicalGrid.meter==1,"Meter dropdown must select 3/4 with native pen input");
            float ty=(tempoControl.min.y+tempoControl.max.y)*.5f;
            if(frames==116) penEvent(SDL_EVENT_PEN_DOWN,tempoControl.min.x+80,ty);
            if(frames==118) penEvent(SDL_EVENT_PEN_MOTION,tempoControl.min.x+140,ty);
            if(frames==119) penEvent(SDL_EVENT_PEN_UP,tempoControl.min.x+140,ty);
            if(frames==121) verify(musicalGrid.tempo>150,"Tempo slider must adjust BPM");
            if(frames==123) tapPen(tempoInputControl,true);
            if(frames==124) tapPen(tempoInputControl,false);
            if(frames==126) {
                SDL_Event text{};text.type=SDL_EVENT_TEXT_INPUT;text.text.windowID=SDL_GetWindowID(window);text.text.text="123.5";dispatch(text);
            }
            if(frames==127 || frames==128) {
                SDL_Event enter{};enter.type=frames==127?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;
                enter.key.windowID=SDL_GetWindowID(window);enter.key.key=SDLK_RETURN;enter.key.scancode=SDL_SCANCODE_RETURN;dispatch(enter);
            }
            if(frames==130) {
                verify(musicalGrid.tempo==123.5f,"Tempo textbox must accept a typed BPM value");
                verify(image.energy==smokeGestureImage && audio.playing==smokePlayback,"Meter and tempo edits must preserve content and playback");
                musicalGrid=MusicalGrid{};tempoDraft=musicalGrid.tempo;
                pointer.time.setZoom(.5f);
                t.type=SDL_EVENT_PEN_PROXIMITY_OUT;t.pproximity.which=777;dispatch(t);
            }
            if(frames==133) pointer.time.setZoom(1);
            if(frames==132) SDL_SetWindowSize(window,1024,720);
            auto pickWave=[&](float x,float y,bool down) {
                penEvent(down?SDL_EVENT_PEN_DOWN:SDL_EVENT_PEN_UP,colorPickerControl.min.x+x,colorPickerControl.min.y+y);
            };
            auto useMouse=[&] {
                t.type=SDL_EVENT_PEN_PROXIMITY_OUT;t.pproximity.which=777;dispatch(t);
                mouse(SDL_EVENT_MOUSE_MOTION,canvas.max.y-40,canvas.min.x+340);
            };
            if(frames==135) pickWave(72,117,true);
            if(frames==136) pickWave(72,117,false);
            if(frames==138) {
                verify(drawBrush.wave.weights().triangle>.99f,"Cyan picker midpoint must select triangle timbre");
                verify(colorPickerControl.max.y<canvas.min.y && waveformControl.max.y<canvas.min.y && waveformControl.max.x<=1024,
                       "Picker and waveform preview must fit the top-right header at minimum width");
                smokeBeforeTimbre=image;useMouse();
            }
            if(frames==139) mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,canvas.max.y-40,canvas.min.x+140);
            if(frames==140) mouse(SDL_EVENT_MOUSE_MOTION,canvas.max.y-40,canvas.min.x+340);
            if(frames==141) mouse(SDL_EVENT_MOUSE_BUTTON_UP,canvas.max.y-40,canvas.min.x+340);
            auto paintedMix=[&] {
                float col=pointer.time.timeAt(240/canvas.w())*Spectrogram::columnsPerSecond;
                int row=int(std::round(pointer.view.rowAt((canvas.h()-40)/canvas.h())));
                return image.sampleColor(col,row).weights();
            };
            if(frames==144) {
                verify(paintedMix().triangle>.99f,"Actual brush input must paint the selected triangle color");
                verify(smokeBeforeTimbre && pointer.history.undo(image) && image==*smokeBeforeTimbre && pointer.history.redo(image),
                       "Undo/redo must restore the entire colored stroke");
                smokeColored=image;audio.requestRender(image);
            }
            if(frames==145) pickWave(72,20,true);
            if(frames==146) pickWave(72,20,false);
            if(frames==148) {
                verify(drawBrush.wave.weights().saw>.99f && smokeColored && image==*smokeColored,"Selecting a new timbre must leave existing canvas data unchanged");
                useMouse();
            }
            if(frames==150) mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,canvas.max.y-40,canvas.min.x+140);
            if(frames==151) mouse(SDL_EVENT_MOUSE_MOTION,canvas.max.y-40,canvas.min.x+340);
            if(frames==152) mouse(SDL_EVENT_MOUSE_BUTTON_UP,canvas.max.y-40,canvas.min.x+340);
            if(frames==154) {
                auto mix=paintedMix();
                verify(mix.saw>.47f && mix.saw<.53f && mix.triangle>.47f && mix.triangle<.53f,
                       "Overlaid red/cyan strokes must blend their stored timbre at constant amplitude");
                smokeColored=image;
            }
            if(frames==155) pickWave(12,117,true);
            if(frames==156) pickWave(12,117,false);
            if(frames==158) {verify(drawBrush.wave.weights().sine>.99f,"Blue picker corner must select sine");useMouse();}
            if(frames==160) pickWave(132,117,true);
            if(frames==161) pickWave(132,117,false);
            if(frames==162) {verify(drawBrush.wave.weights().square>.99f,"Green picker corner must select square");useMouse();}
            if(frames==164) pickWave(72,117,true);
            if(frames==165) pickWave(72,117,false);
            if(frames==166) {
                verify(smokeColored && image==*smokeColored && audio.playing==smokePlayback,"Picker editing must not paint or stop playback");
                useMouse();
            }
            float defaultX=(defaultScaleControl.min.x+defaultScaleControl.max.x)/2;
            float defaultY=(defaultScaleControl.min.y+defaultScaleControl.max.y)/2;
            if(frames==168) penEvent(SDL_EVENT_PEN_DOWN,defaultX,defaultY);
            if(frames==170) penEvent(SDL_EVENT_PEN_UP,defaultX,defaultY);
            if(frames==172) {
                verify(pointer.view.zoom==PitchViewport::initialZoom && pointer.time.zoom==TimeViewport::initialZoom,
                       "Default scale button must restore 3x canvas zoom and 0.87x horizontal scale");
                pointer.time.start=-pointer.time.span()*.25f;
                smokeDefaultScaleVerified=true;
            }

        }
        SDL_Event e;
        if(smoke && frames>=175 && !smokeDropStarted && !audio.rendering) {
            smokeDropStarted=true;smokeBeforeDrop=image;
            if(!audio.exportWav("smoke-drop.wav")) {result=7;running=false;}
            else {
                SDL_Event drop{};drop.type=SDL_EVENT_DROP_BEGIN;drop.drop.windowID=SDL_GetWindowID(window);dispatch(drop);
                drop.type=SDL_EVENT_DROP_FILE;drop.drop.data="ignored.txt";dispatch(drop);
                drop.drop.data="smoke-drop.wav";dispatch(drop);
                drop.drop.data="second.wav";dispatch(drop); // Additional files in one drop are ignored.
                drop.type=SDL_EVENT_DROP_COMPLETE;drop.drop.data=nullptr;dispatch(drop);
            }
        }
        while(SDL_PollEvent(&e)) {
            if(e.type==SDL_EVENT_QUIT) {
                if(smoke) running=false;
                else if(importJob.valid()) {importControl->cancelRequested=true;exitAfterImport=true;}
                else requestAction(DocumentAction::Exit);
            }
            dispatch(e);
        }
        if(smoke && smokeDropVerified && !audio.rendering && frames>=90 && !smokeCancelStage) {
            std::ifstream in("smoke-drop.wav",std::ios::binary);std::array<char,44> header{};in.read(header.data(),44);
            std::vector<char> data((std::istreambuf_iterator<char>(in)),{});
            auto u32=[&](int offset,uint32_t value) {for(int i=0;i<4;++i) header[offset+i]=char(value>>(8*i));};
            u32(4,uint32_t(data.size()*20+36));u32(40,uint32_t(data.size()*20));
            std::ofstream out("smoke-cancel.wav",std::ios::binary);out.write(header.data(),44);
            for(int i=0;i<20;++i) out.write(data.data(),std::streamsize(data.size()));out.close();
            smokeBeforeCancel=image;smokeBeforeCancelBrush=drawBrush;
            audio.loop=true;if(!audio.playing) audio.toggle();
            startImport("smoke-cancel.wav");smokeCancelStage=1;smokeCancelFrame=frames;
            // Editor shortcuts and canvas contact must be ignored during the modal import.
            SDL_Event blocked{};blocked.type=SDL_EVENT_KEY_DOWN;blocked.key.key=SDLK_Z;blocked.key.mod=SDL_KMOD_CTRL;dispatch(blocked);
            blocked={};blocked.type=SDL_EVENT_PEN_DOWN;blocked.ptouch.which=777;blocked.ptouch.windowID=SDL_GetWindowID(window);
            blocked.ptouch.x=canvas.min.x+200;blocked.ptouch.y=canvas.min.y+100;dispatch(blocked);
            blocked.type=SDL_EVENT_PEN_UP;dispatch(blocked);
        }
        if(smoke && smokeCancelStage==1 && frames>=smokeCancelFrame+3 && importJob.valid() && importCancelControl.w()>0) {
            SDL_Event tap{};tap.type=SDL_EVENT_PEN_DOWN;tap.ptouch.which=777;tap.ptouch.windowID=SDL_GetWindowID(window);
            tap.ptouch.x=(importCancelControl.min.x+importCancelControl.max.x)/2;
            tap.ptouch.y=(importCancelControl.min.y+importCancelControl.max.y)/2;dispatch(tap);
            smokeCancelStage=2;smokeCancelFrame=frames;
        } else if(smoke && smokeCancelStage==2 && frames>=smokeCancelFrame+2 && importJob.valid()) {
            SDL_Event tap{};tap.type=SDL_EVENT_PEN_UP;tap.ptouch.which=777;tap.ptouch.windowID=SDL_GetWindowID(window);
            tap.ptouch.x=(importCancelControl.min.x+importCancelControl.max.x)/2;
            tap.ptouch.y=(importCancelControl.min.y+importCancelControl.max.y)/2;dispatch(tap);smokeCancelStage=3;
        }
        if(smoke && smokeCancelVerified && !audio.rendering && frames>=120 && !smokeProjectStage) {
            SDL_Event out{};out.type=SDL_EVENT_PEN_PROXIMITY_OUT;out.pproximity.which=777;dispatch(out);
            SDL_Event mouse{};mouse.type=SDL_EVENT_MOUSE_MOTION;mouse.motion.windowID=SDL_GetWindowID(window);
            mouse.motion.x=canvas.min.x+250;mouse.motion.y=canvas.min.y+150;dispatch(mouse);
            saveNow("smoke-project.ssk");image.energy[0]=.25f;
            if(!image.timbre.empty()) image.timbre[0]={0,0,.25f};
            SDL_Event focus{};focus.type=SDL_EVENT_WINDOW_FOCUS_LOST;dispatch(focus);
            requestAction(DocumentAction::Exit);smokeProjectStage=1;smokeProjectFrame=frames;
        }
        if(smoke && smokeProjectStage==1 && frames>=smokeProjectFrame+3 && unsavedCancelControl.w()>0) {
            SDL_Event tap{};tap.type=SDL_EVENT_PEN_DOWN;tap.ptouch.which=777;tap.ptouch.windowID=SDL_GetWindowID(window);
            tap.ptouch.x=(unsavedCancelControl.min.x+unsavedCancelControl.max.x)/2;
            tap.ptouch.y=(unsavedCancelControl.min.y+unsavedCancelControl.max.y)/2;dispatch(tap);
            smokeProjectStage=2;smokeProjectFrame=frames;
        } else if(smoke && smokeProjectStage==2 && frames>=smokeProjectFrame+2) {
            SDL_Event tap{};tap.type=SDL_EVENT_PEN_UP;tap.ptouch.which=777;tap.ptouch.windowID=SDL_GetWindowID(window);
            tap.ptouch.x=(unsavedCancelControl.min.x+unsavedCancelControl.max.x)/2;
            tap.ptouch.y=(unsavedCancelControl.min.y+unsavedCancelControl.max.y)/2;dispatch(tap);
            smokeProjectStage=3;smokeProjectFrame=frames;
        } else if(smoke && smokeProjectStage==3 && frames>=smokeProjectFrame+3) {
            bool preserved=pendingAction==DocumentAction::None && image.energy[0]==.25f && dirty();
            SDL_Event key{};key.type=SDL_EVENT_KEY_DOWN;key.key.key=SDLK_S;key.key.mod=SDL_KMOD_CTRL;dispatch(key);
            auto saved=loadProject("smoke-project.ssk");
            if(!preserved || dirty() || !saved.image || saved.image->energy!=image.energy) {
                SDL_Log("Unsaved changes/keyboard Save smoke check failed");result=9;running=false;
            }
            smokeProjectImage=image;requestAction(DocumentAction::New);
            if(!projectFile.empty() || dirty() || audio.contentDuration()!=0) {SDL_Log("New project smoke check failed");result=9;running=false;}
            requestAction(DocumentAction::Open,"smoke-project.ssk");smokeProjectStage=4;
        }
        pointer.updateAudio(audio,image);
        if(auto choice=picker.poll()) {
            if(!choice->error.empty()) status=choice->error;
            else if(!choice->path.empty()) {
                if(choice->action==FileAction::Import) {
                    startImport(choice->path);
                } else if(choice->action==FileAction::OpenProject) {
                    startImport(choice->path,true);
                } else if(choice->action==FileAction::SaveProject) {
                    saveNow(filePath(choice->path));
                } else exportAudio(*choice);
            }
            if((!choice->error.empty() || choice->path.empty()) && choice->action==FileAction::SaveProject) {
                saveThenContinue=false;pendingAction=DocumentAction::None;pendingOpenPath.clear();
            }
        }
        if(importJob.valid() && importJob.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            auto imported=importJob.get();
            bool cancelled=imported.cancelled || importControl->cancelRequested.load();
            if(cancelled) {
                status=importIsProject?"Open cancelled. Existing project preserved.":"Import cancelled. Existing canvas preserved.";
                if(resumeAfterImport) audio.toggle();
                if(smoke && smokeBeforeCancel) {
                    bool ok=image==*smokeBeforeCancel && drawBrush==smokeBeforeCancelBrush && audio.playing && !eraseTool;
                    if(!ok) {SDL_Log("Import cancellation/UI lock smoke check failed");result=8;running=false;}
                    else smokeCancelVerified=true;
                }
            } else if(!imported.image) {
                status=(importIsProject?"Open failed: ":"Import failed: ")+imported.error;
                if(resumeAfterImport) audio.toggle();
                if(smoke && smokeDropStarted) {SDL_Log("%s",status.c_str());result=7;running=false;}
            }
            else {
                pointer.finish(audio,image);
                if(!importIsProject) pointer.history.begin(image);
                image=std::move(*imported.image);
                if(importIsProject) {pointer.history=EditHistory{};projectFile=filePath(importName);savedImage=image;status="Project opened.";}
                else {pointer.history.commit(image);status="Imported audio. Draw or erase to edit.";}
                audio.installImport(std::move(imported.audio));pointer.time.start=0;
                if(smoke && !importIsProject && smokeBeforeCancel) {SDL_Log("Smoke import completed before Cancel was handled");result=8;running=false;}
                if(smoke && !importIsProject && smokeBeforeDrop && !smokeDropVerified) {
                    bool ok=image.lengthSamples==smokeBeforeDrop->lengthSamples &&
                        pointer.history.undo(image) && image==*smokeBeforeDrop;
                    if(!ok) {SDL_Log("Drop import/undo smoke check failed");result=7;running=false;}
                    else {smokeDropVerified=true;audio.requestRender(image);}
                }
                if(smoke && importIsProject && smokeProjectStage==4) {
                    if(!smokeProjectImage || image!=*smokeProjectImage || dirty() || projectFile!=filePath("smoke-project.ssk")) {
                        SDL_Log("Open project smoke check failed");result=9;running=false;
                    } else smokeProjectVerified=true;
                }
            }
            resumeAfterImport=false;pointer.down=false;pointer.pen=false;pointer.activePen=0;
            pointer.modifiers=SDL_GetModState();
            if(exitAfterImport) {exitAfterImport=false;requestAction(DocumentAction::Exit);}
        }
        if(encoder) {int code=0;if(SDL_WaitProcess(encoder,false,&code)) {
            status=code==0?"MP3 exported / "+std::to_string(Spectrogram::sampleRate/1000)+" kHz, 320 kbps.":"MP3 encoding failed; check FFmpeg installation.";
            SDL_DestroyProcess(encoder);encoder=nullptr;
            std::error_code ec;std::filesystem::remove(encoderTemp,ec);encoderTemp.clear();
        }}
        ImGui_ImplSDLRenderer3_NewFrame();ImGui_ImplSDL3_NewFrame();
        // SDL reports a zero-sized viewport while minimized. Open the close
        // confirmation in that state, then restore the real viewport next frame.
        if(smoke && smokeProjectStage==1 && frames==smokeProjectFrame) ImGui::GetIO().DisplaySize={0,0};
        if(smoke && smokeProjectStage==1 && frames==smokeProjectFrame+1) {
            SDL_Event focus{};focus.type=SDL_EVENT_WINDOW_FOCUS_GAINED;dispatch(focus);
        }
        ImGui::NewFrame();
        const auto* vp=ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("Spectral Sketchbook",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollWithMouse|ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_MenuBar);
        ImGui::BeginDisabled(importJob.valid() || pendingAction!=DocumentAction::None || picker.busy());
        if(ImGui::BeginMenuBar()) {
            if(ImGui::BeginMenu("File")) {
                if(ImGui::MenuItem("New","Ctrl+N",false,!encoder)) requestAction(DocumentAction::New);
                if(ImGui::MenuItem("Save","Ctrl+S")) saveDocument(false);
                if(ImGui::MenuItem("Save As...","Ctrl+Shift+S")) saveDocument(true);
                if(ImGui::MenuItem("Open...","Ctrl+O",false,!encoder)) requestAction(DocumentAction::Open);
                ImGui::Separator();if(ImGui::MenuItem("Exit")) requestAction(DocumentAction::Exit);
                ImGui::EndMenu();
            }
            std::string name=projectFile.empty()?"Untitled":fileText(projectFile.filename());
            bool modified=dirty();ImGui::TextDisabled("  %s%s",name.c_str(),modified?" *":"");
            auto title=name+(modified?" *":"")+" - Spectral Sketchbook";
            if(title!=titleCache) {SDL_SetWindowTitle(window,title.c_str());titleCache=std::move(title);}
            ImGui::EndMenuBar();
        }
        ImGui::TextColored({0.38f,0.89f,0.79f,1},"S P E C T R A L   S K E T C H B O O K");
        ImGui::SameLine();ImGui::TextDisabled("    %.2f s content  /  %.0f kHz  /  MP3 320 kbps",audio.contentDuration(),Spectrogram::sampleRate/1000.0);
        if(draggingFile) ImGui::GetForegroundDrawList()->AddText({vp->WorkPos.x+20,vp->WorkPos.y+175},ink,"Drop MP3 / WAV to import, or .ssk to open");
        ImGui::Separator();
        bool headerTable=ImGui::BeginTable("Brush and timbre",2,ImGuiTableFlags_SizingStretchProp);
        if(headerTable) {
            ImGui::TableSetupColumn("Brush",ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Timbre",ImGuiTableColumnFlags_WidthFixed,290);
            ImGui::TableNextRow();ImGui::TableSetColumnIndex(0);
        }
        if(ImGui::Checkbox("Erase [E]",&eraseTool)) pointer.finish(audio,image);
        ImGui::SameLine();auto& brush=activeBrush();
        ImGui::SetNextItemWidth(vp->WorkSize.x<1100?125.0f:175.0f);float diameter=brush.radius*2;
        if(ImGui::SliderFloat(eraseTool?"Eraser size":"Brush size",&diameter,1,1024,"%.0f px")) brush.radius=diameter*.5f;
        radiusControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SameLine();ImGui::SetNextItemWidth(vp->WorkSize.x<1100?115.0f:155.0f);float hardness=brush.hardness();
        if(ImGui::SliderFloat("Hardness",&hardness,0,1,"%.2f")) brush.setHardness(hardness);
        ImGui::SameLine();if(ImGui::Button("Clear")) {
            pointer.finish(audio,image);pointer.history.begin(image);image.clear();
            if(pointer.history.commit(image)) audio.requestRender(image);
        }
        ImGui::BeginDisabled(audio.rendering || pointer.stroke || encoder || picker.busy() || importJob.valid());
        if(ImGui::Button("Export WAV")) picker.show(window,FileAction::ExportWav);
        ImGui::SameLine();if(ImGui::Button("MP3 320k")) picker.show(window,FileAction::ExportMp3);
        ImGui::SameLine();if(ImGui::Button("Import")) picker.show(window,FileAction::Import);
        ImGui::EndDisabled();
        ImGui::SameLine();
        if(ImGui::Button("Reset canvas zoom")) {
            pointer.finish(audio,image);pointer.setCanvasZoom(1,audio.position());pointer.time.zoomAtPlayhead(1,audio.position());
        }
        canvasResetControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SameLine();if(ImGui::Button("Full range")) {pointer.finish(audio,image);pointer.view.reset();}
        centerControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SameLine();if(ImGui::Button("Default scale")) {
            pointer.finish(audio,image);
            pointer.view.setZoom(PitchViewport::initialZoom);
            pointer.time.zoomAtPlayhead(TimeViewport::initialZoom,audio.position());
        }
        defaultScaleControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        if(ImGui::Checkbox("Pressure controls opacity (volume)",&brush.pressureOpacity)) pointer.finish(audio,image);
        pressureControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SameLine();
        ImGui::TextDisabled("%s / %.0f%%",pointer.pen?"Pen":"Mouse",pointer.pressure*100);
        // Compact shape swatch; the canvas predictor below also includes grid/compositing.
        ImVec2 preview=ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("Brush preview",{62,52});
        if(ImGui::IsItemHovered()) ImGui::SetTooltip("Ctrl+Alt+drag: size / Alt+drag: hardness\nWheel: pitch / Shift+wheel: time\n%s",audio.rendering?"Rendering sound...":"Audio ready");
        auto* previewDraw=ImGui::GetWindowDrawList();
        previewDraw->AddRectFilled(preview,{preview.x+62,preview.y+52},IM_COL32(14,21,33,255),5);
        ImVec2 center{preview.x+31,preview.y+26};
        float previewRadius=std::min(23.0f,brush.radius);
        float previewPressure=brush.opacity(pointer.down && !pointer.gesture.active()?pointer.pressure:1.0f);
        for(int py=-23;py<=23;++py) for(int px=-23;px<=23;++px) {
            float d=std::sqrt(float(px*px+py*py))/previewRadius;
            if(d>1) continue;
            float f=brushFalloff(d,brush.softness);
            previewDraw->AddRectFilled({center.x+px,center.y+py},{center.x+px+1,center.y+py+1},color(f*previewPressure,drawBrush.wave));
        }
        ImGui::SameLine();ImGui::TextDisabled("BRUSH PREVIEW\n%.0f px size / %.0f%% hardness%s",brush.radius*2,brush.hardness()*100,brush.erase?" / erasing":"");
        ImGui::SameLine();ImGui::TextDisabled("B Draw / E Erase\nCtrl+Z Undo / Ctrl+Y Redo");
        ImGui::SameLine();ImGui::TextDisabled("Shift: note lock\nSpace: pan/play\nCtrl+Space: zoom");
        if(headerTable) {
            ImGui::TableSetColumnIndex(1);
            if(drawWavePicker(drawBrush.wave,colorPickerControl,waveformControl)) pointer.finish(audio,image);
            ImGui::EndTable();
        }
        float canvasZoom=pointer.view.zoom;ImGui::SetNextItemWidth(190);
        if(ImGui::SliderFloat("Canvas zoom",&canvasZoom,PitchViewport::minZoom,PitchViewport::maxZoom,"%.2fx",ImGuiSliderFlags_Logarithmic)) {
            pointer.finish(audio,image);pointer.setCanvasZoom(canvasZoom,audio.position());
        }
        canvasZoomControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        if(ImGui::IsItemHovered()) ImGui::SetTooltip("Scale time and pitch together. Ctrl+Space+drag on the canvas: right zooms in, left zooms out.");
        ImGui::SameLine();float zoom=pointer.time.zoom;ImGui::SetNextItemWidth(190);
        if(ImGui::SliderFloat("Horizontal zoom",&zoom,TimeViewport::minZoom,TimeViewport::maxZoom,"%.2fx",ImGuiSliderFlags_Logarithmic)) {
            pointer.finish(audio,image);pointer.time.zoomAtPlayhead(zoom,audio.position());
        }
        zoomControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        if(ImGui::IsItemHovered()) ImGui::SetTooltip("Left: compress timing. Right: spread timing. Zoom stays anchored to the playhead.");
        ImGui::SameLine();if(ImGui::Button("1x")) {pointer.finish(audio,image);pointer.time.zoomAtPlayhead(1,audio.position());}
        zoomResetControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SetNextItemWidth(105);
        bool meterOpen=ImGui::BeginCombo("Meter",MusicalGrid::meters[musicalGrid.meter].label);
        meterControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        if(meterOpen) {
            for(int i=0;i<int(MusicalGrid::meters.size());++i) {
                if(ImGui::Selectable(MusicalGrid::meters[i].label,musicalGrid.meter==i)) musicalGrid.meter=i;
                meterOptions[i]={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                if(musicalGrid.meter==i) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();ImGui::SetNextItemWidth(220);
        if(ImGui::SliderFloat("Tempo",&musicalGrid.tempo,MusicalGrid::minTempo,MusicalGrid::maxTempo,"%.1f BPM",ImGuiSliderFlags_AlwaysClamp)) tempoDraft=musicalGrid.tempo;
        tempoControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SameLine();ImGui::SetNextItemWidth(90);
        bool tempoSubmitted=ImGui::InputFloat("BPM",&tempoDraft,0,0,"%.1f",ImGuiInputTextFlags_EnterReturnsTrue|ImGuiInputTextFlags_AutoSelectAll);
        if(tempoSubmitted || ImGui::IsItemDeactivatedAfterEdit()) {
            if(std::isfinite(tempoDraft)) musicalGrid.tempo=std::clamp(tempoDraft,MusicalGrid::minTempo,MusicalGrid::maxTempo);
            tempoDraft=musicalGrid.tempo;
        }
        if(!ImGui::IsItemActive()) tempoDraft=musicalGrid.tempo;
        tempoInputControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        if(ImGui::IsItemHovered()) ImGui::SetTooltip("Quarter-note beats per minute (20-300). Changes the grid spacing.");
        ImVec2 origin=ImGui::GetCursorScreenPos();
        const float gutter=124;
        float w=std::max(200.0f,ImGui::GetContentRegionAvail().x-gutter-36);
        float h=std::max(180.0f,ImGui::GetContentRegionAvail().y-215);
        canvas={{origin.x+gutter,origin.y+15},{origin.x+gutter+w,origin.y+15+h}};
        if(performance) {pointer.x=canvas.min.x+w*(.5f+.15f*std::sin(frames*.04f));pointer.y=canvas.min.y+h*.5f;}
        pointer.updateNoteLock(canvas);
        float cursorY=pointer.canvasY(canvas);
        auto* dl=ImGui::GetWindowDrawList();
        if(smoke && smokeProjectVerified && smokeDefaultScaleVerified) pointer.time.start=-pointer.time.span()*.25f;
        auto& view=pointer.view;
        const bool canvasInteractive=!importJob.valid() && pendingAction==DocumentAction::None &&
            !saveThenContinue && !picker.busy() &&
            !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel);
        ImGui::GetIO().MouseDrawCursor=false;
        bool showStamp=canvasInteractive && !pointer.spaceHeld && !pointer.panning &&
            (canvas.contains(pointer.x,cursorY) || pointer.gesture.active());
        ImVec2 stampTip{pointer.x,cursorY};
        if(showStamp) {
            if(pointer.gesture.mode==BrushDrag::Size) {
                const auto& g=pointer.gesture;
                float dx=g.x-g.originX,dy=g.y-g.originY,distance=std::hypot(dx,dy);
                float factor=distance>0?std::min(distance,1024.0f)/distance:0;
                stampTip={g.originX+dx*factor*.5f,g.originY+dy*factor*.5f};
            }
            float inputPressure=pointer.down && !pointer.gesture.active()?pointer.pressure:1.0f;
            cursorPreview.update(image,stampTip.x-canvas.min.x,stampTip.y-canvas.min.y,w,h,
                                 brush,inputPressure,view.bottom,view.top(),pointer.time.start,pointer.time.span());
        }
        Uint64 rasterStart=performance?SDL_GetTicksNS():0;
        canvasRaster.update(image,showStamp?&cursorPreview:nullptr,pointer.time.start,pointer.time.span(),
                            view.bottom,view.top(),audio.requestedCount(),pointer.stroke || (performance && frames>=90),
                            [](float energy,WaveMix density,float baseline) {return canvasColor(energy,density,baseline);});
        SDL_Rect textureRegion{0,canvasRaster.firstRow,Spectrogram::columns,canvasRaster.rowCount};
        SDL_UpdateTexture(texture,&textureRegion,canvasRaster.pixels.data()+size_t(canvasRaster.firstRow)*Spectrogram::columns,Spectrogram::columns*4);
        if(performance) rasterNs+=SDL_GetTicksNS()-rasterStart;
        dl->AddImage((ImTextureID)(intptr_t)texture,canvas.min,canvas.max,
                     {0,(Spectrogram::rows-.5f-view.top())/Spectrogram::rows},
                     {1,(Spectrogram::rows-.5f-view.bottom)/Spectrogram::rows});
        dl->PushClipRect(canvas.min,canvas.max,true);
        for(int note=int(std::ceil(Spectrogram::midiForRow(0)));note<=int(std::floor(Spectrogram::midiForRow(Spectrogram::rows-1)));++note) {
            float y=canvas.min.y+view.normalizedY(Spectrogram::rowForMidi(float(note)))*h;
            bool octave=note%12==0;
            dl->AddLine({canvas.min.x,y},{canvas.max.x,y},octave?IM_COL32(139,181,196,110):IM_COL32(103,128,152,30),octave?1.2f:1.0f);
        }
        // Conventional hearing-range guides share the canvas frequency mapping.
        for(double hz:{20.0,20000.0}) {
            float row=float(Spectrogram::rowForFrequency(hz));
            if(hz>Spectrogram::maxFrequency || row<view.bottom || row>view.top()) continue;
            float y=canvas.min.y+view.normalizedY(row)*h;
            for(float x=canvas.min.x;x<canvas.max.x;x+=13)
                dl->AddLine({x,y},{std::min(x+8,canvas.max.x),y},IM_COL32(255,140,0,255),2);
        }
        auto gridLines=musicalGrid.lines(pointer.time.start,pointer.time.span(),w);
        for(const auto& line:gridLines) {
            float x=canvas.min.x+w*pointer.time.normalizedX(float(line.seconds));
            bool bar=line.weight==MusicalGrid::Weight::Bar,beat=line.weight==MusicalGrid::Weight::Beat;
            dl->AddLine({x,canvas.min.y},{x,canvas.max.y},
                        bar?IM_COL32(173,202,219,175):beat?IM_COL32(135,164,184,95):IM_COL32(117,142,162,40),bar?2.0f:beat?1.0f:.5f);
            if(bar && musicalGrid.barSeconds()/pointer.time.span()*w>=40) {
                char label[32];std::snprintf(label,sizeof(label),"Bar %lld",line.bar);
                dl->AddText({x+5,canvas.min.y+4},muted,label);
            }
        }
        if(pointer.time.start<0) {
            float zeroX=canvas.min.x+w*std::clamp(pointer.time.normalizedX(0),0.0f,1.0f);
            dl->AddRectFilled(canvas.min,{zeroX,canvas.max.y},IM_COL32(0,0,0,185));
            if(zeroX<canvas.max.x) dl->AddLine({zeroX,canvas.min.y},{zeroX,canvas.max.y},muted,2);
        }
        float playX=canvas.min.x+w*pointer.time.normalizedX(audio.position());
        dl->AddLine({playX,canvas.min.y},{playX,canvas.max.y},IM_COL32(255,202,122,255),2);
        if(canvasInteractive && canvas.contains(pointer.x,cursorY) && !pointer.spaceHeld && !pointer.panning && !pointer.gesture.active()) {
            ImVec2 tip{pointer.x,cursorY};
            ImU32 c=brush.erase?IM_COL32(255,136,140,230):ink;
            // The fill is the predicted canvas texture, not alpha-blended rings.
            dl->AddCircle(tip,brush.radius,(c&0x00ffffff)|IM_COL32(0,0,0,145),80,1);
            dl->AddLine({tip.x-3,tip.y},{tip.x+3,tip.y},c);dl->AddLine({tip.x,tip.y-3},{tip.x,tip.y+3},c);
        }
        dl->PopClipRect();
        static const char* axisNotes[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        for(int note=int(std::ceil(Spectrogram::midiForRow(0)));note<=int(std::floor(Spectrogram::midiForRow(Spectrogram::rows-1)));++note) {
            float row=Spectrogram::rowForMidi(float(note));
            float y=canvas.min.y+view.normalizedY(row)*h;
            if(y<canvas.min.y-.5f || y>canvas.max.y+.5f) continue;
            if(view.top()>=Spectrogram::rows-1-.01f && y<canvas.min.y+16) continue;
            if(view.bottom<.01f && y>canvas.max.y-16) continue;
            if(note%12!=0 && h*4/view.span()<11) continue;
            char label[32];std::snprintf(label,sizeof(label),"%s%d",axisNotes[(note%12+12)%12],int(std::floor(note/12.0))-1);
            if(note%12==0) {
                float labelY=std::clamp(y-7,canvas.min.y+1,canvas.max.y-14);
                dl->AddText({origin.x+79,labelY},ink,label);
                std::snprintf(label,sizeof(label),"%.0f Hz",Spectrogram::frequency(row));
                dl->AddText({origin.x+6,labelY},muted,label);
            } else {
                // Alternating columns give adjacent semitones room at the six-octave scale.
                float labelY=std::clamp(y-5,canvas.min.y+1,canvas.max.y-11);
                dl->AddText(smallAxisFont,10,{origin.x+(note%2?101.0f:79.0f),labelY},muted,label);
            }
        }
        if(view.top()>=Spectrogram::rows-1-.01f) {
            dl->AddLine(canvas.min,{canvas.max.x,canvas.min.y},ink);
            char label[32];std::snprintf(label,sizeof(label),"%.0f kHz",Spectrogram::maxFrequency/1000);
            dl->AddText({origin.x+8,canvas.min.y+2},ink,label);
        }
        if(view.bottom<.01f) dl->AddText({origin.x+8,canvas.max.y-14},ink,"1 Hz");
        ImGui::SetCursorScreenPos({canvas.max.x+8,canvas.min.y});
        float scroll=view.bottom;
        if(ImGui::VSliderFloat("##pitch-scroll",{16,h},&scroll,0,view.maxBottom(),"")) {
            pointer.finish(audio,image);view.bottom=scroll;
        }
        ImGui::SetCursorScreenPos(origin);ImGui::Dummy({gutter+w,h+30});
        // The time ruler has its own border; playback controls remain outside it.
        ImVec2 timelineMin{canvas.min.x-4,canvas.max.y+1};
        ImVec2 timelineMax{canvas.max.x+4,canvas.max.y+36};
        dl->AddRectFilled(timelineMin,timelineMax,IM_COL32(9,15,24,255),4);
        dl->AddRect(timelineMin,timelineMax,IM_COL32(94,128,150,220),4,0,1.2f);
        // The bottom ruler is a seek surface independent of the drawing surface.
        ImGui::SetCursorScreenPos({canvas.min.x,canvas.max.y+5});
        ImVec2 ruler=ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("Timeline",{w,30});
        rulerControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        if(ImGui::IsItemActive() && ImGui::IsMouseDown(0)) audio.seek(pointer.time.timeAt(std::clamp((ImGui::GetIO().MousePos.x-ruler.x)/w,0.0f,1.0f)));
        for(int i=0;i<=8;++i) {
            char text[24];std::snprintf(text,sizeof(text),pointer.time.span()<1?"%.3f":"%.2f",pointer.time.timeAt(float(i)/8));
            float x=ruler.x+w*i/8;dl->AddText({std::clamp(x-13,ruler.x,ruler.x+w-30),ruler.y+6},muted,text);
        }
        ImGui::SetCursorScreenPos({origin.x,canvas.max.y+38});
        if(ImGui::Button("< Earlier")) pointer.time.scroll(-pointer.time.span());
        ImGui::SameLine();if(ImGui::Button("Later >")) pointer.time.scroll(pointer.time.span());
        ImGui::SameLine();float timeStart=pointer.time.start;ImGui::SetNextItemWidth(-1);
        if(ImGui::SliderFloat("##time-view",&timeStart,std::min(-pointer.time.span(),pointer.time.start-pointer.time.span()),std::max(image.seconds()+pointer.time.span(),pointer.time.start+pointer.time.span()),"View from %.2f s")) {
            pointer.finish(audio,image);pointer.time.start=std::clamp(timeStart,TimeViewport::minStart,TimeViewport::maxStart);
        }
        timeViewControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SetCursorScreenPos({origin.x,canvas.max.y+78});
        ImGui::BeginDisabled(!audio.available());
        float seek=audio.position();ImGui::SetNextItemWidth(-1);
        if(ImGui::SliderFloat("##seek",&seek,0,std::max(.001f,audio.contentDuration()),"Playback %.3f s")) audio.seek(seek);
        seekControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        if(ImGui::Button("|< Start")) audio.seek(0);
        playbackControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SameLine();if(ImGui::Button(audio.playing?"Pause":"Play",{90,0})) audio.toggle();
        ImGui::SameLine();if(ImGui::Button("End >|")) {audio.playing=false;audio.seek(audio.contentDuration());}
        ImGui::SameLine();bool loop=audio.loop;if(ImGui::Checkbox("Loop",&loop)) audio.loop=loop;
        ImGui::SameLine();float gain=audio.gain;ImGui::SetNextItemWidth(140);if(ImGui::SliderFloat("Volume",&gain,0,1,"%.2f")) audio.gain=gain;
        volumeControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SameLine();ImGui::Text("%.2f / %.2f s",audio.position(),audio.contentDuration());
        ImGui::EndDisabled();
        ImGui::BeginDisabled(importJob.valid() || picker.busy());
        auto truncate=[&](bool before) {
            pointer.finish(audio,image);pointer.history.begin(image);
            int cut=int(std::round(audio.position()*Spectrogram::sampleRate));
            if(before) {image.truncateBefore(cut);audio.seek(0);pointer.time.start=0;}
            else image.truncateAfter(cut);
            if(pointer.history.commit(image)) audio.requestRender(image);
            status=before?"Removed everything before playhead; remainder shifted to zero.":"Removed everything after playhead.";
        };
        if(ImGui::Button("Truncate before")) truncate(true);
        ImGui::SameLine();if(ImGui::Button("Truncate after")) truncate(false);
        if(smoke && frames==133 && ImGui::GetItemRectMax().y>vp->WorkPos.y+vp->WorkSize.y-20) {
            SDL_Log("Playback controls do not fit the minimum window height");result=6;running=false;
        }
        ImGui::EndDisabled();
        if(!audio.available()) ImGui::TextColored({1,.5f,.5f,1},"Audio unavailable: %s",audio.error.c_str());
        else ImGui::TextDisabled("%s",status.c_str());
        if(canvasInteractive && canvas.contains(pointer.x,cursorY)) {
            float row=view.rowAt((cursorY-canvas.min.y)/h);
            std::string note=nearestNoteLabel(row);
            ImGui::SameLine();ImGui::TextColored({.38f,.89f,.79f,1},"  %s / %.1f Hz",note.c_str(),Spectrogram::frequency(row));
            ImGui::SetMouseCursor(pointer.spaceHeld || pointer.panning?ImGuiMouseCursor_Hand:ImGuiMouseCursor_None);
        }
        if(canvasInteractive && pointer.gesture.active()) {
            const auto& gesture=pointer.gesture;
            auto* overlay=ImGui::GetForegroundDrawList();
            ImVec2 gestureOrigin{gesture.originX,gesture.originY},tip{gesture.x,gesture.y},previewCenter=tip;
            ImU32 c=brush.erase?IM_COL32(255,136,140,240):ink;
            if(gesture.mode==BrushDrag::Size) {
                float dx=tip.x-gestureOrigin.x,dy=tip.y-gestureOrigin.y,distance=std::hypot(dx,dy);
                float factor=distance>0?std::min(distance,1024.0f)/distance:0;
                ImVec2 endpoint{gestureOrigin.x+dx*factor,gestureOrigin.y+dy*factor};
                previewCenter={(gestureOrigin.x+endpoint.x)*.5f,(gestureOrigin.y+endpoint.y)*.5f};
                overlay->AddLine(gestureOrigin,tip,IM_COL32(230,245,245,100),1);
                overlay->AddLine(gestureOrigin,endpoint,c,2);
            } else overlay->AddLine(gestureOrigin,tip,IM_COL32(230,245,245,120),1);
            // Falloff and compositing are already drawn by the canvas predictor.
            overlay->AddCircle(previewCenter,brush.radius,c,96,1.5f);
            overlay->AddCircleFilled(gestureOrigin,3,c);
            overlay->AddCircleFilled(tip,2,IM_COL32(245,250,250,255));
            char label[80];std::snprintf(label,sizeof(label),"%.0f px diameter / %.0f%% hardness",brush.radius*2,brush.hardness()*100);
            overlay->AddText({tip.x+12,tip.y+12},c,label);
            ImGui::SetMouseCursor(ImGuiMouseCursor_None);
        }
        if(canvasInteractive && (canvas.contains(pointer.x,cursorY) || pointer.gesture.active()))
            drawCursorNote(stampTip,showStamp?brush.radius:0,canvas,view);
        if(!canvasInteractive) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
            // Native pen positions need not move the OS mouse cursor. Render an
            // arrow at ImGui's actual pen position while interacting with dialogs.
            ImGui::GetIO().MouseDrawCursor=penUi.active() && !picker.busy();
            if(ImGui::GetIO().MouseDrawCursor) SDL_HideCursor();else SDL_ShowCursor();
        }
        ImGui::EndDisabled();ImGui::End();
        if(pendingAction!=DocumentAction::None && !saveThenContinue && !picker.busy() && !ImGui::IsPopupOpen("Unsaved changes")) ImGui::OpenPopup("Unsaved changes");
        // Reapply centering after minimized (zero-sized) frames and viewport changes.
        ImGui::SetNextWindowPos(vp->GetCenter(),ImGuiCond_Always,{.5f,.5f});
        if(ImGui::BeginPopupModal("Unsaved changes",nullptr,ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoMove)) {
            if(smoke && smokeProjectStage==1 && frames>=smokeProjectFrame+2) {
                auto pos=ImGui::GetWindowPos(),size=ImGui::GetWindowSize(),center=vp->GetCenter();
                if(std::abs(pos.x+size.x*.5f-center.x)>1 || std::abs(pos.y+size.y*.5f-center.y)>1) {
                    SDL_Log("Close confirmation must recenter after restoring a minimized/unfocused viewport");result=10;running=false;
                }
            }
            if(smoke && (ImGui::GetMouseCursor()==ImGuiMouseCursor_None ||
               (penUi.active() && !ImGui::GetIO().MouseDrawCursor) ||
               (!penUi.active() && !SDL_CursorVisible()))) {
                SDL_Log("Unsaved dialog cursor visibility smoke check failed");result=10;running=false;
            }
            ImGui::TextUnformatted("Save changes to this project?");
            if(ImGui::Button("Save",{90,0})) {ImGui::CloseCurrentPopup();saveThenContinue=true;saveDocument(false);}
            ImGui::SameLine();if(ImGui::Button("Discard",{90,0})) {ImGui::CloseCurrentPopup();applyPending();}
            ImGui::SameLine();if(ImGui::Button("Cancel",{90,0})) {
                pendingAction=DocumentAction::None;pendingOpenPath.clear();saveThenContinue=false;ImGui::CloseCurrentPopup();
            }
            unsavedCancelControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
            ImGui::EndPopup();
        }
        const char* operationTitle=importIsProject?"Open project":"Import audio";
        if(importJob.valid() && !ImGui::IsPopupOpen(operationTitle)) ImGui::OpenPopup(operationTitle);
        ImGui::SetNextWindowPos(vp->GetCenter(),ImGuiCond_Always,{.5f,.5f});
        ImGui::SetNextWindowSize({460,0},ImGuiCond_Always);
        if(ImGui::BeginPopupModal(operationTitle,nullptr,ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove)) {
            if(!importJob.valid()) ImGui::CloseCurrentPopup();
            else {
                auto phase=importControl->phase.load();float progress=importControl->progress.load();
                const char* stage=phase==ImportPhase::Reading?(importIsProject?"Reading project":"Reading and converting WAV"):
                    phase==ImportPhase::Decoding?"Decoding MP3":phase==ImportPhase::Analyzing?"Analyzing spectrogram":
                    phase==ImportPhase::Rendering?"Rendering playback audio":"Finishing import";
                ImGui::TextWrapped("%s",importName.c_str());ImGui::Spacing();ImGui::TextUnformatted(stage);
                bool cancelling=importControl->cancelRequested;
                if(phase==ImportPhase::Decoding && !cancelling) ImGui::ProgressBar(-float(ImGui::GetTime()),{-1,0},"Decoding...");
                else ImGui::ProgressBar(progress,{-1,0});
                ImGui::BeginDisabled(cancelling);
                if(ImGui::Button(cancelling?"Cancelling...":"Cancel",{120,0})) importControl->cancelRequested=true;
                importCancelControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                ImGui::EndDisabled();
                ImGui::SameLine();ImGui::TextDisabled("Esc to cancel");
            }
            ImGui::EndPopup();
        }
        ImGui::Render();
        SDL_SetRenderDrawColor(renderer,14,19,27,255);SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(),renderer);
        if(smoke && importJob.valid() && smokeCancelStage==2 && !smokeImportCaptured) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-import.bmp");SDL_DestroySurface(shot);smokeImportCaptured=true;}
        }
        if(smoke && frames==37) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-high.bmp");SDL_DestroySurface(shot);}
        }
        if(smoke && frames==43) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-cursor-note.bmp");SDL_DestroySurface(shot);}
        }
        if(smoke && (frames==69 || frames==75)) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {
                SDL_SaveBMP(shot,frames==69?"smoke-resize.bmp":"smoke-hardness.bmp");SDL_DestroySurface(shot);
            }
        }
        if(smoke && frames==87) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-zoom.bmp");SDL_DestroySurface(shot);}
        }
        if(smoke && frames==100) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-canvas-zoom.bmp");SDL_DestroySurface(shot);}
        }
        if(smoke && frames==104) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-note-snap.bmp");SDL_DestroySurface(shot);}
        }
        if(smoke && frames==131) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-timing.bmp");SDL_DestroySurface(shot);}
        }
        if(smoke && frames==133) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-layout-small.bmp");SDL_DestroySurface(shot);}
        }
        if(smoke && (frames==142 || frames==148 || frames==159 || frames==162 || frames==166)) {
            const char* name=frames==142?"smoke-wave-triangle.bmp":frames==148?"smoke-wave-saw.bmp":
                             frames==159?"smoke-wave-sine.bmp":frames==162?"smoke-wave-square.bmp":"smoke-timbre.bmp";
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,name);SDL_DestroySurface(shot);}
        }
        if(smoke && frames>=120 && smokeDropVerified && smokeCancelVerified && smokeProjectVerified && smokeDefaultScaleVerified && !audio.rendering) {
            SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr);
            bool captured=shot && SDL_SaveBMP(shot,"smoke.bmp");
            if(shot) SDL_DestroySurface(shot);
            if(!result) result=audio.available() && captured && audio.exportWav("smoke.wav")?0:2;
            running=false;
        }
        SDL_RenderPresent(renderer);++frames;
        if(performance && (frames==90 || frames==180)) {
            SDL_Log("Performance (%s): %.1f fps, %.3f ms/frame canvas raster",frames==90?"hover":"full visible redraw",90*1e9/double(SDL_GetTicksNS()-performanceStart),rasterNs/1e6/90);
            performanceStart=SDL_GetTicksNS();rasterNs=0;
            if(frames==180) running=false;
        }
        if(!preferencesPath.empty()) {
            auto next=capturePreferences();Uint64 now=SDL_GetTicks();
            if(next!=observedPreferences) {observedPreferences=next;preferencesChangedAt=now;}
            if(observedPreferences!=savedPreferences &&
               ((!running) || (now-preferencesChangedAt>=400 && (!lastSaveAttempt || now-lastSaveAttempt>=2000)))) {
                lastSaveAttempt=now;std::string error;
                if(observedPreferences.save(preferencesPath,error)) savedPreferences=observedPreferences;
                else {status=error;SDL_Log("%s",error.c_str());}
            }
        }
        // VSync paces active frames; a second sleep can miss the next refresh.
        if(smoke) SDL_Delay(8);
        else if(SDL_GetWindowFlags(window)&SDL_WINDOW_MINIMIZED) SDL_Delay(16);
    }
    if(importJob.valid()) {importControl->cancelRequested=true;importJob.get();}
    if(!preferencesPath.empty()) {
        auto finalPreferences=capturePreferences();
        if(finalPreferences!=savedPreferences) {
            std::string error;if(!finalPreferences.save(preferencesPath,error)) SDL_Log("%s",error.c_str());
        }
    }
    if(encoder) {SDL_WaitProcess(encoder,true,nullptr);SDL_DestroyProcess(encoder);}
    if(!encoderTemp.empty()) {std::error_code ec;std::filesystem::remove(encoderTemp,ec);}
    }
    SDL_DestroyTexture(texture);ImGui_ImplSDLRenderer3_Shutdown();ImGui_ImplSDL3_Shutdown();ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);SDL_DestroyWindow(window);SDL_Quit();return result;
}
}
int main(int argc,char** argv) {return run(argc>1 && std::string(argv[1])=="--smoke-test",argc>1 && std::string(argv[1])=="--performance-test");}
