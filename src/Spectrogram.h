#pragma once
#include <vector>
#include <memory>
#include <cmath>
#include <cstdint>
#include <atomic>
#include <string>
#include "WaveMix.h"
#include "PagedGrid.h"
#include "StrokeDocument.h"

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
    // Converted paint keeps its canvas colors independently of retained audio.
    // Empty means a conventional neutral-gray imported source.
    std::vector<WaveMix> colors;
    std::vector<float> gray;
    float at(int x,int row) const {return x>=0 && x<width?energy[size_t(row)*width+x]:0;}
    float sample(float column,int row) const {
        if(column<0 || column>=width) return 0;
        int x=int(column);return std::lerp(at(x,row),at(x+1,row),column-x);
    }
    WaveMix colorAt(int x,int row) const {return colors.empty() || x<0 || x>=width?WaveMix{0,0,0}:colors[size_t(row)*width+x];}
    WaveMix sampleColor(float column,int row) const {
        if(column<0 || column>=width) return {0,0,0};
        int x=int(column);return WaveMix::interpolate(colorAt(x,row),colorAt(x+1,row),column-x);
    }
    float grayAt(int x,int row) const {return x<0 || x>=width?0:gray.empty()?at(x,row):gray[size_t(row)*width+x];}
    float sampleGray(float column,int row) const {
        if(column<0 || column>=width) return 0;
        int x=int(column);return std::lerp(grayAt(x,row),grayAt(x+1,row),column-x);
    }
};
// Rows ascend in pitch; UI flips them so high notes appear at the top.
struct Spectrogram {
    StrokeSource strokes;
    static constexpr int columns = 384, sampleRate = 48000, rows = pitchRowCount(sampleRate);
    static constexpr double minFrequency=1.0, maxFrequency=sampleRate/2.0;
    static constexpr int spectrumSize=8192,spectrumRows=spectrumSize/2+1;
    static constexpr double spectrumBinHz=double(sampleRate)/spectrumSize;
    static constexpr int sampleCount = 2 * sampleRate;
    static constexpr float minimumEnergy=1.0f/255.0f; // Below one display intensity step is deleted.
    static constexpr float columnsPerSecond=(columns-1)/2.0f;
    static constexpr float duration = 2.0f, lowMidi = -36.5f;
    static constexpr float rowForMidi(float midi) {return (midi-lowMidi)*4;}
    static constexpr float midiForRow(float row) {return lowMidi+row*.25f;}
    int width=columns, lengthSamples=sampleCount;
    // The root is layer zero; children are flat additional paint tracks.
    static constexpr int maxLayers=16;
    std::vector<Spectrogram> layers;
    int selectedLayer=0; // View state; not part of dirty comparison or file data.
    // Session identity survives history and renaming, independently of labels.
    static uint64_t newLayerIdentity() {static std::atomic<uint64_t> serial{0};return ++serial;}
    uint64_t layerIdentity=newLayerIdentity(); // Not serialized or compared as content.
    std::string layerName="Layer 1";
    float layerGain=1;
    bool muted=false;
    bool visible=true;
    bool spectralMode=false;
    bool instrumentMode=false;
    int drawingMode() const {return spectralMode?1:instrumentMode?2:0;}
    void setDrawingMode(int mode,ImportControl* control=nullptr);
    bool stampProject(float seconds,float row,float secondsRadius,float rowRadius,float soft,float pressure,bool erase,WaveMix paint,uint32_t seed);
    int rowCount() const {return spectralMode?spectrumRows:rows;}
    double rowFrequency(double row) const {return spectralMode?std::clamp(row,0.0,double(spectrumRows-1))*spectrumBinHz:frequency(row);}
    double rowForHz(double hz) const {return spectralMode?std::clamp(hz/spectrumBinHz,0.0,double(spectrumRows-1)):rowForFrequency(hz);}
    void setSpectralMode(bool enabled,ImportControl* control=nullptr);
    uint32_t phaseSeed=0; // Zero aligns rows; nonzero gives stable random phases.
    // Optional per-cell stroke seeds. Empty grids retain the legacy layer seed.
    PagedGrid<uint32_t> phaseSeeds;
    // Preserve the hash's original pitch row across frequency-grid conversions.
    PagedGrid<uint32_t> phaseRows;
    uint32_t seedAt(int x,int row) const {return phaseSeeds.empty() || x<0 || x>=width?phaseSeed:phaseSeeds[size_t(row)*width+x];}
    int phaseRowAt(int x,int row) const {return phaseRows.empty() || x<0 || x>=width?row:int(phaseRows[size_t(row)*width+x]);}
    double phaseAt(int x,int row) const {return rowPhase(phaseRowAt(x,row),seedAt(x,row));}
    Spectrogram& layer(int index) {return index<=0?*this:layers.at(size_t(index-1));}
    const Spectrogram& layer(int index) const {return index<=0?*this:layers.at(size_t(index-1));}
    Spectrogram& selected() {return layer(std::clamp(selectedLayer,0,int(layers.size())));}
    const Spectrogram& selected() const {return layer(std::clamp(selectedLayer,0,int(layers.size())));}
    int layerCount() const {return 1+int(layers.size());}
    bool hasStereo() const {
        if(sourceRightPcm) return true;
        for(auto c:timbre) if(c.left!=c.right) return true;
        for(const auto& layer:layers) if(layer.hasStereo()) return true;
        return false;
    }
    int mixedLength() const {int count=lengthSamples;for(const auto& l:layers) count=std::max(count,l.lengthSamples);return count;}
    static double rowPhase(int row,uint32_t seed) {
        if(!seed) return 0;
        uint32_t v=uint32_t(row)^seed;v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;v^=v>>16;
        return double(v)/4294967296.0;
    }
    PagedGrid<float> energy{columns,rows,0.0f};
    // Empty means the original pure-sine canvas. Otherwise stores RGB densities.
    PagedGrid<WaveMix> timbre;
    // Independent surviving retained audio. -1 infers legacy coverage from
    // energy/reference; explicit gains can only decrease while painting.
    PagedGrid<float> retainedGain;
    // Immutable source and baseline are shared by history/worker snapshots.
    std::shared_ptr<const std::vector<float>> sourcePcm;
    // Optional right channel. A missing right channel duplicates the mono source.
    std::shared_ptr<const std::vector<float>> sourceRightPcm;
    std::shared_ptr<const SpectralReference> reference;
    int sourceOffset=0,sourceEnd=0; // Retained source range [offset, end), independent of clip growth.
    float at(int x, int y) const { return x>=0 && x<width?energy[y * width + x]:0.0f; }
    float sample(float column,int row) const;
    float retainedAt(int x,int row) const {
        if(!sourcePcm || !reference || x<0 || x>=width) return 0;
        float base=reference->at(x,row);
        float gain=retainedGain.empty()?-1:retainedGain[size_t(row)*width+x];
        return gain<0?std::min(at(x,row),base):base*gain;
    }
    float sampleRetained(float column,int row) const {
        if(column<0 || column>=width) return 0;
        int x=int(column);return std::lerp(retainedAt(x,row),retainedAt(x+1,row),column-x);
    }
    static float retainedAfter(float before,float previous,float next,float opacity,bool erase) {
        if(erase && previous==next) return before;
        return erase?(previous>0?before*next/previous:0):std::min(before,std::max(0.0f,next-opacity));
    }
    float paintedAt(int x,int row) const {return std::max(0.0f,at(x,row)-retainedAt(x,row));}
    WaveMix colorAt(int x,int row) const {return x>=0 && x<width?((timbre.empty() || !timbre.has(size_t(row)*width+x))?WaveMix{0,0,paintedAt(x,row)}:timbre[size_t(row)*width+x]):WaveMix{0,0,0};}
    WaveMix blendColor(WaveMix existing,float previous,float next,float opacity,WaveMix paint,bool erase,int x,int row,float oldRetained=-1,float newRetained=-1) const;
    WaveMix sampleColor(float column,int row) const;
    void enableColor();
    float seconds() const {return float(mixedLength())/sampleRate;}
    void resizeWidth(int count);
    void truncateBefore(int sample);
    void truncateAfter(int sample);
    bool operator==(const Spectrogram&) const;
    bool sameSnapshot(const Spectrogram&) const;
    size_t retainedBytesComparedTo(const Spectrogram&) const;
    static double frequency(double row);
    static double rowForFrequency(double hz);
    // Coordinates and radius are in screen pixels, giving a round brush at any size.
    bool stamp(float x, float y, float width, float height, float radius,
               float softness, float pressure, bool erase,
               float bottomRow=0, float topRow=rows-1,
               float timeStart=0,float timeSpan=2,WaveMix paint={},uint32_t strokeSeed=0);
    void clear();
};
std::vector<float> synthesize(const Spectrogram& image,ImportControl* control=nullptr,int channel=0);
std::vector<float> synthesizeLayer(const Spectrogram& image,ImportControl* control=nullptr,int channel=0);
}
