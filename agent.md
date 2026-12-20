# Agent Maintenance Guide (`GTS_Plugin` / `cn-build-v2`)

This repository is a minimal-invasion Chinese extension fork of `Sermitse/GTS_Plugin` for Skyrim Special Edition / Anniversary Edition (`1.6.1170`). Read this before editing C++ code, config structs, or companion MO2 assets.

## 1. Branch & Minimal-Invasion Layout

- **Active branch**: `cn-build-v2`. Leave the legacy `cn-build` branch untouched.
- **Isolation boundary**: Keep new extension logic under `src/Extensions/`, extension settings under `src/Config/Settings/SettingsExtensions.hpp`, and extension UI under `src/UI/Windows/Settings/Categories/Extensions.cpp` (or `src/Extensions/DataEditorUI.cpp`). Keep edits to upstream files minimal and gated behind config flags so future upstream rebases stay clean.
- **Source discovery**: `cmake/AddCXXFiles.cmake` auto-globs `src/**/*.cpp` and `src/**/*.hpp`; new files in `src/Extensions/` compile automatically without editing `CMakeLists.txt`.

## 2. Cloud Build & Compiler Constraints

- **Build environment**: Compiles via GitHub Actions (MSVC C++23, Windows). Watch builds with `gh run watch <run-id> -R vfdgod/GTS_Plugin --exit-status`; successful runs publish `distribution-package` containing `GtsPlugin.dll`. Batch related changes into one push (~11 min/run).
- **CommonLibSSE fork**: Pinned to `Arial6502/CommonLibSSE-NG-GTS` (not stock `CommonLibSSE-NG`). Before using unfamiliar `RE::` fields or enums, verify their exact names and types against the pinned commit in the vcpkg portfile (`vcpkg.json` / `ports/`).
- **`_UNICODE` is defined**: Call ANSI Win32 APIs explicitly (`GetModuleHandleA`, etc.) when passing `const char*`.
- **`boost_ext_reflect` 64-field limit**: Keep every `TOML_SERIALIZABLE` struct small (aim for `<= 12` fields) by nesting sub-structs inside `SettingsExtensions_t`.
- **`PersistentActorData` serialization (`src/Data/Storage/PersistentData.hpp`)**: Uses field-name-hashed `TLVSerializer`. Appending new fields is backwards-compatible with existing SKSE co-saves as long as the struct stays under 64 fields total.
- **No trailing `\` in `//` comments**: MSVC treats a trailing backslash on a single-line comment (for example, Windows paths like `// Data\Sound\fx\...\` ) as a line continuation that silently comments out the next line of code. Use forward slashes (`/`) in path comments.

## 3. Skyrim AE 1.6.1170 Runtime Rules

### ActorValue Safety (CTD Prevention)
- **Always avoid `actor->GetActorValue(av)`**: Direct calls CTD on AE > 1.6.629 due to struct layout changes (see `src/Utils/Actor/AV.cpp`).
- Read current/max values through `GTS::GetAV(actor, av)` and `GTS::GetMaxAV(actor, av)`, and base values through `actor->AsActorValueOwner()->GetBaseActorValue(av)`.
- Queue ActorValue mutations triggered from ImGui onto the main game thread via `SKSE::GetTaskInterface()->AddTask(...)`, capturing `RE::ActorHandle` (never a raw `RE::Actor*`).
- **`AttributeManager` asymmetry (`src/Managers/AttributeManager.cpp`)**: For the Player, `AlterGetBaseAv` adds `GetStolenAttributes_Values()` to `kHealth`, `kMagicka`, and `kStamina`, while `AlterSetBaseAv` only subtracts `transient->HealthBoost` on `kHealth`. Follow the round-trip logic in `src/Extensions/DataEditorUI.cpp` when editing player base vitals.
- **`kSpeedMult` cache refresh**: After modifying `kSpeedMult`, briefly nudge carry weight (`ModAV(kCarryWeight, +0.01f)` then `-0.01f`) so Skyrim recalculates movement speed immediately.

### Audio Engine & Runtime SNDR Hot-Swap
- **0 dB ceiling**: Skyrim's `BSGameSound::SetVolume` and `EffectiveVolume` clamp at `1.0f` (`0 dB`). Runtime multipliers `> 1.0x` boost quieter/smaller-scale sounds up to `1.0f`; to make GTS stand out further, lower vanilla `BGSSoundCategory` channels via `OverrideManager::SyncGameAudioMixer` or raise source WAV RMS.
- **SNDR swapping (`src/Extensions/OverrideManager.cpp`)**:
  - `BSResource::ID::GenerateFromPath` is resolved via `RelocationIDEx(68635, 69979, 69979, 68635)` and self-verified against known `GTS.esp` SNDRs before enabling swaps.
  - Mutate `BGSStandardSoundDef::soundFiles` **in-place** (overwrite existing `BSResource::ID` slots only) on the main game thread via `AddTask`; never resize or reallocate `BSTArray`.
  - Store replacement WAVs in a non-overwriting path (`Data/Sound/fx/GTS/Rexzilla/`) so live toggling between Rexzilla and vanilla GTS works without restarts or overwriting original assets.

