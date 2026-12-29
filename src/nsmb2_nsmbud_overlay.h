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
//   - WorldMapPause: unified 4-option NSMB2 Pause card recentered cleanly under
//     the lifted PAUSE banner, integrating "Switch to Co-op" (1P) / "Switch to Solo"
//     (2P) natively alongside Continue, Quick Save/Save, and Quit using NSMB2's
//     real .bclim pill & cursor art with zero delay and direct guest dispatch.
//   - CourseHud: bigger/tighter Star Coin empty rings (and 2P collected Star Coins)
//     and silky-smooth 256x256 supersampled SDF circular Reserve Item medallion in
//     Bottom-Left (SM3DL parity) with [-] Switch badge + Minus (-) drop.

#include "nsmb2_ui_guest_state.h"
#include "nsmb2_ui_i18n.h"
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
    WorldMapPause = 6U,      // Unified 4-option World Map Pause card (with Switch to Co-op / Solo)
    TitleFade = 7U,          // Smooth Title bottom-menu / StartUp SD-card fade scrim
};

struct Nsmb2PauseMenuLayout {
    StarboardCtr::TitleOverlayRect PauseCardRect{};
    std::array<StarboardCtr::TitleOverlayRect, 4> ButtonRects{};
};

struct Nsmb2CoursePauseInfoLayout {
    StarboardCtr::TitleOverlayRect HeaderBand{};
    StarboardCtr::TitleOverlayRect FooterBand{};
    StarboardCtr::TitleOverlayRect ProgressTrack{};
    bool ShowProgress = false;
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
    const auto resolve = [&](std::string_view key) noexcept -> std::string_view {
        const char* tr = TranslateNsmb2UiText(key, lang);
        return (tr != nullptr && tr[0] != '\0') ? std::string_view(tr) : key;
    };
    return {
        resolve("World"),
        resolve("Travel"),
        resolve("Close"),
    };
}

class Nsmb2NsmbudOverlay {
  public:
    // Lower draw probe indices matching nsmb2_title_hooks.h (<= 4 quads total!).
    static constexpr uint8_t kProbeStarCoin = 0U;
    static constexpr uint8_t kProbeMarioIcon = 1U;
    static constexpr uint8_t kProbeWorldMapCoin = 2U;
    static constexpr uint8_t kProbeWorldMapStrip = 3U;

    // LowerHudRegion bitmask for CourseSelect_00 World Map strip (Region 3
    // P_MapBaceC + Region 4 endcaps/nodes), wired directly to
    // TitleOverlayInput::LowerHudMatchedMask & LowerHudComposedActive for exact
    // 0-frame lockstep with the lifted strip.
    static constexpr uint8_t kWorldMapStripRegionMask = (1U << 3U) | (1U << 4U);

    [[nodiscard]] static constexpr bool IsWorldMapStripComposed(
        const StarboardCtr::TitleOverlayInput& input) noexcept {
        return (input.LowerHudMatchedMask & kWorldMapStripRegionMask) != 0U &&
               input.LowerHudComposedActive;
    }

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

    // Larger Top-Left Row 2 Star Coins synced 1:1 with LowerHudRegions 3, 4, 5!
    // Scale 0.64 (+14.3%) -> 25.6u diameter, 27.0u pitch (1.4u crisp gap, left edge 10.0u!).
    static constexpr std::array<float, 3> kStarCoinTargetCentersX = {22.8F, 49.8F, 76.8F};
    static constexpr float kStarCoinTargetCenterY = 44.5F;
    static constexpr float kStarCoinScale = 0.64F;

    // Bottom-Corner NSMBUD Reserve Item & Slim Borderless Auto-Hide P-Meter:
    // Keeps top-center 100% open for jumps and overhead ? blocks, and sits tucked
    // cleanly into the bottom corner at cy = 212.5u (y = 198.5..226.5u, badge bottom
    // 226.8u = 680 px at 720p) well below foreground blocks while still clearing
    // bottom-left FPS & bottom-right Clock pills (which start at y >= 229u / 688 px)!
    //   1P Solo:  Bottom-left safe corner (cx = 22.0u, cy = 212.5u, diam = 28.0u)
    //             with compact Switch D-Pad Up cross badge (r = 4.2u) & borderless
    //             auto-hide P-Meter directly to its right ([40..102, 206.75..218.25]).
    //   2P Co-op: Symmetrical P1 bottom-left (cx = 22.0u) + P2 bottom-right
    //             (cx = canvasW - 22.0u), diam = 27.0u, compact D-Pad Up badge
    //             (r = 4.0u), and mirrored borderless auto-hide P-Meters extending inward.
    static constexpr float kReserveTargetX = 22.0F;
    static constexpr float kReserveTargetY = 212.5F;
    static constexpr float kReserveRingDiameterUpper = 28.0F;
    static constexpr float kReserveDpadBadgeRadius1P = 4.2F;
    static constexpr float kReserveDpadBadgeRadius2P = 4.0F;
    static constexpr float kReserveDpadBadgeX = 32.1F;
    static constexpr float kReserveDpadBadgeY = 222.6F;
    static constexpr float kReserve2PCornerMarginX = 22.0F;
    static constexpr float kReserve2PTargetY = 212.5F;
    static constexpr float kReserve2PDiameterUpper = 27.0F;
    static constexpr float kPMeterInnerGapX = 40.0F;
    static constexpr float kPMeterOuterX = 102.0F;
    static constexpr float kPMeterHeightUpper = 11.5F;
    static constexpr size_t kReserveIconCount = 6U;

