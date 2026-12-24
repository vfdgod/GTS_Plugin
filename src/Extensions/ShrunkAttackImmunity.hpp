#pragma once

namespace GTS::Ext {

    bool IsPlayerImmuneToShrunkAttacksEnabled();
    bool IsShrunkAttacker(RE::Actor* a_actor);
    RE::Actor* ResolveAttackingActor(RE::TESObjectREFR* a_ref);
    bool ShouldPlayerIgnoreShrunkAttack(RE::Actor* a_attacker);

    namespace ShrunkAttackImmunity {
        void InstallHooks();
        void OnDataLoaded();
    }

}
