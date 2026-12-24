#include "Extensions/ShrunkAttackImmunity.hpp"

#include "Config/Config.hpp"
#include "Hooks/Util/HookUtil.hpp"
#include "Utils/Actor/ActorBools.hpp"

namespace {

    constexpr float kShrunkAttackerEpsilon = 1e-3f;

    // Minimal subset of ersh1's public PrecisionAPI.h (V1) used solely to register
    // a capture-less PreHitCallback when Precision.dll is present at runtime.
    namespace PrecisionAPI {

        enum class InterfaceVersion : std::uint8_t {
            V1 = 0,
            V2,
            V3,
            V4
        };

        enum class APIResult : std::uint8_t {
            OK = 0,
            AlreadyRegistered,
            NotRegistered
        };

        struct PreHitModifier {
            enum class ModifierType : std::uint8_t {
                Damage = 0,
                Stagger
            };

            enum class ModifierOperation : std::uint8_t {
                Additive = 0,
                Multiplicative
            };

            ModifierType modifierType;
            ModifierOperation modifierOperation;
            float modifierValue;
        };

        struct PreHitCallbackReturn {
            bool bIgnoreHit = false;
            std::vector<PreHitModifier> modifiers;
        };

        struct PrecisionHitData {
            RE::Actor* attacker;
            RE::TESObjectREFR* target;
            RE::hkpRigidBody* hitRigidBody;
            RE::hkpRigidBody* hittingRigidBody;
            RE::NiPoint3 hitPos;
            RE::NiPoint3 separatingNormal;
            RE::NiPoint3 hitPointVelocity;
            RE::hkpShapeKey hitBodyShapeKey;
            RE::hkpShapeKey hittingBodyShapeKey;
        };

        using PreHitCallback = std::function<PreHitCallbackReturn(const PrecisionHitData&)>;

        class IVPrecision1 {
        public:
            virtual APIResult AddPreHitCallback(SKSE::PluginHandle a_myPluginHandle, PreHitCallback&& a_preHitCallback) noexcept = 0;
        };

        using RequestPluginAPI_t = void* (*)(InterfaceVersion);

        IVPrecision1* RequestV1() {
            const HMODULE module = GetModuleHandleA("Precision.dll");
            if (!module) {
                return nullptr;
            }
            const auto requestFn = reinterpret_cast<RequestPluginAPI_t>(GetProcAddress(module, "RequestPluginAPI"));
            if (!requestFn) {
                return nullptr;
            }
            return static_cast<IVPrecision1*>(requestFn(InterfaceVersion::V1));
        }

    }

    bool IsHostileOrDetrimentalEffect(const RE::Effect* a_effect) {
        if (!a_effect) {
            return false;
        }
        if (a_effect->IsHostile()) {
            return true;
        }
        if (const auto* base = a_effect->baseEffect) {
            return base->IsHostile() || base->IsDetrimental();
        }
        return false;
    }

    bool IsHostileOrDetrimentalMagic(RE::Actor* a_attacker, const RE::MagicItem* a_magicItem, const RE::Effect* a_effect) {
        if (IsHostileOrDetrimentalEffect(a_effect)) {
            return true;
        }

        if (a_magicItem) {
            if (a_magicItem->hostileCount > 0 || a_magicItem->IsPoison()) {
                return true;
            }
            if (!a_effect) {
                for (const auto* eff : a_magicItem->effects) {
                    if (IsHostileOrDetrimentalEffect(eff)) {
                        return true;
                    }
                }
            }
        }

        // Catch custom hostile spells/shouts from hostile attackers even if the MGEF forgot kHostile/kDetrimental.
        if (a_attacker) {
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                if (GTS::IsHostile(player, a_attacker) || GTS::IsHostile(a_attacker, player)) {
                    return true;
                }
            }
        }

