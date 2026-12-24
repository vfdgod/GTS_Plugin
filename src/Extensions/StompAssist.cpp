#include "Extensions/StompAssist.hpp"

#include "Config/Config.hpp"
#include "Data/Transient.hpp"
#include "Managers/Animation/KillMoveStarters.hpp"
#include "Managers/Animation/Utils/AnimationUtils.hpp"
#include "Managers/Animation/Utils/AttachPoint.hpp"
#include "Scale/ScaleUtils.hpp"
#include "Systems/Events/EventData.hpp"
#include "Systems/Misc/State.hpp"
#include "Systems/Rays/Raycast.hpp"
#include "Utils/Actions/ActionUtils.hpp"
#include "Utils/Actions/AutoAim/AutoAimUtils.hpp"
#include "Utils/Actor/ActorBools.hpp"
#include "Utils/Actor/ActorUtils.hpp"
#include "Utils/Actor/AV.hpp"
#include "Utils/Actor/FindActor.hpp"
#include "Utils/Actor/GTSUtils.hpp"
#include "Utils/Animation/AnimationVars.hpp"
#include "Utils/Camera.hpp"

namespace GTS::Ext {

    namespace {

        struct StompAssistEntry {
            FormID giantFormID = 0;
            double until = 0.0;
            std::uint64_t token = 0;
        };

        std::mutex g_stompAssistLock;
        std::unordered_map<FormID, StompAssistEntry> g_stompAssistEntries;
        std::uint64_t g_nextAssistToken = 0;

        struct StompAssistTarget {
            ActorHandle handle;
            double distance = 0.0;
        };

        bool IsAssistedAny(FormID a_formID) {
            std::scoped_lock lock(g_stompAssistLock);
            const double now = Time::WorldTimeElapsed();
            auto it = g_stompAssistEntries.find(a_formID);
            if (it == g_stompAssistEntries.end()) {
                return false;
            }
            if (it->second.until <= now) {
                g_stompAssistEntries.erase(it);
                return false;
            }
            return true;
        }

        bool IsAssistedByOther(FormID a_tinyFormID, FormID a_giantFormID) {
            std::scoped_lock lock(g_stompAssistLock);
            const double now = Time::WorldTimeElapsed();
            auto it = g_stompAssistEntries.find(a_tinyFormID);
            if (it == g_stompAssistEntries.end()) {
                return false;
            }
            if (it->second.until <= now) {
                g_stompAssistEntries.erase(it);
                return false;
            }
            return it->second.giantFormID != a_giantFormID;
        }

        std::uint64_t SetAssisted(FormID a_tinyFormID, FormID a_giantFormID, double a_duration) {
            const double until = Time::WorldTimeElapsed() + a_duration;
            std::scoped_lock lock(g_stompAssistLock);
            const std::uint64_t token = ++g_nextAssistToken;
            g_stompAssistEntries[a_tinyFormID] = {
                .giantFormID = a_giantFormID,
                .until = until,
                .token = token,
            };
            return token;
        }

        void ClearAssisted(FormID a_tinyFormID, std::uint64_t a_expectedToken) {
            std::scoped_lock lock(g_stompAssistLock);
            auto it = g_stompAssistEntries.find(a_tinyFormID);
            if (it != g_stompAssistEntries.end() && it->second.token == a_expectedToken) {
                g_stompAssistEntries.erase(it);
            }
        }

        bool IsStandingForFootStomp(Actor* a_giant) {
            if (!a_giant) {
                return false;
            }
            return !a_giant->IsSneaking() &&
                   !AnimationVars::Crawl::IsCrawling(a_giant) &&
                   !AnimationVars::Prone::IsProne(a_giant);
        }

        bool CanStartStompAnimation(Actor* a_giant) {
            if (!a_giant || AnimationVars::General::IsTransitioning(a_giant)) {
                return false;
            }
            if (a_giant->IsPlayerRef() && (IsFirstPerson() || State::IsInRaceMenu())) {
                return false;
            }
            return true;
        }

