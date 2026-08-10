#pragma once
#include "Config/Util/TomlRefl.hpp"

/*
Reflection based serializer limitations:

 - C style arrays are unsupported so no "char foo[32]" for example
 - std::array arrays or std::vectors however do work with basic types (aggregate types are untested)
 - Data types like std::tuple or ordered map are unsupported (others are untested)
 - Nested structs are supported as long as these also are put through the TOML_SERIALIZABLE() macro.
 - Structs can only contain a total of 64 unique entries, this is a limitation of the reflect library.
   In order to be able to have > 64 the visit template in the reflect library needs to be expanded.
 - Enums are also unsupported. They can however be saved as either int or string. Its better to save them as a string though
   and use something like magic_enum to do the conversion between string <-> enum.
*/

/* Naming Convention
* i(x) -> integer(Ammount of elements if array)
* f(x) -> float(Ammount of elements if array)
* b(x) -> bool(Ammount of elements if array)
* s(x) -> string(Ammount of elements if array)
* stucts don't get a special notation
*/

//-------------------------------------------------------------------------------------------------------------------
//  ENUMS ----- Assumed to be the reference values 
//  magic_enum will use to convert an enum to a string representation for serialization (Saving The TOML)
//-------------------------------------------------------------------------------------------------------------------

enum class LSizeMode_t : uint8_t {
    kNormal,
    kMassBased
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

//-------------------------------------------------------------------------------------------------------------------
//  BASE STRUCT
//  (Directly Serialized)
//-------------------------------------------------------------------------------------------------------------------

struct SettingsBalance_t {

    // General balance parameters
    std::string sSizeMode = "kNormal";
    float fSpellEfficiency = 0.55f;
    float fSizeDamageMult = 1.0f;
    float fExpMult = 1.0f;
    float fStatBonusDamageMult = 1.0f;
    float fStatBonusCarryWeightMult = 1.0f;

    // Friendly interaction settings
    bool bPlayerFriendlyImmunity = false;
    bool bFollowerFriendlyImmunity = false;
    bool bAllowFriendlyStagger = true;
    bool bAllowOthersStagger = true;

    // Size limits
    float fMaxPlayerSizeOverride = 0.0f;
    float fMaxFollowerSize = 0.0f;
    float fMaxHostileSize = 0.0f;
    float fMaxImportantSize = 0.0f;
    float fMaxOtherSize = 0.0f;
    bool bFollowerDynamicActionFit = false;
    bool bHostileDynamicActionFit = false;
    bool bImportantDynamicActionFit = false;
    bool bOtherDynamicActionFit = false;
    // Legacy config entry kept so older exported settings still deserialize cleanly.
    float fMaxOrdinaryNPCSize = 0.0f;
    bool bSizeLimitRulesEnabled = true;
    bool bSizeLimitRulesInitialized = false;
    float fActionFitExtraShrink = 0.0f;
    std::vector<SizeLimitRule_t> SizeLimitRules = {};

    // Movement Speed Config
    float fSizeSpeedPercentage = 1.0f;
    // Anim Speed Config
    float fAnimSpeedInfluence = 0.90f;

    // Balance mode adjustments
    bool bBalanceMode = false;
    float fBMSizeGainPenaltyMult = 1.0f;
    float fBMShrinkRate = 1.0f;
    float fBMShrinkRateCombat = 0.08f;
    float fBMShrinkOnHitMult = 1.0f;
    bool bSharePerks = false;
    bool bReducedSizeDamage = true;
    bool bReducedHealthRegeneration_NPC = true;
    bool bReducedHealthRegeneration_PC = false;
    bool bShrinkStealResources = false;
    bool bShrinkDisableAttacks = false;
    std::string sShrinkRecallFilterMode = "kAllShrunken";
    std::vector<std::string> ShrinkRecallTargets = {};
    std::string sShrinkRecallPlacement = "kRing";
    float fShrinkRecallSearchRadius = 3000.0f;
    float fShrinkRecallPlayerDistance = 170.0f;
    float fShrinkRecallActorSpacing = 110.0f;
    float fShrinkRecallPauseDuration = 1.5f;
    bool bShrinkRecallAuto = false;
    float fShrinkRecallAutoInterval = 30.0f;
    bool bShrinkRecallNotifyNearby = false;
    float fShrinkRecallNotifyInterval = 30.0f;

};
TOML_SERIALIZABLE(SettingsBalance_t);
TOML_REGISTER_NAME(SettingsBalance_t, "Balance");