        return false;
    }

    bool ShouldPlayerIgnoreShrunkHit(RE::Actor* a_aggressor, RE::Projectile* a_projectile) {
        if (!GTS::Ext::IsPlayerImmuneToShrunkAttacksEnabled()) {
            return false;
        }
        RE::Actor* attacker = a_aggressor;
        if (!attacker && a_projectile) {
            attacker = GTS::Ext::ResolveAttackingActor(a_projectile);
        }
        return GTS::Ext::IsShrunkAttacker(attacker);
    }

    bool ShouldPlayerIgnoreShrunkProjectile(RE::Projectile* a_projectile) {
        if (!a_projectile || !GTS::Ext::IsPlayerImmuneToShrunkAttacksEnabled()) {
            return false;
        }
        RE::Actor* attacker = GTS::Ext::ResolveAttackingActor(a_projectile);
        if (!GTS::Ext::IsShrunkAttacker(attacker)) {
            return false;
        }

        const auto& data = a_projectile->GetProjectileRuntimeData();
        if (data.weaponSource || data.ammoSource || data.weaponDamage > 0.0f) {
            return true;
        }
        if (data.spell) {
            return IsHostileOrDetrimentalMagic(attacker, data.spell, nullptr);
        }

        return IsHostileOrDetrimentalMagic(attacker, nullptr, nullptr);
    }

    bool ShouldPlayerIgnoreShrunkMagic(const RE::MagicTarget::AddTargetData& a_data) {
        if (!GTS::Ext::IsPlayerImmuneToShrunkAttacksEnabled()) {
            return false;
        }
        RE::Actor* attacker = GTS::Ext::ResolveAttackingActor(a_data.caster);
        if (!GTS::Ext::IsShrunkAttacker(attacker)) {
            return false;
        }
        return IsHostileOrDetrimentalMagic(attacker, a_data.magicItem, a_data.effect);
    }

    // Actor::HitActor (SE 37673 / AE 38627): entry for vanilla melee, sweep, arrow actor hits, and Precision DealDamage.
    struct ShrunkImmunityActorHit {
        static void thunk(RE::Actor* a_aggressor, RE::TESObjectREFR* a_target, RE::Projectile* a_projectile, bool a_leftHand) {
            if (a_target && a_target->IsPlayerRef() && ShouldPlayerIgnoreShrunkHit(a_aggressor, a_projectile)) {
                return;
            }
            func(a_aggressor, a_target, a_projectile, a_leftHand);
        }

        FUNCTYPE_DETOUR func;
    };

    // Actor::ProcessHit (SE 37633 / AE 38586): processes HitData (damage, hurt sound, blood, stagger, impulse, TESHitEvent).
    // Covers melee, projectiles, beams, cones, explosions, and scripted HitData paths.
    struct ShrunkImmunityProcessHit {
        static void thunk(RE::Actor* a_target, RE::HitData& a_hitData) {
            if (a_target && a_target->IsPlayerRef() && GTS::Ext::IsPlayerImmuneToShrunkAttacksEnabled()) {
                RE::Actor* attacker = a_hitData.aggressor.get().get();
                if (!attacker) {
                    if (auto sourceRef = a_hitData.sourceRef.get()) {
                        attacker = GTS::Ext::ResolveAttackingActor(sourceRef.get());
                    }
                }
                if (GTS::Ext::IsShrunkAttacker(attacker)) {
                    return;
                }
            }
            func(a_target, a_hitData);
        }

        FUNCTYPE_DETOUR func;
    };

    // PlayerCharacter MagicTarget::AddTarget (VTABLE_PlayerCharacter[4], slot 0x01).
    // Blocks hostile/detrimental spells, shouts, dragon breath, enchantments, poisons, cloaks, explosions, and hazards.
    struct ShrunkImmunityPlayerMagicAddTarget {
        static constexpr std::size_t funcIndex = 0x01;

        static bool thunk(RE::MagicTarget* a_this, RE::MagicTarget::AddTargetData& a_targetData) {
            if (ShouldPlayerIgnoreShrunkMagic(a_targetData)) {
                return false;
            }
            return func(a_this, a_targetData);
        }

        FUNCTYPE_VFUNC func;
    };

    // Projectile::AddImpact (vfunc 0xBD): returns RE::Projectile::ImpactData* (CommonLib declares void,
    // but callers inspect RAX and treat nullptr as "no impact"). Prevents impact sounds, arrow sticking,
    // and direct projectile impacts on the player.
    template <int ID>
    struct ShrunkImmunityProjectileAddImpact {
        static constexpr std::size_t funcIndex = 0xBD;

        static RE::Projectile::ImpactData* thunk(
            RE::Projectile* a_this,
            RE::TESObjectREFR* a_ref,
            const RE::NiPoint3& a_targetLoc,
            const RE::NiPoint3& a_velocity,
            RE::hkpCollidable* a_collidable,
            std::int32_t a_arg6,
            std::uint32_t a_arg7
        ) {
            if (a_this && a_ref && a_ref->IsPlayerRef() && ShouldPlayerIgnoreShrunkProjectile(a_this)) {
                a_this->GetProjectileRuntimeData().weaponDamage = 0.0f;
                return nullptr;
            }
            return func(a_this, a_ref, a_targetLoc, a_velocity, a_collidable, a_arg6, a_arg7);
        }

        FUNCTYPE_VFUNC func;
    };

    bool g_precisionCallbackRegistered = false;

}

namespace GTS::Ext {

    bool IsPlayerImmuneToShrunkAttacksEnabled() {
        return Config::Extensions.ShrinkBehavior.bPlayerImmuneToShrunkAttacks;
    }

    bool IsShrunkAttacker(RE::Actor* a_actor) {
        if (!a_actor || a_actor->IsPlayerRef()) {
            return false;
        }
        const float naturalScale = std::max(get_natural_scale(a_actor, true), 0.01f);
        return get_visual_scale(a_actor) < naturalScale - kShrunkAttackerEpsilon;
    }

