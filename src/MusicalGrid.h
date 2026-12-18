#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <vector>

namespace drawdaw {
struct MusicalGrid {
    struct Meter {const char* label;int numerator,denominator;};
    static constexpr std::array<Meter,10> meters{{
        {"2/4",2,4},{"3/4",3,4},{"4/4",4,4},{"5/4",5,4},{"6/4",6,4},
        {"2/2",2,2},{"6/8",6,8},{"7/8",7,8},{"9/8",9,8},{"12/8",12,8}
    }};
    static constexpr float minTempo=20,maxTempo=300;
    float tempo=90;
    int meter=2;
    enum class Weight {Subdivision,Beat,Bar};
    struct Line {double seconds;Weight weight;long long bar;};
    double beatSeconds() const {return 60.0/tempo*4/meters[meter].denominator;}
    double barSeconds() const {return beatSeconds()*meters[meter].numerator;}
    std::vector<Line> lines(double start,double span,float pixels) const {
        std::vector<Line> result;
        if(span<=0 || pixels<=0) return result;
        double step=beatSeconds()/4;
        auto first=std::max(0LL,static_cast<long long>(std::ceil(start/step-1e-7)));
        auto last=static_cast<long long>(std::floor((start+span)/step+1e-7));
        int barTicks=meters[meter].numerator*4;
        for(auto tick=first;tick<=last;++tick) {
            auto weight=tick%barTicks==0?Weight::Bar:tick%4==0?Weight::Beat:Weight::Subdivision;
            // Keep the grid legible as the time view compresses.
            if(weight==Weight::Subdivision && pixels/span*step<7) continue;
            if(weight==Weight::Beat && pixels/span*beatSeconds()<12) continue;
            result.push_back({tick*step,weight,tick/barTicks+1});
        }
        return result;
    }
};
}
