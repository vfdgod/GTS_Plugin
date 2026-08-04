// Module that handles rumbling
#include "Managers/Rumble.hpp"

#include "Config/Config.hpp"

#include "Managers/Animation/AnimationManager.hpp"

namespace {
	using namespace GTS;
	constexpr float global_shake_multiplier = 0.125f; // Reduce power of all shakes
	constexpr float falloff_power = 2.5f;

	constexpr float cam_close_dist = 48.0f;
	constexpr float cam_far_dist = 300.0f;

	void ApplyPlayerSourceOverrides(Actor* caster, float& distance, NiPoint3 coords, float& tremor_power, float& sourceSize, float& sizeDifference) {
		if (caster->IsPlayerRef()) {
			const bool isFirstPerson = IsFirstPerson() || HasFirstPersonBody();
			tremor_power = isFirstPerson ? Config::Camera.fCameraShakePlayerFP : Config::Camera.fCameraShakePlayer;
			distance = get_distance_to_camera(coords);
			sizeDifference = sourceSize;

			if (TinyCalamityActive(caster)) {
				sourceSize += 0.8f;
			}
		} 
	}
	void ApplyNPCSourceOverrides(Actor* caster, float& sourceSize) {
		if (!caster->IsPlayerRef()) {
			if (TinyCalamityActive(caster)) {
				sourceSize += 0.8f;
			}
		}
	}
	// intensity here is purely a distance-falloff multiplier (0..1) - NOT the
	// final shake strength. The source's actual strength comes in separately as `power`.
	void OverrideStartingIntensity(Actor* caster, float sourceSize, float distance, float power, float& intensity) {
		if (caster) {
			const float PC_Config = Config::Camera.fCameraShakeDistanceMultPlayer;
			const float NPC_Config = Config::Camera.fCameraShakeDistanceMultNPC;
			const float cameraConf = caster->IsPlayerRef() ? PC_Config : NPC_Config;
			const float adjustment = power * sourceSize * cameraConf;
			const float full_shake_distance = cam_close_dist * sourceSize;
			// Include the full-shake radius so max is always >= full, avoiding a
			// negative falloff denominator when adjustment is small.
			const float max_shake_distance = full_shake_distance + cam_far_dist * adjustment;

			if (distance <= full_shake_distance) {
				// Weak sources stay weak even at point-blank range.
				intensity = power < 1.0f ? std::clamp(power, 0.0f, 1.0f) : 1.0f;
			} else {
				float t = std::clamp((distance - full_shake_distance) / (max_shake_distance - full_shake_distance), 0.0f, 1.0f);
				intensity = pow(1.0f - t, falloff_power);
			}
		}
	}
}

namespace GTS {

	RumbleData::RumbleData(float intensity, float duration, float halflife, float shake_duration, bool ignore_scaling, std::string node) :
		state(RumbleState::RampingUp),
		duration(duration),
		shake_duration(shake_duration),
		ignore_scaling(ignore_scaling),
		currentIntensity(Spring(0.0f, halflife)),
		node(node),
		startTime(0.0f) {
	}

	RumbleData::RumbleData(float intensity, float duration, float halflife, float shake_duration, bool ignore_scaling, std::string_view node) : RumbleData(intensity, duration, halflife, shake_duration, ignore_scaling, std::string(node)) {
	}

	void RumbleData::ChangeTargetIntensity(float intensity) {
		this->currentIntensity.target = intensity;
		this->state = RumbleState::RampingUp;
		this->startTime = 0.0f;
	}
	void RumbleData::ChangeDuration(float duration) {
		this->duration = duration;
		this->state = RumbleState::RampingUp;
		this->startTime = 0.0f;
	}

	ActorRumbleData::ActorRumbleData()  : delay(Timer(0.40)) {}

	ActorRumbleData::ActorRumbleData(Actor* actor) :
		delay(Timer(0.40)),
		actor(actor ? actor->CreateRefHandle() : ActorHandle{}) {}

	std::string Rumbling::DebugName() {
		return "::Rumbling";
	}

	void Rumbling::Reset() {
		{
			std::lock_guard lock(_lock);
			this->data.clear();
		}
		{
			std::lock_guard lock(_shakeLock);
			this->_screenShakeQueue.clear();
		}
	}

	void Rumbling::ResetActor(Actor* actor) {
		std::lock_guard lock(_lock);
		if (actor) {
			this->data.erase(actor->formID);
		}
	}

	void Rumbling::Start(std::string_view tag, Actor* giant, float intensity, float halflife, std::string_view node) {
		Rumbling::For(tag, giant, intensity, halflife, node, 0, 0.0f);
	}

	void Rumbling::Start(std::string_view tag, Actor* giant, float intensity, float halflife) {
		Rumbling::For(tag, giant, intensity, halflife, "NPC COM [COM ]", 0, 0.0f);
	}

