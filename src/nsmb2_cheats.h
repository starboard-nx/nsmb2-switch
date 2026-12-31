#pragma once

// Optional Gameplay Cheats engine for New Super Mario Bros. 2 (BIGRED, Nintendo EAD).
//
// Provides three Settings -> Cheats features (all Off by default, zero timed
// synthetic button presses, zero save-file progression corruption):
//   1. Pause level timer (`cheat_pause_timer`):
//      Latches StageTimer::mRemainingTicks (+0x18, 12-bit fixed point: 4096 ticks/s)
//      on the upper `<< 12` ceiling boundary so the displayed seconds never flicker
//      or trip Hurry Up (+0x1C), while automatically yielding during Goal Pole /
//      Castle Axe time-bonus tally (ScCourse +0x180 != 0 or StageTimer::mStopFlags
//      bit 0x04) and preserving Coin Rush +100s / +10s time bonuses.
//   2. Hide level timer (`cheat_hide_timer`):
//      Clears bit 0 of PlaySceneTop1P_00::N_TimerAll_00 (+0x158 -> +0xB7) in both
//      per-frame Update() and CourseScene::draw pre-hook (zero 1-frame flash!),
//      safely restoring visibility when toggled off (excluding Toad Houses / mode 2),
//      while Nsmb2NsmbudOverlay lifts Score cleanly into the top-right Row 1 corner.
//   3. Select power-up (`cheat_select_powerup`, 100% NSMB2 item coverage, Solo + 2P Co-op):
//      Covers all 10 NSMB2 player forms (`Small`, `Super Mushroom`, `Fire Flower`,
//      `Mini Mushroom`, `Super Leaf`, `Mega Mushroom`, `Gold Flower`,
//      `Invincibility Leaf`, `Super Star`, `Gold Block`) by invoking NSMB2's own
//      PlayerObject functions via StarboardCtr::GuestCallChain for BOTH P1 (Mario)
//      and P2 (Luigi) in 2-player local Co-op with full 3D model, tail, hitbox,
//      physics-table, BGM, and SFX fidelity.
//
// Verified across all 10 worldwide retail builds (5 Standard + 5 Gold/Special
// Edition), with an automatic one-shot ARM32 pattern-scan fallback for
// fan-translated or patched code.bin ROMs.

#include "nsmb2_build_signatures.h"
#include "nsmb2_ui_guest_state.h"
#include "starboard_coop.h"
#include "starboard_title_hooks.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string_view>

namespace StarboardTitle {

enum class Nsmb2PowerupCheat : uint8_t {
    Off               = 0U,
    Small             = 1U,  // mPowerup = 0
    SuperMushroom     = 2U,  // mPowerup = 1
    FireFlower        = 3U,  // mPowerup = 2
    MiniMushroom      = 4U,  // mPowerup = 3
    SuperLeaf         = 5U,  // mPowerup = 4 (Raccoon Mario / Fox Luigi)
    MegaMushroom      = 6U,  // mPowerup = 5 (Mega Mario / Mega Luigi)
    GoldFlower        = 7U,  // mPowerup = 6 (Gold Mario / Silver Luigi)
    InvincibilityLeaf = 8U,  // mPowerup = 7 (White Raccoon Mario / White Fox Luigi)
    SuperStar         = 9U,  // PlayerObject::startStarman (vtable +0x3FC)
    GoldBlock         = 10U, // PlayerObject::equipGoldBlock (coin-spewing helmet)
};

inline constexpr uint8_t kNsmb2MaxPowerupCheatOption =
    static_cast<uint8_t>(Nsmb2PowerupCheat::GoldBlock);

inline constexpr std::array<StarboardCtr::TitleCheatOption, 11U> kNsmb2SelectPowerupOptions{{
    {"Off", std::nullopt},
    {"Small", std::string_view("1")},
    {"Super Mushroom", std::string_view("2")},
    {"Fire Flower", std::string_view("3")},
    {"Mini Mushroom", std::string_view("4")},
    {"Super Leaf", std::string_view("5")},
    {"Mega Mushroom", std::string_view("6")},
    {"Gold Flower", std::string_view("7")},
    {"Invincibility Leaf", std::string_view("8")},
    {"Super Star", std::string_view("9")},
    {"Gold Block", std::string_view("10")},
}};

namespace nsmb2_cheats {

// Synthetic PC sentinel range reserved for NSMB2 Gameplay Cheats (disjoint from
// Nsmb2RuntimeHooks 0xFFFF0210..0xFFFF0218 and Nsmb2CoopHooks 0xFFFF0240..0xFFFF029C).
inline constexpr uint32_t kCheatPowerupStepPc             = 0xFFFF02B0U;
inline constexpr uint32_t kCheatFallbackTickPreHookPc     = 0xFFFF02B4U;
inline constexpr uint32_t kCheatModelSetPowerupHookPc     = 0xFFFF02B8U;
inline constexpr uint32_t kCheatModelStartMegaBlinkHookPc = 0xFFFF02BCU;
inline constexpr uint32_t kCheatModelStopMegaBlinkHookPc  = 0xFFFF02C0U;
inline constexpr uint32_t kCheatModelGetWorldScaleHookPc  = 0xFFFF02C4U;

// Verified guest struct offsets (bit-for-bit identical across all 10 worldwide builds).
struct Offsets {
    // SceneMgr::sState
    static constexpr uint32_t kSceneMgrCurrentId = 0x0AU; // uint16_t

    // StageTimer (*[StageTimerInstance])
    static constexpr uint32_t kStageTimerStopFlags      = 0x10U; // uint32_t (bit 0x04 = goal clear)
    static constexpr uint32_t kStageTimerEnabled        = 0x14U; // uint8_t
    static constexpr uint32_t kStageTimerRemainingTicks = 0x18U; // uint32_t (4096 ticks/sec)
    static constexpr uint32_t kStageTimerHurryUp        = 0x1CU; // uint8_t
    static constexpr uint32_t kStageTimerGoalStopBit    = 0x04U;

    // PlaySceneTop1P_00 (*[PlaySceneTop1PInstance])
    static constexpr uint32_t kPlaySceneTopTimerPane = 0x158U; // nw::lyt::Pane* (N_TimerAll_00)
    static constexpr uint32_t kPlaySceneTopMode      = 0x450U; // uint32_t (2 = Toad House / no timer)
    static constexpr uint32_t kLytPaneFlagsOff       = 0x0B7U; // uint8_t (bit 0 = visible)
    static constexpr uint8_t  kLytPaneVisibleBit     = 0x01U;

    // ScCourse (*[ScCourseInstance])
    static constexpr uint32_t kScCourseGameMode        = 0x5CU;  // uint8_t (0=Main, 1=CoinRush)
    static constexpr uint32_t kScCourseTimeBonusActive = 0x180U; // uint8_t (nonzero during Goal tally)

    // GameInfo (*[GameInfoInstance])
    static constexpr uint32_t kGameInfoPowerupP1 = 0x38U; // uint8_t
    static constexpr uint32_t kGameInfoPowerupP2 = 0x50U; // uint8_t

    // AreaTask (*[AreaTaskInstance])
    static constexpr uint32_t kAreaTaskToadHouseFlag = 0x4DU; // uint8_t

    // dNetGameMgr (*[NetGameMgrInstance])
    static constexpr uint32_t kNetMgrState      = 0x10U; // uint32_t (50 = active 2P co-op)
    static constexpr uint32_t kNetStateCoop     = 50U;

    // PlayerMgr (*[PlayerMgrInstance])
    static constexpr uint32_t kPlayerMgrPlayers    = 0x40U; // PlayerObject*[2]
    static constexpr uint32_t kPlayerMgrActiveMask = 0x50U; // uint16_t

    // PlayerObject
    static constexpr uint32_t kPlayerFlags0          = 0x1178U; // uint32_t
    static constexpr uint32_t kPlayerFlag0Dead       = 0x00000200U;
    static constexpr uint32_t kPlayerFlag0PipeOrGoal = 0x00000800U;
    static constexpr uint32_t kPlayerFlag0Cutscene   = 0x00001000U;
    static constexpr uint32_t kPlayerFlag0UnsafeMask =
        kPlayerFlag0Dead | kPlayerFlag0PipeOrGoal | kPlayerFlag0Cutscene;

    static constexpr uint32_t kPlayerFlags2          = 0x1180U; // uint32_t
    static constexpr uint32_t kPlayerFlag2Bubble     = 0x00200000U;

    static constexpr uint32_t kPlayerFlags5          = 0x118CU; // uint32_t
    static constexpr uint32_t kPlayerFlag5GoldBlock  = 0x02000000U;
    static constexpr uint32_t kPlayerFlag5GoldBlock2 = 0x08000000U;
    static constexpr uint32_t kPlayerFlag5MegaActive = 0x20000000U;

    static constexpr uint32_t kPlayerPowerup         = 0x11F1U; // uint8_t (0..7)
    static constexpr uint32_t kPlayerStarTimer       = 0x1610U; // int32_t (frames remaining)
    static constexpr uint32_t kPlayerModelMgr        = 0x456CU; // PlayerModelMgr*
    static constexpr uint32_t kPlayerPrevPowerup     = 0x457CU; // uint8_t
    static constexpr uint32_t kPlayerNextPowerup     = 0x457DU; // uint8_t
    static constexpr uint32_t kPlayerMegaTimer       = 0x48A0U; // int32_t (840 = 14s)
    static constexpr uint32_t kPlayerGoldBlockId     = 0x48B0U; // uint32_t actor ID
    static constexpr uint32_t kPlayerGoldBlockCoins  = 0x48B8U; // uint16_t (default 100)

    // Vtable offsets (build-independent across all 10 retail builds)
    static constexpr uint32_t kPlayerVtableSetPowerup   = 0x0DCU; // (this, u8 powerup, bool skipSave)
    static constexpr uint32_t kPlayerVtableStartStarman = 0x3FCU; // (this, bool silent, int frames)
    static constexpr uint32_t kPlayerVtableStopStarman  = 0x404U; // (this)
    static constexpr uint32_t kModelMgrVtableStopMega   = 0x080U; // (mModelMgr)
    static constexpr uint32_t kModelMgrMegaArchive      = 0x0B4U; // ResArchive* (Player/Mario_Big)
    static constexpr uint32_t kModelMgrBodySlot4        = 0x0C8U; // Model* mBodyModels[4] (Mega)
    static constexpr uint32_t kModelMgrHeadSlot4        = 0x0DCU; // Model* mHeadModels[4] (Mega)
    static constexpr uint32_t kModelMgrMegaBlinking     = 0x2E5U; // uint8_t
    static constexpr uint32_t kModelVtableSetPowerupOff     = 0x05CU;
    static constexpr uint32_t kModelVtableStartMegaBlinkOff = 0x07CU;
    static constexpr uint32_t kModelVtableStopMegaBlinkOff  = 0x080U;
    static constexpr uint32_t kModelVtableGetWorldScaleOff  = 0x094U;

    // Power-up timing constants (verified EUR disassembly)
    static constexpr int32_t  kMegaDefaultFrames    = 840;  // 14s (EUR 0x0057ED5C)
    static constexpr int32_t  kMegaRefreshFloor     = 240;  // > 200 blink warning (EUR 0x00265B5C)
    static constexpr int32_t  kStarDefaultFrames    = 660;  // 11s (EUR 0x0039ECFC)
    static constexpr int32_t  kStarRefreshFloor     = 240;  // > 60 BGM fade (EUR 0x0027C0D0)
    static constexpr int32_t  kStarRefreshValue     = 600;
    static constexpr uint16_t kGoldBlockDefaultCoins = 100U; // EUR 0x0057EAE8
    static constexpr uint16_t kGoldBlockRefreshFloor = 50U;
};

struct CheatAddresses {
    bool Valid = false;
    bool FromPatternScan = false;

    // Singletons (.data)
    uint32_t SceneMgrStateAddr      = 0U;
    uint32_t StageTimerInstance     = 0U;
    uint32_t PlaySceneTop1PInstance = 0U;
    uint32_t ScCourseInstance       = 0U;
    uint32_t PlayerMgrInstance      = 0U;
    uint32_t GameInfoInstance       = 0U;
    uint32_t CourseFreezeMgrInstance = 0U;
    uint32_t AreaTaskInstance       = 0U;
    uint32_t NetGameMgrInstance     = 0U;
    uint32_t WipeMgrTopInstance     = 0U;

    // Guest functions (.text)
    uint32_t RequestPowerupChangePc = 0U;
    uint32_t SetPowerupImmPc        = 0U;
    uint32_t EquipGoldBlockPc       = 0U;
    uint32_t RemoveGoldBlockPc      = 0U;
    uint32_t PlayerMgrStopMegaBgmPc = 0U;

