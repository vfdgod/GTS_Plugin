#pragma once

// Module that handles Rumble

namespace GTS {

	enum class RumbleState {
		RampingUp, // Just started
		Rumbling, // At max intensity keep it going
		RampingDown, // After stop is recieved we are now going to zero
		Still, // means we are done and should clean up
	};

	// Holds rumble data
	class RumbleData {
		public:
		RumbleData(float intensity, float duration, float halflife, float shake_duration, bool ignore_scaling, std::string node);
		RumbleData(float intensity, float duration, float halflife, float shake_duration, bool ignore_scaling, std::string_view node);
		void ChangeTargetIntensity(float intensity);
		void ChangeDuration(float duration);

		RumbleState state;
		float duration; // Value of 0 means keep going until stopped
		float shake_duration; // For custom duration that don't need to rely on halflife
		bool ignore_scaling; // Ignores beginning scale restrictions on Shake Power when needed
		Spring currentIntensity;
		std::string node;
		double startTime;
	};

	// Holds all rumble data for an actor
	// This is needed because an actor can have many sources of rumble
	struct ActorRumbleData {
		ActorRumbleData();
		explicit ActorRumbleData(Actor* actor);
		Timer delay;
		ActorHandle actor;
		// Tagged rumble data
		std::unordered_map<std::string, RumbleData> tags;
	};

	// Identifies one independent, simultaneously-active screen-shake pulse:
	// the actor driving it plus an optional channel to distinguish several
	// pulses from the same actor (e.g. one per rumbling node - a body loop
	// vs. a foot impact). See Rumbling::QueueScreenShake.
	struct ShakeChannelKey {
		FormID source;
		const void* channel;

		bool operator==(const ShakeChannelKey& other) const noexcept {
			return source == other.source && channel == other.channel;
		}
	};

	struct ShakeChannelKeyHash {
		size_t operator()(const ShakeChannelKey& key) const noexcept {
			size_t h1 = std::hash<FormID>{}(key.source);
			size_t h2 = std::hash<const void*>{}(key.channel);
			// standard boost::hash_combine-style mix
			return h1 ^ (h2 + 0x9e3779b9u + (h1 << 6) + (h1 >> 2));
		}
	};

	// Rumble for all actors
	class Rumbling : public EventListener, public CInitSingleton <Rumbling> {
		public:
		virtual std::string DebugName() override;
		virtual void Reset() override;
		virtual void ResetActor(Actor* actor) override;
		virtual void Update() override;

		// Use this to start a rumble.
		static void Start(std::string_view tag, Actor* giant, float intensity, float halflife, std::string_view node);
		// Use this to start a rumble. Without Node name will happen at NPC Root Node
		static void Start(std::string_view tag, Actor* giant, float intensity, float halflife);
		// Use this to stop a rumble. The tag must be the same as given in start
		static void Stop(std::string_view tag, Actor* giant);

		// Same as Start except with a duration (can still use Stop to end it early)
		static void For(std::string_view tagsv, Actor* giant, float intensity, float halflife, std::string_view nodesv, float duration, float shake_duration, const bool ignore_scaling = false);

		// A quick rumble. This should be a short instance like a single stomp. May not be for one frame but will be short
		// - To Sermit: This is currently set to 1.0s but can tinker with it
		static void Once(std::string_view tag, Actor* giant, float intensity, float halflife, std::string_view node, float shake_duration, const bool ignore_scaling = false);

		// Without node name will happen at NPC Root Node
		static void Once(std::string_view tag, Actor* giant, float intensity, float halflife, const bool ignore_scaling = false);

		// Queues a raw camera/controller shake pulse to be combined with every
		// other pulse still active this frame, instead of poking the native
		// shake_controller/shake_camera_at_node functions directly. Those two
		// just SET the current shake magnitude - they don't add on top of
		// whatever is already running - so calling them from multiple
		// independent sources means whichever call happens most recently
		// always wins, regardless of intensity. Routing every source through
		// this queue and combining them once per tick (see UpdateScreenShake)
		// fixes that, including across several simultaneously-shaking actors.
		//
		// `source` identifies the actor driving this pulse (its FormID).
		// `channel` further distinguishes independent, simultaneously-active
		// pulses from the SAME actor. Pass nullptr when there's only ever one
		// pulse in flight for that actor. Different (source, channel) pairs
		// sum normally in UpdateScreenShake.
		static void QueueScreenShake(FormID source, const void* channel, float intensity, float duration);

		private:

		void UpdateScreenShake();

		struct ShakeRequest {
			float intensity;
			double startTime;
			float duration;
		};

		mutable std::mutex _shakeLock;
		// Keyed by (actor, channel) instead of scanned linearly, so requeuing
		// an already-active channel (the common case: any source that re-fires
		// every tick) is an O(1) amortized lookup+update.
		std::unordered_map<ShakeChannelKey, ShakeRequest, ShakeChannelKeyHash> _screenShakeQueue;
		mutable std::mutex _lock;
		std::unordered_map<FormID, ActorRumbleData> data;
	};

	void ApplyShake(Actor* caster, float modifier, float radius);
	void ApplyShakeAtNode(Actor* caster, float modifier, std::string_view nodesv, const bool ignore_scaling = false);
	// `channel` lets callers that drive several independent, simultaneous
	// pulses for the same caster (e.g. Rumbling::Update, one call per rumbling
	// node) keep those pulses from colliding in the screen-shake queue - see
	// Rumbling::QueueScreenShake. Leave it nullptr for simple one-shot callers.
	void ApplyShakeAtPoint(Actor* caster, float modifier, const NiPoint3& coords, float duration_override, const bool ignore_scaling = false, const void* channel = nullptr);
}