	void Rumbling::Stop(std::string_view tagsv, Actor* giant) {
		if (!giant) {
			return;
		}

		std::string tag = std::string(tagsv);
		auto& me = Rumbling::GetSingleton();
		std::lock_guard lock(me._lock);
		if (auto actorIt = me.data.find(giant->formID); actorIt != me.data.end()) {
			if (auto tagIt = actorIt->second.tags.find(tag); tagIt != actorIt->second.tags.end()) {
				tagIt->second.state = RumbleState::RampingDown;
			}
		}
	}

	void Rumbling::For(std::string_view tagsv, Actor* giant, float intensity, float halflife, std::string_view nodesv, float duration, float shake_duration, const bool ignore_scaling) {
		if (!giant) {
			return;
		}

		std::string tag = std::string(tagsv);
		std::string node = std::string(nodesv);
		auto& me = Rumbling::GetSingleton();
		std::lock_guard lock(me._lock);
		auto& actorData = me.data.try_emplace(giant->formID, giant).first->second;
		actorData.actor = giant->CreateRefHandle();
		auto& tags = actorData.tags;
		tags.try_emplace(tag, intensity, duration, halflife, shake_duration, ignore_scaling, node);
		// Reset if already there (but don't reset the intensity this will let us smooth into it)
		tags.at(tag).ChangeTargetIntensity(intensity);
		tags.at(tag).ChangeDuration(duration);
	}

	void Rumbling::Once(std::string_view tag, Actor* giant, float intensity, float halflife, std::string_view node, float shake_duration, const bool ignore_scaling) {
		Rumbling::For(tag, giant, intensity, halflife, node, 1.0f, shake_duration, ignore_scaling);
	}

	void Rumbling::Once(std::string_view tag, Actor* giant, float intensity, float halflife, const bool ignore_scaling) {
		Rumbling::Once(tag, giant, intensity, halflife, "NPC Root [Root]", 0.0f, ignore_scaling);
	}


	void Rumbling::Update() {
		GTS_PROFILE_SCOPE("Rumbling: Update");
		{
		std::lock_guard lock(_lock);
		for (auto it = this->data.begin(); it != this->data.end();) {
			auto& data = it->second;
			Actor* actor = nullptr;
			if (data.actor) {
				actor = data.actor.get().get();
			}
			if (!actor) {
				it = this->data.erase(it);
				continue;
			}

			if (!actor->Is3DLoaded()) {
				++it;
				continue;
			}

			// Update values based on time passed
			for (auto tagIt = data.tags.begin(); tagIt != data.tags.end();) {
				auto& rumbleData = tagIt->second;
				switch (rumbleData.state) {
					case RumbleState::RampingUp: {
						// Increasing intensity just let the spring do its thing
						if (fabs(rumbleData.currentIntensity.value - rumbleData.currentIntensity.target) < 1e-3) {
							// When spring is done move the state onwards
							rumbleData.state = RumbleState::Rumbling;
							rumbleData.startTime = Time::WorldTimeElapsed();
						}
						break;
					}
					case RumbleState::Rumbling: {
						// At max intensity
						rumbleData.currentIntensity.value = rumbleData.currentIntensity.target;
						if (rumbleData.duration > 0.0f && Time::WorldTimeElapsed() > rumbleData.startTime + rumbleData.duration) {
							rumbleData.state = RumbleState::RampingDown;
						}
						break;
					}
					case RumbleState::RampingDown: {
						// Stoping the rumbling
						rumbleData.currentIntensity.target = 0; // Ensure ramping down is going to zero intensity
						if (fabs(rumbleData.currentIntensity.value) <= 1e-3) {
							// Stopped
							rumbleData.state = RumbleState::Still;
						}
						break;
					}
					case RumbleState::Still: {
						tagIt = data.tags.erase(tagIt);
						continue;
					}
				}
				++tagIt;
			}

			if (data.tags.empty()) {
				it = this->data.erase(it);
				continue;
			}

			// Multiple effects can add rumble to the same node - sum those into
			// a per-node aggregate. Each node then gets its own shake channel so
			// simultaneous pulses from the same actor don't overwrite each other
			// in the screen-shake queue (see Rumbling::QueueScreenShake).
			struct NodeAggregate {
				float intensity = 0.0f;
				float duration_override = 0.0f;
				bool ignore_scaling = false;
			};
			std::unordered_map<NiAVObject*, NodeAggregate> perNode;

			for (const auto& rumbleData : data.tags | std::views::values) {
				auto node = find_node(actor, rumbleData.node);
				if (!node) {
					continue;
				}
				auto& agg = perNode[node];
				agg.intensity += rumbleData.currentIntensity.value;
				// Prefer the strongest duration / any ignore_scaling flag, rather
				// than last-write-wins (tag iteration order is unordered).
				agg.duration_override = std::max(agg.duration_override, rumbleData.shake_duration);
				agg.ignore_scaling = agg.ignore_scaling || rumbleData.ignore_scaling;
			}

			for (const auto& [node, agg] : perNode) {
				if (agg.intensity <= 0.0f) {
					continue;
				}

				auto& point = node->world.translate;

				if (get_visual_scale(actor) >= 6.0f) {
					float volume = 4.0f * get_visual_scale(actor) / get_distance_to_camera(point);
					if (data.delay.ShouldRun()) {
						Runtime::PlaySoundAtNode(Runtime::SNDR.GTSSoundWalkAirRumble, volume, node);
					}
				}

				// Pass the node pointer as the channel so a body loop and a foot
				// impact from the same actor remain independent pulses.
				ApplyShakeAtPoint(actor, 0.4f * agg.intensity, point, agg.duration_override, agg.ignore_scaling, node);
			}
			++it;
		}
		} // release _lock before combining the screen-shake queue

		// Combine every queued pulse into a single camera/controller shake for
		// this frame. Done outside the per-actor lock so ApplyShakeAtPoint (which
		// takes _shakeLock) doesn't nest mutexes.
		UpdateScreenShake();
	}

