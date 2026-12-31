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
// Worldwide title IDs (verified 10-word code.bin signatures in
// nsmb2_build_signatures.h with zero cross-build collisions across all 10):
//   Standard Edition:
//     EU:    0x000400000007AF00 (CTR-P-ABEP)
//     US:    0x000400000007AE00 (CTR-P-ABEE)
//     JP:    0x000400000007AD00 (CTR-P-ABEJ)
//     KR:    0x00040000000B8900 (CTR-P-ABEK)
//     TW:    0x00040000000B8A00 (CTR-P-ABEW)
//   Gold / Special Edition:
//     EU SE: 0x0004000000137F00 (CTR-P-BMAP)
//     US GE: 0x0004000000137E00 (CTR-P-BMAE)
//     JP GE: 0x0004000000137D00 (CTR-P-BMAJ)
//     KR GE: 0x0004000000143300 (CTR-P-BMAK)
//     TW GE: 0x0004000000143400 (CTR-P-BMAW)
//
// Single-screen UI architecture (original 3DS menus + clean NSMBUD Course HUD):
//   - Title Mode Select (Solo / Co-op / Options), Mode Select, File Select,
//     Options, Pause, and Dialogs all render NSMB2's REAL 3DS layouts cleanly
//     via AutoModal (zero custom floating pills, zero greyed-out Title Screen,
//     zero black 4:3 rectangle over Peach's Castle opening cutscene).
//   - World Map: floating transparent CourseSelect_00 course nodes & paths
//     lifted via LowerHudRegion 6 (opaque card panes excluded!) with tucked (-)
//     badge + full native 3DS CourseSelect_00 world graph on Minus (-).
//   - In-Course HUD (1P & 2P Co-op compatible, ~+13% larger NSMBUD layout):
//       Top-Left column:  (1) Lives, (2) 3 Star Coins, (3) Coins
//       Top-Right stack:  (1) Timer, (2) Score right-aligned directly below
//       Bottom Corner(s): 1P bottom-left (2P mirrored bottom-left/bottom-right)
//                         SDF Reserve Item medallion + compact D-Pad Up badge +
//                         slim borderless auto-hide P-Meter (top-center 100% open!)
//   - NSMBUD Switch controls: B/A Jump, Y/X Run/Fire, ZL Ground Pound / Crouch,
//     L/R/ZR Spin / World / 2P Bubble, Minus (-) Reserve Item / Full Map.

// Centered dialog layout (First-launch Welcome/SpotPass/Saving, confirmations):
// generous 56% height, dead-center (VerticalBias = 0.50), soft dim so scene
// stays legible, cropped inside CommonWindowA W_Fuchi_00 ([15..305, 15..219]).
inline constexpr Sm3dl::Renderer::UiOverlayLayoutSpec kNsmb2CenteredDialogLayout = {
    Sm3dl::Renderer::UiOverlayAnchor::Center, 0.56F, 0.025F, 0.020F, 0.32F, true, 0.50F, 0.0F};

// Original 3DS Title Screen menus (NumberSelect_00 Solo/Co-op/Options,
// MarioSelect_00, FileSelect_00, Option_00): DimAlphaScale = 0.0F keeps the
// animated 16:9 Title Screen 100% bright and undimmed, cleanly below the
// lifted 3D Title Logo and above (C) 2012 Nintendo.
inline constexpr Sm3dl::Renderer::UiOverlayLayoutSpec kNsmb2TitleMenuLayout = {
    Sm3dl::Renderer::UiOverlayAnchor::Center, 0.42F, 0.025F, 0.020F, 0.00F, true, 0.89F, 0.0F};

// Original 3DS Pause menu (CommonWindowA_00 cropped inside W_Fuchi_00):
// DimAlphaScale = 0.0F because native PauseTop_00 already draws the dim scrim
// on the upper screen; 0.50H + VerticalBias = 0.69F sits optically dead-center
// beneath the lifted PAUSE banner (+68.0F) at both 720p and 1080p.
inline constexpr Sm3dl::Renderer::UiOverlayLayoutSpec kNsmb2PauseMenuLayout = {
    Sm3dl::Renderer::UiOverlayAnchor::Center, 0.50F, 0.025F, 0.020F, 0.00F, true, 0.69F, 0.0F};

// Other original 3DS interactive bottom menus (File Select / Options / Shop /
// Coin Rush Mii Select): matched to 0.42F height with kNsmb2TitleMenuLayout so
// transitioning TitleModeSelect -> FileSelect (including Co-op Play) has zero
// enlarge/shrink bounce!
inline constexpr Sm3dl::Renderer::UiOverlayLayoutSpec kNsmb2InteractiveMenuLayout = {
    Sm3dl::Renderer::UiOverlayAnchor::Center, 0.42F, 0.025F, 0.020F, 0.00F, true, 0.89F, 0.0F};

