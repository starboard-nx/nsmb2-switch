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
    CourseHud = 5U,          // Star Coin slots + smooth Reserve Item medallion + Reserve drop badge
    WorldMapPause = 6U,      // Unified 4-option World Map Pause card (with Switch to Co-op / Solo)
    TitleFade = 7U,          // Smooth Title bottom-menu / StartUp SD-card fade scrim
    CoinRushMenu = 8U,       // Clean 16:9 Coin Rush menus via transparent PICA LowerMenuLifts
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

struct Nsmb2TopLeftHudCompactOffsets {
    // Vertical shifts in unscaled 3DS upper-screen pixels (scaled by hudScale):
    //   - StarCoinsOffsetY shifts Row 2 Star/Moon Coins up into Row 1 (Y=6.5)
    //     when Lives is hidden.
    //   - CoinsOffsetY shifts UpperHudRegions[0] (Coins, TargetY=61.0) upward
    //     into Row 2 (when either Lives or Star Coins is hidden) or Row 1
    //     (when both Lives and Star Coins are hidden).
    //   - When Coins is hidden, CoinsOffsetY instead parks UpperHudRegions[0]
    //     and [14] off screen (TargetY 61.0 - 141.0 = -80.0, the same off-screen
    //     row as the hidden Lives / Score lifts). Coins is the LAST row of the
    //     top-left stack, so Lives and Star Coins keep their rows unchanged.
    float StarCoinsOffsetY = 0.0F;
    float CoinsOffsetY = 0.0F;
};

struct Nsmb2WorldMapCardLayout {
    StarboardCtr::TitleOverlayRect OuterCard{};
    StarboardCtr::TitleOverlayRect MapScreenRect{};
};

struct Nsmb2Point {
    float X = 0.0F;
    float Y = 0.0F;
};

enum class Nsmb2ReserveBadgeKind : uint8_t {
    DpadUp  = 0U,
    StickUp = 1U,
    Minus   = 2U,
    R3      = 3U,
    X       = 4U,
};

struct Nsmb2HudVisibility {
    bool ShowLives = true;
    bool ShowStarCoins = true;
    bool ShowTimer = true;
    bool ShowScore = true;
    bool ShowReserveItem = true;
    bool ShowPMeter = true;
    bool ShowWorldMap = true;
    bool ShowCoins = true;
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

    // Verified CourseSelect_00 world-button centers (320x240) indexed by internal
    // World ID (0=W1..5=W6, 6=Mushroom, 7=Flower, 8=Star).
    //
    // Retail CourseSelect_00 switches between TWO distinct layouts based on World
    // Star unlock bit ([GameData + 0x04C0] & 0x0100, verified across all 10
    // worldwide Standard & Gold/Special Edition builds):
    //   - Star Locked   (CourseSelect_00_Star_Off.bclan): N_WorldSelect_00.tx = 51,
    //     W6 sits in the middle row (285, 149), and W-Star is parked offscreen (361, 187).
    //   - Star Unlocked (CourseSelect_00_Star.bclan):     N_WorldSelect_00.tx = 56
    //     (+5 px right), W6 moves up to the top row (279, 110 / B_OnOff 278, 111),
    //     and W-Star moves onscreen to bottom-right (278, 186 / B_OnOff 277, 187).
    //
    // At runtime, ResolveWorldNodeTouchCenter / ResolveWorldNodeRingCenter prefer
    // live CourseSelect_00 B_OnOff_00..08 mGlbMtx coordinates read directly from
    // guest RAM, falling back cleanly to the exact verified .bclyt/.bclan tables!
    struct WorldNodeSpec {
        uint8_t WorldId = 0U;
        uint16_t TouchX = 0U;
        uint16_t TouchY = 0U;
        std::string_view ShortTag;
    };
    // Star-Locked layout (CourseSelect_00.bclyt + CourseSelect_00_Star_Off.bclan).
    static constexpr std::array<WorldNodeSpec, 9> kWorldNodes = {{
        {0U,  34U, 148U, "W1"},
        {1U,  82U, 109U, "W2"},
        {2U, 129U, 148U, "W3"},
        {3U, 177U, 109U, "W4"},
        {4U, 225U, 148U, "W5"},
        {5U, 285U, 149U, "W6"},
        {6U,  82U, 187U, "W-M"},
        {7U, 177U, 187U, "W-F"},
        {8U, 278U, 186U, "W-S"},
    }};
    // Star-Unlocked layout (CourseSelect_00.bclyt + CourseSelect_00_Star.bclan).
    static constexpr std::array<WorldNodeSpec, 9> kWorldNodesStarUnlocked = {{
        {0U,  39U, 148U, "W1"},
        {1U,  87U, 109U, "W2"},
        {2U, 134U, 148U, "W3"},
        {3U, 182U, 109U, "W4"},
        {4U, 231U, 148U, "W5"},
        {5U, 279U, 110U, "W6"},
        {6U,  87U, 187U, "W-M"},
        {7U, 182U, 187U, "W-F"},
        {8U, 278U, 186U, "W-S"},
    }};
    // In CourseSelect_00.bclyt, P_IconBox_0X sits at local (+1, +1) inside N_W_0X
    // (scale 0.80), placing the visible circular medallion ring at (+0.8, -0.8)
    // in 320x240 screen space relative to B_OnOff_0X's mGlbMtx center.
    static constexpr float kWorldIconVisualOffsetX = 0.8F;
    static constexpr float kWorldIconVisualOffsetY = -0.8F;

    [[nodiscard]] static constexpr bool IsWorldStarLayoutActive(
        const Nsmb2UiGuestSnapshot& snap) noexcept {
        if (!snap.Valid) {
            return false;
        }
        if (snap.CourseSelectValid) {
            return (snap.UnlockedWorldsMask & static_cast<uint16_t>(1U << 8U)) != 0U;
        }
        return snap.ActiveSaveSlot < 3U && snap.SaveSlots[snap.ActiveSaveSlot].World == 8U;
    }

    // A live B_OnOff center is used only when the snapshot marked it valid AND it
    // is where CourseSelect_00 puts that world (Nsmb2UiOffsets::IsPlausibleCourseSelectNode);
    // otherwise the ring and the A-button touch would follow a stale pane matrix.
    [[nodiscard]] static constexpr bool HasLiveWorldNode(
        uint8_t worldId, const Nsmb2UiGuestSnapshot& snap) noexcept {
        return snap.Valid && worldId < 9U &&
               (snap.CourseSelectNodePosValidMask & static_cast<uint16_t>(1U << worldId)) != 0U &&
               Nsmb2UiOffsets::IsPlausibleCourseSelectNode(
                   worldId, snap.CourseSelectNodeX[worldId], snap.CourseSelectNodeY[worldId]);
    }

    // Authoritative 320x240 touch target center for a World Select button (0..8):
    // uses live B_OnOff_0X mGlbMtx center when available, falling back to exact
    // Star-Unlocked / Star-Locked .bclyt/.bclan coordinates.
    [[nodiscard]] static constexpr Nsmb2Point ResolveWorldNodeTouchCenter(
        uint8_t worldId, const Nsmb2UiGuestSnapshot& snap) noexcept {
        if (worldId >= kWorldNodes.size()) {
            return {};
        }
        if (HasLiveWorldNode(worldId, snap)) {
            return {snap.CourseSelectNodeX[worldId], snap.CourseSelectNodeY[worldId]};
        }
        const auto& table = IsWorldStarLayoutActive(snap) ? kWorldNodesStarUnlocked : kWorldNodes;
        return {static_cast<float>(table[worldId].TouchX), static_cast<float>(table[worldId].TouchY)};
    }

