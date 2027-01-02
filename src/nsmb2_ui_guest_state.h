#pragma once

// Verified guest-memory UI state and SaveData reader for New Super Mario Bros. 2
// (BIGRED, Nintendo EAD). Pure header-only with zero guest-input synthesis.
//
// Threading model (starboard_title_overlay.h):
//   - Game thread calls ReadNsmb2UiGuestSnapshot(memory, addrs) inside
//     Nsmb2CheatsUpdate() and publishes via PublishNsmb2UiGuestSnapshot().
//   - Host frame thread reads the latest lock-free snapshot via
//     LoadNsmb2UiGuestSnapshot() inside HandleInput() / Draw().

#include "nsmb2_build_signatures.h"
#include "starboard_guest_channel.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace StarboardTitle {

// Verified NSMB2 ActorProfileId scene identifiers (identical across all 10
// worldwide builds: Standard EUR/USA/JPN 0x005EF06C, Standard KOR/TWN 0x005EF0A4,
// Gold/Special Edition EUR/USA/JPN/KOR/TWN 0x005F014C).
enum class Nsmb2SceneId : uint16_t {
    Unknown = 0xFFFFU,
    Boot = 1U,
    StartUp = 4U,
    TitleMenu = 5U,
    OpeningDemo = 6U,
    CoinRushMenu = 7U,
    CoinRushMiiSelect = 8U,
    CoinRushResult = 9U,
    Matching = 10U,
    PiaErr = 11U,
    Shop = 12U,
    PackSelect = 13U,
    Congratulation = 14U,
    ExceedCoinNum = 15U,
    Course = 16U,
    CourseIn = 17U,
    CourseSelect = 18U,
    GameOver = 19U,
};

// Common sead::StateMgr lifecycle states shared by TitleModeSelect, PlayerSelect,
// MarioSelect, FileSelect, Option, and CommonWindowA (LayoutWindow base 0x0038F5F8).
enum class Nsmb2PanelLifecycle : uint8_t {
    Hidden = 0U,
    Opening = 1U,
    Active = 2U,
    Closing = 3U,
    SubState = 4U, // Non-hidden subclass state (e.g., FileSelect Copy/Delete confirm)
};

[[nodiscard]] constexpr bool IsPanelVisible(Nsmb2PanelLifecycle state) noexcept {
    return state != Nsmb2PanelLifecycle::Hidden;
}

// Player-configurable Reserve Item drop trigger for full controllers
// (single sideways Joy-Cons always use X in active course gameplay).
enum class Nsmb2ReserveItemTrigger : uint8_t {
    DpadUp  = 0U, // Default: D-Pad Up drops Reserve Item (Left Stick Up enters doors/vines/pipes)
    StickUp = 1U, // Flipped: Left Stick Up drops Reserve Item (D-Pad Up enters doors/vines/pipes)
    Minus   = 2U, // Minus (-) drops Reserve Item (both D-Pad Up and Left Stick Up stay movement)
    R3      = 3U, // Right Stick click (R3) drops Reserve Item (both D-Pad Up and Left Stick Up stay movement)
};

[[nodiscard]] constexpr Nsmb2ReserveItemTrigger Nsmb2ReserveItemTriggerFromSettingIndex(
    int valueIndex) noexcept {
    switch (valueIndex) {
    case 1: return Nsmb2ReserveItemTrigger::StickUp;
    case 2: return Nsmb2ReserveItemTrigger::Minus;
    case 3: return Nsmb2ReserveItemTrigger::R3;
    default: return Nsmb2ReserveItemTrigger::DpadUp;
    }
}

// Left Stick Up activation threshold for Nsmb2ReserveItemTrigger::StickUp:
// requires >= 50% upward travel (matching TitleOverlayButtonsFromGuestPad's
// 78/156 threshold) strictly inside the upper +-45 degree cone (Y >= |X|) so
// horizontal / shallow-diagonal movement never drops a stored item accidentally.
inline constexpr float kNsmb2StickUpReserveThreshold = 0.50F;
inline constexpr int16_t kNsmb2CirclePadUpReserveThreshold = 78;

[[nodiscard]] constexpr bool IsNsmb2StickUpReserveActive(float stickX, float stickY) noexcept {
    const float ax = stickX < 0.0F ? -stickX : stickX;
    return stickY >= kNsmb2StickUpReserveThreshold && stickY >= ax;
}

[[nodiscard]] constexpr bool IsNsmb2CirclePadUpReserveActive(
    int16_t circleX, int16_t circleY) noexcept {
    const int32_t ax = circleX < 0 ? -static_cast<int32_t>(circleX) : static_cast<int32_t>(circleX);
    const int32_t y = static_cast<int32_t>(circleY);
    return y >= static_cast<int32_t>(kNsmb2CirclePadUpReserveThreshold) && y >= ax;
}

// Verified per-build (5 Standard + 5 Gold/Special Edition) UI state addresses.
struct Nsmb2UiAddressTable {
    bool Supported = false;

    // SceneMgr::sState (+0x00 creating, +0x08 nextSceneId, +0x0A currentSceneId, +0x0C prevSceneId)
    uint32_t SceneMgrStateAddr = 0U;

    // Base sead::StateID::cNull and LayoutWindow StateID* globals (.data / .bss)
    uint32_t StateIdNull = 0U;
    uint32_t StateIdHidden = 0U;
    uint32_t StateIdOpening = 0U;
    uint32_t StateIdActive = 0U;
    uint32_t StateIdClosing = 0U;
    uint32_t StateIdEnd = 0U;
    uint32_t StateIdInit = 0U;

    // UI manager sead::SingletonDisposer sInstance pointers (.data)
    uint32_t TitleModeSelectInstance = 0U;
    uint32_t PlayerSelectInstance = 0U;
    uint32_t MarioSelectInstance = 0U;
    uint32_t FileSelectInstance = 0U;
    uint32_t OptionInstance = 0U;
    uint32_t CommonWindowAInstance = 0U;
    uint32_t CourseSelectInstance = 0U;

    // Authoritative in-course Star Coin & Stage singletons (verified EUR v0
    // StarCoin_00::onEnter 0x0034E8B8..0x0034E968, 0x004AD410, 0x004A1F68):
    //   - ScCourse::sInstance (+0xB8 + i = int8_t collector player ID, -1 if uncollected)
    //   - CourseInfo::sInstance (+0x11 = world 0..8, +0x12 = course 0..30)
    //   - GameData::sInstance (+0x1DC worlds 0..7 nibbles, +0x260 world 8 nibbles)
    uint32_t ScCourseInstance = 0U;
    uint32_t CourseInfoInstance = 0U;

    // dNetGameMgr::sInstance (+0x10 mState == 50 in active 2P co-op)
    uint32_t NetGameMgrInstance = 0U;

    // GameData / SaveDataMgr::sInstance (+0x4C0 = 9-bit unlocked worlds bitmask, verified 0x0035FE44)
    uint32_t GameDataInstance = 0U;

    // SaveMgr::sInstance (+0x150 activeSlot) and SaveBufferPtr ([ptr] + 0x10 = SaveData*)
    uint32_t SaveMgrInstance = 0U;
    uint32_t SaveBufferPtr = 0U;

    // OpeningDemoMgr::sInstance (+0x10 mode: 0=OpeningDemo cutscene, 1=Title;
    // +0x3158 frame counter; +0x6578 endPhase; +0x6590 endDelay)
    uint32_t OpeningDemoMgrInstance = 0U;

    // Dual-screen WipeMgr singletons (verified EUR v0 0x002554D8..0x00255648 &
    // 0x0043759C..0x00437724):
    //   - WipeMgrTopInstance    (0x005EC250) = Scene-transition WipeMgr
    //   - WipeMgrBottomInstance (0x005EC254) = In-course Area/Pipe/Door WipeMgr
    // BOTH managers hold the active Top-screen fader at +0x04 (11-entry Top pool
    // +0x0C..+0x34, incl. WipeWave_00 at +0x28) and the active Bottom-screen fader
    // at +0x08 (11-entry Bottom pool +0x38..+0x60). [fader + 0x05]: 0=FadeOut,
    // 1=Closed/Black, 2=FadeIn/IrisOpen, 3=Open/Idle.
    uint32_t WipeMgrTopInstance = 0U;
    uint32_t WipeMgrBottomInstance = 0U;

    // CoursePauseActor::sInstance / MapPauseMgr::sInstance ([mgr + 0x40] -> PauseTop_00*,
    // verified EUR v0 0x003CE4C0, 0x003CE90C, 0x002CF7EC, 0x002D0F0C).
    uint32_t CoursePauseMgrInstance = 0U;
    uint32_t MapPauseMgrInstance = 0U;

    // GameInfo::sInstance (+0x93 = P1 Reserve Item, +0x94 = P2 Reserve Item; 9 = None).
    uint32_t GameInfoInstance = 0U;

    // PlayerMgr::sInstance (+0x40 + idx*4 = PlayerObject*, verified across all 10 builds).
    uint32_t PlayerMgrInstance = 0U;

    // PlaySceneRadar_00::sInstance (+0x174 hasMidFlag, +0x18C courseLen, +0x194 midFlagProg,
    // +0x1AD valid, +0x1F4/+0x1F5 midFlagReached, +0x208 p1Prog, +0x22C visible; verified EUR
    // 0x0036C5E0..0x0036CBAC, KOR/TWN +0x40, Gold/Special +0x1070).
    uint32_t PlaySceneRadarInstance = 0U;
};

// Verified across EUR (CTR-P-ABEP), USA (CTR-P-ABEE), and JPN (CTR-P-ABEJ) code.bin
// builds (identical .data and .bss singleton / StateID addresses across all three).
inline constexpr Nsmb2UiAddressTable kNsmb2UiAddrsEurV0{
    true,
    0x005EE928U, // SceneMgr::sState
    0x005EC238U, // sead::StateID::cNull (verified EUR 0x00485144)
    0x00628BB4U, // LayoutWindow::State_Hidden / Wait (verified EUR 0x0038F650, 0x003672DC)
    0x00628BD8U, // LayoutWindow::State_Opening
    0x00628BFCU, // LayoutWindow::State_Active
    0x00628C20U, // LayoutWindow::State_Closing
    0x00628C44U, // LayoutWindow::State_End (CommonWindowA hidden/idle)
    0x00628C68U, // LayoutWindow::State_Init (PlaySceneInfoMeter hidden/idle)
    0x005EE008U, // TitleModeSelect::sInstance (ScTitleMenu Solo/Co-op/Options)
    0x005EE300U, // PlayerSelect::sInstance
    0x005EDF98U, // MarioSelect::sInstance
    0x005EDE58U, // FileSelect::sInstance
    0x005EE038U, // Option::sInstance
    0x005EC808U, // CommonWindowA::sInstance
    0x005ECAA0U, // CourseSelect::sInstance
    0x005E61E8U, // ScCourse::sInstance (+0xB8 + i = live Star Coin collector ID, +0xDF/+0xE0 = Reserve)
    0x005E6288U, // CourseInfo::sInstance (+0x11 = world, +0x12 = course)
    0x005EEF50U, // dNetGameMgr::sInstance
    0x005EC298U, // GameData::sInstance (+0x4C0 unlocked worlds bitmask, +0x31A Bowser clear)
    0x005EC33CU, // SaveMgr::sInstance
    0x005EC320U, // SaveBufferPtr
    0x005E5080U, // OpeningDemoMgr::sInstance
    0x005EC250U, // Scene-transition WipeMgr (+0x04 Top fader, +0x08 Bottom fader)
    0x005EC254U, // In-course Area/Pipe/Door WipeMgr (+0x04 Top fader, +0x08 Bottom fader; WipeWave_00)
    0x005E6048U, // CoursePauseActor::sInstance (+0x40 = PauseTop_00*)
    0x005E47D8U, // MapPauseMgr::sInstance (+0x40 = PauseTop_00*)
    0x005E6130U, // GameInfo::sInstance (+0x93 P1 Reserve Item, +0x94 P2 Reserve Item)
    0x005EA4C0U, // PlayerMgr::sInstance (+0x40 + idx*4 = PlayerObject*)
    0x005EE2A0U, // PlaySceneRadar_00::sInstance (live course progress bar)
};

inline constexpr Nsmb2UiAddressTable kNsmb2UiAddrsUsaV0 = kNsmb2UiAddrsEurV0;
inline constexpr Nsmb2UiAddressTable kNsmb2UiAddrsJpnV0 = kNsmb2UiAddrsEurV0;

// Verified across KOR (CTR-P-ABEK, 00040000000B8900) and TWN (CTR-P-ABEW, 00040000000B8A00)
// code.bin builds (identical .data and .bss singleton / StateID addresses across both).
inline constexpr Nsmb2UiAddressTable kNsmb2UiAddrsKorV0{
    true,
    0x005EE968U, // SceneMgr::sState (+0x40 vs EUR)
    0x005EC278U, // sead::StateID::cNull (+0x40 vs EUR)
    0x00628C2CU, // LayoutWindow::State_Hidden / Wait (+0x78 vs EUR)
    0x00628C50U, // LayoutWindow::State_Opening (+0x78 vs EUR)
    0x00628C74U, // LayoutWindow::State_Active (+0x78 vs EUR)
    0x00628C98U, // LayoutWindow::State_Closing (+0x78 vs EUR)
    0x00628CBCU, // LayoutWindow::State_End (+0x78 vs EUR)
    0x00628CE0U, // LayoutWindow::State_Init (+0x78 vs EUR)
    0x005EE048U, // TitleModeSelect::sInstance (+0x40 vs EUR)
    0x005EE340U, // PlayerSelect::sInstance (+0x40 vs EUR)
    0x005EDFD8U, // MarioSelect::sInstance (+0x40 vs EUR)
    0x005EDE98U, // FileSelect::sInstance (+0x40 vs EUR)
    0x005EE078U, // Option::sInstance (+0x40 vs EUR)
    0x005EC848U, // CommonWindowA::sInstance (+0x40 vs EUR)
    0x005ECAE0U, // CourseSelect::sInstance (+0x40 vs EUR)
    0x005E61E8U, // ScCourse::sInstance (+0x00 vs EUR)
    0x005E6288U, // CourseInfo::sInstance (+0x00 vs EUR)
    0x005EEF88U, // dNetGameMgr::sInstance (+0x38 vs EUR)
    0x005EC2D8U, // GameData::sInstance (+0x40 vs EUR)
    0x005EC37CU, // SaveMgr::sInstance (+0x40 vs EUR)
    0x005EC360U, // SaveBufferPtr (+0x40 vs EUR)
    0x005E5080U, // OpeningDemoMgr::sInstance (+0x00 vs EUR)
    0x005EC290U, // Scene-transition WipeMgr (+0x40 vs EUR)
    0x005EC294U, // In-course Area/Pipe/Door WipeMgr (+0x40 vs EUR)
    0x005E6048U, // CoursePauseActor::sInstance (+0x00 vs EUR)
    0x005E47D8U, // MapPauseMgr::sInstance (+0x00 vs EUR)
    0x005E6130U, // GameInfo::sInstance (+0x00 vs EUR)
    0x005EA500U, // PlayerMgr::sInstance (+0x40 vs EUR)
    0x005EE2E0U, // PlaySceneRadar_00::sInstance (+0x40 vs EUR)
};

inline constexpr Nsmb2UiAddressTable kNsmb2UiAddrsTwnV0 = kNsmb2UiAddrsKorV0;

// Verified across all 5 Gold / Special Edition code.bin builds:
//   - EUR Special Edition (CTR-P-BMAP, 0004000000137F00)
//   - USA Gold Edition    (CTR-P-BMAE, 0004000000137E00)
//   - JPN Gold Edition    (CTR-P-BMAJ, 0004000000137D00)
//   - KOR Gold Edition    (CTR-P-BMAK, 0004000000143300)
//   - TWN Gold Edition    (CTR-P-BMAW, 0004000000143400)
// (Identical .data 0x005DB000..0x00604020 and .bss 0x00605000..0x006C4DD4
// singleton / StateID addresses across all 5 Gold / Special builds.)
inline constexpr Nsmb2UiAddressTable kNsmb2UiAddrsGoldEdition{
    true,
    0x005EF998U, // SceneMgr::sState (+0x1070 vs EUR Std)
    0x005ED2A8U, // sead::StateID::cNull (+0x1070 vs EUR Std)
    0x00629F8CU, // LayoutWindow::State_Hidden / Wait (+0x13D8 vs EUR Std)
    0x00629FB0U, // LayoutWindow::State_Opening (+0x13D8 vs EUR Std)
    0x00629FD4U, // LayoutWindow::State_Active (+0x13D8 vs EUR Std)
    0x00629FF8U, // LayoutWindow::State_Closing (+0x13D8 vs EUR Std)
    0x0062A01CU, // LayoutWindow::State_End (+0x13D8 vs EUR Std)
    0x0062A040U, // LayoutWindow::State_Init (+0x13D8 vs EUR Std)
    0x005EF078U, // TitleModeSelect::sInstance (+0x1070 vs EUR Std)
    0x005EF370U, // PlayerSelect::sInstance (+0x1070 vs EUR Std)
    0x005EF008U, // MarioSelect::sInstance (+0x1070 vs EUR Std)
    0x005EEEC8U, // FileSelect::sInstance (+0x1070 vs EUR Std)
    0x005EF0A8U, // Option::sInstance (+0x1070 vs EUR Std)
    0x005ED878U, // CommonWindowA::sInstance (+0x1070 vs EUR Std)
    0x005EDB10U, // CourseSelect::sInstance (+0x1070 vs EUR Std)
    0x005E7210U, // ScCourse::sInstance (+0x1028 vs EUR Std)
    0x005E72B0U, // CourseInfo::sInstance (+0x1028 vs EUR Std)
    0x005F0030U, // dNetGameMgr::sInstance (+0x10E0 vs EUR Std)
    0x005ED308U, // GameData::sInstance (+0x1070 vs EUR Std)
    0x005ED3ACU, // SaveMgr::sInstance (+0x1070 vs EUR Std)
    0x005ED390U, // SaveBufferPtr (+0x1070 vs EUR Std)
    0x005E6080U, // OpeningDemoMgr::sInstance (+0x1000 vs EUR Std)
    0x005ED2C0U, // Scene-transition WipeMgr (+0x1070 vs EUR Std)
    0x005ED2C4U, // In-course Area/Pipe/Door WipeMgr (+0x1070 vs EUR Std)
    0x005E7048U, // CoursePauseActor::sInstance (+0x1000 vs EUR Std)
    0x005E57D8U, // MapPauseMgr::sInstance (+0x1000 vs EUR Std)
    0x005E7158U, // GameInfo::sInstance (+0x1028 vs EUR Std)
    0x005EB530U, // PlayerMgr::sInstance (+0x1070 vs EUR Std)
    0x005EF310U, // PlaySceneRadar_00::sInstance (+0x1070 vs EUR Std)
};

