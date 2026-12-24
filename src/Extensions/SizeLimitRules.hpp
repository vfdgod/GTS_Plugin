#pragma once

#include "Config/Settings/SettingsExtensions.hpp"

namespace GTS::Ext {

    struct ResolvedSizeLimitRule {
        bool HasOverrideLimit = false;
        bool LockToNatural = false;
        bool AllowTemporaryBonuses = true;
        bool FromActorOverride = false;
        float OverrideLimit = 0.0f;
    };

    inline constexpr float kSizeOverrideMin = 0.05f;
    inline constexpr float kSizeOverrideMax = 1'000'000.0f;
    inline constexpr float kSizeOverrideRestoreEps = 0.0001f;

    bool ActorMatchesSizeLimitRuleTarget(Actor* a_actor, LSizeLimitRuleTarget_t a_target);
    void EnsureSizeLimitRulesInitialized();
    void NormalizeSizeLimitRules();
    void SanitizeExtensionSettings();
    void InvalidateSizeLimitRulesCache();
    bool SizeLimitRulesActive();
    float GetSizeLimitMaxDistance();
    bool IsActorWithinSizeLimitDistance(Actor* a_actor);
    bool IsActorLockedToNaturalScale(Actor* a_actor);
    float GetActionCompatibleSizeLimit(Actor* a_target = nullptr);
    ResolvedSizeLimitRule ResolveSizeLimitRuleForActor(Actor* a_actor);
    float GetConfiguredSizeLimitForActor(Actor* a_actor);
    std::string DescribeActiveSizeLimitForActor(Actor* a_actor);
    void UpdateSizeOverrideRestore(
        Actor* a_actor,
        TransientActorData* a_transient,
        float a_overrideLimit,
        bool a_overrideActive,
        float a_effectiveMaxLimit
    );

}
