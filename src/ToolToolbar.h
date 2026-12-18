#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>

namespace drawdaw {
// A fixed-width outer strip, deliberately separate from the panel dock tree.
// Native panel splits, tab groups and resize handles cannot absorb the toolbar.
class ToolToolbar {
    bool dragging=false,horizontal=false;
    ImVec2 dragOffset{};
    int candidate=-1;
    static ImRect strip(const ImGuiViewport& vp,int edge) {
        ImRect r(vp.WorkPos,{vp.WorkPos.x+vp.WorkSize.x,vp.WorkPos.y+vp.WorkSize.y});
        if(edge==0) r.Max.x=r.Min.x+34;
        if(edge==1) r.Min.x=r.Max.x-34;
        if(edge==2) r.Max.y=r.Min.y+34;
        if(edge==3) r.Min.y=r.Max.y-34;
        return r;
    }
public:
    int edge=0; // Left, right, top, bottom, or -1 for floating.
    ImVec2 floatingPos{80,80};
    bool isHorizontal() const {return horizontal;}
    bool isDragging() const {return dragging;}
    static void migrateLegacyDock() {
        auto* old=ImGui::FindWindowSettingsByID(ImHashStr("Tools"));
        if(!old || !old->DockId) return;
        auto id=old->DockId;old->DockId=0;old->DockOrder=-1;
        auto& settings=ImGui::GetCurrentContext()->SettingsWindows;
        bool shared=false;
        for(auto* other=settings.begin();other;other=settings.next_chunk(other))
            if(other->DockId==id) shared=true;
        auto* node=ImGui::DockBuilderGetNode(id);
        if(!shared && node && node->IsLeafNode()) ImGui::DockBuilderRemoveNode(id);
        ImGui::MarkIniSettingsDirty();
    }
    template<class Buttons> ImGuiViewport draw(const ImGuiViewport& vp,bool visible,bool interactive,Buttons buttons) {
        ImGuiViewport inside=vp;
        if(!visible) {dragging=false;return inside;}
        if(!interactive) dragging=false;
        auto mouse=ImGui::GetIO().MousePos;
        candidate=-1;
        if(dragging) {
            floatingPos={mouse.x-dragOffset.x,mouse.y-dragOffset.y};
            ImRect bounds(vp.WorkPos,{vp.WorkPos.x+vp.WorkSize.x,vp.WorkPos.y+vp.WorkSize.y});
            if(bounds.Contains(mouse)) {
                float distances[]={mouse.x-bounds.Min.x,bounds.Max.x-mouse.x,mouse.y-bounds.Min.y,bounds.Max.y-mouse.y};
                float nearest=40;
                for(int i=0;i<4;++i) if(distances[i]<nearest) {nearest=distances[i];candidate=i;}
            }
            if(!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {edge=candidate;dragging=false;}
        }
        if(edge>=0) horizontal=edge>=2;
        ImRect bounds=edge>=0?strip(vp,edge):ImRect(floatingPos,{floatingPos.x+(horizontal?108:34),floatingPos.y+(horizontal?34:108)});
        if(edge==0) {inside.WorkPos.x+=34;inside.WorkSize.x-=34;}
        if(edge==1) inside.WorkSize.x-=34;
        if(edge==2) {inside.WorkPos.y+=34;inside.WorkSize.y-=34;}
        if(edge==3) inside.WorkSize.y-=34;
        ImGui::SetNextWindowDockID(0,ImGuiCond_Always);
        ImGui::SetNextWindowPos(bounds.Min);
        ImGui::SetNextWindowSize(bounds.GetSize());
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{1,1});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize,{1,1});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,0);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0);
        ImGui::PushStyleColor(ImGuiCol_WindowBg,IM_COL32(23,34,46,255));
        ImGui::Begin("Tools",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoResize|
            ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse|ImGuiWindowFlags_NoSavedSettings);
        // Keep the unused length visibly part of the toolbar, including its
        // boundary with the inward panel area, rather than just framing buttons.
        auto* background=ImGui::GetWindowDrawList();
        constexpr ImU32 divider=IM_COL32(68,92,111,255);
        if(edge==0) background->AddLine({bounds.Max.x-.5f,bounds.Min.y},{bounds.Max.x-.5f,bounds.Max.y},divider);
        else if(edge==1) background->AddLine({bounds.Min.x+.5f,bounds.Min.y},{bounds.Min.x+.5f,bounds.Max.y},divider);
        else if(edge==2) background->AddLine({bounds.Min.x,bounds.Max.y-.5f},{bounds.Max.x,bounds.Max.y-.5f},divider);
        else if(edge==3) background->AddLine({bounds.Min.x,bounds.Min.y+.5f},{bounds.Max.x,bounds.Min.y+.5f},divider);
        else background->AddRect(bounds.Min,{bounds.Max.x-.5f,bounds.Max.y-.5f},divider);
        ImGui::BeginDisabled(!interactive);
        ImGui::InvisibleButton("##grip",horizontal?ImVec2{6,32}:ImVec2{32,6});
        bool grip=ImGui::IsItemActive();
        auto* draw=ImGui::GetWindowDrawList();
        auto start=ImGui::GetItemRectMin();
        for(int i=0;i<2;++i) {
            ImVec2 a=horizontal?ImVec2{start.x+2+i*2,start.y+5}:ImVec2{start.x+5,start.y+2+i*2};
            ImVec2 b=horizontal?ImVec2{a.x,start.y+27}:ImVec2{start.x+27,a.y};
            draw->AddLine(a,b,IM_COL32(133,150,169,180));
        }
        buttons(horizontal);
        bool blank=ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered();
        if(interactive && !dragging && ((grip && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) || (blank && ImGui::IsMouseClicked(ImGuiMouseButton_Left)))) {
            dragOffset=horizontal?ImVec2{4,16}:ImVec2{16,4};
            floatingPos={mouse.x-dragOffset.x,mouse.y-dragOffset.y};edge=-1;dragging=true;
        }
        if(dragging) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        ImGui::EndDisabled();ImGui::End();ImGui::PopStyleColor();ImGui::PopStyleVar(4);
        if(dragging && candidate>=0) {
            auto target=strip(vp,candidate);auto* foreground=ImGui::GetForegroundDrawList();
            foreground->AddRectFilled(target.Min,target.Max,IM_COL32(70,207,182,100));
            foreground->AddRect(target.Min,target.Max,IM_COL32(97,226,201,255));
        }
        return inside;
    }
};
}
