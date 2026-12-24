#include "Extensions/MaleCameraAdapt.hpp"

#include "Config/Config.hpp"
#include "Managers/GTSSizeManager.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace {

	constexpr float kOffsetSmoothHalflife = 0.12f;
	constexpr float kLn2 = 0.69314718056f;

	GTS::NiPoint3 g_smoothedOffset = { 0.0f, 0.0f, 0.0f };
	bool g_smoothedInitialized = false;

	float FiniteOrDefault(float a_value, float a_fallback) noexcept {
		return std::isfinite(a_value) ? a_value : a_fallback;
	}

	float FiniteMin(float a_value, float a_fallback, float a_min) noexcept {
		if (!std::isfinite(a_value)) {
			return a_fallback;
		}
		return std::max(a_value, a_min);
	}

	std::vector<std::string> CollectExistingNodes(GTS::Actor* a_actor, std::initializer_list<const char*> a_names) {
		std::vector<std::string> out;
		out.reserve(a_names.size());
		for (const char* name : a_names) {
			if (name && GTS::find_node(a_actor, name)) {
				out.emplace_back(name);
			}
		}
		return out;
	}

	// SAM male chest core: weighted average of Spine2 (x2) + L/R Clavicle -> approx (0, -1.7, 100.5),
	// staying centered inside the upper chest across standing, hunched, and prone poses without relying
	// on female 3BA breast bones that float forward on XPMSSE or are absent on SAM Light skeletons.
	std::vector<std::string> ResolveMaleChestCameraBones(GTS::Actor* a_actor) {
		std::vector<std::string> out;
		if (GTS::find_node(a_actor, "NPC Spine2 [Spn2]")) {
			out.emplace_back("NPC Spine2 [Spn2]");
			out.emplace_back("NPC Spine2 [Spn2]");
		}
		if (GTS::find_node(a_actor, "NPC L Clavicle [LClv]")) {
			out.emplace_back("NPC L Clavicle [LClv]");
		}
		if (GTS::find_node(a_actor, "NPC R Clavicle [RClv]")) {
			out.emplace_back("NPC R Clavicle [RClv]");
		}
		return out;
	}

	std::vector<std::string> ResolveMaleButtCameraBones(GTS::Actor* a_actor) {
		auto butt = CollectExistingNodes(a_actor, { "NPC L Butt", "NPC R Butt" });
		if (!butt.empty()) {
			return butt;
		}
		return CollectExistingNodes(a_actor, { "NPC Pelvis [Pelv]" });
	}

	std::vector<std::string> ResolveMaleGenitalsCameraBones(GTS::Actor* a_actor) {
		// SAM / SOS male external genital base sits forward/lower than XPMSSE's pelvis-centered "Genitals".
		auto samGen = CollectExistingNodes(a_actor, { "NPC GenitalsBase [GenBase]", "NPC Genitals01 [Gen01]" });
		if (!samGen.empty()) {
			return samGen;
		}
		auto xpGen = CollectExistingNodes(a_actor, { "Genitals" });
		if (!xpGen.empty()) {
			return xpGen;
		}
		return CollectExistingNodes(a_actor, { "NPC Pelvis [Pelv]" });
	}

	bool IsBreastBoneName(std::string_view a_name) noexcept {
		return a_name.find("Breast") != std::string_view::npos;
	}

	bool IsButtBoneName(std::string_view a_name) noexcept {
		return a_name == "NPC L Butt" || a_name == "NPC R Butt";
	}

	bool ContainsNodePtr(const std::vector<GTS::NiAVObject*>& a_nodes, GTS::NiAVObject* a_node) noexcept {
		return std::find(a_nodes.begin(), a_nodes.end(), a_node) != a_nodes.end();
	}

}

namespace GTS::Ext::MaleCamera {

	bool IsEnabled() noexcept {
		return Config::Extensions.MaleCamera.bEnable;
	}

