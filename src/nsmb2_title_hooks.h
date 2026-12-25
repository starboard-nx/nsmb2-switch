#pragma once

#include "ctr_title_profile.h"
#include "nsmb2_build_signatures.h"
#include "nsmb2_hd_rumble.h"
#include "nsmb2_hooks_entry.h"
#include "starboard_title_hooks.h"

#include <array>
#include <optional>
#include <string_view>

namespace StarboardTitle {

// New Super Mario Bros. 2 (BIGRED, Nintendo EAD: sead + NW4C).
// Regional title IDs (verified 10-word code.bin signatures in
// nsmb2_build_signatures.h with zero cross-region collisions):
//   EU: 0x000400000007AF00 (CTR-P-ABEP)
//   US: 0x000400000007AE00 (CTR-P-ABEE)
//   JP: 0x000400000007AD00 (CTR-P-ABEJ)
//   KR: 0x00040000000B8900 (CTR-P-ABEK)
//   TW: 0x00040000000B8A00 (CTR-P-ABEW)
//
// NSMBUD-inspired single-screen UI architecture:
//   - USER-009: Zero greyed-out Title Screen, zero tiny 30% boot prompts, zero
//               black 4:3 rectangle over Peach's Castle opening cutscene.
//   - USER-011: Bold NSMBUD World Map HUD (0.82x-0.84x scale) and generous
//               0.180H (~35% screen width) World Map overview strip.
//   - USER-012: Single-layer NSMBUD Pause card (zero CourseSelect bleed-through,
//               zero double bezels; fallback CommonWindowA cropped inside bezel).
//   - USER-013: Exact NSMBUD In-Course HUD (1P & 2P Co-op compatible):
//                 Top-Left column:  (1) Lives, (2) 3 Star Coins, (3) Coins
//                 Top-Right row:    Score immediately left of Timer
//                 Top-Center:       Compact Reserve Item + [ZL]/[ZR] badge
//                 Bottom-Left:      P-Meter
//   - USER-015: NSMBUD Switch controls (Y/X Run, B/A Jump, L/R World/Bubble,
//               ZL/ZR Drop Reserve Item via player-driven pass-through hold).
//   - USER-016: Native 16:9 NSMBUD Full World Map & 9-World Switcher on Minus (-).
//   - Flicker & Star Coin 3 Fixes:
//       * LowerHudRequiresUpper3dScene = true eliminates solid-black pipe-warp
//         HUD flash-on-black.
//       * Shared YieldGroup = 1U across Regions 0..7 keeps wipe hide/reveal in
//         1-frame lockstep.
//       * 3 overflow-free LowerDrawProbes (<= 4 quads total) + live guest RAM
//         StarCoin[0..2] + 0x191 eliminate the Star Coin 3 dashed-ring bug.

// Fallback centered dialog layout (First-launch Welcome/SpotPass/Saving,
// Coin Rush confirmations, and unhandled system dialogs): generous 56% height,
// dead-center (VerticalBias = 0.50), soft dim so the scene stays legible.
inline constexpr Sm3dl::Renderer::UiOverlayLayoutSpec kNsmb2CenteredDialogLayout = {
    Sm3dl::Renderer::UiOverlayAnchor::Center, 0.56F, 0.025F, 0.020F, 0.32F, true, 0.50F, 0.0F};

// Fallback Title Menu card (only shown on unknown/unsupported regions when
// Nsmb2NsmbudOverlay does not take over with floating NSMBUD pills):
// DimAlphaScale = 0.0F so the 16:9 animated Mario Title Screen is NEVER greyed out!
inline constexpr Sm3dl::Renderer::UiOverlayLayoutSpec kNsmb2UndimmedTitleFallbackLayout = {
    Sm3dl::Renderer::UiOverlayAnchor::Center, 0.36F, 0.025F, 0.020F, 0.00F, true, 0.88F, 0.0F};

// Fallback full World Select / interactive menu layout (Shop / Coin Rush Mii
// Select): generous 62% height with light dim.
inline constexpr Sm3dl::Renderer::UiOverlayLayoutSpec kNsmb2InteractiveMenuLayout = {
    Sm3dl::Renderer::UiOverlayAnchor::Center, 0.62F, 0.025F, 0.020F, 0.30F, false, 0.52F, 0.0F};

inline constexpr std::array<std::string_view, 14U> kNsmb2NsmbudButtonMapLabels = {
    "A (Jump)",
    "B (Jump)",
    "X (Run / Fire)",
    "Y (Run / Fire)",
    "L (Jump / World Prev)",
    "R (Jump / World Next)",
    "ZL (Drop Reserve Item)",
    "ZR (Jump / World Next)",
    "Start (+ Pause)",
    "Select (- World Map)",
    "D-Pad Up",
    "D-Pad Down",
    "D-Pad Left",
    "D-Pad Right",
};

inline Sm3dlNativeGame::CtrTitleProfile SelectProfile(std::optional<uint64_t> titleId) {
    using Sm3dl::Renderer::UiOverlayAnchor;
    using Sm3dlNativeGame::CtrTitleProfile;
    using Sm3dlNativeGame::LowerScreenAutoAction;

    auto p = Sm3dlNativeGame::GenericTitleProfile(titleId);
    p.Name = "nsmb2";
    p.SingleScreen = false;
    p.WidescreenUpperScreen = true;
    p.WidenDepthTestedOrthoDraws = true;
    p.BottomScreenPictureInPicture = true;
    p.BottomScreenCornerTopRight = false;
    p.FpsCounterTopLeft = false;
    p.BottomScreenCenteredOverlay = true;

    // Disable legacy monolithic boot-phase override so LowerAutoModeRules and
    // TitleOverlayInputResult::SuppressAutoModal govern every screen from
    // Frame 1 (eliminates tiny bottom-jammed boot prompts, greyed-out Title
    // Screen, and the black 4:3 rectangle over ScOpeningDemo Peach's Castle).
    p.BottomScreenAutoHideAfterBoot = false;
    p.BottomScreenOverlayMinBootDraws = 0xFFFFFFFFU;
    p.BottomScreenOverlayBootEnterFrames = 1U;

    p.OverlayBaseTabLabel = "World Select";
    p.OverlayBootLayout = kNsmb2CenteredDialogLayout;
    p.OverlayBaseLayout = kNsmb2InteractiveMenuLayout;
    p.OverlayStartOpensModal = false;
    p.OverlayStyledModalChrome = true;
    p.OverlayModalDarkRim = true;
    p.OverlayHideTouchCursorHint = true;
    p.OverlayDisableVirtualCursor = true;

    // Keep Switch shoulders 1:1 by label (SetSwitchCrossedShoulders(false)) so
    // physical L/R map to 3DS L/R (Spin Jump, World Prev/Next, 2P L+R Bubble),
    // physical ZL maps cleanly to 3DS ZL (Drop Reserve Item in CourseHud & P2),
    // and physical ZR maps cleanly to 3DS ZR (mirrored 1:1 to kSeadBtnR in
    // Nsmb2CoopHooks::OnMidFramePre for both 1P and 2P Spin Jump & World Next).
    p.ZlZrAsShoulders = false;
    p.ForegroundSpinSlices = 8U;
    // Offload non-main-thread RomFS/card reads onto the host worker so course
    // streaming and background loads never stall the 60 Hz presentation loop
    // (config/async_file_reads = 0 turns it off).
    p.AsyncBackgroundFileReads = true;

    // USER-011: Generous NSMBUD World Map overview strip (CourseSelect_00
    // P_MapBaceL/C/R [9..311, 0..88], 302x88 = 3.43:1). At 0.180H this spans
    // ~34.8% of 16:9 screen width (nearly 2x linear / 3.6x area vs old 0.095H).
    p.CornerMinimap = {9U, 0U, 311U, 88U, 0.180F, true, false, 12U, true};

    // =========================================================================
    // UPPER-SCREEN HUD REGIONS (native 400x240, verified from /Layout/*.arc)
    // =========================================================================

    // Region 0 (USER-013): In-Course Coins -> Top-Left Row 3 directly under
    // the 3 Star Coin slots (PlaySceneTop1P_00: N_EffectPos [3..23, 3..33],
    // T_CoinSuuji [4..74, 6..31], T_Coin4Suuji / T_Coin2P [4..104, 6..32],
    // P_X2 [89.2..102.8, 11.2..25.3]). Scale 0.57 calibrates visible digit
    // height (20.00 * 0.57 = 11.40u = 51.3px at 1080p, 4.75% H) to match Lives,
    // Score, and Timer within 0.1px and NSMBUD reference proportions.
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = -24.0F;
        r.SrcTop = -24.0F;
        r.SrcRight = 116.0F;
        r.SrcBottom = 64.0F;
        r.MaxDrawWidth = 116.0F;
        r.MaxDrawHeight = 72.0F;
        r.AnchorX = 3.0F;
        r.AnchorY = 6.0F;
        r.TargetX = 12.0F;
        r.TargetY = 49.5F;
        r.Scale = 0.57F;
        r.WideSide = -1.0F;
        r.RequireLowerHudPresent = true;
        r.LowerHudGraceFrames = 4U;
        r.SuppressDuringWideOverlay = true;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // Region 1 (USER-013): In-Course Timer -> Top-Right right-aligned baseline
    // (PlaySceneTop1P_00: N_TimerAll [326..396, 7..31], T_TimerSuuji [327..395, 7..32]).
    // Scale 0.56 (visible glyph 20.37 * 0.56 = 11.41u = 51.3px at 1080p, 4.75% H),
    // TargetX 388.0 (58px right margin mirroring 58px left margin), and TargetY 10.0
    // align Score & Timer tops/bottoms within < 0.5px at 1080p!
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 320.0F;
        r.SrcTop = 2.0F;
        r.SrcRight = 400.0F;
        r.SrcBottom = 36.0F;
        r.MaxDrawWidth = 80.0F;
        r.MaxDrawHeight = 34.0F;
        r.AnchorX = 396.0F;
        r.AnchorY = 7.0F;
        r.TargetX = 388.0F;
        r.TargetY = 10.0F;
        r.Scale = 0.56F;
        r.WideSide = 1.0F;
        r.RequireLowerHudPresent = true;
        r.LowerHudGraceFrames = 4U;
        r.SuppressDuringWideOverlay = true;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // Region 2: In-Course bottom-left P-Meter (PlayScenePMeterTop_00).
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 4.0F;
        r.SrcTop = 210.0F;
        r.SrcRight = 140.0F;
        r.SrcBottom = 250.0F;
        r.MaxDrawWidth = 136.0F;
        r.MaxDrawHeight = 38.0F;
        r.AnchorX = 8.0F;
        r.AnchorY = 238.0F;
        r.TargetX = 12.0F;
        r.TargetY = 232.0F;
        r.Scale = 0.64F;
        r.WideSide = -1.0F;
        r.RequireLowerHudPresent = true;
        r.LowerHudGraceFrames = 4U;
        r.SuppressDuringWideOverlay = true;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // Region 3 (USER-011): World Map top-left Course Name, Best Coin & 3 Star/Moon Coins
    // (MapSceneTop_00) - crisp proportional NSMBUD scale (0.76x).
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 0.0F;
        r.SrcTop = 0.0F;
        r.SrcRight = 140.0F;
        r.SrcBottom = 78.0F;
        r.MinDrawWidth = 18.0F;
        r.MaxDrawWidth = 136.0F;
        r.MinDrawHeight = 18.0F;
        r.MaxDrawHeight = 38.0F;
        r.AnchorX = 6.0F;
        r.AnchorY = 4.0F;
        r.TargetX = 12.0F;
        r.TargetY = 6.0F;
        r.Scale = 0.76F;
        r.WideSide = -1.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }

