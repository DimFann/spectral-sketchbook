#include "InstrumentModels.h"
#pragma once
namespace drawdaw::gpu {
inline constexpr const char* kernels=R"GPU(
#ifdef __OPENCL_VERSION__
#pragma OPENCL EXTENSION cl_khr_fp64 : enable
#pragma OPENCL FP_CONTRACT OFF
#define K __kernel
#define G __global
#define D
#define ID ((int)get_global_id(0))
#else
#define K extern "C" __global__
#define G
#define D __device__
#define ID ((int)(blockIdx.x*blockDim.x+threadIdx.x))
#endif
#define PI 3.1415926535897932384626433832795
typedef struct {float r,g,b,left,right,triangle;} Mix;
D float lo(float a,float b) {return a<b?a:b;}
D float hi(float a,float b) {return a>b?a:b;}
D float clampf(float x,float a,float b) {return lo(hi(x,a),b);}
D float lerpf(float a,float b,float t) {return a*(1-t)+b*t;}
D float total(Mix m) {return m.r+m.g+m.b+hi(0,m.triangle);}
D Mix explicitMix(Mix m) {if(m.triangle<0) {float g=m.g,b=m.b;m.g=hi(g-b,0);m.b=hi(b-g,0);m.triangle=2*lo(g,b);}return m;}
D Mix blendMix(Mix a,Mix b,float t) {
    if(a.left+a.right+b.left+b.right>0) {if(a.left+a.right==0) a.left=a.right=total(a)*.5f;if(b.left+b.right==0) b.left=b.right=total(b)*.5f;}
    if(a.triangle>=0||b.triangle>=0) {a=explicitMix(a);b=explicitMix(b);}
    Mix m={lerpf(a.r,b.r,t),lerpf(a.g,b.g,t),lerpf(a.b,b.b,t),lerpf(a.left,b.left,t),lerpf(a.right,b.right,t),a.triangle<0?-1:lerpf(a.triangle,b.triangle,t)};return m;
}
D float lookup(G const float* table,int level,int wave,float phase) {float p=phase*2048;int i=(int)p;int base=(level*3+wave)*2048;return lerpf(table[base+(i%2048)],table[base+((i+1)%2048)],p-i);}
D float oscillator(G const float* table,Mix m,float phase,float sine,int level) {
    float sum=total(m);if(sum<=0) return sine;
    m.r/=sum;m.g/=sum;m.b/=sum;if(m.triangle>=0) m.triangle/=sum;m=explicitMix(m);
    float v=m.b*sine;if(m.r>0) v+=m.r*lookup(table,level,0,phase);if(m.g>0) v+=m.g*lookup(table,level,1,phase);if(m.triangle>0) v+=m.triangle*lookup(table,level,2,phase);return v;
}
K void reverseBits(G const float* input,G float* output,int n,int batches,int inverse) {
    int i=ID;if(i>=n*batches) return;int j=i%n,r=0;for(int bit=n>>1;bit;bit>>=1) {r=(r<<1)|(j&1);j>>=1;}
    int target=i/n*n+r;float gain=inverse?1.0f/n:1;output[2*target]=input[2*i]*gain;output[2*target+1]=input[2*i+1]*gain;
}
K void butterfly(G float* data,G const float* twiddle,int n,int batches,int length,int twiddleOffset) {
    int id=ID;if(id>=n/2*batches) return;int halfSize=length/2,batch=id/(n/2),k=id%(n/2),j=k%halfSize;
    int a=batch*n+k/halfSize*length+j,b=a+halfSize,t=twiddleOffset+j;
    float ar=data[2*a],ai=data[2*a+1],br=data[2*b],bi=data[2*b+1],wr=twiddle[2*t],wi=twiddle[2*t+1];
    float real=br*wr-bi*wi,imag=br*wi+bi*wr;data[2*a]=ar+real;data[2*a+1]=ai+imag;data[2*b]=ar-real;data[2*b+1]=ai-imag;
}
K void notes(G float* out,G const float* energy,G const float* retained,G const Mix* colors,G const double* phases,G const double* frequencies,G const int* levels,G const float* tables,int width,int rows,int count,int first,int sourceOffset,int imported,int channel,int cellPhase,int finalize,int length,float cps,int begin) {
    int j=ID+begin;if(j>=count) return;int i=first+j;float column=(float)i*cps/48000.0f;int x=(int)column;float t=column-x;float value=out[j];
    if(column>=0&&x<width-1) for(int row=0;row<rows;++row) {
        int a=row*width+x,b=a+1;float e=lerpf(energy[a],energy[b],t);if(imported) e=hi(0,e-lerpf(retained[a],retained[b],t));if(e<=0) continue;
        Mix mix=blendMix(colors[a],colors[b],t);float pan=mix.left+mix.right>0?clampf((mix.right-mix.left)/(mix.right+mix.left),-1,1):0;
        if(channel<0) e*=1-hi(0,pan);else if(channel>0) e*=1+lo(0,pan);
        double cycle=frequencies[row]*((double)i+sourceOffset)/48000.0;double phase=2*PI*(cycle+(cellPhase?0:phases[row]));cycle=cycle-floor(cycle);float wave;
        if(cellPhase) {float left=hi(0,energy[a]-(imported?retained[a]:0))*(1-t),right=hi(0,energy[b]-(imported?retained[b]:0))*t;
            double ca=cycle+phases[a],cb=cycle+phases[b];ca-=floor(ca);cb-=floor(cb);
            float wa=oscillator(tables,mix,(float)ca,(float)sin(phase+2*PI*phases[a]),levels[row]);float wb=oscillator(tables,mix,(float)cb,(float)sin(phase+2*PI*phases[b]),levels[row]);wave=left+right>0?(left*wa+right*wb)/(left+right):0;
        } else {cycle+=phases[row];cycle-=floor(cycle);wave=oscillator(tables,mix,(float)cycle,(float)sin(phase),levels[row]);}
        value+=wave*e*.035f;
    }
    if(finalize) {float fade=lo(1,lo((float)i/240,(float)(length-1-i)/240));value=imported?clampf(value,-1,1):tanh(value)*fade;}out[j]=value;
}
K void mixAudio(G const float* input,G const int* lengths,G const float* gains,G float* out,int count,int layers) {
    int i=ID;if(i>=count) return;float v=0;for(int l=0;l<layers;++l) if(i<lengths[l]) v+=input[l*count+i]*gains[l];out[i]=clampf(v,-1,1);
}
K void addVoice(G float* left,G float* right,G const float* voice,int offset,int count,float lg,float rg) {int i=ID;if(i>=count) return;left[offset+i]=clampf(left[offset+i]+voice[i]*lg,-1,1);right[offset+i]=clampf(right[offset+i]+voice[i]*rg,-1,1);}
K void windowFrames(G const float* pcm,G const float* window,G const int* centers,G float* bins,int samples,int n,int frames) {
    int id=ID;if(id>=n*frames) return;int j=id%n,i=centers[id/n]+j-n/2;bins[2*id]=(i>=0&&i<samples?pcm[i]:0)*window[j];bins[2*id+1]=0;
}
K void overlap(G const float* bins,G const float* window,G const int* centers,G float* output,int n,int frames,int first,int count) {
    int id=ID;if(id>=count) return;int i=first+id;float value=output[id];for(int f=0;f<frames;++f) {int j=i-centers[f]+n/2;if(j>=0&&j<n) value+=bins[2*(f*n+j)]*window[j]/n;}output[id]=value;
}
K void magnitude(G const float* bins,G const int* mapRow,G const float* mapFraction,G const int* ranges,G float* output,int n,int frames,int rows,int linear) {
    int id=ID;if(id>=frames*rows) return;int frame=id/rows,row=id%rows;float value=0;
    int first=linear?row:ranges[2*row],last=linear?row:ranges[2*row+1];
    for(int bin=first;bin<=last;++bin) {if(bin<1||bin>n/2) continue;int r=mapRow[bin];if(r<0) continue;float weight=linear?1.0f:(r==row?1-mapFraction[bin]:r+1==row?mapFraction[bin]:0);if(weight==0) continue;
        float re=bins[2*(frame*n+bin)],im=bins[2*(frame*n+bin)+1];float amp=sqrt(re*re+im*im)*(4.0f/n)/.035f;value+=amp*weight;
    }output[id]=value;
}
K void finishAudio(G float* out,int first,int count,int length,int imported) {int j=ID;if(j>=count) return;int i=first+j;float fade=lo(1,lo((float)i/240,(float)(length-1-i)/240));out[j]=imported?clampf(out[j],-1,1):tanh(out[j])*fade;}
D double mind(double a,double b) {return a<b?a:b;}
D double maxd(double a,double b) {return a>b?a:b;}
D double clampd(double x,double a,double b) {return mind(maxd(x,a),b);}
D int levelFor(double hz) {int l=0;while(l<8&&(1<<(l+1))*hz<24000) ++l;return l;}
D double partialTone(G double* state,int index,double hz) {if(hz>=21600) return 0;int k=5+index;double v=sin(2*PI*state[k]);state[k]+=hz/48000;state[k]-=floor(state[k]);return v;}
D double filteredNoise(G double* state,double white,double highpass,double lowpass) {
    double pole=exp(-2*PI*clampd(highpass,10,18000)/48000),high=(1+pole)*.5*(white-state[4]);state[4]+=(1-pole)*(white-state[4]);state[3]+=(1-exp(-2*PI*clampd(lowpass,20,20000)/48000))*(high-state[3]);return state[3];
}
K void instrumentVoice(G const double* times,G const double* pitches,G const float* strengths,int points,G const float* s,Mix wave,G const float* tables,G double* state,G float* output,int count,int first,int chunk,int kind,int sustained,double held,double start) {
    if(ID!=0) return;double tail=sustained?s[1]:s[3];if(kind==22 || kind==23 || kind==24 || kind==25 || kind==26) tail+=3.0*s[10];
    if(kind==25 || kind==26) tail+=s[1]*maxd(0,mind(1,(pitches[0]-800.)/800.));
    for(int i=first;i<count&&i<first+chunk;++i) {
        double t=(double)i/48000,position=start+mind(t,held);int segment=(int)state[11];while(segment+1<points&&times[segment+1]<=position) ++segment;state[11]=segment;int next=segment+1<points?segment+1:segment;
        double blend=times[next]>times[segment]?clampd((position-times[segment])/(times[next]-times[segment]),0,1):0;
        double hz=exp(log(pitches[segment])*(1-blend)+log(pitches[next])*blend);float strength=lerpf(strengths[segment],strengths[next],(float)blend);
        double envelope=1,cutoff=200+s[2]*10000;
        if(sustained) {envelope=mind(1,mind(t,held)/hi(.001f,s[0]));if(t>held && kind!=24 && kind!=25 && kind!=26) envelope*=maxd(0,1-(t-held)/maxd(.005,tail));if(kind==18||kind==8||kind==12||kind==13) hz*=exp2(s[10]*35/1200.0*sin(2*PI*5.5*t)*(1-exp(-t/.15)));}
        else {double decay=hi(.02f,s[3]);envelope=(1-exp(-t/.0015))*exp(-6*t/decay);if(kind==1) hz*=1+s[4]*7*exp(-t/.025);else if(kind==7||kind==5) hz*=1+s[4]*1.5*exp(-t/.025);else if(kind==2) cutoff=200+s[2]*14000*exp(-5*t/decay);}
        if(kind==8||kind==9) hz*=exp2(-s[11]*25/1200.0);hz=mind(hz,21600);
        float sine=(float)sin(2*PI*state[0]),raw=oscillator(tables,wave,(float)state[0],sine,levelFor(hz));
        unsigned int rng=(unsigned int)state[12];rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;state[12]=(double)rng;double white=(double)rng/2147483648.0-1;
        switch(kind) {
        case 3:case 4: {double pitch=hz/440,metallic=0;double ratios[6]={1,1.342,1.83,2.41,3.29,4.59};for(int p=0;p<6;++p) metallic+=partialTone(state,p,1700*pitch*ratios[p])/6;
            double hiss=filteredNoise(state,white,(2500+s[2]*4500)*pitch,17000*pitch),toneHz=1700*pitch;float tone=toneHz<21600?oscillator(tables,wave,(float)state[1],(float)sin(2*PI*state[1]),levelFor(toneHz)):0;
            state[1]+=toneHz/48000;state[1]-=floor(state[1]);raw=(float)((1-s[7])*hiss*1.8+s[7]*(metallic*.85+tone*.15));cutoff=(6000+s[2]*13000)*pitch;break;}
        case 5: {double pitch=hz/180;raw=(float)((1-s[6])*(.7*raw+.3*partialTone(state,0,hz*1.48))+s[6]*filteredNoise(state,white,900*pitch,12000*pitch)*1.5);cutoff=(2000+s[2]*15000)*pitch;break;}
        case 6: {double bursts=0;for(int p=0;p<3;++p) {double elapsed=t-p*s[8];if(elapsed>=0) bursts+=(1-exp(-elapsed/.0008))*exp(-elapsed/.008);}envelope=.7*bursts+.35*(1-exp(-t/.002))*exp(-6*t/hi(.02f,s[3]));double pitch=hz/440;raw=(float)(.08*raw+1.6*filteredNoise(state,white,700*pitch,10000*pitch));cutoff=(2000+s[2]*15000)*pitch;break;}
        case 8:case 9: {double otherHz=mind(21600,hz*exp2(s[11]*50/1200.0));float other=oscillator(tables,wave,(float)state[1],(float)sin(2*PI*state[1]),levelFor(otherHz));raw=(raw+other)*.5f;state[1]+=otherHz/48000;state[1]-=floor(state[1]);break;}
        case 10:case 11: {double c=s[9];if(kind==10) {double ring=.55*partialTone(state,0,hz)+.25*partialTone(state,1,hz*(2+.76*c))*exp(-2*t/hi(.02f,s[3]))+.15*partialTone(state,2,hz*(3+1.11*c))*exp(-4*t/hi(.02f,s[3]))+.1*partialTone(state,3,hz*(4+1.97*c));raw=(float)(.25*raw+.75*ring);}else raw=(float)(.55*raw+.3*partialTone(state,0,hz)+c*.6*partialTone(state,1,hz*3.99)*exp(-5*t/hi(.02f,s[3])));break;}
        case 12: {double c=s[9],odd=partialTone(state,0,hz*3)*.3*sin(PI*c)+partialTone(state,1,hz*5)*.12*sin(PI*c),buzz=partialTone(state,2,hz*2)*.25*c+partialTone(state,3,hz*4)*.15*c*c;raw=(float)(.5*raw+.5*sine+odd+buzz+s[6]*.5*filteredNoise(state,white,700*hz/440,6000*hz/440));break;}
        case 13: {double bite=s[9]*(.55+.45*exp(-t/.1));raw=(float)(.7*raw+.3*sine+bite*(.3*partialTone(state,0,hz*2)+.2*partialTone(state,1,hz*3)+.12*partialTone(state,2,hz*4))+s[6]*.4*filteredNoise(state,white,1000*hz/440,7000*hz/440));cutoff=300+(s[2]*12000+s[9]*5000)*(.5+.5*exp(-t/.12));break;}
        case 14: {double pitch=hz/440;raw=(float)((1-s[6])*raw+s[6]*filteredNoise(state,white,(30+s[9]*5000)*pitch,18000*pitch)*1.6);cutoff=(200+s[2]*16000)*pitch;break;}
        case 22:case 23:case 24:case 25:case 26: {
            strength=strengths[0];
            double hammer=s[6]*(.3+s[9])*filteredNoise(state,white,160,1600+5200*s[9]);
            double body=output[i]+hammer*exp(-t/.007);
            if(kind==24 || kind==25 || kind==26) {
                double barrel=raw*exp(-2*t/(.001+s[3]));
                if(t>held) barrel*=exp(-8*(t-held)/maxd(.005,tail));
                raw=(float)((1-s[5])*body+s[5]*barrel);
            } else raw=(float)((1-s[5])*body+s[5]*raw*exp(-2*t/(.001+s[3])));
            break;
        }
        case 15:case 16:case 17:case 18:case 19:case 20:case 21: {
            int engine=kind;
            if(engine==15 || engine==17) strength=strengths[0];
            double expression=s[4],character=s[9],noiseAmount=s[6],decayTime=s[3],spreadAmount=s[11],
                metalAmount=s[7],brightnessAmount=s[2],fundamentalPhase=state[0],barrelMix=s[5];
#define PART(i,f) partialTone(state,i,f)
#define AIR(a,b) filteredNoise(state,white,a,b)
)GPU" SKETCH_SOURCE(SKETCH_MODELS) R"GPU(
#undef AIR
#undef PART
            break;
        }
        }
        double coefficient=1-exp(-2*PI*mind(cutoff,21600)/48000);state[2]+=coefficient*(raw-state[2]);double value=state[2]*envelope;
        if(kind==1) value+=s[5]*.35*sin(2*PI*2300*t)*exp(-t/.003)*(1-exp(-t/.0002));if(s[12]>0) value=tanh(value*(1+s[12]*6))/tanh((double)(1+s[12]*6));
        double edge=mind(1,(count-1-i)/240.0);output[i]=(float)(.32*strength*value*edge);state[0]+=hz/48000;state[0]-=floor(state[0]);
    }
}
K void applyMask(G float* bins,G const float* masks,int n,int frames) {int id=ID;if(id>=n*frames) return;int bin=id%n,frame=id/n;float gain=masks[frame*(n/2+1)+(bin<=n/2?bin:n-bin)];bins[2*id]*=gain;bins[2*id+1]*=gain;}
K void overlapNormalized(G const float* bins,G const float* window,G const int* centers,G const int* changed,G const float* source,G float* output,G float* norm,int n,int frames,int first,int count,int filter) {
    int id=ID;if(id>=count) return;int i=first+id;float value=output[id],weight=norm[id];for(int f=0;f<frames;++f) {int j=i-centers[f]+n/2;if(j<0||j>=n) continue;float w=window[j];weight+=w*w;if(!filter||changed[f]) {float v=bins[2*(f*n+j)]/n;if(filter) v-=source[i]*w;value+=v*w;}}output[id]=value;norm[id]=weight;
}
K void vocoder(G const float* input,G double* state,G float* rotated,int n,int frames,int firstFrame,double ratio,double offset) {
    int bin=ID;if(bin>n/2) return;int halfSize=n/2+1;double previous=state[bin],phase=state[halfSize+bin];
    for(int f=0;f<frames;++f) {int id=f*n+bin;float real=input[2*id],imag=input[2*id+1];double angle=(double)atan2(imag,real),omega=2*PI*bin/n;
        double deviation=remainder(angle-previous-omega*256,2*PI);previous=angle;double target=(omega+((firstFrame&&f==0)?0:deviation/256))*ratio+2*PI*offset/48000;
        if(firstFrame&&f==0) phase=angle;else phase=remainder(phase+target*256,2*PI);float p=(float)phase,amplitude=sqrt(real*real+imag*imag);int at=f*halfSize+bin;rotated[2*at]=amplitude*cos(p);rotated[2*at+1]=amplitude*sin(p);
    }state[bin]=previous;state[halfSize+bin]=phase;
}
K void remapBins(G const float* rotated,G float* output,int n,int frames,double ratio,double offset) {
    int id=ID;if(id>=n*frames) return;int bin=id%n,frame=id/n,destination=bin<=n/2?bin:n-bin;double translated=offset*n/48000;
    int first=(int)clampd(ceil((destination-.5-translated)/ratio)-1,0,n/2+1),last=(int)clampd(floor((destination+.5-translated)/ratio)+1,-1,n/2);float re=0,im=0;
    for(int source=first;source<=last;++source) {int d=(int)round(((double)source*48000/n*ratio+offset)*n/48000);if(d!=destination) continue;int at=frame*(n/2+1)+source;re+=rotated[2*at];im+=rotated[2*at+1];}
    if(bin==0||bin==n/2) im=0;else if(bin>n/2) im=-im;output[2*id]=re;output[2*id+1]=im;
}
)GPU";
}