    // Authoritative 320x240 visual selection-ring center over P_IconBox_0X / P_MaruBase_0X.
    [[nodiscard]] static constexpr Nsmb2Point ResolveWorldNodeRingCenter(
        uint8_t worldId, const Nsmb2UiGuestSnapshot& snap) noexcept {
        if (worldId >= kWorldNodes.size()) {
            return {};
        }
        if (HasLiveWorldNode(worldId, snap)) {
            return {
                snap.CourseSelectNodeX[worldId] + kWorldIconVisualOffsetX,
                snap.CourseSelectNodeY[worldId] + kWorldIconVisualOffsetY,
            };
        }
        const auto& table = IsWorldStarLayoutActive(snap) ? kWorldNodesStarUnlocked : kWorldNodes;
        return {static_cast<float>(table[worldId].TouchX), static_cast<float>(table[worldId].TouchY)};
    }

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
    static constexpr uint16_t kReserveCoinRushTouchX = 250U;
    static constexpr uint16_t kReserveCoinRushTouchY = 167U;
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
    static constexpr float kWorldMapLiftAnchorX = 160.0F;
    static constexpr float kWorldMapLiftAnchorY = 88.0F;
    static constexpr float kWorldMapLiftTargetX = 200.0F;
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

    // Clamps host HUD scale to Starboard's standard [0.75, 1.35] range
    // (presets: Compact=0.85, Normal=1.00, Large=1.15, Extra large=1.25).
    [[nodiscard]] static constexpr float ClampHudScale(float hudScale) noexcept {
        if (!(hudScale > 0.0F) || hudScale != hudScale) {
            return 1.0F;
        }
        return hudScale < 0.75F ? 0.75F : (hudScale > 1.35F ? 1.35F : hudScale);
    }

    // Pure geometry helpers (unit-tested directly on host).
    // Computes clean Top-Left HUD compaction offsets when Lives and/or Star Coins
    // are toggled off so remaining rows tuck upward with zero dead vertical gap
    // and identical clearance across hudScale in [0.75, 1.35]:
    //   - Lives=ON,  StarCoins=ON  -> StarCoins +0.0u,  Coins +0.0u   (Y=61.0 at 1.0x)
    //   - Lives=OFF, StarCoins=ON  -> StarCoins -25.2u, Coins -25.2u  (StarCoins top=6.5, Coins Y=35.8)
    //   - Lives=ON,  StarCoins=OFF -> StarCoins +0.0u,  Coins -25.2u  (-28.0u Coin Rush)
    //   - Lives=OFF, StarCoins=OFF -> StarCoins +0.0u,  Coins -54.5u  (Coins Row 1 Y=6.5 at 1.0x)
    //   - Coins=OFF (any Lives / Star Coins state) -> StarCoins as above,
    //     Coins kHiddenCoinsOffsetY (-141.0u -> TargetY -80.0, fully off screen).
    static constexpr float kCoinsRowTargetY = 61.0F;
    static constexpr float kHiddenCoinsTargetY = -80.0F;
    static constexpr float kHiddenCoinsOffsetY = kHiddenCoinsTargetY - kCoinsRowTargetY;

    [[nodiscard]] static constexpr Nsmb2TopLeftHudCompactOffsets ComputeTopLeftHudCompactOffsets(
        bool showLives, bool showStarCoins, bool isCoinRush = false, bool showCoins = true) noexcept {
        if (!showCoins) {
            const float starCoinsOffsetY = (!showLives && showStarCoins) ? -25.2F : 0.0F;
            return {starCoinsOffsetY, kHiddenCoinsOffsetY};
        }
        if (showLives && showStarCoins) {
            return {0.0F, 0.0F};
        }
        if (!showLives && showStarCoins) {
            return {-25.2F, -25.2F};
        }
        if (showLives && !showStarCoins) {
            return {0.0F, isCoinRush ? -28.0F : -25.2F};
        }
        return {0.0F, -54.5F};
    }

    // Scales Star/Moon Coin slots proportionally to hudScale while anchoring
    // flush to left margin X = 10.0u and vertically between PICA-scaled Lives
    // (Row 1: 6.5..6.5+25.16*hs) and Coins (Row 3: 9.0+52.0*hs) with zero overlap
    // across [0.75..1.35] and bit-for-bit parity at Normal (1.0F).
    [[nodiscard]] static constexpr Nsmb2StarCoinSlotRect ComputeStarCoinSlotRect(
        size_t slotIndex, float canvasWidth, float canvasHeight,
        bool /*is2PMode*/ = false, float hudScale = 1.0F,
        float offsetYUpper = 0.0F) noexcept {
        if (slotIndex >= kStarCoinTargetCentersX.size() || canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return {};
        }
        const float hs = ClampHudScale(hudScale);
        const float scale = canvasHeight / 240.0F;
        const float baseDiam = kSlotLowerDiameter * kStarCoinScale;
        const float baseLeft = kStarCoinTargetCentersX[0] - baseDiam * 0.5F;
        const float basePitch = kStarCoinTargetCentersX[1] - kStarCoinTargetCentersX[0];
        const float diamLogical = baseDiam * hs;
        const float cxLogical =
            baseLeft + diamLogical * 0.5F + static_cast<float>(slotIndex) * (basePitch * hs);
        constexpr float kTopLeftRow1Top = 6.5F;
        const float cyLogical =
            kTopLeftRow1Top + (kStarCoinTargetCenterY + offsetYUpper - kTopLeftRow1Top) * hs;
        return {
            cxLogical * scale,
            cyLogical * scale,
            diamLogical * scale,
        };
    }

