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
// Single-screen UI architecture (original 3DS menus + clean NSMBUD Course HUD):
//   - Title Mode Select (Solo / Co-op / Options), Mode Select, File Select,
//     Options, Pause, and Dialogs all render NSMB2's REAL 3DS layouts cleanly
//     via AutoModal (zero custom floating pills, zero greyed-out Title Screen,
//     zero black 4:3 rectangle over Peach's Castle opening cutscene).
//   - World Map: crisp native CourseSelect_00 overview strip in bottom-center
//     with docked (-) corner badge + full native 3DS CourseSelect_00 world graph
//     on Minus (-).
//   - In-Course HUD (1P & 2P Co-op compatible):
//       Top-Left column:  (1) Lives, (2) 3 Bigger/Tighter Star Coins, (3) Coins
//       Top-Right row:    Score immediately left of Timer
//       Bottom-Left:      Silky-smooth SDF Reserve Item medallion + [-] badge
//                         (matching SM3DL) with P-Meter cleanly to its right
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
// on the upper screen; VerticalBias = 0.72F sits right under the lifted PAUSE banner.
inline constexpr Sm3dl::Renderer::UiOverlayLayoutSpec kNsmb2PauseMenuLayout = {
    Sm3dl::Renderer::UiOverlayAnchor::Center, 0.48F, 0.025F, 0.020F, 0.00F, true, 0.72F, 0.0F};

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
    "Select (- Reserve Item / Map)",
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
    // physical ZL maps cleanly to Ground Pound / Crouch (in-course kSeadBtnDown)
    // and World Prev (World Map kSeadBtnL), Minus (-) drops the Reserve Item,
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
        r.TargetX = 12.0F;
        r.TargetY = 55.0F;
        r.Scale = 0.57F;
        r.WideSide = -1.0F;
        r.RequireLowerHudPresent = true;
        r.LowerHudGraceFrames = 4U;
        r.SuppressDuringWideOverlay = false;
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
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // Region 2: In-Course bottom-left P-Meter (PlayScenePMeterTop_00),
    // placed cleanly to the right of the Bottom-Left Reserve Item medallion
    // (Reserve right edge X=49.0u -> P-Meter X=[58.0..136.1], Y=[196.6..217.1],
    // zero overlap with Reserve Item or Bottom-Left FPS pill at 720p & 1080p).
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
        r.TargetX = 58.0F;
        r.TargetY = 212.0F;
        r.Scale = 0.64F;
        r.WideSide = -1.0F;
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
        r.ExcludeUpperProbeMask = (1U << 0U);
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
        r.ExcludeUpperProbeMask = (1U << 0U);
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
        r.ExcludeUpperProbeMask = (1U << 0U);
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
    // Region 10: Suppress Course Coins during PauseTop_00.
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 2.0F;
        r.SrcTop = 3.0F;
        r.SrcRight = 106.0F;
        r.SrcBottom = 34.0F;
        r.MaxDrawWidth = 104.0F;
        r.MaxDrawHeight = 32.0F;
        r.Action = Sm3dlNativeGame::UpperHudAction::Suppress;
        r.RequireUpperProbeMask = (1U << 0U);
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }
    // Region 11: Suppress Course Timer during PauseTop_00.
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 320.0F;
        r.SrcTop = 2.0F;
        r.SrcRight = 400.0F;
        r.SrcBottom = 36.0F;
        r.MaxDrawWidth = 80.0F;
        r.MaxDrawHeight = 34.0F;
        r.Action = Sm3dlNativeGame::UpperHudAction::Suppress;
        r.RequireUpperProbeMask = (1U << 0U);
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }
    // Region 12: Suppress Course P-Meter during PauseTop_00.
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 4.0F;
        r.SrcTop = 210.0F;
        r.SrcRight = 140.0F;
        r.SrcBottom = 250.0F;
        r.MaxDrawWidth = 136.0F;
        r.MaxDrawHeight = 38.0F;
        r.Action = Sm3dlNativeGame::UpperHudAction::Suppress;
        r.RequireUpperProbeMask = (1U << 0U);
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
        r.TargetX = 12.0F;
        r.TargetY = 55.0F;
        r.Scale = 0.57F;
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
        r.SuppressDuringWideOverlay = false;
        r.HideWithHud = true;
        p.AddUpperHudRegion(r);
    }

    // =========================================================================
    // LOWER-SCREEN GAMEPLAY HUD REGIONS (native 320x240 -> Polished NSMBUD HUD)
    //   Top-Left vertical stack (1P & 2P Co-op compatible!):
    //     Row 1 (y=7.0):  Lives (Region 2, 1P Mario or 2P Mario+Luigi)
    //     Row 2 (y=40.5): 3 Bigger, Tighter Star Coins (1P Regions 5..7 / 2P overlay)
    //     Row 3 (y=55.0): Coins (UpperHudRegion 0)
    //   Top-Right horizontal row:
    //     Score (1P Region 0 / 2P Region 1) + Timer (UpperHudRegion 1)
    //   Bottom-Left:
    //     Silky-smooth SDF Reserve Item medallion (sprite-only P_Item_00 via
    //     1P Region 3 / 2P Region 4, zero rough 32x32 box edges!) + [-] badge
    //     (consistent with SM3DL), with P-Meter cleanly to its right.
    //   Note: YieldToUpperUi is false on all Course LowerHudRegions so COURSE CLEAR!
    //   celebration sparkles never strobe the HUD; wipes/pause hide HUD cleanly
    //   via LowerHudSuppressOnFullscreenFade + CutsceneClean/Pause HideHud.
    // =========================================================================
    p.LowerHudMinLowerDraws = 4U;
    p.LowerHudRequiresUpper3dScene = true;
    p.LowerHudSuppressOnFullscreenFade = true;
    p.LowerHudSuppressOnLowerDimOverlay = true;

    // Region 0: 1P In-Course Score digits (PlaySceneInfoMeter_00 T_ScoreNumber_00
    // [31..165, 169..197]) -> Top-Right left of Timer + 1P HUD presence anchor.
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 26.0F;
        r.SrcTop = 166.0F;
        r.SrcRight = 172.0F;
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
        r.YieldToUpperUi = false;
        r.YieldGroup = 0U;
        r.CountsForHudPresence = true;
        p.AddLowerHudRegion(r);
    }

    // Region 1: 2P In-Course Score digits (PlaySceneInfoMeter_2P_00 T_ScoreNumber_00
    // [98..222, 171.2..194.8], MinRight=176 distinguishes 2P cleanly from 1P) ->
    // Top-Right left of Timer + 2P HUD presence anchor.
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 92.0F;
        r.SrcTop = 166.0F;
        r.SrcRight = 228.0F;
        r.SrcBottom = 200.0F;
        r.MinRight = 176.0F;
        r.MinDrawWidth = 10.0F;
        r.MaxDrawWidth = 140.0F;
        r.MinDrawHeight = 14.0F;
        r.MaxDrawHeight = 32.0F;
        r.AnchorX = 98.0F;
        r.AnchorY = 169.0F;
        r.AnchorToMeasuredLeft = true;
        r.TargetX = 245.0F;
        r.TargetY = 7.0F;
        r.Scale = 0.66F;
        r.WideSide = 1.0F;
        r.YieldToUpperUi = false;
        r.YieldGroup = 0U;
        r.CountsForHudPresence = true;
        p.AddLowerHudRegion(r);
    }

    // Region 2: In-course Lives Counter (1P PlaySceneInfoMeter_00 & 2P
    // PlaySceneInfoMeter_2P_00) -> Top-Left Row 1!
    // AlignXWhenRegionMask = (1 << 1) shifts 2P P_MarioA (x=192) right by +16.5
    // so both 1P and 2P Mario icons land flush at X=12.0.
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
        r.AlignXWhenRegionMask = (1U << 1U);
        r.AbsentTargetX = 12.0F;
        r.Scale = 0.66F;
        r.WideSide = -1.0F;
        r.YieldToUpperUi = false;
        r.YieldGroup = 0U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        p.AddLowerHudRegion(r);
    }

    // Region 3: 1P / Coin Rush Reserve Item SPRITE ONLY (StockIcon_00 P_Item_00 &
    // P_ItemS_00, 72x72 with 64x64 item texture; excludes rough 116x116 W_Item_00
    // and 111x111 W_SelectItemS_00!). Centered dead-on inside our silky-smooth
    // Bottom-Left SDF medallion at (32.0, 202.0) above the FPS pill (SM3DL parity).
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 204.0F;
        r.SrcTop = 104.0F;
        r.SrcRight = 294.0F;
        r.SrcBottom = 210.0F;
        r.MinDrawWidth = 56.0F;
        r.MaxDrawWidth = 84.0F;
        r.MinDrawHeight = 56.0F;
        r.MaxDrawHeight = 84.0F;
        r.RequiredTextureWidth = 64U;
        r.RequiredTextureHeight = 64U;
        r.AnchorX = 247.1F;
        r.AnchorY = 145.5F;
        r.TargetX = 32.0F;
        r.TargetY = 202.0F;
        r.Scale = 0.34F;
        r.WideSide = -1.0F;
        r.YieldToUpperUi = false;
        r.YieldGroup = 0U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        r.RequireMatchedRegionMask = (1U << 0U);
        p.AddLowerHudRegion(r);
    }

    // Region 4: 2P Reserve Item SPRITE ONLY (StockIcon_00 at 0.70x -> 50.4x50.4
    // with 64x64 item texture; excludes 81.2x81.2 W_Item_00 and 77.7x77.7 shadow!).
    // Scale 0.486 (= 0.34 / 0.70) matches 1P Reserve Item size pixel-identically
    // inside the Bottom-Left SDF medallion at (32.0, 202.0).
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 242.0F;
        r.SrcTop = 112.0F;
        r.SrcRight = 310.0F;
        r.SrcBottom = 180.0F;
        r.MinDrawWidth = 38.0F;
        r.MaxDrawWidth = 62.0F;
        r.MinDrawHeight = 38.0F;
        r.MaxDrawHeight = 62.0F;
        r.RequiredTextureWidth = 64U;
        r.RequiredTextureHeight = 64U;
        r.AnchorX = 275.4F;
        r.AnchorY = 143.6F;
        r.TargetX = 32.0F;
        r.TargetY = 202.0F;
        r.Scale = 0.486F;
        r.WideSide = -1.0F;
        r.YieldToUpperUi = false;
        r.YieldGroup = 0U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        r.RequireMatchedRegionMask = (1U << 1U);
        p.AddLowerHudRegion(r);
    }

    // Regions 5, 6, 7: 1P 3 Star/Moon Coins -> BIGGER (Scale 0.56 -> 22.4u = 101px
    // at 1080p) and TIGHTER (23.6u center-to-center = 1.2u snug gap!) directly
    // beneath Lives in Top-Left Row 2! (2P Star Coins render at identical slots in
    // DrawCourseHud using NSMB2's native km_StarCoin40_00.bclim.)
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 18.0F;
        r.SrcTop = 90.0F;
        r.SrcRight = 72.0F;
        r.SrcBottom = 154.0F;
        r.MinDrawWidth = 36.0F;
        r.MaxDrawWidth = 54.0F;
        r.MinDrawHeight = 36.0F;
        r.MaxDrawHeight = 54.0F;
        r.AnchorX = 45.0F;
        r.AnchorY = 119.0F;
        r.TargetX = 23.2F;
        r.TargetY = 40.5F;
        r.Scale = 0.56F;
        r.WideSide = -1.0F;
        r.YieldToUpperUi = false;
        r.YieldGroup = 0U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        r.RequireMatchedRegionMask = (1U << 0U);
        p.AddLowerHudRegion(r);
    }
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 72.0F;
        r.SrcTop = 90.0F;
        r.SrcRight = 122.0F;
        r.SrcBottom = 154.0F;
        r.MinDrawWidth = 36.0F;
        r.MaxDrawWidth = 54.0F;
        r.MinDrawHeight = 36.0F;
        r.MaxDrawHeight = 54.0F;
        r.AnchorX = 96.0F;
        r.AnchorY = 119.0F;
        r.TargetX = 46.8F;
        r.TargetY = 40.5F;
        r.Scale = 0.56F;
        r.WideSide = -1.0F;
        r.YieldToUpperUi = false;
        r.YieldGroup = 0U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        r.RequireMatchedRegionMask = (1U << 0U);
        p.AddLowerHudRegion(r);
    }
    {
        CtrTitleProfile::LowerHudRegion r{};
        r.SrcLeft = 122.0F;
        r.SrcTop = 90.0F;
        r.SrcRight = 176.0F;
        r.SrcBottom = 154.0F;
        r.MinDrawWidth = 36.0F;
        r.MaxDrawWidth = 54.0F;
        r.MinDrawHeight = 36.0F;
        r.MaxDrawHeight = 54.0F;
        r.AnchorX = 147.0F;
        r.AnchorY = 119.0F;
        r.TargetX = 70.4F;
        r.TargetY = 40.5F;
        r.Scale = 0.56F;
        r.WideSide = -1.0F;
        r.YieldToUpperUi = false;
        r.YieldGroup = 0U;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        r.RequireMatchedRegionMask = (1U << 0U);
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

    // Rule 0: Suppress blank / striped / black-fade bottom screens with
    // EnterStreak = 6U to bridge the 4-frame blank gap between TitleModeSelect
    // closing and FileSelect opening (preventing Co-op Play blink). OpeningDemo,
    // Boot, CourseIn, and Title attract cutscenes are suppressed on Frame 1 by
    // Nsmb2OverlayMode::CutsceneClean.
    {
        CtrTitleProfile::LowerScreenAutoModeRule suppress{};
        suppress.Action = LowerScreenAutoAction::SuppressOverlay;
        suppress.MinTexturedDraws = 0U;
        suppress.MaxTexturedDraws = 3U;
        suppress.RequireNoLowerHudMatch = true;
        suppress.EnterStreak = 6U;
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
        titleMenu.ExitStreak = 2U;
        p.AddLowerAutoModeRule(titleMenu);
    }

    // Rule 5: Other original 3DS interactive menus (FileSelect_00, Option_00,
    // MarioSelect_00, Shop, Coin Rush) -> bright undimmed lower card below logo.
    // EnterStreak=4U > Rule 2 (2U) so CommonWindowA scale-in/scale-out frames on
    // cold boot never flash uncropped 0.42H before Rule 2 takes over!
    {
        CtrTitleProfile::LowerScreenAutoModeRule modal{};
        modal.Action = LowerScreenAutoAction::AutoModal;
        modal.MinTexturedDraws = 14U;
        modal.MaxTexturedDraws = 0xFFFFFFFFU;
        modal.RequireNoLowerHudMatch = true;
        modal.ModalLayout = kNsmb2InteractiveMenuLayout;
        modal.EnterStreak = 4U;
        modal.ExitStreak = 2U;
        p.AddLowerAutoModeRule(modal);
    }

    return p;
}

inline constexpr std::array<StarboardCtr::TitleDefaultConfigFile, 1U> kNsmb2DefaultConfigFiles{{
    {"fxaa", "0\n"},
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
    h.MenuTheme.UseGameOverlayTitleFont = true;
    h.MenuTheme.PreferGameBodyFont = false;
    h.MenuTheme.BoldGameBodyFont = false;
    h.MenuTheme.TitleDropShadow = true;

    h.SelectProfile = &SelectProfile;
    h.InstallGraphicsDefaults = &Nsmb2InstallGraphicsDefaultsOutOfLine;
    h.BuildVirtualRomFsFiles = &BuildNsmb2VirtualRomFsAndSubTileRules;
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
    h.GpuScaleForceWorldTextures = true;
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
    h.CutsceneSkip.HiddenUntilPressed = true;
    h.CutsceneSkip.AccentRgba32 = StarboardCtr::kCutsceneSkipAccentWarmGold;
    StarboardCtr::SetTitleHooks(h);
}

} // namespace StarboardTitle
