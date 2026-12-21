#include "Extensions/OverrideManager.hpp"

#include "API/External/OAR/OpenAnimationReplacerAPI-Conditions.h"
#include "Config/Config.hpp"
#include "Data/Runtime.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <unordered_set>

namespace {

	enum class AudioGroupKind : uint8_t {
		kWalk = 0,
		kStomp,
		kJumpLand,
		kLaugh,
		kMoan,
		kTotal
	};

	struct ManagedSndrSpec {
		RE::FormID LocalFormID;
		AudioGroupKind Group;
		const char* RexRelDir; // Relative to Data/Sound/fx/GTS/Rexzilla
	};

	struct ManagedSndrEntry {
		RE::FormID LocalFormID = 0;
		AudioGroupKind Group = AudioGroupKind::kWalk;
		std::string RexRelDir;
		RE::BGSSoundDescriptorForm* Form = nullptr;
		RE::BGSStandardSoundDef* Def = nullptr;
		std::vector<RE::BSResource::ID> OriginalIDs;
		std::vector<RE::BSResource::ID> RexIDs;
		bool CurrentlyRex = false;
	};

	struct DescriptorLookupEntry {
		AudioGroupKind Group = AudioGroupKind::kWalk;
		size_t EntryIndex = 0;
	};

	std::mutex g_stateMutex;
	std::atomic<bool> g_animOverrideActive{ true };
	std::atomic<bool> g_customAnimOverrideActive{ false };
	std::atomic<bool> g_femaleUnlockActive{ true };
	std::atomic<bool> g_rexzillaStompActive{ false };
	std::atomic<bool> g_rexzillaJumpLandActive{ false };
	std::atomic<bool> g_descriptorMapReady{ false };
	std::unique_ptr<std::atomic<bool>[]> g_entryRexActive;
	size_t g_entryRexActiveCount = 0;
	absl::flat_hash_map<const RE::BSISoundDescriptor*, DescriptorLookupEntry> g_descriptorGroupMap;

	struct MixerCategorySlot {
		RE::BGSSoundCategory* Category = nullptr;
		float OriginalVolume = 1.0f;
	};

	struct GameAudioMixerHandles {
		MixerCategorySlot Music;
		MixerCategorySlot Ambient;
		MixerCategorySlot AmbientRoom;
		MixerCategorySlot VoiceNPC;
		MixerCategorySlot GameSFX;
		MixerCategorySlot GameFootsteps;
		MixerCategorySlot GameFootstepsNPC;
		MixerCategorySlot GTSFootsteps;
		MixerCategorySlot GTSFootstepEffects;
		MixerCategorySlot GTSVoice;
		MixerCategorySlot GTSEffects;
		MixerCategorySlot GTSGoreImpacts;
		bool Initialized = false;
	};

	GameAudioMixerHandles g_mixerHandles;
	std::atomic<bool> g_mixerReady{ false };
	bool g_mixerWasApplied = false;

	bool g_oarApiConnected = false;
	bool g_customOarApiConnected = false;
	std::string g_oarStatusText = "等待 SKSE kPostLoad 初始化";
	std::vector<GTS::Ext::OverrideManager::OarSubmodInfo> g_oarSubmods;
	size_t g_totalOarHkxCount = 0;
	std::vector<GTS::Ext::OverrideManager::OarSubmodInfo> g_customOarSubmods;
	size_t g_totalCustomOarHkxCount = 0;

	bool g_dataLoaded = false;
	bool g_audioPathVerified = false;
	std::string g_audioPathPrefix;
	std::string g_audioStatusText = "等待游戏数据加载";
	std::vector<ManagedSndrEntry> g_managedSndrs;
	std::shared_ptr<const GTS::Ext::OverrideManager::OverrideSnapshot> g_uiSnapshot =
		std::make_shared<GTS::Ext::OverrideManager::OverrideSnapshot>();
	void RefreshUiSnapshotLocked();

