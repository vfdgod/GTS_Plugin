#include "Extensions/ShrinkRecall.hpp"

#include "Config/Config.hpp"
#include "Extensions/SizeLimitRules.hpp"
#include "Extensions/StompAssist.hpp"
#include "Managers/Input/InputManager.hpp"
#include "Managers/MaxSizeManager.hpp"
#include "Utils/Actor/ActorBools.hpp"
#include "Utils/Animation/AnimationVars.hpp"

namespace GTS::Ext::ShrinkRecall {

    namespace {

        constexpr float RECALL_SHRINK_EPSILON = 0.001f;
        constexpr float RECALL_SEARCH_RADIUS_MIN = 0.0f;
        constexpr float RECALL_PAUSE_MIN = 0.0f;
        constexpr float RECALL_PAUSE_MAX = 10.0f;
        constexpr float RECALL_PLAYER_DISTANCE_MIN = 0.0f;
        constexpr float RECALL_ACTOR_SPACING_MIN = 5.0f;
        constexpr float RECALL_AUTO_INTERVAL_MIN = 1.0f;
        constexpr float RECALL_AUTO_INTERVAL_MAX = 600.0f;
        constexpr float RECALL_NOTIFY_INTERVAL_MIN = 1.0f;
        constexpr float RECALL_NOTIFY_INTERVAL_MAX = 600.0f;
        constexpr int RECALL_FRONT_PER_ROW = 5;

        constexpr float RECALL_PROBE_HEIGHT = 36.0f;
        constexpr float RECALL_WALL_PULLBACK = 24.0f;
        constexpr float RECALL_STEP_UP_ALLOWANCE = 96.0f;
        constexpr float RECALL_GROUND_RAY_DOWN = 220.0f;
        constexpr float RECALL_MAX_Z_DELTA = 180.0f;
        constexpr float RECALL_PLAYER_MIDAIR_MAX_DROP = 600.0f;
        constexpr float RECALL_GROUND_Z_CLEARANCE = 2.0f;
        constexpr float RECALL_WALKABLE_NORMAL_MIN_Z = 0.5f;
        constexpr float RECALL_WATER_VALID_MIN_Z = -100000.0f;

        std::atomic<bool> g_pendingRecall{ false };
        std::atomic<bool> g_pendingNotifyEmpty{ true };
        std::atomic<bool> g_pendingNotifySuccess{ true };

        enum class RecallRayMode : std::uint8_t {
            kGround = 0,
            kObstacle,
        };

        struct RecallRayHit {
            float hitFraction = 1.0f;
            const RE::hkpCollidable* rootCollidable = nullptr;
            RE::NiPoint3 normal{ 0.0f, 0.0f, 1.0f };
        };

        class RecallRayCollector final : public RE::hkpClosestRayHitCollector {
        public:
            void AddRayHit(const RE::hkpCdBody& a_body, const RE::hkpShapeRayCastCollectorOutput& a_hitInfo) override {
                const RE::hkpCdBody* body = &a_body;
                while (body && body->parent) {
                    body = body->parent;
                }
                if (!body) {
                    return;
                }

                RecallRayHit hit{};
                hit.hitFraction = a_hitInfo.hitFraction;
                hit.rootCollidable = reinterpret_cast<const RE::hkpCollidable*>(body);
                hit.normal = {
                    a_hitInfo.normal.quad.m128_f32[0],
                    a_hitInfo.normal.quad.m128_f32[1],
                    a_hitInfo.normal.quad.m128_f32[2],
                };
                hits.push_back(hit);
                this->earlyOutHitFraction = 1.0f;
            }

            void ResetCollector() noexcept {
                hits.clear();
                RE::hkpClosestRayHitCollector::Reset();
            }

            std::vector<RecallRayHit> hits;
        };

