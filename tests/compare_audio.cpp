#include "AudioFiles.h"
#include <SDL3/SDL.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstdint>
#include <cstring>

using namespace drawdaw;
void writeWave(const std::filesystem::path& path,const std::vector<float>& audio) {
    std::ofstream out(path,std::ios::binary);
    auto u16=[&](uint16_t v){char b[]{char(v),char(v>>8)};out.write(b,2);};
    auto u32=[&](uint32_t v){char b[]{char(v),char(v>>8),char(v>>16),char(v>>24)};out.write(b,4);};
    out.write("RIFF",4);u32(uint32_t(audio.size()*4+36));out.write("WAVEfmt ",8);u32(16);
    u16(3);u16(1);u32(Spectrogram::sampleRate);u32((4*Spectrogram::sampleRate));u16(4);u16(32);out.write("data",4);u32(uint32_t(audio.size()*4));
    out.write(reinterpret_cast<const char*>(audio.data()),std::streamsize(audio.size()*4));
    if(!out) throw std::runtime_error("Could not write comparison WAV");
}
int main(int argc,char** argv) {
    if(argc!=4) {std::cerr<<"Usage: compare_audio input.wav output_directory before|after\n";return 1;}
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");if(!SDL_Init(SDL_INIT_AUDIO)) return 1;
    std::filesystem::path folder(argv[2]);std::filesystem::create_directories(folder);
    SDL_AudioSpec source{},destination{SDL_AUDIO_F32,1,Spectrogram::sampleRate};Uint8* bytes=nullptr;Uint32 length=0;
    if(!SDL_LoadWAV(argv[1],&source,&bytes,&length)) {std::cerr<<SDL_GetError();return 1;}
    Uint8* converted=nullptr;int count=0;
    if(!SDL_ConvertAudioSamples(&source,bytes,int(length),&destination,&converted,&count)) return 1;
    std::vector<float> reference(count/4);std::memcpy(reference.data(),converted,count);SDL_free(bytes);SDL_free(converted);
    writeWave(folder/"reference_mono.wav",reference);
    auto imported=importAudio(argv[1]);if(!imported.image) {std::cerr<<imported.error;return 1;}
    if(std::string(argv[3])=="before") {
        imported.image->sourcePcm.reset();imported.image->reference.reset();
        writeWave(folder/"before.wav",synthesize(*imported.image));
    } else {
        writeWave(folder/(std::string(argv[3])+".wav"),imported.audio);
        if(std::string(argv[3])=="after") {
            auto edited=*imported.image;
            for(int row=int(Spectrogram::rowForMidi(69))-8;row<=int(Spectrogram::rowForMidi(69))+8;++row) for(int x=0;x<edited.width;++x) {
                float t=float(x)/Spectrogram::columnsPerSecond;
                if(t>=3 && t<=3.5f) edited.energy[size_t(row)*edited.width+x]=0;
            }
            writeWave(folder/"after_erased_example.wav",synthesize(edited));
        }
    }
    size_t saturated=0;for(float v:imported.image->energy) if(v>=1) ++saturated;
    std::cout<<reference.size()<<" source samples, "<<imported.audio.size()<<" output samples; "
             <<100.0*saturated/imported.image->energy.size()<<"% of magnitude cells saturated.\n";
    SDL_Quit();
}
