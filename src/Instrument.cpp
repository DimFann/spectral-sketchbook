#include "InstrumentModels.h"
#include "GrandPiano.h"
#include "Instrument.h"
#include "AudioCompute.h"
#include "SpectralImport.h"
#include "WaveOscillator.h"
#include <numbers>
#include <limits>
#include <stdexcept>
#include <array>

namespace drawdaw {
std::vector<InstrumentPoint> canonicalInstrumentPath(std::span<const InstrumentPoint> input) {
    std::vector<InstrumentPoint> points(input.begin(),input.end());
    std::erase_if(points,[](auto p){return !std::isfinite(p.seconds) || !std::isfinite(p.hz) || !std::isfinite(p.strength) || p.seconds<0;});
    std::stable_sort(points.begin(),points.end(),[](auto a,auto b) {return a.seconds<b.seconds;});
    std::vector<InstrumentPoint> path;
    for(auto point:points) {
        point.hz=std::clamp(point.hz,1.0,20000.0);point.strength=std::clamp(point.strength,0.0f,1.0f);
        if(!path.empty() && point.seconds-path.back().seconds<1.0/Spectrogram::sampleRate) {point.strength=std::max(point.strength,path.back().strength);path.back()=point;}
        else path.push_back(point);
    }
    if(path.size()<3) return path;
    // Bound error in the renderer's actual log-pitch and pressure envelopes.
    // Canonicalize before both live rendering and recording, never just on save.
    std::vector<bool> keep(path.size(),false);keep.front()=keep.back()=true;
    std::vector<std::pair<size_t,size_t>> pending{{0,path.size()-1}};
    constexpr double pitchError=.05*std::numbers::ln2/1200,pressureError=1.0/4096;
    while(!pending.empty()) {
        auto [first,last]=pending.back();pending.pop_back();double error=1;size_t split=first;
        double start=std::log(path[first].hz),finish=std::log(path[last].hz);
        for(size_t i=first+1;i<last;++i) {
            double t=(path[i].seconds-path[first].seconds)/(path[last].seconds-path[first].seconds);
            double e=std::max(std::abs(std::log(path[i].hz)-std::lerp(start,finish,t))/pitchError,
                              std::abs(double(path[i].strength)-std::lerp(double(path[first].strength),double(path[last].strength),t))/pressureError);
            if(e>error) {error=e;split=i;}
        }
        if(split!=first) {keep[split]=true;pending.emplace_back(first,split);pending.emplace_back(split,last);}
    }
    std::vector<InstrumentPoint> compact;for(size_t i=0;i<path.size();++i) if(keep[i]) compact.push_back(path[i]);return compact;
}
// Resolve once at the initial pitch, before CPU/GPU rendering. The resulting
// controls fit the existing gesture recipe and remain constant through slides.
void resolveMicrophone(InstrumentSettings& s,WaveMix& wave,double hz) {
    if(s.micSide==0) return;
    float amount=std::abs(s.micSide);
    double along=std::clamp(std::log2(hz/27.5)*12/87,0.,1.);
    if(s.micSide<0) along=1-along;
    double meters=std::round(s.micDistance*100.)/100.;
    auto distance=[&](double gap){return std::hypot(meters+.85*gap,.53*gap);};
    float nearKey=float((distance(1.22)-distance(1.22*(1-along)))/(distance(1.22)-distance(0)));
    float scale=std::clamp(.76f/s.micDistance,.25f,1.5f);
    float pan=wave.pan();
    pan+=(1-std::abs(pan))*s.micWidth*s.micSide*scale*(-.075f+.29f*nearKey);
    wave.left=.5f*(1-pan);
    wave.right=.5f*(1+pan);
    float depth=std::clamp(nearKey+.4f*(scale-1),0.f,1.f);
    // Offset the Studio Grand reference profile so edits to the underlying
    // patch remain audible at full perspective.
    auto adjust=[&](float original,float base,float target,float low,float high) {
        return std::clamp(std::lerp(original,(original-base)+target,amount),low,high);
    };
    s.brightness=adjust(s.brightness,.68f,.40f+.38f*depth,0,1);
    s.attack=adjust(s.attack,.003f,.006f-.004f*depth,.001f,2);
    if(s.preset>=int(InstrumentKind::DryGrand) && s.preset<=int(InstrumentKind::Grand)) {
        s.metal=adjust(s.metal,.63f,.61f-.19f*depth,0,1);
        float width=std::lerp(.002f,(s.spread-.029f)+(.003f+.034f*nearKey),s.micWidth*scale);
        s.spread=std::clamp(std::lerp(s.spread,width,amount),.002f,.04f);
    }
    s.micSide=0;
}

// Optional suffix after the point triples. The negative tag cannot be a
// pressure. Dry gestures retain their exact original layout.
void appendRoom(std::vector<double>& a,const InstrumentSettings& s) {
    if(s.roomMix>0) a.insert(a.end(),{s.roomMix,s.roomSize,s.roomDamping,s.roomWidth,-1.});
}
size_t instrumentPathEnd(std::span<const double> a,InstrumentSettings* settings) {
    size_t end=a.size();
    if(end>=29 && end%3==2 && a.back()==-1) {
        end-=5;
        if(!(a[end]>0 && a[end]<=1 && a[end+1]>=2 && a[end+1]<=12 &&
             a[end+2]>=0 && a[end+2]<=1 && a[end+3]>=0 && a[end+3]<=1))
            throw std::runtime_error("Invalid room settings.");
        if(settings) {
            settings->roomMix=float(a[end]);settings->roomSize=float(a[end+1]);
            settings->roomDamping=float(a[end+2]);settings->roomWidth=float(a[end+3]);
        }
    }
    if(end<24 || end%3) throw std::runtime_error("Invalid instrument path.");
    return end;
}

// One shared post-process for both backends. Unequal round trips with
// low-pass feedback add a short stereo tail without retaining any audio.
static void reflectRoom(InstrumentVoice& voice,const InstrumentSettings& s) {
    if(s.roomMix<=0 || voice.samples.empty()) return;
    constexpr int rate=Spectrogram::sampleRate;
    int a=int(rate*2*s.roomSize/343),b=int(a*1.37f);
    float feedback=.66f-.34f*s.roomDamping;
    float cutoff=.95f-.87f*s.roomDamping;
    size_t length=voice.samples.size()+size_t(b*std::ceil(std::log(.001f)/std::log(feedback)));
    voice.samples.resize(length);
    if(s.roomWidth>0 || !voice.side.empty()) voice.side.resize(length);
    std::vector<float> delay(a+b);
    int l=0,r=a;
    float left=0,right=0;
    for(size_t i=0;i<length;++i) {
        left+=cutoff*(delay[l]-left);
        right+=cutoff*(delay[r]-right);
        float dry=voice.samples[i];
        delay[l]=dry+feedback*right;
        delay[r]=dry-feedback*left;
        if(++l==a) l=0;
        if(++r==a+b) r=a;
        float wet=.32f*s.roomMix*std::min(1.f,float(length-1-i)/480);
        voice.samples[i]+=wet*(left+right);
        if(!voice.side.empty()) voice.side[i]+=wet*s.roomWidth*(left-right);
    }
}
static InstrumentVoice renderDryVoice(std::span<const InstrumentPoint> input,const InstrumentSettings& settings,WaveMix wave,uint32_t seed) {
    if(input.empty()) return {};
    auto kind=InstrumentKind(std::clamp(settings.preset,0,instrumentCount-1));
    const bool sustained=instrumentInfo(settings.preset).sustained;
    const bool modalRelease=kind==InstrumentKind::Grand || kind==InstrumentKind::BridgeGrand || kind==InstrumentKind::CoupledGrand || kind==InstrumentKind::UnisonGrand;
    const bool grandVoice=modalRelease || kind==InstrumentKind::RoomGrand || kind==InstrumentKind::DryGrand;
    auto path=canonicalInstrumentPath(input);
    if(path.empty() || std::none_of(path.begin(),path.end(),[](auto p){return p.strength>0;})) return {};
    // A pen can report zero pressure on contact before its first live sample.
    if((grandVoice || kind==InstrumentKind::Piano || kind==InstrumentKind::Picked) && path.front().strength==0)
        path.front().strength=std::find_if(path.begin(),path.end(),[](auto p){return p.strength>0;})->strength;
    constexpr double rate=Spectrogram::sampleRate,pi=std::numbers::pi;
    double start=path.front().seconds,held=std::max(.04,path.back().seconds-start);
    double tail=sustained?settings.release:settings.decay;
    if(grandVoice) tail=grand::releaseTime(settings,path.front().hz);
    double duration=sustained?held+tail:std::max(held,tail+(kind==InstrumentKind::Clap?2*settings.spread:0));
    if((start+duration)*rate>double(std::numeric_limits<int>::max()-4096)) return {};
    int offset=int(std::round(start*rate)),count=std::max(1,int(std::ceil(duration*rate)));
    std::vector<float> accelerated;
    // Shared modal excitation for both backends. No oscillator state survives the render.
    std::vector<float> strings;
    if(grandVoice) strings=grand::strings(path,settings,seed,count);
    if(gpuInstrument(path,settings,wave,seed,offset,count,accelerated,strings)) {
        if(std::none_of(accelerated.begin(),accelerated.end(),[](float v){return v!=0;})) return {};
        return grand::stereo(offset,std::move(accelerated),settings);
    }
    std::vector<float> voice(count);size_t segment=0;
    double phase=seed?double(seed)/4294967296.0:0,secondPhase=phase,filtered=0,noiseLow=0,noiseHigh=0;
    std::array<double,6> partialPhase{};
    uint32_t noiseState=seed?seed:0x6d2b79f5u;
    auto noise=[&] {noiseState^=noiseState<<13;noiseState^=noiseState>>17;noiseState^=noiseState<<5;return double(noiseState)/2147483648.0-1;};
    auto partial=[&](int index,double hz) {
        if(hz>=rate*.45) return 0.0;
        double value=std::sin(2*pi*partialPhase[size_t(index)]);
        partialPhase[size_t(index)]+=hz/rate;partialPhase[size_t(index)]-=std::floor(partialPhase[size_t(index)]);
        return value;
    };
    const auto& oscillator=WaveOscillator::instance();
    // Keep AudioKernels.h's instrumentVoice in sync; gpu_audio_tests compares every preset.
    for(int i=0;i<count;++i) {
        double t=i/rate,position=start+std::min(t,held);
        while(segment+1<path.size() && path[segment+1].seconds<=position) ++segment;
        auto a=path[segment],b=path[std::min(segment+1,path.size()-1)];
        double blend=b.seconds>a.seconds?std::clamp((position-a.seconds)/(b.seconds-a.seconds),0.0,1.0):0;
        double hz=std::exp(std::lerp(std::log(a.hz),std::log(b.hz),blend));
        float strength=std::lerp(a.strength,b.strength,float(blend));
        double envelope=1,cutoff=200+settings.brightness*10000;
        if(sustained) {
            envelope=std::min(1.0,std::min(t,held)/std::max(.001f,settings.attack));
            if(t>held && !modalRelease) envelope*=std::max(0.0,1-(t-held)/std::max(.005,tail));
            if(kind==InstrumentKind::Bowed || kind==InstrumentKind::Lead || kind==InstrumentKind::Wind || kind==InstrumentKind::Brass)
                hz*=std::exp2(settings.vibrato*35/1200.0*std::sin(2*pi*5.5*t)*(1-std::exp(-t/.15)));
        } else {
            double decay=std::max(.02f,settings.decay);
            envelope=(1-std::exp(-t/.0015))*std::exp(-6*t/decay);
            if(kind==InstrumentKind::Kick) hz*=1+settings.punch*7*std::exp(-t/.025);
            else if(kind==InstrumentKind::Tom || kind==InstrumentKind::Snare) hz*=1+settings.punch*1.5*std::exp(-t/.025);
            else if(kind==InstrumentKind::Pluck) cutoff=200+settings.brightness*14000*std::exp(-5*t/decay);
        }
        if(kind==InstrumentKind::Lead || kind==InstrumentKind::Pad) hz*=std::exp2(-settings.detune*25/1200.0);
        hz=std::min(hz,rate*.45);
        float sine=float(std::sin(2*pi*phase));
        float raw=oscillator.sample(wave,float(phase),sine,WaveOscillator::levelFor(hz));
        double value=0,white=noise();
        auto filteredNoise=[&](double highpass,double lowpass) {
            double pole=std::exp(-2*pi*std::clamp(highpass,10.0,18000.0)/rate);
            // Normalize the high-pass at Nyquist. Raising its tuning should
            // move the noise band, rather than attenuate it until the body wins.
            double high=(1+pole)*.5*(white-noiseHigh);
            noiseHigh+=(1-pole)*(white-noiseHigh);
            noiseLow+=(1-std::exp(-2*pi*std::clamp(lowpass,20.0,20000.0)/rate))*(high-noiseLow);
            return noiseLow;
        };
        switch(kind) {
        case InstrumentKind::ClosedHat:case InstrumentKind::OpenHat: {
            double pitch=hz/440,metallic=0;
            constexpr std::array ratios={1.0,1.342,1.83,2.41,3.29,4.59};
            for(int n=0;n<6;++n) metallic+=partial(n,1700*pitch*ratios[size_t(n)])/6;
            double hiss=filteredNoise((2500+settings.brightness*4500)*pitch,17000*pitch);
            double toneHz=1700*pitch;
            float tone=toneHz<rate*.45?oscillator.sample(wave,float(secondPhase),float(std::sin(2*pi*secondPhase)),WaveOscillator::levelFor(toneHz)):0;
            secondPhase+=toneHz/rate;secondPhase-=std::floor(secondPhase);
            raw=float((1-settings.metal)*hiss*1.8+settings.metal*(metallic*.85+tone*.15));
            cutoff=(6000+settings.brightness*13000)*pitch;break;
        }
        case InstrumentKind::Snare: {
            double pitch=hz/180;
            raw=float((1-settings.noise)*(.7*raw+.3*partial(0,hz*1.48))+settings.noise*filteredNoise(900*pitch,12000*pitch)*1.5);
            cutoff=(2000+settings.brightness*15000)*pitch;break;
        }
        case InstrumentKind::Clap: {
            double bursts=0;
            for(int n=0;n<3;++n) {double local=t-n*settings.spread;if(local>=0) bursts+=(1-std::exp(-local/.0008))*std::exp(-local/.008);}
            envelope=.7*bursts+.35*(1-std::exp(-t/.002))*std::exp(-6*t/std::max(.02f,settings.decay));
            double pitch=hz/440;
            raw=float(.08*raw+1.6*filteredNoise(700*pitch,10000*pitch));cutoff=(2000+settings.brightness*15000)*pitch;break;
        }
        case InstrumentKind::Lead:case InstrumentKind::Pad: {
            double otherHz=std::min(rate*.45,hz*std::exp2(settings.detune*50/1200.0));
            float other=oscillator.sample(wave,float(secondPhase),float(std::sin(2*pi*secondPhase)),WaveOscillator::levelFor(otherHz));
            raw=(raw+other)*.5f;secondPhase+=otherHz/rate;secondPhase-=std::floor(secondPhase);break;
        }
        case InstrumentKind::Bell:case InstrumentKind::ElectricPiano: {
            double c=settings.character;
            if(kind==InstrumentKind::Bell) {
                double ring=.55*partial(0,hz)+.25*partial(1,hz*(2+.76*c))*std::exp(-2*t/std::max(.02f,settings.decay))+
                    .15*partial(2,hz*(3+1.11*c))*std::exp(-4*t/std::max(.02f,settings.decay))+.1*partial(3,hz*(4+1.97*c));
                raw=float(.25*raw+.75*ring);
            } else raw=float(.55*raw+.3*partial(0,hz)+c*.6*partial(1,hz*3.99)*std::exp(-5*t/std::max(.02f,settings.decay)));
            break;
        }
        case InstrumentKind::Wind: {
            double c=settings.character;
            double odd=partial(0,hz*3)*.3*std::sin(pi*c)+partial(1,hz*5)*.12*std::sin(pi*c);
            double buzz=partial(2,hz*2)*.25*c+partial(3,hz*4)*.15*c*c;
            raw=float(.5*raw+.5*sine+odd+buzz+settings.noise*.5*filteredNoise(700*hz/440,6000*hz/440));break;
        }
        case InstrumentKind::Brass: {
            double bite=settings.character*(.55+.45*std::exp(-t/.1));
            raw=float(.7*raw+.3*sine+bite*(.3*partial(0,hz*2)+.2*partial(1,hz*3)+.12*partial(2,hz*4))+
                settings.noise*.4*filteredNoise(1000*hz/440,7000*hz/440));
            cutoff=300+(settings.brightness*12000+settings.character*5000)*(.5+.5*std::exp(-t/.12));break;
        }
        case InstrumentKind::NoiseFx: {
            double pitch=hz/440;
            raw=float((1-settings.noise)*raw+settings.noise*filteredNoise((30+settings.character*5000)*pitch,18000*pitch)*1.6);
            cutoff=(200+settings.brightness*16000)*pitch;break;
        }
        case InstrumentKind::DryGrand:case InstrumentKind::RoomGrand:case InstrumentKind::BridgeGrand:case InstrumentKind::CoupledGrand:case InstrumentKind::UnisonGrand:case InstrumentKind::Grand: {
            strength=path.front().strength;
            double hammer=settings.noise*(.3+settings.character)*filteredNoise(160,1600+5200*settings.character);
            double body=strings[i]+hammer*std::exp(-t/.007);
            double barrel=raw*std::exp(-2*t/(.001+settings.decay));
            if(modalRelease && t>held) barrel*=std::exp(-8*(t-held)/std::max(.005,tail));
            raw=modalRelease?float((1-settings.click)*body+settings.click*barrel):
                float((1-settings.click)*body+settings.click*raw*std::exp(-2*t/(.001+settings.decay)));
            break;
        }
        case InstrumentKind::Piano:case InstrumentKind::Organ:case InstrumentKind::Picked:
        case InstrumentKind::Bowed:case InstrumentKind::Mallet:case InstrumentKind::Cymbal:case InstrumentKind::FM: {
            using std::sin;using std::exp;
            int engine=int(kind);
            if(engine==15 || engine==17) strength=path.front().strength;
            double expression=settings.punch,character=settings.character,noiseAmount=settings.noise,
                decayTime=settings.decay,spreadAmount=settings.detune,metalAmount=settings.metal,
                brightnessAmount=settings.brightness,fundamentalPhase=phase,barrelMix=settings.click;
#define PART partial
#define AIR filteredNoise
            SKETCH_MODELS
#undef AIR
#undef PART
            break;
        }
        default:break;
        }
        double coefficient=1-std::exp(-2*pi*std::min(cutoff,rate*.45)/rate);
        filtered+=coefficient*(raw-filtered);value=filtered*envelope;
        if(kind==InstrumentKind::Kick) value+=settings.click*.35*std::sin(2*pi*2300*t)*std::exp(-t/.003)*(1-std::exp(-t/.0002));
        if(settings.drive>0) value=std::tanh(value*(1+settings.drive*6))/std::tanh(1+settings.drive*6);
        double edge=std::min(1.0,(count-1-i)/(.005*rate));
        voice[i]=float(.32*strength*value*edge);
        phase+=hz/rate;phase-=std::floor(phase);
    }
    if(std::none_of(voice.begin(),voice.end(),[](float v){return v!=0;})) return {};
    return grand::stereo(offset,std::move(voice),settings);
}
InstrumentVoice renderInstrumentVoice(std::span<const InstrumentPoint> input,const InstrumentSettings& settings,WaveMix wave,uint32_t seed) {
    auto s=settings;
    if(s.micSide!=0) {
        auto path=canonicalInstrumentPath(input);
        if(path.empty()) return {};
        resolveMicrophone(s,wave,path.front().hz);
    }
    auto voice=renderDryVoice(input,s,wave,seed);
    reflectRoom(voice,s);
    return voice;
}
std::vector<double> instrumentRecipe(const InstrumentSettings& settings,WaveMix wave,uint32_t seed) {
    return {double(settings.preset),settings.attack,settings.release,settings.brightness,settings.decay,settings.punch,settings.click,settings.noise,settings.metal,settings.spread,settings.character,settings.vibrato,settings.detune,settings.drive,wave.r,wave.g,wave.b,wave.left,wave.right,wave.triangleDensity,double(seed)};
}
bool paintInstrument(Spectrogram& layer,std::span<const InstrumentPoint> input,const InstrumentSettings& brush,WaveMix wave,uint32_t seed) {
    auto path=canonicalInstrumentPath(input);
    if(path.empty() || layer.spectralMode) return false;
    auto settings=brush;
    resolveMicrophone(settings,wave,path.front().hz);
    auto rendered=renderInstrumentVoice(path,settings,wave,seed);
    if(rendered.samples.empty()) return false;
    auto recipe=instrumentRecipe(settings,wave,seed);
    for(auto p:path) {recipe.push_back(p.seconds);recipe.push_back(p.hz);recipe.push_back(p.strength);}
    appendRoom(recipe,settings);
    StrokeRecording record(layer,StrokeOp::Instrument,std::move(recipe));
    auto& voice=rendered.samples;int offset=rendered.offset,count=int(voice.size());
    constexpr double rate=Spectrogram::sampleRate;
    // Analyze the generated voice for a spectral eraser mask. Generated PCM
    // is a disposable runtime cache of the recorded gesture.
    auto mask=analyzeMagnitude(voice);
    auto left=synthesizeLayer(layer,nullptr,-1),right=synthesizeLayer(layer,nullptr,1);
    int length=std::max(layer.lengthSamples,offset+count);
    left.resize(length);right.resize(length);
    float pan=wave.pan(),lg=pan>0?1-pan:1,rg=pan<0?1+pan:1;
    if(!rendered.side.empty()) {
        for(int i=0;i<count;++i) {
            left[offset+i]=std::clamp(left[offset+i]+(voice[i]+rendered.side[i])*lg,-1.f,1.f);
            right[offset+i]=std::clamp(right[offset+i]+(voice[i]-rendered.side[i])*rg,-1.f,1.f);
        }
    } else if(!gpuAddVoice(left,right,voice,offset,pan)) for(int i=0;i<count;++i) {
        left[size_t(offset)+i]=std::clamp(left[size_t(offset)+i]+voice[i]*lg,-1.0f,1.0f);
        right[size_t(offset)+i]=std::clamp(right[size_t(offset)+i]+voice[i]*rg,-1.0f,1.0f);
    }
    auto original=layer;
    layer.lengthSamples=length;
    layer.resizeWidth(std::max(layer.width,int(std::ceil(double(length)*Spectrogram::columnsPerSecond/rate))+1));
    auto reference=std::make_shared<SpectralReference>();reference->width=layer.width;
    reference->energy.resize(layer.energy.size());reference->colors.resize(layer.energy.size(),WaveMix{0,0,0});reference->gray.resize(layer.energy.size());
    double columnOffset=double(offset)*Spectrogram::columnsPerSecond/rate;
    for(int row=0;row<layer.rowCount();++row) for(int x=0;x<layer.width;++x) {
        size_t index=size_t(row)*layer.width+x;
        float incoming=std::clamp(mask.sample(float(x-columnOffset),row),0.0f,1.0f),existing=original.at(x,row);
        float amplitude=std::max(incoming,existing);
        layer.energy[index]=reference->energy[index]=amplitude;
        if(incoming>existing) reference->colors[index]=wave.scaled(amplitude);
        else {
            auto color=original.colorAt(x,row);
            if(original.reference && x<original.width) {
                float base=original.reference->at(x,row),ratio=base>0?original.retainedAt(x,row)/base:0;
                color=WaveMix::add(color,original.reference->colorAt(x,row).scaled(ratio));
                reference->gray[index]=original.reference->grayAt(x,row)*ratio;
            }
            reference->colors[index]=color;
        }
    }
    layer.sourcePcm=std::make_shared<const std::vector<float>>(std::move(left));
    layer.sourceRightPcm=*layer.sourcePcm==right?nullptr:std::make_shared<const std::vector<float>>(std::move(right));
    layer.reference=std::move(reference);layer.sourceOffset=0;layer.sourceEnd=length;
    layer.retainedGain.clear();layer.timbre.clear();layer.phaseSeeds.clear();layer.phaseRows.clear();layer.phaseSeed=0;
    return true;
}
}
