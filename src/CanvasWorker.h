#pragma once
#include "CanvasRaster.h"
#include "SelectionEdit.h"
#include "LassoEdit.h"
#include "SpectralImport.h"
#include "SynthesisCache.h"
#include "WorkActivity.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace drawdaw {
class CanvasWorker {
public:
    struct View {float start,span,bottom,top,height;bool linear,spectrum;ColorVision colorVision=ColorVision::Off;bool operator==(const View&) const=default;};
    struct Cursor {bool visible=false;float x=0,y=0,w=0,h=0,pressure=1,bottom=0,top=0;Brush brush;bool operator==(const Cursor&) const=default;};
    struct Move {bool enabled=false;int layer=0,first=0,last=0,at=0;std::shared_ptr<const SelectionClip> pasted;uint64_t session=0;std::shared_ptr<const SelectionRegion> region;int rowShift=0;bool operator==(const Move&) const=default;};
    struct Frame {std::vector<uint32_t> pixels,basePixels;PanOverlay::Field panField,basePanField;int firstRow=0,rowCount=0;View view{};Cursor cursor{};Move move{};std::shared_ptr<const Spectrogram> document;bool documentChanged=false;unsigned serial=0,revision=0;double milliseconds=0;};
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
    struct Job {Spectrogram image;View view;Cursor cursor;unsigned revision=0;bool force=false;std::optional<std::pair<double,double>> damage;Move move;};
    std::mutex mutex;std::condition_variable wake;std::shared_ptr<Job> pending;
    std::atomic<std::shared_ptr<const Frame>> ready;
    WorkActivity activity;
    bool stopping=false;ImportControl control;std::thread worker;
    std::optional<View> lastView;Cursor lastCursor;Move lastMove;unsigned lastRevision=~0u;
public:
    CanvasWorker():worker([this] {
        CanvasRaster raster;BrushPreview preview;unsigned serial=0;std::optional<ColorVision> lastPalette;
        std::optional<Spectrogram> cachedSource;
        std::optional<SelectionMove> prepared;std::optional<RegionMove> regionMove;
        Move cachedMove,renderedMove;
        SynthesisCache left(-1),right(1);MagnitudeCache magnitudes;
        for(;;) {
            std::unique_lock lock(mutex);wake.wait(lock,[&]{return stopping || bool(pending);});if(stopping) return;
            auto work=std::move(pending);lock.unlock();auto& job=*work;
            WorkActivity::Completion completed(activity);
            auto began=std::chrono::steady_clock::now();
            auto& v=job.view;auto& c=job.cursor;
            bool moveChanged=renderedMove!=job.move;
            Spectrogram moved;std::shared_ptr<const Spectrogram> analyzed,previewDocument;bool documentChanged=false;
            const Spectrogram* display=&job.image;
            try {
                if(job.move.enabled) {
                    const auto& m=job.move;
                    if(!m.pasted && (!cachedSource || !cachedSource->sameSnapshot(job.image) || cachedMove.layer!=m.layer || cachedMove.first!=m.first || cachedMove.last!=m.last || cachedMove.region!=m.region)) {
                        cachedSource=job.image;cachedMove=m;
                        if(m.region) regionMove=prepareRegionMove(job.image.layer(m.layer),m.region,&control);
                        else prepared=prepareSelectionMove(job.image.layer(m.layer),m.first,m.last,&control);
                    }
                    moved=job.image;
                    if(m.pasted && m.pasted->region) pasteRegionSelection(moved.layer(m.layer),*m.pasted,m.at,m.rowShift,&control);
                    else if(m.pasted) pasteSelection(moved.layer(m.layer),*m.pasted,m.at,&control);
                    else if(m.region && (m.at!=m.first || m.rowShift)) moveRegionSelection(moved.layer(m.layer),*regionMove,m.at,m.rowShift,&control);
                    else if(!m.region && m.at!=m.first) moveSelection(moved.layer(m.layer),*prepared,m.at,&control);
                    previewDocument=deferredShared<const Spectrogram>(moved);documentChanged=moved!=job.image;
                    display=&moved;
                    if(v.spectrum) {
                        for(int i=0;i<moved.layerCount();++i) moved.layer(i).muted|=!moved.layer(i).visible;
                        auto pcm=left.render(moved),other=moved.hasStereo()?right.render(moved):pcm;
                        for(size_t i=0;i<pcm.size();++i) pcm[i]=(pcm[i]+other[i])*.5f;
                        analyzed=magnitudes.analyze(std::make_shared<const std::vector<float>>(std::move(pcm)),&control);display=analyzed.get();
                    }
                } else {cachedSource.reset();prepared.reset();regionMove.reset();}
            } catch(const ImportCancelled&) {return;}
              catch(const std::exception&) {continue;} // Retain the last complete frame on allocation failure.
            if(c.visible) preview.update(*display,c.x,c.y,c.w,c.h,c.brush,c.pressure,c.bottom,c.top,v.start,v.span);
            raster.update(*display,c.visible?&preview:nullptr,v.start,v.span,v.bottom,v.top,job.revision,job.force || moveChanged || job.move.enabled || !lastPalette || *lastPalette!=v.colorVision,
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
            lastPalette=v.colorVision;renderedMove=job.move;
            auto frame=deferredShared<Frame>();frame->pixels=raster.pixels;
            if(c.visible) frame->basePixels=raster.basePixels();
            if(!v.linear && !v.spectrum) {
                frame->panField=raster.panField;
                if(c.visible) frame->basePanField=raster.basePanField();
            }
            frame->cursor=c;frame->move=job.move;frame->document=std::move(previewDocument);frame->documentChanged=documentChanged;frame->firstRow=raster.firstRow;frame->rowCount=raster.rowCount;frame->view=v;frame->serial=++serial;frame->revision=job.revision;
            frame->milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count();ready.store(std::move(frame));
        }
    }) {}
    ~CanvasWorker() {{std::lock_guard lock(mutex);stopping=true;control.cancelRequested=true;}wake.notify_one();worker.join();}
    void request(const Spectrogram& image,View view,Cursor cursor,unsigned revision,bool force=false,const std::pair<double,double>* damage=nullptr,const Move* moving=nullptr) {
        Move move=moving?*moving:Move{};
        if(!force && lastView==view && lastCursor==cursor && lastRevision==revision && lastMove==move) return;
        lastView=view;lastCursor=cursor;lastRevision=revision;lastMove=move;
        auto job=deferredShared<Job>(Job{image,view,cursor,revision,force,damage?std::optional(*damage):std::nullopt,move});
        // Coalesced edits may cover different bands; conservatively refresh the
        // base when replacing a request so no skipped band becomes stale.
        {std::lock_guard lock(mutex);if(pending) job->damage.reset();else activity.queued();pending.swap(job);}wake.notify_one();
    }
    std::shared_ptr<const Frame> snapshot() const {return ready.load();}
    WorkStatus activityStatus() const {return activity.status();}
};
}