    // Region 4 (USER-011): World Map top-right Lives & Reserve Item indicator
    // (MapSceneTop_00) - crisp proportional NSMBUD scale (0.76x).
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 282.0F;
        r.SrcTop = 2.0F;
        r.SrcRight = 400.0F;
        r.SrcBottom = 68.0F;
        r.MinDrawWidth = 18.0F;
        r.MaxDrawWidth = 116.0F;
        r.MinDrawHeight = 18.0F;
        r.MaxDrawHeight = 60.0F;
        r.AnchorX = 398.0F;
        r.AnchorY = 5.0F;
        r.TargetX = 388.0F;
        r.TargetY = 6.0F;
        r.Scale = 0.76F;
        r.WideSide = 1.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }

    // Region 5 (USER-011): World Map bottom-left Total Star Coins (MapSceneTop_00)
    // - crisp 0.76x scale clear of bottom-left FPS pill.
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 0.0F;
        r.SrcTop = 202.0F;
        r.SrcRight = 108.0F;
        r.SrcBottom = 244.0F;
        r.MinDrawWidth = 18.0F;
        r.MaxDrawWidth = 96.0F;
        r.MinDrawHeight = 18.0F;
        r.MaxDrawHeight = 38.0F;
        r.AnchorX = 6.0F;
        r.AnchorY = 238.0F;
        r.TargetX = 12.0F;
        r.TargetY = 228.0F;
        r.Scale = 0.76F;
        r.WideSide = -1.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }

    // Region 6: Title / TotalCoin / Coin Rush Result bottom-right Total Coins ribbon.
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 218.0F;
        r.SrcTop = 200.0F;
        r.SrcRight = 406.0F;
        r.SrcBottom = 244.0F;
        r.MinDrawWidth = 6.0F;
        r.MaxDrawWidth = 186.0F;
        r.MinDrawHeight = 18.0F;
        r.MaxDrawHeight = 42.0F;
        r.AnchorX = 400.0F;
        r.AnchorY = 240.0F;
        r.TargetX = 400.0F;
        r.TargetY = 240.0F;
        r.Scale = 0.72F;
        r.WideSide = 1.0F;
        r.OffscreenSlideMargin = 48.0F;
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // Region 7 (USER-011): World Map mid-left [L] navigation arrow (MapCursorTop_00).
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 4.0F;
        r.SrcTop = 92.0F;
        r.SrcRight = 40.0F;
        r.SrcBottom = 148.0F;
        r.MinDrawWidth = 16.0F;
        r.MaxDrawWidth = 34.0F;
        r.MinDrawHeight = 36.0F;
        r.MaxDrawHeight = 54.0F;
        r.AnchorX = 16.0F;
        r.AnchorY = 120.0F;
        r.TargetX = 8.0F;
        r.TargetY = 120.0F;
        r.Scale = 0.72F;
        r.WideSide = -1.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }

    // Region 8 (USER-011): World Map mid-right [R] navigation arrow (MapCursorTop_00).
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 360.0F;
        r.SrcTop = 92.0F;
        r.SrcRight = 396.0F;
        r.SrcBottom = 148.0F;
        r.MinDrawWidth = 16.0F;
        r.MaxDrawWidth = 34.0F;
        r.MinDrawHeight = 36.0F;
        r.MaxDrawHeight = 54.0F;
        r.AnchorX = 384.0F;
        r.AnchorY = 120.0F;
        r.TargetX = 392.0F;
        r.TargetY = 120.0F;
        r.Scale = 0.72F;
        r.WideSide = 1.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }

    // Region 9: Title screen Copyright centered cleanly along bottom edge.
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 2.0F;
        r.SrcTop = 204.0F;
        r.SrcRight = 138.0F;
        r.SrcBottom = 244.0F;
        r.MinDrawWidth = 100.0F;
        r.MaxDrawWidth = 136.0F;
        r.MinDrawHeight = 20.0F;
        r.MaxDrawHeight = 38.0F;
        r.AnchorX = 70.0F;
        r.AnchorY = 240.0F;
        r.TargetX = 200.0F;
        r.TargetY = 237.0F;
        r.Scale = 0.56F;
        r.WideSide = 0.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }

    // =========================================================================
    // LOWER-SCREEN GAMEPLAY HUD REGIONS (native 320x240 -> EXACT USER-013 NSMBUD)
    //   Top-Left vertical stack (1P & 2P Co-op compatible!):
    //     Row 1 (y=8.0):  Lives (Region 2, 1P Mario or 2P Mario+Luigi)
    //     Row 2 (y=27.5): 3 Star/Moon Coins (Region 3/4 + Nsmb2NsmbudOverlay)
    //     Row 3 (y=45.0): Coins (UpperHudRegion 0)
    //   Top-Right horizontal row:
    //     Score (Region 5, y=8.5, x=270..337) + Timer (UpperHudRegion 1, y=8.0)
    //   Top-Center:
    //     Compact Reserve Item box (1P Regions 0 & 1 / 2P Regions 6 & 7) + [ZL] badge
    // =========================================================================
    p.LowerHudMinLowerDraws = 4U;
    p.LowerHudRequiresUpper3dScene = true;
    p.LowerHudSuppressOnFullscreenFade = true;
    p.LowerHudSuppressOnLowerDimOverlay = true;

    // Region 0: 1P / Coin Rush Reserve Item box presence anchor (StockIcon_00
    // at [190..306, 89..205] 1P, [192..308, 107..223] Coin Rush).
    // Compact NSMBUD scale (0.165x -> ~57x57 px at 720p), framed authentically
    // in DrawCourseHud using NSMB2's own ht_ItemWindowLT/LD_00.bclim chrome!
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 188.0F;
        r.SrcTop = 87.0F;
        r.SrcRight = 310.0F;
        r.SrcBottom = 225.0F;
        r.MinDrawWidth = 100.0F;
        r.MaxDrawWidth = 122.0F;
        r.MinDrawHeight = 74.0F;
        r.MaxDrawHeight = 122.0F;
        r.RequiredTextureWidth = 32U;
        r.RequiredTextureHeight = 32U;
        r.AnchorX = 248.0F;
        r.AnchorY = 89.0F;
        r.TargetX = 200.0F;
        r.TargetY = 6.0F;
        r.Scale = 0.165F;
        r.WideSide = 0.0F;
        r.YieldToUpperUi = true;
        r.YieldGroup = 1U;
        r.CountsForHudPresence = true;
        p.AddLowerHudRegion(r);
    }

    // Region 1: 1P / Coin Rush Reserve Item center fill and item icon (gated on Region 0).
    // Centered cleanly inside the compact 0.165x Reserve Item slot.
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 205.0F;
        r.SrcTop = 98.0F;
        r.SrcRight = 292.0F;
        r.SrcBottom = 204.0F;
        r.MinDrawWidth = 36.0F;
        r.MaxDrawWidth = 90.0F;
        r.MinDrawHeight = 36.0F;
        r.MaxDrawHeight = 90.0F;
        r.AnchorX = 248.0F;
        r.AnchorY = 89.0F;
        r.TargetX = 200.0F;
        r.TargetY = 6.0F;
        r.Scale = 0.165F;
        r.WideSide = 0.0F;
        r.YieldToUpperUi = true;
        r.YieldGroup = 1U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        r.RequireMatchedRegionMask = (1U << 0U);
        p.AddLowerHudRegion(r);
    }

    // Region 2 (USER-013): In-course Lives Counter (1P PlaySceneInfoMeter_00 &
    // 2P PlaySceneInfoMeter_2P_00) -> Top-Left Row 1!
    // Scale 0.66 calibrates visible digits (17.30 * 0.66 = 11.42u = 51.4px at 1080p,
    // 4.76% H) and Mario head (7.46% H) to match NSMBUD reference & Score/Timer/Coins!
    // AlignXWhenRegionMask shifts 2P P_MarioA (x=192) right by +16.5 so both
    // 1P and 2P Mario icons land flush at X=12.0.
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 190.0F;
        r.SrcTop = 1.0F;
        r.SrcRight = 320.0F;
        r.SrcBottom = 44.0F;
        r.MinDrawWidth = 10.0F;
        r.MaxDrawWidth = 80.0F;
        r.MinDrawHeight = 14.0F;
        r.MaxDrawHeight = 42.0F;
        r.AnchorX = 217.0F;
        r.AnchorY = 5.0F;
        r.TargetX = 28.5F;
        r.TargetY = 7.0F;
        r.AlignXWhenRegionMask = (1U << 6U);
        r.AbsentTargetX = 12.0F;
        r.Scale = 0.66F;
        r.WideSide = -1.0F;
        r.YieldToUpperUi = true;
        r.YieldGroup = 1U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        p.AddLowerHudRegion(r);
    }

    // Region 3 (USER-013): In-course 3 Star/Moon Coins for BOTH 1P and 2P ->
    // Top-Left Row 2 directly under Lives and above Coins!
    // Scale 0.43 (visible ring 66.1px = 6.12% H vs NSMBUD ref 6.08% H).
    //   1P left edge = 25.0; 2P left edge = 90.0.
    //   AnchorX=90, TargetX=12.0 (2P), AbsentTargetX=39.95 (1P -> 39.95 + (25-90)*0.43 = 12.0!).
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 12.0F;
        r.SrcTop = 90.0F;
        r.SrcRight = 240.0F;
        r.SrcBottom = 154.0F;
        r.MinDrawWidth = 36.0F;
        r.MaxDrawWidth = 54.0F;
        r.MinDrawHeight = 36.0F;
        r.MaxDrawHeight = 54.0F;
        r.AnchorX = 90.0F;
        r.AnchorY = 99.0F;
        r.TargetX = 12.0F;
        r.TargetY = 29.5F;
        r.AlignXWhenRegionMask = (1U << 6U);
        r.AbsentTargetX = 39.95F;
        r.Scale = 0.43F;
        r.WideSide = -1.0F;
        r.YieldToUpperUi = true;
        r.YieldGroup = 1U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        p.AddLowerHudRegion(r);
    }

    // Region 4 (USER-013): Coin Rush 1P 3 Star/Moon Coins -> Top-Left Row 2!
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 12.0F;
        r.SrcTop = 138.0F;
        r.SrcRight = 184.0F;
        r.SrcBottom = 194.0F;
        r.MinDrawWidth = 36.0F;
        r.MaxDrawWidth = 54.0F;
        r.MinDrawHeight = 36.0F;
        r.MaxDrawHeight = 54.0F;
        r.AnchorX = 17.0F;
        r.AnchorY = 145.0F;
        r.TargetX = 12.0F;
        r.TargetY = 29.5F;
        r.Scale = 0.43F;
        r.WideSide = -1.0F;
        r.YieldToUpperUi = true;
        r.YieldGroup = 1U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        p.AddLowerHudRegion(r);
    }

    // Region 5 (USER-013): In-course Score digits for BOTH 1P and 2P -> Top-Right
    // horizontal row directly left of Timer! Scale 0.66 & TargetY 7.0 match
    // Timer's measured visible ink height (17.30*0.66 = 11.42u vs 20.37*0.56 = 11.41u)
    // and baseline within < 0.5px at 1080p!
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 29.0F;
        r.SrcTop = 166.0F;
        r.SrcRight = 226.0F;
        r.SrcBottom = 200.0F;
        r.MinDrawWidth = 10.0F;
        r.MaxDrawWidth = 140.0F;
        r.MinDrawHeight = 14.0F;
        r.MaxDrawHeight = 32.0F;
        r.AnchorX = 31.7F;
        r.AnchorY = 169.0F;
        r.AnchorToMeasuredLeft = true;
        r.TargetX = 245.0F;
        r.TargetY = 7.0F;
        r.Scale = 0.66F;
        r.WideSide = 1.0F;
        r.YieldToUpperUi = true;
        r.YieldGroup = 1U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        p.AddLowerHudRegion(r);
    }

    // Region 6: 2P Reserve Item box presence anchor (StockIcon_00 at 0.70x inside
    // PlaySceneInfoMeter_2P_00 [235.4..316.6, 104.4..185.6]). Scale 0.236 (= 0.165 / 0.70)
    // matches 1P compact Top-Center Reserve Item size pixel-identically!
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 232.0F;
        r.SrcTop = 100.0F;
        r.SrcRight = 320.0F;
        r.SrcBottom = 190.0F;
        r.MinDrawWidth = 72.0F;
        r.MaxDrawWidth = 86.0F;
        r.MinDrawHeight = 52.0F;
        r.MaxDrawHeight = 86.0F;
        r.RequiredTextureWidth = 32U;
        r.RequiredTextureHeight = 32U;
        r.AnchorX = 276.0F;
        r.AnchorY = 104.0F;
        r.TargetX = 200.0F;
        r.TargetY = 6.0F;
        r.Scale = 0.236F;
        r.WideSide = 0.0F;
        r.YieldToUpperUi = true;
        r.YieldGroup = 1U;
        r.CountsForHudPresence = true;
        p.AddLowerHudRegion(r);
    }

    // Region 7: 2P Reserve Item center fill and item icon (gated on Region 6).
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 244.0F;
        r.SrcTop = 112.0F;
        r.SrcRight = 308.0F;
        r.SrcBottom = 176.0F;
        r.MinDrawWidth = 28.0F;
        r.MaxDrawWidth = 64.0F;
        r.MinDrawHeight = 28.0F;
        r.MaxDrawHeight = 64.0F;
        r.AnchorX = 276.0F;
        r.AnchorY = 104.0F;
        r.TargetX = 200.0F;
        r.TargetY = 6.0F;
        r.Scale = 0.236F;
        r.WideSide = 0.0F;
        r.YieldToUpperUi = true;
        r.YieldGroup = 1U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        r.RequireMatchedRegionMask = (1U << 6U);
        p.AddLowerHudRegion(r);
    }

    // =========================================================================
    // LOWER-SCREEN DRAW PROBES (OVERFLOW-FREE: <= 4 QUADS TOTAL!)
    //   Probe 0: Collected StarCoin_00 sprites ONLY (64x64 PoT, 40x40..50x50)
    //   Probe 1: P_MarioA_00_00 life icon ONLY (64x64 PoT, 1 quad: 1P vs 2P)
    //   Probe 2: CourseSelect_00 World Map Total Coin icon (32x32, 1 quad)
    // =========================================================================
    {
        CtrTitleProfile::LowerDrawProbe starCoinProbe{};
        starCoinProbe.TextureWidth = 64U;
        starCoinProbe.TextureHeight = 64U;
        starCoinProbe.MinWidth = 36.0F;
        starCoinProbe.MaxWidth = 54.0F;
        starCoinProbe.MinHeight = 36.0F;
        starCoinProbe.MaxHeight = 54.0F;
        p.AddLowerDrawProbe(starCoinProbe);
    }
    {
        CtrTitleProfile::LowerDrawProbe marioIconProbe{};
        marioIconProbe.TextureWidth = 64U;
        marioIconProbe.TextureHeight = 64U;
        marioIconProbe.MinWidth = 24.0F;
        marioIconProbe.MaxWidth = 34.0F;
        marioIconProbe.MinHeight = 26.0F;
        marioIconProbe.MaxHeight = 35.0F;
        p.AddLowerDrawProbe(marioIconProbe);
    }
    {
        CtrTitleProfile::LowerDrawProbe worldMapCoinProbe{};
        worldMapCoinProbe.TextureWidth = 32U;
        worldMapCoinProbe.TextureHeight = 32U;
        worldMapCoinProbe.MinWidth = 22.0F;
        worldMapCoinProbe.MaxWidth = 32.0F;
        worldMapCoinProbe.MinHeight = 22.0F;
        worldMapCoinProbe.MaxHeight = 32.0F;
        p.AddLowerDrawProbe(worldMapCoinProbe);
    }

    // =========================================================================
    // LOWER-SCREEN AUTO-MODE CLASSIFIER RULES (ACTIVE FROM FRAME 1!)
    // =========================================================================

    // Rule 0: Immediately suppress blank / striped / black-fade bottom screens
    // (EnterStreak = 1U) -> guarantees ZERO black rectangle on Peach's Castle!
    {
        CtrTitleProfile::LowerScreenAutoModeRule suppress{};
        suppress.Action = LowerScreenAutoAction::SuppressOverlay;
        suppress.MinTexturedDraws = 0U;
        suppress.MaxTexturedDraws = 3U;
        suppress.RequireNoLowerHudMatch = true;
        suppress.EnterStreak = 1U;
        suppress.ExitStreak = 2U;
        p.AddLowerAutoModeRule(suppress);
    }

    // Rule 1: Pause / confirmation dialogs (CommonWindowA over Course or World Map)
    // Cropped cleanly INSIDE W_Fuchi_00 ([15..305, 15..219]) to eliminate double
    // bezels; EnterStreak = 8U avoids flashing semi-transparent CourseSelect behind
    // it even on fallback regions without guest state!
    {
        CtrTitleProfile::LowerScreenAutoModeRule pauseModal{};
        pauseModal.Action = LowerScreenAutoAction::AutoModal;
        pauseModal.MinTexturedDraws = 40U;
        pauseModal.MaxTexturedDraws = 0xFFFFFFFFU;
        pauseModal.RequireNoLowerHudMatch = false;
        pauseModal.ProbeLeft = 34.0F;
        pauseModal.ProbeTop = 64.0F;
        pauseModal.ProbeRight = 286.0F;
        pauseModal.ProbeBottom = 166.0F;
        pauseModal.MaxProbeDrawWidth = 252.0F;
        pauseModal.MaxProbeDrawHeight = 52.0F;
        pauseModal.RequiredTextureWidth = 8U;
        pauseModal.RequiredTextureHeight = 64U;
        pauseModal.ModalLayout = kNsmb2CenteredDialogLayout;
        pauseModal.CardSpec = {15U, 15U, 305U, 219U, 0.0F, false, false, 0U, false};
        pauseModal.EnterStreak = 8U;
        pauseModal.ExitStreak = 2U;
        p.AddLowerAutoModeRule(pauseModal);
    }

    // Rule 2: First-Launch Welcome / SpotPass / Saving / Confirmation dialogs
    // (CommonWindowA_00 / SaveConfirmWindow_00) -> BIG, DEAD-CENTER 0.56H card
    // cropped cleanly inside W_Fuchi_00.
    {
        CtrTitleProfile::LowerScreenAutoModeRule commonDialog{};
        commonDialog.Action = LowerScreenAutoAction::AutoModal;
        commonDialog.MinTexturedDraws = 14U;
        commonDialog.MaxTexturedDraws = 0xFFFFFFFFU;
        commonDialog.RequireNoLowerHudMatch = false;
        commonDialog.ProbeLeft = 12.0F;
        commonDialog.ProbeTop = 200.0F;
        commonDialog.ProbeRight = 308.0F;
        commonDialog.ProbeBottom = 219.5F;
        commonDialog.MaxProbeDrawWidth = 294.0F;
        commonDialog.MaxProbeDrawHeight = 20.0F;
        commonDialog.RequiredTextureWidth = 16U;
        commonDialog.RequiredTextureHeight = 16U;
        commonDialog.ModalLayout = kNsmb2CenteredDialogLayout;
        commonDialog.CardSpec = {15U, 15U, 305U, 219U, 0.0F, false, false, 0U, false};
        commonDialog.EnterStreak = 4U;
        commonDialog.ExitStreak = 2U;
        p.AddLowerAutoModeRule(commonDialog);
    }

    // Rule 3 (USER-011): Suppress legacy corner PiP on World Map (CourseSelect_00)
    // so Nsmb2NsmbudOverlay::WorldMapHud draws ONE crisp framed 0.185H (~35.5% width)
    // NSMBUD World Map overview card + Switch action bar without double-drawing!
    {
        CtrTitleProfile::LowerScreenAutoModeRule worldMap{};
        worldMap.Action = LowerScreenAutoAction::SuppressOverlay;
        worldMap.MinTexturedDraws = 12U;
        worldMap.MaxTexturedDraws = 0xFFFFFFFFU;
        worldMap.RequireNoLowerHudMatch = true;
        worldMap.ProbeLeft = 184.0F;
        worldMap.ProbeTop = 208.0F;
        worldMap.ProbeRight = 216.0F;
        worldMap.ProbeBottom = 239.0F;
        worldMap.MaxProbeDrawWidth = 30.0F;
        worldMap.MaxProbeDrawHeight = 30.0F;
        worldMap.RequiredTextureWidth = 32U;
        worldMap.RequiredTextureHeight = 32U;
        worldMap.CardSpec = p.CornerMinimap;
        worldMap.EnterStreak = 3U;
        worldMap.ExitStreak = 4U;
        p.AddLowerAutoModeRule(worldMap);
    }

    // Rule 4: Fallback Title Menu (DimAlphaScale = 0.0F -> NEVER greys out Title!).
    {
        CtrTitleProfile::LowerScreenAutoModeRule titleMenu{};
        titleMenu.Action = LowerScreenAutoAction::AutoModal;
        titleMenu.MinTexturedDraws = 14U;
        titleMenu.MaxTexturedDraws = 0xFFFFFFFFU;
        titleMenu.RequireNoLowerHudMatch = true;
        titleMenu.ProbeLeft = -6.0F;
        titleMenu.ProbeTop = 200.0F;
        titleMenu.ProbeRight = 326.0F;
        titleMenu.ProbeBottom = 270.0F;
        titleMenu.MaxProbeDrawWidth = 330.0F;
        titleMenu.MaxProbeDrawHeight = 66.0F;
        titleMenu.RequiredTextureWidth = 16U;
        titleMenu.RequiredTextureHeight = 64U;
        titleMenu.ModalLayout = kNsmb2UndimmedTitleFallbackLayout;
        titleMenu.EnterStreak = 4U;
        titleMenu.ExitStreak = 4U;
        p.AddLowerAutoModeRule(titleMenu);
    }

    // Rule 5: Other interactive bottom menus (Shop, Coin Rush Mii List, Pack Select,
    // Number Select) -> spacious 0.62H centered modal with soft 0.30F dim.
    {
        CtrTitleProfile::LowerScreenAutoModeRule modal{};
        modal.Action = LowerScreenAutoAction::AutoModal;
        modal.MinTexturedDraws = 14U;
        modal.MaxTexturedDraws = 0xFFFFFFFFU;
        modal.RequireNoLowerHudMatch = true;
        modal.ModalLayout = kNsmb2InteractiveMenuLayout;
        modal.EnterStreak = 5U;
        modal.ExitStreak = 4U;
        p.AddLowerAutoModeRule(modal);
    }

    return p;
}

