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
//   - WorldMapHud: native CourseSelect_00 P_MapBace overview strip + compact (-) hint.
//   - WorldMapFullView: full real 3DS CourseSelect_00 world graph via ScreenRegion
//     with golden cursor ring + D-Pad/A/B controller travel & 1:1 touch mapping.
//   - CourseHud: bigger/tighter Star Coin empty rings (and 2P collected Star Coins),
//     silky-smooth 256x256 supersampled SDF circular Reserve Item medallion in
//     Bottom-Right with [-] Switch badge + Minus (-) player-driven pass-through
//     touch drop, and compact 2P [Bubble] L+R hint.

#include "nsmb2_ui_guest_state.h"
#include "starboard_title_overlay.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace StarboardTitle {

enum class Nsmb2OverlayMode : uint8_t {
    None = 0U,
    CutsceneClean = 1U,      // OpeningDemo / Boot / CourseIn / wipes -> suppress raw lower modal
    CoursePauseHideHud = 2U, // In-course Pause -> hide HUD in lockstep while real 3DS Pause renders
    WorldMapHud = 3U,        // Native CourseSelect_00 overview strip + (-) badge
    WorldMapFullView = 4U,   // Full real 3DS CourseSelect_00 world graph on Minus (-)
    CourseHud = 5U,          // Star Coin slots + smooth Reserve Item medallion + [-] drop + 2P Bubble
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

    // Silky-smooth Bottom-Right Reserve Item Medallion synced 1:1 with LowerHudRegions 3 & 4!
    // WideSide = +1.0F, centered at (368.0, 207.0) in 400x240 logical coords.
    static constexpr float kReserveTargetX = 368.0F;
    static constexpr float kReserveTargetY = 207.0F;
    static constexpr float kReserveRingDiameterUpper = 34.0F;

    // Exact StockIcon_00 lower-screen touch centers (player-driven Minus (-) hold).
    static constexpr uint16_t kReserve1PTouchX = 248U;
    static constexpr uint16_t kReserve1PTouchY = 147U;
    static constexpr uint16_t kReserve2PTouchX = 276U;
    static constexpr uint16_t kReserve2PTouchY = 146U;

    // World Map overview crop strictly inside CourseSelect_00 P_MapBace's bevel
    // crease [20.5..299.5, 9.5..80.5] so zero outer white canvas corners leak.
    static constexpr float kWorldMapSrcLeft = 20.5F;
    static constexpr float kWorldMapSrcTop = 9.5F;
    static constexpr float kWorldMapSrcRight = 299.5F;
    static constexpr float kWorldMapSrcBottom = 80.5F;
    static constexpr float kWorldMapHeightFrac = 0.162F;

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

    // Bottom-right WideSide = +1.0F Reserve Item medallion bounding square matching
    // CtrUpperScreenViewportFor's exact right-edge anchor formula.
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayRect ComputeReserveBoxRect(
        float canvasWidth, float canvasHeight) noexcept {
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return {};
        }
        const float scale = canvasHeight / 240.0F;
        const float diam = kReserveRingDiameterUpper * scale;
        const float cx = canvasWidth - (400.0F - kReserveTargetX) * scale;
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
        const float marginX = 36.0F * s;
        const float marginY = 30.0F * s;
        const float mapX = canvasWidth - marginX - mapW;
        const float mapY = canvasHeight - marginY - mapH;
        out.OuterCard = {mapX, mapY, mapW, mapH};
        out.MapScreenRect = {mapX, mapY, mapW, mapH};
        return out;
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

