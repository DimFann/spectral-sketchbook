#include "PenHistory.h"
#include <utility>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <SDL3/SDL_system.h>
#include <algorithm>
#endif

namespace drawdaw {
PenHistory::PenHistory(SDL_Window* window) {
#ifdef _WIN32
    hwnd=SDL_GetPointerProperty(SDL_GetWindowProperties(window),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr);
    if(!hwnd) {SDL_Log("Could not access the window for pen history: %s",SDL_GetError());return;}
    eventType=SDL_RegisterEvents(1);
    if(!eventType) {SDL_Log("Could not register pen history events: %s",SDL_GetError());return;}
    SDL_SetWindowsMessageHook(hook,this);
#else
    (void)window;
#endif
}
PenHistory::~PenHistory() {
#ifdef _WIN32
    if(eventType) SDL_SetWindowsMessageHook(nullptr,nullptr);
#endif
}
bool PenHistory::take(const SDL_Event& event,Packet& packet) {
    if(!eventType || event.type!=eventType || event.user.data1!=this) return false;
    if(packets.empty()) {SDL_Log("Pen history event has no corresponding packet");return false;}
    packet=std::move(packets.front());packets.pop_front();return true;
}
#ifdef _WIN32
void PenHistory::enqueue(Packet packet) {
    packets.push_back(std::move(packet));
    SDL_Event event{};event.type=eventType;event.user.data1=this;
    if(!SDL_PushEvent(&event)) {SDL_Log("Could not queue pen history: %s",SDL_GetError());packets.pop_back();}
}
bool SDLCALL PenHistory::hook(void* userdata,MSG* message) {
    auto& self=*static_cast<PenHistory*>(userdata);
    if(message->hwnd!=self.hwnd || (message->message!=WM_POINTERDOWN && message->message!=WM_POINTERUPDATE)) return true;
    UINT32 id=GET_POINTERID_WPARAM(message->wParam);
    POINTER_INPUT_TYPE type;
    if(!GetPointerType(id,&type) || type!=PT_PEN) return true;
    if(message->message==WM_POINTERDOWN) {
        self.enqueue({id,true,{}});
        return true;
    }
    if(!IS_POINTER_INCONTACT_WPARAM(message->wParam) || !IS_POINTER_FIRSTBUTTON_WPARAM(message->wParam)) return true;
    UINT32 count=0;
    if(!GetPointerPenInfoHistory(id,&count,nullptr)) {
        SDL_Log("Could not read pen history size: Windows error %lu",GetLastError());return true;
    }
    if(count<=1) return true;
    std::vector<POINTER_PEN_INFO> history(count);
    UINT32 available=count;
    if(!GetPointerPenInfoHistory(id,&available,history.data())) {
        SDL_Log("Could not read pen history: Windows error %lu",GetLastError());return true;
    }
    count=std::min(count,available);
    Packet packet{id,false,{}};
    packet.samples.reserve(count);
    // Include the newest point even if SDL suppresses an unchanged position.
    for(UINT32 i=count;i>0;--i) {
        const auto& info=history[i-1];
        if(!(info.pointerInfo.pointerFlags&POINTER_FLAG_INCONTACT) ||
           !(info.pointerInfo.pointerFlags&POINTER_FLAG_FIRSTBUTTON)) continue;
        POINT position=info.pointerInfo.ptPixelLocation;
        if(!ScreenToClient(static_cast<HWND>(self.hwnd),&position)) {
            SDL_Log("Could not convert pen history position: Windows error %lu",GetLastError());continue;
        }
        packet.samples.push_back({float(position.x),float(position.y),float(info.pressure)/1024.0f,
                                  (info.penMask&PEN_MASK_PRESSURE)!=0});
    }
    if(!packet.samples.empty()) self.enqueue(std::move(packet));
    return true;
}
#endif
}
