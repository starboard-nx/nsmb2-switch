#include "nsmb2_hooks_entry.h"

#include "nsmb2_runtime_hooks.h"
#include "nsmb2_star_coin_slots.h"

#include <cstdio>

namespace StarboardTitle {

namespace {

Nsmb2RuntimeHooks& RuntimeHooks() noexcept {
    static Nsmb2RuntimeHooks hooks;
    return hooks;
}

Nsmb2StarCoinSlotsOverlay& StarCoinSlotsOverlay() noexcept {
    static Nsmb2StarCoinSlotsOverlay overlay;
    return overlay;
}

StarboardCtr::TitleOverlayInputResult Nsmb2OverlayHandleInput(
    const StarboardCtr::TitleOverlayInput& input) noexcept {
    return StarCoinSlotsOverlay().HandleInput(input);
}

void Nsmb2OverlayDraw(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept {
    StarCoinSlotsOverlay().Draw(canvas, seconds);
}

bool Nsmb2OverlayVisible() noexcept {
    return StarCoinSlotsOverlay().Visible();
}

void Nsmb2OverlayShutdown() noexcept {
    StarCoinSlotsOverlay().Shutdown();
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

bool Nsmb2CheatsShouldUpdate() noexcept {
    return RuntimeHooks().ShouldUpdate();
}

void Nsmb2CheatsUpdate(const StarboardCtr::TitleCheatMemory& memory) noexcept {
    Nsmb2RuntimeHooks& hooks = RuntimeHooks();
    if (hooks.Update(memory)) {
        LogBuildSignature(hooks);
    }
}

void Nsmb2CheatsResetIdleState() noexcept {
    RuntimeHooks().ResetIdleState();
}

void Nsmb2CheatsNoteStateRestored() noexcept {
    RuntimeHooks().NoteStateRestored();
}

size_t Nsmb2CheatsSaveStateBlob(uint8_t* out, size_t capacity) noexcept {
    return RuntimeHooks().SaveStateBlob(out, capacity);
}

void Nsmb2CheatsNoteStateRestoredWithBlob(const uint8_t* data, size_t size) noexcept {
    RuntimeHooks().NoteStateRestoredWithBlob(data, size);
}

bool Nsmb2CheatsHandlesPc(uint32_t pc) noexcept {
    return RuntimeHooks().HandlesPc(pc);
}

bool Nsmb2CheatsExecuteHook(uint32_t pc, StarboardCtr::TitleCheatGuestState& state,
                            const StarboardCtr::TitleCheatMemory& memory,
                            uint32_t* nextPc) noexcept {
    return RuntimeHooks().ExecuteHook(pc, state, memory, nextPc);
}

size_t Nsmb2CheatsFormatPerfMetrics(char* out, size_t size) noexcept {
    return RuntimeHooks().FormatPerfMetrics(out, size);
}

} // namespace

void OnNsmb2SettingChanged(std::string_view /*key*/, int /*valueIndex*/) noexcept {}

StarboardCtr::TitleSettingsProvider MakeNsmb2SettingsProvider() noexcept {
    StarboardCtr::TitleSettingsProvider provider{};
    provider.OnSettingChanged = &OnNsmb2SettingChanged;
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
    provider.FormatPerfMetrics = &Nsmb2CheatsFormatPerfMetrics;
    return provider;
}

StarboardCtr::TitleNativeOverlayProvider MakeNsmb2NativeOverlayProvider() noexcept {
    StarboardCtr::TitleNativeOverlayProvider provider{};
    provider.HandleInput = &Nsmb2OverlayHandleInput;
    provider.Draw = &Nsmb2OverlayDraw;
    provider.Visible = &Nsmb2OverlayVisible;
    provider.Shutdown = &Nsmb2OverlayShutdown;
    provider.NeedsLowerScreen = false;
    return provider;
}

} // namespace StarboardTitle
