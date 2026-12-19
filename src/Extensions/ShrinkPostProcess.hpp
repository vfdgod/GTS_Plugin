#pragma once

namespace GTS::Ext {

    bool IsInstantShrinkMode();
    void SnapVisualScaleToTargetIfShrinking(PersistentActorData* a_actorData, bool a_isShrinking);

    bool ShouldBlockShrunkAttacks(Actor* a_actor);
    bool ShouldForceFollowerGTActions(Actor* a_actor);
    void SetAttacksDisabled(Actor* a_actor, bool a_disabled);

    void ManageShrinkResourceSteal(Actor* a_actor);
    void ManageShrinkAttackBlock(Actor* a_actor);
    void UpdateFollowerCombatAIRestrictions(Actor* a_actor);

    // Periodic per-actor hook invoked from AttributeManager::UpdateActors.
    void UpdateShrinkPostProcess(Actor* a_actor);

}
