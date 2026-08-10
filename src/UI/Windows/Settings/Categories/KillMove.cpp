#include "UI/Windows/Settings/Categories/KillMove.hpp"
#include "UI/Controls/CollapsingTabHeader.hpp"

#include "UI/Core/ImUtil.hpp"

#include "UI/Controls/CheckBox.hpp"
#include "UI/Controls/Slider.hpp"
#include "UI/Controls/ToolTip.hpp"
#include "UI/Controls/ComboBox.hpp"
#include "UI/Controls/ConditionalHeader.hpp"

#include "Managers/MaxSizeManager.hpp"
#include "Config/Config.hpp"

#include "UI/Controls/Text.hpp"

using namespace GTS;

namespace {
    void DrawAbsorb_Big() {
        ImUtil_Unique {
            PSString T0 = "决定镜头默认会离 GTS 多远。";
            PSString T1 = "根据目标有多小，限制镜头继续靠近 GTS 的距离。";
            PSString T2 = "决定镜头聚焦点高度。";
            PSString T3 = "根据敌人体型，限制镜头最多能向下偏移多少。";
            PSString T4 = "没有所需骨骼的目标（例如部分生物）会使用这个镜头聚焦高度。";
            ImGui::BeginDisabled(!Config::KillMove.bEnableKillMoves);
            ImGuiEx::SliderF("远离 GTS", &Config::KillMove.fBreastAbsorb_ForwardFromGTS_AtLarge, -100.0f, 100.0f, T0,"%.1f");
            ImGuiEx::SliderF("靠近 GTS 限制", &Config::KillMove.fBreastAbsorb_ForwardFromGTS_AtLarge_Min, -100.0f, 100.0f, T1,"%.1f");
            ImGuiEx::SliderF("镜头聚焦高度", &Config::KillMove.fBreastAbsorb_FocusHeightOffset_AtLarge, -100.0f, 100.0f, T2,"%.1f");
            ImGuiEx::SliderF("聚焦高度限制", &Config::KillMove.fBreastAbsorb_FocusHeightOffset_AtLarge_Min, -100.0f, 100.0f, T3,"%.1f");
            ImGuiEx::SliderF("聚焦高度：生物", &Config::KillMove.fBreastAbsorb_FocusHeightOffset_NoBone, -100.0f, 100.0f, T4,"%.1f");
            ImGui::EndDisabled();
            ImGui::Spacing();
        }
    }
    void DrawAbsorb_Small() {
        ImUtil_Unique {
            PSString T0 = "决定镜头默认会离 GTS 多远。";
            PSString T1 = "根据目标有多小，限制镜头继续靠近 GTS 的距离。";
            PSString T2 = "决定镜头聚焦点高度。";
            PSString T3 = "根据敌人体型，限制镜头最多能向下偏移多少。";
            ImGui::BeginDisabled(!Config::KillMove.bEnableKillMoves);
            ImGuiEx::SliderF("远离 GTS", &Config::KillMove.fBreastAbsorb_ForwardFromGTS_AtSmall, -100.0f, 100.0f, T0,"%.1f");
            ImGuiEx::SliderF("靠近 GTS 限制", &Config::KillMove.fBreastAbsorb_ForwardFromGTS_AtSmall_Min, -100.0f, 100.0f, T1,"%.1f");
            ImGuiEx::SliderF("镜头聚焦高度", &Config::KillMove.fBreastAbsorb_FocusHeightOffset_AtSmall, -100.0f, 100.0f, T2,"%.1f");
            ImGuiEx::SliderF("聚焦高度限制", &Config::KillMove.fBreastAbsorb_FocusHeightOffset_AtSmall_Min, -100.0f, 100.0f, T3,"%.1f");
            ImGui::EndDisabled();
            ImGui::Spacing();
        }
    }

    void DrawSuffocate_Big() {
        ImUtil_Unique {
            PSString T0 = "决定镜头默认会离 GTS 多远。";
            PSString T2 = "GTS 用手把小人从胸部拉出后，决定镜头向后移动多少。";
            PSString T3 = "GTS 用手把小人从胸部拉出后，决定镜头高度。";
            PSString T5 = "决定镜头聚焦点高度。";
            PSString T6 = "没有所需骨骼的目标（例如部分生物）会使用这个镜头聚焦高度。";
            ImGui::BeginDisabled(!Config::KillMove.bEnableKillMoves);
            ImGuiEx::SliderF("远离 GTS", &Config::KillMove.fBreastSuffocate_ForwardFromGTS_AtLarge, -100.0f, 100.0f, T0,"%.1f");
            ImGuiEx::SliderF("拉出后：镜头距离", &Config::KillMove.fBreastSuffocate_PulledOutForwardOffset_AtLarge, -100.0f, 100.0f, T2,"%.1f");
            ImGuiEx::SliderF("拉出后：高度", &Config::KillMove.fBreastSuffocate_PulledOutUpOffset, -100.0f, 100.0f, T3,"%.1f");
            ImGuiEx::SliderF("镜头聚焦高度", &Config::KillMove.fBreastSuffocate_FocusHeightOffset_AtLarge, -100.0f, 100.0f, T5,"%.1f");
            ImGuiEx::SliderF("聚焦高度：生物", &Config::KillMove.fBreastSuffocate_FocusHeightOffset_NoBone, -100.0f, 100.0f, T6,"%.1f");
            ImGui::EndDisabled();
            ImGui::Spacing();
        }
    }
    void DrawSuffocate_Small() {
        ImUtil_Unique {
            PSString T0 = "决定镜头默认会离 GTS 多远。";
            PSString T2 = "决定镜头聚焦点高度。";
            PSString T3 = "GTS 用手把小人从胸部拉出后，决定镜头向后移动多少。";
            ImGui::BeginDisabled(!Config::KillMove.bEnableKillMoves);
            ImGuiEx::SliderF("远离 GTS", &Config::KillMove.fBreastSuffocate_ForwardFromGTS_AtSmall, -100.0f, 100.0f, T0,"%.1f");
            ImGuiEx::SliderF("镜头聚焦高度", &Config::KillMove.fBreastSuffocate_FocusHeightOffset_AtSmall, -100.0f, 100.0f, T2,"%.1f");
            ImGuiEx::SliderF("拉出后：镜头距离", &Config::KillMove.fBreastSuffocate_PulledOutForwardOffset_AtSmall, -100.0f, 100.0f, T3,"%.1f");
            ImGui::EndDisabled();
            ImGui::Spacing();
        }
    }
}

