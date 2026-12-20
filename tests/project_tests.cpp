#include "GridProjectIO.h"
#include "SpectralImport.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <cstdlib>
#include <limits>
using namespace drawdaw;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
int main() {
    auto directory=std::filesystem::temp_directory_path()/("spectral-sketchbook-project-test-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(directory);
    auto path=directory/std::filesystem::path(u8"saved project \u00e9.ssk");std::string error;
    Spectrogram blank;
    check(saveGridProject(path,blank,error),"Saving a blank project failed");
    auto opened=loadGridProject(path);check(opened.image && *opened.image==blank,"Blank project did not round-trip");
    std::vector<float> source(22050);
    for(size_t i=0;i<source.size();++i) source[i]=.04f*std::sin(2*3.141592653589793*440*i/Spectrogram::sampleRate);
    auto image=analyzeAudio(source);image.truncateBefore(1234);image.truncateAfter(8000);
    image.stamp(300,88,800,288,16,0,.4f,false,0,288,0,2);
    auto expected=synthesize(image);
    check(saveGridProject(path,image,error),"Atomic replacement with an imported project failed");
    opened=loadGridProject(path);
    check(opened.image && opened.image->energy==image.energy && opened.image->width==image.width &&
          opened.image->lengthSamples==image.lengthSamples && opened.image->sourceOffset==image.sourceOffset &&
          opened.image->sourceEnd==image.sourceEnd,"Project lost edited grid, duration, or retained source bounds");
    check(*opened.image->sourcePcm==*image.sourcePcm && opened.image->reference->energy==image.reference->energy,
          "Project must embed original PCM and spectral baseline");
    check(synthesize(*opened.image)==expected,"Saved/opened project changed the sound");
    auto extended=*opened.image;extended.stamp(360,88,800,288,16,0,.4f,false,0,288,0,2);
    auto silent=extended;silent.sourcePcm=std::make_shared<const std::vector<float>>(source.size(),0.0f);
    auto actual=synthesize(extended),paint=synthesize(silent);
    for(size_t i=size_t(image.sourceEnd-image.sourceOffset);i<actual.size();++i)
        check(actual[i]==paint[i],"Project reload allowed deleted imported audio to return");
    for(bool spectrum:{false,true}) {
        Spectrogram phased;phased.setSpectralMode(spectrum);phased.lengthSamples=16000;
        float top=float(phased.rowCount()-1),height=float(phased.rowCount());
        float y=height*(1-float(phased.rowForHz(440))/top);
        phased.stamp(40,y,400,height,2,0,.5f,false,0,top,0,2,{},12345);
        phased.stamp(100,y,400,height,2,0,.5f,false,0,top,0,2,{},54321);
        phased.setSpectralMode(!spectrum);
        check(phased.sourcePcm && phased.reference && !phased.reference->colors.empty(),"Converting randomized paint must retain audio and canvas colors");
        auto pcm=synthesize(phased);
        check(saveGridProject(path,phased,error),"Saving per-stroke phase failed");auto reopened=loadGridProject(path);
        check(reopened.image && *reopened.image==phased && synthesize(*reopened.image)==pcm,"Project must preserve exact stroke seeds and sound in both modes");
        check(reopened.image->reference->colors==phased.reference->colors && reopened.image->reference->gray==phased.reference->gray,"Project must preserve converted canvas colors");
        auto malformed=phased;auto broken=std::make_shared<SpectralReference>(*phased.reference);broken->colors.pop_back();malformed.reference=broken;
        check(!saveGridProject(path,malformed,error),"Malformed retained canvas colors must reject saving");
        malformed=phased;malformed.phaseSeeds={1};
        check(!saveGridProject(path,malformed,error),"Malformed phase dimensions must reject saving");
    }
    auto invalid=image;invalid.energy[0]=std::numeric_limits<float>::quiet_NaN();
    check(!saveGridProject(path,invalid,error) && !error.empty(),"Invalid samples should reject save");
    check(loadGridProject(path).image.has_value(),"Failed save damaged the previous project file");
    auto corrupt=directory/"bad.ssk";
    {std::ofstream out(corrupt,std::ios::binary);out<<"not a project";}
    check(!loadGridProject(corrupt).image,"Invalid project magic was accepted");
    {std::ifstream in(path,std::ios::binary);std::string header(48,'\0');in.read(header.data(),48);
     std::ofstream out(corrupt,std::ios::binary);out.write(header.data(),header.size());}
    check(!loadGridProject(corrupt).image,"Truncated project payload was accepted");
    ImportControl control;control.cancelRequested=true;
    check(loadGridProject(path,&control).cancelled,"Project opening must be cancellable");
    check(isProjectPath("project.SSK") && !isProjectPath("project.wav"),"Project extension detection failed");
    check(!saveGridProject(directory/"missing"/"save.ssk",blank,error),"Saving to a missing directory should fail cleanly");
    std::filesystem::remove(path);std::filesystem::remove(corrupt);std::filesystem::remove(directory);
    std::cout<<"Project checks passed: self-contained round-trip, exact sound, source trims, Unicode, atomic failure, validation, cancellation.\n";
}