	// Complete list of 123 GTS.esp SNDR records covered by the Rexzilla audio pack.
	constexpr ManagedSndrSpec kManagedSndrs[] = {
		// Walk footsteps: HighHeels (8)
		{ 0x615875, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels\x2)" },
		{ 0x615877, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels\x4)" },
		{ 0x615878, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels\x8)" },
		{ 0x615879, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels\x12)" },
		{ 0x61587A, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels\x24)" },
		{ 0x61587B, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels\x48)" },
		{ 0x61587C, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels\x96)" },
		{ 0x61587D, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels\x96+)" },

		// Walk footsteps: HighHeels_Alt (9)
		{ 0x8EE97F, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels_Alt\x1.5)" },
		{ 0x8D5467, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels_Alt\x2)" },
		{ 0x8D5469, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels_Alt\x4)" },
		{ 0x8D546A, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels_Alt\x8)" },
		{ 0x8D5465, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels_Alt\x12)" },
		{ 0x8D5466, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels_Alt\x24)" },
		{ 0x8D5468, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels_Alt\x48)" },
		{ 0x8D546B, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels_Alt\x96)" },
		{ 0x8D546C, AudioGroupKind::kWalk, R"(Effects\Footsteps\HighHeels_Alt\x96+)" },

		// Stomps: Light (8)
		{ 0x8DA56D, AudioGroupKind::kStomp, R"(Effects\Stomps\Light\x2)" },
		{ 0x8DA56E, AudioGroupKind::kStomp, R"(Effects\Stomps\Light\x4)" },
		{ 0x8DA56F, AudioGroupKind::kStomp, R"(Effects\Stomps\Light\x8)" },
		{ 0x8DA570, AudioGroupKind::kStomp, R"(Effects\Stomps\Light\x12)" },
		{ 0x8DA571, AudioGroupKind::kStomp, R"(Effects\Stomps\Light\x24)" },
		{ 0x8DA572, AudioGroupKind::kStomp, R"(Effects\Stomps\Light\x48)" },
		{ 0x8DA573, AudioGroupKind::kStomp, R"(Effects\Stomps\Light\x96)" },
		{ 0x8DA574, AudioGroupKind::kStomp, R"(Effects\Stomps\Light\x96+)" },

		// Stomps: Strong (8) + Legacy HeavyStomp (1)
		{ 0x8DA578, AudioGroupKind::kStomp, R"(Effects\Stomps\Strong\x2)" },
		{ 0x8DA57D, AudioGroupKind::kStomp, R"(Effects\Stomps\Strong\x4)" },
		{ 0x8DA57A, AudioGroupKind::kStomp, R"(Effects\Stomps\Strong\x8)" },
		{ 0x8DA577, AudioGroupKind::kStomp, R"(Effects\Stomps\Strong\x12)" },
		{ 0x8DA579, AudioGroupKind::kStomp, R"(Effects\Stomps\Strong\x24)" },
		{ 0x8DA57B, AudioGroupKind::kStomp, R"(Effects\Stomps\Strong\x48)" },
		{ 0x8DA57C, AudioGroupKind::kStomp, R"(Effects\Stomps\Strong\x96)" },
		{ 0x8DA576, AudioGroupKind::kStomp, R"(Effects\Stomps\Strong\x96+)" },
		{ 0x596F4E, AudioGroupKind::kStomp, R"(Effects\Footsteps\Original\Stomp Attack)" },

		// Jump Lands (8) + Legacy FootstepLand_L (1)
		{ 0x61588E, AudioGroupKind::kJumpLand, R"(Effects\JumpLands\x2)" },
		{ 0x61588F, AudioGroupKind::kJumpLand, R"(Effects\JumpLands\x4)" },
		{ 0x615890, AudioGroupKind::kJumpLand, R"(Effects\JumpLands\x8)" },
		{ 0x615891, AudioGroupKind::kJumpLand, R"(Effects\JumpLands\x12)" },
		{ 0x615892, AudioGroupKind::kJumpLand, R"(Effects\JumpLands\x24)" },
		{ 0x615893, AudioGroupKind::kJumpLand, R"(Effects\JumpLands\x48)" },
		{ 0x615894, AudioGroupKind::kJumpLand, R"(Effects\JumpLands\x96)" },
		{ 0x615895, AudioGroupKind::kJumpLand, R"(Effects\JumpLands\x96+)" },
		{ 0x183F43, AudioGroupKind::kJumpLand, R"(Effects\Footsteps\Original\Fall)" },

		// Laughs: Crush (8)
		{ 0x09B0A9, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Crush\Normal)" },
		{ 0x8D0357, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Crush\x2)" },
		{ 0x8D0358, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Crush\x4)" },
		{ 0x8D0359, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Crush\x8)" },
		{ 0x8D035A, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Crush\x12)" },
		{ 0x8D035B, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Crush\x24)" },
		{ 0x8D035C, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Crush\x48)" },
		{ 0x8D035D, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Crush\x96)" },

		// Laughs: Enemy_Struggle (8)
		{ 0x5D3B5B, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Enemy_Struggle\Normal)" },
		{ 0x8D035E, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Enemy_Struggle\x2)" },
		{ 0x8D035F, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Enemy_Struggle\x4)" },
		{ 0x8D0360, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Enemy_Struggle\x8)" },
		{ 0x8D0361, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Enemy_Struggle\x12)" },
		{ 0x8D0362, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Enemy_Struggle\x24)" },
		{ 0x8D0363, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Enemy_Struggle\x48)" },
		{ 0x8D0364, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Enemy_Struggle\x96)" },

		// Laughs: Overkill (8)
		{ 0x8F8B9C, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Overkill\Normal)" },
		{ 0x8F8B9D, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Overkill\x2)" },
		{ 0x8F8B9E, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Overkill\x4)" },
		{ 0x8F8B9F, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Overkill\x8)" },
		{ 0x8F8BA0, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Overkill\x12)" },
		{ 0x8F8BA1, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Overkill\x24)" },
		{ 0x8F8BA2, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Overkill\x48)" },
		{ 0x8F8BA3, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Overkill\x96)" },

		// Laughs: Superiority (8)
		{ 0x8F8BA4, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Superiority\Normal)" },
		{ 0x8F8BA5, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Superiority\x2)" },
		{ 0x8F8BA6, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Superiority\x4)" },
		{ 0x8F8BA7, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Superiority\x8)" },
		{ 0x8F8BA8, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Superiority\x12)" },
		{ 0x8F8BA9, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Superiority\x24)" },
		{ 0x8F8BAA, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Superiority\x48)" },
		{ 0x8F8BAB, AudioGroupKind::kLaugh, R"(Moans_Laughs\Laughs\Superiority\x96)" },

		// Moans: Absorption (8)
		{ 0x09B0AC, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Absorption\Normal)" },
		{ 0x8D0350, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Absorption\x2)" },
		{ 0x8D0351, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Absorption\x4)" },
		{ 0x8D0352, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Absorption\x8)" },
		{ 0x8D0353, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Absorption\x12)" },
		{ 0x8D0354, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Absorption\x24)" },
		{ 0x8D0355, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Absorption\x48)" },
		{ 0x8D0356, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Absorption\x96)" },

		// Moans: Crush (8)
		{ 0x8F8B84, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Crush\Normal)" },
		{ 0x8F8B85, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Crush\x2)" },
		{ 0x8F8B86, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Crush\x4)" },
		{ 0x8F8B87, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Crush\x8)" },
		{ 0x8F8B88, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Crush\x12)" },
		{ 0x8F8B89, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Crush\x24)" },
		{ 0x8F8B8A, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Crush\x48)" },
		{ 0x8F8B8B, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Crush\x96)" },

		// Moans: Growth (8)
		{ 0x8F8B8C, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Growth\Normal)" },
		{ 0x8F8B8D, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Growth\x2)" },
		{ 0x8F8B8E, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Growth\x4)" },
		{ 0x8F8B8F, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Growth\x8)" },
		{ 0x8F8B90, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Growth\x12)" },
		{ 0x8F8B91, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Growth\x24)" },
		{ 0x8F8B92, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Growth\x48)" },
		{ 0x8F8B93, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Growth\x96)" },

		// Moans: Vore (8 — upstream x96 points to x48)
		{ 0x8F8B94, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Vore\Normal)" },
		{ 0x8F8B95, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Vore\x2)" },
		{ 0x8F8B96, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Vore\x4)" },
		{ 0x8F8B97, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Vore\x8)" },
		{ 0x8F8B98, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Vore\x12)" },
		{ 0x8F8B99, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Vore\x24)" },
		{ 0x8F8B9A, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Vore\x48)" },
		{ 0x8F8B9B, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\Vore\x48)" },

		// Moans: TearClothes (8)
		{ 0x8F8BAC, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\TearClothes\Normal)" },
		{ 0x8F8BAD, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\TearClothes\x2)" },
		{ 0x8F8BAE, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\TearClothes\x4)" },
		{ 0x8F8BAF, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\TearClothes\x8)" },
		{ 0x8F8BB0, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\TearClothes\x12)" },
		{ 0x8F8BB1, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\TearClothes\x24)" },
		{ 0x8F8BB2, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\TearClothes\x48)" },
		{ 0x8F8BB3, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\TearClothes\x96)" },

		// Moans: HugDrain (8)
		{ 0x8FDCB4, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\HugDrain\Normal)" },
		{ 0x8FDCB5, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\HugDrain\x2)" },
		{ 0x8FDCB6, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\HugDrain\x4)" },
		{ 0x8FDCB7, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\HugDrain\x8)" },
		{ 0x8FDCB8, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\HugDrain\x12)" },
		{ 0x8FDCB9, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\HugDrain\x24)" },
		{ 0x8FDCBA, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\HugDrain\x48)" },
		{ 0x8FDCBB, AudioGroupKind::kMoan, R"(Moans_Laughs\Moans\HugDrain\x96)" },
	};

