#pragma once

#include "Config/Settings/SettingsCamera.hpp"

#include <string_view>
#include <vector>

namespace GTS::Ext::MaleCamera {

	[[nodiscard]] bool IsEnabled() noexcept;
	[[nodiscard]] bool IsMaleHumanoid(Actor* a_actor);
	[[nodiscard]] bool IsBoneAdaptActive(Actor* a_actor);
	[[nodiscard]] bool IsOffsetAdaptActive(Actor* a_actor);
	[[nodiscard]] bool IsKillMoveAdaptActive(Actor* a_actor);

	// Smoothly computes extra SAM body third-person camera offset for Normal/Alt states.
	// Returns zero when disabled, non-male, in Foot mode, or during temporary anim bone tracking.
	[[nodiscard]] NiPoint3 UpdateAndGetCameraOffset(Actor* a_actor, bool a_isNormalOrAlt, bool a_isCrawling);
	void Reset();

	// Adjusts camera bone target list and zoomScale for male SAM body proportions & non-3BA skeletons.
	void AdaptBoneTarget(Actor* a_actor, BoneTarget& a_target, CameraTracking a_animTrack, LCameraTrackBone_t a_settingTrack);
	[[nodiscard]] float GetFootCameraZoomScale(Actor* a_actor, float a_baseZoom);

	// KillMove adaptations: male bone resolution (with non-3BA fallback) and SAM distance scaling.
	[[nodiscard]] std::vector<NiAVObject*> ResolveKillMoveNodes(Actor* a_giant, const std::vector<std::string_view>& a_nodeLookups);
	void ApplyKillMoveDistances(Actor* a_giant, KillMoveParameters& a_params);
	[[nodiscard]] float GetKillMoveDistanceMult(Actor* a_giant);
	[[nodiscard]] std::string_view AdaptWrathfulFocusNodeName(Actor* a_giant, std::string_view a_candidate);

	// Restores SAM default camera offset and multiplier presets (keeps current toggles intact).
	void ResetPresetsToSamDefaults();

}
