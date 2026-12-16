#pragma once
#include <vector>
#include <memory>
#include <cmath>

namespace drawdaw {
struct ImportControl;
struct SpectralReference {
    int width=0;
    std::vector<float> energy;
    float at(int x,int row) const {return x>=0 && x<width?energy[size_t(row)*width+x]:0;}
    float sample(float column,int row) const {
        if(column<0 || column>=width) return 0;
        int x=int(column);return std::lerp(at(x,row),at(x+1,row),column-x);
    }
};
// Rows ascend in pitch; UI flips them so high notes appear at the top.
struct Spectrogram {
    static constexpr int columns = 384, rows = 398, sampleRate = 44100;
    static constexpr int sampleCount = 2 * sampleRate;
    static constexpr float minimumEnergy=1.0f/255.0f; // Below one display intensity step is deleted.
    static constexpr float columnsPerSecond=(columns-1)/2.0f;
    static constexpr float duration = 2.0f, lowMidi = 36.0f, highMidi = 135.076232f;
    int width=columns, lengthSamples=sampleCount;
    std::vector<float> energy = std::vector<float>(columns * rows, 0.0f);
    // Immutable source and baseline are shared by history/worker snapshots.
    std::shared_ptr<const std::vector<float>> sourcePcm;
    std::shared_ptr<const SpectralReference> reference;
    int sourceOffset=0,sourceEnd=0; // Retained source range [offset, end), independent of clip growth.
    float at(int x, int y) const { return x>=0 && x<width?energy[y * width + x]:0.0f; }
    float sample(float column,int row) const;
    float seconds() const {return float(lengthSamples)/sampleRate;}
    void resizeWidth(int count);
    void truncateBefore(int sample);
    void truncateAfter(int sample);
    bool operator==(const Spectrogram&) const = default;
    static double frequency(double row);
    // Coordinates and radius are in screen pixels, giving a round brush at any size.
    void stamp(float x, float y, float width, float height, float radius,
               float softness, float pressure, bool erase,
               float bottomRow=0, float topRow=rows-1,
               float timeStart=0,float timeSpan=2);
    void clear();
};
std::vector<float> synthesize(const Spectrogram& image,ImportControl* control=nullptr);
}
