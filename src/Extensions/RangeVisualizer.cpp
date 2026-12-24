#include "Extensions/RangeVisualizer.hpp"

#include "Config/Config.hpp"
#include "Extensions/ShrinkRecall.hpp"
#include "Extensions/SizeLimitRules.hpp"
#include "Extensions/StompAssist.hpp"
#include "Hooks/Other/Values.hpp"
#include "UI/Core/ImFontManager.hpp"
#include "Utils/Units.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

namespace GTS::Ext::RangeVisualizer {

    namespace {

        constexpr float kNearClipW = 1.0f;
        constexpr float kGroundLift = 6.0f;
        constexpr float kOffscreenMargin = 640.0f;

        struct LegendEntry {
            ImU32 Color = 0;
            std::string Text;
        };

        float ComputeClipW(const float a_matrix[4][4], const RE::NiPoint3& a_pt) {
            return a_matrix[3][0] * a_pt.x +
                   a_matrix[3][1] * a_pt.y +
                   a_matrix[3][2] * a_pt.z +
                   a_matrix[3][3];
        }

        bool ProjectWorldPoint(
            const float a_matrix[4][4],
            const RE::NiRect<float>& a_viewport,
            const ImVec2& a_displaySize,
            const RE::NiPoint3& a_worldPt,
            ImVec2& a_outScreen
        ) {
            if (ComputeClipW(a_matrix, a_worldPt) <= kNearClipW) {
                return false;
            }

            float sx = 0.0f;
            float sy = 0.0f;
            float sz = 0.0f;
            if (!RE::NiCamera::WorldPtToScreenPt3(a_matrix, a_viewport, a_worldPt, sx, sy, sz, 1e-5f)) {
                return false;
            }
            if (!std::isfinite(sx) || !std::isfinite(sy) || !std::isfinite(sz) || sz < 0.0f) {
                return false;
            }

            a_outScreen.x = sx * a_displaySize.x;
            a_outScreen.y = (1.0f - sy) * a_displaySize.y;
            return true;
        }

        void DrawWorldSegment(
            ImDrawList* a_drawList,
            const float a_matrix[4][4],
            const RE::NiRect<float>& a_viewport,
            const ImVec2& a_displaySize,
            RE::NiPoint3 a_p0,
            RE::NiPoint3 a_p1,
            ImU32 a_color,
            float a_thickness
        ) {
            const float w0 = ComputeClipW(a_matrix, a_p0);
            const float w1 = ComputeClipW(a_matrix, a_p1);
            if (w0 <= kNearClipW && w1 <= kNearClipW) {
                return;
            }

            if (w0 <= kNearClipW) {
                const float denom = w1 - w0;
                if (std::abs(denom) < 1e-5f) {
                    return;
                }
                const float t = std::clamp((kNearClipW - w0) / denom, 0.0f, 1.0f);
                a_p0 = a_p0 + (a_p1 - a_p0) * t;
            } else if (w1 <= kNearClipW) {
                const float denom = w0 - w1;
                if (std::abs(denom) < 1e-5f) {
                    return;
                }
                const float t = std::clamp((kNearClipW - w1) / denom, 0.0f, 1.0f);
                a_p1 = a_p1 + (a_p0 - a_p1) * t;
            }

            ImVec2 s0{};
            ImVec2 s1{};
            if (!ProjectWorldPoint(a_matrix, a_viewport, a_displaySize, a_p0, s0) ||
                !ProjectWorldPoint(a_matrix, a_viewport, a_displaySize, a_p1, s1)) {
                return;
            }

            if ((s0.x < -kOffscreenMargin && s1.x < -kOffscreenMargin) ||
                (s0.x > a_displaySize.x + kOffscreenMargin && s1.x > a_displaySize.x + kOffscreenMargin) ||
                (s0.y < -kOffscreenMargin && s1.y < -kOffscreenMargin) ||
                (s0.y > a_displaySize.y + kOffscreenMargin && s1.y > a_displaySize.y + kOffscreenMargin)) {
                return;
            }

            // Subtle dark outline improves readability against bright snow and dark interiors.
            const std::uint8_t alpha = static_cast<std::uint8_t>((a_color >> IM_COL32_A_SHIFT) & 0xFF);
            const ImU32 outlineCol = IM_COL32(0, 0, 0, static_cast<int>(alpha * 0.6f));
            a_drawList->AddLine(s0, s1, outlineCol, a_thickness + 2.0f);
            a_drawList->AddLine(s0, s1, a_color, a_thickness);
        }

