#pragma once

// Lightweight single-screen HUD & World Map presentation overlay for
// New Super Mario Bros. 2 (Starboard Switch port).
//
// All interactive game menus (Title Mode Select Solo/Co-op/Options, Mode Select,
// File Select, Options, Pause, and Dialogs) render NSMB2's REAL 3DS UI layouts
// directly via AutoModal -- zero custom ImGui menu cards or floating pills!
//
// This overlay handles strictly what cannot be achieved by static PICA rules:
//   - CutsceneClean: suppresses blank/fade lower screens during ScOpeningDemo,
//     boot, CourseIn, and iris/fade transitions.
//   - CoursePauseHideHud: hides relocated gameplay HUD in 0-frame lockstep with
//     NSMB2's real 3DS CommonWindowA Pause modal (without suppressing AutoModal).
//   - WorldMapHud: native CourseSelect_00 P_MapBace overview strip centered
//     at bottom-middle with a compact (-) badge docked on its top-right corner.
//   - WorldMapFullView: full real 3DS CourseSelect_00 world graph via ScreenRegion
//     with golden cursor ring + D-Pad/A/B controller travel & 1:1 touch mapping.
//   - WorldMapPause: authentic NSMB2 3DS yellow-striped companion bar docked
//     directly beneath CommonWindowA Pause for 1P Solo <-> 2P Co-op toggle on
//     the same save file using NSMB2's real .bclim button & Mario/Luigi art.
//   - CourseHud: bigger/tighter Star Coin empty rings (and 2P collected Star Coins)
//     and silky-smooth 256x256 supersampled SDF circular Reserve Item medallion in
//     Bottom-Left (SM3DL parity) with [-] Switch badge + Minus (-) drop.

#include "nsmb2_ui_guest_state.h"
#include "starboard_title_overlay.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>
#include <vector>

namespace StarboardTitle {

enum class Nsmb2OverlayMode : uint8_t {
    None = 0U,
    CutsceneClean = 1U,      // OpeningDemo / Boot / CourseIn / Title attract / wipes -> suppress raw lower modal
    CoursePauseHideHud = 2U, // Pause card (Course Pause & World Map confirm) -> clean rounded card + hide HUD
    WorldMapHud = 3U,        // Native CourseSelect_00 overview strip + (-) badge
    WorldMapFullView = 4U,   // Full real 3DS CourseSelect_00 world graph on Minus (-)
    CourseHud = 5U,          // Star Coin slots + smooth Reserve Item medallion + [-] drop + 2P Bubble
    WorldMapPause = 6U,      // Clean rounded Pause card + authentic 3DS 1P <-> 2P Co-op bar docked beneath
    TitleFade = 7U,          // Smooth Title bottom-menu fade-out scrim in lockstep with UpperFadeAlpha
};

struct Nsmb2WorldMapPauseCoopLayout {
    StarboardCtr::TitleOverlayRect PauseCardRect{};
    StarboardCtr::TitleOverlayRect OuterBarRect{};
    StarboardCtr::TitleOverlayRect PillRect{};
};

struct Nsmb2StarCoinSlotRect {
    float CenterX = 0.0F;
    float CenterY = 0.0F;
    float Diameter = 0.0F;
};

struct Nsmb2WorldMapCardLayout {
    StarboardCtr::TitleOverlayRect OuterCard{};
    StarboardCtr::TitleOverlayRect MapScreenRect{};
};

struct Nsmb2Point {
    float X = 0.0F;
    float Y = 0.0F;
};

struct Nsmb2LocalizedUiStrings {
    std::string_view ChooseWorldHint = "World";
    std::string_view TravelHint = "Travel";
    std::string_view CloseHint = "Close";
};

[[nodiscard]] constexpr Nsmb2LocalizedUiStrings GetNsmb2LocalizedStrings(std::string_view lang) noexcept {
    Nsmb2LocalizedUiStrings s{};
    if (lang == "fr") {
        s.ChooseWorldHint = "Monde";
        s.TravelHint = "Aller";
        s.CloseHint = "Fermer";
    } else if (lang == "de") {
        s.ChooseWorldHint = "Welt";
        s.TravelHint = "Reisen";
        s.CloseHint = "Schliessen";
    } else if (lang == "es") {
        s.ChooseWorldHint = "Mundo";
        s.TravelHint = "Viajar";
        s.CloseHint = "Cerrar";
    } else if (lang == "it") {
        s.ChooseWorldHint = "Mondo";
        s.TravelHint = "Vai";
        s.CloseHint = "Chiudi";
    }
    return s;
}

class Nsmb2NsmbudOverlay {
  public:
    // Lower draw probe indices matching nsmb2_title_hooks.h (<= 4 quads total!).
    static constexpr uint8_t kProbeStarCoin = 0U;
    static constexpr uint8_t kProbeMarioIcon = 1U;
    static constexpr uint8_t kProbeWorldMapCoin = 2U;

