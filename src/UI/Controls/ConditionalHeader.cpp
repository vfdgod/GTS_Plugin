#include "UI/Controls/ConditionalHeader.hpp"
#include "Extensions/Localization.hpp"

namespace ImGuiEx {

    bool ConditionalHeader(const std::string& a_label, const std::string& a_ConditionText, bool a_condition, bool a_defaultopen) {
        ImGui::BeginDisabled(!a_condition);
        auto flags = a_condition && a_defaultopen ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None;
        const std::string localizedLabel = GTS::L10n::TextStr(a_label);
        const std::string localizedCond = a_ConditionText.empty() ? std::string{} : GTS::L10n::TextStr(a_ConditionText);
        const std::string headerText = (!localizedCond.empty() && !a_condition ? localizedLabel + " - " + localizedCond : localizedLabel) + "###" + a_label;
        bool res = ImGui::CollapsingHeader(headerText.c_str(), flags);
        ImGui::EndDisabled();
        return res;
    }

}

