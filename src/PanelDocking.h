#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <array>
#include <string_view>

namespace drawdaw {
// Keep ImGui's tab grouping and add generous edge targets for panel splits.
// Dock requests use ImGui's queue so resizing and layout persistence stay native.
class PanelDocking {
    struct Target {
        ImGuiWindow* window=nullptr;
        ImGuiDockNode* node=nullptr;
        ImGuiDir direction=ImGuiDir_None;
        ImRect preview;
        float ratio=.5f;
        bool outer=false;
    };
    ImGuiID payload=0,headerDrag=0;
    bool enabled=true;
    static bool isPanel(const ImGuiWindow* window) {
        if(window) for(const char* name:panelNames) if(std::string_view(window->Name)==name) return true;
        return false;
    }
    static ImGuiWindow* movingPanel() {
        auto* moving=ImGui::GetCurrentContext()->MovingWindow;
        if(isPanel(moving) && (!moving->DockNode || moving->DockNode->Windows.Size==1)) return moving;
        auto* node=moving?moving->DockNodeAsHost:nullptr;
        return node && node->Windows.Size==1 && isPanel(node->VisibleWindow)?node->VisibleWindow:nullptr;
    }
    static Target edgeTarget(ImGuiWindow* window,ImGuiDockNode* node,ImRect bounds,ImVec2 point,float band,float ratio,bool outer) {
        Target result;
        if(!bounds.Contains(point)) return result;
        float distances[]={point.x-bounds.Min.x,bounds.Max.x-point.x,point.y-bounds.Min.y,bounds.Max.y-point.y};
        float widths[]={bounds.GetWidth(),bounds.GetWidth(),bounds.GetHeight(),bounds.GetHeight()};
        int nearest=-1;float best=1;
        for(int i=0;i<4;++i) if(distances[i]<=std::min(band,widths[i]*.25f) && distances[i]/widths[i]<best) {
            best=distances[i]/widths[i];nearest=i;
        }
        if(nearest<0) return result;
        result={window,node,ImGuiDir(nearest),bounds,ratio,outer};
        if(nearest==ImGuiDir_Left) result.preview.Max.x=bounds.Min.x+bounds.GetWidth()*ratio;
        if(nearest==ImGuiDir_Right) result.preview.Min.x=bounds.Max.x-bounds.GetWidth()*ratio;
        if(nearest==ImGuiDir_Up) result.preview.Max.y=bounds.Min.y+bounds.GetHeight()*ratio;
        if(nearest==ImGuiDir_Down) result.preview.Min.y=bounds.Max.y-bounds.GetHeight()*ratio;
        return result;
    }
    Target target(ImGuiID dockspace,ImGuiWindow* source) const {
        auto point=ImGui::GetIO().MousePos;
        for(const char* name:panelNames) {
            auto* window=ImGui::FindWindowByName(name);
            if(!window || window==source || !window->WasActive || window->Hidden || window->Collapsed) continue;
            if(source->DockNode && source->DockNode==window->DockNode) continue;
            auto bounds=window->Rect();
            // The title/tab bar remains an unambiguous target for tab grouping.
            if(bounds.Contains(point) && point.y<bounds.Min.y+ImGui::GetFrameHeight()) return {};
            auto result=edgeTarget(window,window->DockNode,bounds,point,64,.5f,false);
            if(result.direction!=ImGuiDir_None) return result;
        }
        auto* root=ImGui::DockBuilderGetNode(dockspace);
        if(root) {
            ImRect bounds(root->Pos,{root->Pos.x+root->Size.x,root->Pos.y+root->Size.y});
            return edgeTarget(nullptr,root,bounds,point,28,.25f,true);
        }
        return {};
    }
public:
    static constexpr std::array panelNames={"Brush","Layers","Waveform"};
    void beginFrame(ImGuiID dockspace,bool interactive) {
        enabled=interactive;
        if(!enabled) {payload=headerDrag=0;return;}
        if(!ImGui::IsMouseReleased(ImGuiMouseButton_Left)) return;
        auto* source=payload?ImGui::FindWindowByID(payload):nullptr;
        if(source) {
            auto drop=target(dockspace,source);
            if(drop.direction!=ImGuiDir_None) {
                // Run before native dock targets submit delivery this frame.
                ImGui::ClearDragDrop();ImGui::ClearActiveID();
                ImGui::DockContextQueueDock(ImGui::GetCurrentContext(),drop.window,drop.node,source,drop.direction,(drop.direction==ImGuiDir_Right || drop.direction==ImGuiDir_Down)?1-drop.ratio:drop.ratio,drop.outer);
            }
        }
        payload=0;
    }
    void finishFrame(ImGuiID dockspace) {
        if(!enabled) return;
        auto& context=*ImGui::GetCurrentContext();
        // Extend the existing empty-title-bar interaction only for single tabs.
        // Grouped tabs retain ImGui's individual-tab/group drag behavior.
        if(!ImGui::IsMouseDown(ImGuiMouseButton_Left)) headerDrag=0;
        if(ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
           !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel))
            for(const char* name:panelNames) {
                auto* window=ImGui::FindWindowByName(name);
                auto* node=window?window->DockNode:nullptr;
                if(!window || !window->WasActive || window->Hidden || !node || node->Windows.Size!=1 || !node->HostWindow || !node->TabBar) continue;
                auto* hovered=context.HoveredWindow;
                if(!hovered || hovered->RootWindowDockTree!=node->HostWindow->RootWindowDockTree) continue;
                ImRect emptyBar(node->Pos,{node->Pos.x+node->Size.x-ImGui::GetFrameHeight(),node->Pos.y+ImGui::GetFrameHeight()});
                emptyBar.Min.x+=ImGui::GetFrameHeight();
                for(const auto& tab:node->TabBar->Tabs)
                    emptyBar.Min.x=std::max(emptyBar.Min.x,node->TabBar->BarRect.Min.x+tab.Offset+tab.Width);
                if(emptyBar.Contains(context.IO.MouseClickedPos[0])) headerDrag=window->ID;
            }
        if(headerDrag && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && !context.MovingWindow) {
            auto* window=ImGui::FindWindowByID(headerDrag);
            if(window && window->DockNode && window->DockNode->Windows.Size==1)
                ImGui::StartMouseMovingWindowOrNode(window,window->DockNode,true);
            headerDrag=0;
        }
        if(auto* source=movingPanel();source && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            payload=source->ID;
            auto drop=target(dockspace,source);
            if(drop.direction!=ImGuiDir_None) {
                auto* draw=ImGui::GetForegroundDrawList();
                draw->AddRectFilled(drop.preview.Min,drop.preview.Max,IM_COL32(70,207,182,65),4);
                draw->AddRect(drop.preview.Min,drop.preview.Max,IM_COL32(97,226,201,230),4,0,2);
                const char* label=drop.direction==ImGuiDir_Up?"Dock above":drop.direction==ImGuiDir_Down?"Dock below":drop.direction==ImGuiDir_Left?"Dock left":"Dock right";
                draw->AddText({drop.preview.Min.x+8,drop.preview.Min.y+8},IM_COL32(225,255,249,255),label);
            }
        } else if(!ImGui::IsMouseDown(ImGuiMouseButton_Left)) payload=0;
    }
};
}
