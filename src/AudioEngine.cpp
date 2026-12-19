#include "AudioEngine.h"
#include "SynthesisCache.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <cstdint>
#include <cmath>
#include "AudioContent.h"

namespace drawdaw {
AudioEngine::RenderedAudio::RenderedAudio(std::vector<float> data)
    :samples(std::move(data)),contentEnd(findContentEnd(samples)) {}
AudioEngine::AudioEngine() {
    pcm.store(std::make_shared<const RenderedAudio>(std::vector<float>(Spectrogram::sampleCount,0.0f)));
    SDL_AudioSpec spec{SDL_AUDIO_F32,1,Spectrogram::sampleRate};
    stream=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,feed,this);
    if(!stream) error=SDL_GetError();
    else if(!SDL_ResumeAudioStreamDevice(stream)) { error=SDL_GetError(); SDL_DestroyAudioStream(stream); stream=nullptr; }
    worker=std::thread([this] {
        SynthesisCache cache;
        for(;;) {
            std::unique_lock lock(mutex);
            changed.wait(lock,[this]{return quit || bool(pending);});
            if(quit) return;
            auto image=std::move(pending);
            unsigned epoch=renderEpoch;
            lock.unlock();
            auto result=std::make_shared<const RenderedAudio>(cache.render(*image));
            lock.lock();
            // Publish intermediate results too: sustained drawing must not starve
            // playback just because another newer snapshot is waiting.
            if(epoch==renderEpoch) {
                pcm.store(std::move(result));++renderCount;
                rendering=bool(pending);
            }
        }
    });
}
AudioEngine::~AudioEngine() {
    { std::lock_guard lock(mutex); quit=true; }
    changed.notify_one(); worker.join();
    if(stream) SDL_DestroyAudioStream(stream);
}
void AudioEngine::requestRender(const Spectrogram& image,bool paintUpdate) {
    auto snapshot=deferredShared<const Spectrogram>(image);
    { std::lock_guard lock(mutex);pending.swap(snapshot);++requestCount;if(!paintUpdate) ++documentCount;rendering=true; }
    changed.notify_one();
}
void AudioEngine::installImport(std::vector<float> audio) {
    auto ready=std::make_shared<const RenderedAudio>(std::move(audio));
    std::lock_guard lock(mutex);
    ++renderEpoch;++requestCount;++documentCount;pending.reset();
    if(stream) SDL_LockAudioStream(stream);
    playing=false;cursor=0;pcm.store(std::move(ready));++renderCount;rendering=false;
    if(stream) {SDL_ClearAudioStream(stream);SDL_UnlockAudioStream(stream);}
}
void AudioEngine::seek(float seconds) {
    if(stream) SDL_LockAudioStream(stream);
    cursor=std::clamp(int(seconds*Spectrogram::sampleRate),0,pcm.load()->contentEnd);
    if(stream) { SDL_ClearAudioStream(stream); SDL_UnlockAudioStream(stream); }
}
void AudioEngine::toggle() {
    if(!stream) return;
    SDL_LockAudioStream(stream);
    int end=pcm.load()->contentEnd;
    if(cursor>=end) cursor=0;
    playing=end>0 && !playing.load();
    SDL_ClearAudioStream(stream);
    SDL_UnlockAudioStream(stream);
}
void SDLCALL AudioEngine::feed(void* data, SDL_AudioStream* stream, int additional, int) {
    auto& self=*static_cast<AudioEngine*>(data);
    auto audio=self.pcm.load();
    constexpr int fadeSamples=Spectrogram::sampleRate/200;
    if(audio!=self.currentPcm) {
        self.previousPcm=std::move(self.currentPcm);self.currentPcm=audio;
        self.fadeRemaining=self.previousPcm?fadeSamples:0;
    }
    const float targetGain=self.gain.load();
    std::array<float,1024> buffer{};
    int remaining=(additional+int(sizeof(float))-1)/int(sizeof(float));
    int pos=self.cursor.load();
    int end=audio->contentEnd;
    bool stopPlayback=false;
    if(pos>=end) pos=self.playing && self.loop && end>0?0:end;
    while(remaining>0) {
        int n=std::min(remaining,int(buffer.size()));
        for(int i=0;i<n;++i) {
            buffer[i]=0;
            if(!self.playing) continue;
            if(pos>=end) {
                if(self.loop && end>0) pos=0;
                else {stopPlayback=true; continue;}
            }
            float sample=(*audio)[pos];
            if(self.fadeRemaining>0) {
                float mix=1-float(self.fadeRemaining)/fadeSamples;
                float previous=pos<int(self.previousPcm->size())?(*self.previousPcm)[pos]:0.0f;
                sample=std::lerp(previous,sample,mix);
                if(--self.fadeRemaining==0) self.previousPcm.reset();
            }
            self.smoothedGain+=(targetGain-self.smoothedGain)*.0045f;
            buffer[i]=sample*self.smoothedGain;++pos;
        }
        SDL_PutAudioStreamData(stream,buffer.data(),n*int(sizeof(float)));
        remaining-=n;
    }
    self.cursor=pos;
    if(stopPlayback) self.playing=false;
}
bool AudioEngine::exportWav(const std::filesystem::path& path) const {
    auto audio=pcm.load();
    std::ofstream out(path,std::ios::binary);
    auto u16=[&](uint16_t v) { char b[2]={char(v),char(v>>8)}; out.write(b,2); };
    auto u32=[&](uint32_t v) { char b[4]={char(v),char(v>>8),char(v>>16),char(v>>24)}; out.write(b,4); };
    out.write("RIFF",4); u32(36+uint32_t(audio->size()*2)); out.write("WAVEfmt ",8);
    u32(16); u16(1); u16(1); u32(Spectrogram::sampleRate); u32(Spectrogram::sampleRate*2);
    u16(2); u16(16); out.write("data",4); u32(uint32_t(audio->size()*2));
    float volume=gain.load();
    for(float v:audio->samples) u16(uint16_t(int16_t(std::clamp(v*volume,-1.0f,1.0f)*32767)));
    out.flush(); return out.good();
}
}