        bool IsSolidGroundLayer(RE::COL_LAYER a_layer) {
            switch (a_layer) {
                case RE::COL_LAYER::kStatic:
                case RE::COL_LAYER::kAnimStatic:
                case RE::COL_LAYER::kTerrain:
                case RE::COL_LAYER::kGround:
                case RE::COL_LAYER::kStairHelper:
                case RE::COL_LAYER::kCollisionBox:
                case RE::COL_LAYER::kProps:
                case RE::COL_LAYER::kClutterLarge:
                    return true;
                default:
                    return false;
            }
        }

        bool IsSolidObstacleLayer(RE::COL_LAYER a_layer) {
            switch (a_layer) {
                case RE::COL_LAYER::kStatic:
                case RE::COL_LAYER::kAnimStatic:
                case RE::COL_LAYER::kTerrain:
                case RE::COL_LAYER::kGround:
                case RE::COL_LAYER::kCollisionBox:
                case RE::COL_LAYER::kTransparentWall:
                case RE::COL_LAYER::kInvisibleWall:
                case RE::COL_LAYER::kProps:
                case RE::COL_LAYER::kTrees:
                    return true;
                default:
                    return false;
            }
        }

        bool CastRecallRay(
            RE::TESObjectREFR* a_ref,
            const RE::NiPoint3& a_origin,
            const RE::NiPoint3& a_end,
            RecallRayMode a_mode,
            RE::NiPoint3& a_outHitPos,
            RE::NiPoint3& a_outNormal
        ) {
            if (!a_ref) {
                return false;
            }
            auto* cell = a_ref->GetParentCell();
            if (!cell) {
                return false;
            }
            auto* collisionWorld = cell->GetbhkWorld();
            if (!collisionWorld) {
                return false;
            }

            const RE::NiPoint3 worldDelta = a_end - a_origin;
            if (worldDelta.x * worldDelta.x + worldDelta.y * worldDelta.y + worldDelta.z * worldDelta.z <= 1e-4f) {
                return false;
            }

            const RE::NiPoint3 origin = GameUnitToMeter(a_origin);
            const RE::NiPoint3 end = GameUnitToMeter(a_end);
            const RE::NiPoint3 delta = end - origin;

            RecallRayCollector collector;
            collector.ResetCollector();

            std::uint32_t filterInfo = std::to_underlying(RE::COL_LAYER::kLOS);
            if (auto* filter = RE::bhkCollisionFilter::GetSingleton()) {
                filterInfo = (filter->GetNewSystemGroup() << 16) | std::to_underlying(RE::COL_LAYER::kLOS);
            }

            RE::bhkPickData pickData;
            pickData.rayInput.from = origin;
            pickData.rayInput.to = end;
            pickData.ray = delta;
            pickData.rayInput.enableShapeCollectionFilter = false;
            pickData.rayInput.filterInfo = filterInfo;
            pickData.rayHitCollectorA8 = &collector;

            collisionWorld->PickObject(pickData);

            if (collector.hits.empty()) {
                return false;
            }

            std::ranges::sort(collector.hits, [](const RecallRayHit& a_lhs, const RecallRayHit& a_rhs) {
                return a_lhs.hitFraction < a_rhs.hitFraction;
            });

            for (const auto& hit : collector.hits) {
                if (!hit.rootCollidable) {
                    continue;
                }
                const auto layer = static_cast<RE::COL_LAYER>(hit.rootCollidable->broadPhaseHandle.collisionFilterInfo & 0x7F);
                if (a_mode == RecallRayMode::kGround) {
                    if (!IsSolidGroundLayer(layer)) {
                        continue;
                    }
                    if (std::abs(hit.normal.z) < RECALL_WALKABLE_NORMAL_MIN_Z) {
                        continue;
                    }
                } else {
                    if (!IsSolidObstacleLayer(layer)) {
                        continue;
                    }
                }

                a_outHitPos = a_origin + worldDelta * hit.hitFraction;
                a_outNormal = hit.normal;
                return true;
            }

            return false;
        }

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

        float SafeClampFloat(float a_value, float a_default, float a_min, float a_max) {
            return std::isfinite(a_value) ? std::clamp(a_value, a_min, a_max) : a_default;
        }

