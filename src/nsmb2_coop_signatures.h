#pragma once

// Verified worldwide (5 Standard + 5 Gold/Special Edition) ARM32 opcode signatures, guest
// addresses, controller translation, and UDS-bypass state helpers for
// New Super Mario Bros. 2 native NSMBUD-style couch co-op.
//
// All code and comments in this header are pure ASCII. Zero timed/frame-counted
// synthetic button presses are used anywhere; all co-op injection operates
// directly on NSMB2's native dNetGameMgr / SyncedPad[2] / dNetGameData state.
// Unknown or modified builds fail signature verification closed cleanly.

#include "nsmb2_build_signatures.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace StarboardTitle {
namespace nsmb2_coop {

struct OpcodeSig4 {
    const char* Name = "";
    uint32_t Addr = 0U;
    std::array<uint32_t, 4U> Words{};
};

// Verified EUR v0 segment boundaries (retained for compatibility with tests).
inline constexpr uint32_t kEurTextStart   = 0x00100000U;
inline constexpr uint32_t kEurTextEnd     = 0x00569484U;
inline constexpr uint32_t kEurRodataStart = 0x0056A000U;
inline constexpr uint32_t kEurRodataEnd   = 0x005D95CCU;
inline constexpr uint32_t kEurDataStart   = 0x005DA000U;
inline constexpr uint32_t kEurDataEnd     = 0x00602F40U;
inline constexpr uint32_t kEurBssStart    = 0x00603000U;
inline constexpr uint32_t kEurBssEnd      = 0x006C1EB4U;

inline constexpr size_t kNsmb2CoopCoreSignatureCount  = 29U;
inline constexpr size_t kNsmb2CoopExtraSignatureCount = 20U;
inline constexpr size_t kNsmb2CoopSignatureCount =
    kNsmb2CoopCoreSignatureCount + kNsmb2CoopExtraSignatureCount;

// Synthetic PC sentinel range reserved for NSMB2 co-op hooks (disjoint from
// kBgDrawPreHookPc = 0xFFFF0210 / kBgDrawPostHookPc = 0xFFFF0214 / kTitleDrawPreHookPc = 0xFFFF0218).
inline constexpr uint32_t kCoopMainLoopPreHookPc          = 0xFFFF0240U;
inline constexpr uint32_t kCoopMidFramePreHookPc          = 0xFFFF0244U;
inline constexpr uint32_t kCoopPackPacketPostPc           = 0xFFFF0248U;
inline constexpr uint32_t kCoopTitleMatchBeginPc          = 0xFFFF024CU;
inline constexpr uint32_t kCoopTitleMatchExecPc           = 0xFFFF0250U;
inline constexpr uint32_t kCoopTitleMatchCheckPc          = 0xFFFF0254U;
inline constexpr uint32_t kCoopTitleMatchFinishPc         = 0xFFFF0258U;
inline constexpr uint32_t kCoopPlayerBodyCollideHookPc    = 0xFFFF025CU;
inline constexpr uint32_t kCoopPlayerAttackCollideHookPc  = 0xFFFF0260U;
inline constexpr uint32_t kCoopTitleModeExecPc            = 0xFFFF0264U;
inline constexpr uint32_t kCoopTitleModeTickDonePc        = 0xFFFF0268U;
inline constexpr uint32_t kCoopTitleModeFinishPc          = 0xFFFF026CU;
inline constexpr uint32_t kCoopCoursePauseMainBeginPc     = 0xFFFF0270U;
inline constexpr uint32_t kCoopCoursePauseMainBeginPostPc = 0xFFFF0274U;
inline constexpr uint32_t kCoopCoursePauseMainBeginDonePc = 0xFFFF0278U;
inline constexpr uint32_t kCoopCamCourseExecPc            = 0xFFFF027CU;
inline constexpr uint32_t kCoopCamPlayerExecPc            = 0xFFFF0280U;
// Synthetic PCs for optional NSMB2 Gameplay QoL hooks (Always allow Save on
// World Map & silent Autosave after every level; dynamically verified against
// live MapPauseMgr vtable + ARM32 opcodes across all 10 worldwide builds).
inline constexpr uint32_t kQolMapPauseMainBeginPc         = 0xFFFF0284U;
inline constexpr uint32_t kQolMapPauseMainBeginPostPc     = 0xFFFF0288U;
inline constexpr uint32_t kQolMapPauseMainExecPc          = 0xFFFF028CU;
inline constexpr uint32_t kQolMapPauseMainExecPostPc      = 0xFFFF0290U;
inline constexpr uint32_t kQolAutosaveCopyPc              = 0xFFFF0294U;
inline constexpr uint32_t kQolAutosaveStartPc             = 0xFFFF0298U;
inline constexpr uint32_t kQolAutosaveDonePc              = 0xFFFF029CU;

// NSMB2 Scene IDs (stored as uint16_t at SceneMgr::sState + 0x0A; verified
// identical across all 10 worldwide ActorProfileId tables).
enum class Nsmb2SceneId : uint16_t {
    StartUp        = 4U,
    TitleMenu      = 5U,
    OpeningDemo    = 6U,
    CoinRushMenu   = 7U,
    CoinRushMii    = 8U,
    CoinRushResult = 9U,
    Matching       = 10U,
    PiaErr         = 11U,
    Shop           = 12U,
    PackSelect     = 13U,
    Congratulation = 14U,
    ExceedCoinNum  = 15U,
    Course         = 16U,
    CourseIn       = 17U,
    CourseSelect   = 18U,
    GameOver       = 19U,
};

// dNetGameMgr::mState values (+0x10 on *[NetGameMgrPtr]).
inline constexpr uint32_t kNetStateSolo             = 0U;
inline constexpr uint32_t kNetStatePauseSyncReq     = 32U;
inline constexpr uint32_t kNetStateSyncPaused       = 37U;
inline constexpr uint32_t kNetStateResumeSyncReq    = 39U;
inline constexpr uint32_t kNetStateCoopActive       = 50U;
inline constexpr uint32_t kNetStateDisconnectHost   = 51U;
inline constexpr uint32_t kNetStateDisconnectClient = 53U;
inline constexpr uint32_t kNetStateDisconnectForce  = 54U;

// dNetGameMgr::mHidSyncState values (+0x51 on *[NetGameMgrPtr]).
inline constexpr uint8_t kHidSyncStateIdle  = 0U;
inline constexpr uint8_t kHidSyncStateReady = 5U;

// Named sead::Controller button bits used by NSMB2.
inline constexpr uint32_t kSeadBtnA           = 0x00000001U;
inline constexpr uint32_t kSeadBtnB           = 0x00000002U;
inline constexpr uint32_t kSeadBtnX           = 0x00000008U;
inline constexpr uint32_t kSeadBtnY           = 0x00000010U;
inline constexpr uint32_t kSeadBtnStart       = 0x00000800U;
inline constexpr uint32_t kSeadBtnSelect      = 0x00001000U;
inline constexpr uint32_t kSeadBtnL           = 0x00002000U;
inline constexpr uint32_t kSeadBtnR           = 0x00004000U;
inline constexpr uint32_t kSeadBtnUp          = 0x00010000U;
inline constexpr uint32_t kSeadBtnDown        = 0x00020000U;
inline constexpr uint32_t kSeadBubbleChord    = kSeadBtnL | kSeadBtnR;
// sead::Controller left-stick cardinal direction bits (distinct from D-pad 0x000F0000).
inline constexpr uint32_t kSeadStickUp        = 0x00100000U;
inline constexpr uint32_t kSeadStickDown      = 0x00200000U;
inline constexpr uint32_t kSeadStickLeft      = 0x00400000U;
inline constexpr uint32_t kSeadStickRight     = 0x00800000U;
inline constexpr uint32_t kSeadStickVertMask  = kSeadStickUp | kSeadStickDown;
inline constexpr uint32_t kSeadStickHorizMask = kSeadStickLeft | kSeadStickRight;
// Menu navigation/confirm/cancel mask for P2 pause-menu pass-through (A, B, D-pad, left stick).
inline constexpr uint32_t kSeadMenuNavMask    = kSeadBtnA | kSeadBtnB | 0x00FF0000U;

// Guest struct field offsets (verified bit-for-bit identical across all 10 worldwide code.bin builds).
struct Nsmb2CoopOffsets {
    // dNetGameMgr (*[NetGameMgrPtr])
    static constexpr uint32_t kNetMgrState         = 0x10U; // uint32_t
    static constexpr uint32_t kNetMgrIsClient      = 0x15U; // int8_t (0=Host/P1, 1=Client/P2)
    static constexpr uint32_t kNetMgrLocalNodeId   = 0x2CU; // uint8_t
    static constexpr uint32_t kNetMgrRemoteNodeId  = 0x34U; // uint8_t
    static constexpr uint32_t kNetMgrHidSyncActive = 0x50U; // uint8_t (0 skips HidSync)
    static constexpr uint32_t kNetMgrHidSyncState  = 0x51U; // uint8_t (5/9 = sync ready)
    static constexpr uint32_t kNetMgrDisconnecting = 0x52U; // uint8_t
    static constexpr uint32_t kNetMgrStarted       = 0x58U; // uint8_t

    // dNetGameFlagMgr (*[NetGameFlagMgrPtr])
    static constexpr uint32_t kFlagMgrNetPaused      = 0x10U; // uint32_t (0 = active)
    static constexpr uint32_t kFlagMgrDisconnectFlag = 0x20U; // uint8_t

    // dNetGameErrMgr (*[NetGameErrMgrPtr])
    static constexpr uint32_t kErrMgrRes0  = 0x10U; // uint32_t
    static constexpr uint32_t kErrMgrRes1  = 0x24U; // uint32_t
    static constexpr uint32_t kErrMgrState = 0x38U; // uint32_t
    static constexpr uint32_t kErrMgrRes2  = 0x3CU; // uint32_t
    static constexpr uint32_t kErrMgrFlag0 = 0x50U; // uint8_t
    static constexpr uint32_t kErrMgrRes3  = 0x54U; // uint32_t
    static constexpr uint32_t kErrMgrFlag1 = 0x68U; // uint8_t
    static constexpr uint32_t kErrMgrFlag2 = 0x69U; // uint8_t
    static constexpr uint32_t kErrMgrFlag3 = 0x6AU; // uint8_t

    // dNetGameData (*[NetGameDataPtr])
    static constexpr uint32_t kNetDataLocalPacket = 0xD8U;  // uint8_t[64]
    static constexpr uint32_t kNetDataP1Packet    = 0x118U; // uint8_t[64]
    static constexpr uint32_t kNetDataP2Packet    = 0x158U; // uint8_t[64]
    static constexpr uint32_t kNetPacketSize      = 64U;
    static constexpr uint32_t kPktOffReserveItem  = 0x04U;  // uint8_t -> PlayerInput bit 0x80
    static constexpr uint32_t kPktOffBubble       = 0x05U;  // uint8_t -> PlayerInput bit 0x100
    static constexpr uint32_t kPktOffBarrier      = 0x06U;  // uint8_t -> lockstep barrier ID

    // GameInfo (*[GameInfoPtr], size 0xA0)
    static constexpr uint32_t kGameInfoMode        = 0x10U; // uint8_t (0=Main, 1=CoinRush)
    static constexpr uint32_t kGameInfoPlayerSlot0 = 0x30U; // PlayerSlot[0] (24 bytes)
    static constexpr uint32_t kGameInfoPlayerSlot1 = 0x48U; // PlayerSlot[1] (24 bytes)
    static constexpr uint32_t kPlayerSlotActive    = 0x00U; // uint8_t
    static constexpr uint32_t kPlayerSlotLives     = 0x04U; // int32_t
    static constexpr uint32_t kPlayerSlotPowerup   = 0x08U; // uint8_t
    static constexpr uint32_t kPlayerSlotCharacter = 0x09U; // uint8_t (0=Mario, 1=Luigi)
    static constexpr uint32_t kGameInfoReserveP1   = 0x93U; // uint8_t (9=None)
    static constexpr uint32_t kGameInfoReserveP2   = 0x94U; // uint8_t (9=None)

    // PlayerMgr (*[PlayerMgrPtr])
    static constexpr uint32_t kPlayerMgrPlayers    = 0x40U; // PlayerObject*[2]
    static constexpr uint32_t kPlayerMgrActiveMask = 0x50U; // uint16_t (bit0=P1, bit1=P2)
    static constexpr uint32_t kPlayerMgrBubbleMask = 0x54U; // uint32_t

    // ActivePhysics & PlayerObject embedded ActivePhysics offsets (verified across all 10 builds):
    static constexpr uint32_t kActivePhysicsOwnerOff         = 0x0CU;   // Actor*
    static constexpr uint32_t kActivePhysicsCallbackOff      = 0x3CU;   // void (*)(ActivePhysics*, ActivePhysics*)
    static constexpr uint32_t kPlayerMainActivePhysicsOff    = 0x0088U; // main body hitbox
    static constexpr uint32_t kPlayerAttackActivePhysics0Off = 0x12E0U; // carry/attack hitbox 0
    static constexpr uint32_t kPlayerAttackActivePhysics1Off = 0x1398U; // carry/attack hitbox 1
    static constexpr uint32_t kPlayerBubbleActivePhysicsOff  = 0x4588U; // bubble/shell/mega hitbox

    // sead::ControllerMgr & sead::Controller (verified across all 10 builds):
    static constexpr uint32_t kCtrlMgrArrayCountOff = 0x00D0U; // uint32_t
    static constexpr uint32_t kCtrlMgrArrayPtrOff   = 0x00D8U; // Controller**
    static constexpr uint32_t kCtrlTrigOff          = 0x0004U; // uint32_t
    static constexpr uint32_t kCtrlHoldOff          = 0x0110U; // uint32_t
    static constexpr uint32_t kCtrlStickXOff        = 0x011CU; // float
    static constexpr uint32_t kCtrlStickYOff        = 0x0120U; // float

    // SceneMgr (static struct at SceneMgrStateAddr; SceneMgr::reloadCurrentScene
    // verified EUR 0x00483B38..0x00483B58 writes nextId @+0x08, param=0 @+0x14,
    // and sNextSceneTrigger @(SceneMgrStateAddr - 0xC0)).
    static constexpr uint32_t kSceneMgrNextId       = 0x08U; // uint16_t
    static constexpr uint32_t kSceneMgrCurrentId    = 0x0AU; // uint16_t
    static constexpr uint32_t kSceneMgrPrevId       = 0x0CU; // uint16_t
    static constexpr uint32_t kSceneMgrParam        = 0x14U; // uint32_t
    static constexpr uint32_t kSceneMgrTriggerDelta = 0xC0U; // SceneMgrStateAddr - 0xC0 (uint16_t)

    // ScCourse (*[ScCoursePtr])
    static constexpr uint32_t kScCourseGameMode        = 0x5CU;  // uint8_t (0=Main, 1=CoinRush)
    static constexpr uint32_t kScCourseReserveP1       = 0xDFU;  // uint8_t (9=None)
    static constexpr uint32_t kScCourseReserveP2       = 0xE0U;  // uint8_t (9=None)
    static constexpr uint32_t kScCourseReserveMirrorP1 = 0x174U; // uint8_t (display mirror)
    static constexpr uint32_t kScCourseReserveMirrorP2 = 0x175U; // uint8_t (display mirror)
    static constexpr uint32_t kScCourseIsCoop          = 0x186U; // uint8_t
    static constexpr uint32_t kScCourseIsClient        = 0x187U; // uint8_t

    // StockIcon_00 (*[StockIconPtr], size 0x6DC)
    static constexpr uint32_t kStockIconNextItem       = 0x650U; // uint8_t (0..8 item, 9=None)
    static constexpr uint32_t kStockIconChanged        = 0x653U; // uint8_t (1 triggers icon anim)
    static constexpr uint8_t  kReserveItemNone         = 9U;

    // AreaTask / CoursePauseActor (*[AreaTaskPtr])
    static constexpr uint32_t kAreaTaskToadHouseFlag   = 0x4DU;  // uint8_t (nonzero on Toad Houses)

    // CommonWindowA Course Pause button IDs
    static constexpr uint32_t kCommonWindowBtnReturnToMap = 8U;

    // WorldMapMgr (*[WorldMapMgrPtr])
    // +0x1C holds the active World Map event ID (39 = idle, 35 = Pause menu,
    // 0 = enter course). Toggling dNetGameMgr::mState strictly when idle prevents
    // switching MapPlayer between solo_enter and coop_enter mid-event.
    static constexpr uint32_t kWorldMapMgrCurrentEvent = 0x1CU; // uint32_t
    static constexpr uint32_t kWorldMapEventIdle       = 39U;

    // ScCourseSelect (*[uiAddrs->CourseSelectInstance], verified EUR 0x2F7F28..0x2F83E0):
    //   +0x3C: u8 netWaitStep (0=init, 1=wait pkt[6]==0, 2=wait isSyncReady, 3=done/Main)
    //   +0x3D: u8 netWaitActive (nonzero while Co-op State_NetWait is active)
    static constexpr uint32_t kCourseSelectNetWaitStep   = 0x3CU; // uint8_t
    static constexpr uint32_t kCourseSelectNetWaitActive = 0x3DU; // uint8_t

    // AreaTask camera/state fields (*[AreaTaskPtr], verified across all 10 builds)
    static constexpr uint32_t kAreaTaskZoneBounds      = 0x14U; // float[4] {L, B, R, T} full zone bounds
    static constexpr uint32_t kAreaTaskFixedZoomFlag   = 0x34U; // uint8_t (1 = boss / fixed-zoom room)
    static constexpr uint32_t kAreaTaskState           = 0x35U; // uint8_t (0=play, 1=pause, 2=event, 3=closing)

    // StageCamera / CourseCamera (*[StageCameraPtr], size 0x3A0, verified across all 10 builds)
    static constexpr uint32_t kStageCamZoom            = 0x14U; // float (1.0 = 320x192)
    static constexpr uint32_t kStageCamPrevZoom        = 0x18U; // float
    static constexpr uint32_t kStageCamZoneBounds      = 0x1CU; // float[4] {L, B, R, T} UpperBoundCtrl ground-ceiling rect (NOT full zone!)
    static constexpr uint32_t kStageCamEffectiveBounds = 0x2CU; // float[4] {L, B, R, T} ScrollLimitMgr effective bounds
    static constexpr uint32_t kStageCamRect            = 0x3CU; // float[4] {L, B, R, T}
    static constexpr uint32_t kStageCamPrevRect        = 0x4CU; // float[4] {L, B, R, T}
    static constexpr uint32_t kStageCamInnerRect       = 0x5CU; // float[4] {L, B, R, T}
    static constexpr uint32_t kStageCamDerivedWidth    = 0x6CU; // float
    static constexpr uint32_t kStageCamDerivedHeight   = 0x70U; // float
    static constexpr uint32_t kStageCamDerivedLeft     = 0x74U; // float
    static constexpr uint32_t kStageCamDerivedCenterX  = 0x78U; // float
    static constexpr uint32_t kStageCamDerivedRight    = 0x7CU; // float
    static constexpr uint32_t kStageCamDerivedTop      = 0x80U; // float
    static constexpr uint32_t kStageCamDerivedCenterY  = 0x84U; // float
    static constexpr uint32_t kStageCamDerivedBottom   = 0x88U; // float
    static constexpr uint32_t kStageCamScreenRect      = 0x8CU; // float[4] {L, -T, R, -B}
    static constexpr uint32_t kStageCamPrevScreenRect  = 0x9CU; // float[4] {L, -T, R, -B}
    static constexpr uint32_t kStageCamDistantViewX    = 0xACU; // float DistantView parallax centerX
    static constexpr uint32_t kStageCamDistantViewY    = 0xB0U; // float DistantView parallax centerY
    static constexpr uint32_t kStageCamScrollLimitMgrPtr = 0xB8U; // ScrollLimitMgr* (+0x00..+0x0C = immutable full zone bounds)
    static constexpr uint32_t kStageCamZoneSettingsPtr = 0xC4U; // ZoneCameraSettings*
    static constexpr uint32_t kStageCamAutoScrollPtr   = 0xD0U; // AutoScrollCtrl*
    static constexpr uint32_t kStageCamOverrideOff     = 0xD8U; // embedded CameraOverride
    static constexpr uint32_t kStageCamActive          = 0x109U; // uint8_t (0 = inactive/frozen)

    // ScrollLimitMgr (*[StageCamera + 0xB8])
    static constexpr uint32_t kScrollLimitMgrBaseBounds = 0x00U; // float[4] {L, B, R, T} full zone bounds

    // ZoneCameraSettings (*[StageCamera + 0xC4])
    static constexpr uint32_t kZoneSettingsMaxZoom     = 0x10U; // float
    static constexpr uint32_t kZoneSettingsTransFrames = 0x18U; // uint32_t (>1 = zone transition)
    static constexpr uint32_t kZoneSettingsScrollState = 0x1CU; // uint8_t (nonzero = goal/intro/mega)
    static constexpr uint32_t kZoneSettingsGoalCtrlPtr = 0x20U; // GoalZoomCtrl*
    static constexpr uint32_t kGoalZoomCtrlState       = 0x04U; // uint32_t (nonzero = goal/boss zoom)

    // AutoScrollCtrl (*[StageCamera + 0xD0])
    static constexpr uint32_t kAutoScrollHasFlag       = 0x0CU; // uint8_t
    static constexpr uint32_t kAutoScrollStartedFlag   = 0x0DU; // uint8_t
    static constexpr uint32_t kAutoScrollActiveFlag    = 0x0EU; // uint8_t

    // CameraOverride (StageCamera + 0xD8)
    static constexpr uint32_t kCamOverrideZoomOff      = 0x0CU; // float (0.0 = inactive)
    static constexpr uint32_t kCamOverridePosXOff      = 0x10U; // uint32_t (sentinel = inactive)
    static constexpr uint32_t kCamOverridePosYOff      = 0x14U; // uint32_t (sentinel = inactive)
    static constexpr uint32_t kCamOverrideWaveFlagOff  = 0x20U; // uint8_t (nonzero = wave active)
    static constexpr uint32_t kCameraOverridePosSentinel = 0xC97423FEU;

    // Course EventMgr (*[EventMgrPtr])
    static constexpr uint32_t kEventMgrActiveEventPtr  = 0x20U; // void* (nonzero = cutscene/pipe/event)

    // WipeMgr (*[WipeMgrTopPtr] / *[WipeMgrBottomPtr])
    static constexpr uint32_t kWipeMgrFader0Ptr        = 0x04U; // WipeFader*
    static constexpr uint32_t kWipeMgrFader1Ptr        = 0x08U; // WipeFader*
    static constexpr uint32_t kWipeFaderState          = 0x05U; // uint8_t (3 = idle)
    static constexpr uint8_t  kWipeFaderIdle           = 3U;

    // PlayerObject world position & camera state
    static constexpr uint32_t kPlayerPosXOff            = 0x0034U; // float
    static constexpr uint32_t kPlayerPosYOff            = 0x0038U; // float
    static constexpr uint32_t kPlayerCamExcludeStateOff = 0x4714U; // uint8_t (1 or 3 = excluded)
    static constexpr uint32_t kPlayerIsCamLeaderOff     = 0x4715U; // uint8_t (nonzero = camera leader)
};

// All verified per-region guest addresses for NSMB2 co-op & input hooks.
struct Nsmb2CoopAddresses {
    // Vtable / state-table / ActivePhysics callback hook slots (.rodata) and original targets (.text).
    uint32_t RootTaskCalcVtableSlot     = 0U;
    uint32_t RootTaskCalcOrigPc         = 0U;
    uint32_t WipeMgrCalcVtableSlot      = 0U;
    uint32_t WipeMgrCalcOrigPc          = 0U;
    uint32_t TitleMatchBeginSlot        = 0U;
    uint32_t TitleMatchBeginOrigPc      = 0U;
    uint32_t TitleMatchExecSlot         = 0U;
    uint32_t TitleMatchExecOrigPc       = 0U;
    uint32_t TitleModeExecSlot          = 0U;
    uint32_t TitleModeExecOrigPc        = 0U;
    uint32_t TitleModeIsFinishedPc      = 0U;
    uint32_t PlayerBodyCollideSlot      = 0U;
    uint32_t PlayerBodyCollideOrigPc    = 0U;
    uint32_t PlayerAttackCollideSlot    = 0U;
    uint32_t PlayerAttackCollideOrigPc  = 0U;
    uint32_t PlayerBubbleCollideSlot      = 0U;
    uint32_t PlayerBubbleCollideOrigPc    = 0U;
    uint32_t CoursePauseMainBeginSlot     = 0U;
    uint32_t CoursePauseMainBeginOrigPc   = 0U;
    uint32_t CourseSceneExecVtableSlot    = 0U;
    uint32_t CourseSceneExecOrigPc        = 0U;
    uint32_t PlayerObjExecVtableSlot      = 0U;
    uint32_t PlayerObjExecOrigPc          = 0U;

