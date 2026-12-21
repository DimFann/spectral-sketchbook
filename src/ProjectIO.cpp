#include "ProjectIO.h"
#include "Instrument.h"
#include <array>
#include <bit>
#include <chrono>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <cctype>
#include <unordered_map>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
namespace drawdaw {
namespace {
constexpr std::array<char,8> magic{'S','S','K','S','T','R','K','\0'};
constexpr uint64_t formatVersion=1,generatorVersion=1,maxNodes=100000,maxValues=4000000,maxBytes=64*1024*1024;
[[noreturn]] void fail(const char* text) {throw std::runtime_error(text);}
void put(std::ostream& out,uint64_t value) {do {auto byte=uint8_t(value&127);value>>=7;out.put(char(byte|(value?128:0)));} while(value);}
uint64_t get(std::istream& in) {
    uint64_t value=0;
    for(unsigned shift=0;shift<64;shift+=7) {
        int b=in.get();if(b<0) fail("Incomplete stroke project.");
        if(shift==63 && (b&126)) fail("Invalid stroke integer.");
        value|=uint64_t(b&127)<<shift;if(!(b&128)) return value;
    }
    fail("Invalid stroke integer.");
}
uint64_t bounded(std::istream& in,uint64_t max) {auto value=get(in);if(value>max) fail("Stroke project exceeds supported limits.");return value;}
void number(std::ostream& out,double value,double previous=0) {
    if(!std::isfinite(value) || std::abs(value)>1e10) fail("Invalid stroke parameter.");
    float f=float(value);
    if(double(f)==value) {out.put(0);put(out,std::bit_cast<uint32_t>(f)^std::bit_cast<uint32_t>(float(previous)));}
    else {out.put(1);put(out,std::bit_cast<uint64_t>(value)^std::bit_cast<uint64_t>(previous));}
}
double number(std::istream& in,double previous=0) {
    int type=in.get();double value;
    if(type==0) value=std::bit_cast<float>(uint32_t(bounded(in,UINT32_MAX))^std::bit_cast<uint32_t>(float(previous)));
    else if(type==1) value=std::bit_cast<double>(get(in)^std::bit_cast<uint64_t>(previous));
    else fail("Invalid stroke number encoding.");
    if(!std::isfinite(value) || std::abs(value)>1e10) fail("Invalid stroke parameter.");return value;
}
void text(std::ostream& out,const std::string& s) {if(s.size()>4096) fail("Layer name is too long.");put(out,s.size());out.write(s.data(),std::streamsize(s.size()));}
std::string text(std::istream& in) {std::string s(size_t(bounded(in,4096)),'\0');in.read(s.data(),std::streamsize(s.size()));if(!in) fail("Incomplete layer name.");return s;}
void state(std::ostream& out,StrokeState s,StrokeState previous) {
    unsigned mask=(s.width!=previous.width?1:0)|(s.length!=previous.length?2:0)|(s.mode!=previous.mode?4:0)|(s.phase!=previous.phase?8:0);
    put(out,mask);if(mask&1) put(out,s.width);if(mask&2) put(out,s.length);if(mask&4) put(out,s.mode);if(mask&8) put(out,s.phase);
}
StrokeState state(std::istream& in,StrokeState s) {
    auto mask=bounded(in,15);if(mask&1) s.width=int(bounded(in,24576));if(mask&2) s.length=int(bounded(in,5760000));if(mask&4) s.mode=int(bounded(in,2));if(mask&8) s.phase=uint32_t(bounded(in,UINT32_MAX));return s;
}
void validate(const StrokeOperation& node) {
    auto s=node.state;const auto& a=node.values;
    if(s.width<1 || s.width>24576 || s.length<0 || s.length>5760000 || s.mode<0 || s.mode>2) fail("Stroke project exceeds the supported two-minute timeline.");
    if(node.kind==StrokeOp::Unsupported) fail("Project contains audio or grid data without reconstructable strokes. Audio import is not supported in the new format.");
    size_t inputs=node.kind==StrokeOp::Empty?0:(node.kind==StrokeOp::PasteTime || node.kind==StrokeOp::RegionPaste?2:1);
    if(node.inputs.size()!=inputs) fail("Invalid stroke operation dependencies.");
    auto integer=[&](double x,double max) {if(x<0 || x>max || x!=std::floor(x)) fail("Invalid stroke integer parameter.");};
    for(double x:a) if(!std::isfinite(x) || std::abs(x)>1e10) fail("Invalid stroke parameter.");
    switch(node.kind) {
    case StrokeOp::Empty:case StrokeOp::Configure:case StrokeOp::Rebase:if(!a.empty()) fail("Unexpected stroke parameters.");break;
    case StrokeOp::Stamp:case StrokeOp::Stamps:
        if(a.empty() || a.size()%14 || (node.kind==StrokeOp::Stamp && a.size()!=14)) fail("Invalid brush path.");
        for(size_t i=0;i<a.size();i+=14) {
            if(std::abs(a[i])+a[i+2]>120 || a[i+2]<=0 || a[i+3]<=0 || std::abs(a[i+1])+a[i+3]>65536 || a[i+4]<0 || a[i+4]>2 || a[i+5]<0 || a[i+5]>1) fail("Invalid brush footprint.");
            integer(a[i+6],1);integer(a[i+13],UINT32_MAX);
            for(size_t j=i+7;j<i+12;++j) if(a[j]<0 || a[j]>4) fail("Invalid stroke waveform.");
            if(a[i+12]!=-1 && (a[i+12]<0 || a[i+12]>4)) fail("Invalid stroke waveform.");
        }break;
    case StrokeOp::Instrument: {
        auto end=instrumentPathEnd(a);
        integer(a[0],instrumentCount-1);integer(a[20],UINT32_MAX);
        for(size_t i=1;i<14;++i) if(a[i]<0 || a[i]>20) fail("Invalid instrument settings.");
        for(size_t i=14;i<19;++i) if(a[i]<0 || a[i]>4) fail("Invalid instrument waveform.");
        if(a[19]!=-1 && (a[19]<0 || a[19]>4)) fail("Invalid instrument waveform.");
        for(size_t i=21;i<end;i+=3) if(a[i]<0 || a[i]>120 || a[i+1]<1 || a[i+1]>24000 || a[i+2]<0 || a[i+2]>1) fail("Invalid instrument point.");break;
    }
    case StrokeOp::Mode:if(a.size()!=1) fail("Invalid mode change.");integer(a[0],2);break;
    case StrokeOp::Tail:case StrokeOp::Head:if(a.size()!=1) fail("Invalid trim.");integer(a[0],5760000);break;
    case StrokeOp::DeleteTime:case StrokeOp::PasteTime:case StrokeOp::MoveTime:
        if(a.size()!=(node.kind==StrokeOp::MoveTime?3:2)) fail("Invalid time edit.");for(double x:a) integer(x,5760000);break;
    case StrokeOp::RegionKeep:case StrokeOp::RegionRemove:case StrokeOp::RegionPaste: {
        size_t offset=node.kind==StrokeOp::RegionPaste?2:0;
        if(a.size()<offset+7 || (a.size()-offset-1)%2) fail("Invalid selection polygon.");
        if(offset) {integer(a[0],5760000);if(std::abs(a[1])>4097 || a[1]!=std::floor(a[1])) fail("Invalid selection pitch shift.");}
        integer(a[offset],1);
        for(size_t i=offset+1;i<a.size();i+=2) if(std::abs(a[i])>120 || std::abs(a[i+1])>65536) fail("Invalid selection coordinates.");break;
    }
    default:fail("Unknown stroke operation.");
    }
}
// Brush runs share all unchanged recipe/footprint fields. Store only changed
// fields, using exact XOR deltas, rather than repeating a recipe for every dab.
void values(std::ostream& out,const StrokeOperation& n) {
    put(out,n.values.size());
    if(n.kind!=StrokeOp::Stamps) {for(auto x:n.values) number(out,x);return;}
    std::array<double,14> previous{};
    for(size_t i=0;i<n.values.size();i+=14) {
        unsigned mask=0;for(unsigned j=0;j<14;++j) if(n.values[i+j]!=previous[j]) mask|=1u<<j;
        put(out,uint64_t(mask));
        for(unsigned j=0;j<14;++j) if(mask&(1u<<j)) {number(out,n.values[i+j],previous[j]);previous[j]=n.values[i+j];}
    }
}
void values(std::istream& in,StrokeOperation& n,uint64_t& budget) {
    auto count=bounded(in,budget);budget-=count;n.values.resize(size_t(count));
    if(n.kind!=StrokeOp::Stamps) {for(auto& x:n.values) x=number(in);return;}
    if(count%14) fail("Invalid brush run.");std::array<double,14> previous{};
    for(size_t i=0;i<count;i+=14) {
        auto mask=bounded(in,16383);
        for(unsigned j=0;j<14;++j) {if(mask&(uint64_t{1}<<j)) previous[j]=number(in,previous[j]);n.values[i+j]=previous[j];}
    }
}
struct Graph {
    std::vector<StrokeSource> nodes;
    std::unordered_map<const StrokeOperation*,uint64_t> indices;
    void add(StrokeSource root) {
        std::vector<std::pair<StrokeSource,bool>> stack{{std::move(root),false}};
        while(!stack.empty()) {
            auto [node,ready]=std::move(stack.back());stack.pop_back();
            if(!node) fail("Missing stroke source.");if(indices.contains(node.get())) continue;
            if(!ready) {stack.emplace_back(node,true);for(auto it=node->inputs.rbegin();it!=node->inputs.rend();++it) stack.emplace_back(*it,false);}
            else {validate(*node);if(nodes.size()>=maxNodes) fail("Too many stroke objects.");indices[node.get()]=nodes.size();nodes.push_back(std::move(node));}
        }
    }
};

auto compileStrokes(const std::vector<StrokeSource>& nodes,std::vector<size_t> uses,ImportControl* control) {
    std::unordered_map<const StrokeOperation*,size_t> indices;for(size_t i=0;i<nodes.size();++i) indices[nodes[i].get()]=i;
    std::vector<std::optional<Spectrogram>> compiled(nodes.size());
    for(size_t i=0;i<nodes.size();++i) {
        if(control) {control->checkpoint();control->report(.1f+.7f*float(i)/float(nodes.size()));}
        std::vector<Spectrogram> inputs;
        for(const auto& dep:nodes[i]->inputs) inputs.push_back(*compiled.at(indices.at(dep.get())));
        auto s=replayStrokeOperation(*nodes[i],inputs,control);s.strokes=nodes[i];compiled[i]=std::move(s);
        for(const auto& dep:nodes[i]->inputs) {auto index=indices.at(dep.get());if(--uses[index]==0) compiled[index].reset();}
        if(!uses[i]) compiled[i].reset();
    }
    return compiled;
}
}

// Replace only the selected branch. Other layers and pasted copies keep their
// immutable source nodes. Replay through the same path used by project loading.
void replaceInstrumentSound(Spectrogram& layer,StrokeSource target,const InstrumentSettings& settings,
                            WaveMix wave,ImportControl* control) {
    if(!target || target->kind!=StrokeOp::Instrument) fail("Select an instrument stroke.");
    auto root=strokeSource(layer);
    std::vector<StrokeSource> chain;
    for(auto node=root;node!=target;node=node->inputs.front()) {
        if(node->inputs.empty()) fail("Stroke no longer belongs to this layer.");
        chain.push_back(node);
    }
    auto replacement=std::make_shared<StrokeOperation>(*target);
    auto& v=replacement->values;
    v.resize(instrumentPathEnd(v));
    auto effective=settings;
    resolveMicrophone(effective,wave,v.at(22));
    appendRoom(v,effective);
    auto recipe=instrumentRecipe(effective,wave,uint32_t(v.at(20)));
    std::copy(recipe.begin(),recipe.end(),v.begin());
    for(auto it=chain.rbegin();it!=chain.rend();++it) {
        auto next=std::make_shared<StrokeOperation>(**it);
        next->inputs.front()=replacement;
        replacement=std::move(next);
    }
    Graph graph;graph.add(replacement);
    std::vector<size_t> uses(graph.nodes.size());
    for(auto& node:graph.nodes) for(auto& dep:node->inputs) ++uses[graph.indices.at(dep.get())];
    ++uses.back();
    auto compiled=compileStrokes(graph.nodes,std::move(uses),control);
    auto& rebuilt=*compiled.back();
    rebuilt.layerName=layer.layerName;rebuilt.layerIdentity=layer.layerIdentity;rebuilt.layerGain=layer.layerGain;
    rebuilt.visible=layer.visible;rebuilt.muted=layer.muted;
    rebuilt.layers=std::move(layer.layers);rebuilt.selectedLayer=layer.selectedLayer;
    layer=std::move(rebuilt);
}
bool isProjectPath(const std::string& path) {
    auto dot=path.find_last_of('.');if(dot==std::string::npos) return false;
    auto extension=path.substr(dot);for(char& c:extension) c=char(std::tolower(static_cast<unsigned char>(c)));return extension==".ssk";
}
bool saveProject(const std::filesystem::path& path,const Spectrogram& image,std::string& error) {
    auto temp=path;temp+=".tmp-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    try {
        if(image.layerCount()>Spectrogram::maxLayers) fail("Too many project layers.");
        Graph graph;std::vector<StrokeSource> roots;
        for(int i=0;i<image.layerCount();++i) {auto source=strokeSource(image.layer(i));graph.add(source);roots.push_back(std::move(source));}
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);if(!out) fail("Could not create project file.");
        out.write(magic.data(),magic.size());put(out,formatVersion);put(out,generatorVersion);put(out,graph.nodes.size());
        uint64_t budget=maxValues;
        for(const auto& n:graph.nodes) {
            if(n->values.size()>budget) fail("Too many stroke points.");budget-=n->values.size();
            put(out,uint8_t(n->kind));put(out,n->inputs.size());for(const auto& input:n->inputs) put(out,graph.indices.at(input.get()));
            state(out,n->state,n->inputs.empty()?StrokeState{}:n->inputs[0]->state);values(out,*n);
        }
        put(out,roots.size());
        for(size_t i=0;i<roots.size();++i) {
            const auto& layer=image.layer(int(i));put(out,graph.indices.at(roots[i].get()));text(out,layer.layerName);
            if(!std::isfinite(layer.layerGain) || layer.layerGain<0 || layer.layerGain>4) fail("Invalid layer gain.");
            number(out,layer.layerGain);put(out,(layer.muted?1:0)|(layer.visible?2:0));
        }
        if(out.tellp()<0 || uint64_t(out.tellp())>maxBytes) fail("Stroke project is too large.");
        out.close();if(!out) fail("Could not finish writing project.");
#ifdef _WIN32
        if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) fail("Could not replace project file.");
