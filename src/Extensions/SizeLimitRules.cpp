#include "Extensions/SizeLimitRules.hpp"

#include "Config/Config.hpp"
#include "Constants.hpp"
#include <atomic>

namespace GTS::Ext {

    namespace {

        constexpr float SIZE_RULE_DEFAULT_FIXED_LIMIT = 1.0f;
        constexpr float ACTION_FIT_RESULT_MIN = 0.051f;
        constexpr float ACTION_FIT_RESULT_MAX = 1.0f;
        constexpr float ACTION_FIT_STRICTEST_THRESHOLD = Action_Vore + 0.01f;
        constexpr float ACTION_FIT_EXTRA_SHRINK_MAX = ACTION_FIT_RESULT_MAX - ACTION_FIT_RESULT_MIN;
        constexpr float SIZE_OVERRIDE_RESTORE_MAX = 1.0f;
        std::atomic<std::uint64_t> g_rulesRevision{ 0 };

        struct ParsedSizeLimitRule {
            LSizeLimitRuleTarget_t Target = LSizeLimitRuleTarget_t::kHumanoidNPC;
            LSizeLimitRuleMode_t Mode = LSizeLimitRuleMode_t::kFixedLimit;
            float Value = SIZE_RULE_DEFAULT_FIXED_LIMIT;
            bool CombatOnly = false;
        };

        template <class Enum>
        std::string EnumName(Enum a_value) {
            return std::string(magic_enum::enum_name(a_value));
        }

        bool TryParseTarget(const std::string& a_value, LSizeLimitRuleTarget_t& a_out) {
            if (auto parsed = magic_enum::enum_cast<LSizeLimitRuleTarget_t>(a_value); parsed.has_value()) {
                a_out = *parsed;
                return true;
            }
            return false;
        }

        bool TryParseMode(const std::string& a_value, LSizeLimitRuleMode_t& a_out) {
            if (auto parsed = magic_enum::enum_cast<LSizeLimitRuleMode_t>(a_value); parsed.has_value()) {
                a_out = *parsed;
                return true;
            }
            return false;
        }

        bool IsModeAllowedForTarget(LSizeLimitRuleTarget_t a_target, LSizeLimitRuleMode_t a_mode) {
            return !(a_target == LSizeLimitRuleTarget_t::kPlayer && a_mode == LSizeLimitRuleMode_t::kActionFit);
        }

        bool RuleTargetSupportsCombatOnly(LSizeLimitRuleTarget_t a_target) {
            return a_target == LSizeLimitRuleTarget_t::kHostile;
        }

        void NormalizeSizeLimitRule(SizeLimitRule_t& a_rule) {
            LSizeLimitRuleTarget_t target = LSizeLimitRuleTarget_t::kHumanoidNPC;
            if (!TryParseTarget(a_rule.sTarget, target)) {
                target = LSizeLimitRuleTarget_t::kHumanoidNPC;
                a_rule.sTarget = EnumName(target);
            }

            LSizeLimitRuleMode_t mode = LSizeLimitRuleMode_t::kFixedLimit;
            if (!TryParseMode(a_rule.sMode, mode) || !IsModeAllowedForTarget(target, mode)) {
                mode = target == LSizeLimitRuleTarget_t::kPlayer ?
                    LSizeLimitRuleMode_t::kSystemAuto :
                    LSizeLimitRuleMode_t::kFixedLimit;
                a_rule.sMode = EnumName(mode);
            }

            if (!RuleTargetSupportsCombatOnly(target)) {
                a_rule.bCombatOnly = false;
            }

            if (mode == LSizeLimitRuleMode_t::kFixedLimit) {
                if (a_rule.fValue < kSizeOverrideMin) {
                    a_rule.fValue = SIZE_RULE_DEFAULT_FIXED_LIMIT;
                } else if (a_rule.fValue > kSizeOverrideMax) {
                    a_rule.fValue = kSizeOverrideMax;
                }
            }
        }

        void AppendRule(std::vector<SizeLimitRule_t>& a_rules, LSizeLimitRuleTarget_t a_target, LSizeLimitRuleMode_t a_mode, float a_value = SIZE_RULE_DEFAULT_FIXED_LIMIT) {
            SizeLimitRule_t rule;
            rule.bEnabled = true;
            rule.sTarget = EnumName(a_target);
            rule.sMode = EnumName(a_mode);
            rule.fValue = a_value;
            NormalizeSizeLimitRule(rule);
            a_rules.push_back(std::move(rule));
        }