        float ResolveGroundZAtFoot(Actor* a_giant, const NiPoint3& a_footAnchor, float a_giantScale) {
            const NiPoint3 giantPos = a_giant->GetPosition();
            const float probeUp = std::clamp(40.0f * a_giantScale, 30.0f, 2000.0f);
            const float rayLength = std::clamp(160.0f * a_giantScale, 120.0f, 4000.0f);
            const NiPoint3 rayStart(a_footAnchor.x, a_footAnchor.y, giantPos.z + probeUp);

            bool hitGround = false;
            const NiPoint3 hitPos = CastRayStatics(a_giant, rayStart, NiPoint3(0.0f, 0.0f, -1.0f), rayLength, hitGround);
            if (!hitGround) {
                return giantPos.z;
            }

            // Guard against thin bridges/planks that miss kLOS raycasts and hit a deep floor far below.
            const float maxReasonableDrop = 35.0f * a_giantScale;
            if (hitPos.z < giantPos.z - maxReasonableDrop && a_footAnchor.z >= giantPos.z - 15.0f * a_giantScale) {
                return giantPos.z;
            }
            return hitPos.z;
        }

        NiPoint3 ComputeFootAnchorPoint(const std::vector<NiPoint3>& a_footPoints, float a_giantScale, std::size_t a_slotIndex, std::size_t a_slotCount) {
            if (a_footPoints.empty()) {
                return NiPoint3(0.0f, 0.0f, 0.0f);
            }

            if (a_footPoints.size() >= 2) {
                const NiPoint3& basePt = a_footPoints[0];
                const NiPoint3& toePt = a_footPoints[1];
                const NiPoint3 midPt = (basePt + toePt) * 0.5f;

                if (a_slotCount <= 1) {
                    return midPt;
                }
                if (a_slotCount == 2) {
                    // Place 2 targets near heel/arch and forefoot collision sphere centers respectively
                    // to avoid Havok controller overlap push-out while keeping both well inside hit spheres.
                    return (a_slotIndex == 0)
                        ? (basePt * 0.72f + toePt * 0.28f)
                        : (basePt * 0.28f + toePt * 0.72f);
                }

                // 3+ targets: slight circular spread within the overlap core of the base/toe hit spheres.
                const float angle = (2.0f * std::numbers::pi_v<float> * static_cast<float>(a_slotIndex)) /
                                    static_cast<float>(a_slotCount);
                const float radius = 2.0f * a_giantScale;
                return NiPoint3(
                    midPt.x + std::cos(angle) * radius,
                    midPt.y + std::sin(angle) * radius,
                    midPt.z);
            }

            const NiPoint3& basePt = a_footPoints[0];
            if (a_slotCount <= 1) {
                return basePt;
            }

            const float angle = (2.0f * std::numbers::pi_v<float> * static_cast<float>(a_slotIndex)) /
                                static_cast<float>(a_slotCount);
            const float radius = 1.8f * a_giantScale;
            return NiPoint3(
                basePt.x + std::cos(angle) * radius,
                basePt.y + std::sin(angle) * radius,
                basePt.z);
        }

        NiPoint3 GetAssistPosition(Actor* a_giant, Actor* a_tiny, bool a_right, std::size_t a_slotIndex, std::size_t a_slotCount) {
            const float giantScale = std::max(0.01f, get_visual_scale(a_giant));
            const auto footPoints = GetFootCoordinates(a_giant, a_right, false);
            if (!footPoints.empty()) {
                NiPoint3 anchor = ComputeFootAnchorPoint(footPoints, giantScale, a_slotIndex, a_slotCount);
                anchor.z = ResolveGroundZAtFoot(a_giant, anchor, giantScale);
                return anchor;
            }

            NiPoint3 fallback = AttachToUnderFoot(a_giant, a_tiny, a_right);
            if (fallback != NiPoint3(0.0f, 0.0f, 0.0f)) {
                fallback.z = ResolveGroundZAtFoot(a_giant, fallback, giantScale);
            }
            return fallback;
        }

        bool IsActionEnabled(StompAssistAction a_action) {
            const auto& cfg = Config::Extensions.StompAssist;
            switch (a_action) {
                case StompAssistAction::Normal:
                    return cfg.bNormal;
                case StompAssistAction::Strong:
                    return cfg.bStrong;
                case StompAssistAction::Trample:
                    return cfg.bTrample;
            }
            return false;
        }