    // Verified CourseSelect_00 P_MaruBase / B_OnOff centers (320x240) indexed by
    // internal World ID (0=W1..5=W6, 6=Mushroom, 7=Flower, 8=Star).
    struct WorldNodeSpec {
        uint8_t WorldId = 0U;
        uint16_t TouchX = 0U;
        uint16_t TouchY = 0U;
        std::string_view ShortTag;
    };
    static constexpr std::array<WorldNodeSpec, 9> kWorldNodes = {{
        {0U,  34U, 148U, "W1"},
        {1U,  82U, 109U, "W2"},
        {2U, 129U, 148U, "W3"},
        {3U, 177U, 109U, "W4"},
        {4U, 225U, 148U, "W5"},
        {5U, 285U, 149U, "W6"},
        {6U,  82U, 187U, "W-M"},
        {7U, 177U, 187U, "W-F"},
        {8U, 304U, 187U, "W-S"},
    }};

    // 1P & 2P PlaySceneInfoMeter lower-screen Star Coin centers (for probe fallback).
    static constexpr std::array<float, 3> kSlot1PLowerCentersX = {45.0F, 96.0F, 147.0F};
    static constexpr std::array<float, 3> kSlot2PLowerCentersX = {110.0F, 160.0F, 210.0F};
    static constexpr float kSlotLowerDiameter = 40.0F;

    // Bigger & tighter Top-Left Row 2 Star Coins synced 1:1 with LowerHudRegions 5, 6, 7!
    // Scale 0.56 -> 22.4u diameter (101px at 1080p), 23.6u pitch (1.2u = 5.4px snug gap!).
    static constexpr std::array<float, 3> kStarCoinTargetCentersX = {23.2F, 46.8F, 70.4F};
    static constexpr float kStarCoinTargetCenterY = 40.5F;
    static constexpr float kStarCoinScale = 0.56F;

    // Silky-smooth Bottom-Left Reserve Item Medallion synced 1:1 with LowerHudRegions 3 & 4!
    // WideSide = -1.0F, centered at (32.0, 202.0) in 400x240 logical coords (clear of
    // bottom-left FPS pill at both 720p and 1080p, matching SM3DL HUD placement).
    static constexpr float kReserveTargetX = 32.0F;
    static constexpr float kReserveTargetY = 202.0F;
    static constexpr float kReserveRingDiameterUpper = 34.0F;

    // Exact StockIcon_00 lower-screen touch centers (player-driven Minus (-) hold).
    static constexpr uint16_t kReserve1PTouchX = 248U;
    static constexpr uint16_t kReserve1PTouchY = 147U;
    static constexpr uint16_t kReserve2PTouchX = 276U;
    static constexpr uint16_t kReserve2PTouchY = 146U;

    // World Map overview crop strictly inside CourseSelect_00 P_MapBace's bevel
    // crease [20.5..299.5, 9.5..80.5] so zero outer white canvas corners leak.
    // Centered cleanly at bottom-middle (0.145H -> ~410x104 at 720p) so BOTH
    // bottom-left Star Coins/FPS and bottom-right Total Coins stay unobstructed!
    static constexpr float kWorldMapSrcLeft = 20.5F;
    static constexpr float kWorldMapSrcTop = 9.5F;
    static constexpr float kWorldMapSrcRight = 299.5F;
    static constexpr float kWorldMapSrcBottom = 80.5F;
    static constexpr float kWorldMapHeightFrac = 0.145F;

    // Pause card inner crop strictly inside CommonWindowA P_YellowBase_00
    // ([16.02..303.98, 15.51..218.49]) so zero darkened PlaySceneInfoMeter or
    // P_BGGra_00_00 backdrop pixels ever appear around the card!
    static constexpr float kPauseSrcLeft = 17.0F;
    static constexpr float kPauseSrcTop = 16.5F;
    static constexpr float kPauseSrcRight = 303.0F;
    static constexpr float kPauseSrcBottom = 217.5F;

