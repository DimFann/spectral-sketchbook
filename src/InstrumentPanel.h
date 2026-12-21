#pragma once
#include "AudioEngine.h"
#include "Preferences.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <map>

namespace drawdaw {
class InstrumentPanel {
    struct Recall {size_t index;InstrumentSettings settings;WaveMix wave;};
    std::map<std::string,Recall> memory;
    std::vector<InstrumentPatch> patches=factoryInstruments();
    std::vector<std::string> favorites;
    size_t current=0;
    char name[64]{};
    static std::string key(const InstrumentPatch& patch) {return patch.family+"/"+patch.name;}
    static WaveMix tone(WaveMix w) {w.left=w.right=0;return w;}
    static void load(Brush& brush,InstrumentSettings settings,WaveMix wave) {
        float pan=brush.wave.pan();
        brush.instrument=settings;
        wave.left=(1-pan)*.5f;wave.right=(1+pan)*.5f;
        brush.wave=wave;
    }
    void select(Brush& brush,size_t index,bool recall=false) {
        auto& family=patches[current].family;
        auto& patch=patches[index];
        if(family!=patch.family) {
            memory[family]={current,brush.instrument,brush.wave};
            auto saved=memory.find(patch.family);
            if(recall && saved!=memory.end()) {
                auto& value=saved->second;
                current=value.index;
                load(brush,value.settings,value.wave);
                return;
            }
        } else if(recall) return;
        current=index;
        load(brush,patch.settings,patch.wave);
    }
public:
    explicit InstrumentPanel(const Preferences& prefs):favorites(prefs.instrumentFavorites) {
        patches.insert(patches.end(),prefs.customInstruments.begin(),prefs.customInstruments.end());
        bool found=false;
        for(size_t i=0;i<patches.size();++i) {
            auto& patch=patches[i];
            if(patch.settings.preset!=prefs.drawBrush.instrument.preset) continue;
            if(!found) {current=i;found=true;}
            if(key(patch)==prefs.instrumentChoice) {current=i;break;}
        }
    }
    const std::string& presetName() const {return patches[current].name;}
    void capture(Preferences& prefs) const {
        prefs.instrumentChoice=key(patches[current]);
        prefs.instrumentFavorites=favorites;
        prefs.customInstruments.assign(patches.begin()+factoryInstruments().size(),patches.end());
    }
    void draw(Brush& brush,AudioEngine& audio,auto tip,auto record) {
        auto favorite=[&](size_t i){return std::find(favorites.begin(),favorites.end(),key(patches[i]))!=favorites.end();};
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2{5,3});
        float labelWidth=ImGui::CalcTextSize("Preset*").x+5;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Type");
        ImGui::SameLine(labelWidth);
        ImGui::SetNextItemWidth(-ImGui::CalcTextSize("1 hit").x-6);
        bool open=ImGui::BeginCombo("##instrument",patches[current].family.c_str(),ImGuiComboFlags_HeightLargest);
        record(false);
        if(!open) tip("Choose a family. Returning to it recalls your last sound and adjustments.");
        if(open) {
            std::string previous;
            for(size_t i=0;i<factoryInstruments().size();++i) {
                auto& family=patches[i].family;
                if(family==previous) continue;
                previous=family;
                if(family=="Kick") ImGui::SeparatorText("Drums");
                if(family=="Keys") ImGui::SeparatorText("Melodic");
                if(family=="Bell") ImGui::SeparatorText("Tuned percussion");
                if(family=="Synth Lead") ImGui::SeparatorText("Synthesis");
                if(ImGui::Selectable(family.c_str(),family==patches[current].family)) select(brush,i,true);
                if(family=="Kick") record(true);
            }
            ImGui::EndCombo();
        }
        auto& settings=brush.instrument;
        auto modified=[&]{return settings!=patches[current].settings || tone(brush.wave)!=tone(patches[current].wave);};
        ImGui::SameLine();
        ImGui::TextDisabled("%s",instrumentInfo(settings.preset).sustained?"Hold":"1 hit");
        tip(instrumentInfo(settings.preset).description);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(modified()?"Preset*":"Preset");
        ImGui::SameLine(labelWidth);
        auto step=[&](int direction) {
            size_t i=current;
            do {i=(i+patches.size()+direction)%patches.size();} while(patches[i].family!=patches[current].family);
            select(brush,i);
        };
        if(ImGui::ArrowButton("##prev",ImGuiDir_Left)) step(-1);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-ImGui::GetFrameHeight()-ImGui::GetStyle().ItemSpacing.x);
        if(ImGui::BeginCombo("##preset",patches[current].name.c_str())) {
            auto family=patches[current].family;
            if(!favorites.empty()) ImGui::SeparatorText("Pinned");
            for(size_t i=0;i<patches.size();++i) if(favorite(i))
                if(ImGui::Selectable(key(patches[i]).c_str(),i==current)) select(brush,i);
            ImGui::SeparatorText(family.c_str());
            for(size_t i=0;i<patches.size();++i) if(patches[i].family==family) {
                if(ImGui::Selectable(patches[i].name.c_str(),i==current)) select(brush,i);
                tip(instrumentInfo(patches[i].settings.preset).description);
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if(ImGui::ArrowButton("##next",ImGuiDir_Right)) step(1);
        ImGui::BeginDisabled(!audio.available());
        if(ImGui::Button("Audition")) {
            auto& f=patches[current].family;
            double hz=f=="Kick" || f=="Bass"?55:f=="Snare"?180:f=="Tom"?120:
                f=="Hi-Hat" || f=="Cymbal" || f=="Bell" || f=="Noise / FX"?440:261.6256;
            audio.audition(settings,brush.wave,hz);
        }
        ImGui::EndDisabled();
        tip("Play a single example at the current pan without drawing or moving playback.");
        ImGui::SameLine();
        if(ImGui::Button("Reset")) select(brush,current);
        tip("Restore this preset and its waveform. Stereo pan stays where you set it.");
        if(ImGui::GetContentRegionAvail().x>=ImGui::CalcTextSize("AuditionResetUnpinSave as").x+
                8*ImGui::GetStyle().FramePadding.x+3*ImGui::GetStyle().ItemSpacing.x) ImGui::SameLine();
        if(ImGui::Button(favorite(current)?"Unpin":"Pin")) {
            auto id=key(patches[current]);
            if(favorite(current)) std::erase(favorites,id);else favorites.push_back(id);
        }
        tip("Pinned sounds appear at the top of the preset list in every family.");
        ImGui::SameLine();
        if(ImGui::Button("Save as")) {name[0]=0;ImGui::OpenPopup("Save instrument");}
        if(ImGui::BeginPopup("Save instrument")) {
            ImGui::InputText("Name",name,sizeof(name));
            std::string label=name;
            bool invalid=label.find_first_not_of(" ")==std::string::npos || label.find('#')!=std::string::npos;
            for(auto& p:patches) if(p.family==patches[current].family && p.name==label) invalid=true;
            ImGui::BeginDisabled(invalid);
            if(ImGui::Button("Save")) {
                patches.push_back({patches[current].family,label,settings,tone(brush.wave)});
                current=patches.size()-1;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();if(ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
            if(invalid && !label.empty()) ImGui::TextUnformatted("Use a unique name without #.");
            ImGui::EndPopup();
        }
        ImGui::Separator();
        auto controls=instrumentControls(settings.preset);
        float width=0;
        for(auto& c:controls) width=std::max(width,ImGui::CalcTextSize(c.label).x);
        for(auto& c:recordingControls()) width=std::max(width,ImGui::CalcTextSize(c.label).x);
        auto slider=[&](const InstrumentControl& c) {
            ImGui::SetNextItemWidth(std::max(40.f,ImGui::GetContentRegionAvail().x-width-12));
            ImGui::SliderFloat(c.label,&(settings.*c.value),c.minimum,c.maximum,c.format,ImGuiSliderFlags_AlwaysClamp);
            if(ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                ImGui::ClearActiveID();
                settings.*c.value=patches[current].settings.*c.value;
            }
            tip(c.tooltip);
        };
        for(size_t i=0;i<controls.size();++i) {
            if(i==4 && !ImGui::CollapsingHeader("Fine controls")) break;
            slider(controls[i]);
        }
        if(ImGui::CollapsingHeader("Room and recording")) {
            ImGui::TextDisabled("Bass -     Mic side     + Treble");
            auto recording=recordingControls();
            for(auto& c:recording) {
                bool inactive=(c.value==&InstrumentSettings::micDistance || c.value==&InstrumentSettings::micWidth)?
                    settings.micSide==0:(c.value!=&InstrumentSettings::micSide && c.value!=&InstrumentSettings::roomMix && settings.roomMix==0);
                ImGui::BeginDisabled(inactive);
                slider(c);
                ImGui::EndDisabled();
            }
            if(ImGui::SmallButton("Reset recording"))
                for(auto& c:recording) settings.*c.value=patches[current].settings.*c.value;
        }
        ImGui::PopStyleVar();
        ImGui::TextDisabled("Barrel shapes tone and pan");
        ImGui::Separator();
    }
};
}