#else
        std::filesystem::rename(temp,path);
#endif
        error.clear();return true;
    } catch(const std::exception& e) {error=e.what();std::error_code ignored;std::filesystem::remove(temp,ignored);return false;}
}
ProjectResult loadProject(const std::filesystem::path& path,ImportControl* control) {
    try {
        if(control) {control->checkpoint();control->phase=ImportPhase::Reading;}
        std::ifstream in(path,std::ios::binary);if(!in) fail("Could not open project.");
        if(std::filesystem::file_size(path)>maxBytes) fail("This is an old or oversized project. Only the new stroke format is supported.");
        std::array<char,8> header{};in.read(header.data(),header.size());
        if(header!=magic) fail("This file uses an old or unsupported project format. Only stroke projects are supported; conversion is not available.");
        if(get(in)!=formatVersion) fail("Unsupported stroke project version.");
        if(get(in)!=generatorVersion) fail("Unsupported sound generator version.");
        auto count=bounded(in,maxNodes);if(!count) fail("Project has no stroke document.");
        std::vector<StrokeSource> nodes;nodes.reserve(size_t(count));std::vector<size_t> uses(size_t(count),0);uint64_t budget=maxValues;
        for(uint64_t i=0;i<count;++i) {
            if(control) control->checkpoint();auto n=std::make_shared<StrokeOperation>();
            n->kind=StrokeOp(bounded(in,uint8_t(StrokeOp::Rebase)));auto dependencies=bounded(in,2);
            for(uint64_t j=0;j<dependencies;++j) {auto index=get(in);if(index>=i) fail("Invalid or cyclic stroke dependency.");n->inputs.push_back(nodes[size_t(index)]);++uses[size_t(index)];}
            n->state=state(in,n->inputs.empty()?StrokeState{}:n->inputs[0]->state);values(in,*n,budget);validate(*n);nodes.push_back(std::move(n));
        }
        struct Layer {size_t index;std::string name;float gain;unsigned flags;};std::vector<Layer> layers;
        auto layerCount=bounded(in,Spectrogram::maxLayers);if(!layerCount) fail("Project has no layers.");
        for(uint64_t i=0;i<layerCount;++i) {
            auto index=bounded(in,count-1);auto name=text(in);auto gain=number(in);if(gain<0 || gain>4) fail("Invalid layer gain.");auto flags=bounded(in,3);
            layers.push_back({size_t(index),std::move(name),float(gain),unsigned(flags)});++uses[size_t(index)];
        }
        if(in.peek()!=std::char_traits<char>::eof()) fail("Unexpected trailing project data.");
        for(auto references:uses) if(!references) fail("Project contains unused stroke objects.");
        if(control) control->phase=ImportPhase::Rendering;
        auto compiled=compileStrokes(nodes,std::move(uses),control);
        Spectrogram project;
        for(size_t i=0;i<layers.size();++i) {
            auto& l=layers[i];auto s=*compiled[l.index];s.layerIdentity=Spectrogram::newLayerIdentity();s.layerName=std::move(l.name);s.layerGain=l.gain;s.muted=(l.flags&1)!=0;s.visible=(l.flags&2)!=0;
            if(i==0) project=std::move(s);else project.layers.push_back(std::move(s));
        }
        if(control) control->checkpoint();return {std::move(project),{}};
    } catch(const ImportCancelled&) {return {{},{},true};}
      catch(const std::exception& e) {return {{},e.what()};}
}
}