inline constexpr Nsmb2UiAddressTable kNsmb2UiAddrsEurSpecial = kNsmb2UiAddrsGoldEdition;
inline constexpr Nsmb2UiAddressTable kNsmb2UiAddrsUsaGold = kNsmb2UiAddrsGoldEdition;
inline constexpr Nsmb2UiAddressTable kNsmb2UiAddrsJpnGold = kNsmb2UiAddrsGoldEdition;
inline constexpr Nsmb2UiAddressTable kNsmb2UiAddrsKorGold = kNsmb2UiAddrsGoldEdition;
inline constexpr Nsmb2UiAddressTable kNsmb2UiAddrsTwnGold = kNsmb2UiAddrsGoldEdition;

struct Nsmb2UiRegionEntry {
    Nsmb2BuildRegion Region = Nsmb2BuildRegion::Unknown;
    Nsmb2UiAddressTable Addrs{};
};

inline constexpr std::array<Nsmb2UiRegionEntry, 10U> kNsmb2UiAddressTables{{
    {Nsmb2BuildRegion::Europe,           kNsmb2UiAddrsEurV0},
    {Nsmb2BuildRegion::NorthAmerica,     kNsmb2UiAddrsUsaV0},
    {Nsmb2BuildRegion::Japan,            kNsmb2UiAddrsJpnV0},
    {Nsmb2BuildRegion::Korea,            kNsmb2UiAddrsKorV0},
    {Nsmb2BuildRegion::Taiwan,           kNsmb2UiAddrsTwnV0},
    {Nsmb2BuildRegion::EuropeSpecial,    kNsmb2UiAddrsEurSpecial},
    {Nsmb2BuildRegion::NorthAmericaGold, kNsmb2UiAddrsUsaGold},
    {Nsmb2BuildRegion::JapanGold,        kNsmb2UiAddrsJpnGold},
    {Nsmb2BuildRegion::KoreaGold,        kNsmb2UiAddrsKorGold},
    {Nsmb2BuildRegion::TaiwanGold,       kNsmb2UiAddrsTwnGold},
}};

// Fail-closed regional UI address lookup (returns nullptr for Unknown or unverified builds).
[[nodiscard]] constexpr const Nsmb2UiAddressTable* FindNsmb2UiAddresses(
    Nsmb2BuildRegion region) noexcept {
    if (region == Nsmb2BuildRegion::Unknown) {
        return nullptr;
    }
    for (const auto& entry : kNsmb2UiAddressTables) {
        if (entry.Region == region && entry.Addrs.Supported) {
            return &entry.Addrs;
        }
    }
    return nullptr;
}

static_assert([]() constexpr {
    if (FindNsmb2UiAddresses(Nsmb2BuildRegion::Unknown) != nullptr) {
        return false;
    }
    for (const auto& build : kNsmb2KnownBuilds) {
        const Nsmb2UiAddressTable* a = FindNsmb2UiAddresses(build.Region);
        if (a == nullptr || !a->Supported) {
            return false;
        }
        const std::array<uint32_t, 23U> dataPtrs{{
            a->SceneMgrStateAddr, a->StateIdNull, a->TitleModeSelectInstance,
            a->PlayerSelectInstance, a->MarioSelectInstance, a->FileSelectInstance,
            a->OptionInstance, a->CommonWindowAInstance, a->CourseSelectInstance,
            a->ScCourseInstance, a->CourseInfoInstance, a->NetGameMgrInstance,
            a->GameDataInstance, a->SaveMgrInstance, a->SaveBufferPtr,
            a->OpeningDemoMgrInstance, a->WipeMgrTopInstance, a->WipeMgrBottomInstance,
            a->CoursePauseMgrInstance, a->MapPauseMgrInstance, a->GameInfoInstance,
            a->PlayerMgrInstance, a->PlaySceneRadarInstance,
        }};
        for (const uint32_t ptr : dataPtrs) {
            if (!build.IsDataAddress(ptr)) {
                return false;
            }
        }
        const std::array<uint32_t, 6U> bssStates{{
            a->StateIdHidden, a->StateIdOpening, a->StateIdActive,
            a->StateIdClosing, a->StateIdEnd, a->StateIdInit,
        }};
        const uint32_t bssLower = build.Segments.DataAddress + build.Segments.DataSize;
        for (const uint32_t ptr : bssStates) {
            if ((ptr & 3U) != 0U || ptr < bssLower || ptr >= 0x006C5000U) {
                return false;
            }
        }
        if (a->OpeningDemoMgrInstance != build.OpeningDemoMgrPtr) {
            return false;
        }
    }
    return true;
}(), "All 10 worldwide Nsmb2UiAddressTable entries must have valid .data/.bss addresses");

