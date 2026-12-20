#include "Extensions/ShrinkRecall.hpp"

#include "Config/Config.hpp"
#include "Extensions/SizeLimitRules.hpp"
#include "Extensions/StompAssist.hpp"
#include "Managers/Input/InputManager.hpp"
#include "Managers/MaxSizeManager.hpp"

namespace GTS::Ext::ShrinkRecall {

    namespace {

        constexpr float RECALL_SHRINK_EPSILON = 0.001f;
        constexpr float RECALL_SEARCH_RADIUS_MIN = 250.0f;
        constexpr float RECALL_SEARCH_RADIUS_MAX = 20000.0f;
        constexpr float RECALL_PAUSE_MIN = 0.0f;
        constexpr float RECALL_PAUSE_MAX = 10.0f;
        constexpr float RECALL_PLAYER_DISTANCE_MIN = 25.0f;
        constexpr float RECALL_PLAYER_DISTANCE_MAX = 2000.0f;
        constexpr float RECALL_ACTOR_SPACING_MIN = 40.0f;
        constexpr float RECALL_ACTOR_SPACING_MAX = 1000.0f;
        constexpr float RECALL_AUTO_INTERVAL_MIN = 1.0f;
        constexpr float RECALL_AUTO_INTERVAL_MAX = 600.0f;
        constexpr float RECALL_NOTIFY_INTERVAL_MIN = 1.0f;
        constexpr float RECALL_NOTIFY_INTERVAL_MAX = 600.0f;
        constexpr int RECALL_FRONT_PER_ROW = 5;

        std::atomic<bool> g_pendingRecall{ false };
        std::atomic<bool> g_pendingNotifyEmpty{ true };
        std::atomic<bool> g_pendingNotifySuccess{ true };

        template <class Enum>
        bool TryParseEnumString(const std::string& a_value, Enum& a_out) {
            if (auto parsed = magic_enum::enum_cast<Enum>(a_value); parsed.has_value()) {
                a_out = *parsed;
                return true;
            }
            return false;
        }

        LShrinkRecallFilterMode_t GetRecallFilterMode() {
            LShrinkRecallFilterMode_t mode = LShrinkRecallFilterMode_t::kAllShrunken;
            TryParseEnumString(Config::Extensions.ShrinkRecall.sFilterMode, mode);
            return mode;
        }

        LShrinkRecallPlacement_t GetRecallPlacementMode() {
            LShrinkRecallPlacement_t mode = LShrinkRecallPlacement_t::kRing;
            TryParseEnumString(Config::Extensions.ShrinkRecall.sPlacement, mode);
            return mode;
        }

        float GetRecallSearchRadius() {
            return std::clamp(Config::Extensions.ShrinkRecall.fSearchRadius, RECALL_SEARCH_RADIUS_MIN, RECALL_SEARCH_RADIUS_MAX);
        }

        float GetRecallPauseDuration() {
            return std::clamp(Config::Extensions.ShrinkRecall.fPauseDuration, RECALL_PAUSE_MIN, RECALL_PAUSE_MAX);
        }

        float GetRecallPlayerDistance() {
            return std::clamp(Config::Extensions.ShrinkRecall.fPlayerDistance, RECALL_PLAYER_DISTANCE_MIN, RECALL_PLAYER_DISTANCE_MAX);
        }

        float GetRecallActorSpacing() {
            return std::clamp(Config::Extensions.ShrinkRecall.fActorSpacing, RECALL_ACTOR_SPACING_MIN, RECALL_ACTOR_SPACING_MAX);
        }

        float GetRecallAutoInterval() {
            return std::clamp(Config::Extensions.ShrinkRecall.fAutoInterval, RECALL_AUTO_INTERVAL_MIN, RECALL_AUTO_INTERVAL_MAX);
        }

        float GetRecallNotifyInterval() {
            return std::clamp(Config::Extensions.ShrinkRecall.fNotifyInterval, RECALL_NOTIFY_INTERVAL_MIN, RECALL_NOTIFY_INTERVAL_MAX);
        }

        bool IsShrunkenActor(Actor* a_actor) {
            if (!a_actor) {
                return false;
            }
            const float naturalScale = get_natural_scale(a_actor, true);
            const float currentScale = get_visual_scale(a_actor);
            return currentScale < naturalScale - RECALL_SHRINK_EPSILON;
        }

        bool MatchesRecallCustomTargets(Actor* a_actor) {
            for (const auto& targetName : Config::Extensions.ShrinkRecall.Targets) {
                LSizeLimitRuleTarget_t target = LSizeLimitRuleTarget_t::kHumanoidNPC;
                if (!TryParseEnumString(targetName, target) || target == LSizeLimitRuleTarget_t::kPlayer) {
                    continue;
                }
                if (ActorMatchesSizeLimitRuleTarget(a_actor, target)) {
                    return true;
                }
            }
            return false;
        }

