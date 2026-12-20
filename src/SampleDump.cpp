#include "SampleDump.h"
#include <bit>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <limits>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace drawdaw {
namespace {
enum class Rule {Finite,Unit,Coverage,Nonnegative};
const char* issue(float value,Rule rule) {
    if(!std::isfinite(value)) return "nonfinite";
    if(rule==Rule::Coverage && value==-1) return "";
    if(rule!=Rule::Finite && value<0) return "below_zero";
    if((rule==Rule::Unit || rule==Rule::Coverage) && value>1) return "above_one";
    return "";
}
const char* ruleName(Rule rule) {
    switch(rule) {
    case Rule::Unit:return "finite, 0 <= value <= 1";
    case Rule::Coverage:return "finite, -1 sentinel or 0 <= value <= 1";
    case Rule::Nonnegative:return "finite, value >= 0";
    default:return "finite; PCM may be negative or exceed full scale";
    }
}
template<class T> void number(std::string& text,T value) {
    char buffer[64];auto result=std::to_chars(buffer,buffer+sizeof(buffer),value);text.append(buffer,result.ptr);
}
void decimal(std::string& text,float value) {
    if(std::isnan(value)) {text+="nan";return;}
    if(std::isinf(value)) {text+=std::signbit(value)?"-inf":"inf";return;}
    char buffer[64];auto result=std::to_chars(buffer,buffer+sizeof(buffer),value,std::chars_format::general,std::numeric_limits<float>::max_digits10);text.append(buffer,result.ptr);
}
void bits(std::string& text,uint32_t value) {
    char buffer[8];auto result=std::to_chars(buffer,buffer+sizeof(buffer),value,16);
    text+="0x";text.append(size_t(8-(result.ptr-buffer)),'0');text.append(buffer,result.ptr);
}
size_t valueCount(const Spectrogram& image) {
    size_t count=image.energy.size()+image.retainedGain.size()+image.timbre.size()*6+image.phaseSeeds.size()+image.phaseRows.size();
    if(image.reference) count+=image.reference->energy.size()+image.reference->colors.size()*6+image.reference->gray.size();
    if(image.sourcePcm) count+=image.sourcePcm->size();if(image.sourceRightPcm) count+=image.sourceRightPcm->size();
    for(const auto& layer:image.layers) count+=valueCount(layer);return count;
}
struct Writer {
    std::ostream& out;ImportControl* control;size_t total=0,done=0,invalid=0;
    void checkpoint() {if(control) control->checkpoint();}
    void progress(size_t local=0) {if(control) control->report(.98f*float(double(done+local)/std::max(size_t(1),total)));}
    template<class Read> void field(const std::string& name,size_t count,int width,Read read,Rule rule,bool integer=false,bool origins=false) {
        checkpoint();out<<"\nFIELD "<<name<<"\ncount="<<count<<" width="<<width<<" type="<<(integer?"uint32":"float32")<<"\n";
        out<<"rule="<<(integer?(origins?"phase origin < 4097":"uint32, unrestricted"):ruleName(rule))<<"\n";
        size_t bad=0;std::string examples;
        for(size_t i=0;i<count;++i) {
            if((i&4095)==0) checkpoint();
            const char* error=integer?(origins && uint32_t(read(i))>=Spectrogram::spectrumRows?"invalid_phase_origin":""):issue(float(read(i)),rule);
            if(!*error) continue;
            ++bad;
            if(bad<=32) {
                examples+="invalid index=";number(examples,i);
                if(width>0) {examples+=" row=";number(examples,i/size_t(width));examples+=" column=";number(examples,i%size_t(width));}
                examples+=" value=";if(integer) number(examples,uint32_t(read(i)));else decimal(examples,float(read(i)));
                examples+=" bits=";bits(examples,integer?uint32_t(read(i)):std::bit_cast<uint32_t>(float(read(i))));examples+=" issue=";examples+=error;examples+='\n';
            }
        }
        invalid+=bad;out<<"invalid_values="<<bad<<"\n"<<examples<<"index,row,column,value,raw_bits,issue\n";
        std::string block;block.reserve(262144);
        for(size_t i=0;i<count;++i) {
            if((i&4095)==0) {checkpoint();progress(i);}
            auto raw=read(i);number(block,i);block+=',';
            if(width>0) number(block,i/size_t(width));block+=',';
            if(width>0) number(block,i%size_t(width));block+=',';
            if(integer) number(block,uint32_t(raw));else decimal(block,float(raw));block+=',';
            bits(block,integer?uint32_t(raw):std::bit_cast<uint32_t>(float(raw)));block+=',';
            block+=integer?(origins && uint32_t(raw)>=Spectrogram::spectrumRows?"invalid_phase_origin":""):issue(float(raw),rule);block+='\n';
            if(block.size()>=262144) {out.write(block.data(),std::streamsize(block.size()));block.clear();}
        }
        out.write(block.data(),std::streamsize(block.size()));done+=count;progress();
    }
    template<class Grid> void colors(const std::string& name,const Grid& values,int width) {
        constexpr const char* components[]={"saw_r","square_g","sine_b","pan_left","pan_right","triangle"};
        for(int c=0;c<6;++c) field(name+"."+components[c],values.size(),width,[&](size_t i) {
            auto v=values[i];switch(c) {case 0:return v.r;case 1:return v.g;case 2:return v.b;case 3:return v.left;case 4:return v.right;default:return v.triangleDensity;}
        },c<3?Rule::Unit:c==5?Rule::Coverage:Rule::Nonnegative);
    }
    void retainedColors(const Spectrogram& image,const std::string& path) {
        if(!image.reference || image.reference->colors.empty()) return;
        const auto& ref=*image.reference;
        out<<"\nRETAINED_COLOR_RELATIONSHIPS "<<path<<"\nrule=Each color/gray density <= its reference amplitude; pan density <= 4 * amplitude; tolerance 0.000001\n";
        if(ref.colors.size()!=ref.energy.size() || ref.gray.size()!=ref.energy.size()) {
            out<<"invalid_cells=1\ninvalid_dimensions energy="<<ref.energy.size()<<" colors="<<ref.colors.size()<<" gray="<<ref.gray.size()<<"\n";++invalid;return;
        }
        size_t bad=0;std::string examples;
        for(size_t i=0;i<ref.energy.size();++i) {
            if((i&4095)==0) checkpoint();
            auto c=ref.colors[i];float amplitude=ref.energy[i],gray=ref.gray[i];const char* why="";
            if(!std::isfinite(c.r) || !std::isfinite(c.g) || !std::isfinite(c.b) || !std::isfinite(c.triangleDensity) || !std::isfinite(c.left) || !std::isfinite(c.right) || !std::isfinite(gray)) why="nonfinite_retained_color";
            else if(std::min({c.r,c.g,c.b,c.left,c.right,gray})<0 || (c.triangleDensity<0 && c.triangleDensity!=-1)) why="negative_retained_color";
            else if(std::max({c.r,c.g,c.b,c.triangleDensity,gray})>amplitude+.000001f) why="color_exceeds_amplitude";
            else if(std::max(c.left,c.right)>4*amplitude+.000001f) why="pan_exceeds_amplitude";
            if(!*why) continue;
            ++bad;
            if(bad<=32) {
                examples+="invalid index=";number(examples,i);
                if(ref.width>0) {examples+=" row=";number(examples,i/size_t(ref.width));examples+=" column=";number(examples,i%size_t(ref.width));}
                examples+=" amplitude=";decimal(examples,amplitude);
                examples+=" saw_r=";decimal(examples,c.r);examples+=" square_g=";decimal(examples,c.g);examples+=" sine_b=";decimal(examples,c.b);
                examples+=" triangle=";decimal(examples,c.triangleDensity);examples+=" pan_left=";decimal(examples,c.left);examples+=" pan_right=";decimal(examples,c.right);examples+=" gray=";decimal(examples,gray);
                examples+=" issue=";examples+=why;examples+='\n';
            }
        }
        invalid+=bad;out<<"invalid_cells="<<bad<<"\n"<<examples;
    }
    void layer(const Spectrogram& image,const std::string& path) {
        checkpoint();out<<"\nLAYER "<<path<<" name="<<std::quoted(image.layerName)<<"\nwidth="<<image.width<<" rows="<<image.rowCount()<<" length_samples="<<image.lengthSamples
            <<" mode="<<image.drawingMode()<<" selected_layer="<<image.selectedLayer<<" gain="<<image.layerGain<<" muted="<<image.muted<<" visible="<<image.visible
            <<" phase_seed="<<image.phaseSeed<<" source_offset="<<image.sourceOffset<<" source_end="<<image.sourceEnd<<"\n";
        retainedColors(image,path);
        field(path+".energy",image.energy.size(),image.width,[&](size_t i) {return image.energy[i];},Rule::Unit);
        field(path+".retained_gain",image.retainedGain.size(),image.width,[&](size_t i) {return image.retainedGain[i];},Rule::Coverage);
        out<<"waveform_note=Raw stored densities; unwritten cells may use the implicit sine fallback when rendered/saved.\n";
        colors(path+".timbre",image.timbre,image.width);
        field(path+".phase_seeds",image.phaseSeeds.size(),image.width,[&](size_t i) {return image.phaseSeeds[i];},Rule::Finite,true);
        field(path+".phase_rows",image.phaseRows.size(),image.width,[&](size_t i) {return image.phaseRows[i];},Rule::Finite,true,true);
        if(image.reference) {
            const auto& ref=*image.reference;
            field(path+".reference.energy",ref.energy.size(),ref.width,[&](size_t i) {return ref.energy[i];},Rule::Unit);
            colors(path+".reference.colors",ref.colors,ref.width);
            field(path+".reference.gray",ref.gray.size(),ref.width,[&](size_t i) {return ref.gray[i];},Rule::Unit);
        }
        if(image.sourcePcm) field(path+".source_left",image.sourcePcm->size(),0,[&](size_t i) {return (*image.sourcePcm)[i];},Rule::Finite);
        if(image.sourceRightPcm) field(path+".source_right",image.sourceRightPcm->size(),0,[&](size_t i) {return (*image.sourceRightPcm)[i];},Rule::Finite);
        for(size_t i=0;i<image.layers.size();++i) layer(image.layers[i],path+".layers["+std::to_string(i)+"]");
    }
};
}
SampleDumpResult dumpSampleValues(const std::filesystem::path& path,const Spectrogram& image,const SampleDumpContext& context,ImportControl* control) {
    SampleDumpResult result;auto temporary=path;
    static std::atomic<unsigned> serial{0};temporary+=".tmp-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(serial++);
    try {
        if(control) control->checkpoint();
        std::ofstream out(temporary,std::ios::binary);out.exceptions(std::ios::badbit|std::ios::failbit);out.imbue(std::locale::classic());
        out<<std::setprecision(std::numeric_limits<float>::max_digits10);
        out<<"Spectral Sketchbook Sample Values Dump v1\n"
            <<"project_path="<<std::quoted(context.projectPath)<<"\nmodified="<<context.modified<<" floating_selection="<<context.floatingSelection
            <<"\nlast_status="<<std::quoted(context.lastStatus)<<"\ndocument_revision="<<context.documentRevision<<" audio_revision="<<context.audioRevision
            <<"\nsample_rate="<<Spectrogram::sampleRate<<"\n"
            <<"note=Snapshot of current document, including unsaved data. Values are not repaired or normalized.\n"
            <<"note=Grid row/column coordinates and PCM indices are zero-based. PCM time is index/sample_rate; grid time is column/"<<Spectrogram::columnsPerSecond<<" seconds.\n"
            <<"note=raw_bits preserves each float exactly, including NaN payloads. Invalid examples precede each complete field.\n"
            <<"note=Flag totals include invalid retained color/amplitude relationships, even when each scalar is within range.\n"
            <<"note=Playback is the last published mono mix and may lag the document or reflect a floating selection.\n";
        Writer writer{out,control,valueCount(image)+(context.playbackMono?context.playbackMono->size():0)};
        writer.layer(image,"root");
        if(context.playbackMono) writer.field("playback.last_published_mono",context.playbackMono->size(),0,[&](size_t i) {return (*context.playbackMono)[i];},Rule::Finite);
        result.invalidValues=writer.invalid;out<<"\nEND invalid_values="<<writer.invalid<<" values_written="<<writer.done<<"\n";out.close();
        if(control) control->checkpoint();
#ifdef _WIN32
        if(!MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) throw std::runtime_error("Could not install the sample dump at the selected path.");
#else
        std::filesystem::rename(temporary,path);
#endif
        result.success=true;if(control) {control->report(1);control->phase=ImportPhase::Complete;}
    } catch(const ImportCancelled&) {result.cancelled=true;}
      catch(const std::exception& error) {result.error=error.what();}
    if(!result.success) {std::error_code ignored;std::filesystem::remove(temporary,ignored);}
    return result;
}
}
