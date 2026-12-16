#pragma once
#include <SDL3/SDL.h>

namespace drawdaw {
// Feed native pen events to ImGui once, with position before button transitions.
// The generated SDL backend skips global mouse polling while pen owns the cursor.
class PenUiBridge {
public:
    void process(const SDL_Event& event);
    bool active() const {return pen!=0;}
private:
    SDL_PenID pen=0;
    SDL_WindowID window=0;
    float x=0,y=0;
    bool down=false;
    void motion();
    void button(bool pressed);
    void release();
};
}
