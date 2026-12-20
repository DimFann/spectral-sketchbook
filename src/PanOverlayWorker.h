#pragma once
#include "CanvasWorker.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <optional>

namespace drawdaw {
// Visibility queries and icon projection run off the UI thread. Between 20 Hz
// publications, presentation extrapolates the same six-pixel/second motion.
class PanOverlayWorker {
public:
    struct Quad {std::array<PanOverlay::Point,4> points;PanOverlay::Point velocity;unsigned char alpha;};
    struct Mesh {
        std::vector<Quad> quads;
        double seconds=0,milliseconds=0;
        unsigned serial=0,sourceSerial=0;
        PanOverlay::Mapping mapping{};
    };
private:
    struct Job {std::shared_ptr<const CanvasWorker::Frame> frame;PanOverlay::Mapping mapping;double seconds;bool preview,reportActivity;};
    std::mutex mutex;std::condition_variable wake;std::shared_ptr<Job> pending;
    std::atomic<std::shared_ptr<const Mesh>> ready;
    WorkActivity activity;
    RoutineActivity animationActivity;
    bool stopping=false;std::thread worker;
    double lastSubmit=-1e20;
    std::weak_ptr<const CanvasWorker::Frame> lastFrame;
    std::optional<PanOverlay::Mapping> lastMapping;
    bool lastPreview=false;
public:
    PanOverlayWorker():worker([this] {
        unsigned serial=0;
        for(;;) {
            std::unique_lock lock(mutex);wake.wait(lock,[&]{return stopping || bool(pending);});if(stopping) return;
            auto job=std::move(pending);lock.unlock();auto began=std::chrono::steady_clock::now();
            RoutineActivity::Completion animationCompleted(animationActivity);
            std::optional<WorkActivity::Completion> completed;
            if(job->reportActivity) completed.emplace(activity);
            auto mesh=deferredShared<Mesh>();mesh->seconds=job->seconds;mesh->serial=++serial;mesh->sourceSerial=job->frame->serial;mesh->mapping=job->mapping;
            const auto& field=job->preview || job->frame->basePanField.mask.empty()?job->frame->panField:job->frame->basePanField;
            PanOverlay::visit(field,job->mapping,job->seconds,[&](const auto& glyph,const auto&,int) {
                for(const auto& patch:PanOverlay::patches()) mesh->quads.push_back({PanOverlay::quad(glyph,patch),
                    {glyph.direction.x*PanOverlay::speed,glyph.direction.y*PanOverlay::speed},patch.alpha});
            });
            mesh->milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count();ready.store(std::move(mesh));
        }
    }) {}
    ~PanOverlayWorker() {{std::lock_guard lock(mutex);stopping=true;}wake.notify_one();worker.join();}
    bool request(std::shared_ptr<const CanvasWorker::Frame> frame,PanOverlay::Mapping mapping,double seconds,bool preview=false) {
        if(!frame || seconds-lastSubmit<.05) return false;
        bool reportActivity=frame!=lastFrame.lock() || !lastMapping || *lastMapping!=mapping || lastPreview!=preview;
        lastSubmit=seconds;
        lastFrame=frame;lastMapping=mapping;lastPreview=preview;
        auto job=deferredShared<Job>(Job{std::move(frame),mapping,seconds,preview,reportActivity});
        {
            std::lock_guard lock(mutex);
            if(!pending) animationActivity.queued();
            if(reportActivity && (!pending || !pending->reportActivity)) activity.queued();
            if(pending) job->reportActivity|=pending->reportActivity;
            pending.swap(job);
        }
        wake.notify_one();return true;
    }
    std::shared_ptr<const Mesh> snapshot() const {return ready.load();}
    WorkStatus activityStatus() const {
        auto rebuild=activity.status(),animation=animationActivity.status();
        return {rebuild.busy || animation.busy,rebuild.revision+animation.revision};
    }
};
}