    // Fallback WipeMgr::calc vtable slots (used ONLY when CoopHooks did not patch
    // WipeMgr::calc, e.g. on fan-translated / patched code.bin ROMs).
    uint32_t FallbackWipeCalcOrigPc = 0U;
    uint32_t FallbackWipeCalcSlot0  = 0U;
    uint32_t FallbackWipeCalcSlot1  = 0U;

    // dPlayerModel_c vtable & original PCs for Mega Mushroom fallback on courses
    // that do not preload Player/Mario_Big / Player/Luigi_Big (e.g. World 1-1).
    uint32_t ModelVtableAddr           = 0U;
    uint32_t ModelSetPowerupOrigPc     = 0U; // +0x5C
    uint32_t ModelStartMegaBlinkOrigPc = 0U; // +0x7C
    uint32_t ModelStopMegaBlinkOrigPc  = 0U; // +0x80
    uint32_t ModelGetWorldScaleOrigPc  = 0U; // +0x94
};

struct CheatRegionEntry {
    Nsmb2BuildRegion Region = Nsmb2BuildRegion::Unknown;
    CheatAddresses Addrs{};
};

// Verified 10/10 worldwide retail build cheat tables (5 Standard + 5 Gold/Special).
inline constexpr std::array<CheatRegionEntry, 10U> kNsmb2CheatAddressTables{{
    // EUR Standard (CTR-P-ABEP, 000400000007AF00)
    {Nsmb2BuildRegion::Europe, {
        true, false,
        0x005EE928U, 0x005E6110U, 0x005EE2D4U, 0x005E61E8U, 0x005EA4C0U,
        0x005E6130U, 0x005E9158U, 0x005E6048U, 0x005EEF50U, 0x005EC250U,
        0x00267C80U, 0x00268AACU, 0x00267EC0U, 0x002643E8U, 0x0044D64CU,
        0x00255498U, 0x005C9C90U, 0x005A86E0U,
        0x005A0E44U, 0x002420DCU, 0x00243A54U, 0x00243230U, 0x0049C71CU,
    }},
    // USA Standard (CTR-P-ABEE, 000400000007AE00)
    {Nsmb2BuildRegion::NorthAmerica, {
        true, false,
        0x005EE928U, 0x005E6110U, 0x005EE2D4U, 0x005E61E8U, 0x005EA4C0U,
        0x005E6130U, 0x005E9158U, 0x005E6048U, 0x005EEF50U, 0x005EC250U,
        0x00267C50U, 0x00268A7CU, 0x00267E90U, 0x002643B8U, 0x0044D61CU,
        0x00255468U, 0x005C9C90U, 0x005A86E0U,
        0x005A0E44U, 0x002420ACU, 0x00243A24U, 0x00243200U, 0x0049C6ECU,
    }},
    // JPN Standard (CTR-P-ABEJ, 000400000007AD00)
    {Nsmb2BuildRegion::Japan, {
        true, false,
        0x005EE928U, 0x005E6110U, 0x005EE2D4U, 0x005E61E8U, 0x005EA4C0U,
        0x005E6130U, 0x005E9158U, 0x005E6048U, 0x005EEF50U, 0x005EC250U,
        0x00267C40U, 0x00268A6CU, 0x00267E80U, 0x002643A8U, 0x0044D58CU,
        0x00255458U, 0x005C9C90U, 0x005A86E0U,
        0x005A0E44U, 0x0024209CU, 0x00243A14U, 0x002431F0U, 0x0049C65CU,
    }},
    // KOR Standard (CTR-P-ABEK, 00040000000B8900)
    {Nsmb2BuildRegion::Korea, {
        true, false,
        0x005EE968U, 0x005E6110U, 0x005EE314U, 0x005E61E8U, 0x005EA500U,
        0x005E6130U, 0x005E9198U, 0x005E6048U, 0x005EEF88U, 0x005EC290U,
        0x00267E18U, 0x00268C44U, 0x00268058U, 0x00264580U, 0x0044DD3CU,
        0x00255630U, 0x005C9E10U, 0x005A8860U,
        0x005A0FC4U, 0x00242274U, 0x00243BECU, 0x002433C8U, 0x0049CE04U,
    }},
    // TWN/CHN Standard (CTR-P-ABEW, 00040000000B8A00)
    {Nsmb2BuildRegion::Taiwan, {
        true, false,
        0x005EE968U, 0x005E6110U, 0x005EE314U, 0x005E61E8U, 0x005EA500U,
        0x005E6130U, 0x005E9198U, 0x005E6048U, 0x005EEF88U, 0x005EC290U,
        0x00267E48U, 0x00268C74U, 0x00268088U, 0x002645B0U, 0x0044DD74U,
        0x00255660U, 0x005C9E10U, 0x005A8860U,
        0x005A0FC4U, 0x002422A4U, 0x00243C1CU, 0x002433F8U, 0x0049CF5CU,
    }},
    // EUR Special Edition (CTR-P-BMAP, 0004000000137F00)
    {Nsmb2BuildRegion::EuropeSpecial, {
        true, false,
        0x005EF998U, 0x005E7138U, 0x005EF344U, 0x005E7210U, 0x005EB530U,
        0x005E7158U, 0x005EA1C8U, 0x005E7048U, 0x005F0030U, 0x005ED2C0U,
        0x00267B98U, 0x002689C4U, 0x00267DD8U, 0x00264300U, 0x0044DB3CU,
        0x002553B0U, 0x005CAF90U, 0x005A99E0U,
        0x005A2144U, 0x00241FF4U, 0x0024396CU, 0x00243148U, 0x0049CC00U,
    }},
    // USA Gold Edition (CTR-P-BMAE, 0004000000137E00)
    {Nsmb2BuildRegion::NorthAmericaGold, {
        true, false,
        0x005EF998U, 0x005E7138U, 0x005EF344U, 0x005E7210U, 0x005EB530U,
        0x005E7158U, 0x005EA1C8U, 0x005E7048U, 0x005F0030U, 0x005ED2C0U,
        0x00267B68U, 0x00268994U, 0x00267DA8U, 0x002642D0U, 0x0044DB04U,
        0x00255380U, 0x005CAF90U, 0x005A99E0U,
        0x005A2144U, 0x00241FC4U, 0x0024393CU, 0x00243118U, 0x0049CBC8U,
    }},
    // JPN Gold Edition (CTR-P-BMAJ, 0004000000137D00)
    {Nsmb2BuildRegion::JapanGold, {
        true, false,
        0x005EF998U, 0x005E7138U, 0x005EF344U, 0x005E7210U, 0x005EB530U,
        0x005E7158U, 0x005EA1C8U, 0x005E7048U, 0x005F0030U, 0x005ED2C0U,
        0x00267B58U, 0x00268984U, 0x00267D98U, 0x002642C0U, 0x0044DA74U,
        0x00255370U, 0x005CAF90U, 0x005A99E0U,
        0x005A2144U, 0x00241FB4U, 0x0024392CU, 0x00243108U, 0x0049CB38U,
    }},
    // KOR Gold Edition (CTR-P-BMAK, 0004000000143300)
    {Nsmb2BuildRegion::KoreaGold, {
        true, false,
        0x005EF998U, 0x005E7138U, 0x005EF344U, 0x005E7210U, 0x005EB530U,
        0x005E7158U, 0x005EA1C8U, 0x005E7048U, 0x005F0030U, 0x005ED2C0U,
        0x00267CA8U, 0x00268AD4U, 0x00267EE8U, 0x00264410U, 0x0044E0B4U,
        0x002554C0U, 0x005CAF90U, 0x005A99E0U,
        0x005A2144U, 0x00242104U, 0x00243A7CU, 0x00243258U, 0x0049D170U,
    }},
    // TWN/CHN Gold Edition (CTR-P-BMAW, 0004000000143400)
    {Nsmb2BuildRegion::TaiwanGold, {
        true, false,
        0x005EF998U, 0x005E7138U, 0x005EF344U, 0x005E7210U, 0x005EB530U,
        0x005E7158U, 0x005EA1C8U, 0x005E7048U, 0x005F0030U, 0x005ED2C0U,
        0x00267CD8U, 0x00268B04U, 0x00267F18U, 0x00264440U, 0x0044E0E4U,
        0x002554F0U, 0x005CAF90U, 0x005A99E0U,
        0x005A2144U, 0x00242134U, 0x00243AACU, 0x00243288U, 0x0049D2C0U,
    }},
}};

[[nodiscard]] constexpr const CheatAddresses* FindCheatAddresses(
    Nsmb2BuildRegion region) noexcept {
    if (region == Nsmb2BuildRegion::Unknown) {
        return nullptr;
    }
    for (const auto& entry : kNsmb2CheatAddressTables) {
        if (entry.Region == region && entry.Addrs.Valid) {
            return &entry.Addrs;
        }
    }
    return nullptr;
}

static_assert([]() constexpr {
    if (FindCheatAddresses(Nsmb2BuildRegion::Unknown) != nullptr) {
        return false;
    }
    for (const auto& build : kNsmb2KnownBuilds) {
        const CheatAddresses* a = FindCheatAddresses(build.Region);
        const Nsmb2UiAddressTable* ui = FindNsmb2UiAddresses(build.Region);
        if (a == nullptr || !a->Valid || ui == nullptr || !ui->Supported) {
            return false;
        }
        const std::array<uint32_t, 10U> dataPtrs{{
            a->SceneMgrStateAddr, a->StageTimerInstance, a->PlaySceneTop1PInstance,
            a->ScCourseInstance, a->PlayerMgrInstance, a->GameInfoInstance,
            a->CourseFreezeMgrInstance, a->AreaTaskInstance, a->NetGameMgrInstance,
            a->WipeMgrTopInstance,
        }};
        for (const uint32_t ptr : dataPtrs) {
            if (!build.IsDataAddress(ptr)) {
                return false;
            }
        }
        const std::array<uint32_t, 10U> textPcs{{
            a->RequestPowerupChangePc, a->SetPowerupImmPc, a->EquipGoldBlockPc,
            a->RemoveGoldBlockPc, a->PlayerMgrStopMegaBgmPc, a->FallbackWipeCalcOrigPc,
            a->ModelSetPowerupOrigPc, a->ModelStartMegaBlinkOrigPc,
            a->ModelStopMegaBlinkOrigPc, a->ModelGetWorldScaleOrigPc,
        }};
        for (const uint32_t pc : textPcs) {
            if (!build.Segments.IsTextAddress(pc, 4U)) {
                return false;
            }
        }
        if (!build.Segments.IsRodataAddress(a->FallbackWipeCalcSlot0, 4U) ||
            !build.Segments.IsRodataAddress(a->FallbackWipeCalcSlot1, 4U) ||
            !build.Segments.IsRodataAddress(a->ModelVtableAddr, 0x98U)) {
            return false;
        }
        if (a->SceneMgrStateAddr != ui->SceneMgrStateAddr ||
            a->ScCourseInstance != ui->ScCourseInstance ||
            a->PlayerMgrInstance != ui->PlayerMgrInstance ||
            a->GameInfoInstance != ui->GameInfoInstance ||
            a->AreaTaskInstance != ui->CoursePauseMgrInstance ||
            a->NetGameMgrInstance != ui->NetGameMgrInstance ||
            a->WipeMgrTopInstance != ui->WipeMgrTopInstance) {
            return false;
        }
    }
    return true;
}(), "All 10 worldwide Nsmb2CheatAddressTables entries must match build segments and UI tables");

namespace detail {

[[nodiscard]] constexpr bool IsValidGuestPtr(uint32_t ptr) noexcept {
    return ptr >= 0x00100000U && ptr < 0x3F000000U && (ptr & 3U) == 0U;
}

[[nodiscard]] constexpr bool IsValidDataPtr(uint32_t ptr) noexcept {
    return ptr >= 0x00580000U && ptr < 0x00700000U && (ptr & 3U) == 0U;
}

template <typename Memory>
[[nodiscard]] inline bool DecodeLdrPcLiteral(
    const Memory& mem, uint32_t pc, uint32_t* outValue) noexcept {
    if (outValue == nullptr) {
        return false;
    }
    uint32_t w = 0U;
    if (!mem.Read32(pc, &w) || (w & 0x0F7F0000U) != 0x051F0000U) {
        return false;
    }
    const uint32_t imm12 = w & 0x00000FFFU;
    const bool addOffset = ((w >> 23U) & 1U) != 0U;
    const uint32_t litAddr = addOffset ? (pc + 8U + imm12) : (pc + 8U - imm12);
    return mem.Read32(litAddr, outValue);
}

template <typename Memory, size_t N>
[[nodiscard]] inline uint32_t ScanPattern(
    const Memory& mem, uint32_t startAddr, uint32_t endAddr,
    const std::array<uint32_t, N>& words,
    const std::array<uint32_t, N>& masks) noexcept {
    if (endAddr <= startAddr || (endAddr - startAddr) < N * 4U) {
        return 0U;
    }
    const uint32_t lastPc = endAddr - static_cast<uint32_t>(N * 4U);
    uint32_t hit = 0U;
    for (uint32_t pc = startAddr; pc <= lastPc; pc += 4U) {
        uint32_t w0 = 0U;
        if (!mem.Read32(pc, &w0)) {
            // Skip unmapped 4 KiB page cleanly (loop increment adds +4).
            pc = (pc & ~0x0FFFU) + 0x0FFCU;
            if (pc > lastPc) {
                break;
            }
            continue;
        }
        if ((w0 & masks[0]) != (words[0] & masks[0])) {
            continue;
        }
        bool match = true;
        for (size_t i = 1U; i < N; ++i) {
            uint32_t wi = 0U;
            if (!mem.Read32(pc + static_cast<uint32_t>(i * 4U), &wi) ||
                (wi & masks[i]) != (words[i] & masks[i])) {
                match = false;
                break;
            }
        }
        if (match) {
            if (hit != 0U) {
                return 0U; // Ambiguous match: fail closed.
            }
            hit = pc;
        }
    }
    return hit;
}

} // namespace detail

// One-shot ARM32 pattern-scan fallback for patched or fan-translated ROMs whose
// code.bin does not match any of the 10 vanilla retail build signatures.
// Returns CheatAddresses with Valid=true if all core singletons & functions match
// uniquely; fails closed (Valid=false) if any required signature is missing/ambiguous.
template <typename Memory>
[[nodiscard]] inline CheatAddresses TryResolveCheatAddressesByPatternScan(
    const Memory& mem,
    uint32_t textStart = 0x00100000U,
    uint32_t textEnd = 0x0056C000U,
    uint32_t rodataStart = 0x0056A000U,
    uint32_t rodataEnd = 0x005DC000U) noexcept {
    CheatAddresses out{};
    out.FromPatternScan = true;

    // 1. SceneMgr::reloadCurrentScene (EUR 0x00483B38) -> SceneMgr::sState (+0x00 LDR)
    constexpr std::array<uint32_t, 7U> kSceneMgrW{{
        0xE59F2014U, 0xE1D210BAU, 0xE1C210B8U, 0xE5820014U,
        0xE59F0008U, 0xE1C010B0U, 0xE12FFF1EU,
    }};
    constexpr std::array<uint32_t, 7U> kSceneMgrM{{
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
    }};
    if (const uint32_t pc = detail::ScanPattern(mem, textStart, textEnd, kSceneMgrW, kSceneMgrM);
        pc != 0U) {
        uint32_t val = 0U;
        if (detail::DecodeLdrPcLiteral(mem, pc, &val) && detail::IsValidDataPtr(val)) {
            out.SceneMgrStateAddr = val;
        }
        uint32_t wipeVal = 0U;
        if (pc >= textStart + 4U && mem.Read32(pc - 4U, &wipeVal) &&
            detail::IsValidDataPtr(wipeVal)) {
            out.WipeMgrTopInstance = wipeVal;
        }
    }

    // 2. ScCourse::updateGoalTimeBonusTally (EUR 0x0042A994) -> StageTimer::sInstance (+0x18 LDR)
    constexpr std::array<uint32_t, 8U> kGoalTallyW{{
        0xE92D47F0U, 0xE1A06000U, 0xE2807C01U, 0xE5D00180U,
        0xE3500000U, 0x0A00004CU, 0xE59F9000U, 0xE5990000U,
    }};
    constexpr std::array<uint32_t, 8U> kGoalTallyM{{
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFF000U, 0xFFFFFFFFU,
    }};
    if (const uint32_t pc = detail::ScanPattern(mem, textStart, textEnd, kGoalTallyW, kGoalTallyM);
        pc != 0U) {
        uint32_t val = 0U;
        if (detail::DecodeLdrPcLiteral(mem, pc + 0x18U, &val) && detail::IsValidDataPtr(val)) {
            out.StageTimerInstance = val;
        }
    }

    // 3. PlaySceneTop1P_00::createInstance (EUR 0x0036D528) -> sInstance ([r5 + 4])
    constexpr std::array<uint32_t, 8U> kTopHudW{{
        0xE92D4070U, 0xE59F5000U, 0xE5952004U, 0xE3520000U,
        0x11A00002U, 0x1A00000FU, 0xE1A01000U, 0xE59F0000U,
    }};
    constexpr std::array<uint32_t, 8U> kTopHudM{{
        0xFFFFFFFFU, 0xFFFFF000U, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFF000U,
    }};
    if (const uint32_t pc = detail::ScanPattern(mem, textStart, textEnd, kTopHudW, kTopHudM);
        pc != 0U) {
        uint32_t val = 0U;
        if (detail::DecodeLdrPcLiteral(mem, pc + 0x04U, &val) && detail::IsValidDataPtr(val + 4U)) {
            out.PlaySceneTop1PInstance = val + 4U;
        }
    }

    // 4. PlayerObject::setPowerup (EUR 0x0027BE80) -> ScCourse::sInstance (+0x198 LDR)
    constexpr std::array<uint32_t, 8U> kSetPowW{{
        0xE92D41F0U, 0xE1A04000U, 0xE2845A01U, 0xE1A06002U,
        0xE5D521F1U, 0xE2800B11U, 0xE2800F5FU, 0xE5C02000U,
    }};
    constexpr std::array<uint32_t, 8U> kAllMask{{
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
    }};
    if (const uint32_t pc = detail::ScanPattern(mem, textStart, textEnd, kSetPowW, kAllMask);
        pc != 0U) {
        uint32_t val = 0U;
        if (detail::DecodeLdrPcLiteral(mem, pc + 0x198U, &val) && detail::IsValidDataPtr(val)) {
            out.ScCourseInstance = val;
        }
    }

    // 5. PlayerObject::startStarman (EUR 0x0027C064) -> PlayerMgr::sInstance (+0x78 LDR)
    constexpr std::array<uint32_t, 8U> kStartStarW{{
        0xE92D4070U, 0xE1A04000U, 0xE2800A01U, 0xE1A06001U,
        0xE5D001F1U, 0xE3500005U, 0x0A000003U, 0xE3560000U,
    }};
    if (const uint32_t pc = detail::ScanPattern(mem, textStart, textEnd, kStartStarW, kAllMask);
        pc != 0U) {
        uint32_t val = 0U;
        if (detail::DecodeLdrPcLiteral(mem, pc + 0x78U, &val) && detail::IsValidDataPtr(val)) {
            out.PlayerMgrInstance = val;
        }
    }

    // 6. GameInfo::sInstance (EUR 0x004AF7C0 helper -> +0x10 LDR)
    constexpr std::array<uint32_t, 7U> kGameInfoW{{
        0xE5900000U, 0xE3500000U, 0x1280505CU, 0x1A000002U,
        0xE59F0000U, 0xE5900000U, 0xE2805010U,
    }};
    constexpr std::array<uint32_t, 7U> kGameInfoM{{
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFFFFF000U, 0xFFFFFFFFU, 0xFFFFFFFFU,
    }};
    if (const uint32_t pc = detail::ScanPattern(mem, textStart, textEnd, kGameInfoW, kGameInfoM);
        pc != 0U) {
        uint32_t val = 0U;
        if (detail::DecodeLdrPcLiteral(mem, pc + 0x10U, &val) && detail::IsValidDataPtr(val)) {
            out.GameInfoInstance = val;
        }
    }

    // 7. PlayerObject::requestPowerupChange (EUR 0x00267C80) -> CourseFreezeMgr::sInstance (+0x48 LDR)
    constexpr std::array<uint32_t, 8U> kReqPowW{{
        0xE59F2000U, 0xE92D4010U, 0xE7922000U, 0xE3120C02U,
        0x03120B02U, 0x03120A01U, 0x1A00000FU, 0xE2802C45U,
    }};
    constexpr std::array<uint32_t, 8U> kReqPowM{{
        0xFFFFF000U, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
    }};
    if (const uint32_t pc = detail::ScanPattern(mem, textStart, textEnd, kReqPowW, kReqPowM);
        pc != 0U) {
        out.RequestPowerupChangePc = pc;
        uint32_t val = 0U;
        if (detail::DecodeLdrPcLiteral(mem, pc + 0x48U, &val) && detail::IsValidDataPtr(val)) {
            out.CourseFreezeMgrInstance = val;
        }
    }

    // 8. PlayerObject::setPowerupImmediate (EUR 0x00268AAC)
    constexpr std::array<uint32_t, 7U> kSetImmW{{
        0xE59F2010U, 0xE7C21000U, 0xE5902000U, 0xE59230DCU,
        0xE3A02000U, 0xE12FFF13U, 0x0000457DU,
    }};
    out.SetPowerupImmPc = detail::ScanPattern(mem, textStart, textEnd, kSetImmW, kSceneMgrM);

    // 9. PlayerObject::equipGoldBlock (EUR 0x00267EC0)
    constexpr std::array<uint32_t, 8U> kEquipGbW{{
        0xE92D41F0U, 0xE2805A01U, 0xE2855F5EU, 0xE1A04000U,
        0xE5950018U, 0xE1B06001U, 0xE24DD040U, 0xE3801008U,
    }};
    out.EquipGoldBlockPc = detail::ScanPattern(mem, textStart, textEnd, kEquipGbW, kAllMask);

    // 10. PlayerObject::removeGoldBlock (EUR 0x002643E8)
    constexpr std::array<uint32_t, 8U> kRemGbW{{
        0xE92D47F0U, 0xE1A04000U, 0xE2800A01U, 0xE2800F5EU,
        0xE1A08001U, 0xE5901014U, 0xE2846901U, 0xE2866E8BU,
    }};
    out.RemoveGoldBlockPc = detail::ScanPattern(mem, textStart, textEnd, kRemGbW, kAllMask);

    // 11. PlayerMgr::stopMegaBgm (EUR 0x0044D64C)
    constexpr std::array<uint32_t, 8U> kStopMegaW{{
        0xE1D036B6U, 0xE3130002U, 0x0A000018U, 0xE5902040U,
        0xE2801040U, 0xE3520000U, 0x0A000004U, 0xE2822901U,
    }};
    out.PlayerMgrStopMegaBgmPc = detail::ScanPattern(mem, textStart, textEnd, kStopMegaW, kAllMask);

    // 12. WipeMgr::calc (EUR 0x00255498) + .rodata vtable slots for fallback hook
    constexpr std::array<uint32_t, 12U> kWipeCalcW{{
        0xE92D4070U, 0xE1A05000U, 0xE3A04000U, 0xE3540002U,
        0xE2850004U, 0x30800104U, 0xE5900000U, 0xE3500000U,
        0x0A000002U, 0xE5901000U, 0xE5911014U, 0xE12FFF31U,
    }};
    constexpr std::array<uint32_t, 12U> kWipeCalcM{{
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
    }};
    out.FallbackWipeCalcOrigPc =
        detail::ScanPattern(mem, textStart, textEnd, kWipeCalcW, kWipeCalcM);
    if (out.FallbackWipeCalcOrigPc != 0U && rodataEnd > rodataStart) {
        for (uint32_t addr = rodataStart; addr + 4U <= rodataEnd; addr += 4U) {
            uint32_t word = 0U;
            if (!mem.Read32(addr, &word)) {
                addr = (addr & ~0x0FFFU) + 0x0FFCU;
                continue;
            }
            if (word == out.FallbackWipeCalcOrigPc) {
                if (out.FallbackWipeCalcSlot0 == 0U) {
                    out.FallbackWipeCalcSlot0 = addr;
                } else if (out.FallbackWipeCalcSlot1 == 0U) {
                    out.FallbackWipeCalcSlot1 = addr;
                    break;
                }
            }
        }
    }

    // 13. dPlayerModel_c Mega-fallback vtable & handlers (EUR 0x005A0E44)
    //     PlayerModelMgr::setPowerup (+0x5C) and dPlayerModel_c::getWorldScale (+0x94).
    constexpr std::array<uint32_t, 4U> kModelSetPowW{{
        0xE92D4070U, 0xE1A04000U, 0xE1A05001U, 0xE5C0101CU,
    }};
    constexpr std::array<uint32_t, 4U> kModelSetPowM{{
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
    }};
    constexpr std::array<uint32_t, 5U> kModelWScaleW{{
        0xE5D0001CU, 0xE3500003U, 0x0D9F0A05U, 0x0A000003U, 0xE3500005U,
    }};
    constexpr std::array<uint32_t, 5U> kModelWScaleM{{
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
    }};
    out.ModelSetPowerupOrigPc =
        detail::ScanPattern(mem, textStart, textEnd, kModelSetPowW, kModelSetPowM);
    out.ModelGetWorldScaleOrigPc =
        detail::ScanPattern(mem, textStart, textEnd, kModelWScaleW, kModelWScaleM);
    if (out.ModelSetPowerupOrigPc != 0U && out.ModelGetWorldScaleOrigPc != 0U &&
        rodataEnd > rodataStart + 0x98U) {
        using Off = Offsets;
        for (uint32_t addr = rodataStart; addr + 0x98U <= rodataEnd; addr += 4U) {
            uint32_t slot5c = 0U;
            if (!mem.Read32(addr + Off::kModelVtableSetPowerupOff, &slot5c)) {
                addr = (addr & ~0x0FFFU) + 0x0FFCU;
                continue;
            }
            if (slot5c != out.ModelSetPowerupOrigPc) {
                continue;
            }
            uint32_t slot94 = 0U;
            if (!mem.Read32(addr + Off::kModelVtableGetWorldScaleOff, &slot94) ||
                slot94 != out.ModelGetWorldScaleOrigPc) {
                continue;
            }
            uint32_t slot7c = 0U;
            uint32_t slot80 = 0U;
            if (mem.Read32(addr + Off::kModelVtableStartMegaBlinkOff, &slot7c) &&
                mem.Read32(addr + Off::kModelVtableStopMegaBlinkOff, &slot80) &&
                slot7c >= textStart && slot7c < textEnd &&
                slot80 >= textStart && slot80 < textEnd) {
                out.ModelVtableAddr = addr;
                out.ModelStartMegaBlinkOrigPc = slot7c;
                out.ModelStopMegaBlinkOrigPc = slot80;
                break;
            }
        }
    }

    out.Valid = (out.SceneMgrStateAddr != 0U &&
                 out.StageTimerInstance != 0U &&
                 out.PlaySceneTop1PInstance != 0U &&
                 out.ScCourseInstance != 0U &&
                 out.PlayerMgrInstance != 0U &&
                 out.RequestPowerupChangePc != 0U &&
                 out.EquipGoldBlockPc != 0U &&
                 out.RemoveGoldBlockPc != 0U &&
                 out.PlayerMgrStopMegaBgmPc != 0U);
    return out;
}

} // namespace nsmb2_cheats

class Nsmb2Cheats {
  public:
    struct Stats {
        bool AddrsResolved = false;
        bool PatternScanFallback = false;
        bool FallbackHookPatched = false;
        bool MegaFallbackHooksPatched = false;
        uint64_t TimerFreezeWrites = 0U;
        uint64_t TimerHideWrites = 0U;
        uint64_t TimerRestoreWrites = 0U;
        uint64_t PowerupCallsDispatched = 0U;
        uint64_t PowerupMegaRefreshes = 0U;
        uint64_t PowerupStarRefreshes = 0U;
        uint64_t PowerupGoldBlockRefreshes = 0U;
        uint64_t MegaModelFallbacks = 0U;
        uint64_t WorldMapPowerupSyncs = 0U;
        uint64_t ChainFaults = 0U;
    };