// First-boot config/ files seeded when missing so .nro-only upgrades on
// existing Switch installs immediately receive NSMB2's 256 MiB PICA texture
// budget (eliminating live=94/96 MiB eviction thrash in World 1-1) without
// ever overwriting an explicit user override.
inline constexpr std::array<StarboardCtr::TitleDefaultConfigFile, 1U> kNsmb2DefaultConfigFiles{{
    {"gl_texture_budget_mb", "256\n"},
}};

inline void RegisterTitleHooks() noexcept {
    StarboardCtr::TitleHooks h{};
    h.Identity.Slug = "nsmb2";
    h.Identity.DisplayName = "New Super Mario Bros. 2";
    h.Identity.AppId = "nsmb2_native_game";
    h.Identity.ConfigFilename = "nsmb2_native_game.json";
    h.Identity.ControlsConfigFilename = "nsmb2_controls.json";
    h.Identity.UiProfile = "nsmb2";
    h.Identity.SwitchRootDir = "sdmc:/switch/nsmb2";
    h.Identity.NroFilename = "nsmb2.nro";
    h.Identity.PluginFilename = "nsmb2_title_aot.so";
    h.Identity.WindowsPluginFilename = "nsmb2_title_aot.dll";
    h.Identity.ProcessManifestFilename = "nsmb2_native_process_manifest.json";
    h.Identity.DefaultUpdaterManifestUrl =
        "https://github.com/starboard-nx/nsmb2-switch/releases/latest/download/nsmb2-switch-release.json";
    h.Identity.PcSetupToolName = "nsmb2-switch-setup";
    h.Identity.GameFontArchive = "";
    h.Identity.GameFontArchiveFallbacks = {};
    h.Identity.TitleFontName = "Font/MarioFont32.bcfnt";
    h.Identity.TextFontName = "Font/MessageFont20.bcfnt";
    h.Identity.SmallFontName = "Font/MessageFont14.bcfnt";

    // Warm Mario crimson, coin gold, and crisp parchment UI palette.
    h.MenuTheme.Dim = StarboardCtr::PackRgba32(16, 10, 6, 150);
    h.MenuTheme.Shadow = StarboardCtr::PackRgba32(10, 8, 6, 168);
    h.MenuTheme.Rim = StarboardCtr::PackRgba32(246, 198, 48, 248);
    h.MenuTheme.Panel = StarboardCtr::PackRgba32(254, 249, 236, 253);
    h.MenuTheme.PanelLight = StarboardCtr::PackRgba32(255, 252, 244, 255);
    h.MenuTheme.Button = StarboardCtr::PackRgba32(248, 239, 218, 255);
    h.MenuTheme.ButtonSelected = StarboardCtr::PackRgba32(255, 248, 224, 255);
    h.MenuTheme.SelectRim = StarboardCtr::PackRgba32(224, 44, 34, 255);
    h.MenuTheme.TitleText = StarboardCtr::PackRgba32(255, 234, 118, 255);
    h.MenuTheme.Text = StarboardCtr::PackRgba32(42, 28, 18, 255);
    h.MenuTheme.SelectedText = StarboardCtr::PackRgba32(186, 28, 22, 255);
    h.MenuTheme.NoteText = StarboardCtr::PackRgba32(110, 86, 62, 255);
    h.MenuTheme.AccentOn = StarboardCtr::PackRgba32(42, 168, 74, 255);
    h.MenuTheme.AccentOff = StarboardCtr::PackRgba32(186, 174, 152, 255);
    h.MenuTheme.AccentOther = StarboardCtr::PackRgba32(232, 162, 18, 255);
    h.MenuTheme.TabInactive = StarboardCtr::PackRgba32(158, 24, 20, 238);
    h.MenuTheme.TabInactiveText = StarboardCtr::PackRgba32(255, 236, 196, 238);
    h.MenuTheme.Divider = StarboardCtr::PackRgba32(218, 184, 120, 110);
    h.MenuTheme.Sidebar = StarboardCtr::PackRgba32(186, 26, 22, 255);
    h.MenuTheme.SidebarActive = StarboardCtr::PackRgba32(254, 249, 236, 255);
    h.MenuTheme.SidebarText = StarboardCtr::PackRgba32(255, 238, 208, 242);
    h.MenuTheme.SidebarActiveText = StarboardCtr::PackRgba32(186, 26, 22, 255);
    h.MenuTheme.FooterBg = StarboardCtr::PackRgba32(246, 236, 212, 255);
    h.MenuTheme.ControlSurface = StarboardCtr::PackRgba32(242, 230, 204, 255);
    h.MenuTheme.ControlSurfaceSelected = StarboardCtr::PackRgba32(255, 242, 198, 255);
    h.MenuTheme.ControlText = StarboardCtr::PackRgba32(46, 30, 18, 255);
    h.MenuTheme.BadgeBg = StarboardCtr::PackRgba32(255, 252, 244, 255);
    h.MenuTheme.BadgeBorder = StarboardCtr::PackRgba32(142, 92, 34, 255);
    h.MenuTheme.ThumbFill = StarboardCtr::PackRgba32(255, 252, 244, 255);
    h.MenuTheme.UseMarioFontIcons = false;
    h.MenuTheme.UseGameTitleFont = false;
    h.MenuTheme.PreferGameBodyFont = false;
    h.MenuTheme.BoldGameBodyFont = false;
    h.MenuTheme.TitleDropShadow = true;

    h.SelectProfile = &SelectProfile;
    h.EnableRightEyeSkip = false;
    h.EnableWidescreenFrustum = false;
    h.Native60Hz = true;
    h.UseNw4cViewMatrixUniforms = false;
    h.ShowMiiSettings = true;
    h.ShowDistanceFogSetting = false;
    h.ShowMotionSettings = false;
    h.DefaultDepthPrepassOff = false;
    // Crisp NSMB2 grade ships without bloom haze or sprite-layer depth AO;
    // Settings > Reset restores those defaults cleanly.
    h.DefaultPostBloomOff = true;
    h.DefaultPostAoOff = true;
    h.UpscaleUnmipmappedWorldTextures = true;
    h.DefaultConfigFiles = kNsmb2DefaultConfigFiles;
    h.DefaultTriggersAsShoulders = false;
    h.ButtonMapActionLabels = kNsmb2NsmbudButtonMapLabels;

    // 97 bit-exact Nintendo Switch HD Rumble DSP rules + 2 hurry-up music hashes.
    h.DspHaptics = kNsmb2DspHaptics;
    h.IsGameplayHapticsSuppressed = &IsNsmb2GameplayHapticsSuppressed;
    h.DspMusicWaveHashes = kNsmb2DspMusicWaveHashes;

    h.Settings = MakeNsmb2SettingsProvider();
    h.Cheats = MakeNsmb2CheatsProvider();
    h.NativeOverlay = MakeNsmb2NativeOverlayProvider();
    h.CutsceneSkip = MakeNsmb2CutsceneSkipProvider();
    StarboardCtr::SetTitleHooks(h);
}

} // namespace StarboardTitle
