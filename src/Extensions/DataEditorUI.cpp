#include "Extensions/DataEditorUI.hpp"
#include "Extensions/ShrinkRecall.hpp"

#include "Config/Config.hpp"
#include "Data/Persistent.hpp"
#include "Data/Runtime.hpp"
#include "Managers/Animation/Utils/CooldownManager.hpp"
#include "Scale/Scale.hpp"
#include "Systems/Events/EventDispatcher.hpp"
#include "UI/Controls/Button.hpp"
#include "UI/Controls/CheckBox.hpp"
#include "UI/Controls/Slider.hpp"
#include "UI/Controls/Text.hpp"
#include "UI/Controls/ToolTip.hpp"
#include "UI/Core/ImUtil.hpp"
#include "UI/GTSMenu.hpp"
#include "Utils/Actor/AV.hpp"
#include "Utils/Actor/ActorBools.hpp"

namespace GTS::Ext {

    namespace {
        enum class TargetSource : int {
            kPlayer = 0,
            kCrosshair,
            kFollower
        };

        const char* SafeActorName(Actor* a_actor) {
            if (!a_actor) {
                return "None";
            }
            if (const char* displayName = a_actor->GetDisplayFullName(); displayName && displayName[0] != '\0') {
                return displayName;
            }
            if (const char* baseName = a_actor->GetName(); baseName && baseName[0] != '\0') {
                return baseName;
            }
            return "Unknown";
        }

        Actor* ResolveCrosshairActor() {
            if (const auto pickData = CrosshairPickData::GetSingleton()) {
                if (const auto handle = pickData->targetActor) {
                    if (const auto ref = handle.get().get()) {
                        return skyrim_cast<Actor*>(ref);
                    }
                }
            }
            return nullptr;
        }

        void ApplyTargetScale(Actor* a_actor, float a_absoluteScale, bool a_instant) {
            if (!a_actor) {
                return;
            }
            const float clamped = std::clamp(a_absoluteScale, 0.01f, 255.0f);
            set_target_scale(a_actor, clamped);
            if (a_instant) {
                if (auto* data = Persistent::GetActorData(a_actor)) {
                    data->fVisualScale = data->fTargetScale;
                    data->fVisualScaleV = 0.0f;
                }
            }
        }
    }

