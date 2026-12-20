// Test-only codec for historical grid/PCM regression fixtures. Not linked into the application.
#include "GridProjectIO.h"
#include <array>
#include <bit>
#include <chrono>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <cctype>
#include <cstdint>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
namespace drawdaw {
namespace {
constexpr std::array<char,8> magic{'S','S','K','P','R','O','J','\0'};
constexpr uint32_t version=12;
void validateColor(const Spectrogram& image) {
    if(image.timbre.empty()) return;
    if(image.timbre.size()!=image.energy.size()) throw std::runtime_error("Invalid project color dimensions.");
    for(int row=0;row<image.rowCount();++row) for(int x=0;x<image.width;++x) {
        auto c=image.colorAt(x,row);float amplitude=image.paintedAt(x,row);
        if(!std::isfinite(c.r) || !std::isfinite(c.g) || !std::isfinite(c.b) || !std::isfinite(c.left) || !std::isfinite(c.right) || c.left<0 || c.right<0 || !std::isfinite(c.triangleDensity) || (c.triangleDensity<0 && c.triangleDensity!=-1) || c.triangleDensity>amplitude+.000001f || std::max(c.left,c.right)>4*amplitude+.000001f || c.r<0 || c.g<0 || c.b<0 ||
           std::max({c.r,c.g,c.b})>amplitude+.000001f || (amplitude>0 && c.total()<=0))
            throw std::runtime_error("Project contains invalid waveform colors.");
    }
}
void validateRetainedGain(const Spectrogram& image) {
    if(image.retainedGain.empty()) return;
    if(!image.sourcePcm || !image.reference || image.retainedGain.size()!=image.energy.size()) throw std::runtime_error("Invalid retained coverage dimensions.");
    for(int row=0;row<image.rowCount();++row) for(int x=0;x<image.width;++x) {
        float gain=image.retainedGain[size_t(row)*image.width+x];
        if(!std::isfinite(gain) || (gain<0 && gain!=-1) || gain>1 || image.retainedAt(x,row)>image.at(x,row)+.000001f)
            throw std::runtime_error("Invalid retained coverage.");
    }
}
void u32(std::ostream& out,uint32_t v) {char b[]{char(v),char(v>>8),char(v>>16),char(v>>24)};out.write(b,4);}
uint32_t u32(std::istream& in) {
    std::array<unsigned char,4> b{};in.read(reinterpret_cast<char*>(b.data()),4);
    if(!in) throw std::runtime_error("Incomplete project header.");
    return uint32_t(b[0])|(uint32_t(b[1])<<8)|(uint32_t(b[2])<<16)|(uint32_t(b[3])<<24);
}
void floats(std::ostream& out,const std::vector<float>& values,bool grid) {
    for(float v:values) if(!std::isfinite(v) || (grid && (v<0 || v>1))) throw std::runtime_error("Project contains invalid sample values.");
    if constexpr(std::endian::native==std::endian::little)
        out.write(reinterpret_cast<const char*>(values.data()),std::streamsize(values.size()*sizeof(float)));
    else for(float v:values) u32(out,std::bit_cast<uint32_t>(v));
}
std::vector<float> floats(std::istream& in,size_t count,bool grid,ImportControl* control,float start,float range) {
    std::vector<float> values(count);
    for(size_t offset=0;offset<count;) {
        if(control) control->checkpoint();
        size_t n=std::min(size_t(16384),count-offset);
        if constexpr(std::endian::native==std::endian::little)
            in.read(reinterpret_cast<char*>(values.data()+offset),std::streamsize(n*sizeof(float)));
        else for(size_t i=0;i<n;++i) values[offset+i]=std::bit_cast<float>(u32(in));
        if(!in) throw std::runtime_error("Project sample data is incomplete.");
        for(size_t i=offset;i<offset+n;++i) if(!std::isfinite(values[i]) || (grid && (values[i]<0 || values[i]>1)))
            throw std::runtime_error("Project contains invalid sample values.");
        offset+=n;if(control) control->report(start+range*float(offset)/std::max(size_t(1),count));
    }
    return values;
}
void writeImage(std::ostream& out,const Spectrogram& image,bool root) {
        if(image.spectralMode && image.instrumentMode) throw std::runtime_error("Invalid drawing mode.");
        bool source=image.sourcePcm && image.reference;
        bool stereoColors=false,explicitColors=false;
        if(!image.timbre.empty()) for(auto c:image.timbre) {stereoColors|=c.left+c.right>0;explicitColors|=c.triangleDensity>=0;}
        if(source) for(auto c:image.reference->colors) {stereoColors|=c.left+c.right>0;explicitColors|=c.triangleDensity>=0;}
        if(image.sourceRightPcm && (!source || image.sourceRightPcm->size()!=image.sourcePcm->size())) throw std::runtime_error("Invalid right source channel.");
        if(image.width<1 || image.energy.size()!=size_t(image.width)*image.rowCount() || image.lengthSamples<0 ||
           image.sourceOffset<0 || image.sourceEnd<0 ||
           (source && (image.sourcePcm->size()>size_t(std::numeric_limits<int>::max()) || size_t(image.sourceEnd)>image.sourcePcm->size() || image.reference->width<1 ||
                       image.reference->energy.size()!=size_t(image.reference->width)*image.rowCount())))
            throw std::runtime_error("Invalid project dimensions or source range.");
        validateRetainedGain(image);validateColor(image);
        if(source && !image.reference->colors.empty()) {
            const auto& baseline=*image.reference;
            if(baseline.colors.size()!=baseline.energy.size() || baseline.gray.size()!=baseline.energy.size()) throw std::runtime_error("Invalid retained canvas color dimensions.");
            for(size_t i=0;i<baseline.energy.size();++i) {
                auto c=baseline.colors[i];float gray=baseline.gray[i],amplitude=baseline.energy[i];
                if(!std::isfinite(c.r) || !std::isfinite(c.g) || !std::isfinite(c.b) || !std::isfinite(gray) || !std::isfinite(c.left) || !std::isfinite(c.right) || c.left<0 || c.right<0 || !std::isfinite(c.triangleDensity) || (c.triangleDensity<0 && c.triangleDensity!=-1) || c.triangleDensity>amplitude+.000001f || std::max(c.left,c.right)>4*amplitude+.000001f || std::min({c.r,c.g,c.b,gray})<0 || std::max({c.r,c.g,c.b,gray})>amplitude+.000001f) throw std::runtime_error("Invalid retained canvas colors.");
            }
        }
        if(!image.phaseSeeds.empty() && image.phaseSeeds.size()!=image.energy.size()) throw std::runtime_error("Invalid stroke phase dimensions.");
        if(!image.phaseRows.empty() && (image.phaseRows.size()!=image.energy.size() || image.phaseSeeds.empty() || std::any_of(image.phaseRows.begin(),image.phaseRows.end(),[](uint32_t row) {return row>=Spectrogram::spectrumRows;}))) throw std::runtime_error("Invalid stroke phase origins.");
        if(!std::isfinite(image.layerGain) || image.layerGain<0 || image.layerGain>2 || image.layerName.size()>128 ||
           image.layers.size()>=Spectrogram::maxLayers || (!root && !image.layers.empty()))
            throw std::runtime_error("Invalid layer settings.");
        out.write(magic.data(),magic.size());u32(out,version);u32(out,Spectrogram::sampleRate);u32(out,image.rowCount());
        u32(out,image.width);u32(out,image.lengthSamples);u32(out,(source?1:0)|(!image.timbre.empty()?2:0)|(!image.visible?4:0)|(!image.phaseSeeds.empty()?8:0)|(!image.phaseRows.empty()?16:0)|(source && !image.reference->colors.empty()?32:0)|(stereoColors?64:0)|(image.sourceRightPcm?128:0)|(explicitColors?256:0)|(!image.retainedGain.empty()?512:0));
        u32(out,image.sourceOffset);u32(out,source?image.sourceEnd:0);
        u32(out,source?uint32_t(image.sourcePcm->size()):0);u32(out,source?image.reference->width:0);
        u32(out,image.phaseSeed);u32(out,std::bit_cast<uint32_t>(image.layerGain));u32(out,image.muted?1:0);
        u32(out,uint32_t(image.layerName.size()));u32(out,uint32_t(image.layers.size()));u32(out,uint32_t(image.drawingMode()));
        out.write(image.layerName.data(),std::streamsize(image.layerName.size()));
        floats(out,image.energy,true);
        if(!image.retainedGain.empty()) floats(out,image.retainedGain,false);
        if(!image.timbre.empty()) {
            std::vector<float> colors;colors.reserve(image.timbre.size()*3);
            for(int row=0;row<image.rowCount();++row) for(int x=0;x<image.width;++x) {auto c=image.colorAt(x,row);colors.push_back(c.r);colors.push_back(c.g);colors.push_back(c.b);}
            floats(out,colors,true);
            if(stereoColors) {
                colors.clear();for(int row=0;row<image.rowCount();++row) for(int x=0;x<image.width;++x) {auto c=image.colorAt(x,row);colors.push_back(c.left);colors.push_back(c.right);}
                floats(out,colors,false);
            }
            if(explicitColors) {colors.clear();for(int row=0;row<image.rowCount();++row) for(int x=0;x<image.width;++x) colors.push_back(image.colorAt(x,row).triangleDensity);floats(out,colors,false);}
        }
        if(!image.phaseSeeds.empty()) for(auto seed:image.phaseSeeds) u32(out,seed);
        if(!image.phaseRows.empty()) for(auto row:image.phaseRows) u32(out,row);
        if(source) {
            floats(out,image.reference->energy,true);
            if(!image.reference->colors.empty()) {
                std::vector<float> colors;colors.reserve(image.reference->colors.size()*3);
                for(auto c:image.reference->colors) {colors.push_back(c.r);colors.push_back(c.g);colors.push_back(c.b);}
                floats(out,colors,true);floats(out,image.reference->gray,true);
                if(stereoColors) {colors.clear();for(auto c:image.reference->colors) {colors.push_back(c.left);colors.push_back(c.right);}floats(out,colors,false);}
                if(explicitColors) {colors.clear();for(auto c:image.reference->colors) colors.push_back(c.triangleDensity);floats(out,colors,false);}
            }
            floats(out,*image.sourcePcm,false);
            if(image.sourceRightPcm) floats(out,*image.sourceRightPcm,false);
        }
        for(const auto& layer:image.layers) writeImage(out,layer,false);
}
Spectrogram readImage(std::istream& in,uint64_t fileSize,ImportControl* control,bool root) {
    if(control) control->checkpoint();
    std::array<char,8> signature{};in.read(signature.data(),signature.size());
    if(signature!=magic) throw std::runtime_error("This file is not a Spectral Sketchbook project.");
    uint32_t format=u32(in);
    if(format<3 || format>version) throw std::runtime_error("Unsupported project version. This build opens project versions 3 through 12.");
    uint32_t sampleRate=u32(in),storedRows=u32(in);
    if(sampleRate!=Spectrogram::sampleRate || (storedRows!=Spectrogram::rows && storedRows!=Spectrogram::spectrumRows)) throw std::runtime_error("Unsupported project sample rate or pitch layout.");
    uint32_t width=u32(in),length=u32(in),flags=u32(in),offset=u32(in),end=u32(in),sourceCount=u32(in),referenceWidth=u32(in);
    constexpr auto max=uint32_t(std::numeric_limits<int>::max());
    bool source=(flags&1)!=0,colored=(flags&2)!=0;
    if(!width || width>max || length>max || offset>max || end>max || sourceCount>max || referenceWidth>max || flags>(format>=11?1023u:format>=10?511u:format>=9?255u:format>=8?63u:format>=7?31u:format>=6?15u:format>=5?7u:3u) || ((flags&512) && !source) || ((flags&256) && !colored && !(flags&32)) || ((flags&128) && !source) || ((flags&64) && !colored && !(flags&32)) || ((flags&32) && !source) || ((flags&16) && !(flags&8)) ||
       (source && (!referenceWidth || !sourceCount || end>sourceCount)) || (!source && (end || sourceCount || referenceWidth)))
        throw std::runtime_error("Invalid project dimensions or source range.");
    Spectrogram image;image.width=int(width);image.lengthSamples=int(length);image.sourceOffset=int(offset);image.sourceEnd=int(end);
    image.visible=(flags&4)==0;
    uint32_t childCount=0;
    if(format>=4) {
        image.phaseSeed=u32(in);image.layerGain=std::bit_cast<float>(u32(in));auto muted=u32(in),nameSize=u32(in);childCount=u32(in);
        if(!std::isfinite(image.layerGain) || image.layerGain<0 || image.layerGain>2 || muted>1 || nameSize>128 ||
           childCount>=Spectrogram::maxLayers || (!root && childCount)) throw std::runtime_error("Invalid layer settings.");
        if(format>=5) {auto mode=u32(in);if(mode>(format>=12?2u:1u)) throw std::runtime_error("Invalid drawing mode.");image.spectralMode=mode==1;image.instrumentMode=mode==2;}
        image.muted=muted!=0;image.layerName.resize(nameSize);in.read(image.layerName.data(),nameSize);
        if(!in) throw std::runtime_error("Incomplete layer name.");
    }
    if(storedRows!=uint32_t(image.rowCount())) throw std::runtime_error("Drawing mode does not match the stored row count.");
    uint64_t cells=uint64_t(width)*storedRows,baseline=uint64_t(referenceWidth)*storedRows;
    if(cells>std::numeric_limits<size_t>::max()/(sizeof(float)*(colored?4:1)) || baseline>std::numeric_limits<size_t>::max()/sizeof(float))
        throw std::runtime_error("Project is too large for this platform.");
    uint64_t payload=(cells*(((flags&512)?1:0)+(colored?(4+((flags&64)?2:0)+((flags&256)?1:0)):1)+((flags&8)?1:0)+((flags&16)?1:0))+baseline*((flags&32)?(5+((flags&64)?2:0)+((flags&256)?1:0)):1)+uint64_t(sourceCount)*((flags&128)?2:1))*sizeof(float);
    auto position=in.tellg();
    if(position<0 || uint64_t(position)>fileSize || payload>fileSize-uint64_t(position)) throw std::runtime_error("Project size does not match its declared sample data.");
    image.energy=floats(in,size_t(cells),true,control,0,.25f);
    if(flags&512) image.retainedGain=floats(in,size_t(cells),false,control,.2f,.05f);
    if(colored) {
        auto colors=floats(in,size_t(cells)*3,true,control,.25f,.15f);image.timbre.resize(size_t(cells));
        for(size_t i=0;i<size_t(cells);++i) image.timbre[i]={colors[3*i],colors[3*i+1],colors[3*i+2]};
        if(flags&64) {auto pans=floats(in,size_t(cells)*2,false,control,.3f,.05f);for(size_t i=0;i<size_t(cells);++i) {image.timbre[i].left=pans[2*i];image.timbre[i].right=pans[2*i+1];}}
        if(flags&256) {auto triangles=floats(in,size_t(cells),false,control,.35f,.04f);for(size_t i=0;i<size_t(cells);++i) image.timbre[i].triangleDensity=triangles[i];}
    }
    if(flags&8) {
        image.phaseSeeds.resize(size_t(cells));
        for(size_t i=0;i<image.phaseSeeds.size();++i) {if(control && (i&16383)==0) control->checkpoint();image.phaseSeeds[i]=u32(in);}
    }
    if(flags&16) {
        image.phaseRows.resize(size_t(cells));
        for(size_t i=0;i<image.phaseRows.size();++i) {
            if(control && (i&16383)==0) control->checkpoint();
            auto row=u32(in);if(row>=Spectrogram::spectrumRows) throw std::runtime_error("Invalid stroke phase origin.");image.phaseRows[i]=row;
        }
    }
    if(source) {
        auto reference=std::make_shared<SpectralReference>();reference->width=int(referenceWidth);
        reference->energy=floats(in,size_t(baseline),true,control,.4f,.2f);
        if(flags&32) {
            auto colors=floats(in,size_t(baseline)*3,true,control,.6f,.05f);
            reference->gray=floats(in,size_t(baseline),true,control,.65f,.05f);reference->colors.resize(size_t(baseline));
            for(size_t i=0;i<size_t(baseline);++i) {
                reference->colors[i]={colors[3*i],colors[3*i+1],colors[3*i+2]};
                if(std::max({colors[3*i],colors[3*i+1],colors[3*i+2],reference->gray[i]})>reference->energy[i]+.000001f) throw std::runtime_error("Invalid retained canvas colors.");
            }
        }
        if((flags&64) && (flags&32)) {
            auto pans=floats(in,size_t(baseline)*2,false,control,.65f,.05f);
            for(size_t i=0;i<size_t(baseline);++i) {
                float a=reference->energy[i],l=pans[2*i],r=pans[2*i+1];
                if(l<0 || r<0 || std::max(l,r)>4*a+.000001f) throw std::runtime_error("Invalid retained stereo colors.");
                reference->colors[i].left=l;reference->colors[i].right=r;
            }
        }
        if((flags&256) && (flags&32)) {
            auto triangles=floats(in,size_t(baseline),false,control,.7f,.04f);
            for(size_t i=0;i<size_t(baseline);++i) {
                float t=triangles[i];if((t<0 && t!=-1) || t>reference->energy[i]+.000001f) throw std::runtime_error("Invalid retained waveform weights.");
                reference->colors[i].triangleDensity=t;
            }
        }
        image.reference=std::move(reference);
        image.sourcePcm=std::make_shared<const std::vector<float>>(floats(in,sourceCount,false,control,.6f,.25f));
        if(flags&128) image.sourceRightPcm=std::make_shared<const std::vector<float>>(floats(in,sourceCount,false,control,.85f,.1f));
    }
    image.energy.reshape(image.width,image.rowCount());
    if(!image.retainedGain.empty()) image.retainedGain.reshape(image.width,image.rowCount());
    if(!image.timbre.empty()) image.timbre.reshape(image.width,image.rowCount());
    if(!image.phaseSeeds.empty()) image.phaseSeeds.reshape(image.width,image.rowCount());
    if(!image.phaseRows.empty()) image.phaseRows.reshape(image.width,image.rowCount());
    validateRetainedGain(image);validateColor(image);
    for(uint32_t i=0;i<childCount;++i) image.layers.push_back(readImage(in,fileSize,control,false));
    return image;
}
}
bool isGridProjectPath(const std::string& path) {
    auto dot=path.find_last_of('.');if(dot==std::string::npos) return false;
    auto extension=path.substr(dot);
    for(char& c:extension) c=char(std::tolower(static_cast<unsigned char>(c)));
    return extension==".ssk";
}
bool saveGridProject(const std::filesystem::path& path,const Spectrogram& image,std::string& error) {
    auto temp=path;temp+=".tmp-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    try {
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        if(!out) throw std::runtime_error("Could not create project file at the selected location.");
        writeImage(out,image,true);
        out.close();if(!out) throw std::runtime_error("Could not finish writing the project file.");
#ifdef _WIN32
        if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Could not replace the selected project file.");
#else
        std::filesystem::rename(temp,path);
#endif
        error.clear();return true;
    } catch(const std::exception& e) {
        error=e.what();std::error_code ignored;std::filesystem::remove(temp,ignored);return false;
    }
}
ProjectResult loadGridProject(const std::filesystem::path& path,ImportControl* control) {
    try {
        if(control) {control->checkpoint();control->phase=ImportPhase::Reading;}
        std::ifstream in(path,std::ios::binary);if(!in) throw std::runtime_error("Could not open the selected project file.");
        auto size=std::filesystem::file_size(path);auto image=readImage(in,size,control,true);
        if(in.tellg()<0 || uint64_t(in.tellg())!=size) throw std::runtime_error("Project has unexpected trailing data.");
        if(control) {control->checkpoint();control->report(.85f);}
        return {std::move(image),{}};
    } catch(const ImportCancelled&) {return {{},{},true};}
      catch(const std::exception& e) {return {{},e.what()};}
}
}
