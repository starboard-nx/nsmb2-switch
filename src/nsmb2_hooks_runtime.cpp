#include "nsmb2_hooks_entry.h"

#include "nsmb2_boot_romfs.h"
#include "nsmb2_cheats.h"
#include "nsmb2_coin_rush_layout.h"
#include "nsmb2_coop_hooks.h"
#include "nsmb2_door_stick_icon.h"
#include "nsmb2_dynamic_atlas_subtiles.h"
#include "nsmb2_extra_fragment_states.h"
#include "nsmb2_file_select_layout.h"
#include "nsmb2_nsmbud_overlay.h"
#include "nsmb2_runtime_hooks.h"
#include "nsmb2_ui_guest_state.h"
#include "nsmb2_ui_i18n.h"

#if defined(__SWITCH__)
#include "fast/backends/gfx_deko3d.h"
#include "sm3dl/renderer/azahar_texture_pack.h"
#include "sm3dl/renderer/pica_texture_decode.h"
#include "sm3dl_hang_watchdog.h"
#include "sm3dl_native_hid_edge_capture.h"
#include "sm3dl_switch_loading_screen.h"
#include "starboard_hd_rumble.h"
#include <switch.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>

namespace StarboardTitle {

namespace {

Nsmb2RuntimeHooks& RuntimeHooks() noexcept {
    static Nsmb2RuntimeHooks hooks;
    return hooks;
}

Nsmb2Cheats& GameplayCheats() noexcept {
    static Nsmb2Cheats cheats;
    return cheats;
}

std::atomic<bool>& P1ZrHeld() noexcept {
    static std::atomic<bool> held{false};
    return held;
}

std::atomic<bool>& P1ZlHeld() noexcept {
    static std::atomic<bool> held{false};
    return held;
}

std::atomic<bool>& P1DpadUpHeld() noexcept {
    static std::atomic<bool> held{false};
    return held;
}

std::atomic<bool>& P1CoursePaused() noexcept {
    static std::atomic<bool> paused{false};
    return paused;
}

std::atomic<bool>& WorldMapOverlayPause() noexcept {
    static std::atomic<bool> active{false};
    return active;
}

std::atomic<bool>& WorldMapFullViewOpen() noexcept {
    static std::atomic<bool> active{false};
    return active;
}

std::atomic<bool>& GuestPauseMenuActive() noexcept {
    static std::atomic<bool> active{false};
    return active;
}

std::atomic<uint32_t>& PrevP2WorldMapPauseButtons() noexcept {
    static std::atomic<uint32_t> buttons{0U};
    return buttons;
}

std::atomic<bool>& WasWorldMapPauseOverlayActive() noexcept {
    static std::atomic<bool> active{false};
    return active;
}

std::atomic<bool>& HostUiHoldingInput() noexcept {
    static std::atomic<bool> holding{false};
    return holding;
}

bool ReadNsmb2P1ZrHeld(void*) noexcept {
    return P1ZrHeld().load(std::memory_order_acquire);
}

bool ReadNsmb2P1ZlHeld(void*) noexcept {
    return P1ZlHeld().load(std::memory_order_acquire);
}

bool ReadNsmb2P1DpadUpHeld(void*) noexcept {
    return P1DpadUpHeld().load(std::memory_order_acquire);
}

bool ReadNsmb2P1CoursePaused(void*) noexcept {
    return P1CoursePaused().load(std::memory_order_acquire);
}

bool ReadNsmb2WorldMapOverlayPause(void*) noexcept {
    return WorldMapOverlayPause().load(std::memory_order_acquire);
}

bool ReadNsmb2GuestPauseMenuActive(void*) noexcept {
    return GuestPauseMenuActive().load(std::memory_order_acquire);
}

#if defined(__SWITCH__)
[[nodiscard]] Sm3dlNativeGame::SwitchNpadStyleKind DetectSwitchNpadStyle(HidNpadIdType npadId) noexcept {
    const u32 style = hidGetNpadStyleSet(npadId);
    if ((style & HidNpadStyleTag_NpadFullKey) != 0U) {
        return Sm3dlNativeGame::SwitchNpadStyleKind::FullKey;
    }
    if ((style & HidNpadStyleTag_NpadJoyDual) != 0U) {
        return Sm3dlNativeGame::SwitchNpadStyleKind::JoyDual;
    }
    if ((style & HidNpadStyleTag_NpadJoyLeft) != 0U) {
        return Sm3dlNativeGame::SwitchNpadStyleKind::JoyLeft;
    }
    if ((style & HidNpadStyleTag_NpadJoyRight) != 0U) {
        return Sm3dlNativeGame::SwitchNpadStyleKind::JoyRight;
    }
    return Sm3dlNativeGame::SwitchNpadStyleKind::None;
}

[[nodiscard]] bool ReadSwitchNpadRaw(
    HidNpadIdType npadId,
    Sm3dlNativeGame::SwitchNpadStyleKind& styleOut,
    uint64_t& buttonsOut,
    int32_t& lxOut, int32_t& lyOut,
    int32_t& rxOut, int32_t& ryOut) noexcept {
    styleOut = DetectSwitchNpadStyle(npadId);
    buttonsOut = 0U;
    lxOut = lyOut = rxOut = ryOut = 0;
    if (styleOut == Sm3dlNativeGame::SwitchNpadStyleKind::None) {
        return false;
    }
    constexpr u32 kConnMask = static_cast<u32>(HidNpadAttribute_IsConnected);
    constexpr u32 kDualConnMask =
        static_cast<u32>(HidNpadAttribute_IsConnected) |
        static_cast<u32>(HidNpadAttribute_IsLeftConnected) |
        static_cast<u32>(HidNpadAttribute_IsRightConnected);
    if (styleOut == Sm3dlNativeGame::SwitchNpadStyleKind::FullKey) {
        HidNpadFullKeyState st{};
        if (hidGetNpadStatesFullKey(npadId, &st, 1U) > 0U && (st.attributes & kConnMask) != 0U) {
            buttonsOut = st.buttons;
            lxOut = st.analog_stick_l.x;
            lyOut = st.analog_stick_l.y;
            rxOut = st.analog_stick_r.x;
            ryOut = st.analog_stick_r.y;
            return true;
        }
        return false;
    }
    if (styleOut == Sm3dlNativeGame::SwitchNpadStyleKind::JoyDual) {
        HidNpadJoyDualState st{};
        if (hidGetNpadStatesJoyDual(npadId, &st, 1U) > 0U && (st.attributes & kDualConnMask) != 0U) {
            buttonsOut = st.buttons;
            lxOut = st.analog_stick_l.x;
            lyOut = st.analog_stick_l.y;
            rxOut = st.analog_stick_r.x;
            ryOut = st.analog_stick_r.y;
            return true;
        }
        return false;
    }
    if (styleOut == Sm3dlNativeGame::SwitchNpadStyleKind::JoyLeft) {
        HidNpadJoyLeftState st{};
        if (hidGetNpadStatesJoyLeft(npadId, &st, 1U) > 0U && (st.attributes & kConnMask) != 0U) {
            buttonsOut = st.buttons;
            lxOut = st.analog_stick_l.x;
            lyOut = st.analog_stick_l.y;
            return true;
        }
        return false;
    }
    if (styleOut == Sm3dlNativeGame::SwitchNpadStyleKind::JoyRight) {
        HidNpadJoyRightState st{};
        if (hidGetNpadStatesJoyRight(npadId, &st, 1U) > 0U && (st.attributes & kConnMask) != 0U) {
            buttonsOut = st.buttons;
            rxOut = st.analog_stick_r.x;
            ryOut = st.analog_stick_r.y;
            return true;
        }
        return false;
    }
    return false;
}

[[nodiscard]] bool IsSwitchNpadConnected(HidNpadIdType npadId) noexcept {
    Sm3dlNativeGame::SwitchNpadStyleKind style = Sm3dlNativeGame::SwitchNpadStyleKind::None;
    uint64_t buttons = 0U;
    int32_t lx = 0, ly = 0, rx = 0, ry = 0;
    return ReadSwitchNpadRaw(npadId, style, buttons, lx, ly, rx, ry);
}

[[nodiscard]] bool IsSwitchHandheldConnected() noexcept {
    const u32 style = hidGetNpadStyleSet(HidNpadIdType_Handheld);
    if ((style & HidNpadStyleTag_NpadHandheld) == 0U) {
        return false;
    }
    HidNpadHandheldState st{};
    constexpr u32 kHandheldConnMask = static_cast<u32>(HidNpadAttribute_IsConnected);
    return hidGetNpadStatesHandheld(HidNpadIdType_Handheld, &st, 1U) > 0U &&
           (st.attributes & kHandheldConnMask) != 0U;
}

// Player 1 is a single sideways Joy-Con: the same rule as starboard-ctr's
// PollNativeA32Input (no handheld pair, Npad No1 is JoyLeft / JoyRight alone).
[[nodiscard]] bool DetectP1SidewaysJoyCon() noexcept {
    if (IsSwitchHandheldConnected()) {
        return false;
    }
    return Sm3dlNativeGame::IsSwitchNpadSidewaysStyle(DetectSwitchNpadStyle(HidNpadIdType_No1));
}

void ReadP1SwitchStickClicks(bool& l3Out, bool& r3Out) noexcept {
    l3Out = false;
    r3Out = false;
    if (IsSwitchHandheldConnected()) {
        HidNpadHandheldState st{};
        if (hidGetNpadStatesHandheld(HidNpadIdType_Handheld, &st, 1U) > 0U &&
            (st.attributes & static_cast<u32>(HidNpadAttribute_IsConnected)) != 0U) {
            l3Out = (st.buttons & HidNpadButton_StickL) != 0U;
            r3Out = (st.buttons & HidNpadButton_StickR) != 0U;
        }
        return;
    }
    Sm3dlNativeGame::SwitchNpadStyleKind style = Sm3dlNativeGame::SwitchNpadStyleKind::None;
    uint64_t rawButtons = 0U;
    int32_t lx = 0, ly = 0, rx = 0, ry = 0;
    if (ReadSwitchNpadRaw(HidNpadIdType_No1, style, rawButtons, lx, ly, rx, ry) &&
        !Sm3dlNativeGame::IsSwitchNpadSidewaysStyle(style)) {
        l3Out = (rawButtons & HidNpadButton_StickL) != 0U;
        r3Out = (rawButtons & HidNpadButton_StickR) != 0U;
    }
}

[[nodiscard]] bool LaunchSwitchCoopControllerApplet() noexcept {
    Sm3dlNativeGame::HangWatch::PauseScope watchdogPause;

    // Show strictly 2 player slots (Mario & Luigi) inside Horizon's native
    // Controller Support Applet, requiring 2 linked controllers (no single-handheld).
    const std::array<HidNpadIdType, 3U> twoPlayerIds = {
        HidNpadIdType_No1,
        HidNpadIdType_No2,
        HidNpadIdType_Handheld,
    };
    (void)hidSetSupportedNpadIdType(twoPlayerIds.data(), twoPlayerIds.size());
    (void)hidSetSupportedNpadStyleSet(HidNpadStyleSet_NpadStandard);
    (void)hidSetNpadJoyHoldType(HidNpadJoyHoldType_Horizontal);

    HidLaControllerSupportArg arg{};
    hidLaCreateControllerSupportArg(&arg);
    arg.hdr.player_count_min = 2;
    arg.hdr.player_count_max = 2;
    arg.hdr.enable_take_over_connection = 0;
    arg.hdr.enable_left_justify = 1;
    arg.hdr.enable_permit_joy_dual = 1;
    arg.hdr.enable_single_mode = 0;
    arg.hdr.enable_identification_color = 1;
    arg.identification_color[0] = {228U, 38U, 32U, 255U};  // Mario Red
    arg.identification_color[1] = {38U, 178U, 68U, 255U};  // Luigi Green
    arg.enable_explain_text = 1;
    (void)hidLaSetExplainText(&arg, "Mario", HidNpadIdType_No1);
    (void)hidLaSetExplainText(&arg, "Luigi", HidNpadIdType_No2);

    HidLaControllerSupportResultInfo resultInfo{};
    const Result rc = hidLaShowControllerSupport(&resultInfo, &arg);

    // Keep the 2-player Npad ID set (No1, No2, Handheld) intact after the
    // applet returns so Horizon preserves paired single Joy-Con splits and
    // HOME -> Change Grip/Order continues to show 2 player slots.
    const bool confirmed = R_SUCCEEDED(rc) && resultInfo.player_count >= 2;
    std::fprintf(stderr, "NSMB2_COOP_APPLET rc=0x%x players=%d confirmed=%d\n",
                 rc, static_cast<int>(resultInfo.player_count), confirmed ? 1 : 0);
    return confirmed;
}

[[nodiscard]] bool LaunchSwitchSoloControllerApplet() noexcept {
    Sm3dlNativeGame::HangWatch::PauseScope watchdogPause;

    // Ask Horizon's native Controller Support Applet to choose 1 controller
    // for Solo Play when 2+ controllers are connected (supports Handheld,
    // Pro Controller, Dual Joy-Con, and single sideways Joy-Con).
    const std::array<HidNpadIdType, 2U> onePlayerIds = {
        HidNpadIdType_No1,
        HidNpadIdType_Handheld,
    };
    (void)hidSetSupportedNpadIdType(onePlayerIds.data(), onePlayerIds.size());
    (void)hidSetSupportedNpadStyleSet(HidNpadStyleSet_NpadStandard);
    (void)hidSetNpadJoyHoldType(HidNpadJoyHoldType_Horizontal);

    HidLaControllerSupportArg arg{};
    hidLaCreateControllerSupportArg(&arg);
    arg.hdr.player_count_min = 1;
    arg.hdr.player_count_max = 1;
    arg.hdr.enable_take_over_connection = 0;
    arg.hdr.enable_left_justify = 1;
    arg.hdr.enable_permit_joy_dual = 1;
    arg.hdr.enable_single_mode = 1;
    arg.hdr.enable_identification_color = 1;
    arg.identification_color[0] = {228U, 38U, 32U, 255U};  // Mario Red
    arg.enable_explain_text = 1;
    (void)hidLaSetExplainText(&arg, "Mario", HidNpadIdType_No1);

    HidLaControllerSupportResultInfo resultInfo{};
    const Result rc = hidLaShowControllerSupport(&resultInfo, &arg);

    // Restore the 2-player Npad ID set (No1, No2, Handheld) so switching back
    // to Co-op works cleanly while capping HOME -> Change Grip/Order at 2 slots.
    const std::array<HidNpadIdType, 3U> twoPlayerIds = {
        HidNpadIdType_No1,
        HidNpadIdType_No2,
        HidNpadIdType_Handheld,
    };
    (void)hidSetSupportedNpadIdType(twoPlayerIds.data(), twoPlayerIds.size());
    (void)hidSetSupportedNpadStyleSet(HidNpadStyleSet_NpadStandard);
    (void)hidSetNpadJoyHoldType(HidNpadJoyHoldType_Horizontal);

    const bool confirmed = R_SUCCEEDED(rc);
    std::fprintf(stderr, "NSMB2_SOLO_APPLET rc=0x%x players=%d confirmed=%d\n",
                 rc, static_cast<int>(resultInfo.player_count), confirmed ? 1 : 0);
    return confirmed;
}
#else
[[nodiscard]] bool LaunchSwitchCoopControllerApplet() noexcept {
    return StarboardCtr::IsCoopPortScripted(1U);
}

[[nodiscard]] bool LaunchSwitchSoloControllerApplet() noexcept {
    return true;
}
#endif

[[nodiscard]] bool HasTwoControllersLinked(void*) noexcept {
    if (StarboardCtr::IsCoopPortScripted(1U)) {
        return true;
    }
#if defined(__SWITCH__)
    return IsSwitchNpadConnected(HidNpadIdType_No1) && IsSwitchNpadConnected(HidNpadIdType_No2);
#else
    return false;
#endif
}

[[nodiscard]] uint32_t CountConnectedSwitchControllers(void*) noexcept {
    if (StarboardCtr::IsCoopPortScripted(1U)) {
        return 2U;
    }
#if defined(__SWITCH__)
    uint32_t count = IsSwitchHandheldConnected() ? 1U : 0U;
    for (uint32_t i = 0U; i < 8U; ++i) {
        const auto id = static_cast<HidNpadIdType>(HidNpadIdType_No1 + i);
        if (IsSwitchNpadConnected(id)) {
            ++count;
        }
    }
    return count;
#else
    return 1U;
#endif
}

Nsmb2CoopHooks& CoopHooks() noexcept;

[[nodiscard]] Nsmb2P2PadSample ReadNsmb2Port1Sample(void*) noexcept {
    if (StarboardCtr::IsCoopPortScripted(1U)) {
        Nsmb2P2PadSample scripted{};
        scripted.Port = StarboardCtr::ReadCoopPort(1U);
        scripted.OwnSlotHid = Nsmb2OwnSlotHidFromMapping(
            scripted.Port, Nsmb2ActiveButtonMappingForStyle(scripted.Port.Sideways));
        return scripted;
    }
#if defined(__SWITCH__)
    if (!CoopHooks().Enabled()) {
        return {};
    }
    Sm3dlNativeGame::SwitchNpadStyleKind style = Sm3dlNativeGame::SwitchNpadStyleKind::None;
    uint64_t rawButtons = 0U;
    int32_t lx = 0, ly = 0, rx = 0, ry = 0;
    const bool connected = ReadSwitchNpadRaw(
        HidNpadIdType_No2, style, rawButtons, lx, ly, rx, ry);

    Nsmb2P2PadSample idle{};
    idle.Port.Joined = true;
    idle.Port.Connected = connected;
    if (!connected) {
        return idle;
    }
    // Suppress P2 gameplay buttons/sticks while the Starboard Settings menu or
    // another host modal holds input (including P2's L3+R3 / B release hold
    // right after closing Settings), while preserving Connected=true so Luigi
    // never triggers a false disconnect-bubble!
    if (HostUiHoldingInput().load(std::memory_order_acquire)) {
        return idle;
    }

    StarboardCtr::HdRumble::SetPlayer2NpadSlot(1U);
    // Rotated single sideways Joy-Con buttons, its Settings stick click
    // stripped, through Player 1's active Button Mapping; X on its own slot is
    // its Reserve Item button (see Nsmb2CoopPadFromSwitchNpad).
    return Nsmb2CoopPadFromSwitchNpad(style, rawButtons, lx, ly, rx, ry);
#else
    Nsmb2P2PadSample desktop{};
    desktop.Port = StarboardCtr::ReadCoopPort(1U);
    desktop.OwnSlotHid = Nsmb2OwnSlotHidFromMapping(
        desktop.Port, Nsmb2ActiveButtonMappingForStyle(desktop.Port.Sideways));
    return desktop;
#endif
}

[[nodiscard]] StarboardCtr::CoopPortInput ReadNsmb2Port1Input(void* context) noexcept {
    return ReadNsmb2Port1Sample(context).Port;
}

Nsmb2CoopHooks& CoopHooks() noexcept {
    static Nsmb2CoopHooks hooks;
    static const bool initialized = [&]() noexcept {
        hooks.SetPort1Source(&ReadNsmb2Port1Input, nullptr);
        hooks.SetPort1SampleSource(&ReadNsmb2Port1Sample, nullptr);
        hooks.SetTwoControllersLinkedSource(&HasTwoControllersLinked, nullptr);
        hooks.SetConnectedControllerCountSource(&CountConnectedSwitchControllers, nullptr);
        hooks.SetP1ZrSource(&ReadNsmb2P1ZrHeld, nullptr);
        hooks.SetP1ZlSource(&ReadNsmb2P1ZlHeld, nullptr);
        hooks.SetP1DpadUpSource(&ReadNsmb2P1DpadUpHeld, nullptr);
        hooks.SetSoloCameraEnabled(true);
        hooks.SetP1CoursePausedSource(&ReadNsmb2P1CoursePaused, nullptr);
        hooks.SetWorldMapOverlayPauseSource(&ReadNsmb2WorldMapOverlayPause, nullptr);
        hooks.SetGuestPauseMenuSource(&ReadNsmb2GuestPauseMenuActive, nullptr);
        return true;
    }();
    (void)initialized;
    return hooks;
}

std::atomic<uint32_t>& LastCoopExtraPorts() noexcept {
    static std::atomic<uint32_t> ports{0xFFFFFFFFU};
    return ports;
}

std::atomic<bool>& OpeningSkipPending() noexcept {
    static std::atomic<bool> pending{false};
    return pending;
}

std::atomic<bool>& OpeningSkipAudioCleanupActive() noexcept {
    static std::atomic<bool> active{false};
    return active;
}

std::atomic<bool>& TitleAttractSkipPending() noexcept {
    static std::atomic<bool> pending{false};
    return pending;
}

std::atomic<int32_t>& PendingPauseButtonId() noexcept {
    static std::atomic<int32_t> buttonId{-1};
    return buttonId;
}

std::atomic<uint32_t>& CachedOpeningBgmSoundMgrPtr() noexcept {
    static std::atomic<uint32_t> addr{0U};
    return addr;
}

std::atomic<bool>& OpeningBgmSoundMgrScanned() noexcept {
    static std::atomic<bool> scanned{false};
    return scanned;
}

StarboardCtr::CutsceneSkipStatus Nsmb2CutsceneSkipQueryStatus(void*) noexcept {
    StarboardCtr::CutsceneSkipStatus status{};
    status.Mode = StarboardCtr::CutsceneSkipTriggerMode::HoldPlus;
    status.HoldDurationSec = StarboardCtr::CutsceneSkipController::kDefaultHoldDurationSec;
    const auto snap = LoadNsmb2UiGuestSnapshot();
    if (!snap.Valid || snap.Scene != Nsmb2SceneId::OpeningDemo || !snap.OpeningDemoActive) {
        return status;
    }
    const bool pending = OpeningSkipPending().load(std::memory_order_acquire);
    status.Active = true;
    // CutsceneSkipProvider::HiddenUntilPressed keeps the pill hidden while idle
    // and reveals it immediately in warm gold on a single continuous + hold.
    status.Waiting = snap.OpeningDemoReadyToSkip && !pending;
    return status;
}

bool Nsmb2CutsceneSkipTrigger(void*) noexcept {
    const auto snap = LoadNsmb2UiGuestSnapshot();
    if (!snap.Valid || snap.Scene != Nsmb2SceneId::OpeningDemo || !snap.OpeningDemoReadyToSkip) {
        return false;
    }
    OpeningSkipPending().store(true, std::memory_order_release);
    return true;
}

void SyncNsmb2CoopExtraPorts() noexcept {
    const uint32_t want = CoopHooks().WantExtraPorts();
    if (LastCoopExtraPorts().exchange(want, std::memory_order_relaxed) != want) {
        StarboardCtr::SetCoopExtraPorts(want);
    }
}

Nsmb2NsmbudOverlay& NsmbudOverlay() noexcept {
    static Nsmb2NsmbudOverlay overlay;
    return overlay;
}

struct Nsmb2HudVisibilityAtomics {
    std::atomic<bool> ShowLives{true};
    std::atomic<bool> ShowStarCoins{true};
    std::atomic<bool> ShowTimer{true};
    std::atomic<bool> ShowScore{true};
    std::atomic<bool> ShowReserveItem{true};
    std::atomic<bool> ShowPMeter{true};
    std::atomic<bool> ShowWorldMap{true};
    std::atomic<bool> ShowCoins{true};