        bool ShouldRecallActor(Actor* a_actor, const NiPoint3& a_playerPosition, float a_searchRadiusSquared, bool a_useCustomTargets) {
            if (!a_actor || a_actor->IsPlayerRef()) {
                return false;
            }
            if (a_actor->IsDead() || !a_actor->Is3DLoaded()) {
                return false;
            }

            const NiPoint3 distance = a_actor->GetPosition() - a_playerPosition;
            if (distance.x * distance.x + distance.y * distance.y + distance.z * distance.z > a_searchRadiusSquared) {
                return false;
            }

            if (auto transient = Transient::GetActorData(a_actor)) {
                if (transient->BeingHeld || transient->BetweenBreasts || transient->AboutToBeEaten || transient->ReattachingTiny) {
                    return false;
                }
            }

            if (Ext::IsStompAssistActive(a_actor)) {
                return false;
            }
            if (AnimationVars::General::IsGTSBusy(a_actor) || AnimationVars::General::IsTransitioning(a_actor)) {
                return false;
            }
            if (!IsShrunkenActor(a_actor)) {
                return false;
            }

            if (a_useCustomTargets) {
                return MatchesRecallCustomTargets(a_actor);
            }

            return true;
        }

        RE::NiPoint3 GetPlayerForwardVector(Actor* a_player) {
            RE::NiPoint3 forwardVector{ 0.0f, 1.0f, 0.0f };
            RE::NiPoint3 forward = RotateAngleAxis(forwardVector, -a_player->data.angle.z, { 0.0f, 0.0f, 1.0f });
            const float length = forward.Length();
            if (length <= 0.0001f) {
                return RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
            }
            return forward / length;
        }

        RE::NiPoint3 GetPlayerRightVector(Actor* a_player) {
            RE::NiPoint3 rightVector{ 1.0f, 0.0f, 0.0f };
            RE::NiPoint3 right = RotateAngleAxis(rightVector, -a_player->data.angle.z, { 0.0f, 0.0f, 1.0f });
            const float length = right.Length();
            if (length <= 0.0001f) {
                return RE::NiPoint3{ 1.0f, 0.0f, 0.0f };
            }
            return right / length;
        }

        std::vector<Actor*> CollectRecallActors(Actor* a_player, float a_searchRadius) {
            std::vector<Actor*> recalledActors;
            recalledActors.reserve(16);
            const NiPoint3 playerPosition = a_player->GetPosition();
            const float searchRadiusSquared = a_searchRadius * a_searchRadius;
            const bool useCustomTargets = GetRecallFilterMode() == LShrinkRecallFilterMode_t::kCustomTargets;

            for (auto actor : find_actors()) {
                if (!ShouldRecallActor(actor, playerPosition, searchRadiusSquared, useCustomTargets)) {
                    continue;
                }
                recalledActors.push_back(actor);
            }

            return recalledActors;
        }

        RE::NiPoint3 GetRecallPlacementOffset(std::size_t a_index, LShrinkRecallPlacement_t a_placement, const RE::NiPoint3& a_forward, const RE::NiPoint3& a_right) {
            const float playerDistance = GetRecallPlayerDistance();
            const float actorSpacing = GetRecallActorSpacing();

            if (a_placement == LShrinkRecallPlacement_t::kFront) {
                const int row = static_cast<int>(a_index) / RECALL_FRONT_PER_ROW;
                const int column = static_cast<int>(a_index) % RECALL_FRONT_PER_ROW;
                const float centeredColumn = static_cast<float>(column) - (static_cast<float>(RECALL_FRONT_PER_ROW - 1) * 0.5f);

                return a_forward * (playerDistance + row * actorSpacing) +
                    a_right * (centeredColumn * actorSpacing);
            }

            std::size_t remaining = a_index;
            int layer = 0;
            while (true) {
                const float radius = playerDistance + layer * actorSpacing;
                const int capacity = std::max(6, static_cast<int>(std::floor((2.0f * std::numbers::pi_v<float> * radius) / actorSpacing)));
                if (remaining < static_cast<std::size_t>(capacity)) {
                    const float angle = (2.0f * std::numbers::pi_v<float> * static_cast<float>(remaining)) / static_cast<float>(capacity);
                    return a_forward * (std::cos(angle) * radius) + a_right * (std::sin(angle) * radius);
                }

                remaining -= static_cast<std::size_t>(capacity);
                layer += 1;
            }
        }

        void StartRecallPause(Actor* a_actor, float a_duration) {
            if (!a_actor || a_duration <= RECALL_PAUSE_MIN) {
                return;
            }

            if (auto transient = Transient::GetActorData(a_actor)) {
                transient->RecallPauseTimer.UpdateDelta(a_duration);
                transient->RecallPauseTimer.ResetGate();
            }
        }

        void MoveRecallActors(Actor* a_player, std::vector<Actor*>& a_recalledActors, float a_pauseDuration) {
            const auto placement = GetRecallPlacementMode();
            const RE::NiPoint3 playerPos = a_player->GetPosition();
            const RE::NiPoint3 forward = GetPlayerForwardVector(a_player);
            const RE::NiPoint3 right = GetPlayerRightVector(a_player);

            std::ranges::sort(a_recalledActors, [&](Actor* a_lhs, Actor* a_rhs) {
                return a_lhs->GetPosition().GetDistance(playerPos) < a_rhs->GetPosition().GetDistance(playerPos);
            });

            for (std::size_t index = 0; index < a_recalledActors.size(); ++index) {
                Actor* actor = a_recalledActors[index];
                RE::NiPoint3 destination = playerPos + GetRecallPlacementOffset(index, placement, forward, right);
                destination.z = playerPos.z + 2.0f;
                if (auto* charcont = actor->GetCharController()) {
                    charcont->SetLinearVelocityImpl(0.0f);
                }
                actor->SetPosition(destination, true);
                StartRecallPause(actor, a_pauseDuration);
            }
        }

