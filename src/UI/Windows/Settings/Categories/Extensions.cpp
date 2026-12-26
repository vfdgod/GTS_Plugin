#include "UI/Windows/Settings/Categories/Extensions.hpp"
#include "UI/Windows/Settings/SettingsWindow.hpp"

#include "UI/Core/ImInput.hpp"
#include "UI/Core/ImUtil.hpp"

#include "UI/Controls/Button.hpp"
#include "UI/Controls/CheckBox.hpp"
#include "UI/Controls/ComboBox.hpp"
#include "UI/Controls/ConditionalHeader.hpp"
#include "UI/Controls/Slider.hpp"
#include "UI/Controls/Text.hpp"
#include "UI/Controls/ToolTip.hpp"

#include "Config/Config.hpp"
#include "Config/Keybinds.hpp"
#include "Data/Persistent.hpp"
#include "Extensions/DataEditorUI.hpp"
#include "Extensions/Localization.hpp"
#include "Extensions/MaleAnimAdapt.hpp"
#include "Extensions/MaleCameraAdapt.hpp"
#include "Extensions/OverrideManager.hpp"
#include "Extensions/RangeVisualizer.hpp"
#include "Extensions/ShrinkRecall.hpp"
#include "Extensions/SizeLimitRules.hpp"
#include "Extensions/StompAssist.hpp"
#include "Managers/Animation/Utils/CooldownManager.hpp"
#include "Managers/Damage/Utils/SizeDamageUtils.hpp"
#include "UI/GTSMenu.hpp"
#include "Utils/Actor/GTSUtils.hpp"

#include <algorithm>
#include <cmath>

namespace GTS {

	namespace {
		constexpr float SizeRuleFixedLimitMin = Ext::kSizeOverrideMin;
		constexpr float SizeRuleFixedLimitMax = Ext::kSizeOverrideMax;
		constexpr float ActionFitExtraShrinkMax = 1.0f - Ext::kSizeOverrideMin;

		PSString TKeyDisabled = "禁用此输入事件。\n"
			"禁用的事件会被游戏完全忽略，永远不会触发。";

		PSString TKeyExclusive = "当动作标记为独占时，只有按下完全匹配的按键组合才会激活。\n"
			"（例如：某动作需要 ALT+E 激活，而你在触发时还按着 W，则在此标记启用时不会发生任何事，除非先松开 W。）";

		PSString TKeyTrigger = "动作触发类型会改变动作的激活方式。\n\n"
			"- Once：按下按键组合时触发一次动作。\n"
			"- Release：按下后松开按键时才触发动作。\n"
			"- Continuous：只要按住按键组合，每个游戏帧都会触发动作事件。";

		PSString TKeyBlockInput = "通常按下按键组合时，当前按住的按键会同时发送给模组和游戏。\n"
			"根据按键不同，这可能产生不想要的效果，所以需要此选项。\n\n"
			"- Automatic：仅当对应 GTS 动作有效时，阻止游戏读取该动作按键。\n"
			"- Never：即使动作有效，也永不阻止游戏读取该动作按键。\n"
			"- Always：无论动作是否会触发/执行，都始终阻止游戏读取此按键组合。";

		PSString TKeyDuration = "按下按键后，为动作触发添加时间延迟。\n"
			"（例如触发类型为 Once 且此值为 1.0 时，需要按住正确按键组合至少 1 秒，此事件动作才会触发。）";

		PSString TKeyRebind = "修改触发此事件的按键组合。\n"
			"创建按键组合时不需要一直按住按键；按下一次就会追加到列表中。\n"
			"输入新的按键组合后，再次点击此按钮即可保存。\n"
			"按 ESC 可取消重新绑定。";

		PSString TKeyOptions = "点击打开此按键绑定的高级设置。";

		template <class Enum>
		std::string EnumName(Enum a_value) {
			return std::string(magic_enum::enum_name(a_value));
		}

		const char* GetShrinkModeLabel(LShrinkApplicationMode_t a_mode) {
			switch (a_mode) {
				case LShrinkApplicationMode_t::kGradual:
					return "逐渐缩小";
				case LShrinkApplicationMode_t::kInstant:
					return "瞬间缩小";
				default:
					return "未知模式";
			}
		}

		const char* GetShrinkModeTooltip(LShrinkApplicationMode_t a_mode) {
			switch (a_mode) {
				case LShrinkApplicationMode_t::kGradual:
					return "尺寸降低时，继续沿用当前 half-life 平滑过渡到目标体型。\n"
					       "适用于法术、药水、伤害、游戏模式，以及超过体型上限后的系统回拉。";
				case LShrinkApplicationMode_t::kInstant:
					return "尺寸降低时，直接把当前显示体型同步到新的目标体型，不再等待平滑收缩。\n"
					       "适用于法术、药水、伤害、游戏模式，以及超过体型上限后的系统回拉。\n"
					       "只影响“变小”方向；变大仍按原逻辑处理。";
				default:
					return "";
			}
		}

		bool TryParseShrinkMode(const std::string& a_value, LShrinkApplicationMode_t& a_out) {
			if (auto parsed = magic_enum::enum_cast<LShrinkApplicationMode_t>(a_value); parsed.has_value()) {
				a_out = *parsed;
				return true;
			}
			return false;
		}

		bool TryParseRuleTarget(const std::string& a_value, LSizeLimitRuleTarget_t& a_out) {
			if (auto parsed = magic_enum::enum_cast<LSizeLimitRuleTarget_t>(a_value); parsed.has_value()) {
				a_out = *parsed;
				return true;
			}
			return false;
		}

		bool TryParseRuleMode(const std::string& a_value, LSizeLimitRuleMode_t& a_out) {
			if (auto parsed = magic_enum::enum_cast<LSizeLimitRuleMode_t>(a_value); parsed.has_value()) {
				a_out = *parsed;
				return true;
			}
			return false;
		}

		LSizeLimitRuleTarget_t GetRuleTarget(const SizeLimitRule_t& a_rule) {
			LSizeLimitRuleTarget_t target = LSizeLimitRuleTarget_t::kHumanoidNPC;
			TryParseRuleTarget(a_rule.sTarget, target);
			return target;
		}

		LSizeLimitRuleMode_t GetRuleMode(const SizeLimitRule_t& a_rule) {
			LSizeLimitRuleMode_t mode = LSizeLimitRuleMode_t::kFixedLimit;
			TryParseRuleMode(a_rule.sMode, mode);
			return mode;
		}

		const char* GetRuleTargetLabel(LSizeLimitRuleTarget_t a_target) {
			switch (a_target) {
				case LSizeLimitRuleTarget_t::kPlayer:
					return "玩家";
				case LSizeLimitRuleTarget_t::kFollower:
					return "追随者";
				case LSizeLimitRuleTarget_t::kHostile:
					return "敌对目标";
				case LSizeLimitRuleTarget_t::kImportant:
					return "重要角色";
				case LSizeLimitRuleTarget_t::kHumanoidNPC:
					return "普通人形 NPC";
				case LSizeLimitRuleTarget_t::kAnimal:
					return "动物";
				case LSizeLimitRuleTarget_t::kCreature:
					return "怪物 / Creature";
				case LSizeLimitRuleTarget_t::kDragon:
					return "龙";
				case LSizeLimitRuleTarget_t::kGiantMammoth:
					return "巨人 / 猛犸";
				case LSizeLimitRuleTarget_t::kMechanical:
					return "机械 / 矮人造物";
				case LSizeLimitRuleTarget_t::kUndead:
					return "不死族";
				case LSizeLimitRuleTarget_t::kOther:
					return "其他（兜底）";
				default:
					return "未知分类";
			}
		}

		const char* GetRuleTargetTooltip(LSizeLimitRuleTarget_t a_target) {
			switch (a_target) {
				case LSizeLimitRuleTarget_t::kPlayer:
					return "只匹配玩家自己。";
				case LSizeLimitRuleTarget_t::kFollower:
					return "匹配追随者/队友类目标。";
				case LSizeLimitRuleTarget_t::kHostile:
					return "匹配当前与玩家敌对，或战斗目标互相指向彼此的非玩家目标。";
				case LSizeLimitRuleTarget_t::kImportant:
					return "匹配带 Essential 或 Protected（重要/受保护）标记的非玩家目标。";
				case LSizeLimitRuleTarget_t::kHumanoidNPC:
					return "匹配普通人形 NPC（含人形吸血鬼）。若同时属于追随者、敌对或重要角色，顺序由规则列表决定。";
				case LSizeLimitRuleTarget_t::kAnimal:
					return "匹配带 AnimalKeyword 的目标。猛犸也可能命中这类，最终以规则顺序为准。";
				case LSizeLimitRuleTarget_t::kCreature:
					return "匹配带 CreatureKeyword 的怪物目标。龙等特殊种类若同时命中，也由顺序决定。";
				case LSizeLimitRuleTarget_t::kDragon:
					return "单独匹配龙类目标。";
				case LSizeLimitRuleTarget_t::kGiantMammoth:
					return "单独匹配巨人和猛犸。";
				case LSizeLimitRuleTarget_t::kMechanical:
					return "匹配 Dwemer / 机械造物。";
				case LSizeLimitRuleTarget_t::kUndead:
					return "匹配带 UndeadKeyword 的非人形不死目标（尸鬼、骷髅、龙祭司、吸血鬼大君等）。";
				case LSizeLimitRuleTarget_t::kOther:
					return "匹配所有剩余非玩家目标。放在列表底部可作为兜底，接住未命中上面分类的 Mod 种族或特殊生物。";
				default:
					return "";
			}
		}

		const char* GetActionFitThresholdModeLabel(LActionFitThresholdMode_t a_mode) {
			switch (a_mode) {
				case LActionFitThresholdMode_t::kVoreGrab:
					return "抓取 / 吞噬 (8x)";
				case LActionFitThresholdMode_t::kCrushThreshold:
					return "当前有效踩爆门槛";
				case LActionFitThresholdMode_t::kMaxVoreOrCrush:
					return "抓/吞 与 踩爆 取较严值";
				default:
					return "未知基准";
			}
		}

		const char* GetActionFitThresholdModeTooltip(LActionFitThresholdMode_t a_mode) {
			switch (a_mode) {
				case LActionFitThresholdMode_t::kVoreGrab:
					return "按抓取与吞噬所需的 8.0x 体积差计算，并自动计入玩家与目标各自的碰撞盒倍率。";
				case LActionFitThresholdMode_t::kCrushThreshold:
					return "联动左侧「自定义踩爆门槛」（未启用时为原版 10.0x），按双方碰撞盒倍率计算。";
				case LActionFitThresholdMode_t::kMaxVoreOrCrush:
					return "同时满足抓取/吞噬 (8.0x) 与当前有效踩爆门槛，自动取两者中更严格的上限。";
				default:
					return "";
			}
		}

		bool TryParseActionFitThresholdMode(const std::string& a_value, LActionFitThresholdMode_t& a_out) {
			if (auto parsed = magic_enum::enum_cast<LActionFitThresholdMode_t>(a_value); parsed.has_value()) {
				a_out = *parsed;
				return true;
			}
			return false;
		}

		const char* GetRuleModeLabel(LSizeLimitRuleMode_t a_mode) {
			switch (a_mode) {
				case LSizeLimitRuleMode_t::kNaturalCeiling:
					return "自然体型封顶";
				case LSizeLimitRuleMode_t::kNaturalLock:
					return "锁定自然体型";
				case LSizeLimitRuleMode_t::kFixedLimit:
					return "固定上限";
				case LSizeLimitRuleMode_t::kActionFit:
					return "动作适应";
				case LSizeLimitRuleMode_t::kSystemAuto:
					return "原系统自动";
				case LSizeLimitRuleMode_t::kUnlimited:
					return "无限";
				default:
					return "未知模式";
			}
		}

		const char* GetRuleModeTooltip(LSizeLimitRuleMode_t a_mode) {
			switch (a_mode) {
				case LSizeLimitRuleMode_t::kNaturalCeiling:
					return "严格硬上限：阻止目标高于自然体型（不受药水/附魔/臀压突破），允许被继续缩小。";
				case LSizeLimitRuleMode_t::kNaturalLock:
					return "严格锁定在自然体型：放大和缩小都会被拦住或逐步拉回，不受药水/附魔/臀压突破。";
				case LSizeLimitRuleMode_t::kFixedLimit:
					return "将最大体型限制在你设置的数值；若目标当前高于该值，会被逐步压回。\n"
					       "玩家与追随者保留药水/附魔/臀压等临时突破加成，其他 NPC 严格封顶。";
				case LSizeLimitRuleMode_t::kActionFit:
					return "严格硬上限：动态跟随当前玩家体型与双方碰撞盒倍率，为选定动作保留可用体型差（最高不超过目标自然体型）。玩家不提供此模式。";
				case LSizeLimitRuleMode_t::kSystemAuto:
					return "命中这条规则后停止继续匹配，不写额外 override，改为沿用该目标原本的 GTS 成长公式。";
				case LSizeLimitRuleMode_t::kUnlimited:
					return "命中这条规则后直接取消额外上限。";
				default:
					return "";
			}
		}

		bool RuleTargetSupportsActionFit(LSizeLimitRuleTarget_t a_target) {
			return a_target != LSizeLimitRuleTarget_t::kPlayer;
		}

		bool RuleTargetSupportsCombatOnly(LSizeLimitRuleTarget_t) {
			return true;
		}

		const char* GetRuleCombatOnlyTooltip(LSizeLimitRuleTarget_t) {
			return "开启后，只有当前处于战斗中的该分类目标才会命中这条规则；未开战目标会继续按下方规则匹配。\n"
			       "若上方开启了「仅限与玩家/队友交战」，则只有与玩家或队友直接交战/同处一场战斗的目标才算战斗中，远处 NPC 与野怪互殴不会触发。\n"
			       "同一分类最多可添加 2 条规则（例如上方一条「仅限战斗中」，下方一条默认规则）。";
		}