        void DrawPillBadge(
            ImDrawList* a_drawList,
            const ImVec2& a_center,
            const std::string& a_text,
            ImU32 a_accentColor
        ) {
            const ImVec2 textSize = ImGui::CalcTextSize(a_text.c_str());
            const float padX = 7.0f;
            const float padY = 3.0f;
            const ImVec2 minPos{ a_center.x - textSize.x * 0.5f - padX, a_center.y - textSize.y * 0.5f - padY };
            const ImVec2 maxPos{ a_center.x + textSize.x * 0.5f + padX, a_center.y + textSize.y * 0.5f + padY };

            a_drawList->AddRectFilled(minPos, maxPos, IM_COL32(12, 15, 22, 195), 4.0f);
            a_drawList->AddRect(minPos, maxPos, a_accentColor, 4.0f, 0, 1.25f);
            a_drawList->AddText({ minPos.x + padX, minPos.y + padY }, IM_COL32(245, 248, 255, 245), a_text.c_str());
        }

        RE::NiPoint3 GetPlayerForwardXY(Actor* a_player) {
            RE::NiPoint3 forwardVector{ 0.0f, 1.0f, 0.0f };
            RE::NiPoint3 forward = RotateAngleAxis(forwardVector, -a_player->data.angle.z, { 0.0f, 0.0f, 1.0f });
            forward.z = 0.0f;
            const float len = std::hypot(forward.x, forward.y);
            if (len <= 1e-4f) {
                return { 0.0f, 1.0f, 0.0f };
            }
            return { forward.x / len, forward.y / len, 0.0f };
        }

        RE::NiPoint3 GetPlayerRightXY(Actor* a_player) {
            RE::NiPoint3 rightVector{ 1.0f, 0.0f, 0.0f };
            RE::NiPoint3 right = RotateAngleAxis(rightVector, -a_player->data.angle.z, { 0.0f, 0.0f, 1.0f });
            right.z = 0.0f;
            const float len = std::hypot(right.x, right.y);
            if (len <= 1e-4f) {
                return { 1.0f, 0.0f, 0.0f };
            }
            return { right.x / len, right.y / len, 0.0f };
        }

        RE::NiPoint3 GetCameraForwardXY(Actor* a_player) {
            if (auto* cam = RE::PlayerCamera::GetSingleton(); cam && cam->currentState) {
                RE::NiQuaternion rot{};
                cam->currentState->GetRotation(rot);
                const float numX = rot.x * 2.0f;
                const float numY = rot.y * 2.0f;
                const float numZ = rot.z * 2.0f;
                const float fx = rot.x * numY - rot.w * numZ;
                const float fy = 1.0f - (rot.x * numX + rot.z * numZ);
                const float len = std::hypot(fx, fy);
                if (len > 1e-4f) {
                    return { fx / len, fy / len, 0.0f };
                }
            }
            return GetPlayerForwardXY(a_player);
        }

        void DrawWorldDiamondMarker(
            ImDrawList* a_drawList,
            const float a_matrix[4][4],
            const RE::NiRect<float>& a_viewport,
            const ImVec2& a_displaySize,
            const RE::NiPoint3& a_center,
            float a_halfSize,
            ImU32 a_color,
            float a_thickness
        ) {
            const RE::NiPoint3 n{ a_center.x, a_center.y + a_halfSize, a_center.z };
            const RE::NiPoint3 e{ a_center.x + a_halfSize, a_center.y, a_center.z };
            const RE::NiPoint3 s{ a_center.x, a_center.y - a_halfSize, a_center.z };
            const RE::NiPoint3 w{ a_center.x - a_halfSize, a_center.y, a_center.z };
            DrawWorldSegment(a_drawList, a_matrix, a_viewport, a_displaySize, n, e, a_color, a_thickness);
            DrawWorldSegment(a_drawList, a_matrix, a_viewport, a_displaySize, e, s, a_color, a_thickness);
            DrawWorldSegment(a_drawList, a_matrix, a_viewport, a_displaySize, s, w, a_color, a_thickness);
            DrawWorldSegment(a_drawList, a_matrix, a_viewport, a_displaySize, w, n, a_color, a_thickness);
        }