    // Determines active overlay mode strictly from live guest snapshot + probes.
    // All game menus (Title Mode Select, Mario Select, File Select, Options,
    // World Map Pause, Course Pause, Dialogs) use NSMB2's REAL 3DS UI via AutoModal!
    [[nodiscard]] static constexpr Nsmb2OverlayMode ClassifyMode(
        const StarboardCtr::TitleOverlayInput& input,
        const Nsmb2UiGuestSnapshot& snap,
        bool worldMapProbeSeen,
        bool courseActiveSeen,
        bool fullWorldMapOpen = false) noexcept {
        if ((input.Blocked && !input.SettingsMenuOpen) || input.UpperFadeAlpha >= 0.85F) {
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

            // Title Screen: suppress raw lower box ONLY during dark fades/wipes or
            // initial logo fade-in; once active, return None so NSMB2's REAL 3DS
            // NumberSelect_00 / MarioSelect_00 / FileSelect_00 / Option_00 render via AutoModal!
            if (snap.Scene == Nsmb2SceneId::TitleMenu) {
                if (snap.TopWipeActive || snap.BottomWipeActive ||
                    input.UpperFadeAlpha >= 0.15F ||
                    snap.PlayerSelectState == Nsmb2PanelLifecycle::Opening) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                return Nsmb2OverlayMode::None;
            }

            // World Map: let real 3DS CommonWindowA Pause & Dialogs render via AutoModal
            // (return None); otherwise show clean native CourseSelect_00 overview strip
            // or full 3DS CourseSelect_00 world graph on Minus (-)!
            if (snap.Scene == Nsmb2SceneId::CourseSelect && !input.LowerScreenShown &&
                !input.HideHud && !IsPanelVisible(snap.CommonWindowState)) {
                if (snap.TopWipeActive || snap.BottomWipeActive ||
                    IsPanelVisible(snap.CoursePauseTopState) ||
                    input.UpperFadeAlpha >= 0.05F) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                return fullWorldMapOpen ? Nsmb2OverlayMode::WorldMapFullView
                                        : Nsmb2OverlayMode::WorldMapHud;
            }

            // In-Course:
            //   - Wipes -> CutsceneClean (hides HUD & suppresses raw modal)
            //   - Pause (CommonWindowA or PauseTop_00) -> CoursePauseHideHud
            //     (hides gameplay HUD in 0-frame lockstep while REAL 3DS Pause renders via AutoModal!)
            //   - Active gameplay -> CourseHud
            if (snap.Scene == Nsmb2SceneId::Course) {
                if (snap.TopWipeActive) {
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
            }
            return Nsmb2OverlayMode::None;
        }

        // Probe-only fallback when guest snapshot is unavailable (non-EUR regions).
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
                mMode == Nsmb2OverlayMode::WorldMapFullView)
            ? StarboardCtr::TitleOverlayLowerPicture::Fresh
            : StarboardCtr::TitleOverlayLowerPicture::AsShown;
    }

    void Draw(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void Shutdown() noexcept;

    // Inspection accessors for host unit tests.
    [[nodiscard]] Nsmb2OverlayMode Mode() const noexcept { return mMode; }
    [[nodiscard]] bool Is2PCourse() const noexcept { return mIs2PCourse; }
    [[nodiscard]] const std::array<bool, 3>& CollectedStarCoins() const noexcept { return mCollected; }
    [[nodiscard]] uint8_t FullWorldMapCursor() const noexcept { return mWorldMapCursor; }
    void SetLanguageOverrideForTest(std::string_view lang) noexcept { mLangOverride = lang; }
    void DisableAssetLoadForTest(bool disable) noexcept { mSkipAssetLoadForTest = disable; }

  private:
    void EnsureAssetsLoaded() noexcept;
    void DrawCourseHud(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawWorldMapHud(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawWorldMapFullView(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;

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
        const uint8_t item = mIs2PCourse ? mSnap.ReserveItemP2 : mSnap.ReserveItemP1;
        return item != Nsmb2UiOffsets::kReserveItemNone;
    }

    Nsmb2OverlayMode mMode = Nsmb2OverlayMode::None;
    Nsmb2OverlayMode mPrevMode = Nsmb2OverlayMode::None;
    bool mCutsceneHidesHud = false;
    bool mPrevHidHud = false;
    uint32_t mModeFrames = 0U;
    double mModeEnteredAt = 0.0;
    Nsmb2UiGuestSnapshot mSnap{};

    bool mIs2PCourse = false;
    std::array<bool, 3> mCollected = {false, false, false};
    bool mFullWorldMapOpen = false;
    uint8_t mWorldMapCursor = 0U;

    float mLastCanvasW = 1280.0F;
    float mLastCanvasH = 720.0F;

    // Minimal texture set: native empty/gold Star Coins, native Bubble icon,
    // and 256x256 supersampled SDF Reserve Item medallion ring.
    bool mAssetsLoaded = false;
    bool mSkipAssetLoadForTest = false;
    uint64_t mAssetGeneration = 0ULL;
    uint32_t mTexStarCoinSlot = 0U;
    uint32_t mTexStarCoinGold = 0U;
    uint32_t mTexBubbleIcon = 0U;
    uint32_t mTexReserveRing = 0U;

    std::string_view mLangOverride{};
};

} // namespace StarboardTitle