	std::string ToLowerAscii(std::string a_str) {
		for (char& ch : a_str) {
			if (ch >= 'A' && ch <= 'Z') {
				ch = static_cast<char>(ch + ('a' - 'A'));
			}
		}
		return a_str;
	}

	std::string NormalizeSkyrimPath(std::string a_path) {
		for (char& ch : a_path) {
			if (ch == '/') {
				ch = '\\';
			} else if (ch >= 'A' && ch <= 'Z') {
				ch = static_cast<char>(ch + ('a' - 'A'));
			}
		}
		return a_path;
	}

	bool GenerateResourceID(RE::BSResource::ID& a_out, const char* a_path) {
		static const auto addr = Hooks::RelocationIDEx(68635, 69979, 69979, 68635).address();
		if (!addr || !a_path || a_path[0] == '\0') {
			return false;
		}
		using func_t = void (*)(RE::BSResource::ID*, const char*);
		reinterpret_cast<func_t>(addr)(&a_out, a_path);
		return true;
	}

	bool ResourceIDEquals(const RE::BSResource::ID& a_lhs, const RE::BSResource::ID& a_rhs) {
		return a_lhs.file == a_rhs.file &&
			a_lhs.dir == a_rhs.dir &&
			std::memcmp(a_lhs.ext, a_rhs.ext, sizeof(a_lhs.ext)) == 0;
	}

	bool IsGroupEnabledInConfig(AudioGroupKind a_kind) {
		const auto& ov = GTS::Config::Extensions.Overrides;
		if (!ov.bEnableAudioOverride) {
			return false;
		}
		switch (a_kind) {
			case AudioGroupKind::kWalk:     return ov.bAudioWalkFootsteps;
			case AudioGroupKind::kStomp:    return ov.bAudioStomps;
			case AudioGroupKind::kJumpLand: return ov.bAudioJumpLands;
			case AudioGroupKind::kLaugh:    return ov.bAudioLaughs;
			case AudioGroupKind::kMoan:     return ov.bAudioMoans;
			default:                        return false;
		}
	}

	std::string ExtractJsonStringField(const std::string& a_json, const std::string& a_key) {
		const std::string needle = "\"" + a_key + "\"";
		size_t pos = a_json.find(needle);
		if (pos == std::string::npos) {
			return {};
		}
		pos = a_json.find(':', pos + needle.size());
		if (pos == std::string::npos) {
			return {};
		}
		pos = a_json.find('"', pos + 1);
		if (pos == std::string::npos) {
			return {};
		}
		++pos;
		std::string out;
		while (pos < a_json.size()) {
			const char c = a_json[pos++];
			if (c == '\\' && pos < a_json.size()) {
				out.push_back(a_json[pos++]);
				continue;
			}
			if (c == '"') {
				break;
			}
			out.push_back(c);
		}
		return out;
	}

	int32_t ExtractJsonIntField(const std::string& a_json, const std::string& a_key, int32_t a_default = 0) {
		const std::string needle = "\"" + a_key + "\"";
		size_t pos = a_json.find(needle);
		if (pos == std::string::npos) {
			return a_default;
		}
		pos = a_json.find(':', pos + needle.size());
		if (pos == std::string::npos) {
			return a_default;
		}
		++pos;
		while (pos < a_json.size() && (a_json[pos] == ' ' || a_json[pos] == '\t' || a_json[pos] == '\r' || a_json[pos] == '\n')) {
			++pos;
		}
		try {
			return std::stoi(a_json.substr(pos));
		} catch (...) {
			return a_default;
		}
	}

	void ScanOarRootLocked(
		const std::filesystem::path& a_root,
		const char* a_conditionName,
		std::vector<GTS::Ext::OverrideManager::OarSubmodInfo>& a_outSubmods,
		size_t& a_outTotalHkx
	) {
		a_outSubmods.clear();
		a_outTotalHkx = 0;

		std::error_code ec;
		if (!std::filesystem::exists(a_root, ec) || !std::filesystem::is_directory(a_root, ec)) {
			return;
		}

		for (const auto& entry : std::filesystem::directory_iterator(a_root, ec)) {
			if (ec || !entry.is_directory(ec)) {
				continue;
			}

			GTS::Ext::OverrideManager::OarSubmodInfo info;
			info.FolderName = entry.path().filename().string();
			info.DisplayName = info.FolderName;

			const auto cfgPath = entry.path() / "config.json";
			if (std::filesystem::exists(cfgPath, ec) && !ec) {
				std::ifstream ifs(cfgPath);
				if (ifs) {
					std::ostringstream oss;
					oss << ifs.rdbuf();
					const std::string jsonText = oss.str();
					const std::string parsedName = ExtractJsonStringField(jsonText, "name");
					if (!parsedName.empty()) {
						info.DisplayName = parsedName;
					}
					info.Priority = ExtractJsonIntField(jsonText, "priority", 0);
					info.HasRuntimeCondition = (a_conditionName && jsonText.find(a_conditionName) != std::string::npos);
				}
			}

			size_t hkxCount = 0;
			for (const auto& f : std::filesystem::recursive_directory_iterator(entry.path(), ec)) {
				if (ec) {
					break;
				}
				if (f.is_regular_file(ec)) {
					if (ToLowerAscii(f.path().extension().string()) == ".hkx") {
						++hkxCount;
					}
				}
			}
			info.HkxCount = hkxCount;
			a_outTotalHkx += hkxCount;
			a_outSubmods.push_back(std::move(info));
		}

		std::ranges::sort(a_outSubmods, [](const auto& a, const auto& b) {
			if (a.Priority != b.Priority) {
				return a.Priority > b.Priority;
			}
			return a.FolderName < b.FolderName;
		});
	}

	void ScanOarSubmodsLocked() {
		const std::filesystem::path oarBase = std::filesystem::path("Data") /
			"meshes" / "actors" / "character" / "animations" / "OpenAnimationReplacer";
		ScanOarRootLocked(oarBase / "GTS_Male_SAM", "GTSMaleAnimOverride", g_oarSubmods, g_totalOarHkxCount);
		ScanOarRootLocked(oarBase / "GTS_Custom_Anim", "GTSCustomAnimOverride", g_customOarSubmods, g_totalCustomOarHkxCount);
	}

	bool VerifyAudioPathPrefixLocked() {
		g_audioPathVerified = false;
		g_audioPathPrefix.clear();

		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh) {
			g_audioStatusText = "TESDataHandler 未就绪";
			return false;
		}