	bool IsMaleHumanoid(Actor* a_actor) {
		if (!a_actor) {
			return false;
		}
		if (!IsHuman(a_actor) && !IsHumanoid(a_actor)) {
			return false;
		}
		auto* base = a_actor->GetActorBase();
		if (!base) {
			return false;
		}
		// RE::SEX::kMale == 0; explicitly exclude kFemale (1) and kNone (-1).
		return static_cast<int>(base->GetSex()) == 0;
	}

	bool IsBoneAdaptActive(Actor* a_actor) {
		const auto& cfg = Config::Extensions.MaleCamera;
		return cfg.bEnable && cfg.bAdaptBones && IsMaleHumanoid(a_actor);
	}

	bool IsOffsetAdaptActive(Actor* a_actor) {
		const auto& cfg = Config::Extensions.MaleCamera;
		return cfg.bEnable && cfg.bAdaptOffsets && IsMaleHumanoid(a_actor);
	}

	bool IsKillMoveAdaptActive(Actor* a_actor) {
		const auto& cfg = Config::Extensions.MaleCamera;
		return cfg.bEnable && cfg.bAdaptKillMoves && IsMaleHumanoid(a_actor);
	}

	NiPoint3 UpdateAndGetCameraOffset(Actor* a_actor, bool a_isNormalOrAlt, bool a_isCrawling) {
		NiPoint3 target = { 0.0f, 0.0f, 0.0f };

		if (a_isNormalOrAlt && IsOffsetAdaptActive(a_actor)) {
			const bool hasAnimBoneTrack = SizeManager::GetSingleton().GetTrackedBone(a_actor) != CameraTracking::None;
			if (!hasAnimBoneTrack) {
				const auto& cfg = Config::Extensions.MaleCamera;
				const float offX = FiniteOrDefault(cfg.fStandOffsetX, 0.0f);
				if (a_isCrawling) {
					const float offY = FiniteOrDefault(cfg.fCrawlOffsetY, -12.0f);
					const float offZ = FiniteOrDefault(cfg.fCrawlOffsetZ, 6.0f);
					target = { offX, offY, offZ };
				} else {
					const float offY = FiniteOrDefault(cfg.fStandOffsetY, -14.0f);
					const float offZ = FiniteOrDefault(cfg.fStandOffsetZ, 8.0f);
					target = { offX, offY, offZ };
				}
			}
		}

		const float dt = Time::WorldTimeDelta();
		if (!g_smoothedInitialized || dt <= 1e-6f || State::IsInBlockingMenu()) {
			g_smoothedOffset = target;
			g_smoothedInitialized = true;
			return g_smoothedOffset;
		}

		const float clampedDt = std::clamp(dt, 0.0f, 0.25f);
		const float alpha = 1.0f - std::exp(-kLn2 * clampedDt / kOffsetSmoothHalflife);
		g_smoothedOffset += (target - g_smoothedOffset) * alpha;
		return g_smoothedOffset;
	}

	void Reset() {
		g_smoothedOffset = { 0.0f, 0.0f, 0.0f };
		g_smoothedInitialized = false;
	}

