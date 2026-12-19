#include "AudioFiles.h"
#include "SpectralImport.h"
#include "ProjectIO.h"
#include "SynthesisCache.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <climits>
#include <cctype>
#include <array>
#include <stdexcept>

namespace drawdaw {
bool isAudioImportPath(const std::string& path) {
    auto dot=path.find_last_of('.');if(dot==std::string::npos) return false;
    std::string extension=path.substr(dot);
    std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return char(std::tolower(c));});
    return extension==".wav" || extension==".mp3";
}
void FilePicker::show(SDL_Window* window,FileAction action) {
    {std::lock_guard lock(state->mutex);if(state->open) return;state->open=true;}
    auto* request=new Request{state,action};
    static const SDL_DialogFileFilter audio[]{ {"Audio (MP3, WAV)","mp3;wav"} };
    static const SDL_DialogFileFilter wav[]{ {"Wave audio","wav"} };
    static const SDL_DialogFileFilter mp3[]{ {"MP3 audio","mp3"} };
    static const SDL_DialogFileFilter project[]{ {"Spectral Sketchbook project","ssk"} };
    static const SDL_DialogFileFilter dump[]{ {"Sample values diagnostic text","txt"} };
    if(action==FileAction::Import) SDL_ShowOpenFileDialog(chosen,request,window,audio,1,nullptr,false);
    else if(action==FileAction::OpenProject) SDL_ShowOpenFileDialog(chosen,request,window,project,1,nullptr,false);
    else if(action==FileAction::SaveProject) SDL_ShowSaveFileDialog(chosen,request,window,project,1,"Untitled.ssk");
    else if(action==FileAction::DumpSampleValues) SDL_ShowSaveFileDialog(chosen,request,window,dump,1,"SampleValues.txt");
    else SDL_ShowSaveFileDialog(chosen,request,window,action==FileAction::ExportWav?wav:mp3,1,action==FileAction::ExportWav?"SpectralSketchbook.wav":"SpectralSketchbook.mp3");
}
void SDLCALL FilePicker::chosen(void* userdata,const char* const* files,int) {
    std::unique_ptr<Request> request(static_cast<Request*>(userdata));
    FileChoice result{request->action,{},{}};
    if(!files) result.error=SDL_GetError();
    else if(files[0]) result.path=files[0];
    std::lock_guard lock(request->state->mutex);
    request->state->choice=std::move(result);request->state->open=false;
}
std::optional<FileChoice> FilePicker::poll() {
    std::lock_guard lock(state->mutex);auto result=std::move(state->choice);state->choice.reset();return result;
}
bool FilePicker::busy() const {std::lock_guard lock(state->mutex);return state->open;}
namespace {
struct ReadContext {SDL_IOStream* file;ImportControl* control;Sint64 size;};
size_t SDLCALL readImport(void* userdata,void* ptr,size_t size,SDL_IOStatus* status) {
    auto& context=*static_cast<ReadContext*>(userdata);size_t done=0;
    while(done<size) {
        if(context.control->cancelRequested) {SDL_SetError("Import cancelled");*status=SDL_IO_STATUS_ERROR;break;}
        size_t n=SDL_ReadIO(context.file,static_cast<Uint8*>(ptr)+done,std::min(size-done,size_t(65536)));
        done+=n;
        if(context.size>0) context.control->report(.2f*float(SDL_TellIO(context.file))/context.size);
        if(!n) {*status=SDL_GetIOStatus(context.file);break;}
    }
    return done;
}
struct ProcessOwner {
    SDL_Process* process=nullptr;bool finished=false;
    ~ProcessOwner() {
        if(!process) return;
        if(!finished) {SDL_KillProcess(process,true);SDL_WaitProcess(process,true,nullptr);}
        SDL_DestroyProcess(process);
    }
};
}
ImportResult importAudio(const std::string& path,std::shared_ptr<ImportControl> control) {
    if(!control) control=std::make_shared<ImportControl>();
    try {
        control->checkpoint();
        if(!isAudioImportPath(path)) return {{},"Choose an MP3 or WAV audio file."};
        std::vector<float> pcm;
        std::string extension;
        auto dot=path.find_last_of('.');if(dot!=std::string::npos) extension=path.substr(dot);
        std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return char(std::tolower(c));});
        if(extension==".wav") {
            control->phase=ImportPhase::Reading;
            std::unique_ptr<SDL_IOStream,decltype(&SDL_CloseIO)> file(SDL_IOFromFile(path.c_str(),"rb"),SDL_CloseIO);
            if(!file) return {{},SDL_GetError()};
            ReadContext context{file.get(),control.get(),SDL_GetIOSize(file.get())};
            SDL_IOStreamInterface interface{};SDL_INIT_INTERFACE(&interface);
            interface.size=[](void* p)->Sint64{return SDL_GetIOSize(static_cast<ReadContext*>(p)->file);};
            interface.seek=[](void* p,Sint64 offset,SDL_IOWhence whence)->Sint64{return SDL_SeekIO(static_cast<ReadContext*>(p)->file,offset,whence);};
            interface.read=readImport;
            SDL_IOStream* input=SDL_OpenIO(&interface,&context);
            if(!input) return {{},SDL_GetError()};
            SDL_AudioSpec source{},destination{SDL_AUDIO_F32,1,Spectrogram::sampleRate};
            Uint8* data=nullptr;Uint32 size=0;
            bool loaded=SDL_LoadWAV_IO(input,true,&source,&data,&size);
            std::unique_ptr<Uint8,decltype(&SDL_free)> memory(data,SDL_free);
            control->checkpoint();if(!loaded) return {{},SDL_GetError()};
            std::unique_ptr<SDL_AudioStream,decltype(&SDL_DestroyAudioStream)> conversion(SDL_CreateAudioStream(&source,&destination),SDL_DestroyAudioStream);
            if(!conversion) return {{},SDL_GetError()};
            auto drain=[&] {
                std::array<float,4096> chunk{};
                for(;;) {
                    control->checkpoint();int n=SDL_GetAudioStreamData(conversion.get(),chunk.data(),int(sizeof(chunk)));
                    if(n<0) throw std::runtime_error(SDL_GetError());if(!n) break;
                    if(pcm.size()+n/sizeof(float)>INT_MAX) throw std::runtime_error("Audio is too long.");
                    pcm.insert(pcm.end(),chunk.begin(),chunk.begin()+n/sizeof(float));
                }
            };
            Uint32 frameBytes=SDL_AUDIO_BYTESIZE(source.format)*source.channels;
            if(!frameBytes) throw std::runtime_error("Invalid WAV audio format.");
            Uint32 chunkBytes=std::max(frameBytes,65536/frameBytes*frameBytes);
            for(Uint32 offset=0;offset<size;) {
                control->checkpoint();Uint32 n=std::min(chunkBytes,size-offset);
                if(!SDL_PutAudioStreamData(conversion.get(),data+offset,int(n))) throw std::runtime_error(SDL_GetError());
                offset+=n;drain();control->report(.2f+.05f*float(offset)/std::max(size,1u));
            }
            if(!SDL_FlushAudioStream(conversion.get())) throw std::runtime_error(SDL_GetError());drain();
        } else {
            control->phase=ImportPhase::Decoding;
            std::string sampleRate=std::to_string(Spectrogram::sampleRate);
            const char* args[]={"ffmpeg","-nostdin","-v","error","-i",path.c_str(),"-f","f32le","-ar",sampleRate.c_str(),"-ac","1","pipe:1",nullptr};
            ProcessOwner decoder{SDL_CreateProcess(args,true)};
            if(!decoder.process) return {{},"MP3 import requires FFmpeg on PATH."};
            SDL_IOStream* output=SDL_GetProcessOutput(decoder.process);
            if(!output) return {{},SDL_GetError()};
            std::vector<Uint8> bytes;std::array<Uint8,65536> chunk{};
            for(;;) {
                control->checkpoint();size_t n=SDL_ReadIO(output,chunk.data(),chunk.size());
                if(n) {
                    if((bytes.size()+n)/sizeof(float)>INT_MAX) throw std::runtime_error("Audio is too long.");
                    bytes.insert(bytes.end(),chunk.begin(),chunk.begin()+n);
                } else {
                    auto state=SDL_GetIOStatus(output);
                    if(state==SDL_IO_STATUS_EOF) break;
                    if(state==SDL_IO_STATUS_ERROR) throw std::runtime_error(SDL_GetError());
                    SDL_Delay(2);
                }
            }
            int code=0;
            while(!SDL_WaitProcess(decoder.process,false,&code)) {control->checkpoint();SDL_Delay(2);}
            decoder.finished=true;
            if(code || bytes.empty() || bytes.size()%sizeof(float)) return {{},"Could not decode audio with FFmpeg."};
            pcm.resize(bytes.size()/sizeof(float));std::memcpy(pcm.data(),bytes.data(),bytes.size());
        }
        control->checkpoint();control->report(.25f);
        if(pcm.empty()) return {{},"The audio file contains no samples."};
        auto image=analyzeAudio(pcm,control.get());auto audio=synthesize(image,control.get());control->checkpoint();
        return {std::move(image),{},std::move(audio)};
    } catch(const ImportCancelled&) {return {{},{},{},true};
    } catch(const std::exception& error) {return {{},error.what()};}
}
ImportResult openProjectAudio(const std::string& path,std::shared_ptr<ImportControl> control) {
    auto project=loadProject(std::filesystem::path(std::u8string(path.begin(),path.end())),control.get());
    if(project.cancelled) return {{},{},{},true};
    if(!project.image) return {{},project.error};
    try {
        auto caches=deferredShared<StereoSynthesisCache>();
        auto audio=caches->left.render(*project.image,control.get()),right=caches->right.render(*project.image,control.get());
        if(control) control->checkpoint();
        return {std::move(project.image),{},std::move(audio),false,std::move(right),std::move(caches)};
    } catch(const ImportCancelled&) {return {{},{},{},true};}
      catch(const std::exception& error) {return {{},error.what()};}
}
}
