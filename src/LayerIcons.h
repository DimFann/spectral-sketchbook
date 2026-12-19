#pragma once
#include "LayerIconData.h"
#include <SDL3/SDL.h>
#include <memory>

namespace drawdaw {
// Embedded original icon alpha avoids a runtime PNG dependency or loose files.
class LayerIcons {
    using Texture=std::unique_ptr<SDL_Texture,decltype(&SDL_DestroyTexture)>;
    Texture eyeOpen{nullptr,SDL_DestroyTexture},eyeClosed{nullptr,SDL_DestroyTexture};
    Texture speakerOn{nullptr,SDL_DestroyTexture},speakerOff{nullptr,SDL_DestroyTexture};
    Texture brushIcon{nullptr,SDL_DestroyTexture},eraseIcon{nullptr,SDL_DestroyTexture},selectIcon{nullptr,SDL_DestroyTexture},sampleIcon{nullptr,SDL_DestroyTexture};
    Texture lassoIcon{nullptr,SDL_DestroyTexture};
    Texture handOpen{nullptr,SDL_DestroyTexture},handClosed{nullptr,SDL_DestroyTexture};
    static Texture create(SDL_Renderer* renderer,const std::array<unsigned char,1024>& alpha) {
        auto* surface=SDL_CreateSurface(layer_icons::size,layer_icons::size,SDL_PIXELFORMAT_RGBA32);
        if(!surface) return {nullptr,SDL_DestroyTexture};
        for(int y=0;y<layer_icons::size;++y) for(int x=0;x<layer_icons::size;++x) {
            auto* pixel=static_cast<unsigned char*>(surface->pixels)+y*surface->pitch+x*4;
            pixel[0]=pixel[1]=pixel[2]=255;pixel[3]=alpha[size_t(y)*layer_icons::size+x];
        }
        Texture texture{SDL_CreateTextureFromSurface(renderer,surface),SDL_DestroyTexture};
        SDL_DestroySurface(surface);
        if(texture) SDL_SetTextureScaleMode(texture.get(),SDL_SCALEMODE_LINEAR);
        return texture;
    }
public:
    explicit LayerIcons(SDL_Renderer* renderer):eyeOpen(create(renderer,layer_icons::eye_openAlpha)),eyeClosed(create(renderer,layer_icons::eye_closedAlpha)),
        speakerOn(create(renderer,layer_icons::speaker_onAlpha)),speakerOff(create(renderer,layer_icons::speaker_offAlpha)),
        brushIcon(create(renderer,layer_icons::brushAlpha)),eraseIcon(create(renderer,layer_icons::eraseAlpha)),selectIcon(create(renderer,layer_icons::selectAlpha)),sampleIcon(create(renderer,layer_icons::eyedropperAlpha)),lassoIcon(create(renderer,layer_icons::lassoAlpha)),handOpen(create(renderer,layer_icons::hand_openAlpha)),handClosed(create(renderer,layer_icons::hand_closedAlpha)) {}
    bool valid() const {return bool(eyeOpen) && bool(eyeClosed) && bool(speakerOn) && bool(speakerOff) && bool(brushIcon) && bool(eraseIcon) && bool(selectIcon) && bool(sampleIcon) && bool(lassoIcon) && bool(handOpen) && bool(handClosed);}
    SDL_Texture* tool(int index) const {return index==0?selectIcon.get():index==1?brushIcon.get():index==2?eraseIcon.get():index==3?sampleIcon.get():lassoIcon.get();}
    SDL_Texture* hand(bool closed) const {return closed?handClosed.get():handOpen.get();}
    SDL_Texture* eye(bool open) const {return open?eyeOpen.get():eyeClosed.get();}
    SDL_Texture* speaker(bool on) const {return on?speakerOn.get():speakerOff.get();}
};
}
