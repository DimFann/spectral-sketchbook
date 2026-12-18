#include "Spectrogram.h"
#include "SynthesisCache.h"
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
}
