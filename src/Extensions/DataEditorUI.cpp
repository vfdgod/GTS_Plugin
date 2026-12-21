#include "Extensions/DataEditorUI.hpp"
#include "Extensions/ShrinkRecall.hpp"
#include "Extensions/SizeLimitRules.hpp"

#include "Config/Config.hpp"
#include "Data/Persistent.hpp"
#include "Data/Runtime.hpp"
#include "Data/Transient.hpp"
#include "Managers/Animation/Utils/CooldownManager.hpp"
#include "Managers/MaxSizeManager.hpp"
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
#include "Utils/Actor/GTSUtils.hpp"

#include <functional>
#include <unordered_map>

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

        void QueueActorTask(Actor* a_actor, std::function<void(Actor*)> a_fn) {
            if (!a_actor) {
                return;
            }
            const ActorHandle handle = a_actor->CreateRefHandle();
            if (!handle) {
                return;
            }
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([handle, fn = std::move(a_fn)]() {
                    if (auto ref = handle.get()) {
                        if (Actor* actor = ref.get()) {
                            fn(actor);
                        }
                    }
                });
            } else {
                a_fn(a_actor);
            }
        }

        float GetRawBaseAV(Actor* a_actor, ActorValue a_av) {
            if (!a_actor) {
                return 0.0f;
            }
            ActorValueOwner* avOwner = a_actor->AsActorValueOwner();
            if (!avOwner) {
                return 0.0f;
            }
            float baseVal = avOwner->GetBaseActorValue(a_av);
            // AttributeManager::AlterGetBaseAv adds GTS stolen attributes to player's Health/Magicka/Stamina base AV.
            if (a_actor->IsPlayerRef() &&
                (a_av == ActorValue::kHealth || a_av == ActorValue::kMagicka || a_av == ActorValue::kStamina)) {
                baseVal -= GetStolenAttributes_Values(a_actor, a_av);
            }
            return baseVal;
        }

        void QueueSetRawBaseAV(Actor* a_actor, ActorValue a_av, float a_desiredRawBase) {
            QueueActorTask(a_actor, [a_av, a_desiredRawBase](Actor* actor) {
                ActorValueOwner* avOwner = actor->AsActorValueOwner();
                if (!avOwner) {
                    return;
                }
                float valueToWrite = a_desiredRawBase;
                // AttributeManager::AlterSetBaseAv subtracts transient->HealthBoost for kHealth (only),
                // so add HealthBoost back here so the underlying vanilla base becomes a_desiredRawBase exactly.
                if (a_av == ActorValue::kHealth && actor->IsPlayerRef()) {
                    (void)avOwner->GetBaseActorValue(ActorValue::kHealth);
                    if (auto* transient = Transient::GetActorData(actor)) {
                        valueToWrite += transient->HealthBoost;
                    }
                }
                avOwner->SetBaseActorValue(a_av, valueToWrite);

                // Changing kSpeedMult in Skyrim requires a carry-weight touch to refresh cached movement speed immediately.
                if (a_av == ActorValue::kSpeedMult) {
                    ModAV(actor, ActorValue::kCarryWeight, 0.01f);
                    ModAV(actor, ActorValue::kCarryWeight, -0.01f);
                }
            });
        }

        float GetShoutRecoveryRemaining(Actor* a_actor) {
            if (!a_actor) {
                return 0.0f;
            }
            if (AIProcess* process = a_actor->GetActorRuntimeData().currentProcess) {
                if (HighProcessData* high = process->high) {
                    return std::max(0.0f, high->voiceRecoveryTime);
                }
            }
            return 0.0f;
        }

        void QueueClearShoutCooldown(Actor* a_actor) {
            QueueActorTask(a_actor, [](Actor* actor) {
                if (AIProcess* process = actor->GetActorRuntimeData().currentProcess) {
                    if (HighProcessData* high = process->high) {
                        high->voiceRecoveryTime = 0.0f;
                    }
                }
            });
        }

        void QueueSetPlayerPerkCount(PlayerCharacter* a_player, int a_count) {
            const auto clamped = static_cast<std::int8_t>(std::clamp(a_count, 0, 127));
            QueueActorTask(a_player, [clamped](Actor* actor) {
                if (auto* player = skyrim_cast<PlayerCharacter*>(actor)) {
                    player->GetPlayerRuntimeData().perkCount = clamped;
                }
            });
        }
    }

    void DrawDataEditorSection() {
        static int s_source = static_cast<int>(TargetSource::kPlayer);
        static RE::FormID s_selectedFollowerId = 0;
        static ActorHandle s_pinnedCrosshairHandle = {};
        static bool s_pinCrosshair = false;
        static RE::FormID s_lastTargetId = 0;
        static float s_scaleInput = 1.0f;
        static std::unordered_map<std::uint64_t, float> s_avDrafts;
        static std::uint64_t s_editingAvKey = 0;
        static int s_perkDraft = 0;
        static bool s_editingPerk = false;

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
            s_avDrafts.clear();
            s_editingAvKey = 0;
            s_editingPerk = false;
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

        ImGui::TextDisabled("当前上限来源：%s", DescribeActiveSizeLimitForActor(target).c_str());

        auto overrideMode = static_cast<LActorSizeLimitOverrideMode_t>(data->iSizeLimitOverrideMode);
        if (static_cast<uint8_t>(overrideMode) >= static_cast<uint8_t>(LActorSizeLimitOverrideMode_t::kTotal)) {
            overrideMode = LActorSizeLimitOverrideMode_t::kFollowRules;
            data->iSizeLimitOverrideMode = 0;
        }
        auto getOverrideModeLabel = [](LActorSizeLimitOverrideMode_t a_mode) -> const char* {
            switch (a_mode) {
                case LActorSizeLimitOverrideMode_t::kFollowRules: return "跟随全局规则";
                case LActorSizeLimitOverrideMode_t::kFixedLimit: return "自定义固定上限";
                case LActorSizeLimitOverrideMode_t::kUnlimited: return "无限";
                default: return "跟随全局规则";
            }
        };

        bool actorLimitChanged = false;
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
        if (ImGui::BeginCombo("单角色上限覆盖##ActorLimitMode", getOverrideModeLabel(overrideMode))) {
            for (uint8_t rawMode = 0; rawMode < static_cast<uint8_t>(LActorSizeLimitOverrideMode_t::kTotal); ++rawMode) {
                const auto candidate = static_cast<LActorSizeLimitOverrideMode_t>(rawMode);
                const bool selected = candidate == overrideMode;
                if (ImGui::Selectable(getOverrideModeLabel(candidate), selected)) {
                    data->iSizeLimitOverrideMode = rawMode;
                    overrideMode = candidate;
                    actorLimitChanged = true;
                }
                if (selected) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        ImGuiEx::Tooltip(
            "持久化保存到存档，优先级高于全局「体型上限规则」。\n"
            "- 跟随全局规则：交回全局分类规则或原系统管理。\n"
            "- 自定义固定上限：为该角色单独锁定最大体型（玩家/随从仍保留药水/附魔/臀压临时加成，其他 NPC 严格封顶）。\n"
            "- 无限：解除该角色的上限限制。"
        );
        ImGui::SameLine();
        if (ImGuiEx::Button("跟随规则##MaxFollow")) {
            data->iSizeLimitOverrideMode = static_cast<uint8_t>(LActorSizeLimitOverrideMode_t::kFollowRules);
            overrideMode = LActorSizeLimitOverrideMode_t::kFollowRules;
            actorLimitChanged = true;
        }
        ImGui::SameLine();
        if (ImGuiEx::Button("无限##MaxInf")) {
            data->iSizeLimitOverrideMode = static_cast<uint8_t>(LActorSizeLimitOverrideMode_t::kUnlimited);
            overrideMode = LActorSizeLimitOverrideMode_t::kUnlimited;
            actorLimitChanged = true;
        }

        if (overrideMode == LActorSizeLimitOverrideMode_t::kFixedLimit) {
            float limitVal = std::clamp(data->fSizeLimitOverrideValue, kSizeOverrideMin, kSizeOverrideMax);
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            if (ImGui::InputFloat("自定义上限##ActorLimitVal", &limitVal, 0.25f, 1.0f, "%.2fx", ImGuiInputTextFlags_AutoSelectAll)) {
                data->fSizeLimitOverrideValue = std::clamp(limitVal, kSizeOverrideMin, kSizeOverrideMax);
                actorLimitChanged = true;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("范围 %.2fx ~ %.0fx（绝对体型）", kSizeOverrideMin, kSizeOverrideMax);
        }

        if (actorLimitChanged) {
            if (overrideMode == LActorSizeLimitOverrideMode_t::kFixedLimit) {
                data->fMaxScale = std::clamp(data->fSizeLimitOverrideValue, kSizeOverrideMin, kSizeOverrideMax);
            } else if (overrideMode == LActorSizeLimitOverrideMode_t::kUnlimited) {
                data->fMaxScale = kSizeOverrideMax;
            }
            QueueActorTask(target, [](Actor* a_actor) {
                UpdateMaxScale(a_actor);
            });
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

        if (ImGui::TreeNode("原游戏角色数据（Skyrim 原生属性）##VanillaActorData")) {
            auto drawBaseAV = [&](const char* a_label, ActorValue a_av, float a_min, float a_max, float a_step, float a_fastStep, const char* a_fmt, const char* a_tooltip, bool a_showCurrent = false) {
                const float liveBase = GetRawBaseAV(target, a_av);
                const std::uint64_t key = (static_cast<std::uint64_t>(target->formID) << 16) | static_cast<std::uint16_t>(a_av);
                float& val = s_avDrafts[key];
                if (s_editingAvKey != key) {
                    val = liveBase;
                }

                ImGui::PushID(static_cast<int>(a_av));
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.5f);
                const bool changed = ImGui::InputFloat(a_label, &val, a_step, a_fastStep, a_fmt, ImGuiInputTextFlags_AutoSelectAll);
                const bool active = ImGui::IsItemActive();
                const bool deactivatedAfterEdit = ImGui::IsItemDeactivatedAfterEdit();

                if (active) {
                    s_editingAvKey = key;
                } else if (s_editingAvKey == key) {
                    s_editingAvKey = 0;
                }

                if ((changed && !active) || deactivatedAfterEdit) {
                    val = std::clamp(val, a_min, a_max);
                    QueueSetRawBaseAV(target, a_av, val);
                }

                if (a_tooltip && a_tooltip[0] != '\0') {
                    ImGuiEx::Tooltip(a_tooltip);
                }
                if (a_showCurrent) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("当前 %.0f / 上限 %.0f", GetAV(target, a_av), GetMaxAV(target, a_av));
                }
                ImGui::PopID();
            };

            ImGuiEx::HelpText(
                "安全修改说明",
                "此处直接读写 Skyrim 原生 ActorValue 基础值（所有写入均经 SKSE 主线程任务执行，避免 AE 闪退）。\n"
                "键盘输入后按回车或点击空白处生效；点击左右 +/- 按钮立即生效。"
            );

            const float shoutCd = GetShoutRecoveryRemaining(target);
            ImGui::TextDisabled(
                "等级: %u | 体重: %.0f | 总护甲: %.0f | 总魔抗: %.0f%% | 龙吼剩余冷却: %.1fs",
                target->GetLevel(),
                target->GetWeight(),
                GetAV(target, ActorValue::kDamageResist),
                GetAV(target, ActorValue::kResistMagic),
                shoutCd
            );

            ImGui::SeparatorText("核心三围基础值 (Base)");
            drawBaseAV("基础生命 (Health)",  ActorValue::kHealth,  1.0f, 100000.0f, 10.0f, 100.0f, "%.0f", "不含装备/BUFF/GTS 窃取加成的原版基础生命值。", true);
            drawBaseAV("基础魔力 (Magicka)", ActorValue::kMagicka, 0.0f, 100000.0f, 10.0f, 100.0f, "%.0f", "不含装备/BUFF/GTS 窃取加成的原版基础魔力值。", true);
            drawBaseAV("基础耐力 (Stamina)", ActorValue::kStamina, 0.0f, 100000.0f, 10.0f, 100.0f, "%.0f", "不含装备/BUFF/GTS 窃取加成的原版基础耐力值。", true);

            ImGui::SeparatorText("移动、负重与战斗基础属性");
            drawBaseAV("基础负重 (CarryWeight)",    ActorValue::kCarryWeight,       0.0f,  100000.0f, 50.0f, 200.0f, "%.0f", "原版基础负重上限（总负重还会受 GTS 体型与装备加成影响）。");
            drawBaseAV("移动速度 (SpeedMult)",      ActorValue::kSpeedMult,         10.0f, 1000.0f,   5.0f,  25.0f,  "%.0f%%", "原版移动速度百分比（100% = 默认速度；修改后自动刷新移动速度缓存）。");
            drawBaseAV("攻击伤害倍率 (AttackMult)", ActorValue::kAttackDamageMult,  0.1f,  100.0f,    0.1f,  0.5f,   "%.2fx", "武器/攻击基础伤害倍率（1.00x = 原版默认）。");
            drawBaseAV("徒手伤害 (UnarmedDamage)",  ActorValue::kUnarmedDamage,     0.0f,  10000.0f,  5.0f,  25.0f,  "%.1f", "原版空手攻击基础伤害。");
            drawBaseAV("龙吼冷却倍率 (ShoutMult)",  ActorValue::kShoutRecoveryMult, 0.0f,  5.0f,      0.05f, 0.25f,  "%.2fx", "0.00x = 龙吼无冷却；1.00x = 原版冷却。");
            drawBaseAV("基础护甲 (DamageResist)",   ActorValue::kDamageResist,     -500.0f, 10000.0f, 10.0f, 50.0f,  "%.0f", "基础物理护甲值（不含穿戴护甲数值）。");
            drawBaseAV("基础魔抗 (ResistMagic)",    ActorValue::kResistMagic,      -100.0f, 100.0f,   5.0f,  15.0f,  "%.0f%%", "基础魔法抗性百分比（原版上限通常为 85%）。");

            if (target->IsPlayerRef()) {
                ImGui::SeparatorText("主角原版资源与龙吼");
                if (auto* player = PlayerCharacter::GetSingleton()) {
                    const int livePerks = static_cast<int>(player->GetPlayerRuntimeData().perkCount);
                    if (!s_editingPerk) {
                        s_perkDraft = livePerks;
                    }
                    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.5f);
                    const bool perkChanged = ImGui::InputInt("原版技能点数 (Perk)##VanillaPerkPts", &s_perkDraft, 1, 5);
                    const bool perkActive = ImGui::IsItemActive();
                    const bool perkDeactivated = ImGui::IsItemDeactivatedAfterEdit();
                    s_editingPerk = perkActive;
                    if ((perkChanged && !perkActive) || perkDeactivated) {
                        s_perkDraft = std::clamp(s_perkDraft, 0, 127);
                        QueueSetPlayerPerkCount(player, s_perkDraft);
                    }
                    ImGuiEx::Tooltip("天际原版天赋树可用技能点数（引擎存储类型为 int8，范围 0 ~ 127）。");
                    ImGui::SameLine();
                    if (ImGuiEx::Button("+1##VanillaPerk1")) {
                        QueueSetPlayerPerkCount(player, livePerks + 1);
                    }
                    ImGui::SameLine();
                    if (ImGuiEx::Button("+5##VanillaPerk5")) {
                        QueueSetPlayerPerkCount(player, livePerks + 5);
                    }
                    ImGui::SameLine();
                    if (ImGuiEx::Button("+10##VanillaPerk10")) {
                        QueueSetPlayerPerkCount(player, livePerks + 10);
                    }
                }

                drawBaseAV("龙魂数量 (DragonSouls)", ActorValue::kDragonSouls, 0.0f, 999.0f, 1.0f, 5.0f, "%.0f", "可用于解锁原版龙吼的龙魂数量。");
                ImGui::SameLine();
                if (ImGuiEx::Button("+5 龙魂##AddSouls5")) {
                    const float cur = GetRawBaseAV(target, ActorValue::kDragonSouls);
                    QueueSetRawBaseAV(target, ActorValue::kDragonSouls, std::clamp(cur + 5.0f, 0.0f, 999.0f));
                }

                if (ImGuiEx::Button("清空原版龙吼冷却##ClearShoutCD", "将玩家当前正在进行的原版龙吼冷却归零。")) {
                    QueueClearShoutCooldown(target);
                }
            }

            if (ImGui::TreeNode("恢复速率与元素/毒病抗性##VanillaRegenResist")) {
                drawBaseAV("生命恢复速率 (HealRate)",      ActorValue::kHealRate,      0.0f, 100.0f, 0.2f, 1.0f, "%.2f", "每秒基础生命恢复百分比。");
                drawBaseAV("魔力恢复速率 (MagickaRate)",   ActorValue::kMagickaRate,   0.0f, 100.0f, 0.5f, 2.0f, "%.2f", "每秒基础魔力恢复百分比。");
                drawBaseAV("耐力恢复速率 (StaminaRate)",   ActorValue::kStaminaRate,   0.0f, 100.0f, 0.5f, 2.0f, "%.2f", "每秒基础耐力恢复百分比。");
                drawBaseAV("基础火焰抗性 (ResistFire)",    ActorValue::kResistFire,    -100.0f, 100.0f, 5.0f, 15.0f, "%.0f%%", "基础火焰抗性百分比。");
                drawBaseAV("基础寒霜抗性 (ResistFrost)",   ActorValue::kResistFrost,   -100.0f, 100.0f, 5.0f, 15.0f, "%.0f%%", "基础寒霜抗性百分比。");
                drawBaseAV("基础闪电抗性 (ResistShock)",   ActorValue::kResistShock,   -100.0f, 100.0f, 5.0f, 15.0f, "%.0f%%", "基础闪电抗性百分比。");
                drawBaseAV("基础毒素抗性 (PoisonResist)",  ActorValue::kPoisonResist,  -100.0f, 100.0f, 5.0f, 15.0f, "%.0f%%", "基础毒素抗性百分比。");
                drawBaseAV("基础疾病抗性 (ResistDisease)", ActorValue::kResistDisease, -100.0f, 100.0f, 5.0f, 15.0f, "%.0f%%", "基础疾病抗性百分比。");
                ImGui::TreePop();
            }

            if (ImGui::TreeNode("原版 18 项技能等级##VanillaSkillsTree")) {
                ImGui::TextDisabled("直接修改目标的技能基础值（不会强行拉高角色总等级，立即生效）。");
                static constexpr std::array<std::pair<const char*, ActorValue>, 18> kSkills = {{
                    { "单手武器 (OneHanded)",  ActorValue::kOneHanded },
                    { "双手武器 (TwoHanded)",  ActorValue::kTwoHanded },
                    { "箭术 (Archery)",        ActorValue::kArchery },
                    { "格挡 (Block)",          ActorValue::kBlock },
                    { "锻造 (Smithing)",       ActorValue::kSmithing },
                    { "重甲 (HeavyArmor)",     ActorValue::kHeavyArmor },
                    { "轻甲 (LightArmor)",     ActorValue::kLightArmor },
                    { "偷窃 (Pickpocket)",     ActorValue::kPickpocket },
                    { "开锁 (Lockpicking)",    ActorValue::kLockpicking },
                    { "潜行 (Sneak)",          ActorValue::kSneak },
                    { "炼金 (Alchemy)",        ActorValue::kAlchemy },
                    { "口才 (Speech)",         ActorValue::kSpeech },
                    { "变化系 (Alteration)",   ActorValue::kAlteration },
                    { "召唤系 (Conjuration)",  ActorValue::kConjuration },
                    { "毁灭系 (Destruction)",  ActorValue::kDestruction },
                    { "幻术系 (Illusion)",     ActorValue::kIllusion },
                    { "恢复系 (Restoration)",  ActorValue::kRestoration },
                    { "附魔 (Enchanting)",     ActorValue::kEnchanting }
                }};

                if (ImGuiEx::Button("全部技能设为 100##AllSkills100", "将该角色的 18 项原版技能基础值全部设为 100。")) {
                    QueueActorTask(target, [](Actor* actor) {
                        if (ActorValueOwner* avOwner = actor->AsActorValueOwner()) {
                            for (const auto& entry : kSkills) {
                                avOwner->SetBaseActorValue(entry.second, 100.0f);
                            }
                        }
                    });
                }

                for (const auto& [label, av] : kSkills) {
                    drawBaseAV(label, av, 0.0f, 255.0f, 1.0f, 10.0f, "%.0f", nullptr, false);
                }

                ImGui::TreePop();
            }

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
