#include "Extensions/MaleAnimAdapt.hpp"

#include "Config/Config.hpp"
#include "Extensions/MaleCameraAdapt.hpp"
#include "Scale/Scale.hpp"
#include "Scale/ScaleUtils.hpp"
#include "Utils/Animation/AnimationVars.hpp"
#include "Utils/Camera.hpp"
#include "Utils/Node.hpp"

#include <algorithm>
#include <cmath>

namespace {

	float FiniteOrDefault(float a_value, float a_fallback) noexcept {
		return std::isfinite(a_value) ? a_value : a_fallback;
	}

	bool Normalize(GTS::NiPoint3& a_vector) {
		const float length = a_vector.Length();
		if (!std::isfinite(length) || length < 1e-4f) {
			return false;
		}
		a_vector /= length;
		return true;
	}

}

namespace GTS::Ext::MaleAnim {

	bool IsEnabled() noexcept {
		return Config::Extensions.MaleAnim.bEnable;
	}

	bool IsChestAttachAdaptActive(Actor* a_actor) {
		const auto& cfg = Config::Extensions.MaleAnim;
		return IsEnabled() && cfg.bAdaptChestAttach && MaleCamera::IsMaleHumanoid(a_actor);
	}

	bool IsHeavyFootSpeedActive(Actor* a_actor) {
		const auto& cfg = Config::Extensions.MaleAnim;
		return IsEnabled() && cfg.bEnableHeavyFootSpeed && MaleCamera::IsMaleHumanoid(a_actor);
	}

	bool TryResolveMaleCleavagePos(Actor* a_giant, Actor* a_tiny, NiPoint3& a_outPos) {
		if (!a_giant || !a_tiny || !IsChestAttachAdaptActive(a_giant)) {
			return false;
		}

		auto* spine2 = find_node(a_giant, "NPC Spine2 [Spn2]");
		auto* spine1 = find_node(a_giant, "NPC Spine1 [Spn1]");
		auto* lClv = find_node(a_giant, "NPC L Clavicle [LClv]");
		auto* rClv = find_node(a_giant, "NPC R Clavicle [RClv]");
		if (!spine2 || !lClv || !rClv) {
			return false;
		}

		const NiPoint3 clavicleMid = (lClv->world.translate + rClv->world.translate) * 0.5f;
		const NiPoint3 chestCore = (spine2->world.translate * 2.0f + lClv->world.translate + rClv->world.translate) * 0.25f;
		NiPoint3 sideways = lClv->world.translate - rClv->world.translate;
		if (!Normalize(sideways)) {
			return false;
		}

		// Keep +Z toward the clavicles, removing any shoulder-axis component first.
		NiPoint3 up = clavicleMid - (spine1 ? spine1->world.translate : spine2->world.translate);
		up -= sideways * up.Dot(sideways);
		if (!Normalize(up)) {
			return false;
		}
		NiPoint3 forward = up.Cross(sideways);
		NiPoint3 spineForward = spine2->world.rotate * NiPoint3(0.0f, 1.0f, 0.0f);
		if (!Normalize(forward) || !Normalize(spineForward)) {
			return false;
		}

		// SAM reference pose: LClv - RClv points along -X, so up.Cross(sideways)
		// initially points backward. Spine2 local +Y is chest-forward even when prone;
		// use its world direction (Node_LocalToWorld convention) to fix the sign.
		const float forwardAlignment = forward.Dot(spineForward);
		if (!std::isfinite(forwardAlignment) || std::abs(forwardAlignment) < 1e-4f) {
			return false;
		}
		if (forwardAlignment < 0.0f) {
			sideways *= -1.0f;
			forward *= -1.0f;
		}
		up = sideways.Cross(forward);
		if (!Normalize(up)) {
			return false;
		}

		// Pinned CommonLib NiMatrix3(x, y, z) stores rows, but matrix * point uses
		// columns. Transpose so local +Y maps to forward and local +Z maps to up.
		const NiMatrix3 chestRot = NiMatrix3(sideways, forward, up).Transpose();
		const auto& cfg = Config::Extensions.MaleAnim;
		const float giantScale = get_visual_scale(a_giant);
		const float baseForward = FiniteOrDefault(cfg.fChestForwardOffset, 15.5f) * giantScale;
		const float baseUp = FiniteOrDefault(cfg.fChestUpOffset, 0.0f) * giantScale;
		const auto& offsets = Config::Gameplay.ActionSettings.f2CleavageOffset;
		const float offset_Z = offsets.at(0) * giantScale;
		const float offset_Y = offsets.at(1) * giantScale;
		const float difference = get_scale_difference(a_giant, a_tiny, SizeType::GiantessScale, false, false) * 0.15f;
		const NiPoint3 localOffset(0.0f, baseForward + offset_Y + difference, baseUp + offset_Z + difference);
		NiPoint3 cleavagePos = chestCore + chestRot * localOffset;

		if (AnimationVars::Action::IsCleavageZOverrideEnabled(a_giant)) {
			if (auto* objectB = find_node(a_giant, "AnimObjectB")) {
				cleavagePos.z = objectB->world.translate.z;
			}
		}
		if (!std::isfinite(cleavagePos.x) || !std::isfinite(cleavagePos.y) || !std::isfinite(cleavagePos.z)) {
			return false;
		}
		if (!(a_tiny->IsPlayerRef() && IsFirstPerson())) {
			a_tiny->data.angle.z = a_giant->data.angle.z;
		}
		a_outPos = cleavagePos;
		return true;
	}

	float GetHeavyFootSpeedMult(Actor* a_actor) {
		if (!IsHeavyFootSpeedActive(a_actor)) {
			return 1.0f;
		}
		const auto& cfg = Config::Extensions.MaleAnim;
		const bool heavyFootAction =
			(cfg.bHeavySpeedStomp && AnimationVars::Action::IsStomping(a_actor)) ||
			(cfg.bHeavySpeedTrample && (AnimationVars::Stomp::IsTrampling(a_actor) || AnimationVars::Action::IsUnderTrampling(a_actor))) ||
			(cfg.bHeavySpeedKick && AnimationVars::Action::IsKicking(a_actor)) ||
			(cfg.bHeavySpeedGrind && (AnimationVars::Action::IsFootGrinding(a_actor) || AnimationVars::Action::IsUnderGrinding(a_actor)));
		return heavyFootAction ? std::clamp(FiniteOrDefault(cfg.fHeavyFootSpeedMult, 0.78f), 0.40f, 1.50f) : 1.0f;
	}

	void ResetPresetsToSamDefaults() {
		Config::Extensions.MaleAnim = SettingsMaleAnim_t{};
	}

}
