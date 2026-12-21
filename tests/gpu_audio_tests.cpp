#include "AudioCompute.h"
#include "Fft.h"
#include "Spectrogram.h"
#include "SynthesisCache.h"
#include "SpectralImport.h"
#include "Instrument.h"
#include "ImportedSynthesis.h"
#include "ProjectIO.h"
#include "LassoEdit.h"
#include <filesystem>
#include <chrono>
#include <iostream>
#include <cstdlib>
using namespace drawdaw;
void check(bool value,const char* why) {if(!value) {std::cerr<<why<<'\n';std::exit(1);}}
float error(std::span<const float> a,std::span<const float> b) {check(a.size()==b.size(),"length mismatch");float e=0;for(size_t i=0;i<a.size();++i) {check(std::isfinite(a[i]),"nonfinite output");e=std::max(e,std::abs(a[i]-b[i]));}return e;}
int main(int argc,char** argv) {
    setAudioBackend(AudioBackend::Automatic);check(waitForAudioBackend(60000),"discovery timed out");
    auto status=audioBackendStatus();
    for(int i=1;i<argc;++i) {auto requested=std::string(argv[i]);auto backend=requested=="cuda"?AudioBackend::CUDA:requested=="hip"?AudioBackend::HIP:AudioBackend::OpenCL;bool available=false;for(const auto& d:status.devices) if(d.backend==backend) available=d.available;check(available,"Required GPU backend unavailable");}
    for(const auto& device:status.devices) {
        std::cout<<audioBackendName(device.backend)<<": "<<device.name<<" "<<device.detail<<'\n';if(!device.available) continue;
        std::vector<std::complex<float>> input(8192*4);for(size_t i=0;i<input.size();++i) input[i]={float(std::sin(i*.13)),float(std::cos(i*.019))};
        auto expected=input;setAudioBackend(AudioBackend::CPU);for(int i=0;i<4;++i) {std::vector<std::complex<float>> frame(input.begin()+i*8192,input.begin()+(i+1)*8192);fft(frame);std::copy(frame.begin(),frame.end(),expected.begin()+i*8192);}
        setAudioBackend(device.backend);check(gpuFftBatch(input,8192,false),"GPU FFT did not dispatch");float e=0;for(size_t i=0;i<input.size();++i) e=std::max(e,std::abs(input[i]-expected[i]));std::cout<<"FFT error "<<e<<'\n';check(e<.003f,"FFT mismatch");
        for(auto wave:{WaveMix{0,0,1,0,0,0},WaveMix{1,0,0,0,0,0},WaveMix{0,1,0,0,0,0},WaveMix{0,0,0,0,0,1},WaveMix{.25f,.25f,.25f,.612162948f,.387837052f,.25f}}) for(int phase:{0,1,2}) {
            Spectrogram image;image.lengthSamples=24000;image.resizeWidth(100);image.phaseSeed=phase==1?717:0;
            for(int i=0;i<16;++i) for(double hz:{110.0,1414.21356,7000.0}) image.stampProject(.025f+i*.025f,float(image.rowForHz(hz)),.02f,2,.8f,.8f,false,wave,phase==2?uint32_t(i%2?661:4321):0);
            setAudioBackend(AudioBackend::CPU);auto cpu=synthesize(image,nullptr,-1);setAudioBackend(device.backend);auto before=audioComputeStats();auto actual=synthesize(image,nullptr,-1);check(audioComputeStats().notes>before.notes,"GPU Notes did not dispatch");auto diff=error(cpu,actual);std::cout<<"Notes error "<<diff<<'\n';check(diff<.00001f,"Notes mismatch");
            SynthesisCache cache(-1);check(error(cache.render(image),actual)==0,"cold cache mismatch");image.stampProject(.2f,float(image.rowForHz(1414)),.01f,2,.4f,1,true,{},0);check(error(cache.render(image),synthesize(image,nullptr,-1))<.000003f,"incremental mismatch");
        }
        for(int preset=0;preset<instrumentCount;++preset) {
            auto settings=InstrumentSettings::defaults(preset);settings.drive=.3f;
            std::vector<InstrumentPoint> path{{.01,220,.7f},{.07,440,1},{.12,550,.5f}};auto wave=instrumentDefaultWave(preset);
            if(preset==int(InstrumentKind::Grand)) {
                path={{.01,49,.7f},{.07,60,1},{.12,98,.5f}};
                settings.micSide=1;settings.roomMix=.3f;
            }
            if(preset==int(InstrumentKind::CoupledGrand)) {
                path={{.01,1700,.7f},{.07,1800,1},{.12,1900,.5f}};
                settings.click=.3f;
            }
            setAudioBackend(AudioBackend::CPU);auto cpu=renderInstrumentVoice(path,settings,wave,9182);
            setAudioBackend(device.backend);auto before=audioComputeStats();auto actual=renderInstrumentVoice(path,settings,wave,9182);check(audioComputeStats().instrument>before.instrument,"GPU instrument did not dispatch");
            float diff=error(actual.samples,cpu.samples);if(!cpu.side.empty()) diff=std::max(diff,error(actual.side,cpu.side));std::cout<<"Instrument "<<preset<<" error "<<diff<<'\n';check(diff<.00003f,"Instrument mismatch");
        }
        for(bool linear:{false,true}) {
            std::vector<float> pcm(16000);for(size_t i=0;i<pcm.size();++i) pcm[i]=float(.1*std::sin(i*.1)+.03*std::cos(i*.3));
            setAudioBackend(AudioBackend::CPU);auto cpu=analyzeMagnitude(pcm,nullptr,linear);setAudioBackend(device.backend);auto before=audioComputeStats();auto actual=analyzeMagnitude(pcm,nullptr,linear);check(audioComputeStats().analysis>before.analysis,"GPU analysis did not dispatch");float diff=0;for(size_t i=0;i<cpu.energy.size();++i) diff=std::max(diff,std::abs(cpu.energy[i]-actual.energy[i]));std::cout<<"Analysis error "<<diff<<'\n';check(diff<.0001f,"Analysis mismatch");
        }
        Spectrogram spectrum;spectrum.setSpectralMode(true);spectrum.lengthSamples=24000;spectrum.resizeWidth(100);
        for(int i=0;i<16;++i) spectrum.stampProject(.025f+i*.025f,float(spectrum.rowForHz(1414)),.02f,3,.8f,.8f,false,{0,0,1,.3f,.7f,0},717);
        setAudioBackend(AudioBackend::CPU);auto spectrumCpu=synthesize(spectrum,nullptr,1);setAudioBackend(device.backend);auto before=audioComputeStats();auto spectrumGpu=synthesize(spectrum,nullptr,1);check(audioComputeStats().spectrum>before.spectrum,"GPU Spectrum did not dispatch");std::cout<<"Spectrum error "<<error(spectrumCpu,spectrumGpu)<<'\n';check(error(spectrumCpu,spectrumGpu)<.000003f,"Spectrum mismatch");
        auto retained=spectrum;retained.setSpectralMode(false);auto original=synthesize(retained,nullptr,1);check(error(original,spectrumGpu)==0,"mode switch changed retained audio");
        retained.stampProject(.2f,float(retained.rowForHz(1414)),.09f,20,.7f,.8f,true,{},0);
        setAudioBackend(AudioBackend::CPU);auto filteredCpu=synthesize(retained,nullptr,1);setAudioBackend(device.backend);before=audioComputeStats();auto filteredGpu=synthesize(retained,nullptr,1);check(audioComputeStats().filter>before.filter,"GPU filter did not dispatch");std::cout<<"Filter error "<<error(filteredCpu,filteredGpu)<<'\n';check(error(filteredCpu,filteredGpu)<.00001f,"Filter mismatch");
        SynthesisCache filteredCache(1);filteredCache.render(retained);retained.stampProject(.3f,float(retained.rowForHz(1420)),.02f,3,.3f,1,true,{},0);check(error(filteredCache.render(retained),synthesize(retained,nullptr,1))<.00001f,"incremental filter mismatch");
        auto layers=spectrum;layers.layers.push_back(spectrum);layers.layerGain=.4f;layers.layers[0].layerGain=.3f;setAudioBackend(AudioBackend::CPU);auto mixCpu=synthesize(layers,nullptr,1);setAudioBackend(device.backend);before=audioComputeStats();auto mixGpu=synthesize(layers,nullptr,1);check(audioComputeStats().mix>before.mix,"GPU mix did not dispatch");check(error(mixCpu,mixGpu)<.000003f,"mix mismatch");
        for(bool spectral:{false,true}) for(int shift:{-24,48}) {
            auto region=std::make_shared<SelectionRegion>();region->spectral=spectral;region->points={{0,1},{.5,1},{.5,spectral?4000.0:900.0},{0,spectral?4000.0:900.0}};region->bounds();
            setAudioBackend(AudioBackend::CPU);auto retainedSource=analyzeAudio(spectrumCpu);retainedSource.setSpectralMode(spectral);auto move=prepareRegionMove(retainedSource,region);auto cpu=retainedSource;moveRegionSelection(cpu,move,0,shift);
            setAudioBackend(device.backend);before=audioComputeStats();auto gpu=retainedSource;moveRegionSelection(gpu,move,0,shift);check(audioComputeStats().transpose>before.transpose,"GPU transpose did not dispatch");float diff=error(*gpu.sourcePcm,*cpu.sourcePcm);std::cout<<"Transpose error "<<diff<<'\n';check(diff<.00005f,"Transpose mismatch");
        }
        std::vector<float> extreme;check(gpuTranspose(spectrumCpu,-1200,false,extreme,nullptr),"Extreme GPU transpose failed");for(auto v:extreme) check(std::isfinite(v),"Extreme transpose produced nonfinite audio");
        auto project=std::filesystem::temp_directory_path()/(std::string("gpu-audio-")+std::to_string(int(device.backend))+"-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".ssk");std::string saveError;check(saveProject(project,retained,saveError),"GPU project save failed");auto loaded=loadProject(project);check(bool(loaded.image),"GPU project load failed");check(error(synthesize(*loaded.image,nullptr,1),synthesize(retained,nullptr,1))<.00001f,"GPU save/reopen mismatch");std::filesystem::remove(project);
        SynthesisCache switching(1);setAudioBackend(AudioBackend::CPU);switching.render(spectrum);setAudioBackend(device.backend);before=audioComputeStats();check(error(switching.render(spectrum),spectrumGpu)<.000003f,"backend change retained a stale render");check(audioComputeStats().spectrum>before.spectrum,"backend change did not invalidate cache");
        ImportControl cancelled;cancelled.cancelRequested=true;bool stopped=false;try {analyzeMagnitude(spectrumCpu,&cancelled);}catch(const ImportCancelled&) {stopped=true;}check(stopped,"GPU analysis ignored cancellation");
        check(audioBackendStatus().resolved==device.backend,"GPU backend failed during tests");
    }
    setAudioBackend(AudioBackend::CPU);check(audioBackendStatus().resolved==AudioBackend::CPU,"CPU selection ignored");
    std::vector<std::complex<float>> untouched(8,{1,2});check(!gpuFftBatch(untouched,8,false),"CPU preference must bypass GPU");check(untouched==std::vector<std::complex<float>>(8,{1,2}),"CPU bypass mutated input");
    for(const auto& d:status.devices) if(!d.available) {setAudioBackend(d.backend);check(audioBackendStatus().resolved==AudioBackend::CPU,"Unavailable backend did not fall back");check(!gpuFftBatch(untouched,8,false),"Unavailable backend dispatched work");}
    setAudioBackend(AudioBackend::CPU);
}
