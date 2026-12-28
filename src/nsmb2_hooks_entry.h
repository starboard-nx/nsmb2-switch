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

// Neutral zero-CAS + Chroma-Aware Edge-Only Silhouette AA (edgeaa=1.0,
// subpix=0.0) paired with Tegra X1 hardware 2x MSAA (docked & handheld via
// DefaultDeko3dMsaa = 2 for guaranteed locked 60.0 FPS everywhere on real
// Tegra X1; 4x/8x MSAA remain 1-click selectable in Settings, and MSAA
// automatically skips full FXAA while keeping fxaa=1 clean subpix=0.40 as a
// fallback if MSAA is disabled) + 8x anisotropy delivers razor-clean
// silhouettes without CAS edge ringing, 2D HUD blur, or tile blur, while
// preserving the authentic NSMB2 palette (no bloom haze, no depth AO).
inline constexpr std::string_view kNsmb2DefaultPostTune = "look=neutral cas=0.0 edgeaa=0.0\n";

// One-time safe migration of Switch SD graphics defaults (.nsmb2_v4_msaa_edgeaa):
// upgrades v3 default post_tune ("look=neutral cas=0.20") to zero-CAS edge-only
// silhouette AA ("look=neutral cas=0.0 edgeaa=1.0"), upgrades pre-v3 default
// fxaa=0 to edge-gated 3D-only fallback fxaa=1, seeds missing deko3d_aniso (8)
// / post_grade (1) / post_ao (0) / post_bloom (0) while preserving explicit
// user edits, and on pre-v2 SD cards removes stale gl_texture_budget_mb <= 256
// MiB caps so HD texture packs inherit Starboard's full residency budget.
bool Nsmb2MigrateGraphicsDefaultsInDir(const char* configDir) noexcept;
void Nsmb2InstallGraphicsDefaultsOutOfLine() noexcept;

// Phase 1 boot-time RomFS mount hook: preloads the <= 24 MiB sync boot prefix
// into CtrLayeredRomFs static memory extents (overlapped on romFsSetupThread)
// and registers NSMB2's 16-frame 4x AI gold coin dynamic-atlas sub-tile
// replacement rules from the player's own /Unit/J_*.sarc.
void BuildNsmb2VirtualRomFsAndSubTileRules(
    const StarboardCtr::TitleRomFsReader& reader,
    std::vector<StarboardCtr::TitleVirtualRomFsFile>& outFiles);

// Phase 2 metadata-only async boot RomFS warm planner: queues the remaining
// hot NSMB2 RomFS archives (up to the active RAM tier budget: ~89 MiB on Full
// 116 MiB Switch sessions) for non-blocking background warming into the shared
// 192 MiB CtrRomFsBlockCache with zero payload reads on the boot critical path.
void PlanNsmb2BootRomFsWarm(
    const StarboardCtr::TitleRomFsReader& reader,
    std::vector<StarboardCtr::TitleRomFsWarmRange>& outRanges,
    uint64_t* outSyncPrefixBytes);

} // namespace StarboardTitle