	void AdaptBoneTarget(Actor* a_actor, BoneTarget& a_target, CameraTracking a_animTrack, LCameraTrackBone_t a_settingTrack) {
		if (!a_actor || a_target.boneNames.empty()) {
			return;
		}

		if (IsBoneAdaptActive(a_actor)) {
			if (a_animTrack != CameraTracking::None) {
				switch (a_animTrack) {
					case CameraTracking::Breasts_02: {
						if (auto chest = ResolveMaleChestCameraBones(a_actor); !chest.empty()) {
							a_target.boneNames = std::move(chest);
						}
						break;
					}
					case CameraTracking::Butt: {
						if (auto butt = ResolveMaleButtCameraBones(a_actor); !butt.empty()) {
							a_target.boneNames = std::move(butt);
						}
						break;
					}
					case CameraTracking::Mid_Butt_Legs: {
						auto bones = ResolveMaleButtCameraBones(a_actor);
						if (find_node(a_actor, "NPC L Foot [Lft ]")) {
							bones.emplace_back("NPC L Foot [Lft ]");
						}
						if (find_node(a_actor, "NPC R Foot [Rft ]")) {
							bones.emplace_back("NPC R Foot [Rft ]");
						}
						if (!bones.empty()) {
							a_target.boneNames = std::move(bones);
						}
						break;
					}
					case CameraTracking::Thigh_Crush: {
						std::vector<std::string> bones;
						bones.reserve(4);
						if (find_node(a_actor, "NPC R PreRearCalf")) {
							bones.emplace_back("NPC R PreRearCalf");
						} else if (find_node(a_actor, "NPC R Calf [RClf]")) {
							bones.emplace_back("NPC R Calf [RClf]");
						}
						if (find_node(a_actor, "NPC R Foot [Rft ]")) {
							bones.emplace_back("NPC R Foot [Rft ]");
						}
						if (find_node(a_actor, "NPC L PreRearCalf")) {
							bones.emplace_back("NPC L PreRearCalf");
						} else if (find_node(a_actor, "NPC L Calf [LClf]")) {
							bones.emplace_back("NPC L Calf [LClf]");
						}
						if (find_node(a_actor, "NPC L Foot [Lft ]")) {
							bones.emplace_back("NPC L Foot [Lft ]");
						}
						if (!bones.empty()) {
							a_target.boneNames = std::move(bones);
						}
						break;
					}
					default:
						break;
				}
			} else {
				switch (a_settingTrack) {
					case LCameraTrackBone_t::kBreasts:
					case LCameraTrackBone_t::kBreasts_00:
					case LCameraTrackBone_t::kBreasts_01:
					case LCameraTrackBone_t::kBreasts_02:
					case LCameraTrackBone_t::kBreasts_03:
					case LCameraTrackBone_t::kBreasts_04: {
						if (auto chest = ResolveMaleChestCameraBones(a_actor); !chest.empty()) {
							a_target.boneNames = std::move(chest);
						}
						break;
					}
					case LCameraTrackBone_t::kButt: {
						if (auto butt = ResolveMaleButtCameraBones(a_actor); !butt.empty()) {
							a_target.boneNames = std::move(butt);
						}
						break;
					}
					case LCameraTrackBone_t::kGenitals: {
						if (auto gen = ResolveMaleGenitalsCameraBones(a_actor); !gen.empty()) {
							a_target.boneNames = std::move(gen);
						}
						break;
					}
					case LCameraTrackBone_t::kBelly: {
						if (!find_node(a_actor, "NPC Belly")) {
							if (auto spine1 = CollectExistingNodes(a_actor, { "NPC Spine1 [Spn1]" }); !spine1.empty()) {
								a_target.boneNames = std::move(spine1);
							}
						}
						break;
					}
					default:
						break;
				}
			}
		}

		if (IsOffsetAdaptActive(a_actor)) {
			const float mult = FiniteMin(Config::Extensions.MaleCamera.fBoneTrackZoomMult, 1.20f, 0.10f);
			a_target.zoomScale *= mult;
		}
	}

	float GetFootCameraZoomScale(Actor* a_actor, float a_baseZoom) {
		if (!IsOffsetAdaptActive(a_actor)) {
			return a_baseZoom;
		}
		const float mult = FiniteMin(Config::Extensions.MaleCamera.fBoneTrackZoomMult, 1.20f, 0.10f);
		return a_baseZoom * mult;
	}