        void DrawWorldRing(
            ImDrawList* a_drawList,
            const float a_matrix[4][4],
            const RE::NiRect<float>& a_viewport,
            const ImVec2& a_displaySize,
            const RE::NiPoint3& a_center,
            float a_radius,
            ImU32 a_color,
            float a_thickness,
            bool a_drawTicks,
            const RE::NiPoint3& a_labelDir,
            const std::string& a_badgeLabel
        ) {
            if (!std::isfinite(a_radius) || a_radius < 0.0f) {
                return;
            }

            if (a_radius < 1.0f) {
                DrawWorldDiamondMarker(a_drawList, a_matrix, a_viewport, a_displaySize, a_center, 8.0f, a_color, a_thickness);
                return;
            }

            const int segments = a_radius > 1500.0f ? 96 : 64;
            const float step = (2.0f * std::numbers::pi_v<float>) / static_cast<float>(segments);
            const float tickHeight = std::clamp(a_radius * 0.06f, 18.0f, 150.0f);
            const int tickStride = std::max(1, segments / 8);

            RE::NiPoint3 prev{ a_center.x + a_radius, a_center.y, a_center.z };
            for (int i = 1; i <= segments; ++i) {
                const float angle = step * static_cast<float>(i);
                const RE::NiPoint3 curr{
                    a_center.x + std::cos(angle) * a_radius,
                    a_center.y + std::sin(angle) * a_radius,
                    a_center.z
                };
                DrawWorldSegment(a_drawList, a_matrix, a_viewport, a_displaySize, prev, curr, a_color, a_thickness);

                if (a_drawTicks && ((i - 1) % tickStride == 0)) {
                    const RE::NiPoint3 tickTop{ prev.x, prev.y, prev.z + tickHeight };
                    DrawWorldSegment(a_drawList, a_matrix, a_viewport, a_displaySize, prev, tickTop, a_color, std::max(1.2f, a_thickness * 0.75f));
                }

                prev = curr;
            }

            if (!a_badgeLabel.empty()) {
                const RE::NiPoint3 badgeWorld{
                    a_center.x + a_labelDir.x * a_radius,
                    a_center.y + a_labelDir.y * a_radius,
                    a_center.z + std::min(tickHeight, 44.0f)
                };
                ImVec2 badgeScreen{};
                if (ProjectWorldPoint(a_matrix, a_viewport, a_displaySize, badgeWorld, badgeScreen)) {
                    if (badgeScreen.x >= 40.0f && badgeScreen.x <= a_displaySize.x - 40.0f &&
                        badgeScreen.y >= 30.0f && badgeScreen.y <= a_displaySize.y - 30.0f) {
                        DrawPillBadge(a_drawList, badgeScreen, a_badgeLabel, a_color);
                    }
                }
            }
        }

