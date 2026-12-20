#include "AudioEngine.h"
#include "AudioFiles.h"
#include "GridProjectIO.h"
#include "SynthesisCache.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <cstdlib>
#include <cmath>
#include <fstream>
#include <future>
#include <array>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
std::string utf8(const std::filesystem::path& path) {auto b=path.u8string();return {b.begin(),b.end()};}
int main(int argc,char** argv) {
#ifdef _WIN32
    if(argc>1 && std::string(argv[1])=="--dialogs") {
        check(SDL_Init(SDL_INIT_VIDEO),"SDL video init failed");
        SDL_Window* window=SDL_CreateWindow("Spectral Sketchbook picker test",320,200,SDL_WINDOW_HIDDEN);
        FilePicker picker;
        for(auto action:{FileAction::ExportWav,FileAction::ExportMp3,FileAction::Import,FileAction::SaveProject,FileAction::OpenProject,FileAction::DumpSampleValues}) {
            picker.show(window,action);Uint64 start=SDL_GetTicks();bool sawDialog=false;
            std::optional<FileChoice> result;
            while(!result && SDL_GetTicks()-start<10000) {
                SDL_Event event;while(SDL_PollEvent(&event)) {}
                if(SDL_GetTicks()-start>400) EnumWindows([](HWND handle,LPARAM data)->BOOL {
                    DWORD owner=0;GetWindowThreadProcessId(handle,&owner);
                    wchar_t name[80]{};GetClassNameW(handle,name,80);
                    if(owner==GetCurrentProcessId() && IsWindowVisible(handle) && std::wstring(name)==L"#32770") {
                        *reinterpret_cast<bool*>(data)=true;PostMessageW(handle,WM_COMMAND,IDCANCEL,0);
                    }
                    return TRUE;
                },reinterpret_cast<LPARAM>(&sawDialog));
                result=picker.poll();SDL_Delay(5);
            }
            check(sawDialog && result && result->path.empty() && result->error.empty(),"Native picker did not open/cancel cleanly");
        }
        SDL_DestroyWindow(window);SDL_Quit();std::cout<<"Native Windows audio/project save and open dialogs passed.\n";return 0;
    }
#endif
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");check(SDL_Init(SDL_INIT_AUDIO),"SDL init failed");
    check(isAudioImportPath("sample.WAV") && isAudioImportPath("path with spaces/music.Mp3"),"Drop import must accept case-insensitive audio extensions");
    check(!isAudioImportPath("sample.txt") && !isAudioImportPath("no-extension") && !importAudio("sample.txt").image,"Unsupported drops must fail without decoding");
    auto folder=std::filesystem::temp_directory_path()/("drawdaw-file-test-"+std::to_string(SDL_GetTicksNS()));
    std::filesystem::create_directory(folder);
    auto wave=folder/std::filesystem::path(u8"tone \u00e9.wav"),mp3=folder/std::filesystem::path(u8"tone \u00e9.mp3");
    {
        AudioEngine audio;Spectrogram image;image.lengthSamples=22050;image.resizeWidth(98);
        for(int x=0;x<image.width;++x) image.energy[int(Spectrogram::rowForMidi(69))*image.width+x]=.4f;
        audio.requestRender(image);
        Uint64 start=SDL_GetTicks();while(audio.rendering && SDL_GetTicks()-start<4000) SDL_Delay(2);
        check(!audio.rendering && audio.exportWav(wave),"Could not export Unicode WAV path");
        auto completed=std::make_shared<ImportControl>();
        auto imported=importAudio(utf8(wave),completed);
        check(imported.image && imported.image->lengthSamples==22050,"Native WAV import must preserve duration and support Unicode paths");
        check(completed->progress==1 && completed->phase==ImportPhase::Complete && imported.audio.size()==22050,"Import must finish analysis and render before publishing completion");
        Spectrogram retained;retained.lengthSamples=22050;
        retained.stampProject(.1f,float(retained.rowForHz(220)),.04f,2,0,.5f,false,{},4);
        retained.setDrawingMode(2);
        retained.stamp(100,300,1000,700,3,0,.5f,false,0,699,0,.45f,WaveMix{1,0,0,.2f,.8f,0},1234);
        auto project=folder/"prepared-cache.ssk";std::string projectError;
        check(saveProject(project,retained,projectError),"Could not save prepared-cache project");
        auto openControl=std::make_shared<ImportControl>();auto opened=openProjectAudio(utf8(project),openControl);
        check(opened.image && opened.caches && openControl->phase==ImportPhase::Complete,"Project open must prepare cancellable stereo synthesis caches");
        check(opened.caches->left.render(*opened.image)==opened.audio && opened.caches->left.lastWork().toneSamples==0 && opened.caches->left.lastWork().retainedSamples==0,
              "Opening a project must retain its completed audio work for the first stroke");
        auto firstEdit=*opened.image;firstEdit.stamp(110,300,1000,700,3,0,.7f,false,0,699,0,.45f,WaveMix{0,1,0,.8f,.2f,0},5678);
        audio.installImport(std::move(opened.audio),std::move(opened.rightAudio),std::move(opened.caches));
        audio.requestRender(firstEdit);start=SDL_GetTicks();while(audio.rendering && SDL_GetTicks()-start<4000) SDL_Delay(2);
        check(!audio.rendering,"The first stroke after project open must publish through the prepared cache");
        auto expected=synthesize(firstEdit,nullptr,-1),expectedRight=synthesize(firstEdit,nullptr,1);
        auto actual=audio.samples();
        check(actual->size()==expected.size(),"Prepared-cache playback length differs");
        for(size_t i=0;i<expected.size();++i) check(std::abs((*actual)[i]-(expected[i]+expectedRight[i])*.5f)<.000003f,"Prepared caches must preserve first-edit stereo sound");
        auto cancelledOpen=std::make_shared<ImportControl>();cancelledOpen->cancelRequested=true;
        auto stoppedOpen=openProjectAudio(utf8(project),cancelledOpen);
        check(stoppedOpen.cancelled && !stoppedOpen.caches,"Cancelled project open must not publish prepared caches");
        std::filesystem::remove(project);
        auto cancelled=std::make_shared<ImportControl>();cancelled->cancelRequested=true;
        auto stopped=importAudio(utf8(wave),cancelled);
        check(stopped.cancelled && !stopped.image && stopped.audio.empty(),"Cancelled import must never publish data");
        auto longWave=folder/"cancel-test.wav";
        {std::ifstream in(wave,std::ios::binary);std::array<char,44> header{};in.read(header.data(),44);
        std::vector<char> data((std::istreambuf_iterator<char>(in)),{});
        auto u32=[&](int offset,uint32_t value) {for(int i=0;i<4;++i) header[offset+i]=char(value>>(8*i));};
        u32(4,uint32_t(data.size()*60+36));u32(40,uint32_t(data.size()*60));
        std::ofstream out(longWave,std::ios::binary);out.write(header.data(),44);
        for(int i=0;i<60;++i) out.write(data.data(),std::streamsize(data.size()));}
        // Pristine imports now copy source PCM immediately during rendering;
        // do not assume that fast stage will last long enough to poll externally.
        for(auto phase:{ImportPhase::Analyzing}) {
            auto control=std::make_shared<ImportControl>();
            auto job=std::async(std::launch::async,importAudio,utf8(longWave),control);
            Uint64 began=SDL_GetTicks();
            while(control->phase!=phase && job.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready && SDL_GetTicks()-began<10000) SDL_Delay(1);
            check(control->phase==phase,"Import did not report its processing stage");
            check(control->progress>=.25f && control->progress<=1,"Reported import progress is invalid");
            control->cancelRequested=true;
            check(job.wait_for(std::chrono::seconds(2))==std::future_status::ready,"Import did not stop promptly after cancellation");
            auto result=job.get();check(result.cancelled && !result.image && result.audio.empty(),"Cancelled processing must discard partial results");
        }
        std::filesystem::remove(longWave);
        check(!importAudio(utf8(folder/"missing.wav")).image,"Missing input must fail cleanly");
        auto input=utf8(wave),output=utf8(mp3);
        const char* args[]={"ffmpeg","-nostdin","-v","error","-y","-i",input.c_str(),"-b:a","320k",output.c_str(),nullptr};
        SDL_Process* encoder=SDL_CreateProcess(args,false);
        if(encoder) {
            int code=-1;check(SDL_WaitProcess(encoder,true,&code) && code==0,"FFmpeg MP3 export failed");SDL_DestroyProcess(encoder);
            auto decoded=importAudio(output);
            check(decoded.image && std::abs(decoded.image->lengthSamples-22050)<576,"MP3 import must decode the selected file and retain its length");
            auto control=std::make_shared<ImportControl>();auto job=std::async(std::launch::async,importAudio,output,control);
            Uint64 began=SDL_GetTicks();while(control->phase==ImportPhase::Reading && SDL_GetTicks()-began<1000) SDL_Delay(1);
            control->cancelRequested=true;
            check(job.wait_for(std::chrono::seconds(2))==std::future_status::ready && job.get().cancelled,"MP3 decoder cancellation failed");
            std::filesystem::remove(mp3);
        } else std::cout<<"FFmpeg absent; MP3 round-trip skipped.\n";
    }
    std::filesystem::remove(wave);std::filesystem::remove(folder);SDL_Quit();
    std::cout<<"File checks passed: native WAV, Unicode paths, decode errors, available MP3 round-trip.\n";
}
