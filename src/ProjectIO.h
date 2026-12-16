#pragma once
#include "Spectrogram.h"
#include "ImportControl.h"
#include <filesystem>
#include <optional>
#include <string>
namespace drawdaw {
struct ProjectResult {std::optional<Spectrogram> image;std::string error;bool cancelled=false;};
bool saveProject(const std::filesystem::path&,const Spectrogram&,std::string& error);
ProjectResult loadProject(const std::filesystem::path&,ImportControl* control=nullptr);
bool isProjectPath(const std::string& path);
}
