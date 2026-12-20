#pragma once
#include "WorkActivity.h"
#include "imgui.h"
#include <array>
#include <cmath>

namespace drawdaw {
class BackgroundActivity {
public:
    enum Kind {Stroke,Audio,Canvas,SpectrumCanvas,Spectrum,Pan,Selection,Mode,Open,Save,Dump,Export,Preferences,Memory,Count};
    using Statuses=std::array<WorkStatus,Count>;
    static constexpr float width=116,height=30;
private:
    struct Definition {const char* name;ImU32 color;};
    static constexpr std::array<Definition,Count> definitions={{{"Stroke processing",IM_COL32(66,145,255,255)},
        {"Audio synthesis",IM_COL32(42,218,242,255)},{"Canvas rendering",IM_COL32(68,211,122,255)},
        {"Spectrogram rendering",IM_COL32(178,224,73,255)},{"Spectrogram analysis",IM_COL32(181,122,255,255)},
        {"Pan overlay",IM_COL32(255,170,61,255)},{"Selection edits",IM_COL32(247,216,67,255)},
        {"Mode switching",IM_COL32(244,113,196,255)},{"Opening projects",IM_COL32(129,151,255,255)},
        {"Saving projects",IM_COL32(44,197,167,255)},{"Debug sample dump",IM_COL32(255,99,112,255)},
        {"MP3 encoding",IM_COL32(247,143,108,255)},{"Saving preferences",IM_COL32(218,197,150,255)},
        {"Memory cleanup",IM_COL32(157,179,204,255)}}};
    std::array<uint64_t,Count> starts{},seenStarts{},seenRevision{};
    std::array<double,Count> visibleUntil{};
public:
    void started(Kind kind) {++starts[kind];}
    void draw(ImVec2 position,const Statuses& states) {
        auto cursor=ImGui::GetCursorScreenPos();ImGui::SetCursorScreenPos(position);
        ImGui::InvisibleButton("##background-activity",{width,height});
        auto* dl=ImGui::GetWindowDrawList();
        dl->AddRectFilled(position,{position.x+width,position.y+height},IM_COL32(9,15,24,255),3);
        dl->AddRect(position,{position.x+width,position.y+height},IM_COL32(55,76,99,255),3);
        double now=ImGui::GetTime();std::array<bool,Count> lit{};
        for(int i=0;i<Count;++i) {
            if(states[i].busy || states[i].revision!=seenRevision[i] || starts[i]!=seenStarts[i]) visibleUntil[i]=now+.25;
            seenRevision[i]=states[i].revision;seenStarts[i]=starts[i];lit[i]=visibleUntil[i]>now;
            ImVec2 center{position.x+10+(i%7)*16.0f,position.y+8+(i/7)*14.0f};
            float pulse=.35f+.65f*float(.5+.5*std::sin(now*2*3.141592653589793*2));
            ImVec4 color=ImGui::ColorConvertU32ToFloat4(definitions[i].color);
            color.w=lit[i]?pulse:.18f;
            dl->AddCircleFilled(center,lit[i]?3.6f:2.7f,ImGui::ColorConvertFloat4ToU32(color),16);
            if(lit[i]) {color.w=.18f;dl->AddCircle(center,5,ImGui::ColorConvertFloat4ToU32(color),16);}
        }
        if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::BeginTooltip();ImGui::TextUnformatted("Background activity");
            ImGui::TextDisabled("Blinking: working / dim: idle");ImGui::Separator();
            for(int i=0;i<Count;++i) {
                auto point=ImGui::GetCursorScreenPos();ImGui::Dummy({10,ImGui::GetTextLineHeight()});
                ImGui::GetWindowDrawList()->AddCircleFilled({point.x+4,point.y+ImGui::GetTextLineHeight()*.5f},3.5f,definitions[i].color,16);
                ImGui::SameLine();ImGui::Text("%s: %s",definitions[i].name,states[i].busy?"working":lit[i]?"just completed":"idle");
            }
            ImGui::EndTooltip();
        }
        ImGui::SetCursorScreenPos(cursor);
    }
};
}
