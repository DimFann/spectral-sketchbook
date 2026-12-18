#include "SpectralImport.h"
#include <complex>
#include <cmath>
#include <numbers>
#include <algorithm>
namespace drawdaw {
namespace {
Spectrogram analyzeMagnitudeImpl(std::span<const float> pcm,ImportControl* control,bool linearBins,
                                 const Spectrogram* previous,std::span<const float> previousPcm,size_t* transformed) {
    if(control) {control->checkpoint();control->phase=ImportPhase::Analyzing;control->report(.25f);}
    Spectrogram image;image.spectralMode=linearBins;image.lengthSamples=int(pcm.size());
    image.resizeWidth(int(std::ceil(image.seconds()*Spectrogram::columnsPerSecond))+1);
    constexpr int n=8192;
    // A small prefix map avoids comparing overlapping 8192-sample windows over
    // and over. Conservative block boundaries may recompute one extra column.
    constexpr size_t block=256;
    size_t samples=std::max(pcm.size(),previousPcm.size());
    std::vector<unsigned> changes;
    if(previous) {
        changes.resize((samples+block-1)/block+1,0);
        for(size_t b=0;b+1<changes.size();++b) {
            if(control) control->checkpoint();
            bool different=false;
            for(size_t i=b*block;i<std::min(samples,(b+1)*block);++i)
                if((i<pcm.size()?pcm[i]:0)!=(i<previousPcm.size()?previousPcm[i]:0)) {different=true;break;}
            changes[b+1]=changes[b]+unsigned(different);
        }
    }
    if(transformed) *transformed=0;
    std::vector<std::complex<float>> bins(n);
    std::vector<float> window(n);
    for(int i=0;i<n;++i) window[i]=.5f-.5f*std::cos(2*std::numbers::pi_v<float>*i/(n-1));
    for(int x=0;x<image.width;++x) {
        if(control) {control->checkpoint();control->report(.25f+.60f*float(x)/image.width);}
        int center=int(float(x)/Spectrogram::columnsPerSecond*Spectrogram::sampleRate);
        if(previous && x<previous->width) {
            size_t first=size_t(std::max(0,center-n/2))/block;
            size_t end=(std::min(samples,size_t(center+n/2))+block-1)/block;
            first=std::min(first,changes.size()-1);end=std::min(end,changes.size()-1);
            if(changes[first]==changes[end]) {
                for(int row=0;row<image.rowCount();++row)
                    image.energy[size_t(row)*image.width+x]=previous->energy[size_t(row)*previous->width+x];
                continue;
            }
        }
        if(transformed) ++*transformed;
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
            float amp=std::abs(bins[bin])*(4.0f/n)/.035f;
            if(linearBins) {image.energy[size_t(bin)*image.width+x]=amp;continue;}
            float row=float(Spectrogram::rowForFrequency(hz));
            int r=int(row);if(r<0 || r>=Spectrogram::rows) continue;
            float fraction=row-r;
            image.energy[size_t(r)*image.width+x]+=amp*(1-fraction);
            if(r+1<Spectrogram::rows) image.energy[size_t(r+1)*image.width+x]+=amp*fraction;
        }
    }
    if(control) control->checkpoint();
    return image;
}
}
Spectrogram analyzeMagnitude(std::span<const float> pcm,ImportControl* control,bool linearBins) {
    return analyzeMagnitudeImpl(pcm,control,linearBins,nullptr,{},nullptr);
}
std::shared_ptr<const Spectrogram> MagnitudeCache::analyze(std::shared_ptr<const std::vector<float>> pcm,ImportControl* control) {
    if(pcm==previousPcm && previousImage) {transformed=0;return previousImage;}
    auto next=std::make_shared<const Spectrogram>(analyzeMagnitudeImpl(*pcm,control,true,previousImage.get(),
        previousPcm?std::span<const float>(*previousPcm):std::span<const float>{},&transformed));
    previousPcm=std::move(pcm);previousImage=next;
    return next;
}
Spectrogram analyzeAudio(std::span<const float> pcm,ImportControl* control) {
    auto image=analyzeMagnitude(pcm,control);
    for(float& v:image.energy) v=std::clamp(v,0.0f,1.0f);
    image.sourcePcm=std::make_shared<const std::vector<float>>(pcm.begin(),pcm.end());
    image.sourceEnd=int(pcm.size());
    image.reference=std::make_shared<const SpectralReference>(SpectralReference{image.width,image.energy});
    return image;
}
}
