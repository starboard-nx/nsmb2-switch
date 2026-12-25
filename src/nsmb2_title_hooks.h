#pragma once

#include "ctr_title_profile.h"
#include "nsmb2_build_signatures.h"
#include "nsmb2_hooks_entry.h"
#include "starboard_title_hooks.h"

#include <optional>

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
// Bringup notes:
// - Native 60 Hz title (Native60Hz = true, default config fps60 = 0).
// - Full 16:9 widescreen (WidescreenUpperScreen = true) via padded 256x416
//   top-screen widening and 1/wideFactor projection scaling for both 3D
//   perspective (World Map) and 2.5D depth-tested orthographic courses.
// - All UpperHudRegion, LowerHudRegion, and LowerScreenAutoModeRule bounds
//   below are derived directly from the Day-1 84-.bclyt inventory across all
//   60 /Layout/*.arc darc archives (38 top, 46 bottom) and cross-checked for
//   zero collisions between in-course gameplay, World Map, Title, File Select,
//   Pause, and Coin Rush layouts.
// - Game fonts live as standalone uncompressed .bcfnt files under /Font/
//   (MarioFont32.bcfnt, MessageFont20.bcfnt, MessageFont14.bcfnt,
//   RP_PictureFont.bcfnt) rather than a Yaz0 SARC archive; GameFontArchive
//   stays empty and Title/Text/SmallFontName point directly at RomFS paths.
// - Shaders: 6 /Shader/*.shbin + nwgfx_DefaultShader.bcsdr +
//   primitive_renderer_ctr.bsm + 4 embedded DVLB in code.bin (all scanned by
//   starboard-ctr's shader precompiler).
// - ExtData ID: 0x00000000000007AF (EU); verify Coin Rush DLC / StreetPass
//   services (cecd:u, boss:U, nwm::UDS, nim:aoc, am:app) stub cleanly at boot.
// Title mode-select card: Center anchor, 30% of window height, bottom-biased
// (VerticalBias 0.90 -> top = 0.032H + 0.636H * 0.90 = 0.6044H) so it sits
// between the 3D logo and the copyright bar; footer legend hidden.
inline constexpr Sm3dl::Renderer::UiOverlayLayoutSpec kNsmb2TitleMenuLayout = {
    Sm3dl::Renderer::UiOverlayAnchor::Center, 0.30F, 0.025F, 0.020F, 0.58F, true, 0.90F, 0.0F};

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
    p.BottomScreenAutoHideAfterBoot = true;
    // Title screen bottom uses BgGrassland_00 (2 draws) and WaitParts_00 uses
    // 10 draws; interactive boot menus (PlayerSelect=29, MarioSelect=32,
    // FileSelect=61) all exceed 14 draws so the title demo stays unobstructed.
    p.BottomScreenOverlayMinBootDraws = 14U;
    p.BottomScreenOverlayBootEnterFrames = 8U;
    p.OverlayBaseTabLabel = "Course / Map";
    // Boot phase (Title mode select, File/Mario/Player select, Options: every
    // bottom menu shown over the 3D title logo before the first course) uses the
    // compact below-logo card; ResolveActiveOverlayLayout() returns this layout
    // unconditionally until gameplay starts, so it must never cover the logo.
    p.OverlayBootLayout = kNsmb2TitleMenuLayout;
    // Post-boot interactive menus (Shop, Coin Rush, number select) keep the
    // larger centered in-course modal.
    p.OverlayBaseLayout = {UiOverlayAnchor::Center, 0.54F, 0.025F, 0.020F, 0.58F, false, 0.62F, 0.0F};
    p.OverlayStartOpensModal = false;
    p.OverlayStyledModalChrome = true;
    p.OverlayModalDarkRim = true;
    p.OverlayHideTouchCursorHint = true;
    p.OverlayDisableVirtualCursor = true;
    p.ZlZrAsShoulders = true;
    p.ForegroundSpinSlices = 8U;

    // Compact bottom-right corner card crop covering the World Map upper
    // course-overview ribbon (CourseSelect_00 P_MapBaceL/C/R: [9..311.5, -2..88]).
    // 304x88 (3.45:1) at 0.095 height fraction lands at ~18.5% screen width on 16:9.
    p.CornerMinimap = {8U, 0U, 312U, 88U, 0.095F, true, false, 12U, true};

    // -------------------------------------------------------------------------
    // Upper-screen HUD regions (native 400x240, verified from /Layout/*.arc)
    // -------------------------------------------------------------------------
    // 0. Course top-left Coins + Coin Rush 4-digit + x2 Gold Flower badge +
    //    coin-collect starburst (PlaySceneTop1P_00: N_EffectPos [3..23, 3..33],
    //    T_CoinSuuji [4..74, 6..31], T_Coin4Suuji / T_Coin2P [4..104, 6..32],
    //    P_X2 [89.2..102.8, 11.2..25.3]). Expanded bounds capture the coin
    //    collect starburst effect so it sparkles on the relocated Coin icon
    //    rather than overlapping lifted Lives/Score and triggering YieldToUpperUi.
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
        r.TargetX = 9.0F;
        r.TargetY = 39.5F;
        r.Scale = 0.58F;
        r.WideSide = -1.0F;
        r.RequireLowerHudPresent = true;
        r.LowerHudGraceFrames = 4U;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }
    // 1. Course top-right Timer (PlaySceneTop1P_00: N_TimerAll [326..396, 7..31],
    //    T_TimerSuuji / S [327..395, 7..32]).
    {
        CtrTitleProfile::UpperHudRegion r{};
        r.SrcLeft = 320.0F;
        r.SrcTop = 2.0F;
        r.SrcRight = 400.0F;
        r.SrcBottom = 36.0F;
        r.MaxDrawWidth = 80.0F;
        r.MaxDrawHeight = 34.0F;
        r.AnchorX = 397.0F;
        r.AnchorY = 7.0F;
        r.TargetX = 392.0F;
        r.TargetY = 6.0F;
        r.Scale = 0.58F;
        r.WideSide = 1.0F;
        r.RequireLowerHudPresent = true;
        r.LowerHudGraceFrames = 4U;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }
    // 2. Course bottom-left P-Meter (PlayScenePMeterTop_00: N_TailMeter
    //    [8..136, 218..242], P_TMeterTri1..6 [8..104, 222..239],
    //    P_TMeterP / S [98..130, 214..247], T_TMeterP [104..124, 220..240]).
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
        r.TargetX = 10.0F;
        r.TargetY = 234.0F;
        r.Scale = 0.60F;
        r.WideSide = -1.0F;
        r.RequireLowerHudPresent = true;
        r.LowerHudGraceFrames = 4U;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }
    // 3. World Map top-left Course Name, Best Coin & 3 Star/Moon Coins
    //    (MapSceneTop_00: T_CourseNum [9..133.8, 4.4..28.6], P_BCBase/T_BestCoin
    //    [6..64, 22..54], P_StCoinA/B/C [1..81, 44..76]). Min 18x18 excludes
    //    16x16 CoinRushMiiListBGTop corner dots.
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
        r.TargetX = 10.0F;
        r.TargetY = 6.0F;
        r.Scale = 0.58F;
        r.WideSide = -1.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }
    // 4. World Map top-right Lives & Reserve Item indicator
    //    (MapSceneTop_00: T_Mario / S [286.8..394, 5..57.2],
    //    P_ItemBase [359..399, 25..65], T_Item [367..391, 32..57]).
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
        r.TargetX = 390.0F;
        r.TargetY = 6.0F;
        r.Scale = 0.58F;
        r.WideSide = 1.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }
    // 5. World Map bottom-left Total Star Coins (MapSceneTop_00: P_StCoinIcon
    //    [3..35, 205..237], T_StCoinNum [32..102.4, 210..235]). MaxDrawWidth=96
    //    separates cleanly from 128x32 Title Copyright (Region 9 below);
    //    Min 18x18 excludes 16x16 frame dots and 16x32 CoinRushABtnTop caps.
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
        r.TargetX = 10.0F;
        r.TargetY = 234.0F;
        r.Scale = 0.58F;
        r.WideSide = -1.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }
    // 6. Title / TotalCoin / Coin Rush Result bottom-right Total Coins ribbon
    //    (TitleTop_00 & TotalCoin_00: P_TCoinBase [224..400, 208..240],
    //    P_TCBasePatch [396..404, 210..240], P_TotalCoin [243..278, 204..236],
    //    T_TotalCoin [270..392, 207.5..239]). Stays flush to the right edge.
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
        r.Scale = 0.60F;
        r.WideSide = 1.0F;
        r.OffscreenSlideMargin = 48.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }
    // 7. World Map mid-left navigation arrow (MapCursorTop_00: P_YajirushiL / S
    //    [9.2..34.8, 96.8..144.4], 25.6x46.4).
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
        r.TargetX = 12.0F;
        r.TargetY = 120.0F;
        r.Scale = 0.62F;
        r.WideSide = -1.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }
    // 8. World Map mid-right navigation arrow (MapCursorTop_00: P_YajirushiR / S
    //    [365.2..390.8, 96.8..144.4], 25.6x46.4).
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
        r.TargetX = 388.0F;
        r.TargetY = 120.0F;
        r.Scale = 0.62F;
        r.WideSide = 1.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }
    // 9. Title screen Copyright (TitleTop_00: P_Copylight / P_CopylightS
    //    [6..134, 208..241], 128x32) placed cleanly at bottom-center so it never
    //    overlaps the bottom-left Settings hint badge on Title / File Select.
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
        r.Scale = 0.52F;
        r.WideSide = 0.0F;
        r.SuppressDuringWideOverlay = true;
        p.AddUpperHudRegion(r);
    }

    // -------------------------------------------------------------------------
    // Lower-screen gameplay HUD regions (native 320x240, PlaySceneInfoMeter_00
    // / _2P_00 + StockIcon_00 + StarCoin_00/01) lifted cleanly onto the upper
    // screen in exact NSMBUD single-screen style:
    //   Top-left:   Lives (row 1), 3 Star/Moon Coin slots + coins (row 2),
    //               Coins (row 3)
    //   Top-center: Reserve Item box
    //   Top-right:  Score digits (left of Timer) + Timer
    // Courses render with an orthographic 2.5D camera, so LowerHudRequiresUpper3dScene
    // must be false; Region 0's exact 32x32 StockIcon W_Item_00 / W_SelectItemS_00
    // presence anchor prevents false positives on all menu/map screens.
    // -------------------------------------------------------------------------
    p.LowerHudMinLowerDraws = 4U;
    p.LowerHudRequiresUpper3dScene = false;

    // Region 0: Reserve Item box presence anchor (StockIcon_00 composed at
    // N_ItemSetP_00: 1P [190..306, 89..205], Coin Rush [192..308, 107..223];
    // W_Item_00 splits into two 116x84 32x32 frame halves, W_SelectItemS_00
    // into two 111x79 32x32 halves). Requiring 32x32 texture + >=100x74 draw
    // strictly rejects Mode Select 80x80 8x8 fills and CourseSelect 64x64
    // world shadows while matching every in-course gameplay frame (empty or full).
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
        r.TargetY = 5.0F;
        r.Scale = 0.20F;
        r.WideSide = 0.0F;
        r.YieldToUpperUi = true;
        r.CountsForHudPresence = true;
        p.AddLowerHudRegion(r);
    }
    // Region 1: 1P / Coin Rush Reserve Item center fill (47x47 8x8, 52x52 32x32)
    // and item icon (P_Item_00 72x72 64x64 at [211.1..283.1, 109.5..181.5]; Coin Rush
    // [213.1..285.1, 127.5..199.5]), gated strictly on Region 0 (1P) so 2P icons
    // fall through cleanly to Region 7. Tight interior bounds + >=36x36 size exclude
    // CommonWindowA Pause button caps ([279..301], 22.4x44.8).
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
        r.TargetY = 5.0F;
        r.Scale = 0.20F;
        r.WideSide = 0.0F;
        r.YieldToUpperUi = true;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        r.RequireMatchedRegionMask = (1U << 0U);
        p.AddLowerHudRegion(r);
    }
    // Region 2: In-course Lives Counter (1P PlaySceneInfoMeter_00: P_MarioA [217..245],
    // T_MarioNumber [244.2..317.8]; 2P PlaySceneInfoMeter_2P_00: P_MarioA [192..220],
    // P_LuijiA [216..248], T_MarioNumber [245.0..318.5]) -> NSMBUD top-left directly
    // left of Coins. AlignXWhenRegionMask shifts 2P right by +11.5 so P_MarioA at 192
    // lands flush at X=8.25 while 1P stays pixel-identical at AbsentTargetX=8.0.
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
        r.TargetX = 19.5F;
        r.TargetY = 6.0F;
        r.AlignXWhenRegionMask = (1U << 6U);
        r.AbsentTargetX = 8.0F;
        r.Scale = 0.45F;
        r.WideSide = -1.0F;
        r.YieldToUpperUi = true;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        p.AddLowerHudRegion(r);
    }
    // Region 3: In-course 3 Star/Moon Coins for BOTH 1P and 2P -> NSMBUD
    // top-left Row 2 directly beneath Lives and above Coins:
    //   1P (PlaySceneInfoMeter_00): centers (45,119)/(96,119)/(147,119) -> left edge 25.0
    //   2P (PlaySceneInfoMeter_2P_00): centers (110,118)/(160,118)/(210,118) -> left edge 90.0
    // AlignXWhenRegionMask anchors 2P left edge (90) at TargetX=9.0 while keeping
    // 1P left edge (25) at AbsentTargetX + (25-90)*0.30 = 28.5 - 19.5 = 9.0.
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
        r.TargetX = 9.0F;
        r.TargetY = 23.0F;
        r.AlignXWhenRegionMask = (1U << 6U);
        r.AbsentTargetX = 28.5F;
        r.Scale = 0.30F;
        r.WideSide = -1.0F;
        r.YieldToUpperUi = true;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        p.AddLowerHudRegion(r);
    }
    // Region 4: Coin Rush 1P 3 Star/Moon Coins (PlaySceneInfoMeterCoin1P_00:
    // centers (37,165)/(97,165)/(158,165), 40x40..50x50 -> left edge 17.0).
    // MinDrawHeight=36 separates cleanly from Score digits (MaxDrawHeight=32).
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
        r.TargetX = 9.0F;
        r.TargetY = 23.0F;
        r.Scale = 0.30F;
        r.WideSide = -1.0F;
        r.YieldToUpperUi = true;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        p.AddLowerHudRegion(r);
    }
    // Region 5: In-course Score digits for BOTH 1P and 2P -> NSMBUD top-right
    // directly to the left of the Timer:
    //   1P (PlaySceneInfoMeter_00): T_ScoreNumber [31..165, 169..197] (134x28)
    //   2P (PlaySceneInfoMeter_2P_00): T_ScoreNumber [98..222, 171.2..194.8] (124x23.6)
    // AnchorToMeasuredLeft aligns the single batched score text cleanly at X=285.0
    // (~10 units left of Timer [351..391]) in both 1P and 2P.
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
        r.TargetX = 285.0F;
        r.TargetY = 7.5F;
        r.Scale = 0.42F;
        r.WideSide = 1.0F;
        r.YieldToUpperUi = true;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        p.AddLowerHudRegion(r);
    }
    // Region 6: 2P Reserve Item box presence anchor (StockIcon_00 composed at 0.70x
    // inside PlaySceneInfoMeter_2P_00 N_ItemSetP_00 [236.1..315.9, 106.1..185.9]:
    // W_Item_00 halves 81.2x58.8 32x32 at [235.4..316.6, 104.4..185.6],
    // W_SelectItemS_00 halves 77.7x55.3 32x32). Min 72x52 + 32x32 texture strictly
    // rejects all 46 non-gameplay bottom layouts (CourseSelect max icon is 64x64 32x64).
    // Scale 0.285 (= 0.20 / 0.70) matches 1P top-center Reserve Item size identically.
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
        r.TargetY = 5.0F;
        r.Scale = 0.285F;
        r.WideSide = 0.0F;
        r.YieldToUpperUi = true;
        r.CountsForHudPresence = true;
        p.AddLowerHudRegion(r);
    }
    // Region 7: 2P Reserve Item center fill (32.9x32.9 8x8, 36.4x36.4 32x32) and
    // item icon (P_Item_00 50.4x50.4 64x64 at [250.2..300.6, 118.4..168.8]), gated
    // strictly on Region 6 (2P Reserve Item frame presence).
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
        r.TargetY = 5.0F;
        r.Scale = 0.285F;
        r.WideSide = 0.0F;
        r.YieldToUpperUi = true;
        r.CountsForHudPresence = false;
        r.RequireHudPresence = true;
        r.RequireMatchedRegionMask = (1U << 6U);
        p.AddLowerHudRegion(r);
    }

    // -------------------------------------------------------------------------
    // Lower-screen draw probes feeding Nsmb2StarCoinSlotsOverlay:
    //   Probe 0: Collected StarCoin_00 sprites (40x40..50x50) so uncollected
    //            transparent slots hide cleanly the instant each coin is taken.
    //   Probe 1: 1P & 2P T_ScoreNumber_00 digits (256x512 atlas, 10..140 x 14..27.5)
    //            excluding 30.4px header glyphs so LowerMarks never fills up at 32.
    // -------------------------------------------------------------------------
    {
        CtrTitleProfile::LowerDrawProbe starCoinProbe{};
        starCoinProbe.MinWidth = 36.0F;
        starCoinProbe.MaxWidth = 54.0F;
        starCoinProbe.MinHeight = 36.0F;
        starCoinProbe.MaxHeight = 54.0F;
        p.AddLowerDrawProbe(starCoinProbe);
    }
    {
        CtrTitleProfile::LowerDrawProbe score1PProbe{};
        score1PProbe.TextureWidth = 256U;
        score1PProbe.TextureHeight = 512U;
        score1PProbe.MinWidth = 10.0F;
        score1PProbe.MaxWidth = 140.0F;
        score1PProbe.MinHeight = 14.0F;
        score1PProbe.MaxHeight = 27.5F;
        p.AddLowerDrawProbe(score1PProbe);
    }

    // -------------------------------------------------------------------------
    // Lower-screen auto-mode classifier rules (priority order)
    // -------------------------------------------------------------------------
    // Rule 0: Suppress blank / striped backdrop-only bottom screens (Title
    // BgGrassland_00/01 = 2 draws, CoinRushBg_00 = 2, CoinRushResultBG = 1,
    // NgHome_00 = 1) immediately (EnterStreak=1) so black transitions never
    // leave an empty modal box on screen.
    {
        CtrTitleProfile::LowerScreenAutoModeRule suppress{};
        suppress.Action = LowerScreenAutoAction::SuppressOverlay;
        suppress.MinTexturedDraws = 0U;
        suppress.MaxTexturedDraws = 3U;
        suppress.RequireNoLowerHudMatch = true;
        suppress.EnterStreak = 1U;
        suppress.ExitStreak = 3U;
        p.AddLowerAutoModeRule(suppress);
    }
    // Rule 1: In-course & World Map Pause / confirmation dialogs (CommonWindowA
    // drawn ON TOP OF PlaySceneInfoMeter+StockIcon or CourseSelect_00 -> 58+
    // draws, with 8x64 button center bars at [38.6..281.4, 69.2..160.4]).
    // RequireNoLowerHudMatch = false so Pause auto-opens cleanly even while
    // StockIcon stays rendered underneath, and beats WorldMap AutoCornerCard.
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
        // Crop cleanly inside CommonWindowA_00 W_Fuchi_00 ([9.3..310.6, 8.9..225.1])
        // so the dark-gray PlaySceneInfoMeter border, Mario life icon cap, and
        // bottom coin counters do not bleed around the yellow NSMBUD pause dialog.
        pauseModal.ModalLayout = {UiOverlayAnchor::Center, 0.50F, 0.025F, 0.020F, 0.55F, true, 0.50F, 0.0F};
        pauseModal.CardSpec = {9U, 9U, 311U, 225U, 0.0F, false, false, 0U, false};
        pauseModal.EnterStreak = 3U;
        pauseModal.ExitStreak = 3U;
        p.AddLowerAutoModeRule(pauseModal);
    }
    // Rule 2: CommonWindowA_00 confirmation / wait dialogs (Quick Save Yes/No,
    // Quit Yes/No, "Please wait...", "Saving...", errors) and SaveConfirmWindow_00
    // share the exact same metallic riveted bezel ([9.3..310.7, 8.9..225.1]) and
    // are uniquely identified across all 46 bottom layouts by the NW4C-batched
    // bottom corner rivet pair P_CircleLD_00+P_CircleRD_00 ([16.1..303.9, 202..218],
    // 287.9x16.0, 16x16 ft_WaitCircle_00.bclim). ProbeBottom=219.5 excludes 224.0
    // FileSelect/PlayerSelect/MarioSelect cursor widgets cleanly.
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
        commonDialog.ModalLayout = {UiOverlayAnchor::Center, 0.50F, 0.025F, 0.020F, 0.55F, true, 0.50F, 0.0F};
        commonDialog.CardSpec = {9U, 9U, 311U, 225U, 0.0F, false, false, 0U, false};
        commonDialog.EnterStreak = 3U;
        commonDialog.ExitStreak = 3U;
        p.AddLowerAutoModeRule(commonDialog);
    }
    // Rule 3: World Map bottom screen (CourseSelect_00, 99 draws) -> compact
    // corner overview card instead of a blocking centered modal, uniquely
    // probed by P_TotalCoin_00 ([186.6..213.8, 210.0..237.2], 27.2x27.2,
    // os_TotalCoin32_00.bclim 32x32 PoT). Minus (-) expands full World Select.
    {
        CtrTitleProfile::LowerScreenAutoModeRule worldMap{};
        worldMap.Action = LowerScreenAutoAction::AutoCornerCard;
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
        worldMap.EnterStreak = 4U;
        worldMap.ExitStreak = 5U;
        p.AddLowerAutoModeRule(worldMap);
    }
    // Rule 4: Title mode select after returning to title post-boot (Solo Play /
    // Co-op Play / Options, 31 draws; the boot phase uses OverlayBootLayout)
    // -> compact NSMBUD-style menu card BELOW the 3D title logo instead of a
    // 0.54-height centered modal over the logo. Uniquely probed by the full-width
    // "Options" tab bar ([-3..323, 203..267], 326x64, 16x64 texture). Card spans
    // ~[0.604..0.904] of the window height: clear of the logo (bottom ~0.58) and
    // the "(C) Nintendo" / total-coin bar (top ~0.92); D-Pad/A legend hidden so
    // nothing overlaps that bar.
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
        titleMenu.EnterStreak = 6U;
        titleMenu.ExitStreak = 8U;
        p.AddLowerAutoModeRule(titleMenu);
    }
    // Rule 5: Interactive bottom-screen menus (FileSelect=61, MarioSelect=32,
    // PlayerSelect=29, Option=39, SaveConfirmWindow=34, PackSelect=21,
    // ShopInfo=40, CoinRushMiiList=49, CoinRushCourseIn=16, NumberSelect=43,
    // Surechigai=45) -> centered modal that auto-closes on entering a course
    // (RequireNoLowerHudMatch = true). Threshold 14 excludes WaitParts_00 (10).
    {
        CtrTitleProfile::LowerScreenAutoModeRule modal{};
        modal.Action = LowerScreenAutoAction::AutoModal;
        modal.MinTexturedDraws = 14U;
        modal.MaxTexturedDraws = 0xFFFFFFFFU;
        modal.RequireNoLowerHudMatch = true;
        modal.ModalLayout = p.OverlayBaseLayout;
        modal.EnterStreak = 6U;
        modal.ExitStreak = 8U;
        p.AddLowerAutoModeRule(modal);
    }

    return p;
}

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
    h.DefaultTriggersAsShoulders = false;
    h.ButtonMapActionLabels = {
        "A (Jump)", "B (Jump)", "X (Run / Fire)", "Y (Run / Fire)",
        "L (Reserve / World Prev)", "R (Reserve / World Next)",
        "ZL (Reserve / L+R Bubble)", "ZR (Reserve / L+R Bubble)",
        "Start (+)", "Select (-)",
        "D-Pad Up", "D-Pad Down", "D-Pad Left", "D-Pad Right",
    };
    h.Settings = MakeNsmb2SettingsProvider();
    h.Cheats = MakeNsmb2CheatsProvider();
    h.NativeOverlay = MakeNsmb2NativeOverlayProvider();
    StarboardCtr::SetTitleHooks(h);
}

} // namespace StarboardTitle
