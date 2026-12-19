#pragma once
#include "CanvasRaster.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace drawdaw {
class CanvasWorker {
public:
    struct View {float start,span,bottom,top,height;bool linear,spectrum;ColorVision colorVision=ColorVision::Off;bool operator==(const View&) const=default;};
    struct Cursor {bool visible=false;float x=0,y=0,w=0,h=0,pressure=1,bottom=0,top=0;Brush brush;bool operator==(const Cursor&) const=default;};
    struct Frame {std::vector<uint32_t> pixels,basePixels;PanOverlay::Field panField,basePanField;int firstRow=0,rowCount=0;View view{};Cursor cursor{};unsigned serial=0,revision=0;double milliseconds=0;};
    struct Presentation {float left,right,top,bottom,u0,u1,v0,v1;};
    static std::optional<Presentation> presentation(const Frame& frame,const View& view) {
        const auto& old=frame.view;
        if(old.linear!=view.linear || old.spectrum!=view.spectrum || old.colorVision!=view.colorVision || old.span<=0 || view.span<=0 || old.top<=old.bottom || view.top<=view.bottom || frame.rowCount<=0) return {};
        float start=std::max(old.start,view.start),end=std::min(old.start+old.span,view.start+view.span);
        float low=std::max(old.bottom,view.bottom),high=std::min(old.top,view.top);
        if(end<=start || high<=low) return {};
        auto v=[&](float axis) {
            return old.linear?(.5f+(old.top-axis)/(old.top-old.bottom)*(frame.rowCount-1))/Spectrogram::rows:
                (Spectrogram::rows-.5f-axis)/Spectrogram::rows;
        };
        auto u=[&](float time) {return (.5f+(time-old.start)/old.span*(Spectrogram::columns-1))/Spectrogram::columns;};
        return Presentation{(start-view.start)/view.span,(end-view.start)/view.span,
            (view.top-high)/(view.top-view.bottom),(view.top-low)/(view.top-view.bottom),
            u(start),u(end),v(high),v(low)};
    }
    static bool canPresentPreview(const Frame& frame,const View& view,const Cursor& cursor) {
        return cursor.visible && frame.view==view && frame.cursor==cursor;
    }
private:
    struct Job {Spectrogram image;View view;Cursor cursor;unsigned revision=0;bool force=false;std::optional<std::pair<double,double>> damage;};
    std::mutex mutex;std::condition_variable wake;std::shared_ptr<Job> pending;
    std::atomic<std::shared_ptr<const Frame>> ready;
    bool stopping=false;std::thread worker;
    std::optional<View> lastView;Cursor lastCursor;unsigned lastRevision=~0u;
public:
    CanvasWorker():worker([this] {
        CanvasRaster raster;BrushPreview preview;unsigned serial=0;std::optional<ColorVision> lastPalette;
        for(;;) {
            std::unique_lock lock(mutex);wake.wait(lock,[&]{return stopping || bool(pending);});if(stopping) return;
            auto work=std::move(pending);lock.unlock();auto& job=*work;
            auto began=std::chrono::steady_clock::now();
            auto& v=job.view;auto& c=job.cursor;
            if(c.visible) preview.update(job.image,c.x,c.y,c.w,c.h,c.brush,c.pressure,c.bottom,c.top,v.start,v.span);
            raster.update(job.image,c.visible?&preview:nullptr,v.start,v.span,v.bottom,v.top,job.revision,job.force || !lastPalette || *lastPalette!=v.colorVision,
                [&](float energy,WaveMix density,float baseline) {
                    if(v.spectrum || v.linear) {
                        float value=energy>0?std::clamp((20*std::log10(energy*.035f)+80)/70,0.0f,1.0f):0;
                        return uint32_t(255u<<24)|uint32_t(14+241*std::clamp(value*2-.4f,0.0f,1.0f))|
                            (uint32_t(21+234*std::clamp(value*2-1,0.0f,1.0f))<<8)|(uint32_t(33+222*std::clamp(value*3,0.0f,1.0f))<<16);
                    }
                    if(energy>1) baseline/=energy;energy=std::clamp(energy,0.0f,1.0f);
                    auto rgb=soundColor(density,v.colorVision);float original=std::min(energy,baseline),painted=energy-original;
                    return uint32_t(255u<<24)|uint32_t(14*(1-energy)+180*original+255*painted*rgb.r)|
                        (uint32_t(21*(1-energy)+180*original+255*painted*rgb.g)<<8)|(uint32_t(33*(1-energy)+180*original+255*painted*rgb.b)<<16);
                },v.linear,v.height,job.damage?&*job.damage:nullptr,true,!v.linear && !v.spectrum);
            lastPalette=v.colorVision;
            auto frame=deferredShared<Frame>();frame->pixels=raster.pixels;
            if(c.visible) frame->basePixels=raster.basePixels();
            if(!v.linear && !v.spectrum) {
                frame->panField=raster.panField;
                if(c.visible) frame->basePanField=raster.basePanField();
            }
            frame->cursor=c;frame->firstRow=raster.firstRow;frame->rowCount=raster.rowCount;frame->view=v;frame->serial=++serial;frame->revision=job.revision;
            frame->milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count();ready.store(std::move(frame));
        }
    }) {}
    ~CanvasWorker() {{std::lock_guard lock(mutex);stopping=true;}wake.notify_one();worker.join();}
    void request(const Spectrogram& image,View view,Cursor cursor,unsigned revision,bool force=false,const std::pair<double,double>* damage=nullptr) {
        if(!force && lastView==view && lastCursor==cursor && lastRevision==revision) return;
        lastView=view;lastCursor=cursor;lastRevision=revision;
        auto job=deferredShared<Job>(Job{image,view,cursor,revision,force,damage?std::optional(*damage):std::nullopt});
        // Coalesced edits may cover different bands; conservatively refresh the
        // base when replacing a request so no skipped band becomes stale.
        {std::lock_guard lock(mutex);if(pending) job->damage.reset();pending.swap(job);}wake.notify_one();
    }
    std::shared_ptr<const Frame> snapshot() const {return ready.load();}
};
}