    // Verified StockIcon_00 itemId ([ScCourse+0xDF/+0xE0]) -> preloaded StockIcon
    // texture index mapping (0=FireFlower, 1=GoldenFlower, 2=Kinoko, 3=MameKinoko,
    // 4=Konoha, 5=Star; -1 = Empty/None).
    [[nodiscard]] static constexpr int ReserveIconIndexForItemId(uint8_t itemId) noexcept {
        switch (itemId) {
        case 0U: return 2; // Mushroom (tt_Kinoko_00)
        case 1U: return 0; // Fire Flower (tt_FireFlower_00)
        case 2U: return 5; // Super Star (ft_Star_00)
        case 3U: return 2; // Mega/fallback -> Mushroom
        case 4U: return 3; // Mini Mushroom (tt_MameKinoko_00)
        case 5U: return 2; // Extra fallback -> Mushroom
        case 6U: return 4; // Super Leaf (tt_Konoha_00)
        case 7U: return 1; // Gold Flower (tt_GoldenFlower_00)
        case 8U: return 4; // White Tanooki -> Super Leaf
        default: return -1;
        }
    }

    // Exact StockIcon_00 lower-screen touch centers (player-driven D-Pad Up hold).
    static constexpr uint16_t kReserve1PTouchX = 248U;
    static constexpr uint16_t kReserve1PTouchY = 147U;
    static constexpr uint16_t kReserve2PTouchX = 276U;
    static constexpr uint16_t kReserve2PTouchY = 146U;

    // World Map overview strip bounds matching LowerHudRegion 3 (P_MapBaceL/C/R
    // rounded white map card [9..311.5, 0..88] + CourseSelectParts nodes & paths,
    // anchored at (160, 88) -> (200, 240) flush at bottom edge, Scale = 0.42F,
    // WideSide = 0.0F; excludes P_BasePattern_00 outer lower-screen backdrop!).
    static constexpr float kWorldMapSrcLeft = 9.0F;
    static constexpr float kWorldMapSrcTop = 0.0F;
    static constexpr float kWorldMapSrcRight = 311.5F;
    static constexpr float kWorldMapSrcBottom = 88.0F;
    static constexpr float kWorldMapLiftScale = 0.42F;
    static constexpr float kWorldMapLiftAnchorY = 88.0F;
    static constexpr float kWorldMapLiftTargetY = 240.0F;

    // Pause card inner crop strictly inside CommonWindowA P_YellowBase_00
    // ([16.02..303.98, 15.51..218.49]) so zero darkened PlaySceneInfoMeter or
    // P_BGGra_00_00 backdrop pixels ever appear around the card!
    static constexpr float kPauseSrcLeft = 17.0F;
    static constexpr float kPauseSrcTop = 16.5F;
    static constexpr float kPauseSrcRight = 303.0F;
    static constexpr float kPauseSrcBottom = 217.5F;

    // Fast analytic SDF pixel-buffer builders (thread-safe, unit-testable on host).
    [[nodiscard]] static StarboardCtr::TitleOverlayPixels BuildReserveRingPixels() noexcept;
    [[nodiscard]] static StarboardCtr::TitleOverlayPixels BuildNsmb2PauseCardBgPixels(
        uint32_t w = 512U, uint32_t h = 364U) noexcept;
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