// Verified struct member offsets (common across regions for identical BIGRED layout classes).
namespace Nsmb2UiOffsets {
inline constexpr uint32_t kSceneMgrCurrentId = 0x0AU;
inline constexpr uint32_t kSceneMgrPrevId = 0x0CU;

// Common LayoutWindow::mStateMgr at +0x18 (verified 0x001386DC, 0x00485118, 0x0055FC2C):
//   +0x18: IStateFactory* mFactory
//   +0x1C: const StateID* mNextStateID (non-null only before first executeState)
//   +0x20: State* mCurrentState (non-null once running; [mCurrentState + 0x08] -> StateID*)
//   StateID layout: +0x04 = number (-1 for cNull), +0x20 = parent StateID*.
inline constexpr uint32_t kStateMgrOffset = 0x18U;
inline constexpr uint32_t kStateMgrNextStateId = 0x1CU;  // +0x18 + 0x04
inline constexpr uint32_t kStateMgrCurrentState = 0x20U; // +0x18 + 0x08
inline constexpr uint32_t kStateObjectStateId = 0x08U;   // State::getStateID (0x0055FC2C)
inline constexpr uint32_t kStateIdNumberOffset = 0x04U;
inline constexpr uint32_t kStateIdParentOffset = 0x20U;

// ButtonGroup::getSelectedButton (0x0038A59C): [group + 0x1CC] -> Button*, [btn + 0x3C] -> id.
inline constexpr uint32_t kButtonGroupSelectedPtr = 0x1CCU;
inline constexpr uint32_t kButtonIdOffset = 0x3CU;

// TitleModeSelect (0x005EE008, verified 0x003629A8..0x003631A0):
//   +0x0BA8: ButtonGroup (Solo/Co-op/Options), +0x0D88: choice, +0x0D8C: cursor.
inline constexpr uint32_t kTitleModeBtnGroup = 0x0BA8U;
inline constexpr uint32_t kTitleModeChoice = 0x0D88U;
inline constexpr uint32_t kTitleModeCursor = 0x0D8CU;

inline constexpr uint32_t kPlayerSelectBtnGroup = 0x0904U;
inline constexpr uint32_t kPlayerSelectChoice = 0x0AE4U;
inline constexpr uint32_t kPlayerSelectCursor = 0x0AE8U;

inline constexpr uint32_t kMarioSelectBtnGroup = 0x0B04U;
inline constexpr uint32_t kMarioSelectChoice = 0x0CE4U;
inline constexpr uint32_t kMarioSelectCursor = 0x0CE8U;

inline constexpr uint32_t kFileSelectBtnGroup = 0x2144U;

inline constexpr uint32_t kOptionBtnGroup = 0x0CC8U;
inline constexpr uint32_t kOptionControlsType = 0x0EA8U;
inline constexpr uint32_t kOptionSpotPass = 0x0EA9U;
inline constexpr uint32_t kOptionCursor = 0x0EACU;

inline constexpr uint32_t kCommonWindowNullPane = 0x0190U;    // nw::lyt::Pane* N_CommonW_00 (verified 0x00366180 + 0x50CEAC)
inline constexpr uint32_t kCommonWindowBtnArray = 0x0794U;    // Button[7], stride 0x1CC (verified 0x00367328)
inline constexpr uint32_t kCommonWindowBtnStride = 0x01CCU;
inline constexpr uint32_t kCommonWindowBtnCount = 7U;
inline constexpr uint32_t kCommonWindowMenuBtnStart = 2U;     // btn[2..5] = vertical menu IDs 6, 8, 10, 12
inline constexpr uint32_t kButtonFlagsOffset = 0x01C8U;       // Button::mFlags (verified 0x00367374 & 0x0038B678)
inline constexpr uint32_t kButtonFlagEnabled = 0x01U;         // bit 0: 1=enabled, 0=disabled/grayed (State_Ng)
inline constexpr uint32_t kCommonWindowBtnGroup = 0x1428U;
inline constexpr uint32_t kCommonWindowLayoutType = 0x1608U;
inline constexpr uint32_t kCommonWindowStyle = 0x1609U;
inline constexpr uint32_t kCommonWindowVisibleFlag = 0x160AU;
inline constexpr uint32_t kCommonWindowWaitSpinner = 0x160BU;

// ButtonGroup direct state offsets (verified 0x003662A8, 0x0038A59C, 0x0038A6C0, 0x0038AE1C):
//   +0x1CC: Button* mSelectedButton ([btn + 0x3C] -> button ID: 6=Continue, 8=Save/QuickSave, 10=Quit)
//   +0x1D4: Button* mFocusButton
//   +0x1DC: uint32_t mFlags (bit 1 = 0x02 Decided)
inline constexpr uint32_t kButtonGroupFocusPtr = 0x1D4U;
inline constexpr uint32_t kButtonGroupFlagsOff = 0x1DCU;
inline constexpr uint32_t kButtonGroupFlagDecided = 0x02U;
inline constexpr int32_t kCommonWindowBtnIdContinue = 6;
inline constexpr int32_t kCommonWindowBtnIdSave = 8;
inline constexpr int32_t kCommonWindowBtnIdQuit = 10;

// Verified 0x00497728 (GameData::isBowserCleared): [GameData + 0x31A] & 0x0D != 0 unlocks Save vs Quick Save.
inline constexpr uint32_t kGameDataBowserClearFlags = 0x031AU;
inline constexpr uint8_t kGameDataBowserClearMask = 0x0DU;
// Verified EUR 0x003CDD88..0x003CDE68 & 0x002C3208..0x002C3214: [GameData + 0x10]
// holds the last course outcome (0=none, 1=failed/exited, 2=normal clear, 3=secret clear).
inline constexpr uint32_t kGameDataCourseResultOff = 0x0010U;
inline constexpr uint32_t kGameDataCourseResultCleared = 2U;
inline constexpr uint32_t kGameDataCourseResultSecretCleared = 3U;
// Verified EUR MapPauseMenu::State_Saving::exec (0x0037EB4C): [GameData + 0x1052]
// holds the active save file slot (0..2), and [SaveMgr + 0x160] is nonzero while busy.
inline constexpr uint32_t kGameDataActiveSaveSlotOff = 0x1052U;
inline constexpr uint32_t kSaveMgrBusyOff = 0x0160U;
// Verified EUR MapPauseMenu vtable (0x005BF6A8, stored on [MapPauseMgr + 0x4C]
// once World Map Pause opens, and located in .rodata on Frame 0 via scan):
//   +0x44 = State_MainMenu::begin (0x0037ECC8)
//   +0x48 = State_MainMenu::exec  (0x0037EA00)
//   +0x90 = State_Saving::exec    (0x0037EAF4 -> prepareSave / copyToSaveBuffer / startSave)
inline constexpr uint32_t kMapPauseMgrMenuOff = 0x4CU;
inline constexpr uint32_t kMapPauseVtableMainBeginOff = 0x44U;
inline constexpr uint32_t kMapPauseVtableMainExecOff = 0x48U;
inline constexpr uint32_t kMapPauseVtableSavingExecOff = 0x90U;

// CourseSelect_00 offsets (verified across all 10 worldwide retail builds:
// EUR 0x0035FE44..0x003606A8, KOR/TWN, and all 5 Gold/Special Edition builds):
//   +0x0148: 9-entry nw::lyt::Bounding* array (B_OnOff_01,02,03,05,04,07,00,08,06)
//   +0x016C: 29-entry nw::lyt::Pane* null-pane array (N_W_00..08, N_WorldSelect_00)
//   +0x01E0: 88-entry nw::lyt::Pane* picture-pane array; [pane + 0xB7] & 1 = IsVisible.
//   +0x08B8: 9-entry Button array (stride 0x1CC; [btn + 0x34] = Bounding*, [btn + 0x3C] = worldId).
//   +0x18E4: ButtonGroup for World Select buttons (0..8).
inline constexpr uint32_t kCourseSelectBoundingArray = 0x0148U;
inline constexpr uint32_t kCourseSelectNullPaneArray = 0x016CU;
inline constexpr uint32_t kCourseSelectPaneArray = 0x01E0U;
inline constexpr uint32_t kCourseSelectBtnArray = 0x08B8U;
inline constexpr uint32_t kCourseSelectBtnGroup = 0x18E4U;
// Verified nw::lyt::Pane::CalculateMtx (0x00190D44 -> 0x0011DDB0) & Bounding::HitTest
// (0x0019571C): mGlbMtx[3][4] starts at pane + 0x80 (+0x8C = global X, +0x9C = global Y).
inline constexpr uint32_t kLytPaneGlbMtxTxOff = 0x008CU;
inline constexpr uint32_t kLytPaneGlbMtxTyOff = 0x009CU;
inline constexpr uint32_t kLytPaneFlagsOffset = 0x00B7U;
// Verified EUR 0x00582882 / KOR/TWN 0x00582A4E / Gold 0x00583A6E & 0x00583A62:
// maps internal World ID (0=W1..5=W6, 6=Mushroom, 7=Flower, 8=Star) -> B_OnOff / Button slot (0..8).
inline constexpr std::array<uint8_t, 9U> kCourseSelectWorldButtonIndex = {
    0U, 1U, 2U, 4U, 3U, 8U, 6U, 5U, 7U,
};
// Where each world's B_OnOff_0X must be, in 320x240 lower-screen units
// (CourseSelect_00.bclyt: B_OnOff_0X sits at (0, 0) inside N_W_0X, which sits
// inside N_WorldSelect_00 at (51, 17); screen = (160 + x, 120 - y)).
// World -> pane: W1..W6 = N_W_01..06, Mushroom = N_W_00, Flower = N_W_07,
// Star = N_W_08 (name table 0x00621020 filled at 0x00503018 in string order
// 0x00503318, picked by the world -> null-pane table 0x00582870 =
// {12, 3, 6, 9, 15, 18, 2, 21, 25}; bounding table 0x00620FD8 filled at
// 0x00502F9C in string order 0x005032A4, picked by 0x00582882 above).
// No CourseSelect_00 animation moves N_W_00..05, N_W_07 or any B_OnOff pane;
// CourseSelect_00_Star.bclan moves N_WorldSelect_00 to x = 56 and N_W_06 /
// N_W_08 to the top row / bottom-right. W-Star is off screen (361, 187) in
// the Star-Locked layout, so it has no on-screen locked center.
inline constexpr std::array<std::array<float, 2U>, 9U> kCourseSelectNodeStarLocked = {{
    {33.0F, 149.0F}, {81.0F, 110.0F}, {128.0F, 149.0F}, {176.0F, 110.0F}, {225.0F, 149.0F},
    {285.0F, 150.0F}, {81.0F, 188.0F}, {176.0F, 188.0F}, {361.0F, 187.0F},
}};
inline constexpr std::array<std::array<float, 2U>, 9U> kCourseSelectNodeStarUnlocked = {{
    {38.0F, 149.0F}, {86.0F, 110.0F}, {133.0F, 149.0F}, {181.0F, 110.0F}, {230.0F, 149.0F},
    {278.0F, 111.0F}, {86.0F, 188.0F}, {181.0F, 188.0F}, {277.0F, 187.0F},
}};
// Largest distance between a live B_OnOff center and its layout center that is
// still accepted (a 55x55 button; the layouts differ by 5 units in x).
inline constexpr float kCourseSelectNodeTolerance = 6.0F;

// True when a live B_OnOff_0X center (320x240 units) is where the layout puts
// world `worldId` in either the Star-Locked or the Star-Unlocked layout, and on
// screen. A pane matrix that was never computed, is stale, or belongs to a
// different pane (seen on a 100% save: W2 and W-Mushroom read as (160, ~117),
// the screen center) is rejected so callers fall back to the layout tables.
[[nodiscard]] constexpr bool IsPlausibleCourseSelectNode(uint32_t worldId, float sx, float sy) noexcept {
    if (worldId >= 9U || !(sx >= 16.0F && sx <= 304.0F && sy >= 90.0F && sy <= 220.0F)) {
        return false;
    }
    const auto near = [sx, sy](const std::array<float, 2U>& c) {
        const float dx = sx - c[0];
        const float dy = sy - c[1];
        return dx * dx + dy * dy <= kCourseSelectNodeTolerance * kCourseSelectNodeTolerance;
    };
    return near(kCourseSelectNodeStarLocked[worldId]) || near(kCourseSelectNodeStarUnlocked[worldId]);
}
// Verified EUR 0x003601D0 (identical across all 10 worldwide retail builds):
// [[GameDataInstance] + 0x0134] holds the live current World ID (0..8).
inline constexpr uint32_t kGameDataCurrentWorld = 0x0134U;
// Verified 0x0035FE44: [[0x005EC298] + 0x4C0] holds the authoritative 9-bit
// unlocked-worlds bitmask (bit 0=W1..5=W6, 6=Mushroom, 7=Flower, 8=Star).
inline constexpr uint32_t kGameDataUnlockedWorlds = 0x04C0U;

// Authoritative In-Course Star Coin state (verified EUR v0 disassembly):
//   Live current-run (0x0034E8E4..0x0034E908 -> 0x004AD410):
//     int8_t [[ScCourseInstance] + 0xB8 + i] != -1 (0=P1 Mario, 1=P2 Luigi, -1=uncollected).
//   Previously saved (0x0034E8B8..0x0034E8E0 -> 0x004A1F68 -> 0x004A5394 -> 0x004A4C90/0x004A1B84):
//     world = u8 [[CourseInfoInstance] + 0x11], course = u8 [[CourseInfoInstance] + 0x12].
//     world <= 7: idx = world * 31 + course, byte = [[GameDataInstance] + 0x1DC + (idx >> 1)],
//                 nibble = ((idx & 1) == 0) ? (byte & 7) : ((byte >> 4) & 7).
//     world == 8: byte = [[GameDataInstance] + 0x260 + (course >> 1)],
//                 nibble = ((course & 1) == 0) ? (byte & 7) : ((byte >> 4) & 7).
inline constexpr uint32_t kScCourseGameModeOff = 0x005CU;        // uint8_t (0=Main, 1=CoinRush)
inline constexpr uint32_t kScCourseStarCoinCollectors = 0x00B8U; // int8_t[3] (0x5C + 0x5C)
// Live in-course Reserve / Stock Item IDs (verified EUR v0 disassembly:
//   ScCourse::create 0x0042B104 copies GameInfo+0x10 into ScCourse+0x5C;
//   StockIcon_00::setStockItem 0x00350D24 -> 0x00410028, tryGiveStockItem
//   0x00267938 -> 0x00410114, and StockIcon_00::update 0x0035172C..0x00351738
//   read/write live [ScCourse+0x5C+0x83+playerId] = [ScCourse+0xDF+playerId],
//   whereas GameInfo+0x93 is NOT updated until course clear/exit!).
inline constexpr uint32_t kScCourseReserveP1Off = 0x00DFU;       // uint8_t (0x5C + 0x83; 9 = none)
inline constexpr uint32_t kScCourseReserveP2Off = 0x00E0U;       // uint8_t (0x5C + 0x84; 9 = none)
inline constexpr uint32_t kCourseInfoWorldOffset = 0x0011U;      // uint8_t (0..8)
inline constexpr uint32_t kCourseInfoCourseOffset = 0x0012U;     // uint8_t (0..30)
inline constexpr uint32_t kGameDataSavedStarCoinsW07 = 0x01DCU;  // 0x13C + 0x94 + 0x0C (124 bytes)
inline constexpr uint32_t kGameDataSavedStarCoinsW8 = 0x0260U;   // 0x13C + 0x11C + 0x08 (16 bytes)
inline constexpr uint32_t kGameDataCourseBestCoinsOff = 0x0608U; // uint16_t[9 * 31] (verified EUR 0x0049767C)
inline constexpr uint32_t kGameDataWorldCourseStride = 31U;
inline constexpr uint32_t kGameDataSavedW07Bytes = 124U;
inline constexpr uint32_t kGameDataSavedW8Bytes = 16U;
inline constexpr uint32_t kNetMgrStateOffset = 0x0010U;
inline constexpr uint32_t kNetStateCoopActive = 50U;

// SaveData offsets (verified at 0x003558F0..0x00356EF0, 0x004AB744).
inline constexpr uint32_t kSaveMgrActiveSlot = 0x150U;
inline constexpr uint32_t kSaveBufferDataOff = 0x10U;
inline constexpr uint32_t kSaveSlotStride = 0x0A54U; // 0x295 * 4
inline constexpr uint32_t kSaveQuickSubOff = 0x0528U;
inline constexpr uint32_t kSaveSlotLivesOff = 0x001CU;
inline constexpr uint32_t kSaveSlotWorldOff = 0x0021U;
inline constexpr uint32_t kSaveSlotStarFlagsOff = 0x0420U;
inline constexpr uint32_t kSaveSlotExistsOff = 0x0421U;

// OpeningDemoMgr offsets (verified at 0x003A1390, 0x003A24A8..0x003A2B70, 0x003A5530..0x003A5758):
//   +0x0010: u8 mode (0 = ScOpeningDemo cutscene, 1 = ScTitleMenu backdrop)
//   +0x0013: u8 soundMute (nonzero suppresses OpeningDemoMgr::updateSounds)
//   +0x3158: u32 total demo frame counter
//   +0x6578: u8 endPhase (0 = playing, 1 = countdown to fadeout, 2 = fading out)
//   +0x6579: u8 titleDemoState (0 = normal Title menu, 1..5 = Peach's Castle attract cutscene)
//   +0x6590: u32 endDelay countdown before fadeout begins
//   +0x6594: s32 titleTimer countdown (900 idle frames in state 0; 120 end-hold frames in state 4)
inline constexpr uint32_t kOpeningDemoModeOff = 0x0010U;
inline constexpr uint32_t kOpeningDemoSoundMuteOff = 0x0013U;
inline constexpr uint32_t kOpeningDemoFrameOff = 0x3158U;
inline constexpr uint32_t kOpeningDemoEndPhaseOff = 0x6578U;
inline constexpr uint32_t kOpeningDemoTitleStateOff = 0x6579U;
inline constexpr uint32_t kOpeningDemoEndDelayOff = 0x6590U;
inline constexpr uint32_t kOpeningDemoTitleTimerOff = 0x6594U;
inline constexpr uint32_t kOpeningDemoSkipReadyMinFrame = 30U;

// Verified across all 10 worldwide retail builds (EUR BgmMgr::handleOpeningDemoBgm
// 0x0028B644, nw::snd::internal::BasicSound::Stop 0x00199EFC, Update 0x0019A214,
// SoundArchivePlayer::GetSoundPlayer 0x00196FB8):
//   - SoundArchiveMgr +0x24 = sead::AudioMgr wrapper* (+0x24 = u32 playerCount,
//     +0x28 = SoundPlayer* array, stride 0x48, +0x04 = intrusive mSoundList head,
//     BasicSound* = node - 0xDC).
//   - SoundArchiveMgr +0x2C / +0x30 = double-buffered OpeningDemo BGM handles.
//   - BasicSound +0x64 mFadeVolume.mOrigin (f32), +0x68 mTarget (f32),
//     +0x6C mFrame (s32), +0x70 mCounter (s32), +0x85 mStartFlag (u8),
//     +0x86 mStartedFlag (u8), +0x87 mAutoStopFlag (u8), +0x88 mFadeOutFlag (u8),
//     +0x8B mPauseState (u8), +0x8C mUnpauseFlag (u8), +0x90 mAutoStopCounter (s32),
//     +0x94 mUpdateCounter (u32).
inline constexpr uint32_t kSoundArchiveMgrPlayerWrapperOff = 0x24U;
inline constexpr uint32_t kSoundArchiveMgrOpeningHandle0Off = 0x2CU;
inline constexpr uint32_t kSoundArchiveMgrOpeningHandle1Off = 0x30U;
inline constexpr uint32_t kSoundPlayerWrapperCountOff = 0x24U;
inline constexpr uint32_t kSoundPlayerWrapperArrayOff = 0x28U;
inline constexpr uint32_t kSoundPlayerStride = 0x48U;
inline constexpr uint32_t kSoundPlayerListHeadOff = 0x04U;
inline constexpr uint32_t kBasicSoundPlayerLinkOff = 0xDCU;
inline constexpr uint32_t kSoundPlayerIdxBgmMain = 0U;
inline constexpr uint32_t kSoundPlayerIdxSeDemo = 4U;
inline constexpr uint32_t kSoundPlayerIdxSePlayer = 6U;
inline constexpr uint32_t kSoundPlayerIdxSePlayerJump = 7U;
inline constexpr uint32_t kBasicSoundFadeOriginOff = 0x64U;
inline constexpr uint32_t kBasicSoundFadeTargetOff = 0x68U;
inline constexpr uint32_t kBasicSoundFadeFramesOff = 0x6CU;
inline constexpr uint32_t kBasicSoundFadeCounterOff = 0x70U;
inline constexpr uint32_t kBasicSoundStartFlagOff = 0x85U;
inline constexpr uint32_t kBasicSoundStartedFlagOff = 0x86U;
inline constexpr uint32_t kBasicSoundAutoStopFlagOff = 0x87U;
inline constexpr uint32_t kBasicSoundFadeOutFlagOff = 0x88U;
inline constexpr uint32_t kBasicSoundPauseStateOff = 0x8BU;
inline constexpr uint32_t kBasicSoundUnpauseFlagOff = 0x8CU;
inline constexpr uint32_t kBasicSoundAutoStopCounterOff = 0x90U;
inline constexpr uint32_t kBasicSoundUpdateCounterOff = 0x94U;
inline constexpr uint32_t kOpeningBgmSigFastPc = 0x0028B664U;
inline constexpr uint32_t kOpeningBgmSigWord0 = 0xE280602CU; // add r6, r0, #0x2c
inline constexpr uint32_t kOpeningBgmSigWord1 = 0xE2805030U; // add r5, r0, #0x30
inline constexpr uint32_t kOpeningBgmSigWord2 = 0x379FF101U; // ldrlo pc, [pc, r1, lsl #2]
inline constexpr uint32_t kOpeningBgmLiteralOff = 0xBCU;
inline constexpr uint32_t kOpeningBgmId0Off = 0xC0U;
inline constexpr uint32_t kOpeningBgmId1Off = 0xC4U;
inline constexpr uint32_t kOpeningBgmId2Off = 0xC8U;
inline constexpr uint32_t kOpeningBgmId3Off = 0xCCU;
inline constexpr uint32_t kOpeningBgmId0 = 0x0100005EU;
inline constexpr uint32_t kOpeningBgmId1 = 0x0100005FU;
inline constexpr uint32_t kOpeningBgmId2 = 0x01000060U;
inline constexpr uint32_t kOpeningBgmId3 = 0x01000061U;
inline constexpr uint32_t kOpeningBgmFadeFrames = 16U;

// WipeMgr / FaderBase offsets (verified 0x002554D8..0x00255648, 0x0043759C..0x00437724,
// 0x0038E944..0x0038E9A0, 0x004B2F9C):
//   Both 0x005EC250 (Scene WipeMgr) and 0x005EC254 (In-Course Area/Pipe/Door WipeMgr)
//   use identical dual-screen layout:
//     [wipeMgr + 0x04] = Top-screen active FaderBase* (from Top pool +0x0C..+0x34)
//     [wipeMgr + 0x08] = Bottom-screen active FaderBase* (from Bottom pool +0x38..+0x60)
//   u8 [fader + 0x05]: 0=FadingOut, 1=Closed/Black, 2=FadingIn/Opening, 3=Open/Idle.
//   u32 [fader + 0x08]: Fade_00 layout ptr (null on instant fader);
//     FadeOut anim: [layout + 0x14C] = float totalLen, [layout + 0x150] = float curFrame.
//     FadeIn  anim: [layout + 0x174] = float totalLen, [layout + 0x178] = float curFrame.
inline constexpr uint32_t kWipeMgrFader0Off = 0x04U;       // Top-screen active fader
inline constexpr uint32_t kWipeMgrFader1Off = 0x08U;       // Bottom-screen active fader
inline constexpr uint32_t kWipeMgrTopFaderOff = kWipeMgrFader0Off;
inline constexpr uint32_t kWipeMgrBottomFaderOff = kWipeMgrFader1Off;
inline constexpr uint32_t kFaderStateOff = 0x05U;
inline constexpr uint32_t kFaderLayoutPtrOff = 0x08U;
inline constexpr uint32_t kFaderLayoutFadeOutLenOff = 0x14CU;
inline constexpr uint32_t kFaderLayoutFadeOutFrameOff = 0x150U;
inline constexpr uint32_t kFaderLayoutFadeInLenOff = 0x174U;
inline constexpr uint32_t kFaderLayoutFadeInFrameOff = 0x178U;
inline constexpr uint8_t kFaderStateFadingOut = 0U;
inline constexpr uint8_t kFaderStateClosed = 1U;
inline constexpr uint8_t kFaderStateFadingIn = 2U;
inline constexpr uint8_t kFaderStateOpen = 3U;

// CoursePauseMgr / MapPauseMgr -> PauseTop_00* (+0x40, verified 0x002D0C50 & 0x002D0CD4).
// PauseTop_00 + 0x148 -> nw::lyt::Pane*[4] (verified EUR 0x0034C4D4..0x0034CD80):
//   +0x148: N_Pause_00, +0x14C: N_Save_00, +0x150: N_Bg_00, +0x154: N_Wait_00.
// nw::lyt::Pane offsets (verified Pane::CalculateMtx 0x00190B2C, 0x00190C70, 0x00190D5C):
//   +0x2C: float mTranslate.y
//   +0x40: float mScale.x, +0x44: float mScale.y
//   +0xB4: uint8_t mAlpha, +0xB5: uint8_t mGlbAlpha, +0xB7: uint8_t mFlags (bit 0 = visible)
inline constexpr uint32_t kCoursePauseMgrTopOff = 0x40U;
inline constexpr uint32_t kPauseTopNullPaneArrayOff = 0x148U;
inline constexpr uint32_t kPauseTopSavePaneOff = 0x14CU;
inline constexpr uint32_t kPauseTopBgPaneOff = 0x150U;
inline constexpr uint32_t kPauseTopWaitPaneOff = 0x154U;
inline constexpr uint32_t kLytPaneTranslateYOff = 0x2CU;
inline constexpr uint32_t kLytPaneScaleXOff = 0x40U;
inline constexpr uint32_t kLytPaneScaleYOff = 0x44U;
inline constexpr uint32_t kLytPaneAlphaOff = 0xB4U;
inline constexpr uint32_t kLytPaneGlbAlphaOff = 0xB5U;
inline constexpr uint32_t kMapPauseBannerLiftYBits = 0x42880000U;    // +68.0F (centered with 0.50H card)
inline constexpr uint32_t kCoursePauseBannerLiftYBits = 0x42700000U; // +60.0F (balanced ~32-44 px above compact Course Pause card)

// GameInfo mode (0 = Main, 1 = Coin Rush) and reserve-item slots (9 = empty / none).
inline constexpr uint32_t kGameInfoMode = 0x10U;
inline constexpr uint32_t kGameInfoReserveP1Off = 0x93U;
inline constexpr uint32_t kGameInfoReserveP2Off = 0x94U;
inline constexpr uint8_t kReserveItemNone = 9U;

// Toad's House flag on AreaTask::sInstance (CoursePauseMgrInstance, verified EUR 0x00351778).
inline constexpr uint32_t kAreaTaskToadHouseFlagOff = 0x4DU;

// PlayerMgr + PlayerObject P-Meter / P-Wing offsets (verified EUR PlayScenePMeterTop_00 0x0037C980):
//   PlayerObject* p = [PlayerMgr + 0x40 + idx*4] (idx 0 = P1 Mario, idx 1 = P2 Luigi)
//   powerup  = uint8_t  [p + 0x11F1] (visible iff 4 = Super Leaf or 7 = White Tanooki)
//   charge   = uint16_t [p + 0x4884] (max 126 for Super Leaf, 42 for White Tanooki)
//   flyTimer = uint16_t [p + 0x488C] (max 240 while flying)
inline constexpr uint32_t kPlayerMgrPlayersOff = 0x40U;
inline constexpr uint32_t kPlayerPosXOff = 0x0034U;
inline constexpr uint32_t kPlayerPowerupOff = 0x11F1U;
inline constexpr uint32_t kPlayerPMeterChargeOff = 0x4884U;
inline constexpr uint32_t kPlayerPFlyTimerOff = 0x488CU;
inline constexpr uint8_t kPlayerPowerupSuperLeaf = 4U;
inline constexpr uint8_t kPlayerPowerupWhiteTanooki = 7U;
inline constexpr uint16_t kPMeterMaxChargeLeaf = 126U;
inline constexpr uint16_t kPMeterMaxChargeTanooki = 42U;
inline constexpr uint16_t kPMeterMaxFlyTimer = 240U;

// PlaySceneRadar_00 live course progress offsets (verified EUR code.bin):
//   create (0x0036CCF4 -> name table 0x00626960, filled at 0x00515E34 from the
//   strings at 0x00515FCC) stores +0x158 = N_Mario_00, +0x15C = N_Flag_00,
//   +0x160 = N_Meter_00, +0x164 = N_MaterLine_00.
//   0x0036C798 (every frame once [+0x1AD] != 0, caller 0x0036C8E8):
//     N_Mario_00.tx = [+0x220] + [+0x21C] * (([+0x174] != 0) ? [+0x194] : 0.0f)
//   0x0027F87C..0x0027F944 (r4 = radar + 0x170, r6 = [courseInfo + 0x60], the
//   checkpoint id: -1 until a Midway Flag is touched, >= 0 from then on) and
//   PlaySceneRadar_00::onAppear (0x0036C940):
//     [+0x1F5] = (r6 != -1): the Midway Flag is active / reached. It stays 1 on
//              EVERY frame after the checkpoint was touched.
//     [+0x1F4] = (r6 != previous checkpoint id): a ONE-FRAME change pulse that
//              is 0 again on the next frame. Requiring it made the flag vanish
//              from the Course Pause bar every time.
//     [+0x1F6] = who touched it (0 = Mario, 1 = Luigi; 2 before anyone did).
//   0x0036CB5C: N_Flag_00.tx = [+0x220] + [+0x21C] * [+0x208]
// So +0x194 is the player's progress and +0x208 the checkpoint flag's; the two
// were swapped here before, which drew Mario at the flag and the flag at Mario.
inline constexpr uint32_t kPlaySceneRadarPlayerProgValidOff = 0x0174U; // uint32_t (0 -> Mario at start)
inline constexpr uint32_t kPlaySceneRadarCourseLenOff = 0x018CU;       // float (world units)
inline constexpr uint32_t kPlaySceneRadarPlayerProgOff = 0x0194U;      // float [0..1] (N_Mario_00)
inline constexpr uint32_t kPlaySceneRadarInitializedOff = 0x01ADU;     // uint8_t
inline constexpr uint32_t kPlaySceneRadarMidFlagChangedOff = 0x01F4U;  // uint8_t (1-frame pulse only)
inline constexpr uint32_t kPlaySceneRadarHasMidFlagOff = 0x01F5U;      // uint8_t (Midway Flag reached)
inline constexpr uint32_t kPlaySceneRadarMidFlagToucherOff = 0x01F6U;  // uint8_t (0 Mario, 1 Luigi, 2 none)
inline constexpr uint32_t kPlaySceneRadarMidFlagProgOff = 0x0208U;     // float [0..1] (N_Flag_00)
inline constexpr uint32_t kPlaySceneRadarVisibleOff = 0x022CU;        // uint8_t (0 in Ghost House/Boss)
} // namespace Nsmb2UiOffsets

