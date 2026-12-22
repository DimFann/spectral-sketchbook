#pragma once
#include "Instrument.h"
#include <numbers>
#include <array>

namespace drawdaw::grand {
constexpr double rate=Spectrogram::sampleRate,tau=2*std::numbers::pi;

// A rotating, decaying mode. Recompute the rotation only as pitch changes,
// avoiding per-sample trigonometry for every string and partial.
struct Mode {
    double ratio,gain,x,y,loss,dx=0,dy=0,level=0;
    void tune(double hz) {
        double cycles=ratio*hz/rate;
        level=gain*std::clamp((.45-cycles)*20,0.,1.);
        dx=std::cos(tau*cycles)*loss;
        dy=std::sin(tau*cycles)*loss;
    }
    double tick() {
        double old=x;
        x=x*dx-y*dy;
        y=y*dx+old*dy;
        return level*y;
    }
};

// Band-pass response of a damped body or undamped sympathetic string.
// This is linear: the same bank acting on a chord is the sum of the
// individual responses, so strokes need no shared mutable synthesis state.
inline void resonate(std::span<const float> input,std::span<float> sum,double hz,double bandwidth,double gain) {
    double r=std::exp(-tau*.5*bandwidth/rate),a=2*r*std::cos(tau*hz/rate),b=r*r;
    double v1=0,v2=0;
    for(size_t i=0;i<input.size();++i) {
        double v=input[i]+a*v1-b*v2;
        sum[i]+=float(gain*.5*(1-b)*(v-v2));
        v2=v1;v1=v;
    }
}

// Dampers become less effective towards the top of the keyboard.
// Keep this scaling in sync with the barrel release in AudioKernels.h.
inline double treble(double hz) {return std::clamp((hz-800.)/800.,0.,1.);}
inline bool extendedRelease(const InstrumentSettings& s) {
    return s.preset==int(InstrumentKind::C3) || s.preset==int(InstrumentKind::Grand) || s.preset==int(InstrumentKind::UnisonGrand) || s.preset==int(InstrumentKind::CoupledGrand);
}
inline double releaseTime(const InstrumentSettings& s,double hz) {
    double tail=s.release+3.*s.vibrato;
    return extendedRelease(s)?tail+s.release*treble(hz):tail;
}

inline std::vector<float> strings(std::span<const InstrumentPoint> path,const InstrumentSettings& s,
                                  uint32_t seed,int count) {
    const bool coupled=extendedRelease(s);
    const bool damped=coupled || s.preset==int(InstrumentKind::BridgeGrand);
    const bool acoustic=damped || s.preset==int(InstrumentKind::RoomGrand);
    const double release=std::max(.005,releaseTime(s,path.front().hz));
    const int lift=damped?int(std::ceil(rate*std::max(.04,path.back().seconds-path.front().seconds))):count;
    double key=path.front().hz;
    const bool c3=s.preset==int(InstrumentKind::C3);
    // Pivot timbre at a medium strike. Pressure still scales the complete
    // voice, including hammer and barrel, in the CPU and GPU output stages.
    const float velocity=path.front().strength; // Retain the older voices' float touch arithmetic.
    constexpr double pivot=.45,referenceExpression=.68;
    double impact=c3?pivot+s.punch*(velocity-pivot):velocity;
    double touch=c3?std::min(1.,1-referenceExpression*(1-pivot)+impact-pivot):1-s.punch*(1-velocity);
    double hardness=(.14+.86*s.character)*touch;
    double upper=coupled?treble(key):0;
    double energy=std::clamp((touch-.46)/.30,0.,1.);
    // Focus the additional motion on the lower and middle registers.
    const bool wound=c3 || s.preset==int(InstrumentKind::Grand);
    const double bassWeight=wound?std::clamp((134.-key)/78.,0.,1.):0.;
    const double body=(wound || s.preset==int(InstrumentKind::UnisonGrand))?std::clamp((1200.-key)/680.,0.,1.):0.;
    double stiffness=.00007+.00008*std::pow(key/440,1.45)+.00009*std::pow(70/key,1.3);
    if(bassWeight>0) stiffness*=1-.32*bassWeight;
    double lifetime=std::max(.1f,s.decay)*std::clamp(std::pow(220/key,.28),.28,1.55);
    double drift=.0019*s.detune;
    double phase=tau*seed/4294967296.;
    double lowest=key;
    for(auto point:path) lowest=std::min(lowest,point.hz);
    std::vector<Mode> modes;
    modes.reserve(64);
    auto add=[&](double ratio,double gain,double damping,double angle) {
        modes.push_back({ratio,gain,std::cos(angle),std::sin(angle),std::exp(-damping/rate)});
    };
    for(int n=1;n<=48;++n) {
        double ratio=n*std::sqrt((1+stiffness*n*n)/(1+stiffness));
        if(ratio*lowest>=.45*rate) break;
        // Hammer position, contact duration and soundboard radiation shape the spectrum.
        double strike=std::sin(n*.3926990817);
        double gain=n==1?.76:1.28*strike/std::pow(n,.93)*
            std::exp(-(n-1)/(.9+14*hardness)-key*n/(1600+9000*hardness));
        if(acoustic) {
            // A felt contact rolls off in absolute frequency as well as mode number.
            // Avoid identical harmonic proportions in every register.
            double hz=key*ratio;
            double corner=1250+2050*hardness;
            double contact=1/(1+std::pow(hz/corner,3.1));
            double radiation=.92+.13*std::sin(hz*.051)+.09*std::cos(hz*.028);
            if(n>1) gain*=contact*radiation*(1.12+.3*hardness);
            else gain*=.93;
        }
        if(damped) {
            // A bridge radiates the first few overtones of the lowest keys
            // more effectively than their very low fundamental.
            double bass=std::clamp((119-key)/78.,0.,1.);
            if(n==1) gain*=1-.78*bass;
            else if(n<=6) gain*=1+bass*(n==2?.95:.53);
        }
        if(coupled) {
            // Harder contact excites high orders on wound and middle strings.
            // Keep the first few partials and the short treble strings separate.
            double hz=ratio*key;
            double order=std::clamp((n-2)/3.,0.,1.)*std::clamp((850-key)/350.,0.,1.);
            double presence=std::clamp((hz-800)/1550.,0.,1.);
            gain*=1+order*presence*(.15+9*energy*energy*energy*s.character*
                (1+3.5*std::clamp((hz-2900)/1700.,0.,1.)));
            // At full touch a strong second partial can mask the drawn pitch.
            if(n==2) gain*=1-.20*std::clamp((touch-.75)*4.,0.,1.);
            gain*=.94+.06*upper;
            if(n==1) gain*=1-.86*std::clamp((100-key)/60.,0.,1.);
        }
        if(body>0) {
            const double hz=key*ratio;
            // Soften weak high orders while keeping the forte hammer response.
            double felt=std::clamp((hz-3100)/1100.,0.,1.)*(1-energy);
            double middle=std::clamp((hz-170)/180.,0.,1.)*std::clamp((1100-hz)/400.,0.,1.);
            // Let the fundamental lead at full pressure, even when the
            // second partial falls in the strongest part of the board.
            if(n==2) middle*=1-std::clamp((touch-.73)/.17,0.,1.);
            gain*=1+body*(.23*middle-.9*felt*(1-energy)-.06*std::clamp((310-hz)/130.,0.,1.));
        }
        if(bassWeight>0) {
            // Wound strings couple through many orders. The wider contact
            // excites adjacent strike positions, avoiding exact spectral holes.
            double hz=key*ratio;
            if(n<=4) gain*=1-bassWeight*(n==3?.43:.2);
            if(n>=5) {
                double weight=bassWeight*std::clamp((n-4.)/4.,0.,1.);
                double scale=std::clamp((key-23)/32.,.25,1.);
                // The hammer loses relative high-order leverage on longer
                // strings. Compress the velocity response of those partials.
                double force=c3?referenceExpression:s.punch;
                double leverage=scale*(.28+.69*force)/(1+5.4*force*impact);
                leverage*=1.06+.24*std::clamp((hz-550)/340.,0.,1.);
                double contact=.68*std::sin(.347*n)+.32*std::sin(.53*n);
                double radiation=1/(1+std::pow(hz/(940+660*hardness),4));
                double bodyMode=leverage*(.32+.68*std::abs(contact))*radiation*(.55+.85*hardness);
                gain=std::lerp(gain,std::copysign(bodyMode,contact),weight);
            }
        }
        if(c3) {
            // Smooth bridge admittance at the actual partial frequency.
            // Two overlapping modes flank a region of lower coupling.
            const double hz=key*ratio;
            auto peak=[hz](double center,double width) {
                double d=(hz-center)/width;
                return 1/(1+d*d);
            };
            double response=.54*peak(392,24)+.46*peak(472,22)-.25*peak(438,18);
            response+=.27*peak(565,60)-.14*peak(1050,310);
            gain*=1+s.metal*response;
            // The octave of a lower-mid string can sit on a strong board
            // mode. Limit its leverage without flattening the treble keys.
            if(n==2) gain*=1-.20*peak(410,70);
            // Preserve the upper body of a firm strike as touch compression
            // softens its low orders. Leave short treble fundamentals alone.
            if(n>=5) gain*=1+.48*peak(2730,880)*std::clamp((key-85)/100.,0.,1.);
        }
        if(std::abs(gain)<.00002) continue;
        double damping=(1.65+.36*n+.013*n*n)/lifetime;
        double angle=phase*n+.08*n;
        if(acoustic) {
            damping*=.67+.17*std::sin(key*ratio*.024)+.21*std::min(3.,key*ratio/1700);
            angle+=.73*std::sin(key*ratio*.034)+.38*std::cos(n*3.7);
        }
        if(bassWeight>0 && n>5)
            damping*=1-.55*bassWeight*std::clamp((n-5.)/11.,0.,1.);
        // Split the treble fundamental into a prompt bridge impulse and
        // a quieter, freely ringing unison. Both follow the drawn pitch.
        if(upper>0 && n==1) {
            add(ratio,gain*upper*2.85,31,angle);
            gain*=1-.31*upper;
        }
        // The bright bridge mode sheds energy faster than the offset strings.
        int strings=key<56 || n>10?1:key<132 || n>6?2:3;
        if(acoustic && strings>1) {
            // Unequal bridge losses keep unison beating from cancelling the
            // whole body halfway through a long note. Upper modes settle first.
            double offset=drift*(.68+.2*std::sin(key*.37+n*1.9));
            // Keep displaced strings audible after the strike, limiting
            // their beating in the high orders. Earlier voices have zero mix.
            double mix=body*std::clamp((2200-key*ratio)/1150.,0.,1.);
            offset*=1+mix*std::min(1.4,260./(key*ratio));
            add(ratio,.63*gain,damping*(.79+.07*mix),angle);
            add(ratio*(1+offset),gain*(strings==2?.37:.21),damping*(1.61-.66*mix),angle+.22*n);
            if(strings==3) add(ratio*(1-.81*offset),gain*.16,damping*(1.28-.34*mix),angle-.14*n);
            continue;
        }
        add(ratio,gain*(strings==1?1:.56),damping*(strings==1?1:1.75),angle);
        if(strings>=2) add(ratio*(1+drift),gain*(strings==2?.44:.24),damping*.76,angle+.07);
        if(strings==3) add(ratio*(1-.83*drift),gain*.2,damping*.92,angle-.09);
    }
    // Interleave four independent recurrences to avoid one long dependency
    // chain per sample. Keep accumulation order identical on all backends.
    while(modes.size()%4) modes.push_back({});
    std::vector<float> dry(count);
    size_t segment=0;
    double previous=-1;
    for(int first=0;first<count;) {
        double time=path.front().seconds+first/rate;
        while(segment+1<path.size() && path[segment+1].seconds<=time) ++segment;
        auto a=path[segment],b=path[std::min(segment+1,path.size()-1)];
        bool glide=a.hz!=b.hz;
        int end=count;
        if(b.seconds>a.seconds) end=std::min(count,first+std::max(1,int(std::ceil((b.seconds-time)*rate))));
        if(glide) end=std::min(end,first+16);
        bool settling=acoustic && first<.16*rate;
        if(settling) end=std::min(end,first+64);
        double hz=glide?a.hz*std::pow(b.hz/a.hz,(time-a.seconds+.5*(end-first-1)/rate)/(b.seconds-a.seconds)):a.hz;
        if(settling) hz*=1+.0028*hardness*std::exp(-first/(.029*rate));
        if(first<lift) end=std::min(end,lift);
        if(first==lift) {
            // Felt stops the bright modes sooner. Unison strings never land
            // on the damper with identical losses. Leave the bridge ringing.
            for(size_t i=0;i<modes.size();++i) {
                auto& mode=modes[i];
                double loss=(5.1+std::min(7.,mode.ratio*.85))*(.88+.19*std::sin(2.4*i+key*.09));
                if(coupled) {
                    double free=std::max(0.,2.-mode.ratio)*upper;
                    loss*=1-.78*free;
                }
                mode.loss*=std::exp(-loss/(release*rate));
            }
        }
        if(hz!=previous || first==lift) for(auto& mode:modes) mode.tune(hz);
        for(size_t m=0;m<modes.size();m+=4) {
            auto a0=modes[m],a1=modes[m+1],a2=modes[m+2],a3=modes[m+3];
            for(int i=first;i<end;++i) {
                dry[i]+=float(a0.tick());dry[i]+=float(a1.tick());
                dry[i]+=float(a2.tick());dry[i]+=float(a3.tick());
            }
            modes[m]=a0;modes[m+1]=a1;modes[m+2]=a2;modes[m+3]=a3;
        }
        previous=hz;first=end;
    }
    if(acoustic) {
        // Excite the board with a short felt thump and a quieter, decaying
        // band of unresolved modes. No steady noise source or recorded audio.
        uint32_t state=seed^uint32_t(key*317)^0x6d2b79f5u;
        double low=0,high=0,mid=0,air=0,contact=1,ring=1;
        double ringLoss=std::exp(-1.8/(rate*lifetime));
        double contactLoss=std::exp(-1/(rate*.026));
        int index=0;
        for(auto& sample:dry) {
            if(index++==lift) ringLoss*=std::exp(-5/(release*rate));
            state^=state<<13;state^=state>>17;state^=state<<5;
            double force=state/2147483648.-1;
            air+=.155*(force-air);
            mid+=.116*(air-mid);
            low+=.086*(mid-low);
            high+=.018*(low-high);
            sample+=float((low-high)*s.metal*((coupled?1.55-1.25*upper:.58)*ring+contact*(1.05+3*s.noise)));
            contact*=contactLoss;ring*=ringLoss;
        }
    }
    if(damped && lift<count) {
        // Scatter energy from the vibrating bridge into sidebands at key-up.
        // Two filtered modulation rates spread the spectrum around
        // the actual partials. Without string energy this path stays silent.
        // Feed forward only. The minimum 40 ms hold exceeds both tap offsets.
        std::array<float,380> recent{};
        for(int i=lift-379;i<lift;++i) recent[i%380]=dry[i];
        uint32_t rng=seed^0x91e10da5u;
        double fast=0,slow=0,bloom=1,build=std::exp(-14./(rate*release));
        for(int i=lift;i<count;++i) {
            rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
            double force=rng/2147483648.-1.;
            fast+=.014*(force-fast);
            slow+=.0028*(force-slow);
            bloom*=build;
            double scattered=fast*recent[(i-127)%380]+1.8*slow*recent[(i-379)%380];
            recent[i%380]=dry[i];
            dry[i]+=float((coupled?2.8-2.1*upper:5.3)*s.metal*(1-bloom)*scattered);
        }
    }
    if(body>0 && s.metal>0) {
        // Scatter two delayed components of the vibrating board around the
        // played frequencies throughout sustain. Read the unmodified source
        // from a short ring so no output feeds back or survives the stroke.
        std::array<float,512> bridge{};
        uint32_t state=seed^uint32_t(key*113)^0x95f20b1du;
        double low=0,bass=0,slow=0,fast=0,board=0,wall=0,excitation=0;
        for(size_t i=0;i<dry.size();++i) {
            state^=state<<13;state^=state>>17;state^=state<<5;
            double force=state/2147483648.-1.;
            excitation+=.055*(force-excitation);
            slow+=.0016*(excitation-slow);
            fast+=.009*(excitation-fast);
            low+=.28*(dry[i]-low);
            bass+=.031*(low-bass);
            bridge[i&511]=float(low-bass);
            // Limit the scattered energy to the soundboard band, including
            // the high sidebands created by the modulation itself.
            double coupledSignal=15*slow*bridge[(i-457)&511]+11*fast*bridge[(i-173)&511];
            board+=.24*(coupledSignal-board);
            wall+=.24*(board-wall);
            dry[i]+=float(body*s.metal*wall);
        }
    }
    if(wound && s.metal>0) {
        // A short band of hammer-driven bridge energy fills the onset
        // between string modes. Emphasize the upper body, not the hiss.
        // Even a treble strike transmits an impulse into the lower board.
        double x=0,y=0,u=0,v=0,amplitude=s.metal*(.34+.68*touch);
        double weight=.75+.25*body;
        const double decay=std::exp(-1/(rate*.039));
        uint32_t rng=seed^uint32_t(key*479)^0x951442d1u;
        for(int i=0;i<std::min(count,int(.45*rate));++i) {
            rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
            double pressure=amplitude*(rng/2147483648.-1.);
            double next=.934*x-.118*y+pressure;
            u=.979*u-.024*v+pressure;
            v+=.024*u;
            y+=.118*next;
            x=next;
            dry[i]+=float(.205*weight*y+.12*v);
            amplitude*=decay;
        }
    }
    auto result=dry;
    if(s.metal>0) {
        constexpr double board[]={103,151,216,294,413,622,914,1377,2160,3470};
        if(acoustic) {
            // Broad low modes couple the bass to the case. Narrow upper
            // modes keep ringing after the initial hammer contact.
            constexpr double modesHz[]={97,127,169,214,281,342,433,512,593,706,862,1041,1294,1558};
            for(double hz:modesHz) resonate(dry,result,hz,11+hz*.036,(hz<640?.57:.27)*s.metal);
        } else for(double hz:board) resonate(dry,result,hz,hz*.13,.52*s.metal);
        if(coupled) {
            // A lightly damped board response can outlast the driving partial.
            // Linear coupling keeps chords additive across independent strokes.
            for(double hz:{261.,330.,494.,659.})
                resonate(dry,result,hz,3.4+hz*.003,.24*s.metal);
        }
        if(s.vibrato>0) {
            // Fixed equal-tempered scale. Only include strings near driven modes.
            for(int midi=21;midi<=108;++midi) {
                double hz=440*std::exp2((midi-69)/12.);
                double harmonic=std::round(hz/key);
                if(harmonic>=1 && harmonic<=12 && std::abs(hz-harmonic*key)<std::max(4.,.012*hz))
                    resonate(dry,result,hz,1.1+hz*.001,.37*s.metal*s.vibrato);
            }
        }
    }
    return result;
}

// Four unequal acoustic paths with orthogonal scattering. Cross-feed
// diffuses the early reflections, and every round trip loses treble.
inline void room(InstrumentVoice& voice,const InstrumentSettings& s) {
    auto& samples=voice.samples;
    float width=(s.spread-.002f)/.038f;
    if(width>0) voice.side.resize(samples.size());
    constexpr int length[]={557,809,1153,1559};
    std::array<float,4078> delay{};
    int cursor[4]={};
    const bool coupled=extendedRelease(s);
    float damp[4]={},wall=0;
    for(size_t i=0;i<samples.size();++i) {
        float dry=samples[i];
        wall+=.28f*(dry-wall);
        int at[]={cursor[0],557+cursor[1],1366+cursor[2],2519+cursor[3]};
        for(int j=0;j<4;++j) {
            damp[j]+=.41f*(delay[at[j]]-damp[j]);
            if(++cursor[j]==length[j]) cursor[j]=0;
        }
        float a=damp[0]+damp[1],b=damp[0]-damp[1],c=damp[2]+damp[3],d=damp[2]-damp[3];
        // Half-scaled Hadamard transform times a stable feedback gain.
        delay[at[0]]=wall+(coupled?.395f:.374f)*(a+c);
        delay[at[1]]=wall+(coupled?.38f:.351f)*(b+d);
        delay[at[2]]=-wall+(coupled?.365f:.319f)*(a-c);
        delay[at[3]]=wall+(coupled?.35f:.293f)*(b-d);
        float wet=s.metal*std::min(1.f,float(samples.size()-1-i)/1440.f);
        samples[i]=(coupled?.805f:.88f)*dry+(coupled?.135f:.133f)*wet*(b+c);
        if(width>0) voice.side[i]=width*((coupled?.19f:.16f)*wet*(a-d)+.055f*b*std::min(1.f,float(samples.size()-1-i)/480.f));
    }
}

inline InstrumentVoice stereo(int offset,std::vector<float> mid,const InstrumentSettings& s) {
    InstrumentVoice voice{offset,std::move(mid)};
    const bool damped=extendedRelease(s) || s.preset==int(InstrumentKind::BridgeGrand);
    if(damped || s.preset==int(InstrumentKind::RoomGrand)) {
        room(voice,s);
        if(damped) {
            int n=int(voice.samples.size());
            int fade=std::min(n,std::min(4800,int((s.release+3.*s.vibrato)*rate*.34)));
            for(int i=0;i<fade;++i) {
                float t=float(i)/fade,g=t*t*(3-2*t);
                voice.samples[n-1-i]*=g;
                if(!voice.side.empty()) voice.side[n-1-i]*=g;
            }
        }
        return voice;
    }
    if(s.preset!=int(InstrumentKind::DryGrand) || s.spread<=.002f) return voice;
    // Short opposed body reflections cancel on mono fold-down. Pan remains
    // a subsequent operation, including complete isolation at either extreme.
    auto& samples=voice.samples;
    voice.side.resize(samples.size());
    float width=(s.spread-.002f)/.038f;
    for(size_t i=73;i<samples.size();++i) {
        float reflection=.28f*samples[i-73]-(i>=193?.19f*samples[i-193]:0)+(i>=317?.12f*samples[i-317]:0);
        voice.side[i]=width*reflection*std::min(1.f,float(samples.size()-1-i)/240.f);
    }
    return voice;
}
}