    // Bottom-Corner Reserve Item medallion bounding square (clears FPS/Clock pills):
    //   1P Solo:  bottom-left at (24, 198), diam = 30u
    //   2P Co-op: P1 bottom-left at (24, 198), P2 bottom-right at (W - 24, 198), diam = 28u.
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayRect ComputeReserveBoxRect(
        float canvasWidth, float canvasHeight, bool is2P = false, uint8_t playerIndex = 0U) noexcept {
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return {};
        }
        const float scale = canvasHeight / 240.0F;
        const float marginX = (is2P ? kReserve2PCornerMarginX : kReserveTargetX) * scale;
        const float logicalY = is2P ? kReserve2PTargetY : kReserveTargetY;
        const float diam = (is2P ? kReserve2PDiameterUpper : kReserveRingDiameterUpper) * scale;
        const float cx = (is2P && playerIndex == 1U) ? (canvasWidth - marginX) : marginX;
        const float cy = logicalY * scale;
        return {cx - diam * 0.5F, cy - diam * 0.5F, diam, diam};
    }

    // Slim borderless auto-hide P-Meter bounding rect cleanly beside the Reserve medallion:
    //   1P / 2P P1 (bottom-left):  [43..105, 192.25..203.75] extending rightward
    //   2P P2      (bottom-right): [W - 105..W - 43, 192.25..203.75] extending leftward.
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayRect ComputePMeterRect(
        float canvasWidth, float canvasHeight, bool is2P = false, uint8_t playerIndex = 0U) noexcept {
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return {};
        }
        const float scale = canvasHeight / 240.0F;
        const float meterW = (kPMeterOuterX - kPMeterInnerGapX) * scale;
        const float meterH = kPMeterHeightUpper * scale;
        const float logicalY = is2P ? kReserve2PTargetY : kReserveTargetY;
        const float cy = logicalY * scale;
        const float x = (is2P && playerIndex == 1U)
            ? (canvasWidth - kPMeterOuterX * scale)
            : (kPMeterInnerGapX * scale);
        return {x, cy - meterH * 0.5F, meterW, meterH};
    }

    [[nodiscard]] static constexpr Nsmb2WorldMapCardLayout ComputeWorldMapCardLayout(
        float canvasWidth, float canvasHeight) noexcept {
        Nsmb2WorldMapCardLayout out{};
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return out;
        }
        const float scale = canvasHeight / 240.0F;
        const float mapW = (kWorldMapSrcRight - kWorldMapSrcLeft) * kWorldMapLiftScale * scale;
        const float mapH = (kWorldMapSrcBottom - kWorldMapSrcTop) * kWorldMapLiftScale * scale;
        const float mapX = (canvasWidth - mapW) * 0.5F;
        const float topLogical =
            kWorldMapLiftTargetY - (kWorldMapLiftAnchorY - kWorldMapSrcTop) * kWorldMapLiftScale;
        const float mapY = topLogical * scale;
        out.OuterCard = {mapX, mapY, mapW, mapH};
        out.MapScreenRect = {mapX, mapY, mapW, mapH};
        return out;
    }

    // Compact (-) Switch badge docked cleanly straddling the World Map strip's
    // top-right corner (never floating outside the strip).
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

    // Exact screen geometry for NSMB2's recentered unified Pause card (matching
    // CommonWindowA_00 290x204 aspect and CommonWindowA_00_Menu4.bclan 4-button
    // stack centers) balanced optically dead-center (~49% H) beneath the lifted
    // PAUSE banner (+68.0F) at both 720p and 1080p!
    [[nodiscard]] static constexpr Nsmb2PauseMenuLayout ComputePauseMenuLayout(
        float canvasWidth, float canvasHeight) noexcept {
        Nsmb2PauseMenuLayout out{};
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return out;
        }
        constexpr float kLogicalW = 290.0F;
        constexpr float kLogicalH = 204.0F;
        constexpr float kHeightFrac = 0.50F;
        constexpr float kVerticalBias = 0.69F;
        // Exact CommonWindowA_00_Menu4.bclan button centers inside P_YellowBase_00
        // (y = +71, +26, -19, -64 relative to center (0, +3), height 203).
        constexpr std::array<float, 4> kButtonCenterYFrac = {
            0.1650F, 0.3867F, 0.6084F, 0.8300F,
        };
        constexpr float kBtnWidthFrac = 0.915F;
        constexpr float kBtnHeightFrac = 0.218F;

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

        const float pillW = cardW * kBtnWidthFrac;
        const float pillH = cardH * kBtnHeightFrac;
        const float pillX = cardX + (cardW - pillW) * 0.5F;
        for (size_t i = 0U; i < 4U; ++i) {
            const float cy = cardY + cardH * kButtonCenterYFrac[i];
            out.ButtonRects[i] = {pillX, cy - pillH * 0.5F, pillW, pillH};
        }
        return out;
    }

    // Exact button rects for NSMB2 CommonWindowA Menu2 (2 buttons: Continue /
    // Return to Map) and Menu3 (3 buttons: Continue / Retry From Start / Quit),
    // matching CommonWindowA_00_Menu2.bclan (y=+29,-17) and Menu3.bclan
    // (y=+50,+4,-42) relative to P_YellowBase_00 center (0,+3), height 203.
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayRect ComputeCoursePauseButtonRect(
        const StarboardCtr::TitleOverlayRect& cardRect,
        uint8_t buttonCount, uint8_t slotIndex) noexcept {
        if (!cardRect.Valid() || slotIndex >= buttonCount ||
            (buttonCount != 2U && buttonCount != 3U)) {
            return {};
        }
        constexpr std::array<float, 2> kMenu2CenterYFrac = {0.3719F, 0.5985F};
        constexpr std::array<float, 3> kMenu3CenterYFrac = {0.2685F, 0.4951F, 0.7217F};
        constexpr float kBtnWidthFrac = 0.915F;
        constexpr float kBtnHeightFrac = 0.218F;
        const float yFrac = (buttonCount == 3U)
            ? kMenu3CenterYFrac[slotIndex]
            : kMenu2CenterYFrac[slotIndex];
        const float pillW = cardRect.W * kBtnWidthFrac;
        const float pillH = cardRect.H * kBtnHeightFrac;
        const float pillX = cardRect.X + (cardRect.W - pillW) * 0.5F;
        const float cy = cardRect.Y + cardRect.H * yFrac;
        return {pillX, cy - pillH * 0.5F, pillW, pillH};
    }

    // Compact, proportionally sized layout for native Course Pause menus:
    //   - 2 buttons (Normal: Continue / Return to Map):
    //       cardW ~ 460 px, cardH ~ 226 px at 720p, y ~ 268..494
    //   - 3 buttons (Coin Rush: Continue / Retry From Start / Quit):
    //       cardW ~ 468 px, cardH ~ 304 px at 720p, y ~ 240..544
    // Uses the exact same pill height as World Map Pause (0.109F * H ~ 78.5 px
    // at 720p), wider horizontal inset (kBtnWidthFrac = 0.855F so golden cursor
    // brackets clear the dark card border by 24-28 px), symmetric top/bottom
    // padding, and clean 12 px inter-pill spacing.
    [[nodiscard]] static constexpr Nsmb2PauseMenuLayout ComputeCoursePauseLayout(
        float canvasWidth, float canvasHeight, uint8_t buttonCount) noexcept {
        Nsmb2PauseMenuLayout out{};
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F ||
            (buttonCount != 2U && buttonCount != 3U)) {
            return out;
        }
        const float s = canvasHeight / 720.0F;
        const bool isThreeBtn = (buttonCount == 3U);
        constexpr float kBtnWidthFrac = 0.855F;
        const float pillH = canvasHeight * 0.109F;
        const float padY = (isThreeBtn ? 22.5F : 28.5F) * s;
        const float gapY = 12.0F * s;
        float cardW = (isThreeBtn ? 468.0F : 460.0F) * s;
        float cardH = 2.0F * padY + static_cast<float>(buttonCount) * pillH +
                      static_cast<float>(buttonCount - 1U) * gapY;
        const float maxW = canvasWidth - 2.0F * canvasHeight * 0.04F;
        float fitScale = 1.0F;
        if (cardW > maxW && maxW > 1.0F) {
            fitScale = maxW / cardW;
            cardW = maxW;
            cardH *= fitScale;
        }
        const float cardX = (canvasWidth - cardW) * 0.5F;
        const float cardY = (isThreeBtn ? 240.0F : 268.0F) * s;
        out.PauseCardRect = {cardX, cardY, cardW, cardH};

        const float scaledPillH = pillH * fitScale;
        const float scaledPadY = padY * fitScale;
        const float scaledGapY = gapY * fitScale;
        const float pillW = cardW * kBtnWidthFrac;
        const float pillX = cardX + (cardW - pillW) * 0.5F;
        for (uint8_t i = 0U; i < buttonCount; ++i) {
            const float py = cardY + scaledPadY + static_cast<float>(i) * (scaledPillH + scaledGapY);
            out.ButtonRects[i] = {pillX, py, pillW, scaledPillH};
        }
        return out;
    }

    // Native Course Pause menus (Menu2 Normal / Menu3 Coin Rush) render cleanly
    // with compact proportional framing, NSMB2 .bclim pill & cursor art, steady
    // ~50% dim scrim, and zero ScreenRegion PlaySceneInfoMeter bleed. Confirm /
    // wait sub-dialogs (Msg2Btn / WaitSpinner) continue using DrawPauseCard!
    [[nodiscard]] static constexpr bool IsNativeCoursePauseMenu(
        const Nsmb2UiGuestSnapshot& snap) noexcept {
        return snap.Valid &&
               snap.Scene == Nsmb2SceneId::Course &&
               IsPanelVisible(snap.CommonWindowState) &&
               (snap.CommonWindowLayoutType == 1U || snap.CommonWindowLayoutType == 2U) &&
               !snap.CommonWindowWaitSpinner;
    }

    // Clean header & footer info bands framing the Course Pause card without
    // overlapping the lifted PAUSE banner (y ~ 84..172 px at 720p) or the Pause
    // card (y ~ 240..600 px at 720p), displaying the skipped bottom-screen info
    // (World-Stage name, 3 Star/Moon Coins, Best Coin Record, live Course Progress
    // Bar, and compact Switch controls hint).
    [[nodiscard]] static constexpr Nsmb2CoursePauseInfoLayout ComputeCoursePauseInfoLayout(
        float canvasWidth, float canvasHeight, bool showProgress) noexcept {
        Nsmb2CoursePauseInfoLayout out{};
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return out;
        }
        const auto pause = ComputePauseMenuLayout(canvasWidth, canvasHeight);
        const auto& card = pause.PauseCardRect;
        if (!card.Valid()) {
            return out;
        }
        const float s = canvasHeight / 720.0F;
        out.ShowProgress = showProgress;

        // Top info pill: sits cleanly between lifted PAUSE banner (~172 px) and card.Y (~240 px).
        const float headerH = 44.0F * s;
        const float headerW = std::min(canvasWidth - 48.0F * s, std::max(card.W, 560.0F * s));
        const float headerGap = 10.0F * s;
        const float headerY = std::max(176.0F * s, card.Y - headerGap - headerH);
        out.HeaderBand = {(canvasWidth - headerW) * 0.5F, headerY, headerW, headerH};

        // Bottom info pill: sits cleanly below card bottom (~600 px) with safe bottom margin.
        const float footerGap = 12.0F * s;
        const float footerH = showProgress ? (78.0F * s) : (40.0F * s);
        const float footerW = std::min(canvasWidth - 48.0F * s, std::max(card.W + 64.0F * s, 600.0F * s));
        const float maxFooterY = canvasHeight - footerH - 16.0F * s;
        const float footerY = std::min(card.Y + card.H + footerGap, maxFooterY);
        out.FooterBand = {(canvasWidth - footerW) * 0.5F, footerY, footerW, footerH};

        if (showProgress) {
            const float trackPadX = 48.0F * s;
            const float trackH = 8.0F * s;
            const float trackY = footerY + 23.0F * s - trackH * 0.5F;
            out.ProgressTrack = {
                out.FooterBand.X + trackPadX,
                trackY,
                std::max(40.0F * s, footerW - 2.0F * trackPadX),
                trackH,
            };
        }
        return out;
    }

    // Formats localized NSMB2 World-Stage label (e.g. "WORLD 1-1", "WORLD 1-Tower",
    // "WORLD 1-Castle", "WORLD 1-A", "WORLD Mushroom-1", "WORLD Star-1").
    [[nodiscard]] static std::string FormatCourseLabel(
        uint8_t world, uint8_t stage, std::string_view lang) noexcept;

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
            //   - Hidden / Opening / closed wipes -> CutsceneClean (pure black
            //     backdrop, SuppressAutoModal = true -> zero 1-frame flash on f=16..19!).
            //   - Active / SubState -> None (AutoModal Rule 2 centered 0.56H dialog).
            //   - Closing -> TitleFade (keeps AutoModal alive while ramping a smooth
            //     full-canvas black fade scrim 0 -> 1 instead of hard-cutting to black!).
            if (snap.Scene == Nsmb2SceneId::StartUp) {
                const float fadeAlpha = EffectiveTitleFadeAlpha(input, snap);
                const bool dialogSteady =
                    snap.CommonWindowState == Nsmb2PanelLifecycle::Active ||
                    snap.CommonWindowState == Nsmb2PanelLifecycle::SubState;
                if (dialogSteady && !snap.TopWipeClosed && !snap.BottomWipeClosed &&
                    fadeAlpha < 0.85F) {
                    return Nsmb2OverlayMode::None;
                }
                if (snap.CommonWindowState == Nsmb2PanelLifecycle::Closing &&
                    !snap.TopWipeClosed && !snap.BottomWipeClosed &&
                    fadeAlpha < 0.99F) {
                    return Nsmb2OverlayMode::TitleFade;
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
            //   - Gate TitleFade strictly on input.LowerScreenShown so it NEVER paints
            //     a stray black rectangle over empty Title grass before the lower menu
            //     card actually appears!
            if (snap.Scene == Nsmb2SceneId::TitleMenu) {
                const float fadeAlpha = EffectiveTitleFadeAlpha(input, snap);
                const bool inAttractCutscene =
                    (snap.TitleAttractDemoState >= 2U) ||
                    (snap.TitleAttractDemoActive && snap.TitleAttractDemoState == 0U);
                if (inAttractCutscene) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                if (snap.TopWipeClosed || snap.BottomWipeClosed ||
                    fadeAlpha >= 0.95F) {
                    // Hold opaque TitleFade black scrim until AutoModal finishes
                    // tearing down (!input.LowerScreenShown) so Choose a file /
                    // Title Mode Select can never flash bright for 1 frame!
                    return input.LowerScreenShown ? Nsmb2OverlayMode::TitleFade
                                                  : Nsmb2OverlayMode::CutsceneClean;
                }
                if (fadeAlpha > 0.01F || snap.TitleAttractDemoState == 1U) {
                    return input.LowerScreenShown ? Nsmb2OverlayMode::TitleFade
                                                  : Nsmb2OverlayMode::None;
                }
                return Nsmb2OverlayMode::None;
            }

            // World Map:
            //   - World Map Pause main menu (CommonWindowA Menu2/Menu3/Menu4 with
            //     PauseTop_00 visible, across Opening/Active/SubState/Closing) ->
            //     WorldMapPause (unified recentered 4-option Pause card integrating
            //     Switch to Co-op / Switch to Solo cleanly inside the card!).
            //   - World Map Pause sub-dialogs (Save/Quit confirm or Saving spinner
            //     under PauseTop_00) -> CoursePauseHideHud (recentered rounded card).
            //   - Active wipes or fade-to-black -> CutsceneClean.
            //   - Otherwise show flush bottom-center CourseSelect_00 strip or full graph.
            if (snap.Scene == Nsmb2SceneId::CourseSelect) {
                const bool worldMapPauseMenu =
                    !input.HideHud &&
                    IsPanelVisible(snap.CoursePauseTopState) &&
                    IsPanelVisible(snap.CommonWindowState) &&
                    snap.CommonWindowLayoutType <= 2U &&
                    !snap.CommonWindowWaitSpinner;
                if (worldMapPauseMenu) {
                    return Nsmb2OverlayMode::WorldMapPause;
                }
                if (snap.TopWipeActive || snap.BottomWipeActive ||
                    input.UpperFadeAlpha >= 0.85F) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                // Keep ALL World Map Pause & Save modal phases ("Save your progress?"
                // -> brief inter-dialog gap -> "Saving..." -> "Progress saved!") in
                // unified CoursePauseHideHud so dim scrim, 0.50H rounded card framing,
                // and HUD hiding remain 100% seamless with zero flicker or taller-box pop!
                if (!input.HideHud &&
                    (IsPanelVisible(snap.CoursePauseTopState) ||
                     IsPanelVisible(snap.CommonWindowState))) {
                    return Nsmb2OverlayMode::CoursePauseHideHud;
                }
                if (!input.LowerScreenShown && !input.HideHud) {
                    if (input.UpperFadeAlpha >= 0.05F) {
                        return Nsmb2OverlayMode::CutsceneClean;
                    }
                    return fullWorldMapOpen ? Nsmb2OverlayMode::WorldMapFullView
                                            : Nsmb2OverlayMode::WorldMapHud;
                }
            }

            // In-Course:
            //   1. Pause (PauseTop_00 or CommonWindowA visible) -> CoursePauseHideHud
            //      FIRST (PauseTop_00 draws a ~0.45 dim scrim on upper screen!).
            //   2. Upper-screen wipes/fades (TopWipeActive || UpperFadeAlpha >= 0.05F) ->
            //      CutsceneClean. NEVER cut on BottomWipeActive alone (at level end
            //      BottomWipeActive starts ~0.4s before TopWipeActive!).
            //   3. Manual LowerScreenShown -> None. Do NOT cut on generic DialogVisible
            //      here: COURSE CLEAR! sparkles trip DialogVisible while genuine
            //      ScCourse dialogs/pause panels are authoritatively caught by
            //      IsPanelVisible(snap.CommonWindowState) in step 1!
            //   4. Active gameplay (!input.HideHud) -> CourseHud WITHOUT depending on
            //      input.LowerHudPresent (prevents permanent SuppressLowerHud feedback
            //      deadlock after Frame-1 TopWipeActive!).
            if (snap.Scene == Nsmb2SceneId::Course) {
                if (IsPanelVisible(snap.CoursePauseTopState) ||
                    IsPanelVisible(snap.CommonWindowState)) {
                    return Nsmb2OverlayMode::CoursePauseHideHud;
                }
                if (snap.TopWipeActive || input.UpperFadeAlpha >= 0.05F) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                if (input.LowerScreenShown) {
                    return Nsmb2OverlayMode::None;
                }
                if (!input.HideHud) {
                    return Nsmb2OverlayMode::CourseHud;
                }
                return Nsmb2OverlayMode::None;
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
        // WorldMapHud uses PICA LowerHudRegion 6 (transparent floating nodes/paths
        // with zero background card) -> AsShown enables LowerHudCompose directly!
        // WorldMapFullView renders the intact 320x240 CourseSelect_00 card -> Fresh.
        if (mMode == Nsmb2OverlayMode::WorldMapFullView) {
            return StarboardCtr::TitleOverlayLowerPicture::Fresh;
        }
        if (mMode == Nsmb2OverlayMode::CoursePauseHideHud &&
            IsPanelVisible(mSnap.CommonWindowState) &&
            !IsNativeCoursePauseMenu(mSnap)) {
            return StarboardCtr::TitleOverlayLowerPicture::Fresh;
        }
        return StarboardCtr::TitleOverlayLowerPicture::AsShown;
    }

    void Draw(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void Shutdown() noexcept;

    void SetCoopActiveForDisplay(bool coopActive) noexcept { mCoopActiveForDisplay = coopActive; }
    [[nodiscard]] bool CoopActiveForDisplay() const noexcept { return mCoopActiveForDisplay; }
    void SetAlwaysSaveOnMapForDisplay(bool enabled) noexcept { mAlwaysSaveOnMapForDisplay = enabled; }
    [[nodiscard]] bool AlwaysSaveOnMapForDisplay() const noexcept { return mAlwaysSaveOnMapForDisplay; }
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
    [[nodiscard]] int32_t ConsumePendingPauseButtonId() noexcept {
        const int32_t btn = mPendingPauseButtonId;
        mPendingPauseButtonId = -1;
        return btn;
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
    [[nodiscard]] uint8_t WorldMapPauseCursor() const noexcept { return mWorldMapPauseCursor; }
    [[nodiscard]] uint8_t CoursePauseCursor() const noexcept { return mCoursePauseCursor; }
    [[nodiscard]] bool WorldMapProbeSeen() const noexcept { return mWorldMapProbeSeen; }
    [[nodiscard]] bool ShouldShowWorldMapHudBadge() const noexcept {
        return mWorldMapProbeSeen && !mSnap.TopWipeActive && !mSnap.BottomWipeActive;
    }
    [[nodiscard]] float PauseModalScrimAlpha() const noexcept { return mPauseModalScrimAlpha; }
    void SetLanguageOverrideForTest(std::string_view lang) noexcept { mLangOverride = lang; }
    void DisableAssetLoadForTest(bool disable) noexcept { mSkipAssetLoadForTest = disable; }
    void SetTestTexturesForTest(uint32_t starCoinSlot, uint32_t starCoinGold,
                                uint32_t moonCoinGold, uint32_t reserveRing,
                                uint32_t pauseCardBg, uint32_t pauseCardFrame,
                                uint32_t pauseBtnLeft, uint32_t pauseBtnCenter,
                                uint32_t selectCursorCorner,
                                uint32_t pauseCardBgCompact = 0U) noexcept {
        mTexStarCoinSlot = starCoinSlot;
        mTexStarCoinGold = starCoinGold;
        mTexMoonCoinGold = moonCoinGold;
        mTexReserveRing = reserveRing;
        mTexPauseCardBg = pauseCardBg;
        mTexPauseCardBgCompact = pauseCardBgCompact;
        mTexPauseCardFrame = pauseCardFrame;
        mTexPauseBtnLeft = pauseBtnLeft;
        mTexPauseBtnCenter = pauseBtnCenter;
        mTexSelectCursorCorner = selectCursorCorner;
    }

  private:
    struct PreloadedAssetBundle {
        std::optional<StarboardCtr::TitleOverlayPixels> StarCoinSlot;
        std::optional<StarboardCtr::TitleOverlayPixels> StarCoinGold;
        std::optional<StarboardCtr::TitleOverlayPixels> MoonCoinGold;
        std::optional<StarboardCtr::TitleOverlayPixels> BubbleIcon;
        std::optional<StarboardCtr::TitleOverlayPixels> ReserveRing;
        std::optional<StarboardCtr::TitleOverlayPixels> PauseCardBg;
        std::optional<StarboardCtr::TitleOverlayPixels> PauseCardBgCompact;
        std::optional<StarboardCtr::TitleOverlayPixels> PauseCardFrame;
        std::optional<StarboardCtr::TitleOverlayPixels> PauseBtnLeft;
        std::optional<StarboardCtr::TitleOverlayPixels> PauseBtnCenter;
        std::optional<StarboardCtr::TitleOverlayPixels> SelectCursorCorner;
        // 6 StockIcon.arc .bclim icons (FireFlower, GoldenFlower, Kinoko, MameKinoko, Konoha, Star)
        std::array<std::optional<StarboardCtr::TitleOverlayPixels>, kReserveIconCount> ReserveIcons;
        // 2 PlaySceneTop.arc .bclim P-Meter textures (TailMeterTriangle, TailMeterP)
        std::optional<StarboardCtr::TitleOverlayPixels> PMeterTriangle;
        std::optional<StarboardCtr::TitleOverlayPixels> PMeterP;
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
    void DrawPauseCardBackground(StarboardCtr::TitleOverlayCanvas& canvas,
                                 const StarboardCtr::TitleOverlayRect& card,
                                 float s, float animAlpha,
                                 bool compact = false) const noexcept;
    struct PausePillButtonSpec {
        StarboardCtr::TitleOverlayRect Pill{};
        std::string_view Label{};
        bool Selected = false;
        bool Disabled = false;
        float SlotFlash = 0.0F;
    };

    void DrawPausePillButtons(StarboardCtr::TitleOverlayCanvas& canvas,
                              const PausePillButtonSpec* buttons, size_t count,
                              float cardH, float s, float animAlpha,
                              std::string_view lang, float cursorPulse) const noexcept;
    void DrawPauseModalScrim(StarboardCtr::TitleOverlayCanvas& canvas,
                             float scrimAlpha) const noexcept;
    void DrawNativeCoursePause(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawPauseCard(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawWorldMapPause(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawTitleFade(StarboardCtr::TitleOverlayCanvas& canvas) noexcept;
    void RoutePauseCardTouch(const StarboardCtr::TitleOverlayInput& input,
                             StarboardCtr::TitleOverlayInputResult& res) noexcept;

    // Tracks World Map strip presence with exact 0-frame lockstep when
    // LowerHudMatchedMask / LowerHudComposedActive reports compose state, and
    // 2-frame hold hysteresis for probe-only frames so brief 1-2 frame
    // lower-pass skips never blink the (-) badge.
    void UpdateWorldMapStripPresence(bool stripSeenThisFrame,
                                     bool allowHold) noexcept {
        if (!allowHold) {
            mWorldMapProbeSeen = false;
            mWorldMapProbeMissFrames = 0U;
            return;
        }
        if (stripSeenThisFrame) {
            mWorldMapProbeSeen = true;
            mWorldMapProbeMissFrames = 0U;
        } else if (mWorldMapProbeSeen) {
            if (mWorldMapProbeMissFrames < 2U) {
                ++mWorldMapProbeMissFrames;
            } else {
                mWorldMapProbeSeen = false;
            }
        }
    }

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
        // (even in 2P co-op), and NSMB2 (0x0035E1C8) treats IDs < 9 (0..8) as valid
        // populated power-ups while 9 (kReserveItemNone) / >= 9 means empty.
        return mSnap.ReserveItemP1 < Nsmb2UiOffsets::kReserveItemNone;
    }

    Nsmb2OverlayMode mMode = Nsmb2OverlayMode::None;
    Nsmb2OverlayMode mPrevMode = Nsmb2OverlayMode::None;
    bool mCutsceneHidesHud = false;
    bool mPrevHidHud = false;
    bool mCourseHudWarmupHide = false;
    bool mCourseHudSeenLowerHud = false;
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
    float mPauseModalScrimAlpha = 0.0F;
    bool mWorldMapProbeSeen = false;
    uint8_t mWorldMapProbeMissFrames = 0U;
    bool mTitleLowerScreenShown = false;
    bool mStartUpClosingActive = false;
    double mStartUpClosingStartedAt = 0.0;
    bool mTitleInputSwallowLatch = false;
    bool mTitleAttractSkipRequested = false;
    bool mPrevTitleAttractActive = false;
    Nsmb2SceneId mPrevSnapScene = Nsmb2SceneId::Unknown;
    bool mFullWorldMapOpen = false;
    uint8_t mWorldMapCursor = 0U;
    uint8_t mWorldMapPauseCursor = 0U;
    uint8_t mCoursePauseCursor = 0U;
    int32_t mPendingPauseButtonId = -1;
    uint8_t mPauseConfirmSlot = 0xFFU;
    double mPauseConfirmFlashAt = -10.0;
    bool mCoopActiveForDisplay = false;
    bool mAlwaysSaveOnMapForDisplay = false;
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
    uint32_t mTexPauseCardBg = 0U;
    uint32_t mTexPauseCardBgCompact = 0U;
    uint32_t mTexPauseCardFrame = 0U;
    uint32_t mTexPauseBtnLeft = 0U;
    uint32_t mTexPauseBtnCenter = 0U;
    uint32_t mTexSelectCursorCorner = 0U;
    std::array<uint32_t, kReserveIconCount> mTexReserveIcons{};
    uint32_t mTexPMeterTriangle = 0U;
    uint32_t mTexPMeterP = 0U;

    std::string_view mLangOverride{};
};

} // namespace StarboardTitle