        void NotifyNearbyShrunkenActors() {
            Actor* player = PlayerCharacter::GetSingleton();
            if (!player) {
                return;
            }

            const std::size_t count = CollectRecallActors(player, GetRecallSearchRadius()).size();
            if (count > 0) {
                Notify("附近有 {} 个符合条件的缩小目标", count);
            }
        }

        bool RecallShrunkenActorsCondition() {
            auto target = PlayerCharacter::GetSingleton();
            if (!target) {
                return false;
            }
            if (!CanDoActionBasedOnQuestProgress(target, QuestAnimationType::kOthers)) {
                return false;
            }
            if (AnimationVars::General::IsGTSBusy(target) || AnimationVars::General::IsTransitioning(target)) {
                return false;
            }
            return true;
        }

        bool ToggleSizeLimitRulesCondition() {
            return PlayerCharacter::GetSingleton() && !Config::Balance.bBalanceMode;
        }

        void RecallShrunkenActorsEvent(const ManagedInputEvent&) {
            RequestRecall(true, true);
        }

        void ToggleSizeLimitRulesEvent(const ManagedInputEvent&) {
            Config::Extensions.SizeLimit.bEnabled ^= true;
            Notify("体型上限规则：{}", Config::Extensions.SizeLimit.bEnabled ? "已启用" : "已禁用");

            for (auto actor : find_actors()) {
                if (!actor) {
                    continue;
                }
                UpdateMaxScale(actor);
            }

            if (!Config::SaveSettings()) {
                logger::warn("Failed to save settings after ToggleSizeLimitRules");
            }
        }

    }

    void RequestRecall(bool a_notifyEmpty, bool a_notifySuccess) {
        g_pendingNotifyEmpty.store(a_notifyEmpty, std::memory_order_relaxed);
        g_pendingNotifySuccess.store(a_notifySuccess, std::memory_order_relaxed);
        g_pendingRecall.store(true, std::memory_order_release);
    }

    bool HasPendingRecall() {
        return g_pendingRecall.load(std::memory_order_acquire);
    }

    std::size_t RecallNow(bool a_notifyEmpty, bool a_notifySuccess) {
        Actor* player = PlayerCharacter::GetSingleton();
        if (!player) {
            return 0;
        }

        const float searchRadius = GetRecallSearchRadius();
        const float pauseDuration = GetRecallPauseDuration();
        std::vector<Actor*> recalledActors = CollectRecallActors(player, searchRadius);

        if (recalledActors.empty()) {
            if (a_notifyEmpty) {
                Notify("附近没有符合条件的缩小目标");
            }
            return 0;
        }

        MoveRecallActors(player, recalledActors, pauseDuration);

        if (a_notifySuccess) {
            if (pauseDuration > RECALL_PAUSE_MIN) {
                Notify("已移动 {} 个缩小目标，并停步 {:.1f} 秒", recalledActors.size(), pauseDuration);
            } else {
                Notify("已移动 {} 个缩小目标", recalledActors.size());
            }
        }

        return recalledActors.size();
    }

    void Update() {
        if (g_pendingRecall.exchange(false, std::memory_order_acq_rel)) {
            const bool notifyEmpty = g_pendingNotifyEmpty.load(std::memory_order_relaxed);
            const bool notifySuccess = g_pendingNotifySuccess.load(std::memory_order_relaxed);
            RecallNow(notifyEmpty, notifySuccess);
        }

        const auto& cfg = Config::Extensions.ShrinkRecall;
        if (!cfg.bAuto && !cfg.bNotifyNearby) {
            return;
        }

        if (!RecallShrunkenActorsCondition()) {
            return;
        }

        static Timer autoRecallTimer = Timer(0.0);
        static Timer nearbyNotifyTimer = Timer(0.0);

        if (cfg.bAuto) {
            autoRecallTimer.UpdateDelta(GetRecallAutoInterval());
            if (autoRecallTimer.ShouldRunFrame()) {
                RecallNow(false, false);
            }
        }

        if (cfg.bNotifyNearby) {
            nearbyNotifyTimer.UpdateDelta(GetRecallNotifyInterval());
            if (nearbyNotifyTimer.ShouldRunFrame()) {
                NotifyNearbyShrunkenActors();
            }
        }
    }

    void RegisterEvents() {
        InputManager::RegisterInputEvent("RecallShrunkenActors", RecallShrunkenActorsEvent, RecallShrunkenActorsCondition);
        InputManager::RegisterInputEvent("ToggleSizeLimitRules", ToggleSizeLimitRulesEvent, ToggleSizeLimitRulesCondition);
    }

}
