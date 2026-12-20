#pragma once
#include "ProjectIO.h"
namespace drawdaw {
bool saveGridProject(const std::filesystem::path&,const Spectrogram&,std::string&);
ProjectResult loadGridProject(const std::filesystem::path&,ImportControl* =nullptr);
}
