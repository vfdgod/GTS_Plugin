#include "Extensions/ShrinkPostProcess.hpp"

#include "Config/Config.hpp"
#include "Extensions/SizeLimitRules.hpp"
#include "Magic/Effects/Common.hpp"

namespace GTS::Ext {

    namespace {

        constexpr float kShrinkScaleEps = 1e-5f;
        constexpr float kShrinkStealHardDrainThreshold = 0.50f;
        constexpr float kShrinkStealBaseDrainPerTick = 0.05f;
        constexpr float kShrinkStealSeverityDrainPerTick = 0.15f;
        constexpr float kShrinkStealExperienceScale = 0.01f; // 100 resource points = 1.0 GTS XP
        constexpr float kActorValueEpsilon = 1e-3f;

        float GetShrinkScaleRatio(Actor* a_actor) {
            const float naturalScale = std::max(get_natural_scale(a_actor, true), 0.01f);
            return std::max(get_visual_scale(a_actor) / naturalScale, 0.0f);
        }

        bool IsShrunkBelowNaturalScale(Actor* a_actor) {
            const float naturalScale = std::max(get_natural_scale(a_actor, true), 0.01f);
            return get_visual_scale(a_actor) < naturalScale - kActorValueEpsilon;
        }

        void SetAttackFlags(Actor* a_actor, bool a_disabled) {
            if (!a_actor) {
                return;
            }
            auto& flags = a_actor->GetActorRuntimeData().boolFlags;
            if (a_disabled) {
                flags.set(Actor::BOOL_FLAGS::kAttackingDisabled);
                flags.set(Actor::BOOL_FLAGS::kCastingDisabled);
            } else {
                flags.reset(Actor::BOOL_FLAGS::kAttackingDisabled);
                flags.reset(Actor::BOOL_FLAGS::kCastingDisabled);
            }
        }

        void FeedPlayerResourceOrExperience(Actor* a_player, ActorValue a_av, float a_drainedValue) {
            if (!a_player || a_drainedValue <= kActorValueEpsilon) {
                return;
            }

            const float playerMax = std::max(GetMaxAV(a_player, a_av), 0.0f);
            const float playerCurrent = std::clamp(GetAV(a_player, a_av), 0.0f, playerMax);
            const float missingValue = std::max(playerMax - playerCurrent, 0.0f);
            const float restoredValue = std::min(a_drainedValue, missingValue);

            if (restoredValue > kActorValueEpsilon) {
                a_player->AsActorValueOwner()->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, a_av, restoredValue);
            }

            const float extraValue = a_drainedValue - restoredValue;
            if (extraValue > kActorValueEpsilon) {
                ModSizeExperience(a_player, extraValue * kShrinkStealExperienceScale);
            }
        }