        void AppendMigratedLegacyRule(std::vector<SizeLimitRule_t>& a_rules, LSizeLimitRuleTarget_t a_target, float a_scale) {
            if (a_scale <= kSizeOverrideMin) {
                return;
            }
            if (a_scale >= kSizeOverrideMax - kSizeOverrideMin) {
                AppendRule(a_rules, a_target, LSizeLimitRuleMode_t::kUnlimited, kSizeOverrideMax);
                return;
            }
            AppendRule(a_rules, a_target, LSizeLimitRuleMode_t::kFixedLimit, a_scale);
        }

        void AppendMigratedLegacyOtherRules(std::vector<SizeLimitRule_t>& a_rules, float a_scale) {
            constexpr LSizeLimitRuleTarget_t Targets[] = {
                LSizeLimitRuleTarget_t::kHumanoidNPC,
                LSizeLimitRuleTarget_t::kAnimal,
                LSizeLimitRuleTarget_t::kCreature,
                LSizeLimitRuleTarget_t::kDragon,
                LSizeLimitRuleTarget_t::kGiantMammoth,
                LSizeLimitRuleTarget_t::kMechanical,
            };
            for (auto target : Targets) {
                AppendMigratedLegacyRule(a_rules, target, a_scale);
            }
        }

        bool HasLegacyBalanceOverride() {
            return Config::Balance.fMaxPlayerSizeOverride > kSizeOverrideMin ||
                Config::Balance.fMaxFollowerSize > kSizeOverrideMin ||
                Config::Balance.fMaxOtherSize > kSizeOverrideMin;
        }

        const std::vector<ParsedSizeLimitRule>& GetParsedRules() {
            struct RuleCache {
                std::uint64_t Revision = std::numeric_limits<std::uint64_t>::max();
                std::vector<ParsedSizeLimitRule> Rules;
            };

            thread_local RuleCache cache;
            auto currentRevision = g_rulesRevision.load(std::memory_order_acquire);
            if (cache.Revision == currentRevision) {
                return cache.Rules;
            }

            EnsureSizeLimitRulesInitialized();
            currentRevision = g_rulesRevision.load(std::memory_order_acquire);
            if (cache.Revision == currentRevision) {
                return cache.Rules;
            }

            cache.Revision = currentRevision;
            cache.Rules.clear();
            cache.Rules.reserve(Config::Extensions.SizeLimit.Rules.size());

            for (const auto& rule : Config::Extensions.SizeLimit.Rules) {
                if (!rule.bEnabled) {
                    continue;
                }

                LSizeLimitRuleTarget_t target = LSizeLimitRuleTarget_t::kHumanoidNPC;
                LSizeLimitRuleMode_t mode = LSizeLimitRuleMode_t::kFixedLimit;
                if (!TryParseTarget(rule.sTarget, target) ||
                    !TryParseMode(rule.sMode, mode) ||
                    !IsModeAllowedForTarget(target, mode)) {
                    continue;
                }

                cache.Rules.push_back({
                    .Target = target,
                    .Mode = mode,
                    .Value = rule.fValue,
                    .CombatOnly = rule.bCombatOnly,
                });
            }

            return cache.Rules;
        }

        bool IsImportantTarget(Actor* a_actor) {
            return a_actor && !a_actor->IsPlayerRef() && a_actor->IsEssential();
        }

        bool IsHostileTarget(Actor* a_actor) {
            if (!a_actor || a_actor->IsPlayerRef()) {
                return false;
            }

            Actor* player = PlayerCharacter::GetSingleton();
            if (!player) {
                return false;
            }

            if (GTS::IsHostile(player, a_actor) || GTS::IsHostile(a_actor, player)) {
                return true;
            }

            Actor* actorCombatTarget = a_actor->GetActorRuntimeData().currentCombatTarget.get().get();
            Actor* playerCombatTarget = player->GetActorRuntimeData().currentCombatTarget.get().get();
            return actorCombatTarget == player || playerCombatTarget == a_actor;
        }

        float ComputeActionFitLimit(float a_playerScale) {
            const float playerScale = std::max(a_playerScale, ACTION_FIT_RESULT_MIN);
            if (playerScale >= ACTION_FIT_STRICTEST_THRESHOLD) {
                return ACTION_FIT_RESULT_MAX;
            }

            const float actionLimit = playerScale / ACTION_FIT_STRICTEST_THRESHOLD;
            return std::clamp(actionLimit, ACTION_FIT_RESULT_MIN, ACTION_FIT_RESULT_MAX);
        }

