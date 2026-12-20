#include "GridProjectIO.h"
#include "SelectionEdit.h"
#include "SampleDump.h"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
int main() {
    auto folder=std::filesystem::temp_directory_path()/("retained-trim-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(folder);auto path=folder/"trim.ssk";
    for(int mode:{0,1,2}) {
        Spectrogram source;source.enableColor();
        int row=int(std::round(source.rowForHz(220)));
        for(int x=0;x<source.width;++x) {
            source.energy[size_t(row)*source.width+x]=.4f;
            source.timbre[size_t(row)*source.width+x]=WaveMix{.2f,0,.8f,.25f,.75f,0}.scaled(.4f);
        }
        source.setDrawingMode(mode==0?1:mode);if(mode==0) source.setDrawingMode(0);
        check(source.reference && !source.reference->colors.empty(),"Trim regression needs a colored retained source");
        auto shared=source.reference;
        auto verify=[&](const Spectrogram& image) {
            std::string error;check(saveGridProject(path,image,error),error.c_str());auto loaded=loadGridProject(path);
            check(loaded.image.has_value(),"Trimmed project must reopen");
            for(int channel:{-1,1}) check(synthesize(image,nullptr,channel)==synthesize(*loaded.image,nullptr,channel),"Save/reopen must retain trimmed stereo PCM exactly");
            check(source.reference==shared,"Trimming snapshots must not alter the original retained reference");
            if(image.reference && !image.reference->colors.empty()) {
                for(size_t i=0;i<image.reference->energy.size();++i) if(image.reference->energy[i]==0) {
                    auto color=image.reference->colors[i];
                    check(color.r==0 && color.g==0 && color.b==0 && color.left==0 && color.right==0 && color.triangleDensity<=0,"Silent padded reference cells must have zero density, including the last column");
                }
            }
        };
        for(int cut:{0,30001,48000,70001}) {auto trimmed=source;trimmed.truncateAfter(cut);verify(trimmed);}
        for(int cut:{1,4000,source.lengthSamples}) {auto trimmed=source;trimmed.truncateBefore(cut);verify(trimmed);}
        auto clip=copySelection(source,123,30001);verify(clip.layer);
        auto tail=source;tail.truncateAfter(30001);tail.truncateBefore(7000);verify(tail);
    }
    // Match the exact dump symptom: legal scalar values but an impossible
    // color/amplitude relationship, hidden by the old scalar-only diagnostic.
    Spectrogram invalid;invalid.width=4;invalid.lengthSamples=123;invalid.energy.reset(4,invalid.rowCount(),0);
    auto ref=std::make_shared<SpectralReference>();ref->width=4;ref->energy.resize(invalid.energy.size());ref->colors.resize(ref->energy.size(),WaveMix{0,0,0});ref->gray.resize(ref->energy.size());
    ref->colors[7]={0,0,1};invalid.reference=ref;invalid.sourcePcm=std::make_shared<const std::vector<float>>(123,.1f);invalid.sourceEnd=123;
    std::string error;check(!saveGridProject(path,invalid,error) && error=="Invalid retained canvas colors.","Bad padding fixture must reproduce this save error");
    auto diagnostic=folder/"diagnostic.txt";auto dumped=dumpSampleValues(diagnostic,invalid);
    check(dumped.success && dumped.invalidValues>0,"Dump must flag retained color/amplitude relationships even when scalar values are legal");
    std::ifstream file(diagnostic);std::string text((std::istreambuf_iterator<char>(file)),{});
    check(text.find("color_exceeds_amplitude")!=std::string::npos && text.find("row=1 column=3")!=std::string::npos,"Retained relationship diagnostics must identify the bad cell and reason");
    file.close();std::filesystem::remove(path);std::filesystem::remove(diagnostic);std::filesystem::remove(folder);
    std::cout<<"Retained trim checks passed: tail padding, empty head/tail, selection crops, stereo project round trips and cross-field diagnostics.\n";
}