    // Bottom-Corner Reserve Item medallion bounding square (clears FPS/Clock pills
    // by pinning outer horizontal/bottom edges while scaling medallion diameter by hs):
    //   1P Solo:  bottom-left edge X=8.0u, bottom=226.5u, diam = 28.0u * hs
    //   2P Co-op: P1 bottom-left & P2 bottom-right edge 8.5u, bottom=226.0u, diam = 27.0u * hs.
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayRect ComputeReserveBoxRect(
        float canvasWidth, float canvasHeight, bool is2P = false, uint8_t playerIndex = 0U,
        float hudScale = 1.0F) noexcept {
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return {};
        }
        const float hs = ClampHudScale(hudScale);
        const float scale = canvasHeight / 240.0F;
        const float baseDiam = is2P ? kReserve2PDiameterUpper : kReserveRingDiameterUpper;
        const float baseCenterX = is2P ? kReserve2PCornerMarginX : kReserveTargetX;
        const float baseCenterY = is2P ? kReserve2PTargetY : kReserveTargetY;
        const float outerEdge = baseCenterX - baseDiam * 0.5F;
        const float bottomEdge = baseCenterY + baseDiam * 0.5F;
        const float diamLogical = baseDiam * hs;
        const float marginX = (outerEdge + diamLogical * 0.5F) * scale;
        const float diam = diamLogical * scale;
        const float cx = (is2P && playerIndex == 1U) ? (canvasWidth - marginX) : marginX;
        const float cy = (bottomEdge - diamLogical * 0.5F) * scale;
        return {cx - diam * 0.5F, cy - diam * 0.5F, diam, diam};
    }

    // Slim borderless auto-hide P-Meter bounding rect cleanly beside the Reserve medallion
    // (tracks scaled Reserve medallion edge + gap at every HUD size preset).
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayRect ComputePMeterRect(
        float canvasWidth, float canvasHeight, bool is2P = false, uint8_t playerIndex = 0U,
        float hudScale = 1.0F) noexcept {
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return {};
        }
        const float hs = ClampHudScale(hudScale);
        const float scale = canvasHeight / 240.0F;
        const auto reserve = ComputeReserveBoxRect(canvasWidth, canvasHeight, is2P, playerIndex, hs);
        const float baseDiam = is2P ? kReserve2PDiameterUpper : kReserveRingDiameterUpper;
        const float baseCenterX = is2P ? kReserve2PCornerMarginX : kReserveTargetX;
        const float baseGap = kPMeterInnerGapX - (baseCenterX + baseDiam * 0.5F);
        const float gap = baseGap * hs * scale;
        const float meterW = (kPMeterOuterX - kPMeterInnerGapX) * hs * scale;
        const float meterH = kPMeterHeightUpper * hs * scale;
        const float cy = reserve.Y + reserve.H * 0.5F;
        const float x = (is2P && playerIndex == 1U)
            ? (reserve.X - gap - meterW)
            : (reserve.X + reserve.W + gap);
        return {x, cy - meterH * 0.5F, meterW, meterH};
    }

    // Matches ctr_widescreen_filter.cpp LowerHudRegions[3..4] (ScaleCtrHudCornerTarget
    // with WideSide=0.0, Target=(200,240), Anchor=(160,88), Scale=0.42*hs) to 0.00px
    // across every HUD size preset [0.75..1.35] and aspect ratio (16:9 & 5:3).
    [[nodiscard]] static constexpr Nsmb2WorldMapCardLayout ComputeWorldMapCardLayout(
        float canvasWidth, float canvasHeight, float hudScale = 1.0F) noexcept {
        Nsmb2WorldMapCardLayout out{};
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return out;
        }
        const float hs = ClampHudScale(hudScale);
        const float scale = canvasHeight / 240.0F;
        const float liftScale = kWorldMapLiftScale * hs;
        // Exact ScaleCtrHudCornerTarget(TargetX=200, TargetY=240, WideSide=0, hs):
        //   center-anchored X: 200 + (TargetX - 200) * hs
        //   bottom-anchored Y: TargetY > 231 (240 - 9 safe margin) stays pinned at 240.0
        constexpr float kSafeBottomMargin = 240.0F - 9.0F;
        const float targetX = 200.0F + (kWorldMapLiftTargetX - 200.0F) * hs;
        const float targetY = (kWorldMapLiftTargetY <= kSafeBottomMargin)
            ? (kSafeBottomMargin - (kSafeBottomMargin - kWorldMapLiftTargetY) * hs)
            : kWorldMapLiftTargetY;
        const float mapW = (kWorldMapSrcRight - kWorldMapSrcLeft) * liftScale * scale;
        const float mapH = (kWorldMapSrcBottom - kWorldMapSrcTop) * liftScale * scale;
        const float mapX = canvasWidth * 0.5F +
            ((targetX - 200.0F) + (kWorldMapSrcLeft - kWorldMapLiftAnchorX) * liftScale) * scale;
        const float topLogical =
            targetY + (kWorldMapSrcTop - kWorldMapLiftAnchorY) * liftScale;
        const float mapY = topLogical * scale;
        out.OuterCard = {mapX, mapY, mapW, mapH};
        out.MapScreenRect = {mapX, mapY, mapW, mapH};
        return out;
    }

    // Compact (-) Switch badge docked cleanly straddling the World Map strip's
    // top-right corner (inset scales with hudScale so it never drifts at 0.75..1.35).
    [[nodiscard]] static constexpr Nsmb2Point ComputeWorldMapMinusBadgeCenter(
        const StarboardCtr::TitleOverlayRect& mapRect, float canvasHeight,
        float hudScale = 1.0F) noexcept {
        if (!mapRect.Valid() || canvasHeight <= 0.0F) {
            return {};
        }
        const float sHud = (canvasHeight / 720.0F) * ClampHudScale(hudScale);
        return {mapRect.X + mapRect.W - 6.0F * sHud, mapRect.Y + 6.0F * sHud};
    }

    // Combines upper-screen GPU fade alpha with guest WipeMgr::sTop/sBottom
    // normalized fader progress so TitleFade tracks fade-in and fade-out
    // smoothly even when UpperFadeAlpha alone is unavailable or lagging.
    // On StartUp (boot SD-card / SpotPass loading dialog), NSMB2 keeps the top
    // screen closed/black while displaying the yellow loading dialog on the
    // lower screen, so StartUp tracks ONLY the lower-screen fader.
    [[nodiscard]] static constexpr float EffectiveTitleFadeAlpha(
        const StarboardCtr::TitleOverlayInput& input,
        const Nsmb2UiGuestSnapshot& snap) noexcept {
        if (snap.Valid && snap.Scene == Nsmb2SceneId::StartUp) {
            if (snap.BottomWipeClosed) {
                return 1.0F;
            }
            if (snap.BottomWipeAlpha < 0.0F) {
                return 0.0F;
            }
            if (snap.BottomWipeAlpha > 1.0F) {
                return 1.0F;
            }
            return snap.BottomWipeAlpha;
        }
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

    // Borderless NSMBU-Deluxe course info footer cleanly below the compact
    // Course Pause card (ZERO overlap with the lifted PAUSE banner y=120..237
    // or the yellow Pause card y=268..494 [2-btn] / y=240..544 [3-btn], and
    // ZERO dark container box!).
    //   - HeaderBand:    Row 1 floating metadata strip (Course Name, 3 Star/Moon
    //                    Coins, Best Coin Record, and Reserve Item medallion(s))
    //   - ProgressTrack: Row 2 original 3DS course progress bar (Start ->
    //                    Midpoint Flag -> Mario/Luigi heads -> Goal/Bowser)
    //   - FooterBand:    Clean bounding band covering Row 2 when shown.
    [[nodiscard]] static constexpr Nsmb2CoursePauseInfoLayout ComputeCoursePauseInfoLayout(
        float canvasWidth, float canvasHeight, bool showProgress,
        uint8_t buttonCount = 2U) noexcept {
        Nsmb2CoursePauseInfoLayout out{};
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return out;
        }
        const uint8_t effectiveBtns = (buttonCount == 3U) ? 3U : 2U;
        const auto pause = ComputeCoursePauseLayout(canvasWidth, canvasHeight, effectiveBtns);
        const auto& card = pause.PauseCardRect;
        if (!card.Valid()) {
            return out;
        }
        const float s = canvasHeight / 720.0F;
        const bool isThreeBtn = (effectiveBtns == 3U);
        out.ShowProgress = showProgress;

        // Row 1 (Meta strip): cleanly beneath the yellow Pause card, generously
        // sized for handheld 720p and docked 1080p legibility.
        const float metaH = (isThreeBtn ? 50.0F : 58.0F) * s;
        const float metaGap = (isThreeBtn ? 16.0F : 22.0F) * s;
        const float metaW = std::min(canvasWidth - 64.0F * s, 960.0F * s);
        const float metaY = card.Y + card.H + metaGap;
        out.HeaderBand = {(canvasWidth - metaW) * 0.5F, metaY, metaW, metaH};

        // Row 2 (Course Progress Bar): cleanly beneath Row 1 with room for
        // larger original 3DS Mario/Luigi head & Checkpoint Flag sprites above track.
        if (showProgress) {
            const float trackW = std::min(canvasWidth - 140.0F * s, 720.0F * s);
            const float trackH = 12.0F * s;
            const float trackOffsetFromMetaBottom = (isThreeBtn ? 48.0F : 64.0F) * s;
            const float maxTrackCy = canvasHeight - 36.0F * s;
            const float trackCy = std::min(metaY + metaH + trackOffsetFromMetaBottom, maxTrackCy);
            out.ProgressTrack = {
                (canvasWidth - trackW) * 0.5F,
                trackCy - trackH * 0.5F,
                trackW,
                trackH,
            };
            const float footerTop = trackCy - 44.0F * s;
            const float footerH = 68.0F * s;
            out.FooterBand = {
                out.ProgressTrack.X - 28.0F * s,
                footerTop,
                out.ProgressTrack.W + 56.0F * s,
                footerH,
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

    [[nodiscard]] static constexpr bool IsCoinRushScene(Nsmb2SceneId scene) noexcept {
        return scene == Nsmb2SceneId::CoinRushMenu ||
               scene == Nsmb2SceneId::CoinRushMiiSelect ||
               scene == Nsmb2SceneId::CoinRushResult ||
               scene == Nsmb2SceneId::PackSelect ||
               scene == Nsmb2SceneId::Shop;
    }

    // Exact transparent PICA LowerMenuLift placements for Coin Rush sub-screens
    // (dropping full-screen 320x240 CoinRushBg_00 while floating original 3DS
    // alpha-blended buttons alongside the repositioned .bclyt top-screen cards).
    [[nodiscard]] static constexpr std::array<StarboardCtr::TitleOverlayLowerLiftSpec,
                                              StarboardCtr::TitleOverlayInputResult::kMaxLowerMenuLifts>
    ComputeCoinRushLowerLifts(Nsmb2SceneId scene) noexcept {
        std::array<StarboardCtr::TitleOverlayLowerLiftSpec,
                   StarboardCtr::TitleOverlayInputResult::kMaxLowerMenuLifts>
            lifts{};
        if (scene == Nsmb2SceneId::CoinRushMenu) {
            auto& main = lifts[0];
            main.Active = true;
            main.SrcLeft = 0.0F;
            main.SrcTop = 0.0F;
            main.SrcRight = 320.0F;
            main.SrcBottom = 240.0F;
            main.MaxDrawWidth = 316.0F;
            main.MaxDrawHeight = 230.0F;
            main.AnchorX = 160.0F;
            main.AnchorY = 120.0F;
            main.TargetX = 306.0F;
            main.TargetY = 128.0F;
            main.Scale = 0.59F;
            main.WideSide = 0.0F;
            main.ClipToSourceRegion = true;
            main.ClipLeft = 0.0F;
            main.ClipTop = 0.0F;
            main.ClipRight = 320.0F;
            main.ClipBottom = 240.0F;
        } else if (scene == Nsmb2SceneId::PackSelect) {
            // Lift 0: Action buttons ("Challenge as Mario" / "Challenge as White
            // Raccoon Mario") + L/R touch arrows cleanly below selected pack card.
            auto& pills = lifts[0];
            pills.Active = true;
            pills.SrcLeft = 0.0F;
            pills.SrcTop = 38.0F;
            pills.SrcRight = 320.0F;
            pills.SrcBottom = 188.0F;
            pills.MaxDrawWidth = 316.0F;
            pills.MaxDrawHeight = 230.0F;
            pills.AnchorX = 160.0F;
            pills.AnchorY = 113.0F;
            pills.TargetX = 200.0F;
            pills.TargetY = 173.8F;
            pills.Scale = 0.44F;
            pills.WideSide = 0.0F;
            pills.ClipToSourceRegion = true;
            pills.ClipLeft = 0.0F;
            pills.ClipTop = 38.0F;
            pills.ClipRight = 320.0F;
            pills.ClipBottom = 188.0F;

            // Lift 1: Bottom-left Back button tucked cleanly left of the pills
            // and above PackSelectTop_00's [L] button (Y=208..240).
            auto& back = lifts[1];
            back.Active = true;
            back.SrcLeft = 0.0F;
            back.SrcTop = 204.0F;
            back.SrcRight = 86.0F;
            back.SrcBottom = 240.0F;
            back.MaxDrawWidth = 92.0F;
            back.MaxDrawHeight = 70.0F;
            back.AnchorX = 43.0F;
            back.AnchorY = 222.0F;
            back.TargetX = 36.0F;
            back.TargetY = 194.0F;
            back.Scale = 0.50F;
            back.WideSide = 0.0F;
            back.ClipToSourceRegion = true;
            back.ClipLeft = 0.0F;
            back.ClipTop = 204.0F;
            back.ClipRight = 86.0F;
            back.ClipBottom = 240.0F;
        } else if (scene == Nsmb2SceneId::CoinRushMiiSelect) {
            // Clips at Y<=240 to exclude offscreen N_MyDataBtn_00 (Y=286..360)!
            auto& list = lifts[0];
            list.Active = true;
            list.SrcLeft = 0.0F;
            list.SrcTop = 0.0F;
            list.SrcRight = 320.0F;
            list.SrcBottom = 240.0F;
            list.MaxDrawWidth = 316.0F;
            list.MaxDrawHeight = 230.0F;
            list.AnchorX = 160.0F;
            list.AnchorY = 120.0F;
            list.TargetX = 308.0F;
            list.TargetY = 130.0F;
            list.Scale = 0.60F;
            list.WideSide = 0.0F;
            list.ClipToSourceRegion = true;
            list.ClipLeft = 0.0F;
            list.ClipTop = 0.0F;
            list.ClipRight = 320.0F;
            list.ClipBottom = 240.0F;
        } else if (scene == Nsmb2SceneId::Shop) {
            // Sized at 0.45F centered in x=[128..272] (clearing ShopTop L/R bar
            // at x<=62 and x>=338) and y=[125..233] (clearing patched N_Scroll_00
            // bottom y=121.04 and screen bottom y=240).
            auto& shop = lifts[0];
            shop.Active = true;
            shop.SrcLeft = 0.0F;
            shop.SrcTop = 0.0F;
            shop.SrcRight = 320.0F;
            shop.SrcBottom = 240.0F;
            shop.MaxDrawWidth = 316.0F;
            shop.MaxDrawHeight = 230.0F;
            shop.AnchorX = 160.0F;
            shop.AnchorY = 120.0F;
            shop.TargetX = 200.0F;
            shop.TargetY = 179.0F;
            shop.Scale = 0.45F;
            shop.WideSide = 0.0F;
            shop.ClipToSourceRegion = true;
            shop.ClipLeft = 0.0F;
            shop.ClipTop = 0.0F;
            shop.ClipRight = 320.0F;
            shop.ClipBottom = 240.0F;
        }
        return lifts;
    }

    // Coin Rush in-course lower HUD lift (PlaySceneInfoMeterCoin1P_00 &
    // PlaySceneInfoMeterCoinStreetPass_00 lack T_ScoreNumber_00 & P_MarioA):
    // lifts "Course 1/2/3" (T_World_00/T_WorldS_00) cleanly into Top-Left Row 1
    // AND latches LowerHudPresent so Coins & Timer never get suppressed!
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayLowerLiftSpec
    ComputeCoinRushCourseHudLift() noexcept {
        StarboardCtr::TitleOverlayLowerLiftSpec lift{};
        lift.Active = true;
        lift.SrcLeft = 8.0F;
        lift.SrcTop = 2.0F;
        lift.SrcRight = 260.0F;
        lift.SrcBottom = 40.0F;
        // Include narrow sibling glyphs of "Course 1/2/3": live Coin Rush draws
        // emit the course digit at 20.0x30.4 ([160.2..180.2]) and icon/accent at
        // 22.4x23.2 ([122.6..145.0]), while rejecting tiny <=13px noise quads.
        lift.MinDrawWidth = 14.0F;
        lift.MinDrawHeight = 14.0F;
        lift.MaxDrawWidth = 252.0F;
        lift.MaxDrawHeight = 38.0F;
        lift.AnchorX = 13.0F;
        lift.AnchorY = 5.0F;
        lift.TargetX = 10.0F;
        lift.TargetY = 6.5F;
        lift.Scale = 0.68F;
        lift.WideSide = -1.0F;
        lift.ClipToSourceRegion = false;
        // Texture-size agnostic: MarioFontCn32.bcfnt (zh-Hans) & MarioFontKr32.bcfnt
        // (ko) use 512x128 sheets rather than EUR/USA/JPN/TW 256x512.
        lift.RequireUpper3dScene = true;
        lift.HideWithHud = true;
        lift.ApplyHudScale = true;
        lift.CountsForHudPresence = true;
        return lift;
    }

    // Main-mode Top-Right Row 1 Score override when the Hide Level Timer cheat is
    // enabled: overrides LowerHudRegion 0 (1P) / Region 1 (2P) placement (after
    // LowerHudRegions still populates mCurrentLowerMatchedHudMask for 2P Lives
    // AlignXWhenRegionMask) so Score tucks flush into the top-right corner
    // (TargetX=390.0, TargetY=6.5, matching Top-Left Row 1 Lives) with zero gap.
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayLowerLiftSpec
    ComputeTopRightScoreLift(bool is2PCourse) noexcept {
        StarboardCtr::TitleOverlayLowerLiftSpec lift{};
        lift.Active = true;
        lift.SrcLeft = is2PCourse ? 92.0F : 26.0F;
        lift.SrcTop = 166.0F;
        lift.SrcRight = is2PCourse ? 228.0F : 172.0F;
        lift.SrcBottom = 200.0F;
        lift.MinDrawWidth = is2PCourse ? 108.0F : 116.0F;
        lift.MinDrawHeight = 14.0F;
        lift.MaxDrawWidth = 140.0F;
        lift.MaxDrawHeight = 32.0F;
        lift.AnchorX = is2PCourse ? 222.0F : 165.4F;
        lift.AnchorY = 169.0F;
        lift.TargetX = 390.0F;
        lift.TargetY = 6.5F;
        lift.Scale = 0.63F;
        lift.WideSide = 1.0F;
        lift.ClipToSourceRegion = false;
        lift.RequireUpper3dScene = true;
        lift.HideWithHud = true;
        lift.ApplyHudScale = true;
        lift.CountsForHudPresence = true;
        return lift;
    }

    // Per-element HUD offscreen hide lifts: preempt the static PICA LowerHudRegion
    // (after LowerHudRegions already recorded mCurrentLowerMatchedHudMask &
    // mCurrentLowerHudPresenceMask!) and place the element strictly outside both
    // 1x (240x400) and 2x-SSAA (480x400) framebuffers (CornerX ~308..316 / 616..632,
    // strictly inside PICA's 0..1023 scissor range) so zero pixels rasterize while
    // keeping LowerHudPresent & 2P Lives alignment 100% intact!
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayLowerLiftSpec
    ComputeHiddenScoreLift(bool is2PCourse) noexcept {
        auto lift = ComputeTopRightScoreLift(is2PCourse);
        lift.TargetX = 200.0F;
        lift.TargetY = -80.0F;
        lift.Scale = 0.05F;
        lift.WideSide = 0.0F;
        lift.ApplyHudScale = false;
        lift.CountsForHudPresence = true;
        return lift;
    }

    // Hides Lives counter in both 1P (PlaySceneInfoMeter_00: P_MarioA [217..245],
    // P_LuijiA [215..247], T_MarioNumber [244.2..317.8]) and 2P Co-op
    // (PlaySceneInfoMeter_2P_00: P_MarioA [192..220], P_LuijiA [216..248],
    // T_MarioNumber [245..318.5]), while MaxDrawWidth=80 strictly excludes
    // T_World_00 (184.6..196.0px wide).
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayLowerLiftSpec
    ComputeHiddenLivesLift(bool is2PCourse = false) noexcept {
        StarboardCtr::TitleOverlayLowerLiftSpec lift{};
        lift.Active = true;
        lift.SrcLeft = is2PCourse ? 188.0F : 210.0F;
        lift.SrcTop = 1.0F;
        lift.SrcRight = 320.0F;
        lift.SrcBottom = 44.0F;
        lift.MinDrawWidth = 10.0F;
        lift.MinDrawHeight = 14.0F;
        lift.MaxDrawWidth = 80.0F;
        lift.MaxDrawHeight = 42.0F;
        lift.AnchorX = is2PCourse ? 192.0F : 217.0F;
        lift.AnchorY = 5.0F;
        lift.TargetX = 200.0F;
        lift.TargetY = -80.0F;
        lift.Scale = 0.05F;
        lift.WideSide = 0.0F;
        lift.ClipToSourceRegion = false;
        lift.RequireUpper3dScene = true;
        lift.HideWithHud = true;
        lift.ApplyHudScale = false;
        lift.CountsForHudPresence = false;
        return lift;
    }

    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayLowerLiftSpec
    ComputeHiddenCoinRushCourseHudLift() noexcept {
        auto lift = ComputeCoinRushCourseHudLift();
        lift.TargetX = 200.0F;
        lift.TargetY = -80.0F;
        lift.Scale = 0.05F;
        lift.WideSide = 0.0F;
        lift.ApplyHudScale = false;
        lift.CountsForHudPresence = true;
        return lift;
    }

    // Coin Rush StreetPass / rival target record lift
    // (PlaySceneInfoMeterCoinStreetPass_00: P_ScoreBase_00 [14..174, 161..225],
    // P_ScoreBaseS_00 [12.4..175.6, 186.1..231.9], T_RecordText_00, and
    // T_Coin4Suuji_00). Uses strict containment (ClipToSourceRegion=false) with
    // SrcTop=159.0F so PlaySceneInfoMeterCoin1P_00's StarCoin sprites (top
    // 140..145) and StockIcon (x>=198) NEVER match in standard 1P Coin Rush,
    // while lifting the full rival target card cleanly below Top-Right Timer
    // (or flush at Row 1 TargetY=6.5 when Hide Level Timer is enabled).
    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayLowerLiftSpec
    ComputeCoinRushTargetRecordLift(bool hideTimer = false) noexcept {
        StarboardCtr::TitleOverlayLowerLiftSpec lift{};
        lift.Active = true;
        lift.SrcLeft = 10.0F;
        lift.SrcTop = 159.0F;
        lift.SrcRight = 178.0F;
        lift.SrcBottom = 234.0F;
        lift.MinDrawWidth = 16.0F;
        lift.MinDrawHeight = 14.0F;
        lift.MaxDrawWidth = 170.0F;
        lift.MaxDrawHeight = 74.0F;
        lift.AnchorX = 174.0F;
        lift.AnchorY = 161.0F;
        lift.TargetX = 390.0F;
        lift.TargetY = hideTimer ? 6.5F : 25.0F;
        lift.Scale = 0.55F;
        lift.WideSide = 1.0F;
        lift.ClipToSourceRegion = false;
        lift.RequireUpper3dScene = true;
        lift.HideWithHud = true;
        lift.ApplyHudScale = true;
        lift.CountsForHudPresence = false;
        return lift;
    }

    // Inverts a normalized host touch/pointer point (PointerX, PointerY in [0..1])
    // through active LowerMenuLifts into exact 320x240 guest lower-screen touch
    // pixels (pure player-driven pass-through, zero timed input synthesis).
    [[nodiscard]] static constexpr bool TryMapLowerLiftTouch(
        const std::array<StarboardCtr::TitleOverlayLowerLiftSpec,
                         StarboardCtr::TitleOverlayInputResult::kMaxLowerMenuLifts>& lifts,
        float pointerX, float pointerY, float canvasWidth, float canvasHeight,
        uint16_t& outTouchX, uint16_t& outTouchY) noexcept {
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return false;
        }
        const float pxPerUpper = canvasHeight / 240.0F;
        if (pxPerUpper <= 0.0F) {
            return false;
        }
        const float px = pointerX * canvasWidth;
        const float py = pointerY * canvasHeight;
        const float upperCanvasW = canvasWidth / pxPerUpper;
        const float extraHalf = (upperCanvasW > 400.0F) ? ((upperCanvasW - 400.0F) * 0.5F) : 0.0F;
        const float uxBase = 200.0F + (px - canvasWidth * 0.5F) / pxPerUpper;
        const float uy = py / pxPerUpper;
        for (const auto& lift : lifts) {
            if (!lift.Valid()) {
                continue;
            }
            const float ux = uxBase - lift.WideSide * extraHalf;
            const float lx = lift.AnchorX + (ux - lift.TargetX) / lift.Scale;
            const float ly = lift.AnchorY + (uy - lift.TargetY) / lift.Scale;
            const float clipL = lift.HasClipRect() ? lift.ClipLeft : lift.SrcLeft;
            const float clipT = lift.HasClipRect() ? lift.ClipTop : lift.SrcTop;
            const float clipR = lift.HasClipRect() ? lift.ClipRight : lift.SrcRight;
            const float clipB = lift.HasClipRect() ? lift.ClipBottom : lift.SrcBottom;
            if (lx >= clipL && lx <= clipR && ly >= clipT && ly <= clipB) {
                const float clampedX = lx < 0.0F ? 0.0F : (lx > 319.0F ? 319.0F : lx);
                const float clampedY = ly < 0.0F ? 0.0F : (ly > 239.0F ? 239.0F : ly);
                outTouchX = static_cast<uint16_t>(clampedX + 0.5F);
                outTouchY = static_cast<uint16_t>(clampedY + 0.5F);
                return true;
            }
        }
        return false;
    }

    // Determines active overlay mode strictly from live guest snapshot + probes.
    // Title menus (Solo/Co-op/Options, File Select, Options) render NSMB2's REAL
    // 3DS UI via AutoModal; Pause renders NSMB2's REAL CommonWindowA buttons cleanly
    // inside our transparent-corner rounded yellow frame (zero darkened bottom bleed,
    // zero dark-rim box, and upper Coins/Timer/TotalCoins hidden cleanly!).
    [[nodiscard]] static constexpr bool IsGameplayOrTransitionScene(Nsmb2SceneId scene) noexcept {
        return scene == Nsmb2SceneId::Course ||
               scene == Nsmb2SceneId::CourseIn ||
               scene == Nsmb2SceneId::CourseSelect ||
               scene == Nsmb2SceneId::ExceedCoinNum ||
               scene == Nsmb2SceneId::Congratulation ||
               scene == Nsmb2SceneId::GameOver ||
               scene == Nsmb2SceneId::OpeningDemo ||
               scene == Nsmb2SceneId::Boot ||
               IsCoinRushScene(scene);
    }

    [[nodiscard]] static constexpr Nsmb2OverlayMode ClassifyMode(
        const StarboardCtr::TitleOverlayInput& input,
        const Nsmb2UiGuestSnapshot& snap,
        bool worldMapProbeSeen,
        bool courseActiveSeen,
        bool fullWorldMapOpen = false,
        Nsmb2SceneId prevScene = Nsmb2SceneId::Unknown) noexcept {
        if (input.Blocked && !input.SettingsMenuOpen && !snap.Valid) {
            return Nsmb2OverlayMode::None;
        }

        if (snap.Valid) {
            // Opening cutscene / boot / course-in / coin milestone transitions:
            // suppress any raw lower box!
            if (snap.Scene == Nsmb2SceneId::OpeningDemo ||
                snap.Scene == Nsmb2SceneId::Boot ||
                snap.Scene == Nsmb2SceneId::CourseIn ||
                snap.Scene == Nsmb2SceneId::Congratulation) {
                return Nsmb2OverlayMode::CutsceneClean;
            }

            // Game Over & ExceedCoinNum (1M / 9,999,999 coin milestone): show
            // CommonWindowA dialogs cleanly when open; suppress stray lower screen
            // during banners & fades!
            if (snap.Scene == Nsmb2SceneId::GameOver ||
                snap.Scene == Nsmb2SceneId::ExceedCoinNum) {
                if (IsPanelVisible(snap.CommonWindowState)) {
                    return Nsmb2OverlayMode::CoursePauseHideHud;
                }
                return Nsmb2OverlayMode::CutsceneClean;
            }

            // Transient scene teardown/swap (currentSceneId == 0 or Unknown)
            // between Course / CourseSelect / Coin Rush scenes: hold CutsceneClean
            // so a 1-frame scene gap can never pop AutoModal Rule 5!
            const uint16_t rawSceneId = static_cast<uint16_t>(snap.Scene);
            if (rawSceneId == 0U || snap.Scene == Nsmb2SceneId::Unknown) {
                if (snap.TopWipeActive || snap.BottomWipeActive ||
                    snap.TopWipeClosed || snap.BottomWipeClosed ||
                    input.UpperFadeAlpha >= 0.85F ||
                    IsGameplayOrTransitionScene(prevScene) ||
                    IsGameplayOrTransitionScene(snap.PrevScene)) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                return Nsmb2OverlayMode::None;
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
                if (dialogSteady && !snap.BottomWipeClosed && fadeAlpha < 0.85F) {
                    return Nsmb2OverlayMode::None;
                }
                if (snap.CommonWindowState == Nsmb2PanelLifecycle::Closing &&
                    !snap.BottomWipeClosed && fadeAlpha < 0.99F) {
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

            // Coin Rush & Pack Select & StreetPass Records & Shop & Results:
            //   - Wipes -> CutsceneClean (SuppressAutoModal = true -> kills
            //     double-faded dark-rim box & Rule 2 -> Rule 5 empty yellow box!).
            //     Do NOT gate on input.UpperFadeAlpha here: CoinRushBgTop_00
            //     P_BasePattern_02 (406x240, 8x8 tt_WindowPatternB_8_00, alpha=128)
            //     and CoinRushMiiListBGTop_00 P_Back_00 (400x240, 8x8 tt_BgPatternA_00,
            //     alpha=255) are steady-state patterned backdrops whose 8x8 textures
            //     publish UpperFadeAlpha=0.50..1.0 on every settled frame, while
            //     WipeMgr (TopWipe*/BottomWipe*) authoritatively tracks every real
            //     Coin Rush transition wipe/fade (and CtrWidescreenFilter still
            //     blocks LowerMenuLifts on dark/untextured fullscreen covers).
            //   - CommonWindowA dialogs ("Please wait...", "~Coin Rush~",
            //     "Activate StreetPass?", Save prompts) -> CoursePauseHideHud
            //     (clean rounded yellow modal + steady dim scrim, zero jump to Rule 5).
            //   - CoinRushResult without CommonWindowA -> None (AutoModal Rule 0
            //     hides the 1-draw bare CoinRushResultBG_00 / failure pattern while
            //     AutoModal Rule 2 pops the 52-pane SaveConfirmWindow_00 "Save this
            //     record? Yes/No" dialog cleanly!).
            //   - Interactive Coin Rush menus -> CoinRushMenu (SuppressAutoModal = true,
            //     transparent PICA LowerMenuLifts drop 320x240 CoinRushBg_00 and
            //     float real 3DS buttons beside the repositioned .bclyt cards!).
            if (IsCoinRushScene(snap.Scene)) {
                if (snap.TopWipeActive || snap.BottomWipeActive ||
                    snap.TopWipeClosed || snap.BottomWipeClosed) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                if (IsPanelVisible(snap.CommonWindowState)) {
                    return Nsmb2OverlayMode::CoursePauseHideHud;
                }
                if (snap.Scene == Nsmb2SceneId::CoinRushResult) {
                    return Nsmb2OverlayMode::None;
                }
                return Nsmb2OverlayMode::CoinRushMenu;
            }

            // World Map:
            //   - World Map Pause main menu (CommonWindowA Menu2/Menu3/Menu4 with
            //     PauseTop_00 visible, across Opening/Active/SubState/Closing) ->
            //     WorldMapPause (unified recentered 4-option Pause card integrating
            //     Switch to Co-op / Switch to Solo cleanly inside the card -- works
            //     even when HideHud is enabled!).
            //   - World Map Pause sub-dialogs (Save/Quit confirm or Saving spinner
            //     under PauseTop_00) -> CoursePauseHideHud (recentered rounded card).
            //   - Active wipes or fade-to-black -> CutsceneClean.
            //   - Never drop out to None on input.LowerScreenShown: NSMB2 has no
            //     manual bottom-screen toggle, so LowerScreenShown on CourseSelect
            //     is always a stray AutoModal that WorldMapHud (SuppressAutoModal=true)
            //     must close immediately before presentation!
            if (snap.Scene == Nsmb2SceneId::CourseSelect) {
                const bool worldMapPauseMenu =
                    IsPanelVisible(snap.CoursePauseTopState) &&
                    IsPanelVisible(snap.CommonWindowState) &&
                    snap.CommonWindowLayoutType <= 2U &&
                    !snap.CommonWindowWaitSpinner;
                if (worldMapPauseMenu) {
                    return Nsmb2OverlayMode::WorldMapPause;
                }
                // Check World Map Save / Pause / Confirm dialogs BEFORE wipes
                // (matching the Course branch!) so a post-course Save prompt
                // ("Save your progress?" -> "Saving..." -> "Progress saved!")
                // is never swallowed by a closed wipe! Only yield to CutsceneClean
                // if CommonWindowA is already hidden and a full wipe/fade closes.
                if (IsPanelVisible(snap.CoursePauseTopState) ||
                    IsPanelVisible(snap.CommonWindowState)) {
                    if (!IsPanelVisible(snap.CommonWindowState) &&
                        (snap.TopWipeClosed || snap.BottomWipeClosed ||
                         input.UpperFadeAlpha >= 0.85F)) {
                        return Nsmb2OverlayMode::CutsceneClean;
                    }
                    return Nsmb2OverlayMode::CoursePauseHideHud;
                }
                if (snap.TopWipeActive || snap.BottomWipeActive ||
                    snap.TopWipeClosed || snap.BottomWipeClosed ||
                    input.UpperFadeAlpha >= 0.85F) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                if (input.UpperFadeAlpha >= 0.05F) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                if (fullWorldMapOpen) {
                    return Nsmb2OverlayMode::WorldMapFullView;
                }
                if (!input.HideHud && !input.SettingsMenuOpen) {
                    return Nsmb2OverlayMode::WorldMapHud;
                }
                return Nsmb2OverlayMode::None;
            }

            // In-Course (Main Game + Coin Rush):
            //   1. Pause (PauseTop_00 or CommonWindowA visible) -> CoursePauseHideHud
            //      FIRST (PauseTop_00 draws a ~0.45 dim scrim on upper screen!).
            //   2. Upper-screen wipes/fades (TopWipeActive || UpperFadeAlpha >= 0.05F) ->
            //      CutsceneClean. NEVER cut on BottomWipeActive alone (at level end
            //      BottomWipeActive starts ~0.4s before TopWipeActive!).
            //   3. Active gameplay (!input.HideHud) -> CourseHud WITHOUT gating on
            //      input.LowerScreenShown or input.LowerHudPresent (prevents permanent
            //      AutoModal <-> LowerScreenShown deadlock in Coin Rush and prevents
            //      SuppressLowerHud feedback deadlock after Frame-1 TopWipeActive!).
            //      When input.HideHud is true, Mode returns None while HandleInput still
            //      arms SuppressAutoModal and processes D-Pad Up Reserve Item release.
            if (snap.Scene == Nsmb2SceneId::Course) {
                if (IsPanelVisible(snap.CoursePauseTopState) ||
                    IsPanelVisible(snap.CommonWindowState)) {
                    // Keep CoursePauseHideHud active while Return-to-Map iris/fade
                    // wipe progresses (0 -> 0.98) so the pause card, border, and
                    // info strip darken and wipe out smoothly in lockstep with the
                    // live 3DS dialog interior instead of popping out on frame 1;
                    // switch cleanly to CutsceneClean once the wipe closes.
                    const float courseWipe = std::max(snap.TopWipeAlpha, snap.BottomWipeAlpha);
                    if (snap.TopWipeClosed || snap.BottomWipeClosed || courseWipe >= 0.98F) {
                        return Nsmb2OverlayMode::CutsceneClean;
                    }
                    return Nsmb2OverlayMode::CoursePauseHideHud;
                }
                if (snap.TopWipeActive || snap.TopWipeClosed || input.UpperFadeAlpha >= 0.05F) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                if (!input.HideHud && !input.SettingsMenuOpen) {
                    return Nsmb2OverlayMode::CourseHud;
                }
                return Nsmb2OverlayMode::None;
            }
            return Nsmb2OverlayMode::None;
        }

        // Probe-only fallback when guest snapshot is unavailable (unknown/unverified builds).
        // Keep !input.LowerScreenShown here so Pause/Save dialogs on unknown builds fall back cleanly!
        if (input.UpperFadeAlpha >= 0.85F) {
            return Nsmb2OverlayMode::CutsceneClean;
        }
        if (input.LowerHudPresent && !input.HideHud && !input.SettingsMenuOpen &&
            !input.LowerScreenShown && !input.DialogVisible &&
            input.UpperFadeAlpha < 0.05F && courseActiveSeen) {
            return Nsmb2OverlayMode::CourseHud;
        }
        if (worldMapProbeSeen && !input.LowerHudPresent && !input.LowerScreenShown &&
            !input.DialogVisible && input.UpperFadeAlpha < 0.05F) {
            if (fullWorldMapOpen) {
                return Nsmb2OverlayMode::WorldMapFullView;
            }
            if (!input.HideHud && !input.SettingsMenuOpen) {
                return Nsmb2OverlayMode::WorldMapHud;
            }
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
    void NoteStateRestored() noexcept;
    void Shutdown() noexcept;

    void SetCoopActiveForDisplay(bool coopActive) noexcept { mCoopActiveForDisplay = coopActive; }
    // Player 1 plays on a single sideways Joy-Con (JoyLeft / JoyRight alone,
    // not docked in handheld). It has no D-pad and no Select, so in active
    // course gameplay its X slot drops the Reserve Item (never Run) and its A
    // slot is Spin Jump (never a second Jump); on the World Map X toggles the
    // Full World Map. Menus, pause and dialogs keep the plain rotated buttons.
    // A face button only takes the single Joy-Con meaning while the physical
    // button and the remapped guest button agree (Button Mapping left it on
    // its own slot); a rebind always wins.
    void SetP1SidewaysJoyCon(bool sideways) noexcept { mP1Sideways = sideways; }
    void SetP2SidewaysJoyCon(bool sideways) noexcept { mP2Sideways = sideways; }
    void SetReserveItemTrigger(Nsmb2ReserveItemTrigger trigger) noexcept { mReserveItemTrigger = trigger; }
    [[nodiscard]] Nsmb2ReserveItemTrigger ReserveItemTrigger() const noexcept { return mReserveItemTrigger; }

    // Evaluates whether a full controller is currently holding the configured
    // Reserve Item drop trigger (R3 checks physical Held & !L3 so L3+R3 Settings
    // never drops an item; Minus checks remapped guest Held; Stick Up requires
    // upper +-45 degree cone >= 0.50; D-Pad Up checks physical DpadHeld).
    [[nodiscard]] static bool IsFullControllerReserveTriggerHeld(
        const StarboardCtr::TitleOverlayInput& input,
        Nsmb2ReserveItemTrigger trigger) noexcept {
        namespace B = StarboardCtr::TitleOverlayButton;
        const uint32_t heldButtons = input.GuestPadValid ? input.GuestHeld : input.Held;
        switch (trigger) {
        case Nsmb2ReserveItemTrigger::DpadUp:
            return (input.DpadHeld & B::Up) != 0U;
        case Nsmb2ReserveItemTrigger::StickUp:
            return IsNsmb2StickUpReserveActive(input.StickX, input.StickY);
        case Nsmb2ReserveItemTrigger::Minus:
            return (heldButtons & B::Minus) != 0U;
        case Nsmb2ReserveItemTrigger::R3:
            return (input.Held & B::R3) != 0U && (input.Held & B::L3) == 0U;
        }
        return false;
    }

    // Controller-aware button hints. A single sideways Joy-Con has no D-Pad Up,
    // no Minus, no R3, and only one movement stick: its X (top face button)
    // always drops the Reserve Item in courses and toggles the full World Map,
    // while full controllers dynamically reflect the chosen Reserve Item trigger.
    [[nodiscard]] static constexpr Nsmb2ReserveBadgeKind ResolveReserveBadgeKind(
        bool p1Sideways,
        Nsmb2ReserveItemTrigger trigger = Nsmb2ReserveItemTrigger::DpadUp) noexcept {
        if (p1Sideways) {
            return Nsmb2ReserveBadgeKind::X;
        }
        switch (trigger) {
        case Nsmb2ReserveItemTrigger::DpadUp:  return Nsmb2ReserveBadgeKind::DpadUp;
        case Nsmb2ReserveItemTrigger::StickUp: return Nsmb2ReserveBadgeKind::StickUp;
        case Nsmb2ReserveItemTrigger::Minus:   return Nsmb2ReserveBadgeKind::Minus;
        case Nsmb2ReserveItemTrigger::R3:      return Nsmb2ReserveBadgeKind::R3;
        }
        return Nsmb2ReserveBadgeKind::DpadUp;
    }
    [[nodiscard]] static constexpr uint32_t ReserveItemHintButton(
        bool p1Sideways,
        Nsmb2ReserveItemTrigger trigger = Nsmb2ReserveItemTrigger::DpadUp) noexcept {
        if (p1Sideways) {
            return StarboardCtr::TitleOverlayButton::X;
        }
        switch (trigger) {
        case Nsmb2ReserveItemTrigger::DpadUp:  return StarboardCtr::TitleOverlayButton::Up;
        case Nsmb2ReserveItemTrigger::StickUp: return StarboardCtr::TitleOverlayButton::Up;
        case Nsmb2ReserveItemTrigger::Minus:   return StarboardCtr::TitleOverlayButton::Minus;
        case Nsmb2ReserveItemTrigger::R3:      return StarboardCtr::TitleOverlayButton::R3;
        }
        return StarboardCtr::TitleOverlayButton::Up;
    }
    [[nodiscard]] static constexpr uint32_t WorldMapToggleHintButton(bool p1Sideways) noexcept {
        return p1Sideways ? StarboardCtr::TitleOverlayButton::X : StarboardCtr::TitleOverlayButton::Minus;
    }
    // Reserve Item badge kind/button for medallion `playerIndex` (each player's
    // single sideways Joy-Con shows X independently; upright controllers follow
    // the active full-controller trigger).
    [[nodiscard]] Nsmb2ReserveBadgeKind ReserveBadgeKind(uint8_t playerIndex) const noexcept {
        const bool sideways = (playerIndex == 0U) ? mP1Sideways : mP2Sideways;
        return ResolveReserveBadgeKind(sideways, mReserveItemTrigger);
    }
    [[nodiscard]] uint32_t ReserveBadgeButton(uint8_t playerIndex) const noexcept {
        const bool sideways = (playerIndex == 0U) ? mP1Sideways : mP2Sideways;
        return ReserveItemHintButton(sideways, mReserveItemTrigger);
    }
    [[nodiscard]] uint32_t WorldMapToggleBadgeButton() const noexcept {
        return WorldMapToggleHintButton(mP1Sideways);
    }
    [[nodiscard]] bool P1SidewaysJoyCon() const noexcept { return mP1Sideways; }
    [[nodiscard]] bool P2SidewaysJoyCon() const noexcept { return mP2Sideways; }
    // Outputs of the last HandleInput(): the single Joy-Con's A is held as Spin
    // Jump (the caller mirrors it into R like ZR) / its X is held as Reserve Item.
    [[nodiscard]] bool SidewaysSpinHeld() const noexcept { return mSidewaysSpinHeld; }
    [[nodiscard]] bool SidewaysReserveHeld() const noexcept { return mSidewaysReserveHeld; }
    // True when TitleOverlayButton `button` is held both physically and on the
    // remapped guest pad (i.e. Button Mapping did not move it elsewhere).
    [[nodiscard]] static bool SidewaysFaceHeld(
        const StarboardCtr::TitleOverlayInput& input, uint32_t button) noexcept {
        const uint32_t guest = input.GuestPadValid ? input.GuestHeld : input.Held;
        return (input.Held & button) != 0U && (guest & button) != 0U;
    }
    [[nodiscard]] bool CoopActiveForDisplay() const noexcept { return mCoopActiveForDisplay; }
    void SetAlwaysSaveOnMapForDisplay(bool enabled) noexcept { mAlwaysSaveOnMapForDisplay = enabled; }
    [[nodiscard]] bool AlwaysSaveOnMapForDisplay() const noexcept { return mAlwaysSaveOnMapForDisplay; }
    void SetHideTimerForDisplay(bool enabled) noexcept { mHideTimerForDisplay = enabled; }
    [[nodiscard]] bool HideTimerForDisplay() const noexcept { return mHideTimerForDisplay; }
    void SetHudVisibility(const Nsmb2HudVisibility& vis) noexcept { mHudVis = vis; }
    [[nodiscard]] const Nsmb2HudVisibility& HudVisibility() const noexcept { return mHudVis; }
    [[nodiscard]] float HudScale() const noexcept { return mHudScale; }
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
        // Original 3DS Course Pause bottom-screen sprites (PlaySceneRadar, Mario/Luigi icons, Flag, Coin)
        std::optional<StarboardCtr::TitleOverlayPixels> RadarMario;
        std::optional<StarboardCtr::TitleOverlayPixels> RadarLuigi;
        std::optional<StarboardCtr::TitleOverlayPixels> RadarFlag;
        std::optional<StarboardCtr::TitleOverlayPixels> RadarBowser;
        std::optional<StarboardCtr::TitleOverlayPixels> CoinIcon;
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
    void DrawCoursePauseInfoStrip(StarboardCtr::TitleOverlayCanvas& canvas,
                                  uint8_t btnCount, float animAlpha, float s,
                                  std::string_view lang) const noexcept;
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
        uint8_t curW = 0U;
        if (mSnap.Valid && mSnap.CourseSelectCurrentWorld >= 0 && mSnap.CourseSelectCurrentWorld < 9) {
            curW = static_cast<uint8_t>(mSnap.CourseSelectCurrentWorld);
        } else if (mSnap.Valid && mSnap.ActiveSaveSlot < 3U &&
                   mSnap.SaveSlots[mSnap.ActiveSaveSlot].World < 9U) {
            curW = mSnap.SaveSlots[mSnap.ActiveSaveSlot].World;
        }
        return worldId <= curW || worldId == 0U;
    }

    [[nodiscard]] uint8_t ResolveInitialWorldMapCursor(
        const Nsmb2UiGuestSnapshot& snap) const noexcept {
        if (snap.Valid && snap.CourseSelectCurrentWorld >= 0 &&
            snap.CourseSelectCurrentWorld < 9 &&
            IsWorldUnlocked(static_cast<uint8_t>(snap.CourseSelectCurrentWorld))) {
            return static_cast<uint8_t>(snap.CourseSelectCurrentWorld);
        }
        if (snap.Valid && snap.CourseSelectSelectedWorld >= 0 &&
            snap.CourseSelectSelectedWorld < 9 &&
            IsWorldUnlocked(static_cast<uint8_t>(snap.CourseSelectSelectedWorld))) {
            return static_cast<uint8_t>(snap.CourseSelectSelectedWorld);
        }
        if (snap.Valid && snap.ActiveSaveSlot < 3U &&
            snap.SaveSlots[snap.ActiveSaveSlot].World < 9U &&
            IsWorldUnlocked(snap.SaveSlots[snap.ActiveSaveSlot].World)) {
            return snap.SaveSlots[snap.ActiveSaveSlot].World;
        }
        for (uint8_t w = 0U; w < 9U; ++w) {
            if (IsWorldUnlocked(w)) {
                return w;
            }
        }
        return 0U;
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
    bool mSettingsMenuOpen = false;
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
    bool mP1Sideways = false;
    bool mP2Sideways = false;
    Nsmb2ReserveItemTrigger mReserveItemTrigger = Nsmb2ReserveItemTrigger::DpadUp;
    uint32_t mPrevSidewaysFaceMask = 0U;
    bool mSidewaysSpinLatch = false;
    bool mSidewaysReserveLatch = false;
    bool mSidewaysSpinHeld = false;
    bool mSidewaysReserveHeld = false;
    bool mAlwaysSaveOnMapForDisplay = false;
    bool mHideTimerForDisplay = false;
    float mHudScale = 1.0F;
    Nsmb2HudVisibility mHudVis{};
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
    uint32_t mTexRadarMario = 0U;
    uint32_t mTexRadarLuigi = 0U;
    uint32_t mTexRadarFlag = 0U;
    uint32_t mTexRadarBowser = 0U;
    uint32_t mTexCoinIcon = 0U;

    std::string_view mLangOverride{};
};

} // namespace StarboardTitle
