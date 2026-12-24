#include "Extensions/SizeLimitRules.hpp"

#include "Config/Config.hpp"
#include "Constants.hpp"
#include "Data/Persistent.hpp"
#include "Managers/Damage/Utils/SizeDamageUtils.hpp"
#include "Scale/ScaleUtils.hpp"
#include "Utils/Actor/ActorBools.hpp"
#include <atomic>

namespace GTS::Ext {

    namespace {

        constexpr float SIZE_RULE_DEFAULT_FIXED_LIMIT = 1.0f;
        constexpr float ACTION_FIT_THRESHOLD_EPS = 0.02f;
        constexpr float ACTION_FIT_EXTRA_SHRINK_MAX = 1.0f - kSizeOverrideMin;
        constexpr float MANUAL_SHRINK_DETECT_EPS = 0.002f;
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

        LActionFitThresholdMode_t GetActionFitThresholdMode() {
            if (auto parsed = magic_enum::enum_cast<LActionFitThresholdMode_t>(Config::Extensions.SizeLimit.sActionFitThresholdMode); parsed.has_value()) {
                return *parsed;
            }
            return LActionFitThresholdMode_t::kVoreGrab;
        }

        bool IsModeAllowedForTarget(LSizeLimitRuleTarget_t a_target, LSizeLimitRuleMode_t a_mode) {
            return !(a_target == LSizeLimitRuleTarget_t::kPlayer && a_mode == LSizeLimitRuleMode_t::kActionFit);
        }

