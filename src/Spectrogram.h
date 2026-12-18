#pragma once
#include <vector>
#include <memory>
#include <cmath>
#include "WaveMix.h"

namespace drawdaw {
// Quarter-semitone grid anchored just below 1 Hz; endpoints are clamped.
constexpr int pitchRowCount(int sampleRate) {
    int intervals=0;
    double hz=440.0 * 0.002256548236078659; // MIDI -36.5
    while(hz<sampleRate*.5) {hz*=1.0145453349375237;++intervals;}
    return intervals+1;
}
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
    static constexpr int columns = 384, sampleRate = 48000, rows = pitchRowCount(sampleRate);
    static constexpr double minFrequency=1.0, maxFrequency=sampleRate/2.0;
    static constexpr int sampleCount = 2 * sampleRate;
    static constexpr float minimumEnergy=1.0f/255.0f; // Below one display intensity step is deleted.
    static constexpr float columnsPerSecond=(columns-1)/2.0f;
    static constexpr float duration = 2.0f, lowMidi = -36.5f;
    static constexpr float rowForMidi(float midi) {return (midi-lowMidi)*4;}
    static constexpr float midiForRow(float row) {return lowMidi+row*.25f;}
    int width=columns, lengthSamples=sampleCount;
    std::vector<float> energy = std::vector<float>(columns * rows, 0.0f);
    // Empty means the original pure-sine canvas. Otherwise stores RGB densities.
    std::vector<WaveMix> timbre;
    // Immutable source and baseline are shared by history/worker snapshots.
    std::shared_ptr<const std::vector<float>> sourcePcm;
    std::shared_ptr<const SpectralReference> reference;
    int sourceOffset=0,sourceEnd=0; // Retained source range [offset, end), independent of clip growth.
    float at(int x, int y) const { return x>=0 && x<width?energy[y * width + x]:0.0f; }
    float sample(float column,int row) const;
    float paintedAt(int x,int row) const {return std::max(0.0f,at(x,row)-(sourcePcm && reference?reference->at(x,row):0));}
    WaveMix colorAt(int x,int row) const {return x>=0 && x<width?(timbre.empty()?WaveMix{0,0,paintedAt(x,row)}:timbre[size_t(row)*width+x]):WaveMix{0,0,0};}
    WaveMix blendColor(WaveMix existing,float previous,float next,float opacity,WaveMix paint,bool erase,int x,int row) const;
    WaveMix sampleColor(float column,int row) const;
    void enableColor();
    float seconds() const {return float(lengthSamples)/sampleRate;}
    void resizeWidth(int count);
    void truncateBefore(int sample);
    void truncateAfter(int sample);
    bool operator==(const Spectrogram&) const;
    static double frequency(double row);
    static double rowForFrequency(double hz);
    // Coordinates and radius are in screen pixels, giving a round brush at any size.
    void stamp(float x, float y, float width, float height, float radius,
               float softness, float pressure, bool erase,
               float bottomRow=0, float topRow=rows-1,
               float timeStart=0,float timeSpan=2,WaveMix paint={});
    void clear();
};
std::vector<float> synthesize(const Spectrogram& image,ImportControl* control=nullptr);
}