    void DrawDataEditorSection() {
        static int s_source = static_cast<int>(TargetSource::kPlayer);
        static RE::FormID s_selectedFollowerId = 0;
        static ActorHandle s_pinnedCrosshairHandle = {};
        static bool s_pinCrosshair = false;
        static RE::FormID s_lastTargetId = 0;
        static float s_scaleInput = 1.0f;

        if (!ImGui::CollapsingHeader("主角 / NPC 数据快捷编辑", ImUtil::HeaderFlagsDefaultOpen)) {
            return;
        }

        ImGuiEx::HelpText(
            "使用说明",
            "可快速查看并修改主角、准星指向的 NPC 或已加载追随者的体型、上限、GTS 技能等级、任务进度及角色数据。\n"
            "如果修改后被“体型上限规则”立刻拉回，请先调整或关闭对应规则，或确保目标上限足够大。"
        );

        const char* sourceLabels[] = { "玩家", "准星目标", "已加载追随者" };
        if (ImGui::BeginCombo("编辑目标来源", sourceLabels[s_source])) {
            for (int i = 0; i < 3; ++i) {
                const bool selected = (s_source == i);
                if (ImGui::Selectable(sourceLabels[i], selected)) {
                    s_source = i;
                }
                if (selected) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }

        Actor* target = nullptr;
        if (s_source == static_cast<int>(TargetSource::kPlayer)) {
            target = PlayerCharacter::GetSingleton();
        } else if (s_source == static_cast<int>(TargetSource::kCrosshair)) {
            Actor* liveCrosshair = ResolveCrosshairActor();
            if (!s_pinCrosshair) {
                target = liveCrosshair;
                s_pinnedCrosshairHandle = liveCrosshair ? liveCrosshair->CreateRefHandle() : ActorHandle{};
            } else {
                target = s_pinnedCrosshairHandle ? s_pinnedCrosshairHandle.get().get() : nullptr;
                if (!target) {
                    s_pinCrosshair = false;
                    target = liveCrosshair;
                }
            }

            ImGuiEx::CheckBox(
                "锁定当前准星目标",
                &s_pinCrosshair,
                "开启后会持续锁定当前抓到的准星角色，便于在菜单中反复微调。"
            );
            if (liveCrosshair && s_pinCrosshair) {
                ImGui::SameLine();
                if (ImGuiEx::Button("刷新为当前准星")) {
                    s_pinnedCrosshairHandle = liveCrosshair->CreateRefHandle();
                    target = liveCrosshair;
                }
            }
        } else {
            const auto& followers = GTSMenu::WindowManager->GetCachedTeamMateList();
            for (Actor* follower : followers) {
                if (follower && follower->formID == s_selectedFollowerId) {
                    target = follower;
                    break;
                }
            }
            if (!target && !followers.empty()) {
                target = followers.front();
                s_selectedFollowerId = target ? target->formID : 0;
            }

            if (target) {
                const std::string selectedLabel = fmt::format("{} [{:08X}]", SafeActorName(target), target->formID);
                if (ImGui::BeginCombo("选择编辑追随者", selectedLabel.c_str())) {
                    for (Actor* follower : followers) {
                        if (!follower) {
                            continue;
                        }
                        const bool selected = (follower->formID == s_selectedFollowerId);
                        const std::string label = fmt::format("{} [{:08X}]", SafeActorName(follower), follower->formID);
                        if (ImGui::Selectable(label.c_str(), selected)) {
                            s_selectedFollowerId = follower->formID;
                            target = follower;
                        }
                        if (selected) {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    ImGui::EndCombo();
                }
            } else {
                s_selectedFollowerId = 0;
            }
        }

        if (!target) {
            if (s_source == static_cast<int>(TargetSource::kCrosshair)) {
                ImGui::TextDisabled("当前准星未指向任何角色，请将准星对准 NPC 后再打开菜单。");
            } else if (s_source == static_cast<int>(TargetSource::kFollower)) {
                ImGui::TextDisabled("当前没有已加载的追随者。");
            } else {
                ImGui::TextDisabled("未找到玩家角色实例。");
            }
            ImGui::Spacing();
            return;
        }

        auto* data = Persistent::GetActorData(target);
        if (!data) {
            ImGui::TextDisabled("目标尚无 GTS 持久化数据。");
            ImGui::Spacing();
            return;
        }

        const float visualScale = get_visual_scale(target);
        const float targetScale = get_target_scale(target);
        const float naturalScale = get_natural_scale(target, true);
        const float maxScale = get_max_scale(target);

        if (s_lastTargetId != target->formID) {
            s_lastTargetId = target->formID;
            s_scaleInput = targetScale;
        }

        ImGui::PushID(target);

        const char* roleTag = target->IsPlayerRef() ? "玩家" : (IsTeammate(target) ? "追随者" : "NPC");
        ImGui::Text("当前目标: %s [%08X] (%s)", SafeActorName(target), target->formID, roleTag);
        ImGui::TextDisabled(
            "显示体型: %.3fx | 目标体型: %.3fx | 自然: %.2fx | 生效上限: %.2fx",
            visualScale,
            targetScale,
            naturalScale,
            maxScale
        );
        ImGui::TextDisabled(
            "生命: %.0f/%.0f | 魔力: %.0f/%.0f | 耐力: %.0f/%.0f",
            GetAV(target, ActorValue::kHealth), GetMaxAV(target, ActorValue::kHealth),
            GetAV(target, ActorValue::kMagicka), GetMaxAV(target, ActorValue::kMagicka),
            GetAV(target, ActorValue::kStamina), GetMaxAV(target, ActorValue::kStamina)
        );

        ImGui::SeparatorText("体型与上限");

        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
        if (ImGui::InputFloat("设定体型##DataEditorScale", &s_scaleInput, 0.05f, 0.50f, "%.3fx", ImGuiInputTextFlags_AutoSelectAll)) {
            s_scaleInput = std::clamp(s_scaleInput, 0.01f, 255.0f);
        }
        ImGui::SameLine();
        if (ImGuiEx::Button("立即应用##ScaleNow", "立即将目标体型与显示体型同步到该数值（跳过平滑过渡）。")) {
            ApplyTargetScale(target, s_scaleInput, true);
        }
        ImGui::SameLine();
        if (ImGuiEx::Button("平滑应用##ScaleSmooth", "仅设置目标体型，按当前 Half-Life 平滑变化。")) {
            ApplyTargetScale(target, s_scaleInput, false);
        }

        // Quick preset buttons
        constexpr std::array<std::pair<const char*, float>, 7> presets = {{
            { "0.1x", 0.10f },
            { "0.25x", 0.25f },
            { "0.5x", 0.50f },
            { "自然", -1.0f },
            { "2x", 2.0f },
            { "5x", 5.0f },
            { "10x", 10.0f }
        }};
        for (size_t i = 0; i < presets.size(); ++i) {
            if (i > 0) {
                ImGui::SameLine();
            }
            if (ImGuiEx::Button(presets[i].first)) {
                const float val = presets[i].second < 0.0f ? naturalScale : presets[i].second;
                s_scaleInput = val;
                ApplyTargetScale(target, val, true);
            }
        }

        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
        if (ImGui::InputFloat("角色最大上限 (fMaxScale)", &data->fMaxScale, 1.0f, 10.0f, "%.2fx")) {
            data->fMaxScale = std::clamp(data->fMaxScale, 0.05f, 1000000.0f);
        }
        ImGui::SameLine();
        if (ImGuiEx::Button("默认##MaxDefault")) {
            data->fMaxScale = 65535.0f;
        }
        ImGui::SameLine();
        if (ImGuiEx::Button("无限##MaxInf")) {
            data->fMaxScale = 1000000.0f;
        }

        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
        if (ImGui::InputFloat("药水额外上限", &data->fExtraPotionMaxScale, 0.1f, 1.0f, "%.2fx")) {
            data->fExtraPotionMaxScale = std::max(0.0f, data->fExtraPotionMaxScale);
        }
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
        if (ImGui::InputFloat("质量成长上限", &data->fMassBasedLimit, 0.1f, 1.0f, "%.2fx")) {
            data->fMassBasedLimit = std::max(0.0f, data->fMassBasedLimit);
        }

        if (target->IsPlayerRef()) {
            ImGui::SeparatorText("主角 GTS 技能与解锁");

            if (auto* skillLevel = Runtime::GetGlobal(Runtime::GLOB.GTSSkillLevel)) {
                float lvl = skillLevel->value;
                if (ImGuiEx::SliderF("GTS 技能等级", &lvl, 0.0f, 100.0f, "直接修改玩家 GTS 技能树等级。", "%.0f")) {
                    skillLevel->value = std::clamp(lvl, 0.0f, 100.0f);
                }
            }
            if (auto* skillProgress = Runtime::GetGlobal(Runtime::GLOB.GTSSkillProgress)) {
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
                if (ImGui::InputFloat("技能经验进度", &skillProgress->value, 1.0f, 10.0f, "%.2f")) {
                    skillProgress->value = std::max(0.0f, skillProgress->value);
                }
            }
            if (auto* perkPoints = Runtime::GetGlobal(Runtime::GLOB.GTSSkillPerkPoints)) {
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
                if (ImGui::InputFloat("GTS 技能点数", &perkPoints->value, 1.0f, 5.0f, "%.0f")) {
                    perkPoints->value = std::max(0.0f, perkPoints->value);
                }
                ImGui::SameLine();
                if (ImGuiEx::Button("+5##Perk5")) {
                    perkPoints->value += 5.0f;
                }
                ImGui::SameLine();
                if (ImGuiEx::Button("+20##Perk20")) {
                    perkPoints->value += 20.0f;
                }
            }
            if (auto* legendary = Runtime::GetGlobal(Runtime::GLOB.GTSSkillLegendary)) {
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
                if (ImGui::InputFloat("传奇等级", &legendary->value, 1.0f, 1.0f, "%.0f")) {
                    legendary->value = std::max(0.0f, legendary->value);
                }
            }

            ImGuiEx::CheckBox(
                "解锁无限体型滑条 (UnlockMaxSizeSliders)",
                &Persistent::UnlockMaxSizeSliders.value,
                "绕过任务解锁条件，直接开放平衡页中的无上限滑条。"
            );

            if (ImGui::TreeNode("任务进度与击杀统计")) {
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
                ImGui::InputFloat("碾碎计数 (CrushCount)", &Persistent::CrushCount.value, 1.0f, 10.0f, "%.0f");
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
                ImGui::InputFloat("吞噬计数 (VoreCount)", &Persistent::VoreCount.value, 1.0f, 10.0f, "%.0f");
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
                ImGui::InputFloat("窃取体型 (StolenSize)", &Persistent::StolenSize.value, 1.0f, 10.0f, "%.1f");
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
                ImGui::InputFloat("拥抱窃取 (HugStealCount)", &Persistent::HugStealCount.value, 1.0f, 10.0f, "%.0f");
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
                ImGui::InputFloat("缩至虚无 (STNCount)", &Persistent::STNCount.value, 1.0f, 10.0f, "%.0f");
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
                ImGui::InputFloat("手部碾碎 (HandCrushed)", &Persistent::HandCrushed.value, 1.0f, 10.0f, "%.0f");
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
                ImGui::InputFloat("巨人击杀 (GiantCount)", &Persistent::GiantCount.value, 1.0f, 10.0f, "%.0f");

                if (ImGuiEx::Button("一键拉满任务计数 (999)", "将上方 7 项任务进度计数全部设为 999，便于快速解锁相关进度与 Perk。")) {
                    Persistent::CrushCount.value = 999.0f;
                    Persistent::VoreCount.value = 999.0f;
                    Persistent::StolenSize.value = 999.0f;
                    Persistent::HugStealCount.value = 999.0f;
                    Persistent::STNCount.value = 999.0f;
                    Persistent::HandCrushed.value = 999.0f;
                    Persistent::GiantCount.value = 999.0f;
                }

                if (auto* kills = Persistent::GetKillCountData(target)) {
                    int totalKills = static_cast<int>(kills->iTotalKills);
                    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
                    if (ImGui::InputInt("总击杀数 (iTotalKills)", &totalKills, 1, 10)) {
                        kills->iTotalKills = static_cast<uint32_t>(std::max(0, totalKills));
                    }
                }
                ImGui::TreePop();
            }
        } else {
            ImGui::SeparatorText("NPC GTS 技能");
            ImGuiEx::SliderF("NPC GTS 技能等级", &data->fGTSSkillLevel, 0.0f, 100.0f, "修改该 NPC/追随者的 GTS 技能等级。", "%.0f");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            ImGui::InputFloat("NPC 技能经验", &data->fGTSSkillExp, 1.0f, 10.0f, "%.2f");
            if (auto* kills = Persistent::GetKillCountData(target)) {
                int totalKills = static_cast<int>(kills->iTotalKills);
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
                if (ImGui::InputInt("NPC 总击杀数", &totalKills, 1, 10)) {
                    kills->iTotalKills = static_cast<uint32_t>(std::max(0, totalKills));
                }
            }
        }

        if (ImGui::TreeNode("角色详细 GTS 数据")) {
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            ImGui::InputFloat("体型储备 (fSizeReserve)", &data->fSizeReserve, 0.1f, 1.0f, "%.2f");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            ImGui::InputFloat("窃取属性总值", &data->fStolenAttibutes, 1.0f, 10.0f, "%.1f");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            ImGui::InputFloat("窃取生命", &data->fStolenHealth, 1.0f, 10.0f, "%.1f");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            ImGui::InputFloat("窃取魔力", &data->fStolenMagicka, 1.0f, 10.0f, "%.1f");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            ImGui::InputFloat("窃取耐力", &data->fStolenStamina, 1.0f, 10.0f, "%.1f");

            ImGui::SeparatorText("伤害倍率与过渡参数");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            ImGui::InputFloat("普通尺寸伤害倍率", &data->fNormalDamage, 0.1f, 0.5f, "%.2f");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            ImGui::InputFloat("冲刺伤害倍率", &data->fSprintDamage, 0.1f, 0.5f, "%.2f");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            ImGui::InputFloat("坠落伤害倍率", &data->fFallDamage, 0.1f, 0.5f, "%.2f");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            ImGui::InputFloat("高跟伤害倍率", &data->fHHDamage, 0.1f, 0.5f, "%.2f");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            if (ImGui::InputFloat("体型变化半衰期 (fHalfLife)", &data->fHalfLife, 0.05f, 0.25f, "%.2f")) {
                data->fHalfLife = std::clamp(data->fHalfLife, 0.01f, 20.0f);
            }
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            ImGui::InputFloat("胸部变形 (fBreastsScale)", &data->fBreastsScale, 0.05f, 0.25f, "%.2f");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            ImGui::InputFloat("腹部变形 (fBellyScale)", &data->fBellyScale, 0.05f, 0.25f, "%.2f");

            ImGui::TreePop();
        }

        ImGui::SeparatorText("快捷操作");
        if (ImGuiEx::Button("回满生命/魔力/耐力", "立即恢复当前目标全部生命、魔力和耐力。")) {
            SetHealthPercentage(target, 1.0f);
            SetMagickaPercentage(target, 1.0f);
            SetStaminaPercentage(target, 1.0f);
        }
        ImGui::SameLine();
        if (ImGuiEx::Button("清空全部技能冷却", "立即清空所有角色的 GTS 动作与灾厄冷却。")) {
            CooldownManager::GetSingleton().Reset();
        }
        if (ImGuiEx::Button("重置该角色 GTS 数据", "触发 DoResetActor，将该角色的体型、状态与持久 GTS 数据重置为默认值。")) {
            EventDispatcher::DoResetActor(target);
            s_scaleInput = get_target_scale(target);
        }
        ImGui::SameLine();
        if (ImGuiEx::Button("立即召回缩小目标", "排入主循环执行一次「移动缩小目标到附近」；若菜单暂停了游戏，关闭菜单后立即生效。")) {
            Ext::ShrinkRecall::RequestRecall(true, true);
        }
        if (Ext::ShrinkRecall::HasPendingRecall()) {
            ImGui::SameLine();
            ImGui::TextColored(ImUtil::Colors::OK, "已排队，关闭菜单后立即移动");
        }

        ImGui::PopID();
        ImGui::Spacing();
    }

}