		auto* probeForm = dh->LookupForm<RE::BGSSoundDescriptorForm>(0x615875, "GTS.esp");
		auto* probeDef = probeForm ? skyrim_cast<RE::BGSStandardSoundDef*>(probeForm->soundDescriptor) : nullptr;
		if (!probeDef || probeDef->soundFiles.empty()) {
			g_audioStatusText = "未找到 GTS.esp 基准音效描述符";
			return false;
		}

		constexpr const char* kCandidates[] = { "", "data\\" };
		constexpr const char* kProbeFiles[] = {
			R"(sound\fx\gts\effects\footsteps\highheels\x2\2x_hh_1.wav)",
			R"(sound\fx\gts\effects\footsteps\highheels\x2\2x_hh_2.wav)",
			R"(sound\fx\gts\effects\footsteps\highheels\x2\2x_hh_3.wav)",
			R"(sound\fx\gts\effects\footsteps\highheels\x2\2x_hh_4.wav)",
		};

		for (const char* prefix : kCandidates) {
			for (const char* rel : kProbeFiles) {
				const std::string full = std::string(prefix) + rel;
				RE::BSResource::ID probeID{};
				if (!GenerateResourceID(probeID, full.c_str())) {
					g_audioStatusText = "BSResource::ID::GenerateFromPath 地址不可用";
					return false;
				}
				for (const auto& sf : probeDef->soundFiles) {
					if (ResourceIDEquals(sf, probeID)) {
						g_audioPathVerified = true;
						g_audioPathPrefix = prefix;
						g_audioStatusText = fmt::format("已校验引擎路径前缀 ('{}')", prefix[0] ? prefix : "<Sound\\...>");
						logger::info("[OverrideManager] Verified BSResource::ID prefix '{}' against GTSSoundFootstepHighHeels_2x", prefix);
						return true;
					}
				}
			}
		}