        void DrainShrunkActorValue(Actor* a_actor, Actor* a_player, ActorValue a_av, float a_scaleRatio) {
            const float maxValue = std::max(GetMaxAV(a_actor, a_av), 0.0f);
            if (maxValue <= kActorValueEpsilon) {
                return;
            }

            const float currentValue = std::clamp(GetAV(a_actor, a_av), 0.0f, maxValue);
            if (currentValue <= kActorValueEpsilon) {
                return;
            }

            float drainedValue = currentValue;
            if (a_scaleRatio > kShrinkStealHardDrainThreshold + kActorValueEpsilon) {
                const float normalizedSeverity = std::clamp(
                    (1.0f - a_scaleRatio) / (1.0f - kShrinkStealHardDrainThreshold),
                    0.0f,
                    1.0f
                );
                const float drainStep = maxValue * (kShrinkStealBaseDrainPerTick + normalizedSeverity * kShrinkStealSeverityDrainPerTick) * std::max(TimeScale(), 0.01f);
                drainedValue = std::clamp(drainStep, 0.0f, currentValue);
            }

            if (drainedValue <= kActorValueEpsilon) {
                return;
            }

            DamageAV(a_actor, a_av, drainedValue);
            FeedPlayerResourceOrExperience(a_player, a_av, drainedValue);
        }

    }

    bool IsInstantShrinkMode() {
        return Config::Extensions.ShrinkBehavior.sShrinkMode == "kInstant";
    }

    void SnapVisualScaleToTargetIfShrinking(PersistentActorData* a_actorData, bool a_isShrinking) {
        if (!a_actorData || !a_isShrinking || !IsInstantShrinkMode()) {
            return;
        }
        if (a_actorData->fVisualScale > a_actorData->fTargetScale + kShrinkScaleEps) {
            a_actorData->fVisualScale = a_actorData->fTargetScale;
            a_actorData->fTargetScaleV = 0.0f;
            a_actorData->fVisualScaleV = 0.0f;
        }
    }

    bool ShouldBlockShrunkAttacks(Actor* a_actor) {
        return Config::Extensions.ShrinkBehavior.bDisableAttacks &&
            a_actor &&
            !a_actor->IsPlayerRef() &&
            !a_actor->IsDead() &&
            IsShrunkBelowNaturalScale(a_actor);
    }

    bool ShouldForceFollowerGTActions(Actor* a_actor) {
        if (!Config::Extensions.SizeLimit.bFollowersGTOnly ||
            !SizeLimitRulesActive() ||
            !Config::AI.bEnableActionAI ||
            !a_actor ||
            a_actor->IsPlayerRef() ||
            a_actor->IsDead() ||
            !IsTeammate(a_actor) ||
            !IsHumanoid(a_actor) ||
            get_visual_scale(a_actor) < 1.0f) {
            return false;
        }

        return a_actor->IsInCombat() || a_actor->GetActorRuntimeData().currentCombatTarget.get().get() != nullptr;
    }

    void SetAttacksDisabled(Actor* a_actor, bool a_disabled) {
        SetAttackFlags(
            a_actor,
            a_disabled ||
                ShouldBlockShrunkAttacks(a_actor) ||
                ShouldForceFollowerGTActions(a_actor)
        );
    }

    void ManageShrinkResourceSteal(Actor* a_actor) {
        if (!Config::Extensions.ShrinkBehavior.bStealResources || !a_actor || a_actor->IsPlayerRef() || a_actor->IsDead()) {
            return;
        }

        Actor* player = PlayerCharacter::GetSingleton();
        if (!player) {
            return;
        }

        const float scaleRatio = GetShrinkScaleRatio(a_actor);
        if (scaleRatio >= 1.0f - kActorValueEpsilon) {
            return;
        }

        DrainShrunkActorValue(a_actor, player, ActorValue::kStamina, scaleRatio);
        DrainShrunkActorValue(a_actor, player, ActorValue::kMagicka, scaleRatio);
    }

    void ManageShrinkAttackBlock(Actor* a_actor, TransientActorData* a_transient) {
        if (!a_actor || a_actor->IsPlayerRef()) {
            return;
        }

        if (!a_transient) {
            return;
        }

        if (ShouldBlockShrunkAttacks(a_actor)) {
            SetAttacksDisabled(a_actor, true);
            a_transient->ShrinkAttackBlockActive = true;
            return;
        }

        if (a_transient->ShrinkAttackBlockActive) {
            SetAttacksDisabled(a_actor, false);
            a_transient->ShrinkAttackBlockActive = false;
        }
    }

    void UpdateFollowerCombatAIRestrictions(Actor* a_actor, TransientActorData* a_transient) {
        if (!a_actor || a_actor->IsPlayerRef()) {
            return;
        }

        if (!a_transient) {
            return;
        }

        const bool shouldRestrict = ShouldForceFollowerGTActions(a_actor);
        constexpr auto noAIAcquireFlag = static_cast<std::uint32_t>(Actor::RecordFlags::kNoAIAcquire);

        if (shouldRestrict) {
            SetAttackFlags(a_actor, true);
            if ((a_actor->formFlags & noAIAcquireFlag) == 0) {
                a_actor->formFlags |= noAIAcquireFlag;
                a_transient->FollowerNoAIAcquireAdded = true;
            }

            if (auto state = a_actor->AsActorState(); state && state->actorState2.weaponState != WEAPON_STATE::kSheathed) {
                state->actorState2.weaponState = WEAPON_STATE::kWantToSheathe;
            }
            a_transient->FollowerGTOnlyActive = true;
            return;
        }

        if (a_transient->FollowerNoAIAcquireAdded) {
            a_actor->formFlags &= ~noAIAcquireFlag;
            a_transient->FollowerNoAIAcquireAdded = false;
        }
        if (a_transient->FollowerGTOnlyActive) {
            SetAttacksDisabled(a_actor, false);
            a_transient->FollowerGTOnlyActive = false;
        }
    }

    void UpdateShrinkPostProcess(Actor* a_actor) {
        if (!a_actor) {
            return;
        }
        ManageShrinkResourceSteal(a_actor);
        TransientActorData* transient = a_actor->IsPlayerRef() ? nullptr : Transient::GetActorData(a_actor);
        ManageShrinkAttackBlock(a_actor, transient);
        UpdateFollowerCombatAIRestrictions(a_actor, transient);
    }

}