    RE::Actor* ResolveAttackingActor(RE::TESObjectREFR* a_ref) {
        if (!a_ref) {
            return nullptr;
        }

        switch (a_ref->GetFormType()) {
            case RE::FormType::ActorCharacter:
                return skyrim_cast<RE::Actor*>(a_ref);
            case RE::FormType::ProjectileMissile:
            case RE::FormType::ProjectileArrow:
            case RE::FormType::ProjectileGrenade:
            case RE::FormType::ProjectileBeam:
            case RE::FormType::ProjectileFlame:
            case RE::FormType::ProjectileCone:
            case RE::FormType::ProjectileBarrier: {
                const auto* proj = static_cast<const RE::Projectile*>(a_ref);
                const auto& projData = proj->GetProjectileRuntimeData();
                if (auto shooter = projData.shooter.get()) {
                    if (auto* actor = skyrim_cast<RE::Actor*>(shooter.get())) {
                        return actor;
                    }
                }
                if (projData.actorCause) {
                    if (auto actor = projData.actorCause->actor.get()) {
                        return actor.get();
                    }
                }
                break;
            }
            case RE::FormType::Explosion: {
                const auto* explosion = static_cast<const RE::Explosion*>(a_ref);
                const auto& expData = explosion->GetExplosionRuntimeData();
                if (auto owner = expData.actorOwner.get()) {
                    return owner.get();
                }
                if (expData.actorCause) {
                    if (auto actor = expData.actorCause->actor.get()) {
                        return actor.get();
                    }
                }
                break;
            }
            case RE::FormType::PlacedHazard: {
                const auto* hazard = static_cast<const RE::Hazard*>(a_ref);
                const auto& hazData = hazard->GetHazardRuntimeData();
                if (auto owner = hazData.ownerActor.get()) {
                    return owner.get();
                }
                break;
            }
            default:
                break;
        }

        if (auto* cause = a_ref->GetActorCause()) {
            if (auto actor = cause->actor.get()) {
                return actor.get();
            }
        }

        return nullptr;
    }

    bool ShouldPlayerIgnoreShrunkAttack(RE::Actor* a_attacker) {
        return IsPlayerImmuneToShrunkAttacksEnabled() && IsShrunkAttacker(a_attacker);
    }

    namespace ShrunkAttackImmunity {

        void InstallHooks() {
            logger::info("Installing ShrunkAttackImmunity hooks...");

            Hooks::stl::write_detour<ShrunkImmunityActorHit>(Hooks::RelocationIDEx(37673, 38627, 38627, NULL));
            Hooks::stl::write_detour<ShrunkImmunityProcessHit>(Hooks::RelocationIDEx(37633, 38586, 38586, NULL));

            Hooks::stl::write_vfunc<ShrunkImmunityPlayerMagicAddTarget>(RE::VTABLE_PlayerCharacter[4]);

            Hooks::stl::write_vfunc_unique<ShrunkImmunityProjectileAddImpact, 0>(RE::VTABLE_ArrowProjectile[0]);
            Hooks::stl::write_vfunc_unique<ShrunkImmunityProjectileAddImpact, 1>(RE::VTABLE_MissileProjectile[0]);
            Hooks::stl::write_vfunc_unique<ShrunkImmunityProjectileAddImpact, 2>(RE::VTABLE_FlameProjectile[0]);
            Hooks::stl::write_vfunc_unique<ShrunkImmunityProjectileAddImpact, 3>(RE::VTABLE_BeamProjectile[0]);
            Hooks::stl::write_vfunc_unique<ShrunkImmunityProjectileAddImpact, 4>(RE::VTABLE_ConeProjectile[0]);
            Hooks::stl::write_vfunc_unique<ShrunkImmunityProjectileAddImpact, 5>(RE::VTABLE_BarrierProjectile[0]);
            Hooks::stl::write_vfunc_unique<ShrunkImmunityProjectileAddImpact, 6>(RE::VTABLE_GrenadeProjectile[0]);
        }

        void OnDataLoaded() {
            if (g_precisionCallbackRegistered) {
                return;
            }

            if (auto* api = PrecisionAPI::RequestV1()) {
                const auto res = api->AddPreHitCallback(
                    SKSE::GetPluginHandle(),
                    [](const PrecisionAPI::PrecisionHitData& a_hitData) -> PrecisionAPI::PreHitCallbackReturn {
                        PrecisionAPI::PreHitCallbackReturn ret{};
                        if (a_hitData.target && a_hitData.target->IsPlayerRef() &&
                            ShouldPlayerIgnoreShrunkAttack(a_hitData.attacker)) {
                            ret.bIgnoreHit = true;
                        }
                        return ret;
                    }
                );
                g_precisionCallbackRegistered = (res == PrecisionAPI::APIResult::OK || res == PrecisionAPI::APIResult::AlreadyRegistered);
                logger::info("ShrunkAttackImmunity: Precision PreHitCallback registration result = {}", static_cast<int>(res));
            }
        }

    }

}