        void DrawRecallPlacementPreview(
            ImDrawList* a_drawList,
            const float a_matrix[4][4],
            const RE::NiRect<float>& a_viewport,
            const ImVec2& a_displaySize,
            Actor* a_player,
            const RE::NiPoint3& a_center,
            const RE::NiPoint3& a_camForward,
            ImU32 a_color,
            std::vector<LegendEntry>& a_legend
        ) {
            const float playerDist = Ext::ShrinkRecall::GetPlayerDistance();
            const float spacing = Ext::ShrinkRecall::GetActorSpacing();
            const auto placement = Ext::ShrinkRecall::GetPlacementMode();
            const RE::NiPoint3 forward = GetPlayerForwardXY(a_player);
            const RE::NiPoint3 right = GetPlayerRightXY(a_player);
            const float markerHalf = std::clamp(spacing * 0.14f, 6.0f, 18.0f);
            const ImU32 softColor = IM_COL32(255, 110, 190, 150);

            if (placement == LShrinkRecallPlacement_t::kRing) {
                const std::string badge = fmt::format(
                    "召回落点[环形]: 距玩家 {:.0f} ({:.1f}m) | 间距 {:.0f}",
                    playerDist,
                    GameUnitToMeter(playerDist),
                    spacing
                );
                a_legend.push_back({ a_color, badge });

                DrawWorldRing(a_drawList, a_matrix, a_viewport, a_displaySize, a_center, playerDist, a_color, 2.3f, false, a_camForward, badge);
                if (spacing >= 5.0f) {
                    DrawWorldRing(a_drawList, a_matrix, a_viewport, a_displaySize, a_center, playerDist + spacing, softColor, 1.4f, false, a_camForward, "");
                }

                // Preview first 12 ring slot positions so spacing between actors is immediately visible.
                constexpr std::size_t kPreviewSlots = 12;
                for (std::size_t i = 0; i < kPreviewSlots; ++i) {
                    const RE::NiPoint3 offset = Ext::ShrinkRecall::ComputePlacementOffset(i, placement, forward, right);
                    const RE::NiPoint3 slotPos{ a_center.x + offset.x, a_center.y + offset.y, a_center.z };
                    DrawWorldDiamondMarker(a_drawList, a_matrix, a_viewport, a_displaySize, slotPos, markerHalf, a_color, 1.6f);
                }
            } else {
                const std::string badge = fmt::format(
                    "召回落点[面前]: 距玩家 {:.0f} ({:.1f}m) | 间距 {:.0f}",
                    playerDist,
                    GameUnitToMeter(playerDist),
                    spacing
                );
                a_legend.push_back({ a_color, badge });

                // Forward distance guide from player feet to first row center.
                const RE::NiPoint3 row0Center{
                    a_center.x + forward.x * playerDist,
                    a_center.y + forward.y * playerDist,
                    a_center.z
                };
                DrawWorldSegment(a_drawList, a_matrix, a_viewport, a_displaySize, a_center, row0Center, softColor, 1.8f);

                // Preview 2 rows x 5 columns = 10 slots.
                constexpr int kRows = 2;
                constexpr int kCols = 5;
                RE::NiPoint3 grid[kRows][kCols]{};
                for (int r = 0; r < kRows; ++r) {
                    for (int c = 0; c < kCols; ++c) {
                        const std::size_t idx = static_cast<std::size_t>(r * kCols + c);
                        const RE::NiPoint3 offset = Ext::ShrinkRecall::ComputePlacementOffset(idx, placement, forward, right);
                        grid[r][c] = { a_center.x + offset.x, a_center.y + offset.y, a_center.z };
                        DrawWorldDiamondMarker(a_drawList, a_matrix, a_viewport, a_displaySize, grid[r][c], markerHalf, a_color, 1.8f);
                    }
                    // Connect row left-to-right.
                    DrawWorldSegment(a_drawList, a_matrix, a_viewport, a_displaySize, grid[r][0], grid[r][kCols - 1], r == 0 ? a_color : softColor, r == 0 ? 2.1f : 1.4f);
                }
                // Connect row 0 to row 1 at center column so row spacing is visually clear.
                DrawWorldSegment(a_drawList, a_matrix, a_viewport, a_displaySize, grid[0][2], grid[1][2], softColor, 1.6f);

                ImVec2 badgeScreen{};
                const RE::NiPoint3 badgeWorld{ row0Center.x, row0Center.y, row0Center.z + 24.0f };
                if (ProjectWorldPoint(a_matrix, a_viewport, a_displaySize, badgeWorld, badgeScreen)) {
                    if (badgeScreen.x >= 40.0f && badgeScreen.x <= a_displaySize.x - 40.0f &&
                        badgeScreen.y >= 30.0f && badgeScreen.y <= a_displaySize.y - 30.0f) {
                        DrawPillBadge(a_drawList, badgeScreen, badge, a_color);
                    }
                }
            }
        }

        void DrawLegend(ImDrawList* a_drawList, const std::vector<LegendEntry>& a_entries) {
            if (a_entries.empty()) {
                return;
            }

            const float x0 = 20.0f;
            const float y0 = 20.0f;
            const float pad = 8.0f;
            const float lineGap = 4.0f;
            const float dotRadius = 5.0f;
            const float dotOffset = 16.0f;
            const float lineHeight = ImGui::GetTextLineHeight();

            float maxWidth = 0.0f;
            for (const auto& entry : a_entries) {
                maxWidth = std::max(maxWidth, ImGui::CalcTextSize(entry.Text.c_str()).x);
            }

            const float boxW = pad * 2.0f + dotOffset + maxWidth;
            const float boxH = pad * 2.0f + static_cast<float>(a_entries.size()) * lineHeight +
                               static_cast<float>(a_entries.size() - 1) * lineGap;

            a_drawList->AddRectFilled({ x0, y0 }, { x0 + boxW, y0 + boxH }, IM_COL32(10, 13, 18, 175), 6.0f);
            a_drawList->AddRect({ x0, y0 }, { x0 + boxW, y0 + boxH }, IM_COL32(255, 255, 255, 65), 6.0f, 0, 1.0f);

            float cy = y0 + pad;
            for (const auto& entry : a_entries) {
                a_drawList->AddCircleFilled({ x0 + pad + dotRadius, cy + lineHeight * 0.5f }, dotRadius, entry.Color);
                a_drawList->AddText({ x0 + pad + dotOffset, cy }, IM_COL32(240, 245, 255, 240), entry.Text.c_str());
                cy += lineHeight + lineGap;
            }
        }

    }

