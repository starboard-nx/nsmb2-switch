#include "nsmb2_hooks_entry.h"

#include "nsmb2_coop_hooks.h"
#include "nsmb2_nsmbud_overlay.h"
#include "nsmb2_runtime_hooks.h"
#include "nsmb2_ui_guest_state.h"
#include "nsmb2_ui_i18n.h"

#include <atomic>
#include <cstdio>

namespace StarboardTitle {

namespace {

Nsmb2RuntimeHooks& RuntimeHooks() noexcept {
    static Nsmb2RuntimeHooks hooks;
    return hooks;
}

std::atomic<bool>& P1ZrHeld() noexcept {
    static std::atomic<bool> held{false};
    return held;
}

std::atomic<bool>& P1ZlHeld() noexcept {
    static std::atomic<bool> held{false};
    return held;
}

std::atomic<bool>& P1CoursePaused() noexcept {
    static std::atomic<bool> paused{false};
    return paused;
}

bool ReadNsmb2P1ZrHeld(void*) noexcept {
    return P1ZrHeld().load(std::memory_order_acquire);
}

bool ReadNsmb2P1ZlHeld(void*) noexcept {
    return P1ZlHeld().load(std::memory_order_acquire);
}

bool ReadNsmb2P1CoursePaused(void*) noexcept {
    return P1CoursePaused().load(std::memory_order_acquire);
}

Nsmb2CoopHooks& CoopHooks() noexcept {
    static Nsmb2CoopHooks hooks = [] {
        Nsmb2CoopHooks h;
        h.SetP1ZrSource(&ReadNsmb2P1ZrHeld, nullptr);
        h.SetP1ZlSource(&ReadNsmb2P1ZlHeld, nullptr);
        h.SetP1CoursePausedSource(&ReadNsmb2P1CoursePaused, nullptr);
        return h;
    }();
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

StarboardCtr::TitleOverlayInputResult Nsmb2OverlayHandleInput(
    const StarboardCtr::TitleOverlayInput& input) noexcept {
    const auto snap = LoadNsmb2UiGuestSnapshot();
    const auto res = NsmbudOverlay().HandleInput(input, snap);
    const uint32_t heldButtons = input.GuestPadValid ? input.GuestHeld : input.Held;
    const bool zrHeld = !input.Blocked && !input.SettingsMenuOpen &&
                        (res.SwallowButtons & (StarboardCtr::TitleOverlayButton::R |
                                               StarboardCtr::TitleOverlayButton::ZR)) == 0U &&
                        (heldButtons & StarboardCtr::TitleOverlayButton::ZR) != 0U;
    const bool zlHeld = !input.Blocked && !input.SettingsMenuOpen &&
                        (res.SwallowButtons & (StarboardCtr::TitleOverlayButton::L |
                                               StarboardCtr::TitleOverlayButton::ZL)) == 0U &&
                        (heldButtons & StarboardCtr::TitleOverlayButton::ZL) != 0U;
    const bool coursePaused = input.Blocked || input.SettingsMenuOpen || input.DialogVisible ||
                              (snap.Valid && (IsPanelVisible(snap.CommonWindowState) ||
                                              IsPanelVisible(snap.CoursePauseTopState)));
    P1ZrHeld().store(zrHeld, std::memory_order_release);
    P1ZlHeld().store(zlHeld, std::memory_order_release);
    P1CoursePaused().store(coursePaused, std::memory_order_release);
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

void Nsmb2OverlayShutdown() noexcept {
    NsmbudOverlay().Shutdown();
    OpeningSkipPending().store(false, std::memory_order_release);
    P1ZrHeld().store(false, std::memory_order_release);
    P1ZlHeld().store(false, std::memory_order_release);
    P1CoursePaused().store(false, std::memory_order_release);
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
    std::fprintf(stderr,
                 "NSMB2_COOP_HOOKS enabled=%d support=%u root_hook=%d wipe_hook=%d "
                 "title_match_hook=%d npad_players=%u unreadable_checks=%u\n",
                 s.Enabled ? 1 : 0,
                 static_cast<unsigned>(s.Support),
                 s.RootTaskPatched ? 1 : 0,
                 s.WipeMgrPatched ? 1 : 0,
                 s.TitleMatchPatched ? 1 : 0,
                 StarboardCtr::CoopSupportedNpadPlayers(coop.WantExtraPorts()),
                 s.UnreadableChecks);
}

bool Nsmb2CheatsShouldUpdate() noexcept {
    return RuntimeHooks().ShouldUpdate() || CoopHooks().ShouldUpdate();
}

void Nsmb2CheatsUpdate(const StarboardCtr::TitleCheatMemory& memory) noexcept {
    Nsmb2RuntimeHooks& hooks = RuntimeHooks();
    if (hooks.Update(memory)) {
        LogBuildSignature(hooks);
    }
    const Nsmb2BuildInfo* build = hooks.Build();
    if (build != nullptr && build->Region == Nsmb2BuildRegion::Europe) {
        if (OpeningSkipPending().load(std::memory_order_acquire)) {
            const bool triggered = TryTriggerNsmb2OpeningCutsceneSkip(memory, kNsmb2UiAddrsEurV0);
            if (triggered) {
                OpeningSkipPending().store(false, std::memory_order_release);
            }
        }
        const auto snap = ReadNsmb2UiGuestSnapshot(memory, kNsmb2UiAddrsEurV0);
        if (!snap.Valid || snap.Scene != Nsmb2SceneId::OpeningDemo || !snap.OpeningDemoReadyToSkip) {
            OpeningSkipPending().store(false, std::memory_order_release);
        }
        (void)TryLiftNsmb2PauseBanner(memory, kNsmb2UiAddrsEurV0, snap);
        PublishNsmb2UiGuestSnapshot(snap);
    }
    Nsmb2CoopHooks& coop = CoopHooks();
    auto mem = memory;
    if (coop.Update(mem)) {
        LogCoopStatus(coop);
    }
    SyncNsmb2CoopExtraPorts();
}

void Nsmb2CheatsResetIdleState() noexcept {
    RuntimeHooks().ResetIdleState();
    CoopHooks().ResetIdleState();
    OpeningSkipPending().store(false, std::memory_order_release);
    P1ZrHeld().store(false, std::memory_order_release);
    P1ZlHeld().store(false, std::memory_order_release);
    P1CoursePaused().store(false, std::memory_order_release);
}

void Nsmb2CheatsNoteStateRestored() noexcept {
    RuntimeHooks().NoteStateRestored();
    CoopHooks().NoteStateRestored();
    OpeningSkipPending().store(false, std::memory_order_release);
    P1ZrHeld().store(false, std::memory_order_release);
    P1ZlHeld().store(false, std::memory_order_release);
    P1CoursePaused().store(false, std::memory_order_release);
    SharedNsmb2UiGuestBridge().Reset();
    SyncNsmb2CoopExtraPorts();
}

size_t Nsmb2CheatsSaveStateBlob(uint8_t* out, size_t capacity) noexcept {
    return RuntimeHooks().SaveStateBlob(out, capacity);
}

void Nsmb2CheatsNoteStateRestoredWithBlob(const uint8_t* data, size_t size) noexcept {
    RuntimeHooks().NoteStateRestoredWithBlob(data, size);
    CoopHooks().NoteStateRestored();
    OpeningSkipPending().store(false, std::memory_order_release);
    P1ZrHeld().store(false, std::memory_order_release);
    P1ZlHeld().store(false, std::memory_order_release);
    P1CoursePaused().store(false, std::memory_order_release);
    SharedNsmb2UiGuestBridge().Reset();
    SyncNsmb2CoopExtraPorts();
}

bool Nsmb2CheatsHandlesPc(uint32_t pc) noexcept {
    return CoopHooks().HandlesPc(pc) || RuntimeHooks().HandlesPc(pc);
}

bool Nsmb2CheatsExecuteHook(uint32_t pc, StarboardCtr::TitleCheatGuestState& state,
                            const StarboardCtr::TitleCheatMemory& memory,
                            uint32_t* nextPc) noexcept {
    if (CoopHooks().HandlesPc(pc)) {
        auto mem = memory;
        return CoopHooks().ExecuteHook(pc, state, mem, nextPc);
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
    if (len + 2U < size) {
        char coopBuf[256]{};
        const size_t coopLen = CoopHooks().FormatPerfMetrics(coopBuf, sizeof(coopBuf));
        if (coopLen > 0U) {
            if (len > 0U) {
                out[len++] = ' ';
                out[len] = '\0';
            }
            const int appended = std::snprintf(out + len, size - len, "%s", coopBuf);
            if (appended > 0) {
                const size_t add = static_cast<size_t>(appended);
                len += (add < (size - len)) ? add : (size - len - 1U);
            }
        }
    }
    return len;
}

} // namespace

void OnNsmb2SettingChanged(std::string_view key, int valueIndex) noexcept {
    if (key == "coop_enabled") {
        CoopHooks().SetEnabled(valueIndex == 1);
        SyncNsmb2CoopExtraPorts();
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

StarboardCtr::TitleCheatsProvider MakeNsmb2CheatsProvider() noexcept {
    StarboardCtr::TitleCheatsProvider provider{};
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
    return provider;
}

} // namespace StarboardTitle
