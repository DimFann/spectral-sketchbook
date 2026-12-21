#pragma once
#include "WaveMix.h"
#include <complex>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace drawdaw {
struct Spectrogram;struct ImportControl;struct InstrumentPoint;struct InstrumentSettings;
enum class AudioBackend {Automatic,CPU,OpenCL,CUDA,HIP};
struct AudioBackendDevice {AudioBackend backend;std::string name,detail;bool available=false;};
struct AudioBackendStatus {
    bool discovering=false;
    AudioBackend preferred=AudioBackend::CPU,resolved=AudioBackend::CPU;
    std::vector<AudioBackendDevice> devices;
    std::string error;
};
struct AudioComputeStats {uint64_t notes=0,spectrum=0,fft=0,analysis=0,filter=0,transpose=0,instrument=0,mix=0,fallbacks=0;};
const char* audioBackendName(AudioBackend);
void discoverAudioBackends();
void setAudioBackend(AudioBackend);
AudioBackend audioBackend();
uint64_t audioBackendRevision();
AudioBackendStatus audioBackendStatus();
AudioComputeStats audioComputeStats();
// Only tests/CLI workers wait for discovery. UI code polls the status snapshot.
bool waitForAudioBackend(unsigned timeoutMs=20000);
bool gpuNotes(const Spectrogram&,std::vector<float>& output,int first,bool retained,ImportControl*,int channel,bool finalize);
bool gpuSpectrum(const Spectrogram&,std::vector<float>& output,int first,bool retained,ImportControl*,int channel,bool finalize);
bool gpuFftBatch(std::span<std::complex<float>>,int size,bool inverse,ImportControl* =nullptr);
bool gpuAnalyze(std::span<const float>,Spectrogram&,std::span<const int> columns,ImportControl*);
bool gpuFilter(const Spectrogram&,bool filtered,int channel,int first,int last,std::vector<float>&,ImportControl*);
bool gpuTranspose(std::span<const float>,int shift,bool linear,std::vector<float>&,ImportControl*);
bool gpuInstrument(std::span<const InstrumentPoint>,const InstrumentSettings&,WaveMix,uint32_t seed,int offset,int count,std::vector<float>&,std::span<const float> strings);
struct AudioMixInput {std::span<const float> samples;float gain=1;};
bool gpuMix(std::span<const AudioMixInput>,int samples,std::vector<float>&,ImportControl* =nullptr);
bool gpuAddVoice(std::vector<float>& left,std::vector<float>& right,std::span<const float> voice,int offset,float pan);
}
