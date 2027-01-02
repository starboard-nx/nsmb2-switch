#pragma once

// Native NSMBUD-style 2-player Mario + Luigi couch co-op hook engine for
// New Super Mario Bros. 2 (BIGRED, Nintendo EAD; verified across all 10
// worldwide builds: Standard EUR/USA/JPN/KOR/TWN + Gold/Special Edition
// EUR SE/USA GE/JPN GE/KOR GE/TWN GE).
//
// Uses verified .rodata vtable / state-table / ActivePhysics callback hooks
// (zero .text patches, zero nwm::UDS / nn::pia calls, zero timed synthetic
// button presses):
//   - Hook 1 (RootTask::calc -> 0xFFFF0240):
//       Keeps dNetGameMgr in Host mode (mIsClient=0, save-compatible), disables
//       HidSync (mHidSyncActive=0), zeroes dNetGameErrMgr error fields, clears
//       mHidSyncState=0 so PadMgr::updateSyncedPads runs its local solo P1 path,
//       advances scene transition & disconnect states in 1 frame (32->37,
//       39->50, 51/53/54->0), and cleanly toggles 0 <-> 50 on safe scenes
//       (ScTitleMenu=5, ScCourseSelect=18) when P2 joins/leaves.
//   - Hook 2 (WipeMgr::calc -> 0xFFFF0244):
//       Fires once per frame on WipeMgr::sTop right after PadMgr::updateSyncedPads
//       and TouchGesture::update. Restores mHidSyncState=5 (isSyncReady() == 1),
//       translates Switch P2 input (StarboardCtr::ReadCoopPort(1U)) into NSMB2's
//       20-byte SyncedPad[1] (0x0069C7C4), invokes dNetGameData::packLocalPacket
//       via GuestCallChain (returning to 0xFFFF0248), mirrors the 64-byte packet
//       into P1 (+0x118) and P2 (+0x158), and injects independent per-player
//       Reserve Item (packet[4]) and Co-op Bubble (packet[5]) triggers.
//
// Safely disabled (fail-closed no-op, zero patches) on unverified builds.

#include "nsmb2_cheats.h"
#include "nsmb2_coop_camera.h"
#include "nsmb2_coop_signatures.h"
#include "nsmb2_ui_guest_state.h"
#include "sm3dl_native_hid_edge_capture.h"
#include "starboard_button_mapping.h"
#if defined(__has_include)
#if __has_include("starboard_single_joycon_mapping.h")
#include "starboard_single_joycon_mapping.h"
#define NSMB2_HAS_SINGLE_JOYCON_MAPPING 1
#endif
#endif
#ifndef NSMB2_HAS_SINGLE_JOYCON_MAPPING
#define NSMB2_HAS_SINGLE_JOYCON_MAPPING 0
#endif
#include "starboard_coop.h"
#include "starboard_coop_input.h"
#include "starboard_title_hooks.h"
#include "starboard_title_overlay.h"

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <utility>

namespace StarboardTitle {

// Player 2's pad read straight from its own Npad slot, after the ACTIVE
// Starboard Button Mapping (the same table Player 1's buttons go through,
// starboard_button_mapping.h), plus the 3DS buttons held on their own slot:
// the same-named controller button is held and Button Mapping left it there.
// A single sideways Joy-Con's extra meanings (X = Reserve Item, A = Spin Jump
// in active course gameplay) only apply to buttons on their own slot, exactly
// like Player 1's (Nsmb2NsmbudOverlay::SidewaysFaceHeld): a rebind always wins.
struct Nsmb2P2PadSample {
    StarboardCtr::CoopPortInput Port{};
    uint32_t OwnSlotHid = 0U;
    bool R3Held = false;
};

// Own-slot buttons of a port whose controller buttons are not known (the
// desktop / scripted ReadCoopPort path, already mapped by starboard-ctr): its
// held 3DS buttons whose same-named controller button was not rebound.
[[nodiscard]] inline uint32_t Nsmb2OwnSlotHidFromMapping(
    const StarboardCtr::CoopPortInput& port, const StarboardCtr::ButtonMappingTable& table) noexcept {
    uint32_t keep = 0U;
    for (unsigned bit = 0U; bit < StarboardCtr::kButtonMappingGamepadBits; ++bit) {
        if (!table.IsRebound(bit)) {
            keep |= StarboardCtr::CanonicalCtrHidForGamepadBit(bit);
        }
    }
    return (port.GuestButtons | port.TapLatchedButtons) & keep;
}

// Player 2's co-op port sample from one Horizon Npad reading (style, raw
// buttons and sticks). Single sideways Joy-Cons are rotated; their stick click
// is reserved for the Starboard Settings shortcut (stripped here, so it never
// reaches gameplay). Buttons go through `table` (the active Button Mapping by
// default). ReserveItemTriggered is the single Joy-Con's X (top face button)
// on its own slot: the co-op hooks turn it into a Reserve Item drop in active
// course gameplay only, everywhere else the mapped button stays what it is.
[[nodiscard]] inline Nsmb2P2PadSample Nsmb2CoopPadFromSwitchNpad(
    Sm3dlNativeGame::SwitchNpadStyleKind style, uint64_t rawButtons,
    int32_t lx, int32_t ly, int32_t rx, int32_t ry,
    const StarboardCtr::ButtonMappingTable& table) noexcept {
    Nsmb2P2PadSample sample{};
    StarboardCtr::CoopPortInput& out = sample.Port;
    out.Joined = true;
    out.Connected = style != Sm3dlNativeGame::SwitchNpadStyleKind::None;
    if (!out.Connected) {
        return sample;
    }
    constexpr uint32_t kHidX = 1U << 10U;
    constexpr uint32_t kGbLeftStick = 1U << 7U;
    constexpr uint32_t kGbRightStick = 1U << 8U;
    const bool sideways = Sm3dlNativeGame::IsSwitchNpadSidewaysStyle(style);
    const uint32_t gbMask = Sm3dlNativeGame::StripSingleJoyConSettingsStick(
        Sm3dlNativeGame::MapSwitchNpadStyleButtonsToGamepadMask(
            rawButtons, style, /*crossShoulders=*/false),
        style);
    const auto sticks = Sm3dlNativeGame::MapSwitchNpadStyleSticks(lx, ly, rx, ry, style);
    const auto scale = [](int32_t v) noexcept {
        const int32_t s = (v * 154) / 32767;
        return static_cast<int16_t>(s < -154 ? -154 : (s > 154 ? 154 : s));
    };
    out.CirclePadX = scale(static_cast<int32_t>(sticks.LeftX));
    out.CirclePadY = scale(static_cast<int32_t>(sticks.LeftY));
    out.CStickX = scale(static_cast<int32_t>(sticks.RightX));
    out.CStickY = scale(static_cast<int32_t>(sticks.RightY));
    out.Sideways = sideways;
    out.GuestButtons = table.Map(gbMask) |
                       StarboardCtr::CoopCirclePadDirections(out.CirclePadX, out.CirclePadY);
    sample.OwnSlotHid = table.OwnSlotHid(gbMask);
    sample.R3Held = !sideways && (gbMask & kGbRightStick) != 0U && (gbMask & kGbLeftStick) == 0U;
    out.ReserveItemTriggered = sideways && (sample.OwnSlotHid & kHidX) != 0U;
    return sample;
}
// Active Button Mapping for a controller seat: uses the dedicated single
// sideways Joy-Con profile when available in starboard-ctr and the seat is
// held sideways, or the full-controller Button Mapping otherwise.
[[nodiscard]] inline StarboardCtr::ButtonMappingTable Nsmb2ActiveButtonMappingForStyle(
    bool sideways) noexcept {
#if NSMB2_HAS_SINGLE_JOYCON_MAPPING
    return sideways ? StarboardCtr::ActiveSingleJoyConButtonMapping()
                    : StarboardCtr::ActiveButtonMapping();
#else
    (void)sideways;
    return StarboardCtr::ActiveButtonMapping();
#endif
}

[[nodiscard]] inline Nsmb2P2PadSample Nsmb2CoopPadFromSwitchNpad(
    Sm3dlNativeGame::SwitchNpadStyleKind style, uint64_t rawButtons,
    int32_t lx, int32_t ly, int32_t rx, int32_t ry) noexcept {
    return Nsmb2CoopPadFromSwitchNpad(
        style, rawButtons, lx, ly, rx, ry,
        Nsmb2ActiveButtonMappingForStyle(Sm3dlNativeGame::IsSwitchNpadSidewaysStyle(style)));
}
[[nodiscard]] inline StarboardCtr::CoopPortInput Nsmb2CoopPortFromSwitchNpad(
    Sm3dlNativeGame::SwitchNpadStyleKind style, uint64_t rawButtons,
    int32_t lx, int32_t ly, int32_t rx, int32_t ry) noexcept {
    return Nsmb2CoopPadFromSwitchNpad(style, rawButtons, lx, ly, rx, ry).Port;
}

// Translates a live co-op port sample (P2 Switch controller) into host
// TitleOverlayButton bits for World Map Pause overlay navigation/confirm/cancel
// (100% live player-driven pass-through, zero timed synthetic button presses).
[[nodiscard]] inline uint32_t CoopPortToOverlayPauseButtons(
    const StarboardCtr::CoopPortInput& cp) noexcept {
    if (!cp.Joined || !cp.Connected) {
        return 0U;
    }
    namespace B = StarboardCtr::TitleOverlayButton;
    const uint32_t hid = cp.GuestButtons | cp.TapLatchedButtons;
    uint32_t out = 0U;
    if ((hid & (1U << 0U)) != 0U) out |= B::A;
    if ((hid & (1U << 1U)) != 0U) out |= B::B;
    if (StarboardCtr::CoopPortTriggersPause(cp)) out |= B::Plus;
    if (!cp.Sideways && (hid & (1U << 6U)) != 0U) out |= B::Up;
    if ((hid & (1U << 7U)) != 0U) out |= B::Down;
    if ((hid & (1U << 5U)) != 0U) out |= B::Left;
    if ((hid & (1U << 4U)) != 0U) out |= B::Right;

    const int32_t ax = std::abs(static_cast<int32_t>(cp.CirclePadX));
    const int32_t ay = std::abs(static_cast<int32_t>(cp.CirclePadY));
    constexpr int32_t kMenuStickThreshold = 50;
    if (ay >= kMenuStickThreshold && ay >= ax) {
        out |= (cp.CirclePadY > 0) ? B::Up : B::Down;
    } else if (ax >= kMenuStickThreshold && ax > ay) {
        out |= (cp.CirclePadX > 0) ? B::Right : B::Left;
    } else if (ax == 0 && ay == 0) {
        if ((hid & (1U << 30U)) != 0U) out |= B::Up;
        if ((hid & (1U << 31U)) != 0U) out |= B::Down;
        if ((hid & (1U << 29U)) != 0U) out |= B::Left;
        if ((hid & (1U << 28U)) != 0U) out |= B::Right;
    }
    return out;
}

inline constexpr std::array<StarboardCtr::TitleSettingOption, 2U> kNsmb2PlayerCollisionOptions{{
    {"Off", "0"},
    {"On", std::nullopt},
}};

inline constexpr std::array<StarboardCtr::TitleSettingOption, 2U> kNsmb2CoopCameraOptions{{
    {"Classic", "0"},
    {"Dynamic", std::nullopt},
}};

// Camera distance (Solo AND 2P Co-op): option index -> base zoom multiplier via
// Nsmb2DynamicCoopCamera::DistanceZoomForSetting (Normal 1.00x, Far 1.15x, Very far 1.28x).
inline constexpr std::array<StarboardCtr::TitleSettingOption, 3U> kNsmb2CameraDistanceOptions{{
    {"Normal", std::nullopt},
    {"Far", "far"},
    {"Very far", "very_far"},
}};

// Reserve Item trigger button for full controllers (Solo AND 2P Co-op):
// option index -> Nsmb2ReserveItemTrigger (0 D-Pad Up, 1 Stick Up, 2 Minus, 3 R3).
inline constexpr std::array<StarboardCtr::TitleSettingOption, 4U> kNsmb2ReserveItemButtonOptions{{
    {"D-Pad Up", std::nullopt},
    {"Stick Up", "stick_up"},
    {"Minus", "minus"},
    {"R3", "r3"},
}};

inline constexpr std::array<StarboardCtr::TitleSettingRowSpec, 13U> kNsmb2CoopSettingsRows{{
    {"reserve_item_button",
     "reserve_item_button",
     "NSMB2_RESERVE_ITEM_BUTTON",
     "Reserve item button",
     "Choose which button drops your stored item in courses (Stick Up lets D-Pad Up enter doors and pipes cleanly; single Joy-Con always uses X)",
     kNsmb2ReserveItemButtonOptions,
     "Controls",
     false,
     nullptr},
    {"coop_enabled",
     "coop_enabled",
     "NSMB2_COOP",
     "Two-player co-op",
     "Mario & Luigi local co-op (connect 2 controllers via Co-op Play)",
     {},
     "Controls",
     false,
     nullptr},
    {"coop_camera",
     "coop_camera",
     "NSMB2_COOP_CAMERA",
     "Co-op camera",
     "Dynamic tracks both players with smooth NSMB U Deluxe-style zone-clamped zoom-out; Classic follows the camera leader like vanilla 3DS",
     kNsmb2CoopCameraOptions,
     "Controls",
     false,
     nullptr},
    {"coop_player_collision",
     "coop_player_collision",
     "NSMB2_COOP_PLAYER_COLLISION",
     "Player collision",
     "On uses vanilla NSMB player bumping and bouncing; Off uses Super Mario Bros. Wonder-style pass-through while still popping bubbles",
     kNsmb2PlayerCollisionOptions,
     "Controls",
     false,
     nullptr},
    {"camera_distance",
     "camera_distance",
     "NSMB2_CAMERA_DISTANCE",
     "Camera distance",
     "Pull the course camera back for a wider view in solo and co-op play (never past the edges of the level)",
     kNsmb2CameraDistanceOptions,
     "Display",
     false,
     nullptr},
    {"hud_show_lives",
     "hud_show_lives",
     "NSMB2_HUD_SHOW_LIVES",
     "Lives",
     "Show the lives counter (and Coin Rush course label) during courses",
     {},
     "Display",
     true,
     "HUD"},
    {"hud_show_star_coins",
     "hud_show_star_coins",
     "NSMB2_HUD_SHOW_STAR_COINS",
     "Star Coins",
     "Show the Star Coin and Moon Coin slots during courses",
     {},
     "Display",
     true,
     "HUD"},
    {"hud_show_coins",
     "hud_show_coins",
     "NSMB2_HUD_SHOW_COINS",
     "Coins",
     "Show the coin counter during courses",
     {},
     "Display",
     true,
     "HUD"},
    {"hud_show_timer",
     "hud_show_timer",
     "NSMB2_HUD_SHOW_TIMER",
     "Level timer",
     "Show the course timer (hiding it moves the score to the top-right corner)",
     {},
     "Display",
     true,
     "HUD"},
    {"hud_show_score",
     "hud_show_score",
     "NSMB2_HUD_SHOW_SCORE",
     "Score",
     "Show the score counter (and Coin Rush target record) during courses",
     {},
     "Display",
     true,
     "HUD"},
    {"hud_show_reserve_item",
     "hud_show_reserve_item",
     "NSMB2_HUD_SHOW_RESERVE_ITEM",
     "Reserve item",
     "Show the stored item box and co-op bubble icon (D-Pad Up still releases items)",
     {},
     "Display",
     true,
     "HUD"},
    {"hud_show_p_meter",
     "hud_show_p_meter",
     "NSMB2_HUD_SHOW_P_METER",
     "P-Meter",
     "Show the auto-hide P-Meter when charging flight with Super Leaf",
     {},
     "Display",
     true,
     "HUD"},
    {"hud_show_world_map",
     "hud_show_world_map",
     "NSMB2_HUD_SHOW_WORLD_MAP",
     "World map strip",
     "Show the bottom-center course strip on the World Map (Minus still opens the full map)",
     {},
     "Display",
     true,
     "HUD"},
}};

// Optional NSMB2 Gameplay QoL & Cheats exposed in Settings -> Cheats (all off by
// default; verified fail-closed across all 10 worldwide builds, zero timed input
// injection, zero save-file progression flag corruption).
inline constexpr std::array<StarboardCtr::TitleCheatRowSpec, 6U> kNsmb2CheatRows{{
    {"always_return_to_map",
     "qol_always_return_to_map",
     "NSMB2_ALWAYS_RETURN_TO_MAP",
     "Always allow Return to Map",
     "Unlock Return to Map in the Course Pause menu even on uncleared courses",
     {},
     "Cheats",
     false},
    {"always_save_on_map",
     "qol_always_save_on_map",
     "NSMB2_ALWAYS_SAVE_ON_MAP",
     "Always allow Save on World Map",
     "Unlock permanent Save in the World Map Pause menu before clearing World 6",
     {},
     "Cheats",
     false},
    {"autosave_after_level",
     "qol_autosave_after_level",
     "NSMB2_AUTOSAVE_AFTER_LEVEL",
     "Autosave after every level",
     "Silently save progress to your active file after clearing any course",
     {},
     "Cheats",
     false},
    {"cheat_pause_timer",
     "cheat_pause_timer",
     "NSMB2_CHEAT_PAUSE_TIMER",
     "Pause level timer",
     "Stop the course timer from counting down",
     {},
     "Cheats",
     false},
    {"cheat_hide_timer",
     "cheat_hide_timer",
     "NSMB2_CHEAT_HIDE_TIMER",
     "Hide level timer",
     "Hide the course timer and move the score to the top-right corner",
     {},
     "Cheats",
     false},
    {"cheat_select_powerup",
     "cheat_select_powerup",
     "NSMB2_CHEAT_SELECT_POWERUP",
     "Select power-up",
     "Equip this power-up for Mario (and Luigi in co-op) during courses",
     kNsmb2SelectPowerupOptions,
     "Cheats",
     false},
}};

class Nsmb2CoopHooks {
  public:
    enum class BuildSupport : uint8_t {
        NotChecked  = 0,
        Supported   = 1,
        Unsupported = 2,
    };

    enum class PairingState : uint8_t {
        Idle      = 0,
        Requested = 1,
        Confirmed = 2,
        Cancelled = 3,
    };

    struct Stats {
        bool Enabled = false;
        BuildSupport Support = BuildSupport::NotChecked;
        Nsmb2BuildRegion Region = Nsmb2BuildRegion::Unknown;
        bool RootTaskPatched = false;
        bool WipeMgrPatched = false;
        bool TitleMatchPatched = false;
        bool TitleModePatched = false;
        bool PlayerCollisionHookPatched = false;
        bool CoursePausePatched = false;
        bool MapPauseSavePatched = false;
        bool MapPauseQolResolved = false;
        bool CourseSceneExecPatched = false;
        bool PlayerObjExecPatched = false;
        bool DynamicCameraActive = false;
        float LastCameraZoom = 1.0F;
        float PeakCameraZoom = 1.0F;
        nsmb2_coop::Nsmb2DynamicCameraSuspendReason LastCameraSuspendReason =
            nsmb2_coop::Nsmb2DynamicCameraSuspendReason::NotInCoopCourse;
        uint32_t UnreadableChecks = 0U;
        uint32_t LastNetState = 0U;
        uint16_t LastSceneId = 0U;
        uint16_t LastActiveMask = 0U;
        uint32_t LastBubbleMask = 0U;
        uint32_t LastP1Ptr = 0U;
        uint32_t LastP2Ptr = 0U;
        uint64_t MainLoopHooks = 0U;
        uint64_t MidFrameSyncs = 0U;
        uint64_t PacketsPacked = 0U;
        uint64_t P2JoinedFrames = 0U;
        uint64_t P1Bubbles = 0U;
        uint64_t P2Bubbles = 0U;
        uint64_t P1ReserveItems = 0U;
        uint64_t P2ReserveItems = 0U;
        uint64_t P2Pauses = 0U;
        uint64_t P2PauseMenuInputs = 0U;
        uint64_t ReserveItemsSynced = 0U;
        uint64_t CoopReturnToMapEnabled = 0U;
        uint64_t TitleCoopRedirects = 0U;
        uint64_t TitleCoopCancellations = 0U;
        uint64_t TitleSoloPickerPrompts = 0U;
        uint64_t TitleSoloPickerConfirms = 0U;
        uint64_t TitleSoloPickerCancellations = 0U;
        uint64_t WorldMapCoopToggles = 0U;
        uint64_t WorldMapSceneReloads = 0U;
        uint64_t PlayerCollisionsSuppressed = 0U;
        uint64_t DynamicCameraFrames = 0U;
        uint64_t MenuDiagonalSticksFiltered = 0U;
        uint64_t MapSaveUnlockedCalls = 0U;
        uint64_t AutosavesTriggered = 0U;
        uint64_t ChainFaults = 0U;
    };

    struct WorldMapCoopToggleResult {
        bool CoopActiveAfter = false;
        bool LaunchedApplet = false;
        bool Changed = false;
        bool SyncSettingsOff = false;
    };

    using Port1SourceFn = StarboardCtr::CoopPortInput (*)(void* context) noexcept;
    // Like Port1SourceFn, plus the 3DS buttons held on their own slot (see
    // Nsmb2P2PadSample). When set it takes precedence over the Port1 source.
    using Port1SampleSourceFn = Nsmb2P2PadSample (*)(void* context) noexcept;
    using P1ZrSourceFn = bool (*)(void* context) noexcept;
    using P1ZlSourceFn = bool (*)(void* context) noexcept;
    using P1DpadUpSourceFn = bool (*)(void* context) noexcept;
    using P1RightStickSourceFn = void (*)(void* context, float* outX, float* outY) noexcept;
    using P1CoursePausedSourceFn = bool (*)(void* context) noexcept;
    using WorldMapOverlayPauseSourceFn = bool (*)(void* context) noexcept;
    using GuestPauseMenuSourceFn = bool (*)(void* context) noexcept;
    using TwoControllersLinkedFn = bool (*)(void* context) noexcept;
    using ConnectedControllerCountFn = uint32_t (*)(void* context) noexcept;

    [[nodiscard]] static StarboardCtr::CoopPortInput DefaultPort1Source(void* /*context*/) noexcept {
        return StarboardCtr::ReadCoopPort(1U);
    }

    [[nodiscard]] static bool DefaultP1ZrSource(void* /*context*/) noexcept {
        return false;
    }

    [[nodiscard]] static bool DefaultP1ZlSource(void* /*context*/) noexcept {
        return false;
    }

    [[nodiscard]] static bool DefaultP1DpadUpSource(void* /*context*/) noexcept {
        return false;
    }

    static void DefaultP1RightStickSource(void* /*context*/, float* outX, float* outY) noexcept {
        if (outX != nullptr) *outX = 0.0F;
        if (outY != nullptr) *outY = 0.0F;
    }

    [[nodiscard]] static bool DefaultP1CoursePausedSource(void* /*context*/) noexcept {
        return false;
    }

    [[nodiscard]] static bool DefaultWorldMapOverlayPauseSource(void* /*context*/) noexcept {
        return false;
    }

    [[nodiscard]] static bool DefaultTwoControllersLinked(void* /*context*/) noexcept {
        return StarboardCtr::IsCoopPortScripted(1U);
    }

    [[nodiscard]] static uint32_t DefaultConnectedControllerCount(void* /*context*/) noexcept {
        return StarboardCtr::IsCoopPortScripted(1U) ? 2U : 1U;
    }

    Nsmb2CoopHooks() noexcept = default;

    void SetEnabled(bool enabled) noexcept {
        mSettingsEnabled.store(enabled, std::memory_order_release);
        if (enabled) {
            mWorldMapCoopDisabledPending.store(false, std::memory_order_release);
        } else {
            mTitleCoopSelected.store(false, std::memory_order_release);
            mWorldMapCoopSelected.store(false, std::memory_order_release);
        }
        mStats.Enabled = EffectiveEnabled();
    }

