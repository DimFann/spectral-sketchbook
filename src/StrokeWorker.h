#pragma once
#include "Preferences.h"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <optional>
#include <chrono>

namespace drawdaw {
class StrokeWorker {
public:
    struct Result {std::shared_ptr<const Spectrogram> image;std::optional<Spectrogram> before;bool complete=false;std::optional<std::pair<double,double>> damage;bool changed=false;};
    struct Point {float x,y,w,h,pressure,bottom,top,start,span;Brush brush;uint32_t seed;};
private:
    struct Command {int type=0;std::optional<Spectrogram> initial;Point point{};};
    std::mutex mutex;std::condition_variable wake;
    std::deque<Command> commands;std::deque<Result> results;
    std::atomic<unsigned> strokes{0};bool stopping=false;
    std::thread worker;
public:
    StrokeWorker():worker([this] {
        Spectrogram image;std::optional<Spectrogram> before;
        bool first=true,changed=false;Point last{};std::optional<std::pair<double,double>> damage;
        std::vector<InstrumentPoint> instrumentPath;
        InstrumentSettings instrumentSettings;WaveMix instrumentWave;uint32_t instrumentSeed=0;
        bool instrumentPending=false;
        auto nextInstrumentPublish=std::chrono::steady_clock::now();
        auto renderInstrument=[&] {
            if(!instrumentPending || !before) return;
            image=*before;
            // A strike has one velocity. Pen contact ramps up and the leftmost
            // point may even be pen lift for a right-to-left gesture. Resolve
            // the peak before path simplification and store it in the recipe.
            if(usesStrikePressure(instrumentSettings.preset)) {
                float peak=0;
                for(auto& point:instrumentPath) peak=std::max(peak,point.strength);
                for(auto& point:instrumentPath) point.strength=peak;
            }
            changed=paintInstrument(image.selected(),instrumentPath,instrumentSettings,instrumentWave,instrumentSeed);
            if(changed) {
                image.lengthSamples=std::max(image.lengthSamples,image.selected().lengthSamples);
                damage=std::pair{Spectrogram::minFrequency,Spectrogram::maxFrequency};
            }
            instrumentPending=false;
            nextInstrumentPublish=std::chrono::steady_clock::now()+std::chrono::milliseconds(120);
        };
        auto publish=[&](bool complete) {
            Result result{deferredShared<const Spectrogram>(image),complete?std::move(before):std::nullopt,complete,damage,changed};
            std::lock_guard lock(mutex);
            if(!complete && !results.empty() && !results.back().complete) results.back()=std::move(result);
            else results.push_back(std::move(result));
        };
        for(;;) {
            std::unique_lock lock(mutex);wake.wait(lock,[&]{return stopping || !commands.empty();});
            if(stopping) return;
            auto command=std::move(commands.front());commands.pop_front();lock.unlock();
            if(command.type==0) {
                if(command.initial) image=std::move(*command.initial);
                before=image;first=true;changed=false;damage.reset();instrumentPath.clear();instrumentPending=false;
                nextInstrumentPublish=std::chrono::steady_clock::now();
            } else if(command.type==2) {renderInstrument();if(before) compactStroke(image.selected(),before->selected());publish(true);}
            else {
                const auto& p=command.point;
                if(image.selected().instrumentMode && !p.brush.erase) {
                    if(instrumentPath.empty()) {instrumentSettings=p.brush.instrument;instrumentWave=p.brush.wave;instrumentSeed=p.seed;}
                    double seconds=p.start+double(p.x)/p.w*p.span;
                    double row=p.top-double(p.y)/p.h*(p.top-p.bottom);
                    if(seconds>=0) instrumentPath.push_back({seconds,Spectrogram::frequency(row),p.brush.opacity(p.pressure)});
                    instrumentPending=true;
                    if(std::chrono::steady_clock::now()>=nextInstrumentPublish) {renderInstrument();if(changed) publish(false);}
                    continue;
                }
                if(first) {last=p;first=false;}
                float dx=p.x-last.x,dy=p.y-last.y;
                int steps=std::max(1,int(std::ceil(std::hypot(dx,dy)/std::max(1.0f,p.brush.radius*.2f))));
                bool updated=false;
                for(int i=1;i<=steps;++i) {
                    float t=float(i)/steps,x=std::lerp(last.x,p.x,t),y=std::lerp(last.y,p.y,t),pressure=std::lerp(last.pressure,p.pressure,t);
                    auto& layer=image.selected();
                    bool stamped=layer.stamp(x,y,p.w,p.h,p.brush.radius,p.brush.softness,p.brush.opacity(pressure),p.brush.erase,p.bottom,p.top,p.start,p.span,p.brush.wave,p.seed);
                    updated|=stamped;
                    if(stamped) {
                        double lo=layer.rowFrequency(std::floor(p.top-(y+p.brush.radius)/p.h*(p.top-p.bottom))-1);
                        double hi=layer.rowFrequency(std::ceil(p.top-(y-p.brush.radius)/p.h*(p.top-p.bottom))+1);
                        if(!damage) damage=std::pair{lo,hi};else {damage->first=std::min(damage->first,lo);damage->second=std::max(damage->second,hi);}
                    }
                }
                if(updated && !p.brush.erase) image.lengthSamples=std::max(image.lengthSamples,image.selected().lengthSamples);
                changed|=updated;last=p;
                if(updated) publish(false);
            }
        }
    }) {}
    ~StrokeWorker() {{std::lock_guard lock(mutex);stopping=true;}wake.notify_one();worker.join();}
    bool busy() const {return strokes.load()!=0;}
    void begin(const Spectrogram& image) {
        Command command;command.type=0;
        if(strokes.fetch_add(1)==0) command.initial=image;
        {std::lock_guard lock(mutex);commands.push_back(std::move(command));}wake.notify_one();
    }
    void point(Point point) {{std::lock_guard lock(mutex);commands.push_back({1,{},std::move(point)});}wake.notify_one();}
    void end() {{std::lock_guard lock(mutex);commands.push_back({2,{},{}});}wake.notify_one();}
    std::deque<Result> poll() {
        std::deque<Result> ready;{std::lock_guard lock(mutex);ready.swap(results);}
        for(const auto& result:ready) if(result.complete) --strokes;
        return ready;
    }
};
}