    // Fast analytic SDF pixel-buffer builders (thread-safe, unit-testable on host).
    [[nodiscard]] static StarboardCtr::TitleOverlayPixels BuildReserveRingPixels() noexcept;
    [[nodiscard]] static StarboardCtr::TitleOverlayPixels BuildNsmb2YellowBarPixels() noexcept;
    [[nodiscard]] static StarboardCtr::TitleOverlayPixels BuildNsmb2PauseCardFramePixels() noexcept;

    ~Nsmb2NsmbudOverlay() noexcept { JoinPreloadThread(); }

    // Pure geometry helpers (unit-tested directly on host).
    [[nodiscard]] static constexpr Nsmb2StarCoinSlotRect ComputeStarCoinSlotRect(
        size_t slotIndex, float canvasWidth, float canvasHeight, bool /*is2PMode*/ = false) noexcept {
        if (slotIndex >= kStarCoinTargetCentersX.size() || canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return {};
        }
        const float scale = canvasHeight / 240.0F;
        return {
            kStarCoinTargetCentersX[slotIndex] * scale,
            kStarCoinTargetCenterY * scale,
            kSlotLowerDiameter * kStarCoinScale * scale,
        };
    }

    // Bottom-left WideSide = -1.0F Reserve Item medallion bounding square matching
    // CtrUpperScreenViewportFor's exact left-edge anchor formula.
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayRect ComputeReserveBoxRect(
        float canvasWidth, float canvasHeight) noexcept {
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return {};
        }
        const float scale = canvasHeight / 240.0F;
        const float diam = kReserveRingDiameterUpper * scale;
        const float cx = kReserveTargetX * scale;
        const float cy = kReserveTargetY * scale;
        return {cx - diam * 0.5F, cy - diam * 0.5F, diam, diam};
    }

