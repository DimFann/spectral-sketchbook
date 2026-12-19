#pragma once
#include "Spectrogram.h"
#include <SDL3/SDL.h>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include "ImportControl.h"
namespace drawdaw {
enum class FileAction {Import,ExportWav,ExportMp3,OpenProject,SaveProject,DumpSampleValues};
struct FileChoice {FileAction action;std::string path,error;};
class FilePicker {
public:
    void show(SDL_Window* window,FileAction action);
    std::optional<FileChoice> poll();
    bool busy() const;
private:
    struct State {std::mutex mutex;bool open=false;std::optional<FileChoice> choice;};
    std::shared_ptr<State> state=std::make_shared<State>();
    struct Request {std::shared_ptr<State> state;FileAction action;};
    static void SDLCALL chosen(void*,const char* const*,int);
};
struct StereoSynthesisCache;
struct ImportResult {std::optional<Spectrogram> image;std::string error;std::vector<float> audio;bool cancelled=false;std::vector<float> rightAudio;std::shared_ptr<StereoSynthesisCache> caches;};
ImportResult importAudio(const std::string& path,std::shared_ptr<ImportControl> control={});
ImportResult openProjectAudio(const std::string& path,std::shared_ptr<ImportControl> control);
bool isAudioImportPath(const std::string& path);
}