		bool DrawUnboundedSliderF(
			const char* a_label,
			float* a_value,
			float a_softMin,
			float a_softMax,
			const char* a_tooltip,
			const char* a_fmt = "%.1f",
			bool a_disabled = false,
			bool a_hasMin = true,
			float a_minValue = 0.0f,
			float a_dragSpeed = 1.0f
		) {
			if (!a_value) {
				return false;
			}
			if (!std::isfinite(*a_value)) {
				*a_value = a_hasMin ? a_minValue : 0.0f;
			} else if (a_hasMin && *a_value < a_minValue) {
				*a_value = a_minValue;
			}

			ImGui::BeginDisabled(a_disabled);
			ImGui::PushID(a_label);

			const float totalWidth = ImGui::CalcItemWidth();
			const float innerSpacing = ImGui::GetStyle().ItemInnerSpacing.x;
			const float sliderWidth = std::max(60.0f, totalWidth * 0.64f);
			const float dragWidth = std::max(48.0f, totalWidth - sliderWidth - innerSpacing);

			const std::string tipText = (a_tooltip && a_tooltip[0] != '\0')
				? std::string(a_tooltip) + "\n无上限：左侧滑条用于常用范围微调；右侧数值框可无限向右拖动（按住 Shift 加速 10 倍）或点击直接输入任意大数值。"
				: std::string("无上限：左侧滑条用于常用范围微调；右侧数值框可无限向右拖动或点击直接输入任意大数值。");

			bool changed = false;
			ImGui::SetNextItemWidth(sliderWidth);
			if (ImGui::SliderFloat("##slider", a_value, a_softMin, a_softMax, a_fmt, ImGuiSliderFlags_None)) {
				changed = true;
			}
			ImGuiEx::Tooltip(tipText.c_str());

			ImGui::SameLine(0.0f, innerSpacing);
			const float adaptiveSpeed = std::max(a_dragSpeed, std::abs(*a_value) * 0.01f);
			ImGui::SetNextItemWidth(dragWidth);
			if (ImGui::DragFloat(a_label, a_value, adaptiveSpeed, 0.0f, 0.0f, a_fmt, ImGuiSliderFlags_None)) {
				changed = true;
			}
			ImGuiEx::Tooltip(tipText.c_str());

			if (!std::isfinite(*a_value)) {
				*a_value = a_hasMin ? a_minValue : 0.0f;
			} else if (a_hasMin && *a_value < a_minValue) {
				*a_value = a_minValue;
			}

			ImGui::PopID();
			ImGui::EndDisabled();
			return changed;
		}

		SizeLimitRule_t MakeDefaultRule(LSizeLimitRuleTarget_t a_target, bool a_combatOnly = false) {
			SizeLimitRule_t rule;
			rule.bEnabled = true;
			rule.sTarget = EnumName(a_target);
			rule.sMode = EnumName(LSizeLimitRuleMode_t::kFixedLimit);
			rule.fValue = 1.0f;
			rule.bCombatOnly = a_combatOnly;
			return rule;
		}

		int CountRulesForTarget(const std::vector<SizeLimitRule_t>& a_rules, LSizeLimitRuleTarget_t a_target) {
			int count = 0;
			for (const auto& rule : a_rules) {
				if (GetRuleTarget(rule) == a_target) {
					++count;
				}
			}
			return count;
		}

		bool HasNonCombatRuleForTarget(const std::vector<SizeLimitRule_t>& a_rules, LSizeLimitRuleTarget_t a_target) {
			for (const auto& rule : a_rules) {
				if (GetRuleTarget(rule) == a_target && !rule.bCombatOnly) {
					return true;
				}
			}
			return false;
		}

		std::vector<LSizeLimitRuleTarget_t> CollectAddableTargets(const std::vector<SizeLimitRule_t>& a_rules) {
			std::vector<LSizeLimitRuleTarget_t> targets;
			targets.reserve(static_cast<size_t>(LSizeLimitRuleTarget_t::kTotal));

			for (int i = 0; i < static_cast<int>(LSizeLimitRuleTarget_t::kTotal); ++i) {
				const auto target = static_cast<LSizeLimitRuleTarget_t>(i);
				if (CountRulesForTarget(a_rules, target) < 2) {
					targets.push_back(target);
				}
			}

			return targets;
		}

		const char* GetRecallFilterModeLabel(LShrinkRecallFilterMode_t a_mode) {
			switch (a_mode) {
				case LShrinkRecallFilterMode_t::kAllShrunken:
					return "全部缩小角色";
				case LShrinkRecallFilterMode_t::kCustomTargets:
					return "自定义分类";
				default:
					return "未知模式";
			}
		}

		const char* GetRecallFilterModeTooltip(LShrinkRecallFilterMode_t a_mode) {
			switch (a_mode) {
				case LShrinkRecallFilterMode_t::kAllShrunken:
					return "只要是非玩家、当前已缩小、活着且已加载的角色，都允许被移动。";
				case LShrinkRecallFilterMode_t::kCustomTargets:
					return "只有命中你在下方勾选分类、并且当前已缩小的角色，才会被移动。";
				default:
					return "";
			}
		}

		const char* GetRecallPlacementLabel(LShrinkRecallPlacement_t a_mode) {
			switch (a_mode) {
				case LShrinkRecallPlacement_t::kRing:
					return "环形";
				case LShrinkRecallPlacement_t::kFront:
					return "面前";
				default:
					return "未知模式";
			}
		}

		const char* GetRecallPlacementTooltip(LShrinkRecallPlacement_t a_mode) {
			switch (a_mode) {
				case LShrinkRecallPlacement_t::kRing:
					return "把目标分散摆在玩家周围的同心圆上，最稳妥，不容易全部堆到正前方。";
				case LShrinkRecallPlacement_t::kFront:
					return "把目标分散摆在玩家前方的数排位置，更方便你正面观察和处理。";
				default:
					return "";
			}
		}

		bool TryParseRecallFilterMode(const std::string& a_value, LShrinkRecallFilterMode_t& a_out) {
			if (auto parsed = magic_enum::enum_cast<LShrinkRecallFilterMode_t>(a_value); parsed.has_value()) {
				a_out = *parsed;
				return true;
			}
			return false;
		}

		bool TryParseRecallPlacement(const std::string& a_value, LShrinkRecallPlacement_t& a_out) {
			if (auto parsed = magic_enum::enum_cast<LShrinkRecallPlacement_t>(a_value); parsed.has_value()) {
				a_out = *parsed;
				return true;
			}
			return false;
		}

		bool IsRecallTargetSelected(const std::vector<std::string>& a_targets, LSizeLimitRuleTarget_t a_target) {
			const std::string_view targetName = magic_enum::enum_name(a_target);
			return std::find(a_targets.begin(), a_targets.end(), targetName) != a_targets.end();
		}

		void SetRecallTargetSelected(std::vector<std::string>& a_targets, LSizeLimitRuleTarget_t a_target, bool a_selected) {
			const std::string targetName = EnumName(a_target);
			const auto iter = std::find(a_targets.begin(), a_targets.end(), targetName);

			if (a_selected) {
				if (iter == a_targets.end()) {
					a_targets.push_back(targetName);
				}
			}
			else if (iter != a_targets.end()) {
				a_targets.erase(iter);
			}
		}
	}

	CategoryExtensions::CategoryExtensions() {
		m_name = "Extensions";
	}

	void CategoryExtensions::SetWindowBusy(bool a_busy) {
		if (auto window = dynamic_cast<SettingsWindow*>(GTSMenu::WindowManager->wSettings)) {
			window->m_busy = a_busy;
			window->m_disableUIInteraction = a_busy;
		}
	}