struct Nsmb2PMeterState {
    bool Visible = false;
    bool Active = false;  // True when charging (Charge > 0), full P-speed (Flashing), or Flying
    bool Flashing = false;
    bool Flying = false;
    uint8_t LitBars = 0U; // 0..7 (0..6 chevrons; 7 = full P-Wing lit)
    uint16_t Charge = 0U; // Raw P-speed charge counter (0..126 Leaf, 0..42 White Tanooki)
};

// Exact Nintendo PlayScenePMeterTop_00 calculation (verified EUR 0x0037C980..0x0037CAA8).
// Active gates auto-hide in the bottom-corner HUD so idle Super Leaf / Tanooki (Charge == 0,
// not flying or flashing) never clutters the corner while charging/full/flying renders cleanly.
[[nodiscard]] constexpr Nsmb2PMeterState ComputeNsmb2PMeterState(
    uint8_t powerup, uint16_t charge, uint16_t flyTimer) noexcept {
    Nsmb2PMeterState st{};
    if (powerup != Nsmb2UiOffsets::kPlayerPowerupSuperLeaf &&
        powerup != Nsmb2UiOffsets::kPlayerPowerupWhiteTanooki) {
        return st;
    }
    st.Visible = true;
    st.Charge = charge;
    const uint32_t maxCharge = (powerup == Nsmb2UiOffsets::kPlayerPowerupWhiteTanooki)
        ? static_cast<uint32_t>(Nsmb2UiOffsets::kPMeterMaxChargeTanooki)
        : static_cast<uint32_t>(Nsmb2UiOffsets::kPMeterMaxChargeLeaf);
    if (flyTimer > 0U) {
        st.Flying = true;
        st.Flashing = true;
        const uint32_t bars = (static_cast<uint32_t>(flyTimer) * 7U) /
                              static_cast<uint32_t>(Nsmb2UiOffsets::kPMeterMaxFlyTimer);
        st.LitBars = static_cast<uint8_t>(bars > 7U ? 7U : bars);
    } else if (static_cast<uint32_t>(charge) >= maxCharge) {
        st.Flashing = true;
        st.Flying = false;
        st.LitBars = 7U;
    } else {
        st.Flashing = false;
        st.Flying = false;
        const uint32_t bars = (static_cast<uint32_t>(charge) * 7U) / maxCharge;
        st.LitBars = static_cast<uint8_t>(bars > 6U ? 6U : bars);
    }
    st.Active = (charge > 0U) || (st.LitBars > 0U) || st.Flashing || st.Flying;
    return st;
}

struct Nsmb2SaveSlotSummary {
    bool Exists = false;
    bool HasQuickSave = false;
    uint8_t World = 0U;      // 0=W1..5=W6, 6=Mushroom, 7=Flower, 8=Star
    uint8_t StarCount = 0U;  // 0..5
    uint16_t Lives = 5U;     // 0..1110
};

struct Nsmb2UiGuestSnapshot {
    bool Valid = false;
    Nsmb2SceneId Scene = Nsmb2SceneId::Unknown;
    Nsmb2SceneId PrevScene = Nsmb2SceneId::Unknown;

    Nsmb2PanelLifecycle PlayerSelectState = Nsmb2PanelLifecycle::Hidden;
    int32_t PlayerSelectCursor = 0; // ButtonGroup id or cursor on TitleModeSelect / PlayerSelect

    Nsmb2PanelLifecycle MarioSelectState = Nsmb2PanelLifecycle::Hidden;
    int32_t MarioSelectCursor = 0;

    Nsmb2PanelLifecycle FileSelectState = Nsmb2PanelLifecycle::Hidden;
    int32_t FileSelectCursor = 0; // 0..2=Files 1..3, 3=Back, 4=Copy, 5=Delete, 6/7=Confirm

    Nsmb2PanelLifecycle OptionState = Nsmb2PanelLifecycle::Hidden;
    int32_t OptionCursor = 0;
    uint8_t OptionControlsType = 0U; // 0=Type 1, 1=Type 2
    uint8_t OptionSpotPass = 0U;     // 0=OFF, 1=ON

    Nsmb2PanelLifecycle CommonWindowState = Nsmb2PanelLifecycle::Hidden;
    int32_t CommonWindowCursor = 0;
    uint8_t CommonWindowLayoutType = 0U;
    int8_t CommonWindowStyle = 0;
    bool CommonWindowWaitSpinner = false;
    // Live N_CommonW_00 animation transform for zero-delay bleed-free Pause scaling/fade.
    bool CommonWindowAnimValid = false;
    float CommonWindowScale = 1.0F;
    float CommonWindowAlpha = 1.0F;
    // Live CommonWindowA vertical menu button enabled bitmask (bits 0..3 -> mButtons[2..5]
    // IDs 6, 8, 10, 12; bit clear when disabled/grayed out, e.g. uncleared course Return to Map).
    bool CommonWindowBtnEnabledValid = false;
    uint8_t CommonWindowMenuBtnEnabledMask = 0x0FU;
    // True once Bowser (W6-Castle) has been cleared so World Map Pause shows "Save" vs "Quick Save".
    bool SaveUnlocked = false;

    uint8_t ActiveSaveSlot = 0U;
    std::array<Nsmb2SaveSlotSummary, 3> SaveSlots{};

    // Verified live World Map unlock bitmask (bits 0..8: W1..W6, Mushroom, Flower, Star),
    // live current world ([GameData + 0x134], 0..8 or -1), CourseSelect_00 selected world
    // (0..8 or -1), and optional live 320x240 B_OnOff_00..08 bounding centers (populated
    // while WorldMapFullView is open so Star-Locked / Star-Unlocked layout shifts track
    // CourseSelect_00's exact nw::lyt::Bounding::HitTest mGlbMtx coordinates!).
    bool CourseSelectValid = false;
    uint16_t UnlockedWorldsMask = 0x0001U; // W1 always unlocked by default
    int32_t CourseSelectCurrentWorld = -1;
    int32_t CourseSelectSelectedWorld = -1;
    uint16_t CourseSelectNodePosValidMask = 0U;
    std::array<float, 9U> CourseSelectNodeX{};
    std::array<float, 9U> CourseSelectNodeY{};

    // Authoritative In-Course Star/Moon Coin state (bits 0..2) from ScCourse + 0xB8
    // (live current-run collector ID != -1) and GameData (+0x1DC / +0x260 saved nibbles).
    bool CourseStarCoinsValid = false;
    bool CourseIs2P = false;
    bool CourseIsMoonCoin = false;
    bool CourseIsCoinRush = false;
    uint8_t CourseStarCoinsMask = 0U;      // LiveMask | SavedMask
    uint8_t CourseStarCoinsLiveMask = 0U;  // Collected during this run (1P or 2P)
    uint8_t CourseStarCoinsSavedMask = 0U; // Previously saved in GameData

    // Verified live OpeningDemoMgr state for safe native Opening Cutscene skip
    // and Title Screen Peach's Castle attract cutscene auto-hide.
    bool OpeningDemoActive = false;
    bool OpeningDemoReadyToSkip = false;
    uint8_t OpeningDemoEndPhase = 0U;
    bool TitleAttractDemoActive = false;
    uint8_t TitleAttractDemoState = 0U; // 0=TitleMenu, 1=FadeOut to attract, 2..5=Attract cutscene

    // Verified live WipeMgr::sTop / sBottom iris/circle/fade wipe activity,
    // fader state, and live normalized black-fade alpha [0..1].
    bool TopWipeActive = false;
    bool BottomWipeActive = false;
    bool TopWipeClosed = false;
    bool BottomWipeClosed = false;
    uint8_t TopWipeState = Nsmb2UiOffsets::kFaderStateOpen;
    uint8_t BottomWipeState = Nsmb2UiOffsets::kFaderStateOpen;
    float TopWipeAlpha = 0.0F;
    float BottomWipeAlpha = 0.0F;

    // Verified live PauseTop_00 upper-screen pause banner/scrim lifecycle in
    // ScCourse (CoursePauseActor) and ScCourseSelect (MapPauseMgr).
    Nsmb2PanelLifecycle CoursePauseTopState = Nsmb2PanelLifecycle::Hidden;
    bool PauseTopBgVisible = false;

    // Live Course metadata & skipped bottom-screen Course Pause info:
    //   - World (0..8: W1..W6, Mushroom, Flower, Star) & Course stage index (0..30)
    //   - Best Coin Record from GameData (+0x608 + (world*31+course)*2)
    //   - Live PlaySceneRadar_00 progress bar (Start -> MidFlag -> Goal, P1 & P2)
    bool CourseInfoValid = false;
    uint8_t CourseWorld = 0U;
    uint8_t CourseStage = 0U;
    uint16_t CourseBestCoins = 0U;
    bool CourseProgressValid = false;
    bool CourseProgressVisible = false;
    bool CourseHasMidFlag = false;
    bool CourseMidFlagReached = false;
    float CourseMidFlagProgress = 0.0F;
    float CourseP1Progress = 0.0F;
    bool CourseP2ProgressValid = false;
    float CourseP2Progress = 0.0F;

    // Live dNetGameMgr::mState == 50 (2P Co-op active in guest RAM).
    bool NetCoopActive = false;

    // Live Reserve Item state from ScCourse (+0xDF/+0xE0) / GameInfo (+0x93/+0x94; 9 = None).
    bool ReserveItemValid = false;
    uint8_t ReserveItemP1 = Nsmb2UiOffsets::kReserveItemNone;
    uint8_t ReserveItemP2 = Nsmb2UiOffsets::kReserveItemNone;

    // Live Toad's House state ([AreaTask + 0x4D] != 0) and per-player P-Meter / P-Wing state.
    bool IsToadHouse = false;
    bool PMeterValid = false;
    std::array<Nsmb2PMeterState, 2U> PMeters{};
};

namespace ui_detail {

[[nodiscard]] inline bool IsValidGuestPtr(uint32_t ptr) noexcept {
    return ptr >= 0x00100000U && ptr < 0x3F000000U && (ptr & 3U) == 0U;
}

template <typename Memory>
[[nodiscard]] inline Nsmb2PanelLifecycle ReadPanelLifecycle(
    const Memory& memory, uint32_t objPtr, const Nsmb2UiAddressTable& addrs) noexcept {
    if (!IsValidGuestPtr(objPtr)) {
        return Nsmb2PanelLifecycle::Hidden;
    }
    // Mirrors sead::StateMgr::getStateID (0x00485118) + State::getStateID (0x0055FC2C):
    //   1. If mCurrentState ([obj + 0x20]) is non-null, read StateID* at [mCurrentState + 0x08].
    //   2. Else read pending mNextStateID at [obj + 0x1C].
    uint32_t curState = 0U;
    uint32_t statePtr = 0U;
    if (memory.Read32(objPtr + Nsmb2UiOffsets::kStateMgrCurrentState, &curState) &&
        IsValidGuestPtr(curState)) {
        if (!memory.Read32(curState + Nsmb2UiOffsets::kStateObjectStateId, &statePtr)) {
            return Nsmb2PanelLifecycle::Hidden;
        }
    } else {
        if (!memory.Read32(objPtr + Nsmb2UiOffsets::kStateMgrNextStateId, &statePtr)) {
            return Nsmb2PanelLifecycle::Hidden;
        }
    }

    const auto classifyBasePtr = [&](uint32_t ptr) noexcept -> int {
        if (ptr == 0U ||
            (addrs.StateIdNull != 0U && ptr == addrs.StateIdNull) ||
            ptr == addrs.StateIdHidden ||
            (addrs.StateIdEnd != 0U && ptr == addrs.StateIdEnd) ||
            (addrs.StateIdInit != 0U && ptr == addrs.StateIdInit)) {
            return static_cast<int>(Nsmb2PanelLifecycle::Hidden);
        }
        if (ptr == addrs.StateIdOpening) {
            return static_cast<int>(Nsmb2PanelLifecycle::Opening);
        }
        if (ptr == addrs.StateIdActive) {
            return static_cast<int>(Nsmb2PanelLifecycle::Active);
        }
        if (ptr == addrs.StateIdClosing) {
            return static_cast<int>(Nsmb2PanelLifecycle::Closing);
        }
        return -1;
    };

    // Match direct StateID* or inherited parent StateID* ([statePtr + 0x20], verified 0x00563670).
    uint32_t walkPtr = statePtr;
    for (uint32_t hop = 0U; hop < 3U; ++hop) {
        const int direct = classifyBasePtr(walkPtr);
        if (direct >= 0) {
            return static_cast<Nsmb2PanelLifecycle>(direct);
        }
        if (!IsValidGuestPtr(walkPtr)) {
            return Nsmb2PanelLifecycle::Hidden;
        }
        uint32_t stateNum = 0U;
        if (memory.Read32(walkPtr + Nsmb2UiOffsets::kStateIdNumberOffset, &stateNum) &&
            stateNum == 0xFFFFFFFFU) {
            return Nsmb2PanelLifecycle::Hidden;
        }
        uint32_t parentPtr = 0U;
        if (!memory.Read32(walkPtr + Nsmb2UiOffsets::kStateIdParentOffset, &parentPtr) ||
            !IsValidGuestPtr(parentPtr) || parentPtr == walkPtr ||
            (addrs.StateIdNull != 0U && parentPtr == addrs.StateIdNull)) {
            break;
        }
        uint32_t parentNum = 0U;
        if (memory.Read32(parentPtr + Nsmb2UiOffsets::kStateIdNumberOffset, &parentNum) &&
            parentNum == 0xFFFFFFFFU) {
            break; // Parent is cNull -> walkPtr is a standalone subclass state.
        }
        walkPtr = parentPtr;
    }
    return Nsmb2PanelLifecycle::SubState;
}

template <typename Memory>
[[nodiscard]] inline int32_t ReadButtonGroupSelectedId(
    const Memory& memory, uint32_t objPtr, uint32_t groupOffset, int32_t fallback) noexcept {
    if (!IsValidGuestPtr(objPtr)) {
        return fallback;
    }
    uint32_t btnPtr = 0U;
    if (!memory.Read32(objPtr + groupOffset + Nsmb2UiOffsets::kButtonGroupSelectedPtr, &btnPtr) ||
        !IsValidGuestPtr(btnPtr)) {
        return fallback;
    }
    uint32_t id = 0U;
    if (!memory.Read32(btnPtr + Nsmb2UiOffsets::kButtonIdOffset, &id)) {
        return fallback;
    }
    return static_cast<int32_t>(id);
}

[[nodiscard]] constexpr uint8_t CountLow5Bits(uint8_t mask) noexcept {
    uint8_t n = 0U;
    for (uint8_t b = 0U; b < 5U; ++b) {
        if ((mask & static_cast<uint8_t>(1U << b)) != 0U) {
            ++n;
        }
    }
    return n;
}

} // namespace ui_detail

