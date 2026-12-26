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

// One-time safe migration of stale Switch SD graphics defaults (.nsmb2_v2_1080p):
// disables legacy FXAA blur (fxaa=1 -> 0) and removes stale gl_texture_budget_mb
// files <= 256 MiB so HD texture packs inherit Starboard's full residency budget.
bool Nsmb2MigrateGraphicsDefaultsInDir(const char* configDir) noexcept;
void Nsmb2InstallGraphicsDefaultsOutOfLine() noexcept;

// Boot-time RomFS inspection hook: registers NSMB2's 16-frame 4x AI gold coin
// dynamic-atlas sub-tile replacement rules from the player's own /Unit/J_*.sarc
// without emitting any virtual RomFS overrides.
void BuildNsmb2VirtualRomFsAndSubTileRules(
    const StarboardCtr::TitleRomFsReader& reader,
    std::vector<StarboardCtr::TitleVirtualRomFsFile>& outFiles);

} // namespace StarboardTitle
