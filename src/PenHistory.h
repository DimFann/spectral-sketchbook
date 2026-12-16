#pragma once
#include <SDL3/SDL.h>
#include <deque>
#include <vector>

#ifdef _WIN32
struct tagMSG;
#endif
namespace drawdaw {
class PenHistory {
public:
    struct Sample {float x,y,pressure;bool hasPressure;};
    struct Packet {Uint32 pointer;bool down;std::vector<Sample> samples;};
    explicit PenHistory(SDL_Window* window);
    ~PenHistory();
    PenHistory(const PenHistory&)=delete;
    PenHistory& operator=(const PenHistory&)=delete;
    bool take(const SDL_Event& event,Packet& packet);
private:
    Uint32 eventType=0;
    std::deque<Packet> packets;
#ifdef _WIN32
    void* hwnd=nullptr;
    static bool SDLCALL hook(void* userdata,::tagMSG* message);
    void enqueue(Packet packet);
#endif
};
}
