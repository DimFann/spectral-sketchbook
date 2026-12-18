#include "SpectralImport.h"
#include <complex>
#include <cmath>
#include <numbers>
#include <algorithm>
namespace drawdaw {
Spectrogram analyzeAudio(std::span<const float> pcm,ImportControl* control) {
    if(control) {control->checkpoint();control->phase=ImportPhase::Analyzing;control->report(.25f);}
    Spectrogram image;image.lengthSamples=int(pcm.size());
    image.resizeWidth(int(std::ceil(image.seconds()*Spectrogram::columnsPerSecond))+1);
    constexpr int n=8192;
    std::vector<std::complex<float>> bins(n);
    std::vector<float> window(n);
    for(int i=0;i<n;++i) window[i]=.5f-.5f*std::cos(2*std::numbers::pi_v<float>*i/(n-1));
    for(int x=0;x<image.width;++x) {
        if(control) {control->checkpoint();control->report(.25f+.60f*float(x)/image.width);}
        int center=int(float(x)/Spectrogram::columnsPerSecond*Spectrogram::sampleRate);
        for(int i=0;i<n;++i) {int s=center+i-n/2;bins[i]=(s>=0 && s<int(pcm.size())?pcm[s]:0.0f)*window[i];}
        for(unsigned i=1,j=0;i<n;++i) {
            unsigned bit=n>>1;for(;j&bit;bit>>=1) j^=bit;j^=bit;
            if(i<j) std::swap(bins[i],bins[j]);
        }
        for(int length=2;length<=n;length*=2) {
            auto step=std::polar(1.0f,-2*std::numbers::pi_v<float>/length);
            for(int offset=0;offset<n;offset+=length) {
                std::complex<float> phase=1;
                for(int i=0;i<length/2;++i) {
                    auto a=bins[offset+i],b=bins[offset+i+length/2]*phase;
                    bins[offset+i]=a+b;bins[offset+i+length/2]=a-b;phase*=step;
                }
            }
        }
        for(int bin=1;bin<=n/2;++bin) {
            float hz=float(bin)*Spectrogram::sampleRate/n;if(hz<Spectrogram::minFrequency || hz>Spectrogram::maxFrequency) continue;
            float row=float(Spectrogram::rowForFrequency(hz));
            int r=int(row);if(r<0 || r>=Spectrogram::rows) continue;
            float amp=std::abs(bins[bin])*(4.0f/n)/.035f;
            float fraction=row-r;
            image.energy[size_t(r)*image.width+x]+=amp*(1-fraction);
            if(r+1<Spectrogram::rows) image.energy[size_t(r+1)*image.width+x]+=amp*fraction;
        }
    }
    for(float& v:image.energy) v=std::clamp(v,0.0f,1.0f);
    if(control) control->checkpoint();
    image.sourcePcm=std::make_shared<const std::vector<float>>(pcm.begin(),pcm.end());
    image.sourceEnd=int(pcm.size());
    image.reference=std::make_shared<const SpectralReference>(SpectralReference{image.width,image.energy});
    return image;
}
}
