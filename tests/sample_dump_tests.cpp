#include "SampleDump.h"
#include "GridProjectIO.h"
#include <bit>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
std::string read(const std::filesystem::path& path) {std::ifstream in(path,std::ios::binary);return {(std::istreambuf_iterator<char>(in)),{}};}
int main() {
    auto folder=std::filesystem::temp_directory_path()/("sample-dump-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(folder);
    Spectrogram image;image.width=4;image.lengthSamples=12;image.energy.reset(4,image.rowCount(),0);
    image.energy[10]=1.00245917f;
    auto reference=std::make_shared<SpectralReference>();reference->width=4;reference->energy.resize(image.energy.size());reference->energy[10]=1.00245917f;
    image.reference=reference;image.sourcePcm=std::make_shared<const std::vector<float>>(12,.1f);image.sourceEnd=12;
    std::string error;
    check(!saveGridProject(folder/"rejected.ssk",image,error) && error=="Project contains invalid sample values.","Fixture must reproduce the reported save failure");
    image.energy[6]=std::bit_cast<float>(uint32_t(0x7fc01234));image.energy[7]=-0.5f;
    image.retainedGain.reset(4,image.rowCount(),-1);image.retainedGain[9]=-2;
    image.sourceRightPcm=std::make_shared<const std::vector<float>>(12,std::numeric_limits<float>::infinity());
    image.phaseSeeds.reset(4,image.rowCount(),0xffffffffu);image.phaseRows.reset(4,image.rowCount(),0);image.phaseRows[8]=5000;
    image.layers.emplace_back();image.layers[0].layerName="Unsaved layer";image.layers[0].energy[0]=-.25f;
    auto original=image;auto path=folder/std::filesystem::path(u8"sample-values-\u00e9.txt");
    SampleDumpContext context{"unsaved-project.ssk","Save failed: Project contains invalid sample values.",true};
    context.playbackMono=std::make_shared<const std::vector<float>>(4,-.3f);
    ImportControl control;auto result=dumpSampleValues(path,image,context,&control);
    check(result.success && result.invalidValues>=7 && control.progress==1,"Diagnostic export must preserve and flag values rejected by normal saving");
    check(image.sameSnapshot(original),"Dumping must not edit the document, history or retained PCM");
    auto text=read(path);
    check(text.find("modified=1")!=std::string::npos && text.find("Save failed:")!=std::string::npos,"Dump must identify unsaved state and the last failure");
    check(text.find("invalid index=10 row=2 column=2 value=1.00245917")!=std::string::npos,"Dump must locate the reported above-one amplitude precisely");
    check(text.find("6,1,2,nan,0x7fc01234,nonfinite")!=std::string::npos,"NaN payload bits must survive diagnostic writing");
    check(text.find("0xffffffff")!=std::string::npos && text.find("invalid_phase_origin")!=std::string::npos,"Integer phase grids must retain exact values and flag bad origins");
    check(text.find("root.reference.energy")!=std::string::npos && text.find("root.source_right")!=std::string::npos && text.find("root.layers[0].energy")!=std::string::npos,"Dump must include retained reference, stereo source and all unsaved layers");
    check(text.find("playback.last_published_mono")!=std::string::npos && text.find("END invalid_values=")!=std::string::npos,"Dump must contain published playback samples and a completion marker");
    ImportControl cancelled;cancelled.cancelRequested=true;
    auto stopped=dumpSampleValues(path,image,context,&cancelled);
    check(stopped.cancelled && !stopped.success && read(path)==text,"Cancelling a dump must preserve an existing destination");
    auto failed=dumpSampleValues(folder/"missing"/"dump.txt",image,context);
    check(!failed.success && !failed.error.empty(),"Dump write failures must return useful errors");
    for(const auto& entry:std::filesystem::directory_iterator(folder)) check(entry.path().filename().string().find(".tmp-")==std::string::npos,"Dump cancellation/failure must clean temporary files");
    std::filesystem::remove(path);std::filesystem::remove(folder);
    std::cout<<"Sample dump checks passed: rejected save, full unsaved data, exact bits, invalid coordinates, stereo, cancellation and atomic output.\n";
}
