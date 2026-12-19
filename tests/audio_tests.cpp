#include "AudioEngine.h"
#include "SoundPalette.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <fstream>
#include <chrono>

using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
template<class Predicate> void until(Predicate done,const char* message) {
    Uint64 start=SDL_GetTicks();
    while(!done() && SDL_GetTicks()-start<4000) SDL_Delay(2);
    check(done(),message);
}
int main() {
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");
    check(SDL_Init(SDL_INIT_AUDIO),"SDL dummy audio init failed");
    {
        AudioEngine audio;check(audio.available(),"Could not open audio stream");
        Spectrogram image;
        for(int x=0;x<Spectrogram::columns;++x) image.energy[int(Spectrogram::rowForMidi(69))*Spectrogram::columns+x]=.4f;
        audio.loop=true;
        audio.requestRender(image);
        until([&]{return audio.renderedCount()>0 && !audio.rendering;},"First render did not publish");
        audio.toggle();
        unsigned initial=audio.renderedCount();
        // Sustain a backlog while playback runs, as a long active stroke would.
        std::fill(image.energy.begin(),image.energy.end(),.01f);
        Uint64 start=SDL_GetTicks();
        while(SDL_GetTicks()-start<4000 && (SDL_GetTicks()-start<350 || audio.renderedCount()==initial)) {audio.requestRender(image);SDL_Delay(2);}
        check(audio.renderedCount()>initial,"Continuous edits starved live audio publication");
        audio.gain=.1f;
        until([&]{return !audio.rendering;},"Final edit did not finish rendering");
        until([&]{return audio.position()>.05f;},"Playback did not advance while editing");
        check(audio.playing && audio.gain==.1f,"Editing or volume changes stopped playback");
        audio.gain=.85f;SDL_Delay(30);
        check(audio.playing && audio.gain==.85f,"Live volume adjustment failed");
        audio.seek(1.99f);SDL_Delay(80);check(audio.playing,"Loop stopped during live editing");
        audio.toggle();check(!audio.playing,"Pause failed after live editing");
        image.clear();image.resizeWidth(int(3*Spectrogram::columnsPerSecond)+2);image.lengthSamples=3*Spectrogram::sampleRate;
        for(int x=0;x<image.width;++x) image.energy[int(Spectrogram::rowForMidi(69))*image.width+x]=.1f;
        audio.requestRender(image);until([&]{return !audio.rendering;},"Extended audio did not render");
        check(audio.duration()==3,"Playback retained the obsolete two-second duration");
        audio.loop=false;audio.seek(2.95f);audio.toggle();
        until([&]{return !audio.playing;},"Playback did not stop at the last sample");
        check(std::abs(audio.position()-3)<.001f,"Playback stopped before the extended clip ended");
        image.truncateAfter(100);audio.requestRender(image);
        until([&]{return !audio.rendering;},"Shorter audio did not render");
        audio.seek(0);audio.toggle();SDL_Delay(30);
        image.truncateAfter(0);audio.requestRender(image);
        until([&]{return !audio.rendering;},"Empty audio did not render");
        audio.loop=true;audio.toggle();SDL_Delay(30);
        check(!audio.playing && audio.duration()==0,"Empty clip must stop safely even with Loop enabled");
        Spectrogram obsolete;std::fill(obsolete.energy.begin(),obsolete.energy.end(),.01f);
        audio.requestRender(obsolete);SDL_Delay(5);
        audio.installImport(std::vector<float>(100,.1f));SDL_Delay(150);
        check(std::abs(audio.duration()-100.0f/Spectrogram::sampleRate)<.000001f && !audio.rendering,
              "An obsolete background render overwrote installed imported audio");
        Spectrogram preserved;preserved.lengthSamples=24000;
        preserved.stamp(40,100,400,300,3,0,.4f,false,233,466,0,2,{0,1,0},12345);
        audio.gain=.63f;audio.requestRender(preserved);until([&]{return !audio.rendering;},"Pre-conversion audio did not render");
        auto exact=*audio.samples();
        auto directory=std::filesystem::temp_directory_path()/("sketchbook-mode-exports-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directory(directory);auto log=directory/"log.wav",linear=directory/"linear.wav";
        check(audio.exportWav(log),"Pre-conversion WAV export failed");
        preserved.setSpectralMode(true);audio.requestRender(preserved);until([&]{return !audio.rendering;},"Converted audio did not render");
        check(*audio.samples()==exact && audio.exportWav(linear),"Mode switch must preserve published playback samples");
        auto bytes=[](const std::filesystem::path& path) {std::ifstream in(path,std::ios::binary);return std::string((std::istreambuf_iterator<char>(in)),{});};
        check(bytes(log)==bytes(linear),"Logarithmic and Linear WAV exports must be byte-identical after conversion");
        preserved.setSpectralMode(false);audio.requestRender(preserved);until([&]{return !audio.rendering;},"Round-trip audio did not render");
        check(*audio.samples()==exact,"Round-trip mode switch must preserve published playback samples");
        Spectrogram stereo;stereo.lengthSamples=12000;
        stereo.stamp(100,100,400,400,12,0,.7f,false,0,Spectrogram::rows-1,0,.25f,pickerWave(0,1));
        audio.requestRender(stereo);until([&]{return !audio.rendering;},"Stereo paint did not render");
        auto channels=audio.stereoSamples();bool rightSignal=false;
        check(channels->size()==24000 && audio.duration()==.25f,"Stereo duration must count frames rather than interleaved samples");
        for(size_t i=0;i<channels->size();i+=2) {check((*channels)[i]==0,"Hard-right paint leaked into left playback channel");rightSignal|=(*channels)[i+1]!=0;}
        check(rightSignal && audio.exportWav(linear),"Stereo paint or export is silent");
        auto stereoBytes=bytes(linear);
        check(stereoBytes.size()==44+12000*4 && stereoBytes[22]==2 && stereoBytes[32]==4,"WAV must contain two channels and four bytes per PCM16 frame");
        std::filesystem::remove(log);std::filesystem::remove(linear);std::filesystem::remove(directory);
        Spectrogram painted;
        for(int x=0;x<80;++x) painted.energy[int(Spectrogram::rowForMidi(69))*painted.width+x]=.5f;
        audio.requestRender(painted);until([&]{return !audio.rendering;},"Painted content did not render");
        check(audio.duration()==2 && audio.contentDuration()<.43f && audio.contentDuration()>.40f,
              "Loop endpoint must use audible content rather than the allocated two-second clip");
        audio.loop=true;audio.toggle();audio.seek(.35f);
        for(int x=40;x<painted.width;++x) painted.energy[int(Spectrogram::rowForMidi(69))*painted.width+x]=0;
        audio.requestRender(painted);until([&]{return !audio.rendering;},"Erased tail did not render");
        SDL_Delay(80);
        check(audio.playing && audio.contentDuration()>.20f && audio.contentDuration()<.22f &&
              audio.position()<audio.contentDuration(),"Playback did not loop at the erased content's new end");
        float endpoint=audio.contentDuration();audio.gain=0;SDL_Delay(10);
        check(audio.contentDuration()==endpoint,"Master volume must not delete content or change loop bounds");
        painted.clear();audio.requestRender(painted);until([&]{return !audio.rendering;},"Empty content did not render");SDL_Delay(30);
        check(audio.contentDuration()==0 && !audio.playing,"Erasing all content must stop safely without looping empty space");
    }
    SDL_Quit();std::cout<<"Audio checks passed: continuous publication, playing while editing, volume, loop, pause.\n";
}