template <typename Memory>
[[nodiscard]] inline Nsmb2UiGuestSnapshot ReadNsmb2UiGuestSnapshot(
    const Memory& memory, const Nsmb2UiAddressTable& addrs,
    bool readWorldNodePositions = false) noexcept {
    Nsmb2UiGuestSnapshot snap{};
    if (!addrs.Supported) {
        return snap;
    }

    uint16_t curScene = 0xFFFFU;
    uint16_t prevScene = 0xFFFFU;
    if (!memory.Read16(addrs.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId, &curScene)) {
        return snap;
    }
    (void)memory.Read16(addrs.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrPrevId, &prevScene);

    snap.Valid = true;
    snap.Scene = static_cast<Nsmb2SceneId>(curScene);
    snap.PrevScene = static_cast<Nsmb2SceneId>(prevScene);

    // Title-menu panels only exist/matter during ScTitleMenu; skip all ~25+
    // guest RAM reads on every frame of Course, CourseSelect, OpeningDemo, etc.
    if (snap.Scene == Nsmb2SceneId::TitleMenu) {
        // TitleModeSelect (NumberSelect_00 @ 0x005EE008: raw 0=Solo, 1=Options, 2=Co-op),
        // normalized to canonical PlayerSelectCursor (0=Options, 1=Solo Play, 2=Co-op Play),
        // falling back to PlayerSelect_00 (0x005EE300) when TitleModeSelect is hidden.
        bool titleModeVisible = false;
        uint32_t tmPtr = 0U;
        if (addrs.TitleModeSelectInstance != 0U &&
            memory.Read32(addrs.TitleModeSelectInstance, &tmPtr) && ui_detail::IsValidGuestPtr(tmPtr)) {
            const auto tmState = ui_detail::ReadPanelLifecycle(memory, tmPtr, addrs);
            if (IsPanelVisible(tmState)) {
                titleModeVisible = true;
                snap.PlayerSelectState = tmState;
                int32_t rawId = 0;
                uint32_t cursor = 0U;
                if (memory.Read32(tmPtr + Nsmb2UiOffsets::kTitleModeCursor, &cursor) && cursor < 4U) {
                    rawId = static_cast<int32_t>(cursor);
                }
                const int32_t grpId = ui_detail::ReadButtonGroupSelectedId(
                    memory, tmPtr, Nsmb2UiOffsets::kTitleModeBtnGroup, -1);
                if (grpId >= 0 && grpId < 4) {
                    rawId = grpId;
                }
                // Verified 0x00371ABC..0x00371B98: NumberSelect_00 0=Solo, 1=Options, 2/3=Co-op.
                if (rawId == 0) {
                    snap.PlayerSelectCursor = 1; // Solo Play
                } else if (rawId == 1) {
                    snap.PlayerSelectCursor = 0; // Options
                } else {
                    snap.PlayerSelectCursor = 2; // Co-op Play
                }
            }
        }
        if (!titleModeVisible) {
            uint32_t psPtr = 0U;
            if (memory.Read32(addrs.PlayerSelectInstance, &psPtr) && ui_detail::IsValidGuestPtr(psPtr)) {
                snap.PlayerSelectState = ui_detail::ReadPanelLifecycle(memory, psPtr, addrs);
                if (IsPanelVisible(snap.PlayerSelectState)) {
                    uint32_t cursor = 0U;
                    if (memory.Read32(psPtr + Nsmb2UiOffsets::kPlayerSelectCursor, &cursor) && cursor < 4U) {
                        snap.PlayerSelectCursor = static_cast<int32_t>(cursor);
                    }
                    const int32_t grpId = ui_detail::ReadButtonGroupSelectedId(
                        memory, psPtr, Nsmb2UiOffsets::kPlayerSelectBtnGroup, -1);
                    if (grpId >= 0 && grpId < 4) {
                        snap.PlayerSelectCursor = grpId;
                    }
                }
            }
        }

        // MarioSelect
        uint32_t msPtr = 0U;
        if (memory.Read32(addrs.MarioSelectInstance, &msPtr) && ui_detail::IsValidGuestPtr(msPtr)) {
            snap.MarioSelectState = ui_detail::ReadPanelLifecycle(memory, msPtr, addrs);
            if (IsPanelVisible(snap.MarioSelectState)) {
                uint32_t cursor = 0U;
                if (memory.Read32(msPtr + Nsmb2UiOffsets::kMarioSelectCursor, &cursor) && cursor < 6U) {
                    snap.MarioSelectCursor = static_cast<int32_t>(cursor);
                }
                const int32_t grpId = ui_detail::ReadButtonGroupSelectedId(
                    memory, msPtr, Nsmb2UiOffsets::kMarioSelectBtnGroup, -1);
                if (grpId >= 0 && grpId < 6) {
                    snap.MarioSelectCursor = grpId;
                }
            }
        }

        // FileSelect
        uint32_t fsPtr = 0U;
        if (memory.Read32(addrs.FileSelectInstance, &fsPtr) && ui_detail::IsValidGuestPtr(fsPtr)) {
            snap.FileSelectState = ui_detail::ReadPanelLifecycle(memory, fsPtr, addrs);
            if (IsPanelVisible(snap.FileSelectState)) {
                snap.FileSelectCursor = ui_detail::ReadButtonGroupSelectedId(
                    memory, fsPtr, Nsmb2UiOffsets::kFileSelectBtnGroup, 0);
            }
        }

        // Option
        uint32_t optPtr = 0U;
        if (memory.Read32(addrs.OptionInstance, &optPtr) && ui_detail::IsValidGuestPtr(optPtr)) {
            snap.OptionState = ui_detail::ReadPanelLifecycle(memory, optPtr, addrs);
            if (IsPanelVisible(snap.OptionState)) {
                uint8_t ctrlType = 0U;
                uint8_t spotPass = 0U;
                uint32_t optCursor = 0U;
                if (memory.Read8(optPtr + Nsmb2UiOffsets::kOptionControlsType, &ctrlType)) {
                    snap.OptionControlsType = ctrlType != 0U ? 1U : 0U;
                }
                if (memory.Read8(optPtr + Nsmb2UiOffsets::kOptionSpotPass, &spotPass)) {
                    snap.OptionSpotPass = spotPass != 0U ? 1U : 0U;
                }
                // Option_00 ButtonGroup (0x0CC8) IDs verified from 0x0058428C = {3, 2, 1}:
                //   grpId 0 = B_OnOff_03 (OK), grpId 1 = B_OnOff_02 (Controls),
                //   grpId 2 = B_OnOff_01 (SpotPass).
                // Normalize to DrawTitleOption vertical rows: 0=Controls, 1=SpotPass, 2=OK.
                int32_t rawOptId = -1;
                const int32_t grpId = ui_detail::ReadButtonGroupSelectedId(
                    memory, optPtr, Nsmb2UiOffsets::kOptionBtnGroup, -1);
                if (grpId >= 0 && grpId < 3) {
                    rawOptId = grpId;
                } else if (memory.Read32(optPtr + Nsmb2UiOffsets::kOptionCursor, &optCursor) && optCursor < 3U) {
                    rawOptId = (optCursor == 1U) ? 1 : 0;
                }
                if (rawOptId == 1) {
                    snap.OptionCursor = 0; // Controls
                } else if (rawOptId == 2) {
                    snap.OptionCursor = 1; // SpotPass
                } else {
                    snap.OptionCursor = 2; // OK
                }
            }
        }
    }

    // CommonWindowA: always check lifecycle, and only read cursor/layout/pane/
    // button-enabled fields when actually visible (saves ~14 reads/frame idle!).
    uint32_t cwPtr = 0U;
    if (memory.Read32(addrs.CommonWindowAInstance, &cwPtr) && ui_detail::IsValidGuestPtr(cwPtr)) {
        snap.CommonWindowState = ui_detail::ReadPanelLifecycle(memory, cwPtr, addrs);
        if (IsPanelVisible(snap.CommonWindowState)) {
            const int32_t rawCwId = ui_detail::ReadButtonGroupSelectedId(
                memory, cwPtr, Nsmb2UiOffsets::kCommonWindowBtnGroup, 0);
            // Verified 0x005821F4: CommonWindowA vertical button IDs are 6, 8, 10, 12
            // (btn[2..5]); normalize to 0..3 for Pause card highlighting.
            if (rawCwId == 6) {
                snap.CommonWindowCursor = 0;
            } else if (rawCwId == 8) {
                snap.CommonWindowCursor = 1;
            } else if (rawCwId == 10) {
                snap.CommonWindowCursor = 2;
            } else if (rawCwId == 12) {
                snap.CommonWindowCursor = 3;
            } else {
                snap.CommonWindowCursor = rawCwId;
            }
            uint8_t ltype = 0U;
            uint8_t styleRaw = 0U;
            uint8_t spinner = 0U;
            if (memory.Read8(cwPtr + Nsmb2UiOffsets::kCommonWindowLayoutType, &ltype)) {
                snap.CommonWindowLayoutType = ltype;
            }
            if (memory.Read8(cwPtr + Nsmb2UiOffsets::kCommonWindowStyle, &styleRaw)) {
                snap.CommonWindowStyle = static_cast<int8_t>(styleRaw);
            }
            if (memory.Read8(cwPtr + Nsmb2UiOffsets::kCommonWindowWaitSpinner, &spinner)) {
                snap.CommonWindowWaitSpinner = spinner != 0U;
            }
            uint32_t cwNullPanePtr = 0U;
            uint32_t scaleXBits = 0U;
            uint8_t paneAlpha = 255U;
            if (memory.Read32(cwPtr + Nsmb2UiOffsets::kCommonWindowNullPane, &cwNullPanePtr) &&
                ui_detail::IsValidGuestPtr(cwNullPanePtr) &&
                memory.Read32(cwNullPanePtr + Nsmb2UiOffsets::kLytPaneScaleXOff, &scaleXBits) &&
                memory.Read8(cwNullPanePtr + Nsmb2UiOffsets::kLytPaneAlphaOff, &paneAlpha)) {
                const float sx = std::bit_cast<float>(scaleXBits);
                if (std::isfinite(sx) && sx >= 0.05F && sx <= 1.50F) {
                    snap.CommonWindowAnimValid = true;
                    snap.CommonWindowScale = sx;
                    snap.CommonWindowAlpha = static_cast<float>(paneAlpha) * (1.0F / 255.0F);
                }
            }
            uint8_t menuEnabledMask = 0U;
            bool allMenuBtnsRead = true;
            for (uint32_t slot = 0U; slot < 4U; ++slot) {
                const uint32_t btnAddr =
                    cwPtr + Nsmb2UiOffsets::kCommonWindowBtnArray +
                    (Nsmb2UiOffsets::kCommonWindowMenuBtnStart + slot) * Nsmb2UiOffsets::kCommonWindowBtnStride;
                uint32_t btnFlags = 0U;
                if (!memory.Read32(btnAddr + Nsmb2UiOffsets::kButtonFlagsOffset, &btnFlags)) {
                    allMenuBtnsRead = false;
                    break;
                }
                if ((btnFlags & Nsmb2UiOffsets::kButtonFlagEnabled) != 0U) {
                    menuEnabledMask |= static_cast<uint8_t>(1U << slot);
                }
            }
            if (allMenuBtnsRead) {
                snap.CommonWindowBtnEnabledValid = true;
                snap.CommonWindowMenuBtnEnabledMask = menuEnabledMask;
            }
        }
    }

    // SaveData summaries: only needed on TitleMenu (File Select) and CourseSelect
    // (active slot fallback world for World Map cursor); skip completely in Course!
    if (snap.Scene == Nsmb2SceneId::TitleMenu || snap.Scene == Nsmb2SceneId::CourseSelect) {
        uint32_t saveMgrPtr = 0U;
        if (memory.Read32(addrs.SaveMgrInstance, &saveMgrPtr) && ui_detail::IsValidGuestPtr(saveMgrPtr)) {
            uint8_t activeSlot = 0U;
            if (memory.Read8(saveMgrPtr + Nsmb2UiOffsets::kSaveMgrActiveSlot, &activeSlot) && activeSlot < 3U) {
                snap.ActiveSaveSlot = activeSlot;
            }
        }
        uint32_t saveBufPtr = 0U;
        if (memory.Read32(addrs.SaveBufferPtr, &saveBufPtr) && ui_detail::IsValidGuestPtr(saveBufPtr)) {
            const uint32_t saveBase = saveBufPtr + Nsmb2UiOffsets::kSaveBufferDataOff;
            const uint32_t firstSlot = (snap.Scene == Nsmb2SceneId::CourseSelect) ? snap.ActiveSaveSlot : 0U;
            const uint32_t endSlot = (snap.Scene == Nsmb2SceneId::CourseSelect) ? (snap.ActiveSaveSlot + 1U) : 3U;
            for (uint32_t s = firstSlot; s < endSlot; ++s) {
                const uint32_t slotBase = saveBase + s * Nsmb2UiOffsets::kSaveSlotStride;
                uint8_t exists = 0U;
                uint8_t quickExists = 0U;
                (void)memory.Read8(slotBase + Nsmb2UiOffsets::kSaveSlotExistsOff, &exists);
                (void)memory.Read8(slotBase + Nsmb2UiOffsets::kSaveQuickSubOff +
                                   Nsmb2UiOffsets::kSaveSlotExistsOff, &quickExists);
                auto& out = snap.SaveSlots[s];
                out.Exists = (exists != 0U) || (quickExists != 0U);
                out.HasQuickSave = (quickExists != 0U);
                if (out.Exists) {
                    const uint32_t activeSub = (quickExists != 0U)
                        ? (slotBase + Nsmb2UiOffsets::kSaveQuickSubOff) : slotBase;
                    uint8_t world = 0U;
                    if (memory.Read8(activeSub + Nsmb2UiOffsets::kSaveSlotWorldOff, &world)) {
                        out.World = world;
                    }
                    if (snap.Scene == Nsmb2SceneId::TitleMenu) {
                        uint8_t stars = 0U;
                        uint16_t lives = 5U;
                        if (memory.Read8(activeSub + Nsmb2UiOffsets::kSaveSlotStarFlagsOff, &stars)) {
                            out.StarCount = ui_detail::CountLow5Bits(stars);
                        }
                        if (memory.Read16(activeSub + Nsmb2UiOffsets::kSaveSlotLivesOff, &lives)) {
                            out.Lives = lives;
                        }
                    }
                }
            }
        }
    }

    // Authoritative 9-bit unlocked worlds bitmask & Bowser clear flag from GameData
    // ([0x005EC298] + 0x4C0 / +0x31A) on CourseSelect, and gdPtr on Course for saved
    // Star/Moon Coin nibbles; skip completely on Boot/StartUp/OpeningDemo/TitleMenu!
    uint32_t gdPtr = 0U;
    if ((snap.Scene == Nsmb2SceneId::CourseSelect || snap.Scene == Nsmb2SceneId::Course) &&
        addrs.GameDataInstance != 0U &&
        memory.Read32(addrs.GameDataInstance, &gdPtr) && ui_detail::IsValidGuestPtr(gdPtr)) {
        if (snap.Scene == Nsmb2SceneId::CourseSelect) {
            uint32_t unlockedBits = 0U;
            if (memory.Read32(gdPtr + Nsmb2UiOffsets::kGameDataUnlockedWorlds, &unlockedBits)) {
                const uint16_t mask = static_cast<uint16_t>(unlockedBits & 0x01FFU);
                snap.CourseSelectValid = true;
                snap.UnlockedWorldsMask = (mask != 0U) ? mask : 0x0001U;
            }
            uint32_t curWorld = 0xFFFFFFFFU;
            if (memory.Read32(gdPtr + Nsmb2UiOffsets::kGameDataCurrentWorld, &curWorld) &&
                curWorld < 9U) {
                snap.CourseSelectCurrentWorld = static_cast<int32_t>(curWorld);
            }
            uint8_t bowserFlags = 0U;
            if (memory.Read8(gdPtr + Nsmb2UiOffsets::kGameDataBowserClearFlags, &bowserFlags)) {
                snap.SaveUnlocked = (bowserFlags & Nsmb2UiOffsets::kGameDataBowserClearMask) != 0U;
            }
        }
    }
    if (snap.Scene == Nsmb2SceneId::CourseSelect && addrs.CourseSelectInstance != 0U) {
        uint32_t csPtr = 0U;
        if (memory.Read32(addrs.CourseSelectInstance, &csPtr) && ui_detail::IsValidGuestPtr(csPtr)) {
            const int32_t selWorld = ui_detail::ReadButtonGroupSelectedId(
                memory, csPtr, Nsmb2UiOffsets::kCourseSelectBtnGroup, -1);
            if (selWorld >= 0 && selWorld < 9) {
                snap.CourseSelectSelectedWorld = selWorld;
            }
            if (readWorldNodePositions) {
                for (uint32_t w = 0U; w < 9U; ++w) {
                    const uint32_t bndSlot =
                        Nsmb2UiOffsets::kCourseSelectBoundingArray +
                        static_cast<uint32_t>(Nsmb2UiOffsets::kCourseSelectWorldButtonIndex[w]) * 4U;
                    uint32_t bndPtr = 0U;
                    uint32_t txBits = 0U;
                    uint32_t tyBits = 0U;
                    if (!memory.Read32(csPtr + bndSlot, &bndPtr) ||
                        !ui_detail::IsValidGuestPtr(bndPtr) ||
                        !memory.Read32(bndPtr + Nsmb2UiOffsets::kLytPaneGlbMtxTxOff, &txBits) ||
                        !memory.Read32(bndPtr + Nsmb2UiOffsets::kLytPaneGlbMtxTyOff, &tyBits)) {
                        continue;
                    }
                    if (txBits == 0U && tyBits == 0U) {
                        continue; // Reject uninitialized zero mGlbMtx before CalculateMtx runs.
                    }
                    const float sx = 160.0F + std::bit_cast<float>(txBits);
                    const float sy = 120.0F - std::bit_cast<float>(tyBits);
                    if (std::isfinite(sx) && std::isfinite(sy) &&
                        Nsmb2UiOffsets::IsPlausibleCourseSelectNode(w, sx, sy)) {
                        snap.CourseSelectNodeX[w] = sx;
                        snap.CourseSelectNodeY[w] = sy;
                        snap.CourseSelectNodePosValidMask |= static_cast<uint16_t>(1U << w);
                    }
                }
            }
        }
    }

    // Check dNetGameMgr::mState == 50 on Course & CourseSelect so 1P solo courses
    // never misidentify as 2P and World Map Pause displays accurate Co-op state.
    bool netCoopActive = false;
    if ((snap.Scene == Nsmb2SceneId::Course || snap.Scene == Nsmb2SceneId::CourseSelect) &&
        addrs.NetGameMgrInstance != 0U) {
        uint32_t netPtr = 0U;
        uint32_t netState = 0U;
        if (memory.Read32(addrs.NetGameMgrInstance, &netPtr) && ui_detail::IsValidGuestPtr(netPtr) &&
            memory.Read32(netPtr + Nsmb2UiOffsets::kNetMgrStateOffset, &netState)) {
            netCoopActive = (netState == Nsmb2UiOffsets::kNetStateCoopActive);
            snap.NetCoopActive = netCoopActive;
        }
    }

    // Authoritative In-Course Star/Moon Coin collected state & LIVE Reserve Item (both 1P and 2P!):
    //   - Live current-run Star Coins: int8_t [[ScCourseInstance] + 0xB8 + i] != -1
    //     (0 = P1 Mario, 1 = P2 Luigi, -1 = uncollected in this run).
    //   - Live current-run Reserve Item: uint8_t [[ScCourseInstance] + 0xDF/+0xE0]
    //     (0=Mushroom, 1=FireFlower, 2=Star, 4=MiniMushroom, 6=SuperLeaf, 7=GoldFlower, 9=None).
    //   - Previously saved Star Coins: GameData nibble bitmask for (world, course) from
    //     [CourseInfoInstance] + 0x11/+0x12 and [GameDataInstance] + 0x1DC/+0x260.
    if (snap.Scene == Nsmb2SceneId::Course) {
        uint8_t savedMask = 0U;
        bool isMoonCoin = false;
        uint32_t courseInfoPtr = 0U;
        if (addrs.CourseInfoInstance != 0U &&
            memory.Read32(addrs.CourseInfoInstance, &courseInfoPtr) &&
            ui_detail::IsValidGuestPtr(courseInfoPtr)) {
            uint8_t world = 0xFFU;
            uint8_t course = 0xFFU;
            if (memory.Read8(courseInfoPtr + Nsmb2UiOffsets::kCourseInfoWorldOffset, &world) &&
                memory.Read8(courseInfoPtr + Nsmb2UiOffsets::kCourseInfoCourseOffset, &course) &&
                world <= 8U &&
                course < Nsmb2UiOffsets::kGameDataWorldCourseStride) {
                snap.CourseInfoValid = true;
                snap.CourseWorld = world;
                snap.CourseStage = course;
                if (ui_detail::IsValidGuestPtr(gdPtr)) {
                    const uint32_t bestIdx = static_cast<uint32_t>(world) *
                                                 Nsmb2UiOffsets::kGameDataWorldCourseStride +
                                             static_cast<uint32_t>(course);
                    uint16_t bestCoins = 0U;
                    if (memory.Read16(gdPtr + Nsmb2UiOffsets::kGameDataCourseBestCoinsOff +
                                          bestIdx * 2U,
                                      &bestCoins)) {
                        snap.CourseBestCoins = bestCoins;
                    }
                    if (world <= 7U) {
                        const uint32_t idx = bestIdx;
                        const uint32_t byteIdx = idx >> 1U;
                        uint8_t packed = 0U;
                        if (byteIdx < Nsmb2UiOffsets::kGameDataSavedW07Bytes &&
                            memory.Read8(gdPtr + Nsmb2UiOffsets::kGameDataSavedStarCoinsW07 + byteIdx,
                                         &packed)) {
                            savedMask = ((idx & 1U) == 0U)
                                ? static_cast<uint8_t>(packed & 0x07U)
                                : static_cast<uint8_t>((packed >> 4U) & 0x07U);
                        }
                    } else if (world == 8U) {
                        isMoonCoin = true;
                        const uint32_t byteIdx = static_cast<uint32_t>(course) >> 1U;
                        uint8_t packed = 0U;
                        if (byteIdx < Nsmb2UiOffsets::kGameDataSavedW8Bytes &&
                            memory.Read8(gdPtr + Nsmb2UiOffsets::kGameDataSavedStarCoinsW8 + byteIdx,
                                         &packed)) {
                            savedMask = ((course & 1U) == 0U)
                                ? static_cast<uint8_t>(packed & 0x07U)
                                : static_cast<uint8_t>((packed >> 4U) & 0x07U);
                        }
                    }
                }
            }
        }

        snap.CourseIs2P = netCoopActive;
        uint32_t scCoursePtr = 0U;
        if (addrs.ScCourseInstance != 0U &&
            memory.Read32(addrs.ScCourseInstance, &scCoursePtr) &&
            ui_detail::IsValidGuestPtr(scCoursePtr)) {
            uint8_t liveMask = 0U;
            bool allLiveRead = true;
            for (uint32_t c = 0U; c < 3U; ++c) {
                uint8_t rawCollector = 0xFFU;
                if (!memory.Read8(scCoursePtr + Nsmb2UiOffsets::kScCourseStarCoinCollectors + c,
                                  &rawCollector)) {
                    allLiveRead = false;
                    break;
                }
                const int8_t collector = static_cast<int8_t>(rawCollector);
                if (collector != -1) {
                    liveMask |= static_cast<uint8_t>(1U << c);
                }
            }

            // Read live in-course Reserve Items directly from the already-fetched ScCourse pointer
            // (zero extra pointer dereferences, updates immediately on mid-course pickup/use!).
            uint8_t liveResP1 = Nsmb2UiOffsets::kReserveItemNone;
            uint8_t liveResP2 = Nsmb2UiOffsets::kReserveItemNone;
            if (memory.Read8(scCoursePtr + Nsmb2UiOffsets::kScCourseReserveP1Off, &liveResP1)) {
                (void)memory.Read8(scCoursePtr + Nsmb2UiOffsets::kScCourseReserveP2Off, &liveResP2);
                snap.ReserveItemValid = true;
                snap.ReserveItemP1 = liveResP1;
                snap.ReserveItemP2 = liveResP2;
            }

            uint8_t courseGameMode = 0U;
            if (memory.Read8(scCoursePtr + Nsmb2UiOffsets::kScCourseGameModeOff, &courseGameMode)) {
                snap.CourseIsCoinRush = (courseGameMode != 0U);
            }

            if (allLiveRead) {
                snap.CourseStarCoinsValid = true;
                snap.CourseIs2P = netCoopActive;
                snap.CourseIsMoonCoin = isMoonCoin;
                snap.CourseStarCoinsLiveMask = liveMask;
                snap.CourseStarCoinsSavedMask = snap.CourseIsCoinRush ? 0U : savedMask;
                snap.CourseStarCoinsMask =
                    static_cast<uint8_t>(liveMask | snap.CourseStarCoinsSavedMask);
            }
        } else if (addrs.GameInfoInstance != 0U) {
            // Fallback before ScCourse::create finishes constructing: read GameInfo+0x10
            // (0=Main, nonzero=Coin Rush) so Frame 0 Coin Rush never misclassifies as Main.
            uint32_t gameInfoPtr = 0U;
            uint8_t gameInfoMode = 0U;
            if (memory.Read32(addrs.GameInfoInstance, &gameInfoPtr) &&
                ui_detail::IsValidGuestPtr(gameInfoPtr) &&
                memory.Read8(gameInfoPtr + Nsmb2UiOffsets::kGameInfoMode, &gameInfoMode)) {
                snap.CourseIsCoinRush = (gameInfoMode != 0U);
            }
        }
    }

    if ((snap.Scene == Nsmb2SceneId::OpeningDemo || snap.Scene == Nsmb2SceneId::TitleMenu) &&
        addrs.OpeningDemoMgrInstance != 0U) {
        uint32_t demoPtr = 0U;
        uint8_t mode = 0xFFU;
        if (memory.Read32(addrs.OpeningDemoMgrInstance, &demoPtr) &&
            ui_detail::IsValidGuestPtr(demoPtr) &&
            memory.Read8(demoPtr + Nsmb2UiOffsets::kOpeningDemoModeOff, &mode)) {
            if (snap.Scene == Nsmb2SceneId::OpeningDemo && mode == 0U) {
                uint32_t frame = 0U;
                uint8_t endPhase = 0xFFU;
                if (memory.Read32(demoPtr + Nsmb2UiOffsets::kOpeningDemoFrameOff, &frame) &&
                    memory.Read8(demoPtr + Nsmb2UiOffsets::kOpeningDemoEndPhaseOff, &endPhase) &&
                    endPhase <= 2U) {
                    snap.OpeningDemoActive = true;
                    snap.OpeningDemoEndPhase = endPhase;
                    snap.OpeningDemoReadyToSkip =
                        (frame >= Nsmb2UiOffsets::kOpeningDemoSkipReadyMinFrame && endPhase == 0U);
                }
            } else if (snap.Scene == Nsmb2SceneId::TitleMenu && mode == 1U) {
                uint8_t titleState = 0U;
                if (memory.Read8(demoPtr + Nsmb2UiOffsets::kOpeningDemoTitleStateOff, &titleState)) {
                    snap.TitleAttractDemoState = titleState;
                    snap.TitleAttractDemoActive = (titleState != 0U);
                }
            }
        }
    }

    struct WipeReadResult {
        uint8_t State = Nsmb2UiOffsets::kFaderStateOpen;
        float Alpha = 0.0F;
    };
    // Both 0x005EC250 (Scene WipeMgr) and 0x005EC254 (In-Course Area/Pipe/Door WipeMgr)
    // are dual-screen managers with Top fader at +0x04 and Bottom fader at +0x08.
    // Cache both WipeMgr pointers ONCE (eliminating 2 duplicate global pointer reads
    // per frame), then combine slot +0x04 from BOTH managers into TopWipe* and slot
    // +0x08 from BOTH into BottomWipe*.
    uint32_t wipeMgrPtrs[2]{0U, 0U};
    uint32_t wipeMgrCount = 0U;
    for (const uint32_t wipeMgrPtrAddr :
         {addrs.WipeMgrTopInstance, addrs.WipeMgrBottomInstance}) {
        uint32_t mgrPtr = 0U;
        if (wipeMgrPtrAddr != 0U &&
            memory.Read32(wipeMgrPtrAddr, &mgrPtr) && ui_detail::IsValidGuestPtr(mgrPtr)) {
            wipeMgrPtrs[wipeMgrCount++] = mgrPtr;
        }
    }
    const auto readScreenWipeInfo = [&](uint32_t slotOff) noexcept -> WipeReadResult {
        WipeReadResult out{};
        for (uint32_t m = 0U; m < wipeMgrCount; ++m) {
            const uint32_t mgrPtr = wipeMgrPtrs[m];
            uint32_t faderPtr = 0U;
            uint8_t faderState = Nsmb2UiOffsets::kFaderStateOpen;
            if (!memory.Read32(mgrPtr + slotOff, &faderPtr) ||
                !ui_detail::IsValidGuestPtr(faderPtr) ||
                !memory.Read8(faderPtr + Nsmb2UiOffsets::kFaderStateOff, &faderState) ||
                faderState >= Nsmb2UiOffsets::kFaderStateOpen) {
                continue;
            }
            float slotAlpha = 0.0F;
            if (faderState == Nsmb2UiOffsets::kFaderStateClosed) {
                slotAlpha = 1.0F;
            } else {
                uint32_t layoutPtr = 0U;
                if (memory.Read32(faderPtr + Nsmb2UiOffsets::kFaderLayoutPtrOff, &layoutPtr) &&
                    ui_detail::IsValidGuestPtr(layoutPtr)) {
                    const uint32_t lenOff = (faderState == Nsmb2UiOffsets::kFaderStateFadingOut)
                        ? Nsmb2UiOffsets::kFaderLayoutFadeOutLenOff
                        : Nsmb2UiOffsets::kFaderLayoutFadeInLenOff;
                    const uint32_t frameOff = (faderState == Nsmb2UiOffsets::kFaderStateFadingOut)
                        ? Nsmb2UiOffsets::kFaderLayoutFadeOutFrameOff
                        : Nsmb2UiOffsets::kFaderLayoutFadeInFrameOff;
                    uint32_t lenBits = 0U;
                    uint32_t frameBits = 0U;
                    if (memory.Read32(layoutPtr + lenOff, &lenBits) &&
                        memory.Read32(layoutPtr + frameOff, &frameBits)) {
                        const float totalLen = std::bit_cast<float>(lenBits);
                        const float curFrame = std::bit_cast<float>(frameBits);
                        if (std::isfinite(totalLen) && std::isfinite(curFrame) &&
                            totalLen >= 1.0F && totalLen <= 600.0F &&
                            curFrame >= 0.0F && curFrame <= totalLen + 2.0F) {
                            const float denom = (totalLen > 1.0F) ? (totalLen - 1.0F) : 1.0F;
                            const float prog = std::clamp(curFrame / denom, 0.0F, 1.0F);
                            slotAlpha = (faderState == Nsmb2UiOffsets::kFaderStateFadingOut)
                                ? prog
                                : (1.0F - prog);
                        }
                    }
                }
            }
            if (slotAlpha > out.Alpha) {
                out.Alpha = slotAlpha;
            }
            // Prioritize Closed (1) > FadingOut (0) > FadingIn (2) > Open (3).
            if (faderState == Nsmb2UiOffsets::kFaderStateClosed) {
                out.State = Nsmb2UiOffsets::kFaderStateClosed;
                out.Alpha = 1.0F;
                return out;
            }
            if (out.State == Nsmb2UiOffsets::kFaderStateOpen ||
                faderState == Nsmb2UiOffsets::kFaderStateFadingOut) {
                out.State = faderState;
            }
        }
        return out;
    };
    const WipeReadResult topWipe = readScreenWipeInfo(Nsmb2UiOffsets::kWipeMgrTopFaderOff);
    const WipeReadResult botWipe = readScreenWipeInfo(Nsmb2UiOffsets::kWipeMgrBottomFaderOff);
    snap.TopWipeState = topWipe.State;
    snap.BottomWipeState = botWipe.State;
    snap.TopWipeAlpha = topWipe.Alpha;
    snap.BottomWipeAlpha = botWipe.Alpha;
    snap.TopWipeActive = (snap.TopWipeState < Nsmb2UiOffsets::kFaderStateOpen);
    snap.BottomWipeActive = (snap.BottomWipeState < Nsmb2UiOffsets::kFaderStateOpen);
    snap.TopWipeClosed = (snap.TopWipeState == Nsmb2UiOffsets::kFaderStateClosed);
    snap.BottomWipeClosed = (snap.BottomWipeState == Nsmb2UiOffsets::kFaderStateClosed);

    const uint32_t pauseMgrAddr =
        (snap.Scene == Nsmb2SceneId::Course) ? addrs.CoursePauseMgrInstance
        : ((snap.Scene == Nsmb2SceneId::CourseSelect) ? addrs.MapPauseMgrInstance : 0U);
    if (pauseMgrAddr != 0U) {
        uint32_t pauseMgrPtr = 0U;
        uint32_t pauseTopPtr = 0U;
        if (memory.Read32(pauseMgrAddr, &pauseMgrPtr) &&
            ui_detail::IsValidGuestPtr(pauseMgrPtr)) {
            if (snap.Scene == Nsmb2SceneId::Course) {
                uint8_t toadFlag = 0U;
                if (memory.Read8(pauseMgrPtr + Nsmb2UiOffsets::kAreaTaskToadHouseFlagOff, &toadFlag)) {
                    snap.IsToadHouse = (toadFlag != 0U);
                }
            }
            if (memory.Read32(pauseMgrPtr + Nsmb2UiOffsets::kCoursePauseMgrTopOff, &pauseTopPtr) &&
                ui_detail::IsValidGuestPtr(pauseTopPtr)) {
                snap.CoursePauseTopState = ui_detail::ReadPanelLifecycle(memory, pauseTopPtr, addrs);
                if (IsPanelVisible(snap.CoursePauseTopState)) {
                    uint32_t bgPanePtr = 0U;
                    uint8_t bgFlags = 0U;
                    uint8_t bgAlpha = 0U;
                    if (memory.Read32(pauseTopPtr + Nsmb2UiOffsets::kPauseTopBgPaneOff, &bgPanePtr) &&
                        ui_detail::IsValidGuestPtr(bgPanePtr) &&
                        memory.Read8(bgPanePtr + Nsmb2UiOffsets::kLytPaneFlagsOffset, &bgFlags) &&
                        memory.Read8(bgPanePtr + Nsmb2UiOffsets::kLytPaneAlphaOff, &bgAlpha)) {
                        uint8_t bgGlbAlpha = bgAlpha;
                        (void)memory.Read8(bgPanePtr + Nsmb2UiOffsets::kLytPaneGlbAlphaOff, &bgGlbAlpha);
                        snap.PauseTopBgVisible =
                            ((bgFlags & 0x01U) != 0U) && (bgAlpha >= 16U) && (bgGlbAlpha >= 16U);
                    }
                }
            }
        }
    }

    // Live per-player P-Meter / P-Wing state (and player X positions on Course Pause for radar).
    float p1WorldX = 0.0F;
    float p2WorldX = 0.0F;
    bool hasP1WorldX = false;
    bool hasP2WorldX = false;
    const bool coursePauseOpen =
        (snap.Scene == Nsmb2SceneId::Course) &&
        (IsPanelVisible(snap.CoursePauseTopState) || IsPanelVisible(snap.CommonWindowState));
    if (snap.Scene == Nsmb2SceneId::Course && addrs.PlayerMgrInstance != 0U) {
        uint32_t playerMgrPtr = 0U;
        if (memory.Read32(addrs.PlayerMgrInstance, &playerMgrPtr) &&
            ui_detail::IsValidGuestPtr(playerMgrPtr)) {
            const uint32_t playerCount = netCoopActive ? 2U : 1U;
            bool anyPlayerRead = false;
            for (uint32_t idx = 0U; idx < playerCount; ++idx) {
                uint32_t playerPtr = 0U;
                if (!memory.Read32(playerMgrPtr + Nsmb2UiOffsets::kPlayerMgrPlayersOff + idx * 4U,
                                   &playerPtr) ||
                    !ui_detail::IsValidGuestPtr(playerPtr)) {
                    continue;
                }
                if (coursePauseOpen && netCoopActive) {
                    uint32_t pxBits = 0U;
                    if (memory.Read32(playerPtr + Nsmb2UiOffsets::kPlayerPosXOff, &pxBits)) {
                        const float px = std::bit_cast<float>(pxBits);
                        if (std::isfinite(px)) {
                            if (idx == 0U) {
                                p1WorldX = px;
                                hasP1WorldX = true;
                            } else {
                                p2WorldX = px;
                                hasP2WorldX = true;
                            }
                        }
                    }
                }
                uint8_t powerup = 0U;
                if (!memory.Read8(playerPtr + Nsmb2UiOffsets::kPlayerPowerupOff, &powerup)) {
                    continue;
                }
                anyPlayerRead = true;
                if (powerup == Nsmb2UiOffsets::kPlayerPowerupSuperLeaf ||
                    powerup == Nsmb2UiOffsets::kPlayerPowerupWhiteTanooki) {
                    uint16_t charge = 0U;
                    uint16_t flyTimer = 0U;
                    (void)memory.Read16(playerPtr + Nsmb2UiOffsets::kPlayerPMeterChargeOff, &charge);
                    (void)memory.Read16(playerPtr + Nsmb2UiOffsets::kPlayerPFlyTimerOff, &flyTimer);
                    snap.PMeters[idx] = ComputeNsmb2PMeterState(powerup, charge, flyTimer);
                }
            }
            snap.PMeterValid = anyPlayerRead;
        }
    }

    // Live PlaySceneRadar_00 course progress bar (read on Course Pause for zero
    // per-frame gameplay overhead!).
    if (coursePauseOpen && addrs.PlaySceneRadarInstance != 0U) {
        uint32_t radarPtr = 0U;
        if (memory.Read32(addrs.PlaySceneRadarInstance, &radarPtr) &&
            ui_detail::IsValidGuestPtr(radarPtr)) {
            uint8_t radarVisible = 0U;
            uint32_t p1Valid = 0U;
            uint32_t p1ProgBits = 0U;
            if (memory.Read8(radarPtr + Nsmb2UiOffsets::kPlaySceneRadarVisibleOff, &radarVisible) &&
                memory.Read32(radarPtr + Nsmb2UiOffsets::kPlaySceneRadarPlayerProgValidOff, &p1Valid) &&
                memory.Read32(radarPtr + Nsmb2UiOffsets::kPlaySceneRadarPlayerProgOff, &p1ProgBits)) {
                // Same rule as the game's 0x0036C798: no valid progress -> Mario at the start.
                const float p1Prog = (p1Valid != 0U) ? std::bit_cast<float>(p1ProgBits) : 0.0F;
                if (std::isfinite(p1Prog)) {
                    snap.CourseProgressValid = true;
                    snap.CourseProgressVisible = (radarVisible != 0U);
                    snap.CourseP1Progress = std::clamp(p1Prog, 0.0F, 1.0F);
                    // Midway Flag: gated ONLY on +0x1F5 (checkpoint id != -1, steady
                    // once touched). +0x1F4 is a one-frame change pulse and is 0 by
                    // the time the Course Pause opens, so it must not be required.
                    uint8_t hasFlag = 0U;
                    uint32_t flagProgBits = 0U;
                    if (memory.Read8(radarPtr + Nsmb2UiOffsets::kPlaySceneRadarHasMidFlagOff, &hasFlag) &&
                        hasFlag != 0U &&
                        memory.Read32(radarPtr + Nsmb2UiOffsets::kPlaySceneRadarMidFlagProgOff, &flagProgBits)) {
                        const float flagProg = std::bit_cast<float>(flagProgBits);
                        if (std::isfinite(flagProg) && flagProg > 0.02F && flagProg < 0.98F) {
                            snap.CourseHasMidFlag = true;
                            snap.CourseMidFlagProgress = flagProg;
                            // +0x1F5 != 0 literally means the checkpoint is reached.
                            snap.CourseMidFlagReached = true;
                        }
                    }
                    if (netCoopActive && hasP1WorldX && hasP2WorldX) {
                        uint32_t courseLenBits = 0U;
                        if (memory.Read32(radarPtr + Nsmb2UiOffsets::kPlaySceneRadarCourseLenOff, &courseLenBits)) {
                            const float courseLen = std::bit_cast<float>(courseLenBits);
                            if (std::isfinite(courseLen) && courseLen > 64.0F) {
                                snap.CourseP2ProgressValid = true;
                                snap.CourseP2Progress = std::clamp(
                                    snap.CourseP1Progress + (p2WorldX - p1WorldX) / courseLen,
                                    0.0F, 1.0F);
                            }
                        }
                    }
                }
            }
        }
    }

    // Fallback to GameInfo + 0x93/+0x94 ONLY if ScCourse reserve bytes were unreadable.
    if (snap.Scene == Nsmb2SceneId::Course && !snap.ReserveItemValid && addrs.GameInfoInstance != 0U) {
        uint32_t giPtr = 0U;
        uint8_t r1 = Nsmb2UiOffsets::kReserveItemNone;
        uint8_t r2 = Nsmb2UiOffsets::kReserveItemNone;
        if (memory.Read32(addrs.GameInfoInstance, &giPtr) && ui_detail::IsValidGuestPtr(giPtr) &&
            memory.Read8(giPtr + Nsmb2UiOffsets::kGameInfoReserveP1Off, &r1) &&
            memory.Read8(giPtr + Nsmb2UiOffsets::kGameInfoReserveP2Off, &r2)) {
            snap.ReserveItemValid = true;
            snap.ReserveItemP1 = r1;
            snap.ReserveItemP2 = r2;
        }
    }

    return snap;
}