		g_audioStatusText = "路径哈希自检未匹配，已保护原版音效不被改动";
		logger::warn("[OverrideManager] BSResource::ID self-check failed against GTSSoundFootstepHighHeels_2x; runtime audio swap disabled for safety.");
		return false;
	}

	void ScanRexzillaAudioForEntriesLocked() {
		const std::filesystem::path rexDiskRoot = std::filesystem::path("Data") / "Sound" / "fx" / "GTS" / "Rexzilla";
		std::error_code ec;
		const bool rootExists = std::filesystem::exists(rexDiskRoot, ec) && std::filesystem::is_directory(rexDiskRoot, ec);

		for (auto& entry : g_managedSndrs) {
			entry.RexIDs.clear();
			if (!g_audioPathVerified || !rootExists) {
				continue;
			}

			const std::filesystem::path subDir = rexDiskRoot / entry.RexRelDir;
			if (!std::filesystem::exists(subDir, ec) || !std::filesystem::is_directory(subDir, ec)) {
				continue;
			}

			std::vector<std::string> wavNames;
			for (const auto& f : std::filesystem::directory_iterator(subDir, ec)) {
				if (ec) {
					break;
				}
				if (f.is_regular_file(ec) && ToLowerAscii(f.path().extension().string()) == ".wav") {
					wavNames.push_back(f.path().filename().string());
				}
			}

			std::ranges::sort(wavNames, [](const std::string& a, const std::string& b) {
				return ToLowerAscii(a) < ToLowerAscii(b);
			});

			for (const auto& fileName : wavNames) {
				const std::string enginePath = NormalizeSkyrimPath(
					g_audioPathPrefix + R"(sound\fx\gts\rexzilla\)" + entry.RexRelDir + "\\" + fileName
				);
				RE::BSResource::ID id{};
				if (GenerateResourceID(id, enginePath.c_str())) {
					entry.RexIDs.push_back(id);
				}
			}
		}
	}

	void ApplyAudioOverridesNowLocked(bool a_forceReapply = false) {
		size_t stompActive = 0;
		size_t jumpActive = 0;
		size_t totalActive = 0;
		size_t totalReady = 0;

		for (size_t idx = 0; idx < g_managedSndrs.size(); ++idx) {
			auto& entry = g_managedSndrs[idx];
			if (!entry.Def || entry.OriginalIDs.empty()) {
				if (idx < g_entryRexActiveCount && g_entryRexActive) {
					g_entryRexActive[idx].store(false, std::memory_order_relaxed);
				}
				continue;
			}
			if (!entry.RexIDs.empty()) {
				++totalReady;
			}

			const bool wantRex = g_audioPathVerified &&
				IsGroupEnabledInConfig(entry.Group) &&
				!entry.RexIDs.empty();

			if (a_forceReapply || entry.CurrentlyRex != wantRex) {
				const std::uint32_t count = entry.Def->soundFiles.size();
				if (wantRex) {
					for (std::uint32_t i = 0; i < count; ++i) {
						entry.Def->soundFiles[i] = entry.RexIDs[i % entry.RexIDs.size()];
					}
					entry.CurrentlyRex = true;
				} else {
					const std::uint32_t restoreCount = std::min<std::uint32_t>(
						count,
						static_cast<std::uint32_t>(entry.OriginalIDs.size())
					);
					for (std::uint32_t i = 0; i < restoreCount; ++i) {
						entry.Def->soundFiles[i] = entry.OriginalIDs[i];
					}
					entry.CurrentlyRex = false;
				}
			}

			if (idx < g_entryRexActiveCount && g_entryRexActive) {
				g_entryRexActive[idx].store(entry.CurrentlyRex, std::memory_order_relaxed);
			}

			if (entry.CurrentlyRex) {
				++totalActive;
				if (entry.Group == AudioGroupKind::kStomp) {
					++stompActive;
				} else if (entry.Group == AudioGroupKind::kJumpLand) {
					++jumpActive;
				}
			}
		}

		g_rexzillaStompActive.store(stompActive > 0, std::memory_order_relaxed);
		g_rexzillaJumpLandActive.store(jumpActive > 0, std::memory_order_relaxed);

		if (g_audioPathVerified) {
			if (totalReady == 0) {
				g_audioStatusText = "未检测到 Data/Sound/fx/GTS/Rexzilla/ 音效包";
			} else if (!GTS::Config::Extensions.Overrides.bEnableAudioOverride) {
				g_audioStatusText = fmt::format("已关闭（已恢复原版 GTS 音效，就绪 {} 个 SNDR）", totalReady);
			} else {
				g_audioStatusText = fmt::format("实时热替换生效中（{} / {} 个 SNDR）", totalActive, totalReady);
			}
		}
		RefreshUiSnapshotLocked();
	}

	void RefreshUiSnapshotLocked() {
		using GTS::Ext::OverrideManager::OverrideSnapshot;

		auto snap = std::make_shared<OverrideSnapshot>();
		snap->OarApiConnected = g_oarApiConnected;
		snap->CustomOarApiConnected = g_customOarApiConnected;
		snap->OarStatusText = g_oarStatusText;
		snap->AnimOverrideActive = g_animOverrideActive.load(std::memory_order_relaxed);
		snap->CustomAnimOverrideActive = g_customAnimOverrideActive.load(std::memory_order_relaxed);
		snap->TotalOarHkxCount = g_totalOarHkxCount;
		snap->OarSubmods = g_oarSubmods;
		snap->TotalCustomOarHkxCount = g_totalCustomOarHkxCount;
		snap->CustomOarSubmods = g_customOarSubmods;
		snap->AudioPathVerified = g_audioPathVerified;
		snap->AudioPathPrefix = g_audioPathPrefix;
		snap->AudioStatusText = g_audioStatusText;
		snap->FemaleUnlockActive = g_femaleUnlockActive.load(std::memory_order_relaxed);

		constexpr const char* kGroupKeys[] = { "walk", "stomp", "jumpland", "laugh", "moan" };
		constexpr const char* kGroupNames[] = {
			"行走脚步",
			"轻/重踩踏",
			"跳跃落地",
			"笑声/战吼",
			"成长/吞噬/喘息"
		};
		constexpr const char* kGroupTargets[] = {
			"HighHeels + HighHeels_Alt (x1.5 ~ x96+)",
			"Stomps/Light + Strong (x2 ~ x96+) + HeavyStomp",
			"JumpLands (x2 ~ x96+) + FootstepLand_L",
			"Laugh_Crush / Struggle / Overkill / Superiority",
			"Moan_Absorption / Crush / Growth / Vore / RipCloth / HugDrain"
		};

		snap->AudioGroups.resize(static_cast<size_t>(AudioGroupKind::kTotal));
		for (size_t i = 0; i < snap->AudioGroups.size(); ++i) {
			auto& group = snap->AudioGroups[i];
			group.GroupKey = kGroupKeys[i];
			group.DisplayName = kGroupNames[i];
			group.TargetSummary = kGroupTargets[i];
			group.Enabled = IsGroupEnabledInConfig(static_cast<AudioGroupKind>(i));
		}

		std::unordered_set<std::string> countedRexDirs;
		for (const auto& entry : g_managedSndrs) {
			const size_t groupIndex = static_cast<size_t>(entry.Group);
			if (groupIndex >= snap->AudioGroups.size()) {
				continue;
			}

			auto& group = snap->AudioGroups[groupIndex];
			++group.TotalSndrs;
			++snap->TotalManagedSndrs;
			if (!entry.RexIDs.empty()) {
				++group.ReadySndrs;
				const std::string dirKey = ToLowerAscii(entry.RexRelDir);
				if (countedRexDirs.insert(dirKey).second) {
					group.RexWavFiles += entry.RexIDs.size();
					snap->TotalRexWavFiles += entry.RexIDs.size();
				}
			}
			if (entry.CurrentlyRex) {
				++group.ActiveSndrs;
				++snap->TotalActiveSndrs;
			}
		}

		std::shared_ptr<const OverrideSnapshot> immutableSnapshot = std::move(snap);
		std::atomic_store_explicit(&g_uiSnapshot, std::move(immutableSnapshot), std::memory_order_release);
	}

	void InitMixerSlot(MixerCategorySlot& a_slot, RE::TESDataHandler* a_dh, RE::FormID a_id, const char* a_mod) {
		if (!a_dh) {
			return;
		}
		if (auto* cat = a_dh->LookupForm<RE::BGSSoundCategory>(a_id, a_mod)) {
			a_slot.Category = cat;
			a_slot.OriginalVolume = std::clamp(cat->GetCategoryVolume(), 0.0f, 1.0f);
		}
	}

	void ApplyMixerSlot(const MixerCategorySlot& a_slot, float a_vol) {
		if (a_slot.Category) {
			a_slot.Category->SetCategoryVolume(std::clamp(a_vol, 0.0f, 1.0f));
		}
	}

	void InitGameAudioMixerLocked(RE::TESDataHandler* a_dh) {
		g_mixerHandles = {};
		if (!a_dh) {
			g_mixerReady.store(false, std::memory_order_relaxed);
			return;
		}

		InitMixerSlot(g_mixerHandles.Music,              a_dh, 0x00071E64, "Skyrim.esm");
		InitMixerSlot(g_mixerHandles.Ambient,            a_dh, 0x0007F80B, "Skyrim.esm");
		InitMixerSlot(g_mixerHandles.AmbientRoom,        a_dh, 0x00071E63, "Skyrim.esm");
		InitMixerSlot(g_mixerHandles.VoiceNPC,           a_dh, 0x000876BD, "Skyrim.esm");
		InitMixerSlot(g_mixerHandles.GameSFX,            a_dh, 0x000172A1, "Skyrim.esm");
		InitMixerSlot(g_mixerHandles.GameFootsteps,      a_dh, 0x000F5FFC, "Skyrim.esm");
		InitMixerSlot(g_mixerHandles.GameFootstepsNPC,   a_dh, 0x00000F72, "Skyrim.esm");

		InitMixerSlot(g_mixerHandles.GTSFootsteps,       a_dh, 0x7913DB, "GTS.esp");
		InitMixerSlot(g_mixerHandles.GTSFootstepEffects, a_dh, 0x7964DE, "GTS.esp");
		InitMixerSlot(g_mixerHandles.GTSVoice,           a_dh, 0x7913DA, "GTS.esp");
		InitMixerSlot(g_mixerHandles.GTSEffects,         a_dh, 0x7913DC, "GTS.esp");
		InitMixerSlot(g_mixerHandles.GTSGoreImpacts,     a_dh, 0x7964DD, "GTS.esp");

		g_mixerHandles.Initialized = (g_mixerHandles.Music.Category != nullptr) ||
			(g_mixerHandles.GameSFX.Category != nullptr) ||
			(g_mixerHandles.GTSFootsteps.Category != nullptr);
		g_mixerReady.store(g_mixerHandles.Initialized, std::memory_order_relaxed);
	}

	void ApplyGameAudioMixerNowLocked() {
		if (!g_mixerHandles.Initialized) {
			return;
		}
		const auto& m = GTS::Config::Extensions.GameAudioMixer;
		if (m.bEnable) {
			ApplyMixerSlot(g_mixerHandles.Music,              m.fMusic);
			ApplyMixerSlot(g_mixerHandles.Ambient,            m.fAmbient);
			ApplyMixerSlot(g_mixerHandles.AmbientRoom,        m.fAmbient);
			ApplyMixerSlot(g_mixerHandles.VoiceNPC,           m.fVoiceNPC);
			ApplyMixerSlot(g_mixerHandles.GameSFX,            m.fGameSFX);
			ApplyMixerSlot(g_mixerHandles.GameFootsteps,      m.fGameFootsteps);
			ApplyMixerSlot(g_mixerHandles.GameFootstepsNPC,   m.fGameFootsteps);
			ApplyMixerSlot(g_mixerHandles.GTSFootsteps,       m.fGTSFootsteps);
			ApplyMixerSlot(g_mixerHandles.GTSFootstepEffects, m.fGTSFootstepEffects);
			ApplyMixerSlot(g_mixerHandles.GTSVoice,           m.fGTSVoice);
			ApplyMixerSlot(g_mixerHandles.GTSEffects,         m.fGTSEffects);
			ApplyMixerSlot(g_mixerHandles.GTSGoreImpacts,     m.fGTSEffects);
			g_mixerWasApplied = true;
		} else if (g_mixerWasApplied) {
			ApplyMixerSlot(g_mixerHandles.Music,              g_mixerHandles.Music.OriginalVolume);
			ApplyMixerSlot(g_mixerHandles.Ambient,            g_mixerHandles.Ambient.OriginalVolume);
			ApplyMixerSlot(g_mixerHandles.AmbientRoom,        g_mixerHandles.AmbientRoom.OriginalVolume);
			ApplyMixerSlot(g_mixerHandles.VoiceNPC,           g_mixerHandles.VoiceNPC.OriginalVolume);
			ApplyMixerSlot(g_mixerHandles.GameSFX,            g_mixerHandles.GameSFX.OriginalVolume);
			ApplyMixerSlot(g_mixerHandles.GameFootsteps,      g_mixerHandles.GameFootsteps.OriginalVolume);
			ApplyMixerSlot(g_mixerHandles.GameFootstepsNPC,   g_mixerHandles.GameFootstepsNPC.OriginalVolume);
			ApplyMixerSlot(g_mixerHandles.GTSFootsteps,       g_mixerHandles.GTSFootsteps.OriginalVolume);
			ApplyMixerSlot(g_mixerHandles.GTSFootstepEffects, g_mixerHandles.GTSFootstepEffects.OriginalVolume);
			ApplyMixerSlot(g_mixerHandles.GTSVoice,           g_mixerHandles.GTSVoice.OriginalVolume);
			ApplyMixerSlot(g_mixerHandles.GTSEffects,         g_mixerHandles.GTSEffects.OriginalVolume);
			ApplyMixerSlot(g_mixerHandles.GTSGoreImpacts,     g_mixerHandles.GTSGoreImpacts.OriginalVolume);
			g_mixerWasApplied = false;
		}
	}

	class GTSMaleAnimOverrideCondition : public ::Conditions::CustomCondition {
	public:
		constexpr static inline std::string_view CONDITION_NAME = "GTSMaleAnimOverride"sv;

		RE::BSString GetName() const override { return CONDITION_NAME.data(); }
		RE::BSString GetDescription() const override {
			return "Returns true when GTS Extensions Animation Override (Male SAM) is enabled."sv.data();
		}
		constexpr REL::Version GetRequiredVersion() const override { return { 1, 0, 0, 0 }; }

		RE::BSString GetCurrent([[maybe_unused]] RE::TESObjectREFR* a_refr) const override {
			return g_animOverrideActive.load(std::memory_order_relaxed) ? "Enabled" : "Disabled";
		}

	protected:
		bool EvaluateImpl(
			[[maybe_unused]] RE::TESObjectREFR* a_refr,
			[[maybe_unused]] RE::hkbClipGenerator* a_clipGenerator,
			[[maybe_unused]] void* a_subMod
		) const override {
			return g_animOverrideActive.load(std::memory_order_relaxed);
		}
	};

	class GTSCustomAnimOverrideCondition : public ::Conditions::CustomCondition {
	public:
		constexpr static inline std::string_view CONDITION_NAME = "GTSCustomAnimOverride"sv;

		RE::BSString GetName() const override { return CONDITION_NAME.data(); }
		RE::BSString GetDescription() const override {
			return "Returns true when GTS Extensions Custom Animations override is enabled."sv.data();
		}
		constexpr REL::Version GetRequiredVersion() const override { return { 1, 0, 0, 0 }; }

		RE::BSString GetCurrent([[maybe_unused]] RE::TESObjectREFR* a_refr) const override {
			return g_customAnimOverrideActive.load(std::memory_order_relaxed) ? "Enabled" : "Disabled";
		}

	protected:
		bool EvaluateImpl(
			[[maybe_unused]] RE::TESObjectREFR* a_refr,
			[[maybe_unused]] RE::hkbClipGenerator* a_clipGenerator,
			[[maybe_unused]] void* a_subMod
		) const override {
			return g_customAnimOverrideActive.load(std::memory_order_relaxed);
		}
	};

}

