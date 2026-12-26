#pragma once

namespace GTS::Ext::MaleAnim {

	[[nodiscard]] bool IsEnabled() noexcept;
	[[nodiscard]] bool IsChestAttachAdaptActive(Actor* a_actor);
	[[nodiscard]] bool IsHeavyFootSpeedActive(Actor* a_actor);
	bool TryResolveMaleCleavagePos(Actor* a_giant, Actor* a_tiny, NiPoint3& a_outPos);
	[[nodiscard]] float GetHeavyFootSpeedMult(Actor* a_actor);
	void ResetPresetsToSamDefaults();

}
