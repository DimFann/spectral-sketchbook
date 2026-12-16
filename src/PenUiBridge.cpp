#include "PenUiBridge.h"
#include "imgui_impl_sdl3.h"

namespace drawdaw {
void PenUiBridge::motion() {
    // Cancel any stale mouse-leave queued by the separate OS mouse cursor.
    SDL_Event enter{};enter.type=SDL_EVENT_WINDOW_MOUSE_ENTER;enter.window.windowID=window;
    ImGui_ImplSDL3_ProcessEvent(&enter);
    SDL_Event e{};e.type=SDL_EVENT_MOUSE_MOTION;e.motion.windowID=window;
    e.motion.which=SDL_PEN_MOUSEID;e.motion.x=x;e.motion.y=y;
    ImGui_ImplSDL3_ProcessEvent(&e);
}
void PenUiBridge::button(bool pressed) {
    if(down==pressed) return;
    motion();
    SDL_Event e{};e.type=pressed?SDL_EVENT_MOUSE_BUTTON_DOWN:SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.windowID=window;e.button.which=SDL_PEN_MOUSEID;e.button.button=SDL_BUTTON_LEFT;
    e.button.x=x;e.button.y=y;
    ImGui_ImplSDL3_ProcessEvent(&e);down=pressed;
}
void PenUiBridge::release() {
    button(false);pen=0;
    // Retain the last pen position until a real mouse takes over. Polling a stale
    // OS mouse position here can move a rapid pen tap off its button on release.
}
void PenUiBridge::process(const SDL_Event& e) {
    switch(e.type) {
    case SDL_EVENT_PEN_PROXIMITY_IN:
        if(pen && pen!=e.pproximity.which) return;
        pen=e.pproximity.which;window=e.pproximity.windowID;break;
    case SDL_EVENT_PEN_PROXIMITY_OUT:
        if(pen==e.pproximity.which) release();return;
    case SDL_EVENT_PEN_MOTION:
        if(pen && pen!=e.pmotion.which) return;
        pen=e.pmotion.which;window=e.pmotion.windowID;x=e.pmotion.x;y=e.pmotion.y;motion();break;
    case SDL_EVENT_PEN_AXIS:
        if(pen && pen!=e.paxis.which) return;
        pen=e.paxis.which;window=e.paxis.windowID;x=e.paxis.x;y=e.paxis.y;motion();break;
    case SDL_EVENT_PEN_DOWN:
    case SDL_EVENT_PEN_UP:
        if(pen && pen!=e.ptouch.which) return;
        pen=e.ptouch.which;window=e.ptouch.windowID;x=e.ptouch.x;y=e.ptouch.y;
        motion();button(e.type==SDL_EVENT_PEN_DOWN);break;
    case SDL_EVENT_MOUSE_MOTION:
        if(pen || e.motion.which==SDL_PEN_MOUSEID || e.motion.which==SDL_TOUCH_MOUSEID) return;
        SDL_SetBooleanProperty(SDL_GetGlobalProperties(),"drawdaw.pen_active",false);
        ImGui_ImplSDL3_ProcessEvent(&e);return;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if(pen || e.button.which==SDL_PEN_MOUSEID || e.button.which==SDL_TOUCH_MOUSEID) return;
        SDL_SetBooleanProperty(SDL_GetGlobalProperties(),"drawdaw.pen_active",false);
        // Mouse buttons also carry a position; deliver it before the button.
        {SDL_Event m{};m.type=SDL_EVENT_MOUSE_MOTION;m.motion.windowID=e.button.windowID;
        m.motion.which=e.button.which;m.motion.x=e.button.x;m.motion.y=e.button.y;
        ImGui_ImplSDL3_ProcessEvent(&m);}
        ImGui_ImplSDL3_ProcessEvent(&e);return;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        release();SDL_SetBooleanProperty(SDL_GetGlobalProperties(),"drawdaw.pen_active",false);
        ImGui_ImplSDL3_ProcessEvent(&e);return;
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        if(pen) return;
        ImGui_ImplSDL3_ProcessEvent(&e);return;
    default:
        ImGui_ImplSDL3_ProcessEvent(&e);return;
    }
    SDL_SetBooleanProperty(SDL_GetGlobalProperties(),"drawdaw.pen_active",pen!=0);
}
}