namespace GTS::Ext::OverrideManager {

	void OnPostLoad() {
		std::scoped_lock lock(g_stateMutex);
		g_animOverrideActive.store(Config::Extensions.Overrides.bEnableAnimationOverride, std::memory_order_relaxed);
		g_customAnimOverrideActive.store(Config::Extensions.Overrides.bEnableCustomAnimations, std::memory_order_relaxed);
		g_femaleUnlockActive.store(Config::Extensions.Overrides.bUnlockFemaleRestrictions && Config::General.bEnableMales, std::memory_order_relaxed);

		OAR_API::Conditions::GetAPI(OAR_API::Conditions::InterfaceVersion::Latest);
		if (!g_oarConditionsInterface) {
			g_oarApiConnected = false;
			g_customOarApiConnected = false;
			g_oarStatusText = "未检测到 OpenAnimationReplacer.dll（动画覆盖开关无法控制 OAR）";
			RefreshUiSnapshotLocked();
			logger::warn("[OverrideManager] OpenAnimationReplacer Conditions API unavailable.");
			return;
		}

		const auto resMale = OAR_API::Conditions::AddCustomCondition<GTSMaleAnimOverrideCondition>();
		g_oarApiConnected = (resMale == OAR_API::Conditions::APIResult::OK ||
			resMale == OAR_API::Conditions::APIResult::AlreadyRegistered);
		if (resMale == OAR_API::Conditions::APIResult::OK) {
			logger::info("[OverrideManager] Registered OAR custom condition: GTSMaleAnimOverride");
		} else if (resMale == OAR_API::Conditions::APIResult::AlreadyRegistered) {
			logger::warn("[OverrideManager] OAR custom condition GTSMaleAnimOverride was already registered.");
		} else {
			logger::error("[OverrideManager] OAR custom condition GTSMaleAnimOverride registration failed ({}).", static_cast<int>(resMale));
		}

		const auto resCustom = OAR_API::Conditions::AddCustomCondition<GTSCustomAnimOverrideCondition>();
		g_customOarApiConnected = (resCustom == OAR_API::Conditions::APIResult::OK ||
			resCustom == OAR_API::Conditions::APIResult::AlreadyRegistered);
		if (resCustom == OAR_API::Conditions::APIResult::OK) {
			logger::info("[OverrideManager] Registered OAR custom condition: GTSCustomAnimOverride");
		} else if (resCustom == OAR_API::Conditions::APIResult::AlreadyRegistered) {
			logger::warn("[OverrideManager] OAR custom condition GTSCustomAnimOverride was already registered.");
		} else {
			logger::error("[OverrideManager] OAR custom condition GTSCustomAnimOverride registration failed ({}).", static_cast<int>(resCustom));
		}

		if (g_oarApiConnected && g_customOarApiConnected) {
			g_oarStatusText = "已接入 OAR 实时条件 GTSMaleAnimOverride + GTSCustomAnimOverride";
		} else if (g_oarApiConnected) {
			g_oarStatusText = "已接入 GTSMaleAnimOverride（GTSCustomAnimOverride 注册失败）";
		} else if (g_customOarApiConnected) {
			g_oarStatusText = "已接入 GTSCustomAnimOverride（GTSMaleAnimOverride 注册失败）";
		} else {
			g_oarStatusText = "OAR 自定义条件注册失败";
		}
		RefreshUiSnapshotLocked();
	}