    [[nodiscard]] const Stats& GetStats() const noexcept { return mStats; }
    [[nodiscard]] const nsmb2_cheats::CheatAddresses& Addresses() const noexcept { return mAddrs; }

    void SetPauseTimerEnabled(bool enabled) noexcept {
        mPauseTimerEnabled.store(enabled, std::memory_order_release);
        if (!enabled) {
            mTimerResetRequested.store(true, std::memory_order_release);
        }
    }

    [[nodiscard]] bool PauseTimerEnabled() const noexcept {
        return mPauseTimerEnabled.load(std::memory_order_acquire);
    }

    void SetHideTimerEnabled(bool enabled) noexcept {
        const bool wasEffective = EffectiveHideTimerEnabled();
        mHideTimerEnabled.store(enabled, std::memory_order_release);
        if (wasEffective && !EffectiveHideTimerEnabled()) {
            mTimerRestorePending.store(true, std::memory_order_release);
        }
    }

    [[nodiscard]] bool HideTimerEnabled() const noexcept {
        return mHideTimerEnabled.load(std::memory_order_acquire);
    }

    // Per-element HUD visibility toggle for Level timer (default On).
    // Combines cleanly with Cheats -> Hide level timer without conflicting.
    void SetHudShowTimer(bool show) noexcept {
        const bool wasEffective = EffectiveHideTimerEnabled();
        mHudShowTimer.store(show, std::memory_order_release);
        if (wasEffective && !EffectiveHideTimerEnabled()) {
            mTimerRestorePending.store(true, std::memory_order_release);
        }
    }

