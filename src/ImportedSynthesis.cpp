#include "ImportedSynthesis.h"
#include "Fft.h"
#include <algorithm>
namespace drawdaw {
ImportedEdits inspectImportedEdits(const Spectrogram& image,ImportControl* control) {
    ImportedEdits result;
    for(int row=0;row<image.rowCount();++row) {
        if(control) control->checkpoint();
        for(int x=0;x<image.width;++x) {
            result.reductions|=image.retainedAt(x,row)<image.reference->at(x,row)-.0000001f;
            result.additions|=image.paintedAt(x,row)>.0000001f;
        }
    }
    return result;
}
std::vector<float> renderImportedSource(const Spectrogram& image,bool filtered,ImportControl* control,int channel) {
    const int count=image.lengthSamples;
    std::vector<float> output(count,0.0f);
    if(filtered) {
        bool retained=false;
        for(int row=0;row<image.rowCount() && !retained;++row) {
            if(control) control->checkpoint();
            for(int x=0;x<image.width;++x) if(image.retainedAt(x,row)>0) {retained=true;break;}
        }
        if(!retained) return output;
    }
    const auto sourceEnd=std::min<long long>(image.sourceEnd,static_cast<long long>(image.sourcePcm->size()));
    auto source=[&](int i) {
        long long sourceIndex=static_cast<long long>(image.sourceOffset)+i;
        if(i<0 || i>=count || sourceIndex<0 || sourceIndex>=sourceEnd) return 0.0f;
        auto index=size_t(sourceIndex);float left=(*image.sourcePcm)[index];
        if(!image.sourceRightPcm) return left;
        float right=(*image.sourceRightPcm)[index];
        return channel<0?left:channel>0?right:(left+right)*.5f;
    };
    if(!filtered) {
        for(int i=0;i<count;++i) {
            if(control && (i&4095)==0) {control->checkpoint();control->report(.85f+.09f*float(i)/std::max(1,count));}
            output[i]=source(i);
        }
        return output;
    }
    // Keep the original complex phase and FFT-bin frequencies. Only attenuation
    // comes from the editable log grid. Weighted overlap-add reconstructs audio.
    constexpr int n=4096,hop=256;
    std::vector<float> window(n),normalization(count,0.0f),pitch(n/2+1,-1),mask(n/2+1,1);
    std::vector<std::complex<float>> bins(n);
    for(int i=0;i<n;++i) window[i]=.5f-.5f*std::cos(2*std::numbers::pi_v<float>*i/(n-1));
    for(int bin=1;bin<=n/2;++bin) {
        float hz=float(bin)*Spectrogram::sampleRate/n;
        if(hz>=Spectrogram::minFrequency && hz<=Spectrogram::maxFrequency)
            pitch[bin]=float(image.rowForHz(hz));
    }
    for(int center=0;center<count+n/2;center+=hop) {
        if(control) {control->checkpoint();control->report(.85f+.09f*float(center)/std::max(1,count+n/2));}
        float column=float(center)*Spectrogram::columnsPerSecond/Spectrogram::sampleRate;
        auto gain=[&](int row) {
            if(row<0 || row>=image.rowCount()) return 1.0f;
            float base=image.reference->sample(column,row);
            return base>.0000001f?std::clamp(image.sampleRetained(column,row)/base,0.0f,1.0f):1.0f;
        };
        bool changed=false;
        for(int bin=1;bin<=n/2;++bin) {
            mask[bin]=1;
            if(pitch[bin]<0) continue;
            int row=int(pitch[bin]);float amount=std::lerp(gain(row),gain(row+1),pitch[bin]-row);
            mask[bin]=amount;changed|=amount<.9999999f;
        }
        for(int j=0;j<n;++j) {
            int i=center+j-n/2;if(i<0 || i>=count) continue;
            normalization[i]+=window[j]*window[j];
        }
        if(!changed) continue;
        for(int j=0;j<n;++j) bins[j]=source(center+j-n/2)*window[j];
        fft(bins);
        for(int bin=1;bin<=n/2;++bin) {
            bins[bin]*=mask[bin];if(bin<n/2) bins[n-bin]*=mask[bin];
        }
        fft(bins,true);
        for(int j=0;j<n;++j) {
            int i=center+j-n/2;if(i<0 || i>=count) continue;
            // Accumulate only the edit delta. Untouched windows contribute exact
            // zero, so they never acquire FFT round-trip noise or coloration.
            output[i]+=(bins[j].real()-source(i)*window[j])*window[j];
        }
    }
    for(int i=0;i<count;++i) {
        if(control && (i&4095)==0) control->checkpoint();
        // A spectral edit can ring past a hard source cut. Keep that imported
        // layer inside its retained range too; new painted material is mixed later.
        bool retained=static_cast<long long>(image.sourceOffset)+i<sourceEnd;
        output[i]=retained?source(i)+(normalization[i]>.000001f?output[i]/normalization[i]:0.0f):0.0f;
    }
    return output;
}
}