	bool CategoryExtensions::DrawExtensionInputEvent(BaseEventData_t& a_event, const InputEvent_t& a_defaultEvent) {
		const bool isRebinding = m_rebindingEvent == a_event.Event;
		const bool isAnotherRebinding = !m_rebindingEvent.empty() && !isRebinding;
		const std::string displayName = a_defaultEvent.UIName && a_defaultEvent.UIName[0] != '\0' ?
			L10n::TextStr(a_defaultEvent.UIName) :
			HumanizeString(a_event.Event);
		const char* description = a_defaultEvent.UIDescription ? a_defaultEvent.UIDescription : "";

		std::string visualKeyString;
		auto& visualKeyList = isRebinding ? m_tempKeys : a_event.Keys;
		for (size_t i = 0; i < visualKeyList.size(); ++i) {
			visualKeyString += visualKeyList[i];
			if (i + 1 < visualKeyList.size()) {
				visualKeyString += " + ";
			}
		}
		std::string inputText = visualKeyString.empty() ? "按任意键，或按 ESC 取消" : visualKeyString;

		ImGui::PushID(a_event.Event.c_str());
		ImGui::BeginDisabled(isAnotherRebinding);

		if (ImGui::BeginTable("##ExtensionKeybindRow", 4, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoPadOuterX | ImGuiTableFlags_NoPadInnerX)) {
			const float buttonImageSize = 18.0f * ImGui::GetStyle().FontScaleMain;
			const float buttonSize = buttonImageSize + ImGui::GetStyle().ItemSpacing.x + (ImGui::GetStyle().FramePadding.x * 2.0f);
			const float contentWidth = ImGui::GetContentRegionAvail().x;
			const float nameColWidth = std::min(contentWidth * 0.34f, ImGui::GetFontSize() * 12.0f);
			const float keysColWidth = std::max(contentWidth - nameColWidth - (buttonSize * 2.0f) - (ImGui::GetStyle().ItemSpacing.x * 4.0f), ImGui::GetFontSize() * 8.0f);

			ImGui::TableSetupColumn("##Name", ImGuiTableColumnFlags_WidthFixed, nameColWidth);
			ImGui::TableSetupColumn("##Keys", ImGuiTableColumnFlags_WidthFixed, keysColWidth);
			ImGui::TableSetupColumn("##Rebind", ImGuiTableColumnFlags_WidthFixed, buttonSize);
			ImGui::TableSetupColumn("##Options", ImGuiTableColumnFlags_WidthFixed, buttonSize);

			ImGui::TableNextColumn();
			ImGui::PushFont(nullptr, 21.0f);
			ImGuiEx::TextColorShadow(a_event.Disabled ? ImUtil::Colors::Warning : ImGui::GetStyle().Colors[ImGuiCol_Text], "%s", displayName.c_str());
			if (description[0] != '\0') {
				ImGuiEx::Tooltip(description, true);
			}
			ImGui::PopFont();

			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(keysColWidth - ImGui::GetStyle().CellPadding.x * 2.0f);
			ImGui::BeginDisabled(a_event.Disabled);
			ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
			ImGui::InputText("##KeyRebind", &inputText, ImGuiInputTextFlags_ReadOnly);
			ImGui::PopItemFlag();
			ImGui::EndDisabled();

			ImGui::TableNextColumn();
			SetWindowBusy(!m_rebindingEvent.empty());
			ImGui::BeginDisabled((m_tempKeys.empty() && isRebinding) || a_event.Disabled);
			if (ImGuiEx::ImageButton("##Rebind", isRebinding ? ImageList::Generic_OK : ImageList::Keybind_EditKeybind, 18, TKeyRebind)) {
				if (isRebinding) {
					if (!m_tempKeys.empty()) {
						a_event.Keys = m_tempKeys;
						m_tempKeys.clear();
					}
					m_rebindingEvent.clear();
				}
				else {
					m_rebindingEvent = a_event.Event;
					m_tempKeys.clear();
				}
			}
			ImGui::EndDisabled();

			ImGui::TableNextColumn();
			ImGui::BeginDisabled(isRebinding);
			if (ImGuiEx::ImageButton("##OptionsOpen", ImageList::Keybind_ShowAdvanced, 18, TKeyOptions)) {
				ImGui::OpenPopup("##Options");
			}
			ImGui::EndDisabled();

			if (ImGui::BeginPopup("##Options")) {
				ImGui::Text("额外选项：%s", displayName.c_str());
				ImGui::Separator();
				ImGui::PushItemWidth(250.0f);
				ImGuiEx::CheckBox("禁用", &a_event.Disabled, TKeyDisabled);
				if (!a_event.Disabled) {
					ImGui::BeginDisabled(isRebinding);
					ImGuiEx::CheckBox("独占", &a_event.Exclusive, TKeyExclusive);
					ImGuiEx::ComboEx<LTriggerType_t>("触发类型", a_event.Trigger, TKeyTrigger);
					ImGuiEx::ComboEx<LBlockInputTypes_t>("阻止输入", a_event.BlockInput, TKeyBlockInput);
					ImGui::InputFloat("触发延迟", &a_event.Duration, 0.1f, 0.01f, "%.2f 秒");
					ImGuiEx::Tooltip(TKeyDuration);
					a_event.Duration = std::clamp(a_event.Duration, 0.0f, 10.0f);
					ImGui::EndDisabled();
				}
				ImGui::PopItemWidth();
				ImGui::EndPopup();
			}

			ImGui::EndTable();
		}

		if (isRebinding) {
			if (ImGui::IsKeyReleased(ImGuiKey_Escape)) {
				m_rebindingEvent.clear();
				m_tempKeys.clear();
			}
			else if (!(ImGui::IsAnyItemHovered() && ImGui::IsMouseDown(ImGuiMouseButton_Left))) {
				for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key) {
					if (key == ImGuiKey_Escape) {
						continue;
					}
					if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(key))) {
						auto keyName = ImInput::ImGuiKeyToDIKString(static_cast<ImGuiKey>(key));
						if (keyName == "INVALID") {
							continue;
						}
						if (std::ranges::find(m_tempKeys, keyName) == m_tempKeys.end() && m_tempKeys.size() < 5) {
							m_tempKeys.push_back(keyName);
							std::ranges::sort(m_tempKeys, [](auto& a, auto& b) {
								return a.size() > b.size();
							});
						}
					}
				}
			}
		}

		ImGui::EndDisabled();
		ImGui::PopID();
		return true;
	}

	void CategoryExtensions::DrawExtensionKeybinds() {
		if (ImGui::CollapsingHeader("扩展快捷键", ImUtil::HeaderFlagsDefaultOpen)) {
			ImGuiEx::HelpText("保存方式", "这些快捷键和原按键绑定使用同一份 Input.toml，但只在扩展页显示和编辑。");

			ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(4.0f, 4.0f));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 4.0f));

			bool any = false;
			for (const auto& defaultEvent : DefaultEvents) {
				if (defaultEvent.UICategory != LInputCategory_t::kExtension) {
					continue;
				}

				auto eventIt = std::ranges::find_if(Keybinds::InputEvents, [&](const BaseEventData_t& event) {
					return event.Event == defaultEvent.Event.Event;
				});

				if (eventIt == Keybinds::InputEvents.end()) {
					continue;
				}

				any = true;
				DrawExtensionInputEvent(*eventIt, defaultEvent);
			}

			if (!any) {
				ImGui::TextDisabled("没有可用的扩展快捷键。");
			}

			if (m_rebindingEvent.empty()) {
				SetWindowBusy(false);
			}

			ImGui::PopStyleVar(2);
			ImGui::Spacing();
		}
		else if (!m_rebindingEvent.empty()) {
			m_rebindingEvent.clear();
			m_tempKeys.clear();
			SetWindowBusy(false);
		}
	}

	void CategoryExtensions::DrawLeft() {

		ImUtil_Unique
		{
			PSString TAnim = "实时控制男性 SAM 适配动画（OAR 条件 GTSMaleAnimOverride，优先级 50000+）。\n"
			                 "开启后对男性角色生效；关闭后立刻恢复原版 GTS 动画，无需重启游戏。";
			PSString TCustomAnim = "实时启用自制动画覆盖（OAR 条件 GTSCustomAnimOverride，优先级 60000+）。\n"
			                       "独立目录：Data/meshes/actors/character/animations/OpenAnimationReplacer/GTS_Custom_Anim/\n"
			                       "自制动画优先级高于男性 SAM 适配动画：放入了哪些动作的 .hkx 就优先播放自制动画，\n"
			                       "未放入的动作自动无缝回退到男性 SAM 适配动画（若开启）或原版 GTS 动画。\n"
			                       "注：开关可实时生效；新增 .hkx 文件后需重启游戏让 OAR 载入。";
			PSString TAudio = "实时热切换 Rexzilla 巨兽音效与原版 GTS 音效。\n"
			                  "Rexzilla 音效存放在独立目录 Data/Sound/fx/GTS/Rexzilla/，不会破坏原版文件。\n"
			                  "关闭后立刻恢复原版 GTS 音效，无需重启游戏。";
			PSString TAudioWalk = "替换行走/奔跑脚步声（HighHeels / HighHeels_Alt，x1.5 ~ x96+）。";
			PSString TAudioStomp = "替换轻踩与重踩音效（Stomps Light/Strong 与 HeavyStomp），\n"
			                       "并允许未穿高跟鞋的男性角色直接使用完整的分体型踩踏音效。";
			PSString TAudioJump = "替换跳跃落地音效（JumpLands x2 ~ x96+ 与 FootstepLand_L），\n"
			                      "并允许未穿高跟鞋的男性角色直接使用分体型落地音效。";
			PSString TAudioLaugh = "替换 4 类笑声/战吼槽位（Crush / Struggle / Overkill / Superiority）。";
			PSString TAudioMoan = "替换 6 类成长/吞噬/喘息槽位（Absorption / Crush / Growth / Vore / RipCloth / HugDrain）。";
			PSString TFemale = "一键切换所有已解除的仅限女性限制（与常规页「允许男性角色」双向同步）。\n"
			                   "关闭后立刻恢复原版仅限女性的动作判定、碰撞、成长强化、语音及 3BA 骨骼硬性要求。";
			PSString TRescan = "重新扫描磁盘上的 OAR 男性动画子模组与 Rexzilla 音效文件，并重新应用热替换。";

			if (ImGui::CollapsingHeader("覆盖管理（动画 / 音频 / 限制女性解除 / SAM 镜头）", ImUtil::HeaderFlagsDefaultOpen)) {
				auto& ov = Config::Extensions.Overrides;
				const auto snap = Ext::OverrideManager::GetSnapshot();

				if (ImGuiEx::Button("重新扫描覆盖文件##RescanOverrides", TRescan)) {
					Ext::OverrideManager::RescanDiskAssets();
				}
				ImGui::SameLine();
				ImGui::TextDisabled("SAM动画 %zu(%zu) | 自制 %zu | 音频 %zu/%zu | 限制解除: %s | SAM镜头: %s",
					snap->OarSubmods.size(),
					snap->TotalOarHkxCount,
					snap->TotalCustomOarHkxCount,
					snap->TotalActiveSndrs,
					snap->TotalManagedSndrs,
					snap->FemaleUnlockActive ? "开启" : "关闭",
					Config::Extensions.MaleCamera.bEnable ? "开启" : "关闭"
				);

				// --- 1. Animation Override ---
				ImGui::SeparatorText("1. 动画覆盖（男性 SAM 适配 / 自制动画 / OAR）");
				bool animChanged = false;
				animChanged |= ImGuiEx::CheckBox("启用动画覆盖（男性 SAM 适配）", &ov.bEnableAnimationOverride, TAnim);
				animChanged |= ImGuiEx::CheckBox("使用自制动画（高优先级覆盖）", &ov.bEnableCustomAnimations, TCustomAnim);
				if (animChanged) {
					Ext::OverrideManager::SyncWithConfig(true);
				}

				const char* activeAnimSummary = "已暂停（当前使用原版 GTS 动画）";
				if (snap->CustomAnimOverrideActive && snap->AnimOverrideActive) {
					activeAnimSummary = snap->TotalCustomOarHkxCount > 0
						? "自制动画优先 + 男性 SAM 适配回退生效中"
						: "自制动画已开启（当前目录暂无 .hkx），男性 SAM 适配生效中";
				} else if (snap->CustomAnimOverrideActive) {
					activeAnimSummary = snap->TotalCustomOarHkxCount > 0
						? "仅自制动画生效中（其余回退原版 GTS）"
						: "自制动画已开启（当前目录暂无 .hkx，回退原版 GTS）";
				} else if (snap->AnimOverrideActive) {
					activeAnimSummary = "男性 SAM 适配动画生效中";
				}
				const bool animAnyActive = snap->AnimOverrideActive || snap->CustomAnimOverrideActive;
				const bool animActiveConnected =
					(!snap->AnimOverrideActive || snap->OarApiConnected) &&
					(!snap->CustomAnimOverrideActive || snap->CustomOarApiConnected);
				ImGui::TextColored(
					(animAnyActive && animActiveConnected) ? ImUtil::Colors::OK : ImUtil::Colors::Warning,
					"状态：%s | %s",
					snap->OarStatusText.c_str(),
					activeAnimSummary
				);
				ImGui::TextDisabled(
					"已扫描：SAM 适配 %zu 组(%zu .hkx) | 自制动画 %zu 组(%zu .hkx)",
					snap->OarSubmods.size(),
					snap->TotalOarHkxCount,
					snap->CustomOarSubmods.size(),
					snap->TotalCustomOarHkxCount
				);

				const std::string animTreeLabel = fmt::format(
					"查看男性 SAM 适配明细（{} 组 / {} 个 .hkx）##OarDetailTree",
					snap->OarSubmods.size(),
					snap->TotalOarHkxCount
				);
				if (ImGui::TreeNode(animTreeLabel.c_str())) {
					ImGui::TextDisabled("目录：Data/meshes/actors/character/animations/OpenAnimationReplacer/GTS_Male_SAM/");
					if (snap->OarSubmods.empty()) {
						ImGui::TextColored(ImUtil::Colors::Warning, "未检测到 GTS_Male_SAM OAR 动画包。");
					} else if (ImGui::BeginTable("##OarSubmodsTable", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
						ImGui::TableSetupColumn("子模组", ImGuiTableColumnFlags_WidthStretch, 0.36f);
						ImGui::TableSetupColumn("优先级", ImGuiTableColumnFlags_WidthFixed, 56.0f);
						ImGui::TableSetupColumn("动画数", ImGuiTableColumnFlags_WidthFixed, 56.0f);
						ImGui::TableSetupColumn("条件联动", ImGuiTableColumnFlags_WidthFixed, 76.0f);
						ImGui::TableHeadersRow();

						for (const auto& sub : snap->OarSubmods) {
							ImGui::TableNextRow();
							ImGui::TableNextColumn();
							ImGui::TextUnformatted(sub.DisplayName.c_str());
							if (sub.DisplayName != sub.FolderName) {
								ImGuiEx::Tooltip(sub.FolderName.c_str());
							}
							ImGui::TableNextColumn();
							ImGui::Text("%d", sub.Priority);
							ImGui::TableNextColumn();
							ImGui::Text("%zu", sub.HkxCount);
							ImGui::TableNextColumn();
							if (sub.HasRuntimeCondition) {
								ImGui::TextColored(
									snap->AnimOverrideActive ? ImUtil::Colors::OK : ImUtil::Colors::Warning,
									"%s",
									snap->AnimOverrideActive ? "已启用" : "已暂停"
								);
							} else {
								ImGui::TextColored(ImUtil::Colors::Warning, "未绑定");
							}
						}
						ImGui::EndTable();
					}
					ImGui::TreePop();
				}

				const std::string customAnimTreeLabel = fmt::format(
					"查看自制动画明细（{} 组 / {} 个 .hkx）##CustomOarDetailTree",
					snap->CustomOarSubmods.size(),
					snap->TotalCustomOarHkxCount
				);
				if (ImGui::TreeNode(customAnimTreeLabel.c_str())) {
					ImGui::TextDisabled("目录：Data/meshes/actors/character/animations/OpenAnimationReplacer/GTS_Custom_Anim/");
					if (snap->CustomOarSubmods.empty()) {
						ImGui::TextColored(ImUtil::Colors::Warning, "未检测到 GTS_Custom_Anim 目录。");
					} else {
						if (snap->TotalCustomOarHkxCount == 0) {
							ImGui::TextDisabled("提示：将自制 .hkx 放入 CustomMale/GTS_Actions/ 或 CustomAll/GTS_Actions/ 并重启游戏即可生效。");
						}
						if (ImGui::BeginTable("##CustomOarSubmodsTable", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
							ImGui::TableSetupColumn("子模组", ImGuiTableColumnFlags_WidthStretch, 0.36f);
							ImGui::TableSetupColumn("优先级", ImGuiTableColumnFlags_WidthFixed, 56.0f);
							ImGui::TableSetupColumn("动画数", ImGuiTableColumnFlags_WidthFixed, 56.0f);
							ImGui::TableSetupColumn("条件联动", ImGuiTableColumnFlags_WidthFixed, 76.0f);
							ImGui::TableHeadersRow();

							for (const auto& sub : snap->CustomOarSubmods) {
								ImGui::TableNextRow();
								ImGui::TableNextColumn();
								ImGui::TextUnformatted(sub.DisplayName.c_str());
								if (sub.DisplayName != sub.FolderName) {
									ImGuiEx::Tooltip(sub.FolderName.c_str());
								}
								ImGui::TableNextColumn();
								ImGui::Text("%d", sub.Priority);
								ImGui::TableNextColumn();
								ImGui::Text("%zu", sub.HkxCount);
								ImGui::TableNextColumn();
								if (sub.HasRuntimeCondition) {
									ImGui::TextColored(
										snap->CustomAnimOverrideActive ? ImUtil::Colors::OK : ImUtil::Colors::Warning,
										"%s",
										snap->CustomAnimOverrideActive ? "已启用" : "已暂停"
									);
								} else {
									ImGui::TextColored(ImUtil::Colors::Warning, "未绑定");
								}
							}
							ImGui::EndTable();
						}
					}
					ImGui::TreePop();
				}

				// --- 2. Audio Override ---
				ImGui::SeparatorText("2. 音频覆盖（Rexzilla 巨兽音效）");
				bool audioChanged = false;
				if (ImGuiEx::CheckBox("启用音频覆盖（Rexzilla 巨兽音效）", &ov.bEnableAudioOverride, TAudio)) {
					audioChanged = true;
				}
				ImGui::BeginDisabled(!ov.bEnableAudioOverride);
				audioChanged |= ImGuiEx::CheckBox("行走脚步##AudioWalk", &ov.bAudioWalkFootsteps, TAudioWalk);
				ImGui::SameLine();
				audioChanged |= ImGuiEx::CheckBox("轻/重踩踏##AudioStomp", &ov.bAudioStomps, TAudioStomp);
				ImGui::SameLine();
				audioChanged |= ImGuiEx::CheckBox("跳跃落地##AudioJump", &ov.bAudioJumpLands, TAudioJump);
				audioChanged |= ImGuiEx::CheckBox("笑声/战吼##AudioLaugh", &ov.bAudioLaughs, TAudioLaugh);
				ImGui::SameLine();
				audioChanged |= ImGuiEx::CheckBox("成长/吞噬/喘息##AudioMoan", &ov.bAudioMoans, TAudioMoan);
				ImGui::EndDisabled();
				if (audioChanged) {
					Ext::OverrideManager::SyncWithConfig(true);
				}

				ImGui::TextColored(
					(snap->AudioPathVerified && snap->TotalActiveSndrs > 0) ? ImUtil::Colors::OK : ImUtil::Colors::Warning,
					"状态：%s",
					snap->AudioStatusText.c_str()
				);
				ImGui::TextDisabled(
					"独立音效库：Data/Sound/fx/GTS/Rexzilla/（已检测 %zu 个 WAV，覆盖 %zu / %zu 个 SNDR）",
					snap->TotalRexWavFiles,
					snap->TotalActiveSndrs,
					snap->TotalManagedSndrs
				);
				if (ov.bEnableAudioOverride &&
					((ov.bAudioLaughs && !Config::Audio.bLaughEnable) || (ov.bAudioMoans && !Config::Audio.bMoanEnable))) {
					ImGui::TextColored(
						ImUtil::Colors::Warning,
						"提示：原版「音频」页当前未勾选笑声/喘息，勾选后即可听到巨兽吼声。"
					);
				}

				// Audio Override Volume Multipliers
				{
					auto& av = Config::Extensions.AudioVolumes;
					av.fMasterGain   = std::clamp(av.fMasterGain,   0.0f, 3.0f);
					av.fWalkGain     = std::clamp(av.fWalkGain,     0.0f, 3.0f);
					av.fStompGain    = std::clamp(av.fStompGain,    0.0f, 3.0f);
					av.fJumpLandGain = std::clamp(av.fJumpLandGain, 0.0f, 3.0f);
					av.fLaughGain    = std::clamp(av.fLaughGain,    0.0f, 3.0f);
					av.fMoanGain     = std::clamp(av.fMoanGain,     0.0f, 3.0f);

					PSString TMasterVol = "对已替换的 Rexzilla 音频整体乘以该音量倍率（0.0x 静音 ~ 3.0x 强推满电平）。\n"
					                      "注：天际音频引擎单声道上限为 1.0（0 dB），提高倍率会把中小体型偏轻的脚步/踩踏/吼声直接推满到上限；\n"
					                      "若仍想让巨兽音效更突出，可同时展开下方「主游戏与 GTS 声道混音器」调低背景音乐/环境/NPC 音量。";
					ImGui::BeginDisabled(!ov.bEnableAudioOverride);
					ImGuiEx::SliderF("音频覆盖总音量##RexMasterGain", &av.fMasterGain, 0.0f, 3.0f, TMasterVol, "%.2fx");
					if (ImGui::TreeNode("分类音量微调##RexSubVolTree")) {
						ImGuiEx::SliderF("行走脚步音量##RexWalkVol",     &av.fWalkGain,     0.0f, 3.0f, "行走/奔跑 Rexzilla 脚步倍率。", "%.2fx");
						ImGuiEx::SliderF("轻/重踩踏音量##RexStompVol",   &av.fStompGain,    0.0f, 3.0f, "轻踩/重踩 Rexzilla 踩踏倍率。", "%.2fx");
						ImGuiEx::SliderF("跳跃落地音量##RexJumpVol",     &av.fJumpLandGain, 0.0f, 3.0f, "跳跃落地 Rexzilla 音效倍率。", "%.2fx");
						ImGuiEx::SliderF("笑声/战吼音量##RexLaughVol",   &av.fLaughGain,    0.0f, 3.0f, "Rexzilla 笑声/战吼倍率（可补偿原版 0.325 默认语音衰减）。", "%.2fx");
						ImGuiEx::SliderF("成长/吞噬/喘息音量##RexMoanVol", &av.fMoanGain,   0.0f, 3.0f, "Rexzilla 成长/吞噬/喘息倍率。", "%.2fx");
						ImGui::TreePop();
					}
					ImGui::EndDisabled();
				}

				// Main Game & GTS Channel Mixer (BGSSoundCategory live control)
				if (ImGui::TreeNode("主游戏与 GTS 声道混音器（可调背景/音乐/NPC 语音等）##GameAudioMixerTree")) {
					auto& mx = Config::Extensions.GameAudioMixer;
					const bool mixerReady = Ext::OverrideManager::IsGameAudioMixerReady();

					PSString TMixerEnable = "开启后，实时通过 Skyrim 引擎声道分类（BGSSoundCategory）覆盖主游戏背景音、音乐、NPC 语音及 GTS 声道音量。\n"
					                        "关闭后立即恢复进入游戏时的原始声道音量，不会永久破坏你的 Skyrim.ini。";
					if (ImGuiEx::CheckBox("启用声道混音覆盖##MixerEnable", &mx.bEnable, TMixerEnable, !mixerReady)) {
						Ext::OverrideManager::SyncGameAudioMixer(true);
					}
					ImGui::SameLine();
					if (ImGuiEx::Button("读取当前游戏音量##MixerCapture", "读取此刻游戏内各声道的实际音量到下方滑条。", !mixerReady)) {
						Ext::OverrideManager::CaptureCurrentGameAudioMixer();
					}
					ImGui::SameLine();
					if (ImGuiEx::Button("恢复原版音量##MixerRestore", "关闭声道混音并立即恢复进入游戏时的原始音量。", !mixerReady)) {
						Ext::OverrideManager::RestoreOriginalGameAudioMixer();
					}

					if (!mixerReady) {
						ImGui::TextColored(ImUtil::Colors::Warning, "声道混音器尚未就绪（等待游戏数据加载）。");
					} else {
						bool mixerChanged = false;
						auto drawPctSlider = [&](const char* a_label, float* a_val, const char* a_tip) {
							float pct = std::clamp(*a_val, 0.0f, 1.0f) * 100.0f;
							if (ImGuiEx::SliderF(a_label, &pct, 0.0f, 100.0f, a_tip, "%.0f%%")) {
								*a_val = std::clamp(pct * 0.01f, 0.0f, 1.0f);
								mx.bEnable = true;
								mixerChanged = true;
							}
						};

						ImGui::SeparatorText("主游戏声道（Skyrim.esm）");
						drawPctSlider("背景音乐 (Music)##MxMus",       &mx.fMusic,         "控制主游戏背景音乐（AudioCategoryMUS）。独立于 GTS 音效。");
						drawPctSlider("环境背景音 (Ambient)##MxAmb",   &mx.fAmbient,       "控制室外风声/鸟叫与室内环境底噪（AMB + AMBr），原版菜单无此滑条。独立于 GTS 音效。");
						drawPctSlider("NPC / 角色语音 (Voice)##MxVoc", &mx.fVoiceNPC,      "控制 NPC 对话与战斗喊话（AudioCategoryVOCGeneral）。独立于 GTS 音效。");
						drawPctSlider("主游戏脚步 (Footsteps)##MxFst", &mx.fGameFootsteps, "控制原版玩家与 NPC 脚步声（FST + FSTnpc）。独立于 GTS 巨兽脚步。");
						drawPctSlider("主游戏音效 (SFX)##MxSfx",       &mx.fGameSFX,       "控制主游戏战斗/环境音效（AudioCategorySFX）。注：GTS 脚步/特效不受此项影响，但 GTS 语音声道受其父级影响。");

						ImGui::SeparatorText("GTS 专属声道（GTS.esp）");
						drawPctSlider("GTS 脚步声道##MxGtsFst",        &mx.fGTSFootsteps,       "GTS 巨兽行走/踩踏/跳跃主声道（独立于主游戏 SFX）。");
						drawPctSlider("GTS 脚步碎石/震动##MxGtsFfx",   &mx.fGTSFootstepEffects, "GTS 脚步附加的碎石与地动低鸣声道（独立于主游戏 SFX）。");
						drawPctSlider("GTS 语音/吼声声道##MxGtsVoc",   &mx.fGTSVoice,           "GTS 笑声/战吼/喘息声道。");
						drawPctSlider("GTS 特效/碾碎声道##MxGtsFx",    &mx.fGTSEffects,         "GTS 魔法特效与踩碎/冲击声道（独立于主游戏 SFX）。");

						if (mixerChanged) {
							Ext::OverrideManager::SyncGameAudioMixer(true);
						}
					}
					ImGui::TreePop();
				}

				const std::string audioTreeLabel = fmt::format(
					"查看音频覆盖明细（{} / {} 个 SNDR 生效）##AudioDetailTree",
					snap->TotalActiveSndrs,
					snap->TotalManagedSndrs
				);
				if (ImGui::TreeNode(audioTreeLabel.c_str())) {
					if (ImGui::BeginTable("##AudioGroupsTable", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
						ImGui::TableSetupColumn("分类", ImGuiTableColumnFlags_WidthStretch, 0.28f);
						ImGui::TableSetupColumn("SNDR", ImGuiTableColumnFlags_WidthFixed, 68.0f);
						ImGui::TableSetupColumn("WAV", ImGuiTableColumnFlags_WidthFixed, 46.0f);
						ImGui::TableSetupColumn("当前状态", ImGuiTableColumnFlags_WidthFixed, 84.0f);
						ImGui::TableHeadersRow();

						for (const auto& g : snap->AudioGroups) {
							ImGui::TableNextRow();
							ImGui::TableNextColumn();
							ImGui::TextUnformatted(g.DisplayName.c_str());
							ImGuiEx::Tooltip(g.TargetSummary.c_str());
							ImGui::TableNextColumn();
							ImGui::Text("%zu/%zu", g.ActiveSndrs, g.TotalSndrs);
							ImGui::TableNextColumn();
							ImGui::Text("%zu", g.RexWavFiles);
							ImGui::TableNextColumn();
							if (g.ActiveSndrs > 0) {
								ImGui::TextColored(ImUtil::Colors::OK, "Rexzilla");
							} else if (g.ReadySndrs == 0) {
								ImGui::TextColored(ImUtil::Colors::Warning, "缺少文件");
							} else {
								ImGui::TextDisabled("原版 GTS");
							}
						}
						ImGui::EndTable();
					}
					ImGui::TreePop();
				}

				// --- 3. Female Restriction Unlock ---
				ImGui::SeparatorText("3. 限制女性解除（男性全功能与骨骼兼容）");
				bool unlockFemale = ov.bUnlockFemaleRestrictions && Config::General.bEnableMales;
				if (ImGuiEx::CheckBox("启用限制女性解除", &unlockFemale, TFemale)) {
					ov.bUnlockFemaleRestrictions = unlockFemale;
					Config::General.bEnableMales = unlockFemale;
					Ext::OverrideManager::SyncWithConfig(true);
				}
				ImGui::TextColored(
					unlockFemale ? ImUtil::Colors::OK : ImUtil::Colors::Warning,
					"状态：%s",
					unlockFemale
						? "已解除（已同步常规页「允许男性角色」，男性功能与骨骼回退全部生效）"
						: "已关闭（恢复原版仅限女性限制与 3BA 骨骼硬性检查）"
				);

				if (ImGui::TreeNode("查看已解除的女性限制清单（8 项）##FemaleUnlockTree")) {
					static constexpr std::array<std::pair<const char*, const char*>, 8> kUnlockedItems = {{
						{ "全局男性开关 (bEnableMales)", "解锁随机成长、游戏模式、AI 行动、尺寸受击与速度判定" },
						{ "动态骨骼碰撞 (DynamicCollisionController)", "男性玩家启用骨骼驱动碰撞，并兼容 L/R Calf 骨骼回退" },
						{ "家具坐姿判定 (FurnitureAnimations)", "男性坐下/起身正常触发家具压制碰撞箱" },
						{ "缓慢生长强化 (SlowGrow)", "男性施法可正常触发 320x 强化爆发与粒子特效" },
						{ "语音 / 吼声 / SexLab (MoansLaughs)", "解除男性播放笑声、喘息及 SexLab 声线的性别拦截" },
						{ "队友筛选 (FindFemaleTeammates)", "允许男性追随者被纳入 GTS 队友列表" },
						{ "无 3BA 胸部骨骼回退 (Spine2 / Spine1)", "BoobCrush / Stomp_Under_FullBody / Proning / Heart / AttachPoint / LaunchActor" },
						{ "无 3BA 臀部骨骼回退 (Pelvis)", "ButtCrush / Stomp_Under_Butt / Sneak_KneeCrush / Vore_Crawl" }
					}};

					for (const auto& [title, desc] : kUnlockedItems) {
						ImGui::TextColored(
							unlockFemale ? ImUtil::Colors::OK : ImUtil::Colors::Warning,
							"[%s]",
							unlockFemale ? "生效" : "关闭"
						);
						ImGui::SameLine();
						ImGui::TextUnformatted(title);
						ImGuiEx::Tooltip(desc);
					}
					ImGui::TreePop();
				}

				// --- 4. Male SAM Body Camera Adaptation ---
				ImGui::SeparatorText("4. 男性身形镜头适配（SAM 骨骼与视角补偿）");
				{
					auto& mc = Config::Extensions.MaleCamera;
					if (!std::isfinite(mc.fStandOffsetX)) mc.fStandOffsetX = 0.0f;
					if (!std::isfinite(mc.fStandOffsetY)) mc.fStandOffsetY = -14.0f;
					if (!std::isfinite(mc.fStandOffsetZ)) mc.fStandOffsetZ = 8.0f;
					if (!std::isfinite(mc.fCrawlOffsetY)) mc.fCrawlOffsetY = -12.0f;
					if (!std::isfinite(mc.fCrawlOffsetZ)) mc.fCrawlOffsetZ = 6.0f;
					mc.fBoneTrackZoomMult = std::isfinite(mc.fBoneTrackZoomMult) ? std::max(mc.fBoneTrackZoomMult, 0.10f) : 1.20f;
					mc.fKillMoveDistMult  = std::isfinite(mc.fKillMoveDistMult)  ? std::max(mc.fKillMoveDistMult,  0.10f) : 1.18f;

					PSString TCamMaster = "实时启用/关闭男性 SAM 身形镜头适配（仅对男性人形角色生效，不影响女性角色）。\n"
					                      "针对 BBQsam / SAM 宽肩厚背与男性骨架几何特征提供：\n"
					                      "- 骨骼追踪与非 3BA 骨架回退（胸→Spine2+锁骨核心、生殖器→GenBase、缺 Butt/Belly/PreRearCalf 自动回退）\n"
					                      "- 常规站立/爬行视角后拉与抬高补偿，避开宽肩厚背遮挡\n"
					                      "- 动作特写、脚部镜头与处决镜头距离拉远，减少近景穿模\n"
					                      "关闭后立刻恢复 100% 原版 GTS 镜头逻辑，无需重启游戏。";
					PSString TCamBones = "为男性角色适配胸肌核心（替代女性悬浮胸骨）与外生殖器骨骼（NPC GenitalsBase/01），\n"
					                     "并在精简男性骨架缺少 3BA 骨骼时自动回退到 Pelvis / Spine1 / Calf，避免镜头失效或错位。";
					PSString TCamOffsets = "在常规/备用第三人称下叠加 SAM 身形站立/爬行偏移（不覆盖你的手动偏移），\n"
					                       "并在骨骼追踪与脚部视角下自动乘以拉远倍率，避开 SAM 宽肩厚背遮挡与穿模。";
					PSString TCamKM = "为男性处决镜头启用骨骼回退（防止臀压/爬行胸压处决因缺骨骼取消），\n"
					                  "并按距离倍率拉远普通处决与胸前处决轨道/前向距离，适配 SAM 壮硕身形。";

					ImGuiEx::CheckBox("启用男性 SAM 身形镜头适配##MaleCamEnable", &mc.bEnable, TCamMaster);
					ImGui::TextColored(
						mc.bEnable ? ImUtil::Colors::OK : ImUtil::Colors::Warning,
						"状态：%s",
						mc.bEnable
							? "已启用（仅男性角色生效；关闭此开关可随时恢复原版镜头）"
							: "已关闭（当前使用 100% 原版 GTS 镜头）"
					);

					if (ImGui::TreeNode("展开 SAM 镜头分项开关与参数微调##MaleCamDetailTree")) {
						ImGui::BeginDisabled(!mc.bEnable);

						ImGuiEx::CheckBox("骨骼适配与非 3BA 安全回退##MaleCamBones", &mc.bAdaptBones, TCamBones);
						ImGuiEx::CheckBox("SAM 视角偏移与特写拉远##MaleCamOffsets", &mc.bAdaptOffsets, TCamOffsets);
						ImGuiEx::CheckBox("SAM 处决镜头骨骼与距离适配##MaleCamKM", &mc.bAdaptKillMoves, TCamKM);

						ImGui::SeparatorText("常规视角额外偏移（叠加在原版偏移上，随体型等比缩放）");
						ImGui::BeginDisabled(!mc.bAdaptOffsets);
						DrawUnboundedSliderF("站立左右偏移 (X)##MaleCamStandX", &mc.fStandOffsetX, -40.0f, 40.0f, "正数向右，负数向左（默认 0.0，如需越肩避宽肩可设为 +6 ~ +12）。", "%.1f", false, false, 0.0f, 0.5f);
						DrawUnboundedSliderF("站立前后偏移 (Y)##MaleCamStandY", &mc.fStandOffsetY, -60.0f, 40.0f, "负数向后拉远，正数向前靠近（SAM 默认 -14.0，避开宽背压迫感）。", "%.1f", false, false, 0.0f, 0.5f);
						DrawUnboundedSliderF("站立上下偏移 (Z)##MaleCamStandZ", &mc.fStandOffsetZ, -30.0f, 40.0f, "正数抬高视角，负数降低（SAM 默认 +8.0，越过高壮斜方肌/肩部）。", "%.1f", false, false, 0.0f, 0.5f);
						DrawUnboundedSliderF("爬行/潜行前后偏移 (Y)##MaleCamCrawlY", &mc.fCrawlOffsetY, -60.0f, 40.0f, "爬行与趴下时的前后偏移（SAM 默认 -12.0）。", "%.1f", false, false, 0.0f, 0.5f);
						DrawUnboundedSliderF("爬行/潜行上下偏移 (Z)##MaleCamCrawlZ", &mc.fCrawlOffsetZ, -30.0f, 40.0f, "爬行与趴下时的上下偏移（SAM 默认 +6.0）。", "%.1f", false, false, 0.0f, 0.5f);
						DrawUnboundedSliderF("骨骼/脚部追踪拉远倍率##MaleCamZoomMult", &mc.fBoneTrackZoomMult, 0.80f, 2.00f, "动作骨骼追踪、居中骨骼与脚部镜头的距离倍率（SAM 默认 1.20x，防止贴进肌肉躯干）。", "%.2fx", false, true, 0.10f, 0.02f);
						ImGui::EndDisabled();

						ImGui::SeparatorText("处决镜头距离补偿");
						ImGui::BeginDisabled(!mc.bAdaptKillMoves);
						DrawUnboundedSliderF("处决镜头距离倍率##MaleCamKMMult", &mc.fKillMoveDistMult, 0.80f, 2.00f, "臀压/爬行胸压/踩踏/踢击与胸前处决的距离和轨道半径倍率（SAM 默认 1.18x）。", "%.2fx", false, true, 0.10f, 0.02f);
						ImGui::EndDisabled();

						if (ImGuiEx::Button("恢复 SAM 推荐默认参数##MaleCamReset", "将偏移与距离倍率重置为基于 SAM 身形实测的推荐默认值。")) {
							Ext::MaleCamera::ResetPresetsToSamDefaults();
						}

						ImGui::EndDisabled();
						ImGui::TreePop();
					}
				}

				// --- 5. Male SAM Chest Attachment and Heavy Foot Animation Speed ---
				ImGui::SeparatorText("5. 男性 SAM 动画挂载与重型播速适配");
				{
					auto& ma = Config::Extensions.MaleAnim;
					if (!std::isfinite(ma.fChestForwardOffset)) ma.fChestForwardOffset = 15.5f;
					if (!std::isfinite(ma.fChestUpOffset)) ma.fChestUpOffset = 0.0f;
					ma.fHeavyFootSpeedMult = std::isfinite(ma.fHeavyFootSpeedMult) ? std::clamp(ma.fHeavyFootSpeedMult, 0.40f, 1.50f) : 0.78f;

					ImGuiEx::CheckBox("启用男性 SAM 动画适配##MaleAnimEnable", &ma.bEnable,
						"仅对男性人形角色启用胸肌挂载补偿与可选重型足部播速倍率；女性角色沿用原版逻辑。关闭后立即恢复原版行为。");
					ImGui::TextColored(
						ma.bEnable ? ImUtil::Colors::OK : ImUtil::Colors::Warning,
						"状态：%s",
						ma.bEnable ? "已启用（仅男性人形角色）" : "已关闭（使用原版挂载与播速）"
					);
					ImGui::TextDisabled("胸肌挂载：%s | 重型播速：%s",
						ma.bEnable && ma.bAdaptChestAttach ? "开启" : "关闭",
						ma.bEnable && ma.bEnableHeavyFootSpeed ? "开启" : "关闭");

					if (ImGui::TreeNode("展开 SAM 动画分项开关与参数微调##MaleAnimDetailTree")) {
						ImGui::BeginDisabled(!ma.bEnable);
						ImGuiEx::CheckBox("男性胸肌挂载补偿##MaleAnimChest", &ma.bAdaptChestAttach,
							"使用脊柱与锁骨构造胸前挂载点，避免缺少女性胸骨时方向退化；关键骨骼缺失时安全回退原版。");
						ImGui::BeginDisabled(!ma.bAdaptChestAttach);
						ImGuiEx::SliderF("胸肌前表面偏移##MaleAnimChestForward", &ma.fChestForwardOffset, -10.0f, 35.0f,
							"沿胸前方向移动，单位为未缩放角色空间（SAM 默认 15.5）；随巨人体型缩放，并叠加原有胸部挂载偏移。", "%.1f");
						ImGuiEx::SliderF("胸肌上下偏移##MaleAnimChestUp", &ma.fChestUpOffset, -20.0f, 20.0f,
							"沿锁骨上方移动，单位为未缩放角色空间（默认 0.0）；动作启用高度覆盖时仍以 AnimObjectB 高度为准。", "%.1f");
						ImGui::EndDisabled();

						ImGui::SeparatorText("重型足部动作播速（默认关闭）");
						ImGuiEx::CheckBox("启用男性重型足部播速倍率##MaleAnimHeavySpeed", &ma.bEnableHeavyFootSpeed,
							"仅在下方勾选的足部动作状态中叠乘倍率；动态动画速度开启或关闭时均有效，其他动作保持原速。");
						ImGui::BeginDisabled(!ma.bEnableHeavyFootSpeed);
						ImGuiEx::SliderF("重型足部播速倍率##MaleAnimHeavyMult", &ma.fHeavyFootSpeedMult, 0.40f, 1.50f,
							"低于 1.00x 放慢动作，高于 1.00x 加快动作；推荐默认 0.78x，安全范围 0.40x ~ 1.50x。", "%.2fx");
						ImGuiEx::CheckBox("踩踏##MaleAnimHeavyStomp", &ma.bHeavySpeedStomp, "对踩踏动作应用倍率（默认开启）。");
						ImGuiEx::CheckBox("践踏##MaleAnimHeavyTrample", &ma.bHeavySpeedTrample, "对站立践踏与脚下践踏应用倍率（默认开启）。");
						ImGuiEx::CheckBox("踢击##MaleAnimHeavyKick", &ma.bHeavySpeedKick, "对踢击动作应用倍率（默认开启）。");
						ImGuiEx::CheckBox("碾压##MaleAnimHeavyGrind", &ma.bHeavySpeedGrind, "对足部碾压与脚下碾压应用倍率（默认关闭）。");
						ImGui::EndDisabled();
						ImGui::EndDisabled();

						if (ImGuiEx::Button("恢复 SAM 推荐默认参数##MaleAnimReset",
							"重置本节全部参数与开关：启用男性胸肌适配、前移 15.5、上移 0.0；重型播速关闭，预设倍率 0.78x，踩踏/践踏/踢击勾选，碾压不勾选。")) {
							Ext::MaleAnim::ResetPresetsToSamDefaults();
						}
						ImGui::TreePop();
					}
				}

				ImGui::Spacing();
			}
		}

		ImUtil_Unique
		{
			PSString TEnable = "开启后，使用 Data/SKSE/Plugins/GTSPlugin/Localization/<语言>.toml 实时翻译设置菜单与界面文本。\n"
			                   "关闭后立刻恢复上游英文原文，无需重启游戏。";
			PSString TLang = "选择外置翻译表文件（位于 Data/SKSE/Plugins/GTSPlugin/Localization/ 目录）。";
			PSString TReload = "重新从磁盘读取当前翻译表，修改 .toml 后可直接点此热重载查看效果。";

			if (ImGui::CollapsingHeader("外置翻译 / Localization", ImUtil::HeaderFlagsDefaultOpen)) {
				auto& loc = Config::Extensions.Localization;
				if (ImGuiEx::CheckBox("启用外置翻译表", &loc.bEnable, TEnable)) {
					L10n::SyncWithConfig();
				}

				if (ImGui::BeginCombo("语言表", loc.sLanguage.c_str())) {
					auto languages = L10n::GetAvailableLanguages();
					if (std::find(languages.begin(), languages.end(), loc.sLanguage) == languages.end() && !loc.sLanguage.empty()) {
						languages.push_back(loc.sLanguage);
					}
					for (const auto& lang : languages) {
						const bool selected = (lang == loc.sLanguage);
						if (ImGui::Selectable(lang.c_str(), selected)) {
							loc.sLanguage = lang;
							L10n::SyncWithConfig();
						}
						if (selected) {
							ImGui::SetItemDefaultFocus();
						}
					}
					ImGui::EndCombo();
				}
				ImGuiEx::Tooltip(TLang);

				ImGui::SameLine();
				if (ImGuiEx::Button("热重载翻译表", TReload)) {
					L10n::Reload();
				}

				ImGui::TextDisabled("已加载词条: %zu | 状态: %s", L10n::GetEntryCount(), L10n::GetLastStatus().c_str());
				const std::string loadedPath = L10n::GetLoadedPath();
				if (!loadedPath.empty()) {
					ImGui::TextDisabled("路径: %s", loadedPath.c_str());
				}
				ImGui::Spacing();
			}
		}

		ImUtil_Unique
		{
			PSString T0 = "开启后，当前存档会优先读取并写入 Data/SKSE/Plugins/GTSPlugin/SharedSettings.toml，\n"
			              "用于共享除角色/世界进度外的模组配置。\n"
			              "关闭后不会恢复旧的存档配置，只是从下一次保存开始改回按存档保存。";

			if (ImGui::CollapsingHeader("配置共享", ImUtil::HeaderFlagsDefaultOpen)) {
				ImGuiEx::CheckBox("全局共享配置", &Config::Extensions.bShareSettingsGlobally, T0);
				ImGui::Spacing();
			}
		}

		ImUtil_Unique
		{
			PSString TCD = "关闭后，体型动作相关冷却（拥抱/胸部/臀部/缩体爆发/灾厄等）会被跳过。\n"
			               "内部防刷计时器仍会保留，避免同一帧重复结算。";
			if (ImGui::CollapsingHeader("冷却", ImUtil::HeaderFlagsDefaultOpen)) {
				ImGuiEx::CheckBox("启用尺寸技能冷却", &Config::Advanced.bCooldowns, TCD);
				ImGui::SameLine();
				if (ImGuiEx::Button("清空技能冷却")) {
					CooldownManager::GetSingleton().Reset();
				}
				ImGui::Spacing();
			}
		}

		ImUtil_Unique
		{
			PSString T0 = "开启后，玩家会被视为微型灾厄正在生效。\n"
			              "这会影响核心检查逻辑（例如禁用随机成长、持续缩小、狂怒灾厄前置、缩小凝视等）。\n"
			              "不会播放龙吼启动音效、爆发特效，也不会自动压制玩家体型。";
			PSString T1 = "开启后，玩家冲刺时启用微型灾厄的蓄力速度、冲撞检测和直接碾碎逻辑。";
			PSString T2 = "开启后，尺寸动作、脚步、踩踏、投掷、抓握、吞噬距离等动作判定按微型灾厄强化规则结算。";
			PSString T4 = "开启后，微型灾厄相关缩小逻辑生效，包括尺寸伤害后的额外缩小和吸收术额外缩小强度。";
			PSString T5 = "开启后，玩家生命抗性、攻击和负重按微型灾厄属性加成规则结算。";
			PSString T6 = "模拟永恒灾厄：微型灾厄击杀/碾碎会延长持续时间，并减少龙吼冷却。";
			PSString T7 = "模拟迫近灾难：冲刺速度蓄力上限更高，微型灾厄碾碎后的速度衰减更轻。";
			PSString T8 = "模拟生命窃取：微型灾厄缩小时获得治疗，并提升额外缩小强度；真实龙吼开始时也会获得更长持续时间。";
			PSString T9 = "模拟狂怒灾厄：微型灾厄激活时，可对低生命值目标触发处决动画。";
			PSString T10 = "模拟缩小凝视：微型灾厄激活时，玩家准星凝视敌人会持续缩小目标。";
			PSString T11 = "模拟缩小凝视：微型灾厄激活时，追随者可对准星附近敌对目标触发凝视缩小。";
			PSString TPower = "模拟微型灾厄龙吼的段数/强度等级（1.0 ~ 3.0）。\n"
			                  "- 1.0（一段）：标准微型灾厄强度，不触发 3 段踩爆门槛大幅折减；\n"
			                  "- > 1.5（如 2.0 二段）：增强踩踏速度、冲刺压制、过量击杀与震动特效；\n"
			                  "- > 2.0（如 3.0 三段）：全额强化，同时会将踩爆体型差门槛除以 1 + (强度 - 1) * 2.325（3.0 段约除以 5.65）。\n"
			                  "注：施放真实微型灾厄龙吼期间以真实龙吼段数为准。";

			if (ImGui::CollapsingHeader("微型灾厄模拟", ImUtil::HeaderFlagsDefaultOpen)) {
				auto& tc = Config::Extensions.PlayerTinyCalamity;
				tc.fPowerLevel = std::clamp(tc.fPowerLevel, 1.0f, 3.0f);
				ImGui::SeparatorText("玩家模拟");
				ImGuiEx::CheckBox("模拟微型灾厄激活", &tc.bActive, T0);
				ImGuiEx::SliderF("模拟龙吼强度##PlayerCalamityPower", &tc.fPowerLevel, 1.0f, 3.0f, TPower, "%.1f 段", !tc.bActive);
				ImGui::BeginDisabled(!tc.bActive);
				if (ImGuiEx::Button("1段 (1.0)##PlayerCalamityP1")) { tc.fPowerLevel = 1.0f; }
				ImGui::SameLine();
				if (ImGuiEx::Button("2段 (2.0)##PlayerCalamityP2")) { tc.fPowerLevel = 2.0f; }
				ImGui::SameLine();
				if (ImGuiEx::Button("3段 (3.0)##PlayerCalamityP3")) { tc.fPowerLevel = 3.0f; }
				ImGui::EndDisabled();
				ImGuiEx::CheckBox("冲刺碰撞", &tc.bSprintBoost, T1, !tc.bActive);
				ImGui::SameLine();
				ImGuiEx::CheckBox("动作强化", &tc.bActionBoost, T2, !tc.bActive);
				ImGuiEx::CheckBox("缩小强化", &tc.bShrinkBoost, T4, !tc.bActive);
				ImGui::SameLine();
				ImGuiEx::CheckBox("属性加成", &tc.bAttributeBoost, T5, !tc.bActive);
				ImGuiEx::CheckBox("永恒灾厄", &tc.bRefresh, T6, !tc.bActive);
				ImGui::SameLine();
				ImGuiEx::CheckBox("迫近灾难", &tc.bAug, T7, !tc.bActive);
				ImGuiEx::CheckBox("生命窃取", &tc.bSizeSteal, T8, !tc.bActive);
				ImGui::SameLine();
				ImGuiEx::CheckBox("狂怒灾厄", &tc.bRage, T9, !tc.bActive);
				ImGuiEx::CheckBox("缩小凝视", &tc.bShrinkingGaze, T10, !tc.bActive);

				ImGui::SeparatorText("分享给追随者");
				ImGuiEx::HelpText(
					"使用方式",
					"先选择当前已加载的追随者，再勾选要给该追随者模拟的功能。\n"
					"每名追随者独立保存于 co-save，不会改动玩家自己的模拟配置。"
				);

				const auto& followers = GTSMenu::WindowManager->GetCachedTeamMateList();
				Actor* selectedFollower = nullptr;
				for (auto follower : followers) {
					if (follower && follower->formID == m_tinyCalamityFollower) {
						selectedFollower = follower;
						break;
					}
				}
				if (!selectedFollower && !followers.empty()) {
					selectedFollower = followers.front();
					m_tinyCalamityFollower = selectedFollower ? selectedFollower->formID : 0;
				}

				if (selectedFollower) {
					const std::string selectedLabel = fmt::format(
						"{} [{:08X}]",
						selectedFollower->GetDisplayFullName(),
						selectedFollower->formID
					);
					if (ImGui::BeginCombo("选择追随者", selectedLabel.c_str())) {
						for (auto follower : followers) {
							if (!follower) {
								continue;
							}
							const bool selected = follower->formID == m_tinyCalamityFollower;
							const std::string label = fmt::format("{} [{:08X}]", follower->GetDisplayFullName(), follower->formID);
							if (ImGui::Selectable(label.c_str(), selected)) {
								m_tinyCalamityFollower = follower->formID;
								selectedFollower = follower;
							}
							if (selected) {
								ImGui::SetItemDefaultFocus();
							}
						}
						ImGui::EndCombo();
					}

					if (auto followerData = Persistent::GetActorData(selectedFollower)) {
						followerData->fTinyCalamitySimulationPowerLevel = std::clamp(followerData->fTinyCalamitySimulationPowerLevel, 1.0f, 3.0f);
						ImGui::PushID(selectedFollower);
						ImGuiEx::CheckBox("模拟微型灾厄激活", &followerData->bTinyCalamitySimulationActive, T0);
						ImGuiEx::SliderF(
							"模拟龙吼强度##FollowerCalamityPower",
							&followerData->fTinyCalamitySimulationPowerLevel,
							1.0f,
							3.0f,
							TPower,
							"%.1f 段",
							!followerData->bTinyCalamitySimulationActive
						);
						ImGui::BeginDisabled(!followerData->bTinyCalamitySimulationActive);
						if (ImGuiEx::Button("1段 (1.0)##FollowerCalamityP1")) { followerData->fTinyCalamitySimulationPowerLevel = 1.0f; }
						ImGui::SameLine();
						if (ImGuiEx::Button("2段 (2.0)##FollowerCalamityP2")) { followerData->fTinyCalamitySimulationPowerLevel = 2.0f; }
						ImGui::SameLine();
						if (ImGuiEx::Button("3段 (3.0)##FollowerCalamityP3")) { followerData->fTinyCalamitySimulationPowerLevel = 3.0f; }
						ImGui::EndDisabled();
						ImGuiEx::CheckBox("冲刺碰撞", &followerData->bTinyCalamitySimulationSprintBoost, T1, !followerData->bTinyCalamitySimulationActive);
						ImGui::SameLine();
						ImGuiEx::CheckBox("动作强化", &followerData->bTinyCalamitySimulationActionBoost, T2, !followerData->bTinyCalamitySimulationActive);
						ImGuiEx::CheckBox("缩小强化", &followerData->bTinyCalamitySimulationShrinkBoost, T4, !followerData->bTinyCalamitySimulationActive);
						ImGui::SameLine();
						ImGuiEx::CheckBox("属性加成", &followerData->bTinyCalamitySimulationAttributeBoost, T5, !followerData->bTinyCalamitySimulationActive);
						ImGuiEx::CheckBox("永恒灾厄", &followerData->bTinyCalamitySimulationRefresh, T6, !followerData->bTinyCalamitySimulationActive);
						ImGui::SameLine();
						ImGuiEx::CheckBox("迫近灾难", &followerData->bTinyCalamitySimulationAug, T7, !followerData->bTinyCalamitySimulationActive);
						ImGuiEx::CheckBox("生命窃取", &followerData->bTinyCalamitySimulationSizeSteal, T8, !followerData->bTinyCalamitySimulationActive);
						ImGui::SameLine();
						ImGuiEx::CheckBox("狂怒灾厄", &followerData->bTinyCalamitySimulationRage, T9, !followerData->bTinyCalamitySimulationActive);
						ImGuiEx::CheckBox("缩小凝视", &followerData->bTinyCalamitySimulationShrinkingGaze, T11, !followerData->bTinyCalamitySimulationActive);

						if (ImGuiEx::Button("清空该追随者模拟")) {
							followerData->bTinyCalamitySimulationActive = false;
							followerData->bTinyCalamitySimulationSprintBoost = false;
							followerData->bTinyCalamitySimulationActionBoost = false;
							followerData->bTinyCalamitySimulationShrinkBoost = false;
							followerData->bTinyCalamitySimulationAttributeBoost = false;
							followerData->bTinyCalamitySimulationRefresh = false;
							followerData->bTinyCalamitySimulationAug = false;
							followerData->bTinyCalamitySimulationSizeSteal = false;
							followerData->bTinyCalamitySimulationRage = false;
							followerData->bTinyCalamitySimulationShrinkingGaze = false;
							followerData->fTinyCalamitySimulationPowerLevel = 1.0f;
						}
						ImGui::PopID();
					}
				}
				else {
					m_tinyCalamityFollower = 0;
					ImGui::TextDisabled("当前没有已加载的追随者，靠近追随者后再打开此页面。");
				}

				ImGui::Spacing();
			}
		}

		ImUtil_Unique
		{
			PSString T0 = "决定尺寸变小时，是继续平滑过渡，还是立刻同步到更小的目标体型。\n"
			              "适用于法术、药水、伤害、游戏模式，以及超过体型上限后的系统回拉。";
			auto& sb = Config::Extensions.ShrinkBehavior;
			LShrinkApplicationMode_t shrinkMode = LShrinkApplicationMode_t::kGradual;
			if (!TryParseShrinkMode(sb.sShrinkMode, shrinkMode)) {
				sb.sShrinkMode = "kGradual";
			}

			if (ImGui::CollapsingHeader("缩小行为", ImUtil::HeaderFlagsDefaultOpen)) {
				if (ImGui::BeginCombo("缩小方式", GetShrinkModeLabel(shrinkMode))) {
					for (int rawMode = 0; rawMode < static_cast<int>(LShrinkApplicationMode_t::kTotal); ++rawMode) {
						const auto candidate = static_cast<LShrinkApplicationMode_t>(rawMode);
						const bool selected = candidate == shrinkMode;
						if (ImGui::Selectable(GetShrinkModeLabel(candidate), selected)) {
							sb.sShrinkMode = EnumName(candidate);
							shrinkMode = candidate;
						}
						if (selected) {
							ImGui::SetItemDefaultFocus();
						}
					}
					ImGui::EndCombo();
				}
				ImGuiEx::Tooltip(T0);
				ImGuiEx::Tooltip(GetShrinkModeTooltip(shrinkMode));

				ImGui::Spacing();
			}
		}

		ImUtil_Unique
		{
			PSString T0 = "启用后，所有非玩家角色在缩小到自然体型以下时，会持续失去当前耐力；\n"
			              "如果该目标本身有最大魔力值，也会一并持续失去当前魔力。\n"
			              "判断基准使用目标自己的自然体型，而不是固定 1.0x。\n"
			              "只要低于自然体型，就会持续被抽取；低于自然体型的 50% 时，会直接被抽到 0。\n"
			              "被抽走的数值会优先回复玩家的对应资源；如果玩家该资源已满，则按 100 点资源 = 1.0 点 GTS 经验折算。\n"
			              "没有魔力值的目标只会处理耐力。";
			PSString T1 = "启用后，所有非玩家角色在缩小到自然体型以下时，会被禁止普通攻击和远程/施法类行为。\n"
			              "恢复到自然体型及以上，或关闭此选项后，会自动解除限制。";
			PSString TImmune = "启用后，玩家将免疫所有已缩小到自然体型以下的非玩家角色发起的攻击。\n"
			                   "涵盖近战（兼容 Precision）、徒手/野兽扑咬、箭矢/弩箭、法术/龙吼/吐息、爆炸、附魔、毒素与地面持续法术。\n"
			                   "命中会在生效前被拦截，不触发受伤音效、受击血效、硬直、击退或扣血；友好缩小角色的纯治疗/增益法术不受影响。";
			PSString T2 = "开启后，只要 GT 动作 AI 处于启用状态，\n"
			              "战斗中的人形随从会被禁止普通攻击和施法，只保留 GT 动作 AI。\n"
			              "程序还会阻止其 AI 获取或装备武器，并主动要求收起当前武器。\n"
			              "此开关独立于体型上限总开关（NUMPAD9），不会随体型上限规则关闭而失效。\n"
			              "此选项开启期间，AI 页的两个“体型较大时禁用普通攻击”选项不再生效。";

			if (ImGui::CollapsingHeader("缩小后处理", ImUtil::HeaderFlagsDefaultOpen)) {
				auto& sb = Config::Extensions.ShrinkBehavior;
				ImGuiEx::CheckBox("启用非玩家缩小时抽取耐力/魔力", &sb.bStealResources, T0);
				ImGuiEx::CheckBox("缩小后禁止远程/攻击", &sb.bDisableAttacks, T1);
				ImGuiEx::CheckBox("玩家免疫缩小角色的一切攻击", &sb.bPlayerImmuneToShrunkAttacks, TImmune);
				ImGuiEx::CheckBox("随从仅使用 GT 动作", &Config::Extensions.SizeLimit.bFollowersGTOnly, T2);
				ImGui::Spacing();
			}
		}

		ImUtil_Unique
		{
			PSString T0 = "站立按下已启用的玩家踩踏动作时，优先搜索附近足够小的目标。\n"
			              "找到目标后直接接管此次踩踏并跳过原版 AutoAim（保留站立处决镜头），将目标精准预吸附到落脚点；\n"
			              "未找到目标或处于潜行/爬行状态时，自动回退原版 AutoAim。";
			PSString T1 = "普通轻踩按键是否使用踩踏辅助。";
			PSString T2 = "重踩按键是否使用踩踏辅助。";
			PSString T3 = "践踏 Trample 按键是否使用踩踏辅助。";
			PSString T4 = "开启后，一次踩踏可预吸附多个目标；关闭时只吸附最近目标。";
			PSString T5 = "允许多目标时，一次踩踏最多预吸附多少目标。";
			PSString T6 = "预吸附后阻止目标移动的基础持续时间（开启动态动画减速时会自动按动作速度拉长）。";
			PSString T7 = "搜索目标的基础半径。实际距离会再乘以 1.6 倍和当前体型。\n"
			              "开启「AI 修复」后，AI 踩踏/踢击附近触发也使用这个半径。";
			PSString T8 = "只有与目标的体型差达到该倍率时，目标才会被视为适合踩踏辅助。\n"
			              "开启「AI 修复」后，AI 附近触发也使用这个体型阈值。\n"
			              "这个值不等于踩爆阈值；普通踩爆通常还需要约 10x 体型差。";
			PSString T9 = "启用后，AI 踩踏/踢击改为按「踩踏辅助」的附近半径与体型阈值触发，\n"
			              "不再依赖 AutoAim 脚部判定和前方锥形。\n"
			              "AI 站立踩踏命中已启用动作的目标时也会跳过原版 AutoAim，直接将目标预吸附到落脚点。\n"
			              "关闭后恢复原始 AI 候选判定。";
			PSString TShowStompRange = "在 3D 游戏画面中以绿色圆圈实时绘制当前实际的踩踏辅助吸附范围（基准半径 × 1.6 × 当前体型）。\n"
			                           "打开设置菜单拖动数值时也可直接在背景看到范围变化。";

			if (ImGui::CollapsingHeader("踩踏辅助", ImUtil::HeaderFlagsDefaultOpen)) {
				auto& sa = Config::Extensions.StompAssist;
				auto& rv = Config::Extensions.RangeVisuals;
				ImGuiEx::CheckBox("AI 修复", &sa.bAIStompKickFix, T9);
				ImGuiEx::CheckBox("启用踩踏辅助", &sa.bEnable, T0);
				const bool assistOrAI = sa.bEnable || sa.bAIStompKickFix;
				ImGuiEx::CheckBox("普通踩踏", &sa.bNormal, T1, !assistOrAI);
				ImGui::SameLine();
				ImGuiEx::CheckBox("重踩", &sa.bStrong, T2, !assistOrAI);
				ImGui::SameLine();
				ImGuiEx::CheckBox("践踏", &sa.bTrample, T3, !assistOrAI);
				ImGuiEx::CheckBox("允许多目标", &sa.bMultiTarget, T4, !sa.bEnable);
				ImGuiEx::SliderU8("最大目标数量", &sa.iMaxTargets, 1, 8, T5, "%d", !sa.bEnable || !sa.bMultiTarget);
				ImGuiEx::SliderF("预吸附持续时间", &sa.fDuration, 0.2f, 2.0f, T6, "%.1f 秒", !assistOrAI);
				DrawUnboundedSliderF("目标搜索半径", &sa.fSearchRadius, 0.0f, 250.0f, T7, "%.1f", !assistOrAI, true, 0.0f, 1.0f);
				ImGuiEx::CheckBox("显示踩踏辅助范围（3D 绿圈）##ShowStompAssistRange", &rv.bShowStompAssistRange, TShowStompRange);
				ImGuiEx::SliderF("目标体型阈值", &sa.fSizeThreshold, 1.5f, 20.0f, T8, "%.1fx", !assistOrAI);
				if (Actor* player = PlayerCharacter::GetSingleton()) {
					const float actualDist = Ext::GetStompAssistSearchDistance(player);
					ImGui::TextDisabled(
						"当前实际吸附距离：%.1f（约 %.1f 米，当前体型 %.2fx；若要召回后立刻吸到脚下，请让此距离 >= 召回「距玩家距离」）",
						actualDist,
						GameUnitToMeter(actualDist),
						get_visual_scale(player)
					);
				}

				ImGui::Spacing();
			}
		}

		ImUtil_Unique
		{
			PSString T0 = "启用后，可对下方选中的脚部动作限制单次尺寸伤害。\n"
			              "限制按目标最大生命值百分比计算，并会考虑技能等级、难度和全局尺寸伤害倍率后的最终伤害。";
			PSString T1 = "限制普通轻踩及其脚下轻踩变体。";
			PSString T2 = "限制重踩及其脚下重踩变体。";
			PSString T3 = "限制践踏 Trample 的阶段伤害。";
			PSString T4 = "单次命中最多造成目标最大生命值的多少百分比。\n"
			              "例如 45% 表示 600 最大生命目标单次最多受到约 270 点最终尺寸伤害。";

			auto& fl = Config::Extensions.FootActionDamageLimit;
			fl.fMaxHealthPercent = std::clamp(fl.fMaxHealthPercent, 1.0f, 100.0f);

			if (ImGui::CollapsingHeader("动作伤害限制", ImUtil::HeaderFlagsDefaultOpen)) {
				ImGuiEx::CheckBox("启用动作伤害限制", &fl.bEnable, T0);
				ImGuiEx::CheckBox("轻踩", &fl.bNormal, T1, !fl.bEnable);
				ImGui::SameLine();
				ImGuiEx::CheckBox("重踩", &fl.bStrong, T2, !fl.bEnable);
				ImGui::SameLine();
				ImGuiEx::CheckBox("踩踏", &fl.bTrample, T3, !fl.bEnable);
				ImGuiEx::SliderF(
					"单次最大伤害",
					&fl.fMaxHealthPercent,
					1.0f,
					100.0f,
					T4,
					"最大生命 %.0f%%",
					!fl.bEnable
				);

				ImGui::Spacing();
			}
		}

		ImUtil_Unique
		{
			PSString TEnable = "启用后，用下方「基础踩爆体型差」替换原版固定的 Action_Crush = 10.0x 踩爆门槛，\n"
			                   "同时作用于踩爆判定、头顶可踩爆图标、处决几率与 AI 鞭尸判断。\n"
			                   "关闭后完全恢复原版默认规则。";
			PSString TBase = "目标生命值归零后，触发直接踩爆所需的基础体型差倍率（原版默认 10.0x）。\n"
			                 "调大更不容易踩碎，调小更容易直接踩爆。";
			PSString TCalamity = "原版机制：当微型灾厄龙吼强度 > 2.0（例如 3 段龙吼）时，\n"
			                     "会把踩爆门槛除以 1 + (强度 - 1) * 2.325（3 段约除以 5.65，10x 会降到 ~1.77x）。\n"
			                     "取消勾选后，即使开了 3 段微型灾厄也不会自动压低你设定的踩爆门槛。";

			auto& ct = Config::Extensions.CrushThreshold;
			ct.fBaseSizeDiff = std::clamp(ct.fBaseSizeDiff, 0.5f, 100.0f);

			if (ImGui::CollapsingHeader("自定义踩爆门槛", ImUtil::HeaderFlagsDefaultOpen)) {
				ImGuiEx::CheckBox("启用自定义踩爆门槛##CrushThreshEnable", &ct.bEnable, TEnable);
				ImGuiEx::SliderF("基础踩爆体型差##CrushThreshBase", &ct.fBaseSizeDiff, 0.5f, 100.0f, TBase, "%.2fx", !ct.bEnable);

				ImGui::BeginDisabled(!ct.bEnable);
				if (ImGuiEx::Button("1.5x##CrushP15")) { ct.fBaseSizeDiff = 1.5f; }
				ImGui::SameLine();
				if (ImGuiEx::Button("3x##CrushP3")) { ct.fBaseSizeDiff = 3.0f; }
				ImGui::SameLine();
				if (ImGuiEx::Button("5x##CrushP5")) { ct.fBaseSizeDiff = 5.0f; }
				ImGui::SameLine();
				if (ImGuiEx::Button("10x(原版)##CrushP10")) { ct.fBaseSizeDiff = 10.0f; }
				ImGui::SameLine();
				if (ImGuiEx::Button("20x##CrushP20")) { ct.fBaseSizeDiff = 20.0f; }
				ImGui::SameLine();
				if (ImGuiEx::Button("50x##CrushP50")) { ct.fBaseSizeDiff = 50.0f; }
				ImGui::EndDisabled();

				ImGuiEx::CheckBox("允许 3 段微型灾厄继续降低门槛##CrushThreshCalamity", &ct.bApplyCalamityReduction, TCalamity, !ct.bEnable);

				if (Actor* player = PlayerCharacter::GetSingleton()) {
					ImGui::TextDisabled(
						"当前生效门槛（玩家灾厄强度 %.1f）：轻/重踩 %.2fx | 行走 %.2fx | 践踏前段 %.2fx",
						GetCalamityPowerLevel(player),
						GetEffectiveCrushThreshold(player, 1.0f),
						GetEffectiveCrushThreshold(player, 1.1f),
						GetEffectiveCrushThreshold(player, 1.4f)
					);
				}

				ImGui::Spacing();
			}
		}
	}

	void CategoryExtensions::DrawRight() {

		ImUtil_Unique {
			Ext::DrawDataEditorSection();
		}

		DrawExtensionKeybinds();

		ImUtil_Unique
		{
			PSString T0 = "设置“移动缩小目标到附近”快捷键按下后，会扫描玩家周围多大的范围。\n"
			              "只处理当前已加载的角色；范围过大时，一次可能会移动很多目标。";
			PSString T1 = "决定移动过来的目标摆在玩家周围一圈，还是摆在玩家正前方几排。";
			PSString T2 = "移动成功后，让目标短暂无法自行走开。\n"
			              "这是基于短时拦移动实现的软停步，不会改动它们的长期 AI 状态。";
			PSString T3 = "如果切到“自定义分类”，只有下方勾选到的分类才会参与移动。\n"
			              "无论哪种模式，都只会移动当前已经缩小到自然体型以下的非玩家目标。";
			PSString T4 = "设置移动后，最近一圈/第一排目标与玩家之间的距离。";
			PSString T5 = "设置移动后，缩小目标之间的间距。\n"
			              "环形模式会影响同圈相邻目标和圈层距离；面前模式会影响左右间距和前后排距离。";
			PSString T6 = "启用后，会按下方间隔自动执行一次“移动缩小目标到附近”。";
			PSString T7 = "设置自动移动的执行间隔。";
			PSString T8 = "启用后，会按下方间隔提醒附近是否存在符合筛选条件的缩小目标。";
			PSString T9 = "设置自动提醒的检查间隔。";
			PSString TShowSearchRange = "在 3D 游戏画面中以金色圆圈实时绘制召回扫描的搜索范围，方便直观判断覆盖半径。";
			PSString TShowPlacementRange = "在 3D 游戏画面中以粉色圆圈/方阵实时预览召回落点位置（反映「距玩家距离」、「目标间距」与当前落点模式）。";

			auto& sr = Config::Extensions.ShrinkRecall;
			auto& rv = Config::Extensions.RangeVisuals;
			LShrinkRecallFilterMode_t filterMode = LShrinkRecallFilterMode_t::kAllShrunken;
			if (!TryParseRecallFilterMode(sr.sFilterMode, filterMode)) {
				sr.sFilterMode = EnumName(filterMode);
			}

			LShrinkRecallPlacement_t placementMode = LShrinkRecallPlacement_t::kRing;
			if (!TryParseRecallPlacement(sr.sPlacement, placementMode)) {
				sr.sPlacement = EnumName(placementMode);
			}

			sr.fSearchRadius = std::isfinite(sr.fSearchRadius) ? std::max(sr.fSearchRadius, 0.0f) : 3000.0f;
			sr.fPlayerDistance = std::isfinite(sr.fPlayerDistance) ? std::max(sr.fPlayerDistance, 0.0f) : 170.0f;
			sr.fActorSpacing = std::isfinite(sr.fActorSpacing) ? std::max(sr.fActorSpacing, 5.0f) : 110.0f;
			sr.fPauseDuration = std::clamp(sr.fPauseDuration, 0.0f, 10.0f);
			sr.fAutoInterval = std::clamp(sr.fAutoInterval, 1.0f, 600.0f);
			sr.fNotifyInterval = std::clamp(sr.fNotifyInterval, 1.0f, 600.0f);

			if (ImGui::CollapsingHeader("移动缩小目标到附近", ImUtil::HeaderFlagsDefaultOpen)) {
				ImGuiEx::HelpText("快捷键说明", "快捷键本身在本页“扩展快捷键”里设置，默认是 NUMPAD0。");

				if (ImGui::BeginCombo("移动筛选", GetRecallFilterModeLabel(filterMode))) {
					for (int rawMode = 0; rawMode < static_cast<int>(LShrinkRecallFilterMode_t::kTotal); ++rawMode) {
						const auto candidate = static_cast<LShrinkRecallFilterMode_t>(rawMode);
						const bool selected = candidate == filterMode;
						if (ImGui::Selectable(GetRecallFilterModeLabel(candidate), selected)) {
							sr.sFilterMode = EnumName(candidate);
							filterMode = candidate;
						}
						if (selected) {
							ImGui::SetItemDefaultFocus();
						}
					}
					ImGui::EndCombo();
				}
				ImGuiEx::Tooltip(GetRecallFilterModeTooltip(filterMode));

				DrawUnboundedSliderF("搜索范围", &sr.fSearchRadius, 0.0f, 10000.0f, T0, "%.0f", false, true, 0.0f, 20.0f);
				ImGuiEx::CheckBox("显示搜索范围（3D 金圈）##ShowRecallSearchRange", &rv.bShowRecallSearchRange, TShowSearchRange);
				DrawUnboundedSliderF("距玩家距离", &sr.fPlayerDistance, 0.0f, 1000.0f, T4, "%.0f", false, true, 0.0f, 5.0f);
				DrawUnboundedSliderF("目标间距", &sr.fActorSpacing, 5.0f, 500.0f, T5, "%.0f", false, true, 5.0f, 2.0f);
				ImGuiEx::CheckBox("显示落点范围预览（3D 粉圈/阵型）##ShowRecallPlacementRange", &rv.bShowRecallPlacementRange, TShowPlacementRange);
				ImGui::TextDisabled(
					"当前距离参考：搜索 %.0f（%.1f 米）| 距玩家 %.0f（%.1f 米）| 间距 %.0f（%.1f 米）",
					sr.fSearchRadius,
					GameUnitToMeter(sr.fSearchRadius),
					sr.fPlayerDistance,
					GameUnitToMeter(sr.fPlayerDistance),
					sr.fActorSpacing,
					GameUnitToMeter(sr.fActorSpacing)
				);

				if (ImGui::BeginCombo("落点模式", GetRecallPlacementLabel(placementMode))) {
					for (int rawMode = 0; rawMode < static_cast<int>(LShrinkRecallPlacement_t::kTotal); ++rawMode) {
						const auto candidate = static_cast<LShrinkRecallPlacement_t>(rawMode);
						const bool selected = candidate == placementMode;
						if (ImGui::Selectable(GetRecallPlacementLabel(candidate), selected)) {
							sr.sPlacement = EnumName(candidate);
							placementMode = candidate;
						}
						if (selected) {
							ImGui::SetItemDefaultFocus();
						}
					}
					ImGui::EndCombo();
				}
				ImGuiEx::Tooltip(T1);
				ImGuiEx::Tooltip(GetRecallPlacementTooltip(placementMode));

				ImGuiEx::SliderF("移动后停步时长", &sr.fPauseDuration, 0.0f, 10.0f, T2, "%.1f 秒");
				ImGuiEx::CheckBox("自动移动缩小目标", &sr.bAuto, T6);
				ImGuiEx::SliderF("自动移动间隔", &sr.fAutoInterval, 1.0f, 600.0f, T7, "每 %.0f 秒", !sr.bAuto);
				ImGuiEx::CheckBox("自动提醒附近缩小目标", &sr.bNotifyNearby, T8);
				ImGuiEx::SliderF("自动提醒间隔", &sr.fNotifyInterval, 1.0f, 600.0f, T9, "每 %.0f 秒", !sr.bNotifyNearby);

				if (filterMode == LShrinkRecallFilterMode_t::kCustomTargets) {
					ImGui::SeparatorText("自定义分类");
					ImGuiEx::HelpText("筛选规则", T3);

					for (int rawTarget = 0; rawTarget < static_cast<int>(LSizeLimitRuleTarget_t::kTotal); ++rawTarget) {
						const auto target = static_cast<LSizeLimitRuleTarget_t>(rawTarget);
						if (target == LSizeLimitRuleTarget_t::kPlayer) {
							continue;
						}

						bool selected = IsRecallTargetSelected(sr.Targets, target);
						if (ImGui::Checkbox(GetRuleTargetLabel(target), &selected)) {
							SetRecallTargetSelected(sr.Targets, target, selected);
						}
						ImGuiEx::Tooltip(GetRuleTargetTooltip(target));
						if (target == LSizeLimitRuleTarget_t::kFollower ||
						    target == LSizeLimitRuleTarget_t::kImportant ||
						    target == LSizeLimitRuleTarget_t::kDragon ||
						    target == LSizeLimitRuleTarget_t::kUndead) {
							ImGui::SameLine();
						}
					}
				}

				if (ImGuiEx::Button("立即执行移动##RecallNowBtn", "排入主循环立即移动附近缩小目标；若当前菜单暂停了游戏，关闭菜单后立即生效。")) {
					Ext::ShrinkRecall::RequestRecall(true, true);
				}
				if (Ext::ShrinkRecall::HasPendingRecall()) {
					ImGui::SameLine();
					ImGui::TextColored(ImUtil::Colors::OK, "已排队，关闭菜单后立即移动");
				}

				ImGui::Spacing();
			}
		}

		ImUtil_Unique
		{
			PSString THelp = "最大体型并不只由这些滑条决定。\n"
			                 "它还会受到以下因素影响：\n"
			                 "- 游戏缩放（SetScale）\n"
			                 "- 角色自然体型\n"
			                 "- 数据编辑器中的「单角色上限覆盖」（最高优先级）";
			PSString TEnable = "关闭后，下面的扩展体型上限规则暂时不生效，之前被规则临时压小的目标会自动恢复（若期间被你手动法术缩得更小则保持手动结果）。\n"
			                   "规则本身会保留，之后可以用这里或快捷键（默认 NUMPAD9）重新开启。";
			PSString TActionFitExtraShrink = "在动作适应计算出的基础上限上，再减去这里设置的绝对体型值。\n"
				"例如原本需要缩小到 0.34x，设置 0.10x 后，最终上限就是 0.24x。\n"
				"最终结果最低会保留为 0.05x，避免出现 0 或负数。";
			PSString TActionFitCalamity = "关闭（默认）：计算动作适应时忽略微型灾厄加成，确保即使开启灾厄也能把目标压小到方便动作/互动的尺寸。\n"
				"开启：抓/吞基准会计入微型灾厄的 +10.2x 有效体型加成，踩爆基准会跟随 3 段灾厄的门槛减免。";
			PSString TCombatTeam = "开启（推荐）：规则的「仅限战斗中」要求目标确实在与玩家或玩家队友交战（通过当前目标与 CombatGroup 判定），\n"
			                       "避免远处强盗与狼/卫兵/巡逻队互殴时被提前缩小。\n"
			                       "关闭：只要目标处于任意战斗状态就会触发「仅限战斗中」。";
			PSString TDistEnable = "开启（推荐）：全局体型上限规则只对距玩家设定距离内的非玩家目标生效；\n"
			                       "目标未靠近时不压小，离开范围后自动恢复原体型（若曾被手动法术缩得更小则保持手动结果）。\n"
			                       "不影响玩家自己的规则和数据编辑器中的「单角色覆盖」。";
			PSString TDistSlider = "非玩家体型上限规则的最大生效半径（单位：天际距离单位，约 70 单位 = 1 米）。";
			PSString TShowSizeLimitRange = "在 3D 游戏画面中以天蓝色圆圈实时绘制体型上限规则的生效范围，方便直观感知多大距离会开始缩小目标。";

			std::string DisableReason = "";
			if (Config::Balance.bBalanceMode) {
				DisableReason += "平衡模式已启用";
			}

			if (ImGuiEx::ConditionalHeader("体型上限规则", DisableReason, !Config::Balance.bBalanceMode)) {
				auto& sl = Config::Extensions.SizeLimit;
				auto& rv = Config::Extensions.RangeVisuals;
				Ext::EnsureSizeLimitRulesInitialized();
				bool rulesChanged = false;
				sl.fActionFitExtraShrink = std::clamp(sl.fActionFitExtraShrink, 0.0f, ActionFitExtraShrinkMax);
				sl.fMaxDistance = std::isfinite(sl.fMaxDistance) ? std::max(sl.fMaxDistance, 0.0f) : 1200.0f;
				LActionFitThresholdMode_t actionFitMode = LActionFitThresholdMode_t::kVoreGrab;
				if (!TryParseActionFitThresholdMode(sl.sActionFitThresholdMode, actionFitMode)) {
					sl.sActionFitThresholdMode = EnumName(actionFitMode);
				}

				if (ImGuiEx::CheckBox("启用体型上限规则", &sl.bEnabled, TEnable)) {
					Ext::InvalidateSizeLimitRulesCache();
				}

				ImGuiEx::CheckBox("「仅限战斗中」仅限与玩家/队友交战##SizeLimitCombatTeam", &sl.bCombatWithPlayerTeamOnly, TCombatTeam);
				ImGuiEx::CheckBox("启用规则生效距离限制##SizeLimitDistEnable", &sl.bEnableDistanceLimit, TDistEnable);
				ImGui::SameLine();
				ImGuiEx::CheckBox("显示范围（3D 蓝圈）##ShowSizeLimitRange", &rv.bShowSizeLimitRange, TShowSizeLimitRange);
				DrawUnboundedSliderF("规则生效距离##SizeLimitMaxDist", &sl.fMaxDistance, 0.0f, 3000.0f, TDistSlider, "%.0f", !sl.bEnableDistanceLimit, true, 0.0f, 10.0f);
				ImGui::TextDisabled(
					"当前规则生效半径：%.0f（约 %.1f 米；仅对非玩家全局规则生效，离开范围自动恢复）",
					sl.fMaxDistance,
					GameUnitToMeter(sl.fMaxDistance)
				);

				if (ImGui::BeginCombo("动作适应基准", GetActionFitThresholdModeLabel(actionFitMode))) {
					for (int rawMode = 0; rawMode < static_cast<int>(LActionFitThresholdMode_t::kTotal); ++rawMode) {
						const auto candidate = static_cast<LActionFitThresholdMode_t>(rawMode);
						const bool selected = candidate == actionFitMode;
						if (ImGui::Selectable(GetActionFitThresholdModeLabel(candidate), selected)) {
							sl.sActionFitThresholdMode = EnumName(candidate);
							actionFitMode = candidate;
						}
						if (selected) {
							ImGui::SetItemDefaultFocus();
						}
					}
					ImGui::EndCombo();
				}
				ImGuiEx::Tooltip(GetActionFitThresholdModeTooltip(actionFitMode));

				ImGuiEx::CheckBox("动作适应计入微型灾厄加成", &sl.bActionFitIncludeCalamity, TActionFitCalamity);

				float actionFitExtraShrink = sl.fActionFitExtraShrink;
				ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
				if (ImGui::InputFloat("动作适应额外缩小", &actionFitExtraShrink, 0.01f, 0.10f, "%.2fx", ImGuiInputTextFlags_AutoSelectAll)) {
					sl.fActionFitExtraShrink = std::clamp(actionFitExtraShrink, 0.0f, ActionFitExtraShrinkMax);
				}
				ImGuiEx::Tooltip(TActionFitExtraShrink);
				ImGui::SameLine();
				ImGui::TextDisabled("标准人形预览：%.2fx（大体型生物会按碰撞盒自动更小）", Ext::GetActionCompatibleSizeLimit());

				ImGuiEx::HelpText("最大体型由什么决定", THelp);
				ImGuiEx::HelpText(
					"规则如何工作",
					"优先级：单角色覆盖（数据编辑器）> 下方规则列表从上到下第一条命中项 > 原系统。\n"
					"关闭规则或仅战斗规则脱战时，被规则临时压小的目标会自动恢复（若曾被手动缩小到更小则不强拉回）。\n"
					"自然体型封顶/锁定与动作适应为严格硬上限；固定上限仅玩家/追随者保留临时药水/附魔/臀压加成。\n"
					"玩家不提供“动作适应”模式。"
				);

				auto& rules = sl.Rules;
				auto addableTargets = CollectAddableTargets(rules);
				static int addTargetIndex = 0;

				if (!addableTargets.empty()) {
					if (addTargetIndex >= static_cast<int>(addableTargets.size())) {
						addTargetIndex = 0;
					}

					if (ImGui::BeginCombo("添加分类", GetRuleTargetLabel(addableTargets[addTargetIndex]))) {
						for (int i = 0; i < static_cast<int>(addableTargets.size()); ++i) {
							const bool selected = i == addTargetIndex;
							if (ImGui::Selectable(GetRuleTargetLabel(addableTargets[i]), selected)) {
								addTargetIndex = i;
							}
							if (selected) {
								ImGui::SetItemDefaultFocus();
							}
						}
						ImGui::EndCombo();
					}
					ImGuiEx::Tooltip("从可添加的分类中新增一条规则（同一分类最多 2 条，可组合「仅战斗」与「默认」）。");

					ImGui::SameLine();
					if (ImGuiEx::Button("添加规则", "把选中的分类加入规则列表；若该分类已存在普通规则，新规则默认勾选「仅限战斗中」。")) {
						const auto selectedTarget = addableTargets[addTargetIndex];
						const bool defaultCombatOnly = HasNonCombatRuleForTarget(rules, selectedTarget);
						rules.push_back(MakeDefaultRule(selectedTarget, defaultCombatOnly));
						rulesChanged = true;
					}
				}
				else {
					ImGui::TextDisabled("所有分类均已达到规则上限（每类最多 2 条）。删除现有规则后可重新加入。");
				}

				ImGui::SeparatorText("规则列表");

				if (rules.empty()) {
					ImGui::TextWrapped("当前没有任何分类规则。此时程序不会额外接管体型上限，所有目标都沿用原系统逻辑。");
				}

				for (size_t i = 0; i < rules.size();) {
					auto& rule = rules[i];
					const auto target = GetRuleTarget(rule);
					const bool supportsActionFit = RuleTargetSupportsActionFit(target);
					auto mode = GetRuleMode(rule);

					if (!supportsActionFit && mode == LSizeLimitRuleMode_t::kActionFit) {
						rule.sMode = EnumName(LSizeLimitRuleMode_t::kSystemAuto);
						mode = LSizeLimitRuleMode_t::kSystemAuto;
						rulesChanged = true;
					}

					bool deleteRule = false;
					bool moveUp = false;
					bool moveDown = false;

					ImGui::PushID(static_cast<int>(i));

					ImGui::SeparatorText(fmt::format("规则 {}: {}{}", i + 1, GetRuleTargetLabel(target), rule.bCombatOnly ? " [仅战斗]" : "").c_str());
					ImGuiEx::Tooltip(GetRuleTargetTooltip(target));

					if (ImGui::Checkbox("启用", &rule.bEnabled)) {
						rulesChanged = true;
					}

					ImGui::SameLine();
					ImGui::BeginDisabled(i == 0);
					if (ImGui::ArrowButton("##MoveUp", ImGuiDir_Up)) {
						moveUp = true;
					}
					ImGui::EndDisabled();

					ImGui::SameLine();
					ImGui::BeginDisabled(i + 1 >= rules.size());
					if (ImGui::ArrowButton("##MoveDown", ImGuiDir_Down)) {
						moveDown = true;
					}
					ImGui::EndDisabled();

					ImGui::SameLine();
					if (ImGuiEx::Button("删除", "删除这条分类规则。")) {
						deleteRule = true;
					}

					ImGui::TextWrapped("%s", GetRuleTargetTooltip(target));

					if (RuleTargetSupportsCombatOnly(target)) {
						if (ImGuiEx::CheckBox("仅限战斗中", &rule.bCombatOnly, GetRuleCombatOnlyTooltip(target))) {
							rulesChanged = true;
						}
					}

					if (ImGui::BeginCombo("模式", GetRuleModeLabel(mode))) {
						for (int rawMode = 0; rawMode < static_cast<int>(LSizeLimitRuleMode_t::kTotal); ++rawMode) {
							const auto candidate = static_cast<LSizeLimitRuleMode_t>(rawMode);
							if (candidate == LSizeLimitRuleMode_t::kActionFit && !supportsActionFit) {
								continue;
							}

							const bool selected = candidate == mode;
							if (ImGui::Selectable(GetRuleModeLabel(candidate), selected)) {
								rule.sMode = EnumName(candidate);
								mode = candidate;
								rulesChanged = true;
							}
							if (selected) {
								ImGui::SetItemDefaultFocus();
							}
						}
						ImGui::EndCombo();
					}
					ImGuiEx::Tooltip(GetRuleModeTooltip(mode));

					if (mode == LSizeLimitRuleMode_t::kFixedLimit) {
						float value = std::clamp(rule.fValue, SizeRuleFixedLimitMin, SizeRuleFixedLimitMax);
						ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
						if (ImGui::InputFloat("上限", &value, 0.05f, 0.50f, "%.2fx", ImGuiInputTextFlags_AutoSelectAll)) {
							rule.fValue = std::clamp(value, SizeRuleFixedLimitMin, SizeRuleFixedLimitMax);
						rulesChanged = true;
						}
						ImGui::SameLine();
						ImGui::TextDisabled("固定值是绝对体型，不是相对自然体型的倍率。");
					}
					else if (mode == LSizeLimitRuleMode_t::kActionFit) {
						ImGui::TextDisabled("标准人形预览：%.2fx（按目标碰撞盒动态计算，且不超过自然体型）", Ext::GetActionCompatibleSizeLimit());
					}
					else if (mode == LSizeLimitRuleMode_t::kNaturalCeiling) {
						ImGui::TextDisabled("严格封顶在自然体型，不会把已经缩小的目标拉回去。");
					}
					else if (mode == LSizeLimitRuleMode_t::kNaturalLock) {
						ImGui::TextDisabled("严格锁定在自然体型，放大和缩小都会被阻止或拉回。");
					}
					else if (mode == LSizeLimitRuleMode_t::kSystemAuto) {
						ImGui::TextDisabled("命中后停止继续匹配，并交回该目标自己的原系统成长逻辑。");
					}
					else if (mode == LSizeLimitRuleMode_t::kUnlimited) {
						ImGui::TextDisabled("命中后取消额外上限。");
					}

					ImGui::PopID();

					if (deleteRule) {
						rules.erase(rules.begin() + static_cast<std::ptrdiff_t>(i));
						rulesChanged = true;
						continue;
					}

					if (moveUp && i > 0) {
						std::swap(rules[i], rules[i - 1]);
						rulesChanged = true;
						--i;
						continue;
					}

					if (moveDown && i + 1 < rules.size()) {
						std::swap(rules[i], rules[i + 1]);
						rulesChanged = true;
						++i;
						continue;
					}

					++i;
				}

				if (rulesChanged) {
					Ext::NormalizeSizeLimitRules();
				}
				ImGui::Spacing();
			}
		}
	}
}