	std::vector<NiAVObject*> ResolveKillMoveNodes(Actor* a_giant, const std::vector<std::string_view>& a_nodeLookups) {
		std::vector<NiAVObject*> nodes;
		if (!a_giant) {
			return nodes;
		}
		nodes.reserve(a_nodeLookups.size() + 2);

		const bool adaptBones = IsBoneAdaptActive(a_giant) || IsKillMoveAdaptActive(a_giant);
		bool hasBreastLookup = false;
		bool addedMaleChest = false;

		if (adaptBones) {
			for (auto name : a_nodeLookups) {
				if (IsBreastBoneName(name)) {
					hasBreastLookup = true;
					break;
				}
			}
		}

		for (auto name : a_nodeLookups) {
			if (adaptBones && IsBreastBoneName(name)) {
				if (!addedMaleChest) {
					addedMaleChest = true;
					// Prefer SAM chest core over female 3BA breast bones.
					if (auto* spine2 = find_node(a_giant, "NPC Spine2 [Spn2]")) {
						nodes.push_back(spine2);
						nodes.push_back(spine2);
					}
					if (auto* lClv = find_node(a_giant, "NPC L Clavicle [LClv]")) {
						nodes.push_back(lClv);
					}
					if (auto* rClv = find_node(a_giant, "NPC R Clavicle [RClv]")) {
						nodes.push_back(rClv);
					}
				}
				continue;
			}

			if (auto* node = find_node(a_giant, name)) {
				nodes.push_back(node);
				continue;
			}

			if (!adaptBones) {
				continue;
			}

			if (IsButtBoneName(name)) {
				if (auto* pelvis = find_node(a_giant, "NPC Pelvis [Pelv]")) {
					if (!ContainsNodePtr(nodes, pelvis)) {
						nodes.push_back(pelvis);
					}
				}
			} else if (name == "NPC L PreRearCalf") {
				if (auto* calf = find_node(a_giant, "NPC L Calf [LClf]")) {
					if (!ContainsNodePtr(nodes, calf)) {
						nodes.push_back(calf);
					}
				}
			} else if (name == "NPC R PreRearCalf") {
				if (auto* calf = find_node(a_giant, "NPC R Calf [RClf]")) {
					if (!ContainsNodePtr(nodes, calf)) {
						nodes.push_back(calf);
					}
				}
			}
		}

		// Last-resort fallback if a breast lookup found no chest bones on an unusual rig.
		if (nodes.empty() && hasBreastLookup) {
			for (auto name : a_nodeLookups) {
				if (auto* node = find_node(a_giant, name)) {
					nodes.push_back(node);
				}
			}
		}

		return nodes;
	}

	void ApplyKillMoveDistances(Actor* a_giant, KillMoveParameters& a_params) {
		const float mult = GetKillMoveDistanceMult(a_giant);
		if (mult != 1.0f) {
			a_params.lookAtNodeDistance *= mult;
			a_params.deathHoldDistance *= mult;
		}
	}

	float GetKillMoveDistanceMult(Actor* a_giant) {
		if (!IsKillMoveAdaptActive(a_giant)) {
			return 1.0f;
		}
		return FiniteMin(Config::Extensions.MaleCamera.fKillMoveDistMult, 1.18f, 0.10f);
	}

	std::string_view AdaptWrathfulFocusNodeName(Actor* a_giant, std::string_view a_candidate) {
		if (a_candidate == "R Breast01" && (IsBoneAdaptActive(a_giant) || IsKillMoveAdaptActive(a_giant))) {
			return "NPC Spine2 [Spn2]";
		}
		return a_candidate;
	}

	void ResetPresetsToSamDefaults() {
		auto& cfg = Config::Extensions.MaleCamera;
		cfg.fStandOffsetX = 0.0f;
		cfg.fStandOffsetY = -14.0f;
		cfg.fStandOffsetZ = 8.0f;
		cfg.fCrawlOffsetY = -12.0f;
		cfg.fCrawlOffsetZ = 6.0f;
		cfg.fBoneTrackZoomMult = 1.20f;
		cfg.fKillMoveDistMult = 1.18f;
	}

}