        bool IsBlockedInteractionState(Actor* a_giant, Actor* a_tiny) {
            const auto transient = Transient::GetActorData(a_tiny);
            return (
                IsAssistedByOther(a_tiny->formID, a_giant->formID) ||
                IsBeingHeld(a_giant, a_tiny) ||
                (transient && transient->AboutToBeEaten) ||
                IsBetweenBreasts(a_tiny) ||
                AnimationVars::Tiny::IsBeingGrinded(a_tiny) ||
                AnimationVars::Tiny::IsBeingHugged(a_tiny) ||
                AnimationVars::Tiny::IsInThighs(a_tiny) ||
                AnimationVars::Tiny::IsUnderButt(a_tiny)
            );
        }

        bool IsUnavailableTarget(Actor* a_giant, Actor* a_tiny) {
            return (
                !a_tiny ||
                !a_tiny->Is3DLoaded() ||
                a_tiny->IsDead() ||
                GetAV(a_tiny, ActorValue::kHealth) <= 0.0f ||
                IsBlockedInteractionState(a_giant, a_tiny)
            );
        }

        float SafeFiniteFloat(float a_value, float a_default) {
            return std::isfinite(a_value) ? a_value : a_default;
        }

        float ComputeEffectiveDuration(Actor* a_giant) {
            const float baseDuration = std::clamp(SafeFiniteFloat(Config::Extensions.StompAssist.fDuration, 1.0f), 0.2f, 2.0f);
            const float animSlowdown = std::clamp(GetAnimationSlowdown(a_giant), 0.1f, 2.0f);
            return std::clamp(baseDuration / animSlowdown, 0.2f, 10.0f);
        }

        std::vector<StompAssistTarget> CollectTargets(Actor* a_giant, const NiPoint3& a_footPosition) {
            std::vector<StompAssistTarget> targets;
            const auto& cfg = Config::Extensions.StompAssist;
            constexpr float SEARCH_RADIUS_MULT = 1.6f;
            const float giantScale = get_visual_scale(a_giant);
            const float searchRadius = std::max(0.0f, SafeFiniteFloat(cfg.fSearchRadius, 36.0f));
            const double maxDistance = static_cast<double>(searchRadius) * static_cast<double>(SEARCH_RADIUS_MULT) * static_cast<double>(giantScale);
            const double maxDistanceSquared = maxDistance * maxDistance;
            const float sizeThreshold = std::max(1.0f, SafeFiniteFloat(cfg.fSizeThreshold, 3.5f));
            const NiPoint3 giantPosition = a_giant->GetPosition();

            for (auto tiny : find_actors()) {
                if (!tiny || tiny == a_giant || !tiny->Is3DLoaded()) {
                    continue;
                }

                const NiPoint3 actorPosition = tiny->GetPosition();
                const NiPoint3 actorDelta = actorPosition - giantPosition;
                const double dx = static_cast<double>(actorDelta.x);
                const double dy = static_cast<double>(actorDelta.y);
                const double dz = static_cast<double>(actorDelta.z);
                const double actorDistanceSquared = dx * dx + dy * dy + dz * dz;
                if (actorDistanceSquared > maxDistanceSquared) {
                    continue;
                }

                if (get_scale_difference(a_giant, tiny, SizeType::VisualScale, false, true) < sizeThreshold) {
                    continue;
                }

                if (!CanDoDamage(a_giant, tiny, false) || DisallowSizeDamage(a_giant, tiny) || IsUnavailableTarget(a_giant, tiny)) {
                    continue;
                }

                const NiPoint3 footDelta = actorPosition - a_footPosition;
                const double fdx = static_cast<double>(footDelta.x);
                const double fdy = static_cast<double>(footDelta.y);
                const double fdz = static_cast<double>(footDelta.z);
                const double footDistanceSquared = fdx * fdx + fdy * fdy + fdz * fdz;
                targets.push_back({
                    .handle = tiny->CreateRefHandle(),
                    .distance = footDistanceSquared,
                });
            }

            return targets;
        }

