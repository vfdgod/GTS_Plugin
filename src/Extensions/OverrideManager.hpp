#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace GTS::Ext::OverrideManager {

	struct OarSubmodInfo {
		std::string FolderName;
		std::string DisplayName;
		int32_t Priority = 0;
		size_t HkxCount = 0;
		bool HasRuntimeCondition = false;
	};

	struct AudioGroupSummary {
		std::string GroupKey;
		std::string DisplayName;
		std::string TargetSummary;
		size_t TotalSndrs = 0;
		size_t ReadySndrs = 0;
		size_t ActiveSndrs = 0;
		size_t RexWavFiles = 0;
		bool Enabled = false;
	};

	struct OverrideSnapshot {
		bool OarApiConnected = false;
		bool CustomOarApiConnected = false;
		std::string OarStatusText;
		bool AnimOverrideActive = false;
		bool CustomAnimOverrideActive = false;
		size_t TotalOarHkxCount = 0;
		std::vector<OarSubmodInfo> OarSubmods;
		size_t TotalCustomOarHkxCount = 0;
		std::vector<OarSubmodInfo> CustomOarSubmods;

		bool AudioPathVerified = false;
		std::string AudioPathPrefix;
		std::string AudioStatusText;
		size_t TotalRexWavFiles = 0;
		size_t TotalManagedSndrs = 0;
		size_t TotalActiveSndrs = 0;
		std::vector<AudioGroupSummary> AudioGroups;

		bool FemaleUnlockActive = false;
	};

	void OnPostLoad();
	void OnDataLoaded();
	void SyncWithConfig(bool a_queueAudioToMainThread = true);
	void SetFemaleUnlockFromGeneral(bool a_enableMales);
	void RescanDiskAssets();

	void SyncGameAudioMixer(bool a_queueToMainThread = true);
	void CaptureCurrentGameAudioMixer();
	void RestoreOriginalGameAudioMixer();
	[[nodiscard]] bool IsGameAudioMixerReady() noexcept;

	[[nodiscard]] bool IsAnimationOverrideActive() noexcept;
	[[nodiscard]] bool IsCustomAnimationOverrideActive() noexcept;
	[[nodiscard]] bool IsFemaleUnlockActive() noexcept;
	[[nodiscard]] bool IsRexzillaStompActive() noexcept;
	[[nodiscard]] bool IsRexzillaJumpLandActive() noexcept;
	[[nodiscard]] float GetDescriptorVolumeMultiplier(const RE::BSISoundDescriptor* a_desc) noexcept;

	[[nodiscard]] std::shared_ptr<const OverrideSnapshot> GetSnapshot();

}