    [[nodiscard]] static constexpr Nsmb2WorldMapCardLayout ComputeWorldMapCardLayout(
        float canvasWidth, float canvasHeight) noexcept {
        Nsmb2WorldMapCardLayout out{};
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return out;
        }
        const float s = canvasHeight / 720.0F;
        const float mapH = canvasHeight * kWorldMapHeightFrac;
        const float aspect = (kWorldMapSrcRight - kWorldMapSrcLeft) /
                             (kWorldMapSrcBottom - kWorldMapSrcTop);
        const float mapW = mapH * aspect;
        const float marginY = 24.0F * s;
        const float mapX = (canvasWidth - mapW) * 0.5F;
        const float mapY = canvasHeight - marginY - mapH;
        out.OuterCard = {mapX, mapY, mapW, mapH};
        out.MapScreenRect = {mapX, mapY, mapW, mapH};
        return out;
    }

    // Compact (-) Switch badge docked cleanly straddling the World Map strip's
    // top-right corner frame (matching rim-docked badge polish, never floating).
    [[nodiscard]] static constexpr Nsmb2Point ComputeWorldMapMinusBadgeCenter(
        const StarboardCtr::TitleOverlayRect& mapRect, float canvasHeight) noexcept {
        if (!mapRect.Valid() || canvasHeight <= 0.0F) {
            return {};
        }
        const float s = canvasHeight / 720.0F;
        return {mapRect.X + mapRect.W - 6.0F * s, mapRect.Y + 6.0F * s};
    }

    // Combines upper-screen GPU fade alpha with guest WipeMgr::sTop/sBottom
    // normalized fader progress so TitleFade tracks fade-in and fade-out
    // smoothly even when UpperFadeAlpha alone is unavailable or lagging.
    [[nodiscard]] static constexpr float EffectiveTitleFadeAlpha(
        const StarboardCtr::TitleOverlayInput& input,
        const Nsmb2UiGuestSnapshot& snap) noexcept {
        float a = input.UpperFadeAlpha;
        if (snap.Valid) {
            if (snap.TopWipeClosed || snap.BottomWipeClosed) {
                a = 1.0F;
            } else {
                if (snap.TopWipeAlpha > a) {
                    a = snap.TopWipeAlpha;
                }
                if (snap.BottomWipeAlpha > a) {
                    a = snap.BottomWipeAlpha;
                }
            }
        }
        if (a < 0.0F) {
            return 0.0F;
        }
        if (a > 1.0F) {
            return 1.0F;
        }
        return a;
    }

    // Full real 3DS CourseSelect_00 (320x240) rect shown when pressing Minus (-) on World Map.
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayRect ComputeFullWorldMapRect(
        float canvasWidth, float canvasHeight) noexcept {
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return {};
        }
        const float mapH = canvasHeight * 0.64F;
        const float mapW = mapH * (320.0F / 240.0F);
        return {(canvasWidth - mapW) * 0.5F, (canvasHeight - mapH) * 0.45F, mapW, mapH};
    }

    // Exact screen geometry for NSMB2's CommonWindowA Pause card (matching
    // kNsmb2PauseMenuLayout + CardSpec [15..305, 15..219] = 290x204) and the
    // authentic 3DS 1P <-> 2P Co-op toggle bar docked seamlessly beneath it.
    [[nodiscard]] static constexpr Nsmb2WorldMapPauseCoopLayout ComputeWorldMapPauseCoopLayout(
        float canvasWidth, float canvasHeight) noexcept {
        Nsmb2WorldMapPauseCoopLayout out{};
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return out;
        }
        constexpr float kLogicalW = 290.0F;
        constexpr float kLogicalH = 204.0F;
        constexpr float kHeightFrac = 0.48F;
        constexpr float kVerticalBias = 0.72F;
        // tt_WhiteButtonB_L/C_00.bclim includes ~12px transparent outer margin
        // around its rounded pill caps, so 0.945 * cardW yields a visible pill
        // closely matching Continue / Quick Save / Quit directly above.
        constexpr float kBtnWidthFrac = 0.945F;

        float cardH = canvasHeight * kHeightFrac;
        float cardW = cardH * (kLogicalW / kLogicalH);
        const float maxW = canvasWidth - 2.0F * canvasHeight * 0.04F;
        if (cardW > maxW && maxW > 1.0F) {
            cardW = maxW;
            cardH = cardW * (kLogicalH / kLogicalW);
        }
        const float vMargin = canvasHeight * 0.032F;
        const float availY = (canvasHeight - cardH - 2.0F * vMargin) > 0.0F
            ? (canvasHeight - cardH - 2.0F * vMargin) : 0.0F;
        const float cardX = (canvasWidth - cardW) * 0.5F;
        const float cardY = vMargin + availY * kVerticalBias;
        out.PauseCardRect = {cardX, cardY, cardW, cardH};

        const float s = canvasHeight / 720.0F;
        const float gap = 11.0F * s;
        const float barH = cardH * (46.0F / kLogicalH);
        const float barY = cardY + cardH + gap;
        // Align outer width pixel-for-pixel with CommonWindowA (cardX..cardX+cardW).
        out.OuterBarRect = {cardX, barY, cardW, barH};

        const float pillW = cardW * kBtnWidthFrac;
        const float pillH = barH * 0.84F;
        // Offset pill slightly downward (+5.5% of barH) to compensate for the drop
        // shadow baked into the bottom ~12% of tt_WhiteButtonB_L/C_00.bclim, giving
        // symmetric top and bottom yellow striped margins around the visible white pill.
        out.PillRect = {
            cardX + (cardW - pillW) * 0.5F,
            barY + (barH - pillH) * 0.5F + barH * 0.055F,
            pillW,
            pillH,
        };
        return out;
    }

    // Exact inner ScreenRegion rect inside PauseCardRect tucked cleanly beneath
    // mTexPauseCardFrame's rounded golden border so all 4 square ScreenRegion
    // corners stay strictly inside the opaque rounded border rim!
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayRect ComputePauseCardInnerRect(
        const StarboardCtr::TitleOverlayRect& cardRect) noexcept {
        if (!cardRect.Valid()) {
            return {};
        }
        constexpr float kInsetFracX = 7.5F / 500.0F;
        constexpr float kInsetFracY = 7.5F / 352.0F;
        const float ix = cardRect.W * kInsetFracX;
        const float iy = cardRect.H * kInsetFracY;
        return {cardRect.X + ix, cardRect.Y + iy, cardRect.W - 2.0F * ix, cardRect.H - 2.0F * iy};
    }

    // Matches kNsmb2TitleMenuLayout (0.42H, 320x240, VerticalBias = 0.89F) so
    // TitleFade draws a smooth black fade scrim aligned with the Title bottom menu.
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayRect ComputeTitleMenuModalRect(
        float canvasWidth, float canvasHeight) noexcept {
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return {};
        }
        float cardH = canvasHeight * 0.42F;
        float cardW = cardH * (320.0F / 240.0F);
        const float maxW = canvasWidth - 2.0F * canvasHeight * 0.04F;
        if (cardW > maxW && maxW > 1.0F) {
            cardW = maxW;
            cardH = cardW * (240.0F / 320.0F);
        }
        const float vMargin = canvasHeight * 0.032F;
        const float availY = (canvasHeight - cardH - 2.0F * vMargin) > 0.0F
            ? (canvasHeight - cardH - 2.0F * vMargin) : 0.0F;
        return {(canvasWidth - cardW) * 0.5F, vMargin + availY * 0.89F, cardW, cardH};
    }

    // Determines active overlay mode strictly from live guest snapshot + probes.
    // Title menus (Solo/Co-op/Options, File Select, Options) render NSMB2's REAL
    // 3DS UI via AutoModal; Pause renders NSMB2's REAL CommonWindowA buttons cleanly
    // inside our transparent-corner rounded yellow frame (zero darkened bottom bleed,
    // zero dark-rim box, and upper Coins/Timer/TotalCoins hidden cleanly!).
    [[nodiscard]] static constexpr Nsmb2OverlayMode ClassifyMode(
        const StarboardCtr::TitleOverlayInput& input,
        const Nsmb2UiGuestSnapshot& snap,
        bool worldMapProbeSeen,
        bool courseActiveSeen,
        bool fullWorldMapOpen = false) noexcept {
        if (input.Blocked && !input.SettingsMenuOpen) {
            return Nsmb2OverlayMode::None;
        }

        if (snap.Valid) {
            // Opening cutscene / boot / course-in transitions: suppress any raw lower box!
            if (snap.Scene == Nsmb2SceneId::OpeningDemo ||
                snap.Scene == Nsmb2SceneId::Boot ||
                snap.Scene == Nsmb2SceneId::CourseIn ||
                snap.Scene == Nsmb2SceneId::Congratulation) {
                return Nsmb2OverlayMode::CutsceneClean;
            }

            // Cold-boot StartUp (save-data / SpotPass CommonWindowA dialogs):
            // Suppress AutoModal during Opening/Closing/Hidden/wipes so Rule 5
            // can NEVER flash a 1-frame 0.42H bottom screen on boot entry or exit;
            // allow AutoModal Rule 2 (0.56H centered dialog) once CommonWindowA is Active.
            if (snap.Scene == Nsmb2SceneId::StartUp) {
                const float fadeAlpha = EffectiveTitleFadeAlpha(input, snap);
                const bool dialogSteady =
                    snap.CommonWindowState == Nsmb2PanelLifecycle::Active ||
                    snap.CommonWindowState == Nsmb2PanelLifecycle::SubState;
                if (dialogSteady && !snap.TopWipeClosed && !snap.BottomWipeClosed &&
                    fadeAlpha < 0.85F) {
                    return Nsmb2OverlayMode::None;
                }
                return Nsmb2OverlayMode::CutsceneClean;
            }

            // Title Screen:
            //   - Attract cutscene states (OpeningDemoMgr + 0x6579):
            //       0 = Normal Title Menu
            //       1 = 45-frame fade-out from Title Menu into attract cutscene
            //           (keep menu visible & fading smoothly via TitleFade until black!)
            //       2..5 = Attract cutscene black / playing / fading back to Title
            //              (keep bottom menu 100% hidden so it never pops back!)
            //   - Smooth fade-in and fade-out use EffectiveTitleFadeAlpha (max of
            //     UpperFadeAlpha and live WipeMgr fader alpha) without cutting early
            //     on PlayerSelectState == Opening.
            if (snap.Scene == Nsmb2SceneId::TitleMenu) {
                const float fadeAlpha = EffectiveTitleFadeAlpha(input, snap);
                const bool inAttractCutscene =
                    (snap.TitleAttractDemoState >= 2U) ||
                    (snap.TitleAttractDemoActive && snap.TitleAttractDemoState == 0U);
                if (inAttractCutscene ||
                    snap.TopWipeClosed || snap.BottomWipeClosed ||
                    fadeAlpha >= 0.95F) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                if (fadeAlpha > 0.01F || snap.TitleAttractDemoState == 1U) {
                    return Nsmb2OverlayMode::TitleFade;
                }
                return Nsmb2OverlayMode::None;
            }

            // World Map:
            //   - World Map Pause main menu (CommonWindowA Menu2/Menu3/Menu4 with
            //     PauseTop_00 visible) -> WorldMapPause (clean rounded Pause card +
            //     authentic 3DS 1P <-> 2P Co-op bar docked beneath).
            //   - World Map Pause sub-dialogs (Save/Quit confirm or Saving spinner
            //     under PauseTop_00) -> CoursePauseHideHud (clean rounded card only).
            //   - Active wipes or fade-to-black -> CutsceneClean.
            //   - Otherwise show native CourseSelect_00 overview strip or full graph.
            if (snap.Scene == Nsmb2SceneId::CourseSelect) {
                const bool worldMapPauseMenu =
                    !input.HideHud &&
                    IsPanelVisible(snap.CoursePauseTopState) &&
                    (snap.CommonWindowState == Nsmb2PanelLifecycle::Active ||
                     snap.CommonWindowState == Nsmb2PanelLifecycle::Opening) &&
                    snap.CommonWindowLayoutType <= 2U &&
                    !snap.CommonWindowWaitSpinner;
                if (worldMapPauseMenu) {
                    return Nsmb2OverlayMode::WorldMapPause;
                }
                if (IsPanelVisible(snap.CoursePauseTopState) &&
                    IsPanelVisible(snap.CommonWindowState)) {
                    return Nsmb2OverlayMode::CoursePauseHideHud;
                }
                if (snap.TopWipeActive || snap.BottomWipeActive ||
                    input.UpperFadeAlpha >= 0.85F) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                if (!input.LowerScreenShown && !input.HideHud &&
                    !IsPanelVisible(snap.CommonWindowState)) {
                    if (IsPanelVisible(snap.CoursePauseTopState) ||
                        input.UpperFadeAlpha >= 0.05F) {
                        return Nsmb2OverlayMode::CutsceneClean;
                    }
                    return fullWorldMapOpen ? Nsmb2OverlayMode::WorldMapFullView
                                            : Nsmb2OverlayMode::WorldMapHud;
                }
            }

            // In-Course:
            //   - Black drip-wipes / fades (TopWipeActive || BottomWipeActive ||
            //     UpperFadeAlpha >= 0.85F) -> CutsceneClean (hides ALL HUD in lockstep!)
            //   - Pause (CommonWindowA or PauseTop_00) -> CoursePauseHideHud
            //     (suppresses dark-rim AutoModal, hides upper Coins/Timer/TotalCoins +
            //      Lives/Score/Reserve/StarCoins, and draws clean rounded Pause card!)
            //   - Active gameplay -> CourseHud
            if (snap.Scene == Nsmb2SceneId::Course) {
                if (snap.TopWipeActive || snap.BottomWipeActive ||
                    input.UpperFadeAlpha >= 0.85F) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                if (IsPanelVisible(snap.CommonWindowState) ||
                    IsPanelVisible(snap.CoursePauseTopState)) {
                    return Nsmb2OverlayMode::CoursePauseHideHud;
                }
                if (input.LowerHudPresent && !input.LowerScreenShown && !input.HideHud &&
                    !input.DialogVisible && input.UpperFadeAlpha < 0.05F &&
                    (courseActiveSeen || snap.CourseStarCoinsValid)) {
                    return Nsmb2OverlayMode::CourseHud;
                }
                if (input.LowerScreenShown || input.DialogVisible) {
                    return Nsmb2OverlayMode::None;
                }
                // Belt-and-suspenders: default to CutsceneClean during in-course
                // transitions so SuppressAutoModal + HideHud stay armed!
                return Nsmb2OverlayMode::CutsceneClean;
            }
            return Nsmb2OverlayMode::None;
        }

        // Probe-only fallback when guest snapshot is unavailable (non-EUR regions).
        if (input.UpperFadeAlpha >= 0.85F) {
            return Nsmb2OverlayMode::CutsceneClean;
        }
        if (input.LowerHudPresent && !input.LowerScreenShown && !input.HideHud &&
            !input.DialogVisible && input.UpperFadeAlpha < 0.05F && courseActiveSeen) {
            return Nsmb2OverlayMode::CourseHud;
        }
        if (worldMapProbeSeen && !input.LowerHudPresent && !input.LowerScreenShown &&
            !input.HideHud && !input.DialogVisible && input.UpperFadeAlpha < 0.05F) {
            return fullWorldMapOpen ? Nsmb2OverlayMode::WorldMapFullView
                                    : Nsmb2OverlayMode::WorldMapHud;
        }
        return Nsmb2OverlayMode::None;
    }

    StarboardCtr::TitleOverlayInputResult HandleInput(
        const StarboardCtr::TitleOverlayInput& input,
        const Nsmb2UiGuestSnapshot& snap) noexcept;

    [[nodiscard]] bool Visible() const noexcept;

    [[nodiscard]] StarboardCtr::TitleOverlayLowerPicture LowerPictureMode() const noexcept {
        return (mMode == Nsmb2OverlayMode::WorldMapHud ||
                mMode == Nsmb2OverlayMode::WorldMapFullView ||
                mMode == Nsmb2OverlayMode::CoursePauseHideHud ||
                mMode == Nsmb2OverlayMode::WorldMapPause)
            ? StarboardCtr::TitleOverlayLowerPicture::Fresh
            : StarboardCtr::TitleOverlayLowerPicture::AsShown;
    }

    void Draw(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void Shutdown() noexcept;

    void SetCoopActiveForDisplay(bool coopActive) noexcept { mCoopActiveForDisplay = coopActive; }
    [[nodiscard]] bool CoopActiveForDisplay() const noexcept { return mCoopActiveForDisplay; }
    [[nodiscard]] bool ConsumeCoopToggleRequested() noexcept {
        const bool requested = mCoopToggleRequested;
        mCoopToggleRequested = false;
        return requested;
    }
    [[nodiscard]] bool ConsumeTitleAttractSkipRequested() noexcept {
        const bool requested = mTitleAttractSkipRequested;
        mTitleAttractSkipRequested = false;
        return requested;
    }
    void NotifyCoopToggleFlash(double seconds) noexcept { mCoopToggleFlashAt = seconds; }

    // Inspection accessors for host unit tests.
    [[nodiscard]] Nsmb2OverlayMode Mode() const noexcept { return mMode; }
    [[nodiscard]] bool Is2PCourse() const noexcept { return mIs2PCourse; }
    [[nodiscard]] const std::array<bool, 3>& CollectedStarCoins() const noexcept { return mCollected; }
    [[nodiscard]] const std::array<bool, 3>& LiveStarCoins() const noexcept { return mLiveCollected; }
    [[nodiscard]] const std::array<bool, 3>& SavedStarCoins() const noexcept { return mSavedCollected; }
    [[nodiscard]] float TitleFadeAlpha() const noexcept { return mTitleFadeAlpha; }
    [[nodiscard]] bool TitleInputSwallowLatched() const noexcept { return mTitleInputSwallowLatch; }
    [[nodiscard]] bool HasActiveReserveItemForTest() const noexcept { return HasActiveReserveItem(); }
    [[nodiscard]] uint8_t FullWorldMapCursor() const noexcept { return mWorldMapCursor; }
    void SetLanguageOverrideForTest(std::string_view lang) noexcept { mLangOverride = lang; }
    void DisableAssetLoadForTest(bool disable) noexcept { mSkipAssetLoadForTest = disable; }

  private:
    struct PreloadedAssetBundle {
        std::optional<StarboardCtr::TitleOverlayPixels> StarCoinSlot;
        std::optional<StarboardCtr::TitleOverlayPixels> StarCoinGold;
        std::optional<StarboardCtr::TitleOverlayPixels> MoonCoinGold;
        std::optional<StarboardCtr::TitleOverlayPixels> BubbleIcon;
        std::optional<StarboardCtr::TitleOverlayPixels> ReserveRing;
        std::optional<StarboardCtr::TitleOverlayPixels> PauseYellowBar;
        std::optional<StarboardCtr::TitleOverlayPixels> PauseCardFrame;
        std::optional<StarboardCtr::TitleOverlayPixels> PauseBtnLeft;
        std::optional<StarboardCtr::TitleOverlayPixels> PauseBtnCenter;
        std::optional<StarboardCtr::TitleOverlayPixels> SelectCursorCorner;
        std::optional<StarboardCtr::TitleOverlayPixels> CoopMarioLuigi;
        std::optional<StarboardCtr::TitleOverlayPixels> CoopMarioSolo;
        float MarioLuigiAspect = 1.0F;
        float MarioSoloAspect = 0.80F;
    };

    enum class PreloadState : uint8_t {
        Idle = 0U,
        Running = 1U,
        Ready = 2U,
        Consumed = 3U,
    };

    [[nodiscard]] static PreloadedAssetBundle BuildPreloadedAssetBundle() noexcept;
    void StartAssetPreload() noexcept;
    void JoinPreloadThread() noexcept;
    void UploadPreloadedBundle(PreloadedAssetBundle& bundle) noexcept;
    void EnsureAssetsLoaded() noexcept;
    void DrawCourseHud(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawWorldMapHud(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawWorldMapFullView(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawPauseCard(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawWorldMapPause(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawTitleFade(StarboardCtr::TitleOverlayCanvas& canvas) noexcept;
    void RoutePauseCardTouch(const StarboardCtr::TitleOverlayInput& input,
                             StarboardCtr::TitleOverlayInputResult& res) noexcept;

    [[nodiscard]] bool IsWorldUnlocked(uint8_t worldId) const noexcept {
        if (worldId >= 9U) {
            return false;
        }
        if (mSnap.Valid && mSnap.CourseSelectValid) {
            return (mSnap.UnlockedWorldsMask & static_cast<uint16_t>(1U << worldId)) != 0U;
        }
        const uint8_t curW = (mSnap.Valid && mSnap.ActiveSaveSlot < 3U)
            ? mSnap.SaveSlots[mSnap.ActiveSaveSlot].World : 0U;
        return worldId <= curW || worldId == 0U;
    }

    [[nodiscard]] bool HasActiveReserveItem() const noexcept {
        if (!mSnap.Valid || !mSnap.ReserveItemValid) {
            return true; // Assume occupied when unreadable so we never dim a live PICA sprite.
        }
        // Host 3DS lower screen StockIcon_00 always renders P1's reserve item slot
        // (even in 2P co-op), so check ReserveItemP1 unconditionally.
        return mSnap.ReserveItemP1 != Nsmb2UiOffsets::kReserveItemNone;
    }

    Nsmb2OverlayMode mMode = Nsmb2OverlayMode::None;
    Nsmb2OverlayMode mPrevMode = Nsmb2OverlayMode::None;
    bool mCutsceneHidesHud = false;
    bool mPrevHidHud = false;
    uint32_t mModeFrames = 0U;
    double mModeEnteredAt = 0.0;
    Nsmb2UiGuestSnapshot mSnap{};

    bool mIs2PCourse = false;
    bool mIsMoonCoinCourse = false;
    std::array<bool, 3> mCollected = {false, false, false};
    std::array<bool, 3> mLiveCollected = {false, false, false};
    std::array<bool, 3> mSavedCollected = {false, false, false};
    std::array<bool, 3> mProbeStarCoinSeen = {false, false, false};
    float mTitleFadeAlpha = 0.0F;
    bool mTitleInputSwallowLatch = false;
    bool mTitleAttractSkipRequested = false;
    bool mPrevTitleAttractActive = false;
    Nsmb2SceneId mPrevSnapScene = Nsmb2SceneId::Unknown;
    bool mFullWorldMapOpen = false;
    uint8_t mWorldMapCursor = 0U;
    bool mCoopActiveForDisplay = false;
    bool mCoopToggleRequested = false;
    bool mPrevPointerDown = false;
    double mCoopToggleFlashAt = -10.0;

    float mLastCanvasW = 1280.0F;
    float mLastCanvasH = 720.0F;

    // Minimal texture set preloaded asynchronously on a background worker thread
    // during Boot/Title so Frame 1 of World Map uploads GPU textures in <1 ms!
    std::atomic<PreloadState> mPreloadState{PreloadState::Idle};
    std::thread mPreloadThread{};
    std::unique_ptr<PreloadedAssetBundle> mPreloadedBundle{};

    bool mAssetsLoaded = false;
    bool mSkipAssetLoadForTest = false;
    uint64_t mAssetGeneration = 0ULL;
    uint32_t mTexStarCoinSlot = 0U;
    uint32_t mTexStarCoinGold = 0U;
    uint32_t mTexMoonCoinGold = 0U;
    uint32_t mTexBubbleIcon = 0U;
    uint32_t mTexReserveRing = 0U;
    uint32_t mTexPauseYellowBar = 0U;
    uint32_t mTexPauseCardFrame = 0U;
    uint32_t mTexPauseBtnLeft = 0U;
    uint32_t mTexPauseBtnCenter = 0U;
    uint32_t mTexSelectCursorCorner = 0U;
    uint32_t mTexCoopMarioLuigi = 0U;
    uint32_t mTexCoopMarioSolo = 0U;
    float mMarioLuigiAspect = 1.0F;
    float mMarioSoloAspect = 0.80F;

    std::string_view mLangOverride{};
};

} // namespace StarboardTitle