inline constexpr std::array<std::string_view, 14U> kNsmb2NsmbudButtonMapLabels = {
    "A (Jump)",
    "B (Jump)",
    "X (Run / Fire)",
    "Y (Run / Fire)",
    "L (Spin / World Prev)",
    "R (Spin / World Next)",
    "ZL (Ground Pound / Crouch)",
    "ZR (Spin / World Next)",
    "Start (+ Pause)",
    "Select (- Full Map)",
    "D-Pad Up (Reserve Item)",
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
    // Skip redundant 3DS right-eye stereo draws at the PICA filter stage
    // (eliminates -6.0 to -7.5 ms World Map, Title, Pause, and Iris Wipe spikes).
    p.FilterSkipsRightEye = true;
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
    // physical ZL maps cleanly to Ground Pound / Crouch (in-course kSeadBtnDown)
    // and World Prev (World Map kSeadBtnL), Minus (-) toggles the World Map
    // (D-Pad Up drops the Reserve Item independently for P1 & P2),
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
    // the 3 Star Coin slots (PlaySceneTop1P_00: T_CoinSuuji [4..74, 6..31],
    // T_Coin4Suuji / T_Coin2P [4..104, 6..31] using 32x32 RP_PictureFont
    // fontSize=22.4x23.2; P_X2 [89.2..102.8, 11.2..25.3] using 32x32
    // ft_CoinX2_00.bclim). Tight bounds [2..106, 3..33], MaxDrawHeight=25.0,
    // and RequiredTexture 32x32 exclude rising flagpole score popups
    // (PointGetTop_00 fontSize=28.0x29.0 -> height 27.5..29.0) cleanly!
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 2.0F;
        r.SrcTop = 3.0F;
        r.SrcRight = 106.0F;
        r.SrcBottom = 33.0F;
        r.MaxDrawWidth = 104.0F;
        r.MaxDrawHeight = 25.0F;
        r.RequiredTextureWidth = 32U;
        r.RequiredTextureHeight = 32U;
        r.AnchorX = 3.0F;
        r.AnchorY = 6.0F;
        r.TargetX = 10.0F;
        r.TargetY = 61.0F;
        r.Scale = 0.64F;
        r.WideSide = -1.0F;
        r.RequireLowerHudPresent = true;
        r.LowerHudGraceFrames = 4U;
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // Region 1: In-Course Timer -> Top-Right Row 1 right-aligned baseline
    // (PlaySceneTop1P_00: N_TimerAll [326..396.8, 7..31.2], T_TimerSuuji).
    // Scale 0.69 (larger and more prominent than Score below it!), TargetX 390.0
    // (exact 10u right margin mirroring left X=10.0), TargetY 6.5 (matching Row 1).
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 320.0F;
        r.SrcTop = 2.0F;
        r.SrcRight = 400.0F;
        r.SrcBottom = 36.0F;
        r.MaxDrawWidth = 80.0F;
        r.MaxDrawHeight = 34.0F;
        r.AnchorX = 396.8F;
        r.AnchorY = 7.0F;
        r.TargetX = 390.0F;
        r.TargetY = 6.5F;
        r.Scale = 0.69F;
        r.WideSide = 1.0F;
        r.RequireLowerHudPresent = true;
        r.LowerHudGraceFrames = 4U;
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // Region 2: Suppress native bottom-left P-Meter (PlayScenePMeterTop_00) so
    // Nsmb2NsmbudOverlay renders a slim borderless auto-hide P-Meter beside the
    // bottom-corner Reserve Item medallion with zero duplicates. Widened vertical
    // bounds (SrcTop=196..SrcBottom=296) catch the entire slide-in animation!
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 2.0F;
        r.SrcTop = 196.0F;
        r.SrcRight = 148.0F;
        r.SrcBottom = 296.0F;
        r.MaxDrawWidth = 144.0F;
        r.MaxDrawHeight = 42.0F;
        r.Action = Sm3dlNativeGame::UpperHudAction::Suppress;
        r.RequireLowerHudPresent = true;
        r.LowerHudGraceFrames = 4U;
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // Region 3 (USER-011): World Map top-left Course Name, Best Coin & 3 Star/Moon Coins
    // (MapSceneTop_00) - crisp proportional NSMBUD scale (0.76x).
    // Gated by UpperDrawProbe 1 (MapSceneTop_00 bottom-left P_StCoinIcon_00) and
    // 32x32 textures so rising in-course flagpole scores (PointGetTop_00) can
    // NEVER fall through into World Map top-left relocation!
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
        r.RequiredTextureWidth = 32U;
        r.RequiredTextureHeight = 32U;
        r.AnchorX = 6.0F;
        r.AnchorY = 4.0F;
        r.TargetX = 12.0F;
        r.TargetY = 6.0F;
        r.Scale = 0.76F;
        r.WideSide = -1.0F;
        r.SuppressDuringWideOverlay = true;
        r.RequireUpperProbeMask = (1U << 1U);
        r.ExcludeUpperProbeMask = (1U << 0U);
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // Region 4 (USER-011): World Map top-right Lives & Reserve Item indicator
    // (MapSceneTop_00) - crisp proportional NSMBUD scale (0.76x).
    // Gated by UpperDrawProbe 1 (MapSceneTop_00 bottom-left P_StCoinIcon_00)
    // matching Region 3 so in-course Timer never falls into 0.76x World Map
    // scaling for 1 frame during level-entry LowerHudPresent warmup!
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
        r.RequireUpperProbeMask = (1U << 1U);
        r.ExcludeUpperProbeMask = (1U << 0U);
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // Region 5 (USER-011): World Map bottom-left Total Star Coins (MapSceneTop_00)
    // - crisp 0.76x scale clear of bottom-left FPS pill. Gated on UpperDrawProbe 1
    // (MapSceneTop P_StCoinIcon_00) matching Regions 3 & 4 so in-course P-Meter
    // slide-in can never match Region 5!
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
        r.RequireUpperProbeMask = (1U << 1U);
        r.ExcludeUpperProbeMask = (1U << 0U);
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // Region 6: Title / File Select / World Map / Coin Rush bottom-right Total Coins
    // ribbon (TotalCoin_00 P_TCoinBase_00 [224..400, 208..240]). Compact 0.55x scale
    // docked flush at the bottom-right corner (TargetX=400.0, TargetY=240.0) while
    // preserving the right end-cap cleanly (SrcRight=406.0, MinDrawWidth=6.0).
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
        r.Scale = 0.55F;
        r.WideSide = 1.0F;
        r.OffscreenSlideMargin = 48.0F;
        r.SuppressDuringWideOverlay = false;
        r.ExcludeUpperProbeMask = (1U << 0U) | (1U << 3U);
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
        r.HideWithHud = true;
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
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // Region 9: Title screen Copyright centered cleanly with comfortable bottom breathing room.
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
        r.TargetY = 235.8F;
        r.Scale = 0.56F;
        r.WideSide = 0.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }

    // UpperDrawProbe 0: PauseTop_00 P_Bg_00 (420x260 fullscreen 8x8 dim scrim on
    // Course Pause & World Map Pause). Gated Suppress regions 10..13 drop Coins,
    // Timer, P-Meter, and bottom-right Total Coins cleanly on Pause even after
    // LowerHudPresence clears (zero lingering x2 50 / Timer / 0000348 on Pause!).
    {
        CtrTitleProfile::UpperDrawProbe pauseScrimProbe{};
        pauseScrimProbe.SrcLeft = -16.0F;
        pauseScrimProbe.SrcTop = -16.0F;
        pauseScrimProbe.SrcRight = 416.0F;
        pauseScrimProbe.SrcBottom = 256.0F;
        pauseScrimProbe.MinDrawWidth = 398.0F;
        pauseScrimProbe.MaxDrawWidth = 432.0F;
        pauseScrimProbe.MinDrawHeight = 238.0F;
        pauseScrimProbe.MaxDrawHeight = 272.0F;
        pauseScrimProbe.RequiredTextureWidth = 8U;
        pauseScrimProbe.RequiredTextureHeight = 8U;
        p.AddUpperDrawProbe(pauseScrimProbe);
    }
    // UpperDrawProbe 1: MapSceneTop_00 P_StCoinIcon_00 ([3..35, 205..237], 32x32
    // quad, 32x32 texture). Unique to World Map (ScCourseSelect); never present
    // in ScCourse or Title Screen, gating Region 3 so rising flagpole scores
    // (PointGetTop_00) can never be captured into World Map top-left HUD!
    {
        CtrTitleProfile::UpperDrawProbe worldMapProbe{};
        worldMapProbe.SrcLeft = 0.0F;
        worldMapProbe.SrcTop = 202.0F;
        worldMapProbe.SrcRight = 38.0F;
        worldMapProbe.SrcBottom = 240.0F;
        worldMapProbe.MinDrawWidth = 26.0F;
        worldMapProbe.MaxDrawWidth = 36.0F;
        worldMapProbe.MinDrawHeight = 26.0F;
        worldMapProbe.MaxDrawHeight = 36.0F;
        worldMapProbe.RequiredTextureWidth = 32U;
        worldMapProbe.RequiredTextureHeight = 32U;
        p.AddUpperDrawProbe(worldMapProbe);
    }
    // UpperDrawProbe 2: In-Course Timer (PlaySceneTop1P_00 T_TimerSuuji_00).
    // When absent (such as inside Toad's House), LowerHudRegions 0 & 1 snap
    // Score flush to the top-right edge (X = 388) via AlignXWhenUpperProbeMask!
    {
        CtrTitleProfile::UpperDrawProbe timerProbe{};
        timerProbe.SrcLeft = 320.0F;
        timerProbe.SrcTop = 2.0F;
        timerProbe.SrcRight = 400.0F;
        timerProbe.SrcBottom = 36.0F;
        timerProbe.MinDrawWidth = 10.0F;
        timerProbe.MaxDrawWidth = 80.0F;
        timerProbe.MinDrawHeight = 14.0F;
        timerProbe.MaxDrawHeight = 34.0F;
        p.AddUpperDrawProbe(timerProbe);
    }
    // UpperDrawProbe 3: PackSelectTop_00 / ShopTop_00 bottom title bar
    // (P_TitleBaseL_00 + P_TitleBaseR_00 batched: [-24..424, 208..240], 448x32,
    // tex 32x32). Always drawn BEFORE [L]/[R] on EVERY PackSelect page (1/3,
    // 2/3, 3/3) and Shop (even on Page 1/3 where [L] is hidden!), excluding
    // Region 6 (TotalCoin_00) so bottom-right [R] (P_RInfo_00 [338..402, 208..240])
    // stays crisp 1.0x on every page!
    {
        CtrTitleProfile::UpperDrawProbe lrBarProbe{};
        lrBarProbe.SrcLeft = -28.0F;
        lrBarProbe.SrcTop = 204.0F;
        lrBarProbe.SrcRight = 428.0F;
        lrBarProbe.SrcBottom = 244.0F;
        lrBarProbe.MinDrawWidth = 400.0F;
        lrBarProbe.MaxDrawWidth = 460.0F;
        lrBarProbe.MinDrawHeight = 26.0F;
        lrBarProbe.MaxDrawHeight = 36.0F;
        lrBarProbe.RequiredTextureWidth = 32U;
        lrBarProbe.RequiredTextureHeight = 32U;
        p.AddUpperDrawProbe(lrBarProbe);
    }
    // UpperDrawProbe 4: Coin Rush top-header bar P_CoinTitleC_00
    // ([18..382, -6..42], 364x48, raw 4x96 tr_CoinTitleC_00.bclim -> PICA200
    // tile/power-of-2 TEXUNIT0_DIM = 8x128). Unique across all 58 layouts to
    // SurechigaiTop, PackSelectTop, CoinRushMiiListTop, and ShopTop; excludes
    // in-course HUD suppressors (Regions 10..12 & 15) so CoinRushABtnTop_00
    // (P_FukidashiL/C + T_Challenge) and CoinRushMiiListBGTop_00 (P_DotLB_00)
    // are never eaten!
    {
        CtrTitleProfile::UpperDrawProbe coinRushTopProbe{};
        coinRushTopProbe.SrcLeft = 10.0F;
        coinRushTopProbe.SrcTop = -12.0F;
        coinRushTopProbe.SrcRight = 390.0F;
        coinRushTopProbe.SrcBottom = 48.0F;
        coinRushTopProbe.MinDrawWidth = 340.0F;
        coinRushTopProbe.MaxDrawWidth = 380.0F;
        coinRushTopProbe.MinDrawHeight = 36.0F;
        coinRushTopProbe.MaxDrawHeight = 56.0F;
        coinRushTopProbe.RequiredTextureWidth = 8U;
        coinRushTopProbe.RequiredTextureHeight = 128U;
        p.AddUpperDrawProbe(coinRushTopProbe);
    }
    // Region 10: Suppress stranded Course Coins whenever LowerHudPresent == false
    // (PauseTop_00, level-entry iris-open 1-frame LowerHud warmup, pipe enter,
    // and post-clear exit) so native giant top-left Coins never flash at Row 1
    // before Mario x005 + Star Coins + relocated Coins appear in lockstep!
    // Exact Region 0 bounds + 32x32 texture + ExcludeUpperProbeMask(1<<1 | 1<<4)
    // keep World Map (Region 3), Coin Rush, and rising flagpole scores untouched.
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 2.0F;
        r.SrcTop = 3.0F;
        r.SrcRight = 106.0F;
        r.SrcBottom = 33.0F;
        r.MaxDrawWidth = 104.0F;
        r.MaxDrawHeight = 25.0F;
        r.RequiredTextureWidth = 32U;
        r.RequiredTextureHeight = 32U;
        r.Action = Sm3dlNativeGame::UpperHudAction::Suppress;
        r.RequireLowerHudPresent = false;
        r.ExcludeUpperProbeMask = (1U << 1U) | (1U << 4U);
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }
    // Region 11: Suppress stranded Course Timer whenever LowerHudPresent == false
    // (PauseTop_00, level-entry iris-open 1-frame LowerHud warmup, pipe enter,
    // and post-clear exit) so native/0.76x Timer never flashes giant at top-right
    // before relocating cleanly to 0.56x alongside Score! ExcludeUpperProbeMask
    // (1<<1 | 1<<4) keeps World Map (Region 4) and Coin Rush untouched.
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 320.0F;
        r.SrcTop = 2.0F;
        r.SrcRight = 400.0F;
        r.SrcBottom = 36.0F;
        r.MaxDrawWidth = 80.0F;
        r.MaxDrawHeight = 34.0F;
        r.RequiredTextureWidth = 32U;
        r.RequiredTextureHeight = 32U;
        r.Action = Sm3dlNativeGame::UpperHudAction::Suppress;
        r.RequireLowerHudPresent = false;
        r.ExcludeUpperProbeMask = (1U << 1U) | (1U << 4U);
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }
    // Region 12: Suppress native Course P-Meter during PauseTop_00 AND during
    // level-start slide-in before LowerHudPresent latches (fixing the 1-2 frame
    // PlayScenePMeterTop_00 bottom-left P bar flash after Bowser/iris wipes!).
    // Placed AFTER Region 5 (World Map Star Coins) and Region 9 (Title Copyright),
    // with ExcludeUpperProbeMask = (1 << 1) | (1 << 4) so World Map, Title, and
    // Coin Rush (CoinRushABtnTop_00 Challenge bubble & P_DotLB_00) stay untouched.
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 2.0F;
        r.SrcTop = 196.0F;
        r.SrcRight = 148.0F;
        r.SrcBottom = 296.0F;
        r.MaxDrawWidth = 144.0F;
        r.MaxDrawHeight = 42.0F;
        r.Action = Sm3dlNativeGame::UpperHudAction::Suppress;
        r.RequireLowerHudPresent = false;
        r.ExcludeUpperProbeMask = (1U << 1U) | (1U << 4U);
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }
    // Region 13: Suppress bottom-right Total Coins ribbon during PauseTop_00.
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
        r.OffscreenSlideMargin = 48.0F;
        r.Action = Sm3dlNativeGame::UpperHudAction::Suppress;
        r.RequireUpperProbeMask = (1U << 0U);
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }
    // Region 14: 2P Coin Counter golden underline (PlaySceneTop1P_00 P_Coin2PBase_00/01
    // & shadows: [4..74, 26..32], 52x4 / 70x4 using 8x8 ft_CommonBase_00.bclim).
    // Relocates with Course Coins during active gameplay (LowerHudPresent == true).
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 2.0F;
        r.SrcTop = 24.0F;
        r.SrcRight = 76.0F;
        r.SrcBottom = 34.0F;
        r.MinDrawWidth = 40.0F;
        r.MaxDrawWidth = 76.0F;
        r.MinDrawHeight = 2.0F;
        r.MaxDrawHeight = 7.0F;
        r.RequiredTextureWidth = 8U;
        r.RequiredTextureHeight = 8U;
        r.AnchorX = 3.0F;
        r.AnchorY = 6.0F;
        r.TargetX = 10.0F;
        r.TargetY = 61.0F;
        r.Scale = 0.64F;
        r.WideSide = -1.0F;
        r.RequireLowerHudPresent = true;
        r.LowerHudGraceFrames = 4U;
        r.ExcludeUpperProbeMask = (1U << 0U);
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }
    // Region 15: Suppress stranded 2P Coin Counter golden underline (P_Coin2PBase)
    // whenever LowerHudPresent == false (Level Start iris open, Pipe Enter,
    // Post-Clear Level Exit, and Pause) so the yellow line NEVER lingers at
    // top-left before the HUD appears! (Verified unique across all 58 layouts.)
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 2.0F;
        r.SrcTop = 24.0F;
        r.SrcRight = 76.0F;
        r.SrcBottom = 34.0F;
        r.MinDrawWidth = 40.0F;
        r.MaxDrawWidth = 76.0F;
        r.MinDrawHeight = 2.0F;
        r.MaxDrawHeight = 7.0F;
        r.RequiredTextureWidth = 8U;
        r.RequiredTextureHeight = 8U;
        r.Action = Sm3dlNativeGame::UpperHudAction::Suppress;
        r.RequireLowerHudPresent = false;
        r.ExcludeUpperProbeMask = (1U << 4U);
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // =========================================================================
    // LOWER-SCREEN GAMEPLAY & WORLD MAP HUD REGIONS (native 320x240 -> NSMBUD)
    //   Top-Left vertical stack (1P & 2P Co-op, flush left margin X = 10.0u):
    //     Row 1 (y=6.5):  Lives (Region 2, 0.74x, 1P Mario or 2P Mario+Luigi)
    //     Row 2 (y=44.5): 3 Star/Moon Coins (1P & 2P unified overlay for exact
    //                     uncollected / translucent-saved / opaque-this-run parity!)
    //     Row 3 (y=61.0): Coins (UpperHudRegion 0, 0.64x)
    //   Top-Right vertical stack (flush right margin X = 390.0u):
    //     Row 1 (y=6.5):  Timer (UpperHudRegion 1, 0.69x)
    //     Row 2 (y=21.5): Score right-aligned cleanly below Timer (1P Region 0 / 2P Region 1, 0.63x)
    //   Bottom Corner(s) (Nsmb2NsmbudOverlay, top-center 100% open):
    //     1P bottom-left / 2P mirrored bottom-left + bottom-right Reserve medallion,
    //     compact D-Pad Up cross badge, and slim borderless auto-hide P-Meter.
    //   World Map (CourseSelect_00):
    //     Rounded map-strip center card P_MapBaceC (Region 3, self-gating bit 3) +
    //     endcaps/nodes/paths (Region 4, gated on Region 3), flush at bottom
    //     TargetY=240 with OffscreenSlideMargin=96, strictly excluding P_BasePattern_00!
    // =========================================================================
    p.LowerHudMinLowerDraws = 4U;
    p.LowerHudRequiresUpper3dScene = true;
    p.LowerHudSuppressOnFullscreenFade = true;
    p.LowerHudSuppressOnLowerDimOverlay = true;

    // Region 0: 1P In-Course Score digits (PlaySceneInfoMeter_00 T_ScoreNumber_00
    // [31.7..165.4, 169..195.6], 133.7x26.6, 256x512) -> Top-Right Row 2 right-aligned
    // Region 0: 1P In-Course Score digits (PlaySceneInfoMeter_00 T_ScoreNumber_00
    // [31.7..165.4, 169.0..195.6], 133.7x26.6, 8 zero-padded monospace digits) ->
    // Top-Right Row 2 right-aligned tucked cleanly beneath Timer (TargetX=390.0,
    // TargetY=21.5, Scale=0.63) with comfortable headroom above upper W1-1 brick
    // blocks + 1P presence. No texture-dimension filter: MarioFontCn32.bcfnt
    // (zh-Hans) and MarioFontKr32.bcfnt (ko) use 512x128 sheets (and fan-translated
    // CJK fonts may use 512x256/512x512) instead of EUR/USA/JPN/TW 256x512.
    // Tight MinDrawWidth=116 & MinRight=159 cleanly exclude FileSelect_00::T_LeftBtn_00
    // (w<=102.4, right<=157.6), FileSelect_00::T_WorldName_02 (w<=114.0),
    // PlaySceneInfoMeterCoinStreetPass_00::T_RecordText_00 (w<=98, right<=146), and
    // World Map 34.1px labels across all 46 bottom-screen .bclyt layouts!
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 26.0F;
        r.SrcTop = 166.0F;
        r.SrcRight = 172.0F;
        r.SrcBottom = 200.0F;
        r.MinRight = 159.0F;
        r.MinDrawWidth = 116.0F;
        r.MaxDrawWidth = 140.0F;
        r.MinDrawHeight = 14.0F;
        r.MaxDrawHeight = 32.0F;
        r.AnchorX = 165.4F;
        r.AnchorY = 169.0F;
        r.AnchorToMeasuredLeft = false;
        r.TargetX = 390.0F;
        r.TargetY = 21.5F;
        r.Scale = 0.63F;
        r.WideSide = 1.0F;
        r.YieldToUpperUi = false;
        r.YieldGroup = 0U;
        r.CountsForHudPresence = true;
        p.AddLowerHudRegion(r);
    }

    // Region 1: 2P In-Course Score digits (PlaySceneInfoMeter_2P_00 T_ScoreNumber_00
    // [98..222, 171.2..194.8], 124x23.6, MinRight=176, MinDrawWidth=108, texture-size
    // agnostic for zh-Hans/ko 512x128 & fan-translated CJK fonts) -> Top-Right Row 2
    // right-aligned tucked cleanly beneath Timer (TargetX=390.0, TargetY=21.5, Scale=0.63).
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 92.0F;
        r.SrcTop = 166.0F;
        r.SrcRight = 228.0F;
        r.SrcBottom = 200.0F;
        r.MinRight = 176.0F;
        r.MinDrawWidth = 108.0F;
        r.MaxDrawWidth = 140.0F;
        r.MinDrawHeight = 14.0F;
        r.MaxDrawHeight = 32.0F;
        r.AnchorX = 222.0F;
        r.AnchorY = 169.0F;
        r.AnchorToMeasuredLeft = false;
        r.TargetX = 390.0F;
        r.TargetY = 21.5F;
        r.Scale = 0.63F;
        r.WideSide = 1.0F;
        r.YieldToUpperUi = false;
        r.YieldGroup = 0U;
        r.CountsForHudPresence = true;
        p.AddLowerHudRegion(r);
    }

    // Region 2: In-course Lives Counter (1P PlaySceneInfoMeter_00 & 2P
    // PlaySceneInfoMeter_2P_00) -> Top-Left Row 1 (Scale 0.74, +12.1% larger)!
    // AlignXWhenRegionMask = (1 << 1) shifts 2P P_MarioA (x=192) right by +18.5
    // so both 1P and 2P Mario icons land flush at X=10.0.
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
        r.TargetY = 6.5F;
        r.AlignXWhenRegionMask = (1U << 1U);
        r.AbsentTargetX = 10.0F;
        r.Scale = 0.74F;
        r.WideSide = -1.0F;
        r.YieldToUpperUi = false;
        r.YieldGroup = 0U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        p.AddLowerHudRegion(r);
    }

    // Region 3: World Map overview strip center card (CourseSelect_00 P_MapBaceC
    // [40.5..279.5, -2..88], 239x90, 8x128 PoT tr_MapBaceC_00.bclim).
    // Self-gates Region 4 (sets matched bit 3 on EVERY frame the map strip draws,
    // including during the post-course Total Coin tally when P_TotalCoin_00 animates
    // and during top-edge slide-in via OffscreenSlideMargin=96). Its 190..260 x
    // 72..96 top-center 8x128 bounds are 100% unique to CourseSelect_00!
    // Note: 1P & 2P Star/Moon Coins are rendered uniformly by Nsmb2NsmbudOverlay
    // so previously-saved coins render translucent and this-run coins render solid
    // opaque gold consistently in BOTH 1P and 2P!
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 36.0F;
        r.SrcTop = -4.0F;
        r.SrcRight = 284.0F;
        r.SrcBottom = 91.0F;
        r.MinDrawWidth = 190.0F;
        r.MaxDrawWidth = 260.0F;
        r.MinDrawHeight = 72.0F;
        r.MaxDrawHeight = 96.0F;
        r.RequiredTextureWidth = 8U;
        r.RequiredTextureHeight = 128U;
        r.AnchorX = 160.0F;
        r.AnchorY = 88.0F;
        r.TargetX = 200.0F;
        r.TargetY = 240.0F;
        r.Scale = 0.42F;
        r.WideSide = 0.0F;
        r.OffscreenSlideMargin = 96.0F;
        r.OutlinePixels = 0.0F;
        r.YieldToUpperUi = false;
        r.YieldGroup = 0U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = false;
        r.IgnoreLowerDimOverlay = true;
        p.AddLowerHudRegion(r);
    }

    // Region 4: World Map overview strip endcaps (P_MapBaceL/R [9..311.5, -2..88],
    // 32x90 or batched 302.5x90) + CourseSelectParts course nodes & connecting paths
    // ([27.4..292.6, 13.7..76.3]). SrcBounds [6..314, -4..91] and MaxDrawWidth=310 /
    // MaxDrawHeight=96 include P_MapBaceL/R and all nodes/roads cleanly while strictly
    // excluding P_BasePattern_00 (320x240) and World Select medallions (y=80.4..144.4).
    // Gated on Region 3 (P_MapBaceC bit 3) so in-course lower draws never match while
    // post-course World Map arrival keeps the strip rock-solid from Frame 0!
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 6.0F;
        r.SrcTop = -4.0F;
        r.SrcRight = 314.0F;
        r.SrcBottom = 91.0F;
        r.MinDrawWidth = 1.5F;
        r.MaxDrawWidth = 310.0F;
        r.MinDrawHeight = 1.5F;
        r.MaxDrawHeight = 96.0F;
        r.AnchorX = 160.0F;
        r.AnchorY = 88.0F;
        r.TargetX = 200.0F;
        r.TargetY = 240.0F;
        r.Scale = 0.42F;
        r.WideSide = 0.0F;
        r.OffscreenSlideMargin = 96.0F;
        r.OutlinePixels = 0.0F;
        r.YieldToUpperUi = false;
        r.YieldGroup = 0U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = false;
        r.RequireMatchedRegionMask = (1U << 3U);
        r.IgnoreLowerDimOverlay = true;
        p.AddLowerHudRegion(r);
    }

    // =========================================================================
    // LOWER-SCREEN DRAW PROBES (OVERFLOW-FREE: <= 4 QUADS TOTAL!)
    //   Probe 0: Collected StarCoin_00 sprites ONLY (64x64 PoT, 40x40..50x50)
    //   Probe 1: P_MarioA_00_00 life icon ONLY (64x64 PoT, 1 quad: 1P vs 2P)
    //   Probe 2: CourseSelect_00 World Map Total Coin icon (32x32, 1 quad)
    //   Probe 3: CourseSelect_00 World Map strip P_MapBaceC (8x128, 1 quad)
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
    {
        CtrTitleProfile::LowerDrawProbe worldMapStripProbe{};
        worldMapStripProbe.TextureWidth = 8U;
        worldMapStripProbe.TextureHeight = 128U;
        worldMapStripProbe.MinWidth = 190.0F;
        worldMapStripProbe.MaxWidth = 260.0F;
        worldMapStripProbe.MinHeight = 72.0F;
        worldMapStripProbe.MaxHeight = 96.0F;
        p.AddLowerDrawProbe(worldMapStripProbe);
    }

    // =========================================================================
    // LOWER-SCREEN AUTO-MODE CLASSIFIER RULES (ACTIVE FROM FRAME 1!)
    // =========================================================================

    // Rule 0: Suppress sustained blank / striped / black-fade bottom screens.
    // EnterStreak = 24U (0.40s) bridges the ~10-15 frame blank dip during active
    // TitleModeSelect <-> Option <-> FileSelect sub-panel transitions so pressing
    // Solo Play / Co-op Play / Options never blinks the lower card out! OpeningDemo,
    // Boot, CourseIn, StartUp Hidden/Opening, and Title attract cutscenes are
    // suppressed immediately on Frame 1 by Nsmb2OverlayMode::CutsceneClean.
    {
        CtrTitleProfile::LowerScreenAutoModeRule suppress{};
        suppress.Action = LowerScreenAutoAction::SuppressOverlay;
        suppress.MinTexturedDraws = 0U;
        suppress.MaxTexturedDraws = 3U;
        suppress.RequireNoLowerHudMatch = true;
        suppress.EnterStreak = 24U;
        suppress.ExitStreak = 2U;
        p.AddLowerAutoModeRule(suppress);
    }

    // Rule 1: Original 3DS Pause menu fallback (non-EUR builds without guest
    // snapshot). Cropped strictly inside P_YellowBase_00 ([17..303, 17..217])
    // with MinTexturedDraws=18U and EnterStreak=2U so 2-button Course Pause
    // never falls through to Rule 5's uncropped bottom screen.
    {
        CtrTitleProfile::LowerScreenAutoModeRule pauseModal{};
        pauseModal.Action = LowerScreenAutoAction::AutoModal;
        pauseModal.MinTexturedDraws = 18U;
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
        pauseModal.ModalLayout = kNsmb2PauseMenuLayout;
        pauseModal.CardSpec = {17U, 17U, 303U, 217U, 0.0F, false, false, 0U, false};
        pauseModal.EnterStreak = 2U;
        pauseModal.ExitStreak = 2U;
        p.AddLowerAutoModeRule(pauseModal);
    }

    // Rule 2: First-Launch Welcome / SpotPass / Saving / Confirmation dialogs
    // (CommonWindowA_00 / SaveConfirmWindow_00) -> BIG, DEAD-CENTER 0.56H card
    // cropped strictly inside P_YellowBase_00 ([17..303, 17..217]).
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
        commonDialog.CardSpec = {17U, 17U, 303U, 217U, 0.0F, false, false, 0U, false};
        commonDialog.EnterStreak = 2U;
        commonDialog.ExitStreak = 2U;
        p.AddLowerAutoModeRule(commonDialog);
    }

    // Rule 3: Suppress legacy corner PiP on World Map (CourseSelect_00) so
    // Nsmb2NsmbudOverlay::WorldMapHud draws ONE crisp native overview strip.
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

    // Rule 4: Original 3DS Title Mode Select (NumberSelect_00: Solo Play /
    // Co-op Play / Options) -> bright undimmed 16:9 Title Screen!
    // ExitStreak = 32U holds the active Title card rock-solid across the ~10-20
    // frame 4..13 / <=3 draw dip while transitioning into Option / FileSelect
    // until Rule 5 (EnterStreak = 4U) hands off seamlessly (fastHudExit still
    // drops in 1 frame on gameplay HUD, and CutsceneClean cuts in 1 frame on wipes).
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
        titleMenu.ModalLayout = kNsmb2TitleMenuLayout;
        titleMenu.EnterStreak = 2U;
        titleMenu.ExitStreak = 32U;
        p.AddLowerAutoModeRule(titleMenu);
    }

    // Rule 5: Other original 3DS interactive menus (FileSelect_00, Option_00,
    // MarioSelect_00, Shop, Coin Rush) -> bright undimmed lower card below logo.
    // Keeps MinTexturedDraws = 14U so loading spinners (WaitParts_00 = 10 draws)
    // and partial cold-boot frames never false-flash AutoModal, while
    // ExitStreak = 32U + Rule 4 ExitStreak = 32U + Rule 0 EnterStreak = 24U
    // bridge the entire 4..13 / <=3 draw sub-panel transition with ZERO blink!
    {
        CtrTitleProfile::LowerScreenAutoModeRule modal{};
        modal.Action = LowerScreenAutoAction::AutoModal;
        modal.MinTexturedDraws = 14U;
        modal.MaxTexturedDraws = 0xFFFFFFFFU;
        modal.RequireNoLowerHudMatch = true;
        modal.ModalLayout = kNsmb2InteractiveMenuLayout;
        modal.EnterStreak = 4U;
        modal.ExitStreak = 32U;
        p.AddLowerAutoModeRule(modal);
    }

    return p;
}