	void OnDataLoaded() {
		std::scoped_lock lock(g_stateMutex);
		g_dataLoaded = true;

		ScanOarSubmodsLocked();

		g_managedSndrs.clear();
		g_descriptorMapReady.store(false, std::memory_order_release);
		g_descriptorGroupMap.clear();
		g_entryRexActive.reset();
		g_entryRexActiveCount = 0;
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (dh) {
			g_managedSndrs.reserve(std::size(kManagedSndrs));
			for (const auto& spec : kManagedSndrs) {
				auto* form = dh->LookupForm<RE::BGSSoundDescriptorForm>(spec.LocalFormID, "GTS.esp");
				auto* def = form ? skyrim_cast<RE::BGSStandardSoundDef*>(form->soundDescriptor) : nullptr;
				if (!form || !def || def->soundFiles.empty()) {
					continue;
				}
				const size_t entryIndex = g_managedSndrs.size();
				ManagedSndrEntry entry;
				entry.LocalFormID = spec.LocalFormID;
				entry.Group = spec.Group;
				entry.RexRelDir = spec.RexRelDir;
				entry.Form = form;
				entry.Def = def;
				entry.OriginalIDs.reserve(def->soundFiles.size());
				for (const auto& sf : def->soundFiles) {
					entry.OriginalIDs.push_back(sf);
				}
				const DescriptorLookupEntry lookup{ spec.Group, entryIndex };
				g_descriptorGroupMap.emplace(static_cast<const RE::BSISoundDescriptor*>(def), lookup);
				g_descriptorGroupMap.emplace(static_cast<const RE::BSISoundDescriptor*>(form), lookup);
				g_managedSndrs.push_back(std::move(entry));
			}
			g_entryRexActiveCount = g_managedSndrs.size();
			if (g_entryRexActiveCount > 0) {
				g_entryRexActive = std::make_unique<std::atomic<bool>[]>(g_entryRexActiveCount);
				for (size_t i = 0; i < g_entryRexActiveCount; ++i) {
					g_entryRexActive[i].store(false, std::memory_order_relaxed);
				}
			}
			InitGameAudioMixerLocked(dh);
		}
		g_descriptorMapReady.store(true, std::memory_order_release);

		VerifyAudioPathPrefixLocked();
		ScanRexzillaAudioForEntriesLocked();

		const auto& ov = Config::Extensions.Overrides;
		g_animOverrideActive.store(ov.bEnableAnimationOverride, std::memory_order_relaxed);
		g_customAnimOverrideActive.store(ov.bEnableCustomAnimations, std::memory_order_relaxed);
		g_femaleUnlockActive.store(ov.bUnlockFemaleRestrictions && Config::General.bEnableMales, std::memory_order_relaxed);
		ApplyAudioOverridesNowLocked();
		ApplyGameAudioMixerNowLocked();

		logger::info(
			"[OverrideManager] DataLoaded: OAR SAM submods={} ({} hkx), Custom submods={} ({} hkx), managed SNDRs={}, pathVerified={}, stompRex={}, jumpRex={}",
			g_oarSubmods.size(),
			g_totalOarHkxCount,
			g_customOarSubmods.size(),
			g_totalCustomOarHkxCount,
			g_managedSndrs.size(),
			g_audioPathVerified,
			g_rexzillaStompActive.load(std::memory_order_relaxed),
			g_rexzillaJumpLandActive.load(std::memory_order_relaxed)
		);
	}

	void SyncWithConfig(bool a_queueAudioToMainThread) {
		const auto& ov = Config::Extensions.Overrides;
		g_animOverrideActive.store(ov.bEnableAnimationOverride, std::memory_order_relaxed);
		g_customAnimOverrideActive.store(ov.bEnableCustomAnimations, std::memory_order_relaxed);
		g_femaleUnlockActive.store(ov.bUnlockFemaleRestrictions && Config::General.bEnableMales, std::memory_order_relaxed);

		if (a_queueAudioToMainThread) {
			{
				std::scoped_lock lock(g_stateMutex);
				RefreshUiSnapshotLocked();
			}
			if (auto* tasks = SKSE::GetTaskInterface()) {
				tasks->AddTask([]() {
					std::scoped_lock lock(g_stateMutex);
					if (g_dataLoaded) {
						ApplyAudioOverridesNowLocked();
						ApplyGameAudioMixerNowLocked();
					}
				});
				return;
			}
		}

		std::scoped_lock lock(g_stateMutex);
		if (g_dataLoaded) {
			ApplyAudioOverridesNowLocked();
			ApplyGameAudioMixerNowLocked();
		}
		RefreshUiSnapshotLocked();
	}

	void SyncGameAudioMixer(bool a_queueToMainThread) {
		if (a_queueToMainThread) {
			if (auto* tasks = SKSE::GetTaskInterface()) {
				tasks->AddTask([]() {
					std::scoped_lock lock(g_stateMutex);
					if (g_dataLoaded) {
						ApplyGameAudioMixerNowLocked();
					}
				});
				return;
			}
		}

		std::scoped_lock lock(g_stateMutex);
		if (g_dataLoaded) {
			ApplyGameAudioMixerNowLocked();
		}
	}