        void ResetStompAutoAimState(Actor* a_giant, bool a_right) {
            StopTrackEnemyTask(a_giant);
            // Neutral blend values matching FixYBlend sign convention (left < 0, right > 0)
            // so leftover AutoAim blends never skew the standard stomp animation.
            SetStompBlendValues(a_giant, 0.005f, a_right ? 0.005f : -0.005f, "StompAssist", false);
        }

        void TriggerStandingKillMoveForAssist(Actor* a_giant, Actor* a_primaryTarget, bool a_right, StompAssistAction a_action) {
            if (!a_giant || !a_primaryTarget || !a_giant->IsPlayerRef() || IsFreeCameraEnabled()) {
                return;
            }

            AimOutcome outcome{};
            outcome.zone = AimZone::Far;
            outcome.left = !a_right;
            outcome.hit = true;
            outcome.victim = a_primaryTarget;

            if (auto* tranData = Transient::GetActorData(a_giant)) {
                tranData->lastAimOutcome = outcome;
            }

            const bool isStrong = (a_action == StompAssistAction::Strong);
            const bool isTrample = (a_action == StompAssistAction::Trample);
            AnimationKillMoveStarters::HandleStandingKillMove(a_giant, outcome, isStrong, isTrample);
        }

        bool HoldTargetUnderFoot(Actor* a_giant, Actor* a_tiny, bool a_right, float a_duration, std::size_t a_slotIndex, std::size_t a_slotCount) {
            const NiPoint3 initialPosition = GetAssistPosition(a_giant, a_tiny, a_right, a_slotIndex, a_slotCount);
            if (initialPosition == NiPoint3(0.0f, 0.0f, 0.0f)) {
                return false;
            }

            // Release any active ShrinkRecall soft pause so StompAssist can reposition the actor cleanly.
            if (auto* tinyTransient = Transient::GetActorData(a_tiny)) {
                tinyTransient->RecallPauseTimer.StopGate();
            }

            ActorHandle giantHandle = a_giant->CreateRefHandle();
            ActorHandle tinyHandle = a_tiny->CreateRefHandle();
            const FormID tinyFormID = a_tiny->formID;
            const double startTime = Time::WorldTimeElapsed();
            const std::string taskName = std::format("StompAssist_{}_{}", a_giant->formID, tinyFormID);

            TaskManager::Cancel(taskName);
            const std::uint64_t assistToken = SetAssisted(tinyFormID, a_giant->formID, a_duration);
            AttachTo(a_giant, a_tiny, initialPosition);
            TaskManager::RunFor(taskName, a_duration, [=](auto& a_update) {
                if (!giantHandle || !tinyHandle) {
                    ClearAssisted(tinyFormID, assistToken);
                    return false;
                }

                Actor* giantRef = giantHandle.get().get();
                Actor* tinyRef = tinyHandle.get().get();
                if (!giantRef || !tinyRef || tinyRef->IsDead() || GetAV(tinyRef, ActorValue::kHealth) <= 0.0f) {
                    ClearAssisted(tinyFormID, assistToken);
                    return false;
                }

                if (Time::WorldTimeElapsed() - startTime > a_duration ||
                    !CanDoDamage(giantRef, tinyRef, false) ||
                    DisallowSizeDamage(giantRef, tinyRef) ||
                    IsBlockedInteractionState(giantRef, tinyRef)) {
                    ClearAssisted(tinyFormID, assistToken);
                    return false;
                }

                const NiPoint3 coordinates = GetAssistPosition(giantRef, tinyRef, a_right, a_slotIndex, a_slotCount);
                if (coordinates == NiPoint3(0.0f, 0.0f, 0.0f)) {
                    ClearAssisted(tinyFormID, assistToken);
                    return false;
                }

                AttachTo(giantRef, tinyRef, coordinates);
                if (a_update.progress >= 1.0) {
                    ClearAssisted(tinyFormID, assistToken);
                    return false;
                }
                return true;
            });

            TaskManager::ChangeUpdate(taskName, UpdateKind::Havok);
            return true;
        }

    }

    void ResetStompAssist() {
        std::scoped_lock lock(g_stompAssistLock);
        g_stompAssistEntries.clear();
    }

