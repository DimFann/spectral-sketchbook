#include "AudioEngine.h"
#include "SynthesisCache.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <cstdint>
#include <cmath>
#include "AudioContent.h"

namespace drawdaw {
AudioEngine::RenderedAudio::RenderedAudio(std::vector<float> data,std::vector<float> right)
    :samples(std::move(data)),contentEnd(findContentEnd(samples)) {
    if(!right.empty()) contentEnd=std::max(contentEnd,findContentEnd(right));
    stereo.resize(samples.size()*2);
    for(size_t i=0;i<samples.size();++i) {
        float l=samples[i],r=right.empty()?l:right[i];stereo[2*i]=l;stereo[2*i+1]=r;samples[i]=(l+r)*.5f;
    }
}
AudioEngine::AudioEngine() {
    pcm.store(std::make_shared<const RenderedAudio>(std::vector<float>(Spectrogram::sampleCount,0.0f)));
    SDL_AudioSpec spec{SDL_AUDIO_F32,2,Spectrogram::sampleRate};
    stream=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,feed,this);
    if(!stream) error=SDL_GetError();
    else if(!SDL_ResumeAudioStreamDevice(stream)) { error=SDL_GetError(); SDL_DestroyAudioStream(stream); stream=nullptr; }
    worker=std::thread([this] {
        SynthesisCache left(-1),right(1);
        for(;;) {
            std::unique_lock lock(mutex);
            changed.wait(lock,[this]{return quit || pendingPreview || bool(pending);});
            if(quit) return;
            if(pendingPreview) {
                auto request=*pendingPreview;
                pendingPreview.reset();
                lock.unlock();
                InstrumentPoint note[]={{0,request.hz,.85f},{.65,request.hz,.85f}};
                resolveMicrophone(request.settings,request.wave,request.hz);
                auto voice=renderInstrumentVoice(note,request.settings,request.wave);
                std::vector<float> stereo;
                stereo.reserve(2*voice.samples.size());
                for(size_t i=0;i<voice.samples.size();++i) {
                    float side=voice.side.empty()?0:voice.side[i];
                    stereo.push_back((voice.samples[i]+side)*request.wave.channelGain(-1));
                    stereo.push_back((voice.samples[i]-side)*request.wave.channelGain(1));
                }
                SDL_LockAudioStream(stream);
                previewSamples.swap(stereo);
                previewCursor=0;
                SDL_UnlockAudioStream(stream);
                continue;
            }
            auto image=std::move(pending);
            auto caches=std::move(pendingCaches);
            unsigned epoch=renderEpoch;
            lock.unlock();
            if(caches) {left=std::move(caches->left);right=std::move(caches->right);}
            auto l=left.render(*image),r=image->hasStereo()?right.render(*image):l;
            auto result=std::make_shared<const RenderedAudio>(std::move(l),std::move(r));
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
void AudioEngine::installImport(std::vector<float> audio,std::vector<float> right,std::shared_ptr<StereoSynthesisCache> caches) {
    auto ready=std::make_shared<const RenderedAudio>(std::move(audio),std::move(right));
    std::lock_guard lock(mutex);
    ++renderEpoch;++requestCount;++documentCount;pending.reset();
    pendingCaches.swap(caches);
    if(stream) SDL_LockAudioStream(stream);
    playing=false;cursor=0;pcm.store(std::move(ready));++renderCount;rendering=false;
    if(stream) {SDL_ClearAudioStream(stream);SDL_UnlockAudioStream(stream);}
}
void AudioEngine::seek(float seconds) {
    if(stream) SDL_LockAudioStream(stream);
    cursor=std::clamp(int(seconds*Spectrogram::sampleRate),0,pcm.load()->contentEnd);
    if(stream) { SDL_ClearAudioStream(stream); SDL_UnlockAudioStream(stream); }
}
void AudioEngine::audition(InstrumentSettings settings,WaveMix wave,double hz) {
    if(!stream) return;
    {std::lock_guard lock(mutex);pendingPreview=Preview{settings,wave,hz};}
    changed.notify_one();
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
    constexpr int frameBytes=2*sizeof(float);
    int remaining=(additional+frameBytes-1)/frameBytes;
    int pos=self.cursor.load();
    int end=audio->contentEnd;
    bool stopPlayback=false;
    if(pos>=end) pos=self.playing && self.loop && end>0?0:end;
    while(remaining>0) {
        int n=std::min(remaining,int(buffer.size()/2));
        for(int i=0;i<n;++i) {
            buffer[2*i]=buffer[2*i+1]=0;
            if(!self.playing) continue;
            if(pos>=end) {
                if(self.loop && end>0) pos=0;
                else {stopPlayback=true;continue;}
            }
            float mix=self.fadeRemaining>0?1-float(self.fadeRemaining)/fadeSamples:1;
            self.smoothedGain+=(targetGain-self.smoothedGain)*.0045f;
            for(int channel=0;channel<2;++channel) {
                float sample=audio->stereo[size_t(pos)*2+channel];
                if(self.fadeRemaining>0) {
                    float previous=pos<int(self.previousPcm->size())?self.previousPcm->stereo[size_t(pos)*2+channel]:0;
                    sample=std::lerp(previous,sample,mix);
                }
                buffer[2*i+channel]=sample*self.smoothedGain;
            }
            if(self.fadeRemaining>0 && --self.fadeRemaining==0) self.previousPcm.reset();
            ++pos;
        }
        for(int i=0;i<2*n && self.previewCursor<self.previewSamples.size();++i)
            buffer[i]+=targetGain*self.previewSamples[self.previewCursor++];
        SDL_PutAudioStreamData(stream,buffer.data(),n*frameBytes);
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
    out.write("RIFF",4); u32(36+uint32_t(audio->size()*4)); out.write("WAVEfmt ",8);
    u32(16); u16(1); u16(2); u32(Spectrogram::sampleRate); u32(Spectrogram::sampleRate*4);
    u16(4); u16(16); out.write("data",4); u32(uint32_t(audio->size()*4));
    float volume=gain.load();
    for(float v:audio->stereo) u16(uint16_t(int16_t(std::clamp(v*volume,-1.0f,1.0f)*32767)));
    out.flush(); return out.good();
}
}
