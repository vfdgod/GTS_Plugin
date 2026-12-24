#include "Extensions/StompAssist.hpp"

#include "Config/Config.hpp"
#include "Data/Transient.hpp"
#include "Managers/Animation/Utils/AnimationUtils.hpp"
#include "Managers/Animation/Utils/AttachPoint.hpp"
#include "Scale/ScaleUtils.hpp"
#include "Utils/Actions/ActionUtils.hpp"
#include "Utils/Actor/ActorBools.hpp"
#include "Utils/Actor/AV.hpp"
#include "Utils/Actor/FindActor.hpp"
#include "Utils/Animation/AnimationVars.hpp"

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
            float distance = 0.0f;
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

        NiPoint3 GetAssistPosition(Actor* a_giant, Actor* a_tiny, bool a_right) {
            NiPoint3 coordinates = AttachToUnderFoot(a_giant, a_tiny, a_right);
            if (coordinates != NiPoint3(0.0f, 0.0f, 0.0f)) {
                return coordinates;
            }

            const auto footPoints = GetFootCoordinates(a_giant, a_right, false);
            if (footPoints.empty()) {
                return NiPoint3(0.0f, 0.0f, 0.0f);
            }

            coordinates = footPoints.front();
            coordinates.z = CastRayDownwards(a_tiny).z;
            return coordinates;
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

        bool IsUnavailableTarget(Actor* a_giant, Actor* a_tiny) {
            const auto transient = Transient::GetActorData(a_tiny);
            return (
                a_tiny->IsDead() ||
                GetAV(a_tiny, ActorValue::kHealth) <= 0.0f ||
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

        float SafeFiniteFloat(float a_value, float a_default) {
            return std::isfinite(a_value) ? a_value : a_default;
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

                if (!CanDoDamage(a_giant, tiny, false) || IsUnavailableTarget(a_giant, tiny)) {
                    continue;
                }

                const NiPoint3 footDelta = actorPosition - a_footPosition;
                const float footDistanceSquared = footDelta.x * footDelta.x + footDelta.y * footDelta.y + footDelta.z * footDelta.z;
                targets.push_back({
                    .handle = tiny->CreateRefHandle(),
                    .distance = footDistanceSquared,
                });
            }

            return targets;
        }

        bool HoldTargetUnderFoot(Actor* a_giant, Actor* a_tiny, bool a_right, float a_duration) {
            const NiPoint3 initialPosition = GetAssistPosition(a_giant, a_tiny, a_right);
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
                if (!giantRef || !tinyRef || tinyRef->IsDead()) {
                    ClearAssisted(tinyFormID, assistToken);
                    return false;
                }

                if (Time::WorldTimeElapsed() - startTime > a_duration || !CanDoDamage(giantRef, tinyRef, false)) {
                    ClearAssisted(tinyFormID, assistToken);
                    return false;
                }

                const NiPoint3 coordinates = GetAssistPosition(giantRef, tinyRef, a_right);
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

    void TryStompAssist(Actor* a_giant, bool a_right, StompAssistAction a_action, Actor* a_preferredTarget) {
        if (!a_giant || !IsActionEnabled(a_action)) {
            return;
        }

        const auto& cfg = Config::Extensions.StompAssist;
        const bool allowPlayer = a_giant->IsPlayerRef() && cfg.bEnable;
        const bool allowAI = !a_giant->IsPlayerRef() && cfg.bAIStompKickFix && a_preferredTarget;
        if (!allowPlayer && !allowAI) {
            return;
        }

        const auto footPoints = GetFootCoordinates(a_giant, a_right, false);
        if (footPoints.empty()) {
            return;
        }

        const float duration = std::clamp(SafeFiniteFloat(cfg.fDuration, 1.0f), 0.2f, 2.0f);

        if (a_preferredTarget) {
            const auto transient = Transient::GetActorData(a_preferredTarget);
            const bool blockedState =
                IsAssistedByOther(a_preferredTarget->formID, a_giant->formID) ||
                IsBeingHeld(a_giant, a_preferredTarget) ||
                (transient && transient->AboutToBeEaten) ||
                IsBetweenBreasts(a_preferredTarget) ||
                AnimationVars::Tiny::IsBeingGrinded(a_preferredTarget) ||
                AnimationVars::Tiny::IsBeingHugged(a_preferredTarget) ||
                AnimationVars::Tiny::IsInThighs(a_preferredTarget) ||
                AnimationVars::Tiny::IsUnderButt(a_preferredTarget);
            if (blockedState) {
                return;
            }

            HoldTargetUnderFoot(a_giant, a_preferredTarget, a_right, duration);
            return;
        }

        const std::size_t maxTargets = cfg.bMultiTarget
            ? std::clamp<std::size_t>(cfg.iMaxTargets, 1, 8)
            : 1;
        auto targets = CollectTargets(a_giant, footPoints.front());
        if (targets.empty()) {
            return;
        }

        const auto minHeapCompare = [](const StompAssistTarget& a_lhs, const StompAssistTarget& a_rhs) {
            return a_lhs.distance > a_rhs.distance;
        };
        std::make_heap(targets.begin(), targets.end(), minHeapCompare);

        std::size_t attached = 0;
        while (!targets.empty() && attached < maxTargets) {
            std::pop_heap(targets.begin(), targets.end(), minHeapCompare);
            StompAssistTarget target = std::move(targets.back());
            targets.pop_back();

            Actor* tiny = target.handle.get().get();
            if (!tiny) {
                continue;
            }

            if (HoldTargetUnderFoot(a_giant, tiny, a_right, duration)) {
                attached += 1;
            }
        }
    }

}