    [[nodiscard]] bool HudShowTimer() const noexcept {
        return mHudShowTimer.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool EffectiveHideTimerEnabled() const noexcept {
        return HideTimerEnabled() || !HudShowTimer();
    }

    // True only when the timer is effectively hidden (via either Cheats -> Hide
    // level timer or HUD -> Level timer = Off) AND the guest PlaySceneTop1P
    // address resolved so Score never shifts onto a still-visible timer on an
    // unsupported ROM.
    [[nodiscard]] bool ShouldShiftScoreForHiddenTimer() const noexcept {
        return EffectiveHideTimerEnabled() && mTimerHideAddrReady.load(std::memory_order_acquire);
    }

    void SetSelectPowerup(uint8_t optionIndex) noexcept {
        const uint8_t clamped =
            (optionIndex <= kNsmb2MaxPowerupCheatOption) ? optionIndex : uint8_t{0U};
        const uint8_t prev = mSelectPowerup.exchange(clamped, std::memory_order_acq_rel);
        if (prev != clamped) {
            mPowerupConfigGen.fetch_add(1U, std::memory_order_acq_rel);
            if (prev == static_cast<uint8_t>(Nsmb2PowerupCheat::SuperStar)) {
                mStopStarmanRequested.store(true, std::memory_order_release);
            } else if (prev == static_cast<uint8_t>(Nsmb2PowerupCheat::GoldBlock)) {
                mRemoveGoldBlockRequested.store(true, std::memory_order_release);
            }
            // Stepping left in Settings goes Mega(6)->5->4->3->2->1->Off(0) while paused,
            // so request Mega cleanup whenever landing on Off (only acts on players in
            // mMegaAppliedMask who currently have curPowerup == 5).
            if (clamped == static_cast<uint8_t>(Nsmb2PowerupCheat::Off)) {
                mStopMegaRequested.store(true, std::memory_order_release);
            }
        }
    }

    [[nodiscard]] uint8_t SelectPowerup() const noexcept {
        return mSelectPowerup.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool HandlesPc(uint32_t pc) const noexcept {
        return pc == nsmb2_cheats::kCheatPowerupStepPc ||
               pc == nsmb2_cheats::kCheatFallbackTickPreHookPc ||
               pc == nsmb2_cheats::kCheatModelSetPowerupHookPc ||
               pc == nsmb2_cheats::kCheatModelStartMegaBlinkHookPc ||
               pc == nsmb2_cheats::kCheatModelStopMegaBlinkHookPc ||
               pc == nsmb2_cheats::kCheatModelGetWorldScaleHookPc;
    }

    [[nodiscard]] bool ShouldUpdate() const noexcept {
        return PauseTimerEnabled() || EffectiveHideTimerEnabled() || SelectPowerup() != 0U ||
               mTimerRestorePending.load(std::memory_order_acquire) ||
               mStopStarmanRequested.load(std::memory_order_acquire) ||
               mRemoveGoldBlockRequested.load(std::memory_order_acquire) ||
               mStopMegaRequested.load(std::memory_order_acquire) ||
               mPostRestoreProbePending.load(std::memory_order_acquire) ||
               mPendingStopStarmanMask != 0U ||
               mPendingRemoveGoldBlockMask != 0U ||
               mPendingStopMegaMask != 0U ||
               mMegaFallbackCount != 0U ||
               mStats.FallbackHookPatched ||
               mStats.MegaFallbackHooksPatched;
    }

    void ResetIdleState() noexcept {
        ClearTransientCourseState();
        mPatternScanAttempted = false;
        mResolvedRegion = Nsmb2BuildRegion::Unknown;
        mAddrs = {};
        mStats.AddrsResolved = false;
        mStats.PatternScanFallback = false;
        mStats.FallbackHookPatched = false;
        mStats.MegaFallbackHooksPatched = false;
        mTimerHideAddrReady.store(false, std::memory_order_release);
        mPostRestoreProbePending.store(false, std::memory_order_release);
        mWeHidTimerPane = false;
        ClearMegaFallbackModelMgrs();
    }

    void NoteStateRestored() noexcept {
        // Keep mAddrs/mResolvedRegion (loaded code.bin addresses never change across
        // savestate loads) and schedule a one-shot probe of restored guest vtable
        // slots so savestates taken during Mega Mushroom or fallback hooks stay safe
        // even if all cheats are currently Off.
        ClearTransientCourseState();
        ClearMegaFallbackModelMgrs();
        // A restored savestate or NSO Rewind snapshot may have been captured while
        // Level timer was hidden (N_TimerAll_00 bit 0 == 0 in guest RAM). When the
        // timer is currently enabled, arm a one-shot restore so the next Course
        // frame restores bit 0 (safely skipping Toad Houses and mMode == 2 layouts).
        mWeHidTimerPane = true;
        if (!EffectiveHideTimerEnabled()) {
            mTimerRestorePending.store(true, std::memory_order_release);
        }
        mLastSeenWorldMapGen = 0U;
        mStats.FallbackHookPatched = false;
        mStats.MegaFallbackHooksPatched = false;
        mPostRestoreProbePending.store(true, std::memory_order_release);
    }

    // Allows host unit tests to inject a verified or mock CheatAddresses table directly.
    void SetAddressesForTest(const nsmb2_cheats::CheatAddresses& addrs) noexcept {
        mAddrs = addrs;
        mStats.AddrsResolved = addrs.Valid;
        mStats.PatternScanFallback = addrs.FromPatternScan;
        mTimerHideAddrReady.store(
            addrs.Valid && addrs.PlaySceneTop1PInstance != 0U, std::memory_order_release);
        mPatternScanAttempted = true;
    }

    // Per-frame update called from Nsmb2CheatsUpdate on the guest thread.
    template <typename Memory>
    void Update(Memory& mem, const Nsmb2BuildInfo* build,
                const Nsmb2UiGuestSnapshot& snap, bool coopWipePatched) noexcept {
        if (!ShouldUpdate()) {
            return;
        }
        EnsureAddressesResolved(mem, build);
        if (!mAddrs.Valid) {
            mPostRestoreProbePending.store(false, std::memory_order_release);
            return;
        }
        if (mPostRestoreProbePending.exchange(false, std::memory_order_acq_rel)) {
            ProbeRestoredGuestHooks(mem);
        }

        // Pull any host-thread option-change cleanup flags onto the game thread.
        if (mStopStarmanRequested.exchange(false, std::memory_order_acq_rel)) {
            mPendingStopStarmanMask |= mStarmanAppliedMask;
            mStarmanAppliedMask = 0U;
        }
        if (mRemoveGoldBlockRequested.exchange(false, std::memory_order_acq_rel)) {
            mPendingRemoveGoldBlockMask |= mGoldBlockAppliedMask;
            mGoldBlockAppliedMask = 0U;
        }
        if (mStopMegaRequested.exchange(false, std::memory_order_acq_rel)) {
            mPendingStopMegaMask |= mMegaAppliedMask;
            mMegaAppliedMask = 0U;
        }
        if (mTimerResetRequested.exchange(false, std::memory_order_acq_rel)) {
            ResetTimerLatch();
        }

        // Determine current scene (prefer already-read snapshot; fall back to direct
        // guest read so modded/fan-translated ROMs without Nsmb2UiAddressTable work!).
        Nsmb2SceneId curScene = Nsmb2SceneId::Unknown;
        bool isToadHouse = false;
        bool netCoopActive = false;
        if (snap.Valid) {
            curScene = snap.Scene;
            isToadHouse = snap.IsToadHouse;
            netCoopActive = snap.NetCoopActive;
        } else {
            uint16_t rawScene = 0xFFFFU;
            if (mem.Read16(mAddrs.SceneMgrStateAddr + nsmb2_cheats::Offsets::kSceneMgrCurrentId,
                           &rawScene)) {
                curScene = static_cast<Nsmb2SceneId>(rawScene);
            }
            if (curScene == Nsmb2SceneId::Course && mAddrs.AreaTaskInstance != 0U) {
                uint32_t areaPtr = 0U;
                uint8_t toadFlag = 0U;
                if (mem.Read32(mAddrs.AreaTaskInstance, &areaPtr) &&
                    nsmb2_cheats::detail::IsValidGuestPtr(areaPtr) &&
                    mem.Read8(areaPtr + nsmb2_cheats::Offsets::kAreaTaskToadHouseFlag, &toadFlag)) {
                    isToadHouse = (toadFlag != 0U);
                }
            }
            if (mAddrs.NetGameMgrInstance != 0U) {
                uint32_t netPtr = 0U;
                uint32_t netState = 0U;
                if (mem.Read32(mAddrs.NetGameMgrInstance, &netPtr) &&
                    nsmb2_cheats::detail::IsValidGuestPtr(netPtr) &&
                    mem.Read32(netPtr + nsmb2_cheats::Offsets::kNetMgrState, &netState)) {
                    netCoopActive = (netState == nsmb2_cheats::Offsets::kNetStateCoop);
                }
            }
        }

        if (curScene != Nsmb2SceneId::Course) {
            ResetTimerLatch();
            mStarmanAppliedMask = 0U;
            mGoldBlockAppliedMask = 0U;
            mMegaAppliedMask = 0U;
            mPendingStopStarmanMask = 0U;
            mPendingRemoveGoldBlockMask = 0U;
            mPendingStopMegaMask = 0U;
            mWeHidTimerPane = false;
            ClearMegaFallbackModelMgrs();
            mTimerRestorePending.store(false, std::memory_order_release);
            SyncMegaModelFallbackHooks(mem, false);
            if (curScene == Nsmb2SceneId::CourseSelect) {
                SyncWorldMapSafePowerup(mem, netCoopActive);
            }
        } else {
            UpdatePauseTimer(mem);
            UpdateHideTimer(mem, isToadHouse);
            ReconcileMegaFallbackPlayers(mem);
            SyncMegaModelFallbackHooks(mem, true);
        }

        SyncFallbackHook(mem, coopWipePatched);
    }

    // Invoked at entry to CourseScene::draw (kBgDrawPreHookPc) so Hide Level Timer
    // clears N_TimerAll_00 bit 0 BEFORE Frame 1 renders (zero 1-frame flash!).
    template <typename Memory>
    void OnCourseDrawPreHook(const Memory& mem) noexcept {
        if (!EffectiveHideTimerEnabled() || !mAddrs.Valid || mAddrs.PlaySceneTop1PInstance == 0U) {
            return;
        }
        (void)ApplyHideTimerPaneVisibility(mem, false, false);
    }

    // Runs at WipeMgr::calc (both 1P Solo and 2P Co-op) or fallback tick pre-hook.
    // Returns either the first guest power-up function PC (via GuestCallChain) or
    // resumePc unchanged when no power-up action is needed this frame.
    template <typename Memory>
    [[nodiscard]] uint32_t TryRunPowerupHook(
        uint32_t* r, Memory& mem, uint32_t resumePc, bool isPaused) noexcept {
        if (r == nullptr || !mAddrs.Valid || mPowerupChain.Active()) {
            return resumePc;
        }
        // Pull pending host-thread cleanup flags in case option changed mid-frame.
        if (mStopStarmanRequested.exchange(false, std::memory_order_acq_rel)) {
            mPendingStopStarmanMask |= mStarmanAppliedMask;
            mStarmanAppliedMask = 0U;
        }
        if (mRemoveGoldBlockRequested.exchange(false, std::memory_order_acq_rel)) {
            mPendingRemoveGoldBlockMask |= mGoldBlockAppliedMask;
            mGoldBlockAppliedMask = 0U;
        }
        if (mStopMegaRequested.exchange(false, std::memory_order_acq_rel)) {
            mPendingStopMegaMask |= mMegaAppliedMask;
            mMegaAppliedMask = 0U;
        }

        const uint8_t desiredOpt = SelectPowerup();
        if (desiredOpt == 0U &&
            mPendingStopStarmanMask == 0U &&
            mPendingRemoveGoldBlockMask == 0U &&
            mPendingStopMegaMask == 0U) {
            return resumePc;
        }
        if (isPaused) {
            return resumePc;
        }

        // Only run on the top WipeMgr instance when called from WipeMgr::calc so
        // we execute strictly once per frame (never twice for sTop + sBottom).
        if (mAddrs.WipeMgrTopInstance != 0U) {
            uint32_t topWipePtr = 0U;
            if (mem.Read32(mAddrs.WipeMgrTopInstance, &topWipePtr) &&
                nsmb2_cheats::detail::IsValidGuestPtr(topWipePtr) &&
                r[0] != topWipePtr) {
                return resumePc;
            }
        }

        using Off = nsmb2_cheats::Offsets;
        uint16_t rawScene = 0xFFFFU;
        if (!mem.Read16(mAddrs.SceneMgrStateAddr + Off::kSceneMgrCurrentId, &rawScene) ||
            static_cast<Nsmb2SceneId>(rawScene) != Nsmb2SceneId::Course) {
            return resumePc;
        }

        // Never interfere during Goal Pole / Castle Axe time-bonus tally or stage clear.
        uint32_t scCoursePtr = 0U;
        if (mAddrs.ScCourseInstance != 0U &&
            mem.Read32(mAddrs.ScCourseInstance, &scCoursePtr) &&
            nsmb2_cheats::detail::IsValidGuestPtr(scCoursePtr)) {
            uint8_t tallyActive = 0U;
            if (mem.Read8(scCoursePtr + Off::kScCourseTimeBonusActive, &tallyActive) &&
                tallyActive != 0U) {
                return resumePc;
            }
        }

        bool isToadHouse = false;
        if (mAddrs.AreaTaskInstance != 0U) {
            uint32_t areaPtr = 0U;
            uint8_t toadFlag = 0U;
            if (mem.Read32(mAddrs.AreaTaskInstance, &areaPtr) &&
                nsmb2_cheats::detail::IsValidGuestPtr(areaPtr) &&
                mem.Read8(areaPtr + Off::kAreaTaskToadHouseFlag, &toadFlag)) {
                isToadHouse = (toadFlag != 0U);
            }
        }

        bool netCoopActive = false;
        if (mAddrs.NetGameMgrInstance != 0U) {
            uint32_t netPtr = 0U;
            uint32_t netState = 0U;
            if (mem.Read32(mAddrs.NetGameMgrInstance, &netPtr) &&
                nsmb2_cheats::detail::IsValidGuestPtr(netPtr) &&
                mem.Read32(netPtr + Off::kNetMgrState, &netState)) {
                netCoopActive = (netState == Off::kNetStateCoop);
            }
        }

        uint32_t playerMgrPtr = 0U;
        if (!mem.Read32(mAddrs.PlayerMgrInstance, &playerMgrPtr) ||
            !nsmb2_cheats::detail::IsValidGuestPtr(playerMgrPtr)) {
            return resumePc;
        }

        const auto desired = static_cast<Nsmb2PowerupCheat>(desiredOpt);
        const uint32_t playerCount = netCoopActive ? 2U : 1U;
        mQueueCount = 0U;
        mQueueIndex = 0U;
        bool queuedStopMegaBgm = false;

        for (uint32_t idx = 0U; idx < playerCount; ++idx) {
            const uint8_t playerBit = static_cast<uint8_t>(1U << idx);
            uint32_t playerPtr = 0U;
            if (!mem.Read32(playerMgrPtr + Off::kPlayerMgrPlayers + idx * 4U, &playerPtr) ||
                !nsmb2_cheats::detail::IsValidGuestPtr(playerPtr)) {
                continue;
            }

            // Per-player safety guards: skip dead, pipe/door/goal/cutscene, bubble,
            // or already transforming players cleanly without crashing or softlocking.
            uint32_t flags0 = 0U;
            uint32_t flags2 = 0U;
            uint32_t flags5 = 0U;
            uint8_t curPowerup = 0xFFU;
            uint8_t nextPowerup = 0xFFU;
            if (!mem.Read32(playerPtr + Off::kPlayerFlags0, &flags0) ||
                !mem.Read32(playerPtr + Off::kPlayerFlags2, &flags2) ||
                !mem.Read32(playerPtr + Off::kPlayerFlags5, &flags5) ||
                !mem.Read8(playerPtr + Off::kPlayerPowerup, &curPowerup) ||
                !mem.Read8(playerPtr + Off::kPlayerNextPowerup, &nextPowerup)) {
                continue;
            }
            if ((flags0 & Off::kPlayerFlag0UnsafeMask) != 0U ||
                (flags2 & Off::kPlayerFlag2Bubble) != 0U ||
                curPowerup != nextPowerup ||
                curPowerup > 7U) {
                continue;
            }

            uint32_t vtablePtr = 0U;
            if (!mem.Read32(playerPtr, &vtablePtr) ||
                !nsmb2_cheats::detail::IsValidGuestPtr(vtablePtr)) {
                continue;
            }

            // 1. Clean up prior Starman if user switched away from Super Star.
            if ((mPendingStopStarmanMask & playerBit) != 0U) {
                mPendingStopStarmanMask = static_cast<uint8_t>(mPendingStopStarmanMask & ~playerBit);
                uint32_t starTimerRaw = 0U;
                uint32_t stopStarPc = 0U;
                if (mem.Read32(playerPtr + Off::kPlayerStarTimer, &starTimerRaw) &&
                    static_cast<int32_t>(starTimerRaw) > 0 &&
                    mem.Read32(vtablePtr + Off::kPlayerVtableStopStarman, &stopStarPc) &&
                    nsmb2_cheats::detail::IsValidGuestPtr(stopStarPc)) {
                    EnqueueCall(stopStarPc, playerPtr, 0U, 0U, 1U);
                }
            }

            // 2. Clean up prior Gold Block helmet if user switched away from Gold Block.
            const bool hasGoldBlock =
                (flags5 & (Off::kPlayerFlag5GoldBlock | Off::kPlayerFlag5GoldBlock2)) != 0U;
            bool queuedGoldBlockRemoval = false;
            if ((mPendingRemoveGoldBlockMask & playerBit) != 0U) {
                mPendingRemoveGoldBlockMask =
                    static_cast<uint8_t>(mPendingRemoveGoldBlockMask & ~playerBit);
                if (hasGoldBlock && mAddrs.RemoveGoldBlockPc != 0U) {
                    EnqueueCall(mAddrs.RemoveGoldBlockPc, playerPtr, 0U, 0U, 3U);
                    queuedGoldBlockRemoval = true;
                }
            }

            // Helper: cleanly exit Mega Mario / Mega Luigi (stop Mega BGM, stop Mega
            // blink on ModelMgr, zero mMegaTimer, and request transition to targetSuit).
            const auto queueLeaveMega = [&](uint8_t targetSuit) noexcept {
                if (!queuedStopMegaBgm && mAddrs.PlayerMgrStopMegaBgmPc != 0U) {
                    EnqueueCall(mAddrs.PlayerMgrStopMegaBgmPc, playerMgrPtr, 0U, 0U, 1U);
                    queuedStopMegaBgm = true;
                }
                uint32_t modelMgrPtr = 0U;
                uint32_t modelVt = 0U;
                uint32_t stopBlinkPc = 0U;
                if (mem.Read32(playerPtr + Off::kPlayerModelMgr, &modelMgrPtr) &&
                    nsmb2_cheats::detail::IsValidGuestPtr(modelMgrPtr)) {
                    uint32_t body4 = 0U;
                    const bool hasMegaModel =
                        mem.Read32(modelMgrPtr + Off::kModelMgrBodySlot4, &body4) &&
                        body4 != 0U;
                    if (hasMegaModel &&
                        mem.Read32(modelMgrPtr, &modelVt) &&
                        nsmb2_cheats::detail::IsValidGuestPtr(modelVt) &&
                        mem.Read32(modelVt + Off::kModelMgrVtableStopMega, &stopBlinkPc)) {
                        const uint32_t callPc =
                            (stopBlinkPc == nsmb2_cheats::kCheatModelStopMegaBlinkHookPc)
                                ? mAddrs.ModelStopMegaBlinkOrigPc
                                : stopBlinkPc;
                        if (nsmb2_cheats::detail::IsValidGuestPtr(callPc)) {
                            EnqueueCall(callPc, modelMgrPtr, 0U, 0U, 1U);
                        }
                    } else {
                        (void)mem.Write8(modelMgrPtr + Off::kModelMgrMegaBlinking, 0U);
                    }
                }
                (void)mem.Write32(playerPtr + Off::kPlayerMegaTimer, 0U);
                if (mAddrs.RequestPowerupChangePc != 0U) {
                    EnqueueCall(mAddrs.RequestPowerupChangePc, playerPtr, targetSuit, 0U, 2U);
                }
            };

            // 3. Clean up prior cheat-granted Mega Mushroom when switched to Off.
            if ((mPendingStopMegaMask & playerBit) != 0U) {
                mPendingStopMegaMask = static_cast<uint8_t>(mPendingStopMegaMask & ~playerBit);
                if (desired == Nsmb2PowerupCheat::Off && curPowerup == 5U) {
                    queueLeaveMega(1U);
                    continue;
                }
            }

            if (desired == Nsmb2PowerupCheat::Off) {
                continue;
            }

            const bool isSuitOption =
                desiredOpt >= static_cast<uint8_t>(Nsmb2PowerupCheat::Small) &&
                desiredOpt <= static_cast<uint8_t>(Nsmb2PowerupCheat::InvincibilityLeaf);

            if (isSuitOption) {
                const uint8_t targetSuit = static_cast<uint8_t>(desiredOpt - 1U); // 0..7
                if (targetSuit == 5U) {
                    SyncMegaModelFallbackHooks(mem, true);
                }
                if (curPowerup == 5U && targetSuit != 5U) {
                    // NSMB2's Mega Shrink state (transition 11, EUR 0x00274A30) always
                    // ends by hardcoding mModelMgr->setPowerup(1) (Super). For Fire (2),
                    // Super Leaf (4), Gold Flower (6), and Invincibility Leaf (7), shrink
                    // cleanly to Super (1) first so TryRunPowerupHook immediately applies
                    // targetSuit with the exact matching 3D model & material on the next
                    // playable frame! Small (0) and Mini (3) use transition 0 directly.
                    const uint8_t leaveTarget =
                        (targetSuit == 0U || targetSuit == 3U) ? targetSuit : uint8_t{1U};
                    queueLeaveMega(leaveTarget);
                } else if (targetSuit == 5U && hasGoldBlock) {
                    // Mega Mushroom and Gold Block are mutually exclusive
                    // (canEquipGoldBlock forbids Mega); remove Gold Block first,
                    // then grow to Mega cleanly on the next frame!
                    if (!queuedGoldBlockRemoval && mAddrs.RemoveGoldBlockPc != 0U) {
                        EnqueueCall(mAddrs.RemoveGoldBlockPc, playerPtr, 0U, 0U, 3U);
                    }
                } else if (curPowerup != targetSuit) {
                    if (mAddrs.RequestPowerupChangePc != 0U) {
                        EnqueueCall(mAddrs.RequestPowerupChangePc, playerPtr, targetSuit, 0U, 2U);
                        if (targetSuit == 5U) {
                            mMegaAppliedMask |= playerBit;
                        }
                    }
                } else if (targetSuit == 5U) {
                    mMegaAppliedMask |= playerBit;
                    // Keep Mega Mushroom timer safely above the 200-frame blink warning
                    // while Mega Mushroom remains selected (stops automatically at Goal Pole).
                    uint32_t megaRaw = 0U;
                    if (mem.Read32(playerPtr + Off::kPlayerMegaTimer, &megaRaw) &&
                        static_cast<int32_t>(megaRaw) < Off::kMegaRefreshFloor) {
                        if (mem.Write32(playerPtr + Off::kPlayerMegaTimer,
                                        static_cast<uint32_t>(Off::kMegaDefaultFrames))) {
                            ++mStats.PowerupMegaRefreshes;
                        }
                    }
                }
            } else if (desired == Nsmb2PowerupCheat::SuperStar) {
                if (curPowerup == 5U) {
                    // PlayerObject::startStarman ignores Starman during Mega; shrink to
                    // Super first and grant Starman cleanly on the next playable frame.
                    queueLeaveMega(1U);
                } else {
                    uint32_t starRaw = 0U;
                    if (mem.Read32(playerPtr + Off::kPlayerStarTimer, &starRaw)) {
                        const int32_t starFrames = static_cast<int32_t>(starRaw);
                        if (starFrames <= 0) {
                            uint32_t startStarPc = 0U;
                            if (mem.Read32(vtablePtr + Off::kPlayerVtableStartStarman, &startStarPc) &&
                                nsmb2_cheats::detail::IsValidGuestPtr(startStarPc)) {
                                const uint32_t silent = (idx != 0U) ? 1U : 0U;
                                EnqueueCall(startStarPc, playerPtr, silent,
                                            static_cast<uint32_t>(Off::kStarDefaultFrames), 3U);
                                mStarmanAppliedMask |= playerBit;
                            }
                        } else if (starFrames < Off::kStarRefreshFloor) {
                            if (mem.Write32(playerPtr + Off::kPlayerStarTimer,
                                            static_cast<uint32_t>(Off::kStarRefreshValue))) {
                                ++mStats.PowerupStarRefreshes;
                            }
                            mStarmanAppliedMask |= playerBit;
                        } else {
                            mStarmanAppliedMask |= playerBit;
                        }
                    }
                }
            } else if (desired == Nsmb2PowerupCheat::GoldBlock) {
                if (isToadHouse) {
                    continue;
                }
                if (curPowerup == 5U) {
                    queueLeaveMega(1U);
                } else if (!hasGoldBlock) {
                    if (mAddrs.EquipGoldBlockPc != 0U) {
                        // r1 is isAreaCarryOver (NOT silent): passing 1 skips
                        // initializing mGoldBlockCoins=100, ORs 0x10 into the
                        // spawned Gold Block actor settings, and skips the
                        // equip state! Always pass (0, 0) for both P1 and P2.
                        EnqueueCall(mAddrs.EquipGoldBlockPc, playerPtr, 0U, 0U, 3U);
                        mGoldBlockAppliedMask |= playerBit;
                    }
                } else {
                    uint16_t coins = 0U;
                    if (mem.Read16(playerPtr + Off::kPlayerGoldBlockCoins, &coins) &&
                        coins < Off::kGoldBlockRefreshFloor) {
                        if (mem.Write16(playerPtr + Off::kPlayerGoldBlockCoins,
                                        Off::kGoldBlockDefaultCoins)) {
                            ++mStats.PowerupGoldBlockRefreshes;
                        }
                    }
                    mGoldBlockAppliedMask |= playerBit;
                }
            }
        }

        if (mQueueCount == 0U) {
            return resumePc;
        }
        if (!mPowerupChain.Begin(r, resumePc, 0U)) {
            ++mStats.ChainFaults;
            mQueueCount = 0U;
            return resumePc;
        }
        return DispatchNextQueuedCall(r);
    }

    template <typename GuestState, typename Memory>
    bool ExecuteHook(uint32_t pc, GuestState& state, Memory& mem,
                     uint32_t* nextPc, bool isPaused = false,
                     const Nsmb2BuildInfo* build = nullptr) noexcept {
        if (!HandlesPc(pc) || state.r == nullptr) {
            return false;
        }
        if (!mAddrs.Valid) {
            EnsureAddressesResolved(mem, build);
        }
        uint32_t target = 0U;
        if (pc == nsmb2_cheats::kCheatPowerupStepPc) {
            target = OnPowerupStepReturn(state.r);
        } else if (pc == nsmb2_cheats::kCheatFallbackTickPreHookPc) {
            if (mAddrs.FallbackWipeCalcOrigPc == 0U) {
                return false;
            }
            target = TryRunPowerupHook(state.r, mem, mAddrs.FallbackWipeCalcOrigPc, isPaused);
        } else if (pc == nsmb2_cheats::kCheatModelSetPowerupHookPc) {
            target = OnModelSetPowerupPre(state.r, mem);
        } else if (pc == nsmb2_cheats::kCheatModelStartMegaBlinkHookPc) {
            target = OnModelStartMegaBlinkPre(state.r, mem);
        } else if (pc == nsmb2_cheats::kCheatModelStopMegaBlinkHookPc) {
            target = OnModelStopMegaBlinkPre(state.r, mem);
        } else if (pc == nsmb2_cheats::kCheatModelGetWorldScaleHookPc) {
            target = OnModelGetWorldScalePre(state.r, mem);
        }
        if (target == 0U) {
            return false;
        }
        state.r[15] = target;
        if (nextPc != nullptr) {
            *nextPc = target;
        }
        return true;
    }

    [[nodiscard]] size_t FormatPerfMetrics(char* out, size_t size) const noexcept {
        if (out == nullptr || size == 0U) {
            return 0U;
        }
        if (!PauseTimerEnabled() && !HideTimerEnabled() && SelectPowerup() == 0U &&
            mStats.TimerFreezeWrites == 0U && mStats.TimerHideWrites == 0U &&
            mStats.PowerupCallsDispatched == 0U) {
            return 0U;
        }
        const int n = std::snprintf(
            out, size,
            "nsmb2_cheats=1 pause_t=%d hide_t=%d pow=%u scan=%d "
            "t_frz=%llu t_hide=%llu p_calls=%llu",
            PauseTimerEnabled() ? 1 : 0,
            HideTimerEnabled() ? 1 : 0,
            static_cast<unsigned>(SelectPowerup()),
            mStats.PatternScanFallback ? 1 : 0,
            static_cast<unsigned long long>(mStats.TimerFreezeWrites),
            static_cast<unsigned long long>(mStats.TimerHideWrites),
            static_cast<unsigned long long>(mStats.PowerupCallsDispatched));
        if (n <= 0) {
            return 0U;
        }
        return static_cast<size_t>(n) < size ? static_cast<size_t>(n) : (size - 1U);
    }

  private:
    struct PendingGuestCall {
        uint32_t TargetPc = 0U;
        std::array<uint32_t, 3U> Args{};
        uint8_t ArgCount = 0U;
    };

    static constexpr size_t kMaxQueuedCalls = 12U;

    void EnqueueCall(uint32_t targetPc, uint32_t a0, uint32_t a1, uint32_t a2,
                     uint8_t argCount) noexcept {
        if (targetPc == 0U || mQueueCount >= kMaxQueuedCalls) {
            return;
        }
        PendingGuestCall& c = mCallQueue[mQueueCount++];
        c.TargetPc = targetPc;
        c.Args = {a0, a1, a2};
        c.ArgCount = argCount;
    }

    [[nodiscard]] uint32_t DispatchNextQueuedCall(uint32_t* r) noexcept {
        while (mQueueIndex < mQueueCount) {
            const PendingGuestCall& c = mCallQueue[mQueueIndex++];
            const std::span<const uint32_t> args(c.Args.data(), c.ArgCount);
            const uint32_t callPc = mPowerupChain.Call(
                r, c.TargetPc, nsmb2_cheats::kCheatPowerupStepPc, args);
            if (callPc != 0U) {
                ++mStats.PowerupCallsDispatched;
                return callPc;
            }
            ++mStats.ChainFaults;
        }
        mQueueCount = 0U;
        mQueueIndex = 0U;
        return mPowerupChain.Finish(r, true);
    }

    [[nodiscard]] uint32_t OnPowerupStepReturn(uint32_t* r) noexcept {
        if (!mPowerupChain.Active()) {
            ++mStats.ChainFaults;
            return 0U;
        }
        (void)mPowerupChain.Returned(r);
        return DispatchNextQueuedCall(r);
    }

    void ResetTimerLatch() noexcept {
        mHasLatchedTimer = false;
        mLatchedTimerTicks = 0U;
        mLatchedTimerPtr = 0U;
    }

    void ClearTransientCourseState() noexcept {
        ResetTimerLatch();
        mPowerupChain = {};
        mQueueCount = 0U;
        mQueueIndex = 0U;
        mStarmanAppliedMask = 0U;
        mGoldBlockAppliedMask = 0U;
        mMegaAppliedMask = 0U;
        mPendingStopStarmanMask = 0U;
        mPendingRemoveGoldBlockMask = 0U;
        mPendingStopMegaMask = 0U;
        mTimerRestorePending.store(false, std::memory_order_release);
        mStopStarmanRequested.store(false, std::memory_order_release);
        mRemoveGoldBlockRequested.store(false, std::memory_order_release);
        mStopMegaRequested.store(false, std::memory_order_release);
        mTimerResetRequested.store(false, std::memory_order_release);
    }

    template <typename Memory>
    void EnsureAddressesResolved(const Memory& mem, const Nsmb2BuildInfo* build) noexcept {
        if (build != nullptr && build->Region != Nsmb2BuildRegion::Unknown) {
            if (mResolvedRegion == build->Region && mAddrs.Valid) {
                return;
            }
            if (const auto* table = nsmb2_cheats::FindCheatAddresses(build->Region);
                table != nullptr) {
                mAddrs = *table;
                mResolvedRegion = build->Region;
                mStats.AddrsResolved = true;
                mStats.PatternScanFallback = false;
                mTimerHideAddrReady.store(
                    mAddrs.Valid && mAddrs.PlaySceneTop1PInstance != 0U,
                    std::memory_order_release);
                return;
            }
        }
        if (mAddrs.Valid || mPatternScanAttempted) {
            return;
        }
        // Only run the one-shot fallback pattern scan once guest .text is mapped.
        uint32_t probeWord = 0U;
        if (!mem.Read32(0x00100000U, &probeWord)) {
            return;
        }
        mPatternScanAttempted = true;
        mAddrs = nsmb2_cheats::TryResolveCheatAddressesByPatternScan(mem);
        mStats.AddrsResolved = mAddrs.Valid;
        mStats.PatternScanFallback = mAddrs.Valid;
        mTimerHideAddrReady.store(
            mAddrs.Valid && mAddrs.PlaySceneTop1PInstance != 0U,
            std::memory_order_release);
    }

    template <typename Memory>
    void UpdatePauseTimer(const Memory& mem) noexcept {
        if (!PauseTimerEnabled() || mAddrs.StageTimerInstance == 0U) {
            ResetTimerLatch();
            return;
        }
        using Off = nsmb2_cheats::Offsets;

        // Guard Goal Pole / Castle Axe time-bonus tally on ScCourse (+0x180).
        if (mAddrs.ScCourseInstance != 0U) {
            uint32_t scPtr = 0U;
            uint8_t tallyActive = 0U;
            if (mem.Read32(mAddrs.ScCourseInstance, &scPtr) &&
                nsmb2_cheats::detail::IsValidGuestPtr(scPtr) &&
                mem.Read8(scPtr + Off::kScCourseTimeBonusActive, &tallyActive) &&
                tallyActive != 0U) {
                ResetTimerLatch();
                return;
            }
        }

        uint32_t timerPtr = 0U;
        if (!mem.Read32(mAddrs.StageTimerInstance, &timerPtr) ||
            !nsmb2_cheats::detail::IsValidGuestPtr(timerPtr)) {
            ResetTimerLatch();
            return;
        }

        uint32_t stopFlags = 0U;
        uint8_t enabled = 0U;
        uint32_t ticks = 0U;
        if (!mem.Read32(timerPtr + Off::kStageTimerStopFlags, &stopFlags) ||
            !mem.Read8(timerPtr + Off::kStageTimerEnabled, &enabled) ||
            !mem.Read32(timerPtr + Off::kStageTimerRemainingTicks, &ticks)) {
            return;
        }

        // Release latch cleanly on Toad House / disabled timer / Goal Clear / zero timer.
        if (enabled == 0U || ticks == 0U || (stopFlags & Off::kStageTimerGoalStopBit) != 0U) {
            ResetTimerLatch();
            return;
        }

        // During temporary non-goal stopFlags (pipe warp, boss intro, power-up freeze),
        // skip writes while preserving the latched value so no second is lost.
        if (stopFlags != 0U) {
            return;
        }

        const uint32_t displayedSeconds = (ticks + 0x0FFFU) >> 12U;
        const uint32_t alignedTicks = displayedSeconds << 12U;
        if (!mHasLatchedTimer || timerPtr != mLatchedTimerPtr || ticks > mLatchedTimerTicks) {
            // Re-latch on course entry or whenever Coin Rush +100s/+10s bonuses add time.
            mLatchedTimerPtr = timerPtr;
            mLatchedTimerTicks = alignedTicks;
            mHasLatchedTimer = true;
        }

        if (ticks != mLatchedTimerTicks) {
            if (mem.Write32(timerPtr + Off::kStageTimerRemainingTicks, mLatchedTimerTicks)) {
                ++mStats.TimerFreezeWrites;
            }
        }
    }

    template <typename Memory>
    bool ApplyHideTimerPaneVisibility(
        const Memory& mem, bool showTimer, bool isToadHouse) noexcept {
        if (mAddrs.PlaySceneTop1PInstance == 0U) {
            return false;
        }
        using Off = nsmb2_cheats::Offsets;
        uint32_t topHudPtr = 0U;
        uint32_t timerPanePtr = 0U;
        if (!mem.Read32(mAddrs.PlaySceneTop1PInstance, &topHudPtr) ||
            !nsmb2_cheats::detail::IsValidGuestPtr(topHudPtr) ||
            !mem.Read32(topHudPtr + Off::kPlaySceneTopTimerPane, &timerPanePtr) ||
            !nsmb2_cheats::detail::IsValidGuestPtr(timerPanePtr)) {
            return false;
        }
        if (showTimer) {
            if (!mWeHidTimerPane) {
                return false;
            }
            uint32_t mode = 0U;
            if (isToadHouse ||
                (mem.Read32(topHudPtr + Off::kPlaySceneTopMode, &mode) && mode == 2U)) {
                mWeHidTimerPane = false;
                return false;
            }
        }
        uint8_t flags = 0U;
        if (!mem.Read8(timerPanePtr + Off::kLytPaneFlagsOff, &flags)) {
            return false;
        }
        const bool isVisible = (flags & Off::kLytPaneVisibleBit) != 0U;
        if (showTimer == isVisible) {
            if (showTimer) {
                mWeHidTimerPane = false;
            }
            return false;
        }
        const uint8_t nextFlags = showTimer
            ? static_cast<uint8_t>(flags | Off::kLytPaneVisibleBit)
            : static_cast<uint8_t>(flags & ~Off::kLytPaneVisibleBit);
        if (!mem.Write8(timerPanePtr + Off::kLytPaneFlagsOff, nextFlags)) {
            return false;
        }
        if (showTimer) {
            mWeHidTimerPane = false;
            ++mStats.TimerRestoreWrites;
        } else {
            mWeHidTimerPane = true;
            ++mStats.TimerHideWrites;
        }
        return true;
    }

    template <typename Memory>
    void UpdateHideTimer(const Memory& mem, bool isToadHouse) noexcept {
        if (EffectiveHideTimerEnabled()) {
            mTimerRestorePending.store(false, std::memory_order_release);
            (void)ApplyHideTimerPaneVisibility(mem, false, isToadHouse);
        } else if (mTimerRestorePending.exchange(false, std::memory_order_acq_rel)) {
            (void)ApplyHideTimerPaneVisibility(mem, true, isToadHouse);
        }
    }

    template <typename Memory>
    void SyncWorldMapSafePowerup(const Memory& mem, bool netCoopActive) noexcept {
        if (mAddrs.GameInfoInstance == 0U) {
            return;
        }
        const uint32_t gen = mPowerupConfigGen.load(std::memory_order_acquire);
        if (gen == 0U || gen == mLastSeenWorldMapGen) {
            return;
        }
        mLastSeenWorldMapGen = gen;

        const auto desired = static_cast<Nsmb2PowerupCheat>(SelectPowerup());
        // Only write World-Map-safe vanilla suits (Small=0, Super=1, Fire=2, Mini=3,
        // SuperLeaf=4) to GameInfo; InvincibilityLeaf (7) maps to SuperLeaf (4) on
        // the map so World Map saves never persist a non-vanilla suit 7 (the Course
        // hook immediately grants InvincibilityLeaf on entry). Mega/GoldFlower/
        // SuperStar/GoldBlock are strictly course-only.
        uint8_t mapSuit = 0xFFU;
        switch (desired) {
        case Nsmb2PowerupCheat::Small:             mapSuit = 0U; break;
        case Nsmb2PowerupCheat::SuperMushroom:     mapSuit = 1U; break;
        case Nsmb2PowerupCheat::FireFlower:        mapSuit = 2U; break;
        case Nsmb2PowerupCheat::MiniMushroom:      mapSuit = 3U; break;
        case Nsmb2PowerupCheat::SuperLeaf:         mapSuit = 4U; break;
        case Nsmb2PowerupCheat::InvincibilityLeaf: mapSuit = 4U; break;
        default:                                   return;
        }

        uint32_t giPtr = 0U;
        if (!mem.Read32(mAddrs.GameInfoInstance, &giPtr) ||
            !nsmb2_cheats::detail::IsValidGuestPtr(giPtr)) {
            return;
        }
        using Off = nsmb2_cheats::Offsets;
        bool wrote = mem.Write8(giPtr + Off::kGameInfoPowerupP1, mapSuit);
        if (netCoopActive) {
            wrote = mem.Write8(giPtr + Off::kGameInfoPowerupP2, mapSuit) || wrote;
        }
        if (wrote) {
            ++mStats.WorldMapPowerupSyncs;
        }
    }

    template <typename Memory>
    void SyncFallbackHook(Memory& mem, bool coopWipePatched) noexcept {
        const bool wantFallback =
            !coopWipePatched &&
            mAddrs.FallbackWipeCalcOrigPc != 0U &&
            mAddrs.FallbackWipeCalcSlot0 != 0U &&
            (SelectPowerup() != 0U ||
             mPendingStopStarmanMask != 0U ||
             mPendingRemoveGoldBlockMask != 0U ||
             mPendingStopMegaMask != 0U);

        if (wantFallback) {
            if (!mStats.FallbackHookPatched) {
                const starboard::coop::SlotPatchSpec s0{
                    mAddrs.FallbackWipeCalcSlot0, mAddrs.FallbackWipeCalcOrigPc,
                    nsmb2_cheats::kCheatFallbackTickPreHookPc};
                const auto r0 = starboard::coop::ApplySlotPatch(mem, s0);
                bool ok = (r0 == starboard::coop::SlotState::Patched);
                if (ok && mAddrs.FallbackWipeCalcSlot1 != 0U) {
                    const starboard::coop::SlotPatchSpec s1{
                        mAddrs.FallbackWipeCalcSlot1, mAddrs.FallbackWipeCalcOrigPc,
                        nsmb2_cheats::kCheatFallbackTickPreHookPc};
                    (void)starboard::coop::ApplySlotPatch(mem, s1);
                }
                mStats.FallbackHookPatched = ok;
            }
        } else if (mStats.FallbackHookPatched && !mPowerupChain.Active()) {
            const starboard::coop::SlotPatchSpec s0{
                mAddrs.FallbackWipeCalcSlot0, mAddrs.FallbackWipeCalcOrigPc,
                nsmb2_cheats::kCheatFallbackTickPreHookPc};
            const auto r0 = starboard::coop::RevertSlotPatch(mem, s0);
            if (mAddrs.FallbackWipeCalcSlot1 != 0U) {
                const starboard::coop::SlotPatchSpec s1{
                    mAddrs.FallbackWipeCalcSlot1, mAddrs.FallbackWipeCalcOrigPc,
                    nsmb2_cheats::kCheatFallbackTickPreHookPc};
                (void)starboard::coop::RevertSlotPatch(mem, s1);
            }
            mStats.FallbackHookPatched = (r0 == starboard::coop::SlotState::Patched);
        }
    }

    // Mega Mushroom fallback vtable hooks (for courses without Player/Mario_Big):
    //   1. dPlayerModel_c::setPowerup (+0x5C): if powerup==5 and BodyModels[4] is NULL,
    //      redirect to Super (1) so normal Mario/Luigi meshes render with zero NULL deref
    //      and zero destructor double-free, while tracking modelMgr for 3.5x scaling.
    //   2. dPlayerModel_c::startMegaBlink (+0x7C) & stopMegaBlink (+0x80): skip when
    //      BodyModels[4] is NULL so blinking/exit never dereferences a missing Mega mesh.
    //   3. dPlayerModel_c::getWorldScale (+0x94): when modelMgr is in fallback mode,
    //      redirect r0 so `ldrb r0, [r0, #0x1C]` reads byte 0x05 from `cmp r0, #5`
    //      at ModelGetWorldScaleOrigPc+0x10 and natively returns 3.5f in s0!
    void ClearMegaFallbackModelMgrs() noexcept {
        mMegaFallbackModelMgrs = {};
        mMegaFallbackCount = 0U;
    }

    void AddMegaFallbackModelMgr(uint32_t modelMgr) noexcept {
        if (!nsmb2_cheats::detail::IsValidGuestPtr(modelMgr)) {
            return;
        }
        for (size_t i = 0U; i < mMegaFallbackCount; ++i) {
            if (mMegaFallbackModelMgrs[i] == modelMgr) {
                return;
            }
        }
        if (mMegaFallbackCount < mMegaFallbackModelMgrs.size()) {
            mMegaFallbackModelMgrs[mMegaFallbackCount++] = modelMgr;
        } else {
            mMegaFallbackModelMgrs[0] = mMegaFallbackModelMgrs[1];
            mMegaFallbackModelMgrs[1] = modelMgr;
        }
    }

    void RemoveMegaFallbackModelMgr(uint32_t modelMgr) noexcept {
        for (size_t i = 0U; i < mMegaFallbackCount; ++i) {
            if (mMegaFallbackModelMgrs[i] == modelMgr) {
                for (size_t j = i + 1U; j < mMegaFallbackCount; ++j) {
                    mMegaFallbackModelMgrs[j - 1U] = mMegaFallbackModelMgrs[j];
                }
                --mMegaFallbackCount;
                mMegaFallbackModelMgrs[mMegaFallbackCount] = 0U;
                return;
            }
        }
    }

    [[nodiscard]] bool HasMegaFallbackModelMgr(uint32_t modelMgr) const noexcept {
        for (size_t i = 0U; i < mMegaFallbackCount; ++i) {
            if (mMegaFallbackModelMgrs[i] == modelMgr) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] std::array<starboard::coop::SlotPatchSpec, 4U>
    MegaModelFallbackSpecs() const noexcept {
        using Off = nsmb2_cheats::Offsets;
        return {{
            {mAddrs.ModelVtableAddr + Off::kModelVtableSetPowerupOff,
             mAddrs.ModelSetPowerupOrigPc, nsmb2_cheats::kCheatModelSetPowerupHookPc},
            {mAddrs.ModelVtableAddr + Off::kModelVtableStartMegaBlinkOff,
             mAddrs.ModelStartMegaBlinkOrigPc, nsmb2_cheats::kCheatModelStartMegaBlinkHookPc},
            {mAddrs.ModelVtableAddr + Off::kModelVtableStopMegaBlinkOff,
             mAddrs.ModelStopMegaBlinkOrigPc, nsmb2_cheats::kCheatModelStopMegaBlinkHookPc},
            {mAddrs.ModelVtableAddr + Off::kModelVtableGetWorldScaleOff,
             mAddrs.ModelGetWorldScaleOrigPc, nsmb2_cheats::kCheatModelGetWorldScaleHookPc},
        }};
    }

    template <typename Memory>
    void ProbeRestoredGuestHooks(const Memory& mem) noexcept {
        if (mAddrs.FallbackWipeCalcSlot0 != 0U) {
            uint32_t w0 = 0U;
            if (mem.Read32(mAddrs.FallbackWipeCalcSlot0, &w0) &&
                w0 == nsmb2_cheats::kCheatFallbackTickPreHookPc) {
                mStats.FallbackHookPatched = true;
            }
        }
        if (mAddrs.ModelVtableAddr != 0U) {
            for (const auto& spec : MegaModelFallbackSpecs()) {
                uint32_t val = 0U;
                if (mem.Read32(spec.Slot, &val) && val == spec.Synthetic) {
                    mStats.MegaFallbackHooksPatched = true;
                    break;
                }
            }
        }
    }

    template <typename Memory>
    [[nodiscard]] bool AnyCoursePlayerMegaOrPending(const Memory& mem) const noexcept {
        if (mAddrs.PlayerMgrInstance == 0U) {
            return false;
        }
        using Off = nsmb2_cheats::Offsets;
        uint32_t playerMgrPtr = 0U;
        if (!mem.Read32(mAddrs.PlayerMgrInstance, &playerMgrPtr) ||
            !nsmb2_cheats::detail::IsValidGuestPtr(playerMgrPtr)) {
            return false;
        }
        for (uint32_t idx = 0U; idx < 2U; ++idx) {
            uint32_t playerPtr = 0U;
            if (!mem.Read32(playerMgrPtr + Off::kPlayerMgrPlayers + idx * 4U, &playerPtr) ||
                !nsmb2_cheats::detail::IsValidGuestPtr(playerPtr)) {
                continue;
            }
            uint8_t curPowerup = 0U;
            uint8_t nextPowerup = 0U;
            if ((mem.Read8(playerPtr + Off::kPlayerPowerup, &curPowerup) && curPowerup == 5U) ||
                (mem.Read8(playerPtr + Off::kPlayerNextPowerup, &nextPowerup) && nextPowerup == 5U)) {
                return true;
            }
        }
        return false;
    }

    template <typename Memory>
    void SyncMegaModelFallbackHooks(Memory& mem, bool inCourse) noexcept {
        const bool canPatch =
            mAddrs.ModelVtableAddr != 0U &&
            mAddrs.ModelSetPowerupOrigPc != 0U &&
            mAddrs.ModelStartMegaBlinkOrigPc != 0U &&
            mAddrs.ModelStopMegaBlinkOrigPc != 0U &&
            mAddrs.ModelGetWorldScaleOrigPc != 0U;
        if (!canPatch) {
            return;
        }
        const bool megaSelected =
            SelectPowerup() == static_cast<uint8_t>(Nsmb2PowerupCheat::MegaMushroom);
        const bool wantPatched =
            inCourse && (megaSelected || mMegaFallbackCount != 0U ||
                         AnyCoursePlayerMegaOrPending(mem));
        const auto specs = MegaModelFallbackSpecs();
        if (wantPatched) {
            if (mStats.MegaFallbackHooksPatched) {
                return;
            }
            bool allOk = true;
            for (const auto& spec : specs) {
                if (starboard::coop::ApplySlotPatch(mem, spec) != starboard::coop::SlotState::Patched) {
                    allOk = false;
                }
            }
            if (!allOk) {
                bool anyStillPatched = false;
                for (const auto& spec : specs) {
                    if (starboard::coop::RevertSlotPatch(mem, spec) == starboard::coop::SlotState::Patched) {
                        anyStillPatched = true;
                    }
                }
                mStats.MegaFallbackHooksPatched = anyStillPatched;
                return;
            }
            mStats.MegaFallbackHooksPatched = true;
        } else if (mStats.MegaFallbackHooksPatched && !mPowerupChain.Active()) {
            bool anyStillPatched = false;
            for (const auto& spec : specs) {
                if (starboard::coop::RevertSlotPatch(mem, spec) == starboard::coop::SlotState::Patched) {
                    anyStillPatched = true;
                }
            }
            mStats.MegaFallbackHooksPatched = anyStillPatched;
        }
    }

    template <typename Memory>
    void ReconcileMegaFallbackPlayers(const Memory& mem) noexcept {
        if (!mStats.MegaFallbackHooksPatched || mAddrs.PlayerMgrInstance == 0U) {
            return;
        }
        using Off = nsmb2_cheats::Offsets;
        uint32_t playerMgrPtr = 0U;
        if (!mem.Read32(mAddrs.PlayerMgrInstance, &playerMgrPtr) ||
            !nsmb2_cheats::detail::IsValidGuestPtr(playerMgrPtr)) {
            return;
        }
        for (uint32_t idx = 0U; idx < 2U; ++idx) {
            uint32_t playerPtr = 0U;
            if (!mem.Read32(playerMgrPtr + Off::kPlayerMgrPlayers + idx * 4U, &playerPtr) ||
                !nsmb2_cheats::detail::IsValidGuestPtr(playerPtr)) {
                continue;
            }
            uint32_t modelMgrPtr = 0U;
            uint8_t curPowerup = 0U;
            if (!mem.Read32(playerPtr + Off::kPlayerModelMgr, &modelMgrPtr) ||
                !nsmb2_cheats::detail::IsValidGuestPtr(modelMgrPtr) ||
                !mem.Read8(playerPtr + Off::kPlayerPowerup, &curPowerup)) {
                continue;
            }
            if (curPowerup == 5U) {
                uint32_t megaArch = 0U;
                uint32_t body4 = 0U;
                uint32_t head4 = 0U;
                const bool missingMega =
                    !mem.Read32(modelMgrPtr + Off::kModelMgrMegaArchive, &megaArch) ||
                    megaArch == 0U ||
                    !mem.Read32(modelMgrPtr + Off::kModelMgrBodySlot4, &body4) ||
                    body4 == 0U ||
                    !mem.Read32(modelMgrPtr + Off::kModelMgrHeadSlot4, &head4) ||
                    head4 == 0U;
                if (missingMega) {
                    AddMegaFallbackModelMgr(modelMgrPtr);
                } else {
                    RemoveMegaFallbackModelMgr(modelMgrPtr);
                }
            }
            // Note: Do NOT remove modelMgrPtr here when curPowerup != 5U! During Mega
            // Grow & Mega Shrink animations, PlayerObject flips mPowerup (+0x11F1)
            // before/while mScale animates against 3.5x world scale; OnModelSetPowerupPre
            // (dPlayerModel_c::setPowerup +0x5C) owns adding/removing modelMgrPtr in
            // exact 1-frame lockstep with NSMB2's model & mScale reset!
        }
    }

    template <typename Memory>
    [[nodiscard]] uint32_t OnModelSetPowerupPre(uint32_t* r, const Memory& mem) noexcept {
        if (mAddrs.ModelSetPowerupOrigPc == 0U) {
            return 0U;
        }
        using Off = nsmb2_cheats::Offsets;
        const uint32_t modelMgr = r[0];
        const uint32_t powerup = r[1];
        if (powerup == 5U && nsmb2_cheats::detail::IsValidGuestPtr(modelMgr)) {
            uint32_t megaArch = 0U;
            uint32_t body4 = 0U;
            uint32_t head4 = 0U;
            const bool missingMega =
                !mem.Read32(modelMgr + Off::kModelMgrMegaArchive, &megaArch) ||
                megaArch == 0U ||
                !mem.Read32(modelMgr + Off::kModelMgrBodySlot4, &body4) ||
                body4 == 0U ||
                !mem.Read32(modelMgr + Off::kModelMgrHeadSlot4, &head4) ||
                head4 == 0U;
            if (missingMega) {
                AddMegaFallbackModelMgr(modelMgr);
                r[1] = 1U; // Super Mario/Luigi normal model (always loaded!)
                ++mStats.MegaModelFallbacks;
            } else {
                RemoveMegaFallbackModelMgr(modelMgr);
            }
        } else {
            RemoveMegaFallbackModelMgr(modelMgr);
        }
        return mAddrs.ModelSetPowerupOrigPc;
    }

    template <typename Memory>
    [[nodiscard]] uint32_t OnModelStartMegaBlinkPre(uint32_t* r, const Memory& mem) noexcept {
        if (mAddrs.ModelStartMegaBlinkOrigPc == 0U) {
            return 0U;
        }
        using Off = nsmb2_cheats::Offsets;
        uint32_t body4 = 0U;
        if (!nsmb2_cheats::detail::IsValidGuestPtr(r[0]) ||
            !mem.Read32(r[0] + Off::kModelMgrBodySlot4, &body4) ||
            body4 == 0U) {
            return r[14]; // Skip missing Mega model blink safely.
        }
        return mAddrs.ModelStartMegaBlinkOrigPc;
    }

    template <typename Memory>
    [[nodiscard]] uint32_t OnModelStopMegaBlinkPre(uint32_t* r, Memory& mem) noexcept {
        if (mAddrs.ModelStopMegaBlinkOrigPc == 0U) {
            return 0U;
        }
        using Off = nsmb2_cheats::Offsets;
        uint32_t body4 = 0U;
        if (!nsmb2_cheats::detail::IsValidGuestPtr(r[0]) ||
            !mem.Read32(r[0] + Off::kModelMgrBodySlot4, &body4) ||
            body4 == 0U) {
            if (nsmb2_cheats::detail::IsValidGuestPtr(r[0])) {
                (void)mem.Write8(r[0] + Off::kModelMgrMegaBlinking, 0U);
            }
            return r[14]; // Skip missing Mega model stop-blink safely.
        }
        return mAddrs.ModelStopMegaBlinkOrigPc;
    }

    template <typename Memory>
    [[nodiscard]] uint32_t OnModelGetWorldScalePre(uint32_t* r, const Memory& mem) noexcept {
        if (mAddrs.ModelGetWorldScaleOrigPc == 0U) {
            return 0U;
        }
        if (HasMegaFallbackModelMgr(r[0]) && mAddrs.ModelGetWorldScaleOrigPc >= 0x0CU) {
            // At ModelGetWorldScaleOrigPc + 0x10 lies `cmp r0, #5` (0xE3500005), whose
            // little-endian byte 0 is literally 0x05. Passing r0 = origPc - 0x0C makes
            // `ldrb r0, [r0, #0x1C]` read that 0x05 and natively load 3.5f into s0!
            uint8_t immByte = 0U;
            if (mem.Read8(mAddrs.ModelGetWorldScaleOrigPc + 0x10U, &immByte) &&
                immByte == 0x05U) {
                r[0] = mAddrs.ModelGetWorldScaleOrigPc - 0x0CU;
            }
        }
        return mAddrs.ModelGetWorldScaleOrigPc;
    }

    std::atomic<bool> mPauseTimerEnabled{false};
    std::atomic<bool> mHideTimerEnabled{false};
    std::atomic<bool> mHudShowTimer{true};
    std::atomic<uint8_t> mSelectPowerup{0U};
    std::atomic<uint32_t> mPowerupConfigGen{0U};
    std::atomic<bool> mTimerRestorePending{false};
    std::atomic<bool> mTimerResetRequested{false};
    std::atomic<bool> mStopStarmanRequested{false};
    std::atomic<bool> mRemoveGoldBlockRequested{false};
    std::atomic<bool> mStopMegaRequested{false};
    std::atomic<bool> mTimerHideAddrReady{false};
    std::atomic<bool> mPostRestoreProbePending{false};

    Nsmb2BuildRegion mResolvedRegion = Nsmb2BuildRegion::Unknown;
    bool mPatternScanAttempted = false;
    bool mWeHidTimerPane = false;
    nsmb2_cheats::CheatAddresses mAddrs{};

    bool mHasLatchedTimer = false;
    uint32_t mLatchedTimerTicks = 0U;
    uint32_t mLatchedTimerPtr = 0U;
    uint32_t mLastSeenWorldMapGen = 0U;

    uint8_t mStarmanAppliedMask = 0U;
    uint8_t mGoldBlockAppliedMask = 0U;
    uint8_t mMegaAppliedMask = 0U;
    uint8_t mPendingStopStarmanMask = 0U;
    uint8_t mPendingRemoveGoldBlockMask = 0U;
    uint8_t mPendingStopMegaMask = 0U;
    std::array<uint32_t, 2U> mMegaFallbackModelMgrs{};
    size_t mMegaFallbackCount = 0U;

    starboard::coop::GuestCallChain mPowerupChain{};
    std::array<PendingGuestCall, kMaxQueuedCalls> mCallQueue{};
    size_t mQueueCount = 0U;
    size_t mQueueIndex = 0U;

    Stats mStats{};
};

} // namespace StarboardTitle