	void Rumbling::QueueScreenShake(FormID source, const void* channel, float intensity, float duration) {
		auto& me = Rumbling::GetSingleton();
		std::lock_guard lock(me._shakeLock);

		double now = Time::WorldTimeElapsed();
		float clampedDuration = std::max(duration, 0.01f);

		me._screenShakeQueue.insert_or_assign(
			ShakeChannelKey{ source, channel },
			ShakeRequest{ intensity, now, clampedDuration }
		);
	}

	void Rumbling::UpdateScreenShake() {
		std::lock_guard lock(_shakeLock);

		double now = Time::WorldTimeElapsed();
		float combined = 0.0f;
		float maxRemaining = 0.0f;

		for (auto it = _screenShakeQueue.begin(); it != _screenShakeQueue.end();) {
			float elapsed = static_cast<float>(now - it->second.startTime);
			float t = elapsed / it->second.duration;
			if (t >= 1.0f) {
				it = _screenShakeQueue.erase(it);
				continue;
			}
			combined += it->second.intensity * (1.0f - t);
			maxRemaining = std::max(maxRemaining, it->second.duration - elapsed);
			++it;
		}

		combined = std::clamp(combined, 0.0f, 8.8f);

		if (combined >= 0.005f) {
			float holdTime = std::max(maxRemaining, 0.05f);
			shake_controller(combined, combined, holdTime);

			if (auto camera = PlayerCamera::GetSingleton()) {
				shake_camera_at_node(camera->pos, combined, holdTime);
			}
		}
	}

	void ApplyShake(Actor* caster, float modifier, float radius) {
		if (caster) {
			auto position = caster->GetPosition();
			ApplyShakeAtPoint(caster, modifier, position, 0.0f);
		}
	}

	void ApplyShakeAtNode(Actor* caster, float modifier, std::string_view nodesv, const bool ignore_scaling) {
		auto node = find_node(caster, nodesv);
		if (node) {
			ApplyShakeAtPoint(caster, modifier, node->world.translate, 0.0f, ignore_scaling, node);
		}
	}

	void ApplyShakeAtPoint(Actor* caster, float modifier, const NiPoint3& coords, float duration_override, const bool ignore_scaling, const void* channel) {
		if (caster) {
			Actor* receiver = PlayerCharacter::GetSingleton();
			if (receiver) {
				float tremor_power = Config::Camera.fCameraShakeOther;
				float might_potion = 1.0f + Potion_GetMightBonus(caster);

				float distance = (coords - receiver->GetPosition()).Length();

				float sourceSize = get_visual_scale(caster);
				float receiverSize = get_visual_scale(receiver);

				float sizeDifference = sourceSize / receiverSize;
				float scale_bonus = 0.1f;

				ApplyPlayerSourceOverrides(caster, distance, coords, tremor_power, sourceSize, sizeDifference);
				ApplyNPCSourceOverrides(caster, sourceSize);

				float intensity = 0.0f;
				OverrideStartingIntensity(caster, sourceSize, distance, modifier, intensity);

				// Slowly gain power of shakes for small actors
				if (sourceSize < 2.0f && !ignore_scaling) {
					float reduction = std::max(sourceSize - 1.0f, 0.0f);
					modifier *= reduction;
				}
				// Apply modifiers
				const float size_bonus = 1.0f + std::clamp(((sourceSize * scale_bonus) - scale_bonus), 0.0f, 3.0f); // Player exclusive
				intensity *= global_shake_multiplier;
				intensity *= modifier;
				intensity *= tremor_power;
				intensity *= might_potion;
				intensity *= sizeDifference;
				intensity *= size_bonus;

				float duration = 0.25f * size_bonus * might_potion;
				if (duration_override > 0.0f) {
					duration *= duration_override;
				}

				intensity = std::clamp(intensity, 0.0f, 8.8f);
				duration = std::clamp(duration, 0.0f, 1.2f);

				if (intensity >= 0.005f) {
					// Queue instead of calling the native setters directly - those
					// overwrite rather than add, so multi-source shakes would
					// collapse to whichever ran last. The queue is combined once
					// per tick in UpdateScreenShake.
					Rumbling::QueueScreenShake(caster->formID, channel, intensity, duration);
				}
			}
		}
	}
}
