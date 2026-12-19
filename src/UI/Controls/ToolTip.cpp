#include "UI/Controls/ToolTip.hpp"
#include "Extensions/Localization.hpp"

namespace ImGuiEx {

    constexpr float TooltipDelay = 0.45f; //sec

    void Tooltip(const char* a_tip, bool a_noDelay) {
        if (!a_tip) return;
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && (GImGui->HoveredIdTimer > TooltipDelay || a_noDelay)) {
            ImGui::SetTooltip("%s", GTS::L10n::TooltipText(a_tip));
        }
    }
}