// Verified EUR RomFS legacy Azahar texture-pack boot prewarm seeds:
//   - Entries 0..58 (59 blocking UI seeds <= 64 cap): Title "(C) 2012 Nintendo"
//     (ft_Copylight_00.bclim), 3D Title Logos (Demo + Map_obj), NumberSelect,
//     CommonWindowA, FileSelect, Option, BgGrassland -> razor-sharp HD on Frame 0!
//   - Entries 59..159 (101 non-blocking seeds, total 160 <= 160 cap): Title 3D
//     backdrop, World Map & Course HUD UI, and World 1 Map 3D terrain/objects ->
//     decoded asynchronously in the background to crush the post-cutscene World 1
//     Map arrival hitch (tex_new=41) with 0 ms boot penalty!
inline constexpr std::array<StarboardCtr::BootPrewarmTextureSeed, 160U> kNsmb2BootPrewarmTextures{{
    // --- 59 Blocking Title / Boot UI seeds (UiTexture=true, Blocking=true) ---
    {0xE9E3B858C9BA40A0ULL, false, 8U, 8U, 7U, true, true},     // TitleTop/ft_CommonBase_00.bclim
    {0xE6E63DA976107EBDULL, false, 128U, 32U, 9U, true, true}, // TitleTop/ft_Copylight_00.bclim
    {0x222D7DF6D1CD9EE6ULL, false, 8U, 8U, 9U, true, true},    // TitleTop/ht_WindowContent_01.bclim
    {0x0EF6FE288A26224AULL, false, 32U, 32U, 13U, true, true}, // TitleTop/os_TotalCoin32_00.bclim
    {0x11B18744C4CF070EULL, false, 176U, 32U, 13U, true, true},// TitleTop/os_TotalCoinBase_00.bclim
    {0x2B161046AC4FCD7EULL, false, 512U, 256U, 13U, true, true},// Demo/title_logo:title_logo_A
    {0x3050B767E67E99A3ULL, false, 512U, 256U, 13U, true, true},// Demo/title_logo:title_logo_A_front
    {0xD2E9AB5B1CF95281ULL, false, 512U, 256U, 13U, true, true},// Demo/title_logo:title_logo_B
    {0x9ECA6C4F29A86186ULL, false, 512U, 256U, 13U, true, true},// Map_obj/title_logo:title_logo_A
    {0x6E95AE96C118742CULL, false, 512U, 256U, 13U, true, true},// Map_obj/title_logo:title_logo_A_front
    {0xAA7897B121D95B5FULL, false, 512U, 256U, 13U, true, true},// Map_obj/title_logo:title_logo_B
    {0x137418ECCA553ECEULL, false, 16U, 16U, 8U, true, true},  // NumberSelect/ft_WaitCircle_00.bclim
    {0x663E1919A59DCCF4ULL, false, 32U, 64U, 10U, true, true}, // NumberSelect/ht_ButtonParts1Left_00.bclim
    {0xB15215008381B8F3ULL, false, 32U, 64U, 10U, true, true}, // NumberSelect/ht_ButtonParts1Right_00.bclim
    {0x1FC2E3CE6950CCE2ULL, false, 4U, 64U, 10U, true, true},  // NumberSelect/ht_ButtonParts2Center_00.bclim
    {0xB465FB5F9C1A03D2ULL, false, 80U, 80U, 4U, true, true},  // NumberSelect/ht_MarioLuigiSideL_00.bclim
    {0x831A41DD086416ABULL, false, 64U, 80U, 4U, true, true},  // NumberSelect/ht_MarioSideL_00.bclim
    {0x4937F49F2932A07AULL, false, 19U, 26U, 13U, true, true}, // NumberSelect/ht_SelectWindowB_00.bclim
    {0x8EEA6912F016A033ULL, false, 19U, 26U, 13U, true, true}, // NumberSelect/ht_SelectWindowT_00.bclim
    {0x5815BFFB6F3A758DULL, false, 8U, 8U, 8U, true, true},    // NumberSelect/ht_SquareMask_00.bclim
    {0x6DED6C5E76B32FB7ULL, false, 8U, 8U, 9U, true, true},    // NumberSelect/os_CoinRushSelectCursor_02.bclim
    {0xA67C5B775B5F4318ULL, false, 4U, 64U, 10U, true, true},  // NumberSelect/tr_ButtonParts2Center_00.bclim
    {0xD61574DF55716A11ULL, false, 33U, 64U, 10U, true, true}, // NumberSelect/tr_ButtonParts2Left_00.bclim
    {0x5CF0E6FBFF245AFFULL, false, 32U, 32U, 4U, true, true},  // NumberSelect/tr_CoinIconEtc1A4_00.bclim
    {0x6C164CB353307CA4ULL, false, 32U, 32U, 8U, true, true},  // NumberSelect/tr_CoinIconEtc1A4_01.bclim
    {0x3B8129498F0E2264ULL, false, 4U, 48U, 8U, true, true},   // NumberSelect/tr_CoinTitleBtnCS_00.bclim
    {0x16053B3D5B1681B2ULL, false, 4U, 48U, 13U, true, true},  // NumberSelect/tr_CoinTitleBtnC_00.bclim
    {0x53F72583B412D63FULL, false, 20U, 48U, 8U, true, true},  // NumberSelect/tr_CoinTitleBtnLS_00.bclim
    {0x63E3140E4140EE9EULL, false, 20U, 48U, 13U, true, true}, // NumberSelect/tr_CoinTitleBtnL_00.bclim
    {0xC9882F842750E610ULL, false, 16U, 16U, 8U, true, true},  // NumberSelect/tr_EnvLight_00.bclim
    {0xD5E97A2006921042ULL, false, 8U, 64U, 9U, true, true},   // NumberSelect/tt_PanelACenter_00.bclim
    {0xCA9B2010F584A56EULL, false, 16U, 64U, 9U, true, true},  // NumberSelect/tt_PanelALeft_00.bclim
    {0xE52D8D01F28A43E9ULL, false, 32U, 52U, 4U, true, true},  // CommonWindowA/ht_BalloonL_00.bclim
    {0x9208745BDE6FAC5BULL, false, 16U, 16U, 9U, true, true},  // CommonWindowA/os_CoinRushSelectCursor_01.bclim
    {0xD8E3BCB86663F5C2ULL, false, 2U, 128U, 10U, true, true}, // CommonWindowA/tt_BGGra_00.bclim
    {0xE9A30B2C75BE6855ULL, false, 32U, 32U, 9U, true, true},  // CommonWindowA/tt_CommonBtn_Lt_Sha_01.bclim
    {0x7CF5C2FF1FD53BB2ULL, false, 32U, 32U, 10U, true, true}, // CommonWindowA/tt_CommonW2_LD_01.bclim
    {0x2CB9D1A105FF0EC1ULL, false, 32U, 32U, 10U, true, true}, // CommonWindowA/tt_CommonW2_LU_01.bclim
    {0xB48E3539A29F8AF7ULL, false, 8U, 64U, 9U, true, true},   // CommonWindowA/tt_PanelARight_00.bclim
    {0x506AEB2EE6CE1052ULL, false, 8U, 64U, 10U, true, true},  // CommonWindowA/tt_WhiteButtonB_C_00.bclim
    {0xA8AF4B3503A4D098ULL, false, 32U, 64U, 10U, true, true}, // CommonWindowA/tt_WhiteButtonB_L_00.bclim
    {0x949D68742046DBBBULL, false, 8U, 8U, 9U, true, true},    // CommonWindowA/tt_WindowPatternB_8_00.bclim
    {0x8BF5D782D2CA9D5AULL, false, 40U, 40U, 9U, true, true},  // CommonWindowA/tt_YajirushiB_00.bclim
    {0x6B43A420A04E9FC2ULL, false, 32U, 32U, 4U, true, true},  // FileSelect/ht_Balloon32_00.bclim
    {0xF0C78759DC6CB684ULL, false, 32U, 32U, 13U, true, true}, // FileSelect/tr_ABtn_00.bclim
    {0x5FFA6FF5C703382CULL, false, 32U, 32U, 13U, true, true}, // FileSelect/tr_ABtn_01.bclim
    {0x98A2A4ED8494146EULL, false, 4U, 4U, 13U, true, true},   // FileSelect/tr_FileBaseC_00.bclim
    {0xABC09331C302C38FULL, false, 16U, 16U, 8U, true, true},  // FileSelect/tr_FileTypeMiniS_00.bclim
    {0xAF64B3EA8A0BC691ULL, false, 40U, 43U, 4U, true, true},  // FileSelect/tt_MarioA_00.bclim
    {0xCA18E308C6CA562FULL, false, 16U, 16U, 4U, true, true},  // FileSelect/tt_Star16_00.bclim
    {0x20CCA5EA1F35DABCULL, false, 16U, 16U, 9U, true, true},  // FileSelect/tt_WindowPatternA_16_00.bclim
    {0x0AB000376CC72C33ULL, false, 64U, 64U, 9U, true, true},  // Option/ht_ControlBase_00.bclim
    {0xA6B7F4A177A22800ULL, false, 8U, 64U, 9U, true, true},   // Option/ht_ControlBase_01.bclim
    {0x87A7A19A0343A88CULL, false, 8U, 8U, 9U, true, true},    // Option/ht_ControlBase_02.bclim
    {0x2A87D5D0D37604BCULL, false, 8U, 32U, 10U, true, true},  // Option/ht_TypeBase_00.bclim
    {0x7856CC45C0CA3BA9ULL, false, 4U, 4U, 10U, true, true},   // Option/tr_ButtonParts2C_00.bclim
    {0x0F59B0CE74112262ULL, false, 32U, 32U, 10U, true, true}, // Option/tr_ButtonParts2LB_00.bclim
    {0x93774D602A8BEB25ULL, false, 32U, 32U, 10U, true, true}, // Option/tr_ButtonParts2LT_00.bclim
    {0x3B57D7AB4F91F05EULL, false, 256U, 256U, 8U, true, true},// BgGrassland/ht_BgItemPattern256_00.bclim
    // --- 17 Non-blocking Title / Intro 3D seeds ---
    {0xA0247206E3F32C72ULL, false, 128U, 32U, 13U, false, false}, // dv_Nohara:cloud1
    {0xA3B4769C414C6F8FULL, false, 128U, 32U, 0U, false, false},  // dv_Nohara:cloud1Volume3D
    {0xE4925EACBDF0D616ULL, false, 128U, 64U, 13U, false, false}, // dv_Nohara:cloud2
    {0xD398C7C2E015BE61ULL, false, 128U, 64U, 13U, false, false}, // dv_Nohara:cloud2Volume3D
    {0xC72CF83F67B3C269ULL, false, 512U, 256U, 13U, false, false},// dv_Nohara:ground1
    {0xECE564931EB62BBAULL, false, 512U, 256U, 13U, false, false},// dv_Nohara:ground1Volume3D
    {0xEFC9B469393D5D5AULL, false, 256U, 128U, 13U, false, false},// dv_Nohara:mountain1
    {0x5C3F385E1780B937ULL, false, 256U, 128U, 13U, false, false},// dv_Nohara:mountain1Volume3D
    {0xC2AE8CDD79D0C3DBULL, false, 256U, 256U, 13U, false, false},// coin_tower:coin_mounttain_set
    {0xB5AFEF5667E2A2C5ULL, false, 32U, 16U, 12U, false, false},  // coin_tower:coin_tower
    {0x128FC3FF051F002DULL, false, 32U, 16U, 12U, false, false},  // coin_tower:coin_tower_highlight
    {0x0A291CBA09409B62ULL, false, 64U, 32U, 13U, false, false},  // Demo_obj_castle_terrace:dm_Flag01
    {0x10AA4D417C262085ULL, false, 256U, 512U, 3U, false, false}, // Demo_obj_castle_terrace:dm_PeachCastle01
    {0x4C8737DD8A26D8CAULL, false, 128U, 512U, 12U, false, false},// Demo_obj_castle_terrace:dm_PeachCastle02
    {0xBC74E2E2A07E411FULL, false, 64U, 256U, 12U, false, false}, // Demo_obj_castle_terrace:dm_PeachCastle03
    {0x8A3172A0A52F7747ULL, false, 128U, 64U, 13U, false, false}, // Demo_obj_nohara_jimen:Alpha
    {0xE4879C1769818CF9ULL, false, 128U, 64U, 12U, false, false}, // Demo_obj_nohara_jimen:base
    // --- 55 Non-blocking World Map & Course HUD UI seeds ---
    {0x1540073AED0B52E5ULL, false, 32U, 64U, 9U, true, false},   // CourseSelect/ht_CourseSelectIconBoxB_01
    {0xDD028D83AA45AEB1ULL, false, 4U, 90U, 13U, true, false},   // CourseSelect/tr_MapBaceC_00
    {0x5048F9DA4B7FC306ULL, false, 32U, 90U, 13U, true, false},  // CourseSelect/tr_MapBace_00
    {0xEEC6B9DAEB971AB7ULL, false, 64U, 64U, 8U, true, false},   // CourseSelect/tr_StarMarkBg_00
    {0x03C3F5CC77AB0A47ULL, false, 32U, 64U, 10U, true, false},  // CourseSelect/tt_CourseSelectIconBoxB_00
    {0xC8CA88ED89EA9680ULL, false, 32U, 32U, 13U, true, false},  // CourseSelect/tt_LuijiB_00
    {0x66F1561DE1D7A667ULL, false, 32U, 64U, 9U, true, false},   // CourseSelect/tt_MaruIconAnaB_00
    {0xE4F39E39E37DC4C9ULL, false, 128U, 32U, 9U, true, false},  // CourseSelect/tt_MaruIconBox2_00
    {0x73BDA3E22F71E9D1ULL, false, 32U, 64U, 9U, true, false},   // CourseSelect/tt_MaruIconShadowB_00
    {0xC1CA1F00E4B41CCBULL, false, 16U, 16U, 9U, true, false},   // CourseSelect/tt_SelectWindowF_00
    {0xE620E1106EC73ACBULL, false, 128U, 32U, 12U, true, false}, // CourseSelect/tt_World01_00
    {0xE902249CA126EED4ULL, false, 128U, 32U, 12U, true, false}, // CourseSelect/tt_World02_00
    {0x5A4FA52266CC81B2ULL, false, 128U, 32U, 12U, true, false}, // CourseSelect/tt_World03_00
    {0x4AFC0B48DB1DC042ULL, false, 128U, 32U, 12U, true, false}, // CourseSelect/tt_World04_00
    {0xA122DAFF96A3AB0FULL, false, 128U, 32U, 12U, true, false}, // CourseSelect/tt_World05_00
    {0xEF700402646F5B88ULL, false, 128U, 32U, 12U, true, false}, // CourseSelect/tt_World06_00
    {0xBD97420237005D12ULL, false, 128U, 32U, 12U, true, false}, // CourseSelect/tt_WorldFlower_00
    {0x391AAF6DFE88CC2BULL, false, 128U, 32U, 12U, true, false}, // CourseSelect/tt_WorldKinoko_00
    {0x31E522770432EE2CULL, false, 128U, 32U, 12U, true, false}, // CourseSelect/tt_WorldStar_00
    {0x7B41EA6F6D130305ULL, false, 16U, 16U, 9U, true, false},   // CourseSelectParts/ft_CourseBaseCircle_00
    {0xCF4D97A5D33AF448ULL, false, 16U, 16U, 9U, true, false},   // CourseSelectParts/ft_CourseBaseSquare_00
    {0x6B50A23B47BFD974ULL, false, 16U, 16U, 13U, true, false},  // CourseSelectParts/ft_CourseIconCastle_00
    {0x999C26AE0A79CB96ULL, false, 16U, 16U, 13U, true, false},  // CourseSelectParts/ft_CourseIconKoopa_00
    {0xB69AB1E97E5E5C7BULL, false, 16U, 16U, 4U, true, false},   // CourseSelectParts/ft_CourseIconLuigi_00
    {0xFCAD89995B69E6BAULL, false, 16U, 16U, 4U, true, false},   // CourseSelectParts/ft_CourseIconMario_00
    {0x2BDD993A6700B2E0ULL, false, 16U, 16U, 13U, true, false},  // CourseSelectParts/ft_CourseIconTower_00
    {0x0AB23EED392FAB05ULL, false, 32U, 32U, 8U, true, false},   // MapSceneTop/ft_BestCoinBase_00
    {0x905D3CD9FCD07C56ULL, false, 32U, 32U, 13U, true, false},  // MapSceneTop/ft_MoonCoinGet_00
    {0x4135CB16555A784CULL, false, 32U, 32U, 13U, true, false},  // MapSceneTop/ft_MoonCoinGet_01
    {0x462C4C70C1341167ULL, false, 32U, 32U, 13U, true, false},  // MapSceneTop/ft_StarCoinGet_00
    {0xE4D667D82868DA26ULL, false, 32U, 32U, 13U, true, false},  // MapSceneTop/ft_StarCoinGet_01
    {0x9062351EA1CD78FCULL, false, 32U, 32U, 9U, true, false},   // MapSceneTop/ft_StarCoinNo_00
    {0x6EAC87DED8D89594ULL, false, 40U, 40U, 9U, true, false},   // MapSceneTop/ft_StockItemBase_00
    {0xE62AE095D18FD88AULL, false, 64U, 116U, 9U, true, false},  // MapCursorTop/ft_YajirushiL_00
    {0x05C421A2F0A97C0AULL, false, 64U, 116U, 9U, true, false},  // MapCursorTop/ft_YajirushiR_00
    {0x22C35C47FEED16E2ULL, false, 64U, 48U, 10U, true, false},  // TotalCoin/ht_CoinMesWindow_00
    {0x6ECA15151C46816EULL, false, 16U, 48U, 10U, true, false},  // TotalCoin/ht_CoinMesWindow_01
    {0x839D5D4C17E6FBCDULL, false, 174U, 38U, 8U, true, false},  // TotalCoin/ht_TotalCoinLight_00
    {0xBB3A82284C71BB1AULL, false, 32U, 32U, 9U, true, false},   // PlaySceneTop/ft_CoinX2_00
    {0xA39CA11600C29421ULL, false, 32U, 32U, 13U, true, false},  // PlaySceneTop/ft_TailMeterP_00
    {0xFA4C15708FECA1A7ULL, false, 16U, 16U, 9U, true, false},   // PlaySceneTop/ft_TailMeterTriangle_00
    {0x69D97DB14D60E077ULL, false, 64U, 64U, 4U, true, false},   // StockIcon/ft_Star_00
    {0xCB0F2F5CE4FD726FULL, false, 32U, 32U, 10U, true, false},  // StockIcon/ht_ItemWindowLD_00
    {0x6BFDA503397861EAULL, false, 32U, 32U, 10U, true, false},  // StockIcon/ht_ItemWindowLD_01
    {0x58674CF99307E8DCULL, false, 32U, 32U, 10U, true, false},  // StockIcon/ht_ItemWindowLT_00
    {0x12137901D3278079ULL, false, 32U, 32U, 10U, true, false},  // StockIcon/ht_ItemWindowLT_01
    {0xDBA588AC21E5C6B4ULL, false, 64U, 64U, 4U, true, false},   // StockIcon/tt_FireFlower_00
    {0x57870C5516F1607CULL, false, 64U, 64U, 13U, true, false},  // StockIcon/tt_GoldenFlower_00
    {0x11CF4D0360BDE0C6ULL, false, 64U, 64U, 4U, true, false},   // StockIcon/tt_Kinoko_00
    {0x2F634EAE5BFAC642ULL, false, 64U, 64U, 4U, true, false},   // StockIcon/tt_Konoha_00
    {0xBCE8AE39BD7339C3ULL, false, 64U, 64U, 4U, true, false},   // StockIcon/tt_MameKinoko_00
    {0x871F4225BE3BAD30ULL, false, 64U, 64U, 9U, true, false},   // StockIcon/tt_StockW_LU_00
    {0x8BC9EDFD590CC822ULL, false, 40U, 40U, 4U, true, false},   // StarCoin_00/km_MoonCoin40_00
    {0x07292AF0EF6CF9B5ULL, false, 40U, 40U, 4U, true, false},   // StarCoin_00/km_StarCoin40_00
    {0x8ED99A3E06926546ULL, false, 64U, 64U, 9U, true, false},   // StarCoin_00/tt_StarCoinLight_00
    // --- 29 Non-blocking World 1 Map 3D terrain & core map objects ---
    {0xDF07D12F797D88C0ULL, false, 128U, 128U, 12U, false, false},// CS_W1:CometDust
    {0x99D0622C4177C78FULL, false, 16U, 16U, 13U, false, false},  // CS_W1:courseOBJ
    {0x6B7A7714C6DFD3A5ULL, false, 64U, 128U, 13U, false, false}, // CS_W1:W1RoadUra
    {0x21E05BAA9AC2F50CULL, false, 256U, 64U, 13U, false, false}, // CS_W1:W1_Background
    {0xC716B98C281CC97AULL, false, 16U, 16U, 13U, false, false},  // CS_W1:W1_Cloud
    {0x4DFEBF8A0FA37C3DULL, false, 128U, 32U, 13U, false, false}, // CS_W1:W1_Cloud02
    {0x92E6954271B0F7C1ULL, false, 8U, 8U, 13U, false, false},    // CS_W1:W1_dummy
    {0xCAFC3FEA4654D93FULL, false, 128U, 64U, 13U, false, false}, // CS_W1:W1_Flower
    {0x991CB3C8691C1B1FULL, false, 64U, 128U, 12U, false, false}, // CS_W1:W1_Gake01
    {0x1E5B356F2C0ACC88ULL, false, 64U, 64U, 12U, false, false},  // CS_W1:W1_Grass01
    {0xEB526CA487BDEB16ULL, false, 128U, 64U, 13U, false, false}, // CS_W1:W1_Grass01Edge
    {0x6FBD9633CF157FF8ULL, false, 32U, 16U, 13U, false, false},  // CS_W1:W1_Grass01Edge_back
    {0xF849810BD90D3DE0ULL, false, 256U, 128U, 12U, false, false},// CS_W1:W1_Kinoko01
    {0x9D1396B64CF3456CULL, false, 256U, 128U, 12U, false, false},// CS_W1:W1_Mountain02
    {0x5CCD1741E5B78F7EULL, false, 64U, 32U, 12U, false, false},  // CS_W1:W1_Mountain_back
    {0x1BF80B141AE7CC48ULL, false, 64U, 128U, 13U, false, false}, // CS_W1:W1_Road
    {0x797CF4900D50A193ULL, false, 32U, 32U, 12U, false, false},  // CS_W1:W1_Saku01
    {0x24C7724BEDB44DE5ULL, false, 64U, 64U, 12U, false, false},  // CS_W1:W1_Sand01
    {0x73B72C94B6621A90ULL, false, 32U, 64U, 13U, false, false},  // CS_W1:W1_Tree01
    {0x08BF567C3B334A9BULL, false, 64U, 32U, 13U, false, false},  // CS_W1:W1_WaterEdge01
    {0x0DC29D9989923D95ULL, false, 32U, 128U, 12U, false, false}, // CS_W1:W2Sky
    {0xCAD51E1C60D3C080ULL, false, 16U, 16U, 12U, false, false},  // CS_W1:water_nm01_WaterSpc001
    {0x51DF63186B024637ULL, false, 32U, 32U, 12U, false, false},  // cobCourse:CO_CourseColor
    {0x7E5CF977F54CD6ECULL, false, 32U, 16U, 12U, false, false},  // cobCourse:texCourseRim
    {0x5DB0663E4667FB9DULL, false, 32U, 128U, 12U, false, false}, // cobCastle:Castle01
    {0xDA9BCD097D5B0E6EULL, false, 32U, 64U, 12U, false, false},  // cobTower:Tower01
    {0x5060A3485D79257CULL, false, 64U, 256U, 12U, false, false}, // cobPeachCastle:PeachCastle
    {0x10CD286A1D242379ULL, false, 64U, 64U, 12U, false, false},  // cobDokan:obj_dokan.0
    {0x7035E96610D5FBD8ULL, false, 64U, 64U, 13U, false, false},  // cobShadow:shadow
}};

