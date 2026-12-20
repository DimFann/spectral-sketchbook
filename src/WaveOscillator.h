#pragma once
#include "WaveMix.h"
#include "Spectrogram.h"
#include <array>
#include <numbers>

namespace drawdaw {
// Harmonic-limited periodic tables. Selecting the lower harmonic limit keeps
// every stored partial below Nyquist, including high-pitched square/saw waves.
class WaveOscillator {
    static constexpr int size=2048,levels=9;
    using Table=std::array<float,size>;
    std::array<std::array<Table,3>,levels> tables{};
    WaveOscillator() {
        for(int level=0;level<levels;++level) {
            int harmonics=1<<level;
            for(int i=0;i<size;++i) {
                double phase=2*std::numbers::pi*i/size;
                double saw=0,square=0,triangle=0;
                for(int n=1;n<=harmonics;++n) {
                    double s=std::sin(n*phase);
                    saw+=s/n;
                    if(n%2) {square+=s/n;triangle+=((n%4==1)?1:-1)*s/(n*n);}
                }
                tables[level][0][i]=float(saw);tables[level][1][i]=float(square);tables[level][2][i]=float(triangle);
            }
            for(auto& table:tables[level]) {
                double power=0;for(float value:table) power+=double(value)*value;
                float gain=float(std::sqrt(.5*size/power));
                for(auto& value:table) value*=gain;
            }
        }
    }
    static float lookup(const Table& table,float phase) {
        float position=phase*size;int i=int(position);
        return std::lerp(table[i%size],table[(i+1)%size],position-i);
    }
public:
    std::vector<float> exportTables() const {
        std::vector<float> result;result.reserve(levels*3*size);
        for(const auto& level:tables) for(const auto& table:level) result.insert(result.end(),table.begin(),table.end());
        return result;
    }
    static const WaveOscillator& instance() {static const WaveOscillator bank;return bank;}
    static int levelFor(double frequency,double sampleRate=Spectrogram::sampleRate) {
        int level=0;
        while(level+1<levels && (1<<(level+1))*frequency<sampleRate*.5) ++level;
        return level;
    }
    float sample(WaveMix mix,float phase,float sine,int level) const {
        auto w=mix.weights();
        float value=w.sine*sine;
        if(w.saw>0) value+=w.saw*lookup(tables[level][0],phase);
        if(w.square>0) value+=w.square*lookup(tables[level][1],phase);
        if(w.triangle>0) value+=w.triangle*lookup(tables[level][2],phase);
        return value;
    }
};
}