// Safely lifts PauseTop_00's N_Pause_00 ("PAUSE" graphic) upward by +68.0
// native units on both ScCourse and ScCourseSelect so the native yellow PAUSE
// banner sits cleanly centered above the unified single-screen Pause button card
// (PauseTop_00 animations only touch scaleX/scaleY, never mTranslate.y).
template <typename Memory>
inline bool TryLiftNsmb2PauseBanner(
    const Memory& memory, const Nsmb2UiAddressTable& addrs,
    const Nsmb2UiGuestSnapshot& snap) noexcept {
    if (!addrs.Supported || !snap.Valid) {
        return false;
    }
    const uint32_t pauseMgrAddr =
        (snap.Scene == Nsmb2SceneId::Course) ? addrs.CoursePauseMgrInstance
        : ((snap.Scene == Nsmb2SceneId::CourseSelect) ? addrs.MapPauseMgrInstance : 0U);
    if (pauseMgrAddr == 0U) {
        return false;
    }
    uint32_t pauseMgrPtr = 0U;
    uint32_t pauseTopPtr = 0U;
    uint32_t pausePanePtr = 0U;
    uint32_t tyBits = 0U;
    if (!memory.Read32(pauseMgrAddr, &pauseMgrPtr) ||
        !ui_detail::IsValidGuestPtr(pauseMgrPtr) ||
        !memory.Read32(pauseMgrPtr + Nsmb2UiOffsets::kCoursePauseMgrTopOff, &pauseTopPtr) ||
        !ui_detail::IsValidGuestPtr(pauseTopPtr) ||
        !memory.Read32(pauseTopPtr + Nsmb2UiOffsets::kPauseTopNullPaneArrayOff, &pausePanePtr) ||
        !ui_detail::IsValidGuestPtr(pausePanePtr) ||
        !memory.Read32(pausePanePtr + Nsmb2UiOffsets::kLytPaneTranslateYOff, &tyBits)) {
        return false;
    }
    // Check IEEE-754 float bits directly without <bit> dependency if needed:
    // +0.0F == 0x00000000U, -0.0F == 0x80000000U (N_Pause_00 default mTranslate.y == 0).
    if (tyBits != 0x00000000U && tyBits != 0x80000000U) {
        return false;
    }
    const uint32_t liftYBits = (snap.Scene == Nsmb2SceneId::Course)
        ? Nsmb2UiOffsets::kCoursePauseBannerLiftYBits
        : Nsmb2UiOffsets::kMapPauseBannerLiftYBits;
    return memory.Write32(pausePanePtr + Nsmb2UiOffsets::kLytPaneTranslateYOff, liftYBits);
}

