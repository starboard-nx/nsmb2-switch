#pragma once

#include "starboard_title_hooks.h"

#include <string_view>

namespace StarboardTitle {

// Pure state machine for ALBW-style hidden-until-pressed cutscene skip prompt.
// Keeps "+ Hold to skip" 100% invisible during ScOpeningDemo until the player
// presses a button or taps the screen, keeps it visible while + is held, and
// auto-hides after kRevealDurationSec seconds of inactivity. Also handles a
// direct continuous + hold starting from hidden so players do not have to
// release and re-hold + on their first skip attempt.
struct Nsmb2CutsceneSkipRevealState {
    static constexpr double kRevealDurationSec = 4.0;
    static constexpr double kDirectHoldSkipSec = 0.55;
    static constexpr double kMaxStepDeltaSec = 0.10;

    double RevealedUntilSec = 0.0;
    double LastSeconds = 0.0;
    bool HasLastSeconds = false;
    bool WokenByPlusHold = false;
    double DirectPlusHoldSec = 0.0;
    bool DirectSkipTriggered = false;

    void Reset() noexcept {
        RevealedUntilSec = 0.0;
        HasLastSeconds = false;
        WokenByPlusHold = false;
        DirectPlusHoldSec = 0.0;
        DirectSkipTriggered = false;
    }

    void Update(double seconds, bool readyToSkip, bool blocked,
                uint32_t pressedButtons, uint32_t heldButtons, bool pointerDown) noexcept {
        double dt = 0.0;
        if (HasLastSeconds && seconds > LastSeconds) {
            const double rawDt = seconds - LastSeconds;
            dt = rawDt < kMaxStepDeltaSec ? rawDt : kMaxStepDeltaSec;
        }
        LastSeconds = seconds;
        HasLastSeconds = true;
        DirectSkipTriggered = false;

        if (!readyToSkip || blocked) {
            RevealedUntilSec = 0.0;
            WokenByPlusHold = false;
            DirectPlusHoldSec = 0.0;
            return;
        }

        const bool wasRevealed = (RevealedUntilSec > 0.0 && seconds < RevealedUntilSec);
        const bool plusHeld = (heldButtons & StarboardCtr::TitleOverlayButton::Plus) != 0U;
        const bool plusPressed = (pressedButtons & StarboardCtr::TitleOverlayButton::Plus) != 0U;

        bool justWokenByPlus = false;
        if (pressedButtons != 0U || pointerDown) {
            RevealedUntilSec = seconds + kRevealDurationSec;
            if (!wasRevealed && plusPressed) {
                WokenByPlusHold = true;
                DirectPlusHoldSec = 0.0;
                justWokenByPlus = true;
            } else if (!plusHeld) {
                WokenByPlusHold = false;
                DirectPlusHoldSec = 0.0;
            }
        } else if (plusHeld && RevealedUntilSec > seconds) {
            RevealedUntilSec = seconds + kRevealDurationSec;
        }

        if (WokenByPlusHold && !justWokenByPlus) {
            if (!plusHeld) {
                WokenByPlusHold = false;
                DirectPlusHoldSec = 0.0;
            } else {
                DirectPlusHoldSec += dt;
                if (DirectPlusHoldSec >= kDirectHoldSkipSec) {
                    DirectSkipTriggered = true;
                    WokenByPlusHold = false;
                    DirectPlusHoldSec = 0.0;
                }
            }
        }
    }

    [[nodiscard]] bool IsRevealed() const noexcept {
        return RevealedUntilSec > 0.0 && LastSeconds < RevealedUntilSec;
    }