    bool IsStompAssistActive(Actor* a_actor) {
        return a_actor && IsAssistedAny(a_actor->formID);
    }

    float GetStompAssistSearchDistance(Actor* a_giant) {
        if (!a_giant) {
            return 0.0f;
        }
        constexpr float SEARCH_RADIUS_MULT = 1.6f;
        const float searchRadius = std::max(0.0f, SafeFiniteFloat(Config::Extensions.StompAssist.fSearchRadius, 36.0f));
        return searchRadius * SEARCH_RADIUS_MULT * get_visual_scale(a_giant);
    }

    float GetStompAssistSizeThreshold() {
        return std::max(1.0f, SafeFiniteFloat(Config::Extensions.StompAssist.fSizeThreshold, 3.5f));
    }

    StompAssistResult TryStompAssistTakeover(Actor* a_giant, bool a_right, StompAssistAction a_action, Actor* a_preferredTarget) {
        StompAssistResult result{};
        if (!a_giant || !IsActionEnabled(a_action) || !IsStandingForFootStomp(a_giant) || !CanStartStompAnimation(a_giant)) {
            return result;
        }

        const auto& cfg = Config::Extensions.StompAssist;
        const bool allowPlayer = a_giant->IsPlayerRef() && cfg.bEnable;
        const bool allowAI = !a_giant->IsPlayerRef() && cfg.bAIStompKickFix && a_preferredTarget;
        if (!allowPlayer && !allowAI) {
            return result;
        }

        const auto footPoints = GetFootCoordinates(a_giant, a_right, false);
        if (footPoints.empty()) {
            return result;
        }

        const float giantScale = std::max(0.01f, get_visual_scale(a_giant));
        const NiPoint3 footCenter = ComputeFootAnchorPoint(footPoints, giantScale, 0, 1);
        const float duration = ComputeEffectiveDuration(a_giant);

        if (a_preferredTarget) {
            if (!CanDoDamage(a_giant, a_preferredTarget, false) ||
                DisallowSizeDamage(a_giant, a_preferredTarget) ||
                IsUnavailableTarget(a_giant, a_preferredTarget)) {
                return result;
            }

            if (HoldTargetUnderFoot(a_giant, a_preferredTarget, a_right, duration, 0, 1)) {
                ResetStompAutoAimState(a_giant, a_right);
                result.handled = true;
                result.primaryTarget = a_preferredTarget;
                TriggerStandingKillMoveForAssist(a_giant, result.primaryTarget, a_right, a_action);
            }
            return result;
        }

        const std::size_t maxTargets = cfg.bMultiTarget
            ? std::clamp<std::size_t>(cfg.iMaxTargets, 1, 8)
            : 1;
        auto candidates = CollectTargets(a_giant, footCenter);
        if (candidates.empty()) {
            return result;
        }

        const auto minHeapCompare = [](const StompAssistTarget& a_lhs, const StompAssistTarget& a_rhs) {
            return a_lhs.distance > a_rhs.distance;
        };
        std::make_heap(candidates.begin(), candidates.end(), minHeapCompare);

        std::vector<Actor*> selectedTargets;
        selectedTargets.reserve(maxTargets);
        while (!candidates.empty() && selectedTargets.size() < maxTargets) {
            std::pop_heap(candidates.begin(), candidates.end(), minHeapCompare);
            StompAssistTarget target = std::move(candidates.back());
            candidates.pop_back();

            Actor* tiny = target.handle.get().get();
            if (!tiny) {
                continue;
            }
            selectedTargets.push_back(tiny);
        }

        if (selectedTargets.empty()) {
            return result;
        }

        const std::size_t slotCount = selectedTargets.size();
        for (std::size_t i = 0; i < slotCount; ++i) {
            Actor* tiny = selectedTargets[i];
            if (HoldTargetUnderFoot(a_giant, tiny, a_right, duration, i, slotCount)) {
                if (!result.primaryTarget) {
                    result.primaryTarget = tiny;
                }
                result.handled = true;
            }
        }

        if (result.handled) {
            ResetStompAutoAimState(a_giant, a_right);
            TriggerStandingKillMoveForAssist(a_giant, result.primaryTarget, a_right, a_action);
        }

        return result;
    }

}