    // ScTitleMenu StateID globals (.bss).
    uint32_t TitleModeSelectStateAddr   = 0U;
    uint32_t TitleFileSelectStateAddr   = 0U;
    uint32_t TitleOptionStateAddr       = 0U;
    uint32_t TitleCoinRushStateAddr     = 0U;
    uint32_t TitleEnterMatchStateAddr   = 0U;

    // Key guest functions (.text).
    uint32_t NetGameMgrCalcPc           = 0U;
    uint32_t NetGameMgrUpdateHidSyncPc  = 0U;
    uint32_t NetGameMgrIsNetActivePc    = 0U;
    uint32_t NetGameMgrIsClientPc       = 0U;
    uint32_t NetGameMgrIsState50Pc      = 0U;
    uint32_t NetGameMgrIsSyncReadyPc    = 0U;
    uint32_t NetGameMgrHasErrorPc       = 0U;
    uint32_t NetGameMgrDisconnectPc     = 0U;
    uint32_t NetGameMgrGetP1PacketPc    = 0U;
    uint32_t NetGameMgrGetP2PacketPc    = 0U;
    uint32_t NetGameDataPackLocalPc     = 0U;
    uint32_t PadMgrUpdateSyncedPadsPc   = 0U;
    uint32_t PadMgrUpdateSyncedTouchPc  = 0U;
    uint32_t PlayerInputUpdatePc        = 0U;
    uint32_t PlayerInputMapButtonsPc    = 0U;
    uint32_t PlayerMgrCreatePlayersPc   = 0U;
    uint32_t PlayerMgrPlacePlayersPc    = 0U;
    uint32_t PlayerMgrRegisterPc        = 0U;
    uint32_t PlayerMgrUnregisterPc      = 0U;
    uint32_t PlayerObjOnPopBubblePc     = 0U;
    uint32_t PlayerObjOnEnterBubblePc   = 0U;
    uint32_t ScCourseCreatePc           = 0U;
    uint32_t ScCourseCreateHudPc        = 0U;
    uint32_t GameInfoActiveCountPc      = 0U;
    uint32_t SceneBasePreCreatePc       = 0U;
    uint32_t SceneBasePreDeletePc       = 0U;
    uint32_t CourseSelectEnterCoursePc  = 0U;
    uint32_t BubbleIconExecutePc        = 0U;
    uint32_t ScTitleMenuEnterMatchPc    = 0U;
    uint32_t TitleLayoutTickPc          = 0U;
    uint32_t TitleLayoutStateIdFnPc       = 0U;
    uint32_t CommonWindowSetBtnDisabledPc = 0U;
    uint32_t TitleLayoutClosedStateId     = 0U;

    // Singleton pointers (.data).
    uint32_t NetGameMgrPtr              = 0U;
    uint32_t NetGameErrMgrPtr           = 0U;
    uint32_t NetGameFlagMgrPtr          = 0U;
    uint32_t NetGameDataPtr             = 0U;
    uint32_t GameInfoPtr                = 0U;
    uint32_t PlayerMgrPtr               = 0U;
    uint32_t PlayerInputMgrPtr          = 0U;
    uint32_t ScCoursePtr                = 0U;
    uint32_t WipeMgrTopPtr              = 0U;
    uint32_t WipeMgrBottomPtr           = 0U;
    uint32_t CourseViewRectPtr          = 0U;
    uint32_t TitleModeLayoutPtr         = 0U;
    uint32_t WorldMapMgrPtr             = 0U;
    uint32_t SceneMgrStateAddr          = 0U;
    uint32_t SyncBarrierByte            = 0U;
    uint32_t ControllerMgrPtr           = 0U;
    uint32_t CommonWindowAPtr           = 0U;
    uint32_t AreaTaskPtr                = 0U;
    uint32_t StockIconPtr               = 0U;
    uint32_t StageCameraPtr             = 0U;
    uint32_t EventMgrPtr                = 0U;
    uint32_t CameraSharedFlagAddr       = 0U;

    // Native 2P SyncedPad & SyncedTouch buffers (.bss).
    uint32_t SyncedPadP1Addr            = 0U;
    uint32_t SyncedPadP2Addr            = 0U;
    uint32_t SyncedTouchP1Addr          = 0U;
    uint32_t SyncedTouchP2Addr          = 0U;
};

struct Nsmb2CoopBuild {
    Nsmb2BuildRegion Region = Nsmb2BuildRegion::Unknown;
    uint64_t TitleId = 0ULL;
    const char* ProductCode = "";
    StarboardCtr::CodeSegmentMap Segments{};
    uint32_t BssStart = 0U;
    uint32_t BssSize = 0U;
    Nsmb2CoopAddresses Addresses{};
    std::array<OpcodeSig4, kNsmb2CoopCoreSignatureCount> CoreSignatures{};
    std::array<OpcodeSig4, kNsmb2CoopExtraSignatureCount> ExtraSignatures{};

    [[nodiscard]] constexpr bool IsImmutableAddress(uint32_t addr, uint32_t size = 16U) const noexcept {
        return Segments.IsImmutableAddress(addr, size);
    }

    [[nodiscard]] constexpr bool IsTextAddress(uint32_t addr, uint32_t size = 4U) const noexcept {
        return Segments.IsTextAddress(addr, size);
    }

    [[nodiscard]] constexpr bool IsRodataAddress(uint32_t addr, uint32_t size = 4U) const noexcept {
        return Segments.IsRodataAddress(addr, size);
    }

    [[nodiscard]] constexpr bool IsDataAddress(uint32_t addr, uint32_t size = 4U) const noexcept {
        return Segments.IsDataAddress(addr, size);
    }