    // Seamless World Map Pause 1P <-> 2P Couch Co-op session toggle.
    // Enabling arms local 2P co-op on CourseSelect (0 -> 50 once Pause closes
    // and WorldMapMgr returns to idle) for the active save file without changing
    // persistent disk settings; disabling cleanly exits 2P co-op (50 -> 0 once
    // Pause closes) regardless of whether co-op began from Title, World Map, or
    // Settings.
    void SetWorldMapCoopEnabled(bool enabled) noexcept {
        if (enabled) {
            mWorldMapCoopSelected.store(true, std::memory_order_release);
            mWorldMapCoopDisabledPending.store(false, std::memory_order_release);
        } else {
            mWorldMapCoopSelected.store(false, std::memory_order_release);
            mTitleCoopSelected.store(false, std::memory_order_release);
            mSettingsEnabled.store(false, std::memory_order_release);
            mWorldMapCoopDisabledPending.store(true, std::memory_order_release);
        }
        mPendingWorldMapReload.store(true, std::memory_order_release);
        ++mStats.WorldMapCoopToggles;
        mStats.Enabled = EffectiveEnabled();
    }

    // Returns the live desired 2P co-op state for World Map Pause UI display and
    // toggling, accounting for a pending 2P -> 1P teardown while Pause is still
    // closing (before WorldMapMgr returns to idle and mState flips 50 -> 0).
    [[nodiscard]] bool DesiredCoopActive(bool guestNetCoopActive) const noexcept {
        if (EffectiveEnabled()) {
            return true;
        }
        return guestNetCoopActive &&
               !mWorldMapCoopDisabledPending.load(std::memory_order_acquire);
    }

    // Executes the complete World Map Pause 1P <-> 2P toggle handshake using the
    // configured two-controller link check and injected native 2P / 1P applet
    // runners (purely host-side, zero timed input injection, unit-testable).
    // Switching Co-op -> Solo invokes the 1P controller picker so the player
    // chooses their single controller cleanly before leaving Co-op.
    template <typename CoopAppletFn, typename SoloAppletFn>
    [[nodiscard]] WorldMapCoopToggleResult ToggleWorldMapCoop(
        bool guestNetCoopActive,
        CoopAppletFn&& runCoopApplet,
        SoloAppletFn&& runSoloApplet) noexcept {
        WorldMapCoopToggleResult out{};
        const bool currentlyCoop = DesiredCoopActive(guestNetCoopActive);
        if (!currentlyCoop) {
            out.LaunchedApplet = true;
            const bool paired = runCoopApplet();
            if (paired) {
                SetWorldMapCoopEnabled(true);
                out.CoopActiveAfter = true;
                out.Changed = true;
            } else {
                out.CoopActiveAfter = false;
                out.Changed = false;
            }
            return out;
        }
        out.LaunchedApplet = true;
        if (!runSoloApplet()) {
            out.CoopActiveAfter = true;
            out.Changed = false;
            return out;
        }
        out.SyncSettingsOff = mSettingsEnabled.load(std::memory_order_acquire);
        SetWorldMapCoopEnabled(false);
        out.CoopActiveAfter = false;
        out.Changed = true;
        return out;
    }

    template <typename AppletFn>
    [[nodiscard]] WorldMapCoopToggleResult ToggleWorldMapCoop(
        bool guestNetCoopActive, AppletFn&& runControllerApplet) noexcept {
        return ToggleWorldMapCoop(
            guestNetCoopActive,
            std::forward<AppletFn>(runControllerApplet),
            []() noexcept { return true; });
    }

    void NotifyTitleModeSelectVisible() noexcept {
        mWorldMapCoopDisabledPending.store(false, std::memory_order_release);
        mPendingWorldMapReload.store(false, std::memory_order_release);
        if (mTitleCoopSelected.exchange(false, std::memory_order_acq_rel) ||
            mWorldMapCoopSelected.exchange(false, std::memory_order_acq_rel)) {
            mStats.Enabled = EffectiveEnabled();
        }
    }

    void SetPlayerCollisionEnabled(bool enabled) noexcept {
        mPlayerCollisionEnabled.store(enabled, std::memory_order_release);
    }

    [[nodiscard]] bool PlayerCollisionEnabled() const noexcept {
        return mPlayerCollisionEnabled.load(std::memory_order_acquire);
    }

    void SetDynamicCameraEnabled(bool enabled) noexcept {
        mDynamicCameraEnabled.store(enabled, std::memory_order_release);
    }

    [[nodiscard]] bool DynamicCameraEnabled() const noexcept {
        return mDynamicCameraEnabled.load(std::memory_order_acquire);
    }

    // Camera distance setting index (0 Normal, 1 Far, 2 Very far; anything else -> Normal).
    void SetCameraDistance(uint8_t index) noexcept {
        mCameraDistance.store(index <= 2U ? index : uint8_t{0U}, std::memory_order_release);
    }