        bool AllowFixedLimitTemporaryBonuses(Actor* a_actor) {
            return a_actor && (a_actor->IsPlayerRef() || GTS::IsTeammate(a_actor));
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

            if (mode == LSizeLimitRuleMode_t::kFixedLimit) {
                if (!std::isfinite(a_rule.fValue) || a_rule.fValue < kSizeOverrideMin) {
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
                LSizeLimitRuleTarget_t::kUndead,
                LSizeLimitRuleTarget_t::kOther,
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
            return a_actor && !a_actor->IsPlayerRef() && (a_actor->IsEssential() || a_actor->IsProtected());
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

        bool IsUndeadTarget(Actor* a_actor) {
            return a_actor && !a_actor->IsPlayerRef() &&
                Runtime::HasKeyword(a_actor, Runtime::KYWD.UndeadKeyword) &&
                !GTS::IsHuman(a_actor);
        }

        bool IsOtherTarget(Actor* a_actor) {
            return a_actor && !a_actor->IsPlayerRef();
        }

        float SanitizeFiniteClamp(float a_value, float a_default, float a_min, float a_max) {
            if (!std::isfinite(a_value)) {
                return a_default;
            }
            return std::clamp(a_value, a_min, a_max);
        }

        float SanitizeFiniteMin(float a_value, float a_default, float a_min) {
            if (!std::isfinite(a_value)) {
                return a_default;
            }
            return std::max(a_value, a_min);
        }

        float SanitizeFiniteOnly(float a_value, float a_default) {
            return std::isfinite(a_value) ? a_value : a_default;
        }

        bool IsPlayerOrTeammateActor(Actor* a_candidate, Actor* a_player) {
            return a_candidate && (a_candidate == a_player || GTS::IsTeammate(a_candidate));
        }

        bool IsInCombatWithPlayerTeam(Actor* a_actor) {
            if (!a_actor || !a_actor->IsInCombat()) {
                return false;
            }
            if (a_actor->IsPlayerRef()) {
                return true;
            }
            Actor* player = PlayerCharacter::GetSingleton();
            if (!player) {
                return false;
            }

            if (auto target = a_actor->GetActorRuntimeData().currentCombatTarget.get()) {
                if (IsPlayerOrTeammateActor(target.get(), player)) {
                    return true;
                }
            }
            if (auto playerTarget = player->GetActorRuntimeData().currentCombatTarget.get()) {
                if (playerTarget.get() == a_actor) {
                    return true;
                }
            }

            if (auto* group = a_actor->GetCombatGroup()) {
                RE::BSReadLockGuard lock(group->lock);
                for (const auto& entry : group->targets) {
                    if (auto target = entry.targetHandle.get()) {
                        if (IsPlayerOrTeammateActor(target.get(), player)) {
                            return true;
                        }
                    }
                }
                if (GTS::IsTeammate(a_actor)) {
                    for (const auto& member : group->members) {
                        if (auto m = member.memberHandle.get(); m && m.get() == player) {
                            return true;
                        }
                    }
                }
            }

            if (auto* playerGroup = player->GetCombatGroup()) {
                RE::BSReadLockGuard lock(playerGroup->lock);
                for (const auto& entry : playerGroup->targets) {
                    if (auto target = entry.targetHandle.get(); target && target.get() == a_actor) {
                        return true;
                    }
                }
            }

            return false;
        }

        bool MatchesCombatOnlyCondition(Actor* a_actor) {
            if (!a_actor || !a_actor->IsInCombat()) {
                return false;
            }
            if (a_actor->IsPlayerRef() || !Config::Extensions.SizeLimit.bCombatWithPlayerTeamOnly) {
                return true;
            }
            return IsInCombatWithPlayerTeam(a_actor);
        }

        double GetDistanceSquaredToPlayer(Actor* a_actor) {
            if (!a_actor || a_actor->IsPlayerRef()) {
                return 0.0;
            }
            Actor* player = PlayerCharacter::GetSingleton();
            if (!player) {
                return 0.0;
            }
            const RE::NiPoint3 delta = a_actor->GetPosition() - player->GetPosition();
            const double dx = static_cast<double>(delta.x);
            const double dy = static_cast<double>(delta.y);
            const double dz = static_cast<double>(delta.z);
            return dx * dx + dy * dy + dz * dz;
        }

        bool PassesSizeLimitDistanceGate(Actor* a_actor, bool a_applyHysteresis) {
            if (!a_actor || a_actor->IsPlayerRef() || !Config::Extensions.SizeLimit.bEnableDistanceLimit) {
                return true;
            }
            const double maxDist = static_cast<double>(GetSizeLimitMaxDistance());
            double effectiveMax = maxDist;
            if (a_applyHysteresis && maxDist > 0.0) {
                if (const auto* transient = Transient::GetActorData(a_actor);
                    transient && transient->SizeOverrideLastRawLimit >= kSizeOverrideMin) {
                    effectiveMax += std::min(maxDist * 0.05, 40.0);
                }
            }
            return GetDistanceSquaredToPlayer(a_actor) <= effectiveMax * effectiveMax;
        }

        bool ResolvePerActorPersistentOverride(Actor* a_actor, ResolvedSizeLimitRule& a_out) {
            if (!a_actor || Config::Balance.bBalanceMode) {
                return false;
            }
            const auto* data = Persistent::GetActorData(a_actor);
            if (!data) {
                return false;
            }

            const auto mode = static_cast<LActorSizeLimitOverrideMode_t>(data->iSizeLimitOverrideMode);
            if (mode == LActorSizeLimitOverrideMode_t::kFixedLimit) {
                a_out.HasOverrideLimit = true;
                a_out.LockToNatural = false;
                a_out.AllowTemporaryBonuses = AllowFixedLimitTemporaryBonuses(a_actor);
                a_out.FromActorOverride = true;
                a_out.OverrideLimit = SanitizeFiniteClamp(data->fSizeLimitOverrideValue, SIZE_RULE_DEFAULT_FIXED_LIMIT, kSizeOverrideMin, kSizeOverrideMax);
                return true;
            }
            if (mode == LActorSizeLimitOverrideMode_t::kUnlimited) {
                a_out.HasOverrideLimit = true;
                a_out.LockToNatural = false;
                a_out.AllowTemporaryBonuses = true;
                a_out.FromActorOverride = true;
                a_out.OverrideLimit = kSizeOverrideMax;
                return true;
            }
            return false;
        }

        const char* RuleTargetDisplayName(LSizeLimitRuleTarget_t a_target) {
            switch (a_target) {
                case LSizeLimitRuleTarget_t::kPlayer: return "玩家";
                case LSizeLimitRuleTarget_t::kFollower: return "追随者";
                case LSizeLimitRuleTarget_t::kHostile: return "敌对目标";
                case LSizeLimitRuleTarget_t::kImportant: return "重要角色";
                case LSizeLimitRuleTarget_t::kHumanoidNPC: return "普通人形 NPC";
                case LSizeLimitRuleTarget_t::kAnimal: return "动物";
                case LSizeLimitRuleTarget_t::kCreature: return "怪物 / Creature";
                case LSizeLimitRuleTarget_t::kDragon: return "龙";
                case LSizeLimitRuleTarget_t::kGiantMammoth: return "巨人 / 猛犸";
                case LSizeLimitRuleTarget_t::kMechanical: return "机械 / 矮人造物";
                case LSizeLimitRuleTarget_t::kUndead: return "不死族";
                case LSizeLimitRuleTarget_t::kOther: return "其他（兜底）";
                default: return "未知分类";
            }
        }

        const char* RuleModeDisplayName(LSizeLimitRuleMode_t a_mode) {
            switch (a_mode) {
                case LSizeLimitRuleMode_t::kNaturalCeiling: return "自然体型封顶";
                case LSizeLimitRuleMode_t::kNaturalLock: return "锁定自然体型";
                case LSizeLimitRuleMode_t::kFixedLimit: return "固定上限";
                case LSizeLimitRuleMode_t::kActionFit: return "动作适应";
                case LSizeLimitRuleMode_t::kSystemAuto: return "原系统自动";
                case LSizeLimitRuleMode_t::kUnlimited: return "无限";
                default: return "未知模式";
            }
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
            case LSizeLimitRuleTarget_t::kUndead:
                return IsUndeadTarget(a_actor);
            case LSizeLimitRuleTarget_t::kOther:
                return IsOtherTarget(a_actor);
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
        auto& limitCfg = Config::Extensions.SizeLimit;
        if (!magic_enum::enum_cast<LActionFitThresholdMode_t>(limitCfg.sActionFitThresholdMode).has_value()) {
            limitCfg.sActionFitThresholdMode = EnumName(LActionFitThresholdMode_t::kVoreGrab);
        }
        limitCfg.fActionFitExtraShrink = SanitizeFiniteClamp(limitCfg.fActionFitExtraShrink, 0.0f, 0.0f, ACTION_FIT_EXTRA_SHRINK_MAX);
        for (auto& rule : limitCfg.Rules) {
            NormalizeSizeLimitRule(rule);
        }
        InvalidateSizeLimitRulesCache();
    }

    void SanitizeExtensionSettings() {
        auto& ext = Config::Extensions;

        ext.PlayerTinyCalamity.fPowerLevel = SanitizeFiniteClamp(ext.PlayerTinyCalamity.fPowerLevel, 1.0f, 1.0f, 3.0f);

        ext.StompAssist.fDuration = SanitizeFiniteClamp(ext.StompAssist.fDuration, 1.0f, 0.2f, 2.0f);
        ext.StompAssist.fSearchRadius = SanitizeFiniteMin(ext.StompAssist.fSearchRadius, 36.0f, 0.0f);
        ext.StompAssist.fSizeThreshold = SanitizeFiniteClamp(ext.StompAssist.fSizeThreshold, 3.5f, 1.5f, 20.0f);

        ext.FootActionDamageLimit.fMaxHealthPercent = SanitizeFiniteClamp(ext.FootActionDamageLimit.fMaxHealthPercent, 45.0f, 1.0f, 100.0f);

        ext.ShrinkRecall.fSearchRadius = SanitizeFiniteMin(ext.ShrinkRecall.fSearchRadius, 3000.0f, 0.0f);
        ext.ShrinkRecall.fPlayerDistance = SanitizeFiniteMin(ext.ShrinkRecall.fPlayerDistance, 170.0f, 0.0f);
        ext.ShrinkRecall.fActorSpacing = SanitizeFiniteMin(ext.ShrinkRecall.fActorSpacing, 110.0f, 5.0f);
        ext.ShrinkRecall.fPauseDuration = SanitizeFiniteClamp(ext.ShrinkRecall.fPauseDuration, 1.5f, 0.0f, 10.0f);
        ext.ShrinkRecall.fAutoInterval = SanitizeFiniteClamp(ext.ShrinkRecall.fAutoInterval, 30.0f, 1.0f, 600.0f);
        ext.ShrinkRecall.fNotifyInterval = SanitizeFiniteClamp(ext.ShrinkRecall.fNotifyInterval, 30.0f, 1.0f, 600.0f);

        ext.SizeLimit.fMaxDistance = SanitizeFiniteMin(ext.SizeLimit.fMaxDistance, 1200.0f, 0.0f);

        ext.AudioVolumes.fMasterGain = SanitizeFiniteClamp(ext.AudioVolumes.fMasterGain, 1.50f, 0.0f, 3.0f);
        ext.AudioVolumes.fWalkGain = SanitizeFiniteClamp(ext.AudioVolumes.fWalkGain, 1.00f, 0.0f, 3.0f);
        ext.AudioVolumes.fStompGain = SanitizeFiniteClamp(ext.AudioVolumes.fStompGain, 1.00f, 0.0f, 3.0f);
        ext.AudioVolumes.fJumpLandGain = SanitizeFiniteClamp(ext.AudioVolumes.fJumpLandGain, 1.00f, 0.0f, 3.0f);
        ext.AudioVolumes.fLaughGain = SanitizeFiniteClamp(ext.AudioVolumes.fLaughGain, 1.50f, 0.0f, 3.0f);
        ext.AudioVolumes.fMoanGain = SanitizeFiniteClamp(ext.AudioVolumes.fMoanGain, 1.50f, 0.0f, 3.0f);

        ext.GameAudioMixer.fMusic = SanitizeFiniteClamp(ext.GameAudioMixer.fMusic, 0.50f, 0.0f, 1.0f);
        ext.GameAudioMixer.fAmbient = SanitizeFiniteClamp(ext.GameAudioMixer.fAmbient, 0.60f, 0.0f, 1.0f);
        ext.GameAudioMixer.fVoiceNPC = SanitizeFiniteClamp(ext.GameAudioMixer.fVoiceNPC, 0.80f, 0.0f, 1.0f);
        ext.GameAudioMixer.fGameSFX = SanitizeFiniteClamp(ext.GameAudioMixer.fGameSFX, 0.80f, 0.0f, 1.0f);
        ext.GameAudioMixer.fGameFootsteps = SanitizeFiniteClamp(ext.GameAudioMixer.fGameFootsteps, 0.80f, 0.0f, 1.0f);
        ext.GameAudioMixer.fGTSFootsteps = SanitizeFiniteClamp(ext.GameAudioMixer.fGTSFootsteps, 1.00f, 0.0f, 1.0f);
        ext.GameAudioMixer.fGTSFootstepEffects = SanitizeFiniteClamp(ext.GameAudioMixer.fGTSFootstepEffects, 1.00f, 0.0f, 1.0f);
        ext.GameAudioMixer.fGTSVoice = SanitizeFiniteClamp(ext.GameAudioMixer.fGTSVoice, 1.00f, 0.0f, 1.0f);
        ext.GameAudioMixer.fGTSEffects = SanitizeFiniteClamp(ext.GameAudioMixer.fGTSEffects, 1.00f, 0.0f, 1.0f);

        ext.CrushThreshold.fBaseSizeDiff = SanitizeFiniteClamp(ext.CrushThreshold.fBaseSizeDiff, 10.0f, 0.5f, 100.0f);

        ext.MaleCamera.fStandOffsetX = SanitizeFiniteOnly(ext.MaleCamera.fStandOffsetX, 0.0f);
        ext.MaleCamera.fStandOffsetY = SanitizeFiniteOnly(ext.MaleCamera.fStandOffsetY, -14.0f);
        ext.MaleCamera.fStandOffsetZ = SanitizeFiniteOnly(ext.MaleCamera.fStandOffsetZ, 8.0f);
        ext.MaleCamera.fCrawlOffsetY = SanitizeFiniteOnly(ext.MaleCamera.fCrawlOffsetY, -12.0f);
        ext.MaleCamera.fCrawlOffsetZ = SanitizeFiniteOnly(ext.MaleCamera.fCrawlOffsetZ, 6.0f);
        ext.MaleCamera.fBoneTrackZoomMult = SanitizeFiniteMin(ext.MaleCamera.fBoneTrackZoomMult, 1.20f, 0.10f);
        ext.MaleCamera.fKillMoveDistMult = SanitizeFiniteMin(ext.MaleCamera.fKillMoveDistMult, 1.18f, 0.10f);

        NormalizeSizeLimitRules();
    }

    void InvalidateSizeLimitRulesCache() {
        g_rulesRevision.fetch_add(1, std::memory_order_release);
    }

    bool SizeLimitRulesActive() {
        return Config::Extensions.SizeLimit.bEnabled && !Config::Balance.bBalanceMode;
    }

    float GetSizeLimitMaxDistance() {
        return SanitizeFiniteMin(Config::Extensions.SizeLimit.fMaxDistance, 1200.0f, 0.0f);
    }

    bool IsActorWithinSizeLimitDistance(Actor* a_actor) {
        return PassesSizeLimitDistanceGate(a_actor, false);
    }

    bool IsActorLockedToNaturalScale(Actor* a_actor) {
        if (!a_actor || a_actor->IsDead()) {
            return false;
        }
        return ResolveSizeLimitRuleForActor(a_actor).LockToNatural;
    }

    float GetActionCompatibleSizeLimit(Actor* a_target) {
        Actor* player = PlayerCharacter::GetSingleton();
        const float naturalCap = a_target
            ? std::max(get_natural_scale(a_target, true), kSizeOverrideMin)
            : 1.0f;

        if (!player) {
            return naturalCap;
        }

        const float playerVisual = std::max(get_visual_scale(player), kSizeOverrideMin);
        const float playerBB = std::max(GetSizeFromBoundingBox(player), 0.1f);
        const float targetBB = a_target ? std::max(GetSizeFromBoundingBox(a_target), 0.1f) : 1.0f;

        const float baseGiantScale = playerVisual * playerBB;
        const bool includeCalamity = Config::Extensions.SizeLimit.bActionFitIncludeCalamity;
        const float voreGiantScale = baseGiantScale +
            (includeCalamity && TinyCalamityActive(player) ? 10.2f : 0.0f);

        const float voreThreshold = Action_Vore + ACTION_FIT_THRESHOLD_EPS;
        const float crushBase = includeCalamity
            ? GetEffectiveCrushThreshold(player, 1.0f)
            : GetBaseCrushThreshold();
        const float crushThreshold = std::max(crushBase, 0.5f) + ACTION_FIT_THRESHOLD_EPS;

        const float voreLimit = voreGiantScale / (voreThreshold * targetBB);
        const float crushLimit = baseGiantScale / (crushThreshold * targetBB);

        float rawLimit = voreLimit;
        switch (GetActionFitThresholdMode()) {
            case LActionFitThresholdMode_t::kVoreGrab:
                rawLimit = voreLimit;
                break;
            case LActionFitThresholdMode_t::kCrushThreshold:
                rawLimit = crushLimit;
                break;
            case LActionFitThresholdMode_t::kMaxVoreOrCrush:
                rawLimit = std::min(voreLimit, crushLimit);
                break;
            default:
                rawLimit = voreLimit;
                break;
        }

        const float cappedBase = std::clamp(rawLimit, kSizeOverrideMin, naturalCap);
        const float extraShrink = SanitizeFiniteClamp(Config::Extensions.SizeLimit.fActionFitExtraShrink, 0.0f, 0.0f, ACTION_FIT_EXTRA_SHRINK_MAX);
        return std::clamp(cappedBase - extraShrink, kSizeOverrideMin, naturalCap);
    }

    ResolvedSizeLimitRule ResolveSizeLimitRuleForActor(Actor* a_actor) {
        ResolvedSizeLimitRule resolved;
        if (!a_actor) {
            return resolved;
        }

        // Highest priority: per-actor persistent override configured in DataEditorUI.
        if (ResolvePerActorPersistentOverride(a_actor, resolved)) {
            return resolved;
        }

        if (!SizeLimitRulesActive()) {
            return resolved;
        }

        if (!PassesSizeLimitDistanceGate(a_actor, true)) {
            return resolved;
        }

        for (const auto& rule : GetParsedRules()) {
            if (!ActorMatchesSizeLimitRuleTarget(a_actor, rule.Target)) {
                continue;
            }
            if (rule.CombatOnly && !MatchesCombatOnlyCondition(a_actor)) {
                continue;
            }

            switch (rule.Mode) {
                case LSizeLimitRuleMode_t::kNaturalCeiling:
                    resolved.HasOverrideLimit = true;
                    resolved.AllowTemporaryBonuses = false;
                    resolved.OverrideLimit = std::max(get_natural_scale(a_actor, true), kSizeOverrideMin);
                    return resolved;
                case LSizeLimitRuleMode_t::kNaturalLock:
                    resolved.HasOverrideLimit = true;
                    resolved.LockToNatural = true;
                    resolved.AllowTemporaryBonuses = false;
                    resolved.OverrideLimit = std::max(get_natural_scale(a_actor, true), kSizeOverrideMin);
                    return resolved;
                case LSizeLimitRuleMode_t::kFixedLimit:
                    resolved.HasOverrideLimit = true;
                    resolved.AllowTemporaryBonuses = AllowFixedLimitTemporaryBonuses(a_actor);
                    resolved.OverrideLimit = std::clamp(rule.Value, kSizeOverrideMin, kSizeOverrideMax);
                    return resolved;
                case LSizeLimitRuleMode_t::kActionFit:
                    resolved.HasOverrideLimit = true;
                    resolved.AllowTemporaryBonuses = false;
                    resolved.OverrideLimit = GetActionCompatibleSizeLimit(a_actor);
                    return resolved;
                case LSizeLimitRuleMode_t::kSystemAuto:
                    return resolved;
                case LSizeLimitRuleMode_t::kUnlimited:
                    resolved.HasOverrideLimit = true;
                    resolved.AllowTemporaryBonuses = true;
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

    std::string DescribeActiveSizeLimitForActor(Actor* a_actor) {
        if (!a_actor) {
            return "无目标";
        }
        if (Config::Balance.bBalanceMode) {
            return "平衡模式接管（原系统）";
        }
        if (const auto* data = Persistent::GetActorData(a_actor)) {
            const auto mode = static_cast<LActorSizeLimitOverrideMode_t>(data->iSizeLimitOverrideMode);
            if (mode == LActorSizeLimitOverrideMode_t::kFixedLimit) {
                return fmt::format("单角色覆盖：固定上限 {:.2f}x", std::clamp(data->fSizeLimitOverrideValue, kSizeOverrideMin, kSizeOverrideMax));
            }
            if (mode == LActorSizeLimitOverrideMode_t::kUnlimited) {
                return "单角色覆盖：无限";
            }
        }
        if (!SizeLimitRulesActive()) {
            return "原系统（体型上限规则未启用）";
        }
        if (!PassesSizeLimitDistanceGate(a_actor, false)) {
            return fmt::format(
                "原系统（超出规则生效距离：{:.0f} > {:.0f}）",
                std::sqrt(GetDistanceSquaredToPlayer(a_actor)),
                GetSizeLimitMaxDistance()
            );
        }

        std::size_t index = 0;
        for (const auto& rule : GetParsedRules()) {
            ++index;
            if (!ActorMatchesSizeLimitRuleTarget(a_actor, rule.Target)) {
                continue;
            }
            if (rule.CombatOnly && !MatchesCombatOnlyCondition(a_actor)) {
                continue;
            }
            return fmt::format(
                "全局规则 #{}：{}{} - {}",
                index,
                RuleTargetDisplayName(rule.Target),
                rule.CombatOnly ? "[仅战斗]" : "",
                RuleModeDisplayName(rule.Mode)
            );
        }
        return "原系统（未命中全局规则）";
    }

    void UpdateSizeOverrideRestore(
        Actor* a_actor,
        TransientActorData* a_transient,
        float a_overrideLimit,
        bool a_overrideActive,
        float a_effectiveMaxLimit
    ) {
        if (!a_actor || !a_transient) {
            return;
        }
        auto* persistent = Persistent::GetActorData(a_actor);

        auto clearRestoreState = [&]() {
            a_transient->SizeOverrideRestoreTargetScale = 0.0f;
            a_transient->SizeOverrideRestoreActive = false;
            if (persistent) {
                persistent->fSizeOverrideRestoreTargetScale = 0.0f;
                persistent->bSizeOverrideRestoreActive = false;
            }
        };

        // Sync transient mirror from persisted co-save restore state after save load.
        if (persistent) {
            if (!std::isfinite(persistent->fSizeOverrideRestoreTargetScale) || persistent->fSizeOverrideRestoreTargetScale < kSizeOverrideMin) {
                persistent->fSizeOverrideRestoreTargetScale = 0.0f;
                persistent->bSizeOverrideRestoreActive = false;
            }
            if (persistent->bSizeOverrideRestoreActive) {
                a_transient->SizeOverrideRestoreActive = true;
                a_transient->SizeOverrideRestoreTargetScale = std::max(
                    a_transient->SizeOverrideRestoreTargetScale,
                    std::clamp(persistent->fSizeOverrideRestoreTargetScale, kSizeOverrideMin, kSizeOverrideMax)
                );
            }
        }

        // Never auto-inflate dead corpses when combat-only rules drop off.
        if (a_actor->IsDead()) {
            a_transient->SizeOverrideLastRawLimit = 0.0f;
            a_transient->SizeOverrideLastTrackedTargetScale = 0.0f;
            clearRestoreState();
            return;
        }

        const float currentTargetScale = get_target_scale(a_actor);
        const bool wasActive = a_transient->SizeOverrideLastRawLimit >= kSizeOverrideMin;
        const float lastRawLimit = a_transient->SizeOverrideLastRawLimit;

        // If something outside the size-limit clamp (e.g. player shrink spell) shrank the actor
        // strictly below the previous limit, respect the manual shrink and cancel automatic restore.
        if (a_transient->SizeOverrideRestoreActive && wasActive) {
            if (currentTargetScale < lastRawLimit - MANUAL_SHRINK_DETECT_EPS &&
                currentTargetScale < a_transient->SizeOverrideLastTrackedTargetScale - kSizeOverrideRestoreEps) {
                clearRestoreState();
            }
        }

        if (!a_overrideActive) {
            if (a_transient->SizeOverrideRestoreActive) {
                const float restoreCeiling = std::max(a_effectiveMaxLimit, kSizeOverrideMin);
                const float restoredTarget = std::min(a_transient->SizeOverrideRestoreTargetScale, restoreCeiling);
                if (restoredTarget > currentTargetScale + kSizeOverrideRestoreEps) {
                    set_target_scale(a_actor, restoredTarget);
                }
            }
            a_transient->SizeOverrideLastRawLimit = 0.0f;
            clearRestoreState();
            a_transient->SizeOverrideLastTrackedTargetScale = get_target_scale(a_actor);
            return;
        }

        const bool limitIncreased = wasActive &&
            a_overrideLimit > lastRawLimit + kSizeOverrideRestoreEps;
        const bool limitActivatedOrTightened = !wasActive ||
            a_overrideLimit < lastRawLimit - kSizeOverrideRestoreEps;

        // Record the pre-clamp scale only when the override rule activates or tightens and actually clamps the actor.
        // Avoid falsely recording temporary potion/butt-crush overshoot when the rule limit itself has not changed.
        const float activeClampCeiling = std::max(a_overrideLimit, a_effectiveMaxLimit);
        if (limitActivatedOrTightened && currentTargetScale > activeClampCeiling + kSizeOverrideRestoreEps) {
            const float clampedRestore = SanitizeFiniteClamp(currentTargetScale, 1.0f, kSizeOverrideMin, kSizeOverrideMax);
            a_transient->SizeOverrideRestoreTargetScale = std::max(a_transient->SizeOverrideRestoreTargetScale, clampedRestore);
            a_transient->SizeOverrideRestoreActive = true;
            if (persistent) {
                persistent->fSizeOverrideRestoreTargetScale = a_transient->SizeOverrideRestoreTargetScale;
                persistent->bSizeOverrideRestoreActive = true;
            }
        }

        if (limitIncreased && a_transient->SizeOverrideRestoreActive) {
            const float restoredTarget = std::min(a_transient->SizeOverrideRestoreTargetScale, a_overrideLimit);
            if (restoredTarget > currentTargetScale + kSizeOverrideRestoreEps) {
                set_target_scale(a_actor, restoredTarget);
            }

            if (restoredTarget + kSizeOverrideRestoreEps >= a_transient->SizeOverrideRestoreTargetScale) {
                clearRestoreState();
            }
        }

        a_transient->SizeOverrideLastRawLimit = a_overrideLimit;
        a_transient->SizeOverrideLastTrackedTargetScale = get_target_scale(a_actor);
    }

}
