#pragma once
#include "BrushShape.h"
#include <SDL3/SDL.h>
#include <array>
#include <cstdint>
#include <memory>

namespace drawdaw {
// One small GPU mask shared by the live tip and panel swatch. Only hardness
// changes rebuild it; pointer motion, pan, pressure and zoom do not.
class BrushPanMask {
    static constexpr int size=128;
    std::unique_ptr<SDL_Texture,decltype(&SDL_DestroyTexture)> texture{nullptr,SDL_DestroyTexture};
    float profile=-1;
public:
    explicit BrushPanMask(SDL_Renderer* renderer) {
        texture.reset(SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,size,size));
        if(texture) {SDL_SetTextureBlendMode(texture.get(),SDL_BLENDMODE_BLEND);SDL_SetTextureScaleMode(texture.get(),SDL_SCALEMODE_LINEAR);}
    }
    SDL_Texture* get(float softness) {
        if(!texture) return nullptr;
        softness=std::clamp(softness,0.0f,2.0f);
        if(profile!=softness) {
            std::array<uint32_t,size*size> pixels{};
            for(int y=0;y<size;++y) for(int x=0;x<size;++x) {
                float dx=(x+.5f)*2/size-1,dy=(y+.5f)*2/size-1;
                auto alpha=uint32_t(std::round(brushFalloff(std::hypot(dx,dy),softness)*255));
                pixels[size_t(y)*size+x]=0x00ffffffu|(alpha<<24);
            }
            if(!SDL_UpdateTexture(texture.get(),nullptr,pixels.data(),size*4)) return nullptr;
            profile=softness;
        }
        return texture.get();
    }
};
}