        bool IsAnimalTarget(Actor* a_actor) {
            return a_actor && !a_actor->IsPlayerRef() && Runtime::HasKeyword(a_actor, Runtime::KYWD.AnimalKeyword);
        }

        bool IsCreatureTarget(Actor* a_actor) {
            return a_actor && !a_actor->IsPlayerRef() && Runtime::HasKeyword(a_actor, Runtime::KYWD.CreatureKeyword);
        }

        bool IsHumanoidNPCTarget(Actor* a_actor) {
            return a_actor && !a_actor->IsPlayerRef() && GTS::IsHuman(a_actor);
        }

        bool IsDragonTarget(Actor* a_actor) {
            return a_actor && !a_actor->IsPlayerRef() && GTS::IsDragon(a_actor);
        }

        bool IsGiantMammothTarget(Actor* a_actor) {
            return a_actor && !a_actor->IsPlayerRef() && (GTS::IsGiant(a_actor) || GTS::IsMammoth(a_actor));
        }

        bool IsMechanicalTarget(Actor* a_actor) {
            return a_actor && !a_actor->IsPlayerRef() && GTS::IsMechanical(a_actor);
        }

    }

    bool ActorMatchesSizeLimitRuleTarget(Actor* a_actor, LSizeLimitRuleTarget_t a_target) {
        switch (a_target) {
            case LSizeLimitRuleTarget_t::kPlayer:
                return a_actor && a_actor->IsPlayerRef();
            case LSizeLimitRuleTarget_t::kFollower:
                return a_actor && GTS::IsTeammate(a_actor);
            case LSizeLimitRuleTarget_t::kHostile:
                return IsHostileTarget(a_actor);
            case LSizeLimitRuleTarget_t::kImportant:
                return IsImportantTarget(a_actor);
            case LSizeLimitRuleTarget_t::kHumanoidNPC:
                return IsHumanoidNPCTarget(a_actor);
            case LSizeLimitRuleTarget_t::kAnimal:
                return IsAnimalTarget(a_actor);
            case LSizeLimitRuleTarget_t::kCreature:
                return IsCreatureTarget(a_actor);
            case LSizeLimitRuleTarget_t::kDragon:
                return IsDragonTarget(a_actor);
            case LSizeLimitRuleTarget_t::kGiantMammoth:
                return IsGiantMammothTarget(a_actor);
            case LSizeLimitRuleTarget_t::kMechanical:
                return IsMechanicalTarget(a_actor);
            default:
                return false;
        }
    }

    void EnsureSizeLimitRulesInitialized() {
        auto& limitCfg = Config::Extensions.SizeLimit;
        if (!limitCfg.bInitialized) {
            if (limitCfg.Rules.empty() && HasLegacyBalanceOverride()) {
                AppendMigratedLegacyRule(limitCfg.Rules, LSizeLimitRuleTarget_t::kPlayer, Config::Balance.fMaxPlayerSizeOverride);
                AppendMigratedLegacyRule(limitCfg.Rules, LSizeLimitRuleTarget_t::kFollower, Config::Balance.fMaxFollowerSize);
                AppendMigratedLegacyOtherRules(limitCfg.Rules, Config::Balance.fMaxOtherSize);
            }
            for (auto& rule : limitCfg.Rules) {
                NormalizeSizeLimitRule(rule);
            }
            limitCfg.bInitialized = true;
            InvalidateSizeLimitRulesCache();
        }
    }

    void NormalizeSizeLimitRules() {
        for (auto& rule : Config::Extensions.SizeLimit.Rules) {
            NormalizeSizeLimitRule(rule);
        }
        InvalidateSizeLimitRulesCache();
    }

    void InvalidateSizeLimitRulesCache() {
        g_rulesRevision.fetch_add(1, std::memory_order_release);
    }

    bool SizeLimitRulesActive() {
        return Config::Extensions.SizeLimit.bEnabled && !Config::Balance.bBalanceMode;
    }

    float GetActionCompatibleSizeLimit() {
        Actor* player = PlayerCharacter::GetSingleton();
        if (!player) {
            return ACTION_FIT_RESULT_MAX;
        }

        const float baseLimit = ComputeActionFitLimit(get_visual_scale(player));
        const float extraShrink = std::clamp(Config::Extensions.SizeLimit.fActionFitExtraShrink, 0.0f, ACTION_FIT_EXTRA_SHRINK_MAX);
        return std::clamp(baseLimit - extraShrink, ACTION_FIT_RESULT_MIN, ACTION_FIT_RESULT_MAX);
    }

