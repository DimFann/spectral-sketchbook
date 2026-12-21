#pragma once
#include "Spectrogram.h"
#include "Instrument.h"
#include <SDL3/SDL.h>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <filesystem>

namespace drawdaw {
struct StereoSynthesisCache;
class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();
    void requestRender(const Spectrogram& image,bool paintUpdate=false);
    void installImport(std::vector<float> audio,std::vector<float> right={},std::shared_ptr<StereoSynthesisCache> caches={});
    void seek(float seconds);
    void toggle();
    void audition(InstrumentSettings settings,WaveMix wave,double hz);
    bool exportWav(const std::filesystem::path& path) const;
    std::shared_ptr<const std::vector<float>> samples() const {
        auto snapshot=pcm.load();return {snapshot,&snapshot->samples};
    }
    std::shared_ptr<const std::vector<float>> stereoSamples() const {auto snapshot=pcm.load();return {snapshot,&snapshot->stereo};}
    float duration() const {return float(pcm.load()->size())/Spectrogram::sampleRate;}
    float contentDuration() const {return float(pcm.load()->contentEnd)/Spectrogram::sampleRate;}
    unsigned documentRevision() const {return documentCount.load();}
    unsigned requestedCount() const {return requestCount.load();}
    unsigned renderedCount() const {return renderCount.load();}
    float position() const { return float(cursor.load())/Spectrogram::sampleRate; }
    bool available() const { return stream != nullptr; }
    std::string error;
    std::atomic<bool> playing{false}, loop{false}, rendering{false};
    std::atomic<float> gain{1.0f};
private:
    struct RenderedAudio {
        std::vector<float> samples,stereo;
        int contentEnd=0;
        explicit RenderedAudio(std::vector<float> data,std::vector<float> right={});
        size_t size() const {return samples.size();}
        bool empty() const {return samples.empty();}
        float operator[](size_t index) const {return samples[index];}
    };
    static void SDLCALL feed(void*, SDL_AudioStream*, int, int);
    SDL_AudioStream* stream = nullptr;
    std::atomic<int> cursor{0};
    std::atomic<std::shared_ptr<const RenderedAudio>> pcm;
    std::atomic<unsigned> renderCount{0},requestCount{0},documentCount{0};
    // Accessed exclusively by the SDL audio callback.
    std::shared_ptr<const RenderedAudio> currentPcm,previousPcm;
    int fadeRemaining=0;
    float smoothedGain=1.0f;
    std::mutex mutex;
    std::condition_variable changed;
    std::shared_ptr<const Spectrogram> pending;
    std::shared_ptr<StereoSynthesisCache> pendingCaches;
    struct Preview {InstrumentSettings settings;WaveMix wave;double hz;};
    std::optional<Preview> pendingPreview;
    std::vector<float> previewSamples;
    size_t previewCursor=0;
    bool quit=false;
    unsigned renderEpoch=0;
    std::thread worker;
};
}