    bool HasAnyActiveVisual() {
        const auto& rv = Config::Extensions.RangeVisuals;
        return rv.bShowSizeLimitRange ||
               rv.bShowStompAssistRange ||
               rv.bShowRecallSearchRange ||
               rv.bShowRecallPlacementRange;
    }

    void Draw() {
        if (!HasAnyActiveVisual() || !State::InGame()) {
            return;
        }

        if (auto* ui = RE::UI::GetSingleton()) {
            if (ui->IsMenuOpen(RE::MainMenu::MENU_NAME) || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) {
                return;
            }
        }

        if (!Hooks::World::RawWorldToCamMatrix || !Hooks::World::RawViewPort) {
            return;
        }

        Actor* player = PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded()) {
            return;
        }

        ImDrawList* drawList = ImGui::GetBackgroundDrawList();
        if (!drawList) {
            return;
        }

        const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
        if (displaySize.x <= 1.0f || displaySize.y <= 1.0f) {
            return;
        }

        const auto& matrix = Hooks::World::RawWorldToCamMatrix->data;
        const auto& viewport = *Hooks::World::RawViewPort;
        const RE::NiPoint3 playerPos = player->GetPosition();
        const RE::NiPoint3 ringCenter{ playerPos.x, playerPos.y, playerPos.z + kGroundLift };
        const RE::NiPoint3 camForward = GetCameraForwardXY(player);

        const auto& rv = Config::Extensions.RangeVisuals;
        std::vector<LegendEntry> legend;
        legend.reserve(4);

        ImFontManager::Push(ImFontManager::ActiveFontType::kText);

        if (rv.bShowSizeLimitRange) {
            const float radius = Ext::GetSizeLimitMaxDistance();
            const bool active = Ext::SizeLimitRulesActive() && Config::Extensions.SizeLimit.bEnableDistanceLimit;
            const ImU32 color = active ? IM_COL32(80, 195, 255, 230) : IM_COL32(130, 170, 200, 150);
            const char* suffix = !Ext::SizeLimitRulesActive()
                ? " [规则已关]"
                : (!Config::Extensions.SizeLimit.bEnableDistanceLimit ? " [未启用限制]" : "");
            const std::string label = fmt::format(
                "体型规则生效范围: {:.0f} ({:.1f}m){}",
                radius,
                GameUnitToMeter(radius),
                suffix
            );
            legend.push_back({ color, label });
            DrawWorldRing(drawList, matrix, viewport, displaySize, ringCenter, radius, color, 2.5f, true, camForward, label);
        }

        if (rv.bShowStompAssistRange) {
            const float actualRadius = Ext::GetStompAssistSearchDistance(player);
            const float baseRadius = std::max(0.0f, std::isfinite(Config::Extensions.StompAssist.fSearchRadius) ? Config::Extensions.StompAssist.fSearchRadius : 36.0f);
            const bool active = Config::Extensions.StompAssist.bEnable || Config::Extensions.StompAssist.bAIStompKickFix;
            const ImU32 color = active ? IM_COL32(85, 240, 130, 235) : IM_COL32(130, 190, 150, 150);
            const std::string label = fmt::format(
                "踩踏辅助范围: {:.0f} ({:.1f}m) [基准 {:.0f} x 1.6 x {:.2f}x]{}",
                actualRadius,
                GameUnitToMeter(actualRadius),
                baseRadius,
                get_visual_scale(player),
                active ? "" : " [未启用]"
            );
            legend.push_back({ color, label });
            DrawWorldRing(drawList, matrix, viewport, displaySize, ringCenter, actualRadius, color, 2.5f, true, camForward, label);
        }

        if (rv.bShowRecallSearchRange) {
            const float radius = Ext::ShrinkRecall::GetSearchRadius();
            const ImU32 color = IM_COL32(255, 195, 65, 225);
            const std::string label = fmt::format(
                "召回搜索范围: {:.0f} ({:.1f}m)",
                radius,
                GameUnitToMeter(radius)
            );
            legend.push_back({ color, label });
            DrawWorldRing(drawList, matrix, viewport, displaySize, ringCenter, radius, color, 2.3f, true, camForward, label);
        }

        if (rv.bShowRecallPlacementRange) {
            DrawRecallPlacementPreview(
                drawList,
                matrix,
                viewport,
                displaySize,
                player,
                ringCenter,
                camForward,
                IM_COL32(255, 110, 190, 235),
                legend
            );
        }

        DrawLegend(drawList, legend);

        ImFontManager::Pop();
    }

}