        float SafeMinFloat(float a_value, float a_default, float a_min) {
            return std::isfinite(a_value) ? std::max(a_value, a_min) : a_default;
        }

        float GetRecallSearchRadius() {
            return SafeMinFloat(Config::Extensions.ShrinkRecall.fSearchRadius, 3000.0f, RECALL_SEARCH_RADIUS_MIN);
        }

        float GetRecallPauseDuration() {
            return SafeClampFloat(Config::Extensions.ShrinkRecall.fPauseDuration, 1.5f, RECALL_PAUSE_MIN, RECALL_PAUSE_MAX);
        }

        float GetRecallPlayerDistance() {
            return SafeMinFloat(Config::Extensions.ShrinkRecall.fPlayerDistance, 170.0f, RECALL_PLAYER_DISTANCE_MIN);
        }

        float GetRecallActorSpacing() {
            return SafeMinFloat(Config::Extensions.ShrinkRecall.fActorSpacing, 110.0f, RECALL_ACTOR_SPACING_MIN);
        }

        float GetRecallAutoInterval() {
            return SafeClampFloat(Config::Extensions.ShrinkRecall.fAutoInterval, 30.0f, RECALL_AUTO_INTERVAL_MIN, RECALL_AUTO_INTERVAL_MAX);
        }

