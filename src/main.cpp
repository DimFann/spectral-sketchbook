#include "AudioEngine.h"
#include "InstrumentPanel.h"
#include "StrokeScore.h"
#include "AudioCompute.h"
#include "EditHistory.h"
#include "PitchViewport.h"
#include "PenUiBridge.h"
#include "PenHistory.h"
#include "Preferences.h"
#include "TimeViewport.h"
#include "MusicalGrid.h"
#include "WaveOscillator.h"
#include "BarrelPicker.h"
#include "AudioFiles.h"
#include "BrushGesture.h"
#include "BrushShape.h"
#include "BrushPreview.h"
#include "BrushCursor.h"
#include "BrushPanMask.h"
#include "CanvasSampling.h"
#include "CanvasSampler.h"
#include "TimeSelection.h"
#include "SelectionEdit.h"
#include "FloatingSelection.h"
#include "CanvasRaster.h"
#include "CanvasWorker.h"
#include "PanOverlayWorker.h"
#include "StrokeWorker.h"
#include "PreferencesWriter.h"
#include "SpectrumView.h"
#include "PanelDocking.h"
#include "ToolToolbar.h"
#include "LayerIcons.h"
#include "ProjectIO.h"
#include "SampleDump.h"
#include "BackgroundActivity.h"
#include "ProcessMemory.h"
#include "imgui.h"
#include "imgui_internal.h"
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
uint32_t newPhaseSeed() {static uint32_t serial=0;uint32_t seed=uint32_t(SDL_GetTicksNS())^(++serial*0x9e3779b9u);return seed?seed:1;}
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
    bool noteLocked=false,paintingEnabled=true,selectionEnabled=false,lassoEnabled=false;
    float lassoX=0,lassoY=0;
    TimeSelection selection;
    bool canvasContact=false,contactBlocked=false,sampleTool=false,sampling=false,sampleCompleted=false,canvasAltUsed=false;
    WaveMix* sampleTarget=nullptr;
    unsigned sampleRevision=0;
    bool altSample() const {return !spaceHeld && (modifiers&SDL_KMOD_ALT) && !(modifiers&SDL_KMOD_CTRL);}
    bool sampleAt(const Spectrogram& image,const Rect& area,Brush& brush) {
        if(area.w()<=0 || area.h()<=0 || !area.contains(x,y)) return false;
        auto sound=sampleCanvasSound(image,time.timeAt((x-area.min.x)/area.w()),view.frequencyAt((y-area.min.y)/area.h()));
        if(!sound) return false;
        auto& target=sampleTarget?*sampleTarget:brush.wave;
        if(target!=*sound) {target=*sound;++sampleRevision;}
        return true;
    }
    uint32_t strokeSeed=0;
    float lockedRow=0;
    unsigned paintRevision=0;BrushPreview eraseProbe;
    std::optional<std::pair<double,double>> paintDamage;
    float canvasY(const Rect& area) const {return noteLocked?area.min.y+view.normalizedY(lockedRow)*area.h():y;}
    void updateNoteLock(const Rect& area) {
        bool requested=paintingEnabled && (modifiers&SDL_KMOD_SHIFT) && !(modifiers&(SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_GUI)) &&
            !spaceHeld && !panning && !zooming && !gesture.active();
        if(!requested || area.h()<=0 || (!area.contains(x,y) && !captured && !stroke)) {noteLocked=false;return;}
        if(!noteLocked) {
            float row=view.rowAt((y-area.min.y)/area.h());
            if(view.linear) {
                double bin=std::clamp(std::round(Spectrogram::frequency(row)/Spectrogram::spectrumBinHz),
                    std::max(1.0,std::ceil(view.frequencyAt(1)/Spectrogram::spectrumBinHz)),std::floor(view.frequencyAt(0)/Spectrogram::spectrumBinHz));
                lockedRow=float(Spectrogram::rowForFrequency(bin*Spectrogram::spectrumBinHz));
            } else lockedRow=Spectrogram::rowForMidi(std::clamp(std::round(Spectrogram::midiForRow(row)),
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
    std::unique_ptr<StrokeWorker> strokeWorker;
    bool paintBusy() const {return strokeWorker && strokeWorker->busy();}
    void enableBackgroundPainting() {if(!strokeWorker) strokeWorker=std::make_unique<StrokeWorker>();}
    void pollPaint(Spectrogram& image,AudioEngine& audio) {
        if(!strokeWorker) return;
        for(auto& result:strokeWorker->poll()) {
            if(result.complete && result.before) history.begin(*result.before);
            image=*result.image;
            if(result.damage) {
                ++paintRevision;modified=true;
                if(!paintDamage) paintDamage=result.damage;else {paintDamage->first=std::min(paintDamage->first,result.damage->first);paintDamage->second=std::max(paintDamage->second,result.damage->second);}
            }
            if(result.complete) {if(history.commit(image,result.changed)) audio.requestRender(image,true);modified=false;}
        }
    }
    Uint64 lastLiveRender=0;
    void updateAudio(AudioEngine& audio,const Spectrogram& image,Uint64 interval=50) {
        Uint64 now=SDL_GetTicks();
        if(stroke && modified && now-lastLiveRender>=interval) {
            audio.requestRender(image,true);lastLiveRender=now;modified=false;
        }
    }
    void finish(AudioEngine& audio,const Spectrogram& image) {
        if(strokeWorker) {if(stroke) strokeWorker->end();}
        else if(history.commit(image) && modified) audio.requestRender(image,true);
        stroke=false; modified=false;captured=false;panning=false;zooming=false;gesture.end();
        if(selection.active()) selection.cancel();
    }
    void paint(Spectrogram& image,const Rect& area,const Brush& brush) {
        if(!paintingEnabled || sampleTool || sampling || contactBlocked || !down || !captured) return;
        float paintY=canvasY(area);
        if(strokeWorker) {
            if(!stroke) {
                if(!area.contains(x,paintY)) return;
                strokeSeed=brush.randomPhase && !brush.erase?newPhaseSeed():0;
                strokeWorker->begin(image);stroke=true;
            }
            const auto& layer=image.selected();
            float bottom=layer.spectralMode?float(layer.rowForHz(view.frequencyAt(1))):view.bottom;
            float top=layer.spectralMode?float(layer.rowForHz(view.frequencyAt(0))):view.top();
            strokeWorker->point({x-area.min.x,paintY-area.min.y,area.w(),area.h(),pressure,bottom,top,time.start,time.span(),brush,strokeSeed});return;
        }
        if(!stroke) {
            if(!area.contains(x,paintY)) return;
            strokeSeed=brush.randomPhase && !brush.erase?newPhaseSeed():0;
            if(!brush.erase) history.begin(image);
            lastX=x; lastY=paintY; lastPressure=pressure; stroke=true;
        }
        float dx=x-lastX,dy=paintY-lastY;
        int steps=std::max(1,int(std::ceil(std::sqrt(dx*dx+dy*dy)/std::max(1.0f,brush.radius*0.2f))));
        bool changed=false;
        for(int i=1;i<=steps;++i) {
            float t=float(i)/steps,px=std::lerp(lastX,x,t)-area.min.x,py=std::lerp(lastY,paintY,t)-area.min.y;
            float pressureAt=std::lerp(lastPressure,pressure,t);
            auto& layer=image.selected();
            float bottom=layer.spectralMode?float(layer.rowForHz(view.frequencyAt(1))):view.bottom;
            float top=layer.spectralMode?float(layer.rowForHz(view.frequencyAt(0))):view.top();
            if(brush.erase && !history.hasTransaction()) {
                eraseProbe.update(image,px,py,area.w(),area.h(),brush,pressureAt,bottom,top,time.start,time.span());
                if(!eraseProbe.hasChanges()) continue;
                history.begin(image);
            }
            bool stamped=layer.stamp(px,py,area.w(),area.h(),brush.radius,brush.softness,brush.opacity(pressureAt),brush.erase,bottom,top,time.start,time.span(),brush.wave,strokeSeed);
            changed|=stamped;
            if(stamped) {
                double low=layer.rowFrequency(std::floor(top-(py+brush.radius)/area.h()*(top-bottom))-1);
                double high=layer.rowFrequency(std::ceil(top-(py-brush.radius)/area.h()*(top-bottom))+1);
                if(!paintDamage) paintDamage=std::pair{low,high};
                else {paintDamage->first=std::min(paintDamage->first,low);paintDamage->second=std::max(paintDamage->second,high);}
            }
        }
        if(changed) {
            if(!brush.erase) image.lengthSamples=std::max(image.lengthSamples,image.selected().lengthSamples);
            ++paintRevision;modified=true;
        }
        lastX=x;lastY=paintY;lastPressure=pressure;
    }
    void event(const SDL_Event& e,Spectrogram& image,const Rect& area,Brush& brush,AudioEngine& audio) {
        bool move=false,release=false,pressed=false;
        switch(e.type) {
        case SDL_EVENT_PEN_PROXIMITY_IN:
            activePen=e.pproximity.which; pen=true; pressure=0; break;
        case SDL_EVENT_PEN_PROXIMITY_OUT:
            if(e.pproximity.which!=activePen) break;
            down=false;release=true;selection.cancel();pen=false;activePen=0;activeNativePen=0;pressure=0;break;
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
            captured=down && area.contains(x,y);canvasContact=captured;contactBlocked=false;pressed=down;move=down;release=!down;break;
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
            down=e.type==SDL_EVENT_MOUSE_BUTTON_DOWN;captured=down && area.contains(x,y);canvasContact=captured;contactBlocked=false;pressed=down;move=down;release=!down;break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            down=false;release=true;selection.cancel();pen=false;activePen=0;activeNativePen=0;pendingNativePen=0;spaceHeld=false;modifiers=SDL_KMOD_NONE;break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            modifiers=e.key.mod;
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            modifiers=SDL_GetModState();break;
        case SDL_EVENT_MOUSE_WHEEL:
            if(area.contains(x,y) && !down) {
                if(SDL_GetModState()&SDL_KMOD_SHIFT) time.scroll(-e.wheel.y*time.span()/8);
                else view.scroll(e.wheel.y*(view.linear?view.span()/24:12));
                time.scroll(e.wheel.x*time.span()/8);
            }
            break;
        default:break;
        }
        if(spaceHeld && (modifiers&SDL_KMOD_CTRL)) spaceDragged=true;
        updateNoteLock(area);
        BrushDrag requested=brushDrag((modifiers&SDL_KMOD_CTRL)!=0,(modifiers&SDL_KMOD_ALT)!=0,spaceHeld);
        if(selectionEnabled || (!paintingEnabled && requested==BrushDrag::Hardness)) requested=BrushDrag::None;
        if(selection.active() && (spaceHeld || altSample())) selection.cancel();
        if(selectionEnabled && !spaceHeld && !altSample()) {
            double seconds=time.timeAt((x-area.min.x)/std::max(1.0f,area.w()));
            double nativeRow=image.selected().rowForHz(view.frequencyAt((y-area.min.y)/std::max(1.0f,area.h())));
            if(pressed && captured) {
                if(lassoEnabled) {selection.beginLasso(seconds,nativeRow,(modifiers&SDL_KMOD_CTRL)!=0,image.selected().layerIdentity,image.selected().spectralMode);lassoX=x;lassoY=y;}
                else selection.begin(seconds,6.0*time.span()/std::max(1.0f,area.w()),(modifiers&SDL_KMOD_CTRL)!=0,image.selected().layerIdentity);
            }
            if(selection.active()) {
                if(move || release) {
                    if(lassoEnabled) {
                        if(release || selection.drag==TimeSelection::Drag::Move || std::hypot(x-lassoX,y-lassoY)>=2) {selection.updateLasso(seconds,nativeRow);lassoX=x;lassoY=y;}
                    } else selection.update(seconds);
                }
                if(release) {selection.release();canvasContact=false;captured=false;}
                return;
            }
        }
        if(sampling && (!altSample() || release)) {sampling=false;contactBlocked=down;}
        if(release) {canvasContact=false;contactBlocked=false;}
        if(gesture.active() && requested!=gesture.mode) finish(audio,image);
        if(!gesture.active() && down && (canvasContact || captured || stroke) && requested!=BrushDrag::None && area.contains(x,y)) {
            finish(audio,image);sampling=false;contactBlocked=true;gesture.begin(requested,x,y,brush);
        }
        if(gesture.active()) {
            if(move) gesture.update(x,y,brush);
            if(release) finish(audio,image);
            return;
        }
        if(!spaceHeld && down && canvasContact && (altSample() || (sampleTool && !contactBlocked))) {
            if(!sampling) {finish(audio,image);contactBlocked=true;}
            if(altSample()) canvasAltUsed=true;
            bool found=sampleAt(image,area,brush);
            sampling=altSample();
            if(sampleTool && found && !sampling) {sampleCompleted=true;sampleTool=false;}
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
ColorVision activeColorVision=ColorVision::Off;
ImU32 canvasColor(float v,WaveMix mix,float baseline=0) {
    if(v>1) baseline/=v; // Keep new-layer color visible over a saturated import.
    v=std::clamp(v,0.0f,1.0f);
    auto rgb=soundColor(mix,activeColorVision);float original=std::min(v,baseline),painted=v-original;
    return IM_COL32(int(14*(1-v)+180*original+255*painted*rgb.r),
                    int(21*(1-v)+180*original+255*painted*rgb.g),
                    int(33*(1-v)+180*original+255*painted*rgb.b),255);
}
ImU32 color(float v,WaveMix mix={}) {return canvasColor(v,mix);}
bool layerIconButton(const char* id,SDL_Texture* texture,bool on) {
    bool clicked=ImGui::InvisibleButton(id,{30,28});
    ImVec2 min=ImGui::GetItemRectMin(),max=ImGui::GetItemRectMax(),center{(min.x+max.x)*.5f,(min.y+max.y)*.5f};
    auto* draw=ImGui::GetWindowDrawList();
    if(ImGui::IsItemHovered()) draw->AddRectFilled(min,max,IM_COL32(97,226,201,22),3);
    ImU32 tint=on?IM_COL32(210,230,240,255):IM_COL32(60,77,94,255);
    draw->AddImage((ImTextureID)(intptr_t)texture,{center.x-12,center.y-12},{center.x+12,center.y+12},{0,0},{1,1},tint);
    return clicked;
}
void drawTimeTicks(ImDrawList* draw,const Rect& bounds,float start,float span,ImU32 textColor) {
    int intervals=std::clamp(int(bounds.w()/70),2,8);
    for(int i=0;i<=intervals;++i) {
        char label[32];std::snprintf(label,sizeof(label),span<1?"%.3f":"%.2f",start+span*float(i)/intervals);
        float width=ImGui::CalcTextSize(label).x,x=bounds.min.x+bounds.w()*i/intervals;
        draw->AddText({std::clamp(x-width*.5f,bounds.min.x+3,bounds.max.x-width-3),bounds.max.y-16},textColor,label);
    }
}
void drawPanOverlay(ImDrawList* draw,SDL_Texture* texture,const PanOverlayWorker::Mesh& mesh,const PanOverlay::Mapping& map,double seconds) {
    if(!texture || mesh.quads.empty() || map.right<=map.left || map.bottom<=map.top) return;
    draw->PushClipRect({map.left,map.top},{map.right,map.bottom},true);
    draw->PushTextureID((ImTextureID)(intptr_t)texture);
    float elapsed=float(std::clamp(seconds-mesh.seconds,0.0,.25));
    float du=(map.u1-map.u0)/(map.right-map.left),dv=(map.v1-map.v0)/(map.bottom-map.top);
    float u0=map.u0-map.left*du,v0=map.v0-map.top*dv;
    // One texture binding per overlay and bounded reservations support large
    // mixed-pan meshes without per-patch ImGui image commands or allocations.
    constexpr size_t batchSize=2048;
    for(int shadow=1;shadow>=0;--shadow) for(size_t first=0;first<mesh.quads.size();first+=batchSize) {
        size_t last=std::min(mesh.quads.size(),first+batchSize);int count=int(last-first);
        draw->PrimReserve(count*6,count*4);
        for(size_t q=first;q<last;++q) {
            const auto& quad=mesh.quads[q];auto index=draw->_VtxCurrentIdx;
            for(int offset:std::array{0,1,2,0,2,3}) draw->PrimWriteIdx(ImDrawIdx(index+offset));
            auto color=shadow?IM_COL32(0,0,0,int(quad.alpha)*70/255):IM_COL32(255,255,255,int(quad.alpha)*110/255);
            float dx=quad.velocity.x*elapsed,dy=quad.velocity.y*elapsed+float(shadow);
            for(auto point:quad.points) {
                float x=point.x+dx,y=point.y+dy;
                draw->PrimWriteVtx({x,y},{x*du+u0,y*dv+v0},color);
            }
        }
    }
    draw->PopTextureID();
    draw->PopClipRect();
}
void drawBrushPanPreview(ImDrawList* draw,BrushPanMask& mask,ImVec2 tip,float radius,const Brush& brush,float pressure) {
    if(brush.erase || radius<=0 || brush.opacity(pressure)<=0) return;
    auto* texture=mask.get(brush.softness);if(!texture) return;
    auto a=draw->GetClipRectMin(),b=draw->GetClipRectMax();
    PanOverlay::Mapping clip{std::max(a.x,tip.x-radius),std::max(a.y,tip.y-radius),std::min(b.x,tip.x+radius),std::min(b.y,tip.y+radius),0,0,1,1};
    if(clip.right<=clip.left || clip.bottom<=clip.top) return;
    static std::vector<PanOverlay::Glyph> glyphs;glyphs.clear();
    PanOverlay::visitPreview({tip.x,tip.y},radius,clip,brush.wave.pan(),double(SDL_GetTicksNS())/1e9,[&](const auto& glyph) {glyphs.push_back(glyph);});
    if(glyphs.empty()) return;
    int bin=PanOverlay::bin(int8_t(std::round(brush.wave.pan()*127)));
    static const auto templates=[] {
        std::array<std::vector<std::array<PanOverlay::Point,4>>,17> result;
        for(int i=0;i<17;++i) for(const auto& patch:PanOverlay::patches()) result[i].push_back(PanOverlay::quad({{0,0},PanOverlay::direction(i)},patch));
        return result;
    }();
    const auto& shapes=templates[bin];float uvScale=1/(radius*2),opacity=brush.opacity(pressure);
    draw->PushClipRect({clip.left,clip.top},{clip.right,clip.bottom},true);draw->PushTextureID((ImTextureID)(intptr_t)texture);
    size_t count=glyphs.size()*shapes.size();constexpr size_t batchSize=2048;
    for(int shadow=1;shadow>=0;--shadow) for(size_t first=0;first<count;first+=batchSize) {
        size_t last=std::min(count,first+batchSize);draw->PrimReserve(int(last-first)*6,int(last-first)*4);
        for(size_t q=first;q<last;++q) {
            const auto& glyph=glyphs[q/shapes.size()];size_t patch=q%shapes.size();auto index=draw->_VtxCurrentIdx;
            for(int offset:std::array{0,1,2,0,2,3}) draw->PrimWriteIdx(ImDrawIdx(index+offset));
            int alpha=int(PanOverlay::patches()[patch].alpha*opacity*(shadow?70:110)/255);
            ImU32 color=shadow?IM_COL32(0,0,0,alpha):IM_COL32(255,255,255,alpha);
            for(auto p:shapes[patch]) {
                float x=glyph.center.x+p.x,y=glyph.center.y+p.y+float(shadow);
                draw->PrimWriteVtx({x,y},{(x-tip.x)*uvScale+.5f,(y-tip.y)*uvScale+.5f},color);
            }
        }
    }
    draw->PopTextureID();draw->PopClipRect();
}
void drawBrushCursor(ImDrawList* draw,BrushPanMask& mask,ImVec2 tip,const Brush& brush,float pressure,bool spectrum) {
    auto rgb=brush.erase?WaveMix{1,.35f,.28f}:spectrum?WaveMix{.38f,.89f,.79f}:soundColor(brush.wave,activeColorVision);
    float opacity=brush.opacity(pressure)*(brush.erase?.3f:.7f);
    BrushCursor::visit(tip.x,tip.y,brush.radius,brush.softness,opacity,[&](const auto& vertices) {
        auto uv=ImGui::GetFontTexUvWhitePixel();draw->PrimReserve(6,4);auto index=draw->_VtxCurrentIdx;
        for(int offset:std::array{0,1,2,0,2,3}) draw->PrimWriteIdx(ImDrawIdx(index+offset));
        for(const auto& v:vertices) draw->PrimWriteVtx({v.x,v.y},uv,IM_COL32(int(rgb.r*255),int(rgb.g*255),int(rgb.b*255),int(v.opacity*255)));
    });
    drawBrushPanPreview(draw,mask,tip,brush.radius,brush,pressure);
}
bool drawWavePicker(WaveMix& selected,BarrelPicker& state,Rect& picker,Rect& waveform,
                    Rect& knob,Rect& snapControl,Rect& spinControl,bool spectrum=false) {
    bool changed=false;ImGui::BeginGroup();auto* dl=ImGui::GetWindowDrawList();auto& io=ImGui::GetIO();
    float width=std::max(40.0f,ImGui::GetContentRegionAvail().x),dt=std::clamp(io.DeltaTime,.001f,.05f);
    if(!state.dragging) state.advance(dt);
    // The preview remains above the barrel, at the panel's full available width.
    float graphHeight=std::clamp(width*.13f,28.0f,54.0f);ImVec2 chart=ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("Wave shape",{width,graphHeight});waveform={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
    dl->AddRectFilled(waveform.min,waveform.max,IM_COL32(9,15,24,255),4);
    dl->AddRect(waveform.min,waveform.max,IM_COL32(94,128,150,180),4);
    float middle=chart.y+graphHeight*.5f;
    dl->AddLine({chart.x,middle},{chart.x+width,middle},IM_COL32(100,120,140,60));
    if(spectrum) dl->AddText({chart.x+5,middle-ImGui::GetTextLineHeight()*.5f},muted,"Pan only in Spectrum");
    else {
        std::array<float,241> samples{};float peak=.01f;const auto& bank=WaveOscillator::instance();int level=WaveOscillator::levelFor(220);
        for(int i=0;i<=240;++i) {float phase=std::fmod(float(i)/120,1.0f);samples[i]=bank.sample(selected,phase,std::sin(2*std::numbers::pi_v<float>*phase),level);peak=std::max(peak,std::abs(samples[i]));}
        for(int i=1;i<=240;++i) dl->AddLine({chart.x+4+(width-8)*float(i-1)/240,middle-samples[i-1]/peak*(graphHeight*.5f-4)},
            {chart.x+4+(width-8)*float(i)/240,middle-samples[i]/peak*(graphHeight*.5f-4)},IM_COL32(240,245,250,255),1.5f);
    }
    auto w=selected.weights();std::array weights={w.sine,w.triangle,w.square,w.saw};
    int first=waveformBand(selected),second=first;float runner=0;
    for(int i=0;i<4;++i) if(i!=first && weights[i]>runner) {runner=weights[i];second=i;}
    bool complexBlend=1-weights[first]-weights[second]>.001f;
    char panText[32];float pan=selected.pan();
    if(std::abs(pan)<.0001f) std::snprintf(panText,sizeof(panText),"C");
    else std::snprintf(panText,sizeof(panText),"%s %.0f%%",pan<0?"L":"R",std::abs(pan)*100);
    if(spectrum) ImGui::TextDisabled("Spectrum | %s",panText);
    else if(complexBlend) ImGui::TextDisabled("MIX | %s",panText);
    else if(weights[first]>.999f) ImGui::TextDisabled("%s | %s",BarrelPicker::shortNames[first],panText);
    else ImGui::TextDisabled("%s %.0f / %s %.0f | %s",BarrelPicker::shortNames[first],weights[first]*100,BarrelPicker::shortNames[second],weights[second]*100,panText);
    float checkHeight=ImGui::GetFrameHeight()*(width>=230?1:2)+(width>=230?0:ImGui::GetStyle().ItemSpacing.y);
    constexpr float dialHeight=28;
    float reserve=28+8+dialHeight+checkHeight+ImGui::GetFrameHeight()+ImGui::GetStyle().ItemSpacing.y*5;
    float height=std::clamp(ImGui::GetContentRegionAvail().y-reserve,52.0f,300.0f);
    ImVec2 origin=ImGui::GetCursorScreenPos();
    BarrelPicker::Geometry geometry{origin.x+(width+18)*.5f,origin.y+28,(width-26)*.5f,height,std::clamp(width*.025f,4.0f,9.0f)};
    ImGui::InvisibleButton("Waveform barrel",{width,28+height+geometry.rim+2});
    picker={{geometry.cx-geometry.radius,geometry.top},{geometry.cx+geometry.radius,geometry.top+height+geometry.rim}};
    if(ImGui::IsItemActivated()) state.picking=ImGui::IsMousePosValid() && geometry.pick(io.MousePos.x,io.MousePos.y).has_value();
    if(!ImGui::IsItemActive() || !ImGui::IsMouseDown(0)) state.picking=false;
    if(state.picking && ImGui::IsMousePosValid()) {
        state.stop();auto hit=geometry.closest(io.MousePos.x,io.MousePos.y);
        float v=hit.second;if(std::abs(v-.5f)*height<3) v=.5f;
        if(v*height<2) v=0;if((1-v)*height<2) v=1;
        auto next=BarrelPicker::wave(state.rotation+hit.first,2*v-1,state.snapNearest);
        changed=next!=selected;selected=next;
        state.markerWave=next;
        double snapped=BarrelPicker::snappedLongitude(state.rotation+hit.first,state.snapNearest);
        state.markerLongitude=BarrelPicker::wrap(state.rotation+std::clamp(BarrelPicker::distance(snapped-state.rotation),-2.0,2.0));
    }
    auto scroll=[&] {
        if(ImGui::IsItemHovered()) {
            ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelX);
            float wheel=io.MouseWheelH+io.MouseWheel;
            if(wheel!=0) {state.stop();state.rotation=BarrelPicker::wrap(state.rotation-wheel*.45);}
        }
    };
    scroll();
    auto rgba=[&](WaveMix wave,float shade=1.0f,int alpha=255) {auto c=soundColor(wave,activeColorVision);return IM_COL32(int(c.r*255*shade),int(c.g*255*shade),int(c.b*255*shade),alpha);};
    auto point=[&](double relative,float v) {auto p=geometry.project(relative,v);return ImVec2{p.x,p.y};};
    // Back rim and cap are depth cues; only the front side is selectable.
    std::array<ImVec2,64> cap{};
    for(int i=0;i<64;++i) {double a=2*std::numbers::pi*i/64;cap[i]={geometry.cx+geometry.radius*.94f*float(std::sin(a)),geometry.top+geometry.rim*float(std::cos(a))};}
    dl->AddConvexPolyFilled(cap.data(),int(cap.size()),IM_COL32(27,36,48,255));
    dl->AddPolyline(cap.data(),int(cap.size()),IM_COL32(123,145,163,120),ImDrawFlags_Closed,1);
    constexpr int columns=80,rows=10;
    for(int x=0;x<columns;++x) {
        double a=-2+4.0*x/columns,b=-2+4.0*(x+1)/columns;
        auto colorA=rgba(BarrelPicker::wave(state.rotation+a,0,false),.76f+.24f*float(std::cos(a*BarrelPicker::step)));
        auto colorB=rgba(BarrelPicker::wave(state.rotation+b,0,false),.76f+.24f*float(std::cos(b*BarrelPicker::step)));
        for(int y=0;y<rows;++y) {
            float v=float(y)/rows,next=float(y+1)/rows;auto uv=ImGui::GetFontTexUvWhitePixel();
            dl->PrimReserve(6,4);auto index=dl->_VtxCurrentIdx;
            for(int offset:std::array{0,1,2,0,2,3}) dl->PrimWriteIdx(ImDrawIdx(index+offset));
            dl->PrimWriteVtx(point(a,v),uv,colorA);dl->PrimWriteVtx(point(b,v),uv,colorB);
            dl->PrimWriteVtx(point(b,next),uv,colorB);dl->PrimWriteVtx(point(a,next),uv,colorA);
        }
    }
    auto ring=[&](float v,ImU32 color,float thickness) {
        std::array<ImVec2,81> points{};for(int i=0;i<=80;++i) points[i]=point(-2+4.0*i/80,v);
        dl->AddPolyline(points.data(),int(points.size()),color,0,thickness);
    };
    ring(0,IM_COL32(210,225,234,180),1.2f);ring(.5f,IM_COL32(220,230,240,75),1);ring(1,IM_COL32(210,225,234,140),1.2f);
    dl->AddText({origin.x,geometry.top-3},muted,"L");dl->AddText({origin.x,geometry.top+height*.5f},muted,"C");dl->AddText({origin.x,geometry.top+height-3},muted,"R");
    // Cull back-facing landmarks; short labels and icons move with the material.
    for(int i=0;i<8;++i) {
        if(!state.frontFacing(i)) continue;
        double relative=BarrelPicker::distance(i-state.rotation);int band=BarrelPicker::route[i];
        float visibility=std::clamp(float((std::cos(relative*BarrelPicker::step)-.16)/.3),0.0f,1.0f);
        auto top=point(relative,0);std::array<ImVec2,17> line{};
        for(int j=0;j<=16;++j) line[j]=point(relative,float(j)/16);
        dl->AddPolyline(line.data(),int(line.size()),IM_COL32(230,240,250,int(visibility*42)),0,1);
        auto color=rgba(pickerWave(band,.5f),1,int(visibility*255));
        const char* name=BarrelPicker::shortNames[band];float tw=ImGui::CalcTextSize(name).x;
        dl->AddText({top.x-tw*.5f,top.y-15},color,name);
        ImVec2 previous{};
        for(int j=0;j<=24;++j) {
            float phase=float(j)/12,value=0;
            switch(band) {case 0:value=std::sin(phase*2*std::numbers::pi_v<float>);break;case 1:value=1-4*std::abs(std::fmod(phase,1.0f)-.5f);break;case 2:value=std::fmod(phase,1.0f)<.5f?1.0f:-1.0f;break;default:value=2*std::fmod(phase,1.0f)-1;}
            ImVec2 current{top.x-12+j,top.y-22-value*3.5f};if(j) dl->AddLine(previous,current,color,1.4f);previous=current;
        }
    }
    double longitude=state.markerWave && *state.markerWave==selected?state.markerLongitude:BarrelPicker::longitudeFor(selected,state.rotation);
    double relative=BarrelPicker::distance(longitude-state.rotation);
    if(!complexBlend && std::abs(relative)<=2.00001) {
        relative=std::clamp(relative,-2.0,2.0);
        auto marker=point(relative,(selected.pan()+1)*.5f);
        dl->AddCircle(marker,5,IM_COL32(0,0,0,255),24,3);dl->AddCircle(marker,5,IM_COL32(255,255,255,255),24,1.5f);
    }
    // A separate knurled dial rotates the view. Selecting paint never rotates it.
    ImVec2 dial=ImGui::GetCursorScreenPos();ImGui::InvisibleButton("Rotate waveform barrel",{width,dialHeight});knob={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
    bool activated=ImGui::IsItemActivated();
    if(activated) {state.dragging=true;state.stop();}
    if(ImGui::IsItemActive() && ImGui::IsMouseDown(0)) {if(!activated) state.drag(-io.MouseDelta.x/std::max(24.0f,geometry.radius)*2,dt);}
    else if(state.dragging) {state.dragging=false;if(!state.freeSpin) state.stop();}
    scroll();if(ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    float radius=geometry.radius*.98f,cx=geometry.cx,cy=dial.y+8;
    // The side and ribs share the same curved bottom, with padding below it.
    std::array<ImVec2,64> bottom{};
    for(int i=0;i<64;++i) {double a=2*std::numbers::pi*i/64;bottom[i]={cx+radius*float(std::sin(a)),cy+8+5*float(std::cos(a))};}
    dl->AddConvexPolyFilled(bottom.data(),int(bottom.size()),IM_COL32(57,69,82,255));
    dl->AddRectFilled({cx-radius,cy},{cx+radius,cy+8},IM_COL32(57,69,82,255));
    for(int i=0;i<64;++i) {double angle=std::numbers::pi*2*i/64+state.rotation*BarrelPicker::step;if(std::cos(angle)<=0) continue;
        float x=cx+radius*float(std::sin(angle)),y=cy+5*float(std::cos(angle));
        dl->AddLine({x,y},{x,y+8},IM_COL32(180,197,211,140),1);
    }
    std::array<ImVec2,33> lowerRim{};
    for(int i=0;i<=32;++i) {double a=-std::numbers::pi/2+std::numbers::pi*i/32;lowerRim[i]={cx+radius*float(std::sin(a)),cy+8+5*float(std::cos(a))};}
    dl->AddPolyline(lowerRim.data(),int(lowerRim.size()),IM_COL32(164,184,201,150),0,1);
    std::array<ImVec2,64> rim{};for(int i=0;i<64;++i) {double a=2*std::numbers::pi*i/64;rim[i]={cx+radius*float(std::sin(a)),cy+5*float(std::cos(a))};}
    dl->AddConvexPolyFilled(rim.data(),int(rim.size()),IM_COL32(83,98,113,255));dl->AddPolyline(rim.data(),int(rim.size()),IM_COL32(164,184,201,190),ImDrawFlags_Closed,1);
    dl->AddLine({cx,dial.y+1},{cx,dial.y+5},ink,2);
    ImGui::Checkbox("Snap nearest",&state.snapNearest);snapControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
    if(width>=230) ImGui::SameLine();
    if(ImGui::Checkbox("Free spin",&state.freeSpin) && !state.freeSpin) state.stop();spinControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
    ImGui::EndGroup();return changed;
}
void theme() {
    ImGui::StyleColorsDark();
    auto& s=ImGui::GetStyle();
    s.DockingSeparatorSize=2;s.WindowRounding=0;s.FrameRounding=5;s.GrabRounding=5;s.FramePadding={10,7};s.ItemSpacing={12,10};
    s.Colors[ImGuiCol_WindowBg]={0.055f,0.073f,0.105f,1};
    s.Colors[ImGuiCol_FrameBg]={0.11f,0.15f,0.20f,1};
    s.Colors[ImGuiCol_Button]={0.13f,0.23f,0.28f,1};
    s.Colors[ImGuiCol_ButtonHovered]={0.17f,0.37f,0.40f,1};
    s.Colors[ImGuiCol_SliderGrab]={0.38f,0.87f,0.77f,1};
    s.Colors[ImGuiCol_CheckMark]={0.38f,0.87f,0.77f,1};
}
int run(bool smoke,bool performance=false,bool spectralPerformance=false,bool eraserPerformance=false,bool panPerformance=false) {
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
    ImGui::GetIO().ConfigFlags|=ImGuiConfigFlags_DockingEnable;
    const std::string layoutPath=preferencesPath.empty()?std::string{}:fileText(preferencesPath.parent_path()/"layout.ini");
    ImGui::GetIO().IniFilename=layoutPath.empty()?nullptr:layoutPath.c_str();
    if(!layoutPath.empty()) {
        ImGui::LoadIniSettingsFromDisk(layoutPath.c_str());
        auto* old=ImGui::FindWindowSettingsByID(ImHashStr("Brush"));
        if(old && !ImGui::FindWindowSettingsByID(ImHashStr("Brush###Brush"))) {
            auto saved=*old;
            auto* migrated=ImGui::CreateNewWindowSettings("Brush###Brush");
            auto id=migrated->ID;*migrated=saved;migrated->ID=id;
            ImGui::MarkIniSettingsDirty();
        }
    }
    ImGui_ImplSDL3_InitForSDLRenderer(window,renderer);ImGui_ImplSDLRenderer3_Init(renderer);
    SDL_Texture* texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,Spectrogram::columns,Spectrogram::rows);
    if(!texture) {SDL_Log("%s",SDL_GetError());return 1;}
    SDL_Texture* baseTexture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,Spectrogram::columns,Spectrogram::rows);
    if(!baseTexture) {SDL_Log("%s",SDL_GetError());SDL_DestroyTexture(texture);return 1;}
    SDL_Texture* panTexture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,Spectrogram::columns,Spectrogram::rows);
    SDL_Texture* basePanTexture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,Spectrogram::columns,Spectrogram::rows);
    if(!panTexture || !basePanTexture) {
        SDL_Log("%s",SDL_GetError());SDL_DestroyTexture(basePanTexture);SDL_DestroyTexture(panTexture);SDL_DestroyTexture(baseTexture);SDL_DestroyTexture(texture);return 1;
    }
    for(auto* mask:std::array{panTexture,basePanTexture}) {SDL_SetTextureScaleMode(mask,SDL_SCALEMODE_LINEAR);SDL_SetTextureBlendMode(mask,SDL_BLENDMODE_BLEND);}
    SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_LINEAR);SDL_SetTextureScaleMode(baseTexture,SDL_SCALEMODE_LINEAR);
    {std::vector<uint32_t> blank(size_t(Spectrogram::columns)*Spectrogram::rows,IM_COL32(14,21,33,255));
        SDL_UpdateTexture(texture,nullptr,blank.data(),Spectrogram::columns*4);SDL_UpdateTexture(baseTexture,nullptr,blank.data(),Spectrogram::columns*4);}
    int result=0;
    {
    Spectrogram image; AudioEngine audio;SpectrumView spectrumView;ProcessMemory processMemory;LayerIcons layerIcons(renderer);BrushPanMask brushPanMask(renderer);
    image.setDrawingMode(savedPreferences.spectrumMode?1:savedPreferences.instrumentMode?2:0);
    Brush drawBrush=savedPreferences.drawBrush,eraserBrush=savedPreferences.eraserBrush;
    activeColorVision=savedPreferences.colorVision;
    BarrelPicker barrelPicker;barrelPicker.rotation=savedPreferences.pickerRotation;barrelPicker.snapNearest=savedPreferences.pickerSnapNearest;barrelPicker.freeSpin=savedPreferences.pickerFreeSpin;
    bool eraseTool=eraserPerformance || savedPreferences.eraseTool,showSpectrogram=savedPreferences.showSpectrogram;
    bool selectTool=savedPreferences.selectTool && !eraserPerformance;
    bool lassoTool=savedPreferences.lassoTool && !eraserPerformance;
    if(lassoTool) selectTool=false;
    auto toolHotkeys=savedPreferences.toolHotkeys;
    constexpr std::array toolNames={"Select","Brush","Erase","Sample","Lasso"};
    int sampleReturnTool=lassoTool?4:selectTool?0:eraseTool?2:1;
    int captureToolHotkey=-1;
    std::string hotkeyMessage;
    auto normalizedModifiers=[](SDL_Keymod mod) {return ((mod&SDL_KMOD_CTRL)?1:0)|((mod&SDL_KMOD_SHIFT)?2:0)|((mod&SDL_KMOD_ALT)?4:0);};
    auto bindingText=[](const ToolHotkey& binding) {
        if(!binding.key) return std::string("Unbound");
        return std::string(binding.modifiers&1?"Ctrl+":"")+(binding.modifiers&2?"Shift+":"")+(binding.modifiers&4?"Alt+":"")+SDL_GetKeyName(binding.key);
    };
    bool suppressConversionWarning=savedPreferences.suppressConversionWarning;
    audio.gain=savedPreferences.volume;audio.loop=savedPreferences.loop;
    MusicalGrid musicalGrid;musicalGrid.tempo=savedPreferences.tempo;musicalGrid.meter=savedPreferences.meter;
    float tempoDraft=musicalGrid.tempo;
    auto activeBrush=[&]() -> Brush& {return eraseTool?eraserBrush:drawBrush;};
    PanelDocking panelDocking;ToolToolbar toolToolbar;
    toolToolbar.edge=savedPreferences.toolsEdge;toolToolbar.floatingPos={savedPreferences.toolsX,savedPreferences.toolsY};
    PointerInput pointer;PenUiBridge penUi;PenHistory penHistory(window);Rect canvas;
    if(!smoke) pointer.enableBackgroundPainting();
    pointer.history.setLimit(savedPreferences.undoSteps);
    pointer.paintingEnabled=!(selectTool || lassoTool);pointer.selectionEnabled=selectTool || lassoTool;pointer.lassoEnabled=lassoTool;pointer.sampleTarget=&drawBrush.wave;
    FloatingSelection floating;
    std::optional<CanvasWorker::Move> lastAuditionedMove;
    std::function<void()> cancelFloating;
    auto floatingMove=[&]() {
        CanvasWorker::Move move;
        if(floating.active()) {move={true,floating.layer,floating.first,floating.last,floating.at};move.pasted=floating.pasted;move.session=floating.session;move.region=floating.region;move.rowShift=floating.rowShift;}
        return move;
    };
    auto chooseTool=[&](int tool) {
        int current=pointer.sampleTool?3:lassoTool?4:selectTool?0:eraseTool?2:1;
        if(tool!=current) {if(cancelFloating) cancelFloating();pointer.selection.clear();}
        if(tool==3) {
            if(!pointer.sampleTool) sampleReturnTool=lassoTool?4:selectTool?0:eraseTool?2:1;
            pointer.finish(audio,image);pointer.sampleTool=true;pointer.paintingEnabled=false;pointer.selectionEnabled=false;pointer.lassoEnabled=false;
        } else {
            pointer.finish(audio,image);pointer.sampleTool=false;selectTool=tool==0;lassoTool=tool==4;eraseTool=tool==2;pointer.paintingEnabled=tool==1 || tool==2;pointer.selectionEnabled=selectTool || lassoTool;pointer.lassoEnabled=lassoTool;
        }
    };
    unsigned observedSampleRevision=0;
    auto syncSample=[&]() {
        if(pointer.sampleCompleted) {pointer.sampleCompleted=false;chooseTool(sampleReturnTool);}
        if(pointer.sampleRevision!=observedSampleRevision) {
            observedSampleRevision=pointer.sampleRevision;barrelPicker.velocity=0;
            barrelPicker.rotation=BarrelPicker::longitudeFor(drawBrush.wave,barrelPicker.rotation);
            barrelPicker.markerWave.reset();
        }
    };
    bool showToolsPanel=savedPreferences.showToolsPanel;
    bool showBrushPanel=savedPreferences.showBrushPanel,showLayersPanel=savedPreferences.showLayersPanel,showWaveformPanel=savedPreferences.showWaveformPanel;
    bool resetDockLayout=layoutPath.empty() || !std::filesystem::exists(filePath(layoutPath));
    pointer.view.linear=savedPreferences.spectrumMode;
    pointer.view.bottom=savedPreferences.pitchBottom;
    pointer.view.zoom=savedPreferences.pitchZoom;
    pointer.time.start=savedPreferences.timeStart;
    pointer.time.zoom=savedPreferences.timeZoom;
    if(!smoke) discoverAudioBackends();
    setAudioBackend(smoke?AudioBackend::CPU:AudioBackend(savedPreferences.audioBackend));
    uint64_t observedBackendRevision=audioBackendRevision();
    InstrumentPanel instruments(savedPreferences);
    StrokeSource soundPage;
    std::vector<char> scoreText(128*1024);
    std::string scoreError;
    bool scoreBusy=false,replaceScore=false;
    Preferences observedPreferences=savedPreferences;PreferencesWriter preferencesWriter(preferencesPath);
    Uint64 preferencesChangedAt=0,lastSaveAttempt=0;
    auto capturePreferences=[&]() {
        Preferences next=observedPreferences;
        instruments.capture(next);
        next.audioBackend=int(audioBackend());
        next.pickerRotation=float(barrelPicker.rotation);next.pickerSnapNearest=barrelPicker.snapNearest;next.pickerFreeSpin=barrelPicker.freeSpin;
        next.colorVision=activeColorVision;next.drawBrush=drawBrush;next.eraserBrush=eraserBrush;next.eraseTool=eraseTool;
        next.selectTool=selectTool;next.lassoTool=lassoTool;next.showToolsPanel=showToolsPanel;next.toolHotkeys=toolHotkeys;
        next.toolsEdge=toolToolbar.edge;next.toolsX=toolToolbar.floatingPos.x;next.toolsY=toolToolbar.floatingPos.y;
        next.volume=audio.gain;next.loop=audio.loop;next.pitchBottom=pointer.view.bottom;
        next.showSpectrogram=showSpectrogram;next.spectrumMode=pointer.view.linear;next.instrumentMode=image.selected().instrumentMode;next.suppressConversionWarning=suppressConversionWarning;
        next.undoSteps=pointer.history.limit();next.showBrushPanel=showBrushPanel;next.showLayersPanel=showLayersPanel;next.showWaveformPanel=showWaveformPanel;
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
    Rect radiusControl,pressureControl,centerControl,resetViewControl,volumeControl,importCancelControl,zoomControl,canvasZoomControl,unsavedCancelControl;
    Rect meterControl,tempoControl,tempoInputControl,rulerControl,timeViewControl,playheadControl,playbackControl,playButtonControl,endButtonControl,loopControl,truncateControl,deleteSelectionControl,keepSelectionControl;
    float viewGrabOffset=0;
    Rect modeControl,spectrumModeOption,conversionOkControl,conversionCancelControl,conversionSuppressControl;
    uint64_t renamingLayer=0,revealedLayer=0;bool focusLayerName=false;std::array<char,129> layerNameDraft{};
    std::array<Rect,5> toolControls;
    std::array<Rect,Spectrogram::maxLayers> layerTitleControls,layerMuteControls,layerVolumeControls,layerCardControls,layerVisibilityControls;
    Rect brushPreviewControl,instrumentModeOption,instrumentPresetControl,scoreExampleControl,scoreAddControl;
    std::array<Rect,instrumentCount> instrumentPresetOptions;
    Rect viewMenuControl,debugMenuControl,dumpSampleValuesControl;
    Rect colorPickerControl,waveformControl,barrelKnobControl,barrelSnapControl,barrelSpinControl,layerAddControl,layerRemoveControl,layerMuteControl,phaseControl,spectrogramControl;
    std::array<Rect,MusicalGrid::meters.size()> meterOptions;
    std::vector<float> smokePainted;
    std::vector<float> smokeGestureImage;Brush smokeGestureBrush;
    bool smokeNavigationPlaying=false;
    std::optional<Spectrogram> smokeBeforeVisibility;
    std::shared_ptr<const std::vector<float>> smokeVisibilityPcm;
    unsigned smokeVisibilityRequests=0,smokeHiddenRevision=0;Uint64 smokeVisibilityDeadline=0;
    std::vector<uint32_t> smokeVisiblePixels;
    int smokeDockStage=0;Brush smokeCursorBrush;WaveMix smokeBarrelSelection;double smokeBarrelRotation=0;bool smokeDockVerified=false;std::optional<Spectrogram> smokeBeforeDock;ImVec2 smokeDockFrom{},smokeDockTo{};
    bool smokePlayback=false,smokePlaybackStarted=false,smokeDefaultScaleVerified=false;
    unsigned smokeRenderCount=0;
    struct DisplayedRaster {std::vector<uint32_t> pixels;int firstRow=0,rowCount=0;};
    DisplayedRaster canvasRaster,spectrumRaster;CanvasWorker canvasWorker,spectrumCanvasWorker;PanOverlayWorker panOverlayWorker;
    unsigned canvasUpload=0,spectrumUpload=0;bool textureSpectrum=false;
    std::shared_ptr<const CanvasWorker::Frame> displayedFrame;
    double workerCanvasMilliseconds=0;unsigned workerCanvasFrames=0;
    unsigned rasterDocumentRevision=0,visibilityRevision=0;bool paintRasterWasActive=false;
    Uint64 performanceStart=SDL_GetTicksNS(),rasterNs=0;
    bool running=layerIcons.valid();int frames=0;std::string status;
    if(!running) {SDL_Log("Could not create embedded layer icon textures: %s",SDL_GetError());result=1;}
    SDL_Process* encoder=nullptr;
    FilePicker picker;std::future<ImportResult> importJob;
    BackgroundActivity backgroundActivity;
    std::future<SampleDumpResult> sampleDumpJob;
    std::shared_ptr<ImportControl> sampleDumpControl;
    std::filesystem::path sampleDumpPath;
    std::shared_ptr<ImportControl> importControl;
    std::string importName;bool resumeAfterImport=false,importIsProject=false,exitAfterImport=false;
    std::filesystem::path projectFile;
    Spectrogram savedImage=image;
    struct SaveResult {std::filesystem::path path;Spectrogram snapshot;std::string error;bool success=false;};
    std::future<SaveResult> saveJob;
    std::optional<std::pair<DocumentAction,std::string>> actionAfterSave;
    DocumentAction pendingAction=DocumentAction::None;
    std::string pendingOpenPath,titleCache;
    bool saveThenContinue=false;
    std::optional<int> pendingDrawingMode;
    int conversionLayer=0;
    bool conversionDontShowDraft=false;
    std::future<ProjectResult> conversionJob;
    std::shared_ptr<ImportControl> conversionControl;
    int conversionJobLayer=0;
    bool exitAfterConversion=false,smokeConversionProgress=false,conversionProgressVisible=false;
    enum class SelectionAction {Copy,Cut,Paste,Delete,Keep};
    struct SelectionResult {
        std::optional<Spectrogram> document;
        std::shared_ptr<const SelectionClip> clipboard;
        TimeSelection selection;
        bool changed=false,cancelled=false,deletedFloat=false,revoiced=false;
        std::string error;
    };
    std::future<SelectionResult> selectionJob;
    std::shared_ptr<ImportControl> selectionControl;
    std::shared_ptr<const SelectionClip> selectionClipboard;
    bool exitAfterSelection=false;
    TimeSelection pendingSelection;
    auto editingBusy=[&] {return importJob.valid() || conversionJob.valid() || selectionJob.valid();};
    cancelFloating=[&]() {
        if(!floating.active()) return;
        pointer.finish(audio,image);pointer.down=false;pointer.canvasContact=false;
        floating.clear();lastAuditionedMove.reset();pointer.selection.clear();audio.requestRender(image,true);
        status="Floating selection cancelled.";
    };
    auto hasSelection=[&] {return !floating.active() && pointer.selection.layer==image.selected().layerIdentity && pointer.selection.exists() && !pointer.selection.active();};
    auto hasDeleteSelection=[&] {return hasSelection() || (floating.active() && !floating.deleteRequested);};
    auto launchSelection=[&](SelectionAction action,std::optional<double> destination=std::nullopt) {
        bool deleteFloating=action==SelectionAction::Delete && floating.active();
        if(floating.active() && !deleteFloating) {status="Enter commits the floating selection; Esc cancels it.";return;}
        if(editingBusy() || pointer.paintBusy() || picker.busy() || (!deleteFloating && (action==SelectionAction::Paste?!selectionClipboard:!hasSelection()))) return;
        if(deleteFloating && floating.pasted) {cancelFloating();status="Floating paste deleted.";return;}
        FloatingSelection deleting;
        if(deleteFloating) {deleting=floating;floating.commitRequested=false;floating.deleteRequested=true;}
        auto range=pointer.selection;
        if(range.layer!=image.selected().layerIdentity) {range.clear();range.layer=image.selected().layerIdentity;range.start=range.end=audio.position();}
        int first=int(std::round(range.start*Spectrogram::sampleRate));
        int last=int(std::round(range.end*Spectrogram::sampleRate));
        int at=int(std::round(destination.value_or(range.start)*Spectrogram::sampleRate));
        if(action==SelectionAction::Paste) {
            chooseTool(selectionClipboard->region?4:0);pointer.finish(audio,image);pointer.down=false;
            floating.beginPaste(image,image.selectedLayer,selectionClipboard,at);lastAuditionedMove.reset();
            pointer.selection=range;
            if(selectionClipboard->region) pointer.selection.setRegion(*selectionClipboard->region,double(at)/Spectrogram::sampleRate,image.selected().spectralMode);
            else pointer.selection.lasso=false;
            pointer.selection.layer=image.selected().layerIdentity;
            pointer.selection.start=double(at)/Spectrogram::sampleRate;
            pointer.selection.end=double(at+selectionClipboard->samples)/Spectrogram::sampleRate;
            pointer.selection.floating=true;pointer.selection.drag=TimeSelection::Drag::None;
            status="Floating paste: Enter commits; Esc cancels.";return;
        }
        if(range.lasso && action==SelectionAction::Keep) return;
        auto region=range.region();
        pendingSelection=range;
        pendingSelection.drag=TimeSelection::Drag::None;pendingSelection.droppedAt.reset();
        if(deleteFloating) {pointer.selection.release();pointer.selection.droppedAt.reset();}
        pointer.finish(audio,image);pointer.down=false;pointer.canvasContact=false;pointer.contactBlocked=true;
        selectionControl=std::make_shared<ImportControl>();status="Working on selection...";
        backgroundActivity.started(BackgroundActivity::Selection);
        selectionJob=std::async(std::launch::async,[document=image,action,range,region,first,last,deleting=std::move(deleting),control=selectionControl]() mutable {
            SelectionResult result;result.deletedFloat=deleting.active();result.selection=range;result.selection.drag=TimeSelection::Drag::None;result.selection.droppedAt.reset();
            try {
                if(result.deletedFloat) {
                    auto remaining=deleting.withoutFloating(control.get());control->checkpoint();
                    result.changed=remaining!=document;if(result.changed) result.document=std::move(remaining);
                    result.selection.clear();return result;
                }
                Spectrogram original=document;auto& layer=document.selected();
                if(action==SelectionAction::Copy || action==SelectionAction::Cut) result.clipboard=std::make_shared<const SelectionClip>(region?copyRegionSelection(layer,region,control.get()):copySelection(layer,first,last,control.get()));
                if(action==SelectionAction::Cut || action==SelectionAction::Delete) {
                    if(region) {deleteRegionSelection(layer,region,control.get());result.selection.clear();}
                    else {deleteSelection(layer,first,last,control.get());result.selection.end=result.selection.start;}
                } else if(action==SelectionAction::Keep) {
                    keepSelection(layer,first,last,control.get());result.selection.start=0;result.selection.end=double(last-first)/Spectrogram::sampleRate;
                }
                control->checkpoint();result.changed=document!=original;
                if(result.changed) result.document=std::move(document);
            } catch(const ImportCancelled&) {result.cancelled=true;}
              catch(const std::exception& error) {result.error=error.what();}
            return result;
        });
    };
    auto syncSelection=[&]() {
        auto& selected=pointer.selection;
        if(selected.drag==TimeSelection::Drag::Move && !floating.active()) {
            if(pointer.paintBusy()) {status="Finishing the current stroke...";return;}
            floating.beginMove(image,image.selectedLayer,int(std::round(selected.originalStart*Spectrogram::sampleRate)),int(std::round(selected.originalEnd*Spectrogram::sampleRate)));
            if(selected.lasso) {
                floating.region=selected.region();floating.first=floating.region->firstSample();floating.last=floating.region->lastSample();
                floating.baseRowShift=selected.rowShift;
            }
            selected.floating=true;lastAuditionedMove.reset();status="Floating selection: Enter commits; Esc cancels.";
        }
        if(floating.active() && !floating.commitRequested && !floating.deleteRequested) {
            floating.at=int(std::round(selected.start*Spectrogram::sampleRate));
            if(floating.region) floating.rowShift=int(std::round(selected.rowShift-floating.baseRowShift));
        }
        selected.droppedAt.reset();
    };
    auto applyDrawingMode=[&](int index,int mode) {
        if(floating.active() || pointer.paintBusy() || editingBusy() || index<0 || index>=image.layerCount() || image.layer(index).drawingMode()==mode) return;
        pointer.finish(audio,image);pointer.down=false;pointer.spaceHeld=false;
        conversionJobLayer=index;conversionControl=std::make_shared<ImportControl>();conversionProgressVisible=false;
        status="Converting drawing mode...";
        // Document writes are blocked until this worker completes. Copy the
        // isolated layer on the worker too, so large snapshots don't stall UI.
        backgroundActivity.started(BackgroundActivity::Mode);
        conversionJob=std::async(std::launch::async,[source=&image.layer(index),mode,control=conversionControl] {
            try {
                control->checkpoint();Spectrogram converted=*source;converted.layers.clear();
                converted.setDrawingMode(mode,control.get());control->checkpoint();
                return ProjectResult{std::move(converted),{}};
            } catch(const ImportCancelled&) {return ProjectResult{{},{},true};}
              catch(const std::exception& error) {return ProjectResult{{},error.what()};}
        });
    };
    int smokeProjectStage=0,smokeProjectFrame=0;
    bool smokeProjectVerified=false,smokeLayersVerified=false;
    bool smokeModesVerified=false;int smokeModeFrame=-1;unsigned smokeModeSpectrumRevision=0;
    int smokeLayerFrame=-1;unsigned smokeSpectrumRevision=0;uint32_t smokeLayerSeed=0;
    std::optional<Spectrogram> smokeLayerBefore,smokeModeBefore;
    std::optional<Spectrogram> smokeProjectImage;
    bool draggingFile=false,dropSelected=false;
    bool smokeDropStarted=false,smokeDropVerified=false;
    bool smokeCancelVerified=false,smokeImportCaptured=false;
    bool smokeUnsavedPreserved=false;
    int smokeCancelStage=0,smokeCancelFrame=0;
    std::optional<Spectrogram> smokeBeforeCancel;
    Brush smokeBeforeCancelBrush;
    std::optional<Spectrogram> smokeBeforeDrop;
    std::optional<Spectrogram> smokeBeforeTimbre,smokeColored;
    std::optional<std::pair<std::string,bool>> importAfterStroke;
    auto startImport=[&](const std::string& path,bool project=false) {
        if(!project && !smoke) {status="Audio import is unavailable in stroke projects. Open a new .ssk stroke project instead.";return false;}
        if(pointer.paintBusy()) {pointer.finish(audio,image);importAfterStroke=std::pair{path,project};return true;}
        if(floating.active()) cancelFloating();
        if(!project && !isAudioImportPath(path)) {status="Drop an MP3, WAV, or .ssk project file.";return false;}
        if(editingBusy() || picker.busy() || encoder) {status="A file operation is already in progress. Try again when it finishes.";return false;}
        pointer.finish(audio,image);status="Importing audio into editable spectrogram...";
        pointer.down=false;pointer.pen=false;pointer.activePen=0;pointer.spaceHeld=false;
        pointer.modifiers=SDL_KMOD_NONE;
        resumeAfterImport=audio.playing;if(resumeAfterImport) audio.toggle();
        importControl=std::make_shared<ImportControl>();importName=path;importIsProject=project;
        // Copy the path now: SDL owns drop.data only for the current event.
        backgroundActivity.started(BackgroundActivity::Open);
        importJob=std::async(std::launch::async,project?openProjectAudio:importAudio,std::string(path),importControl);return true;
    };
    auto dirty=[&] {return !image.sameSnapshot(savedImage);};
    std::function<void()> applyPending;
    std::optional<std::pair<DocumentAction,std::string>> actionAfterStroke;
    std::deque<SDL_Event> shortcutsAfterStroke;
    auto saveNow=[&](std::filesystem::path path) {
        if(saveJob.valid()) {status="Saving project...";return;}
        if(!path.has_extension()) path+=".ssk";
        status="Saving strokes...";
        backgroundActivity.started(BackgroundActivity::Save);
        saveJob=std::async(std::launch::async,[path=std::move(path),snapshot=image]() mutable {
            SaveResult result;result.path=std::move(path);result.snapshot=std::move(snapshot);
            result.success=saveProject(result.path,result.snapshot,result.error);return result;
        });
    };
    auto saveDocument=[&](bool as) {
        if(floating.active()) {status="Enter commits the floating selection; Esc cancels it before saving.";return;}
        if(editingBusy() || picker.busy() || saveJob.valid()) return;
        pointer.finish(audio,image);
        if(as || projectFile.empty()) picker.show(window,FileAction::SaveProject);
        else saveNow(projectFile);
    };
    applyPending=[&] {
        auto action=pendingAction;auto path=pendingOpenPath;
        pendingAction=DocumentAction::None;pendingOpenPath.clear();saveThenContinue=false;
        if(action==DocumentAction::New) {
            pointer.finish(audio,image);int mode=image.selected().drawingMode();image=Spectrogram{};image.setDrawingMode(mode);pointer.history=EditHistory{pointer.history.limit()};
            audio.installImport(std::vector<float>(Spectrogram::sampleCount,0));pointer.time.start=0;
            projectFile.clear();savedImage=image;status="New project.";
        } else if(action==DocumentAction::Open) {
            if(path.empty()) picker.show(window,FileAction::OpenProject);
            else startImport(path,true);
        } else if(action==DocumentAction::Exit) running=false;
    };
    auto requestAction=[&](DocumentAction action,std::string path=std::string{}) {
        if(saveJob.valid()) {actionAfterSave=std::pair{action,std::move(path)};return;}
        if(floating.active()) cancelFloating();
        if(pointer.paintBusy()) {pointer.finish(audio,image);actionAfterStroke=std::pair{action,std::move(path)};return;}
        if(pendingDrawingMode) {pendingDrawingMode.reset();conversionDontShowDraft=false;}
        if(editingBusy() || picker.busy() || (encoder && action!=DocumentAction::Exit) || pendingAction!=DocumentAction::None) return;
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
        if(encoder) backgroundActivity.started(BackgroundActivity::Export);
        status=encoder?"Encoding MP3 at 320 kbps...":"MP3 export needs FFmpeg on PATH.";
        if(!encoder) {std::error_code ec;std::filesystem::remove(encoderTemp,ec);encoderTemp.clear();}
    };
    auto startSampleDump=[&](std::filesystem::path path) {
        if(sampleDumpJob.valid()) return;
        // Never let a diagnostic text export overwrite a selected .ssk file.
        if(path.extension()!=".txt") path+=".txt";
        pointer.finish(audio,image);
        SampleDumpContext context{fileText(projectFile),status,!image.sameSnapshot(savedImage),floating.active(),audio.documentRevision(),audio.renderedCount(),audio.samples()};
        auto snapshot=deferredShared<const Spectrogram>(image);
        sampleDumpPath=path;sampleDumpControl=std::make_shared<ImportControl>();status="Dumping sample values...";
        backgroundActivity.started(BackgroundActivity::Dump);
        sampleDumpJob=std::async(std::launch::async,[path,snapshot=std::move(snapshot),context=std::move(context),control=sampleDumpControl] {
            return dumpSampleValues(path,*snapshot,context,control.get());
        });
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
        if(pointer.paintBusy() && (mod&SDL_KMOD_CTRL) && (e.key.key==SDLK_S || e.key.key==SDLK_N || e.key.key==SDLK_O || e.key.key==SDLK_Z || e.key.key==SDLK_Y || e.key.key==SDLK_C || e.key.key==SDLK_X || e.key.key==SDLK_V)) {
            pointer.finish(audio,image);shortcutsAfterStroke.push_back(e);return;
        }
        if(!ImGui::GetIO().WantTextInput && (mod&SDL_KMOD_CTRL) && e.key.key==SDLK_D) {
            if(floating.active()) cancelFloating();pointer.finish(audio,image);pointer.down=false;pointer.canvasContact=false;pointer.selection.clear();return;
        }
        if(floating.active() && !ImGui::GetIO().WantTextInput) {
            if(e.key.key==SDLK_ESCAPE) {cancelFloating();return;}
            if(e.key.key==SDLK_RETURN || e.key.key==SDLK_KP_ENTER) {
                if(floating.deleteRequested) return;
                pointer.selection.release();pointer.selection.droppedAt.reset();pointer.finish(audio,image);pointer.down=false;pointer.canvasContact=false;
                floating.commitRequested=true;status="Committing floating selection...";return;
            }
        }
        if(!ImGui::GetIO().WantTextInput && !(mod&SDL_KMOD_GUI)) {
            for(int i=0;i<5;++i) if(toolHotkeys[size_t(i)]==ToolHotkey{e.key.key,normalizedModifiers(mod)}) {chooseTool(i);return;}
        }
        if(mod & (SDL_KMOD_ALT|SDL_KMOD_GUI)) return;
        if(mod&SDL_KMOD_CTRL) {
            if(e.key.key==SDLK_S) {saveDocument((mod&SDL_KMOD_SHIFT)!=0);return;}
            if(e.key.key==SDLK_N) {requestAction(DocumentAction::New);return;}
            if(e.key.key==SDLK_O) {requestAction(DocumentAction::Open);return;}
        }
        if(ImGui::GetIO().WantTextInput) return;
        if(floating.active()) {
            if(e.key.key==SDLK_ESCAPE || ((mod&SDL_KMOD_CTRL) && e.key.key==SDLK_Z)) {cancelFloating();return;}
            if((mod&SDL_KMOD_CTRL) && e.key.key==SDLK_Y) return;
        }
        if((mod&SDL_KMOD_CTRL) && (e.key.key==SDLK_C || e.key.key==SDLK_X || e.key.key==SDLK_V)) {
            launchSelection(e.key.key==SDLK_C?SelectionAction::Copy:e.key.key==SDLK_X?SelectionAction::Cut:SelectionAction::Paste);return;
        }
        if(e.key.key==SDLK_DELETE) {launchSelection(SelectionAction::Delete);return;}
        if(e.key.key==SDLK_ESCAPE) {
            pointer.finish(audio,image);if(pointer.selection.exists()) {pointer.selection.clear();return;}pointer.view.setZoom(1);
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
        }
    };
    auto overPanel=[&](ImVec2 point) {
        for(const char* name:std::array{"Brush","Layers","Waveform","Tools"}) {
            auto* panel=ImGui::FindWindowByName(name);
            if(panel && panel->WasActive && !panel->Hidden && panel->Rect().Contains(point)) return true;
        }
        return false;
    };
    bool pointerInWindow=true,lastFootprintVisible=false;int lastHandCursor=-1;
    auto dispatch=[&](const SDL_Event& e) {
        switch(e.type) {
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:pointerInWindow=penUi.active();break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:pointerInWindow=false;SDL_ShowCursor();break;
        case SDL_EVENT_WINDOW_MOUSE_ENTER:case SDL_EVENT_MOUSE_MOTION:
        case SDL_EVENT_PEN_MOTION:case SDL_EVENT_PEN_AXIS:case SDL_EVENT_PEN_DOWN:case SDL_EVENT_PEN_UP:pointerInWindow=true;break;
        default:break;
        }
        PenHistory::Packet penPacket;
        if(penHistory.take(e,penPacket)) {
            pointer.historyPacket(penPacket,!editingBusy() && !pendingDrawingMode && pendingAction==DocumentAction::None && !picker.busy() && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel),
                                  image,canvas,activeBrush(),audio);
            syncSample();syncSelection();return;
        }
        if(e.type>=SDL_EVENT_DROP_FILE && e.type<=SDL_EVENT_DROP_POSITION) {
            if(editingBusy() || pendingDrawingMode || pendingAction!=DocumentAction::None || picker.busy()) {if(e.type==SDL_EVENT_DROP_COMPLETE) draggingFile=false;return;}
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
        bool reservedCanvasKey=(e.type==SDL_EVENT_KEY_DOWN || e.type==SDL_EVENT_KEY_UP) && !ImGui::GetIO().WantTextInput &&
            (e.key.key==SDLK_SPACE || ((e.key.mod&SDL_KMOD_CTRL) && e.key.key==SDLK_D) || (floating.active() && (e.key.key==SDLK_RETURN || e.key.key==SDLK_KP_ENTER || e.key.key==SDLK_ESCAPE || e.key.key==SDLK_DELETE)));
        if(!reservedCanvasKey) penUi.process(e);
        if(reservedCanvasKey && e.type==SDL_EVENT_KEY_DOWN &&
           (((e.key.mod&SDL_KMOD_CTRL) && e.key.key==SDLK_D) || (floating.active() && (e.key.key==SDLK_ESCAPE || e.key.key==SDLK_RETURN || e.key.key==SDLK_KP_ENTER || e.key.key==SDLK_DELETE)))) {
            if(selectionJob.valid() && (e.key.key==SDLK_D || e.key.key==SDLK_ESCAPE)) {selectionControl->cancelRequested=true;pendingSelection.clear();}
            ImGui::ClosePopupsOverWindow(nullptr,false);shortcut(e);return;
        }
        if(captureToolHotkey>=0 && (e.type==SDL_EVENT_KEY_DOWN || e.type==SDL_EVENT_KEY_UP)) {
            if(e.type==SDL_EVENT_KEY_UP || e.key.repeat) return;
            if(e.key.key==SDLK_ESCAPE) {captureToolHotkey=-1;return;}
            auto key=e.key.key;int mods=normalizedModifiers(e.key.mod);
            if(key==SDLK_LCTRL || key==SDLK_RCTRL || key==SDLK_LSHIFT || key==SDLK_RSHIFT || key==SDLK_LALT || key==SDLK_RALT || key==SDLK_LGUI || key==SDLK_RGUI) return;
            bool reserved=key==SDLK_SPACE || key==SDLK_DELETE || (e.key.mod&SDL_KMOD_GUI) ||
                ((mods&1) && (key==SDLK_S || key==SDLK_N || key==SDLK_O || key==SDLK_Z || key==SDLK_Y || key==SDLK_C || key==SDLK_X || key==SDLK_V || key==SDLK_D));
            ToolHotkey binding{key,mods};
            for(int i=0;i<5;++i) if(i!=captureToolHotkey && toolHotkeys[size_t(i)]==binding) reserved=true;
            if(reserved) hotkeyMessage="That shortcut is reserved or already assigned.";
            else {toolHotkeys[size_t(captureToolHotkey)]=binding;captureToolHotkey=-1;}
            return;
        }
        if(selectionJob.valid()) {
            if(e.type==SDL_EVENT_KEY_DOWN && e.key.key==SDLK_ESCAPE && !e.key.repeat) selectionControl->cancelRequested=true;
            return;
        }
        if(conversionJob.valid()) {
            if(e.type==SDL_EVENT_KEY_DOWN && e.key.key==SDLK_ESCAPE && !e.key.repeat) conversionControl->cancelRequested=true;
            return;
        }
        if(importJob.valid()) {
            if(e.type==SDL_EVENT_KEY_DOWN && e.key.key==SDLK_ESCAPE && !e.key.repeat) importControl->cancelRequested=true;
            return;
        }
        if(pendingDrawingMode || pendingAction!=DocumentAction::None || picker.busy() || ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel)) return;
        shortcut(e);pointer.view.setLinear(image.selected().spectralMode);
        // SDL may deliver a new position before ImGui has updated HoveredWindow.
        // Hit-test panel geometry using the event itself, and keep active canvas
        // drags captured when they cross a floating panel.
        ImVec2 eventPoint{pointer.x,pointer.y};bool positional=true;
        switch(e.type) {
        case SDL_EVENT_MOUSE_MOTION:eventPoint={e.motion.x,e.motion.y};break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:case SDL_EVENT_MOUSE_BUTTON_UP:eventPoint={e.button.x,e.button.y};break;
        case SDL_EVENT_PEN_MOTION:eventPoint={e.pmotion.x,e.pmotion.y};break;
        case SDL_EVENT_PEN_DOWN:case SDL_EVENT_PEN_UP:eventPoint={e.ptouch.x,e.ptouch.y};break;
        case SDL_EVENT_PEN_AXIS:eventPoint={e.paxis.x,e.paxis.y};break;
        case SDL_EVENT_MOUSE_WHEEL:break;
        default:positional=false;break;
        }
        if(positional && !pointer.captured && !pointer.canvasContact && !pointer.panning && !pointer.zooming && !pointer.gesture.active() && overPanel(eventPoint)) return;
        if(floating.active() && floating.commitRequested && positional && !pointer.spaceHeld) return;
        pointer.event(e,image,canvas,activeBrush(),audio);syncSample();syncSelection();
    };
    if(performance) {
        image.enableColor();
        for(int row=panPerformance?0:380;row<(panPerformance?Spectrogram::rows:460);++row) for(int x=panPerformance?0:40;x<(panPerformance?image.width:340);++x) {
            image.energy[size_t(row)*image.width+x]=.4f;
            image.timbre[size_t(row)*image.width+x]=panPerformance?BarrelPicker::wave(double(x+row)/19,std::sin(float(x)/13+float(row)/17),false).scaled(.4f):WaveMix{0,.2f,.2f};
        }
        if(spectralPerformance) {image.setSpectralMode(true);image.phaseSeed=123;}
        if(!panPerformance) audio.requestRender(image);
    }
    while(running) {
        if(observedBackendRevision!=audioBackendRevision()) {
            observedBackendRevision=audioBackendRevision();audio.requestRender(image);
        }
        if(smoke && frames==2) pointer.enableBackgroundPainting();
        pointer.pollPaint(image,audio);
        if(!pointer.paintBusy() && !floating.active() && pointer.selection.drag==TimeSelection::Drag::Move) syncSelection();
        if(!selectionJob.valid() && pointer.selection.layer!=image.selected().layerIdentity) {
            if(floating.active()) cancelFloating();pointer.selection.clear();
        }
        if(selectionJob.valid() && selectionJob.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            auto completed=selectionJob.get();
            const bool wasScore=scoreBusy;scoreBusy=false;
            if(completed.cancelled || selectionControl->cancelRequested) {pointer.selection=pendingSelection;status=wasScore?"Stroke list cancelled.":"Selection operation cancelled.";}
            else if(!completed.error.empty()) {pointer.selection=pendingSelection;status=(wasScore?"Stroke list failed: ":"Selection operation failed: ")+completed.error;}
            else {
                if(completed.clipboard) selectionClipboard=std::move(completed.clipboard);
                if(completed.changed) {pointer.history.begin(image);image=std::move(*completed.document);if(pointer.history.commit(image,true)) audio.requestRender(image);}
                pointer.selection=completed.selection;
                if(completed.deletedFloat) {
                    floating.clear();lastAuditionedMove.reset();
                    if(!completed.changed) audio.requestRender(image,true);
                    status="Floating selection deleted; source gap kept.";
                } else status=wasScore?"Stroke list applied.":completed.revoiced?"Stroke sound updated.":"Selection ready.";
            }
            if(completed.deletedFloat && floating.active()) floating.deleteRequested=false;
            if(exitAfterSelection) {exitAfterSelection=false;requestAction(DocumentAction::Exit);}
        }
        if(pointer.sampling && pointer.altSample() && pointer.down) pointer.sampleAt(image,canvas,activeBrush());
        syncSample();
        if(!pointer.paintBusy()) {
            if(importAfterStroke) {auto request=std::move(*importAfterStroke);importAfterStroke.reset();startImport(request.first,request.second);}
            if(actionAfterStroke) {auto action=std::move(*actionAfterStroke);actionAfterStroke.reset();requestAction(action.first,std::move(action.second));}
            while(!shortcutsAfterStroke.empty()) {auto event=shortcutsAfterStroke.front();shortcutsAfterStroke.pop_front();shortcut(event);}
        }
        if(performance && eraserPerformance && frames>=3) {
            SDL_Event input{};input.type=frames==3?SDL_EVENT_MOUSE_BUTTON_DOWN:SDL_EVENT_MOUSE_MOTION;
            float x=canvas.min.x+canvas.w()*(.5f+.15f*std::sin(frames*.04f)),y=canvas.min.y+canvas.h()*pointer.view.normalizedY(420);
            if(frames==3) {input.button.button=SDL_BUTTON_LEFT;input.button.x=x;input.button.y=y;}
            else {input.motion.x=x;input.motion.y=y;}
            pointer.event(input,image,canvas,activeBrush(),audio);
        }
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
            {
                Spectrogram blank;PointerInput eraser;Brush tool{24,.65f,true,false};
                eraser.down=true;eraser.captured=true;eraser.pressure=1;
                eraser.x=(canvas.min.x+canvas.max.x)*.5f;eraser.y=(canvas.min.y+canvas.max.y)*.5f;
                auto requests=audio.requestedCount();eraser.paint(blank,canvas,tool);eraser.updateAudio(audio,blank);
                if(eraser.history.hasTransaction() || eraser.modified || eraser.paintRevision || requests!=audio.requestedCount()) {
                    SDL_Log("Unchanged erasing must not allocate history or queue audio rendering");result=13;running=false;
                }
            }
            {
                // Exercise mouse, native pen and modifier changes using the same
                // router as live input. Sampling must never start an undo edit.
                Spectrogram source;source.enableColor();
                WaveMix left{0,0,1,1,0,0},right{0,1,0,0,1,0};
                for(int row=0;row<source.rowCount();++row) for(int x=0;x<source.width;++x) {
                    source.energy[size_t(row)*source.width+x]=.4f;
                    source.timbre[size_t(row)*source.width+x]=(x<source.width/2?left:right).scaled(.4f);
                }
                auto original=source;auto requests=audio.requestedCount();
                auto checkSample=[&](bool ok,const char* message) {if(!ok) {SDL_Log("%s",message);result=16;running=false;}};
                for(bool pen:{false,true}) {
                    PointerInput input;Brush tool;input.view.zoom=1;input.time.zoom=1;
                    Rect area{{0,0},{400,200}};
                    auto point=[&](SDL_EventType type,float x) {
                        SDL_Event event{};event.type=type;
                        if(type==SDL_EVENT_PEN_DOWN || type==SDL_EVENT_PEN_UP) {event.ptouch.which=99;event.ptouch.x=x;event.ptouch.y=100;}
                        else if(type==SDL_EVENT_PEN_MOTION) {event.pmotion.which=99;event.pmotion.x=x;event.pmotion.y=100;}
                        else if(type==SDL_EVENT_MOUSE_MOTION) {event.motion.x=x;event.motion.y=100;}
                        else {event.button.button=SDL_BUTTON_LEFT;event.button.x=x;event.button.y=100;}
                        input.event(event,source,area,tool,audio);
                    };
                    auto down=pen?SDL_EVENT_PEN_DOWN:SDL_EVENT_MOUSE_BUTTON_DOWN;
                    auto move=pen?SDL_EVENT_PEN_MOTION:SDL_EVENT_MOUSE_MOTION;
                    auto up=pen?SDL_EVENT_PEN_UP:SDL_EVENT_MOUSE_BUTTON_UP;
                    auto mods=[&](SDL_Keymod mod) {SDL_Event e{};e.type=SDL_EVENT_KEY_DOWN;e.key.mod=mod;input.event(e,source,area,tool,audio);};
                    input.sampleTool=true;point(down,100);
                    checkSample(input.sampleCompleted && !input.sampleTool && tool.wave.pan()==-1,"One-shot Sample must copy left sine and disarm");
                    point(move,300);point(up,300);
                    checkSample(tool.wave.pan()==-1 && source==original,"A held one-shot contact must not sample twice or paint");
                    mods(SDL_KMOD_ALT);point(down,100);point(move,300);
                    checkSample(input.sampling && tool.wave.pan()==1 && tool.wave.weights().square==1,"Alt held contact must continuously copy pan and waveform");
                    point(move,500);checkSample(tool.wave.pan()==1,"Sampling outside canvas must retain last sound");
                    mods(SDL_KMOD_NONE);point(move,100);
                    checkSample(!input.sampling && tool.wave.pan()==1 && source==original,"Releasing Alt must retain sample and block painting until lift");
                    point(up,100);
                    mods(SDL_KMOD_CTRL|SDL_KMOD_ALT);point(down,100);point(move,130);
                    checkSample(input.gesture.mode==BrushDrag::Size && !input.sampling && tool.radius==15 && tool.wave.pan()==1,"Ctrl+Alt must resize ahead of sampling and hardness");
                    mods(SDL_KMOD_CTRL);point(move,150);
                    checkSample(input.gesture.mode==BrushDrag::Hardness && !input.sampling,"Ctrl alone must adjust hardness");
                    point(up,150);mods(SDL_KMOD_NONE);
                    input.sampleTool=true;mods(SDL_KMOD_CTRL|SDL_KMOD_ALT);point(down,100);point(move,140);
                    checkSample(input.gesture.mode==BrushDrag::Size && tool.wave.pan()==1,"Resize must also win with Sample selected");
                    point(up,140);mods(SDL_KMOD_NONE);
                    checkSample(!input.history.hasTransaction() && !input.paintRevision && source==original,"Sample and adjustment contacts must leave canvas/history unchanged");
                }
                checkSample(audio.requestedCount()==requests,"Sampling must not queue audio rendering");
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
            float viewX=(viewMenuControl.min.x+viewMenuControl.max.x)*.5f,viewY=(viewMenuControl.min.y+viewMenuControl.max.y)*.5f;
            if(frames==37) penEvent(SDL_EVENT_PEN_DOWN,viewX,viewY);
            if(frames==38) penEvent(SDL_EVENT_PEN_UP,viewX,viewY);
            if(frames==39) penEvent(SDL_EVENT_PEN_DOWN,centerX,centerY);
            if(frames==40) penEvent(SDL_EVENT_PEN_UP,centerX,centerY);
            if(frames==42) {
                verify(pointer.view.bottom==0,"View Full range did not reset the viewport");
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
            if(frames==73) {modifiers(SDL_KMOD_CTRL,true);penEvent(SDL_EVENT_PEN_DOWN,gx,cy);}
            if(frames==74) penEvent(SDL_EVENT_PEN_MOTION,gx-40,cy+40);
            if(frames==75) verify(drawBrush.hardness()<smokeGestureBrush.hardness(),"Ctrl left/down did not reduce hardness");
            if(frames==76) penEvent(SDL_EVENT_PEN_MOTION,gx+40,cy-40);
            if(frames==77) verify(drawBrush.hardness()>smokeGestureBrush.hardness(),"Ctrl right/up did not increase hardness");
            if(frames==78) penEvent(SDL_EVENT_PEN_UP,gx+40,cy-40);
            if(frames==79) modifiers(SDL_KMOD_NONE,false);
            if(frames==81) {
                verify(image.energy==smokeGestureImage && !pointer.gesture.active(),"Brush adjustment painted the canvas or stayed active");
                drawBrush=smokeGestureBrush;
                t.type=SDL_EVENT_PEN_PROXIMITY_OUT;t.pproximity.which=777;dispatch(t);
            }
            float zy=(zoomControl.min.y+zoomControl.max.y)/2;
            if(frames==82) penEvent(SDL_EVENT_PEN_DOWN,zoomControl.min.x+140,zy);
            if(frames==83) penEvent(SDL_EVENT_PEN_MOTION,zoomControl.min.x+156,zy);
            if(frames==84) penEvent(SDL_EVENT_PEN_UP,zoomControl.min.x+156,zy);
            if(frames==87) verify(pointer.time.zoom>1 && image.energy==smokeGestureImage && audio.playing==smokePlayback,
                                 "Horizontal zoom did not magnify the view or changed content/playback");
            if(frames==89) pointer.time.zoomAtPlayhead(1,audio.position()); // Set up the following zoom gesture checks.
            if(frames==94) {
                verify(pointer.time.zoom==1 && pointer.time.span()==2,"Zoom gesture setup must use the original time scale");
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
                verify(pointer.zooming && std::abs(pointer.view.zoom-2)<.00001f && std::abs(pointer.time.zoom-2)<.00001f,"Ctrl+Space mouse drag must zoom both axes");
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
                verify(pointer.zooming && std::abs(pointer.view.zoom-2)<.00001f,"Ctrl+Space pen drag must zoom");
                t.type=SDL_EVENT_WINDOW_FOCUS_LOST;dispatch(t);
                verify(!pointer.zooming && !pointer.spaceHeld && !pointer.down,"Focus loss must cancel canvas zoom");
                canvasKey(SDLK_ESCAPE,true,SDL_KMOD_NONE);
                canvasKey(SDLK_ESCAPE,false,SDL_KMOD_NONE);
                verify(pointer.view.zoom==1 && std::abs(pointer.time.zoom-2)<.00001f,"Escape must reset vertical zoom without changing horizontal zoom");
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
            if(frames==96) penEvent(SDL_EVENT_PEN_DOWN,canvasZoomControl.min.x+140,czy);
            if(frames==98) penEvent(SDL_EVENT_PEN_MOTION,canvasZoomControl.min.x+156,czy);
            if(frames==99) penEvent(SDL_EVENT_PEN_UP,canvasZoomControl.min.x+156,czy);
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
                verify(centerControl.max.y<canvas.min.y && zoomControl.max.y<canvas.min.y && canvasZoomControl.max.y<canvas.min.y,
                       "Reset and zoom controls must be above the canvas");
                verify(meterControl.max.y<canvas.min.y && tempoControl.max.y<canvas.min.y && tempoInputControl.max.y<canvas.min.y,
                       "Meter and tempo controls must be above the canvas");
                verify(std::abs(meterControl.min.y-spectrogramControl.min.y)<1 && std::abs(modeControl.min.y-meterControl.min.y)<1 &&
                       std::abs(modeControl.max.x-ImGui::FindWindowByName("Canvas")->WorkRect.Max.x)<2,
                       "Spectrogram and Mode must share the meter row and align to its right edge");
                verify(timeViewControl.max.y<canvas.min.y && canvas.max.y<rulerControl.min.y && rulerControl.max.y<playbackControl.min.y,
                       "The sample overview must precede the canvas, timeline, and playback buttons");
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
            if(frames==116) penEvent(SDL_EVENT_PEN_DOWN,tempoControl.min.x+30,ty);
            if(frames==118) penEvent(SDL_EVENT_PEN_MOTION,tempoControl.min.x+65,ty);
            if(frames==119) penEvent(SDL_EVENT_PEN_UP,tempoControl.min.x+65,ty);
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
                int band=y<50?3:x<30?0:x>110?2:1;
                barrelPicker.rotation=band;barrelPicker.stop();
                float rim=std::clamp((colorPickerControl.w()+26)*.025f,4.0f,9.0f),v=x<30?.02f:x>110?.98f:.5f;
                penEvent(down?SDL_EVENT_PEN_DOWN:SDL_EVENT_PEN_UP,(colorPickerControl.min.x+colorPickerControl.max.x)*.5f,colorPickerControl.min.y+(colorPickerControl.h()-rim)*v+rim);
            };
            auto useMouse=[&] {
                t.type=SDL_EVENT_PEN_PROXIMITY_OUT;t.pproximity.which=777;dispatch(t);
                mouse(SDL_EVENT_MOUSE_MOTION,canvas.max.y-40,canvas.min.x+340);
            };
            if(frames==135) pickWave(72,117,true);
            if(frames==136) pickWave(72,117,false);
            if(frames==138) {
                verify(drawBrush.wave.weights().triangle>.99f,"Triangle band must select pure triangle timbre");
                verify(colorPickerControl.min.x>=canvas.max.x && waveformControl.max.x<=1024,
                       "Picker and waveform preview must fit the right dock at minimum width");
                verify(colorPickerControl.h()>=52 && waveformControl.max.y<colorPickerControl.min.y,
                       "Waveform preview must remain above the barrel");
                auto headerBottom=[&](const char* name) {
                    auto* window=ImGui::FindWindowByName(name);
                    return window->DockNode && window->DockNode->TabBar?window->DockNode->TabBar->BarRect.Max.y:window->Pos.y+window->TitleBarHeight;
                };
                verify(brushPreviewControl.min.y>=headerBottom("Brush###Brush")+8 && colorPickerControl.min.y>=headerBottom("Waveform")+8 && layerCardControls[0].min.y>=headerBottom("Layers")+8,
                       "Every dock panel must leave a margin below its header");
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
            if(frames==155) {activeColorVision=ColorVision::Protanopia;pickWave(12,117,true);}
            if(frames==156) pickWave(12,117,false);
            if(frames==158) {verify(drawBrush.wave.weights().sine>.99f && drawBrush.wave.pan()<-.9f,"Sine band must select pure sine");useMouse();}
            if(frames==160) {activeColorVision=ColorVision::Deuteranopia;pickWave(132,117,true);}
            if(frames==161) pickWave(132,117,false);
            if(frames==162) {verify(drawBrush.wave.weights().square>.99f && drawBrush.wave.pan()>.9f,"Square band must select pure square");useMouse();}
            if(frames==164) {activeColorVision=ColorVision::Tritanopia;pickWave(72,117,true);}
            if(frames==165) pickWave(72,117,false);
            if(frames==166) {
                verify(smokeColored && image==*smokeColored && audio.playing==smokePlayback,"Picker editing must not paint or stop playback");
                useMouse();
            }
            float defaultX=(resetViewControl.min.x+resetViewControl.max.x)/2;
            float defaultY=(resetViewControl.min.y+resetViewControl.max.y)/2;
            if(frames==167) {activeColorVision=ColorVision::Off;penEvent(SDL_EVENT_PEN_DOWN,viewX,viewY);}
            if(frames==168) penEvent(SDL_EVENT_PEN_UP,viewX,viewY);
            if(frames==169) penEvent(SDL_EVENT_PEN_DOWN,defaultX,defaultY);
            if(frames==170) penEvent(SDL_EVENT_PEN_UP,defaultX,defaultY);
            if(frames==172) {
                verify(pointer.view.zoom==PitchViewport::initialZoom && pointer.time.zoom==TimeViewport::initialZoom,
                       "View Reset View must restore 3x canvas zoom and 0.87x horizontal scale");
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
                else if(selectionJob.valid()) {selectionControl->cancelRequested=true;exitAfterSelection=true;}
                else if(conversionJob.valid()) {conversionControl->cancelRequested=true;exitAfterConversion=true;}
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
            // Imported-audio smoke coverage ends here. Projects now contain
            // generated gestures only, so start the project lifecycle fixture.
            image=Spectrogram{};image.stampProject(.2f,float(image.rowForHz(220)),.03f,2,0,.4f,false,{},0);
            saveNow("smoke-project.ssk");image.stampProject(0,0,.01f,1,0,.25f,false,{},0);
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
            smokeUnsavedPreserved=pendingAction==DocumentAction::None && image.energy[0]==.25f && dirty();
            SDL_Event key{};key.type=SDL_EVENT_KEY_DOWN;key.key.key=SDLK_S;key.key.mod=SDL_KMOD_CTRL;dispatch(key);
            smokeProjectStage=31;smokeProjectFrame=frames;
        } else if(smoke && smokeProjectStage==31 && frames>smokeProjectFrame && !saveJob.valid()) {
            auto saved=loadProject("smoke-project.ssk");
            if(!smokeUnsavedPreserved || dirty() || !saved.image || saved.image->energy!=image.energy) {
                SDL_Log("Unsaved changes/keyboard Save smoke check failed");result=9;running=false;
            }
            smokeProjectImage=image;requestAction(DocumentAction::New);
            if(!projectFile.empty() || dirty() || audio.contentDuration()!=0) {SDL_Log("New project smoke check failed");result=9;running=false;}
            requestAction(DocumentAction::Open,"smoke-project.ssk");smokeProjectStage=4;
        }
        if(smoke && smokeProjectVerified && !smokeLayersVerified && !importJob.valid()) {
            auto verify=[&](bool ok,const char* message) {if(!ok) {SDL_Log("%s",message);result=11;running=false;}};
            auto penTap=[&](const Rect& control,bool down) {
                SDL_Event tap{};tap.type=down?SDL_EVENT_PEN_DOWN:SDL_EVENT_PEN_UP;tap.ptouch.which=777;tap.ptouch.windowID=SDL_GetWindowID(window);
                tap.ptouch.x=(control.min.x+control.max.x)/2;tap.ptouch.y=(control.min.y+control.max.y)/2;dispatch(tap);
            };
            auto mouse=[&](SDL_EventType type,float fraction) {
                SDL_Event event{};event.type=type;float x=canvas.min.x+canvas.w()*fraction,y=canvas.min.y+canvas.h()*.5f;
                if(type==SDL_EVENT_MOUSE_MOTION) {event.motion.x=x;event.motion.y=y;}
                else {event.button.button=SDL_BUTTON_LEFT;event.button.x=x;event.button.y=y;}
                dispatch(event);
            };
            if(smokeLayerFrame<0) {smokeLayerFrame=frames;smokeLayerBefore=image;penTap(layerAddControl,true);}
            int step=frames-smokeLayerFrame;
            if(step==2) penTap(layerAddControl,false);
            if(step==4) {verify(image.layerCount()==2 && image.selectedLayer==1 && image.selected().visible && !image.selected().muted,"Layer add must select a new independent paint grid");penTap(phaseControl,true);}
            if(step==6) penTap(phaseControl,false);
            if(step==8) {
                verify(drawBrush.randomPhase && image.selected().phaseSeeds.empty() && image.phaseSeed==0,"Phase checkbox must change only the brush, leaving existing layer audio unchanged");
                SDL_Event out{};out.type=SDL_EVENT_PEN_PROXIMITY_OUT;out.pproximity.which=777;dispatch(out);
                mouse(SDL_EVENT_MOUSE_MOTION,.45f);mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,.45f);
            }
            if(step==10) mouse(SDL_EVENT_MOUSE_MOTION,.65f);
            if(step==12) mouse(SDL_EVENT_MOUSE_BUTTON_UP,.65f);
            if(step==14) {
                auto& phases=image.selected().phaseSeeds;
                auto nonzero=std::find_if(phases.begin(),phases.end(),[](uint32_t seed) {return seed!=0;});
                verify(nonzero!=phases.end(),"New randomized strokes must store their own phase");
                if(nonzero!=phases.end()) smokeLayerSeed=*nonzero;
                verify(image.energy==smokeLayerBefore->energy && *std::max_element(image.selected().energy.begin(),image.selected().energy.end())>0,
                       "Layered drawing must preserve the original paint");penTap(layerRemoveControl,true);
            }
            if(step==16) penTap(layerRemoveControl,false);
            if(step==18) {
                verify(image.layerCount()==1,"Layer removal must remove only the selected track");
                SDL_Event key{};key.type=SDL_EVENT_KEY_DOWN;key.key.key=SDLK_Z;key.key.mod=SDL_KMOD_CTRL;dispatch(key);
                verify(image.layerCount()==2 && std::find(image.selected().phaseSeeds.begin(),image.selected().phaseSeeds.end(),smokeLayerSeed)!=image.selected().phaseSeeds.end() && drawBrush.randomPhase,"Undo must restore deleted stroke phases without changing the brush checkbox");
            }
            if(step==22) penTap(layerMuteControl,true);
            if(step==24) penTap(layerMuteControl,false);
            if(step==26) {verify(image.selected().muted && !image.muted,"Speaker icon must mute only the selected track");smokeSpectrumRevision=spectrumView.snapshot().revision;penTap(spectrogramControl,true);}
            if(step==28) penTap(spectrogramControl,false);
            if(step>=30) {
                verify(showSpectrogram,"Rendered spectrogram checkbox must toggle the canvas view");
                spectrumView.request(audio.samples());
                auto snapshot=spectrumView.snapshot();
                if(snapshot.image && snapshot.revision>smokeSpectrumRevision && !snapshot.updating && !audio.rendering) {
                    SDL_Event out{};out.type=SDL_EVENT_PEN_PROXIMITY_OUT;out.pproximity.which=777;dispatch(out);
                    mouse(SDL_EVENT_MOUSE_MOTION,.8f);smokeLayersVerified=true;
                }
            }
        }
        if(smoke && conversionJob.valid() && smokeModeFrame>=0) ++smokeModeFrame;
        if(smoke && smokeLayersVerified && !smokeModesVerified && !conversionJob.valid()) {
            auto verify=[&](bool ok,const char* message) {if(!ok) {SDL_Log("%s",message);result=12;running=false;}};
            auto penTap=[&](const Rect& control,bool down) {
                SDL_Event tap{};tap.type=down?SDL_EVENT_PEN_DOWN:SDL_EVENT_PEN_UP;tap.ptouch.which=777;tap.ptouch.windowID=SDL_GetWindowID(window);
                tap.ptouch.x=(control.min.x+control.max.x)/2;tap.ptouch.y=(control.min.y+control.max.y)/2;dispatch(tap);
            };
            auto mouse=[&](SDL_EventType type,float fraction) {
                SDL_Event event{};event.type=type;float x=canvas.min.x+canvas.w()*fraction,y=canvas.min.y+canvas.h()*.5f;
                if(type==SDL_EVENT_MOUSE_MOTION) {event.motion.x=x;event.motion.y=y;}
                else {event.button.button=SDL_BUTTON_LEFT;event.button.x=x;event.button.y=y;}
                dispatch(event);
            };
            if(smokeModeFrame<0) {smokeModeFrame=frames;smokeModeBefore=image;penTap(modeControl,true);}
            int step=frames-smokeModeFrame;
            if(step==2) penTap(modeControl,false);
            if(step==4) penTap(spectrumModeOption,true);
            if(step==6) penTap(spectrumModeOption,false);
            if(step==8) {
                verify(pendingDrawingMode && image==*smokeModeBefore && !pointer.view.linear,"Conversion warning must defer all document and scale changes");penTap(conversionCancelControl,true);
            }
            if(step==10) penTap(conversionCancelControl,false);
            if(step==12) {verify(!pendingDrawingMode && image==*smokeModeBefore && !suppressConversionWarning,"Cancel must preserve paint, mode, and warning preferences");penTap(modeControl,true);}
            if(step==14) penTap(modeControl,false);
            if(step==16) penTap(spectrumModeOption,true);
            if(step==18) penTap(spectrumModeOption,false);
            if(step==20) penTap(conversionSuppressControl,true);
            if(step==22) penTap(conversionSuppressControl,false);
            if(step==24) penTap(conversionOkControl,true);
            if(step==26) penTap(conversionOkControl,false);
            if(step==28) {
                verify(!pendingDrawingMode && suppressConversionWarning && image.selected().spectralMode && image.selected().rowCount()==Spectrogram::spectrumRows && pointer.view.linear,
                       "Spectrum mode must select FFT-bin painting and a linear Hz scale");penTap(layerMuteControl,true);
            }
            if(step==30) penTap(layerMuteControl,false);
            if(step==32) penTap(spectrogramControl,true);
            if(step==34) penTap(spectrogramControl,false);
            if(step==36) {
                verify(!showSpectrogram && !image.selected().muted,"Spectrum paint must remain editable in the paint view");
                SDL_Event out{};out.type=SDL_EVENT_PEN_PROXIMITY_OUT;out.pproximity.which=777;dispatch(out);
                drawBrush.radius=3;mouse(SDL_EVENT_MOUSE_MOTION,.35f);
                SDL_Event key{};key.type=SDL_EVENT_KEY_DOWN;key.key.key=SDLK_LSHIFT;key.key.mod=SDL_KMOD_SHIFT;dispatch(key);
                mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,.35f);
            }
            if(step==38) mouse(SDL_EVENT_MOUSE_MOTION,.65f);
            if(step==40) {
                mouse(SDL_EVENT_MOUSE_BUTTON_UP,.65f);SDL_Event key{};key.type=SDL_EVENT_KEY_UP;key.key.key=SDLK_LSHIFT;dispatch(key);
            }
            if(step==42) {
                verify(image.energy==smokeLayerBefore->energy,"Spectrum strokes must preserve other layers");
                smokeModeSpectrumRevision=spectrumView.snapshot().revision;penTap(spectrogramControl,true);
            }
            if(step==44) penTap(spectrogramControl,false);
            if(step>=46) {
                spectrumView.request(audio.samples());auto snapshot=spectrumView.snapshot();
                if(snapshot.image && snapshot.revision>smokeModeSpectrumRevision && !snapshot.updating && !audio.rendering) {
                    verify(showSpectrogram,"Spectrum mode must also display actual audio on the Hz scale");
                    SDL_Event out{};out.type=SDL_EVENT_PEN_PROXIMITY_OUT;out.pproximity.which=777;dispatch(out);
                    mouse(SDL_EVENT_MOUSE_MOTION,.8f);smokeModesVerified=true;
                }
            }
        }
        pointer.updateAudio(audio,image,showSpectrogram?33:50);
        if(auto choice=picker.poll()) {
            if(!choice->error.empty()) status=choice->error;
            else if(!choice->path.empty()) {
                if(choice->action==FileAction::Import) {
                    startImport(choice->path);
                } else if(choice->action==FileAction::OpenProject) {
                    startImport(choice->path,true);
                } else if(choice->action==FileAction::SaveProject) {
                    saveNow(filePath(choice->path));
                } else if(choice->action==FileAction::DumpSampleValues) {
                    startSampleDump(filePath(choice->path));
                } else exportAudio(*choice);
            }
            if((!choice->error.empty() || choice->path.empty()) && choice->action==FileAction::SaveProject) {
                saveThenContinue=false;pendingAction=DocumentAction::None;pendingOpenPath.clear();
            }
        }
        if(sampleDumpJob.valid() && sampleDumpJob.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            auto dumped=sampleDumpJob.get();
            if(dumped.cancelled) status="Sample dump cancelled.";
            else if(!dumped.success) status="Sample dump failed: "+dumped.error;
            else status="Sample values dumped to "+fileText(sampleDumpPath)+" ("+std::to_string(dumped.invalidValues)+" flagged values).";
        }
        if(saveJob.valid() && saveJob.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            auto saved=saveJob.get();
            if(!saved.success) {status="Save failed: "+saved.error;saveThenContinue=false;pendingAction=DocumentAction::None;actionAfterSave.reset();}
            else {
                projectFile=std::move(saved.path);savedImage=std::move(saved.snapshot);
                status=dirty()?"Project saved. Newer edits remain unsaved.":"Project saved.";
                if(saveThenContinue) {saveThenContinue=false;if(!dirty()) applyPending();}
                if(actionAfterSave) {auto action=std::move(*actionAfterSave);actionAfterSave.reset();requestAction(action.first,std::move(action.second));}
            }
        }
        if(conversionProgressVisible && conversionJob.valid() && conversionJob.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            auto converted=conversionJob.get();
            if(converted.cancelled || conversionControl->cancelRequested) status="Mode conversion cancelled. Existing canvas and sound preserved.";
            else if(!converted.image) status="Mode conversion failed: "+converted.error;
            else {
                pointer.history.begin(image);
                auto& target=image.layer(conversionJobLayer);
                auto children=std::move(target.layers);int selection=image.selectedLayer;
                target=std::move(*converted.image);target.layers=std::move(children);image.selectedLayer=selection;
                pointer.view.setLinear(image.selected().spectralMode);
                if(pointer.history.commit(image)) audio.requestRender(image);
                status="Drawing mode converted. Existing sound preserved.";
            }
            pointer.down=false;pointer.pen=false;pointer.activePen=0;pointer.modifiers=SDL_GetModState();
            if(exitAfterConversion) {exitAfterConversion=false;requestAction(DocumentAction::Exit);}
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
                if(importIsProject) {pointer.history=EditHistory{pointer.history.limit()};projectFile=filePath(importName);savedImage=image;status="Project opened.";}
                else {pointer.history.commit(image);status="Imported audio. Draw or erase to edit.";}
                audio.installImport(std::move(imported.audio),std::move(imported.rightAudio),std::move(imported.caches));pointer.time.start=0;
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
        if(smoke && smokeModesVerified && smokeLayersVerified && smokeProjectVerified && !audio.rendering && !smokeDockVerified) {
            auto* panel=ImGui::FindWindowByName("Brush###Brush");
            auto sendMouse=[&](SDL_EventType type,ImVec2 point) {
                SDL_Event e{};e.type=type;
                if(type==SDL_EVENT_MOUSE_MOTION) {e.motion.windowID=SDL_GetWindowID(window);e.motion.x=point.x;e.motion.y=point.y;}
                else {e.button.windowID=SDL_GetWindowID(window);e.button.button=SDL_BUTTON_LEFT;e.button.x=point.x;e.button.y=point.y;}
                dispatch(e);
                SDL_SetBooleanProperty(SDL_GetGlobalProperties(),"drawdaw.pen_active",true); // Keep OS cursor polling out of synthetic UI input.
            };
            if(smokeDockStage==0) {
                smokeBeforeDock=image;
                smokeDockFrom={panel->Pos.x+panel->Size.x-45,panel->Pos.y+12};smokeDockTo={canvas.min.x+300,canvas.min.y+30};
                SDL_Event out{};out.type=SDL_EVENT_PEN_PROXIMITY_OUT;out.pproximity.which=777;dispatch(out);
                sendMouse(SDL_EVENT_MOUSE_MOTION,smokeDockFrom);
            }
            if(smokeDockStage==2) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,smokeDockFrom);
            if(smokeDockStage==4 || smokeDockStage==5) sendMouse(SDL_EVENT_MOUSE_MOTION,smokeDockTo);
            if(smokeDockStage==7) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,smokeDockTo);
            if(smokeDockStage==10) {
                if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-floating-panel.bmp");SDL_DestroySurface(shot);}
                if((panel->DockNode && ImGui::DockNodeGetRootNode(panel->DockNode)->IsDockSpace()) || image!=*smokeBeforeDock) {SDL_Log("Dragging empty Brush title-bar space must undock without painting");result=11;running=false;}
                // Click the floating panel where it overlaps the canvas.
                sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,{panel->Pos.x+20,panel->Pos.y+50});
            }
            if(smokeDockStage==12) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,{panel->Pos.x+20,panel->Pos.y+50});
            if(smokeDockStage==14) {
                if(image!=*smokeBeforeDock) {SDL_Log("Floating panel input must not paint through to the canvas");result=11;running=false;}
                resetDockLayout=true;
            }
            if(smokeDockStage==17) {
                if(!panel->DockId || !ImGui::FindWindowByName("Layers")->DockId) {SDL_Log("Reset panel layout must redock Brush and Layers");result=11;running=false;}
            }
            auto* layers=ImGui::FindWindowByName("Layers");
            if(smokeDockStage==18 || smokeDockStage==30 || smokeDockStage==42) {
                smokeDockFrom={panel->Pos.x+panel->Size.x-45,panel->Pos.y+12};
                if(smokeDockStage==18) smokeDockTo={layers->Pos.x+20,layers->Pos.y+layers->Size.y*.5f};
                if(smokeDockStage==30) smokeDockTo={layers->Pos.x+layers->Size.x*.5f,layers->Pos.y+layers->Size.y-20};
                if(smokeDockStage==42) smokeDockTo={layers->Pos.x+60,layers->Pos.y+12};
                sendMouse(SDL_EVENT_MOUSE_MOTION,smokeDockFrom);
            }
            if(smokeDockStage==20 || smokeDockStage==32 || smokeDockStage==44) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,smokeDockFrom);
            if(smokeDockStage==22 || smokeDockStage==23 || smokeDockStage==34 || smokeDockStage==35 || smokeDockStage==46 || smokeDockStage==47)
                sendMouse(SDL_EVENT_MOUSE_MOTION,smokeDockTo);
            if(smokeDockStage==25 || smokeDockStage==37 || smokeDockStage==49) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,smokeDockTo);
            if(smokeDockStage==28 || smokeDockStage==40) {
                bool side=smokeDockStage==28;
                auto* parent=panel->DockNode?panel->DockNode->ParentNode:nullptr;
                bool valid=parent && layers->DockNode && layers->DockNode->ParentNode==parent && parent->SplitAxis==(side?ImGuiAxis_X:ImGuiAxis_Y);
                if(!valid || image!=*smokeBeforeDock) {SDL_Log("Panel edge drops must create %s docks without painting",side?"side-by-side":"stacked");result=11;running=false;}
                if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,side?"smoke-panels-side-by-side.bmp":"smoke-panels-stacked.bmp");SDL_DestroySurface(shot);}
            }
            if(smokeDockStage==52) {
                if(!panel->DockNode || panel->DockNode!=layers->DockNode || panel->DockNode->Windows.Size!=2 || image!=*smokeBeforeDock) {
                    SDL_Log("Dropping onto the tab bar must group panel tabs without painting");result=11;running=false;
                }
                resetDockLayout=true;
            }
            auto selectedTitle=layerTitleControls[size_t(image.selectedLayer)];
            ImVec2 namePoint{selectedTitle.min.x+12,(selectedTitle.min.y+selectedTitle.max.y)*.5f};
            if(smokeDockStage==56) sendMouse(SDL_EVENT_MOUSE_MOTION,namePoint);
            if(smokeDockStage==58 || smokeDockStage==60) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,namePoint);
            if(smokeDockStage==59 || smokeDockStage==61) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,namePoint);
            if(smokeDockStage==62) {
                if(renamingLayer!=image.selected().layerIdentity) {SDL_Log("Double-clicking a layer title must start renaming");result=11;running=false;}
            }
            if(smokeDockStage==66) {
                if(!ImGui::GetIO().WantTextInput) {SDL_Log("Layer rename field must acquire text focus");result=11;running=false;}
                SDL_Event text{};text.type=SDL_EVENT_TEXT_INPUT;text.text.windowID=SDL_GetWindowID(window);text.text.text="Bass layer";dispatch(text);
            }
            if(smokeDockStage==68 || smokeDockStage==69) {
                SDL_Event enter{};enter.type=smokeDockStage==68?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;
                enter.key.windowID=SDL_GetWindowID(window);enter.key.key=SDLK_RETURN;enter.key.scancode=SDL_SCANCODE_RETURN;dispatch(enter);
            }
            if(smokeDockStage==72) {
                auto seed=image.selected().phaseSeed;std::string error;
                bool valid=image.selected().layerName=="Bass layer" && pointer.history.undo(image) && image.selected().layerName!="Bass layer" && image.selected().phaseSeed==seed &&
                    pointer.history.redo(image) && image.selected().layerName=="Bass layer" && image.selected().phaseSeed==seed && saveProject("smoke-renamed.ssk",image,error);
                auto loaded=loadProject("smoke-renamed.ssk");
                if(!valid || !loaded.image || loaded.image->layer(image.selectedLayer).layerName!="Bass layer") {SDL_Log("Layer renaming must save, undo, and redo without changing phase");result=11;running=false;}
            }
            auto volumeRect=layerVolumeControls[size_t(image.selectedLayer)];
            ImVec2 volumePoint{volumeRect.min.x+16,(volumeRect.min.y+volumeRect.max.y)*.5f};
            if(smokeDockStage==74) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,volumePoint);
            if(smokeDockStage==76) sendMouse(SDL_EVENT_MOUSE_MOTION,volumePoint);
            if(smokeDockStage==78) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,volumePoint);
            if(smokeDockStage==81) {
                if(image.selected().layerGain>=.9f || image.layerGain!=1) {SDL_Log("Each layer volume slider must affect only its own layer");result=11;running=false;}
                smokeBeforeDock=image;smokeNavigationPlaying=audio.playing;
            }
            ImVec2 overviewPoint{timeViewControl.min.x+timeViewControl.w()*.6f,(timeViewControl.min.y+timeViewControl.max.y)*.5f};
            if(smokeDockStage==82) sendMouse(SDL_EVENT_MOUSE_MOTION,overviewPoint);
            if(smokeDockStage==84) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,overviewPoint);
            overviewPoint.x=timeViewControl.min.x+timeViewControl.w()*.75f;
            if(smokeDockStage==86) sendMouse(SDL_EVENT_MOUSE_MOTION,overviewPoint);
            if(smokeDockStage==88) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,overviewPoint);
            if(smokeDockStage==91) {
                // SDL rounds pointer positions to pixels; allow one pixel of sample time.
                if(std::abs(pointer.time.start-image.seconds()*.75f)>std::max(.0001f,image.seconds()/timeViewControl.w()) || image!=*smokeBeforeDock || audio.playing!=smokeNavigationPlaying) {
                    SDL_Log("The overview must navigate by whole-sample timestamps without editing or changing playback");result=11;running=false;
                }
            }
            if(smokeDockStage==92) {pointer.time.start=0;audio.seek(std::min(audio.contentDuration(),pointer.time.span())*.2f);}
            ImVec2 playheadPoint{(playheadControl.min.x+playheadControl.max.x)*.5f,(playheadControl.min.y+playheadControl.max.y)*.5f};
            if(smokeDockStage==94) sendMouse(SDL_EVENT_MOUSE_MOTION,playheadPoint);
            if(smokeDockStage==96) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,playheadPoint);
            playheadPoint.x=rulerControl.min.x+rulerControl.w()*.4f;
            if(smokeDockStage==98) sendMouse(SDL_EVENT_MOUSE_MOTION,playheadPoint);
            if(smokeDockStage==100) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,playheadPoint);
            if(smokeDockStage==103) {
                float target=std::clamp(pointer.time.timeAt(.4f),0.0f,audio.contentDuration());
                if(std::abs(audio.position()-target)>(smokeNavigationPlaying?.15f:.02f) || image!=*smokeBeforeDock || audio.playing!=smokeNavigationPlaying) {
                    SDL_Log("Dragging the playhead arrow must seek without painting or toggling playback");result=11;running=false;
                }
                smokeBeforeVisibility=image;smokeVisibilityPcm=audio.samples();smokeVisibilityRequests=audio.requestedCount();
                smokeHiddenRevision=spectrumView.snapshot().revision;smokeVisibilityDeadline=SDL_GetTicks()+5000;
            }
            auto eyeRect=layerVisibilityControls[size_t(image.selectedLayer)];
            ImVec2 eyePoint{(eyeRect.min.x+eyeRect.max.x)*.5f,(eyeRect.min.y+eyeRect.max.y)*.5f};
            if(smokeDockStage==106 || smokeDockStage==116 || smokeDockStage==130 || smokeDockStage==136) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,eyePoint);
            if(smokeDockStage==108 || smokeDockStage==118 || smokeDockStage==132 || smokeDockStage==138) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,eyePoint);
            if(smokeDockStage==111) {
                if(image.selected().visible || !image.visible || image.selected().muted || audio.samples()!=smokeVisibilityPcm || audio.requestedCount()!=smokeVisibilityRequests) {
                    SDL_Log("The eye must hide only its layer without changing mute or playback PCM");result=11;running=false;
                }
            }
            if(smokeDockStage==114) {
                auto snapshot=spectrumView.snapshot();
                if(snapshot.revision<=smokeHiddenRevision || snapshot.updating) {
                    if(SDL_GetTicks()>smokeVisibilityDeadline) {SDL_Log("Hidden-layer spectrogram must finish its display-only update");result=11;running=false;}
                    --smokeDockStage;
                }
            }
            if(smokeDockStage==121 && (!image.selected().visible || audio.samples()!=smokeVisibilityPcm)) {SDL_Log("Showing strokes must restore visibility without replacing audio");result=11;running=false;}
            auto spectrumPoint=ImVec2{(spectrogramControl.min.x+spectrogramControl.max.x)*.5f,(spectrogramControl.min.y+spectrogramControl.max.y)*.5f};
            if(smokeDockStage==124 || smokeDockStage==142) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,spectrumPoint);
            if(smokeDockStage==126 || smokeDockStage==144) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,spectrumPoint);
            if(smokeDockStage==129 || smokeDockStage==135 || smokeDockStage==141) {
                auto frame=canvasWorker.snapshot();
                bool ready=frame && frame->revision==audio.documentRevision()+pointer.paintRevision+visibilityRevision && canvasUpload==frame->serial;
                if(!ready) {
                    if(SDL_GetTicks()>smokeVisibilityDeadline) {SDL_Log("Paint canvas worker did not publish its visibility update");result=11;running=false;}
                    --smokeDockStage;
                } else {
                    smokeVisibilityDeadline=SDL_GetTicks()+5000;
                    if(smokeDockStage==129) smokeVisiblePixels=canvasRaster.pixels;
                    if(smokeDockStage==135 && (image.selected().visible || canvasRaster.pixels==smokeVisiblePixels)) {SDL_Log("The eye must remove the layer from the paint canvas");result=11;running=false;}
                    if(smokeDockStage==141 && (!image.selected().visible || canvasRaster.pixels!=smokeVisiblePixels)) {SDL_Log("Showing paint must restore the original raster exactly");result=11;running=false;}
                }
            }
            if(smokeDockStage==147) {
                if(!showSpectrogram || image!=*smokeBeforeVisibility || audio.samples()!=smokeVisibilityPcm || audio.requestedCount()!=smokeVisibilityRequests) {
                    SDL_Log("Visibility and view toggles must preserve paint and playback");result=11;running=false;
                }
            }
            auto toolPoint=[&](int tool) {auto r=toolControls[size_t(tool)];return ImVec2{(r.min.x+r.max.x)*.5f,(r.min.y+r.max.y)*.5f};};
            if(smokeDockStage==148 || smokeDockStage==156 || smokeDockStage==162) sendMouse(SDL_EVENT_MOUSE_MOTION,toolPoint(smokeDockStage==148?2:smokeDockStage==156?1:0));
            if(smokeDockStage==150 || smokeDockStage==158 || smokeDockStage==164) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,toolPoint(smokeDockStage==150?2:smokeDockStage==158?1:0));
            if(smokeDockStage==152 || smokeDockStage==160 || smokeDockStage==166) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,toolPoint(smokeDockStage==152?2:smokeDockStage==160?1:0));
            if(smokeDockStage==155 && (!eraseTool || selectTool)) {SDL_Log("Erase toolbar button must activate erasing");result=12;running=false;}
            if(smokeDockStage==161 && (eraseTool || selectTool)) {SDL_Log("Brush toolbar button must activate drawing");result=12;running=false;}
            if(smokeDockStage==167 && (!selectTool || pointer.paintingEnabled)) {SDL_Log("Select toolbar button must disable painting");result=12;running=false;}
            ImVec2 selectPoint{canvas.min.x+100,canvas.min.y+100};
            if(smokeDockStage==168) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,selectPoint);
            if(smokeDockStage==170) sendMouse(SDL_EVENT_MOUSE_MOTION,{selectPoint.x+60,selectPoint.y+30});
            if(smokeDockStage==172) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,{selectPoint.x+60,selectPoint.y+30});
            if(smokeDockStage==175 && image!=*smokeBeforeVisibility) {SDL_Log("Select must leave paint untouched");result=12;running=false;}
            if(smokeDockStage==176) {captureToolHotkey=1;hotkeyMessage.clear();}
            auto bindingKey=[&](SDL_Keycode code,SDL_Keymod mod=SDL_KMOD_NONE) {
                SDL_Event e{};e.type=SDL_EVENT_KEY_DOWN;e.key.key=code;e.key.mod=mod;dispatch(e);
                e.type=SDL_EVENT_KEY_UP;e.key.mod=SDL_KMOD_NONE;dispatch(e);
            };
            if(smokeDockStage==178) bindingKey(SDLK_SPACE);
            if(smokeDockStage==180 && (captureToolHotkey!=1 || hotkeyMessage.empty())) {SDL_Log("Reserved playback shortcut must be rejected");result=12;running=false;}
            if(smokeDockStage==182) {hotkeyMessage.clear();bindingKey(SDLK_E);}
            if(smokeDockStage==184 && (captureToolHotkey!=1 || hotkeyMessage.empty())) {SDL_Log("Duplicate tool shortcuts must be rejected");result=12;running=false;}
            if(smokeDockStage==186) bindingKey(SDLK_Q,SDL_KMOD_SHIFT);
            if(smokeDockStage==188) {
                bindingKey(SDLK_B);
                if(!selectTool || captureToolHotkey!=-1 || toolHotkeys[1]!=ToolHotkey{SDLK_Q,2}) {SDL_Log("Rebinding must replace the old tool shortcut");result=12;running=false;}
            }
            if(smokeDockStage==190) {
                bindingKey(SDLK_Q,SDL_KMOD_SHIFT);
                if(selectTool || eraseTool || !pointer.paintingEnabled || image!=*smokeBeforeVisibility) {SDL_Log("Rebound shortcut must activate Brush without editing paint");result=12;running=false;}
                toolHotkeys=defaultToolHotkeys;
            }
            auto phasePoint=ImVec2{(phaseControl.min.x+phaseControl.max.x)*.5f,(phaseControl.min.y+phaseControl.max.y)*.5f};
            if(smokeDockStage==192) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,phasePoint);
            if(smokeDockStage==194) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,phasePoint);
            if(smokeDockStage==197 && (drawBrush.randomPhase || image!=*smokeBeforeVisibility || audio.samples()!=smokeVisibilityPcm || audio.requestedCount()!=smokeVisibilityRequests)) {
                SDL_Log("Toggling phase must not change existing paint, PCM or render requests");result=12;running=false;
            }
            auto centerOf=[](const Rect& rect) {return ImVec2{(rect.min.x+rect.max.x)*.5f,(rect.min.y+rect.max.y)*.5f};};
            if(smokeDockStage==200) {barrelPicker.stop();barrelPicker.rotation=5;barrelPicker.snapNearest=true;barrelPicker.freeSpin=false;smokeBarrelSelection=drawBrush.wave;}
            if(smokeDockStage==201) sendMouse(SDL_EVENT_MOUSE_MOTION,centerOf(barrelSpinControl));
            if(smokeDockStage==202) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(barrelSpinControl));
            if(smokeDockStage==204) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(barrelSpinControl));
            if(smokeDockStage==206 && !barrelPicker.freeSpin) {SDL_Log("Free spin checkbox must accept native input");result=13;running=false;}
            auto dialPoint=centerOf(barrelKnobControl);
            if(smokeDockStage==207) sendMouse(SDL_EVENT_MOUSE_MOTION,dialPoint);
            if(smokeDockStage==208) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,dialPoint);
            if(smokeDockStage==210) sendMouse(SDL_EVENT_MOUSE_MOTION,{dialPoint.x-30,dialPoint.y});
            if(smokeDockStage==211) sendMouse(SDL_EVENT_MOUSE_MOTION,{dialPoint.x-70,dialPoint.y});
            if(smokeDockStage==212) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,{dialPoint.x-70,dialPoint.y});
            if(smokeDockStage==214) smokeBarrelRotation=barrelPicker.rotation;
            if(smokeDockStage==218 && (std::abs(BarrelPicker::distance(barrelPicker.rotation-smokeBarrelRotation))<.001 || drawBrush.wave!=smokeBarrelSelection)) {
                SDL_Log("Knob flick must carry view momentum without changing the selected sound");result=13;running=false;
            }
            if(smokeDockStage==220) sendMouse(SDL_EVENT_MOUSE_MOTION,centerOf(barrelSpinControl));
            if(smokeDockStage==221) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(barrelSpinControl));
            if(smokeDockStage==223) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(barrelSpinControl));
            if(smokeDockStage==225 && (barrelPicker.freeSpin || barrelPicker.velocity!=0)) {SDL_Log("Disabling Free spin must stop momentum");result=13;running=false;}
            if(smokeDockStage==226) sendMouse(SDL_EVENT_MOUSE_MOTION,centerOf(barrelSnapControl));
            if(smokeDockStage==228) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(barrelSnapControl));
            if(smokeDockStage==230) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(barrelSnapControl));
            if(smokeDockStage==232) {if(barrelPicker.snapNearest) {SDL_Log("Snap nearest must be switchable");result=13;running=false;}barrelPicker.rotation=4.5;}
            auto barrelPoint=centerOf(colorPickerControl);
            if(smokeDockStage==234) sendMouse(SDL_EVENT_MOUSE_MOTION,barrelPoint);
            if(smokeDockStage==235) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,barrelPoint);
            if(smokeDockStage==237) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,barrelPoint);
            if(smokeDockStage==239) {
                auto weights=drawBrush.wave.weights();
                if(std::abs(weights.sine-.5f)>.01f || std::abs(weights.square-.5f)>.01f || weights.triangle!=0) {SDL_Log("Native barrel selection must support literal sine/square blending");result=13;running=false;}
            }
            if(smokeDockStage==240) {barrelPicker.snapNearest=true;barrelPicker.rotation=5.08;}
            if(smokeDockStage==242) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,barrelPoint);
            if(smokeDockStage==244) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,barrelPoint);
            if(smokeDockStage==246 && drawBrush.wave.weights().square<.999f) {SDL_Log("Native near-landmark selection must snap to a pure waveform");result=13;running=false;}
            if(smokeDockStage==248) {drawBrush.wave=BarrelPicker::wave(4.35,-.35f,false);barrelPicker.rotation=4.6;}
            if(smokeDockStage==252) if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-barrel.bmp");SDL_DestroySurface(shot);}
            if(smokeDockStage==254) {
                drawBrush.wave=smokeBarrelSelection;
                if(image!=*smokeBeforeVisibility || audio.samples()!=smokeVisibilityPcm || audio.requestedCount()!=smokeVisibilityRequests) {SDL_Log("Barrel controls must leave existing paint and audio unchanged");result=13;running=false;}
            }
            auto canvasMiddle=ImVec2{(canvas.min.x+canvas.max.x)*.5f,(canvas.min.y+canvas.max.y)*.5f};
            if(smokeDockStage==256) sendMouse(SDL_EVENT_MOUSE_MOTION,canvasMiddle);
            if(smokeDockStage==258 && (!lastFootprintVisible || SDL_CursorVisible())) {SDL_Log("A canvas brush must replace the native cursor only while actually hovered");result=14;running=false;}
            if(smokeDockStage==259) sendMouse(SDL_EVENT_MOUSE_MOTION,centerOf(brushPreviewControl));
            if(smokeDockStage==261 && (lastFootprintVisible || !SDL_CursorVisible() || ImGui::GetMouseCursor()==ImGuiMouseCursor_None)) {
                SDL_Log("Panel-filtered movement must immediately restore the native cursor and hide the brush");result=14;running=false;
            }
            if(smokeDockStage==262) sendMouse(SDL_EVENT_MOUSE_MOTION,canvasMiddle);
            if(smokeDockStage==264) {SDL_Event leave{};leave.type=SDL_EVENT_WINDOW_MOUSE_LEAVE;leave.window.windowID=SDL_GetWindowID(window);dispatch(leave);}
            if(smokeDockStage==266 && (lastFootprintVisible || !SDL_CursorVisible())) {SDL_Log("Window leave must release a stale canvas brush cursor");result=14;running=false;}
            if(smokeDockStage==270) {
                SDL_Event enter{};enter.type=SDL_EVENT_WINDOW_MOUSE_ENTER;enter.window.windowID=SDL_GetWindowID(window);dispatch(enter);
                chooseTool(0);sendMouse(SDL_EVENT_MOUSE_MOTION,canvasMiddle);
            }
            if(smokeDockStage==275 && (lastFootprintVisible || SDL_CursorVisible() || ImGui::GetMouseCursor()!=ImGuiMouseCursor_None)) {SDL_Log("Select must show its I-shaped icon instead of the native cursor inside the canvas");result=14;running=false;}
            if(smokeDockStage==277) {chooseTool(1);sendMouse(SDL_EVENT_MOUSE_MOTION,centerOf(brushPreviewControl));}
            if(smokeDockStage==278) {
                smokeCursorBrush=drawBrush;pointer.modifiers=SDL_Keymod(SDL_KMOD_ALT|SDL_KMOD_CTRL);
                pointer.gesture.begin(BrushDrag::Size,canvasMiddle.x,canvasMiddle.y,drawBrush);
                sendMouse(SDL_EVENT_MOUSE_MOTION,{canvas.max.x+20,canvasMiddle.y});
            }
            if(smokeDockStage==282 && (lastFootprintVisible || !SDL_CursorVisible() || !pointer.gesture.active())) {
                SDL_Log("A captured resize gesture outside the canvas must prioritize the actual mouse cursor");result=14;running=false;
            }
            if(smokeDockStage==284) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,{canvas.max.x+20,canvasMiddle.y});
            if(smokeDockStage==286) {pointer.modifiers=SDL_KMOD_NONE;pointer.gesture.end();drawBrush=smokeCursorBrush;}
            auto pickerMiddle=centerOf(colorPickerControl);
            float pickerRim=std::clamp((colorPickerControl.w()+26)*.025f,4.0f,9.0f),pickerHeight=colorPickerControl.h()-pickerRim;
            if(smokeDockStage==290) {smokeCursorBrush=drawBrush;barrelPicker.stop();barrelPicker.rotation=4.5;}
            if(smokeDockStage==292) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,pickerMiddle);
            if(smokeDockStage==294) sendMouse(SDL_EVENT_MOUSE_MOTION,{colorPickerControl.max.x+80,colorPickerControl.min.y+pickerHeight*.25f});
            if(smokeDockStage==296 && (!barrelPicker.picking || std::abs(drawBrush.wave.pan()+.5f)>.03f)) {SDL_Log("A held picker drag must continue changing pan outside its side");result=15;running=false;}
            if(smokeDockStage==297) sendMouse(SDL_EVENT_MOUSE_MOTION,{pickerMiddle.x,colorPickerControl.min.y-50});
            if(smokeDockStage==299 && drawBrush.wave.pan()!=-1) {SDL_Log("Dragging above the picker must clamp to hard left");result=15;running=false;}
            if(smokeDockStage==300) sendMouse(SDL_EVENT_MOUSE_MOTION,{pickerMiddle.x,colorPickerControl.max.y+60});
            if(smokeDockStage==302 && drawBrush.wave.pan()!=1) {SDL_Log("Dragging below the picker must clamp to hard right");result=15;running=false;}
            if(smokeDockStage==303) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,{pickerMiddle.x,colorPickerControl.max.y+60});
            if(smokeDockStage==305) sendMouse(SDL_EVENT_MOUSE_MOTION,pickerMiddle);
            if(smokeDockStage==307 && (barrelPicker.picking || drawBrush.wave.pan()!=1)) {SDL_Log("Releasing outside must end picker capture without another selection");result=15;running=false;}
            auto pickerPen=[&](SDL_EventType type,ImVec2 point) {
                SDL_Event pen{};pen.type=type;
                if(type==SDL_EVENT_PEN_MOTION) {pen.pmotion.which=777;pen.pmotion.windowID=SDL_GetWindowID(window);pen.pmotion.x=point.x;pen.pmotion.y=point.y;}
                else {pen.ptouch.which=777;pen.ptouch.windowID=SDL_GetWindowID(window);pen.ptouch.x=point.x;pen.ptouch.y=point.y;}
                dispatch(pen);
            };
            if(smokeDockStage==310) pickerPen(SDL_EVENT_PEN_DOWN,pickerMiddle);
            if(smokeDockStage==312) pickerPen(SDL_EVENT_PEN_MOTION,{colorPickerControl.min.x-80,colorPickerControl.min.y+pickerHeight*.75f});
            if(smokeDockStage==314 && (!barrelPicker.picking || lastFootprintVisible || std::abs(drawBrush.wave.pan()-.5f)>.03f)) {SDL_Log("A native pen picker drag must follow its clamped position outside the side without showing a painting cursor");result=15;running=false;}
            if(smokeDockStage==315) pickerPen(SDL_EVENT_PEN_MOTION,{colorPickerControl.max.x+100,colorPickerControl.max.y+100});
            if(smokeDockStage==317 && drawBrush.wave.pan()!=1) {SDL_Log("A pen outside a picker corner must reach the best-fit edge");result=15;running=false;}
            if(smokeDockStage==318) pickerPen(SDL_EVENT_PEN_UP,{colorPickerControl.max.x+100,colorPickerControl.max.y+100});
            if(smokeDockStage==320) pickerPen(SDL_EVENT_PEN_MOTION,pickerMiddle);
            if(smokeDockStage==322 && (barrelPicker.picking || drawBrush.wave.pan()!=1)) {SDL_Log("Pen release outside must end picker capture");result=15;running=false;}
            if(smokeDockStage==324) {
                SDL_Event out{};out.type=SDL_EVENT_PEN_PROXIMITY_OUT;out.pproximity.which=777;dispatch(out);drawBrush=smokeCursorBrush;
                if(image!=*smokeBeforeVisibility || audio.samples()!=smokeVisibilityPcm || audio.requestedCount()!=smokeVisibilityRequests) {SDL_Log("Dragging the picker over the canvas must not paint or rerender audio");result=15;running=false;}
            }
            if(smokeDockStage==330) {chooseTool(1);sendMouse(SDL_EVENT_MOUSE_MOTION,centerOf(toolControls[3]));}
            if(smokeDockStage==331) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(toolControls[3]));
            if(smokeDockStage==333) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(toolControls[3]));
            if(smokeDockStage==335) {
                if(!pointer.sampleTool || pointer.paintingEnabled || image!=*smokeBeforeVisibility) {
                    SDL_Log("The eyedropper toolbar button must arm Sample without painting");result=16;running=false;
                }
                chooseTool(1);
            }
            static TimeViewport beforeSelectionTime;
            auto selectionCheck=[&](bool ok,const char* message) {if(!ok) {SDL_Log("%s",message);result=17;running=false;}};
            auto selectionKey=[&](SDL_Keycode key,SDL_Keymod mod=SDL_KMOD_CTRL,bool down=true) {
                SDL_Event event{};event.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;event.key.key=key;event.key.mod=mod;dispatch(event);
            };
            auto canvasPoint=[&](float fraction) {return ImVec2{canvas.min.x+canvas.w()*fraction,canvas.min.y+canvas.h()*.5f};};
            if(smokeDockStage==340) {beforeSelectionTime=pointer.time;pointer.time.start=0;pointer.time.zoom=1;pointer.selection.clear();chooseTool(0);}
            if(smokeDockStage==342) sendMouse(SDL_EVENT_MOUSE_MOTION,canvasPoint(.15f));
            if(smokeDockStage==344) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,canvasPoint(.15f));
            if(smokeDockStage==346) sendMouse(SDL_EVENT_MOUSE_MOTION,canvasPoint(.75f));
            if(smokeDockStage==348) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,canvasPoint(.75f));
            if(smokeDockStage==350) {
                selectionCheck(hasSelection() && std::abs(pointer.selection.start-.3)<.01 && std::abs(pointer.selection.end-1.5)<.01 && image==*smokeBeforeVisibility,"Native Select drag must create a full-height interval without editing paint");
                if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-selection.bmp");SDL_DestroySurface(shot);}
            }
            if(smokeDockStage==351) {
                auto savedSelection=pointer.selection;selectionKey(SDLK_D);
                selectionCheck(!pointer.selection.exists() && image==*smokeBeforeVisibility,"Ctrl+D must also clear a normal vertical selection without changing sound");
                pointer.selection=savedSelection;selectionKey(SDLK_LCTRL,SDL_KMOD_NONE,false);
            }
            if(smokeDockStage==352) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,canvasPoint(.15f));
            if(smokeDockStage==354) sendMouse(SDL_EVENT_MOUSE_MOTION,canvasPoint(.25f));
            if(smokeDockStage==356) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,canvasPoint(.25f));
            if(smokeDockStage==358) selectionCheck(std::abs(pointer.selection.start-.5)<.01 && std::abs(pointer.selection.end-1.5)<.01,"Dragging the selection edge must resize only that boundary");
            if(smokeDockStage==360) {selectionKey(SDLK_LCTRL);sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,canvasPoint(.5f));}
            if(smokeDockStage==362) sendMouse(SDL_EVENT_MOUSE_MOTION,canvasPoint(.6f));
            if(smokeDockStage==363) {
                static Uint64 deadline=0;if(!deadline) deadline=SDL_GetTicks()+8000;
                int destination=int(std::round(pointer.selection.start*Spectrogram::sampleRate));
                if((!displayedFrame || !displayedFrame->move.enabled || displayedFrame->move.at!=destination) && SDL_GetTicks()<deadline) --smokeDockStage;
                else {
                    selectionCheck(displayedFrame && displayedFrame->move.enabled && displayedFrame->move.at==destination && image==*smokeBeforeVisibility && floating.active() && audio.requestedCount()>smokeVisibilityRequests && lastHandCursor==1,
                        "A held Ctrl drag must float and audition sound without changing the document, using the closed hand");
                    if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-selection-moving.bmp");SDL_DestroySurface(shot);}
                }
            }
            if(smokeDockStage==364) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,canvasPoint(.6f));
            if(smokeDockStage==366) {
                selectionCheck(floating.active() && image==*smokeBeforeVisibility && !pointer.gesture.active() && drawBrush.hardness()==smokeCursorBrush.hardness(),"Releasing a Ctrl drag must leave a non-destructive floating selection");
                selectionKey(SDLK_RETURN,SDL_KMOD_NONE);
            }
            if(smokeDockStage==367) selectionKey(SDLK_LCTRL,SDL_KMOD_NONE,false);
            if(smokeDockStage==368) {
                if(floating.active()) --smokeDockStage;
                else {
                    selectionCheck(image!=*smokeBeforeVisibility,"Enter must commit the floating move");
                    selectionKey(SDLK_Z);selectionCheck(image==*smokeBeforeVisibility,"A committed floating move must undo in one step");
                    selectionKey(SDLK_Y);selectionKey(SDLK_Z);selectionCheck(image==*smokeBeforeVisibility,"A floating move must redo and undo exactly");
                }
            }
            if(smokeDockStage==370) selectionKey(SDLK_C);
            if(smokeDockStage==372) {if(selectionJob.valid()) --smokeDockStage;else {selectionCheck(bool(selectionClipboard),"Ctrl+C must populate the selection clipboard");selectionKey(SDLK_X);}}
            if(smokeDockStage==374) {if(selectionJob.valid()) --smokeDockStage;else {selectionCheck(image!=*smokeBeforeVisibility,"Ctrl+X must remove the selected sound");selectionKey(SDLK_V);}}
            if(smokeDockStage==376) {
                selectionCheck(floating.active(),"Ctrl+V must create a floating paste");selectionKey(SDLK_RETURN,SDL_KMOD_NONE);
            }
            if(smokeDockStage==377) {
                if(floating.active()) --smokeDockStage;
                else {selectionKey(SDLK_Z);selectionKey(SDLK_Z);selectionCheck(image==*smokeBeforeVisibility,"Cut and committed floating paste must each undo once; copy adds no history");selectionKey(SDLK_LCTRL,SDL_KMOD_NONE,false);}
            }
            if(smokeDockStage==380) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(deleteSelectionControl));
            if(smokeDockStage==382) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(deleteSelectionControl));
            if(smokeDockStage==384) {
                if(selectionJob.valid()) --smokeDockStage;
                else {selectionCheck(image!=*smokeBeforeVisibility && !hasSelection(),"Delete Selection button must remove the interval and collapse the selection");selectionKey(SDLK_Z);pointer.selection.start=.7;pointer.selection.end=1.7;selectionKey(SDLK_LCTRL,SDL_KMOD_NONE,false);}
            }
            if(smokeDockStage==386) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(keepSelectionControl));
            if(smokeDockStage==388) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(keepSelectionControl));
            if(smokeDockStage==390) {
                if(selectionJob.valid()) --smokeDockStage;
                else {selectionCheck(image.selected().lengthSamples==Spectrogram::sampleRate && pointer.selection.start==0,"Keep Selection button must crop and shift to zero");selectionKey(SDLK_Z);selectionCheck(image==*smokeBeforeVisibility,"Keep Selection must undo exactly");selectionKey(SDLK_LCTRL,SDL_KMOD_NONE,false);}
            }
            if(smokeDockStage==392) pickerPen(SDL_EVENT_PEN_DOWN,canvasPoint(.1f));
            if(smokeDockStage==394) pickerPen(SDL_EVENT_PEN_MOTION,canvasPoint(.8f));
            if(smokeDockStage==396) pickerPen(SDL_EVENT_PEN_UP,{canvas.max.x+40,canvasPoint(.8f).y});
            if(smokeDockStage==398) selectionCheck(hasSelection() && !pointer.selection.active() && pointer.selection.end>2 && image==*smokeBeforeVisibility,"Pen selection must track and release outside the canvas without painting");
            if(smokeDockStage==400) {
                SDL_Event out{};out.type=SDL_EVENT_PEN_PROXIMITY_OUT;out.pproximity.which=777;dispatch(out);
                pointer.time=beforeSelectionTime;chooseTool(1);
                selectionCheck(!pointer.selection.exists() && !pointer.selection.layer && image==*smokeBeforeVisibility,
                    "Switching to a non-Select tool must clear only the selection, preserving all sound");
                chooseTool(0);pointer.selection.layer=image.selected().layerIdentity;pointer.selection.start=.2;pointer.selection.end=.4;
                chooseTool(2);selectionCheck(!pointer.selection.exists() && image==*smokeBeforeVisibility,"Erase must dismiss selection without deleting sound");
                chooseTool(0);pointer.selection.layer=image.selected().layerIdentity;pointer.selection.start=.2;pointer.selection.end=.4;
                chooseTool(3);selectionCheck(!pointer.selection.exists() && image==*smokeBeforeVisibility,"Sample must dismiss selection without deleting sound");chooseTool(1);
            }
            if(smokeDockStage==406) selectionKey(SDLK_V);
            if(smokeDockStage==407) {
                auto* menu=ImGui::FindWindowByName("##MainMenuBar");sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,{menu->Pos.x+38,menu->Pos.y+14});
            }
            if(smokeDockStage==408) {
                auto* menu=ImGui::FindWindowByName("##MainMenuBar");sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,{menu->Pos.x+38,menu->Pos.y+14});
                selectionCheck(ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel),"Floating cancel test must exercise an open menu");
                selectionCheck(floating.active() && image==*smokeBeforeVisibility,"An uncommitted paste must leave the document unchanged");
                selectionKey(SDLK_ESCAPE,SDL_KMOD_NONE);
                selectionCheck(!floating.active() && image==*smokeBeforeVisibility,"Esc must discard a floating paste without adding history");
            }
            static bool beforeFloatingPlayback=false;
            if(smokeDockStage==410) {
                chooseTool(0);pointer.time.start=0;pointer.time.zoom=1;pointer.selection.layer=image.selected().layerIdentity;pointer.selection.start=.5;pointer.selection.end=1.5;
                beforeFloatingPlayback=audio.playing;audio.playing=false;selectionKey(SDLK_LCTRL);sendMouse(SDL_EVENT_MOUSE_MOTION,canvasPoint(.5f));
            }
            if(smokeDockStage==411) {selectionCheck(lastHandCursor==0,"Ctrl hover inside a selection must show the open hand");sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,canvasPoint(.5f));}
            if(smokeDockStage==412) sendMouse(SDL_EVENT_MOUSE_MOTION,canvasPoint(.6f));
            if(smokeDockStage==413) selectionCheck(lastHandCursor==1,"An active Ctrl move must show the closed hand");
            if(smokeDockStage==414) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,canvasPoint(.6f));
            if(smokeDockStage==415) {selectionKey(SDLK_SPACE,SDL_KMOD_NONE);selectionKey(SDLK_SPACE,SDL_KMOD_NONE,false);}
            if(smokeDockStage==416) {
                selectionCheck(floating.active() && audio.playing && image==*smokeBeforeVisibility,"Space must play audio while the selection floats without committing it");
                selectionKey(SDLK_ESCAPE,SDL_KMOD_NONE);
                selectionCheck(!floating.active() && image==*smokeBeforeVisibility,"Esc must restore the original layer after a floating move");audio.playing=beforeFloatingPlayback;
            }
            if(smokeDockStage==418) chooseTool(1);
            if(smokeDockStage==430) {selectionKey(SDLK_SPACE,SDL_KMOD_NONE);sendMouse(SDL_EVENT_MOUSE_MOTION,canvasPoint(.5f));}
            if(smokeDockStage==432) selectionCheck(lastHandCursor==0,"Normal pan hover must use the supplied open hand");
            if(smokeDockStage==433) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,canvasPoint(.5f));
            if(smokeDockStage==435) sendMouse(SDL_EVENT_MOUSE_MOTION,canvasPoint(.6f));
            if(smokeDockStage==437) selectionCheck(lastHandCursor==1,"Normal pan contact must use the supplied closed hand");
            if(smokeDockStage==438) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,canvasPoint(.6f));
            if(smokeDockStage==439) selectionKey(SDLK_SPACE,SDL_KMOD_NONE,false);
            if(smokeDockStage==440) {pointer.time=beforeSelectionTime;selectionCheck(image==*smokeBeforeVisibility,"Pan and floating cancellation must preserve sound");}
            static ImVec2 lassoCenter;static TimeSelection capturedLasso;static PitchViewport beforeLassoView,lassoTraceView;static TimeViewport beforeLassoTime,lassoTraceTime;
            if(smokeDockStage==470) {
                beforeLassoView=pointer.view;beforeLassoTime=pointer.time;selectionKey(SDLK_S,SDL_KMOD_NONE);
                const auto& layer=image.selected();int bestX=10,bestRow=1;float best=0;
                for(int row=1;row<layer.rowCount()-1;++row) for(int x=10;x<layer.width-10;++x) if(layer.at(x,row)>best) {best=layer.at(x,row);bestX=x;bestRow=row;}
                selectionCheck(best>0 && lassoTool && !pointer.paintingEnabled,"S must activate Lasso without enabling painting");
                double hz=layer.rowFrequency(bestRow);pointer.time.zoom=2;pointer.time.start=float(bestX)/Spectrogram::columnsPerSecond-.5f;
                pointer.view.setLinear(layer.spectralMode);pointer.view.zoom=layer.spectralMode?32.0f:4.0f;
                pointer.view.bottom=std::clamp(pointer.view.axisForFrequency(hz)-pointer.view.span()*.5f,0.0f,pointer.view.maxBottom());
                lassoCenter={canvas.min.x+canvas.w()*.5f,canvas.min.y+(pointer.view.top()-pointer.view.axisForFrequency(hz))/pointer.view.span()*canvas.h()};
            }
            if(smokeDockStage==470) {lassoTraceView=pointer.view;lassoTraceTime=pointer.time;}
            auto lassoPoint=[&](float x,float y) {return ImVec2{lassoCenter.x+x,lassoCenter.y+y};};
            if(smokeDockStage==471) sendMouse(SDL_EVENT_MOUSE_MOTION,lassoPoint(-35,15));
            if(smokeDockStage==472) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,lassoPoint(-35,15));
            if(smokeDockStage==474) sendMouse(SDL_EVENT_MOUSE_MOTION,lassoPoint(-20,-25));
            if(smokeDockStage==476) sendMouse(SDL_EVENT_MOUSE_MOTION,lassoPoint(35,-15));
            if(smokeDockStage==478) sendMouse(SDL_EVENT_MOUSE_MOTION,lassoPoint(20,25));
            if(smokeDockStage==480) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,lassoPoint(-35,15));
            if(smokeDockStage==482) {
                selectionCheck(lassoTool && hasSelection() && pointer.selection.lasso && deleteSelectionControl.w()>0 && keepSelectionControl.w()==0 && image==*smokeBeforeVisibility,
                    "Lasso must expose Delete Selection, hide Keep Selection, and leave source sound untouched");
                capturedLasso=pointer.selection;
            }
            if(smokeDockStage==484) {selectionKey(SDLK_D);selectionCheck(!pointer.selection.exists() && !floating.active() && image==*smokeBeforeVisibility,"Ctrl+D must deselect a normal lasso without editing sound");}
            if(smokeDockStage==486) {pointer.selection=capturedLasso;selectionKey(SDLK_LCTRL);sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,lassoCenter);}
            if(smokeDockStage==488) sendMouse(SDL_EVENT_MOUSE_MOTION,lassoPoint(25,-20));
            if(smokeDockStage==490) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,lassoPoint(25,-20));
            if(smokeDockStage==492) {
                static Uint64 deadline=0;if(!deadline) deadline=SDL_GetTicks()+8000;
                if((!displayedFrame || displayedFrame->move!=floatingMove()) && SDL_GetTicks()<deadline) --smokeDockStage;
                else {
                    selectionCheck(floating.active() && floating.region && floating.rowShift!=0 && image==*smokeBeforeVisibility,"Ctrl-drag Lasso must float in both time and pitch without modifying original data");
                    if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-lasso.bmp");SDL_DestroySurface(shot);}
                }
            }
            if(smokeDockStage==494) {selectionKey(SDLK_D);selectionCheck(!floating.active() && !pointer.selection.exists() && image==*smokeBeforeVisibility,"Ctrl+D must cancel a floating lasso move");}
            if(smokeDockStage==496) {pointer.selection=capturedLasso;selectionKey(SDLK_C);}
            if(smokeDockStage==498) {if(selectionJob.valid()) --smokeDockStage;else {selectionCheck(selectionClipboard && selectionClipboard->region,"Lasso copy must capture the masked region");selectionKey(SDLK_X);}}
            if(smokeDockStage==500) {if(selectionJob.valid()) --smokeDockStage;else {selectionCheck(image!=*smokeBeforeVisibility,"Lasso cut must remove selected cells");selectionKey(SDLK_Z);selectionCheck(image==*smokeBeforeVisibility,"Lasso cut must undo exactly");selectionKey(SDLK_V);}}
            if(smokeDockStage==502) {selectionCheck(floating.active() && floating.pasted && floating.region,"Lasso paste must create a floating freeform selection");selectionKey(SDLK_D);selectionCheck(!floating.active() && image==*smokeBeforeVisibility,"Ctrl+D must discard floating pasted material");}
            if(smokeDockStage==504) selectionKey(SDLK_V);
            if(smokeDockStage==506) selectionKey(SDLK_RETURN,SDL_KMOD_NONE);
            if(smokeDockStage==508) {
                if(floating.active()) --smokeDockStage;
                else {selectionCheck(image!=*smokeBeforeVisibility,"Enter must commit a lasso paste");selectionKey(SDLK_Z);selectionCheck(image==*smokeBeforeVisibility,"Lasso paste must undo once");selectionKey(SDLK_Y);selectionKey(SDLK_Z);selectionCheck(image==*smokeBeforeVisibility,"Lasso paste must redo and undo without data loss");}
            }
            if(smokeDockStage==510) {chooseTool(1);pointer.view=beforeLassoView;pointer.time=beforeLassoTime;selectionKey(SDLK_LCTRL,SDL_KMOD_NONE,false);}
            static std::optional<Spectrogram> lassoButtonDeleted;
            if(smokeDockStage==520) {chooseTool(4);pointer.selection=capturedLasso;}
            if(smokeDockStage==522) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(deleteSelectionControl));
            if(smokeDockStage==524) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(deleteSelectionControl));
            if(smokeDockStage==526) {
                if(selectionJob.valid()) --smokeDockStage;
                else {
                    selectionCheck(image!=*smokeBeforeVisibility && !pointer.selection.exists(),"Lasso Delete Selection button must delete the freeform region");
                    lassoButtonDeleted=image;selectionKey(SDLK_Z);selectionCheck(image==*smokeBeforeVisibility,"Lasso button deletion must undo exactly");
                    pointer.selection=capturedLasso;selectionKey(SDLK_DELETE,SDL_KMOD_NONE);
                }
            }
            if(smokeDockStage==528) {
                if(selectionJob.valid()) --smokeDockStage;
                else {
                    selectionCheck(lassoButtonDeleted && image==*lassoButtonDeleted,"Lasso button deletion must produce the same result as the Delete key");
                    selectionKey(SDLK_Z);selectionCheck(image==*smokeBeforeVisibility,"Keyboard lasso deletion must undo exactly");
                    chooseTool(1);selectionKey(SDLK_LCTRL,SDL_KMOD_NONE,false);
                }
            }
            if(smokeDockStage==532) {
                chooseTool(0);pointer.time.start=0;pointer.time.zoom=1;
                pointer.selection.layer=image.selected().layerIdentity;pointer.selection.start=0;pointer.selection.end=image.seconds();
                selectionKey(SDLK_LCTRL);sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,canvasPoint(.5f));
            }
            if(smokeDockStage==534) sendMouse(SDL_EVENT_MOUSE_MOTION,canvasPoint(.6f));
            if(smokeDockStage==535) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,canvasPoint(.6f));
            if(smokeDockStage==536) {
                selectionCheck(floating.active() && hasDeleteSelection() && !hasSelection(),"Delete must be enabled for a floating vertical selection");
                selectionKey(SDLK_DELETE,SDL_KMOD_NONE);
            }
            if(smokeDockStage==537) {
                if(selectionJob.valid()) --smokeDockStage;
                else {
                    selectionCheck(!floating.active() && image!=*smokeBeforeVisibility && std::all_of(image.selected().energy.begin(),image.selected().energy.end(),[](float e) {return e==0;}),"Deleting a floating move must keep its original source hole");
                    selectionKey(SDLK_Z);selectionCheck(image==*smokeBeforeVisibility,"Deleting a floating move must undo exactly");
                    selectionKey(SDLK_Y);selectionKey(SDLK_Z);
                }
            }
            if(smokeDockStage==540) {
                chooseTool(4);pointer.view=lassoTraceView;pointer.time=lassoTraceTime;pointer.selection=capturedLasso;
                selectionKey(SDLK_LCTRL);sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,lassoCenter);
            }
            if(smokeDockStage==542) sendMouse(SDL_EVENT_MOUSE_MOTION,lassoPoint(25,-20));
            if(smokeDockStage==543) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,lassoPoint(25,-20));
            if(smokeDockStage==544) {
                selectionCheck(floating.active() && hasDeleteSelection(),"Delete button must be enabled for a floating lasso");
                selectionKey(SDLK_LCTRL,SDL_KMOD_NONE,false);sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(deleteSelectionControl));
            }
            if(smokeDockStage==546) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(deleteSelectionControl));
            if(smokeDockStage==548) {
                if(selectionJob.valid()) --smokeDockStage;
                else {
                    selectionCheck(!floating.active() && lassoButtonDeleted && image==*lassoButtonDeleted,"Floating lasso Delete button must remove its original mask without touching the destination");
                    selectionKey(SDLK_Z);selectionCheck(image==*smokeBeforeVisibility,"Floating lasso deletion must undo exactly");
                }
            }
            if(smokeDockStage==550) selectionKey(SDLK_V);
            if(smokeDockStage==552) {
                selectionCheck(floating.active() && floating.pasted && hasDeleteSelection(),"Floating paste must allow Delete");selectionKey(SDLK_DELETE,SDL_KMOD_NONE);
                selectionCheck(!floating.active() && image==*smokeBeforeVisibility,"Deleting a floating paste must discard it without changing committed sound");
            }
            if(smokeDockStage==554) {chooseTool(1);pointer.view=beforeLassoView;pointer.time=beforeLassoTime;selectionKey(SDLK_LCTRL,SDL_KMOD_NONE,false);}
            // Move the grip to each outer edge, then float and redock it.
            if(smokeDockStage>=560) {
                int move=(smokeDockStage-560)/14,step=(smokeDockStage-560)%14;
                constexpr std::array edges={2,1,3,0,-1,0};
                if(move<int(edges.size())) {
                    auto* viewport=ImGui::GetMainViewport();auto* tools=ImGui::FindWindowByName("Tools");
                    ImVec2 grip{tools->Pos.x+(toolToolbar.isHorizontal()?4:16),tools->Pos.y+(toolToolbar.isHorizontal()?16:4)};
                    int edge=edges[size_t(move)];
                    ImVec2 target{viewport->WorkPos.x+viewport->WorkSize.x*.45f,viewport->WorkPos.y+viewport->WorkSize.y*.45f};
                    if(edge==0) target.x=viewport->WorkPos.x+8;
                    if(edge==1) target.x=viewport->WorkPos.x+viewport->WorkSize.x-8;
                    if(edge==2) target.y=viewport->WorkPos.y+8;
                    if(edge==3) target.y=viewport->WorkPos.y+viewport->WorkSize.y-8;
                    if(step==0) sendMouse(SDL_EVENT_MOUSE_MOTION,grip);
                    if(step==2) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,grip);
                    if(step==4 || step==5) sendMouse(SDL_EVENT_MOUSE_MOTION,target);
                    if(step==7) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,target);
                    if(step==11) {
                        bool horizontal=edge>=2;
                        bool valid=toolToolbar.edge==edge && !tools->DockNode && (tools->Flags&ImGuiWindowFlags_NoResize) && (tools->Flags&ImGuiWindowFlags_NoTitleBar);
                        if(edge>=0) {
                            ImVec2 expectedPos=viewport->WorkPos,expectedSize=viewport->WorkSize;
                            if(edge==0 || edge==1) expectedSize.x=34;else expectedSize.y=34;
                            if(edge==1) expectedPos.x+=viewport->WorkSize.x-34;
                            if(edge==3) expectedPos.y+=viewport->WorkSize.y-34;
                            valid=valid && std::abs(tools->Pos.x-expectedPos.x)<1 && std::abs(tools->Pos.y-expectedPos.y)<1 &&
                                std::abs(tools->Size.x-expectedSize.x)<1 && std::abs(tools->Size.y-expectedSize.y)<1;
                            auto brush=toolControls[1],erase=toolControls[2],select=toolControls[0];
                            valid=valid && brush.w()==32 && brush.h()==32 &&
                                (horizontal?(brush.min.y==tools->Pos.y+1 && erase.min.x==brush.max.x+1 && select.min.x==erase.max.x+1):
                                    (brush.min.x==tools->Pos.x+1 && erase.min.y==brush.max.y+1 && select.min.y==erase.max.y+1));
                            auto* canvasWindow=ImGui::FindWindowByName("Canvas");
                            auto* root=canvasWindow && canvasWindow->DockNode?ImGui::DockNodeGetRootNode(canvasWindow->DockNode):nullptr;
                            valid=valid && root && (edge==0?root->Pos.x>=tools->Pos.x+34:edge==1?root->Pos.x+root->Size.x<=tools->Pos.x:
                                edge==2?root->Pos.y>=tools->Pos.y+34:root->Pos.y+root->Size.y<=tools->Pos.y);
                        } else valid=valid && (tools->Size.x==34 || tools->Size.y==34);
                        if(!valid || image!=*smokeBeforeVisibility) {SDL_Log("Toolbar edge %d must stay fixed, span the full outer edge and preserve button order, spacing and document data",edge);result=12;running=false;}
                        if(edge==2 || edge==3 || edge==-1) if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {
                            SDL_SaveBMP(shot,edge==2?"smoke-toolbar-top.bmp":edge==3?"smoke-toolbar-bottom.bmp":"smoke-toolbar-floating.bmp");SDL_DestroySurface(shot);
                        }
                        // Instrument checks below finish the smoke run.
                    }
                }
            }
            static std::optional<Spectrogram> beforeInstrumentSmoke;
            static std::vector<float> beforeInstrumentLeft,beforeInstrumentRight;
            static ImVec2 instrumentDrawPoint;
            if(smokeDockStage==644) {
                beforeInstrumentSmoke=image;beforeInstrumentLeft=synthesize(image,nullptr,-1);beforeInstrumentRight=synthesize(image,nullptr,1);
                suppressConversionWarning=false;sendMouse(SDL_EVENT_MOUSE_MOTION,centerOf(modeControl));
            }
            if(smokeDockStage==645 || smokeDockStage==654) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(modeControl));
            if(smokeDockStage==646 || smokeDockStage==655) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(modeControl));
            if(smokeDockStage==648 || smokeDockStage==657) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(instrumentModeOption));
            if(smokeDockStage==649 || smokeDockStage==658) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(instrumentModeOption));
            if(smokeDockStage==651) {
                selectionCheck(pendingDrawingMode && *pendingDrawingMode==2 && image==*beforeInstrumentSmoke,"Instrument selection must retain the conversion warning and defer changes");
                sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(conversionCancelControl));
            }
            if(smokeDockStage==652) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(conversionCancelControl));
            if(smokeDockStage==653) selectionCheck(!pendingDrawingMode && image==*beforeInstrumentSmoke,"Cancelling Instrument mode must preserve document and sound");
            if(smokeDockStage==660) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(conversionOkControl));
            if(smokeDockStage==661) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(conversionOkControl));
            if(smokeDockStage==663) {
                if(conversionJob.valid()) --smokeDockStage;
                else {
                    auto* instrumentPanel=ImGui::FindWindowByName("Instrument###Brush");
                    selectionCheck(image.selected().instrumentMode && instrumentPanel && std::string_view(instrumentPanel->Name)=="Instrument###Brush","Instrument mode must rename the same docked panel");
                    selectionCheck(synthesize(image,nullptr,-1)==beforeInstrumentLeft && synthesize(image,nullptr,1)==beforeInstrumentRight,"GUI Instrument conversion must preserve exact stereo audio");
                }
            }
            if(smokeDockStage==665) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(instrumentPresetControl));
            if(smokeDockStage==666) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(instrumentPresetControl));
            if(smokeDockStage==668) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(instrumentPresetOptions[1]));
            if(smokeDockStage==669) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(instrumentPresetOptions[1]));
            if(smokeDockStage==671) {
                selectionCheck(drawBrush.instrument.preset==1 && drawBrush.wave.weights().sine>.99f,"Instrument dropdown must load the Kick preset and waveform");
                chooseTool(1);pointer.view.reset();pointer.time.start=0;pointer.time.zoom=1;
                instrumentDrawPoint={canvas.min.x+canvas.w()*.25f,canvas.min.y+pointer.view.normalizedY(float(Spectrogram::rowForFrequency(55)))*canvas.h()};
                sendMouse(SDL_EVENT_MOUSE_MOTION,instrumentDrawPoint);
            }
            if(smokeDockStage==673) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,instrumentDrawPoint);
            if(smokeDockStage==675) sendMouse(SDL_EVENT_MOUSE_MOTION,{instrumentDrawPoint.x+30,instrumentDrawPoint.y});
            if(smokeDockStage==677) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,{instrumentDrawPoint.x+30,instrumentDrawPoint.y});
            if(smokeDockStage==679) {
                if(pointer.paintBusy()) --smokeDockStage;
                else {
                    selectionCheck(image!=*beforeInstrumentSmoke && image.selected().instrumentMode,"Native instrument gesture must retain a generated voice");
                    if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-instrument.bmp");SDL_DestroySurface(shot);}
                    selectionKey(SDLK_Z);selectionCheck(synthesize(image,nullptr,-1)==beforeInstrumentLeft,"Instrument gesture must Undo in one step");
                    selectionKey(SDLK_Y);
                }
            }
            static std::optional<Spectrogram> beforeSampleDumpSmoke;
            if(smokeDockStage==680) beforeSampleDumpSmoke=image;
            if(smokeDockStage==681) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(debugMenuControl));
            if(smokeDockStage==682) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(debugMenuControl));
            if(smokeDockStage==684) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(dumpSampleValuesControl));
            if(smokeDockStage==685) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(dumpSampleValuesControl));
            if(smokeDockStage==689) {
                if(sampleDumpJob.valid()) --smokeDockStage;
                else {
                    selectionCheck(std::filesystem::exists("smoke-sample-values.txt") && status.find("Sample values dumped to ")==0,"Debug menu must finish an asynchronous sample-values export");
                    selectionCheck(image.sameSnapshot(*beforeSampleDumpSmoke),"Diagnostic export must leave the unsaved document unchanged");
                }
            }
            if(smokeDockStage==693) sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(scoreExampleControl));
            if(smokeDockStage==694) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(scoreExampleControl));
            if(smokeDockStage==696) {
                selectionCheck(scoreText[0]!=0,"Stroke list example should populate the editor");
                if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-score.bmp");SDL_DestroySurface(shot);}
                sendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN,centerOf(scoreAddControl));
            }
            if(smokeDockStage==697) sendMouse(SDL_EVENT_MOUSE_BUTTON_UP,centerOf(scoreAddControl));
            if(smokeDockStage==700) {
                if(selectionJob.valid()) --smokeDockStage;
                else {
                    selectionCheck(!image.sameSnapshot(*beforeSampleDumpSmoke),"Stroke list should paint gestures");
                    selectionKey(SDLK_Z);
                    selectionCheck(image.sameSnapshot(*beforeSampleDumpSmoke),"One Undo must restore the pre-list document");
                    smokeDockVerified=true;
                }
            }
            ++smokeDockStage;
        }
        // An Alt sampling contact consumes the menu-bar tap gesture as well.
        if(pointer.canvasAltUsed) {
            ImGui::GetCurrentContext()->NavWindowingToggleLayer=false;
            if(!(pointer.modifiers&SDL_KMOD_ALT)) pointer.canvasAltUsed=false;
        }
        ImGui::NewFrame();
        const auto* vp=ImGui::GetMainViewport();
        pointer.view.setLinear(image.selected().spectralMode);
        // Give the toolbar its own outer padding, with smaller controls inset
        // vertically so slider thumbs cannot touch the bar boundaries.
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{9,8});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{16,8});
        if(ImGui::BeginMainMenuBar()) {
            auto toolbarStart=ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos({toolbarStart.x+4,toolbarStart.y+4});
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{9,4});
            // BeginMainMenuBar used the outer padding for its text baseline.
            // Align labels with the smaller, inset slider row instead.
            ImGui::GetCurrentWindow()->DC.CurrLineTextBaseOffset=ImGui::GetStyle().FramePadding.y;
            ImGui::BeginDisabled(pointer.paintBusy() || editingBusy() || pendingDrawingMode || pendingAction!=DocumentAction::None || picker.busy());
            if(ImGui::BeginMenu("File")) {
                if(ImGui::MenuItem("New","Ctrl+N",false,!encoder)) requestAction(DocumentAction::New);
                if(ImGui::MenuItem("Save","Ctrl+S",false,!saveJob.valid())) saveDocument(false);
                if(ImGui::MenuItem("Save As...","Ctrl+Shift+S",false,!saveJob.valid())) saveDocument(true);
                if(ImGui::MenuItem("Open...","Ctrl+O",false,!encoder)) requestAction(DocumentAction::Open);
                ImGui::Separator();
                bool transferReady=!floating.active() && !audio.rendering && !pointer.stroke && !encoder && !picker.busy() && !editingBusy();
                if(ImGui::BeginMenu("Export",transferReady)) {
                    if(ImGui::MenuItem("WAV...")) picker.show(window,FileAction::ExportWav);
                    if(ImGui::MenuItem("MP3 (320 kbps)...")) picker.show(window,FileAction::ExportMp3);
                    ImGui::EndMenu();
                }
                ImGui::MenuItem("Import (unavailable in stroke projects)",nullptr,false,false);
                ImGui::Separator();
                if(ImGui::BeginMenu("Settings")) {
                    if(ImGui::BeginMenu("Audio processing")) {
                        auto compute=audioBackendStatus();
                        for(auto backend:{AudioBackend::Automatic,AudioBackend::CPU,AudioBackend::CUDA,AudioBackend::HIP,AudioBackend::OpenCL}) {
                            bool available=backend==AudioBackend::Automatic||backend==AudioBackend::CPU;
                            for(const auto& device:compute.devices) if(device.backend==backend) available=device.available;
                            if(ImGui::MenuItem(audioBackendName(backend),nullptr,audioBackend()==backend,available)) {
                                pointer.finish(audio,image);setAudioBackend(backend);
                            }
                        }
                        ImGui::Separator();
                        if(compute.discovering) ImGui::TextDisabled("Checking GPU support...");
                        ImGui::Text("Active: %s",audioBackendName(compute.resolved));
                        for(const auto& device:compute.devices) {
                            if(device.available) ImGui::TextDisabled("%s: %s",audioBackendName(device.backend),device.name.c_str());
                            else {ImGui::TextDisabled("%s unavailable",audioBackendName(device.backend));if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s",device.detail.c_str());}
                        }
                        ImGui::TextDisabled("Automatic uses CPU for small jobs.");
                        ImGui::TextDisabled("Playback and sequential voice synthesis stay on CPU in Automatic.");
                        if(!compute.error.empty()) ImGui::TextWrapped("CPU fallback: %s",compute.error.c_str());
                        ImGui::EndMenu();
                    }
                    ImGui::Separator();
                    int steps=pointer.history.limit();bool changed=false;
                    ImGui::TextUnformatted("Undo steps");ImGui::SetNextItemWidth(190);
                    changed|=ImGui::SliderInt("##undo-slider",&steps,EditHistory::minimumLimit,EditHistory::maximumLimit,"%d",ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SameLine();ImGui::SetNextItemWidth(90);
                    changed|=ImGui::InputInt("##undo-input",&steps,0,0);
                    if(changed) pointer.history.setLimit(steps);
                    ImGui::TextDisabled("16-512 steps; default 128");
                    ImGui::TextDisabled("Large projects may reach the 512 MB history cap first.");
                    if(ImGui::MenuItem("Reset Undo limit to default")) pointer.history.setLimit(EditHistory::defaultLimit);
                    ImGui::Separator();
                    if(ImGui::BeginMenu("Color vision")) {
                        for(int mode=0;mode<int(colorVisionNames.size());++mode)
                            if(ImGui::MenuItem(colorVisionNames[size_t(mode)],nullptr,int(activeColorVision)==mode)) activeColorVision=ColorVision(mode);
                        ImGui::EndMenu();
                    }
                    if(ImGui::BeginMenu("Hotkeys")) {
                        for(int i=0;i<5;++i) {
                            auto label=bindingText(toolHotkeys[size_t(i)]);
                            if(ImGui::MenuItem(toolNames[size_t(i)],label.c_str())) {captureToolHotkey=i;hotkeyMessage.clear();}
                        }
                        ImGui::Separator();
                        if(ImGui::MenuItem("Reset tool hotkeys")) toolHotkeys=defaultToolHotkeys;
                        ImGui::EndMenu();
                    }
                    ImGui::EndMenu();
                }
                ImGui::Separator();if(ImGui::MenuItem("Exit")) requestAction(DocumentAction::Exit);
                ImGui::EndMenu();
            }
            if(ImGui::BeginMenu("Edit")) {
                if(ImGui::MenuItem("Copy Selection","Ctrl+C",false,hasSelection())) launchSelection(SelectionAction::Copy);
                if(ImGui::MenuItem("Cut Selection","Ctrl+X",false,hasSelection())) launchSelection(SelectionAction::Cut);
                if(ImGui::MenuItem("Paste","Ctrl+V",false,bool(selectionClipboard) && !floating.active())) launchSelection(SelectionAction::Paste);
                if(ImGui::MenuItem("Delete Selection","Delete",false,hasDeleteSelection())) launchSelection(SelectionAction::Delete);
                if(ImGui::MenuItem("Keep Selection",nullptr,false,hasSelection() && !lassoTool)) launchSelection(SelectionAction::Keep);
                ImGui::Separator();
                if(ImGui::MenuItem("Clear",nullptr,false,!floating.active())) {
                    pointer.finish(audio,image);pointer.history.begin(image);image.selected().clear();
                    if(pointer.history.commit(image)) audio.requestRender(image);
                }
                ImGui::EndMenu();
            }
            bool viewOpen=ImGui::BeginMenu("View");
            viewMenuControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
            if(viewOpen) {
                if(ImGui::MenuItem("Reset View")) {
                    pointer.finish(audio,image);pointer.view.setDefaultZoom();pointer.time.zoomAtPlayhead(TimeViewport::initialZoom,audio.position());
                }
                resetViewControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                if(ImGui::MenuItem("Full range")) {pointer.finish(audio,image);pointer.view.reset();}
                centerControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                ImGui::Separator();
                ImGui::MenuItem("Tools panel",nullptr,&showToolsPanel);
                ImGui::MenuItem("Waveform panel",nullptr,&showWaveformPanel);
                ImGui::MenuItem(image.selected().instrumentMode?"Instrument panel":"Brush panel",nullptr,&showBrushPanel);
                ImGui::MenuItem("Layers panel",nullptr,&showLayersPanel);
                if(ImGui::MenuItem("Reset panel layout")) {resetDockLayout=true;toolToolbar.edge=0;showToolsPanel=showBrushPanel=showLayersPanel=showWaveformPanel=true;}
                ImGui::EndMenu();
            }
            bool debugOpen=ImGui::BeginMenu("Debug");
            debugMenuControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
            if(debugOpen) {
                if(ImGui::MenuItem("Dump Sample Values",nullptr,false,!sampleDumpJob.valid())) {
                    if(smoke) startSampleDump("smoke-sample-values.txt");
                    else picker.show(window,FileAction::DumpSampleValues);
                }
                dumpSampleValuesControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                if(sampleDumpJob.valid()) {
                    ImGui::ProgressBar(sampleDumpControl->progress,{180,0},"Dumping sample values...");
                    if(ImGui::MenuItem("Cancel Sample Dump")) sampleDumpControl->cancelRequested=true;
                }
                ImGui::EndMenu();
            }
            ImGui::Separator();
            ImGui::TextUnformatted("Scale");ImGui::SameLine();
            float canvasZoom=pointer.view.zoom;ImGui::SetNextItemWidth(170);
            if(ImGui::SliderFloat("##canvas-scale",&canvasZoom,PitchViewport::minZoom,pointer.view.maximumZoom(),"%.2fx",ImGuiSliderFlags_Logarithmic)) {
                pointer.finish(audio,image);pointer.setCanvasZoom(canvasZoom,audio.position());
            }
            canvasZoomControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("Scale time and pitch together. Ctrl+Space+drag on the canvas: right zooms in, left zooms out.");
            ImGui::SameLine();ImGui::TextUnformatted("Zoom");ImGui::SameLine();
            float zoom=pointer.time.zoom;ImGui::SetNextItemWidth(170);
            if(ImGui::SliderFloat("##horizontal-zoom",&zoom,TimeViewport::minZoom,TimeViewport::maxZoom,"%.2fx",ImGuiSliderFlags_Logarithmic)) {
                pointer.finish(audio,image);pointer.time.zoomAtPlayhead(zoom,audio.position());
            }
            zoomControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("Left: compress timing. Right: spread timing. Zoom stays anchored to the playhead.");
            ImGui::EndDisabled();ImGui::PopStyleVar();ImGui::EndMainMenuBar();
        }
        ImGui::PopStyleVar(2);
        if(captureToolHotkey>=0 && !ImGui::IsPopupOpen("Tool hotkey")) ImGui::OpenPopup("Tool hotkey");
        ImGui::SetNextWindowPos(vp->GetCenter(),ImGuiCond_Appearing,{.5f,.5f});
        if(ImGui::BeginPopupModal("Tool hotkey",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
            if(captureToolHotkey<0) ImGui::CloseCurrentPopup();
            else {
                ImGui::Text("New shortcut for %s",toolNames[size_t(captureToolHotkey)]);
                ImGui::TextUnformatted("Press a key, optionally with Ctrl, Shift or Alt.");
                ImGui::TextDisabled("Escape cancels. Navigation and file shortcuts are reserved.");
                if(!hotkeyMessage.empty()) ImGui::TextUnformatted(hotkeyMessage.c_str());
                if(ImGui::Button("Cancel")) {captureToolHotkey=-1;ImGui::CloseCurrentPopup();}
            }
            ImGui::EndPopup();
        }
        std::string documentName=projectFile.empty()?"Untitled":fileText(projectFile.filename());
        bool documentModified=dirty();
        auto title=documentName+(documentModified?" *":"")+" - Spectral Sketchbook";
        if(title!=titleCache) {SDL_SetWindowTitle(window,title.c_str());titleCache=std::move(title);}
        const ImGuiID dockspace=ImGui::GetID("SketchbookDockSpace");
        ToolToolbar::migrateLegacyDock();
        auto panelViewport=toolToolbar.draw(*vp,showToolsPanel,!pointer.paintBusy() && !editingBusy() && !pendingDrawingMode && pendingAction==DocumentAction::None && !picker.busy(),[&](bool horizontal) {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{0,0});
            constexpr std::array order={1,2,0,3,4};
            for(int position=0;position<5;++position) {
                int i=order[size_t(position)];ImGui::PushID(i);
                ImGui::SetCursorPos(horizontal?ImVec2{9.0f+position*33,1}:ImVec2{1,9.0f+position*33});
                bool selected=pointer.sampleTool?i==3:lassoTool?i==4:selectTool?i==0:eraseTool?i==2:i==1;
                if(selected) ImGui::PushStyleColor(ImGuiCol_Button,IM_COL32(36,104,125,255));
                if(ImGui::ImageButton("##tool",(ImTextureID)(intptr_t)layerIcons.tool(i),{32,32})) chooseTool(i);
                toolControls[size_t(i)]={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                if(selected) ImGui::PopStyleColor();
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s (%s)%s",toolNames[size_t(i)],bindingText(toolHotkeys[size_t(i)]).c_str(),i==0?" - drag a time region; Ctrl+drag moves and mixes it":i==3?" - click canvas once; Alt+press samples continuously":"");
                ImGui::PopID();
            }
            ImGui::PopStyleVar();
        });
        if(resetDockLayout) {
            resetDockLayout=false;
            ImGui::DockBuilderRemoveNode(dockspace);
            ImGui::DockBuilderAddNode(dockspace,ImGuiDockNodeFlags_DockSpace);
            ImGui::DockBuilderSetNodeSize(dockspace,panelViewport.WorkSize);
            ImGuiID centerDock=dockspace,rightDock=0,brushDock=0,layersDock=0,waveformDock=0,lowerDock=0;
            ImGui::DockBuilderSplitNode(centerDock,ImGuiDir_Right,std::min(.45f,280.0f/ImGui::DockBuilderGetNode(centerDock)->Size.x),&rightDock,&centerDock);
            ImGui::DockBuilderSplitNode(rightDock,ImGuiDir_Up,.39f,&waveformDock,&lowerDock);
            ImGui::DockBuilderSplitNode(lowerDock,ImGuiDir_Up,.46f,&brushDock,&layersDock);
            ImGui::DockBuilderDockWindow("Canvas",centerDock);
            ImGui::DockBuilderDockWindow("Brush###Brush",brushDock);
            ImGui::DockBuilderDockWindow("Waveform",waveformDock);
            ImGui::DockBuilderDockWindow("Layers",layersDock);
            ImGui::DockBuilderGetNode(centerDock)->LocalFlags|=ImGuiDockNodeFlags_NoTabBar|ImGuiDockNodeFlags_NoDockingOverMe;
            ImGui::DockBuilderFinish(dockspace);
        }
        if(showWaveformPanel && !ImGui::FindWindowByName("Waveform") && !ImGui::FindWindowSettingsByID(ImHashStr("Waveform"))) {
            auto* settings=ImGui::FindWindowSettingsByID(ImHashStr("Brush###Brush"));
            ImGuiID target=settings && settings->DockId?settings->DockId:dockspace;
            if(ImGui::DockBuilderGetNode(target)) {
                ImGuiID waveformDock=0,remainder=0;
                ImGui::DockBuilderSplitNode(target,target==dockspace?ImGuiDir_Right:ImGuiDir_Up,target==dockspace?.25f:.60f,&waveformDock,&remainder);
                ImGui::DockBuilderDockWindow("Waveform",waveformDock);ImGui::DockBuilderFinish(dockspace);
            }
        }
        panelDocking.beginFrame(dockspace,!editingBusy() && !pendingDrawingMode && pendingAction==DocumentAction::None && !picker.busy());
        ImGui::DockSpaceOverViewport(dockspace,&panelViewport);
        if(showBrushPanel) {
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{7,4});ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{5,2});
            ImGui::SetNextWindowSizeConstraints({180,image.selected().instrumentMode?280.0f:160.0f},{FLT_MAX,FLT_MAX});
            if(ImGui::Begin(image.selected().instrumentMode?"Instrument###Brush":"Brush###Brush",&showBrushPanel)) {
                if(!image.selected().instrumentMode) ImGui::Dummy({0,6});
                ImGui::BeginChild("##brush-contents",{0,0});
                ImGui::BeginDisabled(pointer.paintBusy() || editingBusy() || pendingDrawingMode || pendingAction!=DocumentAction::None || picker.busy());
                auto& brush=activeBrush();
                auto instrumentTip=[&](const char* text) {
                    if(image.selected().instrumentMode && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                        ImGui::BeginTooltip();ImGui::PushTextWrapPos(ImGui::GetFontSize()*28);
                        ImGui::TextUnformatted(text);ImGui::PopTextWrapPos();ImGui::EndTooltip();
                    }
                };
                if(image.selected().instrumentMode) {
                    instruments.draw(drawBrush,audio,instrumentTip,[&](bool kick) {
                        auto& rect=kick?instrumentPresetOptions[1]:instrumentPresetControl;
                        rect={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                    });
                    ImGui::BeginDisabled(floating.active());
                    if(ImGui::Button("Stroke list...") || (smoke && smokeDockStage==691)) {
                        scoreError.clear();replaceScore=false;
                        ImGui::OpenPopup("Stroke list");
                    }
                    ImGui::SetNextWindowSize({540,415},ImGuiCond_FirstUseEver);
                    if(ImGui::BeginPopupModal("Stroke list",nullptr,ImGuiWindowFlags_NoSavedSettings)) {
                        ImGui::Text("One sound for all notes  /  %s",instruments.presetName().c_str());
                        ImGui::TextWrapped("Start and end in seconds, pitch (C4 or Hz), strength (0 to 1). One stroke per line. Overlap notes to make chords.");
                        if(ImGui::Button("Read layer")) {
                            try {
                                auto text=layerScore(image.selected());
                                if(text.size()>=scoreText.size()) throw std::runtime_error("List exceeds editor capacity.");
                                std::copy(text.begin(),text.end(),scoreText.begin());scoreText[text.size()]=0;scoreError.clear();
                            } catch(const std::exception& e) {scoreError=e.what();}
                        }
                        ImGui::SameLine();
                        if(ImGui::Button("Example")) {
                            std::snprintf(scoreText.data(),scoreText.size(),"0 1.25 C3 0.55\n0.15 1.1 G3 0.48\n0.3 1.4 E4 0.62\n");
                            scoreError.clear();
                        }
                        scoreExampleControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                        ImGui::SameLine();
                        if(ImGui::Button("Copy list")) ImGui::SetClipboardText(scoreText.data());
                        ImGui::InputTextMultiline("##score",scoreText.data(),scoreText.size(),{-1,std::max(80.f,ImGui::GetContentRegionAvail().y-114)});
                        ImGui::Checkbox("Replace all current layer contents",&replaceScore);
                        ImGui::TextWrapped("Uses current controls and pan. Rebuilds full note tails. Undo as one action.");
                        if(!scoreError.empty()) ImGui::TextWrapped("%s",scoreError.c_str());
                        if(ImGui::Button(replaceScore?"Replace layer":"Add strokes")) {
                            try {
                                auto notes=parseScore(scoreText.data());
                                pendingSelection=pointer.selection;scoreBusy=true;
                                selectionControl=std::make_shared<ImportControl>();
                                backgroundActivity.started(BackgroundActivity::Selection);
                                selectionJob=std::async(std::launch::async,[document=image,notes=std::move(notes),brush=drawBrush,
                                        replace=replaceScore,control=selectionControl]() mutable {
                                    SelectionResult result;
                                    try {
                                        paintScore(document.selected(),notes,brush.instrument,brush.wave,replace,control.get());
                                        document.lengthSamples=std::max(document.lengthSamples,document.selected().lengthSamples);
                                        result.document=std::move(document);result.changed=true;
                                    } catch(const ImportCancelled&) {result.cancelled=true;}
                                      catch(const std::exception& e) {result.error=e.what();}
                                    return result;
                                });
                                ImGui::CloseCurrentPopup();
                            } catch(const std::exception& e) {scoreBusy=false;scoreError=e.what();}
                        }
                        scoreAddControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                        ImGui::SameLine();
                        if(ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
                        ImGui::EndPopup();
                    }
                    ImGui::EndDisabled();
                    ImGui::BeginDisabled(floating.active() || !image.selected().strokes);
                    if(ImGui::Button("Apply sound to stroke...")) {
                        soundPage=image.selected().strokes;
                        ImGui::OpenPopup("Replace stroke sound");
                    }
                    instrumentTip("Replace one original gesture's sound and pan. Keep its path, pressure, seed and clip bounds. Undo restores the previous sound.");
                    if(ImGui::BeginPopup("Replace stroke sound")) {
                        ImGui::TextDisabled("Original strokes, newest first");
                        auto node=soundPage;
                        int found=0,visited=0;
                        if(soundPage!=image.selected().strokes && ImGui::Button("Newest")) soundPage=image.selected().strokes;
                        for(;node && found<16 && visited++<128;node=node->inputs.empty()?nullptr:node->inputs.front()) {
                            if(node->kind!=StrokeOp::Instrument) continue;
                            auto& values=node->values;
                            char label[120];
                            std::snprintf(label,sizeof(label),"%.3f s   %.1f Hz   %s##%d",values[21],values[22],instrumentInfo(int(values[0])).name,++found);
                            if(!ImGui::Selectable(label)) continue;
                            pendingSelection=pointer.selection;
                            selectionControl=std::make_shared<ImportControl>();
                            status="Rebuilding stroke sound...";
                            backgroundActivity.started(BackgroundActivity::Selection);
                            selectionJob=std::async(std::launch::async,[document=image,node,brush=drawBrush,range=pendingSelection,control=selectionControl]() mutable {
                                SelectionResult result;result.selection=range;result.revoiced=true;
                                try {
                                    replaceInstrumentSound(document.selected(),node,brush.instrument,brush.wave,control.get());
                                    result.document=std::move(document);result.changed=true;
                                } catch(const ImportCancelled&) {result.cancelled=true;}
                                  catch(const std::exception& e) {result.error=e.what();}
                                return result;
                            });
                            break;
                        }
                        if(!found) ImGui::TextDisabled("No instrument strokes on this page");
                        if(node && ImGui::Button("Older")) soundPage=node;
                        ImGui::EndPopup();
                    } else soundPage.reset();
                    ImGui::EndDisabled();
                }
                bool showShape=!image.selected().instrumentMode || ImGui::CollapsingHeader("Brush shape / eraser");
                instrumentTip("Show brush Size and Hardness. In Instrument mode they shape spectral erasing; instrument drawing always follows the stroke center as one voice.");
                if(showShape) {
                if(image.selected().instrumentMode) ImGui::TextWrapped("Size and Hardness shape the eraser. Drawing follows the stroke center.");
                // Compact shape swatch; the canvas predictor below also includes grid/compositing.
                ImVec2 preview=ImGui::GetCursorScreenPos();
                ImGui::InvisibleButton("Brush preview",{72,72});
                brushPreviewControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                if(ImGui::IsItemHovered()) {
                    if(image.selected().instrumentMode) ImGui::SetTooltip("Shows the brush/eraser shape and input pressure. Instrument drawing uses one center pitch; this footprint shapes Erase only. Ctrl+Alt+drag adjusts size; Ctrl+drag adjusts hardness.");
                    else ImGui::SetTooltip("Ctrl+Alt+drag: size / Ctrl+drag: hardness\nAlt+press: sample waveform and pan\nWheel: pitch / Shift+wheel: time\n%s",audio.rendering?"Rendering sound...":"Audio ready");
                }
                auto* previewDraw=ImGui::GetWindowDrawList();
                previewDraw->AddRectFilled(preview,{preview.x+72,preview.y+72},IM_COL32(14,21,33,255),5);
                previewDraw->AddRect({preview.x+.5f,preview.y+.5f},{preview.x+71.5f,preview.y+71.5f},IM_COL32(94,128,150,180),5);
                ImVec2 center{preview.x+36,preview.y+36};
                float previewRadius=std::min(23.0f,brush.radius);
                float previewPressure=brush.opacity(pointer.down && !pointer.gesture.active()?pointer.pressure:1.0f);
                for(int py=-23;py<=23;++py) for(int px=-23;px<=23;++px) {
                    float d=std::sqrt(float(px*px+py*py))/previewRadius;
                    if(d>1) continue;
                    float f=brushFalloff(d,brush.softness);
                    previewDraw->AddRectFilled({center.x+px,center.y+py},{center.x+px+1,center.y+py+1},color(f*previewPressure,drawBrush.wave));
                }
                drawBrushPanPreview(previewDraw,brushPanMask,center,previewRadius,brush,pointer.down && !pointer.gesture.active()?pointer.pressure:1.0f);
                ImGui::SameLine();ImGui::PushFont(smallAxisFont);
                ImGui::TextDisabled("BRUSH PREVIEW\nSize: %.0f px\nHardness: %.0f%%\nPressure: %.0f%%\nInput: %s",brush.radius*2,brush.hardness()*100,pointer.pressure*100,pointer.pen?"Pen":"Mouse");
                ImGui::PopFont();
                ImGui::Separator();
                ImGui::BeginDisabled(image.selected().instrumentMode && !eraseTool);
                ImGui::SetNextItemWidth(std::min(140.0f,ImGui::GetContentRegionAvail().x-65));float diameter=brush.radius*2;
                if(ImGui::SliderFloat("Size",&diameter,1,1024,"%.0f px")) brush.radius=diameter*.5f;
                radiusControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                instrumentTip("Diameter of the spectral eraser in screen pixels. Larger sizes remove a wider region in time and pitch. This does not thicken an instrument voice; switch to Erase to use it.");
                ImGui::SetNextItemWidth(std::min(140.0f,ImGui::GetContentRegionAvail().x-65));float hardness=brush.hardness();
                if(ImGui::SliderFloat("Hardness",&hardness,0,1,"%.2f")) brush.setHardness(hardness);
                instrumentTip("How sharply the eraser ends at its edge. Low values feather the removal gradually; high values remove more evenly up to a sharper boundary. Instrument drawing does not use brush hardness.");
                ImGui::EndDisabled();
                }
                float opacityRowWidth=ImGui::GetContentRegionAvail().x;
                if(ImGui::Checkbox("Erase",&eraseTool)) chooseTool(eraseTool?2:1);
                instrumentTip("Switch between adding a new instrument voice and removing existing sound. Erase acts on the sound's actual frequencies, using Size and Hardness. Undo restores an erased voice exactly.");
                if(opacityRowWidth>=260) ImGui::SameLine();
                auto& opacityBrush=activeBrush();
                if(ImGui::Checkbox(opacityRowWidth>=260?"Pressure controls Opacity":"Pressure Opacity",&opacityBrush.pressureOpacity)) pointer.finish(audio,image);
                pressureControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                if(ImGui::IsItemHovered() && image.selected().instrumentMode && !eraseTool) {
                    ImGui::SetTooltip("%s",usesStrikePressure(drawBrush.instrument.preset)?
                        "The strongest pressure in the stroke sets the whole strike. Disable for full strength.":
                        "Pressure follows the stroke. Press harder to get louder, ease off to get softer. Disable for full strength.");
                } else if(ImGui::IsItemHovered()) ImGui::SetTooltip("When enabled, pressing the pen harder makes a new voice louder or removes more sound while erasing. Disable for full strength regardless of pressure. Mouse pressure is always 100%%. Existing voices do not change.");
                ImGui::EndDisabled();
                ImGui::EndChild();
            }
            ImGui::End();ImGui::PopStyleVar(2);
        }
        if(showWaveformPanel) {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{5,2});ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{7,4});
            ImGui::SetNextWindowSizeConstraints({180,180},{FLT_MAX,FLT_MAX});
            if(ImGui::Begin("Waveform",&showWaveformPanel)) {
                ImGui::Dummy({0,6});
                ImGui::BeginChild("##waveform-contents",{0,0});
                ImGui::BeginDisabled(pointer.paintBusy() || editingBusy() || pendingDrawingMode || pendingAction!=DocumentAction::None || picker.busy());
                if(drawWavePicker(drawBrush.wave,barrelPicker,colorPickerControl,waveformControl,barrelKnobControl,barrelSnapControl,barrelSpinControl,image.selected().spectralMode)) pointer.finish(audio,image);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{ImGui::GetStyle().FramePadding.x,3});
                if(ImGui::Checkbox(ImGui::GetContentRegionAvail().x>=180?"Randomize Phase":"Random Phase",&drawBrush.randomPhase)) pointer.finish(audio,image);
                phaseControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("Give each new stroke its own stable random phases and, for noisy instruments, noise pattern. Once drawn, a stroke replays exactly the same way. Existing paint and audio stay unchanged. Applies in all drawing modes.");
                ImGui::PopStyleVar();
                ImGui::EndDisabled();
                ImGui::EndChild();
            }
            ImGui::End();ImGui::PopStyleVar(2);
        }
        if(showLayersPanel) {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{5,2});ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{7,4});
            ImGui::SetNextWindowSizeConstraints({180,180},{FLT_MAX,FLT_MAX});
            if(ImGui::Begin("Layers",&showLayersPanel)) {
                ImGui::Dummy({0,6});
                ImGui::BeginDisabled(floating.active() || pointer.paintBusy() || editingBusy() || pendingDrawingMode || pendingAction!=DocumentAction::None || picker.busy());
                bool revealSelected=revealedLayer!=image.selected().layerIdentity;revealedLayer=image.selected().layerIdentity;
                float listHeight=std::max(50.0f,ImGui::GetContentRegionAvail().y-ImGui::GetFrameHeight()-ImGui::GetStyle().ItemSpacing.y);
                if(ImGui::BeginChild("##paint-layers",{-1,listHeight})) {
                    for(int i=0;i<image.layerCount();++i) {
                        auto& layer=image.layer(i);ImGui::PushID(int(layer.layerIdentity));
                        ImVec2 cardOrigin=ImGui::GetCursorScreenPos();float cardWidth=ImGui::GetContentRegionAvail().x;
                        Rect card{cardOrigin,{cardOrigin.x+cardWidth,cardOrigin.y+72}};
                        layerCardControls[size_t(i)]=card;
                        auto* cardDraw=ImGui::GetWindowDrawList();
                        cardDraw->AddRectFilled(card.min,card.max,image.selectedLayer==i?IM_COL32(20,35,45,255):IM_COL32(14,21,33,255),5);
                        cardDraw->AddRect(card.min,card.max,image.selectedLayer==i?IM_COL32(97,226,201,150):IM_COL32(94,128,150,110),5);
                        cardDraw->AddLine({card.min.x+36,card.min.y+8},{card.min.x+36,card.max.y-8},IM_COL32(94,128,150,130));
                        ImGui::SetCursorScreenPos({card.min.x+3,card.min.y+3});
                        if(layerIconButton("##visibility",layerIcons.eye(layer.visible),layer.visible)) {
                            pointer.finish(audio,image);pointer.history.begin(image);layer.visible=!layer.visible;
                            if(pointer.history.commit(image)) ++visibilityRevision;
                        }
                        layerVisibilityControls[size_t(i)]={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                        if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s strokes: %s",layer.visible?"Hide":"Show",layer.layerName.c_str());
                        ImGui::SetCursorScreenPos({card.min.x+3,card.min.y+37});
                        if(layerIconButton("##mute",layerIcons.speaker(!layer.muted),!layer.muted)) {
                            pointer.finish(audio,image);pointer.history.begin(image);layer.muted=!layer.muted;
                            if(pointer.history.commit(image)) audio.requestRender(image);
                        }
                        layerMuteControls[size_t(i)]={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                        if(i==image.selectedLayer) layerMuteControl=layerMuteControls[size_t(i)];
                        if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s: %s",layer.muted?"Unmute":"Mute",layer.layerName.c_str());
                        ImVec2 titlePos{card.min.x+48,card.min.y+9};float titleWidth=std::max(30.0f,card.max.x-10-titlePos.x);
                        ImGui::SetCursorScreenPos(titlePos);
                        if(renamingLayer==layer.layerIdentity) {
                            if(focusLayerName) {ImGui::SetKeyboardFocusHere();focusLayerName=false;}
                            ImGui::SetNextItemWidth(titleWidth);
                            bool confirmed=ImGui::InputText("##layer-name",layerNameDraft.data(),layerNameDraft.size(),ImGuiInputTextFlags_EnterReturnsTrue|ImGuiInputTextFlags_AutoSelectAll);
                            bool cancelled=ImGui::IsKeyPressed(ImGuiKey_Escape),finished=confirmed || ImGui::IsItemDeactivated();
                            if(cancelled || finished) {
                                if(!cancelled) {
                                    std::string name=layerNameDraft.data();auto first=name.find_first_not_of(" \t\r\n");
                                    if(first!=std::string::npos) {
                                        name=name.substr(first,name.find_last_not_of(" \t\r\n")-first+1);
                                        if(name!=layer.layerName) {
                                            pointer.finish(audio,image);pointer.history.begin(image);layer.layerName=std::move(name);pointer.history.commit(image);
                                        }
                                    }
                                }
                                renamingLayer=0;
                            }
                        } else {
                            ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign,{0,.5f});
                            if(ImGui::Selectable(layer.layerName.c_str(),image.selectedLayer==i,ImGuiSelectableFlags_AllowDoubleClick,{titleWidth,ImGui::GetFrameHeight()})) {
                                pointer.finish(audio,image);image.selectedLayer=i;pointer.view.setLinear(layer.spectralMode);
                                if(ImGui::IsMouseDoubleClicked(0)) {
                                    renamingLayer=layer.layerIdentity;focusLayerName=true;
                                    std::snprintf(layerNameDraft.data(),layerNameDraft.size(),"%s",layer.layerName.c_str());
                                }
                            }
                            ImGui::PopStyleVar();
                            if(ImGui::IsItemHovered()) ImGui::SetTooltip("Double-click the layer name to rename. Enter or click away to save; Escape cancels.");
                        }
                        layerTitleControls[size_t(i)]={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                        ImGui::SetCursorScreenPos({titlePos.x,card.min.y+39});ImGui::TextUnformatted("-");ImGui::SameLine(0,6);
                        ImGui::SetNextItemWidth(std::max(30.0f,card.max.x-28-ImGui::GetCursorScreenPos().x));
                        float volume=layer.layerGain*100;
                        bool changed=ImGui::SliderFloat("##volume",&volume,0,200,"%.0f%%");
                        layerVolumeControls[size_t(i)]={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                        if(ImGui::IsItemActivated()) {pointer.finish(audio,image);pointer.history.begin(image);}
                        if(changed && layer.layerGain!=volume*.01f) {layer.layerGain=volume*.01f;audio.requestRender(image);}
                        if(ImGui::IsItemDeactivatedAfterEdit()) pointer.history.commit(image);
                        ImGui::SameLine(0,6);ImGui::TextUnformatted("+");
                        ImGui::SetCursorScreenPos(card.min);
                        ImGui::Dummy({cardWidth,72+(i+1<image.layerCount()?4.0f:0.0f)});
                        if(revealSelected && i==image.selectedLayer) ImGui::SetScrollHereY(.5f);
                        ImGui::PopID();
                    }
                }
                ImGui::EndChild();
                ImGui::BeginDisabled(image.layerCount()>=Spectrogram::maxLayers);
                if(ImGui::Button("+##layer")) {
                    pointer.finish(audio,image);pointer.history.begin(image);
                    Spectrogram layer;int suffix=2;
                    for(;;++suffix) {
                        layer.layerName="Layer "+std::to_string(suffix);bool exists=false;
                        for(int i=0;i<image.layerCount();++i) exists|=image.layer(i).layerName==layer.layerName;
                        if(!exists) break;
                    }
                    layer.setDrawingMode(image.selected().drawingMode());layer.lengthSamples=image.mixedLength();
                    image.layers.push_back(std::move(layer));image.selectedLayer=int(image.layers.size());
                    if(pointer.history.commit(image)) audio.requestRender(image);
                }
                layerAddControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                ImGui::EndDisabled();if(ImGui::IsItemHovered()) ImGui::SetTooltip("Add an independent paint layer; playback and exports mix all unmuted layers.");
                ImGui::SameLine();ImGui::BeginDisabled(image.layerCount()==1);
                if(ImGui::Button("-##layer")) {
                    pointer.finish(audio,image);pointer.history.begin(image);
                    if(image.selectedLayer==0) {
                        auto next=std::move(image.layers.front());image.layers.erase(image.layers.begin());
                        next.layers=std::move(image.layers);image=std::move(next);
                    } else image.layers.erase(image.layers.begin()+image.selectedLayer-1);
                    image.selectedLayer=0;pointer.view.setLinear(image.selected().spectralMode);
                    if(pointer.history.commit(image)) audio.requestRender(image);
                }
                layerRemoveControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                ImGui::EndDisabled();if(ImGui::IsItemHovered()) ImGui::SetTooltip("Delete the selected layer (Undo restores it).");
                ImGui::EndDisabled();
            }
            ImGui::End();ImGui::PopStyleVar(2);
        }
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{10,5});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{2,8});
        ImGui::Begin("Canvas",nullptr,ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoScrollWithMouse|ImGuiWindowFlags_NoScrollbar);
        ImGui::BeginDisabled(pointer.paintBusy() || editingBusy() || pendingDrawingMode || pendingAction!=DocumentAction::None || picker.busy());
        ImGui::TextColored({0.38f,0.89f,0.79f,1},"SPECTRAL SKETCHBOOK");
        ImGui::SameLine();ImGui::TextDisabled("- %s%s - %.2f s / %.0f kHz / MP3 320 kbps",documentName.c_str(),documentModified?" *":"",audio.contentDuration(),Spectrogram::sampleRate/1000.0);
        if(draggingFile) ImGui::GetForegroundDrawList()->AddText({vp->WorkPos.x+20,vp->WorkPos.y+175},ink,"Drop MP3 / WAV to import, or .ssk to open");
        ImGui::Separator();
        auto& brush=activeBrush();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{5,3});ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{7,5});
        ImVec2 controlsOrigin=ImGui::GetCursorScreenPos();float controlsWidth=ImGui::GetContentRegionAvail().x;
        ImGui::AlignTextToFramePadding();ImGui::TextUnformatted("Meter");ImGui::SameLine();ImGui::SetNextItemWidth(62);
        bool meterOpen=ImGui::BeginCombo("##meter",MusicalGrid::meters[musicalGrid.meter].label);
        meterControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        if(meterOpen) {
            for(int i=0;i<int(MusicalGrid::meters.size());++i) {
                if(ImGui::Selectable(MusicalGrid::meters[i].label,musicalGrid.meter==i)) musicalGrid.meter=i;
                meterOptions[i]={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                if(musicalGrid.meter==i) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();ImGui::AlignTextToFramePadding();ImGui::TextUnformatted("Tempo");ImGui::SameLine();ImGui::SetNextItemWidth(80);
        if(ImGui::SliderFloat("##tempo",&musicalGrid.tempo,MusicalGrid::minTempo,MusicalGrid::maxTempo,"%.1f",ImGuiSliderFlags_AlwaysClamp)) tempoDraft=musicalGrid.tempo;
        tempoControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SameLine();ImGui::AlignTextToFramePadding();ImGui::TextUnformatted("BPM");ImGui::SameLine();ImGui::SetNextItemWidth(55);
        bool tempoSubmitted=ImGui::InputFloat("##bpm",&tempoDraft,0,0,"%.1f",ImGuiInputTextFlags_EnterReturnsTrue|ImGuiInputTextFlags_AutoSelectAll);
        if(tempoSubmitted || ImGui::IsItemDeactivatedAfterEdit()) {
            if(std::isfinite(tempoDraft)) musicalGrid.tempo=std::clamp(tempoDraft,MusicalGrid::minTempo,MusicalGrid::maxTempo);
            tempoDraft=musicalGrid.tempo;
        }
        if(!ImGui::IsItemActive()) tempoDraft=musicalGrid.tempo;
        tempoInputControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        if(ImGui::IsItemHovered()) ImGui::SetTooltip("Quarter-note beats per minute (20-300). Changes the grid spacing.");
        ImGui::SameLine();ImGui::BeginDisabled(!audio.available());
        ImGui::AlignTextToFramePadding();ImGui::TextUnformatted("Volume");ImGui::SameLine();ImGui::SetNextItemWidth(80);
        float gain=audio.gain;
        if(ImGui::SliderFloat("##master-volume",&gain,0,1,"%.2f")) audio.gain=gain;
        volumeControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SameLine();ImGui::AlignTextToFramePadding();ImGui::TextUnformatted("Loop");ImGui::SameLine();
        bool loop=audio.loop;if(ImGui::Checkbox("##loop",&loop)) audio.loop=loop;
        loopControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::EndDisabled();
        float modeWidth=165,spacing=ImGui::GetStyle().ItemSpacing.x;
        float rightWidth=ImGui::CalcTextSize("Spectrogram").x+ImGui::GetFrameHeight()+ImGui::CalcTextSize("Mode").x+modeWidth+spacing*3;
        float leftEnd=ImGui::GetItemRectMax().x;
        // Keep every control usable at minimum width by wrapping the pinned pair.
        float rightY=leftEnd+spacing>controlsOrigin.x+controlsWidth-rightWidth?ImGui::GetCursorScreenPos().y:controlsOrigin.y;
        ImGui::SetCursorScreenPos({controlsOrigin.x+controlsWidth-rightWidth,rightY});
        ImGui::AlignTextToFramePadding();ImGui::TextUnformatted("Spectrogram");ImGui::SameLine();ImGui::Checkbox("##spectrogram",&showSpectrogram);
        spectrogramControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        if(ImGui::IsItemHovered()) ImGui::SetTooltip("Analyze the audible mix of visible layers. Hidden layers keep playing and exporting; their spectrum is omitted only from this view.");
        if(showSpectrogram) {
            bool hidden=false;for(int i=0;i<image.layerCount();++i) hidden|=!image.layer(i).visible;
            if(hidden) spectrumView.requestVisible(image,audio.samples(),audio.documentRevision()+visibilityRevision);
            else spectrumView.request(audio.samples());
        }
        ImGui::SameLine();ImGui::AlignTextToFramePadding();ImGui::TextUnformatted("Mode");ImGui::SameLine();ImGui::SetNextItemWidth(modeWidth);
        constexpr const char* modeNames[]={"Notes (Logarithmic)","Spectrum (Linear)","Instrument"};
        int drawingMode=image.selected().drawingMode();
        ImGui::BeginDisabled(floating.active());
        bool modeOpen=ImGui::BeginCombo("##mode",modeNames[drawingMode]),modeChanged=false;
        modeControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        if(modeOpen) {
            for(int i=0;i<3;++i) {
                if(ImGui::Selectable(modeNames[i],drawingMode==i)) {drawingMode=i;modeChanged=true;}
                if(i==1) spectrumModeOption={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                if(i==2) instrumentModeOption={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        if(modeChanged && drawingMode!=image.selected().drawingMode()) {
            pointer.finish(audio,image);
            if(suppressConversionWarning) applyDrawingMode(image.selectedLayer,drawingMode);
            else {conversionLayer=image.selectedLayer;pendingDrawingMode=drawingMode;conversionDontShowDraft=false;}
        }
        if(ImGui::IsItemHovered()) ImGui::SetTooltip("Notes: musical pitch and waveform overtones. Spectrum: linear Hz and direct energy. Instrument: one voice per gesture, with Bass/Kick/Pluck envelopes on a musical pitch scale. Existing sound is retained exactly; only new paint uses the selected mode. Undo restores the previous canvas.");
        auto spectrum=spectrumView.snapshot();
        ImGui::PopStyleVar(2);
        ImVec2 origin=ImGui::GetCursorScreenPos();
        const float gutter=124;
        float w=std::max(200.0f,ImGui::GetWindowPos().x+ImGui::GetWindowSize().x-origin.x-gutter-18);
        float transportRowHeight=ImGui::GetTextLineHeight()+8;
        float footerHeight=44+transportRowHeight+8+ImGui::GetFrameHeight();
        float h=std::max(180.0f,ImGui::GetContentRegionAvail().y-35-footerHeight);
        // Whole-sample overview controls the start of the visible time window.
        Rect overview{{origin.x+gutter,origin.y+2},{origin.x+gutter+w,origin.y+32}};
        float sampleDuration=std::max(.001f,image.seconds());
        ImGui::SetCursorScreenPos(overview.min);ImGui::InvisibleButton("##time-view",{w,overview.h()});
        timeViewControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        if(ImGui::IsItemActivated()) {
            pointer.finish(audio,image);
            float mouseTime=(ImGui::GetIO().MousePos.x-overview.min.x)/w*sampleDuration;
            float markerX=overview.min.x+w*std::clamp(pointer.time.start/sampleDuration,0.0f,1.0f);
            viewGrabOffset=std::abs(ImGui::GetIO().MousePos.x-markerX)<10?pointer.time.start-mouseTime:0;
        }
        if(ImGui::IsItemActive() && ImGui::IsMouseDown(0))
            pointer.time.start=std::clamp((ImGui::GetIO().MousePos.x-overview.min.x)/w*sampleDuration+viewGrabOffset,TimeViewport::minStart,TimeViewport::maxStart);
        if(ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        auto* overviewDraw=ImGui::GetWindowDrawList();
        Rect overviewFrame{{overview.min.x-3,overview.min.y},{overview.max.x+3,overview.max.y+1}};
        overviewDraw->AddRectFilled(overviewFrame.min,overviewFrame.max,IM_COL32(9,15,24,255));
        float visibleStart=overview.min.x+w*std::clamp(pointer.time.start/sampleDuration,0.0f,1.0f);
        float visibleEnd=overview.min.x+w*std::clamp((pointer.time.start+pointer.time.span())/sampleDuration,0.0f,1.0f);
        overviewDraw->AddRectFilled({visibleStart,overview.min.y+1},{visibleEnd,overview.max.y-1},IM_COL32(97,226,201,35));
        overviewDraw->AddRect({overviewFrame.min.x+.5f,overviewFrame.min.y+.5f},{overviewFrame.max.x-.5f,overviewFrame.max.y-.5f},IM_COL32(94,128,150,220));
        overviewDraw->AddLine({visibleStart,overview.min.y+2},{visibleStart,overview.max.y-2},ink,2);
        overviewDraw->AddRectFilled({std::clamp(visibleStart-4,overview.min.x,overview.max.x-8),overview.min.y+2},{std::clamp(visibleStart-4,overview.min.x,overview.max.x-8)+8,overview.min.y+9},ink);
        drawTimeTicks(overviewDraw,overview,0,sampleDuration,muted);
        canvas={{origin.x+gutter,origin.y+35},{origin.x+gutter+w,origin.y+35+h}};
        if(performance && !eraserPerformance) {pointer.x=canvas.min.x+w*(.5f+.15f*std::sin(frames*.04f));pointer.y=canvas.min.y+h*.5f;}
        if(panPerformance && frames>=90) drawBrush.radius=512;
        pointer.updateNoteLock(canvas);
        float cursorY=pointer.canvasY(canvas);
        auto* dl=ImGui::GetWindowDrawList();
        if(smoke && smokeProjectVerified && smokeDefaultScaleVerified && smokeDockStage<82) pointer.time.start=-pointer.time.span()*.25f;
        auto& view=pointer.view;
        const bool canvasInteractive=!editingBusy() && !pendingDrawingMode && pendingAction==DocumentAction::None &&
              !saveThenContinue && !picker.busy() && !barrelPicker.picking && !barrelPicker.dragging &&
            !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel);
        ImGui::GetIO().MouseDrawCursor=false;
        // Painting may retain a captured or pitch-locked point. Cursor visibility
        // follows the actual GUI pointer, including panel-filtered mouse motion.
        ImVec2 hoverPoint=performance?ImVec2{pointer.x,pointer.y}:ImGui::GetIO().MousePos;
        bool overCanvas=(performance || pointerInWindow) && ImGui::IsMousePosValid(&hoverPoint) &&
            canvas.contains(hoverPoint.x,hoverPoint.y) && !overPanel(hoverPoint);
        bool showSampler=(pointer.sampleTool || pointer.altSample()) && !pointer.gesture.active() && !pointer.spaceHeld;
        const bool paintToolActive=!selectTool && !lassoTool && !pointer.sampleTool && !pointer.altSample();
        bool showStamp=paintToolActive && !showSampler && canvasInteractive && !pointer.spaceHeld && !pointer.panning &&
            overCanvas;
        lastFootprintVisible=showStamp;
        ImVec2 stampTip{pointer.x,cursorY};
        if(showStamp) {
            if(pointer.gesture.mode==BrushDrag::Size) {
                const auto& g=pointer.gesture;
                float dx=g.x-g.originX,dy=g.y-g.originY,distance=std::hypot(dx,dy);
                float factor=distance>0?std::min(distance,1024.0f)/distance:0;
                stampTip={g.originX+dx*factor*.5f,g.originY+dy*factor*.5f};
            }
        }
        Uint64 rasterStart=performance?SDL_GetTicksNS():0;
        auto& raster=showSpectrogram?spectrumRaster:canvasRaster;
        auto& worker=showSpectrogram?spectrumCanvasWorker:canvasWorker;
        CanvasWorker::View rasterView{pointer.time.start,pointer.time.span(),view.bottom,view.top(),h,view.linear,showSpectrogram,activeColorVision};
        // Cursor coverage is drawn immediately below, independent of worker
        // completion. Canvas jobs carry only document/view changes, not motion.
        const CanvasWorker::Cursor rasterCursor{};
        CanvasWorker::Move moving;
        if(floating.active()) moving=floatingMove();
        if(moving.enabled) worker.request(floating.active()?*floating.source:image,rasterView,rasterCursor,audio.documentRevision()+pointer.paintRevision+visibilityRevision,false,nullptr,&moving);
        else if(showSpectrogram && spectrum.image) worker.request(*spectrum.image,rasterView,rasterCursor,spectrum.revision*2+1,performance && frames>=90);
        else worker.request(image,rasterView,rasterCursor,audio.documentRevision()+pointer.paintRevision+visibilityRevision,
            (performance && frames>=90) || !paintRasterWasActive || rasterDocumentRevision!=audio.documentRevision()+visibilityRevision,
            pointer.paintDamage?&*pointer.paintDamage:nullptr);
        paintRasterWasActive=!showSpectrogram;rasterDocumentRevision=audio.documentRevision()+visibilityRevision;pointer.paintDamage.reset();
        auto frame=worker.snapshot();
        if(floating.active() && !floating.deleteRequested && frame && frame->document && frame->move==floatingMove()) {
            if(floating.commitRequested) {
                if(frame->documentChanged) {
                    pointer.history.begin(image);image=*frame->document;
                    if(pointer.history.commit(image,true)) audio.requestRender(image);
                }
                floating.clear();lastAuditionedMove.reset();pointer.selection.floating=false;
                status="Floating selection committed.";
            } else if(!lastAuditionedMove || *lastAuditionedMove!=frame->move) {
                audio.requestRender(*frame->document,true);lastAuditionedMove=frame->move;
            }
        }
        auto& uploaded=showSpectrogram?spectrumUpload:canvasUpload;
        if(frame && frame->move.enabled==moving.enabled && frame->view.linear==rasterView.linear && frame->view.spectrum==rasterView.spectrum && frame->view.colorVision==rasterView.colorVision && (uploaded!=frame->serial || textureSpectrum!=showSpectrogram)) {
            raster.firstRow=frame->firstRow;raster.rowCount=frame->rowCount;
            if(smoke) raster.pixels=frame->pixels;
            SDL_Rect region{0,frame->firstRow,Spectrogram::columns,frame->rowCount};
            const auto& base=frame->basePixels.empty()?frame->pixels:frame->basePixels;
            SDL_UpdateTexture(baseTexture,&region,base.data()+size_t(frame->firstRow)*Spectrogram::columns,Spectrogram::columns*4);
            if(frame->cursor.visible) SDL_UpdateTexture(texture,&region,frame->pixels.data()+size_t(frame->firstRow)*Spectrogram::columns,Spectrogram::columns*4);
            if(!frame->panField.mask.empty()) {
                const auto& clean=frame->basePanField.mask.empty()?frame->panField:frame->basePanField;
                SDL_UpdateTexture(basePanTexture,&region,clean.mask.data()+size_t(frame->firstRow)*Spectrogram::columns,Spectrogram::columns*4);
                if(frame->cursor.visible) SDL_UpdateTexture(panTexture,&region,frame->panField.mask.data()+size_t(frame->firstRow)*Spectrogram::columns,Spectrogram::columns*4);
            }
            uploaded=frame->serial;textureSpectrum=showSpectrogram;displayedFrame=frame;
            if(performance) {workerCanvasMilliseconds+=frame->milliseconds;++workerCanvasFrames;}
        }
        if(performance) rasterNs+=SDL_GetTicksNS()-rasterStart;
        // Shared frame with two pixels of clear space inside its border and divider.
        Rect plotFrame{{origin.x,canvas.min.y-3},{canvas.max.x+3,canvas.max.y+3}};
        float scaleDivider=canvas.min.x-3;
        dl->AddRectFilled(plotFrame.min,plotFrame.max,IM_COL32(9,15,24,255));
        dl->AddRect({plotFrame.min.x+.5f,plotFrame.min.y+.5f},{plotFrame.max.x-.5f,plotFrame.max.y-.5f},IM_COL32(94,128,150,220));
        dl->AddLine({scaleDivider+.5f,plotFrame.min.y},{scaleDivider+.5f,plotFrame.max.y},IM_COL32(94,128,150,220));
        dl->AddRectFilled(canvas.min,canvas.max,IM_COL32(14,21,33,255));
        if(displayedFrame) if(auto placement=CanvasWorker::presentation(*displayedFrame,rasterView)) {
            // Reproject completed pixels immediately while the next view renders.
            // A cursor stamp is screen-sized and must never inherit this transform.
            bool preview=CanvasWorker::canPresentPreview(*displayedFrame,rasterView,rasterCursor);
            dl->PushClipRect(canvas.min,canvas.max,true);
            dl->AddImage((ImTextureID)(intptr_t)(preview?texture:baseTexture),
                {canvas.min.x+placement->left*w,canvas.min.y+placement->top*h},
                {canvas.min.x+placement->right*w,canvas.min.y+placement->bottom*h},
                {placement->u0,placement->v0},{placement->u1,placement->v1});
            if(!showSpectrogram && !view.linear) {
                const auto& field=preview || displayedFrame->basePanField.mask.empty()?displayedFrame->panField:displayedFrame->basePanField;
                PanOverlay::Mapping mapping{canvas.min.x+placement->left*w,canvas.min.y+placement->top*h,
                    canvas.min.x+placement->right*w,canvas.min.y+placement->bottom*h,placement->u0,placement->v0,placement->u1,placement->v1};
                Uint64 overlayStart=performance?SDL_GetTicksNS():0;
                double seconds=double(SDL_GetTicksNS())/1e9;
                if(field.bins) {
                    panOverlayWorker.request(displayedFrame,mapping,seconds,preview);
                    if(auto mesh=panOverlayWorker.snapshot()) drawPanOverlay(dl,preview?panTexture:basePanTexture,*mesh,mapping,seconds);
                }
                if(performance) rasterNs+=SDL_GetTicksNS()-overlayStart;
            }
            dl->PopClipRect();
        }
        if(showStamp && image.selected().instrumentMode && !brush.erase) {
            dl->PushClipRect(canvas.min,canvas.max,true);
            auto c=IM_COL32(215,245,240,240);
            dl->AddLine({stampTip.x-6,stampTip.y},{stampTip.x+6,stampTip.y},c,1.5f);
            dl->AddLine({stampTip.x,stampTip.y-6},{stampTip.x,stampTip.y+6},c,1.5f);
            dl->PopClipRect();
        }
        if(showStamp && !showSpectrogram && (!image.selected().instrumentMode || brush.erase)) {
            Uint64 cursorStart=performance?SDL_GetTicksNS():0;
            dl->PushClipRect(canvas.min,canvas.max,true);
            drawBrushCursor(dl,brushPanMask,stampTip,brush,pointer.down && !pointer.gesture.active()?pointer.pressure:1.0f,image.selected().spectralMode);
            dl->PopClipRect();
            if(performance) rasterNs+=SDL_GetTicksNS()-cursorStart;
        }
        std::vector<double> frequencyTicks;
        if(view.linear) {
            double raw=(view.frequencyAt(0)-view.frequencyAt(1))*45/h,power=std::pow(10.0,std::floor(std::log10(raw)));
            double scaled=raw/power,step=(scaled<1.5?1:scaled<3?2:scaled<7?5:10)*power;
            for(double hz=std::ceil(view.frequencyAt(1)/step)*step;hz<=view.frequencyAt(0);hz+=step) frequencyTicks.push_back(hz);
        }
        dl->PushClipRect(canvas.min,canvas.max,true);
        for(double hz:frequencyTicks) {
            float y=canvas.min.y+view.normalizedY(float(Spectrogram::rowForFrequency(hz)))*h;
            dl->AddLine({canvas.min.x,y},{canvas.max.x,y},IM_COL32(139,181,196,85),1);
        }
        if(!view.linear) for(int note=int(std::ceil(Spectrogram::midiForRow(0)));note<=int(std::floor(Spectrogram::midiForRow(Spectrogram::rows-1)));++note) {
            float y=canvas.min.y+view.normalizedY(Spectrogram::rowForMidi(float(note)))*h;
            bool octave=note%12==0;
            dl->AddLine({canvas.min.x,y},{canvas.max.x,y},octave?IM_COL32(139,181,196,110):IM_COL32(103,128,152,30),octave?1.2f:1.0f);
        }
        // Conventional hearing-range guides share the canvas frequency mapping.
        for(double hz:{20.0,20000.0}) {
            float row=float(Spectrogram::rowForFrequency(hz));
            if(hz>Spectrogram::maxFrequency || hz<view.frequencyAt(1) || hz>view.frequencyAt(0)) continue;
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
        if(paintToolActive && canvasInteractive && overCanvas && !pointer.spaceHeld && !pointer.panning && !pointer.gesture.active()) {
            ImVec2 tip{pointer.x,cursorY};
            ImU32 c=brush.erase?IM_COL32(255,136,140,230):ink;
            // The fill is the predicted canvas texture, not alpha-blended rings.
            if(!image.selected().instrumentMode || brush.erase) dl->AddCircle(tip,brush.radius,(c&0x00ffffff)|IM_COL32(0,0,0,145),80,1);
            dl->AddLine({tip.x-3,tip.y},{tip.x+3,tip.y},c);dl->AddLine({tip.x,tip.y-3},{tip.x,tip.y+3},c);
        }
        dl->PopClipRect();
        // Extend pitch guides behind the labels, with a lower contrast than the canvas grid.
        dl->PushClipRect({origin.x+3,canvas.min.y},{scaleDivider-2,canvas.max.y},true);
        for(double hz:frequencyTicks) {
            float y=canvas.min.y+view.normalizedY(float(Spectrogram::rowForFrequency(hz)))*h;
            dl->AddLine({origin.x+3,y},{scaleDivider-2,y},IM_COL32(139,181,196,32));
        }
        if(!view.linear) for(int note=int(std::ceil(Spectrogram::midiForRow(0)));note<=int(std::floor(Spectrogram::midiForRow(Spectrogram::rows-1)));++note) {
            float y=canvas.min.y+view.normalizedY(Spectrogram::rowForMidi(float(note)))*h;
            dl->AddLine({origin.x+3,y},{scaleDivider-2,y},note%12==0?IM_COL32(139,181,196,40):IM_COL32(103,128,152,18));
        }
        for(double hz:{20.0,20000.0}) {
            float y=canvas.min.y+view.normalizedY(float(Spectrogram::rowForFrequency(hz)))*h;
            for(float x=canvas.min.x-13;x>=origin.x-8;x-=13)
                dl->AddLine({x,y},{x+8,y},IM_COL32(255,140,0,65));
        }
        dl->PopClipRect();
        dl->PushClipRect({origin.x+3,canvas.min.y},{canvas.min.x-12,canvas.max.y},true);
        for(double hz:frequencyTicks) {
            float y=canvas.min.y+view.normalizedY(float(Spectrogram::rowForFrequency(hz)))*h;
            if(y<canvas.min.y+14 || y>canvas.max.y-14) continue;
            char label[32];std::snprintf(label,sizeof(label),hz>=1000?"%.1f kHz":"%.0f Hz",hz>=1000?hz/1000:hz);
            dl->AddText({origin.x+8,y-6},ink,label);
        }
        static const char* axisNotes[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        if(!view.linear) for(int note=int(std::ceil(Spectrogram::midiForRow(0)));note<=int(std::floor(Spectrogram::midiForRow(Spectrogram::rows-1)));++note) {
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
                dl->AddText(smallAxisFont,10,{origin.x+(note%2?92.0f:79.0f),labelY},muted,label);
            }
        }
        if(view.top()>=Spectrogram::rows-1-.01f) {
            dl->AddLine(canvas.min,{canvas.max.x,canvas.min.y},ink);
            char label[32];std::snprintf(label,sizeof(label),"%.0f kHz",Spectrogram::maxFrequency/1000);
            dl->AddText({origin.x+8,canvas.min.y+2},ink,label);
        }
        if(view.bottom<.01f) dl->AddText({origin.x+8,canvas.max.y-14},ink,"1 Hz");
        dl->PopClipRect();
        // Stable positions above the scale; activity is read without waiting
        // for workers. Brief jobs stay visible long enough to register.
        backgroundActivity.draw({origin.x+4,origin.y+2},BackgroundActivity::Statuses{{
            {pointer.paintBusy(),pointer.paintRevision},{audio.rendering.load(),audio.requestedCount()},
            canvasWorker.activityStatus(),spectrumCanvasWorker.activityStatus(),{spectrum.updating,spectrum.revision},
            panOverlayWorker.activityStatus(),{selectionJob.valid(),0},{conversionJob.valid(),0},
            {importJob.valid(),0},{saveJob.valid(),0},{sampleDumpJob.valid(),0},{encoder!=nullptr,0},
            preferencesWriter.activityStatus(),DeferredCleanup::instance().activityStatus()}});
        if(canvasInteractive && overCanvas && cursorY>=canvas.min.y && cursorY<=canvas.max.y && pointer.x>=origin.x && pointer.x<=canvas.max.x && !overPanel({pointer.x,pointer.y})) {
            dl->PushClipRect({origin.x+3,canvas.min.y},{scaleDivider,canvas.max.y},true);
            dl->AddTriangleFilled({scaleDivider-1,cursorY},{scaleDivider-7,cursorY-3},{scaleDivider-7,cursorY+3},ink);
            dl->PopClipRect();
        }
        ImGui::SetCursorScreenPos({canvas.max.x+2,canvas.min.y});
        float scroll=view.bottom;
        if(ImGui::VSliderFloat("##pitch-scroll",{16,h},&scroll,0,view.maxBottom(),"")) {
            pointer.finish(audio,image);view.bottom=scroll;
        }
        ImGui::SetCursorScreenPos(origin);ImGui::Dummy({gutter+w,h+62});
        // The time ruler has its own border; playback controls remain outside it.
        if(pointer.selection.layer==image.selected().layerIdentity && (pointer.selection.exists() || selectTool || (lassoTool && !pointer.selection.outline.points.empty()))) {
            float left=canvas.min.x+pointer.time.normalizedX(float(pointer.selection.start))*canvas.w();
            float right=canvas.min.x+pointer.time.normalizedX(float(pointer.selection.end))*canvas.w();
            float hintTop=canvas.min.y,hintBottom=canvas.max.y;
            dl->PushClipRect(canvas.min,canvas.max,true);
            if(pointer.selection.lasso) {
                const auto& selected=pointer.selection;
                auto project=[&](SelectionPoint p) {
                    double hz=image.selected().rowFrequency(p.row+selected.rowShift);
                    float axis=view.axisForFrequency(hz);
                    return ImVec2{canvas.min.x+pointer.time.normalizedX(float(p.time+selected.timeShift))*canvas.w(),canvas.min.y+(view.top()-axis)/view.span()*canvas.h()};
                };
                hintTop=project({selected.outline.left,selected.outline.top}).y;
                hintBottom=project({selected.outline.right,selected.outline.bottom}).y;
                int budget=2048;
                auto segment=[&](ImVec2 a,ImVec2 b) {
                    // Clip before subdividing: zoom/pan never grows marquee work.
                    float dx=b.x-a.x,dy=b.y-a.y,lo=0,hi=1;
                    auto clip=[&](float p,float q) {if(p==0) return q>=0;float t=q/p;if(p<0) lo=std::max(lo,t);else hi=std::min(hi,t);return hi>=lo;};
                    if(!clip(-dx,a.x-canvas.min.x) || !clip(dx,canvas.max.x-a.x) || !clip(-dy,a.y-canvas.min.y) || !clip(dy,canvas.max.y-a.y)) return;
                    ImVec2 start{a.x+dx*lo,a.y+dy*lo},end{a.x+dx*hi,a.y+dy*hi};
                    dl->AddLine(start,end,floating.active()?IM_COL32(0,0,0,240):IM_COL32(143,216,255,240),2);
                    if(!floating.active()) return;
                    dx=end.x-start.x;dy=end.y-start.y;float length=std::hypot(dx,dy);if(length<=0) return;
                    float phase=float(std::fmod(double(SDL_GetTicks())*.012,8.0));
                    for(float d=-8+phase;d<length && budget>0;d+=8,--budget) {
                        float first=std::max(0.0f,d),last=std::min(length,d+4);if(last<=first) continue;
                        dl->AddLine({start.x+dx*first/length,start.y+dy*first/length},{start.x+dx*last/length,start.y+dy*last/length},IM_COL32(240,248,255,255),2);
                    }
                };
                const auto& points=selected.outline.points;
                for(size_t i=1;i<points.size();++i) segment(project(points[i-1]),project(points[i]));
                if(points.size()>2) segment(project(points.back()),project(points.front()));
            } else {
            dl->AddRectFilled({left,canvas.min.y},{right,canvas.max.y},IM_COL32(105,193,255,35));
            if(floating.active()) {
                auto ants=[&](ImVec2 a,ImVec2 b) {
                    dl->AddLine(a,b,IM_COL32(0,0,0,230),2);
                    float dx=b.x-a.x,dy=b.y-a.y,length=std::hypot(dx,dy);if(length<=0) return;
                    float phase=float(std::fmod(double(SDL_GetTicks())*.012,8.0));
                    for(float d=-8+phase;d<length;d+=8) {
                        float lo=std::max(0.0f,d),hi=std::min(length,d+4);if(hi<=lo) continue;
                        dl->AddLine({a.x+dx*lo/length,a.y+dy*lo/length},{a.x+dx*hi/length,a.y+dy*hi/length},IM_COL32(240,248,255,255),2);
                    }
                };
                float lo=std::max(left,canvas.min.x+1),hi=std::min(right,canvas.max.x-1);
                if(hi>lo) {
                    ants({lo,canvas.min.y+1},{hi,canvas.min.y+1});ants({hi,canvas.max.y-1},{lo,canvas.max.y-1});
                    if(left>=canvas.min.x && left<=canvas.max.x) ants({left,canvas.max.y-1},{left,canvas.min.y+1});
                    if(right>=canvas.min.x && right<=canvas.max.x) ants({right,canvas.min.y+1},{right,canvas.max.y-1});
                }
            } else {
                dl->AddLine({left,canvas.min.y},{left,canvas.max.y},IM_COL32(143,216,255,235),2);
                dl->AddLine({right,canvas.min.y},{right,canvas.max.y},IM_COL32(143,216,255,235),2);
                if(pointer.selection.exists()) for(float edge:{left,right})
                    dl->AddRectFilled({edge-3,canvas.min.y+canvas.h()*.5f-15},{edge+3,canvas.min.y+canvas.h()*.5f+15},IM_COL32(170,225,255,220),2);
            }
            }
            if(pointer.selection.exists() && right>=canvas.min.x && left<=canvas.max.x && hintBottom>=canvas.min.y && hintTop<=canvas.max.y) {
                const char* hint=floating.active()?"Enter to Commit":"Ctrl+Drag to Move";
                float available=canvas.max.x-right-16,wrap=available>=60?std::min(available,160.0f):160.0f;
                ImVec2 size=ImGui::CalcTextSize(hint,nullptr,false,wrap);
                float hintX=available>=60?right+10:std::clamp(right+10,canvas.min.x+6,std::max(canvas.min.x+6,canvas.max.x-size.x-6));
                ImVec2 pos{hintX,(hintTop+hintBottom-size.y)*.5f};
                dl->AddRectFilled({pos.x-4,pos.y-3},{pos.x+size.x+4,pos.y+size.y+3},IM_COL32(9,15,24,215),3);
                dl->AddText(ImGui::GetFont(),ImGui::GetFontSize(),pos,IM_COL32(223,239,250,255),hint,nullptr,wrap);
            }
            dl->PopClipRect();
        }
        ImVec2 timelineMin{canvas.min.x-3,canvas.max.y+2};
        ImGui::SetCursorScreenPos({origin.x+7,canvas.max.y+12});
        if(auto ram=processMemory.snapshot()) {
            double mib=double(*ram)/(1024*1024);
            if(mib>=1024) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(muted),"RAM %.2f GiB",mib/1024);
            else ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(muted),"RAM %.1f MiB",mib);
        } else ImGui::TextDisabled("RAM --");
        if(ImGui::IsItemHovered()) ImGui::SetTooltip("Resident memory used by this app (working set / RSS).\nUpdated once a second. GPU memory is excluded.");
        ImVec2 timelineMax{canvas.max.x+3,canvas.max.y+36};
        dl->AddRectFilled(timelineMin,timelineMax,IM_COL32(9,15,24,255));
        dl->AddRect({timelineMin.x+.5f,timelineMin.y+.5f},{timelineMax.x-.5f,timelineMax.y-.5f},IM_COL32(94,128,150,220));
        // The arrow and time ruler share one seek surface and retain capture
        // during drags, including when the pointer leaves the timeline.
        ImGui::SetCursorScreenPos({canvas.min.x,canvas.max.y+4});
        ImGui::InvisibleButton("Timeline",{w,32});
        rulerControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        bool timelineActive=ImGui::IsItemActive(),timelineHovered=ImGui::IsItemHovered();
        if(timelineActive && ImGui::IsMouseDown(0)) audio.seek(pointer.time.timeAt(std::clamp((ImGui::GetIO().MousePos.x-canvas.min.x)/w,0.0f,1.0f)));
        if(timelineActive || timelineHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        drawTimeTicks(dl,rulerControl,pointer.time.start,pointer.time.span(),muted);
        playheadControl={{playX-10,canvas.max.y+4},{playX+10,canvas.max.y+19}};
        if(playX>=canvas.min.x && playX<=canvas.max.x) {
            ImVec2 arrow[]={{playX-7,canvas.max.y+4},{playX+7,canvas.max.y+4},{playX+7,canvas.max.y+10},{playX,canvas.max.y+17},{playX-7,canvas.max.y+10}};
            dl->PushClipRect(timelineMin,timelineMax,true);
            dl->AddConvexPolyFilled(arrow,5,timelineActive?IM_COL32(255,224,165,255):IM_COL32(255,202,122,255));
            dl->PopClipRect();
        }
        ImVec2 transportOrigin{origin.x,canvas.max.y+44};
        ImGui::SetCursorScreenPos(transportOrigin);float transportWidth=ImGui::GetContentRegionAvail().x;
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{7,4});
        ImGui::BeginDisabled(!audio.available());
        float buttonWidth=80,playWidth=80,buttonGap=ImGui::GetStyle().ItemSpacing.x;
        float buttonsWidth=buttonWidth*2+playWidth+buttonGap*2;
        ImGui::SetCursorScreenPos({transportOrigin.x+(transportWidth-buttonsWidth)*.5f,transportOrigin.y});
        if(ImGui::Button("|< Start",{buttonWidth,0})) audio.seek(0);
        playbackControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SameLine();if(ImGui::Button(audio.playing?"Pause":"Play",{playWidth,0})) audio.toggle();
        playButtonControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SameLine();if(ImGui::Button("End >|",{buttonWidth,0})) {audio.playing=false;audio.seek(audio.contentDuration());}
        endButtonControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        char playbackTime[64];std::snprintf(playbackTime,sizeof(playbackTime),"%.2f / %.2f s",audio.position(),audio.contentDuration());
        dl->AddText({endButtonControl.max.x+12,transportOrigin.y+4},muted,playbackTime);
        ImGui::EndDisabled();ImGui::PopStyleVar();
        ImGui::SetCursorScreenPos({origin.x,transportOrigin.y+transportRowHeight+8});
        ImGui::BeginDisabled(pointer.paintBusy() || editingBusy() || picker.busy());
        auto truncate=[&](bool before) {
            if(floating.active()) {status="Enter commits the floating selection; Esc cancels it.";return;}
            pointer.finish(audio,image);pointer.history.begin(image);
            int cut=int(std::round(audio.position()*Spectrogram::sampleRate));
            if(before) {image.truncateBefore(cut);audio.seek(0);pointer.time.start=0;}
            else image.truncateAfter(cut);
            if(pointer.history.commit(image)) audio.requestRender(image);
            status=before?"Removed everything before playhead; remainder shifted to zero.":"Removed everything after playhead.";
        };
        if(ImGui::Button("Truncate before")) truncate(true);
        ImGui::SameLine();if(ImGui::Button("Truncate after")) truncate(false);
        truncateControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::SameLine();ImGui::BeginDisabled(!hasDeleteSelection());
        if(ImGui::Button("Delete Selection")) launchSelection(SelectionAction::Delete);
        deleteSelectionControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
        ImGui::EndDisabled();
        if(!lassoTool || pointer.sampleTool) {
            ImGui::SameLine();ImGui::BeginDisabled(!hasSelection());
            if(ImGui::Button("Keep Selection")) launchSelection(SelectionAction::Keep);
            keepSelectionControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
            ImGui::EndDisabled();
        } else keepSelectionControl={};
        if(smoke && frames==133 && truncateControl.max.y>ImGui::GetCurrentWindow()->WorkRect.Max.y+1) {
            SDL_Log("Playback controls do not fit the minimum window height");result=6;running=false;
        }
        if(smoke && frames==133) {
            float center=ImGui::GetWindowPos().x+ImGui::GetWindowSize().x*.5f;
            auto* toolbar=ImGui::FindWindowByName("##MainMenuBar");
            if(canvasZoomControl.min.y<toolbar->Pos.y+4 || zoomControl.max.y>toolbar->Pos.y+toolbar->Size.y-4) {
                SDL_Log("Main toolbar controls must retain top and bottom margins");result=6;running=false;
            }
            if(std::abs((playbackControl.min.x+endButtonControl.max.x)*.5f-center)>1 ||
               std::abs(volumeControl.min.y-tempoControl.min.y)>1 ||
               std::abs(loopControl.min.y-tempoControl.min.y)>1 ||
               volumeControl.min.x<=tempoInputControl.max.x || loopControl.min.x<=volumeControl.max.x ||
               std::abs(truncateControl.max.y-ImGui::GetCurrentWindow()->WorkRect.Max.y)>1) {
                SDL_Log("Transport must keep its buttons centered, place Volume/Loop beside tempo, and fill the footer");result=6;running=false;
            }
        }
        ImGui::EndDisabled();
        std::string footerStatus=audio.available()?status:"Audio unavailable: "+audio.error;
        if(sampleDumpJob.valid()) footerStatus="Dumping sample values... "+std::to_string(int(sampleDumpControl->progress*100))+"%";
        if(scoreBusy) footerStatus="Drawing strokes "+std::to_string(int(selectionControl->progress.load()*100))+"%  (Esc cancels)";
        else if(selectionJob.valid()) footerStatus=std::string("Working on selection ")+"|/-\\"[(SDL_GetTicks()/150)%4];
        if(!footerStatus.empty()) {
            ImGui::SameLine();ImVec2 statusMin=ImGui::GetCursorScreenPos();
            float statusWidth=std::max(1.0f,ImGui::GetContentRegionAvail().x),statusHeight=ImGui::GetFrameHeight();
            ImGui::InvisibleButton("##status-message",{statusWidth,statusHeight});
            ImGui::PushStyleColor(ImGuiCol_Text,audio.available()?ImGui::ColorConvertU32ToFloat4(muted):ImVec4{1,.5f,.5f,1});
            ImVec2 textMin{statusMin.x,statusMin.y+(statusHeight-ImGui::GetTextLineHeight())*.5f},textMax{statusMin.x+statusWidth,statusMin.y+statusHeight};
            ImGui::RenderTextEllipsis(dl,textMin,textMax,textMax.x,textMax.x,footerStatus.c_str(),nullptr,nullptr);
            ImGui::PopStyleColor();
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s",footerStatus.c_str());
        }
        if(canvasInteractive && overCanvas) {
            ImGui::SetMouseCursor(pointer.spaceHeld || pointer.panning?ImGuiMouseCursor_Hand:showStamp?ImGuiMouseCursor_None:ImGuiMouseCursor_Arrow);
            if(showStamp && !pointer.spaceHeld && !pointer.panning) SDL_HideCursor();else SDL_ShowCursor();
        }
        lastHandCursor=-1;
        bool moveHover=false;
        if((selectTool || lassoTool) && pointer.selection.exists() && pointer.selection.layer==image.selected().layerIdentity) {
            double at=pointer.time.timeAt((hoverPoint.x-canvas.min.x)/canvas.w());
            double row=image.selected().rowForHz(view.frequencyAt((hoverPoint.y-canvas.min.y)/canvas.h()));
            moveHover=(pointer.modifiers&SDL_KMOD_CTRL) && pointer.selection.contains(at,row);
        }
        bool handCursor=pointer.spaceHeld || pointer.panning || pointer.zooming || moveHover || pointer.selection.drag==TimeSelection::Drag::Move;
        if(canvasInteractive && overCanvas && (handCursor || showSampler || selectTool || lassoTool)) {
            bool closed=pointer.down && (pointer.panning || pointer.zooming || pointer.selection.drag==TimeSelection::Drag::Move);
            SDL_Texture* cursorIcon=handCursor?layerIcons.hand(closed):layerIcons.tool(showSampler?3:lassoTool?4:0);
            ImVec2 offset=!handCursor && showSampler?ImVec2{18.75f,3.75f}:ImVec2{12,12};
            ImVec2 min{hoverPoint.x-offset.x,hoverPoint.y-offset.y};
            ImGui::SetMouseCursor(ImGuiMouseCursor_None);SDL_HideCursor();
            ImGui::GetForegroundDrawList()->AddImage((ImTextureID)(intptr_t)cursorIcon,min,{min.x+24,min.y+24});
            if(handCursor) lastHandCursor=closed?1:0;
        }
        if(paintToolActive && canvasInteractive && overCanvas && pointer.gesture.active()) {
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
        if(paintToolActive && canvasInteractive && overCanvas)
            drawCursorNote(stampTip,showStamp && (!image.selected().instrumentMode || brush.erase)?brush.radius:0,canvas,view);
        if(!overCanvas) {
            if(ImGui::GetMouseCursor()==ImGuiMouseCursor_None) ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
            // Restore immediately, without waiting for the next SDL backend frame.
            ImGui::GetIO().MouseDrawCursor=penUi.active() && pointerInWindow && !picker.busy();
            if(ImGui::GetIO().MouseDrawCursor) SDL_HideCursor();else SDL_ShowCursor();
        }
        if(!canvasInteractive) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
            // Native pen positions need not move the OS mouse cursor. Render an
            // arrow at ImGui's actual pen position while interacting with dialogs.
            ImGui::GetIO().MouseDrawCursor=penUi.active() && pointerInWindow && !picker.busy();
            if(ImGui::GetIO().MouseDrawCursor) SDL_HideCursor();else SDL_ShowCursor();
        }
        ImGui::EndDisabled();ImGui::End();ImGui::PopStyleVar(2);
        panelDocking.finishFrame(dockspace);
        if(pendingDrawingMode && !ImGui::IsPopupOpen("Convert drawing mode?")) ImGui::OpenPopup("Convert drawing mode?");
        ImGui::SetNextWindowPos(vp->GetCenter(),ImGuiCond_Always,{.5f,.5f});
        ImGui::SetNextWindowSize({480,0},ImGuiCond_Always);
        if(ImGui::BeginPopupModal("Convert drawing mode?",nullptr,ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove)) {
            if(!pendingDrawingMode) ImGui::CloseCurrentPopup();
            else {
                ImGui::Text("Convert %s to %s mode?",image.layer(conversionLayer).layerName.c_str(),*pendingDrawingMode==1?"Spectrum":*pendingDrawingMode==2?"Instrument":"Notes");
                ImGui::Spacing();ImGui::TextWrapped("This is a visually destructive conversion. Switching back will not restore the original appearance. Existing audio is preserved exactly; new strokes use the selected mode.");
                ImGui::TextWrapped("Undo can restore the original only while this change remains in history.");
                ImGui::Spacing();ImGui::Checkbox("Don't show this again",&conversionDontShowDraft);
                conversionSuppressControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("Remembered when you press OK. Cancel leaves the warning enabled.");
                if(ImGui::Button("OK",{90,0})) {
                    int target=*pendingDrawingMode;pendingDrawingMode.reset();
                    suppressConversionWarning=conversionDontShowDraft;applyDrawingMode(conversionLayer,target);ImGui::CloseCurrentPopup();
                }
                conversionOkControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};
                ImGui::SameLine();bool cancel=ImGui::Button("Cancel",{90,0});
                conversionCancelControl={ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};ImGui::SetItemDefaultFocus();
                if(cancel || ImGui::IsKeyPressed(ImGuiKey_Escape)) {pendingDrawingMode.reset();conversionDontShowDraft=false;ImGui::CloseCurrentPopup();}
            }
            ImGui::EndPopup();
        }
        if(conversionJob.valid() && !ImGui::IsPopupOpen("Converting drawing mode")) ImGui::OpenPopup("Converting drawing mode");
        ImGui::SetNextWindowPos(vp->GetCenter(),ImGuiCond_Always,{.5f,.5f});
        ImGui::SetNextWindowSize({420,0},ImGuiCond_Always);
        if(ImGui::BeginPopupModal("Converting drawing mode",nullptr,ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove)) {
            if(!conversionJob.valid()) ImGui::CloseCurrentPopup();
            else {
                if(!ImGui::GetCurrentWindow()->Hidden) conversionProgressVisible=true;
                bool cancelling=conversionControl->cancelRequested;
                ImGui::TextUnformatted(cancelling?"Cancelling conversion...":conversionControl->phase==ImportPhase::Rendering?"Preserving existing sound...":"Converting canvas and colors...");
                ImGui::ProgressBar(-float(ImGui::GetTime()),{-1,0},"Working...");
                ImGui::BeginDisabled(cancelling);
                if(ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) conversionControl->cancelRequested=true;
                ImGui::EndDisabled();
                ImGui::TextWrapped("Existing canvas and sound remain unchanged until conversion finishes.");
            }
            ImGui::EndPopup();
        }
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
        if(smoke && smokeLayerFrame>=0 && frames==smokeLayerFrame+25) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-layer-muted.bmp");SDL_DestroySurface(shot);}
        }
        if(smoke && smokeDockStage==115) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-layer-hidden.bmp");SDL_DestroySurface(shot);}
        }
        auto* conversionWindow=ImGui::FindWindowByName("Converting drawing mode");
        if(smoke && conversionJob.valid() && conversionWindow && conversionWindow->Active && !conversionWindow->Hidden && !smokeConversionProgress) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-mode-conversion-progress.bmp");SDL_DestroySurface(shot);smokeConversionProgress=true;}
        }
        if(smoke && importJob.valid() && smokeCancelStage==2 && !smokeImportCaptured) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-import.bmp");SDL_DestroySurface(shot);smokeImportCaptured=true;}
        }
        if(smoke && smokeModeFrame>=0 && frames-smokeModeFrame==8) {
            if(SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr)) {SDL_SaveBMP(shot,"smoke-conversion-warning.bmp");SDL_DestroySurface(shot);}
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
        if(smoke && frames>=120 && smokeDropVerified && smokeCancelVerified && smokeProjectVerified && smokeDefaultScaleVerified && smokeLayersVerified && smokeModesVerified && smokeConversionProgress && smokeDockVerified && !audio.rendering) {
            SDL_Surface* shot=SDL_RenderReadPixels(renderer,nullptr);
            bool captured=shot && SDL_SaveBMP(shot,"smoke.bmp");
            if(shot) SDL_DestroySurface(shot);
            if(!result) result=audio.available() && captured && audio.exportWav("smoke.wav")?0:2;
            running=false;
        }
        SDL_RenderPresent(renderer);++frames;
        if(performance && (frames==90 || frames==180)) {
            SDL_Log("Performance (%s): %.1f fps, %.3f ms/frame UI canvas, %.3f ms/worker canvas (%u frames)",frames==90?(panPerformance?"pan transitions":eraserPerformance?"erase":"hover"):"full visible redraw",90*1e9/double(SDL_GetTicksNS()-performanceStart),rasterNs/1e6/90,workerCanvasFrames?workerCanvasMilliseconds/workerCanvasFrames:0,workerCanvasFrames);
            performanceStart=SDL_GetTicksNS();rasterNs=0;workerCanvasMilliseconds=0;workerCanvasFrames=0;
            if(frames==180) running=false;
        }
        if(auto completed=preferencesWriter.poll()) {
            if(completed->success) savedPreferences=std::move(completed->preferences);
            else {status=completed->error;SDL_Log("%s",status.c_str());}
        }
        if(!preferencesPath.empty()) {
            auto next=capturePreferences();Uint64 now=SDL_GetTicks();
            if(next!=observedPreferences) {observedPreferences=next;preferencesChangedAt=now;}
            if(observedPreferences!=savedPreferences &&
               ((!running) || (now-preferencesChangedAt>=400 && (!lastSaveAttempt || now-lastSaveAttempt>=2000)))) {
                lastSaveAttempt=now;preferencesWriter.submit(observedPreferences);
            }
        }
        // VSync paces active frames; a second sleep can miss the next refresh.
        if(smoke) SDL_Delay(8);
        else if(SDL_GetWindowFlags(window)&SDL_WINDOW_MINIMIZED) SDL_Delay(16);
    }
    if(saveJob.valid()) saveJob.get();
    if(sampleDumpJob.valid()) {sampleDumpControl->cancelRequested=true;sampleDumpJob.get();}
    if(selectionJob.valid()) {selectionControl->cancelRequested=true;selectionJob.get();}
    if(conversionJob.valid()) {conversionControl->cancelRequested=true;conversionJob.get();}
    if(importJob.valid()) {importControl->cancelRequested=true;importJob.get();}
    if(!preferencesPath.empty()) {
        auto finalPreferences=capturePreferences();
        if(finalPreferences!=savedPreferences) {
            preferencesWriter.submit(finalPreferences);
        }
    }
    if(encoder) {SDL_WaitProcess(encoder,true,nullptr);SDL_DestroyProcess(encoder);}
    if(!encoderTemp.empty()) {std::error_code ec;std::filesystem::remove(encoderTemp,ec);}
    }
    SDL_DestroyTexture(basePanTexture);SDL_DestroyTexture(panTexture);SDL_DestroyTexture(baseTexture);SDL_DestroyTexture(texture);ImGui_ImplSDLRenderer3_Shutdown();ImGui_ImplSDL3_Shutdown();ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);SDL_DestroyWindow(window);SDL_Quit();return result;
}
}
int main(int argc,char** argv) {
    std::string option=argc>1?argv[1]:"";
    bool erase=option=="--erase-performance-test" || option=="--spectrum-erase-performance-test";
    bool spectrum=option=="--spectrum-performance-test" || option=="--spectrum-erase-performance-test";
    bool pan=option=="--pan-performance-test";
    return run(option=="--smoke-test",erase || spectrum || pan || option=="--performance-test",spectrum,erase,pan);
}