[[nodiscard]] constexpr bool ValidateNsmb2BootPrewarmTextures() noexcept {
    size_t blockingCount = 0U;
    bool sawNonBlocking = false;
    for (size_t i = 0U; i < kNsmb2BootPrewarmTextures.size(); ++i) {
        const auto& s = kNsmb2BootPrewarmTextures[i];
        if (s.Hash == 0ULL || s.Width == 0U || s.Height == 0U || s.NativeFormat > 13U) {
            return false;
        }
        if (s.Blocking) {
            if (sawNonBlocking) {
                return false;
            }
            ++blockingCount;
        } else {
            sawNonBlocking = true;
        }
        for (size_t j = 0U; j < i; ++j) {
            if (kNsmb2BootPrewarmTextures[j].Hash == s.Hash &&
                kNsmb2BootPrewarmTextures[j].UseNewHash == s.UseNewHash) {
                return false;
            }
        }
    }
    return blockingCount <= 64U && kNsmb2BootPrewarmTextures.size() <= 160U;
}

static_assert(ValidateNsmb2BootPrewarmTextures(),
              "kNsmb2BootPrewarmTextures must be valid, unique, blocking-first (<=64), and <=160 total");

inline constexpr std::array<StarboardCtr::TitleDefaultConfigFile, 8U> kNsmb2DefaultConfigFiles{{
    {"post_tune", kNsmb2DefaultPostTune},
    {"fxaa", "1\n"},
    {"deko3d_aniso", "8\n"},
    {"hd_texture_max_dim", "2048\n"},
    {"deko3d_early_submit", "40\n"},
    {"post_grade", "1\n"},
    {"post_ao", "0\n"},
    {"post_bloom", "0\n"},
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
    // Deep backdrop scrim (alpha 212) keeps paused gameplay calm behind Settings.
    h.MenuTheme.Dim = StarboardCtr::PackRgba32(16, 10, 6, 212);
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
    h.MenuTheme.UseGameOverlayTitleFont = true;
    h.MenuTheme.PreferGameBodyFont = false;
    h.MenuTheme.BoldGameBodyFont = false;
    h.MenuTheme.TitleDropShadow = true;

    h.SelectProfile = &SelectProfile;
    h.InstallGraphicsDefaults = &Nsmb2InstallGraphicsDefaultsOutOfLine;
    h.BuildVirtualRomFsFiles = &BuildNsmb2VirtualRomFsAndSubTileRules;
    h.PlanBootRomFsWarmRanges = &PlanNsmb2BootRomFsWarm;
    h.EnableRightEyeSkip = false;
    h.EnableWidescreenFrustum = false;
    h.Native60Hz = true;
    h.UseNw4cViewMatrixUniforms = false;
    h.ShowMiiSettings = true;
    h.ShowDistanceFogSetting = false;
    h.ShowMotionSettings = false;
    // 2.5D scenes are ~71% alpha-blended sprite/tile layers where a depth
    // prepass costs extra GPU/CPU overhead without overdraw savings.
    h.DefaultDepthPrepassOff = true;
    // Crisp NSMB2 grade ships without bloom haze or sprite-layer depth AO;
    // Settings > Reset restores those defaults cleanly.
    h.DefaultPostBloomOff = true;
    h.DefaultPostAoOff = true;
    h.UpscaleUnmipmappedWorldTextures = true;
    h.GpuScaleForceWorldTextures = true;
    h.GpuScaleForceLargeUnreplaced2d = true;
    // Precompiled shader pack already covers NSMB2's generic vertex shaders;
    // disabling runtime VS boolean specialization (0x40) eliminates all live
    // UAM compiles and allocator-lock hitches during play.
    h.EnableRuntimeVertexBoolSpec = false;
    // Enable Tegra X1 GM20B hardware 2x MSAA (docked & handheld) on primary
    // top-screen 3D render targets for guaranteed locked 60.0 FPS everywhere on
    // real Switch hardware (4x/8x MSAA remain 1-click selectable in Settings ->
    // Display -> Graphics). With msaa_edgeaa=0, cas=0.0, casfar=0.0, post_ao=0,
    // and post_bloom=0, fused 2x MSAA runs the 9-GPR scanout_resolve_grade_msaa
    // fast path while preserving Maxwell Z24S8 CBC compression and HW ZCULL.
    h.DefaultDeko3dMsaa = 2U;
    h.InitialDockedDrsScale = 3.0F;
    h.DefaultConfigFiles = kNsmb2DefaultConfigFiles;
    h.DefaultTriggersAsShoulders = false;
    h.ButtonMapActionLabels = kNsmb2NsmbudButtonMapLabels;

    // 97 bit-exact Nintendo Switch HD Rumble DSP rules + 2 hurry-up music hashes.
    h.DspHaptics = kNsmb2DspHaptics;
    h.IsGameplayHapticsSuppressed = &IsNsmb2GameplayHapticsSuppressed;
    h.DspMusicWaveHashes = kNsmb2DspMusicWaveHashes;
    h.BootPrewarmTextures = kNsmb2BootPrewarmTextures;

    h.Settings = MakeNsmb2SettingsProvider();
    h.Cheats = MakeNsmb2CheatsProvider();
    h.NativeOverlay = MakeNsmb2NativeOverlayProvider();
    h.CutsceneSkip = MakeNsmb2CutsceneSkipProvider();
    h.CutsceneSkip.HiddenUntilPressed = true;
    h.CutsceneSkip.AccentRgba32 = StarboardCtr::kCutsceneSkipAccentWarmGold;
    StarboardCtr::SetTitleHooks(h);
    // Seed captured NSMB2 PICA fragment states into shadercache/ BEFORE
    // RunSwitchShaderPrecompileIfNeeded() scans the directory so recipe=9
    // precompiles Title, File Select, World Map, and Course Entry UI shaders
    // ahead of time.
    Nsmb2SeedExtraFragmentStatesOnSwitch();
}

} // namespace StarboardTitle