        float GetRecallNotifyInterval() {
            return SafeClampFloat(Config::Extensions.ShrinkRecall.fNotifyInterval, 30.0f, RECALL_NOTIFY_INTERVAL_MIN, RECALL_NOTIFY_INTERVAL_MAX);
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

        bool ShouldRecallActor(Actor* a_actor, const NiPoint3& a_playerPosition, double a_searchRadiusSquared, bool a_useCustomTargets) {
            if (!a_actor || a_actor->IsPlayerRef()) {
                return false;
            }
            if (a_actor->IsDead() || !a_actor->Is3DLoaded()) {
                return false;
            }
            if (a_actor->IsOnMount() || a_actor->IsInKillMove() || GTS::IsinRagdollState(a_actor)) {
                return false;
            }
            if (const auto* state = a_actor->AsActorState()) {
                if (state->IsFlying() || state->IsSwimming() || state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
                    return false;
                }
            }

            const NiPoint3 distance = a_actor->GetPosition() - a_playerPosition;
            const double dx = static_cast<double>(distance.x);
            const double dy = static_cast<double>(distance.y);
            const double dz = static_cast<double>(distance.z);
            if (dx * dx + dy * dy + dz * dz > a_searchRadiusSquared) {
                return false;
            }

            if (auto transient = Transient::GetActorData(a_actor)) {
                if (transient->BeingHeld || transient->BetweenBreasts || transient->AboutToBeEaten || transient->ReattachingTiny) {
                    return false;
                }
            }

            if (Ext::IsStompAssistActive(a_actor) ||
                IsBetweenBreasts(a_actor) ||
                AnimationVars::Tiny::IsBeingGrinded(a_actor) ||
                AnimationVars::Tiny::IsBeingHugged(a_actor) ||
                AnimationVars::Tiny::IsInThighs(a_actor) ||
                AnimationVars::Tiny::IsUnderButt(a_actor)) {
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
            const double searchRadius = static_cast<double>(a_searchRadius);
            const double searchRadiusSquared = searchRadius * searchRadius;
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

        bool FindPlayerGroundBaseline(Actor* a_player, RE::NiPoint3& a_outBasePos) {
            const RE::NiPoint3 playerPos = a_player->GetPosition();
            a_outBasePos = playerPos;

            RE::NiPoint3 hitPos{};
            RE::NiPoint3 hitNorm{};
            const RE::NiPoint3 start{ playerPos.x, playerPos.y, playerPos.z + RECALL_PROBE_HEIGHT };
            const RE::NiPoint3 end{ playerPos.x, playerPos.y, playerPos.z - RECALL_PLAYER_MIDAIR_MAX_DROP };
            const bool hitGround = CastRecallRay(a_player, start, end, RecallRayMode::kGround, hitPos, hitNorm);

            if (!a_player->IsInMidair()) {
                if (hitGround && std::abs(hitPos.z - playerPos.z) <= 48.0f) {
                    a_outBasePos.z = hitPos.z;
                }
                return true;
            }

            if (hitGround) {
                a_outBasePos.z = hitPos.z;
                return true;
            }

            if (auto* cell = a_player->GetParentCell(); cell && !cell->IsInteriorCell()) {
                if (auto* tes = RE::TES::GetSingleton()) {
                    float landZ = 0.0f;
                    if (tes->GetLandHeight(playerPos, landZ) &&
                        landZ <= playerPos.z + 48.0f &&
                        (playerPos.z - landZ) <= RECALL_PLAYER_MIDAIR_MAX_DROP) {
                        a_outBasePos.z = landZ;
                        return true;
                    }
                }
            }

            return false;
        }

        bool TryResolveSafeSpot(
            Actor* a_player,
            Actor* a_actor,
            const RE::NiPoint3& a_basePos,
            const RE::NiPoint3& a_planarOffset,
            bool a_playerInWater,
            RE::NiPoint3& a_outDest
        ) {
            float candX = a_basePos.x + a_planarOffset.x;
            float candY = a_basePos.y + a_planarOffset.y;

            const float dx = candX - a_basePos.x;
            const float dy = candY - a_basePos.y;
            const float horizDist = std::hypot(dx, dy);

            // Step 1: Horizontal obstacle probe from player torso height so targets never embed into walls or hillsides.
            if (horizDist > 8.0f) {
                const RE::NiPoint3 hStart{ a_basePos.x, a_basePos.y, a_basePos.z + RECALL_PROBE_HEIGHT };
                const RE::NiPoint3 hEnd{ candX, candY, a_basePos.z + RECALL_PROBE_HEIGHT };
                RE::NiPoint3 wallHit{};
                RE::NiPoint3 wallNorm{};
                if (CastRecallRay(a_player, hStart, hEnd, RecallRayMode::kObstacle, wallHit, wallNorm)) {
                    const float hitDist = std::hypot(wallHit.x - a_basePos.x, wallHit.y - a_basePos.y);
                    const float safeDist = hitDist - RECALL_WALL_PULLBACK;
                    if (safeDist < 12.0f) {
                        return false;
                    }
                    const float invDist = 1.0f / horizDist;
                    candX = a_basePos.x + dx * invDist * safeDist;
                    candY = a_basePos.y + dy * invDist * safeDist;
                }
            }

            // Step 2: Ceiling cap above the candidate XY so indoor downward rays start below the ceiling, not on the roof.
            float downStartZ = a_basePos.z + RECALL_STEP_UP_ALLOWANCE;
            {
                const RE::NiPoint3 cStart{ candX, candY, a_basePos.z + RECALL_PROBE_HEIGHT };
                const RE::NiPoint3 cEnd{ candX, candY, a_basePos.z + RECALL_STEP_UP_ALLOWANCE };
                RE::NiPoint3 ceilHit{};
                RE::NiPoint3 ceilNorm{};
                if (CastRecallRay(a_player, cStart, cEnd, RecallRayMode::kObstacle, ceilHit, ceilNorm)) {
                    downStartZ = std::max(a_basePos.z + RECALL_PROBE_HEIGHT, ceilHit.z - 8.0f);
                }
            }

            // Step 3: Downward walkable-ground raycast (with exterior land height fallback).
            float groundZ = 0.0f;
            bool hasGround = false;
            {
                const RE::NiPoint3 gStart{ candX, candY, downStartZ };
                const RE::NiPoint3 gEnd{ candX, candY, a_basePos.z - RECALL_GROUND_RAY_DOWN };
                RE::NiPoint3 groundHit{};
                RE::NiPoint3 groundNorm{};
                if (CastRecallRay(a_player, gStart, gEnd, RecallRayMode::kGround, groundHit, groundNorm)) {
                    groundZ = groundHit.z;
                    hasGround = true;
                }
            }

            auto* cell = a_player->GetParentCell();
            if (!hasGround && cell && !cell->IsInteriorCell()) {
                if (auto* tes = RE::TES::GetSingleton()) {
                    float landZ = 0.0f;
                    if (tes->GetLandHeight({ candX, candY, a_basePos.z }, landZ) &&
                        landZ <= downStartZ &&
                        std::abs(landZ - a_basePos.z) <= RECALL_MAX_Z_DELTA) {
                        groundZ = landZ;
                        hasGround = true;
                    }
                }
            }

            if (!hasGround) {
                return false;
            }

            // Step 4: Reject excessive vertical drops/climbs, underwater spots (unless player swims), and cramped crevices.
            if (std::abs(groundZ - a_basePos.z) > RECALL_MAX_Z_DELTA) {
                return false;
            }

            if (!a_playerInWater && cell) {
                if (auto* tes = RE::TES::GetSingleton()) {
                    const float waterZ = tes->GetWaterHeight({ candX, candY, groundZ }, cell);
                    if (std::isfinite(waterZ) && waterZ > RECALL_WATER_VALID_MIN_Z && waterZ > groundZ + 12.0f) {
                        return false;
                    }
                }
            }

            const float neededHeadroom = std::clamp(48.0f * get_visual_scale(a_actor), 14.0f, 64.0f);
            {
                const RE::NiPoint3 hStart{ candX, candY, groundZ + 4.0f };
                const RE::NiPoint3 hEnd{ candX, candY, groundZ + 4.0f + neededHeadroom };
                RE::NiPoint3 headHit{};
                RE::NiPoint3 headNorm{};
                if (CastRecallRay(a_player, hStart, hEnd, RecallRayMode::kObstacle, headHit, headNorm)) {
                    if ((headHit.z - groundZ) < std::max(12.0f, neededHeadroom * 0.6f)) {
                        return false;
                    }
                }
            }

            a_outDest = { candX, candY, groundZ + RECALL_GROUND_Z_CLEARANCE };
            return true;
        }

        RE::NiPoint3 ResolveActorRecallDestination(
            Actor* a_player,
            Actor* a_actor,
            std::size_t a_index,
            LShrinkRecallPlacement_t a_placement,
            const RE::NiPoint3& a_basePos,
            const RE::NiPoint3& a_forward,
            const RE::NiPoint3& a_right,
            bool a_playerInWater
        ) {
            const RE::NiPoint3 desiredOffset = GetRecallPlacementOffset(a_index, a_placement, a_forward, a_right);
            RE::NiPoint3 resolved{};

            // Try desired slot, then pull closer along the same direction.
            constexpr float DistanceScales[] = { 1.0f, 0.6f, 0.35f };
            for (float scale : DistanceScales) {
                if (TryResolveSafeSpot(a_player, a_actor, a_basePos, desiredOffset * scale, a_playerInWater, resolved)) {
                    return resolved;
                }
            }

            // Try rotated fallback rings close to the player so targets never drop off cliffs or clip into walls.
            const float closeRadius = std::clamp(GetRecallPlayerDistance() * 0.5f, 32.0f, 96.0f);
            const float fallbackRadii[] = { closeRadius, 32.0f };
            constexpr int FallbackAngles = 8;
            for (float radius : fallbackRadii) {
                for (int step = 0; step < FallbackAngles; ++step) {
                    const float angle = (2.0f * std::numbers::pi_v<float> * static_cast<float>((step + static_cast<int>(a_index)) % FallbackAngles)) / static_cast<float>(FallbackAngles);
                    const RE::NiPoint3 offset = a_forward * (std::cos(angle) * radius) + a_right * (std::sin(angle) * radius);
                    if (TryResolveSafeSpot(a_player, a_actor, a_basePos, offset, a_playerInWater, resolved)) {
                        return resolved;
                    }
                }
            }

            // Guaranteed safe fallback right beside the player's verified ground point.
            const float jitterAngle = static_cast<float>(a_index) * 2.3999632f;
            return {
                a_basePos.x + std::cos(jitterAngle) * 14.0f,
                a_basePos.y + std::sin(jitterAngle) * 14.0f,
                a_basePos.z + RECALL_GROUND_Z_CLEARANCE,
            };
        }

        void ResetActorPhysicsAndPlace(Actor* a_actor, const RE::NiPoint3& a_destination) {
            const RE::hkVector4 zeroVec(0.0f);
            if (auto* charcont = a_actor->GetCharController()) {
                charcont->SetLinearVelocityImpl(zeroVec);
            }

            a_actor->SetPosition(a_destination, true);

            if (auto* charcont = a_actor->GetCharController()) {
                charcont->SetLinearVelocityImpl(zeroVec);
                charcont->outVelocity = zeroVec;
                charcont->initialVelocity = zeroVec;
                charcont->velocityMod = zeroVec;
                charcont->pushDelta = zeroVec;
                charcont->velocityTime = 0.0f;
                charcont->fallTime = 0.0f;
                charcont->fallStartHeight = a_destination.z;
                charcont->flags.reset(RE::CHARACTER_FLAGS::kJumping);
                charcont->flags.reset(RE::CHARACTER_FLAGS::kFollowRagdoll);
                charcont->flags.reset(RE::CHARACTER_FLAGS::kSwimAtWaterSurface);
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

        bool MoveRecallActors(Actor* a_player, std::vector<Actor*>& a_recalledActors, float a_pauseDuration) {
            RE::NiPoint3 basePos{};
            if (!FindPlayerGroundBaseline(a_player, basePos)) {
                return false;
            }

            const auto placement = GetRecallPlacementMode();
            const RE::NiPoint3 forward = GetPlayerForwardVector(a_player);
            const RE::NiPoint3 right = GetPlayerRightVector(a_player);
            const bool playerInWater = a_player->AsActorState() && a_player->AsActorState()->IsSwimming();

            std::ranges::sort(a_recalledActors, [&](Actor* a_lhs, Actor* a_rhs) {
                return a_lhs->GetPosition().GetDistance(basePos) < a_rhs->GetPosition().GetDistance(basePos);
            });

            for (std::size_t index = 0; index < a_recalledActors.size(); ++index) {
                Actor* actor = a_recalledActors[index];
                const RE::NiPoint3 destination = ResolveActorRecallDestination(
                    a_player,
                    actor,
                    index,
                    placement,
                    basePos,
                    forward,
                    right,
                    playerInWater
                );
                ResetActorPhysicsAndPlace(actor, destination);
                StartRecallPause(actor, a_pauseDuration);
            }
            return true;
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
            Ext::InvalidateSizeLimitRulesCache();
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

    void Reset() {
        g_pendingRecall.store(false, std::memory_order_release);
        g_pendingNotifyEmpty.store(true, std::memory_order_relaxed);
        g_pendingNotifySuccess.store(true, std::memory_order_relaxed);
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

        if (!MoveRecallActors(player, recalledActors, pauseDuration)) {
            if (a_notifyEmpty) {
                Notify("当前处于高空，无法确定安全地面落点");
            }
            return 0;
        }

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
                if (Actor* player = PlayerCharacter::GetSingleton(); player && !player->IsInMidair()) {
                    RecallNow(false, false);
                }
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

    float GetSearchRadius() {
        return GetRecallSearchRadius();
    }

    float GetPlayerDistance() {
        return GetRecallPlayerDistance();
    }

    float GetActorSpacing() {
        return GetRecallActorSpacing();
    }

    LShrinkRecallPlacement_t GetPlacementMode() {
        return GetRecallPlacementMode();
    }

    RE::NiPoint3 ComputePlacementOffset(
        std::size_t a_index,
        LShrinkRecallPlacement_t a_placement,
        const RE::NiPoint3& a_forward,
        const RE::NiPoint3& a_right
    ) {
        return GetRecallPlacementOffset(a_index, a_placement, a_forward, a_right);
    }

}