    [[nodiscard]] bool ConsumeDirectSkipTriggered() noexcept {
        const bool fired = DirectSkipTriggered;
        DirectSkipTriggered = false;
        return fired;
    }
};

void OnNsmb2SettingChanged(std::string_view key, int valueIndex) noexcept;
[[nodiscard]] bool IsNsmb2GameplayHapticsSuppressed() noexcept;
[[nodiscard]] StarboardCtr::TitleSettingsProvider MakeNsmb2SettingsProvider() noexcept;
[[nodiscard]] StarboardCtr::TitleCheatsProvider MakeNsmb2CheatsProvider() noexcept;
[[nodiscard]] StarboardCtr::TitleNativeOverlayProvider MakeNsmb2NativeOverlayProvider() noexcept;
[[nodiscard]] StarboardCtr::CutsceneSkipProvider MakeNsmb2CutsceneSkipProvider() noexcept;

// Wave 13G 4K-matched neutral grade paired with Tegra X1 hardware 2x MSAA
// (docked & handheld via DefaultDeko3dMsaa = 2) + 8x anisotropy + ScaleForce:
//   - look=neutral ev=-0.04 gamma=1.05 sat=0.02 vib=0.18: closes the slightly
//     lifted shadows and bright World Map highlights seen vs 4K reference while
//     preserving Nintendo's clean Mario palette (no bloom haze, no depth AO).
//   - cas=0.0 casfar=0.0 (with msaa_edgeaa=0, post_bloom=0, post_ao=0, lr=0):
//     keeps NSMB2 on the 9-GPR scanout_resolve_grade_msaa_fsh.glsl fast path
//     and keeps Maxwell Z24S8 CBC depth compression + HW ZCULL active so
//     handheld runs effortlessly at 307 MHz and docked holds locked 1080p60.
inline constexpr std::string_view kNsmb2DefaultPostTune =
    "look=neutral ev=-0.04 gamma=1.05 sat=0.02 vib=0.18 cas=0.0 casfar=0.0\n";

// One-time safe migration of Switch SD graphics defaults (.nsmb2_v7_wave13_4k_grade):
// upgrades untouched v1..v6 stock post_tune, deko3d_aniso (4->8), and
// deko3d_early_submit (0/1->64 for Wave 13B-3 GPFIFO cold-burst safety) while
// preserving all explicit user customizations, and on pre-v2 SD cards removes
// stale gl_texture_budget_mb <= 256 MiB caps so HD packs use full residency.
bool Nsmb2MigrateGraphicsDefaultsInDir(const char* configDir) noexcept;
void Nsmb2InstallGraphicsDefaultsOutOfLine() noexcept;

// Seeds captured NSMB2 PICA fragment register states into shadercache/ BEFORE
// RunSwitchShaderPrecompileIfNeeded() scans the directory (preserves any
// user-authored file without the managed banner and auto-upgrades older
// managed revisions).
[[nodiscard]] bool Nsmb2SeedExtraFragmentStatesInDir(const char* shaderCacheDir) noexcept;
void Nsmb2SeedExtraFragmentStatesOnSwitch() noexcept;

// Phase 1 boot-time RomFS mount hook: preloads the <= 4 MiB sync boot prefix
// into CtrLayeredRomFs static memory extents (overlapped on romFsSetupThread)
// and registers NSMB2's 16-frame 4x AI gold coin dynamic-atlas sub-tile
// replacement rules from the player's own /Unit/J_*.sarc.
void BuildNsmb2VirtualRomFsAndSubTileRules(
    const StarboardCtr::TitleRomFsReader& reader,
    std::vector<StarboardCtr::TitleVirtualRomFsFile>& outFiles);

// Phase 2 metadata-only async boot RomFS warm planner: queues the remaining
// hot NSMB2 RomFS archives (up to the active RAM tier budget: ~109 MiB on Full
// 116 MiB Switch sessions) for non-blocking background warming into the shared
// 192 MiB CtrRomFsBlockCache with zero payload reads on the boot critical path.
void PlanNsmb2BootRomFsWarm(
    const StarboardCtr::TitleRomFsReader& reader,
    std::vector<StarboardCtr::TitleRomFsWarmRange>& outRanges,
    uint64_t* outSyncPrefixBytes);

} // namespace StarboardTitle
