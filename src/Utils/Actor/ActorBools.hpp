#pragma once

namespace GTS {

	bool IsInSexlabAnim(Actor* actor_1, Actor* actor_2);
	bool IsStaggered(Actor* tiny);
	bool IsHumanoid(Actor* giant);
	bool CountAsGiantess(Actor* giant);
	bool IsVisible(Actor* giant);
	bool IsInvisible_Devourment(Actor* giant);
	bool HasHeadTrackingTarget(Actor* giant);
	bool KnockedDown(Actor* giant);
	bool IsinRagdollState(Actor* giant);
	bool IsInsect(Actor* actor, bool performcheck);
	bool IsFemale(Actor* a_Actor, bool AllowOverride = false);
	bool IsDragon(Actor* actor);
	bool IsGiant(Actor* actor);
	bool IsMammoth(Actor* actor);
	bool IsLiving(Actor* actor);
	bool IsUndead(Actor* actor, bool PerformCheck);
	bool WasReanimated(Actor* actor);
	bool IsFlying(Actor* actor);
	bool IsHostile(Actor* giant, Actor* tiny);
	bool IsEssential(Actor* giant, Actor* actor);
	bool ShouldHeadTrackCalamityVictim(Actor* actor);
	bool ShouldHeadTrackBreastVictim(Actor* actor);
	bool IsHeadtracking(Actor* giant);
	bool IsInGodMode(Actor* giant);
	bool CanBeCrushed(Actor* actor);
	bool CanDoDamage(Actor* giant, Actor* tiny, bool HoldCheck);
	bool IsTeammate(Actor* actor);
	bool IsEquipBusy(Actor* actor);
	bool IsRagdolled(Actor* actor);
	bool InBleedout(Actor* actor);
	bool IsMechanical(Actor* actor);
	bool IsHuman(Actor* actor);
	bool IsBlacklisted(Actor* actor);
	bool IsGTSTeammate(Actor* actor);
	bool HasRealTinyCalamity(Actor* giant);
	float GetSimulatedTinyCalamityPowerLevel(Actor* giant);
	bool TinyCalamityActive(Actor* giant);
	bool TinyCalamityCoreActive(Actor* giant);
	bool TinyCalamitySprintBoostActive(Actor* giant);
	bool TinyCalamityActionBoostActive(Actor* giant);
	bool TinyCalamityShrinkBoostActive(Actor* giant);
	bool TinyCalamityAttributeBoostActive(Actor* giant);
	bool TinyCalamityHasRefresh(Actor* giant);
	bool TinyCalamityHasAug(Actor* giant);
	bool TinyCalamityHasSizeSteal(Actor* giant);
	bool TinyCalamityHasRage(Actor* giant);
	bool TinyCalamityHasShrinkingGaze(Actor* giant);
	bool TinyCalamity_ShouldShrinkFirst(Actor* giant, Actor* tiny, float size_diff_requirement, float shrink_until, float shrink_rate_normal, float shrink_rate_sneak);

}