    [[nodiscard]] Nsmb2HudVisibility Load() const noexcept {
        Nsmb2HudVisibility vis{};
        vis.ShowLives = ShowLives.load(std::memory_order_acquire);
        vis.ShowStarCoins = ShowStarCoins.load(std::memory_order_acquire);
        vis.ShowTimer = ShowTimer.load(std::memory_order_acquire);
        vis.ShowScore = ShowScore.load(std::memory_order_acquire);
        vis.ShowReserveItem = ShowReserveItem.load(std::memory_order_acquire);
        vis.ShowPMeter = ShowPMeter.load(std::memory_order_acquire);
        vis.ShowWorldMap = ShowWorldMap.load(std::memory_order_acquire);
        vis.ShowCoins = ShowCoins.load(std::memory_order_acquire);
        return vis;
    }
};

Nsmb2HudVisibilityAtomics& HudVisibilityAtomics() noexcept {
    static Nsmb2HudVisibilityAtomics atomics;
    return atomics;
}

StarboardCtr::TitleOverlayInputResult Nsmb2OverlayHandleInput(
    const StarboardCtr::TitleOverlayInput& input) noexcept {
    // Handle native Switch 2-controller pairing prompt synchronously on the host
    // UI thread when the player selects "Co-op Play" with < 2 controllers linked.
    if (CoopHooks().CurrentPairingState() == Nsmb2CoopHooks::PairingState::Requested) {
        const bool confirmed = LaunchSwitchCoopControllerApplet();
        CoopHooks().CompletePairing(confirmed);
        StarboardCtr::TitleOverlayInputResult pairingRes{};
        pairingRes.HoldsGuest = true;
        pairingRes.SwallowButtons = 0xFFFFFFFFU;
        pairingRes.SwallowSticks = true;
        pairingRes.SwallowPointer = true;
        return pairingRes;
    }

    // Handle native Switch 1-player controller picker synchronously on the host
    // UI thread when the player selects "Solo Play" while 2+ controllers are connected.
    if (CoopHooks().CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Requested) {
        const bool confirmed = LaunchSwitchSoloControllerApplet();
        CoopHooks().CompleteSoloPairing(confirmed);
        StarboardCtr::TitleOverlayInputResult pairingRes{};
        pairingRes.HoldsGuest = true;
        pairingRes.SwallowButtons = 0xFFFFFFFFU;
        pairingRes.SwallowSticks = true;
        pairingRes.SwallowPointer = true;
        return pairingRes;
    }

    const auto snap = LoadNsmb2UiGuestSnapshot();

    const bool desiredCoop = CoopHooks().DesiredCoopActive(snap.Valid && snap.NetCoopActive);
    NsmbudOverlay().SetCoopActiveForDisplay(desiredCoop);
#if defined(__SWITCH__)
    const bool p1Sideways = DetectP1SidewaysJoyCon();
    const bool p2Sideways = desiredCoop &&
        Sm3dlNativeGame::IsSwitchNpadSidewaysStyle(DetectSwitchNpadStyle(HidNpadIdType_No2));
#else
    const bool p1Sideways = NsmbudOverlay().P1SidewaysJoyCon();
    const bool p2Sideways = NsmbudOverlay().P2SidewaysJoyCon();
#endif
    const Nsmb2ReserveItemTrigger reserveTrigger = CoopHooks().ReserveItemTrigger();
    NsmbudOverlay().SetP1SidewaysJoyCon(p1Sideways);
    NsmbudOverlay().SetP2SidewaysJoyCon(p2Sideways);
    CoopHooks().SetP1SidewaysJoyCon(p1Sideways);
    NsmbudOverlay().SetReserveItemTrigger(reserveTrigger);
    NsmbudOverlay().SetAlwaysSaveOnMapForDisplay(CoopHooks().AlwaysSaveOnMapEnabled());
    NsmbudOverlay().SetHideTimerForDisplay(GameplayCheats().ShouldShiftScoreForHiddenTimer());
    NsmbudOverlay().SetHudVisibility(HudVisibilityAtomics().Load());

    // Pure live pass-through of P2 D-pad/Stick/A/B/+ into the 4-option World Map
    // Pause overlay so P2 can navigate, confirm, cancel, and close Pause cleanly.
    const bool worldMapPauseActive =
        !input.Blocked && !input.SettingsMenuOpen && snap.Valid &&
        snap.Scene == Nsmb2SceneId::CourseSelect &&
        IsPanelVisible(snap.CoursePauseTopState) &&
        IsPanelVisible(snap.CommonWindowState) &&
        snap.CommonWindowLayoutType <= 2U && !snap.CommonWindowWaitSpinner;
    StarboardCtr::TitleOverlayInput mergedInput = input;
#if defined(__SWITCH__)
    if (reserveTrigger == Nsmb2ReserveItemTrigger::R3 && !p1Sideways &&
        !input.Blocked && !input.SettingsMenuOpen) {
        bool l3Held = false;
        bool r3Held = false;
        ReadP1SwitchStickClicks(l3Held, r3Held);
        if (l3Held) {
            mergedInput.Held |= StarboardCtr::TitleOverlayButton::L3;
        }
        if (r3Held) {
            mergedInput.Held |= StarboardCtr::TitleOverlayButton::R3;
        }
    }
#endif
    if (desiredCoop && worldMapPauseActive && !input.Blocked && !input.SettingsMenuOpen) {
        const uint32_t curP2Btns = CoopPortToOverlayPauseButtons(ReadNsmb2Port1Input(nullptr));
        const uint32_t prevP2Btns = PrevP2WorldMapPauseButtons().exchange(
            curP2Btns, std::memory_order_acq_rel);
        const bool wasWorldMapPause = WasWorldMapPauseOverlayActive().exchange(
            true, std::memory_order_acq_rel);
        if (wasWorldMapPause) {
            const uint32_t p2Pressed = curP2Btns & ~prevP2Btns;
            mergedInput.Pressed |= p2Pressed;
            if (mergedInput.GuestPadValid) {
                mergedInput.GuestPressed |= p2Pressed;
            }
        }
    } else {
        PrevP2WorldMapPauseButtons().store(0U, std::memory_order_release);
        WasWorldMapPauseOverlayActive().store(false, std::memory_order_release);
    }

    auto res = NsmbudOverlay().HandleInput(mergedInput, snap);
    if (NsmbudOverlay().ConsumeTitleAttractSkipRequested()) {
        TitleAttractSkipPending().store(true, std::memory_order_release);
    }
    if (const int32_t pauseBtnId = NsmbudOverlay().ConsumePendingPauseButtonId();
        pauseBtnId >= 0) {
        PendingPauseButtonId().store(pauseBtnId, std::memory_order_release);
    }
    if (NsmbudOverlay().ConsumeCoopToggleRequested()) {
        const auto toggle = CoopHooks().ToggleWorldMapCoop(
            snap.Valid && snap.NetCoopActive,
            []() noexcept { return LaunchSwitchCoopControllerApplet(); },
            []() noexcept { return LaunchSwitchSoloControllerApplet(); });
        SyncNsmb2CoopExtraPorts();
        NsmbudOverlay().SetCoopActiveForDisplay(toggle.CoopActiveAfter);
        if (toggle.Changed) {
            NsmbudOverlay().NotifyCoopToggleFlash(input.Seconds);
            // Exit the World Map Pause menu cleanly via direct guest ButtonGroup
            // dispatch (zero timed inputs) so Co-op <-> Solo applies immediately.
            PendingPauseButtonId().store(
                Nsmb2UiOffsets::kCommonWindowBtnIdContinue, std::memory_order_release);
            res.SoundEffect = StarboardCtr::UiSfxEvent::Confirm;
            if (toggle.SyncSettingsOff) {
                res.SettingKey = "coop_enabled";
                res.SettingValue = 0;
            }
        } else {
            res.SoundEffect = StarboardCtr::UiSfxEvent::Cancel;
        }
        if (toggle.LaunchedApplet) {
            res.HoldsGuest = true;
            res.SwallowButtons = 0xFFFFFFFFU;
            res.SwallowSticks = true;
            res.SwallowPointer = true;
        }
    }
    const uint32_t heldButtons = input.GuestPadValid ? input.GuestHeld : input.Held;
    // Single sideways Joy-Con: A held as Spin Jump rides the ZR -> R mirror.
    const bool sidewaysSpin = NsmbudOverlay().SidewaysSpinHeld();
    const bool zrPhysical = !input.Blocked && !input.SettingsMenuOpen &&
                            (res.SwallowButtons & (StarboardCtr::TitleOverlayButton::R |
                                                   StarboardCtr::TitleOverlayButton::ZR)) == 0U &&
                            (heldButtons & StarboardCtr::TitleOverlayButton::ZR) != 0U;
    const bool zrHeld = zrPhysical || sidewaysSpin;
    CoopHooks().SetP1SpinFromFaceOnly(
        sidewaysSpin && !zrPhysical &&
        (heldButtons & StarboardCtr::TitleOverlayButton::R) == 0U);
    const bool zlHeld = !input.Blocked && !input.SettingsMenuOpen &&
                        (res.SwallowButtons & (StarboardCtr::TitleOverlayButton::L |
                                               StarboardCtr::TitleOverlayButton::ZL)) == 0U &&
                        (heldButtons & StarboardCtr::TitleOverlayButton::ZL) != 0U;
    const bool coursePaused = input.Blocked || input.SettingsMenuOpen || input.DialogVisible ||
                              (snap.Valid && (IsPanelVisible(snap.CommonWindowState) ||
                                              IsPanelVisible(snap.CoursePauseTopState)));
    const bool guestPauseMenu = !input.Blocked && !input.SettingsMenuOpen && snap.Valid &&
                                (IsPanelVisible(snap.CommonWindowState) ||
                                 IsPanelVisible(snap.CoursePauseTopState));
    // P1 Reserve Item: active reserve_item_button trigger on full controllers
    // (D-Pad Up / Stick Up / Minus / R3), or X on a single sideways Joy-Con in
    // active course gameplay (its stick click is reserved for Starboard Settings).
    const bool dpadUpHeld =
        !input.Blocked && !input.SettingsMenuOpen &&
        (p1Sideways
             ? NsmbudOverlay().SidewaysReserveHeld()
             : Nsmb2NsmbudOverlay::IsFullControllerReserveTriggerHeld(mergedInput, reserveTrigger));
    P1ZrHeld().store(zrHeld, std::memory_order_release);
    P1ZlHeld().store(zlHeld, std::memory_order_release);
    P1DpadUpHeld().store(dpadUpHeld, std::memory_order_release);
    P1CoursePaused().store(coursePaused, std::memory_order_release);
    WorldMapOverlayPause().store(
        NsmbudOverlay().Mode() == Nsmb2OverlayMode::WorldMapPause,
        std::memory_order_release);
    WorldMapFullViewOpen().store(
        NsmbudOverlay().Mode() == Nsmb2OverlayMode::WorldMapFullView,
        std::memory_order_release);
    GuestPauseMenuActive().store(guestPauseMenu, std::memory_order_release);
    HostUiHoldingInput().store(input.SettingsMenuOpen || input.Blocked, std::memory_order_release);
    return res;
}

void Nsmb2OverlayDraw(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept {
    NsmbudOverlay().Draw(canvas, seconds);
}

bool Nsmb2OverlayVisible() noexcept {
    return NsmbudOverlay().Visible();
}

StarboardCtr::TitleOverlayLowerPicture Nsmb2OverlayLowerPicture() noexcept {
    return NsmbudOverlay().LowerPictureMode();
}

#if defined(__SWITCH__)
struct Nsmb2SubTileBackgroundWorker {
    std::mutex Mutex;
    std::thread Thread;
    std::atomic<bool> StopRequested{false};

    ~Nsmb2SubTileBackgroundWorker() noexcept {
        StopAndJoin();
    }

    void StopAndJoin() noexcept {
        std::thread toJoin;
        {
            std::lock_guard<std::mutex> lock(Mutex);
            StopRequested.store(true, std::memory_order_release);
            toJoin = std::move(Thread);
        }
        if (toJoin.joinable()) {
            toJoin.join();
        }
    }
};

Nsmb2SubTileBackgroundWorker& SubTileBackgroundWorker() noexcept {
    static Nsmb2SubTileBackgroundWorker worker;
    return worker;
}
#endif

void StopNsmb2SubTileBackgroundWorker() noexcept {
#if defined(__SWITCH__)
    SubTileBackgroundWorker().StopAndJoin();
#endif
}

void Nsmb2OverlayShutdown() noexcept {
    StopNsmb2SubTileBackgroundWorker();
    NsmbudOverlay().Shutdown();
    OpeningSkipPending().store(false, std::memory_order_release);
    OpeningSkipAudioCleanupActive().store(false, std::memory_order_release);
    TitleAttractSkipPending().store(false, std::memory_order_release);
    PendingPauseButtonId().store(-1, std::memory_order_release);
    CachedOpeningBgmSoundMgrPtr().store(0U, std::memory_order_release);
    OpeningBgmSoundMgrScanned().store(false, std::memory_order_release);
    P1ZrHeld().store(false, std::memory_order_release);
    P1ZlHeld().store(false, std::memory_order_release);
    P1DpadUpHeld().store(false, std::memory_order_release);
    P1CoursePaused().store(false, std::memory_order_release);
    WorldMapOverlayPause().store(false, std::memory_order_release);
    WorldMapFullViewOpen().store(false, std::memory_order_release);
    GuestPauseMenuActive().store(false, std::memory_order_release);
    PrevP2WorldMapPauseButtons().store(0U, std::memory_order_release);
    WasWorldMapPauseOverlayActive().store(false, std::memory_order_release);
    HostUiHoldingInput().store(false, std::memory_order_release);
    SharedNsmb2UiGuestBridge().Reset();
}

void LogBuildSignature(const Nsmb2RuntimeHooks& hooks) noexcept {
    const Nsmb2RuntimeHooks::Stats& stats = hooks.GetStats();
    const Nsmb2BuildInfo* build = hooks.Build();
    const std::string_view regionName = Nsmb2BuildRegionName(stats.Region);
    const char* productCode = build != nullptr ? build->ProductCode : "unknown";
    std::fprintf(stderr,
                 "NSMB2_BUILD_SIGNATURE matched=%d region=%.*s product=%s "
                 "title_id=%016llX bg_widen_hook=%d unreadable_checks=%u\n",
                 stats.SignatureMatches ? 1 : 0,
                 static_cast<int>(regionName.size()), regionName.data(),
                 productCode,
                 static_cast<unsigned long long>(build != nullptr ? build->TitleId : 0ULL),
                 stats.VtableHookPatched ? 1 : 0,
                 stats.UnreadableChecks);
}

void LogCoopStatus(const Nsmb2CoopHooks& coop) noexcept {
    const Nsmb2CoopHooks::Stats& s = coop.GetStats();
    const std::string_view regionName = Nsmb2BuildRegionName(s.Region);
    std::fprintf(stderr,
                 "NSMB2_COOP_HOOKS enabled=%d support=%u region=%.*s root_hook=%d wipe_hook=%d "
                 "title_match_hook=%d title_mode_hook=%d course_pause_hook=%d "
                 "map_qol=%d map_save_hook=%d "
                 "cam_dyn=%d cam_hooks=%d/%d "
                 "player_collision=%d collision_hook=%d "
                 "npad_players=%u unreadable_checks=%u\n",
                 s.Enabled ? 1 : 0,
                 static_cast<unsigned>(s.Support),
                 static_cast<int>(regionName.size()), regionName.data(),
                 s.RootTaskPatched ? 1 : 0,
                 s.WipeMgrPatched ? 1 : 0,
                 s.TitleMatchPatched ? 1 : 0,
                 s.TitleModePatched ? 1 : 0,
                 s.CoursePausePatched ? 1 : 0,
                 s.MapPauseQolResolved ? 1 : 0,
                 s.MapPauseSavePatched ? 1 : 0,
                 coop.DynamicCameraEnabled() ? 1 : 0,
                 s.CourseSceneExecPatched ? 1 : 0,
                 s.PlayerObjExecPatched ? 1 : 0,
                 coop.PlayerCollisionEnabled() ? 1 : 0,
                 s.PlayerCollisionHookPatched ? 1 : 0,
                 StarboardCtr::CoopSupportedNpadPlayers(coop.WantExtraPorts()),
                 s.UnreadableChecks);
}

bool Nsmb2CheatsShouldUpdate() noexcept {
    return RuntimeHooks().ShouldUpdate() || CoopHooks().ShouldUpdate() ||
           GameplayCheats().ShouldUpdate();
}

void Nsmb2CheatsUpdate(const StarboardCtr::TitleCheatMemory& memory) noexcept {
    Nsmb2RuntimeHooks& hooks = RuntimeHooks();
    if (hooks.Update(memory)) {
        LogBuildSignature(hooks);
    }
    Nsmb2CoopHooks& coop = CoopHooks();
    const Nsmb2BuildInfo* build = hooks.Build();
    const Nsmb2UiAddressTable* uiAddrs =
        (build != nullptr) ? FindNsmb2UiAddresses(build->Region) : nullptr;
    Nsmb2UiGuestSnapshot snap{};
    if (uiAddrs != nullptr && uiAddrs->Supported) {
        const auto resolveSoundMgrPtr = [&]() noexcept -> uint32_t {
            uint32_t soundMgrPtr = CachedOpeningBgmSoundMgrPtr().load(std::memory_order_acquire);
            if (soundMgrPtr == 0U && build != nullptr &&
                !OpeningBgmSoundMgrScanned().exchange(true, std::memory_order_acq_rel)) {
                soundMgrPtr = TryResolveOpeningBgmSoundMgrPtr(memory, *build);
                if (soundMgrPtr != 0U) {
                    CachedOpeningBgmSoundMgrPtr().store(soundMgrPtr, std::memory_order_release);
                }
            }
            return soundMgrPtr;
        };
        if (OpeningSkipPending().load(std::memory_order_acquire)) {
            const bool triggered = TryTriggerNsmb2OpeningCutsceneSkip(memory, *uiAddrs);
            if (triggered) {
                OpeningSkipPending().store(false, std::memory_order_release);
                OpeningSkipAudioCleanupActive().store(true, std::memory_order_release);
                if (const uint32_t soundMgrPtr = resolveSoundMgrPtr(); soundMgrPtr != 0U) {
                    (void)TryFadeOutNsmb2OpeningDemoBgm(memory, soundMgrPtr);
                }
            }
        }
        if (TitleAttractSkipPending().load(std::memory_order_acquire)) {
            const bool triggered = TryTriggerNsmb2TitleAttractSkip(memory, *uiAddrs);
            if (triggered) {
                TitleAttractSkipPending().store(false, std::memory_order_release);
                if (const uint32_t soundMgrPtr = resolveSoundMgrPtr(); soundMgrPtr != 0U) {
                    (void)TryFadeOutNsmb2TitleAttractSfx(memory, soundMgrPtr);
                }
            }
        }
        snap = ReadNsmb2UiGuestSnapshot(
            memory, *uiAddrs, WorldMapFullViewOpen().load(std::memory_order_acquire));
        if (OpeningSkipAudioCleanupActive().load(std::memory_order_acquire)) {
            if (snap.Valid && snap.Scene == Nsmb2SceneId::OpeningDemo &&
                snap.OpeningDemoEndPhase != 0U) {
                if (const uint32_t soundMgrPtr = resolveSoundMgrPtr(); soundMgrPtr != 0U) {
                    (void)TryFadeOutNsmb2OpeningDemoBgm(memory, soundMgrPtr);
                }
            } else {
                OpeningSkipAudioCleanupActive().store(false, std::memory_order_release);
            }
        }
        if (const int32_t pauseBtnId = PendingPauseButtonId().load(std::memory_order_acquire);
            pauseBtnId >= 0) {
            if (!snap.Valid || snap.Scene != Nsmb2SceneId::CourseSelect ||
                snap.CommonWindowLayoutType > 2U ||
                snap.CommonWindowState == Nsmb2PanelLifecycle::Hidden ||
                snap.CommonWindowState == Nsmb2PanelLifecycle::Closing) {
                PendingPauseButtonId().store(-1, std::memory_order_release);
            } else if (snap.CommonWindowState == Nsmb2PanelLifecycle::Active) {
                if (TryConfirmNsmb2CommonWindowButton(memory, *uiAddrs, pauseBtnId)) {
                    PendingPauseButtonId().store(-1, std::memory_order_release);
                }
            }
        }
        if (!snap.Valid || snap.Scene != Nsmb2SceneId::OpeningDemo || !snap.OpeningDemoReadyToSkip) {
            OpeningSkipPending().store(false, std::memory_order_release);
        }
        if (!snap.Valid || snap.Scene != Nsmb2SceneId::TitleMenu || snap.TitleAttractDemoState != 3U) {
            TitleAttractSkipPending().store(false, std::memory_order_release);
        }
        // Returning to Title Mode Select (Solo / Co-op / Options) clears any
        // prior Title Co-op selection so choosing Solo Play stays cleanly 1P.
        if (snap.Valid && snap.Scene == Nsmb2SceneId::TitleMenu &&
            (snap.PlayerSelectState == Nsmb2PanelLifecycle::Opening ||
             snap.PlayerSelectState == Nsmb2PanelLifecycle::Active)) {
            coop.NotifyTitleModeSelectVisible();
        }
        // Only inspect/lift PauseTop_00 N_Pause_00 (and hide World Map top-screen
        // N_Save_00 / N_Wait_00 orphaned "Saving..." text) when PauseTop_00 is
        // actually visible (zero overhead on unpaused gameplay/map frames).
        if (IsPanelVisible(snap.CoursePauseTopState)) {
            (void)TryLiftNsmb2PauseBanner(memory, *uiAddrs, snap);
            (void)TryHideNsmb2PauseTopSaveText(memory, *uiAddrs, snap);
        }
        PublishNsmb2UiGuestSnapshot(snap);
    }
    auto mem = memory;
    if (coop.Update(mem)) {
        LogCoopStatus(coop);
    }
    GameplayCheats().Update(mem, build, snap, coop.WipeMgrPatched());
    SyncNsmb2CoopExtraPorts();
}

void Nsmb2CheatsResetIdleState() noexcept {
    RuntimeHooks().ResetIdleState();
    CoopHooks().ResetIdleState();
    GameplayCheats().ResetIdleState();
    OpeningSkipPending().store(false, std::memory_order_release);
    OpeningSkipAudioCleanupActive().store(false, std::memory_order_release);
    TitleAttractSkipPending().store(false, std::memory_order_release);
    PendingPauseButtonId().store(-1, std::memory_order_release);
    CachedOpeningBgmSoundMgrPtr().store(0U, std::memory_order_release);
    OpeningBgmSoundMgrScanned().store(false, std::memory_order_release);
    P1ZrHeld().store(false, std::memory_order_release);
    P1ZlHeld().store(false, std::memory_order_release);
    P1DpadUpHeld().store(false, std::memory_order_release);
    P1CoursePaused().store(false, std::memory_order_release);
    WorldMapOverlayPause().store(false, std::memory_order_release);
    WorldMapFullViewOpen().store(false, std::memory_order_release);
    GuestPauseMenuActive().store(false, std::memory_order_release);
    PrevP2WorldMapPauseButtons().store(0U, std::memory_order_release);
    WasWorldMapPauseOverlayActive().store(false, std::memory_order_release);
    HostUiHoldingInput().store(false, std::memory_order_release);
}

void Nsmb2CheatsNoteStateRestored() noexcept {
    RuntimeHooks().NoteStateRestored();
    CoopHooks().NoteStateRestored();
    GameplayCheats().NoteStateRestored();
    NsmbudOverlay().NoteStateRestored();
    OpeningSkipPending().store(false, std::memory_order_release);
    OpeningSkipAudioCleanupActive().store(false, std::memory_order_release);
    TitleAttractSkipPending().store(false, std::memory_order_release);
    PendingPauseButtonId().store(-1, std::memory_order_release);
    CachedOpeningBgmSoundMgrPtr().store(0U, std::memory_order_release);
    OpeningBgmSoundMgrScanned().store(false, std::memory_order_release);
    P1ZrHeld().store(false, std::memory_order_release);
    P1ZlHeld().store(false, std::memory_order_release);
    P1DpadUpHeld().store(false, std::memory_order_release);
    P1CoursePaused().store(false, std::memory_order_release);
    WorldMapOverlayPause().store(false, std::memory_order_release);
    WorldMapFullViewOpen().store(false, std::memory_order_release);
    GuestPauseMenuActive().store(false, std::memory_order_release);
    PrevP2WorldMapPauseButtons().store(0U, std::memory_order_release);
    WasWorldMapPauseOverlayActive().store(false, std::memory_order_release);
    HostUiHoldingInput().store(false, std::memory_order_release);
    SharedNsmb2UiGuestBridge().Reset();
    SyncNsmb2CoopExtraPorts();
}

size_t Nsmb2CheatsSaveStateBlob(uint8_t* out, size_t capacity) noexcept {
    return RuntimeHooks().SaveStateBlob(out, capacity);
}

void Nsmb2CheatsNoteStateRestoredWithBlob(const uint8_t* data, size_t size) noexcept {
    RuntimeHooks().NoteStateRestoredWithBlob(data, size);
    CoopHooks().NoteStateRestored();
    GameplayCheats().NoteStateRestored();
    NsmbudOverlay().NoteStateRestored();
    OpeningSkipPending().store(false, std::memory_order_release);
    OpeningSkipAudioCleanupActive().store(false, std::memory_order_release);
    TitleAttractSkipPending().store(false, std::memory_order_release);
    PendingPauseButtonId().store(-1, std::memory_order_release);
    CachedOpeningBgmSoundMgrPtr().store(0U, std::memory_order_release);
    OpeningBgmSoundMgrScanned().store(false, std::memory_order_release);
    P1ZrHeld().store(false, std::memory_order_release);
    P1ZlHeld().store(false, std::memory_order_release);
    P1DpadUpHeld().store(false, std::memory_order_release);
    P1CoursePaused().store(false, std::memory_order_release);
    WorldMapOverlayPause().store(false, std::memory_order_release);
    WorldMapFullViewOpen().store(false, std::memory_order_release);
    GuestPauseMenuActive().store(false, std::memory_order_release);
    PrevP2WorldMapPauseButtons().store(0U, std::memory_order_release);
    WasWorldMapPauseOverlayActive().store(false, std::memory_order_release);
    HostUiHoldingInput().store(false, std::memory_order_release);
    SharedNsmb2UiGuestBridge().Reset();
    SyncNsmb2CoopExtraPorts();
}

bool Nsmb2CheatsHandlesPc(uint32_t pc) noexcept {
    return GameplayCheats().HandlesPc(pc) || CoopHooks().HandlesPc(pc) ||
           RuntimeHooks().HandlesPc(pc);
}

bool Nsmb2CheatsExecuteHook(uint32_t pc, StarboardCtr::TitleCheatGuestState& state,
                            const StarboardCtr::TitleCheatMemory& memory,
                            uint32_t* nextPc) noexcept {
    const bool coursePaused = P1CoursePaused().load(std::memory_order_acquire);
    if (GameplayCheats().HandlesPc(pc)) {
        auto mem = memory;
        return GameplayCheats().ExecuteHook(
            pc, state, mem, nextPc, coursePaused, RuntimeHooks().Build());
    }
    if (CoopHooks().HandlesPc(pc)) {
        auto mem = memory;
        uint32_t coopTarget = 0U;
        if (!CoopHooks().ExecuteHook(pc, state, mem, &coopTarget)) {
            return false;
        }
        const uint32_t wipeOrigPc = CoopHooks().WipeMgrCalcOrigPc();
        if (wipeOrigPc != 0U && coopTarget == wipeOrigPc &&
            (pc == nsmb2_coop::kCoopMidFramePreHookPc ||
             pc == nsmb2_coop::kCoopPackPacketPostPc ||
             pc == nsmb2_coop::kQolAutosaveDonePc)) {
            const uint32_t finalTarget =
                GameplayCheats().TryRunPowerupHook(state.r, mem, coopTarget, coursePaused);
            state.r[15] = finalTarget;
            if (nextPc != nullptr) {
                *nextPc = finalTarget;
            }
            return true;
        }
        if (nextPc != nullptr) {
            *nextPc = coopTarget;
        }
        return true;
    }
    if (pc == Nsmb2RuntimeHooks::kBgDrawPreHookPc) {
        GameplayCheats().OnCourseDrawPreHook(memory);
    }
    return RuntimeHooks().ExecuteHook(pc, state, memory, nextPc);
}

const char* Nsmb2CheatsCurrentModeMarker() noexcept {
    return CoopHooks().CurrentModeMarker();
}

size_t Nsmb2CheatsFormatPerfMetrics(char* out, size_t size) noexcept {
    if (out == nullptr || size == 0U) {
        return 0U;
    }
    size_t len = RuntimeHooks().FormatPerfMetrics(out, size);
    const auto appendBuf = [&](const char* buf, size_t bufLen) noexcept {
        if (bufLen == 0U || len + 2U >= size) {
            return;
        }
        if (len > 0U) {
            out[len++] = ' ';
            out[len] = '\0';
        }
        const int appended = std::snprintf(out + len, size - len, "%s", buf);
        if (appended > 0) {
            const size_t add = static_cast<size_t>(appended);
            len += (add < (size - len)) ? add : (size - len - 1U);
        }
    };
    char cheatBuf[160]{};
    appendBuf(cheatBuf, GameplayCheats().FormatPerfMetrics(cheatBuf, sizeof(cheatBuf)));
    char coopBuf[256]{};
    appendBuf(coopBuf, CoopHooks().FormatPerfMetrics(coopBuf, sizeof(coopBuf)));
    return len;
}

[[nodiscard]] bool WriteFileAtomically(const std::filesystem::path& path,
                                       std::string_view contents) noexcept {
    try {
        std::filesystem::path tmpPath = path;
        tmpPath += ".tmp";
        {
            std::ofstream out(tmpPath, std::ios::out | std::ios::binary | std::ios::trunc);
            if (!out.good()) {
                return false;
            }
            out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
            out.flush();
            if (!out.good()) {
                out.close();
                std::error_code rmEc;
                std::filesystem::remove(tmpPath, rmEc);
                return false;
            }
        }
        std::error_code renEc;
        std::filesystem::rename(tmpPath, path, renEc);
        if (renEc) {
            // Switch FAT32/exFAT rename may fail if target exists; fall back cleanly.
            std::error_code rmDstEc;
            std::filesystem::remove(path, rmDstEc);
            renEc.clear();
            std::filesystem::rename(tmpPath, path, renEc);
            if (renEc) {
                std::error_code rmTmpEc;
                std::filesystem::remove(tmpPath, rmTmpEc);
                return false;
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace

void OnNsmb2SettingChanged(std::string_view key, int valueIndex) noexcept {
    if (key == "reserve_item_button") {
        const Nsmb2ReserveItemTrigger trigger = Nsmb2ReserveItemTriggerFromSettingIndex(valueIndex);
        CoopHooks().SetReserveItemTrigger(trigger);
        NsmbudOverlay().SetReserveItemTrigger(trigger);
    } else if (key == "coop_enabled") {
        CoopHooks().SetEnabled(valueIndex == 1);
        SyncNsmb2CoopExtraPorts();
    } else if (key == "coop_camera") {
        // Option 0 = "Classic" ("0", vanilla 3DS leader-follow), Option 1 = "Dynamic" (default NSMB U Deluxe-style midpoint + zone-clamped zoom-out).
        CoopHooks().SetDynamicCameraEnabled(valueIndex != 0);
    } else if (key == "coop_player_collision") {
        // Option 0 = "Off" ("0", Wonder-style pass-through), Option 1 = "On" (default vanilla NSMB collision).
        CoopHooks().SetPlayerCollisionEnabled(valueIndex != 0);
    } else if (key == "camera_distance") {
        // Option 0 = "Normal" (default, native framing), 1 = "Far" (1.15x), 2 = "Very far" (1.28x);
        // Solo AND 2P Co-op (the floor of Dynamic co-op zoom).
        CoopHooks().SetCameraDistance(
            (valueIndex >= 0 && valueIndex <= 2) ? static_cast<uint8_t>(valueIndex) : uint8_t{0U});
    } else if (key == "hud_show_lives") {
        HudVisibilityAtomics().ShowLives.store(valueIndex != 0, std::memory_order_release);
    } else if (key == "hud_show_star_coins") {
        HudVisibilityAtomics().ShowStarCoins.store(valueIndex != 0, std::memory_order_release);
    } else if (key == "hud_show_coins") {
        HudVisibilityAtomics().ShowCoins.store(valueIndex != 0, std::memory_order_release);
    } else if (key == "hud_show_timer") {
        const bool show = (valueIndex != 0);
        HudVisibilityAtomics().ShowTimer.store(show, std::memory_order_release);
        GameplayCheats().SetHudShowTimer(show);
    } else if (key == "hud_show_score") {
        HudVisibilityAtomics().ShowScore.store(valueIndex != 0, std::memory_order_release);
    } else if (key == "hud_show_reserve_item") {
        HudVisibilityAtomics().ShowReserveItem.store(valueIndex != 0, std::memory_order_release);
    } else if (key == "hud_show_p_meter") {
        HudVisibilityAtomics().ShowPMeter.store(valueIndex != 0, std::memory_order_release);
    } else if (key == "hud_show_world_map") {
        HudVisibilityAtomics().ShowWorldMap.store(valueIndex != 0, std::memory_order_release);
    }
}

bool IsNsmb2GameplayHapticsSuppressed() noexcept {
    const auto snap = LoadNsmb2UiGuestSnapshot();
    if (!snap.Valid) {
        return false;
    }
    return snap.Scene == Nsmb2SceneId::Boot ||
           snap.Scene == Nsmb2SceneId::StartUp ||
           snap.Scene == Nsmb2SceneId::TitleMenu;
}

StarboardCtr::TitleSettingsProvider MakeNsmb2SettingsProvider() noexcept {
    StarboardCtr::TitleSettingsProvider provider{};
    provider.Rows = kNsmb2CoopSettingsRows;
    provider.OnSettingChanged = &OnNsmb2SettingChanged;
    provider.TranslateText = &TranslateNsmb2UiText;
    return provider;
}

void OnNsmb2CheatChanged(std::string_view key, int valueIndex) noexcept {
    if (key == "always_return_to_map") {
        CoopHooks().SetAlwaysReturnToMapEnabled(valueIndex == 1);
    } else if (key == "always_save_on_map") {
        CoopHooks().SetAlwaysSaveOnMapEnabled(valueIndex == 1);
    } else if (key == "autosave_after_level") {
        CoopHooks().SetAutosaveAfterLevelEnabled(valueIndex == 1);
    } else if (key == "cheat_pause_timer") {
        GameplayCheats().SetPauseTimerEnabled(valueIndex == 1);
    } else if (key == "cheat_hide_timer") {
        GameplayCheats().SetHideTimerEnabled(valueIndex == 1);
    } else if (key == "cheat_select_powerup") {
        GameplayCheats().SetSelectPowerup(
            valueIndex >= 0 ? static_cast<uint8_t>(valueIndex) : uint8_t{0U});
    }
}

StarboardCtr::TitleCheatsProvider MakeNsmb2CheatsProvider() noexcept {
    StarboardCtr::TitleCheatsProvider provider{};
    provider.Rows = kNsmb2CheatRows;
    provider.OnSettingChanged = &OnNsmb2CheatChanged;
    provider.ShouldUpdate = &Nsmb2CheatsShouldUpdate;
    provider.Update = &Nsmb2CheatsUpdate;
    provider.ResetIdleState = &Nsmb2CheatsResetIdleState;
    provider.NoteStateRestored = &Nsmb2CheatsNoteStateRestored;
    provider.SaveStateBlob = &Nsmb2CheatsSaveStateBlob;
    provider.NoteStateRestoredWithBlob = &Nsmb2CheatsNoteStateRestoredWithBlob;
    provider.HandlesPc = &Nsmb2CheatsHandlesPc;
    provider.ExecuteHook = &Nsmb2CheatsExecuteHook;
    provider.CurrentModeMarker = &Nsmb2CheatsCurrentModeMarker;
    provider.FormatPerfMetrics = &Nsmb2CheatsFormatPerfMetrics;
    return provider;
}

StarboardCtr::TitleNativeOverlayProvider MakeNsmb2NativeOverlayProvider() noexcept {
    StarboardCtr::TitleNativeOverlayProvider provider{};
    provider.HandleInput = &Nsmb2OverlayHandleInput;
    provider.Draw = &Nsmb2OverlayDraw;
    provider.Visible = &Nsmb2OverlayVisible;
    provider.LowerPicture = &Nsmb2OverlayLowerPicture;
    provider.Shutdown = &Nsmb2OverlayShutdown;
    provider.NeedsLowerScreen = true;
    return provider;
}

StarboardCtr::CutsceneSkipProvider MakeNsmb2CutsceneSkipProvider() noexcept {
    StarboardCtr::CutsceneSkipProvider provider{};
    provider.QueryStatus = &Nsmb2CutsceneSkipQueryStatus;
    provider.TriggerSkip = &Nsmb2CutsceneSkipTrigger;
    provider.ConsumePlusWhileActive = true;
    provider.HiddenUntilPressed = true;
    provider.AccentRgba32 = StarboardCtr::kCutsceneSkipAccentWarmGold;
    return provider;
}

bool Nsmb2MigrateGraphicsDefaultsInDir(const char* configDir) noexcept {
    if (configDir == nullptr || configDir[0] == '\0') {
        return false;
    }
    // One-time safe migration for existing Switch SD cards upgrading from
    // v1..v6 defaults to v7 Wave 13G 4K-matched grade + GPFIFO safety defaults:
    //   - post_tune = "look=neutral ev=-0.04 gamma=1.05 sat=0.02 vib=0.18 cas=0.0 casfar=0.0"
    //                 (4K-matched contrast/saturation + 9-GPR fast 2x MSAA resolve+grade)
    //   - deko3d_aniso = 8         (crisp 8x handheld/docked AF)
    //   - deko3d_early_submit = 64 (Wave 13B-3 GPFIFO cold-burst safety)
    //   - hd_texture_max_dim = 2048, fxaa = 1, post_grade = 1, post_ao = 0, post_bloom = 0
    // Preserves any explicit custom user overrides and writes .nsmb2_v7_wave13_4k_grade
    // so subsequent Settings edits persist untouched!
    const std::string dir(configDir);
    const std::string v8MarkerPath = dir + "/.nsmb2_v8_wave28q_early_submit";
    struct stat v8MarkerSt {};
    if (stat(v8MarkerPath.c_str(), &v8MarkerSt) == 0) {
        return false;
    }
    const std::string v7MarkerPath = dir + "/.nsmb2_v7_wave13_4k_grade";
    struct stat v7MarkerSt {};
    const bool hasV7Marker = (stat(v7MarkerPath.c_str(), &v7MarkerSt) == 0);
    const std::string v6MarkerPath = dir + "/.nsmb2_v6_wave11_crisp";
    struct stat v6MarkerSt {};
    const bool hasV6Marker = hasV7Marker || (stat(v6MarkerPath.c_str(), &v6MarkerSt) == 0);
    const std::string v5MarkerPath = dir + "/.nsmb2_v5_zero_hitch_4k";
    struct stat v5MarkerSt {};
    const bool hasV5Marker = hasV6Marker || (stat(v5MarkerPath.c_str(), &v5MarkerSt) == 0);
    const std::string v4MarkerPath = dir + "/.nsmb2_v4_msaa_edgeaa";
    struct stat v4MarkerSt {};
    const bool hasV4Marker = hasV5Marker || (stat(v4MarkerPath.c_str(), &v4MarkerSt) == 0);
    const std::string v2MarkerPath = dir + "/.nsmb2_v2_1080p";
    struct stat v2MarkerSt {};
    const bool hasV2Marker = (stat(v2MarkerPath.c_str(), &v2MarkerSt) == 0);
    const std::string v3MarkerPath = dir + "/.nsmb2_v3_1080p";
    struct stat v3MarkerSt {};
    const bool hasV3Marker = (stat(v3MarkerPath.c_str(), &v3MarkerSt) == 0);
    const auto readTrimmed = [](const std::string& path, std::string& out) noexcept -> bool {
        std::ifstream f(path, std::ios::in | std::ios::binary);
        if (!f.good()) {
            return false;
        }
        out.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        size_t start = 0U;
        while (start < out.size() && (out[start] == ' ' || out[start] == '\t' ||
                                      out[start] == '\r' || out[start] == '\n')) {
            ++start;
        }
        if (start > 0U) {
            out.erase(0U, start);
        }
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r' ||
                                out.back() == ' ' || out.back() == '\t')) {
            out.pop_back();
        }
        return true;
    };
    const auto writeAtomic = [](const std::string& path, std::string_view contents) noexcept {
        (void)WriteFileAtomically(std::filesystem::path(path), contents);
    };

    std::string cur;
    if (!hasV4Marker) {
        const std::string fxaaPath = dir + "/fxaa";
        if (!readTrimmed(fxaaPath, cur) || cur.empty() || (!hasV3Marker && cur == "0")) {
            writeAtomic(fxaaPath, "1\n");
        }

        const std::string postTunePath = dir + "/post_tune";
        if (!readTrimmed(postTunePath, cur) || cur.empty() || cur == "look=neutral cas=0.20") {
            writeAtomic(postTunePath, kNsmb2DefaultPostTune);
        }

        const std::string postGradePath = dir + "/post_grade";
        if (!readTrimmed(postGradePath, cur) || cur.empty()) {
            writeAtomic(postGradePath, "1\n");
        }

        const std::string postAoPath = dir + "/post_ao";
        if (!readTrimmed(postAoPath, cur) || cur.empty()) {
            writeAtomic(postAoPath, "0\n");
        }

        const std::string postBloomPath = dir + "/post_bloom";
        if (!readTrimmed(postBloomPath, cur) || cur.empty()) {
            writeAtomic(postBloomPath, "0\n");
        }

        if (!hasV2Marker && !hasV3Marker) {
            const std::string budgetPath = dir + "/gl_texture_budget_mb";
            if (readTrimmed(budgetPath, cur)) {
                uint64_t megabytes = 0U;
                size_t digits = 0U;
                while (digits < cur.size() && cur[digits] >= '0' && cur[digits] <= '9' &&
                       digits < 5U) {
                    megabytes = megabytes * 10U + static_cast<uint64_t>(cur[digits] - '0');
                    ++digits;
                }
                if (digits > 0U && digits == cur.size() && megabytes <= 256U) {
                    (void)std::remove(budgetPath.c_str());
                }
            }
        }

        writeAtomic(v4MarkerPath, "1\n");
    }

    if (!hasV5Marker) {
        const std::string hdMaxDimPath = dir + "/hd_texture_max_dim";
        if (!readTrimmed(hdMaxDimPath, cur) || cur.empty()) {
            writeAtomic(hdMaxDimPath, "2048\n");
        }

        const std::string earlySubmitPath = dir + "/deko3d_early_submit";
        if (!readTrimmed(earlySubmitPath, cur) || cur.empty()) {
            writeAtomic(earlySubmitPath, "64\n");
        }

        writeAtomic(v5MarkerPath, "1\n");
    }

    if (!hasV6Marker) {
        writeAtomic(v6MarkerPath, "1\n");
    }

    if (!hasV7Marker) {
        // v6 -> v7 Wave 13G defaults: upgrade untouched legacy post_tune strings,
        // untouched aniso ("4") -> "8", and untouched early_submit ("0"/"1") -> "24"
        // while preserving all custom edits.
        const std::string postTunePath = dir + "/post_tune";
        if (!readTrimmed(postTunePath, cur) || cur.empty() ||
            cur == "look=neutral cas=0.20" ||
            cur == "look=neutral cas=0.0 edgeaa=1.0" ||
            cur == "look=neutral cas=0.0 edgeaa=0.0") {
            writeAtomic(postTunePath, kNsmb2DefaultPostTune);
        }

        const std::string anisoPath = dir + "/deko3d_aniso";
        if (!readTrimmed(anisoPath, cur) || cur.empty() || cur == "4") {
            writeAtomic(anisoPath, "8\n");
        }

        const std::string earlySubmitPath = dir + "/deko3d_early_submit";
        if (!readTrimmed(earlySubmitPath, cur) || cur.empty() || cur == "0" || cur == "1" || cur == "64" || cur == "24") {
            writeAtomic(earlySubmitPath, "40\n");
        }

        writeAtomic(v7MarkerPath, "1\n");
    }

    // v7 -> v8 Wave 28Q defaults: upgrade untouched Wave 13G early_submit ("64")
    // to "40" for prompt GM20B kickoff on 75-draw courses while preserving any
    // explicit user override (e.g. "0", "32").
    {
        const std::string earlySubmitPath = dir + "/deko3d_early_submit";
        if (!readTrimmed(earlySubmitPath, cur) || cur.empty() || cur == "64" || cur == "24") {
            writeAtomic(earlySubmitPath, "40\n");
        }
    }

    writeAtomic(v8MarkerPath, "1\n");
    return true;
}

void Nsmb2InstallGraphicsDefaultsOutOfLine() noexcept {
#if defined(__SWITCH__)
    if (Nsmb2MigrateGraphicsDefaultsInDir("sdmc:/switch/nsmb2/config")) {
        Sm3dlNativeGame::InvalidateSwitchBootConfigDirIndex();
        Fast::Deko3d::InvalidateConfigDirIndex();
    }
#endif
}

bool Nsmb2SeedExtraFragmentStatesInDir(const char* shaderCacheDir) noexcept {
    if (shaderCacheDir == nullptr || shaderCacheDir[0] == '\0') {
        return false;
    }
    try {
        std::error_code dirEc;
        const std::filesystem::path dirPath(shaderCacheDir);
        std::filesystem::create_directories(dirPath, dirEc);
        if (!std::filesystem::is_directory(dirPath, dirEc) || dirEc) {
            return false;
        }
        const std::filesystem::path statesPath = dirPath / "extra_fragment_states.txt";
        std::error_code fileEc;
        if (std::filesystem::exists(statesPath, fileEc) && !fileEc) {
            std::ifstream existing(statesPath, std::ios::in | std::ios::binary);
            if (!existing.good()) {
                return false;
            }
            const std::string existingContents(
                (std::istreambuf_iterator<char>(existing)), std::istreambuf_iterator<char>());
            // Up to date with our current managed revision and byte-complete: no write needed.
            if (existingContents == kNsmb2ExtraFragmentStatesText) {
                return false;
            }
            const size_t lineEnd = existingContents.find('\n');
            std::string firstLine = (lineEnd == std::string::npos)
                                        ? existingContents
                                        : existingContents.substr(0U, lineEnd);
            while (!firstLine.empty() && (firstLine.back() == '\r' || firstLine.back() == '\n')) {
                firstLine.pop_back();
            }
            // Preserve any non-empty user-authored custom extra_fragment_states.txt
            // that does not carry our managed version banner, while auto-repairing
            // truncated managed or empty files.
            if (!existingContents.empty() &&
                firstLine.rfind(kNsmb2ExtraFragmentStatesManagedPrefix, 0U) != 0U) {
                return false;
            }
        }
        return WriteFileAtomically(statesPath, kNsmb2ExtraFragmentStatesText);
    } catch (...) {
        return false;
    }
}

void Nsmb2SeedExtraFragmentStatesOnSwitch() noexcept {
#if defined(__SWITCH__)
    (void)Nsmb2SeedExtraFragmentStatesInDir("sdmc:/switch/nsmb2/shadercache");
#endif
}

#if defined(__SWITCH__)
uint64_t ComputeNsmb2SwitchCtpkLegacyHash(uint16_t width, uint16_t height,
                                          uint8_t format,
                                          std::span<const uint8_t> rawBlocks,
                                          void* ctx) noexcept {
    std::vector<uint8_t> localRgba;
    std::vector<uint8_t>& rgba =
        (ctx != nullptr) ? *static_cast<std::vector<uint8_t>*>(ctx) : localRgba;
    if (!Sm3dl::Renderer::DecodePicaTextureRgba8(format, width, height, rawBlocks, rgba, nullptr)) {
        return 0ULL;
    }
    Sm3dl::Renderer::AzaharTextureRequest req{};
    req.Width = width;
    req.Height = height;
    req.NativeFormat = format;
    req.NativeBytes = rawBlocks;
    req.NativeRgba8 = rgba;
    return Sm3dl::Renderer::ComputeAzaharTextureHash(req, /*useNewHash=*/false);
}
#endif

void BuildNsmb2VirtualRomFsAndSubTileRules(
    const StarboardCtr::TitleRomFsReader& reader,
    std::vector<StarboardCtr::TitleVirtualRomFsFile>& outFiles) {
    const auto t0 = std::chrono::steady_clock::now();
    const auto preloadStats = BuildNsmb2BootVirtualRomFsFiles(
        reader, outFiles, QueryNsmb2SyncBootPreloadBudgetBytes());
    const auto t1 = std::chrono::steady_clock::now();
    const uint32_t doorIconsApplied = ApplyNsmb2DoorStickIconOverrides(reader, outFiles);
    const uint32_t fileSelectPanesPatched = ApplyNsmb2FileSelectLayoutOverrides(reader, outFiles);
    const uint32_t coinRushPanesPatched = ApplyNsmb2CoinRushLayoutOverrides(reader, outFiles);
    const auto t2 = std::chrono::steady_clock::now();
    const char* subTileMode = "host";
    size_t syncRuleCount = 0U;
    uint64_t unitFp = 0ULL;
#if defined(__SWITCH__)
    StopNsmb2SubTileBackgroundWorker();
    const auto units = LocateNsmb2UnitSarcs(reader, outFiles);
    unitFp = ComputeNsmb2UnitCatalogFingerprint(units, /*legacyHashMode=*/true);
    const std::filesystem::path cachePath("sdmc:/switch/nsmb2/shadercache/subtiles.v1.bin");
    const std::filesystem::path baseRomFsPath("sdmc:/switch/nsmb2/game/romfs.bin");

    std::vector<Fast::Deko3d::DynamicAtlasSubTileReplacement> rules;
    if (LoadNsmb2SubTileCacheFile(cachePath, unitFp, rules)) {
        Fast::Deko3d::SetDynamicAtlasSubTileReplacements(rules);
        syncRuleCount = rules.size();
        subTileMode = "cache_hit";
    } else {
        std::unordered_map<uint64_t, uint64_t> packHashCache;
        std::unordered_set<uint64_t> seenRuleKeys;
        std::vector<uint8_t> rgbaScratch;
        rgbaScratch.reserve(512U * 512U * 4U);
        std::vector<Nsmb2LocatedUnitSarc> pendingDiskUnits;
        pendingDiskUnits.reserve(units.size());

        // Fast synchronous pass over Unit/*.sarc already in RAM from sync
        // preload (J_* Pa0 core + M_Nohara Pa1 -> Title & W1 4x HD from Frame 0
        // with zero extra microSD reads).
        for (const auto& u : units) {
            if (!u.Preloaded.empty()) {
                AppendNsmb2UnitSarcSubTileRules(
                    u.Path, u.Preloaded, &ComputeNsmb2SwitchCtpkLegacyHash, &rgbaScratch,
                    packHashCache, seenRuleKeys, rules);
            } else {
                Nsmb2LocatedUnitSarc diskUnit = u;
                diskUnit.Preloaded = {};
                pendingDiskUnits.push_back(std::move(diskUnit));
            }
        }
        if (!rules.empty()) {
            Fast::Deko3d::SetDynamicAtlasSubTileReplacements(rules);
        }
        syncRuleCount = rules.size();

        if (pendingDiskUnits.empty()) {
            if (rules.empty()) {
                rules = BuildNsmb2CoinSubTileRulesFromRomFs(reader);
                if (!rules.empty()) {
                    Fast::Deko3d::SetDynamicAtlasSubTileReplacements(rules);
                    syncRuleCount = rules.size();
                }
            }
            if (!rules.empty()) {
                (void)SaveNsmb2SubTileCacheFile(cachePath, unitFp, rules);
            }
            subTileMode = "sync_preloaded";
        } else if (CanReadNsmb2PendingUnitsFromRomFsFile(baseRomFsPath, pendingDiskUnits)) {
            subTileMode = "async_bg";
            auto& worker = SubTileBackgroundWorker();
            std::lock_guard<std::mutex> lock(worker.Mutex);
            worker.StopRequested.store(false, std::memory_order_release);
            worker.Thread = std::thread(
                [baseRomFsPath, cachePath, unitFp,
                 pendingDiskUnits = std::move(pendingDiskUnits),
                 rules = std::move(rules),
                 packHashCache = std::move(packHashCache),
                 seenRuleKeys = std::move(seenRuleKeys)]() mutable noexcept {
                    try {
                        const Handle self = threadGetCurHandle();
                        (void)svcSetThreadCoreMask(self, -1, 0x7U);
                        (void)svcSetThreadPriority(self, 0x39);
                        const auto bgStart = std::chrono::steady_clock::now();
                        std::vector<uint8_t> bgRgbaScratch;
                        bgRgbaScratch.reserve(512U * 512U * 4U);
                        auto& w = SubTileBackgroundWorker();
                        const bool ok = AppendNsmb2PendingDiskUnitRulesFromFile(
                            baseRomFsPath, pendingDiskUnits,
                            &ComputeNsmb2SwitchCtpkLegacyHash, &bgRgbaScratch,
                            packHashCache, seenRuleKeys, rules, &w.StopRequested);
                        if (ok && !w.StopRequested.load(std::memory_order_acquire) && !rules.empty()) {
                            Fast::Deko3d::SetDynamicAtlasSubTileReplacements(rules);
                            const bool saved = SaveNsmb2SubTileCacheFile(cachePath, unitFp, rules);
                            const double bgMs =
                                std::chrono::duration<double, std::milli>(
                                    std::chrono::steady_clock::now() - bgStart)
                                    .count();
                            std::fprintf(
                                stderr,
                                "NSMB2_DYNAMIC_ATLAS_SUBTILES_ASYNC rules=%zu ms=%.1f saved=%d\n",
                                rules.size(), bgMs, saved ? 1 : 0);
                        }
                    } catch (...) {
                    }
                });
        } else {
            // Non-standard ROM layout/path fallback: compute synchronously via reader.
            std::vector<uint8_t> readBuf;
            for (const auto& u : pendingDiskUnits) {
                readBuf.resize(static_cast<size_t>(u.Size));
                if (!reader.ReadRange(reader.Context, u.Offset, readBuf)) {
                    continue;
                }
                AppendNsmb2UnitSarcSubTileRules(
                    u.Path, readBuf, &ComputeNsmb2SwitchCtpkLegacyHash, &rgbaScratch,
                    packHashCache, seenRuleKeys, rules);
            }
            if (rules.empty()) {
                rules = BuildNsmb2CoinSubTileRulesFromRomFs(reader);
            }
            if (!rules.empty()) {
                Fast::Deko3d::SetDynamicAtlasSubTileReplacements(rules);
                (void)SaveNsmb2SubTileCacheFile(cachePath, unitFp, rules);
            }
            syncRuleCount = rules.size();
            subTileMode = "sync_fallback";
        }
    }
#else
    const auto rules = BuildNsmb2StageAtlasSubTileRulesFromRomFs(
        reader, nullptr, nullptr, outFiles);
    syncRuleCount = rules.size();
#endif
    const auto t3 = std::chrono::steady_clock::now();
    const double preloadMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    const double patchesMs = std::chrono::duration<double, std::milli>(t2 - t1).count();
    const double subtilesMs = std::chrono::duration<double, std::milli>(t3 - t2).count();
    std::fprintf(
        stderr,
        "NSMB2_BOOT_ROMFS files=%zu bytes=%llu (%.2f MiB) sync_budget=%llu (%.0f MiB) "
        "skipped_budget=%zu failed=%zu door_icons=%u fs_lives=%u cr_panes=%u "
        "preload_ms=%.1f patches_ms=%.1f\n",
        preloadStats.FilesLoaded,
        static_cast<unsigned long long>(preloadStats.BytesLoaded),
        static_cast<double>(preloadStats.BytesLoaded) / (1024.0 * 1024.0),
        static_cast<unsigned long long>(preloadStats.BudgetBytes),
        static_cast<double>(preloadStats.BudgetBytes) / (1024.0 * 1024.0),
        preloadStats.FilesSkippedBudget,
        preloadStats.FilesFailedRead,
        doorIconsApplied,
        fileSelectPanesPatched,
        coinRushPanesPatched,
        preloadMs,
        patchesMs);
    std::fprintf(
        stderr,
        "NSMB2_DYNAMIC_ATLAS_SUBTILES rules=%zu mode=%s subtiles_ms=%.1f fp=0x%016llx\n",
        syncRuleCount, subTileMode, subtilesMs, static_cast<unsigned long long>(unitFp));
}

void PlanNsmb2BootRomFsWarm(
    const StarboardCtr::TitleRomFsReader& reader,
    std::vector<StarboardCtr::TitleRomFsWarmRange>& outRanges,
    uint64_t* outSyncPrefixBytes) {
    // CtrLayeredRomFs::BuildWithWarmPlan invokes PlanBootWarmRanges after
    // BuildVirtualFiles has already promoted the <= 4 MiB sync prefix to
    // MemoryBuffer (filtered out by reader.LocateFile), so syncSkipBudgetBytes=0.
    const auto warmStats = PlanNsmb2BootRomFsWarmRanges(
        reader, outRanges, outSyncPrefixBytes,
        QueryNsmb2RomFsPreloadBudgetBytes(),
        QueryNsmb2SyncBootPreloadBudgetBytes(),
        0U);
    std::fprintf(
        stderr,
        "NSMB2_BOOT_ROMFS_WARM ranges=%zu bytes=%llu (%.2f MiB) hot=%zu(%.2f MiB) "
        "stage4=%zu(%.2f MiB) async_budget=%.0f MiB total_budget=%.0f MiB "
        "skipped_budget=%zu\n",
        warmStats.TotalRanges,
        static_cast<unsigned long long>(warmStats.TotalBytes),
        static_cast<double>(warmStats.TotalBytes) / (1024.0 * 1024.0),
        warmStats.HotRanges,
        static_cast<double>(warmStats.HotBytes) / (1024.0 * 1024.0),
        warmStats.Stage4Ranges,
        static_cast<double>(warmStats.Stage4Bytes) / (1024.0 * 1024.0),
        static_cast<double>(warmStats.AsyncBudgetBytes) / (1024.0 * 1024.0),
        static_cast<double>(warmStats.TotalBudgetBytes) / (1024.0 * 1024.0),
        warmStats.FilesSkippedBudget);
}

} // namespace StarboardTitle