namespace GTS {
    CategoryKillMove::CategoryKillMove() {
        m_name = "处决";
    }

    void CategoryKillMove::DrawLeft() {
        ImUtil_Unique
		{
            PSString T0 = "整体启用或禁用尺寸相关处决。\n"
                          "目前只有玩家可以触发尺寸处决。";

            PSString T1 = "胸部处决期间把游戏速度降低到 0.025x。\n"
                          "这样有足够时间手动调整参数，方便找到更合适的镜头效果。\n"
                          "只有在 GTS UI 不暂停游戏时才会生效。\n"
                          "- 调整完成后记得关闭。";
            PSString THelp = "尺寸处决类似原版处决动画，但专门用于尺寸相关动作。\n"
                             "它不会修改或干扰原版处决系统。\n"
                             "触发条件会参考预测伤害、体型差，以及自动瞄准选中的敌人位置。\n"
                             "由于程序无法百分百判断攻击最终是否命中，偶尔可能误触发。";
            PSString THelp1 = "配置模式会在胸部处决期间把游戏速度降低到 0.025x。\n"
                              "不同玩家模型的胸部偏移不完全一样，所以需要这个模式来调镜头。\n"
                              "某些模型上，镜头可能离角色太远或太近，导致穿模或位置不理想。\n"
                              "- 使用此模式前，需要关闭 GTS UI 的暂停游戏设置。\n"
                              "- 路径：界面 -> UI 设置 -> 关闭“暂停游戏”。";

            if (ImGui::CollapsingHeader("尺寸处决", ImUtil::HeaderFlagsDefaultOpen)) {
                ImGuiEx::HelpText("什么是尺寸处决", THelp);
                ImGuiEx::HelpText("什么是配置模式", THelp1);
                ImGuiEx::CheckBox("启用尺寸处决", &Config::KillMove.bEnableKillMoves, T0);
                ImGui::BeginDisabled(!Config::KillMove.bEnableKillMoves);
                ImGuiEx::CheckBox("配置模式", &Config::KillMove.bConfigureMode, T1);
                ImGui::Spacing();
                ImGui::EndDisabled();
            }
        }
        ImUtil_Unique {
            PSString T0 = "当敌人低于过量击杀体型阈值时，触发尺寸处决的概率。\n"
                          "例如敌人已经小到可以被直接踩碎时。";
            PSString T1 = "当敌人会被尺寸相关攻击正常击杀时，触发尺寸处决的概率。";
            ImGui::BeginDisabled(!Config::KillMove.bEnableKillMoves);
            if (ImGui::CollapsingHeader("处决概率", ImUtil::HeaderFlagsDefaultOpen)) {
                ImGuiEx::SliderF("过量击杀时", &Config::KillMove.fKillMoveChance_Crush, 0.0f, 100.0f, T0, "%.1f%%");
                ImGuiEx::SliderF("击杀时", &Config::KillMove.fKillMoveChance_Death, 0.0f, 100.0f, T1, "%.1f%%");

                ImGui::Spacing();
            }
            ImGui::EndDisabled();
        }
    }
    void CategoryKillMove::DrawRight() {
        if (ImGui::CollapsingHeader("处决镜头偏移", ImUtil::HeaderFlagsDefaultOpen)) {
            static ImGuiEx::CollapsingTabHeader ActionHeader_Absorb (
                "胸部吸收偏移",
                {
                    "大型体型（>8x）",
                    "小型体型（<8x）",
                }
            );
            if (ImGuiEx::BeginCollapsingTabHeader(ActionHeader_Absorb)) {
                // Content based on active tab
                switch (ActionHeader_Absorb.GetActiveTab()) {
                    case 0: DrawAbsorb_Big();           break;
                    case 1: DrawAbsorb_Small();         break;
                    default:                            break;
                }
            }
            ImGuiEx::EndCollapsingTabHeader(ActionHeader_Absorb);
            static ImGuiEx::CollapsingTabHeader ActionHeader_Suffocate (
                "胸部窒息偏移",
                {
                    "大型体型（>8x）",
                    "小型体型（<8x）",
                }
            );
            if (ImGuiEx::BeginCollapsingTabHeader(ActionHeader_Suffocate)) {
                // Content based on active tab
                switch (ActionHeader_Suffocate.GetActiveTab()) {
                    case 0: DrawSuffocate_Big();            break;
                    case 1: DrawSuffocate_Small();          break;
                    default:                                break;
                }
            }
            ImGuiEx::EndCollapsingTabHeader(ActionHeader_Suffocate);
            ImGui::Spacing();
        }

    }
}