    [[nodiscard]] uint8_t CameraDistance() const noexcept {
        return mCameraDistance.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool CameraDistanceActive() const noexcept {
        return CameraDistance() != 0U;
    }

    void SetSoloCameraEnabled(bool enabled) noexcept {
        mSoloCameraEnabled.store(enabled, std::memory_order_release);
    }

    [[nodiscard]] bool SoloCameraEnabled() const noexcept {
        return mSoloCameraEnabled.load(std::memory_order_acquire);
    }

    void SetAlwaysReturnToMapEnabled(bool enabled) noexcept {
        mAlwaysReturnToMap.store(enabled, std::memory_order_release);
    }

    [[nodiscard]] bool AlwaysReturnToMapEnabled() const noexcept {
        return mAlwaysReturnToMap.load(std::memory_order_acquire);
    }

    void SetAlwaysSaveOnMapEnabled(bool enabled) noexcept {
        mAlwaysSaveOnMap.store(enabled, std::memory_order_release);
    }

    [[nodiscard]] bool AlwaysSaveOnMapEnabled() const noexcept {
        return mAlwaysSaveOnMap.load(std::memory_order_acquire);
    }

    void SetAutosaveAfterLevelEnabled(bool enabled) noexcept {
        mAutosaveAfterLevel.store(enabled, std::memory_order_release);
        if (!enabled) {
            mAutosaveInMainCourse = false;
            mAutosavePending = false;
        }
    }

    [[nodiscard]] bool AutosaveAfterLevelEnabled() const noexcept {
        return mAutosaveAfterLevel.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool Enabled() const noexcept { return EffectiveEnabled(); }
    [[nodiscard]] bool SettingsEnabled() const noexcept {
        return mSettingsEnabled.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool TitleCoopSelected() const noexcept {
        return mTitleCoopSelected.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool WorldMapCoopSelected() const noexcept {
        return mWorldMapCoopSelected.load(std::memory_order_acquire);
    }
    [[nodiscard]] BuildSupport Support() const noexcept { return mSupport; }
    [[nodiscard]] Nsmb2BuildRegion Region() const noexcept { return mStats.Region; }
    [[nodiscard]] const nsmb2_coop::Nsmb2CoopBuild* Build() const noexcept { return mBuild; }
    [[nodiscard]] bool HooksPatched() const noexcept {
        return mStats.RootTaskPatched && mStats.WipeMgrPatched;
    }
    [[nodiscard]] const Stats& GetStats() const noexcept { return mStats; }

    // Pairing handshake between guest thread (Title Co-op Play selection) and
    // host UI thread (Switch Controller Support Applet).
    [[nodiscard]] PairingState CurrentPairingState() const noexcept {
        return mPairingState.load(std::memory_order_acquire);
    }

    void CompletePairing(bool confirmed) noexcept {
        mPairingState.store(confirmed ? PairingState::Confirmed : PairingState::Cancelled,
                            std::memory_order_release);
    }

    // 1-player controller picker handshake between guest thread (Title Solo Play
    // selection when 2+ controllers are connected) and host UI thread (Switch
    // Controller Support Applet configured for 1 player).
    [[nodiscard]] PairingState CurrentSoloPairingState() const noexcept {
        return mSoloPairingState.load(std::memory_order_acquire);
    }

    void CompleteSoloPairing(bool confirmed) noexcept {
        mSoloPairingState.store(confirmed ? PairingState::Confirmed : PairingState::Cancelled,
                                std::memory_order_release);
    }

    // Request extra Starboard runtime ports ONLY when a scripted test drives
    // port 1 (suppresses L+R join corner toasts completely on normal/Switch runs,
    // where NSMB2 uses Switch Controller Support Applet + direct No2 Npad input).
    [[nodiscard]] uint32_t WantExtraPorts() const noexcept {
        return (EffectiveEnabled() && mSupport != BuildSupport::Unsupported &&
                StarboardCtr::IsCoopPortScripted(1U))
                   ? 1U
                   : 0U;
    }

    void SetPort1Source(Port1SourceFn fn, void* context) noexcept {
        mPort1Source = (fn != nullptr) ? fn : &DefaultPort1Source;
        mPort1Context = context;
    }
    void SetPort1SampleSource(Port1SampleSourceFn fn, void* context) noexcept {
        mPort1SampleSource = fn;
        mPort1SampleContext = context;
    }
    // 3DS buttons P2 held on their own slot in the last poll.
    [[nodiscard]] uint32_t LastPort1OwnSlotHid() const noexcept { return mLastPort1OwnSlotHid; }

    void SetP1ZrSource(P1ZrSourceFn fn, void* context) noexcept {
        mP1ZrSource = (fn != nullptr) ? fn : &DefaultP1ZrSource;
        mP1ZrContext = context;
    }

    void SetP1ZlSource(P1ZlSourceFn fn, void* context) noexcept {
        mP1ZlSource = (fn != nullptr) ? fn : &DefaultP1ZlSource;
        mP1ZlContext = context;
    }

    // Player 1's single sideways Joy-Con A is currently mirrored into R as
    // Spin Jump while no physical R / ZR is held: the 2P Bubble chord (L + R)
    // then needs SL + SR, never SL + A.
    void SetP1SpinFromFaceOnly(bool spinOnlyFromFace) noexcept {
        mP1SpinFromFaceOnly.store(spinOnlyFromFace, std::memory_order_release);
    }
    [[nodiscard]] bool P1SpinFromFaceOnly() const noexcept {
        return mP1SpinFromFaceOnly.load(std::memory_order_acquire);
    }

    void SetP1SidewaysJoyCon(bool sideways) noexcept {
        mP1SidewaysJoyCon.store(sideways, std::memory_order_release);
    }
    [[nodiscard]] bool P1SidewaysJoyCon() const noexcept {
        return mP1SidewaysJoyCon.load(std::memory_order_acquire);
    }

    void SetReserveItemTrigger(Nsmb2ReserveItemTrigger trigger) noexcept {
        mReserveItemTrigger.store(static_cast<uint8_t>(trigger), std::memory_order_release);
    }
    [[nodiscard]] Nsmb2ReserveItemTrigger ReserveItemTrigger() const noexcept {
        return Nsmb2ReserveItemTriggerFromSettingIndex(
            static_cast<int>(mReserveItemTrigger.load(std::memory_order_acquire)));
    }

    void SetP1DpadUpSource(P1DpadUpSourceFn fn, void* context) noexcept {
        mP1DpadUpSource = (fn != nullptr) ? fn : &DefaultP1DpadUpSource;
        mP1DpadUpContext = context;
    }

    void SetP1RightStickSource(P1RightStickSourceFn fn, void* context) noexcept {
        mP1RightStickSource = (fn != nullptr) ? fn : &DefaultP1RightStickSource;
        mP1RightStickContext = context;
    }

    void SetP1CoursePausedSource(P1CoursePausedSourceFn fn, void* context) noexcept {
        mP1CoursePausedSource = (fn != nullptr) ? fn : &DefaultP1CoursePausedSource;
        mP1CoursePausedContext = context;
    }

    void SetWorldMapOverlayPauseSource(WorldMapOverlayPauseSourceFn fn, void* context) noexcept {
        mWorldMapOverlayPauseSource =
            (fn != nullptr) ? fn : &DefaultWorldMapOverlayPauseSource;
        mWorldMapOverlayPauseContext = context;
    }

    void SetGuestPauseMenuSource(GuestPauseMenuSourceFn fn, void* context) noexcept {
        mGuestPauseMenuSource = fn;
        mGuestPauseMenuContext = context;
    }

    void SetTwoControllersLinkedSource(TwoControllersLinkedFn fn, void* context) noexcept {
        mTwoControllersLinkedSource = (fn != nullptr) ? fn : &DefaultTwoControllersLinked;
        mTwoControllersLinkedContext = context;
    }

    void SetConnectedControllerCountSource(ConnectedControllerCountFn fn, void* context) noexcept {
        mConnectedControllerCountSource =
            (fn != nullptr) ? fn : &DefaultConnectedControllerCount;
        mConnectedControllerCountContext = context;
    }

    [[nodiscard]] bool WipeMgrPatched() const noexcept { return mStats.WipeMgrPatched; }
    [[nodiscard]] uint32_t WipeMgrCalcOrigPc() const noexcept {
        return (mBuild != nullptr) ? mBuild->Addresses.WipeMgrCalcOrigPc : 0U;
    }

    [[nodiscard]] bool ShouldUpdate() const noexcept {
        if (mSupport == BuildSupport::Unsupported) {
            return false;
        }
        return mSupport == BuildSupport::NotChecked || !mStats.TitleMatchPatched ||
               !mStats.TitleModePatched || !mStats.WipeMgrPatched || EffectiveEnabled() ||
               SoloCameraEnabled() || CameraDistanceActive() ||
               ReserveItemTrigger() != Nsmb2ReserveItemTrigger::DpadUp ||
               AlwaysReturnToMapEnabled() ||
               AlwaysSaveOnMapEnabled() || AutosaveAfterLevelEnabled() ||
               mStats.RootTaskPatched || mStats.CoursePausePatched ||
               mStats.MapPauseSavePatched || mStats.CourseSceneExecPatched ||
               mStats.PlayerObjExecPatched || mGuestCoopActive ||
               mPostRestoreCoopProbePending || mPostRestoreHookReconcilePending ||
               !PlayerCollisionEnabled() || mStats.PlayerCollisionHookPatched;
    }

    [[nodiscard]] bool HandlesPc(uint32_t pc) const noexcept {
        return pc == nsmb2_coop::kCoopMainLoopPreHookPc ||
               pc == nsmb2_coop::kCoopMidFramePreHookPc ||
               pc == nsmb2_coop::kCoopPackPacketPostPc ||
               pc == nsmb2_coop::kCoopTitleMatchBeginPc ||
               pc == nsmb2_coop::kCoopTitleMatchExecPc ||
               pc == nsmb2_coop::kCoopTitleMatchCheckPc ||
               pc == nsmb2_coop::kCoopTitleMatchFinishPc ||
               pc == nsmb2_coop::kCoopTitleModeExecPc ||
               pc == nsmb2_coop::kCoopTitleModeTickDonePc ||
               pc == nsmb2_coop::kCoopTitleModeFinishPc ||
               pc == nsmb2_coop::kCoopPlayerBodyCollideHookPc ||
               pc == nsmb2_coop::kCoopPlayerAttackCollideHookPc ||
               pc == nsmb2_coop::kCoopCoursePauseMainBeginPc ||
               pc == nsmb2_coop::kCoopCoursePauseMainBeginPostPc ||
               pc == nsmb2_coop::kCoopCoursePauseMainBeginDonePc ||
               pc == nsmb2_coop::kCoopCamCourseExecPc ||
               pc == nsmb2_coop::kCoopCamPlayerExecPc ||
               pc == nsmb2_coop::kQolMapPauseMainBeginPc ||
               pc == nsmb2_coop::kQolMapPauseMainBeginPostPc ||
               pc == nsmb2_coop::kQolMapPauseMainExecPc ||
               pc == nsmb2_coop::kQolMapPauseMainExecPostPc ||
               pc == nsmb2_coop::kQolAutosaveCopyPc ||
               pc == nsmb2_coop::kQolAutosaveStartPc ||
               pc == nsmb2_coop::kQolAutosaveDonePc;
    }

    [[nodiscard]] const char* CurrentModeMarker() const noexcept {
        if (!EffectiveEnabled() || mSupport == BuildSupport::Unsupported) {
            return "solo";
        }
        if (mStats.LastNetState == nsmb2_coop::kNetStateCoopActive) {
            return "coop_active";
        }
        return "coop_enabled";
    }

    void ResetIdleState() noexcept {
        if (mPackChain.Active() || mTitleMatchChain.Active() || mTitleModeChain.Active() ||
            mCoursePauseChain.Active() || mMapSaveChain.Active() || mAutosaveChain.Active()) {
            return;
        }
        mPendingMidFrameSync = false;
        mPendingNetData = 0U;
        mLastCourseReserveP1 = 0xFFU;
        mLastCourseReserveP2 = 0xFFU;
        mLastMapReserveP1 = 0xFFU;
        mLastMapReserveP2 = 0xFFU;
        mWasInNativePauseMenu = false;
        mP2PauseSuppressedHold = 0U;
        mPrevP2MenuHold = 0U;
        mSyncPausedStuckFrames = 0U;
        mReturnedFromCoopCourse = false;
        mPostCourseIdleFrames = 0U;
        mCameraAppliedThisFrame = false;
        mDynamicCamera.Reset();
        mStats.DynamicCameraActive = false;
        mStats.LastCameraZoom = 1.0F;
        mStats.PeakCameraZoom = 1.0F;
    }

    void NoteStateRestored() noexcept {
        mPackChain = {};
        mTitleMatchChain = {};
        mTitleModeChain = {};
        mCoursePauseChain = {};
        mMapSaveChain = {};
        mAutosaveChain = {};
        // Preserve mMapPauseQol & mMapPauseQolRodataScanned across savestate loads
        // and NSO Rewind (loaded code.bin .text/.rodata addresses never change within
        // a session, and a savestate captured with Always Save on Map = On already has
        // synthetic hook PCs in .rodata). Post-restore reconciliation below verifies
        // live .rodata slots (and recovers OrigPcs from .text on cross-restart loads).
        mBowserFlagSpoofed = false;
        mSavedBowserFlagAddr = 0U;
        mSavedBowserFlagOrig = 0U;
        mAutosaveInMainCourse = false;
        mAutosavePending = false;
        mAutosavePendingGameData = 0U;
        mAutosavePendingSaveMgr = 0U;
        mAutosavePendingSlot = 0U;
        mPendingTitleLayout = 0U;
        mPendingTitleModeCtrl = 0U;
        mPendingTitleModeChoice = 0U;
        mPendingMidFrameSync = false;
        mPendingNetData = 0U;
        mPendingP1Reserve = false;
        mPendingP1Bubble = false;
        mPendingP2Reserve = false;
        mPendingP2Bubble = false;
        mP2State = {};
        mPrevP2PauseHeld = false;
        mWasInNativePauseMenu = false;
        mP2PauseSuppressedHold = 0U;
        mPrevP2MenuHold = 0U;
        mLastCourseReserveP1 = 0xFFU;
        mLastCourseReserveP2 = 0xFFU;
        mLastMapReserveP1 = 0xFFU;
        mLastMapReserveP2 = 0xFFU;
        mP1ChordLatched = false;
        mP2ChordLatched = false;
        mPrevP1ZrHeld = false;
        mPrevP1ZlBit = 0U;
        mPrevP1DpadUpHeld = false;
        mPrevP2DpadUpHeld = false;
        mPrevP2SidewaysReserveHeld = false;
        mPrevP2SidewaysSpinHeld = false;
        mP2SidewaysReserveLatch = false;
        mP2SidewaysSpinLatch = false;
        mLastPort1R3Held = false;
        mP1SpinFromFaceOnly.store(false, std::memory_order_release);
        mTitleCoopSelected.store(false, std::memory_order_release);
        mWorldMapCoopSelected.store(false, std::memory_order_release);
        mWorldMapCoopDisabledPending.store(false, std::memory_order_release);
        mPendingWorldMapReload.store(false, std::memory_order_release);
        mPairingState.store(PairingState::Idle, std::memory_order_release);
        mSoloPairingState.store(PairingState::Idle, std::memory_order_release);
        mGuestCoopActive = false;
        mSyncPausedStuckFrames = 0U;
        mReturnedFromCoopCourse = false;
        mPostCourseIdleFrames = 0U;
        mPostRestoreCoopProbePending = true;
        mPostRestoreHookReconcilePending = true;
        mLiveCollisionPatched = false;
        mSyncedCollisionP1 = 0U;
        mSyncedCollisionP2 = 0U;
        mBuild = nullptr;
        mSupport = BuildSupport::NotChecked;
        mStats.Support = BuildSupport::NotChecked;
        mStats.Region = Nsmb2BuildRegion::Unknown;
        mStats.Enabled = EffectiveEnabled();
        mStats.RootTaskPatched = false;
        mStats.WipeMgrPatched = false;
        mStats.TitleMatchPatched = false;
        mStats.TitleModePatched = false;
        mStats.PlayerCollisionHookPatched = false;
        mStats.CoursePausePatched = false;
        mStats.MapPauseSavePatched = false;
        mStats.MapPauseQolResolved = mMapPauseQol.Resolved;
        mStats.CourseSceneExecPatched = false;
        mStats.PlayerObjExecPatched = false;
        mStats.DynamicCameraActive = false;
        mStats.LastCameraZoom = 1.0F;
        mStats.PeakCameraZoom = 1.0F;
        mStats.LastCameraSuspendReason =
            nsmb2_coop::Nsmb2DynamicCameraSuspendReason::NotInCoopCourse;
        mCameraAppliedThisFrame = false;
        mDynamicCamera.Reset();
    }

    // Returns true whenever build support or hook patch state changes (for concise logging).
    template <typename Memory>
    bool Update(Memory& memory) noexcept {
        const BuildSupport prevSupport = mSupport;
        const bool prevPatched = HooksPatched();
        const bool prevTitlePatched = mStats.TitleMatchPatched;
        const bool prevTitleModePatched = mStats.TitleModePatched;
        const bool prevCollisionPatched = mStats.PlayerCollisionHookPatched;
        const bool prevCoursePausePatched = mStats.CoursePausePatched;
        const bool prevMapPauseSavePatched = mStats.MapPauseSavePatched;
        const bool prevCamPatched =
            mStats.CourseSceneExecPatched && mStats.PlayerObjExecPatched;

        if (mSupport == BuildSupport::NotChecked) {
            const auto probe = nsmb2_coop::ProbeNsmb2CoopBuild(memory);
            if (probe.Status == nsmb2_coop::CoopSigProbe::Unreadable) {
                ++mStats.UnreadableChecks;
                return false;
            }
            if (probe.Status == nsmb2_coop::CoopSigProbe::Matched && probe.Build != nullptr) {
                mBuild = probe.Build;
                mSupport = BuildSupport::Supported;
                mStats.Region = mBuild->Region;
            } else {
                mBuild = nullptr;
                mSupport = BuildSupport::Unsupported;
                mStats.Region = Nsmb2BuildRegion::Unknown;
            }
            mStats.Support = mSupport;
        }

        if (mSupport != BuildSupport::Supported || mBuild == nullptr) {
            mPostRestoreCoopProbePending = false;
            mPostRestoreHookReconcilePending = false;
            return mSupport != prevSupport;
        }

        if (mMapPauseQol.Resolved && mMapPauseQol.Region != mBuild->Region) {
            mMapPauseQol = {};
            mMapPauseQolRodataScanned = false;
            mStats.MapPauseQolResolved = false;
        }

        // After loading a savestate taken during 2P Co-op (even with Settings
        // coop_enabled=0, e.g. Title or World Map Co-op), detect guest
        // NetGameMgr::mState != 0 and re-arm hooks before Frame 1 executes!
        if (mPostRestoreCoopProbePending) {
            mPostRestoreCoopProbePending = false;
            uint32_t netMgr = 0U;
            uint32_t restoredState = 0U;
            if (ReadGuestPtr(memory, mBuild->Addresses.NetGameMgrPtr, &netMgr) &&
                memory.Read32(netMgr + nsmb2_coop::Nsmb2CoopOffsets::kNetMgrState, &restoredState) &&
                restoredState != nsmb2_coop::kNetStateSolo) {
                mTitleCoopSelected.store(true, std::memory_order_release);
                mGuestCoopActive = true;
                mStats.Enabled = EffectiveEnabled();
            }
        }

        // Reconcile any .rodata / live ActivePhysics slots saved into a restored
        // savestate or NSO Rewind snapshot so toggled-off hooks (Always Save on Map,
        // Player Collision, Always Return to Map, Co-op/Camera) cleanly revert to
        // original .text PCs instead of stranding synthetic PCs in guest RAM.
        if (mPostRestoreHookReconcilePending) {
            mPostRestoreHookReconcilePending = false;
            ProbeRestoredGuestHooks(memory);
        }

        // Always intercept Title Menu "Co-op Play" (ScTitleMenu::State_EnterMatching)
        // on verified builds so clicking it never enters ScMatching / nwm::UDS thread 16,
        // and instead enables local 2P Couch Co-op and routes cleanly into File Select.
        // Skip redundant reads once immutable .rodata vtable slots are latched (cleared
        // cleanly by NoteStateRestored on any savestate load).
        if (!mStats.TitleMatchPatched) {
            const auto tmBeginSpec = TitleMatchBeginSlotSpec();
            const auto tmExecSpec = TitleMatchExecSlotSpec();
            const auto tm1 = starboard::coop::ApplySlotPatch(memory, tmBeginSpec);
            const auto tm2 = starboard::coop::ApplySlotPatch(memory, tmExecSpec);
            mStats.TitleMatchPatched = (tm1 == starboard::coop::SlotState::Patched &&
                                        tm2 == starboard::coop::SlotState::Patched);
            if (!mStats.TitleMatchPatched) {
                if (tm1 == starboard::coop::SlotState::Patched) {
                    (void)starboard::coop::RevertSlotPatch(memory, tmBeginSpec);
                }
                if (tm2 == starboard::coop::SlotState::Patched) {
                    (void)starboard::coop::RevertSlotPatch(memory, tmExecSpec);
                }
            }
        }

        // Always intercept ScTitleMenu::State_TitleModeSelect::exec on verified
        // builds so selecting Solo Play when 2+ controllers are connected prompts
        // Switch's 1P Controller Support Applet (zero overhead passthrough when <= 1).
        if (!mStats.TitleModePatched) {
            const auto modeExecSpec = TitleModeExecSlotSpec();
            const auto modeExecState = starboard::coop::ApplySlotPatch(memory, modeExecSpec);
            mStats.TitleModePatched = (modeExecState == starboard::coop::SlotState::Patched);
        }

        const auto rootSpec = RootTaskSlotSpec();
        const auto coursePauseSpec = CoursePauseMainBeginSlotSpec();
        const auto courseExecSpec = CourseSceneExecSlotSpec();
        const auto playerExecSpec = PlayerObjExecSlotSpec();

        // Keep WipeMgr::calc patched on verified builds so 1P solo mode also gets
        // NSMBUD controls (ZL Ground Pound / Crouch, ZR Spin / World Next).
        if (!mStats.WipeMgrPatched) {
            const auto wipeSpec = WipeMgrSlotSpec();
            const auto wipeState = starboard::coop::ApplySlotPatch(memory, wipeSpec);
            mStats.WipeMgrPatched = (wipeState == starboard::coop::SlotState::Patched);
        }

        const bool wantCoopHooks = EffectiveEnabled() || mGuestCoopActive;
        const bool wantCoursePauseHook = wantCoopHooks || AlwaysReturnToMapEnabled();
        // Camera distance arms the StageCamera hooks in Solo courses too.
        const bool wantCameraHooks = wantCoopHooks || SoloCameraEnabled() || CameraDistanceActive();

        if (wantCoopHooks) {
            if (mStats.WipeMgrPatched) {
                if (!mStats.RootTaskPatched) {
                    const auto s1 = starboard::coop::ApplySlotPatch(memory, rootSpec);
                    mStats.RootTaskPatched = (s1 == starboard::coop::SlotState::Patched);
                }
            } else {
                mStats.RootTaskPatched = false;
            }
        } else {
            if (!mPackChain.Active() && mStats.RootTaskPatched) {
                const auto s1 = starboard::coop::RevertSlotPatch(memory, rootSpec);
                mStats.RootTaskPatched = (s1 == starboard::coop::SlotState::Patched);
            }
        }

        if (wantCoursePauseHook) {
            if (!mStats.CoursePausePatched) {
                const auto cpState = starboard::coop::ApplySlotPatch(memory, coursePauseSpec);
                mStats.CoursePausePatched = (cpState == starboard::coop::SlotState::Patched);
            }
        } else {
            if (!mCoursePauseChain.Active() && mStats.CoursePausePatched) {
                const auto cpState = starboard::coop::RevertSlotPatch(memory, coursePauseSpec);
                mStats.CoursePausePatched = (cpState == starboard::coop::SlotState::Patched);
            }
        }

        // Dynamic fail-closed resolution of MapPauseMgr vtable + SaveMgr calls
        // (verified ARM32 opcode fingerprints across all 10 worldwide ROMs).
        const bool wantMapPauseQol = AlwaysSaveOnMapEnabled() || AutosaveAfterLevelEnabled();
        if (wantMapPauseQol && !mMapPauseQol.Resolved) {
            TryResolveMapPauseQol(memory);
            mStats.MapPauseQolResolved = mMapPauseQol.Resolved;
        }
        if (AlwaysSaveOnMapEnabled() && mMapPauseQol.Resolved) {
            if (!mStats.MapPauseSavePatched) {
                const auto mpBeginSpec = MapPauseMainBeginSlotSpec();
                const auto mpExecSpec = MapPauseMainExecSlotSpec();
                const auto s1 = starboard::coop::ApplySlotPatch(memory, mpBeginSpec);
                const auto s2 = starboard::coop::ApplySlotPatch(memory, mpExecSpec);
                mStats.MapPauseSavePatched =
                    (s1 == starboard::coop::SlotState::Patched &&
                     s2 == starboard::coop::SlotState::Patched);
                if (!mStats.MapPauseSavePatched) {
                    if (s1 == starboard::coop::SlotState::Patched) {
                        (void)starboard::coop::RevertSlotPatch(memory, mpBeginSpec);
                    }
                    if (s2 == starboard::coop::SlotState::Patched) {
                        (void)starboard::coop::RevertSlotPatch(memory, mpExecSpec);
                    }
                }
            }
        } else if (!mMapSaveChain.Active() && mStats.MapPauseSavePatched && mMapPauseQol.Resolved) {
            const auto mpBeginSpec = MapPauseMainBeginSlotSpec();
            const auto mpExecSpec = MapPauseMainExecSlotSpec();
            const auto s1 = starboard::coop::RevertSlotPatch(memory, mpBeginSpec);
            const auto s2 = starboard::coop::RevertSlotPatch(memory, mpExecSpec);
            mStats.MapPauseSavePatched =
                (s1 == starboard::coop::SlotState::Patched ||
                 s2 == starboard::coop::SlotState::Patched);
        }

        if (wantCameraHooks) {
            if (!mStats.CourseSceneExecPatched) {
                const auto csState = starboard::coop::ApplySlotPatch(memory, courseExecSpec);
                mStats.CourseSceneExecPatched = (csState == starboard::coop::SlotState::Patched);
            }
            if (!mStats.PlayerObjExecPatched) {
                const auto poState = starboard::coop::ApplySlotPatch(memory, playerExecSpec);
                mStats.PlayerObjExecPatched = (poState == starboard::coop::SlotState::Patched);
            }
        } else {
            if (mDynamicCamera.HasSavedNativeState()) {
                mDynamicCamera.RestoreSavedNativeStageCamera(
                    memory, mBuild->Addresses.StageCameraPtr);
            }
            mDynamicCamera.Reset();
            mCameraAppliedThisFrame = false;
            mStats.DynamicCameraActive = false;
            mStats.LastCameraZoom = 1.0F;
            mStats.PeakCameraZoom = 1.0F;
            if (mStats.CourseSceneExecPatched) {
                const auto csState = starboard::coop::RevertSlotPatch(memory, courseExecSpec);
                mStats.CourseSceneExecPatched = (csState == starboard::coop::SlotState::Patched);
            }
            if (mStats.PlayerObjExecPatched) {
                const auto poState = starboard::coop::RevertSlotPatch(memory, playerExecSpec);
                mStats.PlayerObjExecPatched = (poState == starboard::coop::SlotState::Patched);
            }
        }

        // Wonder-style Player collision toggle (default: Vanilla / enabled).
        // When Off, patch the 3 PlayerObject ActivePhysics .rodata template
        // callbacks AND live spawned players' 4 ActivePhysics + 0x3C callbacks
        // so toggling takes effect immediately mid-course; when Vanilla, revert
        // once and skip all PlayerMgr/ActivePhysics reads (0 reads/frame idle!).
        const bool wantCollisionBypass = !PlayerCollisionEnabled();
        const auto bodySpec = PlayerBodyCollideSlotSpec();
        const auto atkSpec = PlayerAttackCollideSlotSpec();
        const auto bubSpec = PlayerBubbleCollideSlotSpec();
        if (wantCollisionBypass) {
            if (!mStats.PlayerCollisionHookPatched) {
                const auto c1 = starboard::coop::ApplySlotPatch(memory, bodySpec);
                const auto c2 = starboard::coop::ApplySlotPatch(memory, atkSpec);
                const auto c3 = starboard::coop::ApplySlotPatch(memory, bubSpec);
                mStats.PlayerCollisionHookPatched =
                    (c1 == starboard::coop::SlotState::Patched &&
                     c2 == starboard::coop::SlotState::Patched &&
                     c3 == starboard::coop::SlotState::Patched);
                if (!mStats.PlayerCollisionHookPatched) {
                    if (c1 == starboard::coop::SlotState::Patched) {
                        (void)starboard::coop::RevertSlotPatch(memory, bodySpec);
                    }
                    if (c2 == starboard::coop::SlotState::Patched) {
                        (void)starboard::coop::RevertSlotPatch(memory, atkSpec);
                    }
                    if (c3 == starboard::coop::SlotState::Patched) {
                        (void)starboard::coop::RevertSlotPatch(memory, bubSpec);
                    }
                }
            }
            if (mStats.PlayerCollisionHookPatched) {
                SyncLivePlayerCollisionCallbacks(memory, true);
                mLiveCollisionPatched = true;
            }
        } else {
            if (mStats.PlayerCollisionHookPatched) {
                (void)starboard::coop::RevertSlotPatch(memory, bodySpec);
                (void)starboard::coop::RevertSlotPatch(memory, atkSpec);
                (void)starboard::coop::RevertSlotPatch(memory, bubSpec);
                mStats.PlayerCollisionHookPatched = false;
            }
            if (mLiveCollisionPatched) {
                SyncLivePlayerCollisionCallbacks(memory, false);
                mLiveCollisionPatched = false;
                mSyncedCollisionP1 = 0U;
                mSyncedCollisionP2 = 0U;
            }
        }

        const bool curCamPatched =
            mStats.CourseSceneExecPatched && mStats.PlayerObjExecPatched;
        return (mSupport != prevSupport) || (HooksPatched() != prevPatched) ||
               (mStats.TitleMatchPatched != prevTitlePatched) ||
               (mStats.TitleModePatched != prevTitleModePatched) ||
               (mStats.PlayerCollisionHookPatched != prevCollisionPatched) ||
               (mStats.CoursePausePatched != prevCoursePausePatched) ||
               (mStats.MapPauseSavePatched != prevMapPauseSavePatched) ||
               (curCamPatched != prevCamPatched);
    }

    template <typename GuestState, typename Memory>
    bool ExecuteHook(uint32_t pc, GuestState& state, Memory& memory, uint32_t* nextPc) noexcept {
        if (!HandlesPc(pc) || state.r == nullptr || mBuild == nullptr) {
            return false;
        }
        uint32_t target = 0U;
        if (pc == nsmb2_coop::kCoopMainLoopPreHookPc) {
            target = OnMainLoopPre(memory);
        } else if (pc == nsmb2_coop::kCoopMidFramePreHookPc) {
            target = OnMidFramePre(state.r, memory);
        } else if (pc == nsmb2_coop::kCoopPackPacketPostPc) {
            target = OnPackPacketPost(state.r, memory);
        } else if (pc == nsmb2_coop::kCoopTitleMatchBeginPc) {
            target = OnTitleMatchBegin(state.r, memory);
        } else if (pc == nsmb2_coop::kCoopTitleMatchExecPc) {
            target = OnTitleMatchExec(state.r, memory);
        } else if (pc == nsmb2_coop::kCoopTitleMatchCheckPc) {
            target = OnTitleMatchCheck(state.r);
        } else if (pc == nsmb2_coop::kCoopTitleMatchFinishPc) {
            target = OnTitleMatchFinish(state.r, memory);
        } else if (pc == nsmb2_coop::kCoopTitleModeExecPc) {
            target = OnTitleModeExec(state.r, memory);
        } else if (pc == nsmb2_coop::kCoopTitleModeTickDonePc) {
            target = OnTitleModeTickDone(state.r);
        } else if (pc == nsmb2_coop::kCoopTitleModeFinishPc) {
            target = OnTitleModeFinish(state.r, memory);
        } else if (pc == nsmb2_coop::kCoopPlayerBodyCollideHookPc) {
            target = OnPlayerCollideHook(
                state.r, memory, mBuild->Addresses.PlayerBodyCollideOrigPc);
        } else if (pc == nsmb2_coop::kCoopPlayerAttackCollideHookPc) {
            target = OnPlayerCollideHook(
                state.r, memory, mBuild->Addresses.PlayerAttackCollideOrigPc);
        } else if (pc == nsmb2_coop::kCoopCoursePauseMainBeginPc) {
            target = OnCoursePauseMainBegin(state.r, memory);
        } else if (pc == nsmb2_coop::kCoopCoursePauseMainBeginPostPc) {
            target = OnCoursePauseMainBeginPost(state.r, memory);
        } else if (pc == nsmb2_coop::kCoopCoursePauseMainBeginDonePc) {
            target = OnCoursePauseMainBeginDone(state.r);
        } else if (pc == nsmb2_coop::kCoopCamPlayerExecPc) {
            target = OnDynamicCameraHookPre(memory, mBuild->Addresses.PlayerObjExecOrigPc);
        } else if (pc == nsmb2_coop::kCoopCamCourseExecPc) {
            target = OnDynamicCameraHookPre(memory, mBuild->Addresses.CourseSceneExecOrigPc);
        } else if (pc == nsmb2_coop::kQolMapPauseMainBeginPc) {
            if (!mMapPauseQol.Resolved) {
                TryResolveMapPauseQol(memory, false);
                mStats.MapPauseQolResolved = mMapPauseQol.Resolved;
            }
            target = OnQolMapPauseMainPre(
                state.r, memory, mMapPauseQol.MainBeginOrigPc,
                nsmb2_coop::kQolMapPauseMainBeginPostPc);
        } else if (pc == nsmb2_coop::kQolMapPauseMainBeginPostPc) {
            target = OnQolMapPauseMainPost(state.r, memory);
        } else if (pc == nsmb2_coop::kQolMapPauseMainExecPc) {
            if (!mMapPauseQol.Resolved) {
                TryResolveMapPauseQol(memory, false);
                mStats.MapPauseQolResolved = mMapPauseQol.Resolved;
            }
            target = OnQolMapPauseMainPre(
                state.r, memory, mMapPauseQol.MainExecOrigPc,
                nsmb2_coop::kQolMapPauseMainExecPostPc);
        } else if (pc == nsmb2_coop::kQolMapPauseMainExecPostPc) {
            target = OnQolMapPauseMainPost(state.r, memory);
        } else if (pc == nsmb2_coop::kQolAutosaveCopyPc) {
            target = OnQolAutosaveCopy(state.r);
        } else if (pc == nsmb2_coop::kQolAutosaveStartPc) {
            target = OnQolAutosaveStart(state.r);
        } else if (pc == nsmb2_coop::kQolAutosaveDonePc) {
            target = OnQolAutosaveDone(state.r);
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
        if (!EffectiveEnabled() && mSupport == BuildSupport::NotChecked && mStats.MainLoopHooks == 0U) {
            return 0U;
        }
        if (mSupport == BuildSupport::Unsupported) {
            const int n = std::snprintf(out, size, "nsmb2_coop=0 coop_build=unsupported");
            return n > 0 ? (static_cast<size_t>(n) < size ? static_cast<size_t>(n) : (size - 1U))
                         : 0U;
        }
        const int n = std::snprintf(
            out, size,
            "nsmb2_coop=%d coop_state=%u scene=%u p2_frames=%llu packs=%llu "
            "p_mask=0x%X p1=0x%08X p2=0x%08X bub=%llu/%llu res=%llu/%llu redir=%llu "
            "cam_dyn=%d cam_zoom=%.2f cam_peak=%.2f",
            (EffectiveEnabled() && HooksPatched()) ? 1 : 0,
            mStats.LastNetState,
            static_cast<unsigned>(mStats.LastSceneId),
            static_cast<unsigned long long>(mStats.P2JoinedFrames),
            static_cast<unsigned long long>(mStats.PacketsPacked),
            static_cast<unsigned>(mStats.LastActiveMask),
            mStats.LastP1Ptr,
            mStats.LastP2Ptr,
            static_cast<unsigned long long>(mStats.P1Bubbles),
            static_cast<unsigned long long>(mStats.P2Bubbles),
            static_cast<unsigned long long>(mStats.P1ReserveItems),
            static_cast<unsigned long long>(mStats.P2ReserveItems),
            static_cast<unsigned long long>(mStats.TitleCoopRedirects),
            mStats.DynamicCameraActive ? 1 : 0,
            static_cast<double>(mStats.LastCameraZoom),
            static_cast<double>(mStats.PeakCameraZoom));
        if (n <= 0) {
            return 0U;
        }
        return static_cast<size_t>(n) < size ? static_cast<size_t>(n) : (size - 1U);
    }

  private:
    [[nodiscard]] starboard::coop::SlotPatchSpec RootTaskSlotSpec() const noexcept {
        return {
            mBuild->Addresses.RootTaskCalcVtableSlot,
            mBuild->Addresses.RootTaskCalcOrigPc,
            nsmb2_coop::kCoopMainLoopPreHookPc,
        };
    }

    [[nodiscard]] starboard::coop::SlotPatchSpec WipeMgrSlotSpec() const noexcept {
        return {
            mBuild->Addresses.WipeMgrCalcVtableSlot,
            mBuild->Addresses.WipeMgrCalcOrigPc,
            nsmb2_coop::kCoopMidFramePreHookPc,
        };
    }

    [[nodiscard]] starboard::coop::SlotPatchSpec TitleMatchBeginSlotSpec() const noexcept {
        return {
            mBuild->Addresses.TitleMatchBeginSlot,
            mBuild->Addresses.TitleMatchBeginOrigPc,
            nsmb2_coop::kCoopTitleMatchBeginPc,
        };
    }

    [[nodiscard]] starboard::coop::SlotPatchSpec TitleMatchExecSlotSpec() const noexcept {
        return {
            mBuild->Addresses.TitleMatchExecSlot,
            mBuild->Addresses.TitleMatchExecOrigPc,
            nsmb2_coop::kCoopTitleMatchExecPc,
        };
    }

    [[nodiscard]] starboard::coop::SlotPatchSpec TitleModeExecSlotSpec() const noexcept {
        return {
            mBuild->Addresses.TitleModeExecSlot,
            mBuild->Addresses.TitleModeExecOrigPc,
            nsmb2_coop::kCoopTitleModeExecPc,
        };
    }

    [[nodiscard]] starboard::coop::SlotPatchSpec PlayerBodyCollideSlotSpec() const noexcept {
        return {
            mBuild->Addresses.PlayerBodyCollideSlot,
            mBuild->Addresses.PlayerBodyCollideOrigPc,
            nsmb2_coop::kCoopPlayerBodyCollideHookPc,
        };
    }

    [[nodiscard]] starboard::coop::SlotPatchSpec PlayerAttackCollideSlotSpec() const noexcept {
        return {
            mBuild->Addresses.PlayerAttackCollideSlot,
            mBuild->Addresses.PlayerAttackCollideOrigPc,
            nsmb2_coop::kCoopPlayerAttackCollideHookPc,
        };
    }

    [[nodiscard]] starboard::coop::SlotPatchSpec PlayerBubbleCollideSlotSpec() const noexcept {
        return {
            mBuild->Addresses.PlayerBubbleCollideSlot,
            mBuild->Addresses.PlayerBubbleCollideOrigPc,
            nsmb2_coop::kCoopPlayerBodyCollideHookPc,
        };
    }

    [[nodiscard]] starboard::coop::SlotPatchSpec CoursePauseMainBeginSlotSpec() const noexcept {
        return {
            mBuild->Addresses.CoursePauseMainBeginSlot,
            mBuild->Addresses.CoursePauseMainBeginOrigPc,
            nsmb2_coop::kCoopCoursePauseMainBeginPc,
        };
    }

    [[nodiscard]] starboard::coop::SlotPatchSpec CourseSceneExecSlotSpec() const noexcept {
        return {
            mBuild->Addresses.CourseSceneExecVtableSlot,
            mBuild->Addresses.CourseSceneExecOrigPc,
            nsmb2_coop::kCoopCamCourseExecPc,
        };
    }

    [[nodiscard]] starboard::coop::SlotPatchSpec PlayerObjExecSlotSpec() const noexcept {
        return {
            mBuild->Addresses.PlayerObjExecVtableSlot,
            mBuild->Addresses.PlayerObjExecOrigPc,
            nsmb2_coop::kCoopCamPlayerExecPc,
        };
    }

    // Dynamic Couch Co-op Camera pre-hook (invoked at entry to PlayerObject::execute
    // and CourseScene::execute, strictly after StageCamera::execute() has completed
    // for the current frame and strictly before PlayerObject::checkOffscreenBubble
    // and CourseScene::execute -> CourseViewRect::updateCamera!).
    // Guarded by mCameraAppliedThisFrame (reset in OnMainLoopPre) so the solver runs
    // strictly once per frame even with 2 PlayerObjects + CourseScene executing.
    template <typename Memory>
    uint32_t OnDynamicCameraHookPre(Memory& mem, uint32_t origPc) noexcept {
        if (mCameraAppliedThisFrame) {
            return origPc;
        }
        mCameraAppliedThisFrame = true;

        const auto& kAddr = mBuild->Addresses;
        const bool inCoopCourse =
            mGuestCoopActive &&
            mStats.LastNetState == nsmb2_coop::kNetStateCoopActive &&
            static_cast<nsmb2_coop::Nsmb2SceneId>(mStats.LastSceneId) ==
                nsmb2_coop::Nsmb2SceneId::Course;
        bool inCourse = inCoopCourse;
        if (!inCourse && (SoloCameraEnabled() || CameraDistanceActive())) {
            uint16_t rawSceneId = mStats.LastSceneId;
            if (mem.Read16(
                    kAddr.SceneMgrStateAddr + nsmb2_coop::Nsmb2CoopOffsets::kSceneMgrCurrentId,
                    &rawSceneId)) {
                mStats.LastSceneId = rawSceneId;
            }
            inCourse = (static_cast<nsmb2_coop::Nsmb2SceneId>(mStats.LastSceneId) ==
                        nsmb2_coop::Nsmb2SceneId::Course);
        }

        nsmb2_coop::Nsmb2DynamicCameraInput camIn{};
        if (!nsmb2_coop::Nsmb2DynamicCoopCamera::ReadGuestCameraInput(
                mem, kAddr, inCoopCourse, DynamicCameraEnabled(), &camIn, inCourse)) {
            mDynamicCamera.Reset();
            mStats.DynamicCameraActive = false;
            mStats.LastCameraZoom = 1.0F;
            mStats.LastCameraSuspendReason =
                nsmb2_coop::Nsmb2DynamicCameraSuspendReason::NotInCoopCourse;
            return origPc;
        }

        // Camera distance (Normal / Far / Very far) for Solo AND 2P Co-op.
        camIn.DistanceZoom =
            nsmb2_coop::Nsmb2DynamicCoopCamera::DistanceZoomForSetting(CameraDistance());

        // Right-Stick course camera panning is disabled (matching NSMBUD's
        // automatic course camera framing; keeps 2P dynamic zoom and 16:9
        // narrow-room horizontal centering untouched).
        camIn.PeekStickX = 0.0F;
        camIn.PeekStickY = 0.0F;

        const auto camOut = mDynamicCamera.Step(camIn);
        mStats.DynamicCameraActive = camOut.Active;
        mStats.LastCameraZoom = camOut.Zoom;
        if (camOut.Active && camOut.Zoom > mStats.PeakCameraZoom) {
            mStats.PeakCameraZoom = camOut.Zoom;
        }
        mStats.LastCameraSuspendReason = camOut.SuspendReason;
        if (camOut.ApplyWrite &&
            mDynamicCamera.WriteStageCameraDynamicRect(
                mem, camIn.StageCameraAddr, camIn.ZoneMaxZoom, camIn.NativeZoom, camOut)) {
            ++mStats.DynamicCameraFrames;
        }
        return origPc;
    }

    // Course Pause Menu State_MainMenu::begin hook (0x005BE378 -> 0xFFFF0270):
    // Vanilla NSMB2 disables "Return to Map" (button ID 8) on any uncleared Main
    // Game course (clearFlags & 0x0F == 0) or Toad House (AreaTask + 0x4D != 0).
    // In active 2P Co-op on normal Main Game courses (ScCourse + 0x5C == 0 and
    // AreaTask + 0x4D == 0), invoke CommonWindowA::setButtonDisabled(cw, 8, 0)
    // right after vanilla begin() so Co-op players can always Return to Map
    // cleanly via NSMB2's native barrier-7 lockstep exit path.
    template <typename Memory>
    uint32_t OnCoursePauseMainBegin(uint32_t* r, Memory& mem) noexcept {
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        const auto& kAddr = mBuild->Addresses;
        if ((!mGuestCoopActive && !AlwaysReturnToMapEnabled()) || mCoursePauseChain.Active()) {
            return kAddr.CoursePauseMainBeginOrigPc;
        }
        uint32_t scCourse = 0U;
        uint8_t gameMode = 0xFFU;
        if (!ReadGuestPtr(mem, kAddr.ScCoursePtr, &scCourse) ||
            !mem.Read8(scCourse + Off::kScCourseGameMode, &gameMode) ||
            gameMode != 0U) {
            return kAddr.CoursePauseMainBeginOrigPc;
        }
        uint32_t areaTask = 0U;
        uint8_t toadHouseFlag = 0U;
        if (ReadGuestPtr(mem, kAddr.AreaTaskPtr, &areaTask) &&
            mem.Read8(areaTask + Off::kAreaTaskToadHouseFlag, &toadHouseFlag) &&
            toadHouseFlag != 0U) {
            return kAddr.CoursePauseMainBeginOrigPc;
        }
        if (!mCoursePauseChain.Begin(r, r[14], 0U)) {
            ++mStats.ChainFaults;
            return kAddr.CoursePauseMainBeginOrigPc;
        }
        const std::array<uint32_t, 1U> args{r[0]};
        const uint32_t callPc = mCoursePauseChain.Call(
            r, kAddr.CoursePauseMainBeginOrigPc,
            nsmb2_coop::kCoopCoursePauseMainBeginPostPc, args);
        if (callPc == 0U) {
            ++mStats.ChainFaults;
            (void)mCoursePauseChain.Finish(r, true);
            return kAddr.CoursePauseMainBeginOrigPc;
        }
        return callPc;
    }

    template <typename Memory>
    uint32_t OnCoursePauseMainBeginPost(uint32_t* r, Memory& mem) noexcept {
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        const auto& kAddr = mBuild->Addresses;
        if (!mCoursePauseChain.Active()) {
            ++mStats.ChainFaults;
            return 0U;
        }
        (void)mCoursePauseChain.Returned(r);
        uint32_t cw = 0U;
        if (!ReadGuestPtr(mem, kAddr.CommonWindowAPtr, &cw)) {
            return mCoursePauseChain.Finish(r, true);
        }
        const std::array<uint32_t, 3U> args{cw, Off::kCommonWindowBtnReturnToMap, 0U};
        const uint32_t callPc = mCoursePauseChain.Call(
            r, kAddr.CommonWindowSetBtnDisabledPc,
            nsmb2_coop::kCoopCoursePauseMainBeginDonePc, args);
        if (callPc == 0U) {
            ++mStats.ChainFaults;
            return mCoursePauseChain.Finish(r, true);
        }
        return callPc;
    }

    uint32_t OnCoursePauseMainBeginDone(uint32_t* r) noexcept {
        if (!mCoursePauseChain.Active()) {
            ++mStats.ChainFaults;
            return 0U;
        }
        (void)mCoursePauseChain.Returned(r);
        ++mStats.CoopReturnToMapEnabled;
        return mCoursePauseChain.Finish(r, true);
    }

    struct MapPauseQolTargets {
        bool Resolved = false;
        Nsmb2BuildRegion Region = Nsmb2BuildRegion::Unknown;
        uint32_t MainBeginSlot = 0U;
        uint32_t MainBeginOrigPc = 0U;
        uint32_t MainExecSlot = 0U;
        uint32_t MainExecOrigPc = 0U;
        uint32_t PrepareSavePc = 0U;
        uint32_t CopyToSaveBufferPc = 0U;
        uint32_t StartSavePc = 0U;
    };

    [[nodiscard]] static constexpr uint32_t DecodeArmBlTarget(
        uint32_t instrPc, uint32_t word) noexcept {
        if ((word & 0xFF000000U) != 0xEB000000U) {
            return 0U;
        }
        int32_t imm24 = static_cast<int32_t>(word & 0x00FFFFFFU);
        if ((imm24 & 0x00800000) != 0) {
            imm24 |= static_cast<int32_t>(0xFF000000U);
        }
        return static_cast<uint32_t>(
            static_cast<int64_t>(instrPc) + 8LL + (static_cast<int64_t>(imm24) << 2));
    }

    [[nodiscard]] starboard::coop::SlotPatchSpec MapPauseMainBeginSlotSpec() const noexcept {
        return {
            mMapPauseQol.MainBeginSlot,
            mMapPauseQol.MainBeginOrigPc,
            nsmb2_coop::kQolMapPauseMainBeginPc,
        };
    }

    [[nodiscard]] starboard::coop::SlotPatchSpec MapPauseMainExecSlotSpec() const noexcept {
        return {
            mMapPauseQol.MainExecSlot,
            mMapPauseQol.MainExecOrigPc,
            nsmb2_coop::kQolMapPauseMainExecPc,
        };
    }

    template <typename Memory>
    void ProbeRestoredGuestHooks(const Memory& mem) noexcept {
        if (mBuild == nullptr) {
            return;
        }
        const auto& kAddr = mBuild->Addresses;
        uint32_t w = 0U;
        if (mem.Read32(kAddr.RootTaskCalcVtableSlot, &w) &&
            w == nsmb2_coop::kCoopMainLoopPreHookPc) {
            mStats.RootTaskPatched = true;
        }
        if (mem.Read32(kAddr.CoursePauseMainBeginSlot, &w) &&
            w == nsmb2_coop::kCoopCoursePauseMainBeginPc) {
            mStats.CoursePausePatched = true;
        }
        if (mem.Read32(kAddr.CourseSceneExecVtableSlot, &w) &&
            w == nsmb2_coop::kCoopCamCourseExecPc) {
            mStats.CourseSceneExecPatched = true;
        }
        if (mem.Read32(kAddr.PlayerObjExecVtableSlot, &w) &&
            w == nsmb2_coop::kCoopCamPlayerExecPc) {
            mStats.PlayerObjExecPatched = true;
        }

        const bool wantCollisionBypass = !PlayerCollisionEnabled();
        uint32_t cBody = 0U;
        uint32_t cAtk = 0U;
        uint32_t cBub = 0U;
        const bool bodyPatched = mem.Read32(kAddr.PlayerBodyCollideSlot, &cBody) &&
                                 cBody == nsmb2_coop::kCoopPlayerBodyCollideHookPc;
        const bool atkPatched = mem.Read32(kAddr.PlayerAttackCollideSlot, &cAtk) &&
                                cAtk == nsmb2_coop::kCoopPlayerAttackCollideHookPc;
        const bool bubPatched = mem.Read32(kAddr.PlayerBubbleCollideSlot, &cBub) &&
                                cBub == nsmb2_coop::kCoopPlayerBodyCollideHookPc;
        mStats.PlayerCollisionHookPatched = wantCollisionBypass
            ? (bodyPatched && atkPatched && bubPatched)
            : (bodyPatched || atkPatched || bubPatched);
        if (!wantCollisionBypass) {
            // Run a single one-shot live ActivePhysics callback scrub on the restore
            // frame so savestates captured with PlayerCollision == Off restore vanilla
            // callbacks on already-spawned players immediately.
            mLiveCollisionPatched = true;
        }

        const bool wantMapPauseQol = AlwaysSaveOnMapEnabled() || AutosaveAfterLevelEnabled();
        if (!mMapPauseQol.Resolved) {
            TryResolveMapPauseQol(mem, !wantMapPauseQol);
            mStats.MapPauseQolResolved = mMapPauseQol.Resolved;
        }
        if (mMapPauseQol.Resolved) {
            uint32_t wBegin = 0U;
            uint32_t wExec = 0U;
            const bool beginPatched = mem.Read32(mMapPauseQol.MainBeginSlot, &wBegin) &&
                                      wBegin == nsmb2_coop::kQolMapPauseMainBeginPc;
            const bool execPatched = mem.Read32(mMapPauseQol.MainExecSlot, &wExec) &&
                                     wExec == nsmb2_coop::kQolMapPauseMainExecPc;
            mStats.MapPauseSavePatched = AlwaysSaveOnMapEnabled()
                ? (beginPatched && execPatched)
                : (beginPatched || execPatched);
        }
    }

    // Dynamically discovers and opcode-verifies MapPauseMgr's vtable slots
    // (+0x44 State_MainMenu::begin, +0x48 State_MainMenu::exec) and permanent
    // save chain (prepareSave / copyToSaveBuffer / startSave inside +0x90
    // State_Saving::exec) across all 10 worldwide ROMs. Fails closed on any
    // address or instruction mismatch.
    // Checks [MapPauseMgr + 0x4C] (live MapPauseMenu*) first and falls back to a
    // one-shot .rodata vtable scan so both AlwaysSaveOnMap and AutosaveAfterLevel
    // resolve cleanly on Frame 0 before the player ever opens World Map Pause.
    // Also handles cross-restart savestates whose .rodata slots already hold
    // kQolMapPauseMainBeginPc / kQolMapPauseMainExecPc by uniquely recovering the
    // original .text PCs adjacent to the verified State_Saving::exec method.
    template <typename Memory>
    void TryResolveMapPauseQol(const Memory& mem, bool onlyPatchedSlots = false) noexcept {
        if (mBuild == nullptr || mMapPauseQol.Resolved) {
            return;
        }
        const Nsmb2UiAddressTable* uiAddrs = FindNsmb2UiAddresses(mBuild->Region);
        if (uiAddrs == nullptr || !uiAddrs->Supported || uiAddrs->MapPauseMgrInstance == 0U) {
            return;
        }
        const Nsmb2BuildInfo* buildInfo = nullptr;
        for (const auto& b : kNsmb2KnownBuilds) {
            if (b.Region == mBuild->Region) {
                buildInfo = &b;
                break;
            }
        }
        if (buildInfo == nullptr) {
            return;
        }
        const uint32_t textStart = buildInfo->Segments.TextAddress;
        const uint32_t textEnd = textStart + buildInfo->Segments.TextSize;
        const auto isTextPc = [&](uint32_t pc) noexcept -> bool {
            return (pc & 3U) == 0U && pc >= textStart && pc + 0x30U <= textEnd;
        };
        const auto isRodataSlot = [&](uint32_t addr) noexcept -> bool {
            return (addr & 3U) == 0U &&
                   addr >= buildInfo->Segments.RodataAddress &&
                   addr + 4U <= buildInfo->Segments.RodataAddress + buildInfo->Segments.RodataSize;
        };
        const auto matchesMainBeginOpcodes = [&](uint32_t pc) noexcept -> bool {
            if (!isTextPc(pc)) {
                return false;
            }
            uint32_t b0 = 0U, b18 = 0U;
            return mem.Read32(pc + 0x00U, &b0) && b0 == 0xE92D4FF0U &&
                   mem.Read32(pc + 0x18U, &b18) && b18 == 0xE5C0702CU;
        };
        const auto matchesMainExecOpcodes = [&](uint32_t pc) noexcept -> bool {
            if (!isTextPc(pc)) {
                return false;
            }
            uint32_t e0 = 0U, e1c = 0U, e24 = 0U, e2c = 0U;
            return mem.Read32(pc + 0x00U, &e0) && e0 == 0xE92D4070U &&
                   mem.Read32(pc + 0x1CU, &e1c) && e1c == 0xE3500006U &&
                   mem.Read32(pc + 0x24U, &e24) && e24 == 0xE3500008U &&
                   mem.Read32(pc + 0x2CU, &e2c) && e2c == 0xE350000AU;
        };
        const auto resolveUniqueTextMatch = [&](uint32_t centerPc, auto&& matcher) noexcept -> uint32_t {
            const std::array<uint32_t, 2U> kRadii{{0x800U, 0x4000U}};
            for (const uint32_t radius : kRadii) {
                const uint32_t winStart =
                    (centerPc > textStart + radius) ? ((centerPc - radius) & ~3U) : textStart;
                const uint32_t winLimit =
                    (centerPc + radius < textEnd - 0x30U) ? (centerPc + radius) : (textEnd - 0x30U);
                uint32_t matchPc = 0U;
                uint32_t matchCount = 0U;
                for (uint32_t pc = winStart; pc <= winLimit; pc += 4U) {
                    if (matcher(pc)) {
                        matchPc = pc;
                        ++matchCount;
                        if (matchCount > 1U) {
                            return 0U;
                        }
                    }
                }
                if (matchCount == 1U) {
                    return matchPc;
                }
            }
            return 0U;
        };

        constexpr uint32_t kMainExecDelta =
            Nsmb2UiOffsets::kMapPauseVtableMainExecOff - Nsmb2UiOffsets::kMapPauseVtableMainBeginOff;
        constexpr uint32_t kSavingExecDelta =
            Nsmb2UiOffsets::kMapPauseVtableSavingExecOff - Nsmb2UiOffsets::kMapPauseVtableMainBeginOff;

        const auto tryResolveAtMainBeginSlot = [&](uint32_t mainBeginSlot) noexcept -> bool {
            const uint32_t mainExecSlot = mainBeginSlot + kMainExecDelta;
            const uint32_t savingExecSlot = mainBeginSlot + kSavingExecDelta;
            if (!isRodataSlot(mainBeginSlot) || !isRodataSlot(mainExecSlot) ||
                !isRodataSlot(savingExecSlot)) {
                return false;
            }
            uint32_t rawBegin = 0U;
            uint32_t rawExec = 0U;
            uint32_t savingExecPc = 0U;
            if (!mem.Read32(mainBeginSlot, &rawBegin) || !mem.Read32(mainExecSlot, &rawExec)) {
                return false;
            }
            const bool beginIsSynth = (rawBegin == nsmb2_coop::kQolMapPauseMainBeginPc);
            const bool execIsSynth = (rawExec == nsmb2_coop::kQolMapPauseMainExecPc);
            if (onlyPatchedSlots && !beginIsSynth && !execIsSynth) {
                return false;
            }
            if (!beginIsSynth && !matchesMainBeginOpcodes(rawBegin)) {
                return false;
            }
            if (!execIsSynth && !matchesMainExecOpcodes(rawExec)) {
                return false;
            }
            if (!mem.Read32(savingExecSlot, &savingExecPc) || !isTextPc(savingExecPc)) {
                return false;
            }

            // Scan MapPauseMenu::State_Saving::exec for the exact permanent-save BL sequence:
            //   bl prepareSave; ldr r0, [r6]; mov r2, #0; add r0, r0, #0x1000;
            //   ldrb r1, [r0, #0x52]; ldr r0, [r5]; bl copyToSaveBuffer; ldr r0, [r5]; bl startSave
            uint32_t prepareSavePc = 0U;
            uint32_t copySavePc = 0U;
            uint32_t startSavePc = 0U;
            for (uint32_t off = 0x24U; off <= 0x80U; off += 4U) {
                const uint32_t pc = savingExecPc + off;
                uint32_t w[9]{};
                bool ok = true;
                for (uint32_t k = 0U; k < 9U; ++k) {
                    if (!mem.Read32(pc + k * 4U, &w[k])) {
                        ok = false;
                        break;
                    }
                }
                if (!ok) {
                    break;
                }
                if ((w[0] & 0xFF000000U) == 0xEB000000U &&
                    w[1] == 0xE5960000U &&
                    w[2] == 0xE3A02000U &&
                    w[3] == 0xE2800A01U &&
                    w[4] == 0xE5D01052U &&
                    w[5] == 0xE5950000U &&
                    (w[6] & 0xFF000000U) == 0xEB000000U &&
                    w[7] == 0xE5950000U &&
                    (w[8] & 0xFF000000U) == 0xEB000000U) {
                    const uint32_t pSave = DecodeArmBlTarget(pc + 0x00U, w[0]);
                    const uint32_t cSave = DecodeArmBlTarget(pc + 0x18U, w[6]);
                    const uint32_t sSave = DecodeArmBlTarget(pc + 0x20U, w[8]);
                    uint32_t s0 = 0U, s0c = 0U, s10 = 0U;
                    if (isTextPc(pSave) && isTextPc(cSave) && isTextPc(sSave) &&
                        mem.Read32(sSave + 0x00U, &s0) && s0 == 0xE92D4010U &&
                        mem.Read32(sSave + 0x0CU, &s0c) && s0c == 0xE5C40158U &&
                        mem.Read32(sSave + 0x10U, &s10) && s10 == 0xE5D40160U) {
                        prepareSavePc = pSave;
                        copySavePc = cSave;
                        startSavePc = sSave;
                        break;
                    }
                }
            }
            if (prepareSavePc == 0U || copySavePc == 0U || startSavePc == 0U) {
                return false;
            }

            const uint32_t mainBeginPc = beginIsSynth
                ? resolveUniqueTextMatch(savingExecPc, matchesMainBeginOpcodes)
                : rawBegin;
            const uint32_t mainExecPc = execIsSynth
                ? resolveUniqueTextMatch(savingExecPc, matchesMainExecOpcodes)
                : rawExec;
            if (mainBeginPc == 0U || mainExecPc == 0U) {
                return false;
            }

            mMapPauseQol.Resolved = true;
            mMapPauseQol.Region = mBuild->Region;
            mMapPauseQol.MainBeginSlot = mainBeginSlot;
            mMapPauseQol.MainBeginOrigPc = mainBeginPc;
            mMapPauseQol.MainExecSlot = mainExecSlot;
            mMapPauseQol.MainExecOrigPc = mainExecPc;
            mMapPauseQol.PrepareSavePc = prepareSavePc;
            mMapPauseQol.CopyToSaveBufferPc = copySavePc;
            mMapPauseQol.StartSavePc = startSavePc;
            return true;
        };

        // Fast path: live MapPauseMenu* at [MapPauseMgr + 0x4C] -> vtable + 0x44.
        uint32_t mapPauseMgr = 0U;
        if (ReadGuestPtr(mem, uiAddrs->MapPauseMgrInstance, &mapPauseMgr)) {
            uint32_t mapPauseMenu = 0U;
            uint32_t vtable = 0U;
            if (ReadGuestPtr(mem, mapPauseMgr + Nsmb2UiOffsets::kMapPauseMgrMenuOff, &mapPauseMenu) &&
                mem.Read32(mapPauseMenu, &vtable) &&
                tryResolveAtMainBeginSlot(vtable + Nsmb2UiOffsets::kMapPauseVtableMainBeginOff)) {
                return;
            }
        }

        // One-shot .rodata vtable scan so MapPauseMenu resolves on Frame 0 before
        // World Map Pause has ever been opened! When scanning strictly for already-
        // patched savestate slots (onlyPatchedSlots == true), do not latch
        // mMapPauseQolRodataScanned on miss so toggling Always Save on Map later
        // still performs the full unpatched scan.
        if (buildInfo->Segments.RodataSize <= kSavingExecDelta + 4U) {
            return;
        }
        if (!onlyPatchedSlots) {
            if (mMapPauseQolRodataScanned) {
                return;
            }
            mMapPauseQolRodataScanned = true;
        }
        const uint32_t roStart = buildInfo->Segments.RodataAddress;
        const uint32_t roEnd = roStart + buildInfo->Segments.RodataSize - kSavingExecDelta;
        for (uint32_t slot = roStart; slot + 4U <= roEnd; slot += 4U) {
            if (tryResolveAtMainBeginSlot(slot)) {
                return;
            }
        }
    }

    // Scoped World Map Pause "Save" unlock: temporarily ORs bit 0 into
    // [GameData + 0x31A] strictly for the duration of State_MainMenu::begin or
    // State_MainMenu::exec and immediately restores the exact original byte on
    // return (BEFORE State_Saving runs), so save progression flags are never
    // altered or persisted to GameData.bin!
    template <typename Memory>
    uint32_t OnQolMapPauseMainPre(uint32_t* r, Memory& mem,
                                  uint32_t origPc, uint32_t postPc) noexcept {
        if (!AlwaysSaveOnMapEnabled() || !mMapPauseQol.Resolved || mMapSaveChain.Active()) {
            return origPc;
        }
        const Nsmb2UiAddressTable* uiAddrs = FindNsmb2UiAddresses(mBuild->Region);
        if (uiAddrs == nullptr || !uiAddrs->Supported || uiAddrs->GameDataInstance == 0U) {
            return origPc;
        }
        uint32_t gameData = 0U;
        uint8_t origFlag = 0U;
        if (!ReadGuestPtr(mem, uiAddrs->GameDataInstance, &gameData) ||
            !mem.Read8(gameData + Nsmb2UiOffsets::kGameDataBowserClearFlags, &origFlag)) {
            return origPc;
        }
        if ((origFlag & Nsmb2UiOffsets::kGameDataBowserClearMask) != 0U) {
            // Bowser is already cleared natively; pass straight through untouched.
            return origPc;
        }
        if (!mMapSaveChain.Begin(r, r[14], 0U)) {
            ++mStats.ChainFaults;
            return origPc;
        }
        mSavedBowserFlagAddr = gameData + Nsmb2UiOffsets::kGameDataBowserClearFlags;
        mSavedBowserFlagOrig = origFlag;
        mBowserFlagSpoofed = true;
        (void)mem.Write8(mSavedBowserFlagAddr, static_cast<uint8_t>(origFlag | 0x01U));
        const std::array<uint32_t, 1U> args{r[0]};
        const uint32_t callPc = mMapSaveChain.Call(r, origPc, postPc, args);
        if (callPc == 0U) {
            (void)mem.Write8(mSavedBowserFlagAddr, mSavedBowserFlagOrig);
            mBowserFlagSpoofed = false;
            ++mStats.ChainFaults;
            (void)mMapSaveChain.Finish(r, true);
            return origPc;
        }
        ++mStats.MapSaveUnlockedCalls;
        return callPc;
    }

    template <typename Memory>
    uint32_t OnQolMapPauseMainPost(uint32_t* r, Memory& mem) noexcept {
        if (mBowserFlagSpoofed && ValidGuestPtr(mSavedBowserFlagAddr & ~3U)) {
            (void)mem.Write8(mSavedBowserFlagAddr, mSavedBowserFlagOrig);
            mBowserFlagSpoofed = false;
        }
        if (!mMapSaveChain.Active()) {
            ++mStats.ChainFaults;
            return 0U;
        }
        (void)mMapSaveChain.Returned(r);
        return mMapSaveChain.Finish(r, true);
    }

    // Silent post-level autosave state machine (runs on CourseSelect idle after
    // clearing any Main Game course, invoking NSMB2's own permanent save chain).
    // Note: Returning to World Map after any level clear triggers TotalCoin's
    // mode-2 coin-tally save (EUR 0x3281C8), which briefly sets SaveMgr::busy=1
    // WITHOUT saving course clears. We wait cleanly for saveBusy == 0 and
    // currentEvent == Idle, then invoke the idempotent permanent save chain.
    template <typename Memory>
    uint32_t MaybeStepAutosave(uint32_t* r, Memory& mem,
                               nsmb2_coop::Nsmb2SceneId scene,
                               uint32_t resumePc) noexcept {
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        if (!AutosaveAfterLevelEnabled() || mBuild == nullptr || mAutosaveChain.Active()) {
            if (!AutosaveAfterLevelEnabled()) {
                mAutosaveInMainCourse = false;
                mAutosavePending = false;
            }
            return resumePc;
        }
        const Nsmb2UiAddressTable* uiAddrs = FindNsmb2UiAddresses(mBuild->Region);
        if (uiAddrs == nullptr || !uiAddrs->Supported ||
            uiAddrs->GameDataInstance == 0U || uiAddrs->SaveMgrInstance == 0U) {
            return resumePc;
        }
        if (scene == nsmb2_coop::Nsmb2SceneId::Course) {
            uint32_t gameInfo = 0U;
            uint8_t gameMode = 0xFFU;
            if (ReadGuestPtr(mem, mBuild->Addresses.GameInfoPtr, &gameInfo) &&
                mem.Read8(gameInfo + Off::kGameInfoMode, &gameMode) &&
                gameMode == 0U) {
                mAutosaveInMainCourse = true;
            }
            mAutosavePending = false;
            return resumePc;
        }
        if (scene != nsmb2_coop::Nsmb2SceneId::CourseSelect) {
            if (scene != nsmb2_coop::Nsmb2SceneId::CourseIn &&
                scene != nsmb2_coop::Nsmb2SceneId::Congratulation &&
                scene != nsmb2_coop::Nsmb2SceneId::ExceedCoinNum) {
                mAutosaveInMainCourse = false;
                mAutosavePending = false;
            }
            return resumePc;
        }

        uint32_t gameData = 0U;
        uint32_t saveMgr = 0U;
        if (!ReadGuestPtr(mem, uiAddrs->GameDataInstance, &gameData) ||
            !ReadGuestPtr(mem, uiAddrs->SaveMgrInstance, &saveMgr)) {
            return resumePc;
        }

        if (mAutosaveInMainCourse) {
            mAutosaveInMainCourse = false;
            uint32_t courseResult = 0U;
            if (mem.Read32(gameData + Nsmb2UiOffsets::kGameDataCourseResultOff, &courseResult) &&
                (courseResult == Nsmb2UiOffsets::kGameDataCourseResultCleared ||
                 courseResult == Nsmb2UiOffsets::kGameDataCourseResultSecretCleared)) {
                mAutosavePending = true;
            }
        }
        if (!mAutosavePending) {
            return resumePc;
        }

        uint8_t saveBusy = 1U;
        if (!mem.Read8(saveMgr + Nsmb2UiOffsets::kSaveMgrBusyOff, &saveBusy) || saveBusy != 0U) {
            return resumePc;
        }

        if (!IsCourseSelectSafeIdle(mem)) {
            return resumePc;
        }

        if (!mMapPauseQol.Resolved) {
            TryResolveMapPauseQol(mem);
            mStats.MapPauseQolResolved = mMapPauseQol.Resolved;
        }
        if (!mMapPauseQol.Resolved) {
            return resumePc;
        }

        mAutosavePending = false;

        uint8_t activeSlot = 0xFFU;
        if (!mem.Read8(gameData + Nsmb2UiOffsets::kGameDataActiveSaveSlotOff, &activeSlot) ||
            activeSlot >= 3U) {
            return resumePc;
        }
        if (!mAutosaveChain.Begin(r, resumePc, 0U)) {
            ++mStats.ChainFaults;
            return resumePc;
        }
        mAutosavePendingGameData = gameData;
        mAutosavePendingSaveMgr = saveMgr;
        mAutosavePendingSlot = activeSlot;
        const std::array<uint32_t, 1U> args{gameData};
        const uint32_t callPc = mAutosaveChain.Call(
            r, mMapPauseQol.PrepareSavePc, nsmb2_coop::kQolAutosaveCopyPc, args);
        if (callPc == 0U) {
            ++mStats.ChainFaults;
            return mAutosaveChain.Finish(r, true);
        }
        return callPc;
    }

    uint32_t OnQolAutosaveCopy(uint32_t* r) noexcept {
        if (!mAutosaveChain.Active()) {
            ++mStats.ChainFaults;
            return 0U;
        }
        (void)mAutosaveChain.Returned(r);
        const std::array<uint32_t, 3U> args{
            mAutosavePendingSaveMgr, static_cast<uint32_t>(mAutosavePendingSlot), 0U};
        const uint32_t callPc = mAutosaveChain.Call(
            r, mMapPauseQol.CopyToSaveBufferPc, nsmb2_coop::kQolAutosaveStartPc, args);
        if (callPc == 0U) {
            ++mStats.ChainFaults;
            return mAutosaveChain.Finish(r, true);
        }
        return callPc;
    }

    uint32_t OnQolAutosaveStart(uint32_t* r) noexcept {
        if (!mAutosaveChain.Active()) {
            ++mStats.ChainFaults;
            return 0U;
        }
        (void)mAutosaveChain.Returned(r);
        const std::array<uint32_t, 1U> args{mAutosavePendingSaveMgr};
        const uint32_t callPc = mAutosaveChain.Call(
            r, mMapPauseQol.StartSavePc, nsmb2_coop::kQolAutosaveDonePc, args);
        if (callPc == 0U) {
            ++mStats.ChainFaults;
            return mAutosaveChain.Finish(r, true);
        }
        return callPc;
    }

    uint32_t OnQolAutosaveDone(uint32_t* r) noexcept {
        if (!mAutosaveChain.Active()) {
            ++mStats.ChainFaults;
            return 0U;
        }
        (void)mAutosaveChain.Returned(r);
        ++mStats.AutosavesTriggered;
        return mAutosaveChain.Finish(r, true);
    }

    // Single-screen Co-op shared Reserve Item synchronization:
    // Vanilla 3DS NSMB2 stores separate per-player reserve items at GameInfo
    // +0x93/+0x94 (copied to ScCourse +0xDF/+0xE0 and display mirror +0x174/+0x175),
    // and Host-mode StockIcon_00::setStockItem only refreshes the lower-screen HUD
    // icon for P1 (playerId == 0). Mirroring P1 <-> P2 across ScCourse, StockIcon_00,
    // and GameInfo keeps the Reserve Item HUD accurate when P2 picks up or deploys an
    // item, prevents simultaneous-deploy duplication, and carries P2's reserve item
    // over to P1 on World Map and when switching Co-op -> Solo.
    template <typename Memory>
    void RefreshStockIconHud(Memory& mem, uint8_t item) const noexcept {
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        const auto& kAddr = mBuild->Addresses;
        if (item >= Off::kReserveItemNone) {
            // When cleared to empty (9), StockIcon_00::update (0x00351770) natively
            // detects [ScCourse + 0xDF] == 9 and transitions cleanly to empty.
            return;
        }
        uint32_t stockIcon = 0U;
        if (ReadGuestPtr(mem, kAddr.StockIconPtr, &stockIcon)) {
            (void)mem.Write8(stockIcon + Off::kStockIconNextItem, item);
            (void)mem.Write8(stockIcon + Off::kStockIconChanged, 1U);
        }
    }

    // Independent 2P Reserve Items (NSMBUD-style dual top-center HUD medallions):
    // Vanilla NSMB2 natively tracks P1 ([ScCourse+0xDF], [GameInfo+0x93]) and
    // P2 ([ScCourse+0xE0], [GameInfo+0x94]) independently; leave both slots
    // unmirrored during Course & World Map so Mario and Luigi each hold and
    // deploy their own Reserve Item (CarryOverReserveItemToP1 still preserves
    // P2's item when exiting Co-op -> Solo if P1's slot is empty).
    template <typename Memory>
    void SyncCoopReserveItems(Memory& /*mem*/, nsmb2_coop::Nsmb2SceneId /*scene*/) noexcept {
        mLastCourseReserveP1 = 0xFFU;
        mLastCourseReserveP2 = 0xFFU;
        mLastMapReserveP1 = 0xFFU;
        mLastMapReserveP2 = 0xFFU;
    }

    template <typename Memory>
    void CarryOverReserveItemToP1(Memory& mem) noexcept {
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        const auto& kAddr = mBuild->Addresses;
        uint32_t gameInfo = 0U;
        uint8_t p1 = Off::kReserveItemNone;
        uint8_t p2 = Off::kReserveItemNone;
        if (ReadGuestPtr(mem, kAddr.GameInfoPtr, &gameInfo) &&
            mem.Read8(gameInfo + Off::kGameInfoReserveP1, &p1) &&
            mem.Read8(gameInfo + Off::kGameInfoReserveP2, &p2) &&
            p1 >= Off::kReserveItemNone && p2 < Off::kReserveItemNone) {
            (void)mem.Write8(gameInfo + Off::kGameInfoReserveP1, p2);
            ++mStats.ReserveItemsSynced;
        }
    }

    template <typename Memory>
    void SyncLivePlayerCollisionCallbacks(Memory& mem, bool hookActive) noexcept {
        if (mBuild == nullptr) {
            return;
        }
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        const auto& kAddr = mBuild->Addresses;
        uint32_t playerMgr = 0U;
        if (!ReadGuestPtr(mem, kAddr.PlayerMgrPtr, &playerMgr)) {
            mSyncedCollisionP1 = 0U;
            mSyncedCollisionP2 = 0U;
            return;
        }
        uint32_t players[2] = {0U, 0U};
        for (uint32_t pIdx = 0U; pIdx < 2U; ++pIdx) {
            uint32_t playerPtr = 0U;
            if (mem.Read32(playerMgr + Off::kPlayerMgrPlayers + pIdx * 4U, &playerPtr) &&
                ValidGuestPtr(playerPtr)) {
                players[pIdx] = playerPtr;
            }
        }
        if (hookActive && players[0] == mSyncedCollisionP1 && players[1] == mSyncedCollisionP2 &&
            (players[0] != 0U || players[1] != 0U)) {
            return;
        }
        struct SlotPair {
            uint32_t ApOff;
            uint32_t OrigPc;
            uint32_t HookPc;
        };
        const std::array<SlotPair, 4U> kSlots{{
            {Off::kPlayerMainActivePhysicsOff,    kAddr.PlayerBodyCollideOrigPc,   nsmb2_coop::kCoopPlayerBodyCollideHookPc},
            {Off::kPlayerAttackActivePhysics0Off, kAddr.PlayerAttackCollideOrigPc, nsmb2_coop::kCoopPlayerAttackCollideHookPc},
            {Off::kPlayerAttackActivePhysics1Off, kAddr.PlayerAttackCollideOrigPc, nsmb2_coop::kCoopPlayerAttackCollideHookPc},
            {Off::kPlayerBubbleActivePhysicsOff,  kAddr.PlayerBubbleCollideOrigPc, nsmb2_coop::kCoopPlayerBodyCollideHookPc},
        }};
        for (uint32_t pIdx = 0U; pIdx < 2U; ++pIdx) {
            const uint32_t playerPtr = players[pIdx];
            if (playerPtr == 0U) {
                continue;
            }
            for (const auto& s : kSlots) {
                const uint32_t cbAddr = playerPtr + s.ApOff + Off::kActivePhysicsCallbackOff;
                uint32_t cur = 0U;
                if (!mem.Read32(cbAddr, &cur)) {
                    continue;
                }
                const uint32_t want = hookActive ? s.HookPc : s.OrigPc;
                if (cur != want && (cur == s.OrigPc || cur == s.HookPc)) {
                    (void)mem.Write32(cbAddr, want);
                }
            }
        }
        if (hookActive) {
            mSyncedCollisionP1 = players[0];
            mSyncedCollisionP2 = players[1];
        } else {
            mSyncedCollisionP1 = 0U;
            mSyncedCollisionP2 = 0U;
        }
    }

    // Wonder-style player collision bypass: suppresses P1 <-> P2 bump, head-stomp,
    // push-apart, and carry-grab when Player collision == Off, while leaving all
    // enemy/item/world collisions AND P1 <-> P2 Co-op Bubble popping 100% intact!
    template <typename Memory>
    uint32_t OnPlayerCollideHook(uint32_t* r, Memory& mem, uint32_t origPc) noexcept {
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        const auto& kAddr = mBuild->Addresses;
        if (PlayerCollisionEnabled()) {
            return origPc;
        }
        const uint32_t selfAp = r[0];
        const uint32_t otherAp = r[1];
        if (!ValidGuestPtr(selfAp) || !ValidGuestPtr(otherAp)) {
            return origPc;
        }
        uint32_t selfActor = 0U;
        uint32_t otherActor = 0U;
        if (!mem.Read32(selfAp + Off::kActivePhysicsOwnerOff, &selfActor) ||
            !mem.Read32(otherAp + Off::kActivePhysicsOwnerOff, &otherActor) ||
            !ValidGuestPtr(selfActor) || !ValidGuestPtr(otherActor) ||
            selfActor == otherActor) {
            return origPc;
        }
        uint32_t p1 = mStats.LastP1Ptr;
        uint32_t p2 = mStats.LastP2Ptr;
        uint32_t playerMgr = 0U;
        if (ValidGuestPtr(p1) && ValidGuestPtr(p2) && p1 != p2) {
            const bool isPlayerVsPlayer =
                (selfActor == p1 && otherActor == p2) || (selfActor == p2 && otherActor == p1);
            if (!isPlayerVsPlayer) {
                return origPc;
            }
            if (!ReadGuestPtr(mem, kAddr.PlayerMgrPtr, &playerMgr)) {
                return origPc;
            }
        } else {
            if (!ReadGuestPtr(mem, kAddr.PlayerMgrPtr, &playerMgr) ||
                !mem.Read32(playerMgr + Off::kPlayerMgrPlayers + 0U, &p1) ||
                !mem.Read32(playerMgr + Off::kPlayerMgrPlayers + 4U, &p2) ||
                !ValidGuestPtr(p1) || !ValidGuestPtr(p2) || p1 == p2) {
                return origPc;
            }
            const bool isPlayerVsPlayer =
                (selfActor == p1 && otherActor == p2) || (selfActor == p2 && otherActor == p1);
            if (!isPlayerVsPlayer) {
                return origPc;
            }
        }
        uint32_t bubbleMask = 0U;
        if (mem.Read32(playerMgr + Off::kPlayerMgrBubbleMask, &bubbleMask) &&
            (bubbleMask & 0x00000003U) != 0U) {
            // Preserve native P1 <-> P2 Co-op Bubble popping whenever either player
            // is currently inside a bubble!
            return origPc;
        }
        ++mStats.PlayerCollisionsSuppressed;
        return r[14];
    }

    // Strips minor-axis analog stick cardinal bits (leaving D-pad untouched) on
    // NSMB2 ButtonGroup menus so ButtonGroup::update (0x0038A5B0, which tests
    // Right/Left before Up/Down and exits early when neighbor == NULL) never
    // swallows diagonal Down/Up presses on vertical menus like TitleModeSelect!
    [[nodiscard]] static constexpr bool IsMenuDiagonalFilterScene(
        nsmb2_coop::Nsmb2SceneId scene) noexcept {
        return scene == nsmb2_coop::Nsmb2SceneId::TitleMenu ||
               scene == nsmb2_coop::Nsmb2SceneId::CoinRushMenu ||
               scene == nsmb2_coop::Nsmb2SceneId::Shop ||
               scene == nsmb2_coop::Nsmb2SceneId::PackSelect ||
               scene == nsmb2_coop::Nsmb2SceneId::GameOver;
    }

    [[nodiscard]] static uint32_t MinorAxisStickStripMask(float stickX, float stickY) noexcept {
        const float ax = std::fabs(stickX);
        const float ay = std::fabs(stickY);
        if (ay > ax && ay > 0.05F) {
            return nsmb2_coop::kSeadStickHorizMask;
        }
        if (ax > ay && ax > 0.05F) {
            return nsmb2_coop::kSeadStickVertMask;
        }
        return 0U;
    }

    template <typename Memory>
    void FilterMenuDiagonalStick(Memory& mem, nsmb2_coop::Nsmb2SceneId scene) noexcept {
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        const auto& kAddr = mBuild->Addresses;
        if (!IsMenuDiagonalFilterScene(scene) && !IsCoursePaused() &&
            !IsGuestPauseMenuActive()) {
            return;
        }

        // 1. Filter SyncedPadP1 (used by ButtonGroup::update when isSyncReady() != 0).
        nsmb2_coop::Nsmb2SyncedPad p1Pad{};
        if (ReadSyncedPad(mem, kAddr.SyncedPadP1Addr, &p1Pad)) {
            const uint32_t strip = MinorAxisStickStripMask(p1Pad.StickX, p1Pad.StickY);
            if (strip != 0U && (((p1Pad.Trig | p1Pad.Hold) & strip) != 0U)) {
                p1Pad.Trig &= ~strip;
                p1Pad.Hold &= ~strip;
                WriteSyncedPad(mem, kAddr.SyncedPadP1Addr, p1Pad);
                ++mStats.MenuDiagonalSticksFiltered;
            }
        }

        // 2. Filter 1P sead::Controller (used by ButtonGroup::update when isSyncReady() == 0).
        uint32_t ctrlMgr = 0U;
        uint32_t ctrlCount = 0U;
        uint32_t ctrlArr = 0U;
        uint32_t ctrl = 0U;
        if (ReadGuestPtr(mem, kAddr.ControllerMgrPtr, &ctrlMgr) &&
            mem.Read32(ctrlMgr + Off::kCtrlMgrArrayCountOff, &ctrlCount) && ctrlCount > 0U &&
            mem.Read32(ctrlMgr + Off::kCtrlMgrArrayPtrOff, &ctrlArr) && ValidGuestPtr(ctrlArr) &&
            mem.Read32(ctrlArr, &ctrl) && ValidGuestPtr(ctrl)) {
            uint32_t sxBits = 0U, syBits = 0U, trig = 0U, hold = 0U;
            if (mem.Read32(ctrl + Off::kCtrlStickXOff, &sxBits) &&
                mem.Read32(ctrl + Off::kCtrlStickYOff, &syBits) &&
                mem.Read32(ctrl + Off::kCtrlTrigOff, &trig) &&
                mem.Read32(ctrl + Off::kCtrlHoldOff, &hold)) {
                const uint32_t strip = MinorAxisStickStripMask(
                    std::bit_cast<float>(sxBits), std::bit_cast<float>(syBits));
                if (strip != 0U && (((trig | hold) & strip) != 0U)) {
                    (void)mem.Write32(ctrl + Off::kCtrlTrigOff, trig & ~strip);
                    (void)mem.Write32(ctrl + Off::kCtrlHoldOff, hold & ~strip);
                    ++mStats.MenuDiagonalSticksFiltered;
                }
            }
        }
    }

    // Title Menu "Co-op Play" begin: skip wireless flag/fade and start NSMB2's
    // native TitleModeSelectLayout (*0x005EE008) slide-out animation via
    // vtable[+0x5C] (identical to Solo Play's PlayerSelect::State_OutAnim::begin)
    // so Solo/Co-op/Options buttons cleanly animate out before File Select opens.
    template <typename Memory>
    uint32_t OnTitleMatchBegin(uint32_t* r, Memory& mem) noexcept {
        const auto& kAddr = mBuild->Addresses;
        uint32_t layout = 0U;
        uint32_t vtable = 0U;
        uint32_t closeFn = 0U;
        if (ReadGuestPtr(mem, kAddr.TitleModeLayoutPtr, &layout) &&
            mem.Read32(layout, &vtable) && ValidGuestPtr(vtable) &&
            mem.Read32(vtable + 0x5CU, &closeFn) && ValidGuestPtr(closeFn)) {
            r[0] = layout;
            return closeFn;
        }
        return r[14];
    }

    // Title Menu "Co-op Play" exec: tick TitleModeSelectLayout's out-animation
    // via 0x00362FF8 and check StateMgr::getCurrentStateId(layout + 0x18) against
    // BaseLayout::State_Closed (0x00628BB4); once closed, enable Couch Co-op and
    // transition cleanly to State_FileSelect (0x0061BB58).
    template <typename Memory>
    uint32_t OnTitleMatchExec(uint32_t* r, Memory& mem) noexcept {
        const auto& kAddr = mBuild->Addresses;
        uint32_t layout = 0U;
        if (ReadGuestPtr(mem, kAddr.TitleModeLayoutPtr, &layout) &&
            mTitleMatchChain.Begin(r, r[14], 0U)) {
            mPendingTitleLayout = layout;
            const uint32_t args[1] = {layout};
            const uint32_t next = mTitleMatchChain.Call(
                r, kAddr.TitleLayoutTickPc, nsmb2_coop::kCoopTitleMatchCheckPc, args);
            if (next != 0U) {
                return next;
            }
            mPendingTitleLayout = 0U;
            (void)mTitleMatchChain.Finish(r, true);
            ++mStats.ChainFaults;
        }
        return ResolveTitleCoopPairing(r, mem, r[14]);
    }

    uint32_t OnTitleMatchCheck(uint32_t* r) noexcept {
        const auto& kAddr = mBuild->Addresses;
        if (!mTitleMatchChain.Active()) {
            ++mStats.ChainFaults;
            return 0U;
        }
        (void)mTitleMatchChain.Returned(r);
        const uint32_t args[1] = {mPendingTitleLayout + 0x18U};
        const uint32_t next = mTitleMatchChain.Call(
            r, kAddr.TitleLayoutStateIdFnPc, nsmb2_coop::kCoopTitleMatchFinishPc, args);
        if (next != 0U) {
            return next;
        }
        mPendingTitleLayout = 0U;
        ++mStats.ChainFaults;
        return mTitleMatchChain.Finish(r, true);
    }

    template <typename Memory>
    uint32_t OnTitleMatchFinish(uint32_t* r, Memory& mem) noexcept {
        const auto& kAddr = mBuild->Addresses;
        if (!mTitleMatchChain.Active()) {
            ++mStats.ChainFaults;
            return 0U;
        }
        const uint32_t curStateId = mTitleMatchChain.Returned(r);
        mPendingTitleLayout = 0U;
        const uint32_t origLr = mTitleMatchChain.Finish(r, true);
        bool closed = (curStateId == kAddr.TitleLayoutClosedStateId);
        if (!closed && ValidGuestPtr(curStateId)) {
            uint32_t curNum = 0U;
            uint32_t closedNum = 0U;
            if (mem.Read32(curStateId + 4U, &curNum) &&
                mem.Read32(kAddr.TitleLayoutClosedStateId + 4U, &closedNum) &&
                curNum != 0U && curNum == closedNum) {
                closed = true;
            }
        }
        if (!closed) {
            return origLr;
        }
        return ResolveTitleCoopPairing(r, mem, origLr);
    }

    template <typename Memory>
    uint32_t ResolveTitleCoopPairing(uint32_t* r, Memory& mem, uint32_t origLr) noexcept {
        const PairingState ps = mPairingState.load(std::memory_order_acquire);
        if (ps == PairingState::Idle) {
            if (HasTwoControllersLinked()) {
                return FinishTitleCoopRedirect(r, mem);
            }
            // Ask host UI thread to invoke the native Switch Controller Support
            // Applet (requiring 2 linked controllers) while staying cleanly on
            // State_EnterMatching until Confirmed or Cancelled.
            mPairingState.store(PairingState::Requested, std::memory_order_release);
            return origLr;
        }
        if (ps == PairingState::Requested) {
            return origLr;
        }
        mPairingState.store(PairingState::Idle, std::memory_order_release);
        if (ps == PairingState::Confirmed) {
            return FinishTitleCoopRedirect(r, mem);
        }
        return CancelTitleCoopRedirect(r, mem);
    }

    template <typename Memory>
    static uint32_t ChangeTitleSceneState(uint32_t* r, Memory& mem, uint32_t stateAddr) noexcept {
        const uint32_t titleScene = r[0];
        uint32_t vtable = 0U;
        uint32_t changeStateFn = 0U;
        if (ValidGuestPtr(titleScene) && mem.Read32(titleScene, &vtable) &&
            ValidGuestPtr(vtable) && mem.Read32(vtable + 0x48U, &changeStateFn) &&
            ValidGuestPtr(changeStateFn)) {
            r[1] = stateAddr;
            return changeStateFn;
        }
        return r[14];
    }

    // ScTitleMenu::State_TitleModeSelect::exec hook (0x00580C40 -> 0xFFFF0264):
    // When <= 1 controller is connected, passes straight through to vanilla
    // 0x0024A6C8 with zero friction. When 2+ controllers are connected, mirrors
    // 0x0024A6C8 and pauses right before entering State_FileSelect on Solo Play
    // (choice == 5) so Switch's native 1-player Controller Support Applet asks
    // which controller plays as Player 1.
    template <typename Memory>
    uint32_t OnTitleModeExec(uint32_t* r, Memory& mem) noexcept {
        const auto& kAddr = mBuild->Addresses;
        const PairingState soloState = mSoloPairingState.load(std::memory_order_acquire);
        if (soloState == PairingState::Requested) {
            return r[14];
        }
        if (soloState == PairingState::Confirmed) {
            mSoloPairingState.store(PairingState::Idle, std::memory_order_release);
            ++mStats.TitleSoloPickerConfirms;
            return ChangeTitleSceneState(r, mem, kAddr.TitleFileSelectStateAddr);
        }
        if (soloState == PairingState::Cancelled) {
            mSoloPairingState.store(PairingState::Idle, std::memory_order_release);
            ++mStats.TitleSoloPickerCancellations;
            return ChangeTitleSceneState(r, mem, kAddr.TitleModeSelectStateAddr);
        }

        if (!nsmb2_coop::ShouldPromptSoloControllerPicker(ConnectedControllerCount())) {
            return kAddr.TitleModeExecOrigPc;
        }

        const uint32_t titleScene = r[0];
        uint32_t ctrl = 0U;
        uint32_t ctrlVtable = 0U;
        uint32_t tickFn = 0U;
        if (!ValidGuestPtr(titleScene) ||
            !mem.Read32(titleScene + 0x40U, &ctrl) || !ValidGuestPtr(ctrl) ||
            !mem.Read32(ctrl, &ctrlVtable) || !ValidGuestPtr(ctrlVtable) ||
            !mem.Read32(ctrlVtable + 0x38U, &tickFn) || !ValidGuestPtr(tickFn) ||
            !mTitleModeChain.Begin(r, r[14], 0U)) {
            return kAddr.TitleModeExecOrigPc;
        }
        mPendingTitleModeCtrl = ctrl;
        mPendingTitleModeChoice = 0U;
        const uint32_t args[1] = {ctrl};
        const uint32_t next = mTitleModeChain.Call(
            r, tickFn, nsmb2_coop::kCoopTitleModeTickDonePc, args);
        if (next != 0U) {
            return next;
        }
        mPendingTitleModeCtrl = 0U;
        (void)mTitleModeChain.Finish(r, true);
        ++mStats.ChainFaults;
        return kAddr.TitleModeExecOrigPc;
    }

    uint32_t OnTitleModeTickDone(uint32_t* r) noexcept {
        const auto& kAddr = mBuild->Addresses;
        if (!mTitleModeChain.Active()) {
            ++mStats.ChainFaults;
            return 0U;
        }
        mPendingTitleModeChoice = mTitleModeChain.Returned(r);
        const uint32_t args[1] = {mPendingTitleModeCtrl};
        const uint32_t next = mTitleModeChain.Call(
            r, kAddr.TitleModeIsFinishedPc, nsmb2_coop::kCoopTitleModeFinishPc, args);
        if (next != 0U) {
            return next;
        }
        mPendingTitleModeCtrl = 0U;
        mPendingTitleModeChoice = 0U;
        ++mStats.ChainFaults;
        return mTitleModeChain.Finish(r, true);
    }

    template <typename Memory>
    uint32_t OnTitleModeFinish(uint32_t* r, Memory& mem) noexcept {
        const auto& kAddr = mBuild->Addresses;
        if (!mTitleModeChain.Active()) {
            ++mStats.ChainFaults;
            return 0U;
        }
        const uint32_t finished = mTitleModeChain.Returned(r);
        const uint32_t choice = mPendingTitleModeChoice;
        mPendingTitleModeCtrl = 0U;
        mPendingTitleModeChoice = 0U;
        const uint32_t origLr = mTitleModeChain.Finish(r, true);
        if (finished == 0U) {
            return origLr;
        }
        if (choice == 5U) {
            if (nsmb2_coop::ShouldPromptSoloControllerPicker(ConnectedControllerCount())) {
                ++mStats.TitleSoloPickerPrompts;
                mSoloPairingState.store(PairingState::Requested, std::memory_order_release);
                return origLr;
            }
            return ChangeTitleSceneState(r, mem, kAddr.TitleFileSelectStateAddr);
        }
        if (choice == 6U) {
            return ChangeTitleSceneState(r, mem, kAddr.TitleEnterMatchStateAddr);
        }
        if (choice == 7U) {
            return ChangeTitleSceneState(r, mem, kAddr.TitleCoinRushStateAddr);
        }
        if (choice == 8U) {
            return ChangeTitleSceneState(r, mem, kAddr.TitleOptionStateAddr);
        }
        return origLr;
    }

    template <typename Memory>
    uint32_t FinishTitleCoopRedirect(uint32_t* r, Memory& mem) noexcept {
        const auto& kAddr = mBuild->Addresses;
        ++mStats.TitleCoopRedirects;
        mTitleCoopSelected.store(true, std::memory_order_release);
        mStats.Enabled = EffectiveEnabled();
        StarboardCtr::SetCoopExtraPorts(WantExtraPorts());

        const uint32_t titleScene = r[0];
        uint32_t vtable = 0U;
        uint32_t changeStateFn = 0U;
        if (ValidGuestPtr(titleScene) && mem.Read32(titleScene, &vtable) &&
            ValidGuestPtr(vtable) && mem.Read32(vtable + 0x48U, &changeStateFn) &&
            ValidGuestPtr(changeStateFn)) {
            r[1] = kAddr.TitleFileSelectStateAddr;
            return changeStateFn;
        }
        return r[14];
    }

    template <typename Memory>
    uint32_t CancelTitleCoopRedirect(uint32_t* r, Memory& mem) noexcept {
        const auto& kAddr = mBuild->Addresses;
        ++mStats.TitleCoopCancellations;
        mTitleCoopSelected.store(false, std::memory_order_release);
        mStats.Enabled = EffectiveEnabled();
        StarboardCtr::SetCoopExtraPorts(WantExtraPorts());

        const uint32_t titleScene = r[0];
        uint32_t vtable = 0U;
        uint32_t changeStateFn = 0U;
        if (ValidGuestPtr(titleScene) && mem.Read32(titleScene, &vtable) &&
            ValidGuestPtr(vtable) && mem.Read32(vtable + 0x48U, &changeStateFn) &&
            ValidGuestPtr(changeStateFn)) {
            r[1] = kAddr.TitleModeSelectStateAddr;
            return changeStateFn;
        }
        return r[14];
    }

    [[nodiscard]] static constexpr bool ValidGuestPtr(uint32_t ptr) noexcept {
        return ptr >= 0x00100000U && (ptr & 3U) == 0U;
    }

    template <typename Memory>
    static bool ReadGuestPtr(const Memory& mem, uint32_t staticPtrAddr, uint32_t* out) noexcept {
        uint32_t ptr = 0U;
        if (!mem.Read32(staticPtrAddr, &ptr) || !ValidGuestPtr(ptr)) {
            return false;
        }
        *out = ptr;
        return true;
    }

    template <typename Memory>
    static void ClearErrMgr(Memory& mem, uint32_t errMgr) noexcept {
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        if (!ValidGuestPtr(errMgr)) {
            return;
        }
        const auto zeroIfNonZero32 = [&](uint32_t off) noexcept {
            uint32_t v = 0U;
            if (mem.Read32(errMgr + off, &v) && v != 0U) {
                (void)mem.Write32(errMgr + off, 0U);
            }
        };
        const auto zeroIfNonZero8 = [&](uint32_t off) noexcept {
            uint8_t v = 0U;
            if (mem.Read8(errMgr + off, &v) && v != 0U) {
                (void)mem.Write8(errMgr + off, 0U);
            }
        };
        zeroIfNonZero32(Off::kErrMgrRes0);
        zeroIfNonZero32(Off::kErrMgrRes1);
        zeroIfNonZero32(Off::kErrMgrState);
        zeroIfNonZero32(Off::kErrMgrRes2);
        zeroIfNonZero8(Off::kErrMgrFlag0);
        zeroIfNonZero32(Off::kErrMgrRes3);
        // Flag1/Flag2/Flag3 occupy bytes 0..2 of aligned word +0x68: check all 3 in one read.
        static_assert(Off::kErrMgrFlag1 == 0x68U && Off::kErrMgrFlag2 == 0x69U &&
                      Off::kErrMgrFlag3 == 0x6AU);
        uint32_t flags123 = 0U;
        if (mem.Read32(errMgr + Off::kErrMgrFlag1, &flags123) && (flags123 & 0x00FFFFFFU) != 0U) {
            (void)mem.Write32(errMgr + Off::kErrMgrFlag1, flags123 & 0xFF000000U);
        }
    }

    template <typename Memory>
    static void WriteSyncedPad(Memory& mem, uint32_t addr,
                               const nsmb2_coop::Nsmb2SyncedPad& pad) noexcept {
        (void)mem.Write32(addr + 0x00U, std::bit_cast<uint32_t>(pad.StickX));
        (void)mem.Write32(addr + 0x04U, std::bit_cast<uint32_t>(pad.StickY));
        (void)mem.Write32(addr + 0x08U, pad.Hold);
        (void)mem.Write32(addr + 0x0CU, pad.Trig);
        (void)mem.Write32(addr + 0x10U, pad.Release);
    }

    template <typename Memory>
    static bool ReadSyncedPad(const Memory& mem, uint32_t addr,
                              nsmb2_coop::Nsmb2SyncedPad* out) noexcept {
        uint32_t sx = 0U, sy = 0U, hold = 0U, trig = 0U, rel = 0U;
        if (!mem.Read32(addr + 0x00U, &sx) || !mem.Read32(addr + 0x04U, &sy) ||
            !mem.Read32(addr + 0x08U, &hold) || !mem.Read32(addr + 0x0CU, &trig) ||
            !mem.Read32(addr + 0x10U, &rel)) {
            return false;
        }
        out->StickX = std::bit_cast<float>(sx);
        out->StickY = std::bit_cast<float>(sy);
        out->Hold = hold;
        out->Trig = trig;
        out->Release = rel;
        return true;
    }

    // True only when ScCourseSelect has finished WipeMgr fade-in, completed
    // Co-op State_NetWait (so Event 2 can scale Mario & Luigi from 0.01 -> 1.0),
    // and WorldMapMgr is in Idle (event 39). Gracefully tolerates unmapped
    // optional pointers in minimal synthetic unit test fixtures.
    template <typename Memory>
    [[nodiscard]] bool IsCourseSelectSafeIdle(const Memory& mem) const noexcept {
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        const auto& kAddr = mBuild->Addresses;
        uint32_t wmMgr = 0U;
        uint32_t currentEvent = Off::kWorldMapEventIdle;
        if (ReadGuestPtr(mem, kAddr.WorldMapMgrPtr, &wmMgr) &&
            mem.Read32(wmMgr + Off::kWorldMapMgrCurrentEvent, &currentEvent)) {
            if (currentEvent != Off::kWorldMapEventIdle) {
                return false;
            }
        }
        // Check Top & Bottom WipeMgr faders: active fade means CourseSelect is
        // still entering/exiting (Event 2 has not yet popped players out of node).
        for (const uint32_t wipePtrAddr : {kAddr.WipeMgrTopPtr, kAddr.WipeMgrBottomPtr}) {
            uint32_t wipeMgr = 0U;
            if (!ReadGuestPtr(mem, wipePtrAddr, &wipeMgr)) {
                continue;
            }
            for (const uint32_t faderOff : {Off::kWipeMgrFader0Ptr, Off::kWipeMgrFader1Ptr}) {
                uint32_t fader = 0U;
                uint8_t state = Off::kWipeFaderIdle;
                if (mem.Read32(wipeMgr + faderOff, &fader) &&
                    fader >= 0x08000000U && fader < 0x40000000U &&
                    mem.Read8(fader + Off::kWipeFaderState, &state) &&
                    state != Off::kWipeFaderIdle) {
                    return false;
                }
            }
        }
        // Check ScCourseSelect::State_NetWait (+0x3C step < 3 while +0x3D active):
        // tearing down 50 -> 0 or firing Autosave inside State_NetWait traps both
        // CourseSelectPlayer actors permanently at scale = 0.01f (invisible)!
        if (const Nsmb2UiAddressTable* uiAddrs = FindNsmb2UiAddresses(mBuild->Region);
            uiAddrs != nullptr && uiAddrs->Supported && uiAddrs->CourseSelectInstance != 0U) {
            uint32_t scCs = 0U;
            uint8_t netWaitStep = 3U;
            uint8_t netWaitActive = 0U;
            if (ReadGuestPtr(mem, uiAddrs->CourseSelectInstance, &scCs) &&
                mem.Read8(scCs + Off::kCourseSelectNetWaitStep, &netWaitStep) &&
                mem.Read8(scCs + Off::kCourseSelectNetWaitActive, &netWaitActive) &&
                netWaitActive != 0U && netWaitStep < 3U) {
                return false;
            }
        }
        return true;
    }

    // Triggers NSMB2's native SceneMgr::reloadCurrentScene (EUR 0x00483B38..0x00483B58)
    // for ScCourseSelect (18) so live 1P <-> 2P World Map switching spawns/despawns
    // Luigi and rebuilds the 1P/2P World Map HUD cleanly on the spot.
    template <typename Memory>
    void TriggerCourseSelectReload(Memory& mem) noexcept {
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        const auto& kAddr = mBuild->Addresses;
        if (kAddr.SceneMgrStateAddr < Off::kSceneMgrTriggerDelta) {
            return;
        }
        const uint32_t triggerAddr = kAddr.SceneMgrStateAddr - Off::kSceneMgrTriggerDelta;
        if (!mBuild->IsDataAddress(triggerAddr, 2U) ||
            !mBuild->IsDataAddress(kAddr.SceneMgrStateAddr + Off::kSceneMgrParam, 4U)) {
            return;
        }
        const uint16_t courseSelectId = static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::CourseSelect);
        (void)mem.Write16(kAddr.SceneMgrStateAddr + Off::kSceneMgrNextId, courseSelectId);
        (void)mem.Write32(kAddr.SceneMgrStateAddr + Off::kSceneMgrParam, 0U);
        (void)mem.Write16(triggerAddr, courseSelectId);
        ++mStats.WorldMapSceneReloads;
    }

    // Hook 1: RootTask::calc pre-hook (fires once at start of each main loop frame).
    template <typename Memory>
    uint32_t OnMainLoopPre(Memory& mem) noexcept {
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        const auto& kAddr = mBuild->Addresses;

        ++mStats.MainLoopHooks;
        mPendingMidFrameSync = false;
        mPendingNetData = 0U;
        mCameraAppliedThisFrame = false;
        if (mDynamicCamera.HasSavedNativeState()) {
            mDynamicCamera.RestoreSavedNativeStageCamera(mem, kAddr.StageCameraPtr);
        }

        uint32_t netMgr = 0U;
        if (!ReadGuestPtr(mem, kAddr.NetGameMgrPtr, &netMgr)) {
            return kAddr.RootTaskCalcOrigPc;
        }

        uint16_t rawSceneId = 0U;
        (void)mem.Read16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId, &rawSceneId);
        const auto sceneId = static_cast<nsmb2_coop::Nsmb2SceneId>(rawSceneId);
        mStats.LastSceneId = rawSceneId;
        if (sceneId != nsmb2_coop::Nsmb2SceneId::CourseSelect) {
            mPendingWorldMapReload.store(false, std::memory_order_release);
        }

        uint32_t currentState = 0U;
        if (!mem.Read32(netMgr + Off::kNetMgrState, &currentState)) {
            return kAddr.RootTaskCalcOrigPc;
        }

        if (mPort1SampleSource != nullptr) {
            const Nsmb2P2PadSample sample = mPort1SampleSource(mPort1SampleContext);
            mLastPort1 = sample.Port;
            mLastPort1OwnSlotHid = sample.OwnSlotHid;
            mLastPort1R3Held = sample.R3Held;
        } else {
            mLastPort1 = (mPort1Source != nullptr) ? mPort1Source(mPort1Context)
                                                   : StarboardCtr::CoopPortInput{};
            mLastPort1OwnSlotHid =
                Nsmb2OwnSlotHidFromMapping(mLastPort1, StarboardCtr::ActiveButtonMapping());
            mLastPort1R3Held = false;
        }
        const bool sessionSelected =
            mTitleCoopSelected.load(std::memory_order_acquire) ||
            mWorldMapCoopSelected.load(std::memory_order_acquire);
        const bool wantCoopActive =
            EffectiveEnabled() &&
            (sessionSelected || mLastPort1.Joined || HasTwoControllersLinked());
        if (wantCoopActive) {
            ++mStats.P2JoinedFrames;
        }

        // Fast-path passthrough when completely solo and not requesting co-op.
        if (currentState == nsmb2_coop::kNetStateSolo && !wantCoopActive) {
            mWorldMapCoopDisabledPending.store(false, std::memory_order_release);
            mPendingWorldMapReload.store(false, std::memory_order_release);
            mGuestCoopActive = false;
            mStats.LastNetState = currentState;
            mDynamicCamera.Reset();
            mStats.DynamicCameraActive = false;
            mStats.LastCameraZoom = 1.0F;
            mStats.PeakCameraZoom = 1.0F;
            return kAddr.RootTaskCalcOrigPc;
        }

        if (sceneId == nsmb2_coop::Nsmb2SceneId::Course &&
            currentState == nsmb2_coop::kNetStateCoopActive) {
            mReturnedFromCoopCourse = true;
            mPostCourseIdleFrames = 0U;
        } else if (sceneId != nsmb2_coop::Nsmb2SceneId::Course &&
                   sceneId != nsmb2_coop::Nsmb2SceneId::CourseIn &&
                   sceneId != nsmb2_coop::Nsmb2SceneId::CourseSelect &&
                   sceneId != nsmb2_coop::Nsmb2SceneId::Congratulation &&
                   sceneId != nsmb2_coop::Nsmb2SceneId::ExceedCoinNum) {
            mReturnedFromCoopCourse = false;
            mPostCourseIdleFrames = 0U;
        }

        // On CourseSelect (World Map), defer 0 <-> 50 transitions until
        // WorldMapMgr::currentEvent == 39 (idle), WipeMgr fade-in is complete,
        // and ScCourseSelect::State_NetWait has finished so Mario & Luigi never
        // get trapped at scale = 0.01f (invisible inside the course dot).
        // After returning from a Co-op course, also hold automatic Settings/P2-drop
        // 50 -> 0 teardown for 45 consecutive idle frames (~0.75s) so Event 2 and
        // first-clear popups finish scaling players back to 1.0f before teardown.
        bool rawCourseSelectIdle = true;
        bool courseSelectIdle = true;
        if (sceneId == nsmb2_coop::Nsmb2SceneId::CourseSelect) {
            uint32_t wmMgrProbe = 0U;
            const bool hasLiveWorldMapMgr = ReadGuestPtr(mem, kAddr.WorldMapMgrPtr, &wmMgrProbe);
            rawCourseSelectIdle = IsCourseSelectSafeIdle(mem);
            if (mReturnedFromCoopCourse && hasLiveWorldMapMgr) {
                if (rawCourseSelectIdle) {
                    if (mPostCourseIdleFrames < 60U) {
                        ++mPostCourseIdleFrames;
                    }
                    if (mPostCourseIdleFrames >= 45U) {
                        mReturnedFromCoopCourse = false;
                    }
                } else {
                    mPostCourseIdleFrames = 0U;
                }
            }
            const bool explicitPauseToggle =
                mPendingWorldMapReload.load(std::memory_order_acquire);
            // Hold automatic P2-drop teardown (Settings coop still enabled, P2
            // controller slept/disconnected mid-course) through the 45-frame
            // Event 2 settle window so Mario & Luigi finish scaling 0.01 -> 1.0.
            // Explicit user disable (EffectiveEnabled()==false) or Pause toggle
            // still waits for WipeMgr idle, State_NetWait done, and Event == 39.
            const bool holdForPostCourseSettle =
                hasLiveWorldMapMgr && mReturnedFromCoopCourse &&
                EffectiveEnabled() && !explicitPauseToggle;
            courseSelectIdle = rawCourseSelectIdle && !holdForPostCourseSettle;
        }

        uint32_t nextState = nsmb2_coop::AdvanceBypassedNetState(
            currentState, wantCoopActive, sceneId, courseSelectIdle);

        // Stuck-in-37 (kNetStateSyncPaused) recovery: if SceneBase::preCreate ran
        // while mState was still 32 (skipping 37 -> 39), AdvanceBypassedNetState
        // would leave 37 stuck forever, blocking isSyncReady() and State_NetWait
        // (leaving Mario & Luigi at scale = 0.01f). Once the destination scene's
        // manager singleton is live for 3 consecutive frames in state 37, promote
        // cleanly to 50 (kNetStateCoopActive).
        if (wantCoopActive && nextState == nsmb2_coop::kNetStateSyncPaused) {
            uint32_t liveMgr = 0U;
            const bool destSceneLive =
                (sceneId == nsmb2_coop::Nsmb2SceneId::CourseSelect &&
                 ReadGuestPtr(mem, kAddr.WorldMapMgrPtr, &liveMgr)) ||
                (sceneId == nsmb2_coop::Nsmb2SceneId::Course &&
                 ReadGuestPtr(mem, kAddr.PlayerMgrPtr, &liveMgr));
            if (destSceneLive) {
                if (mSyncPausedStuckFrames < 16U) {
                    ++mSyncPausedStuckFrames;
                }
                if (mSyncPausedStuckFrames >= 3U) {
                    nextState = nsmb2_coop::kNetStateCoopActive;
                    mSyncPausedStuckFrames = 0U;
                }
            } else {
                mSyncPausedStuckFrames = 0U;
            }
        } else {
            mSyncPausedStuckFrames = 0U;
        }

        uint32_t errMgr = 0U;
        if (ReadGuestPtr(mem, kAddr.NetGameErrMgrPtr, &errMgr)) {
            ClearErrMgr(mem, errMgr);
        }

        uint32_t flagMgr = 0U;
        const bool hasFlagMgr = ReadGuestPtr(mem, kAddr.NetGameFlagMgrPtr, &flagMgr);
        if (hasFlagMgr) {
            (void)mem.Write32(flagMgr + Off::kFlagMgrNetPaused, 0U);
        }

        if (nextState == nsmb2_coop::kNetStateSolo) {
            CarryOverReserveItemToP1(mem);
            mLastCourseReserveP1 = 0xFFU;
            mLastCourseReserveP2 = 0xFFU;
            mLastMapReserveP1 = 0xFFU;
            mLastMapReserveP2 = 0xFFU;
            mWasInNativePauseMenu = false;
            mP2PauseSuppressedHold = 0U;
            mPrevP2MenuHold = 0U;
            (void)mem.Write32(netMgr + Off::kNetMgrState, nsmb2_coop::kNetStateSolo);
            (void)mem.Write8(netMgr + Off::kNetMgrIsClient, 0U);
            (void)mem.Write8(netMgr + Off::kNetMgrHidSyncActive, 0U);
            (void)mem.Write8(netMgr + Off::kNetMgrHidSyncState, nsmb2_coop::kHidSyncStateIdle);
            (void)mem.Write8(netMgr + Off::kNetMgrDisconnecting, 0U);
            (void)mem.Write8(netMgr + Off::kNetMgrStarted, 0U);
            if (hasFlagMgr) {
                (void)mem.Write8(flagMgr + Off::kFlagMgrDisconnectFlag, 0U);
            }
            mWorldMapCoopDisabledPending.store(false, std::memory_order_release);
            mGuestCoopActive = false;
            mStats.LastNetState = nsmb2_coop::kNetStateSolo;
            mDynamicCamera.Reset();
            mStats.DynamicCameraActive = false;
            mStats.LastCameraZoom = 1.0F;
            mStats.PeakCameraZoom = 1.0F;
            if (!wantCoopActive &&
                sceneId == nsmb2_coop::Nsmb2SceneId::CourseSelect &&
                courseSelectIdle) {
                const bool hadPendingReload =
                    mPendingWorldMapReload.exchange(false, std::memory_order_acq_rel);
                uint32_t wmMgrReloadProbe = 0U;
                const bool toreDownFromCoopOnLiveMap =
                    (currentState == nsmb2_coop::kNetStateCoopActive) &&
                    ReadGuestPtr(mem, kAddr.WorldMapMgrPtr, &wmMgrReloadProbe);
                if (hadPendingReload || toreDownFromCoopOnLiveMap) {
                    TriggerCourseSelectReload(mem);
                }
            }
            return kAddr.RootTaskCalcOrigPc;
        }

        // Active or transitioning co-op session: keep Host mode (mIsClient=0),
        // skip HidSync (mHidSyncActive=0), and temporarily clear mHidSyncState=0
        // so PadMgr::updateSyncedPads takes the solo P1 copy path.
        (void)mem.Write32(netMgr + Off::kNetMgrState, nextState);
        (void)mem.Write8(netMgr + Off::kNetMgrIsClient, 0U);
        (void)mem.Write8(netMgr + Off::kNetMgrLocalNodeId, 0U);
        (void)mem.Write8(netMgr + Off::kNetMgrRemoteNodeId, 1U);
        (void)mem.Write8(netMgr + Off::kNetMgrHidSyncActive, 0U);
        (void)mem.Write8(netMgr + Off::kNetMgrHidSyncState, nsmb2_coop::kHidSyncStateIdle);
        (void)mem.Write8(netMgr + Off::kNetMgrDisconnecting, 0U);
        (void)mem.Write8(netMgr + Off::kNetMgrStarted, 1U);

        mGuestCoopActive = true;
        mStats.LastNetState = nextState;
        mPendingMidFrameSync = (nextState == nsmb2_coop::kNetStateCoopActive);
        if (wantCoopActive &&
            nextState == nsmb2_coop::kNetStateCoopActive &&
            sceneId == nsmb2_coop::Nsmb2SceneId::CourseSelect &&
            courseSelectIdle &&
            mPendingWorldMapReload.exchange(false, std::memory_order_acq_rel)) {
            TriggerCourseSelectReload(mem);
        }

        // Snapshot PlayerMgr telemetry when in-course for live verification logs.
        uint32_t playerMgr = 0U;
        if (sceneId == nsmb2_coop::Nsmb2SceneId::Course &&
            ReadGuestPtr(mem, kAddr.PlayerMgrPtr, &playerMgr)) {
            uint16_t activeMask = 0U;
            uint32_t bubbleMask = 0U;
            uint32_t p1Ptr = 0U;
            uint32_t p2Ptr = 0U;
            (void)mem.Read16(playerMgr + Off::kPlayerMgrActiveMask, &activeMask);
            (void)mem.Read32(playerMgr + Off::kPlayerMgrBubbleMask, &bubbleMask);
            (void)mem.Read32(playerMgr + Off::kPlayerMgrPlayers + 0U, &p1Ptr);
            (void)mem.Read32(playerMgr + Off::kPlayerMgrPlayers + 4U, &p2Ptr);
            mStats.LastActiveMask = activeMask;
            mStats.LastBubbleMask = bubbleMask;
            mStats.LastP1Ptr = p1Ptr;
            mStats.LastP2Ptr = p2Ptr;
        } else if (sceneId != nsmb2_coop::Nsmb2SceneId::Course) {
            mStats.LastActiveMask = 0U;
            mStats.LastBubbleMask = 0U;
            mStats.LastP1Ptr = 0U;
            mStats.LastP2Ptr = 0U;
            mDynamicCamera.Reset();
            mStats.DynamicCameraActive = false;
            mStats.LastCameraZoom = 1.0F;
            mStats.PeakCameraZoom = 1.0F;
        }

        return kAddr.RootTaskCalcOrigPc;
    }

    // Hook 2: WipeMgr::calc pre-hook (fires once on WipeMgr::sTop after PadMgr::updateSyncedPads).
    template <typename Memory>
    uint32_t OnMidFramePre(uint32_t* r, Memory& mem) noexcept {
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        const auto& kAddr = mBuild->Addresses;

        if (mPackChain.Active()) {
            return kAddr.WipeMgrCalcOrigPc;
        }

        // Fire strictly once per frame when r0 == WipeMgr::sTop.
        uint32_t wipeTop = 0U;
        if (!ReadGuestPtr(mem, kAddr.WipeMgrTopPtr, &wipeTop) || r[0] != wipeTop) {
            return kAddr.WipeMgrCalcOrigPc;
        }

        // 1P Solo fast-path: NSMBUD-style Switch shoulder & trigger mapping!
        //   - Physical Switch L/R/ZL/ZR stay 1:1 (ZlZrAsShoulders = false).
        //   - In ScCourse (active gameplay, NOT paused):
        //       * ZL -> kSeadBtnDown (Ground Pound in mid-air / Crouch on ground)
        //       * L / R / ZR -> native NSMB2 Spin / Mid-Air Twirl (never regular ground jump!)
        //       * D-Pad Up -> Drop Reserve Item (stripped from guest D-pad so L-Stick Up
        //         enters doors/vines/up-pipes cleanly without D-Pad Up triggering doors!)
        //   - On World Map (CourseSelect):
        //       * ZL -> kSeadBtnL (World Prev), ZR -> kSeadBtnR (World Next)
        //   - Also restores saved Solo StageCamera state before StageCamera::execute()
        //     for R-Stick peek and 16:9 narrow-room centering.
        if (!mPendingMidFrameSync) {
            mCameraAppliedThisFrame = false;
            if (mDynamicCamera.HasSavedNativeState()) {
                mDynamicCamera.RestoreSavedNativeStageCamera(mem, kAddr.StageCameraPtr);
            }
            uint16_t rawSceneId = 0U;
            if (mem.Read16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId, &rawSceneId)) {
                mStats.LastSceneId = rawSceneId;
                const auto scene = static_cast<nsmb2_coop::Nsmb2SceneId>(rawSceneId);
                FilterMenuDiagonalStick(mem, scene);
                const bool onCourse = (scene == nsmb2_coop::Nsmb2SceneId::Course);
                const bool onWorldMap = (scene == nsmb2_coop::Nsmb2SceneId::CourseSelect);
                if (!onCourse) {
                    if (mStats.DynamicCameraActive || mDynamicCamera.HasSavedNativeState()) {
                        mDynamicCamera.Reset();
                        mStats.DynamicCameraActive = false;
                        mStats.LastCameraZoom = 1.0F;
                        mStats.PeakCameraZoom = 1.0F;
                    }
                }
                if (onCourse || onWorldMap) {
                    const bool courseUnpaused = onCourse && !IsCoursePaused();
                    const Nsmb2ReserveItemTrigger reserveTrigger = ReserveItemTrigger();
                    const bool p1Sideways = P1SidewaysJoyCon();
                    const uint32_t zlTargetBit =
                        courseUnpaused
                            ? nsmb2_coop::kSeadBtnDown
                            : (onWorldMap ? nsmb2_coop::kSeadBtnL : 0U);
                    const bool zrHeldNow =
                        (mP1ZrSource != nullptr) && mP1ZrSource(mP1ZrContext);
                    const bool zlHeldNow =
                        (zlTargetBit != 0U) && (mP1ZlSource != nullptr) &&
                        mP1ZlSource(mP1ZlContext);
                    const bool reserveHeldNow =
                        courseUnpaused && (mP1DpadUpSource != nullptr) &&
                        mP1DpadUpSource(mP1DpadUpContext);
                    const bool stripStickUpNow =
                        courseUnpaused && !p1Sideways &&
                        reserveTrigger == Nsmb2ReserveItemTrigger::StickUp;
                    // Skip all 5 SyncedPadP1 guest RAM reads on idle 1P frames
                    // when none of ZR, ZL, active reserve trigger, or StickUp stripping is needed!
                    if (zrHeldNow || mPrevP1ZrHeld || zlHeldNow || mPrevP1ZlBit != 0U ||
                        reserveHeldNow || mPrevP1DpadUpHeld || stripStickUpNow) {
                        nsmb2_coop::Nsmb2SyncedPad p1Pad{};
                        if (ReadSyncedPad(mem, kAddr.SyncedPadP1Addr, &p1Pad)) {
                            bool modified = MirrorP1ZrIntoPad(p1Pad, true);
                            modified = MirrorP1ZlIntoPad(p1Pad, zlTargetBit) || modified;
                            if (courseUnpaused && !p1Sideways) {
                                if (reserveTrigger == Nsmb2ReserveItemTrigger::DpadUp) {
                                    if (((p1Pad.Hold | p1Pad.Trig | p1Pad.Release) &
                                         nsmb2_coop::kSeadBtnUp) != 0U) {
                                        p1Pad.Hold &= ~nsmb2_coop::kSeadBtnUp;
                                        p1Pad.Trig &= ~nsmb2_coop::kSeadBtnUp;
                                        p1Pad.Release &= ~nsmb2_coop::kSeadBtnUp;
                                        modified = true;
                                    }
                                } else if (reserveTrigger == Nsmb2ReserveItemTrigger::StickUp) {
                                    if (((p1Pad.Hold | p1Pad.Trig | p1Pad.Release) &
                                         nsmb2_coop::kSeadStickUp) != 0U ||
                                        p1Pad.StickY > 0.0F) {
                                        p1Pad.Hold &= ~nsmb2_coop::kSeadStickUp;
                                        p1Pad.Trig &= ~nsmb2_coop::kSeadStickUp;
                                        p1Pad.Release &= ~nsmb2_coop::kSeadStickUp;
                                        if (p1Pad.StickY > 0.0F) {
                                            p1Pad.StickY = 0.0F;
                                        }
                                        modified = true;
                                    }
                                } else if (reserveTrigger == Nsmb2ReserveItemTrigger::Minus) {
                                    if (((p1Pad.Hold | p1Pad.Trig | p1Pad.Release) &
                                         nsmb2_coop::kSeadBtnSelect) != 0U) {
                                        p1Pad.Hold &= ~nsmb2_coop::kSeadBtnSelect;
                                        p1Pad.Trig &= ~nsmb2_coop::kSeadBtnSelect;
                                        p1Pad.Release &= ~nsmb2_coop::kSeadBtnSelect;
                                        modified = true;
                                    }
                                }
                            }
                            if (modified) {
                                WriteSyncedPad(mem, kAddr.SyncedPadP1Addr, p1Pad);
                            }
                        }
                    }
                    mPrevP1DpadUpHeld = reserveHeldNow;
                } else {
                    mPrevP1ZrHeld = false;
                    mPrevP1ZlBit = 0U;
                    mPrevP1DpadUpHeld = false;
                }
            } else {
                mPrevP1ZrHeld = false;
                mPrevP1ZlBit = 0U;
                mPrevP1DpadUpHeld = false;
            }
            return MaybeStepAutosave(
                r, mem, static_cast<nsmb2_coop::Nsmb2SceneId>(mStats.LastSceneId),
                kAddr.WipeMgrCalcOrigPc);
        }
        mPendingMidFrameSync = false;

        uint32_t netMgr = 0U;
        uint32_t state = 0U;
        if (!ReadGuestPtr(mem, kAddr.NetGameMgrPtr, &netMgr) ||
            !mem.Read32(netMgr + Off::kNetMgrState, &state) ||
            state != nsmb2_coop::kNetStateCoopActive) {
            return kAddr.WipeMgrCalcOrigPc;
        }

        // 1. Restore mHidSyncState = 5 so isSyncReady() == 1 for all actors/scenes/HUD.
        (void)mem.Write8(netMgr + Off::kNetMgrHidSyncState, nsmb2_coop::kHidSyncStateReady);
        ++mStats.MidFrameSyncs;

        const auto curScene = static_cast<nsmb2_coop::Nsmb2SceneId>(mStats.LastSceneId);
        FilterMenuDiagonalStick(mem, curScene);
        SyncCoopReserveItems(mem, curScene);
        const bool inCourse = (curScene == nsmb2_coop::Nsmb2SceneId::Course);
        const bool onWorldMap = (curScene == nsmb2_coop::Nsmb2SceneId::CourseSelect);
        const bool allowP1Zr = inCourse || onWorldMap;
        const bool coursePaused = inCourse && IsCoursePaused();
        uint32_t areaTask = 0U;
        uint8_t toadHouseFlag = 0U;
        const bool inToadHouse =
            inCourse &&
            ReadGuestPtr(mem, kAddr.AreaTaskPtr, &areaTask) &&
            mem.Read8(areaTask + Off::kAreaTaskToadHouseFlag, &toadHouseFlag) &&
            (toadHouseFlag != 0U);
        const bool worldMapOverlayPause = onWorldMap && IsWorldMapOverlayPause();
        const bool guestPauseMenu = IsGuestPauseMenuActive();
        const bool nativeGuestPauseMenu =
            (inCourse && guestPauseMenu) ||
            (onWorldMap && guestPauseMenu && !worldMapOverlayPause);

        // 2. Inspect P1 SyncedPad[0] for live ZL (Ground Pound/Crouch or World Prev),
        //    ZR (Spin/World Next), D-Pad Up (Reserve Item; stripped from guest pad so
        //    only L-Stick Up enters doors/vines/up-pipes), and L+R Bubble chord.
        bool p1Bubble = false;
        bool p1Reserve = false;
        nsmb2_coop::Nsmb2SyncedPad p1Pad{};
        const bool haveP1Pad = ReadSyncedPad(mem, kAddr.SyncedPadP1Addr, &p1Pad);
        bool p1PadDirty = false;
        if (haveP1Pad) {
            const uint32_t zlTargetBit =
                (inCourse && !coursePaused)
                    ? nsmb2_coop::kSeadBtnDown
                    : (onWorldMap ? nsmb2_coop::kSeadBtnL : 0U);
            p1PadDirty = MirrorP1ZrIntoPad(p1Pad, allowP1Zr);
            p1PadDirty = MirrorP1ZlIntoPad(p1Pad, zlTargetBit) || p1PadDirty;
        } else {
            mPrevP1ZrHeld = false;
            mPrevP1ZlBit = 0U;
        }
        const Nsmb2ReserveItemTrigger reserveTrigger = ReserveItemTrigger();
        const bool p1Sideways = P1SidewaysJoyCon();
        const bool p1SourceReserve =
            (mP1DpadUpSource != nullptr) && mP1DpadUpSource(mP1DpadUpContext);
        bool p1PadReserve = false;
        if (haveP1Pad && !p1Sideways) {
            switch (reserveTrigger) {
            case Nsmb2ReserveItemTrigger::DpadUp:
                p1PadReserve = ((p1Pad.Hold | p1Pad.Trig) & nsmb2_coop::kSeadBtnUp) != 0U;
                break;
            case Nsmb2ReserveItemTrigger::StickUp:
                p1PadReserve =
                    IsNsmb2StickUpReserveActive(p1Pad.StickX, p1Pad.StickY) ||
                    (((p1Pad.Hold | p1Pad.Trig) & nsmb2_coop::kSeadStickUp) != 0U &&
                     p1Pad.StickX == 0.0F && p1Pad.StickY == 0.0F);
                break;
            case Nsmb2ReserveItemTrigger::Minus:
                p1PadReserve = ((p1Pad.Hold | p1Pad.Trig) & nsmb2_coop::kSeadBtnSelect) != 0U;
                break;
            case Nsmb2ReserveItemTrigger::R3:
                p1PadReserve = false;
                break;
            }
        }
        const bool p1ReserveRaw = p1SourceReserve || p1PadReserve;
        if (haveP1Pad && inCourse && !coursePaused) {
            if (p1ReserveRaw && !mPrevP1DpadUpHeld && !inToadHouse) {
                p1Reserve = true;
                ++mStats.P1ReserveItems;
            }
            if (!p1Sideways) {
                if (reserveTrigger == Nsmb2ReserveItemTrigger::DpadUp) {
                    // Strip ONLY physical 3DS D-Pad Up (0x00010000); preserve kSeadStickUp
                    // (0x00100000) and StickY so L-Stick Up enters doors/vines/up-pipes natively!
                    if (((p1Pad.Hold | p1Pad.Trig | p1Pad.Release) & nsmb2_coop::kSeadBtnUp) != 0U) {
                        p1Pad.Hold &= ~nsmb2_coop::kSeadBtnUp;
                        p1Pad.Trig &= ~nsmb2_coop::kSeadBtnUp;
                        p1Pad.Release &= ~nsmb2_coop::kSeadBtnUp;
                        p1PadDirty = true;
                    }
                } else if (reserveTrigger == Nsmb2ReserveItemTrigger::StickUp) {
                    // Strip ONLY Left Stick Up (kSeadStickUp + positive StickY); preserve D-Pad Up!
                    if (((p1Pad.Hold | p1Pad.Trig | p1Pad.Release) & nsmb2_coop::kSeadStickUp) != 0U ||
                        p1Pad.StickY > 0.0F) {
                        p1Pad.Hold &= ~nsmb2_coop::kSeadStickUp;
                        p1Pad.Trig &= ~nsmb2_coop::kSeadStickUp;
                        p1Pad.Release &= ~nsmb2_coop::kSeadStickUp;
                        if (p1Pad.StickY > 0.0F) {
                            p1Pad.StickY = 0.0F;
                        }
                        p1PadDirty = true;
                    }
                } else if (reserveTrigger == Nsmb2ReserveItemTrigger::Minus) {
                    if (((p1Pad.Hold | p1Pad.Trig | p1Pad.Release) & nsmb2_coop::kSeadBtnSelect) != 0U) {
                        p1Pad.Hold &= ~nsmb2_coop::kSeadBtnSelect;
                        p1Pad.Trig &= ~nsmb2_coop::kSeadBtnSelect;
                        p1Pad.Release &= ~nsmb2_coop::kSeadBtnSelect;
                        p1PadDirty = true;
                    }
                }
            }
            if (!P1SpinFromFaceOnly() &&
                nsmb2_coop::DetectChordRisingEdge(p1Pad.Hold, p1Pad.Trig,
                                                  nsmb2_coop::kSeadBubbleChord)) {
                p1Bubble = true;
                mP1ChordLatched = true;
                ++mStats.P1Bubbles;
                // Suppress L/R wobble on the exact bubble-trigger frame.
                p1Pad.Hold &= ~nsmb2_coop::kSeadBubbleChord;
                p1Pad.Trig &= ~nsmb2_coop::kSeadBubbleChord;
                p1PadDirty = true;
            } else if ((p1Pad.Hold & nsmb2_coop::kSeadBubbleChord) == 0U) {
                mP1ChordLatched = false;
            }
        } else {
            mP1ChordLatched = false;
        }
        mPrevP1DpadUpHeld = inCourse ? p1ReserveRaw : false;

        // 3. Translate P2 Switch controller into native 20-byte SyncedPad[1]:
        //    - P2 ZL (HID bit 14) -> D-Pad Down (Ground Pound / Crouch) in-course
        //      (stripping kHidKeyZl so ZL never triggers kSeadBtnL!).
        //    - P2 ZR (HID bit 15) -> R (Spin / Twirl).
        //    - P2 Reserve Item trigger (full controller follows reserve_item_button:
        //      D-Pad Up / Stick Up / Minus / R3; single sideways Joy-Con always X),
        //      stripping ONLY the active trigger's guest direction/button during
        //      unpaused courses so the remaining direction enters doors/pipes cleanly!
        //    - P2 + (Start; or +/- on sideways Joy-Con) -> Pause on Course & World Map.
        //    - During native guest pause/confirm menus, pass P2 D-pad/Stick/A/B live
        //      into SyncedPad[0] so P2 can fully navigate/confirm/cancel!
        constexpr uint32_t kHidKeySelect = 1U << 2U;
        constexpr uint32_t kHidKeyDpadUp = 1U << 6U;
        constexpr uint32_t kHidKeyDpadDown = 1U << 7U;
        constexpr uint32_t kHidKeyZl = 1U << 14U;
        constexpr uint32_t kHidKeyZr = 1U << 15U;
        constexpr uint32_t kHidKeyR = 1U << 8U;
        constexpr uint32_t kHidKeyA = 1U << 0U;
        constexpr uint32_t kHidKeyX = 1U << 10U;
        constexpr uint32_t kHidKeyStickUp = 1U << 30U;
        uint32_t p2RawHid = mLastPort1.GuestButtons | mLastPort1.TapLatchedButtons;
        const bool p2RawDpadUp = (p2RawHid & kHidKeyDpadUp) != 0U;
        const bool p2RawSelect = (p2RawHid & kHidKeySelect) != 0U;
        const bool p2RawStickUp =
            IsNsmb2CirclePadUpReserveActive(mLastPort1.CirclePadX, mLastPort1.CirclePadY) ||
            ((p2RawHid & kHidKeyStickUp) != 0U &&
             mLastPort1.CirclePadX == 0 && mLastPort1.CirclePadY == 0);
        const bool p2RawR3 = mLastPort1R3Held;
        bool p2FullReserveNow = false;
        if (!mLastPort1.Sideways) {
            switch (reserveTrigger) {
            case Nsmb2ReserveItemTrigger::DpadUp:  p2FullReserveNow = p2RawDpadUp;  break;
            case Nsmb2ReserveItemTrigger::StickUp: p2FullReserveNow = p2RawStickUp; break;
            case Nsmb2ReserveItemTrigger::Minus:   p2FullReserveNow = p2RawSelect;  break;
            case Nsmb2ReserveItemTrigger::R3:      p2FullReserveNow = p2RawR3;      break;
            }
        }
        const bool p2ZlHeld = (p2RawHid & kHidKeyZl) != 0U;
        // Single sideways Joy-Con (P2) in active course gameplay, like P1's:
        //   X (top face button) -> Drop Reserve Item (stripped, never Run),
        //   A (right face button) -> Spin Jump (R; never a second Jump),
        //   B Jump / Swim, Y Run / Fireball / Grab, SL / SR Spin, SL + SR Bubble.
        // Only fresh presses inside active gameplay take the new meaning; a
        // latched button stays stripped until released (also across Pause).
        const bool p2Live = mLastPort1.Joined && mLastPort1.Connected;
        const bool p2SidewaysCourse = p2Live && mLastPort1.Sideways && inCourse && !coursePaused;
        // Both only while the button is on its own slot in the active Button
        // Mapping (exact parity with P1): a rebound X / A keeps its new meaning.
        const uint32_t p2OwnSlot = mLastPort1OwnSlotHid;
        const bool p2SidewaysX = p2Live && mLastPort1.Sideways && (p2OwnSlot & kHidKeyX) != 0U;
        const bool p2SidewaysA = p2Live && mLastPort1.Sideways && (p2RawHid & kHidKeyA) != 0U &&
                                 (p2OwnSlot & kHidKeyA) != 0U;
        bool p2SidewaysReserveEdge = false;
        if (!p2SidewaysX) {
            mP2SidewaysReserveLatch = false;
        } else if (p2SidewaysCourse && !mPrevP2SidewaysReserveHeld) {
            mP2SidewaysReserveLatch = true;
            p2SidewaysReserveEdge = true;
        }
        mPrevP2SidewaysReserveHeld = p2SidewaysX;
        if (!p2SidewaysA) {
            mP2SidewaysSpinLatch = false;
        } else if (p2SidewaysCourse && !inToadHouse && !mPrevP2SidewaysSpinHeld) {
            mP2SidewaysSpinLatch = true;
        }
        mPrevP2SidewaysSpinHeld = p2SidewaysA;
        bool p2SpinFromFaceOnly = false;
        if (mP2SidewaysReserveLatch) {
            p2RawHid &= ~kHidKeyX;
        }
        if (mP2SidewaysSpinLatch) {
            p2RawHid &= ~kHidKeyA;
            if (p2SidewaysCourse) {
                p2SpinFromFaceOnly = (p2RawHid & (kHidKeyR | kHidKeyZr)) == 0U;
                p2RawHid |= kHidKeyR;
            }
        }
        int16_t p2CirclePadY = mLastPort1.CirclePadY;
        if (inCourse) {
            p2RawHid &= ~kHidKeyZl;
            if (p2ZlHeld && !coursePaused) {
                p2RawHid |= kHidKeyDpadDown;
            }
            if (mLastPort1.Sideways) {
                // Single sideways Joy-Con has no D-Pad; keep stray D-Pad Up stripped.
                p2RawHid &= ~kHidKeyDpadUp;
            } else if (!coursePaused) {
                if (reserveTrigger == Nsmb2ReserveItemTrigger::DpadUp) {
                    // Strip ONLY physical D-Pad Up (bit 6); keep CirclePadY & bit 30 intact!
                    p2RawHid &= ~kHidKeyDpadUp;
                } else if (reserveTrigger == Nsmb2ReserveItemTrigger::StickUp) {
                    // Strip ONLY Left Stick Up (bit 30 + positive CirclePadY); keep D-Pad Up intact!
                    p2RawHid &= ~kHidKeyStickUp;
                    if (p2CirclePadY > 0) {
                        p2CirclePadY = 0;
                    }
                } else if (reserveTrigger == Nsmb2ReserveItemTrigger::Minus) {
                    p2RawHid &= ~kHidKeySelect;
                }
            }
        }
        if ((p2RawHid & kHidKeyZr) != 0U) {
            p2RawHid |= kHidKeyR;
        }
        nsmb2_coop::UpdateControllerStateFromHid(
            mP2State,
            mLastPort1.Joined,
            mLastPort1.Connected,
            p2RawHid,
            mLastPort1.CirclePadX,
            p2CirclePadY,
            false,
            false);

        bool p2Bubble = false;
        bool p2Reserve = false;
        if (inCourse) {
            if (mP2State.Joined && mP2State.Connected) {
                if (!coursePaused) {
                    if (!p2SpinFromFaceOnly &&
                        nsmb2_coop::DetectChordRisingEdge(mP2State.Pad.Hold, mP2State.Pad.Trig,
                                                          nsmb2_coop::kSeadBubbleChord)) {
                        p2Bubble = true;
                        mP2ChordLatched = true;
                        ++mStats.P2Bubbles;
                        mP2State.Pad.Hold &= ~nsmb2_coop::kSeadBubbleChord;
                        mP2State.Pad.Trig &= ~nsmb2_coop::kSeadBubbleChord;
                    } else if ((mP2State.Pad.Hold & nsmb2_coop::kSeadBubbleChord) == 0U) {
                        mP2ChordLatched = false;
                    }
                    // Rising edge of active Reserve Item trigger on upright controllers
                    // OR X on a sideways single Joy-Con drops P2's independent Reserve Item.
                    const bool p2FullReserve =
                        !mLastPort1.Sideways && p2FullReserveNow && !mPrevP2DpadUpHeld;
                    const bool p2SidewaysReserve = p2SidewaysReserveEdge;
                    if ((p2FullReserve || p2SidewaysReserve) && !inToadHouse) {
                        p2Reserve = true;
                        ++mStats.P2ReserveItems;
                    }
                } else {
                    mP2ChordLatched = false;
                }
                mPrevP2DpadUpHeld = p2FullReserveNow;
            } else {
                mP2ChordLatched = false;
                mPrevP2DpadUpHeld = false;
                // Mid-course P2 leave or temporary controller disconnect: PlayerMgr +0x50
                // (mActiveMask) bit 1 is 1 while Luigi is alive & unbubbled and cleared by
                // PlayerObject::onEnterBubble (0x002724DC), so pulsing P2 Bubble while bit 1
                // is set cleanly tucks Luigi into a native Co-op Bubble and stops immediately.
                if (!coursePaused && (mStats.LastActiveMask & 0x0002U) != 0U) {
                    p2Bubble = true;
                    ++mStats.P2Bubbles;
                }
            }
        } else {
            mP2ChordLatched = false;
            mPrevP2DpadUpHeld = false;
        }

        // Allow P2 to open/close Pause on both Courses and the World Map
        // (when WorldMapPause overlay is active, P2 + is handled by the overlay).
        if ((inCourse || onWorldMap) && mP2State.Joined && mP2State.Connected) {
            const bool p2PauseHeld = StarboardCtr::CoopPortTriggersPause(mLastPort1);
            if (p2PauseHeld && !mPrevP2PauseHeld && haveP1Pad && !worldMapOverlayPause) {
                p1Pad.Hold |= nsmb2_coop::kSeadBtnStart;
                p1Pad.Trig |= nsmb2_coop::kSeadBtnStart;
                p1PadDirty = true;
                ++mStats.P2Pauses;
            }
            mPrevP2PauseHeld = p2PauseHeld;
        } else {
            mPrevP2PauseHeld = false;
        }

        // Pure live player-driven pass-through of P2 D-pad/Stick/A/B into
        // SyncedPad[0] while a native guest Pause / Confirm dialog is open
        // (Course Pause, Confirm Return to Map, World Map Save/Quit Confirm).
        const uint32_t p2RawMenuHold =
            (mP2State.Joined && mP2State.Connected)
                ? ((mP2State.Pad.Hold & nsmb2_coop::kSeadMenuNavMask) &
                   ~MinorAxisStickStripMask(mP2State.Pad.StickX, mP2State.Pad.StickY))
                : 0U;
        if (nativeGuestPauseMenu && mP2State.Joined && mP2State.Connected && haveP1Pad) {
            uint32_t prevEffective = 0U;
            if (!mWasInNativePauseMenu) {
                mWasInNativePauseMenu = true;
                // Suppress only buttons P2 already held before Pause opened
                // (e.g. B while dashing or directional hold); fresh presses pass through immediately.
                mP2PauseSuppressedHold = p2RawMenuHold & mPrevP2MenuHold;
                prevEffective = 0U;
            } else {
                mP2PauseSuppressedHold &= p2RawMenuHold;
                prevEffective = mPrevP2MenuHold;
            }
            const uint32_t p2MenuHold = p2RawMenuHold & ~mP2PauseSuppressedHold;
            const uint32_t p2MenuTrig = p2MenuHold & ~prevEffective;
            const uint32_t p2MenuRel = ~p2MenuHold & prevEffective;
            mPrevP2MenuHold = p2MenuHold;
            if ((p2MenuHold | p2MenuTrig | p2MenuRel) != 0U) {
                p1Pad.Hold |= p2MenuHold;
                p1Pad.Trig |= p2MenuTrig;
                p1Pad.Release |= (p2MenuRel & ~p1Pad.Hold);
                p1PadDirty = true;
                if (p2MenuTrig != 0U) {
                    ++mStats.P2PauseMenuInputs;
                }
            }
        } else {
            mWasInNativePauseMenu = false;
            mP2PauseSuppressedHold = 0U;
            mPrevP2MenuHold = p2RawMenuHold;
        }

        if (haveP1Pad && p1PadDirty) {
            WriteSyncedPad(mem, kAddr.SyncedPadP1Addr, p1Pad);
        }

        mP2State.TriggerReserveItem = p2Reserve ? 1U : 0U;
        mP2State.TriggerBubble = p2Bubble ? 1U : 0U;
        WriteSyncedPad(mem, kAddr.SyncedPadP2Addr, mP2State.Pad);

        // 4. Invoke dNetGameData::packLocalPacket(netData) via GuestCallChain so
        //    lockstep barrier bytes, frame counters, and desync checksums stay 100%
        //    native, then mirror into P1 (+0x118) and P2 (+0x158) in OnPackPacketPost.
        uint32_t netData = 0U;
        if (!ReadGuestPtr(mem, kAddr.NetGameDataPtr, &netData)) {
            return kAddr.WipeMgrCalcOrigPc;
        }
        if (!mPackChain.Begin(r, kAddr.WipeMgrCalcOrigPc, 0U)) {
            ++mStats.ChainFaults;
            return kAddr.WipeMgrCalcOrigPc;
        }
        mPendingNetData = netData;
        mPendingP1Reserve = p1Reserve;
        mPendingP1Bubble = p1Bubble;
        mPendingP2Reserve = p2Reserve;
        mPendingP2Bubble = p2Bubble;

        const std::array<uint32_t, 1U> args{netData};
        const uint32_t callPc = mPackChain.Call(
            r, kAddr.NetGameDataPackLocalPc, nsmb2_coop::kCoopPackPacketPostPc, args);
        if (callPc == 0U) {
            ++mStats.ChainFaults;
            mPendingNetData = 0U;
            return mPackChain.Finish(r, true);
        }
        return callPc;
    }

    // Hook 2 post-call: mirrors packed 64B local packet into P1 & P2 recv slots
    // with independent per-player Reserve Item (byte 4) and Bubble (byte 5).
    template <typename Memory>
    uint32_t OnPackPacketPost(uint32_t* r, Memory& mem) noexcept {
        using Off = nsmb2_coop::Nsmb2CoopOffsets;
        if (!mPackChain.Active()) {
            ++mStats.ChainFaults;
            return 0U;
        }
        (void)mPackChain.Returned(r);
        const uint32_t netData = mPendingNetData;
        mPendingNetData = 0U;

        if (ValidGuestPtr(netData)) {
            constexpr uint32_t kWords = Off::kNetPacketSize / 4U;
            std::array<uint32_t, kWords> pkt{};
            bool ok = true;
            for (uint32_t i = 0U; i < kWords; ++i) {
                if (!mem.Read32(netData + Off::kNetDataLocalPacket + i * 4U, &pkt[i])) {
                    ok = false;
                    break;
                }
            }
            if (ok) {
                // Preserve P1 touchscreen StockIcon/BubbleIcon taps packed into localPkt[4..5]
                // while injecting P1 & P2 Switch controller triggers independently (never
                // leaking P1 touchscreen taps onto P2), folded directly into pkt[1] before write.
                static_assert(Off::kPktOffReserveItem == 4U && Off::kPktOffBubble == 5U);
                const uint8_t localReserve = static_cast<uint8_t>((pkt[1] >> 0U) & 0xFFU);
                const uint8_t localBubble = static_cast<uint8_t>((pkt[1] >> 8U) & 0xFFU);
                const uint32_t p1Res = (localReserve != 0U || mPendingP1Reserve) ? 1U : 0U;
                const uint32_t p1Bub = (localBubble != 0U || mPendingP1Bubble) ? 1U : 0U;
                const uint32_t p2Res = mPendingP2Reserve ? 1U : 0U;
                const uint32_t p2Bub = mPendingP2Bubble ? 1U : 0U;
                const uint32_t word1Hi = pkt[1] & 0xFFFF0000U;
                const uint32_t p1Word1 = word1Hi | p1Res | (p1Bub << 8U);
                const uint32_t p2Word1 = word1Hi | p2Res | (p2Bub << 8U);
                for (uint32_t i = 0U; i < kWords; ++i) {
                    (void)mem.Write32(netData + Off::kNetDataP1Packet + i * 4U,
                                      i == 1U ? p1Word1 : pkt[i]);
                    (void)mem.Write32(netData + Off::kNetDataP2Packet + i * 4U,
                                      i == 1U ? p2Word1 : pkt[i]);
                }
                ++mStats.PacketsPacked;
            }
        }

        mPendingP1Reserve = false;
        mPendingP1Bubble = false;
        mPendingP2Reserve = false;
        mPendingP2Bubble = false;
        const uint32_t resumePc = mPackChain.Finish(r, true);
        return MaybeStepAutosave(
            r, mem, static_cast<nsmb2_coop::Nsmb2SceneId>(mStats.LastSceneId), resumePc);
    }

    [[nodiscard]] bool MirrorP1ZrIntoPad(nsmb2_coop::Nsmb2SyncedPad& pad,
                                         bool allowMirror) noexcept {
        if (!allowMirror) {
            mPrevP1ZrHeld = false;
            return false;
        }
        const bool zrHeld = (mP1ZrSource != nullptr) ? mP1ZrSource(mP1ZrContext) : false;
        const bool wasHeld = mPrevP1ZrHeld;
        mPrevP1ZrHeld = zrHeld;
        if (zrHeld) {
            const uint32_t origHold = pad.Hold;
            pad.Hold |= nsmb2_coop::kSeadBtnR;
            if (!wasHeld && (origHold & nsmb2_coop::kSeadBtnR) == 0U) {
                pad.Trig |= nsmb2_coop::kSeadBtnR;
            }
            return true;
        }
        if (wasHeld && (pad.Hold & nsmb2_coop::kSeadBtnR) == 0U) {
            pad.Release |= nsmb2_coop::kSeadBtnR;
            return true;
        }
        return false;
    }

    [[nodiscard]] bool MirrorP1ZlIntoPad(nsmb2_coop::Nsmb2SyncedPad& pad,
                                         uint32_t targetBit) noexcept {
        const bool zlHeld = (targetBit != 0U) && (mP1ZlSource != nullptr) &&
                            mP1ZlSource(mP1ZlContext);
        const uint32_t prevBit = mPrevP1ZlBit;
        const uint32_t nextBit = zlHeld ? targetBit : 0U;
        mPrevP1ZlBit = nextBit;
        bool modified = false;
        if (prevBit != 0U && prevBit != nextBit && (pad.Hold & prevBit) == 0U) {
            pad.Release |= prevBit;
            modified = true;
        }
        if (nextBit != 0U) {
            const uint32_t origHold = pad.Hold;
            pad.Hold |= nextBit;
            if (prevBit != nextBit && (origHold & nextBit) == 0U) {
                pad.Trig |= nextBit;
            }
            modified = true;
        }
        return modified;
    }

    [[nodiscard]] bool IsCoursePaused() const noexcept {
        return (mP1CoursePausedSource != nullptr) && mP1CoursePausedSource(mP1CoursePausedContext);
    }

    [[nodiscard]] bool IsWorldMapOverlayPause() const noexcept {
        return (mWorldMapOverlayPauseSource != nullptr) &&
               mWorldMapOverlayPauseSource(mWorldMapOverlayPauseContext);
    }

    [[nodiscard]] bool IsGuestPauseMenuActive() const noexcept {
        if (mGuestPauseMenuSource != nullptr) {
            return mGuestPauseMenuSource(mGuestPauseMenuContext);
        }
        return IsCoursePaused();
    }

    [[nodiscard]] bool HasTwoControllersLinked() const noexcept {
        return (mTwoControllersLinkedSource != nullptr) &&
               mTwoControllersLinkedSource(mTwoControllersLinkedContext);
    }

    [[nodiscard]] uint32_t ConnectedControllerCount() const noexcept {
        return (mConnectedControllerCountSource != nullptr)
                   ? mConnectedControllerCountSource(mConnectedControllerCountContext)
                   : 1U;
    }

    [[nodiscard]] bool EffectiveEnabled() const noexcept {
        return mSettingsEnabled.load(std::memory_order_acquire) ||
               mTitleCoopSelected.load(std::memory_order_acquire) ||
               mWorldMapCoopSelected.load(std::memory_order_acquire);
    }

    std::atomic<bool> mSettingsEnabled{false};
    std::atomic<bool> mPlayerCollisionEnabled{true}; // Default: Vanilla (1)
    std::atomic<bool> mDynamicCameraEnabled{true};   // Default: Dynamic (1)
    std::atomic<uint8_t> mCameraDistance{0U};        // Default: Normal (0)
    std::atomic<bool> mSoloCameraEnabled{false};     // Enabled by runtime for 16:9 narrow-room centering
    std::atomic<bool> mAlwaysReturnToMap{false};     // QoL: unlock Return to Map on uncleared courses
    std::atomic<bool> mAlwaysSaveOnMap{false};       // QoL: unlock Save on World Map before W6 Bowser
    std::atomic<bool> mAutosaveAfterLevel{false};    // QoL: silent permanent save after every course clear
    std::atomic<bool> mTitleCoopSelected{false};
    std::atomic<bool> mWorldMapCoopSelected{false};
    std::atomic<bool> mWorldMapCoopDisabledPending{false};
    std::atomic<bool> mPendingWorldMapReload{false};
    std::atomic<PairingState> mPairingState{PairingState::Idle};
    std::atomic<PairingState> mSoloPairingState{PairingState::Idle};
    const nsmb2_coop::Nsmb2CoopBuild* mBuild = nullptr;
    BuildSupport mSupport = BuildSupport::NotChecked;
    bool mGuestCoopActive = false;
    bool mPostRestoreCoopProbePending = false;
    bool mPostRestoreHookReconcilePending = false;
    uint8_t mSyncPausedStuckFrames = 0U;
    bool mReturnedFromCoopCourse = false;
    uint8_t mPostCourseIdleFrames = 0U;
    bool mLiveCollisionPatched = false;
    uint32_t mSyncedCollisionP1 = 0U;
    uint32_t mSyncedCollisionP2 = 0U;
    bool mCameraAppliedThisFrame = false;
    bool mPendingMidFrameSync = false;
    uint32_t mPendingNetData = 0U;
    uint32_t mPendingTitleLayout = 0U;
    uint32_t mPendingTitleModeCtrl = 0U;
    uint32_t mPendingTitleModeChoice = 0U;
    bool mPendingP1Reserve = false;
    bool mPendingP1Bubble = false;
    bool mPendingP2Reserve = false;
    bool mPendingP2Bubble = false;
    bool mPrevP2PauseHeld = false;
    bool mWasInNativePauseMenu = false;
    uint32_t mP2PauseSuppressedHold = 0U;
    uint32_t mPrevP2MenuHold = 0U;
    uint8_t mLastCourseReserveP1 = 0xFFU;
    uint8_t mLastCourseReserveP2 = 0xFFU;
    uint8_t mLastMapReserveP1 = 0xFFU;
    uint8_t mLastMapReserveP2 = 0xFFU;
    bool mP1ChordLatched = false;
    bool mP2ChordLatched = false;
    bool mPrevP1ZrHeld = false;
    uint32_t mPrevP1ZlBit = 0U;
    bool mPrevP1DpadUpHeld = false;
    bool mPrevP2DpadUpHeld = false;
    bool mPrevP2SidewaysReserveHeld = false;
    bool mPrevP2SidewaysSpinHeld = false;
    bool mP2SidewaysReserveLatch = false;
    bool mP2SidewaysSpinLatch = false;
    std::atomic<bool> mP1SpinFromFaceOnly{false};
    std::atomic<bool> mP1SidewaysJoyCon{false};
    std::atomic<uint8_t> mReserveItemTrigger{0U};
    Port1SourceFn mPort1Source = &DefaultPort1Source;
    Port1SampleSourceFn mPort1SampleSource = nullptr;
    void* mPort1SampleContext = nullptr;
    uint32_t mLastPort1OwnSlotHid = 0U;
    bool mLastPort1R3Held = false;
    void* mPort1Context = nullptr;
    P1ZrSourceFn mP1ZrSource = &DefaultP1ZrSource;
    void* mP1ZrContext = nullptr;
    P1ZlSourceFn mP1ZlSource = &DefaultP1ZlSource;
    void* mP1ZlContext = nullptr;
    P1DpadUpSourceFn mP1DpadUpSource = &DefaultP1DpadUpSource;
    void* mP1DpadUpContext = nullptr;
    P1RightStickSourceFn mP1RightStickSource = &DefaultP1RightStickSource;
    void* mP1RightStickContext = nullptr;
    P1CoursePausedSourceFn mP1CoursePausedSource = &DefaultP1CoursePausedSource;
    void* mP1CoursePausedContext = nullptr;
    WorldMapOverlayPauseSourceFn mWorldMapOverlayPauseSource =
        &DefaultWorldMapOverlayPauseSource;
    void* mWorldMapOverlayPauseContext = nullptr;
    GuestPauseMenuSourceFn mGuestPauseMenuSource = nullptr;
    void* mGuestPauseMenuContext = nullptr;
    TwoControllersLinkedFn mTwoControllersLinkedSource = &DefaultTwoControllersLinked;
    void* mTwoControllersLinkedContext = nullptr;
    ConnectedControllerCountFn mConnectedControllerCountSource = &DefaultConnectedControllerCount;
    void* mConnectedControllerCountContext = nullptr;
    StarboardCtr::CoopPortInput mLastPort1{};
    nsmb2_coop::Nsmb2CoopControllerState mP2State{};
    starboard::coop::GuestCallChain mPackChain{};
    starboard::coop::GuestCallChain mTitleMatchChain{};
    starboard::coop::GuestCallChain mTitleModeChain{};
    starboard::coop::GuestCallChain mCoursePauseChain{};
    starboard::coop::GuestCallChain mMapSaveChain{};
    starboard::coop::GuestCallChain mAutosaveChain{};
    MapPauseQolTargets mMapPauseQol{};
    bool mMapPauseQolRodataScanned = false;
    bool mBowserFlagSpoofed = false;
    uint32_t mSavedBowserFlagAddr = 0U;
    uint8_t mSavedBowserFlagOrig = 0U;
    bool mAutosaveInMainCourse = false;
    bool mAutosavePending = false;
    uint32_t mAutosavePendingGameData = 0U;
    uint32_t mAutosavePendingSaveMgr = 0U;
    uint8_t mAutosavePendingSlot = 0U;
    nsmb2_coop::Nsmb2DynamicCoopCamera mDynamicCamera{};
    Stats mStats{};
};

} // namespace StarboardTitle
