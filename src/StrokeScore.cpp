#include "StrokeScore.h"
#include <charconv>
#include <algorithm>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace drawdaw {
namespace {
double pitch(std::string_view token) {
    auto end=token.data()+token.size();
    double hz=0;
    auto parsed=std::from_chars(token.data(),end,hz);
    if(parsed.ec==std::errc{} && parsed.ptr==end) return hz;
    constexpr std::string_view names="C D EF G A B";
    if(token.size()<2 || token.front()==' ') return 0;
    auto index=names.find(token.front());
    if(index==names.npos) return 0;
    int semitone=int(index);
    token.remove_prefix(1);
    if(token.front()=='#' || token.front()=='b') {
        semitone+=token.front()=='#'?1:-1;
        token.remove_prefix(1);
    }
    int octave=0;
    auto scale=std::from_chars(token.data(),end,octave);
    if(scale.ec!=std::errc{} || scale.ptr!=end || octave< -6 || octave>10) return 0;
    return 440*std::exp2((12*(octave+1)+semitone-69)/12.);
}
}
std::vector<ScoreNote> parseScore(std::string_view text) {
    std::vector<ScoreNote> notes;
    std::istringstream lines{std::string(text)};
    std::string line;
    int number=0;
    while(std::getline(lines,line)) {
        ++number;
        std::replace(line.begin(),line.end(),',',' ');
        std::istringstream row(line);row.imbue(std::locale::classic());
        row>>std::ws;
        if(row.eof() || row.peek()=='#') continue;
        ScoreNote n{};
        std::string key,extra;
        if(!(row>>n.start>>n.end>>key>>n.strength) || (row>>extra) ||
           !(n.start>=0 && n.end>n.start && n.end<=120 && n.strength>0 && n.strength<=1) ||
           !((n.hz=pitch(key))>=1 && n.hz<=20000))
            throw std::runtime_error("Line "+std::to_string(number)+". Use start, end (0-120 s), note or Hz, strength (0-1].");
        notes.push_back(n);
    }
    if(notes.empty()) throw std::runtime_error("Enter at least one note.");
    return notes;
}
std::string layerScore(const Spectrogram& layer) {
    std::vector<ScoreNote> notes;
    for(auto node=layer.strokes;node;node=node->inputs.empty()?nullptr:node->inputs.front()) {
        if(node==layer.strokes && node->kind==StrokeOp::Tail) continue;
        if(node->kind==StrokeOp::Empty || node->kind==StrokeOp::Configure || node->kind==StrokeOp::Mode) continue;
        auto& a=node->values;
        if(node->kind!=StrokeOp::Instrument || instrumentPathEnd(a)!=27 || a[22]!=a[25] || a[23]!=a[26])
            throw std::runtime_error("Only straight notes with constant pressure and no later edits can be listed.");
        notes.push_back({a[21],a[24],a[22],float(a[23])});
        if(notes.size()>1000) throw std::runtime_error("Too many notes for the editor.");
    }
    std::ostringstream out;out.imbue(std::locale::classic());
    auto number=[](auto value) {
        char buf[64];
        auto end=std::to_chars(buf,buf+sizeof(buf),value).ptr;
        return std::string(buf,end);
    };
    for(auto i=notes.rbegin();i!=notes.rend();++i)
        out<<number(i->start)<<' '<<number(i->end)<<' '<<number(i->hz)<<' '<<number(i->strength)<<'\n';
    return out.str();
}
void paintScore(Spectrogram& layer,std::span<const ScoreNote> notes,const InstrumentSettings& settings,
                WaveMix wave,bool replace,ImportControl* control) {
    if(!layer.instrumentMode || notes.empty()) throw std::runtime_error("Choose an Instrument layer and enter notes.");
    auto result=layer;
    if(replace) result.clear();
    for(size_t i=0;i<notes.size();++i) {
        if(control) control->checkpoint();
        auto& n=notes[i];
        InstrumentPoint path[]={{n.start,n.hz,n.strength},{n.end,n.hz,n.strength}};
        if(!paintInstrument(result,path,settings,wave,0) || result.lengthSamples>120*Spectrogram::sampleRate)
            throw std::runtime_error("Note "+std::to_string(i+1)+" was silent or its tail exceeded 120 seconds.");
        if(control) control->report(float(i+1)/notes.size());
    }
    if(control) control->checkpoint();
    layer=std::move(result);
}
}