// Hides PauseTop_00's upper-screen N_Save_00 ("Saving...") and N_Wait_00
// ("Please wait...") null panes on ScCourseSelect so raw floating yellow
// "Saving..." text NEVER bleeds over Mario & Luigi when the bottom Save dialog
// opens or closes (verified EUR PauseTop_00 0x0034C4D4..0x0034CD80: +0x14C =
// N_Save_00, +0x154 = N_Wait_00, [pane + 0xB7] bit 0 = nw::lyt::Pane visible).
template <typename Memory>
inline bool TryHideNsmb2PauseTopSaveText(
    const Memory& memory, const Nsmb2UiAddressTable& addrs,
    const Nsmb2UiGuestSnapshot& snap) noexcept {
    if (!addrs.Supported || !snap.Valid ||
        snap.Scene != Nsmb2SceneId::CourseSelect ||
        addrs.MapPauseMgrInstance == 0U) {
        return false;
    }
    uint32_t pauseMgrPtr = 0U;
    uint32_t pauseTopPtr = 0U;
    if (!memory.Read32(addrs.MapPauseMgrInstance, &pauseMgrPtr) ||
        !ui_detail::IsValidGuestPtr(pauseMgrPtr) ||
        !memory.Read32(pauseMgrPtr + Nsmb2UiOffsets::kCoursePauseMgrTopOff, &pauseTopPtr) ||
        !ui_detail::IsValidGuestPtr(pauseTopPtr)) {
        return false;
    }
    bool hiddenAny = false;
    for (const uint32_t paneSlotOff : {Nsmb2UiOffsets::kPauseTopSavePaneOff,
                                       Nsmb2UiOffsets::kPauseTopWaitPaneOff}) {
        uint32_t panePtr = 0U;
        uint8_t flags = 0U;
        if (!memory.Read32(pauseTopPtr + paneSlotOff, &panePtr) ||
            !ui_detail::IsValidGuestPtr(panePtr) ||
            !memory.Read8(panePtr + Nsmb2UiOffsets::kLytPaneFlagsOffset, &flags)) {
            continue;
        }
        if ((flags & 0x01U) != 0U) {
            if (memory.Write8(panePtr + Nsmb2UiOffsets::kLytPaneFlagsOffset,
                              static_cast<uint8_t>(flags & ~0x01U))) {
                hiddenAny = true;
            }
        }
    }
    return hiddenAny;
}

// Directly selects and confirms a CommonWindowA menu button (Continue=6,
// Quick Save/Save=8, Quit=10) via guest ButtonGroup state with ZERO timed
// synthetic button presses. Verified from CommonWindowA::getDecidedButton
// (0x003662A8) and MapPauseMenu::execute (0x0037EA00..0x0037EAD0):
//   - Scans CommonWindowA->mButtons[0..6] (cw + 0x794, stride 0x1CC) for exact
//     [btn + 0x3C] == targetButtonId.
//   - Requires CommonWindowA to be Active (so CommonWindowA::close() at
//     0x00366FF8 transitions cleanly when Continue is chosen).
//   - Sets mSelectedButton, mFocusButton, and mFlags |= kButtonGroupFlagDecided.
template <typename Memory>
[[nodiscard]] inline bool TryConfirmNsmb2CommonWindowButton(
    const Memory& memory, const Nsmb2UiAddressTable& addrs,
    int32_t targetButtonId) noexcept {
    if (!addrs.Supported || addrs.CommonWindowAInstance == 0U ||
        (targetButtonId != Nsmb2UiOffsets::kCommonWindowBtnIdContinue &&
         targetButtonId != Nsmb2UiOffsets::kCommonWindowBtnIdSave &&
         targetButtonId != Nsmb2UiOffsets::kCommonWindowBtnIdQuit)) {
        return false;
    }
    uint32_t cwPtr = 0U;
    if (!memory.Read32(addrs.CommonWindowAInstance, &cwPtr) ||
        !ui_detail::IsValidGuestPtr(cwPtr)) {
        return false;
    }
    if (ui_detail::ReadPanelLifecycle(memory, cwPtr, addrs) != Nsmb2PanelLifecycle::Active) {
        return false;
    }
    uint8_t ltype = 0xFFU;
    if (!memory.Read8(cwPtr + Nsmb2UiOffsets::kCommonWindowLayoutType, &ltype) || ltype > 2U) {
        return false;
    }
    uint32_t matchedBtnAddr = 0U;
    for (uint32_t i = 0U; i < Nsmb2UiOffsets::kCommonWindowBtnCount; ++i) {
        const uint32_t btnAddr =
            cwPtr + Nsmb2UiOffsets::kCommonWindowBtnArray + i * Nsmb2UiOffsets::kCommonWindowBtnStride;
        uint32_t rawId = 0xFFFFFFFFU;
        if (memory.Read32(btnAddr + Nsmb2UiOffsets::kButtonIdOffset, &rawId) &&
            static_cast<int32_t>(rawId) == targetButtonId) {
            matchedBtnAddr = btnAddr;
            break;
        }
    }
    if (matchedBtnAddr == 0U) {
        return false;
    }
    const uint32_t btnGroup = cwPtr + Nsmb2UiOffsets::kCommonWindowBtnGroup;
    uint32_t flags = 0U;
    if (!memory.Read32(btnGroup + Nsmb2UiOffsets::kButtonGroupFlagsOff, &flags)) {
        return false;
    }
    if (!memory.Write32(btnGroup + Nsmb2UiOffsets::kButtonGroupSelectedPtr, matchedBtnAddr) ||
        !memory.Write32(btnGroup + Nsmb2UiOffsets::kButtonGroupFocusPtr, matchedBtnAddr)) {
        return false;
    }
    return memory.Write32(btnGroup + Nsmb2UiOffsets::kButtonGroupFlagsOff,
                          flags | Nsmb2UiOffsets::kButtonGroupFlagDecided);
}

// Safely transitions ScOpeningDemo into NSMB2's own native end-of-cutscene
// fadeout state (mEndDelay = 0, mEndPhase = 1 at OpeningDemoMgr::execute
// 0x003A55A0) so both screens fade to black cleanly and ScOpeningDemo::destroy
// runs full native cleanup + initial save before entering World 1 Map.
template <typename Memory>
[[nodiscard]] inline bool TryTriggerNsmb2OpeningCutsceneSkip(
    const Memory& memory, const Nsmb2UiAddressTable& addrs) noexcept {
    if (!addrs.Supported || addrs.OpeningDemoMgrInstance == 0U) {
        return false;
    }
    uint16_t curScene = 0xFFFFU;
    if (!memory.Read16(addrs.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId, &curScene) ||
        static_cast<Nsmb2SceneId>(curScene) != Nsmb2SceneId::OpeningDemo) {
        return false;
    }
    uint32_t demoPtr = 0U;
    uint8_t mode = 0xFFU;
    uint32_t frame = 0U;
    uint8_t endPhase = 0xFFU;
    if (!memory.Read32(addrs.OpeningDemoMgrInstance, &demoPtr) ||
        !ui_detail::IsValidGuestPtr(demoPtr) ||
        !memory.Read8(demoPtr + Nsmb2UiOffsets::kOpeningDemoModeOff, &mode) ||
        mode != 0U ||
        !memory.Read32(demoPtr + Nsmb2UiOffsets::kOpeningDemoFrameOff, &frame) ||
        frame < Nsmb2UiOffsets::kOpeningDemoSkipReadyMinFrame ||
        !memory.Read8(demoPtr + Nsmb2UiOffsets::kOpeningDemoEndPhaseOff, &endPhase) ||
        endPhase != 0U) {
        return false;
    }
    (void)memory.Write8(demoPtr + Nsmb2UiOffsets::kOpeningDemoSoundMuteOff, 1U);
    if (!memory.Write32(demoPtr + Nsmb2UiOffsets::kOpeningDemoEndDelayOff, 0U)) {
        return false;
    }
    return memory.Write8(demoPtr + Nsmb2UiOffsets::kOpeningDemoEndPhaseOff, 1U);
}