### OAR 3.2.1 Custom Condition
- Register `GTSMaleAnimOverride` during `SKSE::MessagingInterface::kPostLoad` via `src/API/External/OAR/`.
- Every companion OAR submod `config.json` referencing `GTSMaleAnimOverride` must set `"essential": 1` so OAR fails closed if the condition is unavailable.

### Female-Restriction Unlock & Bone Fallbacks
- All unlocked female-only checks (`ActorBools.cpp` and male 3BA bone fallbacks `NPC L/R Breast -> Spine2/Spine1`, `NPC L/R Butt -> Pelvis`) must check `Ext::OverrideManager::IsFemaleUnlockActive()` so disabling the override restores vanilla behavior cleanly.

### Extension System Interactions
- **Tiny Calamity simulation power (`1.0 ~ 3.0`)**: `GetCalamityPowerLevel` / `GetCalamityPowerLevelScaled` (`src/Utils/Actor/GTSUtils.cpp`) prioritize `TranData->TinyCalamity_PowerLevel` whenever `HasRealTinyCalamity(giant)` is true, and otherwise fall back to `GetSimulatedTinyCalamityPowerLevel(giant)` (player config or follower `PersistentActorData`).
- **Custom crush threshold**: Route all crush size-difference checks through `GetEffectiveCrushThreshold(giant, actionMultiplier)` in `src/Managers/Damage/Utils/SizeDamageUtils.cpp` (used by `CrushCheck`, `ActionUtils.cpp` HUD icons, `KillMoveHelper.cpp`, and `StompKickSwipeAI.cpp`).
- **ShrinkRecall vs. StompAssist**:
  - `StompAssist::HoldTargetUnderFoot` clears `transient->RecallPauseTimer` immediately on acquisition.
  - `ApplyMovementDelta` (`src/Hooks/Actor/Actor.cpp`) checks `!Ext::IsStompAssistActive(a_actor)` before applying `RecallPauseTimer` freeze.
  - `StompAssist` tracks `{ giantFormID, until, token }` so the same giant can re-acquire targets across rapid consecutive stomps while still preventing cross-giant stealing.
  - `ShrinkRecall::ShouldRecallActor` skips actors currently held by `StompAssist`.

## 4. Extension Module Map

| File | Responsibility |
| --- | --- |
| `src/Config/Settings/SettingsExtensions.hpp` | All custom `TOML_SERIALIZABLE` extension settings structs |
| `src/Extensions/OverrideManager.hpp/.cpp` | OAR condition, Rexzilla SNDR hot-swap, per-category volume gain, `BGSSoundCategory` live mixer, female-restriction unlock gate |
| `src/Extensions/DataEditorUI.cpp` | Player / Crosshair / Follower GTS + vanilla Skyrim ActorValue & 18-skill editor |
| `src/Extensions/ShrinkRecall.hpp/.cpp` | Shrunken target recall, placement, soft pause (`RecallPauseTimer`), auto-recall & notifications |
| `src/Extensions/StompAssist.hpp/.cpp` | Foot pre-positioning assist & AI stomp/kick assist |
| `src/Extensions/SizeLimitRules.hpp/.cpp` | Ordered per-category size limit rules & action-fit ceiling |
| `src/Extensions/Localization.hpp/.cpp` | External TOML localization (`Localization/zh_CN.toml`) with live toggle/reload |
| `src/UI/Windows/Settings/Categories/Extensions.cpp` | Extensions settings tab UI (Left/Right panes) |

## 5. Companion MO2 Mod Layout (Local Machine Reference)

- **Skyrim root**: `D:\steam\steamapps\common\Skyrim Special Edition`
- **MO2 mods root**: `D:\Game\Skyrim\MO2Data\mods\`
  - `GTS 3.5.6.0 - CN 扩展补丁\`: Deploy compiled `SKSE\Plugins\GtsPlugin.dll` and `SKSE\Plugins\GTSPlugin\Localization\zh_CN.toml` here.
  - `GTS 3.5.6.0 - 男性SAM动画适配 (OAR)\`: 7 OAR submods (`v2.1.0`) under `meshes/actors/character/animations/OpenAnimationReplacer/GTS_Male_SAM/`, bound to `GTSMaleAnimOverride`.
  - `GTS 3.5.6.0 - 巨兽音效替换补丁\`: 850 loudness-matched 48 kHz stereo WAVs (`v3.1.0`, `-0.3 dB` ceiling) under `Sound/fx/GTS/Rexzilla/`.
  - `BBQsam - 标准SAM体重修复补丁\`: SAM weight-slider mesh fix.
- **Shared settings path**: MO2 `overwrite\SKSE\Plugins\GTSPlugin\SharedSettings.toml` (active when `bShareSettingsGlobally = true`).
- **MO2 file safety**: Do not modify `profiles/*/modlist.txt` while `ModOrganizer.exe` is running; MO2 overwrites it on exit.

## 6. Verification Checklist Before Finishing

1. Check `git status` and `git diff` for trailing `\` in `//` comments, unused variables, unintended upstream modifications, or `actor->GetActorValue` calls.
2. Push to `origin/cn-build-v2` and wait for GitHub Actions CI to finish green (`gh run watch <id> -R vfdgod/GTS_Plugin --exit-status`).
3. Report the CI Run URL and `distribution-package` Artifact ID, and clearly separate CI compile verification from in-game runtime testing (never claim in-game verification until the user tests the built DLL).