    ResolvedSizeLimitRule ResolveSizeLimitRuleForActor(Actor* a_actor) {
        ResolvedSizeLimitRule resolved;
        if (!a_actor) {
            return resolved;
        }

        for (const auto& rule : GetParsedRules()) {
            if (!ActorMatchesSizeLimitRuleTarget(a_actor, rule.Target)) {
                continue;
            }
            if (rule.CombatOnly && RuleTargetSupportsCombatOnly(rule.Target) && !a_actor->IsInCombat()) {
                continue;
            }

            switch (rule.Mode) {
                case LSizeLimitRuleMode_t::kNaturalCeiling:
                    resolved.HasOverrideLimit = true;
                    resolved.OverrideLimit = std::max(get_natural_scale(a_actor, true), kSizeOverrideMin);
                    return resolved;
                case LSizeLimitRuleMode_t::kNaturalLock:
                    resolved.HasOverrideLimit = true;
                    resolved.LockToNatural = true;
                    resolved.OverrideLimit = std::max(get_natural_scale(a_actor, true), kSizeOverrideMin);
                    return resolved;
                case LSizeLimitRuleMode_t::kFixedLimit:
                    resolved.HasOverrideLimit = true;
                    resolved.OverrideLimit = std::clamp(rule.Value, kSizeOverrideMin, kSizeOverrideMax);
                    return resolved;
                case LSizeLimitRuleMode_t::kActionFit:
                    resolved.HasOverrideLimit = true;
                    resolved.OverrideLimit = GetActionCompatibleSizeLimit();
                    return resolved;
                case LSizeLimitRuleMode_t::kSystemAuto:
                    return resolved;
                case LSizeLimitRuleMode_t::kUnlimited:
                    resolved.HasOverrideLimit = true;
                    resolved.OverrideLimit = kSizeOverrideMax;
                    return resolved;
                default:
                    return resolved;
            }
        }

        return resolved;
    }

    float GetConfiguredSizeLimitForActor(Actor* a_actor) {
        const auto resolved = ResolveSizeLimitRuleForActor(a_actor);
        return resolved.HasOverrideLimit ? resolved.OverrideLimit : 0.0f;
    }

    void UpdateSizeOverrideRestore(Actor* a_actor, TransientActorData* a_transient, float a_overrideLimit, bool a_overrideActive) {
        if (!a_actor || !a_transient) {
            return;
        }

        if (!a_overrideActive) {
            a_transient->SizeOverrideLastRawLimit = 0.0f;
            a_transient->SizeOverrideRestoreTargetScale = 0.0f;
            a_transient->SizeOverrideRestoreActive = false;
            return;
        }

        const float currentTargetScale = get_target_scale(a_actor);
        const bool limitIncreased = a_transient->SizeOverrideLastRawLimit > kSizeOverrideMin &&
            a_overrideLimit > a_transient->SizeOverrideLastRawLimit + kSizeOverrideRestoreEps;

        // Remember the pre-clamp target, but only restore once when the configured limit grows.
        if (currentTargetScale > a_overrideLimit + kSizeOverrideRestoreEps) {
            const float restoreTarget = std::min(currentTargetScale, SIZE_OVERRIDE_RESTORE_MAX);
            if (restoreTarget > a_overrideLimit + kSizeOverrideRestoreEps) {
                a_transient->SizeOverrideRestoreTargetScale = std::max(a_transient->SizeOverrideRestoreTargetScale, restoreTarget);
                a_transient->SizeOverrideRestoreActive = true;
            }
        }

        if (limitIncreased && a_transient->SizeOverrideRestoreActive) {
            const float restoredTarget = std::min(
                std::min(a_transient->SizeOverrideRestoreTargetScale, a_overrideLimit),
                SIZE_OVERRIDE_RESTORE_MAX
            );

            if (restoredTarget > currentTargetScale + kSizeOverrideRestoreEps) {
                set_target_scale(a_actor, restoredTarget);
            }

            if (restoredTarget + kSizeOverrideRestoreEps >= a_transient->SizeOverrideRestoreTargetScale ||
                a_overrideLimit + kSizeOverrideRestoreEps >= SIZE_OVERRIDE_RESTORE_MAX) {
                a_transient->SizeOverrideRestoreTargetScale = 0.0f;
                a_transient->SizeOverrideRestoreActive = false;
            }
        }

        a_transient->SizeOverrideLastRawLimit = a_overrideLimit;
    }

}