	void CaptureCurrentGameAudioMixer() {
		std::scoped_lock lock(g_stateMutex);
		if (!g_mixerHandles.Initialized) {
			return;
		}
		auto& m = Config::Extensions.GameAudioMixer;
		if (g_mixerHandles.Music.Category)              m.fMusic              = std::clamp(g_mixerHandles.Music.Category->GetCategoryVolume(), 0.0f, 1.0f);
		if (g_mixerHandles.Ambient.Category)            m.fAmbient            = std::clamp(g_mixerHandles.Ambient.Category->GetCategoryVolume(), 0.0f, 1.0f);
		if (g_mixerHandles.VoiceNPC.Category)           m.fVoiceNPC           = std::clamp(g_mixerHandles.VoiceNPC.Category->GetCategoryVolume(), 0.0f, 1.0f);
		if (g_mixerHandles.GameSFX.Category)            m.fGameSFX            = std::clamp(g_mixerHandles.GameSFX.Category->GetCategoryVolume(), 0.0f, 1.0f);
		if (g_mixerHandles.GameFootsteps.Category)      m.fGameFootsteps      = std::clamp(g_mixerHandles.GameFootsteps.Category->GetCategoryVolume(), 0.0f, 1.0f);
		if (g_mixerHandles.GTSFootsteps.Category)       m.fGTSFootsteps       = std::clamp(g_mixerHandles.GTSFootsteps.Category->GetCategoryVolume(), 0.0f, 1.0f);
		if (g_mixerHandles.GTSFootstepEffects.Category) m.fGTSFootstepEffects = std::clamp(g_mixerHandles.GTSFootstepEffects.Category->GetCategoryVolume(), 0.0f, 1.0f);
		if (g_mixerHandles.GTSVoice.Category)           m.fGTSVoice           = std::clamp(g_mixerHandles.GTSVoice.Category->GetCategoryVolume(), 0.0f, 1.0f);
		if (g_mixerHandles.GTSEffects.Category)         m.fGTSEffects         = std::clamp(g_mixerHandles.GTSEffects.Category->GetCategoryVolume(), 0.0f, 1.0f);
	}

	void RestoreOriginalGameAudioMixer() {
		{
			std::scoped_lock lock(g_stateMutex);
			if (!g_mixerHandles.Initialized) {
				return;
			}
			auto& m = Config::Extensions.GameAudioMixer;
			m.bEnable             = false;
			m.fMusic              = g_mixerHandles.Music.OriginalVolume;
			m.fAmbient            = g_mixerHandles.Ambient.OriginalVolume;
			m.fVoiceNPC           = g_mixerHandles.VoiceNPC.OriginalVolume;
			m.fGameSFX            = g_mixerHandles.GameSFX.OriginalVolume;
			m.fGameFootsteps      = g_mixerHandles.GameFootsteps.OriginalVolume;
			m.fGTSFootsteps       = g_mixerHandles.GTSFootsteps.OriginalVolume;
			m.fGTSFootstepEffects = g_mixerHandles.GTSFootstepEffects.OriginalVolume;
			m.fGTSVoice           = g_mixerHandles.GTSVoice.OriginalVolume;
			m.fGTSEffects         = g_mixerHandles.GTSEffects.OriginalVolume;
			g_mixerWasApplied     = true;
		}
		SyncGameAudioMixer(true);
	}

	bool IsGameAudioMixerReady() noexcept {
		return g_mixerReady.load(std::memory_order_relaxed);
	}

	void SetFemaleUnlockFromGeneral(bool a_enableMales) {
		Config::Extensions.Overrides.bUnlockFemaleRestrictions = a_enableMales;
		std::scoped_lock lock(g_stateMutex);
		g_femaleUnlockActive.store(a_enableMales, std::memory_order_relaxed);
		RefreshUiSnapshotLocked();
	}

	void RescanDiskAssets() {
		{
			std::scoped_lock lock(g_stateMutex);
			const auto& ov = Config::Extensions.Overrides;
			g_animOverrideActive.store(ov.bEnableAnimationOverride, std::memory_order_relaxed);
			g_customAnimOverrideActive.store(ov.bEnableCustomAnimations, std::memory_order_relaxed);
			g_femaleUnlockActive.store(ov.bUnlockFemaleRestrictions && Config::General.bEnableMales, std::memory_order_relaxed);
			ScanOarSubmodsLocked();
			if (g_dataLoaded) {
				if (!g_audioPathVerified) {
					VerifyAudioPathPrefixLocked();
				}
				ScanRexzillaAudioForEntriesLocked();
			}
			RefreshUiSnapshotLocked();
		}

		if (auto* tasks = SKSE::GetTaskInterface()) {
			tasks->AddTask([]() {
				std::scoped_lock lock(g_stateMutex);
				if (g_dataLoaded) {
					ApplyAudioOverridesNowLocked(true);
				}
				RefreshUiSnapshotLocked();
			});
			return;
		}

		std::scoped_lock lock(g_stateMutex);
		if (g_dataLoaded) {
			ApplyAudioOverridesNowLocked(true);
		}
		RefreshUiSnapshotLocked();
	}

	bool IsAnimationOverrideActive() noexcept {
		return g_animOverrideActive.load(std::memory_order_relaxed);
	}

	bool IsCustomAnimationOverrideActive() noexcept {
		return g_customAnimOverrideActive.load(std::memory_order_relaxed);
	}

	bool IsFemaleUnlockActive() noexcept {
		return g_femaleUnlockActive.load(std::memory_order_relaxed);
	}

	bool IsRexzillaStompActive() noexcept {
		return g_rexzillaStompActive.load(std::memory_order_relaxed);
	}

	bool IsRexzillaJumpLandActive() noexcept {
		return g_rexzillaJumpLandActive.load(std::memory_order_relaxed);
	}

	float GetDescriptorVolumeMultiplier(const RE::BSISoundDescriptor* a_desc) noexcept {
		if (!a_desc || !g_descriptorMapReady.load(std::memory_order_acquire) || !g_entryRexActive) {
			return 1.0f;
		}
		const auto it = g_descriptorGroupMap.find(a_desc);
		if (it == g_descriptorGroupMap.end()) {
			return 1.0f;
		}
		const auto& lookup = it->second;
		if (lookup.EntryIndex >= g_entryRexActiveCount ||
			!g_entryRexActive[lookup.EntryIndex].load(std::memory_order_relaxed)) {
			return 1.0f;
		}

		const auto& vol = Config::Extensions.AudioVolumes;
		float groupGain = 1.0f;
		switch (lookup.Group) {
			case AudioGroupKind::kWalk:     groupGain = vol.fWalkGain;     break;
			case AudioGroupKind::kStomp:    groupGain = vol.fStompGain;    break;
			case AudioGroupKind::kJumpLand: groupGain = vol.fJumpLandGain; break;
			case AudioGroupKind::kLaugh:    groupGain = vol.fLaughGain;    break;
			case AudioGroupKind::kMoan:     groupGain = vol.fMoanGain;     break;
			default: break;
		}
		const float master = std::isfinite(vol.fMasterGain) ? std::clamp(vol.fMasterGain, 0.0f, 3.0f) : 1.0f;
		const float group = std::isfinite(groupGain) ? std::clamp(groupGain, 0.0f, 3.0f) : 1.0f;
		return master * group;
	}

	std::shared_ptr<const OverrideSnapshot> GetSnapshot() {
		return std::atomic_load_explicit(&g_uiSnapshot, std::memory_order_acquire);
	}

}
