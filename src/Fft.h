#pragma once
#include <complex>
#include <vector>
#include <cmath>
#include <numbers>
#include "AudioCompute.h"
namespace drawdaw {
inline void fft(std::vector<std::complex<float>>& bins,bool inverse=false) {
    if(gpuFftBatch(bins,int(bins.size()),inverse)) return;
    int n=int(bins.size());
    for(unsigned i=1,j=0;i<unsigned(n);++i) {
        unsigned bit=unsigned(n)>>1;for(;j&bit;bit>>=1) j^=bit;j^=bit;
        if(i<j) std::swap(bins[i],bins[j]);
    }
    for(int length=2;length<=n;length*=2) {
        auto step=std::polar(1.0f,(inverse?2:-2)*std::numbers::pi_v<float>/length);
        for(int offset=0;offset<n;offset+=length) {
            std::complex<float> phase=1;
            for(int i=0;i<length/2;++i) {
                auto a=bins[offset+i],b=bins[offset+i+length/2]*phase;
                bins[offset+i]=a+b;bins[offset+i+length/2]=a-b;phase*=step;
            }
        }
    }
    if(inverse) for(auto& bin:bins) bin/=float(n);
}
}
