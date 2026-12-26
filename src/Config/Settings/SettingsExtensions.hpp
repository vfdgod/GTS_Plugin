#pragma once
#include "Config/Util/TomlRefl.hpp"

/*
 * Isolated extension settings for cn-build-v2.
 * Kept in small nested structs (<= 12 fields each) to stay well within
 * boost_ext_reflect's 64-field per-struct limit and avoid touching upstream settings structs.
 */

enum class LShrinkApplicationMode_t : uint8_t {
    kGradual = 0,
    kInstant,
    kTotal
};

enum class LSizeLimitRuleTarget_t : uint8_t {
    kPlayer,
    kFollower,
    kHostile,
    kImportant,
    kHumanoidNPC,
    kAnimal,
    kCreature,
    kDragon,
    kGiantMammoth,
    kMechanical,
    kUndead,
    kOther,
    kTotal
};

enum class LActionFitThresholdMode_t : uint8_t {
    kVoreGrab = 0,
    kCrushThreshold,
    kMaxVoreOrCrush,
    kTotal
};

enum class LActorSizeLimitOverrideMode_t : uint8_t {
    kFollowRules = 0,
    kFixedLimit = 1,
    kUnlimited = 2,
    kTotal
};

enum class LSizeLimitRuleMode_t : uint8_t {
    kNaturalCeiling,
    kNaturalLock,
    kFixedLimit,
    kActionFit,
    kSystemAuto,
    kUnlimited,
    kTotal
};

enum class LShrinkRecallFilterMode_t : uint8_t {
    kAllShrunken,
    kCustomTargets,
    kTotal
};

enum class LShrinkRecallPlacement_t : uint8_t {
    kRing,
    kFront,
    kTotal
};

struct SizeLimitRule_t {
    bool bEnabled = true;
    std::string sTarget = "kHumanoidNPC";
    std::string sMode = "kFixedLimit";
    float fValue = 1.0f;
    bool bCombatOnly = false;
};
TOML_SERIALIZABLE(SizeLimitRule_t);

struct SettingsLocalization_t {
    bool bEnable = true;
    std::string sLanguage = "zh_CN";
};
TOML_SERIALIZABLE(SettingsLocalization_t);

struct SettingsPlayerTinyCalamitySim_t {
    bool bActive = false;
    bool bSprintBoost = false;
    bool bActionBoost = false;
    bool bShrinkBoost = false;
    bool bAttributeBoost = false;
    bool bRefresh = false;
    bool bAug = false;
    bool bSizeSteal = false;
    bool bRage = false;
    bool bShrinkingGaze = false;
    float fPowerLevel = 1.0f;
};
TOML_SERIALIZABLE(SettingsPlayerTinyCalamitySim_t);

struct SettingsShrinkBehavior_t {
    std::string sShrinkMode = "kGradual";
    bool bStealResources = false;
    bool bDisableAttacks = false;
    bool bPlayerImmuneToShrunkAttacks = false;
};
TOML_SERIALIZABLE(SettingsShrinkBehavior_t);

struct SettingsStompAssist_t {
    bool bEnable = false;
    bool bNormal = true;
    bool bStrong = true;
    bool bTrample = true;
    bool bMultiTarget = false;
    uint8_t iMaxTargets = 3;
    float fDuration = 1.0f;
    float fSearchRadius = 36.0f;
    float fSizeThreshold = 3.5f;
    bool bAIStompKickFix = false;
};
TOML_SERIALIZABLE(SettingsStompAssist_t);

struct SettingsFootActionDamageLimit_t {
    bool bEnable = false;
    bool bNormal = true;
    bool bStrong = true;
    bool bTrample = true;
    float fMaxHealthPercent = 45.0f;
};
TOML_SERIALIZABLE(SettingsFootActionDamageLimit_t);

struct SettingsShrinkRecall_t {
    std::string sFilterMode = "kAllShrunken";
    std::vector<std::string> Targets = {};
    std::string sPlacement = "kRing";
    float fSearchRadius = 3000.0f;
    float fPlayerDistance = 170.0f;
    float fActorSpacing = 110.0f;
    float fPauseDuration = 1.5f;
    bool bAuto = false;
    float fAutoInterval = 30.0f;
    bool bNotifyNearby = false;
    float fNotifyInterval = 30.0f;
};
TOML_SERIALIZABLE(SettingsShrinkRecall_t);

