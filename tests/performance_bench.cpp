#include "Spectrogram.h"
#include "SynthesisCache.h"
#include "SpectralImport.h"
#include <chrono>
#include <iostream>
using namespace drawdaw;
using Clock=std::chrono::steady_clock;
int main() {
    Spectrogram image;image.enableColor();
    for(int row=380;row<460;++row) for(int x=40;x<340;++x) {
        image.energy[size_t(row)*image.width+x]=.4f;
        image.timbre[size_t(row)*image.width+x]={0,.2f,.2f};
    }
    SynthesisCache cache;auto start=Clock::now();auto audio=cache.render(image);
    std::cout<<"Full 2-second colored render: "<<std::chrono::duration<double,std::milli>(Clock::now()-start).count()<<" ms\n";
    image.stamp(190,140,700,300,8,.65f,.5f,false,233,466,0,2,{1,0,0});
    start=Clock::now();audio=cache.render(image);
    std::cout<<"Small edit render: "<<std::chrono::duration<double,std::milli>(Clock::now()-start).count()<<" ms ("<<audio.size()<<" samples)\n";
    MagnitudeCache analysis;
    auto pcm=std::make_shared<std::vector<float>>(audio);start=Clock::now();analysis.analyze(pcm);
    std::cout<<"Full spectrogram analysis: "<<std::chrono::duration<double,std::milli>(Clock::now()-start).count()<<" ms; "<<analysis.transformedColumns()<<" FFT windows\n";
    pcm=std::make_shared<std::vector<float>>(*pcm);(*pcm)[Spectrogram::sampleRate]+=.01f;
    start=Clock::now();analysis.analyze(pcm);
    std::cout<<"Local spectrogram edit: "<<std::chrono::duration<double,std::milli>(Clock::now()-start).count()<<" ms; "<<analysis.transformedColumns()<<" FFT windows\n";
    for(bool spectrum:{false,true}) {
        auto erased=image;if(spectrum) erased.setSpectralMode(true);
        float bottom=spectrum?0:233,top=spectrum?200:466;
        auto before=erased.energy;auto eraseStart=Clock::now();
        for(int i=0;i<100;++i) erased.stamp(190,140,700,300,24,.65f,.3f,true,bottom,top,0,2);
        size_t changed=0;for(size_t i=0;i<before.size();++i) changed+=before[i]!=erased.energy[i];
        std::cout<<(spectrum?"Spectrum":"Notes")<<" erase: "<<std::chrono::duration<double,std::milli>(Clock::now()-eraseStart).count()/100<<" ms/stamp; "<<changed<<" changed cells after 100 low-pressure passes\n";
    }
}
