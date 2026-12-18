#pragma once
#include "SpectralImport.h"
#include "SynthesisCache.h"
#include <thread>
#include <mutex>
#include <condition_variable>
namespace drawdaw {
// Analysis never runs on the UI or playback-render worker. Pending snapshots
// coalesce; intermediate results publish so continuous drawing cannot starve it.
class SpectrumView {
    std::mutex mutex;
    std::condition_variable changed;
    std::shared_ptr<const std::vector<float>> pending,last;
    std::optional<Spectrogram> pendingVisible;
    std::shared_ptr<const Spectrogram> result;
    ImportControl control;
    bool quit=false,active=false;
    bool lastWasVisible=false;
    unsigned lastVisibleRevision=0;
    unsigned revision=0;
    std::thread worker;
public:
    struct Snapshot {std::shared_ptr<const Spectrogram> image;unsigned revision;bool updating;};
    SpectrumView():worker([this] {
        MagnitudeCache cache;
        SynthesisCache visibleMix;
        for(;;) {
            std::unique_lock lock(mutex);changed.wait(lock,[&]{return quit || bool(pending) || pendingVisible.has_value();});
            if(quit) return;
            auto pcm=std::move(pending);auto document=std::move(pendingVisible);pendingVisible.reset();active=true;lock.unlock();
            std::shared_ptr<const Spectrogram> next;
            try {
                if(document) {
                    for(int i=0;i<document->layerCount();++i) document->layer(i).muted|=!document->layer(i).visible;
                    pcm=std::make_shared<const std::vector<float>>(visibleMix.render(*document));
                }
                next=cache.analyze(pcm,&control);
            }
            catch(const ImportCancelled&) {return;}
            catch(const std::exception&) {} // Keep the last view if analysis cannot allocate.
            lock.lock();if(next) {result=std::move(next);++revision;}active=false;
        }
    }) {}
    ~SpectrumView() {{std::lock_guard lock(mutex);quit=true;control.cancelRequested=true;}changed.notify_one();worker.join();}
    void request(std::shared_ptr<const std::vector<float>> pcm) {
        std::lock_guard lock(mutex);if(!lastWasVisible && pcm==last) return;lastWasVisible=false;last=pcm;pending=std::move(pcm);pendingVisible.reset();changed.notify_one();
    }
    // Hidden layers are removed only from this display mix. The playback/export
    // PCM stays untouched. Coalesce on rendered PCM and nonpaint revisions.
    void requestVisible(const Spectrogram& image,std::shared_ptr<const std::vector<float>> rendered,unsigned documentRevision) {
        std::lock_guard lock(mutex);
        if(lastWasVisible && rendered==last && documentRevision==lastVisibleRevision) return;
        lastWasVisible=true;last=std::move(rendered);lastVisibleRevision=documentRevision;
        pendingVisible=image;pending.reset();changed.notify_one();
    }
    Snapshot snapshot() {std::lock_guard lock(mutex);return {result,revision,active || bool(pending) || pendingVisible.has_value()};}
};
}