    [[nodiscard]] constexpr bool IsBssAddress(uint32_t addr, uint32_t size = 4U) const noexcept {
        return StarboardCtr::CodeSegmentMap::IsAddressInRange(addr, BssStart, BssSize, size, 4U);
    }
};

// All 10 verified worldwide co-op build tables (5 Standard: EUR/USA/JPN/KOR/TWN +
// 5 Gold/Special Edition: EUR SE/USA GE/JPN GE/KOR GE/TWN GE), each with 49
// verified 4-word immutable ARM32/.rodata signatures (196 words per build).
inline constexpr std::array<Nsmb2CoopBuild, 10U> kNsmb2CoopBuilds{{
    // Europe, v0 (CTR-P-ABEP, title 000400000007AF00)
    {
        Nsmb2BuildRegion::Europe,
        0x000400000007AF00ULL,
        "CTR-P-ABEP",
        {0x00100000U, 0x00469484U, 0x0056A000U, 0x0006F5CCU, 0x005DA000U, 0x00028F40U},
        0x00603000U, 0x000BEEB4U,
        {
            0x005980FCU, // RootTaskCalcVtableSlot
            0x00137554U, // RootTaskCalcOrigPc
            0x005C9C90U, // WipeMgrCalcVtableSlot
            0x00255498U, // WipeMgrCalcOrigPc
            0x00580D58U, // TitleMatchBeginSlot
            0x0024A954U, // TitleMatchBeginOrigPc
            0x00580D60U, // TitleMatchExecSlot
            0x0024A690U, // TitleMatchExecOrigPc
            0x00580C40U, // TitleModeExecSlot
            0x0024A6C8U, // TitleModeExecOrigPc
            0x0038EE9CU, // TitleModeIsFinishedPc
            0x0057F794U, // PlayerBodyCollideSlot
            0x00262464U, // PlayerBodyCollideOrigPc
            0x0057F7B8U, // PlayerAttackCollideSlot
            0x002731DCU, // PlayerAttackCollideOrigPc
            0x0057F7DCU, // PlayerBubbleCollideSlot
            0x00262464U, // PlayerBubbleCollideOrigPc
            0x005BE378U, // CoursePauseMainBeginSlot
            0x0036A720U, // CoursePauseMainBeginOrigPc
            0x005C4CA0U, // CourseSceneExecVtableSlot
            0x003CE9E8U, // CourseSceneExecOrigPc
            0x005A9B6CU, // PlayerObjExecVtableSlot
            0x001FF5C8U, // PlayerObjExecOrigPc
            0x0061BB38U, // TitleModeSelectStateAddr
            0x0061BB58U, // TitleFileSelectStateAddr
            0x0061BB78U, // TitleOptionStateAddr
            0x0061BC98U, // TitleCoinRushStateAddr
            0x0061BCB8U, // TitleEnterMatchStateAddr
            0x001C0350U, // NetGameMgrCalcPc
            0x001BF9B0U, // NetGameMgrUpdateHidSyncPc
            0x001BF6B0U, // NetGameMgrIsNetActivePc
            0x001C54D0U, // NetGameMgrIsClientPc
            0x001C54F0U, // NetGameMgrIsState50Pc
            0x001BF7B8U, // NetGameMgrIsSyncReadyPc
            0x001C54C0U, // NetGameMgrHasErrorPc
            0x001BF83CU, // NetGameMgrDisconnectPc
            0x001BF7A4U, // NetGameMgrGetP1PacketPc
            0x001BF790U, // NetGameMgrGetP2PacketPc
            0x001C5124U, // NetGameDataPackLocalPc
            0x001C7654U, // PadMgrUpdateSyncedPadsPc
            0x001C794CU, // PadMgrUpdateSyncedTouchPc
            0x0041A364U, // PlayerInputUpdatePc
            0x0041A268U, // PlayerInputMapButtonsPc
            0x0044DFC4U, // PlayerMgrCreatePlayersPc
            0x0044DB48U, // PlayerMgrPlacePlayersPc
            0x0044D9D8U, // PlayerMgrRegisterPc
            0x0044DA14U, // PlayerMgrUnregisterPc
            0x00272360U, // PlayerObjOnPopBubblePc
            0x00272478U, // PlayerObjOnEnterBubblePc
            0x0042AF78U, // ScCourseCreatePc
            0x0042A310U, // ScCourseCreateHudPc
            0x004AD3A0U, // GameInfoActiveCountPc
            0x00483CE0U, // SceneBasePreCreatePc
            0x00483D88U, // SceneBasePreDeletePc
            0x002B4410U, // CourseSelectEnterCoursePc
            0x00354E80U, // BubbleIconExecutePc
            0x0024A694U, // ScTitleMenuEnterMatchPc
            0x00362FF8U, // TitleLayoutTickPc
            0x00485118U, // TitleLayoutStateIdFnPc
            0x00365F0CU, // CommonWindowSetBtnDisabledPc
            0x00628BB4U, // TitleLayoutClosedStateId
            0x005EEF50U, // NetGameMgrPtr
            0x005EEF38U, // NetGameErrMgrPtr
            0x005EEF20U, // NetGameFlagMgrPtr
            0x005EEFD0U, // NetGameDataPtr
            0x005E6130U, // GameInfoPtr
            0x005EA4C0U, // PlayerMgrPtr
            0x005E65C0U, // PlayerInputMgrPtr
            0x005E61E8U, // ScCoursePtr
            0x005EC250U, // WipeMgrTopPtr
            0x005EC254U, // WipeMgrBottomPtr
            0x005E64C0U, // CourseViewRectPtr
            0x005EE008U, // TitleModeLayoutPtr
            0x005E4778U, // WorldMapMgrPtr
            0x005EE928U, // SceneMgrStateAddr
            0x005E4F98U, // SyncBarrierByte
            0x005F2A58U, // ControllerMgrPtr
            0x005EC808U, // CommonWindowAPtr
            0x005E6048U, // AreaTaskPtr
            0x005EE478U, // StockIconPtr
            0x005EBEE8U, // StageCameraPtr
            0x005E5EC8U, // EventMgrPtr
            0x005E7361U, // CameraSharedFlagAddr
            0x0069C7B0U, // SyncedPadP1Addr
            0x0069C7C4U, // SyncedPadP2Addr
            0x0069C7D8U, // SyncedTouchP1Addr
            0x0069C804U, // SyncedTouchP2Addr
        },
        {{
            {"RootTask::calc_vtable", 0x005980FCU, {0x00137554U, 0x0047ABF0U, 0x00137B84U, 0x00137DFCU}},
            {"RootTask::calc", 0x00137554U, {0xE92D5FF0U, 0xEBFF2DB5U, 0xE3500000U, 0xE3A06001U}},
            {"WipeMgr::calc_vtable", 0x005C9C90U, {0x00255498U, 0x00255458U, 0x00000000U, 0x00000000U}},
            {"WipeMgr::calc", 0x00255498U, {0xE92D4070U, 0xE1A05000U, 0xE3A04000U, 0xE3540002U}},
            {"dNetGameMgr::calc", 0x001C0350U, {0xE92D4FF0U, 0xE1A04000U, 0xE24DD01CU, 0xE59F05F4U}},
            {"dNetGameMgr::updateHidSync", 0x001BF9B0U, {0xE92D4FF0U, 0xE1A05000U, 0xE24DD024U, 0xE5D00050U}},
            {"dNetGameMgr::isNetActive", 0x001BF6B0U, {0xE59F0004U, 0xE5900000U, 0xEA0B591EU, 0x005EEF50U}},
            {"dNetGameMgr::isClient", 0x001C54D0U, {0xE59F0014U, 0xE92D4010U, 0xE5900000U, 0xE1D001D5U}},
            {"dNetGameMgr::isState50", 0x001C54F0U, {0xE59F0004U, 0xE5900000U, 0xEA0B4226U, 0x005EEF50U}},
            {"dNetGameMgr::isSyncReady", 0x001BF7B8U, {0xE59F0004U, 0xE5900000U, 0xEA0B5927U, 0x005EEF50U}},
            {"dNetGameMgr::hasError", 0x001C54C0U, {0xE59F0004U, 0xE5900000U, 0xEA0B42A4U, 0x005EEF38U}},
            {"dNetGameMgr::requestDisconnect", 0x001BF83CU, {0xE1A02000U, 0xE59F0044U, 0xE92D4070U, 0xE1A06001U}},
            {"dNetGameMgr::getP1Packet", 0x001BF7A4U, {0xE59F0008U, 0xE3A01000U, 0xE5900000U, 0xEA00163DU}},
            {"dNetGameMgr::getP2Packet", 0x001BF790U, {0xE59F0008U, 0xE3A01001U, 0xE5900000U, 0xEA001642U}},
            {"dNetGameData::packLocalPacket", 0x001C5124U, {0xE28000D8U, 0xE1A00000U, 0xE92D47F0U, 0xE1A04000U}},
            {"PadMgr::updateSyncedPads", 0x001C7654U, {0xE92D4FF0U, 0xE24DD00CU, 0xE3A01000U, 0xE59F02C8U}},
            {"PadMgr::updateSyncedTouch", 0x001C794CU, {0xE92D43F0U, 0xE24DD00CU, 0xE1A04000U, 0xE1A05001U}},
            {"PlayerInputMgr::updatePlayer", 0x0041A364U, {0xE92D5FF0U, 0xE1A05000U, 0xE1A08001U, 0xE1A07002U}},
            {"PlayerInputMgr::mapButtons", 0x0041A268U, {0xE59F0094U, 0xE92D4070U, 0xE1A05001U, 0xE3A04000U}},
            {"PlayerMgr::createPlayers", 0x0044DFC4U, {0xE92D47F0U, 0xE1A05001U, 0xE3A01000U, 0xE24DD040U}},
            {"PlayerMgr::placePlayers", 0x0044DB48U, {0xE92D40F0U, 0xE1A05000U, 0xE1A06001U, 0xE59F02A4U}},
            {"PlayerMgr::registerPlayer", 0x0044D9D8U, {0xE3510002U, 0xE2803040U, 0x30833101U, 0xE5832000U}},
            {"PlayerMgr::unregisterPlayer", 0x0044DA14U, {0xE3510002U, 0xE2802040U, 0x30822101U, 0xE3A03000U}},
            {"PlayerObject::onPopBubble", 0x00272360U, {0xE92D4070U, 0xE1A04000U, 0xE5900188U, 0xE59F60DCU}},
            {"PlayerObject::onEnterBubble", 0x00272478U, {0xE92D47F0U, 0xE1A04000U, 0xE2800A01U, 0xE5D001F1U}},
            {"ScCourse::create", 0x0042AF78U, {0xE92D43F8U, 0xE1A04000U, 0xE59F5284U, 0xE5850000U}},
            {"ScCourse::createHud", 0x0042A310U, {0xE92D41F0U, 0xE1A04000U, 0xE280005CU, 0xEB020C1FU}},
            {"GameInfo::getActivePlayerCount", 0x004AD3A0U, {0xE1A03000U, 0xE3A00000U, 0xE1A01000U, 0xE3510002U}},
            {"SceneBase::preCreate", 0x00483CE0U, {0xE92D4070U, 0xE1A04000U, 0xEBFF4DBAU, 0xE3500000U}},
        }},
        {{
            {"SceneBase::preDelete", 0x00483D88U, {0xE92D4010U, 0xE1A04000U, 0xEBFF4D95U, 0xE3500000U}},
            {"CourseSelectEnterCourse", 0x002B4410U, {0xE92D41F0U, 0xE24DD008U, 0xE59F8184U, 0xE5984000U}},
            {"BubbleIcon_00::execute", 0x00354E80U, {0xE92D4070U, 0xE1A04000U, 0xE3A05000U, 0xEBF9AA07U}},
            {"ScTitleMenu::enterMatching", 0x0024A694U, {0xE52DE004U, 0xE24DD00CU, 0xE1A03000U, 0xE1A02000U}},
            {"ScTitleMenu::enterMatching_table", 0x00580D58U, {0x0024A954U, 0x00000000U, 0x0024A690U, 0x00000000U}},
            {"ScTitleMenu::enterMatching_begin", 0x0024A954U, {0xE59F0018U, 0xE3A01001U, 0xE5900000U, 0xE2800A01U}},
            {"TitleModeLayout::tickOutAnim", 0x00362FF8U, {0xE92D4070U, 0xE1A04000U, 0xE2800B01U, 0xE280001CU}},
            {"StateMgr::getCurrentStateId", 0x00485118U, {0xE5901008U, 0xE3510000U, 0x0A000003U, 0xE5910000U}},
            {"PlayerBodyAP_cb", 0x0057F794U, {0x00262464U, 0x00000000U, 0x41000000U, 0x40C00000U}},
            {"PlayerAtkAP_cb", 0x0057F7B8U, {0x002731DCU, 0x00000000U, 0x00000000U, 0x41A80000U}},
            {"PlayerBubAP_cb", 0x0057F7DCU, {0x00262464U, 0x00000001U, 0x00000002U, 0x00000002U}},
            {"PlayerObject::onCollide", 0x00262464U, {0xE92D41F0U, 0xE1A06000U, 0xE1A04001U, 0xE5D1002DU}},
            {"PlayerObject::onAttackCollide", 0x002731DCU, {0xE92D4070U, 0xE1A05001U, 0xE5D0102EU, 0xE590400CU}},
            {"ScTitleMenu::titleModeSelect_table", 0x00580C38U, {0x0024A97CU, 0x00000000U, 0x0024A6C8U, 0x00000000U}},
            {"ScTitleMenu::titleModeSelect_exec", 0x0024A6C8U, {0xE92D4070U, 0xE1A04000U, 0xE5900040U, 0xE5901000U}},
            {"TitleMode::isFinished", 0x0038EE9CU, {0xE92D4070U, 0xE1A04000U, 0xE2800018U, 0xEB03D89AU}},
            {"CoursePauseMenu::mainMenu_vtable", 0x005BE378U, {0x0036A720U, 0x0036A50CU, 0x0036A5B0U, 0x0036AC18U}},
            {"CommonWindowA::setButtonDisabled", 0x00365F0CU, {0xE59FC060U, 0xE1A03001U, 0xE92D0030U, 0xE1A04002U}},
            {"CourseScene::execute_vtable", 0x005C4C9CU, {0x00457294U, 0x003CE9E8U, 0x00496988U, 0x00457398U}},
            {"PlayerObject::execute_vtable", 0x005A9B6CU, {0x001FF5C8U, 0x00263BF4U, 0x0027BE00U, 0x0027B58CU}},
        }},
    },
    // North America, v0 (CTR-P-ABEE, title 000400000007AE00)
    {
        Nsmb2BuildRegion::NorthAmerica,
        0x000400000007AE00ULL,
        "CTR-P-ABEE",
        {0x00100000U, 0x00469454U, 0x0056A000U, 0x0006F5CCU, 0x005DA000U, 0x00028F40U},
        0x00603000U, 0x000BEEB4U,
        {
            0x005980FCU, // RootTaskCalcVtableSlot
            0x00137524U, // RootTaskCalcOrigPc
            0x005C9C90U, // WipeMgrCalcVtableSlot
            0x00255468U, // WipeMgrCalcOrigPc
            0x00580D58U, // TitleMatchBeginSlot
            0x0024A924U, // TitleMatchBeginOrigPc
            0x00580D60U, // TitleMatchExecSlot
            0x0024A660U, // TitleMatchExecOrigPc
            0x00580C40U, // TitleModeExecSlot
            0x0024A698U, // TitleModeExecOrigPc
            0x0038EE6CU, // TitleModeIsFinishedPc
            0x0057F794U, // PlayerBodyCollideSlot
            0x00262434U, // PlayerBodyCollideOrigPc
            0x0057F7B8U, // PlayerAttackCollideSlot
            0x002731ACU, // PlayerAttackCollideOrigPc
            0x0057F7DCU, // PlayerBubbleCollideSlot
            0x00262434U, // PlayerBubbleCollideOrigPc
            0x005BE378U, // CoursePauseMainBeginSlot
            0x0036A6F0U, // CoursePauseMainBeginOrigPc
            0x005C4CA0U, // CourseSceneExecVtableSlot
            0x003CE9B8U, // CourseSceneExecOrigPc
            0x005A9B6CU, // PlayerObjExecVtableSlot
            0x001FF598U, // PlayerObjExecOrigPc
            0x0061BB38U, // TitleModeSelectStateAddr
            0x0061BB58U, // TitleFileSelectStateAddr
            0x0061BB78U, // TitleOptionStateAddr
            0x0061BC98U, // TitleCoinRushStateAddr
            0x0061BCB8U, // TitleEnterMatchStateAddr
            0x001C0320U, // NetGameMgrCalcPc
            0x001BF980U, // NetGameMgrUpdateHidSyncPc
            0x001BF680U, // NetGameMgrIsNetActivePc
            0x001C54A0U, // NetGameMgrIsClientPc
            0x001C54C0U, // NetGameMgrIsState50Pc
            0x001BF788U, // NetGameMgrIsSyncReadyPc
            0x001C5490U, // NetGameMgrHasErrorPc
            0x001BF80CU, // NetGameMgrDisconnectPc
            0x001BF774U, // NetGameMgrGetP1PacketPc
            0x001BF760U, // NetGameMgrGetP2PacketPc
            0x001C50F4U, // NetGameDataPackLocalPc
            0x001C7624U, // PadMgrUpdateSyncedPadsPc
            0x001C791CU, // PadMgrUpdateSyncedTouchPc
            0x0041A334U, // PlayerInputUpdatePc
            0x0041A238U, // PlayerInputMapButtonsPc
            0x0044DF94U, // PlayerMgrCreatePlayersPc
            0x0044DB18U, // PlayerMgrPlacePlayersPc
            0x0044D9A8U, // PlayerMgrRegisterPc
            0x0044D9E4U, // PlayerMgrUnregisterPc
            0x00272330U, // PlayerObjOnPopBubblePc
            0x00272448U, // PlayerObjOnEnterBubblePc
            0x0042AF48U, // ScCourseCreatePc
            0x0042A2E0U, // ScCourseCreateHudPc
            0x004AD370U, // GameInfoActiveCountPc
            0x00483CB0U, // SceneBasePreCreatePc
            0x00483D58U, // SceneBasePreDeletePc
            0x002B43E0U, // CourseSelectEnterCoursePc
            0x00354E50U, // BubbleIconExecutePc
            0x0024A664U, // ScTitleMenuEnterMatchPc
            0x00362FC8U, // TitleLayoutTickPc
            0x004850E8U, // TitleLayoutStateIdFnPc
            0x00365EDCU, // CommonWindowSetBtnDisabledPc
            0x00628BB4U, // TitleLayoutClosedStateId
            0x005EEF50U, // NetGameMgrPtr
            0x005EEF38U, // NetGameErrMgrPtr
            0x005EEF20U, // NetGameFlagMgrPtr
            0x005EEFD0U, // NetGameDataPtr
            0x005E6130U, // GameInfoPtr
            0x005EA4C0U, // PlayerMgrPtr
            0x005E65C0U, // PlayerInputMgrPtr
            0x005E61E8U, // ScCoursePtr
            0x005EC250U, // WipeMgrTopPtr
            0x005EC254U, // WipeMgrBottomPtr
            0x005E64C0U, // CourseViewRectPtr
            0x005EE008U, // TitleModeLayoutPtr
            0x005E4778U, // WorldMapMgrPtr
            0x005EE928U, // SceneMgrStateAddr
            0x005E4F98U, // SyncBarrierByte
            0x005F2A58U, // ControllerMgrPtr
            0x005EC808U, // CommonWindowAPtr
            0x005E6048U, // AreaTaskPtr
            0x005EE478U, // StockIconPtr
            0x005EBEE8U, // StageCameraPtr
            0x005E5EC8U, // EventMgrPtr
            0x005E7361U, // CameraSharedFlagAddr
            0x0069C7B0U, // SyncedPadP1Addr
            0x0069C7C4U, // SyncedPadP2Addr
            0x0069C7D8U, // SyncedTouchP1Addr
            0x0069C804U, // SyncedTouchP2Addr
        },
        {{
            {"RootTask::calc_vtable", 0x005980FCU, {0x00137524U, 0x0047ABC0U, 0x00137B54U, 0x00137DCCU}},
            {"RootTask::calc", 0x00137524U, {0xE92D5FF0U, 0xEBFF2DC1U, 0xE3500000U, 0xE3A06001U}},
            {"WipeMgr::calc_vtable", 0x005C9C90U, {0x00255468U, 0x00255428U, 0x00000000U, 0x00000000U}},
            {"WipeMgr::calc", 0x00255468U, {0xE92D4070U, 0xE1A05000U, 0xE3A04000U, 0xE3540002U}},
            {"dNetGameMgr::calc", 0x001C0320U, {0xE92D4FF0U, 0xE1A04000U, 0xE24DD01CU, 0xE59F05F4U}},
            {"dNetGameMgr::updateHidSync", 0x001BF980U, {0xE92D4FF0U, 0xE1A05000U, 0xE24DD024U, 0xE5D00050U}},
            {"dNetGameMgr::isNetActive", 0x001BF680U, {0xE59F0004U, 0xE5900000U, 0xEA0B591EU, 0x005EEF50U}},
            {"dNetGameMgr::isClient", 0x001C54A0U, {0xE59F0014U, 0xE92D4010U, 0xE5900000U, 0xE1D001D5U}},
            {"dNetGameMgr::isState50", 0x001C54C0U, {0xE59F0004U, 0xE5900000U, 0xEA0B4226U, 0x005EEF50U}},
            {"dNetGameMgr::isSyncReady", 0x001BF788U, {0xE59F0004U, 0xE5900000U, 0xEA0B5927U, 0x005EEF50U}},
            {"dNetGameMgr::hasError", 0x001C5490U, {0xE59F0004U, 0xE5900000U, 0xEA0B42A4U, 0x005EEF38U}},
            {"dNetGameMgr::requestDisconnect", 0x001BF80CU, {0xE1A02000U, 0xE59F0044U, 0xE92D4070U, 0xE1A06001U}},
            {"dNetGameMgr::getP1Packet", 0x001BF774U, {0xE59F0008U, 0xE3A01000U, 0xE5900000U, 0xEA00163DU}},
            {"dNetGameMgr::getP2Packet", 0x001BF760U, {0xE59F0008U, 0xE3A01001U, 0xE5900000U, 0xEA001642U}},
            {"dNetGameData::packLocalPacket", 0x001C50F4U, {0xE28000D8U, 0xE1A00000U, 0xE92D47F0U, 0xE1A04000U}},
            {"PadMgr::updateSyncedPads", 0x001C7624U, {0xE92D4FF0U, 0xE24DD00CU, 0xE3A01000U, 0xE59F02C8U}},
            {"PadMgr::updateSyncedTouch", 0x001C791CU, {0xE92D43F0U, 0xE24DD00CU, 0xE1A04000U, 0xE1A05001U}},
            {"PlayerInputMgr::updatePlayer", 0x0041A334U, {0xE92D5FF0U, 0xE1A05000U, 0xE1A08001U, 0xE1A07002U}},
            {"PlayerInputMgr::mapButtons", 0x0041A238U, {0xE59F0094U, 0xE92D4070U, 0xE1A05001U, 0xE3A04000U}},
            {"PlayerMgr::createPlayers", 0x0044DF94U, {0xE92D47F0U, 0xE1A05001U, 0xE3A01000U, 0xE24DD040U}},
            {"PlayerMgr::placePlayers", 0x0044DB18U, {0xE92D40F0U, 0xE1A05000U, 0xE1A06001U, 0xE59F02A4U}},
            {"PlayerMgr::registerPlayer", 0x0044D9A8U, {0xE3510002U, 0xE2803040U, 0x30833101U, 0xE5832000U}},
            {"PlayerMgr::unregisterPlayer", 0x0044D9E4U, {0xE3510002U, 0xE2802040U, 0x30822101U, 0xE3A03000U}},
            {"PlayerObject::onPopBubble", 0x00272330U, {0xE92D4070U, 0xE1A04000U, 0xE5900188U, 0xE59F60DCU}},
            {"PlayerObject::onEnterBubble", 0x00272448U, {0xE92D47F0U, 0xE1A04000U, 0xE2800A01U, 0xE5D001F1U}},
            {"ScCourse::create", 0x0042AF48U, {0xE92D43F8U, 0xE1A04000U, 0xE59F5284U, 0xE5850000U}},
            {"ScCourse::createHud", 0x0042A2E0U, {0xE92D41F0U, 0xE1A04000U, 0xE280005CU, 0xEB020C1FU}},
            {"GameInfo::getActivePlayerCount", 0x004AD370U, {0xE1A03000U, 0xE3A00000U, 0xE1A01000U, 0xE3510002U}},
            {"SceneBase::preCreate", 0x00483CB0U, {0xE92D4070U, 0xE1A04000U, 0xEBFF4DBAU, 0xE3500000U}},
        }},
        {{
            {"SceneBase::preDelete", 0x00483D58U, {0xE92D4010U, 0xE1A04000U, 0xEBFF4D95U, 0xE3500000U}},
            {"CourseSelectEnterCourse", 0x002B43E0U, {0xE92D41F0U, 0xE24DD008U, 0xE59F8184U, 0xE5984000U}},
            {"BubbleIcon_00::execute", 0x00354E50U, {0xE92D4070U, 0xE1A04000U, 0xE3A05000U, 0xEBF9AA07U}},
            {"ScTitleMenu::enterMatching", 0x0024A664U, {0xE52DE004U, 0xE24DD00CU, 0xE1A03000U, 0xE1A02000U}},
            {"ScTitleMenu::enterMatching_table", 0x00580D58U, {0x0024A924U, 0x00000000U, 0x0024A660U, 0x00000000U}},
            {"ScTitleMenu::enterMatching_begin", 0x0024A924U, {0xE59F0018U, 0xE3A01001U, 0xE5900000U, 0xE2800A01U}},
            {"TitleModeLayout::tickOutAnim", 0x00362FC8U, {0xE92D4070U, 0xE1A04000U, 0xE2800B01U, 0xE280001CU}},
            {"StateMgr::getCurrentStateId", 0x004850E8U, {0xE5901008U, 0xE3510000U, 0x0A000003U, 0xE5910000U}},
            {"PlayerBodyAP_cb", 0x0057F794U, {0x00262434U, 0x00000000U, 0x41000000U, 0x40C00000U}},
            {"PlayerAtkAP_cb", 0x0057F7B8U, {0x002731ACU, 0x00000000U, 0x00000000U, 0x41A80000U}},
            {"PlayerBubAP_cb", 0x0057F7DCU, {0x00262434U, 0x00000001U, 0x00000002U, 0x00000002U}},
            {"PlayerObject::onCollide", 0x00262434U, {0xE92D41F0U, 0xE1A06000U, 0xE1A04001U, 0xE5D1002DU}},
            {"PlayerObject::onAttackCollide", 0x002731ACU, {0xE92D4070U, 0xE1A05001U, 0xE5D0102EU, 0xE590400CU}},
            {"ScTitleMenu::titleModeSelect_table", 0x00580C38U, {0x0024A94CU, 0x00000000U, 0x0024A698U, 0x00000000U}},
            {"ScTitleMenu::titleModeSelect_exec", 0x0024A698U, {0xE92D4070U, 0xE1A04000U, 0xE5900040U, 0xE5901000U}},
            {"TitleMode::isFinished", 0x0038EE6CU, {0xE92D4070U, 0xE1A04000U, 0xE2800018U, 0xEB03D89AU}},
            {"CoursePauseMenu::mainMenu_vtable", 0x005BE378U, {0x0036A6F0U, 0x0036A4DCU, 0x0036A580U, 0x0036ABE8U}},
            {"CommonWindowA::setButtonDisabled", 0x00365EDCU, {0xE59FC060U, 0xE1A03001U, 0xE92D0030U, 0xE1A04002U}},
            {"CourseScene::execute_vtable", 0x005C4C9CU, {0x00457264U, 0x003CE9B8U, 0x00496958U, 0x00457368U}},
            {"PlayerObject::execute_vtable", 0x005A9B6CU, {0x001FF598U, 0x00263BC4U, 0x0027BDD0U, 0x0027B55CU}},
        }},
    },
    // Japan, v0 (CTR-P-ABEJ, title 000400000007AD00)
    {
        Nsmb2BuildRegion::Japan,
        0x000400000007AD00ULL,
        "CTR-P-ABEJ",
        {0x00100000U, 0x004693C4U, 0x0056A000U, 0x0006F5CCU, 0x005DA000U, 0x00028F40U},
        0x00603000U, 0x000BEEB4U,
        {
            0x005980FCU, // RootTaskCalcVtableSlot
            0x00137514U, // RootTaskCalcOrigPc
            0x005C9C90U, // WipeMgrCalcVtableSlot
            0x00255458U, // WipeMgrCalcOrigPc
            0x00580D58U, // TitleMatchBeginSlot
            0x0024A914U, // TitleMatchBeginOrigPc
            0x00580D60U, // TitleMatchExecSlot
            0x0024A650U, // TitleMatchExecOrigPc
            0x00580C40U, // TitleModeExecSlot
            0x0024A688U, // TitleModeExecOrigPc
            0x0038EDDCU, // TitleModeIsFinishedPc
            0x0057F794U, // PlayerBodyCollideSlot
            0x00262424U, // PlayerBodyCollideOrigPc
            0x0057F7B8U, // PlayerAttackCollideSlot
            0x0027319CU, // PlayerAttackCollideOrigPc
            0x0057F7DCU, // PlayerBubbleCollideSlot
            0x00262424U, // PlayerBubbleCollideOrigPc
            0x005BE378U, // CoursePauseMainBeginSlot
            0x0036A660U, // CoursePauseMainBeginOrigPc
            0x005C4CA0U, // CourseSceneExecVtableSlot
            0x003CE928U, // CourseSceneExecOrigPc
            0x005A9B6CU, // PlayerObjExecVtableSlot
            0x001FF588U, // PlayerObjExecOrigPc
            0x0061BB38U, // TitleModeSelectStateAddr
            0x0061BB58U, // TitleFileSelectStateAddr
            0x0061BB78U, // TitleOptionStateAddr
            0x0061BC98U, // TitleCoinRushStateAddr
            0x0061BCB8U, // TitleEnterMatchStateAddr
            0x001C0310U, // NetGameMgrCalcPc
            0x001BF970U, // NetGameMgrUpdateHidSyncPc
            0x001BF670U, // NetGameMgrIsNetActivePc
            0x001C5490U, // NetGameMgrIsClientPc
            0x001C54B0U, // NetGameMgrIsState50Pc
            0x001BF778U, // NetGameMgrIsSyncReadyPc
            0x001C5480U, // NetGameMgrHasErrorPc
            0x001BF7FCU, // NetGameMgrDisconnectPc
            0x001BF764U, // NetGameMgrGetP1PacketPc
            0x001BF750U, // NetGameMgrGetP2PacketPc
            0x001C50E4U, // NetGameDataPackLocalPc
            0x001C7614U, // PadMgrUpdateSyncedPadsPc
            0x001C790CU, // PadMgrUpdateSyncedTouchPc
            0x0041A2A4U, // PlayerInputUpdatePc
            0x0041A1A8U, // PlayerInputMapButtonsPc
            0x0044DF04U, // PlayerMgrCreatePlayersPc
            0x0044DA88U, // PlayerMgrPlacePlayersPc
            0x0044D918U, // PlayerMgrRegisterPc
            0x0044D954U, // PlayerMgrUnregisterPc
            0x00272320U, // PlayerObjOnPopBubblePc
            0x00272438U, // PlayerObjOnEnterBubblePc
            0x0042AEB8U, // ScCourseCreatePc
            0x0042A250U, // ScCourseCreateHudPc
            0x004AD2E0U, // GameInfoActiveCountPc
            0x00483C20U, // SceneBasePreCreatePc
            0x00483CC8U, // SceneBasePreDeletePc
            0x002B43D0U, // CourseSelectEnterCoursePc
            0x00354DBCU, // BubbleIconExecutePc
            0x0024A654U, // ScTitleMenuEnterMatchPc
            0x00362F38U, // TitleLayoutTickPc
            0x00485058U, // TitleLayoutStateIdFnPc
            0x00365E4CU, // CommonWindowSetBtnDisabledPc
            0x00628BB4U, // TitleLayoutClosedStateId
            0x005EEF50U, // NetGameMgrPtr
            0x005EEF38U, // NetGameErrMgrPtr
            0x005EEF20U, // NetGameFlagMgrPtr
            0x005EEFD0U, // NetGameDataPtr
            0x005E6130U, // GameInfoPtr
            0x005EA4C0U, // PlayerMgrPtr
            0x005E65C0U, // PlayerInputMgrPtr
            0x005E61E8U, // ScCoursePtr
            0x005EC250U, // WipeMgrTopPtr
            0x005EC254U, // WipeMgrBottomPtr
            0x005E64C0U, // CourseViewRectPtr
            0x005EE008U, // TitleModeLayoutPtr
            0x005E4778U, // WorldMapMgrPtr
            0x005EE928U, // SceneMgrStateAddr
            0x005E4F98U, // SyncBarrierByte
            0x005F2A58U, // ControllerMgrPtr
            0x005EC808U, // CommonWindowAPtr
            0x005E6048U, // AreaTaskPtr
            0x005EE478U, // StockIconPtr
            0x005EBEE8U, // StageCameraPtr
            0x005E5EC8U, // EventMgrPtr
            0x005E7361U, // CameraSharedFlagAddr
            0x0069C7B0U, // SyncedPadP1Addr
            0x0069C7C4U, // SyncedPadP2Addr
            0x0069C7D8U, // SyncedTouchP1Addr
            0x0069C804U, // SyncedTouchP2Addr
        },
        {{
            {"RootTask::calc_vtable", 0x005980FCU, {0x00137514U, 0x0047AB30U, 0x00137B44U, 0x00137DBCU}},
            {"RootTask::calc", 0x00137514U, {0xE92D5FF0U, 0xEBFF2DC5U, 0xE3500000U, 0xE3A06001U}},
            {"WipeMgr::calc_vtable", 0x005C9C90U, {0x00255458U, 0x00255418U, 0x00000000U, 0x00000000U}},
            {"WipeMgr::calc", 0x00255458U, {0xE92D4070U, 0xE1A05000U, 0xE3A04000U, 0xE3540002U}},
            {"dNetGameMgr::calc", 0x001C0310U, {0xE92D4FF0U, 0xE1A04000U, 0xE24DD01CU, 0xE59F05F4U}},
            {"dNetGameMgr::updateHidSync", 0x001BF970U, {0xE92D4FF0U, 0xE1A05000U, 0xE24DD024U, 0xE5D00050U}},
            {"dNetGameMgr::isNetActive", 0x001BF670U, {0xE59F0004U, 0xE5900000U, 0xEA0B58FEU, 0x005EEF50U}},
            {"dNetGameMgr::isClient", 0x001C5490U, {0xE59F0014U, 0xE92D4010U, 0xE5900000U, 0xE1D001D5U}},
            {"dNetGameMgr::isState50", 0x001C54B0U, {0xE59F0004U, 0xE5900000U, 0xEA0B4206U, 0x005EEF50U}},
            {"dNetGameMgr::isSyncReady", 0x001BF778U, {0xE59F0004U, 0xE5900000U, 0xEA0B5907U, 0x005EEF50U}},
            {"dNetGameMgr::hasError", 0x001C5480U, {0xE59F0004U, 0xE5900000U, 0xEA0B4284U, 0x005EEF38U}},
            {"dNetGameMgr::requestDisconnect", 0x001BF7FCU, {0xE1A02000U, 0xE59F0044U, 0xE92D4070U, 0xE1A06001U}},
            {"dNetGameMgr::getP1Packet", 0x001BF764U, {0xE59F0008U, 0xE3A01000U, 0xE5900000U, 0xEA00163DU}},
            {"dNetGameMgr::getP2Packet", 0x001BF750U, {0xE59F0008U, 0xE3A01001U, 0xE5900000U, 0xEA001642U}},
            {"dNetGameData::packLocalPacket", 0x001C50E4U, {0xE28000D8U, 0xE1A00000U, 0xE92D47F0U, 0xE1A04000U}},
            {"PadMgr::updateSyncedPads", 0x001C7614U, {0xE92D4FF0U, 0xE24DD00CU, 0xE3A01000U, 0xE59F02C8U}},
            {"PadMgr::updateSyncedTouch", 0x001C790CU, {0xE92D43F0U, 0xE24DD00CU, 0xE1A04000U, 0xE1A05001U}},
            {"PlayerInputMgr::updatePlayer", 0x0041A2A4U, {0xE92D5FF0U, 0xE1A05000U, 0xE1A08001U, 0xE1A07002U}},
            {"PlayerInputMgr::mapButtons", 0x0041A1A8U, {0xE59F0094U, 0xE92D4070U, 0xE1A05001U, 0xE3A04000U}},
            {"PlayerMgr::createPlayers", 0x0044DF04U, {0xE92D47F0U, 0xE1A05001U, 0xE3A01000U, 0xE24DD040U}},
            {"PlayerMgr::placePlayers", 0x0044DA88U, {0xE92D40F0U, 0xE1A05000U, 0xE1A06001U, 0xE59F02A4U}},
            {"PlayerMgr::registerPlayer", 0x0044D918U, {0xE3510002U, 0xE2803040U, 0x30833101U, 0xE5832000U}},
            {"PlayerMgr::unregisterPlayer", 0x0044D954U, {0xE3510002U, 0xE2802040U, 0x30822101U, 0xE3A03000U}},
            {"PlayerObject::onPopBubble", 0x00272320U, {0xE92D4070U, 0xE1A04000U, 0xE5900188U, 0xE59F60DCU}},
            {"PlayerObject::onEnterBubble", 0x00272438U, {0xE92D47F0U, 0xE1A04000U, 0xE2800A01U, 0xE5D001F1U}},
            {"ScCourse::create", 0x0042AEB8U, {0xE92D43F8U, 0xE1A04000U, 0xE59F5284U, 0xE5850000U}},
            {"ScCourse::createHud", 0x0042A250U, {0xE92D41F0U, 0xE1A04000U, 0xE280005CU, 0xEB020C1FU}},
            {"GameInfo::getActivePlayerCount", 0x004AD2E0U, {0xE1A03000U, 0xE3A00000U, 0xE1A01000U, 0xE3510002U}},
            {"SceneBase::preCreate", 0x00483C20U, {0xE92D4070U, 0xE1A04000U, 0xEBFF4DBAU, 0xE3500000U}},
        }},
        {{
            {"SceneBase::preDelete", 0x00483CC8U, {0xE92D4010U, 0xE1A04000U, 0xEBFF4D95U, 0xE3500000U}},
            {"CourseSelectEnterCourse", 0x002B43D0U, {0xE92D41F0U, 0xE24DD008U, 0xE59F8184U, 0xE5984000U}},
            {"BubbleIcon_00::execute", 0x00354DBCU, {0xE92D4070U, 0xE1A04000U, 0xE3A05000U, 0xEBF9AA28U}},
            {"ScTitleMenu::enterMatching", 0x0024A654U, {0xE52DE004U, 0xE24DD00CU, 0xE1A03000U, 0xE1A02000U}},
            {"ScTitleMenu::enterMatching_table", 0x00580D58U, {0x0024A914U, 0x00000000U, 0x0024A650U, 0x00000000U}},
            {"ScTitleMenu::enterMatching_begin", 0x0024A914U, {0xE59F0018U, 0xE3A01001U, 0xE5900000U, 0xE2800A01U}},
            {"TitleModeLayout::tickOutAnim", 0x00362F38U, {0xE92D4070U, 0xE1A04000U, 0xE2800B01U, 0xE280001CU}},
            {"StateMgr::getCurrentStateId", 0x00485058U, {0xE5901008U, 0xE3510000U, 0x0A000003U, 0xE5910000U}},
            {"PlayerBodyAP_cb", 0x0057F794U, {0x00262424U, 0x00000000U, 0x41000000U, 0x40C00000U}},
            {"PlayerAtkAP_cb", 0x0057F7B8U, {0x0027319CU, 0x00000000U, 0x00000000U, 0x41A80000U}},
            {"PlayerBubAP_cb", 0x0057F7DCU, {0x00262424U, 0x00000001U, 0x00000002U, 0x00000002U}},
            {"PlayerObject::onCollide", 0x00262424U, {0xE92D41F0U, 0xE1A06000U, 0xE1A04001U, 0xE5D1002DU}},
            {"PlayerObject::onAttackCollide", 0x0027319CU, {0xE92D4070U, 0xE1A05001U, 0xE5D0102EU, 0xE590400CU}},
            {"ScTitleMenu::titleModeSelect_table", 0x00580C38U, {0x0024A93CU, 0x00000000U, 0x0024A688U, 0x00000000U}},
            {"ScTitleMenu::titleModeSelect_exec", 0x0024A688U, {0xE92D4070U, 0xE1A04000U, 0xE5900040U, 0xE5901000U}},
            {"TitleMode::isFinished", 0x0038EDDCU, {0xE92D4070U, 0xE1A04000U, 0xE2800018U, 0xEB03D89AU}},
            {"CoursePauseMenu::mainMenu_vtable", 0x005BE378U, {0x0036A660U, 0x0036A44CU, 0x0036A4F0U, 0x0036AB58U}},
            {"CommonWindowA::setButtonDisabled", 0x00365E4CU, {0xE59FC060U, 0xE1A03001U, 0xE92D0030U, 0xE1A04002U}},
            {"CourseScene::execute_vtable", 0x005C4C9CU, {0x004571D4U, 0x003CE928U, 0x004968C8U, 0x004572D8U}},
            {"PlayerObject::execute_vtable", 0x005A9B6CU, {0x001FF588U, 0x00263BB4U, 0x0027BDC0U, 0x0027B54CU}},
        }},
    },
    // Korea, v0 (CTR-P-ABEK, title 00040000000B8900)
    {
        Nsmb2BuildRegion::Korea,
        0x00040000000B8900ULL,
        "CTR-P-ABEK",
        {0x00100000U, 0x00469D84U, 0x0056A000U, 0x0006F754U, 0x005DA000U, 0x00028F78U},
        0x00603000U, 0x000BEE7CU,
        {
            0x0059827CU, // RootTaskCalcVtableSlot
            0x001375B4U, // RootTaskCalcOrigPc
            0x005C9E10U, // WipeMgrCalcVtableSlot
            0x00255630U, // WipeMgrCalcOrigPc
            0x00580F24U, // TitleMatchBeginSlot
            0x0024AAECU, // TitleMatchBeginOrigPc
            0x00580F2CU, // TitleMatchExecSlot
            0x0024A828U, // TitleMatchExecOrigPc
            0x00580E0CU, // TitleModeExecSlot
            0x0024A860U, // TitleModeExecOrigPc
            0x0038F480U, // TitleModeIsFinishedPc
            0x0057F960U, // PlayerBodyCollideSlot
            0x002625FCU, // PlayerBodyCollideOrigPc
            0x0057F984U, // PlayerAttackCollideSlot
            0x00273374U, // PlayerAttackCollideOrigPc
            0x0057F9A8U, // PlayerBubbleCollideSlot
            0x002625FCU, // PlayerBubbleCollideOrigPc
            0x005BE4F8U, // CoursePauseMainBeginSlot
            0x0036AA3CU, // CoursePauseMainBeginOrigPc
            0x005C4E20U, // CourseSceneExecVtableSlot
            0x003CF0DCU, // CourseSceneExecOrigPc
            0x005A9CECU, // PlayerObjExecVtableSlot
            0x001FF760U, // PlayerObjExecOrigPc
            0x0061BBA0U, // TitleModeSelectStateAddr
            0x0061BBC0U, // TitleFileSelectStateAddr
            0x0061BBE0U, // TitleOptionStateAddr
            0x0061BD00U, // TitleCoinRushStateAddr
            0x0061BD20U, // TitleEnterMatchStateAddr
            0x001C04E4U, // NetGameMgrCalcPc
            0x001BFB48U, // NetGameMgrUpdateHidSyncPc
            0x001BF848U, // NetGameMgrIsNetActivePc
            0x001C5660U, // NetGameMgrIsClientPc
            0x001C5680U, // NetGameMgrIsState50Pc
            0x001BF950U, // NetGameMgrIsSyncReadyPc
            0x001C5650U, // NetGameMgrHasErrorPc
            0x001BF9D4U, // NetGameMgrDisconnectPc
            0x001BF93CU, // NetGameMgrGetP1PacketPc
            0x001BF928U, // NetGameMgrGetP2PacketPc
            0x001C52B4U, // NetGameDataPackLocalPc
            0x001C77E4U, // PadMgrUpdateSyncedPadsPc
            0x001C7ADCU, // PadMgrUpdateSyncedTouchPc
            0x0041AA54U, // PlayerInputUpdatePc
            0x0041A958U, // PlayerInputMapButtonsPc
            0x0044E6B4U, // PlayerMgrCreatePlayersPc
            0x0044E238U, // PlayerMgrPlacePlayersPc
            0x0044E0C8U, // PlayerMgrRegisterPc
            0x0044E104U, // PlayerMgrUnregisterPc
            0x002724F8U, // PlayerObjOnPopBubblePc
            0x00272610U, // PlayerObjOnEnterBubblePc
            0x0042B668U, // ScCourseCreatePc
            0x0042AA00U, // ScCourseCreateHudPc
            0x004ADA88U, // GameInfoActiveCountPc
            0x004843C8U, // SceneBasePreCreatePc
            0x00484470U, // SceneBasePreDeletePc
            0x002B45A8U, // CourseSelectEnterCoursePc
            0x0035505CU, // BubbleIconExecutePc
            0x0024A82CU, // ScTitleMenuEnterMatchPc
            0x003632A4U, // TitleLayoutTickPc
            0x00485800U, // TitleLayoutStateIdFnPc
            0x003661C8U, // CommonWindowSetBtnDisabledPc
            0x00628C2CU, // TitleLayoutClosedStateId
            0x005EEF88U, // NetGameMgrPtr
            0x005EEF70U, // NetGameErrMgrPtr
            0x005EEF58U, // NetGameFlagMgrPtr
            0x005EF008U, // NetGameDataPtr
            0x005E6130U, // GameInfoPtr
            0x005EA500U, // PlayerMgrPtr
            0x005E65C0U, // PlayerInputMgrPtr
            0x005E61E8U, // ScCoursePtr
            0x005EC290U, // WipeMgrTopPtr
            0x005EC294U, // WipeMgrBottomPtr
            0x005E64C0U, // CourseViewRectPtr
            0x005EE048U, // TitleModeLayoutPtr
            0x005E4778U, // WorldMapMgrPtr
            0x005EE968U, // SceneMgrStateAddr
            0x005E4F98U, // SyncBarrierByte
            0x005F2A90U, // ControllerMgrPtr
            0x005EC848U, // CommonWindowAPtr
            0x005E6048U, // AreaTaskPtr
            0x005EE4B8U, // StockIconPtr
            0x005EBF28U, // StageCameraPtr
            0x005E5EC8U, // EventMgrPtr
            0x005E7361U, // CameraSharedFlagAddr
            0x0069C7B0U, // SyncedPadP1Addr
            0x0069C7C4U, // SyncedPadP2Addr
            0x0069C7D8U, // SyncedTouchP1Addr
            0x0069C804U, // SyncedTouchP2Addr
        },
        {{
            {"RootTask::calc_vtable", 0x0059827CU, {0x001375B4U, 0x0047B2D8U, 0x00137BE4U, 0x00137E5CU}},
            {"RootTask::calc", 0x001375B4U, {0xE92D5FF0U, 0xEBFF2D9DU, 0xE3500000U, 0xE3A06001U}},
            {"WipeMgr::calc_vtable", 0x005C9E10U, {0x00255630U, 0x002555F0U, 0x00000000U, 0x00000000U}},
            {"WipeMgr::calc", 0x00255630U, {0xE92D4070U, 0xE1A05000U, 0xE3A04000U, 0xE3540002U}},
            {"dNetGameMgr::calc", 0x001C04E4U, {0xE92D4FF0U, 0xE1A04000U, 0xE24DD01CU, 0xE59F05F4U}},
            {"dNetGameMgr::updateHidSync", 0x001BFB48U, {0xE92D4FF0U, 0xE1A05000U, 0xE24DD024U, 0xE5D00050U}},
            {"dNetGameMgr::isNetActive", 0x001BF848U, {0xE59F0004U, 0xE5900000U, 0xEA0B5A72U, 0x005EEF88U}},
            {"dNetGameMgr::isClient", 0x001C5660U, {0xE59F0014U, 0xE92D4010U, 0xE5900000U, 0xE1D001D5U}},
            {"dNetGameMgr::isState50", 0x001C5680U, {0xE59F0004U, 0xE5900000U, 0xEA0B437CU, 0x005EEF88U}},
            {"dNetGameMgr::isSyncReady", 0x001BF950U, {0xE59F0004U, 0xE5900000U, 0xEA0B5A7BU, 0x005EEF88U}},
            {"dNetGameMgr::hasError", 0x001C5650U, {0xE59F0004U, 0xE5900000U, 0xEA0B43FAU, 0x005EEF70U}},
            {"dNetGameMgr::requestDisconnect", 0x001BF9D4U, {0xE1A02000U, 0xE59F0044U, 0xE92D4070U, 0xE1A06001U}},
            {"dNetGameMgr::getP1Packet", 0x001BF93CU, {0xE59F0008U, 0xE3A01000U, 0xE5900000U, 0xEA00163BU}},
            {"dNetGameMgr::getP2Packet", 0x001BF928U, {0xE59F0008U, 0xE3A01001U, 0xE5900000U, 0xEA001640U}},
            {"dNetGameData::packLocalPacket", 0x001C52B4U, {0xE28000D8U, 0xE1A00000U, 0xE92D47F0U, 0xE1A04000U}},
            {"PadMgr::updateSyncedPads", 0x001C77E4U, {0xE92D4FF0U, 0xE24DD00CU, 0xE3A01000U, 0xE59F02C8U}},
            {"PadMgr::updateSyncedTouch", 0x001C7ADCU, {0xE92D43F0U, 0xE24DD00CU, 0xE1A04000U, 0xE1A05001U}},
            {"PlayerInputMgr::updatePlayer", 0x0041AA54U, {0xE92D5FF0U, 0xE1A05000U, 0xE1A08001U, 0xE1A07002U}},
            {"PlayerInputMgr::mapButtons", 0x0041A958U, {0xE59F0094U, 0xE92D4070U, 0xE1A05001U, 0xE3A04000U}},
            {"PlayerMgr::createPlayers", 0x0044E6B4U, {0xE92D47F0U, 0xE1A05001U, 0xE3A01000U, 0xE24DD040U}},
            {"PlayerMgr::placePlayers", 0x0044E238U, {0xE92D40F0U, 0xE1A05000U, 0xE1A06001U, 0xE59F02A4U}},
            {"PlayerMgr::registerPlayer", 0x0044E0C8U, {0xE3510002U, 0xE2803040U, 0x30833101U, 0xE5832000U}},
            {"PlayerMgr::unregisterPlayer", 0x0044E104U, {0xE3510002U, 0xE2802040U, 0x30822101U, 0xE3A03000U}},
            {"PlayerObject::onPopBubble", 0x002724F8U, {0xE92D4070U, 0xE1A04000U, 0xE5900188U, 0xE59F60DCU}},
            {"PlayerObject::onEnterBubble", 0x00272610U, {0xE92D47F0U, 0xE1A04000U, 0xE2800A01U, 0xE5D001F1U}},
            {"ScCourse::create", 0x0042B668U, {0xE92D43F8U, 0xE1A04000U, 0xE59F5284U, 0xE5850000U}},
            {"ScCourse::createHud", 0x0042AA00U, {0xE92D41F0U, 0xE1A04000U, 0xE280005CU, 0xEB020C1DU}},
            {"GameInfo::getActivePlayerCount", 0x004ADA88U, {0xE1A03000U, 0xE3A00000U, 0xE1A01000U, 0xE3510002U}},
            {"SceneBase::preCreate", 0x004843C8U, {0xE92D4070U, 0xE1A04000U, 0xEBFF4DBCU, 0xE3500000U}},
        }},
        {{
            {"SceneBase::preDelete", 0x00484470U, {0xE92D4010U, 0xE1A04000U, 0xEBFF4D97U, 0xE3500000U}},
            {"CourseSelectEnterCourse", 0x002B45A8U, {0xE92D41F0U, 0xE24DD008U, 0xE59F8184U, 0xE5984000U}},
            {"BubbleIcon_00::execute", 0x0035505CU, {0xE92D4070U, 0xE1A04000U, 0xE3A05000U, 0xEBF9A9F6U}},
            {"ScTitleMenu::enterMatching", 0x0024A82CU, {0xE52DE004U, 0xE24DD00CU, 0xE1A03000U, 0xE1A02000U}},
            {"ScTitleMenu::enterMatching_table", 0x00580F24U, {0x0024AAECU, 0x00000000U, 0x0024A828U, 0x00000000U}},
            {"ScTitleMenu::enterMatching_begin", 0x0024AAECU, {0xE59F0018U, 0xE3A01001U, 0xE5900000U, 0xE2800A01U}},
            {"TitleModeLayout::tickOutAnim", 0x003632A4U, {0xE92D4070U, 0xE1A04000U, 0xE2800B01U, 0xE280001CU}},
            {"StateMgr::getCurrentStateId", 0x00485800U, {0xE5901008U, 0xE3510000U, 0x0A000003U, 0xE5910000U}},
            {"PlayerBodyAP_cb", 0x0057F960U, {0x002625FCU, 0x00000000U, 0x41000000U, 0x40C00000U}},
            {"PlayerAtkAP_cb", 0x0057F984U, {0x00273374U, 0x00000000U, 0x00000000U, 0x41A80000U}},
            {"PlayerBubAP_cb", 0x0057F9A8U, {0x002625FCU, 0x00000001U, 0x00000002U, 0x00000002U}},
            {"PlayerObject::onCollide", 0x002625FCU, {0xE92D41F0U, 0xE1A06000U, 0xE1A04001U, 0xE5D1002DU}},
            {"PlayerObject::onAttackCollide", 0x00273374U, {0xE92D4070U, 0xE1A05001U, 0xE5D0102EU, 0xE590400CU}},
            {"ScTitleMenu::titleModeSelect_table", 0x00580E04U, {0x0024AB14U, 0x00000000U, 0x0024A860U, 0x00000000U}},
            {"ScTitleMenu::titleModeSelect_exec", 0x0024A860U, {0xE92D4070U, 0xE1A04000U, 0xE5900040U, 0xE5901000U}},
            {"TitleMode::isFinished", 0x0038F480U, {0xE92D4070U, 0xE1A04000U, 0xE2800018U, 0xEB03D8DBU}},
            {"CoursePauseMenu::mainMenu_vtable", 0x005BE4F8U, {0x0036AA3CU, 0x0036A828U, 0x0036A8CCU, 0x0036AF34U}},
            {"CommonWindowA::setButtonDisabled", 0x003661C8U, {0xE59FC060U, 0xE1A03001U, 0xE92D0030U, 0xE1A04002U}},
            {"CourseScene::execute_vtable", 0x005C4E1CU, {0x00457984U, 0x003CF0DCU, 0x00497070U, 0x00457A88U}},
            {"PlayerObject::execute_vtable", 0x005A9CECU, {0x001FF760U, 0x00263D8CU, 0x0027BF98U, 0x0027B724U}},
        }},
    },
    // Taiwan, v0 (CTR-P-ABEW, title 00040000000B8A00)
    {
        Nsmb2BuildRegion::Taiwan,
        0x00040000000B8A00ULL,
        "CTR-P-ABEW",
        {0x00100000U, 0x00469EF4U, 0x0056A000U, 0x0006F754U, 0x005DA000U, 0x00028F78U},
        0x00603000U, 0x000BEE7CU,
        {
            0x0059827CU, // RootTaskCalcVtableSlot
            0x001375ECU, // RootTaskCalcOrigPc
            0x005C9E10U, // WipeMgrCalcVtableSlot
            0x00255660U, // WipeMgrCalcOrigPc
            0x00580F24U, // TitleMatchBeginSlot
            0x0024AB1CU, // TitleMatchBeginOrigPc
            0x00580F2CU, // TitleMatchExecSlot
            0x0024A858U, // TitleMatchExecOrigPc
            0x00580E0CU, // TitleModeExecSlot
            0x0024A890U, // TitleModeExecOrigPc
            0x0038F4B8U, // TitleModeIsFinishedPc
            0x0057F960U, // PlayerBodyCollideSlot
            0x0026262CU, // PlayerBodyCollideOrigPc
            0x0057F984U, // PlayerAttackCollideSlot
            0x002733A4U, // PlayerAttackCollideOrigPc
            0x0057F9A8U, // PlayerBubbleCollideSlot
            0x0026262CU, // PlayerBubbleCollideOrigPc
            0x005BE4F8U, // CoursePauseMainBeginSlot
            0x0036AA74U, // CoursePauseMainBeginOrigPc
            0x005C4E20U, // CourseSceneExecVtableSlot
            0x003CF114U, // CourseSceneExecOrigPc
            0x005A9CECU, // PlayerObjExecVtableSlot
            0x001FF794U, // PlayerObjExecOrigPc
            0x0061BBA0U, // TitleModeSelectStateAddr
            0x0061BBC0U, // TitleFileSelectStateAddr
            0x0061BBE0U, // TitleOptionStateAddr
            0x0061BD00U, // TitleCoinRushStateAddr
            0x0061BD20U, // TitleEnterMatchStateAddr
            0x001C0518U, // NetGameMgrCalcPc
            0x001BFB7CU, // NetGameMgrUpdateHidSyncPc
            0x001BF87CU, // NetGameMgrIsNetActivePc
            0x001C5694U, // NetGameMgrIsClientPc
            0x001C56B4U, // NetGameMgrIsState50Pc
            0x001BF984U, // NetGameMgrIsSyncReadyPc
            0x001C5684U, // NetGameMgrHasErrorPc
            0x001BFA08U, // NetGameMgrDisconnectPc
            0x001BF970U, // NetGameMgrGetP1PacketPc
            0x001BF95CU, // NetGameMgrGetP2PacketPc
            0x001C52E8U, // NetGameDataPackLocalPc
            0x001C7818U, // PadMgrUpdateSyncedPadsPc
            0x001C7B10U, // PadMgrUpdateSyncedTouchPc
            0x0041AA8CU, // PlayerInputUpdatePc
            0x0041A990U, // PlayerInputMapButtonsPc
            0x0044E6ECU, // PlayerMgrCreatePlayersPc
            0x0044E270U, // PlayerMgrPlacePlayersPc
            0x0044E100U, // PlayerMgrRegisterPc
            0x0044E13CU, // PlayerMgrUnregisterPc
            0x00272528U, // PlayerObjOnPopBubblePc
            0x00272640U, // PlayerObjOnEnterBubblePc
            0x0042B6A0U, // ScCourseCreatePc
            0x0042AA38U, // ScCourseCreateHudPc
            0x004ADBE0U, // GameInfoActiveCountPc
            0x00484520U, // SceneBasePreCreatePc
            0x004845C8U, // SceneBasePreDeletePc
            0x002B45D8U, // CourseSelectEnterCoursePc
            0x00355088U, // BubbleIconExecutePc
            0x0024A85CU, // ScTitleMenuEnterMatchPc
            0x003632DCU, // TitleLayoutTickPc
            0x00485958U, // TitleLayoutStateIdFnPc
            0x00366200U, // CommonWindowSetBtnDisabledPc
            0x00628C2CU, // TitleLayoutClosedStateId
            0x005EEF88U, // NetGameMgrPtr
            0x005EEF70U, // NetGameErrMgrPtr
            0x005EEF58U, // NetGameFlagMgrPtr
            0x005EF008U, // NetGameDataPtr
            0x005E6130U, // GameInfoPtr
            0x005EA500U, // PlayerMgrPtr
            0x005E65C0U, // PlayerInputMgrPtr
            0x005E61E8U, // ScCoursePtr
            0x005EC290U, // WipeMgrTopPtr
            0x005EC294U, // WipeMgrBottomPtr
            0x005E64C0U, // CourseViewRectPtr
            0x005EE048U, // TitleModeLayoutPtr
            0x005E4778U, // WorldMapMgrPtr
            0x005EE968U, // SceneMgrStateAddr
            0x005E4F98U, // SyncBarrierByte
            0x005F2A90U, // ControllerMgrPtr
            0x005EC848U, // CommonWindowAPtr
            0x005E6048U, // AreaTaskPtr
            0x005EE4B8U, // StockIconPtr
            0x005EBF28U, // StageCameraPtr
            0x005E5EC8U, // EventMgrPtr
            0x005E7361U, // CameraSharedFlagAddr
            0x0069C7B0U, // SyncedPadP1Addr
            0x0069C7C4U, // SyncedPadP2Addr
            0x0069C7D8U, // SyncedTouchP1Addr
            0x0069C804U, // SyncedTouchP2Addr
        },
        {{
            {"RootTask::calc_vtable", 0x0059827CU, {0x001375ECU, 0x0047B430U, 0x00137C1CU, 0x00137E94U}},
            {"RootTask::calc", 0x001375ECU, {0xE92D5FF0U, 0xEBFF2D8FU, 0xE3500000U, 0xE3A06001U}},
            {"WipeMgr::calc_vtable", 0x005C9E10U, {0x00255660U, 0x00255620U, 0x00000000U, 0x00000000U}},
            {"WipeMgr::calc", 0x00255660U, {0xE92D4070U, 0xE1A05000U, 0xE3A04000U, 0xE3540002U}},
            {"dNetGameMgr::calc", 0x001C0518U, {0xE92D4FF0U, 0xE1A04000U, 0xE24DD01CU, 0xE59F05F4U}},
            {"dNetGameMgr::updateHidSync", 0x001BFB7CU, {0xE92D4FF0U, 0xE1A05000U, 0xE24DD024U, 0xE5D00050U}},
            {"dNetGameMgr::isNetActive", 0x001BF87CU, {0xE59F0004U, 0xE5900000U, 0xEA0B5ABBU, 0x005EEF88U}},
            {"dNetGameMgr::isClient", 0x001C5694U, {0xE59F0014U, 0xE92D4010U, 0xE5900000U, 0xE1D001D5U}},
            {"dNetGameMgr::isState50", 0x001C56B4U, {0xE59F0004U, 0xE5900000U, 0xEA0B43C5U, 0x005EEF88U}},
            {"dNetGameMgr::isSyncReady", 0x001BF984U, {0xE59F0004U, 0xE5900000U, 0xEA0B5AC4U, 0x005EEF88U}},
            {"dNetGameMgr::hasError", 0x001C5684U, {0xE59F0004U, 0xE5900000U, 0xEA0B4443U, 0x005EEF70U}},
            {"dNetGameMgr::requestDisconnect", 0x001BFA08U, {0xE1A02000U, 0xE59F0044U, 0xE92D4070U, 0xE1A06001U}},
            {"dNetGameMgr::getP1Packet", 0x001BF970U, {0xE59F0008U, 0xE3A01000U, 0xE5900000U, 0xEA00163BU}},
            {"dNetGameMgr::getP2Packet", 0x001BF95CU, {0xE59F0008U, 0xE3A01001U, 0xE5900000U, 0xEA001640U}},
            {"dNetGameData::packLocalPacket", 0x001C52E8U, {0xE28000D8U, 0xE1A00000U, 0xE92D47F0U, 0xE1A04000U}},
            {"PadMgr::updateSyncedPads", 0x001C7818U, {0xE92D4FF0U, 0xE24DD00CU, 0xE3A01000U, 0xE59F02C8U}},
            {"PadMgr::updateSyncedTouch", 0x001C7B10U, {0xE92D43F0U, 0xE24DD00CU, 0xE1A04000U, 0xE1A05001U}},
            {"PlayerInputMgr::updatePlayer", 0x0041AA8CU, {0xE92D5FF0U, 0xE1A05000U, 0xE1A08001U, 0xE1A07002U}},
            {"PlayerInputMgr::mapButtons", 0x0041A990U, {0xE59F0094U, 0xE92D4070U, 0xE1A05001U, 0xE3A04000U}},
            {"PlayerMgr::createPlayers", 0x0044E6ECU, {0xE92D47F0U, 0xE1A05001U, 0xE3A01000U, 0xE24DD040U}},
            {"PlayerMgr::placePlayers", 0x0044E270U, {0xE92D40F0U, 0xE1A05000U, 0xE1A06001U, 0xE59F02A4U}},
            {"PlayerMgr::registerPlayer", 0x0044E100U, {0xE3510002U, 0xE2803040U, 0x30833101U, 0xE5832000U}},
            {"PlayerMgr::unregisterPlayer", 0x0044E13CU, {0xE3510002U, 0xE2802040U, 0x30822101U, 0xE3A03000U}},
            {"PlayerObject::onPopBubble", 0x00272528U, {0xE92D4070U, 0xE1A04000U, 0xE5900188U, 0xE59F60DCU}},
            {"PlayerObject::onEnterBubble", 0x00272640U, {0xE92D47F0U, 0xE1A04000U, 0xE2800A01U, 0xE5D001F1U}},
            {"ScCourse::create", 0x0042B6A0U, {0xE92D43F8U, 0xE1A04000U, 0xE59F5284U, 0xE5850000U}},
            {"ScCourse::createHud", 0x0042AA38U, {0xE92D41F0U, 0xE1A04000U, 0xE280005CU, 0xEB020C65U}},
            {"GameInfo::getActivePlayerCount", 0x004ADBE0U, {0xE1A03000U, 0xE3A00000U, 0xE1A01000U, 0xE3510002U}},
            {"SceneBase::preCreate", 0x00484520U, {0xE92D4070U, 0xE1A04000U, 0xEBFF4D74U, 0xE3500000U}},
        }},
        {{
            {"SceneBase::preDelete", 0x004845C8U, {0xE92D4010U, 0xE1A04000U, 0xEBFF4D4FU, 0xE3500000U}},
            {"CourseSelectEnterCourse", 0x002B45D8U, {0xE92D41F0U, 0xE24DD008U, 0xE59F8184U, 0xE5984000U}},
            {"BubbleIcon_00::execute", 0x00355088U, {0xE92D4070U, 0xE1A04000U, 0xE3A05000U, 0xEBF9A9F8U}},
            {"ScTitleMenu::enterMatching", 0x0024A85CU, {0xE52DE004U, 0xE24DD00CU, 0xE1A03000U, 0xE1A02000U}},
            {"ScTitleMenu::enterMatching_table", 0x00580F24U, {0x0024AB1CU, 0x00000000U, 0x0024A858U, 0x00000000U}},
            {"ScTitleMenu::enterMatching_begin", 0x0024AB1CU, {0xE59F0018U, 0xE3A01001U, 0xE5900000U, 0xE2800A01U}},
            {"TitleModeLayout::tickOutAnim", 0x003632DCU, {0xE92D4070U, 0xE1A04000U, 0xE2800B01U, 0xE280001CU}},
            {"StateMgr::getCurrentStateId", 0x00485958U, {0xE5901008U, 0xE3510000U, 0x0A000003U, 0xE5910000U}},
            {"PlayerBodyAP_cb", 0x0057F960U, {0x0026262CU, 0x00000000U, 0x41000000U, 0x40C00000U}},
            {"PlayerAtkAP_cb", 0x0057F984U, {0x002733A4U, 0x00000000U, 0x00000000U, 0x41A80000U}},
            {"PlayerBubAP_cb", 0x0057F9A8U, {0x0026262CU, 0x00000001U, 0x00000002U, 0x00000002U}},
            {"PlayerObject::onCollide", 0x0026262CU, {0xE92D41F0U, 0xE1A06000U, 0xE1A04001U, 0xE5D1002DU}},
            {"PlayerObject::onAttackCollide", 0x002733A4U, {0xE92D4070U, 0xE1A05001U, 0xE5D0102EU, 0xE590400CU}},
            {"ScTitleMenu::titleModeSelect_table", 0x00580E04U, {0x0024AB44U, 0x00000000U, 0x0024A890U, 0x00000000U}},
            {"ScTitleMenu::titleModeSelect_exec", 0x0024A890U, {0xE92D4070U, 0xE1A04000U, 0xE5900040U, 0xE5901000U}},
            {"TitleMode::isFinished", 0x0038F4B8U, {0xE92D4070U, 0xE1A04000U, 0xE2800018U, 0xEB03D923U}},
            {"CoursePauseMenu::mainMenu_vtable", 0x005BE4F8U, {0x0036AA74U, 0x0036A860U, 0x0036A904U, 0x0036AF6CU}},
            {"CommonWindowA::setButtonDisabled", 0x00366200U, {0xE59FC060U, 0xE1A03001U, 0xE92D0030U, 0xE1A04002U}},
            {"CourseScene::execute_vtable", 0x005C4E1CU, {0x004579BCU, 0x003CF114U, 0x004971C8U, 0x00457AC0U}},
            {"PlayerObject::execute_vtable", 0x005A9CECU, {0x001FF794U, 0x00263DBCU, 0x0027BFC8U, 0x0027B754U}},
        }},
    },
    // Europe Special Edition, v0.1.0 (CTR-P-BMAP, title 0004000000137F00)
    {
        Nsmb2BuildRegion::EuropeSpecial,
        0x0004000000137F00ULL,
        "CTR-P-BMAP",
        {0x00100000U, 0x0046A554U, 0x0056B000U, 0x0006FBB8U, 0x005DB000U, 0x00029020U},
        0x00605000U, 0x000BFDD4U,
        {
            0x005993FCU, // RootTaskCalcVtableSlot
            0x00137658U, // RootTaskCalcOrigPc
            0x005CAF90U, // WipeMgrCalcVtableSlot
            0x002553B0U, // WipeMgrCalcOrigPc
            0x00581F34U, // TitleMatchBeginSlot
            0x0024A86CU, // TitleMatchBeginOrigPc
            0x00581F3CU, // TitleMatchExecSlot
            0x0024A5A8U, // TitleMatchExecOrigPc
            0x00581E1CU, // TitleModeExecSlot
            0x0024A5E0U, // TitleModeExecOrigPc
            0x0038F4F0U, // TitleModeIsFinishedPc
            0x00580970U, // PlayerBodyCollideSlot
            0x0026237CU, // PlayerBodyCollideOrigPc
            0x00580994U, // PlayerAttackCollideSlot
            0x002730F4U, // PlayerAttackCollideOrigPc
            0x005809B8U, // PlayerBubbleCollideSlot
            0x0026237CU, // PlayerBubbleCollideOrigPc
            0x005BF678U, // CoursePauseMainBeginSlot
            0x0036ACA0U, // CoursePauseMainBeginOrigPc
            0x005C5FA0U, // CourseSceneExecVtableSlot
            0x003CF098U, // CourseSceneExecOrigPc
            0x005AAE6CU, // PlayerObjExecVtableSlot
            0x001FF370U, // PlayerObjExecOrigPc
            0x0061CC48U, // TitleModeSelectStateAddr
            0x0061CC68U, // TitleFileSelectStateAddr
            0x0061CC88U, // TitleOptionStateAddr
            0x0061CDA8U, // TitleCoinRushStateAddr
            0x0061CDC8U, // TitleEnterMatchStateAddr
            0x001C00FCU, // NetGameMgrCalcPc
            0x001BF760U, // NetGameMgrUpdateHidSyncPc
            0x001BF460U, // NetGameMgrIsNetActivePc
            0x001C5278U, // NetGameMgrIsClientPc
            0x001C5298U, // NetGameMgrIsState50Pc
            0x001BF568U, // NetGameMgrIsSyncReadyPc
            0x001C5268U, // NetGameMgrHasErrorPc
            0x001BF5ECU, // NetGameMgrDisconnectPc
            0x001BF554U, // NetGameMgrGetP1PacketPc
            0x001BF540U, // NetGameMgrGetP2PacketPc
            0x001C4ECCU, // NetGameDataPackLocalPc
            0x001C73FCU, // PadMgrUpdateSyncedPadsPc
            0x001C76F4U, // PadMgrUpdateSyncedTouchPc
            0x0041A8A0U, // PlayerInputUpdatePc
            0x0041A7A4U, // PlayerInputMapButtonsPc
            0x0044E4B4U, // PlayerMgrCreatePlayersPc
            0x0044E038U, // PlayerMgrPlacePlayersPc
            0x0044DEC8U, // PlayerMgrRegisterPc
            0x0044DF04U, // PlayerMgrUnregisterPc
            0x00272278U, // PlayerObjOnPopBubblePc
            0x00272390U, // PlayerObjOnEnterBubblePc
            0x0042B4B4U, // ScCourseCreatePc
            0x0042A84CU, // ScCourseCreateHudPc
            0x004AD884U, // GameInfoActiveCountPc
            0x004841D0U, // SceneBasePreCreatePc
            0x00484278U, // SceneBasePreDeletePc
            0x002B438CU, // CourseSelectEnterCoursePc
            0x00354C68U, // BubbleIconExecutePc
            0x0024A5ACU, // ScTitleMenuEnterMatchPc
            0x00362ECCU, // TitleLayoutTickPc
            0x00485608U, // TitleLayoutStateIdFnPc
            0x00365DE0U, // CommonWindowSetBtnDisabledPc
            0x00629F8CU, // TitleLayoutClosedStateId
            0x005F0030U, // NetGameMgrPtr
            0x005F0018U, // NetGameErrMgrPtr
            0x005F0000U, // NetGameFlagMgrPtr
            0x005F00B0U, // NetGameDataPtr
            0x005E7158U, // GameInfoPtr
            0x005EB530U, // PlayerMgrPtr
            0x005E75F0U, // PlayerInputMgrPtr
            0x005E7210U, // ScCoursePtr
            0x005ED2C0U, // WipeMgrTopPtr
            0x005ED2C4U, // WipeMgrBottomPtr
            0x005E74F0U, // CourseViewRectPtr
            0x005EF078U, // TitleModeLayoutPtr
            0x005E5778U, // WorldMapMgrPtr
            0x005EF998U, // SceneMgrStateAddr
            0x005E5F98U, // SyncBarrierByte
            0x005F3B38U, // ControllerMgrPtr
            0x005ED878U, // CommonWindowAPtr
            0x005E7048U, // AreaTaskPtr
            0x005EF4E8U, // StockIconPtr
            0x005ECF58U, // StageCameraPtr
            0x005E6EC8U, // EventMgrPtr
            0x005E8391U, // CameraSharedFlagAddr
            0x0069E7B0U, // SyncedPadP1Addr
            0x0069E7C4U, // SyncedPadP2Addr
            0x0069E7D8U, // SyncedTouchP1Addr
            0x0069E804U, // SyncedTouchP2Addr
        },
        {{
            {"RootTask::calc_vtable", 0x005993FCU, {0x00137658U, 0x0047B0E0U, 0x00137C88U, 0x00137F00U}},
            {"RootTask::calc", 0x00137658U, {0xE92D5FF0U, 0xEBFF2D74U, 0xE3500000U, 0xE3A06001U}},
            {"WipeMgr::calc_vtable", 0x005CAF90U, {0x002553B0U, 0x00255370U, 0x00000000U, 0x00000000U}},
            {"WipeMgr::calc", 0x002553B0U, {0xE92D4070U, 0xE1A05000U, 0xE3A04000U, 0xE3540002U}},
            {"dNetGameMgr::calc", 0x001C00FCU, {0xE92D4FF0U, 0xE1A04000U, 0xE24DD01CU, 0xE59F05F4U}},
            {"dNetGameMgr::updateHidSync", 0x001BF760U, {0xE92D4FF0U, 0xE1A05000U, 0xE24DD024U, 0xE5D00050U}},
            {"dNetGameMgr::isNetActive", 0x001BF460U, {0xE59F0004U, 0xE5900000U, 0xEA0B5AECU, 0x005F0030U}},
            {"dNetGameMgr::isClient", 0x001C5278U, {0xE59F0014U, 0xE92D4010U, 0xE5900000U, 0xE1D001D5U}},
            {"dNetGameMgr::isState50", 0x001C5298U, {0xE59F0004U, 0xE5900000U, 0xEA0B43F6U, 0x005F0030U}},
            {"dNetGameMgr::isSyncReady", 0x001BF568U, {0xE59F0004U, 0xE5900000U, 0xEA0B5AF5U, 0x005F0030U}},
            {"dNetGameMgr::hasError", 0x001C5268U, {0xE59F0004U, 0xE5900000U, 0xEA0B4474U, 0x005F0018U}},
            {"dNetGameMgr::requestDisconnect", 0x001BF5ECU, {0xE1A02000U, 0xE59F0044U, 0xE92D4070U, 0xE1A06001U}},
            {"dNetGameMgr::getP1Packet", 0x001BF554U, {0xE59F0008U, 0xE3A01000U, 0xE5900000U, 0xEA00163BU}},
            {"dNetGameMgr::getP2Packet", 0x001BF540U, {0xE59F0008U, 0xE3A01001U, 0xE5900000U, 0xEA001640U}},
            {"dNetGameData::packLocalPacket", 0x001C4ECCU, {0xE28000D8U, 0xE1A00000U, 0xE92D47F0U, 0xE1A04000U}},
            {"PadMgr::updateSyncedPads", 0x001C73FCU, {0xE92D4FF0U, 0xE24DD00CU, 0xE3A01000U, 0xE59F02C8U}},
            {"PadMgr::updateSyncedTouch", 0x001C76F4U, {0xE92D43F0U, 0xE24DD00CU, 0xE1A04000U, 0xE1A05001U}},
            {"PlayerInputMgr::updatePlayer", 0x0041A8A0U, {0xE92D5FF0U, 0xE1A05000U, 0xE1A08001U, 0xE1A07002U}},
            {"PlayerInputMgr::mapButtons", 0x0041A7A4U, {0xE59F0094U, 0xE92D4070U, 0xE1A05001U, 0xE3A04000U}},
            {"PlayerMgr::createPlayers", 0x0044E4B4U, {0xE92D47F0U, 0xE1A05001U, 0xE3A01000U, 0xE24DD040U}},
            {"PlayerMgr::placePlayers", 0x0044E038U, {0xE92D40F0U, 0xE1A05000U, 0xE1A06001U, 0xE59F02A4U}},
            {"PlayerMgr::registerPlayer", 0x0044DEC8U, {0xE3510002U, 0xE2803040U, 0x30833101U, 0xE5832000U}},
            {"PlayerMgr::unregisterPlayer", 0x0044DF04U, {0xE3510002U, 0xE2802040U, 0x30822101U, 0xE3A03000U}},
            {"PlayerObject::onPopBubble", 0x00272278U, {0xE92D4070U, 0xE1A04000U, 0xE5900188U, 0xE59F60DCU}},
            {"PlayerObject::onEnterBubble", 0x00272390U, {0xE92D47F0U, 0xE1A04000U, 0xE2800A01U, 0xE5D001F1U}},
            {"ScCourse::create", 0x0042B4B4U, {0xE92D43F8U, 0xE1A04000U, 0xE59F5284U, 0xE5850000U}},
            {"ScCourse::createHud", 0x0042A84CU, {0xE92D41F0U, 0xE1A04000U, 0xE280005CU, 0xEB020C09U}},
            {"GameInfo::getActivePlayerCount", 0x004AD884U, {0xE1A03000U, 0xE3A00000U, 0xE1A01000U, 0xE3510002U}},
            {"SceneBase::preCreate", 0x004841D0U, {0xE92D4070U, 0xE1A04000U, 0xEBFF4DBAU, 0xE3500000U}},
        }},
        {{
            {"SceneBase::preDelete", 0x00484278U, {0xE92D4010U, 0xE1A04000U, 0xEBFF4D95U, 0xE3500000U}},
            {"CourseSelectEnterCourse", 0x002B438CU, {0xE92D41F0U, 0xE24DD008U, 0xE59F8184U, 0xE5984000U}},
            {"BubbleIcon_00::execute", 0x00354C68U, {0xE92D4070U, 0xE1A04000U, 0xE3A05000U, 0xEBF9A9F9U}},
            {"ScTitleMenu::enterMatching", 0x0024A5ACU, {0xE52DE004U, 0xE24DD00CU, 0xE1A03000U, 0xE1A02000U}},
            {"ScTitleMenu::enterMatching_table", 0x00581F34U, {0x0024A86CU, 0x00000000U, 0x0024A5A8U, 0x00000000U}},
            {"ScTitleMenu::enterMatching_begin", 0x0024A86CU, {0xE59F0018U, 0xE3A01001U, 0xE5900000U, 0xE2800A01U}},
            {"TitleModeLayout::tickOutAnim", 0x00362ECCU, {0xE92D4070U, 0xE1A04000U, 0xE2800B01U, 0xE280001CU}},
            {"StateMgr::getCurrentStateId", 0x00485608U, {0xE5901008U, 0xE3510000U, 0x0A000003U, 0xE5910000U}},
            {"PlayerBodyAP_cb", 0x00580970U, {0x0026237CU, 0x00000000U, 0x41000000U, 0x40C00000U}},
            {"PlayerAtkAP_cb", 0x00580994U, {0x002730F4U, 0x00000000U, 0x00000000U, 0x41A80000U}},
            {"PlayerBubAP_cb", 0x005809B8U, {0x0026237CU, 0x00000001U, 0x00000002U, 0x00000002U}},
            {"PlayerObject::onCollide", 0x0026237CU, {0xE92D41F0U, 0xE1A06000U, 0xE1A04001U, 0xE5D1002DU}},
            {"PlayerObject::onAttackCollide", 0x002730F4U, {0xE92D4070U, 0xE1A05001U, 0xE5D0102EU, 0xE590400CU}},
            {"ScTitleMenu::titleModeSelect_table", 0x00581E14U, {0x0024A894U, 0x00000000U, 0x0024A5E0U, 0x00000000U}},
            {"ScTitleMenu::titleModeSelect_exec", 0x0024A5E0U, {0xE92D4070U, 0xE1A04000U, 0xE5900040U, 0xE5901000U}},
            {"TitleMode::isFinished", 0x0038F4F0U, {0xE92D4070U, 0xE1A04000U, 0xE2800018U, 0xEB03D841U}},
            {"CoursePauseMenu::mainMenu_vtable", 0x005BF678U, {0x0036ACA0U, 0x0036AA8CU, 0x0036AB30U, 0x0036B198U}},
            {"CommonWindowA::setButtonDisabled", 0x00365DE0U, {0xE59FC060U, 0xE1A03001U, 0xE92D0030U, 0xE1A04002U}},
            {"CourseScene::execute_vtable", 0x005C5F9CU, {0x00457784U, 0x003CF098U, 0x00496E70U, 0x00457888U}},
            {"PlayerObject::execute_vtable", 0x005AAE6CU, {0x001FF370U, 0x00263B0CU, 0x0027BD18U, 0x0027B4A4U}},
        }},
    },
    // North America Gold Edition, v0 (CTR-P-BMAE, title 0004000000137E00)
    {
        Nsmb2BuildRegion::NorthAmericaGold,
        0x0004000000137E00ULL,
        "CTR-P-BMAE",
        {0x00100000U, 0x0046A51CU, 0x0056B000U, 0x0006FBB8U, 0x005DB000U, 0x00029020U},
        0x00605000U, 0x000BFDD4U,
        {
            0x005993FCU, // RootTaskCalcVtableSlot
            0x00137628U, // RootTaskCalcOrigPc
            0x005CAF90U, // WipeMgrCalcVtableSlot
            0x00255380U, // WipeMgrCalcOrigPc
            0x00581F34U, // TitleMatchBeginSlot
            0x0024A83CU, // TitleMatchBeginOrigPc
            0x00581F3CU, // TitleMatchExecSlot
            0x0024A578U, // TitleMatchExecOrigPc
            0x00581E1CU, // TitleModeExecSlot
            0x0024A5B0U, // TitleModeExecOrigPc
            0x0038F4B8U, // TitleModeIsFinishedPc
            0x00580970U, // PlayerBodyCollideSlot
            0x0026234CU, // PlayerBodyCollideOrigPc
            0x00580994U, // PlayerAttackCollideSlot
            0x002730C4U, // PlayerAttackCollideOrigPc
            0x005809B8U, // PlayerBubbleCollideSlot
            0x0026234CU, // PlayerBubbleCollideOrigPc
            0x005BF678U, // CoursePauseMainBeginSlot
            0x0036AC68U, // CoursePauseMainBeginOrigPc
            0x005C5FA0U, // CourseSceneExecVtableSlot
            0x003CF060U, // CourseSceneExecOrigPc
            0x005AAE6CU, // PlayerObjExecVtableSlot
            0x001FF340U, // PlayerObjExecOrigPc
            0x0061CC48U, // TitleModeSelectStateAddr
            0x0061CC68U, // TitleFileSelectStateAddr
            0x0061CC88U, // TitleOptionStateAddr
            0x0061CDA8U, // TitleCoinRushStateAddr
            0x0061CDC8U, // TitleEnterMatchStateAddr
            0x001C00CCU, // NetGameMgrCalcPc
            0x001BF730U, // NetGameMgrUpdateHidSyncPc
            0x001BF430U, // NetGameMgrIsNetActivePc
            0x001C5248U, // NetGameMgrIsClientPc
            0x001C5268U, // NetGameMgrIsState50Pc
            0x001BF538U, // NetGameMgrIsSyncReadyPc
            0x001C5238U, // NetGameMgrHasErrorPc
            0x001BF5BCU, // NetGameMgrDisconnectPc
            0x001BF524U, // NetGameMgrGetP1PacketPc
            0x001BF510U, // NetGameMgrGetP2PacketPc
            0x001C4E9CU, // NetGameDataPackLocalPc
            0x001C73CCU, // PadMgrUpdateSyncedPadsPc
            0x001C76C4U, // PadMgrUpdateSyncedTouchPc
            0x0041A868U, // PlayerInputUpdatePc
            0x0041A76CU, // PlayerInputMapButtonsPc
            0x0044E47CU, // PlayerMgrCreatePlayersPc
            0x0044E000U, // PlayerMgrPlacePlayersPc
            0x0044DE90U, // PlayerMgrRegisterPc
            0x0044DECCU, // PlayerMgrUnregisterPc
            0x00272248U, // PlayerObjOnPopBubblePc
            0x00272360U, // PlayerObjOnEnterBubblePc
            0x0042B47CU, // ScCourseCreatePc
            0x0042A814U, // ScCourseCreateHudPc
            0x004AD84CU, // GameInfoActiveCountPc
            0x00484198U, // SceneBasePreCreatePc
            0x00484240U, // SceneBasePreDeletePc
            0x002B435CU, // CourseSelectEnterCoursePc
            0x00354C34U, // BubbleIconExecutePc
            0x0024A57CU, // ScTitleMenuEnterMatchPc
            0x00362E94U, // TitleLayoutTickPc
            0x004855D0U, // TitleLayoutStateIdFnPc
            0x00365DA8U, // CommonWindowSetBtnDisabledPc
            0x00629F8CU, // TitleLayoutClosedStateId
            0x005F0030U, // NetGameMgrPtr
            0x005F0018U, // NetGameErrMgrPtr
            0x005F0000U, // NetGameFlagMgrPtr
            0x005F00B0U, // NetGameDataPtr
            0x005E7158U, // GameInfoPtr
            0x005EB530U, // PlayerMgrPtr
            0x005E75F0U, // PlayerInputMgrPtr
            0x005E7210U, // ScCoursePtr
            0x005ED2C0U, // WipeMgrTopPtr
            0x005ED2C4U, // WipeMgrBottomPtr
            0x005E74F0U, // CourseViewRectPtr
            0x005EF078U, // TitleModeLayoutPtr
            0x005E5778U, // WorldMapMgrPtr
            0x005EF998U, // SceneMgrStateAddr
            0x005E5F98U, // SyncBarrierByte
            0x005F3B38U, // ControllerMgrPtr
            0x005ED878U, // CommonWindowAPtr
            0x005E7048U, // AreaTaskPtr
            0x005EF4E8U, // StockIconPtr
            0x005ECF58U, // StageCameraPtr
            0x005E6EC8U, // EventMgrPtr
            0x005E8391U, // CameraSharedFlagAddr
            0x0069E7B0U, // SyncedPadP1Addr
            0x0069E7C4U, // SyncedPadP2Addr
            0x0069E7D8U, // SyncedTouchP1Addr
            0x0069E804U, // SyncedTouchP2Addr
        },
        {{
            {"RootTask::calc_vtable", 0x005993FCU, {0x00137628U, 0x0047B0A8U, 0x00137C58U, 0x00137ED0U}},
            {"RootTask::calc", 0x00137628U, {0xE92D5FF0U, 0xEBFF2D80U, 0xE3500000U, 0xE3A06001U}},
            {"WipeMgr::calc_vtable", 0x005CAF90U, {0x00255380U, 0x00255340U, 0x00000000U, 0x00000000U}},
            {"WipeMgr::calc", 0x00255380U, {0xE92D4070U, 0xE1A05000U, 0xE3A04000U, 0xE3540002U}},
            {"dNetGameMgr::calc", 0x001C00CCU, {0xE92D4FF0U, 0xE1A04000U, 0xE24DD01CU, 0xE59F05F4U}},
            {"dNetGameMgr::updateHidSync", 0x001BF730U, {0xE92D4FF0U, 0xE1A05000U, 0xE24DD024U, 0xE5D00050U}},
            {"dNetGameMgr::isNetActive", 0x001BF430U, {0xE59F0004U, 0xE5900000U, 0xEA0B5AEAU, 0x005F0030U}},
            {"dNetGameMgr::isClient", 0x001C5248U, {0xE59F0014U, 0xE92D4010U, 0xE5900000U, 0xE1D001D5U}},
            {"dNetGameMgr::isState50", 0x001C5268U, {0xE59F0004U, 0xE5900000U, 0xEA0B43F4U, 0x005F0030U}},
            {"dNetGameMgr::isSyncReady", 0x001BF538U, {0xE59F0004U, 0xE5900000U, 0xEA0B5AF3U, 0x005F0030U}},
            {"dNetGameMgr::hasError", 0x001C5238U, {0xE59F0004U, 0xE5900000U, 0xEA0B4472U, 0x005F0018U}},
            {"dNetGameMgr::requestDisconnect", 0x001BF5BCU, {0xE1A02000U, 0xE59F0044U, 0xE92D4070U, 0xE1A06001U}},
            {"dNetGameMgr::getP1Packet", 0x001BF524U, {0xE59F0008U, 0xE3A01000U, 0xE5900000U, 0xEA00163BU}},
            {"dNetGameMgr::getP2Packet", 0x001BF510U, {0xE59F0008U, 0xE3A01001U, 0xE5900000U, 0xEA001640U}},
            {"dNetGameData::packLocalPacket", 0x001C4E9CU, {0xE28000D8U, 0xE1A00000U, 0xE92D47F0U, 0xE1A04000U}},
            {"PadMgr::updateSyncedPads", 0x001C73CCU, {0xE92D4FF0U, 0xE24DD00CU, 0xE3A01000U, 0xE59F02C8U}},
            {"PadMgr::updateSyncedTouch", 0x001C76C4U, {0xE92D43F0U, 0xE24DD00CU, 0xE1A04000U, 0xE1A05001U}},
            {"PlayerInputMgr::updatePlayer", 0x0041A868U, {0xE92D5FF0U, 0xE1A05000U, 0xE1A08001U, 0xE1A07002U}},
            {"PlayerInputMgr::mapButtons", 0x0041A76CU, {0xE59F0094U, 0xE92D4070U, 0xE1A05001U, 0xE3A04000U}},
            {"PlayerMgr::createPlayers", 0x0044E47CU, {0xE92D47F0U, 0xE1A05001U, 0xE3A01000U, 0xE24DD040U}},
            {"PlayerMgr::placePlayers", 0x0044E000U, {0xE92D40F0U, 0xE1A05000U, 0xE1A06001U, 0xE59F02A4U}},
            {"PlayerMgr::registerPlayer", 0x0044DE90U, {0xE3510002U, 0xE2803040U, 0x30833101U, 0xE5832000U}},
            {"PlayerMgr::unregisterPlayer", 0x0044DECCU, {0xE3510002U, 0xE2802040U, 0x30822101U, 0xE3A03000U}},
            {"PlayerObject::onPopBubble", 0x00272248U, {0xE92D4070U, 0xE1A04000U, 0xE5900188U, 0xE59F60DCU}},
            {"PlayerObject::onEnterBubble", 0x00272360U, {0xE92D47F0U, 0xE1A04000U, 0xE2800A01U, 0xE5D001F1U}},
            {"ScCourse::create", 0x0042B47CU, {0xE92D43F8U, 0xE1A04000U, 0xE59F5284U, 0xE5850000U}},
            {"ScCourse::createHud", 0x0042A814U, {0xE92D41F0U, 0xE1A04000U, 0xE280005CU, 0xEB020C09U}},
            {"GameInfo::getActivePlayerCount", 0x004AD84CU, {0xE1A03000U, 0xE3A00000U, 0xE1A01000U, 0xE3510002U}},
            {"SceneBase::preCreate", 0x00484198U, {0xE92D4070U, 0xE1A04000U, 0xEBFF4DBAU, 0xE3500000U}},
        }},
        {{
            {"SceneBase::preDelete", 0x00484240U, {0xE92D4010U, 0xE1A04000U, 0xEBFF4D95U, 0xE3500000U}},
            {"CourseSelectEnterCourse", 0x002B435CU, {0xE92D41F0U, 0xE24DD008U, 0xE59F8184U, 0xE5984000U}},
            {"BubbleIcon_00::execute", 0x00354C34U, {0xE92D4070U, 0xE1A04000U, 0xE3A05000U, 0xEBF9A9FAU}},
            {"ScTitleMenu::enterMatching", 0x0024A57CU, {0xE52DE004U, 0xE24DD00CU, 0xE1A03000U, 0xE1A02000U}},
            {"ScTitleMenu::enterMatching_table", 0x00581F34U, {0x0024A83CU, 0x00000000U, 0x0024A578U, 0x00000000U}},
            {"ScTitleMenu::enterMatching_begin", 0x0024A83CU, {0xE59F0018U, 0xE3A01001U, 0xE5900000U, 0xE2800A01U}},
            {"TitleModeLayout::tickOutAnim", 0x00362E94U, {0xE92D4070U, 0xE1A04000U, 0xE2800B01U, 0xE280001CU}},
            {"StateMgr::getCurrentStateId", 0x004855D0U, {0xE5901008U, 0xE3510000U, 0x0A000003U, 0xE5910000U}},
            {"PlayerBodyAP_cb", 0x00580970U, {0x0026234CU, 0x00000000U, 0x41000000U, 0x40C00000U}},
            {"PlayerAtkAP_cb", 0x00580994U, {0x002730C4U, 0x00000000U, 0x00000000U, 0x41A80000U}},
            {"PlayerBubAP_cb", 0x005809B8U, {0x0026234CU, 0x00000001U, 0x00000002U, 0x00000002U}},
            {"PlayerObject::onCollide", 0x0026234CU, {0xE92D41F0U, 0xE1A06000U, 0xE1A04001U, 0xE5D1002DU}},
            {"PlayerObject::onAttackCollide", 0x002730C4U, {0xE92D4070U, 0xE1A05001U, 0xE5D0102EU, 0xE590400CU}},
            {"ScTitleMenu::titleModeSelect_table", 0x00581E14U, {0x0024A864U, 0x00000000U, 0x0024A5B0U, 0x00000000U}},
            {"ScTitleMenu::titleModeSelect_exec", 0x0024A5B0U, {0xE92D4070U, 0xE1A04000U, 0xE5900040U, 0xE5901000U}},
            {"TitleMode::isFinished", 0x0038F4B8U, {0xE92D4070U, 0xE1A04000U, 0xE2800018U, 0xEB03D841U}},
            {"CoursePauseMenu::mainMenu_vtable", 0x005BF678U, {0x0036AC68U, 0x0036AA54U, 0x0036AAF8U, 0x0036B160U}},
            {"CommonWindowA::setButtonDisabled", 0x00365DA8U, {0xE59FC060U, 0xE1A03001U, 0xE92D0030U, 0xE1A04002U}},
            {"CourseScene::execute_vtable", 0x005C5F9CU, {0x0045774CU, 0x003CF060U, 0x00496E38U, 0x00457850U}},
            {"PlayerObject::execute_vtable", 0x005AAE6CU, {0x001FF340U, 0x00263ADCU, 0x0027BCE8U, 0x0027B474U}},
        }},
    },
    // Japan Gold Edition, v0 (CTR-P-BMAJ, title 0004000000137D00)
    {
        Nsmb2BuildRegion::JapanGold,
        0x0004000000137D00ULL,
        "CTR-P-BMAJ",
        {0x00100000U, 0x0046A48CU, 0x0056B000U, 0x0006FBB8U, 0x005DB000U, 0x00029020U},
        0x00605000U, 0x000BFDD4U,
        {
            0x005993FCU, // RootTaskCalcVtableSlot
            0x00137618U, // RootTaskCalcOrigPc
            0x005CAF90U, // WipeMgrCalcVtableSlot
            0x00255370U, // WipeMgrCalcOrigPc
            0x00581F34U, // TitleMatchBeginSlot
            0x0024A82CU, // TitleMatchBeginOrigPc
            0x00581F3CU, // TitleMatchExecSlot
            0x0024A568U, // TitleMatchExecOrigPc
            0x00581E1CU, // TitleModeExecSlot
            0x0024A5A0U, // TitleModeExecOrigPc
            0x0038F428U, // TitleModeIsFinishedPc
            0x00580970U, // PlayerBodyCollideSlot
            0x0026233CU, // PlayerBodyCollideOrigPc
            0x00580994U, // PlayerAttackCollideSlot
            0x002730B4U, // PlayerAttackCollideOrigPc
            0x005809B8U, // PlayerBubbleCollideSlot
            0x0026233CU, // PlayerBubbleCollideOrigPc
            0x005BF678U, // CoursePauseMainBeginSlot
            0x0036ABD8U, // CoursePauseMainBeginOrigPc
            0x005C5FA0U, // CourseSceneExecVtableSlot
            0x003CEFD0U, // CourseSceneExecOrigPc
            0x005AAE6CU, // PlayerObjExecVtableSlot
            0x001FF330U, // PlayerObjExecOrigPc
            0x0061CC48U, // TitleModeSelectStateAddr
            0x0061CC68U, // TitleFileSelectStateAddr
            0x0061CC88U, // TitleOptionStateAddr
            0x0061CDA8U, // TitleCoinRushStateAddr
            0x0061CDC8U, // TitleEnterMatchStateAddr
            0x001C00BCU, // NetGameMgrCalcPc
            0x001BF720U, // NetGameMgrUpdateHidSyncPc
            0x001BF420U, // NetGameMgrIsNetActivePc
            0x001C5238U, // NetGameMgrIsClientPc
            0x001C5258U, // NetGameMgrIsState50Pc
            0x001BF528U, // NetGameMgrIsSyncReadyPc
            0x001C5228U, // NetGameMgrHasErrorPc
            0x001BF5ACU, // NetGameMgrDisconnectPc
            0x001BF514U, // NetGameMgrGetP1PacketPc
            0x001BF500U, // NetGameMgrGetP2PacketPc
            0x001C4E8CU, // NetGameDataPackLocalPc
            0x001C73BCU, // PadMgrUpdateSyncedPadsPc
            0x001C76B4U, // PadMgrUpdateSyncedTouchPc
            0x0041A7D8U, // PlayerInputUpdatePc
            0x0041A6DCU, // PlayerInputMapButtonsPc
            0x0044E3ECU, // PlayerMgrCreatePlayersPc
            0x0044DF70U, // PlayerMgrPlacePlayersPc
            0x0044DE00U, // PlayerMgrRegisterPc
            0x0044DE3CU, // PlayerMgrUnregisterPc
            0x00272238U, // PlayerObjOnPopBubblePc
            0x00272350U, // PlayerObjOnEnterBubblePc
            0x0042B3ECU, // ScCourseCreatePc
            0x0042A784U, // ScCourseCreateHudPc
            0x004AD7BCU, // GameInfoActiveCountPc
            0x00484108U, // SceneBasePreCreatePc
            0x004841B0U, // SceneBasePreDeletePc
            0x002B434CU, // CourseSelectEnterCoursePc
            0x00354BA0U, // BubbleIconExecutePc
            0x0024A56CU, // ScTitleMenuEnterMatchPc
            0x00362E04U, // TitleLayoutTickPc
            0x00485540U, // TitleLayoutStateIdFnPc
            0x00365D18U, // CommonWindowSetBtnDisabledPc
            0x00629F8CU, // TitleLayoutClosedStateId
            0x005F0030U, // NetGameMgrPtr
            0x005F0018U, // NetGameErrMgrPtr
            0x005F0000U, // NetGameFlagMgrPtr
            0x005F00B0U, // NetGameDataPtr
            0x005E7158U, // GameInfoPtr
            0x005EB530U, // PlayerMgrPtr
            0x005E75F0U, // PlayerInputMgrPtr
            0x005E7210U, // ScCoursePtr
            0x005ED2C0U, // WipeMgrTopPtr
            0x005ED2C4U, // WipeMgrBottomPtr
            0x005E74F0U, // CourseViewRectPtr
            0x005EF078U, // TitleModeLayoutPtr
            0x005E5778U, // WorldMapMgrPtr
            0x005EF998U, // SceneMgrStateAddr
            0x005E5F98U, // SyncBarrierByte
            0x005F3B38U, // ControllerMgrPtr
            0x005ED878U, // CommonWindowAPtr
            0x005E7048U, // AreaTaskPtr
            0x005EF4E8U, // StockIconPtr
            0x005ECF58U, // StageCameraPtr
            0x005E6EC8U, // EventMgrPtr
            0x005E8391U, // CameraSharedFlagAddr
            0x0069E7B0U, // SyncedPadP1Addr
            0x0069E7C4U, // SyncedPadP2Addr
            0x0069E7D8U, // SyncedTouchP1Addr
            0x0069E804U, // SyncedTouchP2Addr
        },
        {{
            {"RootTask::calc_vtable", 0x005993FCU, {0x00137618U, 0x0047B018U, 0x00137C48U, 0x00137EC0U}},
            {"RootTask::calc", 0x00137618U, {0xE92D5FF0U, 0xEBFF2D84U, 0xE3500000U, 0xE3A06001U}},
            {"WipeMgr::calc_vtable", 0x005CAF90U, {0x00255370U, 0x00255330U, 0x00000000U, 0x00000000U}},
            {"WipeMgr::calc", 0x00255370U, {0xE92D4070U, 0xE1A05000U, 0xE3A04000U, 0xE3540002U}},
            {"dNetGameMgr::calc", 0x001C00BCU, {0xE92D4FF0U, 0xE1A04000U, 0xE24DD01CU, 0xE59F05F4U}},
            {"dNetGameMgr::updateHidSync", 0x001BF720U, {0xE92D4FF0U, 0xE1A05000U, 0xE24DD024U, 0xE5D00050U}},
            {"dNetGameMgr::isNetActive", 0x001BF420U, {0xE59F0004U, 0xE5900000U, 0xEA0B5ACAU, 0x005F0030U}},
            {"dNetGameMgr::isClient", 0x001C5238U, {0xE59F0014U, 0xE92D4010U, 0xE5900000U, 0xE1D001D5U}},
            {"dNetGameMgr::isState50", 0x001C5258U, {0xE59F0004U, 0xE5900000U, 0xEA0B43D4U, 0x005F0030U}},
            {"dNetGameMgr::isSyncReady", 0x001BF528U, {0xE59F0004U, 0xE5900000U, 0xEA0B5AD3U, 0x005F0030U}},
            {"dNetGameMgr::hasError", 0x001C5228U, {0xE59F0004U, 0xE5900000U, 0xEA0B4452U, 0x005F0018U}},
            {"dNetGameMgr::requestDisconnect", 0x001BF5ACU, {0xE1A02000U, 0xE59F0044U, 0xE92D4070U, 0xE1A06001U}},
            {"dNetGameMgr::getP1Packet", 0x001BF514U, {0xE59F0008U, 0xE3A01000U, 0xE5900000U, 0xEA00163BU}},
            {"dNetGameMgr::getP2Packet", 0x001BF500U, {0xE59F0008U, 0xE3A01001U, 0xE5900000U, 0xEA001640U}},
            {"dNetGameData::packLocalPacket", 0x001C4E8CU, {0xE28000D8U, 0xE1A00000U, 0xE92D47F0U, 0xE1A04000U}},
            {"PadMgr::updateSyncedPads", 0x001C73BCU, {0xE92D4FF0U, 0xE24DD00CU, 0xE3A01000U, 0xE59F02C8U}},
            {"PadMgr::updateSyncedTouch", 0x001C76B4U, {0xE92D43F0U, 0xE24DD00CU, 0xE1A04000U, 0xE1A05001U}},
            {"PlayerInputMgr::updatePlayer", 0x0041A7D8U, {0xE92D5FF0U, 0xE1A05000U, 0xE1A08001U, 0xE1A07002U}},
            {"PlayerInputMgr::mapButtons", 0x0041A6DCU, {0xE59F0094U, 0xE92D4070U, 0xE1A05001U, 0xE3A04000U}},
            {"PlayerMgr::createPlayers", 0x0044E3ECU, {0xE92D47F0U, 0xE1A05001U, 0xE3A01000U, 0xE24DD040U}},
            {"PlayerMgr::placePlayers", 0x0044DF70U, {0xE92D40F0U, 0xE1A05000U, 0xE1A06001U, 0xE59F02A4U}},
            {"PlayerMgr::registerPlayer", 0x0044DE00U, {0xE3510002U, 0xE2803040U, 0x30833101U, 0xE5832000U}},
            {"PlayerMgr::unregisterPlayer", 0x0044DE3CU, {0xE3510002U, 0xE2802040U, 0x30822101U, 0xE3A03000U}},
            {"PlayerObject::onPopBubble", 0x00272238U, {0xE92D4070U, 0xE1A04000U, 0xE5900188U, 0xE59F60DCU}},
            {"PlayerObject::onEnterBubble", 0x00272350U, {0xE92D47F0U, 0xE1A04000U, 0xE2800A01U, 0xE5D001F1U}},
            {"ScCourse::create", 0x0042B3ECU, {0xE92D43F8U, 0xE1A04000U, 0xE59F5284U, 0xE5850000U}},
            {"ScCourse::createHud", 0x0042A784U, {0xE92D41F0U, 0xE1A04000U, 0xE280005CU, 0xEB020C09U}},
            {"GameInfo::getActivePlayerCount", 0x004AD7BCU, {0xE1A03000U, 0xE3A00000U, 0xE1A01000U, 0xE3510002U}},
            {"SceneBase::preCreate", 0x00484108U, {0xE92D4070U, 0xE1A04000U, 0xEBFF4DBAU, 0xE3500000U}},
        }},
        {{
            {"SceneBase::preDelete", 0x004841B0U, {0xE92D4010U, 0xE1A04000U, 0xEBFF4D95U, 0xE3500000U}},
            {"CourseSelectEnterCourse", 0x002B434CU, {0xE92D41F0U, 0xE24DD008U, 0xE59F8184U, 0xE5984000U}},
            {"BubbleIcon_00::execute", 0x00354BA0U, {0xE92D4070U, 0xE1A04000U, 0xE3A05000U, 0xEBF9AA1BU}},
            {"ScTitleMenu::enterMatching", 0x0024A56CU, {0xE52DE004U, 0xE24DD00CU, 0xE1A03000U, 0xE1A02000U}},
            {"ScTitleMenu::enterMatching_table", 0x00581F34U, {0x0024A82CU, 0x00000000U, 0x0024A568U, 0x00000000U}},
            {"ScTitleMenu::enterMatching_begin", 0x0024A82CU, {0xE59F0018U, 0xE3A01001U, 0xE5900000U, 0xE2800A01U}},
            {"TitleModeLayout::tickOutAnim", 0x00362E04U, {0xE92D4070U, 0xE1A04000U, 0xE2800B01U, 0xE280001CU}},
            {"StateMgr::getCurrentStateId", 0x00485540U, {0xE5901008U, 0xE3510000U, 0x0A000003U, 0xE5910000U}},
            {"PlayerBodyAP_cb", 0x00580970U, {0x0026233CU, 0x00000000U, 0x41000000U, 0x40C00000U}},
            {"PlayerAtkAP_cb", 0x00580994U, {0x002730B4U, 0x00000000U, 0x00000000U, 0x41A80000U}},
            {"PlayerBubAP_cb", 0x005809B8U, {0x0026233CU, 0x00000001U, 0x00000002U, 0x00000002U}},
            {"PlayerObject::onCollide", 0x0026233CU, {0xE92D41F0U, 0xE1A06000U, 0xE1A04001U, 0xE5D1002DU}},
            {"PlayerObject::onAttackCollide", 0x002730B4U, {0xE92D4070U, 0xE1A05001U, 0xE5D0102EU, 0xE590400CU}},
            {"ScTitleMenu::titleModeSelect_table", 0x00581E14U, {0x0024A854U, 0x00000000U, 0x0024A5A0U, 0x00000000U}},
            {"ScTitleMenu::titleModeSelect_exec", 0x0024A5A0U, {0xE92D4070U, 0xE1A04000U, 0xE5900040U, 0xE5901000U}},
            {"TitleMode::isFinished", 0x0038F428U, {0xE92D4070U, 0xE1A04000U, 0xE2800018U, 0xEB03D841U}},
            {"CoursePauseMenu::mainMenu_vtable", 0x005BF678U, {0x0036ABD8U, 0x0036A9C4U, 0x0036AA68U, 0x0036B0D0U}},
            {"CommonWindowA::setButtonDisabled", 0x00365D18U, {0xE59FC060U, 0xE1A03001U, 0xE92D0030U, 0xE1A04002U}},
            {"CourseScene::execute_vtable", 0x005C5F9CU, {0x004576BCU, 0x003CEFD0U, 0x00496DA8U, 0x004577C0U}},
            {"PlayerObject::execute_vtable", 0x005AAE6CU, {0x001FF330U, 0x00263ACCU, 0x0027BCD8U, 0x0027B464U}},
        }},
    },
    // Korea Gold Edition, v0 (CTR-P-BMAK, title 0004000000143300)
    {
        Nsmb2BuildRegion::KoreaGold,
        0x0004000000143300ULL,
        "CTR-P-BMAK",
        {0x00100000U, 0x0046AADCU, 0x0056B000U, 0x0006FBB8U, 0x005DB000U, 0x00029020U},
        0x00605000U, 0x000BFDD4U,
        {
            0x005993FCU, // RootTaskCalcVtableSlot
            0x0013762CU, // RootTaskCalcOrigPc
            0x005CAF90U, // WipeMgrCalcVtableSlot
            0x002554C0U, // WipeMgrCalcOrigPc
            0x00581F28U, // TitleMatchBeginSlot
            0x0024A97CU, // TitleMatchBeginOrigPc
            0x00581F30U, // TitleMatchExecSlot
            0x0024A6B8U, // TitleMatchExecOrigPc
            0x00581E10U, // TitleModeExecSlot
            0x0024A6F0U, // TitleModeExecOrigPc
            0x0038FA64U, // TitleModeIsFinishedPc
            0x00580964U, // PlayerBodyCollideSlot
            0x0026248CU, // PlayerBodyCollideOrigPc
            0x00580988U, // PlayerAttackCollideSlot
            0x00273204U, // PlayerAttackCollideOrigPc
            0x005809ACU, // PlayerBubbleCollideSlot
            0x0026248CU, // PlayerBubbleCollideOrigPc
            0x005BF678U, // CoursePauseMainBeginSlot
            0x0036AF48U, // CoursePauseMainBeginOrigPc
            0x005C5FA0U, // CourseSceneExecVtableSlot
            0x003CF60CU, // CourseSceneExecOrigPc
            0x005AAE6CU, // PlayerObjExecVtableSlot
            0x001FF480U, // PlayerObjExecOrigPc
            0x0061CC48U, // TitleModeSelectStateAddr
            0x0061CC68U, // TitleFileSelectStateAddr
            0x0061CC88U, // TitleOptionStateAddr
            0x0061CDA8U, // TitleCoinRushStateAddr
            0x0061CDC8U, // TitleEnterMatchStateAddr
            0x001C020CU, // NetGameMgrCalcPc
            0x001BF870U, // NetGameMgrUpdateHidSyncPc
            0x001BF570U, // NetGameMgrIsNetActivePc
            0x001C5388U, // NetGameMgrIsClientPc
            0x001C53A8U, // NetGameMgrIsState50Pc
            0x001BF678U, // NetGameMgrIsSyncReadyPc
            0x001C5378U, // NetGameMgrHasErrorPc
            0x001BF6FCU, // NetGameMgrDisconnectPc
            0x001BF664U, // NetGameMgrGetP1PacketPc
            0x001BF650U, // NetGameMgrGetP2PacketPc
            0x001C4FDCU, // NetGameDataPackLocalPc
            0x001C750CU, // PadMgrUpdateSyncedPadsPc
            0x001C7804U, // PadMgrUpdateSyncedTouchPc
            0x0041AE18U, // PlayerInputUpdatePc
            0x0041AD1CU, // PlayerInputMapButtonsPc
            0x0044EA2CU, // PlayerMgrCreatePlayersPc
            0x0044E5B0U, // PlayerMgrPlacePlayersPc
            0x0044E440U, // PlayerMgrRegisterPc
            0x0044E47CU, // PlayerMgrUnregisterPc
            0x00272388U, // PlayerObjOnPopBubblePc
            0x002724A0U, // PlayerObjOnEnterBubblePc
            0x0042BA2CU, // ScCourseCreatePc
            0x0042ADC4U, // ScCourseCreateHudPc
            0x004ADDF4U, // GameInfoActiveCountPc
            0x00484740U, // SceneBasePreCreatePc
            0x004847E8U, // SceneBasePreDeletePc
            0x002B449CU, // CourseSelectEnterCoursePc
            0x00354D58U, // BubbleIconExecutePc
            0x0024A6BCU, // ScTitleMenuEnterMatchPc
            0x00363088U, // TitleLayoutTickPc
            0x00485B78U, // TitleLayoutStateIdFnPc
            0x00365FACU, // CommonWindowSetBtnDisabledPc
            0x00629F8CU, // TitleLayoutClosedStateId
            0x005F0030U, // NetGameMgrPtr
            0x005F0018U, // NetGameErrMgrPtr
            0x005F0000U, // NetGameFlagMgrPtr
            0x005F00B0U, // NetGameDataPtr
            0x005E7158U, // GameInfoPtr
            0x005EB530U, // PlayerMgrPtr
            0x005E75F0U, // PlayerInputMgrPtr
            0x005E7210U, // ScCoursePtr
            0x005ED2C0U, // WipeMgrTopPtr
            0x005ED2C4U, // WipeMgrBottomPtr
            0x005E74F0U, // CourseViewRectPtr
            0x005EF078U, // TitleModeLayoutPtr
            0x005E5778U, // WorldMapMgrPtr
            0x005EF998U, // SceneMgrStateAddr
            0x005E5F98U, // SyncBarrierByte
            0x005F3B38U, // ControllerMgrPtr
            0x005ED878U, // CommonWindowAPtr
            0x005E7048U, // AreaTaskPtr
            0x005EF4E8U, // StockIconPtr
            0x005ECF58U, // StageCameraPtr
            0x005E6EC8U, // EventMgrPtr
            0x005E8391U, // CameraSharedFlagAddr
            0x0069E7B0U, // SyncedPadP1Addr
            0x0069E7C4U, // SyncedPadP2Addr
            0x0069E7D8U, // SyncedTouchP1Addr
            0x0069E804U, // SyncedTouchP2Addr
        },
        {{
            {"RootTask::calc_vtable", 0x005993FCU, {0x0013762CU, 0x0047B650U, 0x00137C5CU, 0x00137ED4U}},
            {"RootTask::calc", 0x0013762CU, {0xE92D5FF0U, 0xEBFF2D7FU, 0xE3500000U, 0xE3A06001U}},
            {"WipeMgr::calc_vtable", 0x005CAF90U, {0x002554C0U, 0x00255480U, 0x00000000U, 0x00000000U}},
            {"WipeMgr::calc", 0x002554C0U, {0xE92D4070U, 0xE1A05000U, 0xE3A04000U, 0xE3540002U}},
            {"dNetGameMgr::calc", 0x001C020CU, {0xE92D4FF0U, 0xE1A04000U, 0xE24DD01CU, 0xE59F05F4U}},
            {"dNetGameMgr::updateHidSync", 0x001BF870U, {0xE92D4FF0U, 0xE1A05000U, 0xE24DD024U, 0xE5D00050U}},
            {"dNetGameMgr::isNetActive", 0x001BF570U, {0xE59F0004U, 0xE5900000U, 0xEA0B5C04U, 0x005F0030U}},
            {"dNetGameMgr::isClient", 0x001C5388U, {0xE59F0014U, 0xE92D4010U, 0xE5900000U, 0xE1D001D5U}},
            {"dNetGameMgr::isState50", 0x001C53A8U, {0xE59F0004U, 0xE5900000U, 0xEA0B450EU, 0x005F0030U}},
            {"dNetGameMgr::isSyncReady", 0x001BF678U, {0xE59F0004U, 0xE5900000U, 0xEA0B5C0DU, 0x005F0030U}},
            {"dNetGameMgr::hasError", 0x001C5378U, {0xE59F0004U, 0xE5900000U, 0xEA0B458CU, 0x005F0018U}},
            {"dNetGameMgr::requestDisconnect", 0x001BF6FCU, {0xE1A02000U, 0xE59F0044U, 0xE92D4070U, 0xE1A06001U}},
            {"dNetGameMgr::getP1Packet", 0x001BF664U, {0xE59F0008U, 0xE3A01000U, 0xE5900000U, 0xEA00163BU}},
            {"dNetGameMgr::getP2Packet", 0x001BF650U, {0xE59F0008U, 0xE3A01001U, 0xE5900000U, 0xEA001640U}},
            {"dNetGameData::packLocalPacket", 0x001C4FDCU, {0xE28000D8U, 0xE1A00000U, 0xE92D47F0U, 0xE1A04000U}},
            {"PadMgr::updateSyncedPads", 0x001C750CU, {0xE92D4FF0U, 0xE24DD00CU, 0xE3A01000U, 0xE59F02C8U}},
            {"PadMgr::updateSyncedTouch", 0x001C7804U, {0xE92D43F0U, 0xE24DD00CU, 0xE1A04000U, 0xE1A05001U}},
            {"PlayerInputMgr::updatePlayer", 0x0041AE18U, {0xE92D5FF0U, 0xE1A05000U, 0xE1A08001U, 0xE1A07002U}},
            {"PlayerInputMgr::mapButtons", 0x0041AD1CU, {0xE59F0094U, 0xE92D4070U, 0xE1A05001U, 0xE3A04000U}},
            {"PlayerMgr::createPlayers", 0x0044EA2CU, {0xE92D47F0U, 0xE1A05001U, 0xE3A01000U, 0xE24DD040U}},
            {"PlayerMgr::placePlayers", 0x0044E5B0U, {0xE92D40F0U, 0xE1A05000U, 0xE1A06001U, 0xE59F02A4U}},
            {"PlayerMgr::registerPlayer", 0x0044E440U, {0xE3510002U, 0xE2803040U, 0x30833101U, 0xE5832000U}},
            {"PlayerMgr::unregisterPlayer", 0x0044E47CU, {0xE3510002U, 0xE2802040U, 0x30822101U, 0xE3A03000U}},
            {"PlayerObject::onPopBubble", 0x00272388U, {0xE92D4070U, 0xE1A04000U, 0xE5900188U, 0xE59F60DCU}},
            {"PlayerObject::onEnterBubble", 0x002724A0U, {0xE92D47F0U, 0xE1A04000U, 0xE2800A01U, 0xE5D001F1U}},
            {"ScCourse::create", 0x0042BA2CU, {0xE92D43F8U, 0xE1A04000U, 0xE59F5284U, 0xE5850000U}},
            {"ScCourse::createHud", 0x0042ADC4U, {0xE92D41F0U, 0xE1A04000U, 0xE280005CU, 0xEB020C07U}},
            {"GameInfo::getActivePlayerCount", 0x004ADDF4U, {0xE1A03000U, 0xE3A00000U, 0xE1A01000U, 0xE3510002U}},
            {"SceneBase::preCreate", 0x00484740U, {0xE92D4070U, 0xE1A04000U, 0xEBFF4DBCU, 0xE3500000U}},
        }},
        {{
            {"SceneBase::preDelete", 0x004847E8U, {0xE92D4010U, 0xE1A04000U, 0xEBFF4D97U, 0xE3500000U}},
            {"CourseSelectEnterCourse", 0x002B449CU, {0xE92D41F0U, 0xE24DD008U, 0xE59F8184U, 0xE5984000U}},
            {"BubbleIcon_00::execute", 0x00354D58U, {0xE92D4070U, 0xE1A04000U, 0xE3A05000U, 0xEBF9AA01U}},
            {"ScTitleMenu::enterMatching", 0x0024A6BCU, {0xE52DE004U, 0xE24DD00CU, 0xE1A03000U, 0xE1A02000U}},
            {"ScTitleMenu::enterMatching_table", 0x00581F28U, {0x0024A97CU, 0x00000000U, 0x0024A6B8U, 0x00000000U}},
            {"ScTitleMenu::enterMatching_begin", 0x0024A97CU, {0xE59F0018U, 0xE3A01001U, 0xE5900000U, 0xE2800A01U}},
            {"TitleModeLayout::tickOutAnim", 0x00363088U, {0xE92D4070U, 0xE1A04000U, 0xE2800B01U, 0xE280001CU}},
            {"StateMgr::getCurrentStateId", 0x00485B78U, {0xE5901008U, 0xE3510000U, 0x0A000003U, 0xE5910000U}},
            {"PlayerBodyAP_cb", 0x00580964U, {0x0026248CU, 0x00000000U, 0x41000000U, 0x40C00000U}},
            {"PlayerAtkAP_cb", 0x00580988U, {0x00273204U, 0x00000000U, 0x00000000U, 0x41A80000U}},
            {"PlayerBubAP_cb", 0x005809ACU, {0x0026248CU, 0x00000001U, 0x00000002U, 0x00000002U}},
            {"PlayerObject::onCollide", 0x0026248CU, {0xE92D41F0U, 0xE1A06000U, 0xE1A04001U, 0xE5D1002DU}},
            {"PlayerObject::onAttackCollide", 0x00273204U, {0xE92D4070U, 0xE1A05001U, 0xE5D0102EU, 0xE590400CU}},
            {"ScTitleMenu::titleModeSelect_table", 0x00581E08U, {0x0024A9A4U, 0x00000000U, 0x0024A6F0U, 0x00000000U}},
            {"ScTitleMenu::titleModeSelect_exec", 0x0024A6F0U, {0xE92D4070U, 0xE1A04000U, 0xE5900040U, 0xE5901000U}},
            {"TitleMode::isFinished", 0x0038FA64U, {0xE92D4070U, 0xE1A04000U, 0xE2800018U, 0xEB03D840U}},
            {"CoursePauseMenu::mainMenu_vtable", 0x005BF678U, {0x0036AF48U, 0x0036AD34U, 0x0036ADD8U, 0x0036B440U}},
            {"CommonWindowA::setButtonDisabled", 0x00365FACU, {0xE59FC060U, 0xE1A03001U, 0xE92D0030U, 0xE1A04002U}},
            {"CourseScene::execute_vtable", 0x005C5F9CU, {0x00457CFCU, 0x003CF60CU, 0x004973E0U, 0x00457E00U}},
            {"PlayerObject::execute_vtable", 0x005AAE6CU, {0x001FF480U, 0x00263C1CU, 0x0027BE28U, 0x0027B5B4U}},
        }},
    },
    // Taiwan Gold Edition, v0 (CTR-P-BMAW, title 0004000000143400)
    {
        Nsmb2BuildRegion::TaiwanGold,
        0x0004000000143400ULL,
        "CTR-P-BMAW",
        {0x00100000U, 0x0046AC44U, 0x0056B000U, 0x0006FBB8U, 0x005DB000U, 0x00029020U},
        0x00605000U, 0x000BFDD4U,
        {
            0x005993FCU, // RootTaskCalcVtableSlot
            0x00137664U, // RootTaskCalcOrigPc
            0x005CAF90U, // WipeMgrCalcVtableSlot
            0x002554F0U, // WipeMgrCalcOrigPc
            0x00581F28U, // TitleMatchBeginSlot
            0x0024A9ACU, // TitleMatchBeginOrigPc
            0x00581F30U, // TitleMatchExecSlot
            0x0024A6E8U, // TitleMatchExecOrigPc
            0x00581E10U, // TitleModeExecSlot
            0x0024A720U, // TitleModeExecOrigPc
            0x0038FA94U, // TitleModeIsFinishedPc
            0x00580964U, // PlayerBodyCollideSlot
            0x002624BCU, // PlayerBodyCollideOrigPc
            0x00580988U, // PlayerAttackCollideSlot
            0x00273234U, // PlayerAttackCollideOrigPc
            0x005809ACU, // PlayerBubbleCollideSlot
            0x002624BCU, // PlayerBubbleCollideOrigPc
            0x005BF678U, // CoursePauseMainBeginSlot
            0x0036AF78U, // CoursePauseMainBeginOrigPc
            0x005C5FA0U, // CourseSceneExecVtableSlot
            0x003CF63CU, // CourseSceneExecOrigPc
            0x005AAE6CU, // PlayerObjExecVtableSlot
            0x001FF4B4U, // PlayerObjExecOrigPc
            0x0061CC48U, // TitleModeSelectStateAddr
            0x0061CC68U, // TitleFileSelectStateAddr
            0x0061CC88U, // TitleOptionStateAddr
            0x0061CDA8U, // TitleCoinRushStateAddr
            0x0061CDC8U, // TitleEnterMatchStateAddr
            0x001C0240U, // NetGameMgrCalcPc
            0x001BF8A4U, // NetGameMgrUpdateHidSyncPc
            0x001BF5A4U, // NetGameMgrIsNetActivePc
            0x001C53BCU, // NetGameMgrIsClientPc
            0x001C53DCU, // NetGameMgrIsState50Pc
            0x001BF6ACU, // NetGameMgrIsSyncReadyPc
            0x001C53ACU, // NetGameMgrHasErrorPc
            0x001BF730U, // NetGameMgrDisconnectPc
            0x001BF698U, // NetGameMgrGetP1PacketPc
            0x001BF684U, // NetGameMgrGetP2PacketPc
            0x001C5010U, // NetGameDataPackLocalPc
            0x001C7540U, // PadMgrUpdateSyncedPadsPc
            0x001C7838U, // PadMgrUpdateSyncedTouchPc
            0x0041AE48U, // PlayerInputUpdatePc
            0x0041AD4CU, // PlayerInputMapButtonsPc
            0x0044EA5CU, // PlayerMgrCreatePlayersPc
            0x0044E5E0U, // PlayerMgrPlacePlayersPc
            0x0044E470U, // PlayerMgrRegisterPc
            0x0044E4ACU, // PlayerMgrUnregisterPc
            0x002723B8U, // PlayerObjOnPopBubblePc
            0x002724D0U, // PlayerObjOnEnterBubblePc
            0x0042BA5CU, // ScCourseCreatePc
            0x0042ADF4U, // ScCourseCreateHudPc
            0x004ADF44U, // GameInfoActiveCountPc
            0x00484890U, // SceneBasePreCreatePc
            0x00484938U, // SceneBasePreDeletePc
            0x002B44CCU, // CourseSelectEnterCoursePc
            0x00354D8CU, // BubbleIconExecutePc
            0x0024A6ECU, // ScTitleMenuEnterMatchPc
            0x003630B8U, // TitleLayoutTickPc
            0x00485CC8U, // TitleLayoutStateIdFnPc
            0x00365FDCU, // CommonWindowSetBtnDisabledPc
            0x00629F8CU, // TitleLayoutClosedStateId
            0x005F0030U, // NetGameMgrPtr
            0x005F0018U, // NetGameErrMgrPtr
            0x005F0000U, // NetGameFlagMgrPtr
            0x005F00B0U, // NetGameDataPtr
            0x005E7158U, // GameInfoPtr
            0x005EB530U, // PlayerMgrPtr
            0x005E75F0U, // PlayerInputMgrPtr
            0x005E7210U, // ScCoursePtr
            0x005ED2C0U, // WipeMgrTopPtr
            0x005ED2C4U, // WipeMgrBottomPtr
            0x005E74F0U, // CourseViewRectPtr
            0x005EF078U, // TitleModeLayoutPtr
            0x005E5778U, // WorldMapMgrPtr
            0x005EF998U, // SceneMgrStateAddr
            0x005E5F98U, // SyncBarrierByte
            0x005F3B38U, // ControllerMgrPtr
            0x005ED878U, // CommonWindowAPtr
            0x005E7048U, // AreaTaskPtr
            0x005EF4E8U, // StockIconPtr
            0x005ECF58U, // StageCameraPtr
            0x005E6EC8U, // EventMgrPtr
            0x005E8391U, // CameraSharedFlagAddr
            0x0069E7B0U, // SyncedPadP1Addr
            0x0069E7C4U, // SyncedPadP2Addr
            0x0069E7D8U, // SyncedTouchP1Addr
            0x0069E804U, // SyncedTouchP2Addr
        },
        {{
            {"RootTask::calc_vtable", 0x005993FCU, {0x00137664U, 0x0047B7A0U, 0x00137C94U, 0x00137F0CU}},
            {"RootTask::calc", 0x00137664U, {0xE92D5FF0U, 0xEBFF2D71U, 0xE3500000U, 0xE3A06001U}},
            {"WipeMgr::calc_vtable", 0x005CAF90U, {0x002554F0U, 0x002554B0U, 0x00000000U, 0x00000000U}},
            {"WipeMgr::calc", 0x002554F0U, {0xE92D4070U, 0xE1A05000U, 0xE3A04000U, 0xE3540002U}},
            {"dNetGameMgr::calc", 0x001C0240U, {0xE92D4FF0U, 0xE1A04000U, 0xE24DD01CU, 0xE59F05F4U}},
            {"dNetGameMgr::updateHidSync", 0x001BF8A4U, {0xE92D4FF0U, 0xE1A05000U, 0xE24DD024U, 0xE5D00050U}},
            {"dNetGameMgr::isNetActive", 0x001BF5A4U, {0xE59F0004U, 0xE5900000U, 0xEA0B5C4BU, 0x005F0030U}},
            {"dNetGameMgr::isClient", 0x001C53BCU, {0xE59F0014U, 0xE92D4010U, 0xE5900000U, 0xE1D001D5U}},
            {"dNetGameMgr::isState50", 0x001C53DCU, {0xE59F0004U, 0xE5900000U, 0xEA0B4555U, 0x005F0030U}},
            {"dNetGameMgr::isSyncReady", 0x001BF6ACU, {0xE59F0004U, 0xE5900000U, 0xEA0B5C54U, 0x005F0030U}},
            {"dNetGameMgr::hasError", 0x001C53ACU, {0xE59F0004U, 0xE5900000U, 0xEA0B45D3U, 0x005F0018U}},
            {"dNetGameMgr::requestDisconnect", 0x001BF730U, {0xE1A02000U, 0xE59F0044U, 0xE92D4070U, 0xE1A06001U}},
            {"dNetGameMgr::getP1Packet", 0x001BF698U, {0xE59F0008U, 0xE3A01000U, 0xE5900000U, 0xEA00163BU}},
            {"dNetGameMgr::getP2Packet", 0x001BF684U, {0xE59F0008U, 0xE3A01001U, 0xE5900000U, 0xEA001640U}},
            {"dNetGameData::packLocalPacket", 0x001C5010U, {0xE28000D8U, 0xE1A00000U, 0xE92D47F0U, 0xE1A04000U}},
            {"PadMgr::updateSyncedPads", 0x001C7540U, {0xE92D4FF0U, 0xE24DD00CU, 0xE3A01000U, 0xE59F02C8U}},
            {"PadMgr::updateSyncedTouch", 0x001C7838U, {0xE92D43F0U, 0xE24DD00CU, 0xE1A04000U, 0xE1A05001U}},
            {"PlayerInputMgr::updatePlayer", 0x0041AE48U, {0xE92D5FF0U, 0xE1A05000U, 0xE1A08001U, 0xE1A07002U}},
            {"PlayerInputMgr::mapButtons", 0x0041AD4CU, {0xE59F0094U, 0xE92D4070U, 0xE1A05001U, 0xE3A04000U}},
            {"PlayerMgr::createPlayers", 0x0044EA5CU, {0xE92D47F0U, 0xE1A05001U, 0xE3A01000U, 0xE24DD040U}},
            {"PlayerMgr::placePlayers", 0x0044E5E0U, {0xE92D40F0U, 0xE1A05000U, 0xE1A06001U, 0xE59F02A4U}},
            {"PlayerMgr::registerPlayer", 0x0044E470U, {0xE3510002U, 0xE2803040U, 0x30833101U, 0xE5832000U}},
            {"PlayerMgr::unregisterPlayer", 0x0044E4ACU, {0xE3510002U, 0xE2802040U, 0x30822101U, 0xE3A03000U}},
            {"PlayerObject::onPopBubble", 0x002723B8U, {0xE92D4070U, 0xE1A04000U, 0xE5900188U, 0xE59F60DCU}},
            {"PlayerObject::onEnterBubble", 0x002724D0U, {0xE92D47F0U, 0xE1A04000U, 0xE2800A01U, 0xE5D001F1U}},
            {"ScCourse::create", 0x0042BA5CU, {0xE92D43F8U, 0xE1A04000U, 0xE59F5284U, 0xE5850000U}},
            {"ScCourse::createHud", 0x0042ADF4U, {0xE92D41F0U, 0xE1A04000U, 0xE280005CU, 0xEB020C4FU}},
            {"GameInfo::getActivePlayerCount", 0x004ADF44U, {0xE1A03000U, 0xE3A00000U, 0xE1A01000U, 0xE3510002U}},
            {"SceneBase::preCreate", 0x00484890U, {0xE92D4070U, 0xE1A04000U, 0xEBFF4D74U, 0xE3500000U}},
        }},
        {{
            {"SceneBase::preDelete", 0x00484938U, {0xE92D4010U, 0xE1A04000U, 0xEBFF4D4FU, 0xE3500000U}},
            {"CourseSelectEnterCourse", 0x002B44CCU, {0xE92D41F0U, 0xE24DD008U, 0xE59F8184U, 0xE5984000U}},
            {"BubbleIcon_00::execute", 0x00354D8CU, {0xE92D4070U, 0xE1A04000U, 0xE3A05000U, 0xEBF9AA01U}},
            {"ScTitleMenu::enterMatching", 0x0024A6ECU, {0xE52DE004U, 0xE24DD00CU, 0xE1A03000U, 0xE1A02000U}},
            {"ScTitleMenu::enterMatching_table", 0x00581F28U, {0x0024A9ACU, 0x00000000U, 0x0024A6E8U, 0x00000000U}},
            {"ScTitleMenu::enterMatching_begin", 0x0024A9ACU, {0xE59F0018U, 0xE3A01001U, 0xE5900000U, 0xE2800A01U}},
            {"TitleModeLayout::tickOutAnim", 0x003630B8U, {0xE92D4070U, 0xE1A04000U, 0xE2800B01U, 0xE280001CU}},
            {"StateMgr::getCurrentStateId", 0x00485CC8U, {0xE5901008U, 0xE3510000U, 0x0A000003U, 0xE5910000U}},
            {"PlayerBodyAP_cb", 0x00580964U, {0x002624BCU, 0x00000000U, 0x41000000U, 0x40C00000U}},
            {"PlayerAtkAP_cb", 0x00580988U, {0x00273234U, 0x00000000U, 0x00000000U, 0x41A80000U}},
            {"PlayerBubAP_cb", 0x005809ACU, {0x002624BCU, 0x00000001U, 0x00000002U, 0x00000002U}},
            {"PlayerObject::onCollide", 0x002624BCU, {0xE92D41F0U, 0xE1A06000U, 0xE1A04001U, 0xE5D1002DU}},
            {"PlayerObject::onAttackCollide", 0x00273234U, {0xE92D4070U, 0xE1A05001U, 0xE5D0102EU, 0xE590400CU}},
            {"ScTitleMenu::titleModeSelect_table", 0x00581E08U, {0x0024A9D4U, 0x00000000U, 0x0024A720U, 0x00000000U}},
            {"ScTitleMenu::titleModeSelect_exec", 0x0024A720U, {0xE92D4070U, 0xE1A04000U, 0xE5900040U, 0xE5901000U}},
            {"TitleMode::isFinished", 0x0038FA94U, {0xE92D4070U, 0xE1A04000U, 0xE2800018U, 0xEB03D888U}},
            {"CoursePauseMenu::mainMenu_vtable", 0x005BF678U, {0x0036AF78U, 0x0036AD64U, 0x0036AE08U, 0x0036B470U}},
            {"CommonWindowA::setButtonDisabled", 0x00365FDCU, {0xE59FC060U, 0xE1A03001U, 0xE92D0030U, 0xE1A04002U}},
            {"CourseScene::execute_vtable", 0x005C5F9CU, {0x00457D2CU, 0x003CF63CU, 0x00497530U, 0x00457E30U}},
            {"PlayerObject::execute_vtable", 0x005AAE6CU, {0x001FF4B4U, 0x00263C4CU, 0x0027BE58U, 0x0027B5E4U}},
        }},
    },
}};

// Convenience aliases for Europe v0 (kNsmb2CoopBuilds[0]).
inline constexpr const Nsmb2CoopAddresses& kEurV0CoopAddresses = kNsmb2CoopBuilds[0].Addresses;
inline constexpr const std::array<OpcodeSig4, kNsmb2CoopCoreSignatureCount>& kEurV0CoopSignatures =
    kNsmb2CoopBuilds[0].CoreSignatures;
inline constexpr const std::array<OpcodeSig4, kNsmb2CoopExtraSignatureCount>& kEurV0CoopExtraSignatures =
    kNsmb2CoopBuilds[0].ExtraSignatures;

// Fail-closed lookup by region or title ID (returns nullptr for Unknown).
[[nodiscard]] constexpr const Nsmb2CoopBuild* FindNsmb2CoopBuild(Nsmb2BuildRegion region) noexcept {
    if (region == Nsmb2BuildRegion::Unknown) {
        return nullptr;
    }
    for (const auto& build : kNsmb2CoopBuilds) {
        if (build.Region == region) {
            return &build;
        }
    }
    return nullptr;
}

[[nodiscard]] constexpr const Nsmb2CoopBuild* FindNsmb2CoopBuildByTitleId(uint64_t titleId) noexcept {
    for (const auto& build : kNsmb2CoopBuilds) {
        if (build.TitleId == titleId) {
            return &build;
        }
    }
    return nullptr;
}

enum class CoopSigProbe : uint8_t {
    Unreadable = 0,
    Mismatch   = 1,
    Matched    = 2,
};

struct CoopBuildProbeOutcome {
    CoopSigProbe Status = CoopSigProbe::Unreadable;
    const Nsmb2CoopBuild* Build = nullptr;
};

[[nodiscard]] constexpr bool IsEurV0ImmutableAddr(uint32_t addr) noexcept {
    return kNsmb2CoopBuilds[0].IsImmutableAddress(addr, 16U);
}

template <typename Memory>
[[nodiscard]] inline bool VerifyOpcodeSig4(const Memory& mem, const OpcodeSig4& sig) noexcept {
    for (size_t i = 0U; i < sig.Words.size(); ++i) {
        uint32_t actual = 0U;
        if (!mem.Read32(sig.Addr + static_cast<uint32_t>(i * 4U), &actual) ||
            actual != sig.Words[i]) {
            return false;
        }
    }
    return true;
}

template <typename Memory>
[[nodiscard]] inline bool VerifyAllCoopSignaturesForBuild(
    const Memory& mem, const Nsmb2CoopBuild& build) noexcept {
    for (const auto& sig : build.CoreSignatures) {
        if (!VerifyOpcodeSig4(mem, sig)) {
            return false;
        }
    }
    for (const auto& sig : build.ExtraSignatures) {
        if (!VerifyOpcodeSig4(mem, sig)) {
            return false;
        }
    }
    return true;
}

template <typename Memory>
[[nodiscard]] inline bool VerifyAllEurV0CoopSignatures(const Memory& mem) noexcept {
    return VerifyAllCoopSignaturesForBuild(mem, kNsmb2CoopBuilds[0]);
}

// Three-way runtime probe (Unreadable vs Mismatch vs Matched) across all 49
// signatures for a specific build. Accepts our own synthetic hook PCs in the 11
// patchable .rodata slots so savestates restored mid-co-op re-verify cleanly.
template <typename Memory>
[[nodiscard]] inline CoopSigProbe ProbeCoopSignaturesForBuild(
    const Memory& mem, const Nsmb2CoopBuild& build) noexcept {
    const auto& a = build.Addresses;
    bool anyNonZero = false;
    bool allMatch = true;
    const auto checkSig = [&](const OpcodeSig4& sig) noexcept -> bool {
        for (size_t i = 0U; i < sig.Words.size(); ++i) {
            const uint32_t addr = sig.Addr + static_cast<uint32_t>(i * 4U);
            uint32_t actual = 0U;
            if (!mem.Read32(addr, &actual)) {
                return false;
            }
            if (actual != 0U) {
                anyNonZero = true;
            }
            bool wordMatches = (actual == sig.Words[i]);
            if (!wordMatches) {
                if (addr == a.RootTaskCalcVtableSlot && actual == kCoopMainLoopPreHookPc) {
                    wordMatches = true;
                } else if (addr == a.WipeMgrCalcVtableSlot && actual == kCoopMidFramePreHookPc) {
                    wordMatches = true;
                } else if (addr == a.TitleMatchBeginSlot && actual == kCoopTitleMatchBeginPc) {
                    wordMatches = true;
                } else if (addr == a.TitleMatchExecSlot && actual == kCoopTitleMatchExecPc) {
                    wordMatches = true;
                } else if (addr == a.TitleModeExecSlot && actual == kCoopTitleModeExecPc) {
                    wordMatches = true;
                } else if ((addr == a.PlayerBodyCollideSlot || addr == a.PlayerBubbleCollideSlot) &&
                           actual == kCoopPlayerBodyCollideHookPc) {
                    wordMatches = true;
                } else if (addr == a.PlayerAttackCollideSlot &&
                           actual == kCoopPlayerAttackCollideHookPc) {
                    wordMatches = true;
                } else if (addr == a.CoursePauseMainBeginSlot &&
                           actual == kCoopCoursePauseMainBeginPc) {
                    wordMatches = true;
                } else if (addr == a.CourseSceneExecVtableSlot &&
                           actual == kCoopCamCourseExecPc) {
                    wordMatches = true;
                } else if (addr == a.PlayerObjExecVtableSlot &&
                           actual == kCoopCamPlayerExecPc) {
                    wordMatches = true;
                }
            }
            if (!wordMatches) {
                allMatch = false;
            }
        }
        return true;
    };

    for (const auto& sig : build.CoreSignatures) {
        if (!checkSig(sig)) {
            return CoopSigProbe::Unreadable;
        }
    }
    for (const auto& sig : build.ExtraSignatures) {
        if (!checkSig(sig)) {
            return CoopSigProbe::Unreadable;
        }
    }
    if (!anyNonZero) {
        return CoopSigProbe::Unreadable;
    }
    return allMatch ? CoopSigProbe::Matched : CoopSigProbe::Mismatch;
}

template <typename Memory>
[[nodiscard]] inline CoopSigProbe ProbeEurV0CoopSignatures(const Memory& mem) noexcept {
    return ProbeCoopSignaturesForBuild(mem, kNsmb2CoopBuilds[0]);
}

// Multi-build fail-closed probe across all 10 verified worldwide builds.
//   - Returns Matched iff strictly 1 verified region matches all 49/49 signatures.
//   - Returns Mismatch (fail-closed) on ambiguity or once at least one build's
//     full signature set is mapped & non-zero yet fails to match any region.
//   - Returns Unreadable while guest code/rodata pages are unmapped or zeroed.
template <typename Memory>
[[nodiscard]] inline CoopBuildProbeOutcome ProbeNsmb2CoopBuild(const Memory& mem) noexcept {
    const Nsmb2CoopBuild* matchedBuild = nullptr;
    uint32_t matchCount = 0U;
    bool anyMismatch = false;
    for (const auto& build : kNsmb2CoopBuilds) {
        const CoopSigProbe res = ProbeCoopSignaturesForBuild(mem, build);
        if (res == CoopSigProbe::Matched) {
            matchedBuild = &build;
            ++matchCount;
        } else if (res == CoopSigProbe::Mismatch) {
            anyMismatch = true;
        }
    }
    if (matchCount == 1U) {
        return {CoopSigProbe::Matched, matchedBuild};
    }
    if (matchCount > 1U || anyMismatch) {
        return {CoopSigProbe::Mismatch, nullptr};
    }
    return {CoopSigProbe::Unreadable, nullptr};
}

// Native 20-byte NSMB2 SyncedPad layout at 0x0069C7B0 (P1) and 0x0069C7C4 (P2).
struct Nsmb2SyncedPad {
    float StickX = 0.0F;
    float StickY = 0.0F;
    uint32_t Hold = 0U;
    uint32_t Trig = 0U;
    uint32_t Release = 0U;
};
static_assert(sizeof(Nsmb2SyncedPad) == 20U, "Nsmb2SyncedPad must match 20-byte guest layout");

// Per-player translated controller state ready to inject into NSMB2.
struct Nsmb2CoopControllerState {
    bool Joined = false;
    bool Connected = false;
    uint32_t PrevHold = 0U;
    Nsmb2SyncedPad Pad{};
    uint8_t TriggerReserveItem = 0U; // Written to Packet[4] (PlayerInput bit 0x80)
    uint8_t TriggerBubble = 0U;      // Written to Packet[5] (PlayerInput bit 0x100)
};

// Exact HID -> sead::Controller bit translation table (verified identical across all 10 builds).
struct HidBitMapping {
    uint32_t HidBit;
    uint32_t SeadBit;
};

inline constexpr std::array<HidBitMapping, 19U> kHidToSeadBits{{
    {1U << 0U,  0x00000001U}, // A
    {1U << 1U,  0x00000002U}, // B
    {1U << 2U,  0x00001000U}, // Select
    {1U << 3U,  0x00000800U}, // Start
    {1U << 4U,  0x00080000U}, // D-Pad Right
    {1U << 5U,  0x00040000U}, // D-Pad Left
    {1U << 6U,  0x00010000U}, // D-Pad Up
    {1U << 7U,  0x00020000U}, // D-Pad Down
    {1U << 8U,  0x00004000U}, // R
    {1U << 9U,  0x00002000U}, // L
    {1U << 10U, 0x00000008U}, // X
    {1U << 11U, 0x00000010U}, // Y
    {1U << 12U, 0x00000080U}, // Ext/Bit12
    {1U << 14U, 0x00002000U}, // ZL -> L
    {1U << 15U, 0x00004000U}, // ZR -> R
    {1U << 28U, 0x00800000U}, // Circle Pad Right
    {1U << 29U, 0x00400000U}, // Circle Pad Left
    {1U << 30U, 0x00100000U}, // Circle Pad Up
    {1U << 31U, 0x00200000U}, // Circle Pad Down
}};

inline constexpr float kCirclePadInnerDeadzone = 40.0F;
inline constexpr float kCirclePadOuterRadius   = 145.0F;

[[nodiscard]] constexpr uint32_t HidToSeadControllerBits(uint32_t hidButtons) noexcept {
    uint32_t out = 0U;
    for (const auto& m : kHidToSeadBits) {
        if ((hidButtons & m.HidBit) != 0U) {
            out |= m.SeadBit;
        }
    }
    return out;
}

[[nodiscard]] constexpr bool DetectChordRisingEdge(uint32_t hold, uint32_t trig,
                                                   uint32_t chordMask) noexcept {
    return chordMask != 0U && (hold & chordMask) == chordMask && (trig & chordMask) != 0U;
}

inline void UpdateControllerStateFromHid(Nsmb2CoopControllerState& dst,
                                         bool joined,
                                         bool connected,
                                         uint32_t hidButtons,
                                         int16_t circlePadX,
                                         int16_t circlePadY,
                                         bool reserveItemTrigger,
                                         bool bubbleTrigger) noexcept {
    dst.Joined = joined;
    dst.Connected = connected;
    uint32_t hold = 0U;
    float sx = 0.0F;
    float sy = 0.0F;
    if (joined && connected) {
        hold = HidToSeadControllerBits(hidButtons);
        const float fx = static_cast<float>(circlePadX);
        const float fy = static_cast<float>(circlePadY);
        const float len = std::sqrt(fx * fx + fy * fy);
        if (len > kCirclePadInnerDeadzone) {
            const float clipped = len < kCirclePadOuterRadius ? len : kCirclePadOuterRadius;
            const float mag = (clipped - kCirclePadInnerDeadzone) /
                              (kCirclePadOuterRadius - kCirclePadInnerDeadzone);
            sx = (fx / len) * mag;
            sy = (fy / len) * mag;
        }
        dst.TriggerReserveItem = reserveItemTrigger ? 1U : 0U;
        dst.TriggerBubble = bubbleTrigger ? 1U : 0U;
    } else {
        dst.TriggerReserveItem = 0U;
        dst.TriggerBubble = 0U;
    }
    dst.Pad.StickX = sx;
    dst.Pad.StickY = sy;
    dst.Pad.Hold = hold;
    dst.Pad.Trig = hold & ~dst.PrevHold;
    dst.Pad.Release = ~hold & dst.PrevHold;
    dst.PrevHold = hold;
}

// Pure state-machine transition helper for Hook 1 (RootTask::calc pre-hook).
// Advances NSMB2's dNetGameMgr::mState across scene-exit/entry and disconnect
// barriers in 1 frame with zero nwm::UDS / nn::pia calls.
// On CourseSelect (World Map), courseSelectIdle must be true (WorldMapMgr
// currentEvent == 39) before toggling 0 <-> 50 so an in-progress World Map
// event (such as Event 35 Pause or Event 0 Course Entry) finishes cleanly in
// the same solo/co-op handler that started it.
[[nodiscard]] constexpr uint32_t AdvanceBypassedNetState(uint32_t currentState,
                                                         bool wantCoopActive,
                                                         Nsmb2SceneId sceneId,
                                                         bool courseSelectIdle = true) noexcept {
    // Handle explicit game-initiated teardown (Quit to Title, Game Over, Credits).
    if (currentState == kNetStateDisconnectHost ||
        currentState == kNetStateDisconnectClient ||
        currentState == kNetStateDisconnectForce) {
        return kNetStateSolo;
    }
    // SceneBase::preDelete paused HidSync (50 -> 32) -> immediately complete pause (37).
    if (currentState == kNetStatePauseSyncReq) {
        return kNetStateSyncPaused;
    }
    // SceneBase::preCreate resumed HidSync (37 -> 39) -> immediately resume active (50).
    if (currentState == kNetStateResumeSyncReq) {
        return kNetStateCoopActive;
    }
    // Never mutate mState while mid-course (wait until next menu/World Map transition).
    if (sceneId == Nsmb2SceneId::Course || sceneId == Nsmb2SceneId::CourseIn) {
        return currentState;
    }
    // On safe lobby/map scenes (TitleMenu, or CourseSelect when WorldMapMgr is idle),
    // reflect P2 join state.
    if (sceneId == Nsmb2SceneId::TitleMenu ||
        (sceneId == Nsmb2SceneId::CourseSelect && courseSelectIdle)) {
        if (wantCoopActive && currentState == kNetStateSolo) {
            return kNetStateCoopActive;
        }
        if (!wantCoopActive && currentState == kNetStateCoopActive) {
            return kNetStateSolo;
        }
    }
    return currentState;
}

// Returns true when selecting Solo Play should invoke Switch's native 1-player
// Controller Support Applet to ask which connected controller plays as P1.
[[nodiscard]] constexpr bool ShouldPromptSoloControllerPicker(
    uint32_t connectedControllerCount) noexcept {
    return connectedControllerCount >= 2U;
}

// Compile-time invariants across ALL 10 worldwide co-op builds:
//   - Unique regions & title IDs matching kNsmb2KnownBuilds
//   - Every one of the 49 signature addresses is aligned, immutable, and distinct
//   - Every .rodata hook slot matches its signature word & OrigPc
//   - Every .text PC, .data pointer, and .bss buffer lies inside its verified segment
static_assert([]() constexpr {
    if (FindNsmb2CoopBuild(Nsmb2BuildRegion::Unknown) != nullptr) {
        return false;
    }
    for (size_t bi = 0U; bi < kNsmb2CoopBuilds.size(); ++bi) {
        const auto& b = kNsmb2CoopBuilds[bi];
        const auto& kb = kNsmb2KnownBuilds[bi];
        if (b.Region == Nsmb2BuildRegion::Unknown || b.Region != kb.Region ||
            b.TitleId != kb.TitleId || !b.Segments.HasValidSegments() ||
            b.Segments.TextSize != kb.Segments.TextSize ||
            b.Segments.RodataSize != kb.Segments.RodataSize ||
            b.Segments.DataSize != kb.Segments.DataSize) {
            return false;
        }
        for (size_t i = 0U; i < b.CoreSignatures.size(); ++i) {
            if (!b.IsImmutableAddress(b.CoreSignatures[i].Addr, 16U)) {
                return false;
            }
            for (size_t j = i + 1U; j < b.CoreSignatures.size(); ++j) {
                if (b.CoreSignatures[i].Addr == b.CoreSignatures[j].Addr) {
                    return false;
                }
            }
        }
        for (size_t i = 0U; i < b.ExtraSignatures.size(); ++i) {
            if (!b.IsImmutableAddress(b.ExtraSignatures[i].Addr, 16U)) {
                return false;
            }
            for (size_t j = i + 1U; j < b.ExtraSignatures.size(); ++j) {
                if (b.ExtraSignatures[i].Addr == b.ExtraSignatures[j].Addr) {
                    return false;
                }
            }
            for (size_t j = 0U; j < b.CoreSignatures.size(); ++j) {
                if (b.ExtraSignatures[i].Addr == b.CoreSignatures[j].Addr) {
                    return false;
                }
            }
        }
        const auto& a = b.Addresses;
        // Verify all 11 patchable .rodata slots & their signature words.
        if (!b.IsRodataAddress(a.RootTaskCalcVtableSlot) ||
            !b.IsRodataAddress(a.WipeMgrCalcVtableSlot) ||
            !b.IsRodataAddress(a.TitleMatchBeginSlot) ||
            !b.IsRodataAddress(a.TitleMatchExecSlot) ||
            !b.IsRodataAddress(a.TitleModeExecSlot) ||
            !b.IsRodataAddress(a.PlayerBodyCollideSlot) ||
            !b.IsRodataAddress(a.PlayerAttackCollideSlot) ||
            !b.IsRodataAddress(a.PlayerBubbleCollideSlot) ||
            !b.IsRodataAddress(a.CoursePauseMainBeginSlot) ||
            !b.IsRodataAddress(a.CourseSceneExecVtableSlot) ||
            !b.IsRodataAddress(a.PlayerObjExecVtableSlot)) {
            return false;
        }
        if (b.CoreSignatures[0].Addr != a.RootTaskCalcVtableSlot ||
            b.CoreSignatures[0].Words[0] != a.RootTaskCalcOrigPc ||
            b.CoreSignatures[2].Addr != a.WipeMgrCalcVtableSlot ||
            b.CoreSignatures[2].Words[0] != a.WipeMgrCalcOrigPc ||
            b.ExtraSignatures[4].Addr != a.TitleMatchBeginSlot ||
            b.ExtraSignatures[4].Words[0] != a.TitleMatchBeginOrigPc ||
            b.ExtraSignatures[4].Addr + 8U != a.TitleMatchExecSlot ||
            b.ExtraSignatures[4].Words[2] != a.TitleMatchExecOrigPc ||
            b.ExtraSignatures[8].Addr != a.PlayerBodyCollideSlot ||
            b.ExtraSignatures[8].Words[0] != a.PlayerBodyCollideOrigPc ||
            b.ExtraSignatures[9].Addr != a.PlayerAttackCollideSlot ||
            b.ExtraSignatures[9].Words[0] != a.PlayerAttackCollideOrigPc ||
            b.ExtraSignatures[10].Addr != a.PlayerBubbleCollideSlot ||
            b.ExtraSignatures[10].Words[0] != a.PlayerBubbleCollideOrigPc ||
            b.ExtraSignatures[13].Addr + 8U != a.TitleModeExecSlot ||
            b.ExtraSignatures[13].Words[2] != a.TitleModeExecOrigPc ||
            b.ExtraSignatures[15].Addr != a.TitleModeIsFinishedPc ||
            b.ExtraSignatures[16].Addr != a.CoursePauseMainBeginSlot ||
            b.ExtraSignatures[16].Words[0] != a.CoursePauseMainBeginOrigPc ||
            b.ExtraSignatures[17].Addr != a.CommonWindowSetBtnDisabledPc ||
            b.ExtraSignatures[18].Addr + 4U != a.CourseSceneExecVtableSlot ||
            b.ExtraSignatures[18].Words[1] != a.CourseSceneExecOrigPc ||
            b.ExtraSignatures[19].Addr != a.PlayerObjExecVtableSlot ||
            b.ExtraSignatures[19].Words[0] != a.PlayerObjExecOrigPc) {
            return false;
        }
        // Verify all .text targets, .data pointers, and .bss buffers.
        const std::array<uint32_t, 44U> textPcs{{
            a.RootTaskCalcOrigPc, a.WipeMgrCalcOrigPc, a.TitleMatchBeginOrigPc,
            a.TitleMatchExecOrigPc, a.TitleModeExecOrigPc, a.TitleModeIsFinishedPc,
            a.PlayerBodyCollideOrigPc, a.PlayerAttackCollideOrigPc, a.PlayerBubbleCollideOrigPc,
            a.CoursePauseMainBeginOrigPc, a.CourseSceneExecOrigPc, a.PlayerObjExecOrigPc,
            a.NetGameMgrCalcPc, a.NetGameMgrUpdateHidSyncPc, a.NetGameMgrIsNetActivePc,
            a.NetGameMgrIsClientPc, a.NetGameMgrIsState50Pc, a.NetGameMgrIsSyncReadyPc,
            a.NetGameMgrHasErrorPc, a.NetGameMgrDisconnectPc, a.NetGameMgrGetP1PacketPc,
            a.NetGameMgrGetP2PacketPc, a.NetGameDataPackLocalPc, a.PadMgrUpdateSyncedPadsPc,
            a.PadMgrUpdateSyncedTouchPc, a.PlayerInputUpdatePc, a.PlayerInputMapButtonsPc,
            a.PlayerMgrCreatePlayersPc, a.PlayerMgrPlacePlayersPc, a.PlayerMgrRegisterPc,
            a.PlayerMgrUnregisterPc, a.PlayerObjOnPopBubblePc, a.PlayerObjOnEnterBubblePc,
            a.ScCourseCreatePc, a.ScCourseCreateHudPc, a.GameInfoActiveCountPc,
            a.SceneBasePreCreatePc, a.SceneBasePreDeletePc, a.CourseSelectEnterCoursePc,
            a.BubbleIconExecutePc, a.ScTitleMenuEnterMatchPc, a.TitleLayoutTickPc,
            a.TitleLayoutStateIdFnPc, a.CommonWindowSetBtnDisabledPc,
        }};
        for (const uint32_t pc : textPcs) {
            if (!b.IsTextAddress(pc)) {
                return false;
            }
        }
        const std::array<uint32_t, 21U> dataPtrs{{
            a.NetGameMgrPtr, a.NetGameErrMgrPtr, a.NetGameFlagMgrPtr, a.NetGameDataPtr,
            a.GameInfoPtr, a.PlayerMgrPtr, a.PlayerInputMgrPtr, a.ScCoursePtr,
            a.WipeMgrTopPtr, a.WipeMgrBottomPtr, a.CourseViewRectPtr, a.TitleModeLayoutPtr,
            a.WorldMapMgrPtr, a.SceneMgrStateAddr, a.SyncBarrierByte, a.ControllerMgrPtr,
            a.CommonWindowAPtr, a.AreaTaskPtr, a.StockIconPtr, a.StageCameraPtr, a.EventMgrPtr,
        }};
        for (const uint32_t ptr : dataPtrs) {
            if (!b.IsDataAddress(ptr)) {
                return false;
            }
        }
        if (!StarboardCtr::CodeSegmentMap::IsAddressInRange(
                a.CameraSharedFlagAddr, b.Segments.DataAddress, b.Segments.DataSize, 1U, 1U) ||
            a.CourseSceneExecVtableSlot + 0x0CU != kb.CourseSceneDrawVtableSlot ||
            a.SceneMgrStateAddr < Nsmb2CoopOffsets::kSceneMgrTriggerDelta ||
            !b.IsDataAddress(a.SceneMgrStateAddr - Nsmb2CoopOffsets::kSceneMgrTriggerDelta, 2U) ||
            !b.IsDataAddress(a.SceneMgrStateAddr + Nsmb2CoopOffsets::kSceneMgrParam, 4U)) {
            return false;
        }
        const std::array<uint32_t, 10U> bssAddrs{{
            a.TitleModeSelectStateAddr, a.TitleFileSelectStateAddr, a.TitleOptionStateAddr,
            a.TitleCoinRushStateAddr, a.TitleEnterMatchStateAddr, a.TitleLayoutClosedStateId,
            a.SyncedPadP1Addr, a.SyncedPadP2Addr, a.SyncedTouchP1Addr, a.SyncedTouchP2Addr,
        }};
        for (const uint32_t addr : bssAddrs) {
            if (!b.IsBssAddress(addr)) {
                return false;
            }
        }
        if (a.CourseViewRectPtr != kb.CourseViewRectPtr) {
            return false;
        }
    }
    return true;
}(), "All 10 worldwide NSMB2 co-op build tables must pass strict immutable/segment/slot invariants");

} // namespace nsmb2_coop
} // namespace StarboardTitle