// Build-independent ARM32 signature resolution for SoundArchiveMgr::sInstance
// from BgmMgr::handleOpeningDemoBgm (EUR/USA/JPN fast-hit at 0x0028B664; hot
// scan fallback covers KOR/TWN and all 5 Gold/Special Edition builds).
template <typename Memory>
[[nodiscard]] inline uint32_t TryResolveOpeningBgmSoundMgrPtr(
    const Memory& memory, const Nsmb2BuildInfo& build) noexcept {
    const uint32_t textStart = build.Segments.TextAddress;
    const uint32_t textEnd = textStart + build.Segments.TextSize;
    if (build.Segments.TextSize < 0xD0U || textEnd < textStart) {
        return 0U;
    }
    const auto matchAt = [&](uint32_t pc) noexcept -> uint32_t {
        if (pc < textStart || pc + 0xD0U > textEnd || (pc & 3U) != 0U) {
            return 0U;
        }
        uint32_t w0 = 0U, w1 = 0U, w2 = 0U;
        if (!memory.Read32(pc + 0x00U, &w0) || w0 != Nsmb2UiOffsets::kOpeningBgmSigWord0 ||
            !memory.Read32(pc + 0x04U, &w1) || w1 != Nsmb2UiOffsets::kOpeningBgmSigWord1 ||
            !memory.Read32(pc + 0x08U, &w2) || w2 != Nsmb2UiOffsets::kOpeningBgmSigWord2) {
            return 0U;
        }
        uint32_t id0 = 0U, id1 = 0U, id2 = 0U, id3 = 0U, ptrAddr = 0U;
        if (!memory.Read32(pc + Nsmb2UiOffsets::kOpeningBgmId0Off, &id0) ||
            id0 != Nsmb2UiOffsets::kOpeningBgmId0 ||
            !memory.Read32(pc + Nsmb2UiOffsets::kOpeningBgmId1Off, &id1) ||
            id1 != Nsmb2UiOffsets::kOpeningBgmId1 ||
            !memory.Read32(pc + Nsmb2UiOffsets::kOpeningBgmId2Off, &id2) ||
            id2 != Nsmb2UiOffsets::kOpeningBgmId2 ||
            !memory.Read32(pc + Nsmb2UiOffsets::kOpeningBgmId3Off, &id3) ||
            id3 != Nsmb2UiOffsets::kOpeningBgmId3 ||
            !memory.Read32(pc + Nsmb2UiOffsets::kOpeningBgmLiteralOff, &ptrAddr) ||
            !build.IsDataAddress(ptrAddr)) {
            return 0U;
        }
        return ptrAddr;
    };

    if (const uint32_t fastHit = matchAt(Nsmb2UiOffsets::kOpeningBgmSigFastPc); fastHit != 0U) {
        return fastHit;
    }
    const uint32_t scanMax = textEnd - 0xD0U;
    const uint32_t hotLo = (textStart + 0x140000U <= scanMax) ? (textStart + 0x140000U) : textStart;
    const uint32_t hotHi = (textStart + 0x220000U <= scanMax) ? (textStart + 0x220000U) : scanMax;
    for (uint32_t pc = hotLo; pc <= hotHi; pc += 4U) {
        if (const uint32_t hit = matchAt(pc); hit != 0U) {
            return hit;
        }
    }
    for (uint32_t pc = textStart; pc <= scanMax; pc += 4U) {
        if (pc >= hotLo && pc <= hotHi) {
            continue;
        }
        if (const uint32_t hit = matchAt(pc); hit != 0U) {
            return hit;
        }
    }
    return 0U;
}

// Cleanly fades out an active nw::snd::internal::BasicSound (or immediately
// arms AutoStop shutdown for unstarted/pre-prepared or paused sounds without
// ever triggering playback!), mirroring nw::snd::internal::BasicSound::Stop
// (EUR 0x00199EFC) and BasicSound::Update (0x0019A214). Idempotent across frames.
template <typename Memory>
[[nodiscard]] inline bool TryFadeOutNsmb2BasicSound(
    const Memory& memory, uint32_t basicSound, uint32_t fadeFrames) noexcept {
    if (!ui_detail::IsValidGuestPtr(basicSound)) {
        return false;
    }
    uint8_t startFlag = 0U;
    uint8_t startedFlag = 0U;
    uint8_t autoStopFlag = 0U;
    uint8_t fadeOutFlag = 0U;
    uint8_t pauseState = 0U;
    if (!memory.Read8(basicSound + Nsmb2UiOffsets::kBasicSoundStartFlagOff, &startFlag) ||
        !memory.Read8(basicSound + Nsmb2UiOffsets::kBasicSoundStartedFlagOff, &startedFlag) ||
        !memory.Read8(basicSound + Nsmb2UiOffsets::kBasicSoundAutoStopFlagOff, &autoStopFlag) ||
        !memory.Read8(basicSound + Nsmb2UiOffsets::kBasicSoundFadeOutFlagOff, &fadeOutFlag) ||
        !memory.Read8(basicSound + Nsmb2UiOffsets::kBasicSoundPauseStateOff, &pauseState)) {
        return false;
    }

    const auto armImmediateShutdown = [&]() noexcept -> bool {
        if (startFlag != 0U) {
            (void)memory.Write8(basicSound + Nsmb2UiOffsets::kBasicSoundStartFlagOff, 0U);
        }
        if (autoStopFlag != 0U && pauseState == 0U) {
            uint32_t curAutoCtr = 1U;
            if (memory.Read32(basicSound + Nsmb2UiOffsets::kBasicSoundAutoStopCounterOff, &curAutoCtr) &&
                curAutoCtr == 0U) {
                return true; // Already armed for immediate Shutdown()
            }
        }
        (void)memory.Write32(basicSound + Nsmb2UiOffsets::kBasicSoundAutoStopCounterOff, 0U);
        (void)memory.Write8(basicSound + Nsmb2UiOffsets::kBasicSoundPauseStateOff, 0U);
        // Write mAutoStopFlag LAST so BasicSound::Update sees mAutoStopCounter==0.
        return memory.Write8(basicSound + Nsmb2UiOffsets::kBasicSoundAutoStopFlagOff, 1U);
    };

    // Unstarted / pre-prepared streams (mStartedFlag == 0) MUST NOT be faded in
    // or started; arm mAutoStopFlag so BasicSound::Update calls Shutdown() cleanly
    // on the next audio tick before playback ever begins.
    if (startedFlag == 0U || fadeFrames == 0U || pauseState == 2U) {
        return armImmediateShutdown();
    }

    uint32_t originRaw = 0x3F800000U;
    uint32_t targetRaw = 0x3F800000U;
    uint32_t frameRaw = 0U;
    uint32_t counterRaw = 0U;
    if (!memory.Read32(basicSound + Nsmb2UiOffsets::kBasicSoundFadeOriginOff, &originRaw) ||
        !memory.Read32(basicSound + Nsmb2UiOffsets::kBasicSoundFadeTargetOff, &targetRaw) ||
        !memory.Read32(basicSound + Nsmb2UiOffsets::kBasicSoundFadeFramesOff, &frameRaw) ||
        !memory.Read32(basicSound + Nsmb2UiOffsets::kBasicSoundFadeCounterOff, &counterRaw)) {
        return false;
    }
    float origin = std::bit_cast<float>(originRaw);
    float target = std::bit_cast<float>(targetRaw);
    if (!std::isfinite(origin)) {
        origin = 1.0F;
    }
    if (!std::isfinite(target)) {
        target = 1.0F;
    }
    const int32_t frame = static_cast<int32_t>(frameRaw);
    const int32_t counter = static_cast<int32_t>(counterRaw);

    // Idempotency guard: already fading cleanly to 0 within fadeFrames.
    if (fadeOutFlag != 0U && target <= 0.0001F && frame > 0 &&
        (frame - counter) <= static_cast<int32_t>(fadeFrames)) {
        return true;
    }

    float curVol = target;
    if (frame > 0 && counter < frame) {
        const float ratio = (counter > 0)
                                ? (static_cast<float>(counter) / static_cast<float>(frame))
                                : 0.0F;
        curVol = origin + (target - origin) * ratio;
    }
    curVol = std::clamp(curVol, 0.0F, 1.0F);
    const int32_t scaledFrames = static_cast<int32_t>(curVol * static_cast<float>(fadeFrames));
    if (scaledFrames <= 0) {
        return armImmediateShutdown();
    }

    (void)memory.Write32(basicSound + Nsmb2UiOffsets::kBasicSoundFadeOriginOff,
                         std::bit_cast<uint32_t>(curVol));
    (void)memory.Write32(basicSound + Nsmb2UiOffsets::kBasicSoundFadeTargetOff, 0x00000000U);
    (void)memory.Write32(basicSound + Nsmb2UiOffsets::kBasicSoundFadeFramesOff,
                         static_cast<uint32_t>(scaledFrames));
    (void)memory.Write32(basicSound + Nsmb2UiOffsets::kBasicSoundFadeCounterOff, 0U);
    (void)memory.Write8(basicSound + Nsmb2UiOffsets::kBasicSoundAutoStopFlagOff, 0U);
    (void)memory.Write8(basicSound + Nsmb2UiOffsets::kBasicSoundPauseStateOff, 0U);
    (void)memory.Write8(basicSound + Nsmb2UiOffsets::kBasicSoundUnpauseFlagOff, 0U);
    // Write mFadeOutFlag LAST so BasicSound::Update sees the complete fade ramp.
    return memory.Write8(basicSound + Nsmb2UiOffsets::kBasicSoundFadeOutFlagOff, 1U);
}

// Walks SoundArchivePlayer's SoundPlayer intrusive lists for the requested
// player indices and smoothly fades/stops every sound on them (excluding
// PLAYER_SE_SYSTEM). Safe against concurrent audio-thread mutation via a
// bounded hop cap and pointer validation.
template <typename Memory>
[[nodiscard]] inline bool TryFadeOutNsmb2SoundPlayers(
    const Memory& memory, uint32_t soundArchiveMgrPtrAddr,
    std::initializer_list<uint32_t> playerIndices,
    uint32_t fadeFrames = Nsmb2UiOffsets::kOpeningBgmFadeFrames) noexcept {
    if (!ui_detail::IsValidGuestPtr(soundArchiveMgrPtrAddr)) {
        return false;
    }
    uint32_t soundMgr = 0U;
    uint32_t wrapper = 0U;
    uint32_t playerCount = 0U;
    uint32_t playersBase = 0U;
    if (!memory.Read32(soundArchiveMgrPtrAddr, &soundMgr) ||
        !ui_detail::IsValidGuestPtr(soundMgr) ||
        !memory.Read32(soundMgr + Nsmb2UiOffsets::kSoundArchiveMgrPlayerWrapperOff, &wrapper) ||
        !ui_detail::IsValidGuestPtr(wrapper) ||
        !memory.Read32(wrapper + Nsmb2UiOffsets::kSoundPlayerWrapperCountOff, &playerCount) ||
        playerCount == 0U || playerCount > 32U ||
        !memory.Read32(wrapper + Nsmb2UiOffsets::kSoundPlayerWrapperArrayOff, &playersBase) ||
        !ui_detail::IsValidGuestPtr(playersBase)) {
        return false;
    }
    bool fadedAny = false;
    for (const uint32_t idx : playerIndices) {
        if (idx >= playerCount) {
            continue;
        }
        const uint32_t head = playersBase + idx * Nsmb2UiOffsets::kSoundPlayerStride +
                              Nsmb2UiOffsets::kSoundPlayerListHeadOff;
        uint32_t node = 0U;
        if (!memory.Read32(head, &node)) {
            continue;
        }
        for (uint32_t hops = 0U; hops < 24U && node != head; ++hops) {
            if (!ui_detail::IsValidGuestPtr(node) ||
                node <= Nsmb2UiOffsets::kBasicSoundPlayerLinkOff) {
                break;
            }
            uint32_t nextNode = 0U;
            if (!memory.Read32(node, &nextNode)) {
                break;
            }
            const uint32_t basicSound = node - Nsmb2UiOffsets::kBasicSoundPlayerLinkOff;
            if (TryFadeOutNsmb2BasicSound(memory, basicSound, fadeFrames)) {
                fadedAny = true;
            }
            if (nextNode == node) {
                break;
            }
            node = nextNode;
        }
    }
    return fadedAny;
}

// Smoothly fades out active OpeningDemo BGM & cutscene SFX/voices and cleanly
// cancels any pre-prepared unstarted BGM stream on SoundArchiveMgr +0x2C/+0x30
// plus PLAYER_BGM_MAIN (0), PLAYER_SE_DEMO (4), PLAYER_SE_PLAYER (6), and
// PLAYER_SE_PLAYER_JUMP (7) so zero cutscene audio bleeds onto World 1 Map.
template <typename Memory>
[[nodiscard]] inline bool TryFadeOutNsmb2OpeningDemoBgm(
    const Memory& memory, uint32_t soundArchiveMgrPtrAddr,
    uint32_t fadeFrames = Nsmb2UiOffsets::kOpeningBgmFadeFrames) noexcept {
    if (!ui_detail::IsValidGuestPtr(soundArchiveMgrPtrAddr)) {
        return false;
    }
    uint32_t soundMgr = 0U;
    if (!memory.Read32(soundArchiveMgrPtrAddr, &soundMgr) ||
        !ui_detail::IsValidGuestPtr(soundMgr)) {
        return false;
    }
    bool fadedAny = false;
    for (const uint32_t handleOff : {Nsmb2UiOffsets::kSoundArchiveMgrOpeningHandle0Off,
                                     Nsmb2UiOffsets::kSoundArchiveMgrOpeningHandle1Off}) {
        uint32_t basicSound = 0U;
        if (!memory.Read32(soundMgr + handleOff, &basicSound) ||
            !ui_detail::IsValidGuestPtr(basicSound)) {
            continue;
        }
        if (TryFadeOutNsmb2BasicSound(memory, basicSound, fadeFrames)) {
            fadedAny = true;
        }
    }
    if (TryFadeOutNsmb2SoundPlayers(
            memory, soundArchiveMgrPtrAddr,
            {Nsmb2UiOffsets::kSoundPlayerIdxBgmMain,
             Nsmb2UiOffsets::kSoundPlayerIdxSeDemo,
             Nsmb2UiOffsets::kSoundPlayerIdxSePlayer,
             Nsmb2UiOffsets::kSoundPlayerIdxSePlayerJump},
            fadeFrames)) {
        fadedAny = true;
    }
    return fadedAny;
}

// Fades out Title Attract cutscene SFX on PLAYER_SE_DEMO (index 4 ONLY, leaving
// Title BGM on PLAYER_BGM_MAIN untouched), mirroring Nintendo's native skip at
// EUR 0x0028BB98.
template <typename Memory>
[[nodiscard]] inline bool TryFadeOutNsmb2TitleAttractSfx(
    const Memory& memory, uint32_t soundArchiveMgrPtrAddr,
    uint32_t fadeFrames = Nsmb2UiOffsets::kOpeningBgmFadeFrames) noexcept {
    return TryFadeOutNsmb2SoundPlayers(
        memory, soundArchiveMgrPtrAddr,
        {Nsmb2UiOffsets::kSoundPlayerIdxSeDemo},
        fadeFrames);
}

// Safely transitions ScTitleMenu's Peach's Castle attract cutscene (state 3)
// into NSMB2's native end-of-attract fadeout (state 4 with timer < 0 at
// OpeningDemoMgr 0x003A2A84) so pressing A/B/X/Y/+/-/touch during attract
// playback returns cleanly to Solo/Co-op/Options without A bleeding into
// TitleModeSelect's hidden Solo Play button on the same frame!
template <typename Memory>
[[nodiscard]] inline bool TryTriggerNsmb2TitleAttractSkip(
    const Memory& memory, const Nsmb2UiAddressTable& addrs) noexcept {
    if (!addrs.Supported || addrs.OpeningDemoMgrInstance == 0U) {
        return false;
    }
    uint16_t curScene = 0xFFFFU;
    if (!memory.Read16(addrs.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId, &curScene) ||
        static_cast<Nsmb2SceneId>(curScene) != Nsmb2SceneId::TitleMenu) {
        return false;
    }
    uint32_t demoPtr = 0U;
    uint8_t mode = 0xFFU;
    uint8_t titleState = 0xFFU;
    if (!memory.Read32(addrs.OpeningDemoMgrInstance, &demoPtr) ||
        !ui_detail::IsValidGuestPtr(demoPtr) ||
        !memory.Read8(demoPtr + Nsmb2UiOffsets::kOpeningDemoModeOff, &mode) ||
        mode != 1U ||
        !memory.Read8(demoPtr + Nsmb2UiOffsets::kOpeningDemoTitleStateOff, &titleState) ||
        titleState != 3U) {
        return false;
    }
    (void)memory.Write8(demoPtr + Nsmb2UiOffsets::kOpeningDemoSoundMuteOff, 1U);
    if (!memory.Write32(demoPtr + Nsmb2UiOffsets::kOpeningDemoTitleTimerOff, 0xFFFFFFFFU)) {
        return false;
    }
    return memory.Write8(demoPtr + Nsmb2UiOffsets::kOpeningDemoTitleStateOff, 4U);
}

// Lock-free tear-free double-buffered snapshot channel (game thread writer -> host thread reader).
using Nsmb2UiGuestBridge = StarboardCtr::DoubleBufferedSnapshotChannel<Nsmb2UiGuestSnapshot>;

[[nodiscard]] inline Nsmb2UiGuestBridge& SharedNsmb2UiGuestBridge() noexcept {
    static Nsmb2UiGuestBridge bridge{};
    return bridge;
}

inline void PublishNsmb2UiGuestSnapshot(const Nsmb2UiGuestSnapshot& snap) noexcept {
    (void)SharedNsmb2UiGuestBridge().Publish(snap);
}

[[nodiscard]] inline Nsmb2UiGuestSnapshot LoadNsmb2UiGuestSnapshot() noexcept {
    return SharedNsmb2UiGuestBridge().Load();
}

} // namespace StarboardTitle