struct SettingsSizeLimitRules_t {
    bool bEnabled = true;
    bool bInitialized = false;
    float fActionFitExtraShrink = 0.0f;
    std::string sActionFitThresholdMode = "kVoreGrab";
    bool bActionFitIncludeCalamity = false;
    bool bFollowersGTOnly = false;
    bool bCombatWithPlayerTeamOnly = true;
    bool bEnableDistanceLimit = true;
    float fMaxDistance = 1200.0f;
    std::vector<SizeLimitRule_t> Rules = {};
};
TOML_SERIALIZABLE(SettingsSizeLimitRules_t);

struct SettingsOverrides_t {
    bool bEnableAnimationOverride = true;
    bool bEnableCustomAnimations = false;
    bool bEnableAudioOverride = true;
    bool bAudioWalkFootsteps = true;
    bool bAudioStomps = true;
    bool bAudioJumpLands = true;
    bool bAudioLaughs = true;
    bool bAudioMoans = true;
    bool bUnlockFemaleRestrictions = true;
};
TOML_SERIALIZABLE(SettingsOverrides_t);

struct SettingsAudioVolumes_t {
    float fMasterGain = 1.50f;
    float fWalkGain = 1.00f;
    float fStompGain = 1.00f;
    float fJumpLandGain = 1.00f;
    float fLaughGain = 1.50f;
    float fMoanGain = 1.50f;
};
TOML_SERIALIZABLE(SettingsAudioVolumes_t);

struct SettingsGameAudioMixer_t {
    bool bEnable = false;
    float fMusic = 0.50f;
    float fAmbient = 0.60f;
    float fVoiceNPC = 0.80f;
    float fGameSFX = 0.80f;
    float fGameFootsteps = 0.80f;
    float fGTSFootsteps = 1.00f;
    float fGTSFootstepEffects = 1.00f;
    float fGTSVoice = 1.00f;
    float fGTSEffects = 1.00f;
};
TOML_SERIALIZABLE(SettingsGameAudioMixer_t);

struct SettingsCrushThreshold_t {
    bool bEnable = false;
    float fBaseSizeDiff = 10.0f;
    bool bApplyCalamityReduction = true;
};
TOML_SERIALIZABLE(SettingsCrushThreshold_t);

struct SettingsMaleCamera_t {
    bool bEnable = true;
    bool bAdaptBones = true;
    bool bAdaptOffsets = true;
    bool bAdaptKillMoves = true;
    float fStandOffsetX = 0.0f;
    float fStandOffsetY = -14.0f;
    float fStandOffsetZ = 8.0f;
    float fCrawlOffsetY = -12.0f;
    float fCrawlOffsetZ = 6.0f;
    float fBoneTrackZoomMult = 1.20f;
    float fKillMoveDistMult = 1.18f;
};
TOML_SERIALIZABLE(SettingsMaleCamera_t);

struct SettingsMaleAnim_t {
    bool bEnable = true;
    bool bAdaptChestAttach = true;
    float fChestForwardOffset = 15.5f;
    float fChestUpOffset = 0.0f;
    bool bEnableHeavyFootSpeed = false;
    float fHeavyFootSpeedMult = 0.78f;
    bool bHeavySpeedStomp = true;
    bool bHeavySpeedTrample = true;
    bool bHeavySpeedKick = true;
    bool bHeavySpeedGrind = false;
};
TOML_SERIALIZABLE(SettingsMaleAnim_t);

struct SettingsRangeVisuals_t {
    bool bShowSizeLimitRange = false;
    bool bShowStompAssistRange = false;
    bool bShowRecallSearchRange = false;
    bool bShowRecallPlacementRange = false;
};
TOML_SERIALIZABLE(SettingsRangeVisuals_t);

struct SettingsExtensions_t {
    bool bShareSettingsGlobally = true;
    SettingsLocalization_t Localization = {};
    SettingsPlayerTinyCalamitySim_t PlayerTinyCalamity = {};
    SettingsShrinkBehavior_t ShrinkBehavior = {};
    SettingsStompAssist_t StompAssist = {};
    SettingsFootActionDamageLimit_t FootActionDamageLimit = {};
    SettingsShrinkRecall_t ShrinkRecall = {};
    SettingsSizeLimitRules_t SizeLimit = {};
    SettingsRangeVisuals_t RangeVisuals = {};
    SettingsOverrides_t Overrides = {};
    SettingsAudioVolumes_t AudioVolumes = {};
    SettingsGameAudioMixer_t GameAudioMixer = {};
    SettingsCrushThreshold_t CrushThreshold = {};
    SettingsMaleCamera_t MaleCamera = {};
    SettingsMaleAnim_t MaleAnim = {};
};
TOML_SERIALIZABLE(SettingsExtensions_t);
TOML_REGISTER_NAME(SettingsExtensions_t, "Extensions");
