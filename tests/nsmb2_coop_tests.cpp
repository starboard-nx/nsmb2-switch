// Comprehensive host unit tests for New Super Mario Bros. 2 native 2P couch co-op:
//   - All 47 per-build 4-word ARM32 opcode & .rodata vtable signatures across
//     all 10 worldwide builds (5 Standard + 5 Gold/Special Edition)
//   - Three-way multi-build signature probing (Unreadable, Mismatch, Matched,
//     savestate-patched, ambiguous fail-closed)
//   - HID -> sead::Controller bit translation, circle pad calibration, Hold/Trig/Release
//   - UDS-bypass state machine transitions (Join, Scene Exit/Enter, Disconnect)
//   - End-to-end Hook 1 (RootTask::calc), Hook 2 (WipeMgr::calc + GuestCallChain
//     packLocalPacket), independent P1/P2 Reserve Item & Bubble triggers, P2 Pause
//     forwarding, mid-course disconnect auto-bubble, Title Menu "Co-op Play"
//     redirect, Solo 2-controller picker, and Wonder-style Player collision toggle
//     verified across ALL 10 worldwide builds (Standard + Gold/Special Edition)
//   - Optional NSMB2_TEST_CODE_DIR real-binary bit-for-bit verification against
//     all 10 worldwide code.bin dumps
//   - 2P HUD layout parity (Lives, Coins, Star Coins, Score, Reserve Item, Bubble)
//   - 2P Star Coin slot overlay alignment and CLIM RGBA8 (format 9) decoding

#include "nsmb2_coop_hooks.h"
#include "nsmb2_coop_signatures.h"
#include "nsmb2_star_coin_slots.h"
#include "nsmb2_title_hooks.h"
#include "nsmb2_ui_guest_state.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <unordered_map>
#include <vector>

namespace {

using namespace StarboardTitle;
using namespace StarboardTitle::nsmb2_coop;
using StarboardTitle::nsmb2_coop::Nsmb2SceneId;

int gFailures = 0;

void Require(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        ++gFailures;
    }
}

// Byte-addressable guest memory mock respecting .text/.rodata write protection.
struct FakeGuestMemory {
    std::unordered_map<uint32_t, uint8_t> Bytes;
    uint32_t WritableDataStart = kEurDataStart;
    mutable uint64_t ReadOps = 0U;

    void ResetReadOps() const noexcept { ReadOps = 0U; }

    void MapRange(uint32_t base, size_t size, uint8_t fill = 0U) {
        for (size_t i = 0U; i < size; ++i) {
            Bytes[base + static_cast<uint32_t>(i)] = fill;
        }
    }

    void PutU32(uint32_t addr, uint32_t val) {
        Bytes[addr + 0U] = static_cast<uint8_t>(val & 0xFFU);
        Bytes[addr + 1U] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
        Bytes[addr + 2U] = static_cast<uint8_t>((val >> 16U) & 0xFFU);
        Bytes[addr + 3U] = static_cast<uint8_t>((val >> 24U) & 0xFFU);
    }

    void PutU16(uint32_t addr, uint16_t val) {
        Bytes[addr + 0U] = static_cast<uint8_t>(val & 0xFFU);
        Bytes[addr + 1U] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
    }

    void PutU8(uint32_t addr, uint8_t val) {
        Bytes[addr] = val;
    }

    [[nodiscard]] bool IsMapped(uint32_t addr, size_t size) const noexcept {
        for (size_t i = 0U; i < size; ++i) {
            if (Bytes.find(addr + static_cast<uint32_t>(i)) == Bytes.end()) {
                return false;
            }
        }
        return size > 0U;
    }

    [[nodiscard]] bool Read8(uint32_t addr, uint8_t* out) const noexcept {
        ++ReadOps;
        const auto it = Bytes.find(addr);
        if (it == Bytes.end()) {
            return false;
        }
        if (out != nullptr) {
            *out = it->second;
        }
        return true;
    }

    [[nodiscard]] bool Read16(uint32_t addr, uint16_t* out) const noexcept {
        ++ReadOps;
        const auto i0 = Bytes.find(addr);
        const auto i1 = Bytes.find(addr + 1U);
        if (i0 == Bytes.end() || i1 == Bytes.end()) {
            return false;
        }
        if (out != nullptr) {
            *out = static_cast<uint16_t>(i0->second | (static_cast<uint16_t>(i1->second) << 8U));
        }
        return true;
    }

    [[nodiscard]] bool Read32(uint32_t addr, uint32_t* out) const noexcept {
        ++ReadOps;
        const auto i0 = Bytes.find(addr + 0U);
        const auto i1 = Bytes.find(addr + 1U);
        const auto i2 = Bytes.find(addr + 2U);
        const auto i3 = Bytes.find(addr + 3U);
        if (i0 == Bytes.end() || i1 == Bytes.end() || i2 == Bytes.end() || i3 == Bytes.end()) {
            return false;
        }
        if (out != nullptr) {
            *out = static_cast<uint32_t>(i0->second) |
                   (static_cast<uint32_t>(i1->second) << 8U) |
                   (static_cast<uint32_t>(i2->second) << 16U) |
                   (static_cast<uint32_t>(i3->second) << 24U);
        }
        return true;
    }

    [[nodiscard]] bool Write8(uint32_t addr, uint8_t val) noexcept {
        if (addr < WritableDataStart || Bytes.find(addr) == Bytes.end()) {
            return false;
        }
        Bytes[addr] = val;
        return true;
    }

    [[nodiscard]] bool Write16(uint32_t addr, uint16_t val) noexcept {
        return Write8(addr, static_cast<uint8_t>(val & 0xFFU)) &&
               Write8(addr + 1U, static_cast<uint8_t>((val >> 8U) & 0xFFU));
    }

    [[nodiscard]] bool Write32(uint32_t addr, uint32_t val) noexcept {
        if (addr < WritableDataStart || !IsMapped(addr, 4U)) {
            return false;
        }
        PutU32(addr, val);
        return true;
    }

    [[nodiscard]] bool WriteHostBytes(uint32_t addr, std::span<const uint8_t> data) noexcept {
        if (!IsMapped(addr, data.size())) {
            return false;
        }
        for (size_t i = 0U; i < data.size(); ++i) {
            Bytes[addr + static_cast<uint32_t>(i)] = data[i];
        }
        return true;
    }

    [[nodiscard]] uint32_t GetU32(uint32_t addr) const noexcept {
        uint32_t v = 0U;
        (void)Read32(addr, &v);
        return v;
    }

    [[nodiscard]] uint8_t GetU8(uint32_t addr) const noexcept {
        uint8_t v = 0U;
        (void)Read8(addr, &v);
        return v;
    }
};

void PopulateCoopBuildSignatures(FakeGuestMemory& mem, const Nsmb2CoopBuild& build) {
    for (const auto& sig : build.CoreSignatures) {
        for (size_t i = 0U; i < sig.Words.size(); ++i) {
            mem.PutU32(sig.Addr + static_cast<uint32_t>(i * 4U), sig.Words[i]);
        }
    }
    for (const auto& sig : build.ExtraSignatures) {
        for (size_t i = 0U; i < sig.Words.size(); ++i) {
            mem.PutU32(sig.Addr + static_cast<uint32_t>(i * 4U), sig.Words[i]);
        }
    }
}

void PopulateEurV0Signatures(FakeGuestMemory& mem) {
    PopulateCoopBuildSignatures(mem, kNsmb2CoopBuilds[0]);
}

void TestSignaturesAndProbing() {
    Require(kNsmb2CoopBuilds.size() == 10U,
            "kNsmb2CoopBuilds must cover all 10 worldwide NSMB2 builds (5 Standard + 5 Gold/Special)");
    Require(kEurV0CoopSignatures.size() + kEurV0CoopExtraSignatures.size() == 47U,
            "Co-op signature table should hold 47 verified 4-word signatures per build");
    Require(FindNsmb2CoopBuild(Nsmb2BuildRegion::Unknown) == nullptr,
            "FindNsmb2CoopBuild(Unknown) must fail closed with nullptr");
    Require(FindNsmb2CoopBuildByTitleId(0x00040000001BFB00ULL) == nullptr,
            "FindNsmb2CoopBuildByTitleId must return nullptr for unrelated title IDs");

    // Empty memory -> Unreadable.
    FakeGuestMemory emptyMem;
    Require(ProbeEurV0CoopSignatures(emptyMem) == CoopSigProbe::Unreadable &&
                ProbeNsmb2CoopBuild(emptyMem).Status == CoopSigProbe::Unreadable &&
                ProbeNsmb2CoopBuild(emptyMem).Build == nullptr,
            "unmapped memory must report Unreadable");

    // All-zero mapped signature words -> Unreadable (early boot retry).
    FakeGuestMemory zeroMem;
    for (const auto& build : kNsmb2CoopBuilds) {
        for (const auto& sig : build.CoreSignatures) {
            zeroMem.MapRange(sig.Addr, 16U, 0U);
        }
        for (const auto& sig : build.ExtraSignatures) {
            zeroMem.MapRange(sig.Addr, 16U, 0U);
        }
    }
    Require(ProbeEurV0CoopSignatures(zeroMem) == CoopSigProbe::Unreadable &&
                ProbeNsmb2CoopBuild(zeroMem).Status == CoopSigProbe::Unreadable &&
                ProbeNsmb2CoopBuild(zeroMem).Build == nullptr,
            "all-zero signature pages must report Unreadable");

    // Verify ALL 10 builds: exact match, single-bit fail-closed, partial retry, savestate-patched!
    for (const auto& build : kNsmb2CoopBuilds) {
        Require(FindNsmb2CoopBuild(build.Region) == &build &&
                    FindNsmb2CoopBuildByTitleId(build.TitleId) == &build,
                "Region and TitleId lookups must resolve exact Nsmb2CoopBuild");
        Require(FindNsmb2UiAddresses(build.Region) != nullptr,
                "Every co-op build must also have a verified UI address table");

        FakeGuestMemory regMem;
        regMem.WritableDataStart = build.Segments.DataAddress;
        PopulateCoopBuildSignatures(regMem, build);
        Require(VerifyAllCoopSignaturesForBuild(regMem, build),
                "VerifyAllCoopSignaturesForBuild must match complete 47-sig table");
        Require(ProbeCoopSignaturesForBuild(regMem, build) == CoopSigProbe::Matched,
                "ProbeCoopSignaturesForBuild must match complete 47-sig table");

        const auto multi = ProbeNsmb2CoopBuild(regMem);
        Require(multi.Status == CoopSigProbe::Matched && multi.Build == &build,
                "ProbeNsmb2CoopBuild must identify exact build among all 10 worldwide builds");

        // Partially mapped memory (first 20 sigs only) -> Unreadable (retry).
        FakeGuestMemory partialMem;
        for (size_t i = 0U; i < 20U; ++i) {
            const auto& sig = build.CoreSignatures[i];
            for (size_t w = 0U; w < sig.Words.size(); ++w) {
                partialMem.PutU32(sig.Addr + static_cast<uint32_t>(w * 4U), sig.Words[w]);
            }
        }
        Require(ProbeNsmb2CoopBuild(partialMem).Status == CoopSigProbe::Unreadable,
                "Partially mapped code.bin must report Unreadable and retry");

        // Single-bit mutation on any signature must report Mismatch (fail closed).
        FakeGuestMemory mutated = regMem;
        mutated.PutU32(build.CoreSignatures[10].Addr + 4U,
                       build.CoreSignatures[10].Words[1] ^ 1U);
        Require(ProbeCoopSignaturesForBuild(mutated, build) == CoopSigProbe::Mismatch &&
                    ProbeNsmb2CoopBuild(mutated).Status == CoopSigProbe::Mismatch &&
                    ProbeNsmb2CoopBuild(mutated).Build == nullptr,
                "1-bit signature mutation must fail closed with Mismatch on every build");

        // Patched hook slots (e.g. after savestate load) must still probe Matched!
        FakeGuestMemory patched = regMem;
        const auto& a = build.Addresses;
        patched.PutU32(a.RootTaskCalcVtableSlot, kCoopMainLoopPreHookPc);
        patched.PutU32(a.WipeMgrCalcVtableSlot, kCoopMidFramePreHookPc);
        patched.PutU32(a.TitleMatchBeginSlot, kCoopTitleMatchBeginPc);
        patched.PutU32(a.TitleMatchExecSlot, kCoopTitleMatchExecPc);
        patched.PutU32(a.TitleModeExecSlot, kCoopTitleModeExecPc);
        patched.PutU32(a.PlayerBodyCollideSlot, kCoopPlayerBodyCollideHookPc);
        patched.PutU32(a.PlayerAttackCollideSlot, kCoopPlayerAttackCollideHookPc);
        patched.PutU32(a.PlayerBubbleCollideSlot, kCoopPlayerBodyCollideHookPc);
        patched.PutU32(a.CoursePauseMainBeginSlot, kCoopCoursePauseMainBeginPc);
        const auto patchedOutcome = ProbeNsmb2CoopBuild(patched);
        Require(patchedOutcome.Status == CoopSigProbe::Matched && patchedOutcome.Build == &build,
                "ProbeNsmb2CoopBuild must accept already-patched hook slots after savestate restore");
    }

    // Ambiguous dual-populated memory (impossible on real hardware) must fail closed!
    {
        FakeGuestMemory ambigMem;
        PopulateCoopBuildSignatures(ambigMem, kNsmb2CoopBuilds[0]); // EUR Std
        PopulateCoopBuildSignatures(ambigMem, kNsmb2CoopBuilds[5]); // EUR Special (disjoint addresses)
        const auto outcome = ProbeNsmb2CoopBuild(ambigMem);
        Require(outcome.Status == CoopSigProbe::Mismatch && outcome.Build == nullptr,
                "Ambiguous dual-build signature memory must fail closed with Mismatch");
    }
}

void TestHidTranslationAndStateMachine() {
    Require(HidToSeadControllerBits(1U << 0U) == kSeadBtnA, "A mapping");
    Require(HidToSeadControllerBits(1U << 1U) == kSeadBtnB, "B mapping");
    Require(HidToSeadControllerBits(1U << 2U) == kSeadBtnSelect, "Select mapping");
    Require(HidToSeadControllerBits(1U << 3U) == kSeadBtnStart, "Start mapping");
    Require(HidToSeadControllerBits(1U << 10U) == kSeadBtnX, "X mapping");
    Require(HidToSeadControllerBits(1U << 11U) == kSeadBtnY, "Y mapping");
    Require(HidToSeadControllerBits(1U << 9U) == kSeadBtnL, "L mapping");
    Require(HidToSeadControllerBits(1U << 8U) == kSeadBtnR, "R mapping");
    Require(HidToSeadControllerBits(1U << 14U) == kSeadBtnL, "ZL->L mapping");
    Require(HidToSeadControllerBits(1U << 15U) == kSeadBtnR, "ZR->R mapping");
    Require(HidToSeadControllerBits(1U << 4U) == 0x00080000U, "D-Pad Right mapping");
    Require(HidToSeadControllerBits(1U << 28U) == 0x00800000U, "C-Pad Right mapping");

    // Edge detection + deadzone + saturation + disconnect.
    Nsmb2CoopControllerState st{};
    UpdateControllerStateFromHid(st, true, true, (1U << 0U) | (1U << 9U), 20, -20, false, false);
    Require(st.Pad.Hold == (kSeadBtnA | kSeadBtnL) &&
                st.Pad.Trig == (kSeadBtnA | kSeadBtnL) &&
                st.Pad.Release == 0U,
            "Frame 1 hold/trig/release");
    Require(st.Pad.StickX == 0.0F && st.Pad.StickY == 0.0F,
            "Inner deadzone must clamp stick to 0");
    Require(!DetectChordRisingEdge(st.Pad.Hold, st.Pad.Trig, kSeadBubbleChord),
            "Single L must not trigger L+R bubble chord");

    // Frame 2: keep L, press R (completes L+R chord!), release A, full stick right.
    UpdateControllerStateFromHid(st, true, true, (1U << 9U) | (1U << 8U), 154, 0, false, false);
    Require(DetectChordRisingEdge(st.Pad.Hold, st.Pad.Trig, kSeadBubbleChord),
            "Pressing R while holding L must fire L+R chord rising edge");
    Require(st.Pad.Release == kSeadBtnA, "Releasing A must set Release bit");
    Require(std::fabs(st.Pad.StickX - 1.0F) < 1e-5F && std::fabs(st.Pad.StickY) < 1e-5F,
            "Full deflection stick must normalize to +1.0");

    // Frame 3: still holding L+R -> no second rising edge!
    UpdateControllerStateFromHid(st, true, true, (1U << 9U) | (1U << 8U), 0, 0, false, false);
    Require(!DetectChordRisingEdge(st.Pad.Hold, st.Pad.Trig, kSeadBubbleChord),
            "Held L+R must not repeat bubble chord rising edge");

    // Frame 4: disconnect -> neutral + clean release.
    UpdateControllerStateFromHid(st, true, false, 0xFFFFFFFFU, 154, 154, true, true);
    Require(st.Pad.Hold == 0U && st.Pad.Trig == 0U && st.Pad.Release == kSeadBubbleChord,
            "Disconnect must clear hold and emit release edge");

    // State machine transitions.
    Require(AdvanceBypassedNetState(kNetStateSolo, true, Nsmb2SceneId::TitleMenu) ==
                kNetStateCoopActive,
            "TitleMenu join -> 50");
    Require(AdvanceBypassedNetState(kNetStateSolo, true, Nsmb2SceneId::CourseSelect) ==
                kNetStateCoopActive,
            "CourseSelect join -> 50");
    Require(AdvanceBypassedNetState(kNetStatePauseSyncReq, true, Nsmb2SceneId::CourseSelect) ==
                kNetStateSyncPaused,
            "preDelete 32 -> 37");
    Require(AdvanceBypassedNetState(kNetStateResumeSyncReq, true, Nsmb2SceneId::Course) ==
                kNetStateCoopActive,
            "preCreate 39 -> 50");
    Require(AdvanceBypassedNetState(kNetStateCoopActive, false, Nsmb2SceneId::Course) ==
                kNetStateCoopActive &&
                AdvanceBypassedNetState(kNetStateCoopActive, false, Nsmb2SceneId::CourseIn) ==
                    kNetStateCoopActive,
            "Course / CourseIn must never drop mState mid-course");
    Require(AdvanceBypassedNetState(kNetStateCoopActive, false, Nsmb2SceneId::CourseSelect) ==
                kNetStateSolo,
            "CourseSelect with P2 gone -> 0");
    Require(AdvanceBypassedNetState(kNetStateDisconnectHost, true, Nsmb2SceneId::CourseSelect) ==
                kNetStateSolo &&
                AdvanceBypassedNetState(kNetStateDisconnectClient, true, Nsmb2SceneId::GameOver) ==
                    kNetStateSolo &&
                AdvanceBypassedNetState(kNetStateDisconnectForce, true, Nsmb2SceneId::TitleMenu) ==
                    kNetStateSolo,
            "Disconnect states 51/53/54 must reset to 0 in 1 frame");
}

void TestEndToEndCoopHooks() {
    using Off = Nsmb2CoopOffsets;
    constexpr auto kAddr = kEurV0CoopAddresses;

    // 1. Settings rows + Switch 2P Npad player cap verification.
    StarboardTitle::RegisterTitleHooks();
    const auto& titleHooks = StarboardCtr::GetTitleHooks();
    Require(titleHooks.Settings.Rows.size() == 2U &&
                titleHooks.Settings.Rows[0].Key == "coop_enabled" &&
                titleHooks.Settings.Rows[0].Category == "Controls" &&
                titleHooks.Settings.Rows[1].Key == "coop_player_collision" &&
                titleHooks.Settings.Rows[1].File == "coop_player_collision" &&
                titleHooks.Settings.Rows[1].EnvVar == "NSMB2_COOP_PLAYER_COLLISION" &&
                titleHooks.Settings.Rows[1].Label == "Player collision" &&
                titleHooks.Settings.Rows[1].Category == "Controls" &&
                titleHooks.Settings.Rows[1].Options.size() == 2U &&
                titleHooks.Settings.Rows[1].Options[0].Name == "Off" &&
                titleHooks.Settings.Rows[1].Options[0].FileValue == "0" &&
                titleHooks.Settings.Rows[1].Options[1].Name == "On" &&
                !titleHooks.Settings.Rows[1].Options[1].FileValue.has_value(),
            "NSMB2 Settings provider must expose coop_enabled + coop_player_collision (On/Off, default On, Off=0)");
    Require(titleHooks.Settings.Rows[1].Description.find("vanilla") != std::string_view::npos &&
                titleHooks.Settings.Rows[1].Description.find("Wonder") != std::string_view::npos,
            "Player collision footer description must explain vanilla NSMB bumping vs Super Mario Bros. Wonder pass-through");
    Require(titleHooks.Settings.Rows[1].Label.find('&') == std::string_view::npos &&
                titleHooks.Settings.Rows[1].Description.find('&') == std::string_view::npos,
            "Player collision label and description must contain zero ampersands");
    Require(StarboardCtr::CoopSupportedNpadPlayers(0U) == 2U &&
                StarboardCtr::CoopSupportedNpadPlayers(1U) == 2U,
            "CoopSupportedNpadPlayers must cap Switch pairing to 2 players (default & 2P co-op)");

    // 2. Unsupported build must never patch any vtable slot.
    {
        FakeGuestMemory badMem;
        PopulateEurV0Signatures(badMem);
        badMem.PutU32(kEurV0CoopSignatures[4].Addr, 0xDEADBEEFU);
        Nsmb2CoopHooks coop;
        coop.SetEnabled(true);
        Require(coop.Update(badMem), "Unsupported detection should report state change");
        Require(coop.Support() == Nsmb2CoopHooks::BuildSupport::Unsupported &&
                    !coop.HooksPatched() && !coop.GetStats().TitleMatchPatched &&
                    coop.WantExtraPorts() == 0U && !coop.ShouldUpdate(),
                "Unsupported build must safely disable co-op and request 0 extra ports");
        Require(badMem.GetU32(kAddr.RootTaskCalcVtableSlot) == kAddr.RootTaskCalcOrigPc &&
                    badMem.GetU32(kAddr.WipeMgrCalcVtableSlot) == kAddr.WipeMgrCalcOrigPc &&
                    badMem.GetU32(kAddr.TitleMatchBeginSlot) == kAddr.TitleMatchBeginOrigPc,
                "Unsupported build must leave all .rodata slots unmodified");
    }

    // 3. Full verified EUR v0 guest RAM layout.
    FakeGuestMemory mem;
    PopulateEurV0Signatures(mem);

    constexpr uint32_t kNetMgrAddr    = 0x14001000U;
    constexpr uint32_t kErrMgrAddr    = 0x14001200U;
    constexpr uint32_t kFlagMgrAddr   = 0x14001400U;
    constexpr uint32_t kNetDataAddr   = 0x14001600U;
    constexpr uint32_t kPlayerMgrAddr = 0x14001A00U;
    constexpr uint32_t kInputMgrAddr  = 0x14001B00U;
    constexpr uint32_t kWipeTopAddr   = 0x14001C00U;
    constexpr uint32_t kWipeBotAddr   = 0x14001D00U;
    constexpr uint32_t kTitleScene    = 0x14002000U;
    constexpr uint32_t kTitleVtable   = 0x14002200U;
    constexpr uint32_t kChangeStateFn = 0x0024B000U;

    mem.MapRange(kNetMgrAddr, 0x80U, 0U);
    mem.MapRange(kErrMgrAddr, 0x80U, 0U);
    mem.MapRange(kFlagMgrAddr, 0x40U, 0U);
    mem.MapRange(kNetDataAddr, 0x200U, 0U);
    mem.MapRange(kPlayerMgrAddr, 0x80U, 0U);
    mem.MapRange(kInputMgrAddr, 0x340U, 0U);
    mem.MapRange(kWipeTopAddr, 0x40U, 0U);
    mem.MapRange(kWipeBotAddr, 0x40U, 0U);
    mem.MapRange(kTitleScene, 0x40U, 0U);
    mem.MapRange(kTitleVtable, 0x80U, 0U);
    mem.MapRange(kAddr.SceneMgrStateAddr, 0x20U, 0U);
    mem.MapRange(kAddr.SyncedPadP1Addr, 40U, 0U);

    mem.PutU32(kAddr.NetGameMgrPtr, kNetMgrAddr);
    mem.PutU32(kAddr.NetGameErrMgrPtr, kErrMgrAddr);
    mem.PutU32(kAddr.NetGameFlagMgrPtr, kFlagMgrAddr);
    mem.PutU32(kAddr.NetGameDataPtr, kNetDataAddr);
    mem.PutU32(kAddr.PlayerMgrPtr, kPlayerMgrAddr);
    mem.PutU32(kAddr.PlayerInputMgrPtr, kInputMgrAddr);
    mem.PutU32(kAddr.WipeMgrTopPtr, kWipeTopAddr);
    mem.PutU32(kAddr.WipeMgrBottomPtr, kWipeBotAddr);
    mem.PutU32(kTitleScene, kTitleVtable);
    mem.PutU32(kTitleVtable + 0x48U, kChangeStateFn);

    // Seed dirty error flags on dNetGameErrMgr & paused flag on dNetGameFlagMgr.
    mem.PutU32(kErrMgrAddr + Off::kErrMgrRes0, 0xC8A01234U);
    mem.PutU32(kErrMgrAddr + Off::kErrMgrState, 3U);
    mem.PutU8(kErrMgrAddr + Off::kErrMgrFlag1, 1U);
    mem.PutU8(kErrMgrAddr + Off::kErrMgrFlag3, 1U);
    mem.PutU32(kFlagMgrAddr + Off::kFlagMgrNetPaused, 1U);

    StarboardCtr::CoopPortInput mockP2{};
    bool mockP1Zr = false;
    bool mockP1Zl = false;
    bool mockP1Paused = false;
    Nsmb2CoopHooks coop;
    coop.SetPort1Source(
        [](void* ctx) noexcept { return *static_cast<StarboardCtr::CoopPortInput*>(ctx); },
        &mockP2);
    coop.SetP1ZrSource(
        [](void* ctx) noexcept { return *static_cast<bool*>(ctx); },
        &mockP1Zr);
    coop.SetP1ZlSource(
        [](void* ctx) noexcept { return *static_cast<bool*>(ctx); },
        &mockP1Zl);
    coop.SetP1CoursePausedSource(
        [](void* ctx) noexcept { return *static_cast<bool*>(ctx); },
        &mockP1Paused);

    // 3a. With Co-op OFF: Title Menu "Co-op Play" redirect & WipeMgr (1P shoulder
    //     Reserve Item shortcut) ARE patched, while RootTask stays UNPATCHED.
    Require(coop.Update(mem), "EUR v0 probe should succeed");
    Require(coop.Support() == Nsmb2CoopHooks::BuildSupport::Supported &&
                coop.GetStats().TitleMatchPatched && coop.GetStats().WipeMgrPatched &&
                !coop.GetStats().RootTaskPatched && !coop.HooksPatched() &&
                coop.WantExtraPorts() == 0U,
            "Co-op OFF must patch TitleMenu + WipeMgr while leaving RootTask untouched");
    Require(mem.GetU32(kAddr.TitleMatchBeginSlot) == kCoopTitleMatchBeginPc &&
                mem.GetU32(kAddr.TitleMatchExecSlot) == kCoopTitleMatchExecPc &&
                mem.GetU32(kAddr.WipeMgrCalcVtableSlot) == kCoopMidFramePreHookPc &&
                mem.GetU32(kAddr.RootTaskCalcVtableSlot) == kAddr.RootTaskCalcOrigPc,
            "Vtable slot words must match Co-op OFF policy");

    // 3a-bis. 1P Solo shoulder controls:
    //   - World Map: L/ZL pan left (kSeadBtnL) & R/ZR pan right (kSeadBtnR), zero Jump!
    //   - ScCourse (active gameplay): L/R/ZR mirror kSeadBtnA (Jump / Wall Jump /
    //     Swim / Raccoon Flutter) on BOTH ground AND air with crisp Release edges!
    //   - ScCourse (paused): L/R/ZR NEVER inject Jump/Confirm onto Pause menu!
    //   - ScCourse ZL: NEVER leaks kSeadBtnL or kSeadBtnA (dedicated Reserve Item)!
    uint32_t regs[16]{};
    regs[13] = 0x0FF00000U;
    StarboardCtr::TitleCheatGuestState st{regs};
    uint32_t nextPc = 0U;
    constexpr uint32_t kP1ObjAddr = 0x14100000U;
    mem.MapRange(kP1ObjAddr, 0x1200U, 0U);
    mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 0U, kP1ObjAddr);

    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, kSeadBtnR);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, kSeadBtnR);
    regs[0] = kWipeTopAddr;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.WipeMgrCalcOrigPc && mem.GetU8(kInputMgrAddr + 0x319U) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnA) == 0U,
            "World Map R press must stay pure World Switch (no Jump or Reserve Item)");

    // World Map ZL -> kSeadBtnL (pan left, no Jump).
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mockP1Zl = true;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnL) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) & kSeadBtnL) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnA) == 0U,
            "World Map P1 ZL must mirror cleanly to kSeadBtnL (pan left, zero Jump)");
    mockP1Zl = false;
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    (void)coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc); // release ZL

    // ScCourse: L / R / ZR keep native NSMB2 Spin/Twirl (NEVER inject kSeadBtnA ground jump!),
    // while ZL injects kSeadBtnDown (Ground Pound in mid-air / Crouch on ground)!
    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::Course));
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, kSeadBtnR);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, kSeadBtnR);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x10U, 0U);
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.WipeMgrCalcOrigPc && mem.GetU8(kInputMgrAddr + 0x319U) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnR) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnA) == 0U,
            "1P ScCourse R press must keep native Spin/Twirl without injecting kSeadBtnA jump");

    // ZL in ScCourse (not paused) -> kSeadBtnDown (Ground Pound / Crouch), NEVER kSeadBtnL or Jump!
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x10U, 0U);
    mockP1Zl = true;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnDown) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) & kSeadBtnDown) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & (kSeadBtnL | kSeadBtnA)) == 0U,
            "ScCourse P1 ZL must mirror cleanly to kSeadBtnDown (Ground Pound / Crouch)");
    // Releasing ZL emits clean kSeadBtnDown Release edge!
    mockP1Zl = false;
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x10U, 0U);
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnDown) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x10U) & kSeadBtnDown) != 0U,
            "Releasing P1 ZL in ScCourse must emit clean kSeadBtnDown Release edge");

    // Paused in ScCourse: ZL must NOT inject kSeadBtnDown (never moves Pause cursor)!
    mockP1Paused = true;
    mockP1Zl = true;
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x10U, 0U);
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & (kSeadBtnDown | kSeadBtnA)) == 0U,
            "Paused ScCourse must never inject kSeadBtnDown or kSeadBtnA from ZL");
    mockP1Zl = false;
    mockP1Paused = false;

    // 3a-ter. P1 live ZR -> kSeadBtnR mirroring works in 1P solo on BOTH
    //         World Map (World Next) and Course (native Spin / Twirl, zero kSeadBtnA)!
    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    mockP1Zr = true;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnR) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) & kSeadBtnR) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnA) == 0U,
            "P1 ZR on World Map mirrors cleanly to kSeadBtnR World Next");
    mockP1Zr = false;
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    (void)coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc); // release ZR

    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::Course));
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mockP1Zr = true;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnR) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) & kSeadBtnR) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnA) == 0U,
            "P1 ZR in ScCourse mirrors cleanly to native kSeadBtnR Spin/Twirl (never kSeadBtnA jump)");
    mockP1Zr = false;
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    (void)coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc); // release ZR
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x10U, 0U);

    // 3b. Native Switch 2-Controller Co-op Pairing Flow on Title Menu:
    //     - If < 2 controllers linked, TitleMatchFinish requests Controller Applet!
    //     - If user cancels applet -> cleanly returns to State_TitleModeSelect (0x0061BB38)!
    //     - If user confirms applet (or 2 controllers already linked) -> immediately
    //       enables 2P Co-op and transitions to State_FileSelect (0x0061BB58)!
    bool mockTwoLinked = false;
    coop.SetTwoControllersLinkedSource(
        [](void* ctx) noexcept -> bool { return *static_cast<const bool*>(ctx); },
        &mockTwoLinked);

    constexpr uint32_t kTitleLayout       = 0x14002400U;
    constexpr uint32_t kTitleLayoutVtable = 0x14002500U;
    constexpr uint32_t kTitleLayoutClose  = 0x00363100U;
    mem.MapRange(kTitleLayout, 0x40U, 0U);
    mem.MapRange(kTitleLayoutVtable, 0x80U, 0U);
    mem.PutU32(kAddr.TitleModeLayoutPtr, kTitleLayout);
    mem.PutU32(kTitleLayout, kTitleLayoutVtable);
    mem.PutU32(kTitleLayoutVtable + 0x5CU, kTitleLayoutClose);

    regs[0] = kTitleScene;
    regs[13] = 0x0FFFF000U;
    regs[14] = 0x0024AA00U;
    Require(coop.ExecuteHook(kCoopTitleMatchBeginPc, st, mem, &nextPc) &&
                nextPc == kTitleLayoutClose && regs[0] == kTitleLayout &&
                regs[14] == 0x0024AA00U,
            "TitleMatchBegin must tail-call TitleModeSelectLayout->vtable[+0x5C] close");

    // Frame 1: ModeSelect still animating out (curState != State_Closed) -> stay in state!
    regs[0] = kTitleScene;
    regs[14] = 0x0024AA00U;
    Require(coop.ExecuteHook(kCoopTitleMatchExecPc, st, mem, &nextPc) &&
                nextPc == kAddr.TitleLayoutTickPc && regs[0] == kTitleLayout &&
                regs[14] == kCoopTitleMatchCheckPc,
            "TitleMatchExec must call TitleLayoutTick(layout)");
    Require(coop.ExecuteHook(kCoopTitleMatchCheckPc, st, mem, &nextPc) &&
                nextPc == kAddr.TitleLayoutStateIdFnPc && regs[0] == kTitleLayout + 0x18U &&
                regs[14] == kCoopTitleMatchFinishPc,
            "TitleMatchCheck must call StateMgr::getCurrentStateId(layout + 0x18)");
    regs[0] = 0x00628BFCU; // State_Open / still closing
    Require(coop.ExecuteHook(kCoopTitleMatchFinishPc, st, mem, &nextPc) &&
                nextPc == 0x0024AA00U && !coop.Enabled() &&
                coop.GetStats().TitleCoopRedirects == 0U,
            "TitleMatchFinish must wait while ModeSelect out-animation is still playing");

    // Frame 2: ModeSelect closed with < 2 controllers linked -> requests Switch Controller Applet!
    regs[0] = kTitleScene;
    regs[14] = 0x0024AA00U;
    Require(coop.ExecuteHook(kCoopTitleMatchExecPc, st, mem, &nextPc) &&
                nextPc == kAddr.TitleLayoutTickPc,
            "Second TitleMatchExec must tick layout");
    Require(coop.ExecuteHook(kCoopTitleMatchCheckPc, st, mem, &nextPc) &&
                nextPc == kAddr.TitleLayoutStateIdFnPc,
            "Second TitleMatchCheck must query StateMgr::getCurrentStateId");
    regs[0] = kAddr.TitleLayoutClosedStateId; // State_Closed!
    Require(coop.ExecuteHook(kCoopTitleMatchFinishPc, st, mem, &nextPc) &&
                nextPc == 0x0024AA00U &&
                coop.CurrentPairingState() == Nsmb2CoopHooks::PairingState::Requested &&
                !coop.Enabled(),
            "With < 2 controllers linked, TitleMatchFinish must request Controller Support Applet");

    // User cancels Controller Applet -> cleanly returns to State_TitleModeSelect (0x0061BB38)!
    coop.CompletePairing(false);
    regs[0] = kTitleScene;
    regs[14] = 0x0024AA00U;
    Require(coop.ExecuteHook(kCoopTitleMatchExecPc, st, mem, &nextPc), "Cancel Exec");
    Require(coop.ExecuteHook(kCoopTitleMatchCheckPc, st, mem, &nextPc), "Cancel Check");
    regs[0] = kAddr.TitleLayoutClosedStateId;
    Require(coop.ExecuteHook(kCoopTitleMatchFinishPc, st, mem, &nextPc) &&
                nextPc == kChangeStateFn && regs[0] == kTitleScene &&
                regs[1] == kAddr.TitleModeSelectStateAddr && !coop.Enabled() &&
                coop.GetStats().TitleCoopCancellations == 1U,
            "Cancelling Controller Applet must return cleanly to State_TitleModeSelect (0x0061BB38)");

    // User clicks Co-op Play again and links 2 controllers -> immediate File Select + Co-op armed!
    mockTwoLinked = true;
    regs[0] = kTitleScene;
    regs[14] = 0x0024AA00U;
    Require(coop.ExecuteHook(kCoopTitleMatchExecPc, st, mem, &nextPc), "Confirm Exec");
    Require(coop.ExecuteHook(kCoopTitleMatchCheckPc, st, mem, &nextPc), "Confirm Check");
    regs[0] = kAddr.TitleLayoutClosedStateId;
    Require(coop.ExecuteHook(kCoopTitleMatchFinishPc, st, mem, &nextPc) &&
                nextPc == kChangeStateFn && regs[0] == kTitleScene &&
                regs[1] == kAddr.TitleFileSelectStateAddr && regs[14] == 0x0024AA00U,
            "With 2 controllers linked, TitleMatchFinish must transition cleanly to State_FileSelect");
    Require(coop.Enabled() && coop.TitleCoopSelected() &&
                coop.WantExtraPorts() == 0U && coop.GetStats().TitleCoopRedirects == 1U,
            "TitleMatchFinish arms 2P Co-op seamlessly with WantExtraPorts==0 (zero L+R corner toast)");

    // Returning to TitleModeSelect clears TitleCoopSelected back to solo, then re-arm for 3c..3h.
    coop.NotifyTitleModeSelectVisible();
    Require(!coop.Enabled() && !coop.TitleCoopSelected(),
            "Returning to TitleModeSelect must clear TitleCoopSelected so Solo Play stays 1P");
    regs[0] = kTitleScene;
    regs[14] = 0x0024AA00U;
    Require(coop.ExecuteHook(kCoopTitleMatchExecPc, st, mem, &nextPc), "Rearm Exec");
    Require(coop.ExecuteHook(kCoopTitleMatchCheckPc, st, mem, &nextPc), "Rearm Check");
    regs[0] = kAddr.TitleLayoutClosedStateId;
    Require(coop.ExecuteHook(kCoopTitleMatchFinishPc, st, mem, &nextPc) &&
                coop.Enabled() && coop.TitleCoopSelected(),
            "Re-selecting Co-op Play with 2 linked controllers re-arms 2P Co-op");

    // 3b-solo. Solo Play 1P Controller Picker Applet when 2+ controllers are connected:
    //   - 0 or 1 controller -> ShouldPromptSoloControllerPicker == false & instant passthrough!
    //   - 2+ controllers + Solo Play (choice == 5, finished == 1) -> requests 1P picker!
    //   - Cancel -> cleanly returns to State_TitleModeSelect (0x0061BB38).
    //   - Confirm -> enters State_FileSelect (0x0061BB58) without arming 2P co-op.
    {
        Require(!ShouldPromptSoloControllerPicker(0U) && !ShouldPromptSoloControllerPicker(1U) &&
                    ShouldPromptSoloControllerPicker(2U) && ShouldPromptSoloControllerPicker(3U) &&
                    ShouldPromptSoloControllerPicker(8U),
                "ShouldPromptSoloControllerPicker must return true iff >= 2 controllers connected");
        Require(coop.GetStats().TitleModePatched &&
                    mem.GetU32(kAddr.TitleModeExecSlot) == kCoopTitleModeExecPc,
                "State_TitleModeSelect::exec slot must be patched on verified EUR v0");

        uint32_t mockCtrlCount = 1U;
        coop.SetConnectedControllerCountSource(
            [](void* ctx) noexcept -> uint32_t { return *static_cast<const uint32_t*>(ctx); },
            &mockCtrlCount);

        constexpr uint32_t kModeCtrl       = 0x14002600U;
        constexpr uint32_t kModeCtrlVtable = 0x14002700U;
        constexpr uint32_t kModeCtrlTickFn = 0x00371CA0U;
        mem.MapRange(kModeCtrl, 0x40U, 0U);
        mem.MapRange(kModeCtrlVtable, 0x60U, 0U);
        mem.PutU32(kTitleScene + 0x40U, kModeCtrl);
        mem.PutU32(kModeCtrl, kModeCtrlVtable);
        mem.PutU32(kModeCtrlVtable + 0x38U, kModeCtrlTickFn);

        // 1 controller connected -> zero-friction direct passthrough to vanilla 0x0024A6C8!
        regs[0] = kTitleScene;
        regs[13] = 0x0FFFF000U;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == kAddr.TitleModeExecOrigPc &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Idle,
                "With 1 controller connected, Solo Play skips controller picker cleanly");

        // 2 controllers connected, still animating out (finished == 0) -> stay in state!
        mockCtrlCount = 2U;
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == kModeCtrlTickFn && regs[0] == kModeCtrl &&
                    regs[14] == kCoopTitleModeTickDonePc,
                "With 2+ controllers, TitleModeExec calls ctrl->vtable[+0x38]");
        regs[0] = 5U; // choice = Solo Play
        Require(coop.ExecuteHook(kCoopTitleModeTickDonePc, st, mem, &nextPc) &&
                    nextPc == kAddr.TitleModeIsFinishedPc && regs[0] == kModeCtrl &&
                    regs[14] == kCoopTitleModeFinishPc,
                "TitleModeTickDone calls isFinished(ctrl)");
        regs[0] = 0U; // not finished yet
        Require(coop.ExecuteHook(kCoopTitleModeFinishPc, st, mem, &nextPc) &&
                    nextPc == 0x0024AB00U &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Idle,
                "TitleModeFinish waits while ModeSelect animation is still running");

        // 2 controllers connected, Options (choice == 8, finished == 1) -> straight to Options!
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc), "Options Exec");
        regs[0] = 8U;
        Require(coop.ExecuteHook(kCoopTitleModeTickDonePc, st, mem, &nextPc), "Options TickDone");
        regs[0] = 1U;
        Require(coop.ExecuteHook(kCoopTitleModeFinishPc, st, mem, &nextPc) &&
                    nextPc == kChangeStateFn && regs[1] == kAddr.TitleOptionStateAddr &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Idle,
                "Options choice with 2+ controllers transitions straight to State_Option without picker");

        // 2 controllers connected, Solo Play (choice == 5, finished == 1) -> requests 1P picker!
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc), "Solo Exec");
        regs[0] = 5U;
        Require(coop.ExecuteHook(kCoopTitleModeTickDonePc, st, mem, &nextPc), "Solo TickDone");
        regs[0] = 1U;
        Require(coop.ExecuteHook(kCoopTitleModeFinishPc, st, mem, &nextPc) &&
                    nextPc == 0x0024AB00U &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Requested &&
                    coop.GetStats().TitleSoloPickerPrompts == 1U,
                "Solo Play with 2+ controllers requests 1-player Controller Support Applet");

        // While Requested, guest pauses cleanly on origLr.
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == 0x0024AB00U,
                "While 1P picker is open, TitleModeExec holds cleanly");

        // User cancels 1P picker -> cleanly returns to State_TitleModeSelect (0x0061BB38)!
        coop.CompleteSoloPairing(false);
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == kChangeStateFn && regs[0] == kTitleScene &&
                    regs[1] == kAddr.TitleModeSelectStateAddr &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Idle &&
                    coop.GetStats().TitleSoloPickerCancellations == 1U,
                "Cancelling 1P picker cleanly returns to State_TitleModeSelect");

        // User selects Solo Play again and confirms 1P picker -> enters State_FileSelect!
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc), "Solo2 Exec");
        regs[0] = 5U;
        Require(coop.ExecuteHook(kCoopTitleModeTickDonePc, st, mem, &nextPc), "Solo2 TickDone");
        regs[0] = 1U;
        Require(coop.ExecuteHook(kCoopTitleModeFinishPc, st, mem, &nextPc) &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Requested,
                "Second Solo Play with 2+ controllers requests 1P picker");
        coop.CompleteSoloPairing(true);
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == kChangeStateFn && regs[0] == kTitleScene &&
                    regs[1] == kAddr.TitleFileSelectStateAddr &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Idle &&
                    coop.GetStats().TitleSoloPickerConfirms == 1U,
                "Confirming 1P picker enters State_FileSelect cleanly");
        coop.SetConnectedControllerCountSource(nullptr, nullptr);
    }

    // Next Update() patches RootTask::calc and WipeMgr::calc.
    Require(coop.Update(mem) && coop.HooksPatched(),
            "Enabling Co-op must patch RootTask::calc and WipeMgr::calc");
    Require(mem.GetU32(kAddr.RootTaskCalcVtableSlot) == kCoopMainLoopPreHookPc &&
                mem.GetU32(kAddr.WipeMgrCalcVtableSlot) == kCoopMidFramePreHookPc,
            "RootTask & WipeMgr vtable slots must hold synthetic hook PCs");

    // 3b-bis. Even on TitleMenu BEFORE P2 presses L+R (mockP2.Joined == false),
    //         TitleCoopSelected immediately arms dNetGameMgr::mState = 50 so Luigi
    //         ALWAYS spawns on Course 1!
    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::TitleMenu));
    mockP2.Joined = false;
    regs[0] = 0x14009000U;
    regs[14] = 0x00130000U;
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive,
            "TitleCoopSelected must arm dNetGameMgr::mState=50 immediately on TitleMenu before Course entry");
    // Reset to Solo to exercise 3c World Map activation cleanly.
    mem.PutU32(kNetMgrAddr + Off::kNetMgrState, kNetStateSolo);

    // 3c. World Map (CourseSelect=18) + P2 joined -> Hook 1 enters state 50, Host mode,
    //     clears ErrMgr & FlagMgr, temporarily clears mHidSyncState=0 for solo P1 update.
    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    mockP2.Joined = true;
    mockP2.Connected = true;
    mockP2.GuestButtons = (1U << 0U) | (1U << 4U); // A + D-Pad Right
    mockP2.CirclePadX = 154;
    mockP2.CirclePadY = 0;

    regs[0] = 0x14009000U;
    regs[14] = 0x00130000U;
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.RootTaskCalcOrigPc,
            "Hook 1 must execute and branch to RootTask::calc");
    Require(mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive &&
                mem.GetU8(kNetMgrAddr + Off::kNetMgrIsClient) == 0U &&
                mem.GetU8(kNetMgrAddr + Off::kNetMgrHidSyncActive) == 0U &&
                mem.GetU8(kNetMgrAddr + Off::kNetMgrHidSyncState) == kHidSyncStateIdle &&
                mem.GetU8(kNetMgrAddr + Off::kNetMgrStarted) == 1U,
            "Hook 1 must set Host state 50 with HidSync disabled and mHidSyncState=0");
    Require(mem.GetU32(kErrMgrAddr + Off::kErrMgrRes0) == 0U &&
                mem.GetU32(kErrMgrAddr + Off::kErrMgrState) == 0U &&
                mem.GetU8(kErrMgrAddr + Off::kErrMgrFlag1) == 0U &&
                mem.GetU8(kErrMgrAddr + Off::kErrMgrFlag3) == 0U &&
                mem.GetU32(kFlagMgrAddr + Off::kFlagMgrNetPaused) == 0U,
            "Hook 1 must zero all dNetGameErrMgr error fields and dNetGameFlagMgr pause flag");

    // 3d. Hook 2 on WipeMgr::sBottom must pass through untouched!
    regs[0] = kWipeBotAddr;
    regs[1] = 0x11111111U;
    regs[14] = 0x001376D0U;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.WipeMgrCalcOrigPc,
            "Hook 2 on WipeMgr::sBottom must passthrough directly to WipeMgr::calc");
    Require(mem.GetU8(kNetMgrAddr + Off::kNetMgrHidSyncState) == kHidSyncStateIdle,
            "WipeMgr::sBottom passthrough must not consume pending mid-frame sync");

    // 3e. Hook 2 on WipeMgr::sTop restores mHidSyncState=5, writes SyncedPad[1],
    //     and calls dNetGameData::packLocalPacket(netData) via GuestCallChain!
    regs[0] = kWipeTopAddr;
    regs[1] = 0x22222222U;
    regs[2] = 0x33333333U;
    regs[13] = 0x0FF00000U;
    regs[14] = 0x001376BCU;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.NetGameDataPackLocalPc &&
                regs[0] == kNetDataAddr && regs[14] == kCoopPackPacketPostPc,
            "Hook 2 on WipeMgr::sTop must invoke packLocalPacket(netData) via GuestCallChain");
    Require(mem.GetU8(kNetMgrAddr + Off::kNetMgrHidSyncState) == kHidSyncStateReady,
            "Hook 2 must restore mHidSyncState=5 (isSyncReady == 1)");
    Require(mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) == (kSeadBtnA | 0x00080000U) &&
                mem.GetU32(kAddr.SyncedPadP2Addr + 0x0CU) == (kSeadBtnA | 0x00080000U) &&
                std::fabs(std::bit_cast<float>(mem.GetU32(kAddr.SyncedPadP2Addr + 0x00U)) - 1.0F) <
                    1e-5F,
            "Hook 2 must inject calibrated P2 SyncedPad[1] at 0x0069C7C4");

    // Simulate dNetGameData::packLocalPacket writing 64B into localPacket (+0xD8),
    // including P1 touchscreen Reserve Item (byte 4 = 1) and barrier byte (byte 6 = 21).
    for (uint32_t b = 0U; b < Off::kNetPacketSize; ++b) {
        mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + b, static_cast<uint8_t>(0xA0U + b));
    }
    mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + Off::kPktOffReserveItem, 1U);
    mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + Off::kPktOffBubble, 0U);
    mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + Off::kPktOffBarrier, 21U);

    // Return to kCoopPackPacketPostPc -> mirrors packet + restores WipeMgr::calc args!
    Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc) &&
                nextPc == kAddr.WipeMgrCalcOrigPc &&
                regs[0] == kWipeTopAddr && regs[1] == 0x22222222U &&
                regs[2] == 0x33333333U && regs[13] == 0x0FF00000U && regs[14] == 0x001376BCU,
            "PackPacketPost must restore exact WipeMgr::calc registers and resume WipeMgr::calc");
    Require(mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + Off::kPktOffBarrier) == 21U &&
                mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffBarrier) == 21U &&
                mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + 0x3FU) ==
                    mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + 0x3FU),
            "PackPacketPost must mirror lockstep barrier & checksum bytes identically to P1 and P2");
    Require(mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + Off::kPktOffReserveItem) == 1U &&
                mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffReserveItem) == 0U,
            "P1 touchscreen Reserve Item tap must stay on P1 and never leak onto P2");

    // 3f. In-course (ScCourse=16): P1 L+R Bubble, P2 Select Reserve Item, P2 L+R Bubble,
    //     and P2 Pause forwarding into P1 Start!
    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::Course));
    mem.PutU16(kPlayerMgrAddr + Off::kPlayerMgrActiveMask, 0x0003U);
    mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrBubbleMask, 0x0000U);
    mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 0U, 0x14100000U);
    mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 4U, 0x14102000U);
    // P1 presses L+R; P2 presses Select (Reserve Item) + Start (Pause) + L+R (Bubble).
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, kSeadBubbleChord);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, kSeadBubbleChord);
    mockP2.GuestButtons = (1U << 2U) | (1U << 3U) | (1U << 8U) | (1U << 9U);

    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "Course Hook 1");
    regs[0] = kWipeTopAddr;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.NetGameDataPackLocalPc,
            "Course Hook 2");
    mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + Off::kPktOffReserveItem, 0U);
    mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + Off::kPktOffBubble, 0U);
    Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc), "Course PackPacketPost");
    Require(mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + Off::kPktOffBubble) == 1U &&
                mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffBubble) == 1U &&
                mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + Off::kPktOffReserveItem) == 0U &&
                mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffReserveItem) == 1U,
            "Independent P1/P2 Bubble and P2 Reserve Item triggers must write exact packet bytes");
    Require((mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBubbleChord) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & kSeadBubbleChord) == 0U,
            "L+R bubble trigger frame must strip shoulder bits to avoid spin/camera wobble");
    Require((mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnStart) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) & kSeadBtnStart) != 0U,
            "P2 Start in-course must forward Pause cleanly into SyncedPad[0]");

    // 3f-bis. NSMBUD controls: P2 ZL in-course maps to kSeadBtnDown (Ground Pound /
    //         Crouch) WITHOUT triggering Reserve Item or kSeadBtnL / kSeadBtnA!
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mockP2.GuestButtons = (1U << 14U); // HID ZL only
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "P2 ZL Hook 1");
    regs[0] = kWipeTopAddr;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.NetGameDataPackLocalPc,
            "P2 ZL Hook 2");
    Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc), "P2 ZL PackPost");
    Require(mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffReserveItem) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & kSeadBtnDown) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & (kSeadBtnL | kSeadBtnA)) == 0U,
            "P2 ZL in-course must trigger kSeadBtnDown (Ground Pound/Crouch), not Reserve Item or L/Jump");

    // 3g. Mid-course P2 disconnect: keeps mState == 50 and auto-bubbles Luigi when unbubbled,
    //     stopping cleanly as soon as PlayerMgr::mBubbleMask bit 1 sets!
    mockP2.Connected = false;
    mockP2.GuestButtons = 0U;
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "Disconnect Hook 1");
    Require(mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive,
            "Mid-course disconnect must preserve mState=50");
    regs[0] = kWipeTopAddr;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc), "Disconnect Hook 2");
    Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc), "Disconnect PackPost");
    Require(mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffBubble) == 1U,
            "Mid-course disconnect must auto-trigger P2 Bubble while Luigi is unbubbled");

    // Once Luigi enters bubble (PlayerObject::onEnterBubble clears mActiveMask bit 1),
    // auto-bubble stops pulsing immediately!
    mem.PutU16(kPlayerMgrAddr + Off::kPlayerMgrActiveMask, 0x0001U);
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "Bubbled Hook 1");
    regs[0] = kWipeTopAddr;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc), "Bubbled Hook 2");
    Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc), "Bubbled PackPost");
    Require(mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffBubble) == 0U,
            "Auto-bubble must stop once PlayerMgr::mActiveMask bit 1 is cleared");

    // 3h. Return to World Map with Co-op disabled -> tears down mState=0 & unpatches RootTask!
    coop.SetEnabled(false);
    mockP2.Joined = false;
    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "Teardown Hook 1");
    Require(mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateSolo &&
                mem.GetU8(kNetMgrAddr + Off::kNetMgrStarted) == 0U,
            "Returning to World Map with Co-op off must tear down dNetGameMgr to Solo (0)");
    Require(coop.Update(mem) && !coop.HooksPatched(),
            "After teardown to Solo with Co-op off, RootTask slot must revert cleanly");
    Require(mem.GetU32(kAddr.RootTaskCalcVtableSlot) == kAddr.RootTaskCalcOrigPc &&
                mem.GetU32(kAddr.WipeMgrCalcVtableSlot) == kCoopMidFramePreHookPc &&
                mem.GetU32(kAddr.TitleMatchBeginSlot) == kCoopTitleMatchBeginPc,
            "Reverted RootTask slot must match original while TitleMatch & WipeMgr stay active");

    // 3i. Seamless World Map Pause 1P <-> 2P Couch Co-op toggle (exact same save file!):
    //     - < 2 controllers + applet cancel -> stays 1P Solo (mState=0, zero broken state)
    //     - < 2 controllers + applet confirm -> enables 2P Co-op -> CourseSelect mState 0 -> 50
    //     - 2P -> 1P toggle -> tears down CourseSelect mState 50 -> 0 cleanly
    //     - >= 2 controllers already linked -> enables 2P without redundant applet launch
    //     - Settings-enabled 2P -> World Map toggle off requests SyncSettingsOff
    //     - Returning to Title Mode Select clears WorldMapCoopSelected cleanly
    {
        bool twoLinked = false;
        coop.SetTwoControllersLinkedSource(
            [](void* ctx) noexcept -> bool { return *static_cast<const bool*>(ctx); },
            &twoLinked);

        int appletCalls = 0;
        bool appletConfirm = false;
        const auto runApplet = [&]() noexcept -> bool {
            ++appletCalls;
            if (appletConfirm) {
                twoLinked = true;
            }
            return appletConfirm;
        };

        // 1P + <2 controllers + cancel applet -> stays cleanly 1P Solo!
        const auto cancelRes = coop.ToggleWorldMapCoop(false, runApplet);
        Require(appletCalls == 1 && cancelRes.LaunchedApplet && !cancelRes.Changed &&
                    !cancelRes.CoopActiveAfter && !coop.Enabled() && !coop.WorldMapCoopSelected(),
                "Cancelling Switch Controller Applet on World Map Pause must keep 1P Solo cleanly");
        Require(mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateSolo,
                "Cancelled World Map co-op toggle must keep dNetGameMgr::mState == 0");

        // 1P + <2 controllers + confirm applet -> arms 2P Co-op!
        // While WorldMapMgr is busy on Event 35 (Pause open), mState MUST stay 0 so
        // MapPlayer::solo_enter finishes closing Pause cleanly; once WorldMapMgr returns
        // to Event 39 (Idle), next frame transitions mState 0 -> 50 immediately!
        constexpr uint32_t kWmMgrAddr = 0x14007700U;
        mem.PutU32(kAddr.WorldMapMgrPtr, kWmMgrAddr);
        mem.PutU32(kWmMgrAddr + Off::kWorldMapMgrCurrentEvent, 35U); // Event 35 = Pause open

        Require(AdvanceBypassedNetState(kNetStateSolo, true, Nsmb2SceneId::CourseSelect, false) ==
                    kNetStateSolo &&
                AdvanceBypassedNetState(kNetStateCoopActive, false, Nsmb2SceneId::CourseSelect, false) ==
                    kNetStateCoopActive,
                "AdvanceBypassedNetState must defer 0 <-> 50 on CourseSelect while WorldMapMgr event is active");

        appletConfirm = true;
        const auto joinRes = coop.ToggleWorldMapCoop(false, runApplet);
        Require(appletCalls == 2 && joinRes.LaunchedApplet && joinRes.Changed &&
                    joinRes.CoopActiveAfter && coop.Enabled() && coop.WorldMapCoopSelected() &&
                    !coop.SettingsEnabled() && coop.DesiredCoopActive(false),
                "Confirming Switch Controller Applet must enable session World Map 2P Co-op");
        Require(coop.Update(mem) && coop.HooksPatched(),
                "Enabling World Map 2P Co-op must patch RootTask::calc cleanly");
        mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
        Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                    mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateSolo,
                "While World Map Pause (ev=35) is still open, mState must stay 0 until Pause finishes closing");

        // Pause finishes closing -> WorldMapMgr returns to Idle (39) -> mState flips 0 -> 50!
        mem.PutU32(kWmMgrAddr + Off::kWorldMapMgrCurrentEvent, Off::kWorldMapEventIdle);
        Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                    mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive,
                "World Map 1P -> 2P toggle must transition dNetGameMgr::mState 0 -> 50 once Pause closes (ev=39)");

        // 2P -> 1P toggle while World Map Pause (ev=35) is open:
        // First cancelling the 1P controller picker must keep 2P Co-op active!
        int soloAppletCalls = 0;
        bool soloAppletConfirm = false;
        const auto runSoloApplet = [&]() noexcept -> bool {
            ++soloAppletCalls;
            return soloAppletConfirm;
        };
        mem.PutU32(kWmMgrAddr + Off::kWorldMapMgrCurrentEvent, 35U);
        const auto cancelLeaveRes = coop.ToggleWorldMapCoop(true, runApplet, runSoloApplet);
        Require(soloAppletCalls == 1 && appletCalls == 2 && cancelLeaveRes.LaunchedApplet &&
                    !cancelLeaveRes.Changed && cancelLeaveRes.CoopActiveAfter &&
                    coop.DesiredCoopActive(true) && coop.WorldMapCoopSelected(),
                "Cancelling 1P controller picker on Switch to Solo must keep 2P Co-op active");

        // Confirming the 1P controller picker switches to Solo:
        // DesiredCoopActive(true) immediately becomes false so UI updates instantly and
        // toggling back ON works cleanly, while mState stays 50 until Pause closes (ev=39)!
        soloAppletConfirm = true;
        const auto leaveRes = coop.ToggleWorldMapCoop(true, runApplet, runSoloApplet);
        Require(soloAppletCalls == 2 && appletCalls == 2 && leaveRes.LaunchedApplet &&
                    leaveRes.Changed && !leaveRes.CoopActiveAfter && !leaveRes.SyncSettingsOff &&
                    !coop.Enabled() && !coop.WorldMapCoopSelected() &&
                    !coop.DesiredCoopActive(true),
                "Confirming 1P controller picker on Switch to Solo must launch picker and update DesiredCoopActive=false");
        Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                    mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive,
                "While 2P World Map Pause (ev=35) is still open, mState must stay 50 until Pause finishes closing");

        // Pause finishes closing -> WorldMapMgr returns to Idle (39) -> mState flips 50 -> 0!
        mem.PutU32(kWmMgrAddr + Off::kWorldMapMgrCurrentEvent, Off::kWorldMapEventIdle);
        Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                    mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateSolo,
                "World Map 2P -> 1P toggle must transition dNetGameMgr::mState 50 -> 0 once Pause closes (ev=39)");
        Require(coop.Update(mem) && !coop.HooksPatched() && !coop.GetStats().CoursePausePatched,
                "World Map 2P -> 1P teardown must revert RootTask::calc and CoursePauseMainBegin cleanly");

        // 1P with 2 controllers ALREADY linked -> immediate 2P toggle with ZERO applet launch!
        twoLinked = true;
        const auto instantJoin = coop.ToggleWorldMapCoop(false, runApplet);
        Require(appletCalls == 2 && !instantJoin.LaunchedApplet && instantJoin.Changed &&
                    instantJoin.CoopActiveAfter && coop.WorldMapCoopSelected(),
                "World Map 1P -> 2P with 2 controllers already linked must skip redundant applet");

        // Returning to Title Mode Select clears session WorldMapCoopSelected cleanly!
        coop.NotifyTitleModeSelectVisible();
        Require(!coop.WorldMapCoopSelected() && !coop.Enabled(),
                "NotifyTitleModeSelectVisible must clear WorldMapCoopSelected so Solo Play stays 1P");

        // Settings-enabled 2P -> World Map Pause toggle off must clear Settings & request SyncSettingsOff!
        coop.SetEnabled(true);
        Require(coop.SettingsEnabled() && coop.Enabled(), "Settings-enabled co-op active");
        const auto leaveSettings = coop.ToggleWorldMapCoop(true, runApplet);
        Require(leaveSettings.Changed && !leaveSettings.CoopActiveAfter &&
                    leaveSettings.SyncSettingsOff && !coop.SettingsEnabled() && !coop.Enabled(),
                "Leaving Settings-enabled co-op from World Map Pause must sync coop_enabled=0");
    }

    // 3j. Vertical Menu L-Stick Diagonal Swallowing Filter (ButtonGroup::update 0x0038A5B0):
    //     On TitleMenu and Pause, pressing Down-Right (|StickY| > |StickX|) strips
    //     horizontal stick bits from BOTH SyncedPadP1 AND 1P sead::Controller while
    //     leaving D-pad bits untouched and leaving active unpaused Course untouched!
    {
        constexpr uint32_t kCtrlMgrAddr = 0x14008000U;
        constexpr uint32_t kCtrlArrAddr = 0x14008200U;
        constexpr uint32_t kCtrlAddr    = 0x14008400U;
        mem.MapRange(kCtrlMgrAddr, 0x100U, 0U);
        mem.MapRange(kCtrlArrAddr, 0x10U, 0U);
        mem.MapRange(kCtrlAddr, 0x140U, 0U);
        mem.PutU32(kAddr.ControllerMgrPtr, kCtrlMgrAddr);
        mem.PutU32(kCtrlMgrAddr + Off::kCtrlMgrArrayCountOff, 1U);
        mem.PutU32(kCtrlMgrAddr + Off::kCtrlMgrArrayPtrOff, kCtrlArrAddr);
        mem.PutU32(kCtrlArrAddr, kCtrlAddr);

        // TitleMenu: diagonal Down-Right (sx=+0.30, sy=-0.85) with Right+Down+DpadRight.
        mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(Nsmb2SceneId::TitleMenu));
        mem.PutU32(kAddr.SyncedPadP1Addr + 0x00U, std::bit_cast<uint32_t>(0.30F));
        mem.PutU32(kAddr.SyncedPadP1Addr + 0x04U, std::bit_cast<uint32_t>(-0.85F));
        const uint32_t diagBits = kSeadStickRight | kSeadStickDown | 0x00080000U; // + D-Pad Right
        mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, diagBits);
        mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, diagBits);
        mem.PutU32(kCtrlAddr + Off::kCtrlStickXOff, std::bit_cast<uint32_t>(0.30F));
        mem.PutU32(kCtrlAddr + Off::kCtrlStickYOff, std::bit_cast<uint32_t>(-0.85F));
        mem.PutU32(kCtrlAddr + Off::kCtrlTrigOff, diagBits);
        mem.PutU32(kCtrlAddr + Off::kCtrlHoldOff, diagBits);

        regs[0] = kWipeTopAddr;
        Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc), "TitleMenu diag filter");
        const uint32_t expectVert = kSeadStickDown | 0x00080000U;
        Require(mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) == expectVert &&
                    mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) == expectVert &&
                    mem.GetU32(kCtrlAddr + Off::kCtrlTrigOff) == expectVert &&
                    mem.GetU32(kCtrlAddr + Off::kCtrlHoldOff) == expectVert,
                "TitleMenu |y|>|x| must strip kSeadStickRight while preserving kSeadStickDown and D-Pad");

        // Active unpaused Course: diagonal stick bits must stay 100% untouched!
        mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(Nsmb2SceneId::Course));
        mockP1Paused = false;
        mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, diagBits);
        mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, diagBits);
        mem.PutU32(kCtrlAddr + Off::kCtrlTrigOff, diagBits);
        Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc), "Course no-filter");
        Require(mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) == diagBits &&
                    mem.GetU32(kCtrlAddr + Off::kCtrlTrigOff) == diagBits,
                "Active unpaused Course must never strip diagonal stick bits");

        // Paused Course: diagonal Down-Right MUST filter again for Pause menu navigation!
        mockP1Paused = true;
        Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc), "Paused Course filter");
        Require(mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) == expectVert &&
                    mem.GetU32(kCtrlAddr + Off::kCtrlTrigOff) == expectVert,
                "Paused Course must strip minor-axis stick bit for clean Pause navigation");
        mockP1Paused = false;
    }

    // 3k. Wonder-style Player collision toggle (default Vanilla = 1, Off = 0):
    //     - Default Vanilla leaves all 3 .rodata slots unpatched.
    //     - Off patches all 3 .rodata slots + live spawned players' 4 ActivePhysics callbacks.
    //     - P1 <-> P2 body & attack/carry collisions skip cleanly when mBubbleMask == 0.
    //     - P1 <-> P2 Co-op Bubble popping (mBubbleMask != 0) STILL passes through to origPc!
    //     - Player vs Enemy collisions ALWAYS pass through to origPc!
    //     - Restoring Vanilla reverts all 3 .rodata slots + live player callbacks cleanly!
    {
        Require(coop.PlayerCollisionEnabled() && !coop.GetStats().PlayerCollisionHookPatched &&
                    mem.GetU32(kAddr.PlayerBodyCollideSlot) == kAddr.PlayerBodyCollideOrigPc &&
                    mem.GetU32(kAddr.PlayerAttackCollideSlot) == kAddr.PlayerAttackCollideOrigPc &&
                    mem.GetU32(kAddr.PlayerBubbleCollideSlot) == kAddr.PlayerBubbleCollideOrigPc,
                "Player collision must default to Vanilla (1) with zero patches applied");

        constexpr uint32_t kP1Obj = 0x14200000U;
        constexpr uint32_t kP2Obj = 0x14210000U;
        constexpr uint32_t kEnemyObj = 0x14220000U;
        constexpr uint32_t kEnemyAp = 0x14220088U;
        mem.MapRange(kP1Obj, 0x4600U, 0U);
        mem.MapRange(kP2Obj, 0x4600U, 0U);
        mem.MapRange(kEnemyObj, 0x100U, 0U);
        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 0U, kP1Obj);
        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 4U, kP2Obj);
        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrBubbleMask, 0U);

        // Initialize live players' 4 ActivePhysics structs with original owners & callbacks.
        for (const uint32_t pObj : {kP1Obj, kP2Obj}) {
            mem.PutU32(pObj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsOwnerOff, pObj);
            mem.PutU32(pObj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff, kAddr.PlayerBodyCollideOrigPc);
            mem.PutU32(pObj + Off::kPlayerAttackActivePhysics0Off + Off::kActivePhysicsOwnerOff, pObj);
            mem.PutU32(pObj + Off::kPlayerAttackActivePhysics0Off + Off::kActivePhysicsCallbackOff, kAddr.PlayerAttackCollideOrigPc);
            mem.PutU32(pObj + Off::kPlayerAttackActivePhysics1Off + Off::kActivePhysicsOwnerOff, pObj);
            mem.PutU32(pObj + Off::kPlayerAttackActivePhysics1Off + Off::kActivePhysicsCallbackOff, kAddr.PlayerAttackCollideOrigPc);
            mem.PutU32(pObj + Off::kPlayerBubbleActivePhysicsOff + Off::kActivePhysicsOwnerOff, pObj);
            mem.PutU32(pObj + Off::kPlayerBubbleActivePhysicsOff + Off::kActivePhysicsCallbackOff, kAddr.PlayerBubbleCollideOrigPc);
        }
        mem.PutU32(kEnemyAp + Off::kActivePhysicsOwnerOff, kEnemyObj);

        // Switch Player collision -> Off (Wonder-style).
        coop.SetPlayerCollisionEnabled(false);
        Require(!coop.PlayerCollisionEnabled() && coop.Update(mem) &&
                    coop.GetStats().PlayerCollisionHookPatched,
                "Setting Player collision = Off must patch PlayerObject collision callbacks");
        Require(mem.GetU32(kAddr.PlayerBodyCollideSlot) == kCoopPlayerBodyCollideHookPc &&
                    mem.GetU32(kAddr.PlayerAttackCollideSlot) == kCoopPlayerAttackCollideHookPc &&
                    mem.GetU32(kAddr.PlayerBubbleCollideSlot) == kCoopPlayerBodyCollideHookPc &&
                    mem.GetU32(kP1Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff) == kCoopPlayerBodyCollideHookPc &&
                    mem.GetU32(kP2Obj + Off::kPlayerAttackActivePhysics0Off + Off::kActivePhysicsCallbackOff) == kCoopPlayerAttackCollideHookPc,
                "Both .rodata templates and live spawned players must receive Wonder collision hooks");

        // P1 body <-> P2 body (unbubbled): suppressed (returns directly to LR!).
        regs[0] = kP1Obj + Off::kPlayerMainActivePhysicsOff;
        regs[1] = kP2Obj + Off::kPlayerMainActivePhysicsOff;
        regs[14] = 0x00435380U;
        Require(coop.ExecuteHook(kCoopPlayerBodyCollideHookPc, st, mem, &nextPc) &&
                    nextPc == 0x00435380U && coop.GetStats().PlayerCollisionsSuppressed == 1U,
                "Wonder mode must suppress P1<->P2 body bump/stomp/push collision cleanly");

        // P1 attack/carry <-> P2 body (unbubbled): suppressed too!
        regs[0] = kP1Obj + Off::kPlayerAttackActivePhysics0Off;
        regs[1] = kP2Obj + Off::kPlayerMainActivePhysicsOff;
        regs[14] = 0x00435390U;
        Require(coop.ExecuteHook(kCoopPlayerAttackCollideHookPc, st, mem, &nextPc) &&
                    nextPc == 0x00435390U && coop.GetStats().PlayerCollisionsSuppressed == 2U,
                "Wonder mode must suppress P1<->P2 carry/attack collision cleanly");

        // P1 <-> Enemy: ALWAYS passes straight through to origPc!
        regs[0] = kP1Obj + Off::kPlayerMainActivePhysicsOff;
        regs[1] = kEnemyAp;
        regs[14] = 0x004353A0U;
        Require(coop.ExecuteHook(kCoopPlayerBodyCollideHookPc, st, mem, &nextPc) &&
                    nextPc == kAddr.PlayerBodyCollideOrigPc,
                "Wonder mode must never suppress Player vs Enemy/Item collisions");

        // P1 <-> P2 when Luigi is in a Co-op Bubble (mBubbleMask bit 1 set): MUST pop bubble!
        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrBubbleMask, 0x00000002U);
        regs[0] = kP1Obj + Off::kPlayerMainActivePhysicsOff;
        regs[1] = kP2Obj + Off::kPlayerBubbleActivePhysicsOff;
        regs[14] = 0x004353B0U;
        Require(coop.ExecuteHook(kCoopPlayerBodyCollideHookPc, st, mem, &nextPc) &&
                    nextPc == kAddr.PlayerBodyCollideOrigPc,
                "Wonder mode must preserve P1<->P2 Co-op Bubble popping when mBubbleMask != 0");

        // P1 <-> P2 when Mario is in a Co-op Bubble (mBubbleMask bit 0 set): MUST pop bubble!
        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrBubbleMask, 0x00000001U);
        Require(coop.ExecuteHook(kCoopPlayerBodyCollideHookPc, st, mem, &nextPc) &&
                    nextPc == kAddr.PlayerBodyCollideOrigPc,
                "Wonder mode must preserve P2 popping P1 Co-op Bubble when mBubbleMask bit 0 set");

        // Toggle back to On (1): reverts all .rodata & live callbacks cleanly!
        coop.SetPlayerCollisionEnabled(true);
        Require(coop.Update(mem) && !coop.GetStats().PlayerCollisionHookPatched &&
                    mem.GetU32(kAddr.PlayerBodyCollideSlot) == kAddr.PlayerBodyCollideOrigPc &&
                    mem.GetU32(kAddr.PlayerAttackCollideSlot) == kAddr.PlayerAttackCollideOrigPc &&
                    mem.GetU32(kAddr.PlayerBubbleCollideSlot) == kAddr.PlayerBubbleCollideOrigPc &&
                    mem.GetU32(kP1Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff) == kAddr.PlayerBodyCollideOrigPc &&
                    mem.GetU32(kP2Obj + Off::kPlayerAttackActivePhysics0Off + Off::kActivePhysicsCallbackOff) == kAddr.PlayerAttackCollideOrigPc,
                "Restoring On (1) must revert all .rodata and live player collision callbacks");

        // 3l. Steady-state CPU / RAM-read audit:
        //     - Once immutable slots are patched and PlayerCollision == On (default),
        //       subsequent Update() calls must perform ZERO guest RAM reads (no repeated
        //       PlayerMgr / ActivePhysics scans or redundant vtable reads!).
        //     - On idle 1P Solo Course frames (ZR=0, ZL=0), OnMidFramePre must skip all
        //       5 SyncedPadP1 reads (<= 2 reads: WipeMgrTopPtr + SceneMgrCurrentId!).
        mem.ResetReadOps();
        Require(!coop.Update(mem) && mem.ReadOps == 0U,
                "Steady-state CoopHooks::Update() in default On collision mode must do 0 guest RAM reads");

        mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(Nsmb2SceneId::Course));
        mockP1Zr = false;
        mockP1Zl = false;
        mockP1Paused = false;
        regs[0] = kWipeTopAddr;
        mem.ResetReadOps();
        Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                    nextPc == kAddr.WipeMgrCalcOrigPc && mem.ReadOps <= 2U,
                "Idle 1P Solo OnMidFramePre in Course must skip SyncedPadP1 reads (<= 2 guest RAM reads)");
    }
}

class RecordingCanvas final : public StarboardCtr::TitleOverlayCanvas {
  public:
    float W = 1920.0F;
    float H = 1080.0F;
    int Rects = 0;
    int Circles = 0;
    int Texts = 0;

    float Width() const noexcept override { return W; }
    float Height() const noexcept override { return H; }
    void FillRect(const StarboardCtr::TitleOverlayRect&, uint32_t, float) override { ++Rects; }
    void StrokeRect(const StarboardCtr::TitleOverlayRect&, uint32_t, float, float) override {}
    void FillCircle(float, float, float, uint32_t) override { ++Circles; }
    void StrokeCircle(float, float, float, uint32_t, float) override {}
    void FillTriangle(float, float, float, float, float, float, uint32_t) override {}
    StarboardCtr::TitleOverlaySize MeasureText(StarboardCtr::TitleOverlayFont, float sz,
                                               std::string_view text) override {
        return {sz * 0.6F * static_cast<float>(text.size()), sz};
    }
    void Text(StarboardCtr::TitleOverlayFont, float, float, float, uint32_t, std::string_view,
              float) override {
        ++Texts;
    }
    void Image(uint32_t, const StarboardCtr::TitleOverlayRect&, float, float, float, float,
               uint32_t) override {}
    void ButtonGlyph(uint32_t, float, float, float, float) override {}
    void ScreenRegion(const StarboardCtr::TitleOverlayScreenRegion&) override {}
};

void Test2pOverlayAndRgba8Decoder() {
    // 1. Verify 2P Star Coin slot geometry matches LowerHudRegion 3 (NSMBUD top-left Row 2) at 1080p!
    const auto g0 = Nsmb2StarCoinSlotsOverlay::ComputeSlotGeometry(0U, 1920.0F, 1080.0F, true);
    const auto g1 = Nsmb2StarCoinSlotsOverlay::ComputeSlotGeometry(1U, 1920.0F, 1080.0F, true);
    const auto g2 = Nsmb2StarCoinSlotsOverlay::ComputeSlotGeometry(2U, 1920.0F, 1080.0F, true);
    Require(g0.CenterX - g0.Diameter * 0.5F >= 38.0F &&
                g0.CenterX < g1.CenterX && g1.CenterX < g2.CenterX &&
                g2.CenterX + g2.Diameter * 0.5F < 280.0F,
            "2P Star Coin slots must align cleanly in NSMBUD top-left Row 2");
    // Region 3 maps 2P lower X=210 (slot 2 center) to: 9.0 + (210 - 90)*0.30 = 45.0.
    // 1080p WideSide=-1 -> 45.0 * 4.5 = 202.5 px.
    Require(std::fabs(g2.CenterX - 202.5F) < 0.1F,
            "2P Star Coin slot 2 must match LowerHudRegion 3 lifted coin center sub-pixel accurately");

    // 2. Verify 2P detection from Probe 1 (BOTH merged quad and 9 individual
    //    per-digit quads as emitted by RecordLowerDrawProbes), per-slot
    //    collection at 2P centers (110/160/210), and 2P Bubble L+R pill drawing!
    Nsmb2StarCoinSlotsOverlay overlay;
    {
        // Real PICA200 2P Score: 9 individual digit quads spanning [100.6..221.0].
        StarboardCtr::TitleOverlayInput in9{};
        in9.LowerHudPresent = true;
        for (uint8_t d = 0U; d < 9U; ++d) {
            const float x0 = 100.6F + static_cast<float>(d) * 13.38F;
            in9.LowerMarks[d] = {Nsmb2StarCoinSlotsOverlay::kProbeScore1P, x0, 171.0F, x0 + 13.38F, 194.9F};
        }
        in9.LowerMarks[9] = {Nsmb2StarCoinSlotsOverlay::kProbeStarCoin, 190.0F, 98.0F, 230.0F, 138.0F};
        in9.LowerMarkCount = 10U;
        (void)overlay.HandleInput(in9);
        Require(overlay.Visible() && overlay.Is2PMode() &&
                    !overlay.Collected()[0] && !overlay.Collected()[1] && overlay.Collected()[2],
                "9 per-digit 2P Score quads ([100.6..221.0]) must activate 2P mode and collect Star Coin #3");

        // Real PICA200 1P Score: 9 individual digit quads spanning [31.7..165.4].
        StarboardCtr::TitleOverlayInput in1p{};
        in1p.LowerHudPresent = true;
        for (uint8_t d = 0U; d < 9U; ++d) {
            const float x0 = 31.7F + static_cast<float>(d) * 14.85F;
            in1p.LowerMarks[d] = {Nsmb2StarCoinSlotsOverlay::kProbeScore1P, x0, 169.0F, x0 + 14.85F, 195.6F};
        }
        in1p.LowerMarkCount = 9U;
        (void)overlay.HandleInput(in1p);
        Require(overlay.Visible() && !overlay.Is2PMode(),
                "9 per-digit 1P Score quads ([31.7..165.4]) must stay in 1P mode (no 2P Bubble pill)");
    }

    StarboardCtr::TitleOverlayInput in{};
    in.LowerHudPresent = true;
    in.LowerMarks[0] = {Nsmb2StarCoinSlotsOverlay::kProbeScore1P, 98.0F, 171.2F, 222.0F, 194.8F};
    in.LowerMarks[1] = {Nsmb2StarCoinSlotsOverlay::kProbeStarCoin, 190.0F, 98.0F, 230.0F, 138.0F};
    in.LowerMarkCount = 2U;
    (void)overlay.HandleInput(in);
    Require(overlay.Visible() && overlay.Is2PMode() &&
                !overlay.Collected()[0] && !overlay.Collected()[1] && overlay.Collected()[2],
            "2P Score probe must activate 2P mode and mark 2P Star Coin #3 (cx=210) collected");
    {
        RecordingCanvas canvas;
        overlay.Draw(canvas, 0.0);
        Require(canvas.Rects >= 2 && canvas.Texts >= 1 && canvas.Circles >= 3,
                "2P overlay must draw 2 uncollected Star Coin slots plus L+R Bubble pill");
    }

    // Even when all 3 Star Coins are collected in 2P, Bubble L+R pill stays visible.
    in.LowerMarks[2] = {Nsmb2StarCoinSlotsOverlay::kProbeStarCoin, 90.0F, 98.0F, 130.0F, 138.0F};
    in.LowerMarks[3] = {Nsmb2StarCoinSlotsOverlay::kProbeStarCoin, 140.0F, 98.0F, 180.0F, 138.0F};
    in.LowerMarkCount = 4U;
    (void)overlay.HandleInput(in);
    Require(overlay.Visible() && overlay.Is2PMode(),
            "2P overlay must remain visible for the L+R Bubble pill after all 3 Star Coins");

    // 3. Verify CLIM RGBA8 (format 9, A/B/G/R Morton) decoder for BubbleIcon.arc.
    std::vector<uint8_t> clim(64U * 4U + 0x28U, 0U);
    // Morton pixel (0,0) -> outY = 7, outX = 0: A=220, B=255, G=240, R=180.
    clim[0] = 220U;
    clim[1] = 255U;
    clim[2] = 240U;
    clim[3] = 180U;
    const size_t f = 64U * 4U;
    std::memcpy(clim.data() + f, "CLIM", 4U);
    clim[f + 4U] = 0xFFU;
    clim[f + 5U] = 0xFEU;
    std::memcpy(clim.data() + f + 0x14U, "imag", 4U);
    clim[f + 0x1CU] = 8U;
    clim[f + 0x1EU] = 8U;
    clim[f + 0x20U] = 9U; // RGBA8
    const auto decoded = DecodeNsmb2ClimRgba8(clim);
    Require(decoded.has_value() && decoded->Width == 8U && decoded->Height == 8U &&
                decoded->Rgba8[(7U * 8U + 0U) * 4U + 0U] == 180U &&
                decoded->Rgba8[(7U * 8U + 0U) * 4U + 1U] == 240U &&
                decoded->Rgba8[(7U * 8U + 0U) * 4U + 2U] == 255U &&
                decoded->Rgba8[(7U * 8U + 0U) * 4U + 3U] == 220U,
            "DecodeNsmb2ClimRgba8 must decode Morton A/B/G/R to top-down R/G/B/A");
    overlay.Shutdown();
}

void TestAllTenBuildsCoopHooksEndToEnd() {
    using Off = Nsmb2CoopOffsets;

    for (const auto& build : kNsmb2CoopBuilds) {
        const auto& a = build.Addresses;
        FakeGuestMemory mem;
        mem.WritableDataStart = build.Segments.DataAddress;
        PopulateCoopBuildSignatures(mem, build);

        constexpr uint32_t kNetMgrAddr      = 0x14001000U;
        constexpr uint32_t kErrMgrAddr      = 0x14001200U;
        constexpr uint32_t kFlagMgrAddr     = 0x14001400U;
        constexpr uint32_t kNetDataAddr     = 0x14001600U;
        constexpr uint32_t kPlayerMgrAddr   = 0x14001A00U;
        constexpr uint32_t kWipeTopAddr     = 0x14001C00U;
        constexpr uint32_t kTitleSceneAddr  = 0x14002000U;
        constexpr uint32_t kTitleSceneVtbl  = 0x14002100U;
        constexpr uint32_t kChangeStateFn   = 0x00483C00U;
        constexpr uint32_t kModeCtrlAddr    = 0x14002400U;
        constexpr uint32_t kModeCtrlVtbl    = 0x14002500U;
        constexpr uint32_t kModeTickFn      = 0x0038EE00U;
        constexpr uint32_t kP1Obj           = 0x14010000U;
        constexpr uint32_t kP2Obj           = 0x14020000U;

        mem.MapRange(kNetMgrAddr, 0x80U, 0U);
        mem.MapRange(kErrMgrAddr, 0x80U, 0U);
        mem.MapRange(kFlagMgrAddr, 0x40U, 0U);
        mem.MapRange(kNetDataAddr, 0x1C0U, 0U);
        mem.MapRange(kPlayerMgrAddr, 0x80U, 0U);
        mem.MapRange(kWipeTopAddr, 0x40U, 0U);
        mem.MapRange(kTitleSceneAddr, 0x80U, 0U);
        mem.MapRange(kTitleSceneVtbl, 0x80U, 0U);
        mem.MapRange(kModeCtrlAddr, 0x40U, 0U);
        mem.MapRange(kModeCtrlVtbl, 0x80U, 0U);
        mem.MapRange(kP1Obj, 0x4600U, 0U);
        mem.MapRange(kP2Obj, 0x4600U, 0U);
        mem.MapRange(a.SceneMgrStateAddr, 0x20U, 0U);
        mem.MapRange(a.SyncedPadP1Addr, 40U, 0U);

        mem.PutU32(a.NetGameMgrPtr, kNetMgrAddr);
        mem.PutU32(a.NetGameErrMgrPtr, kErrMgrAddr);
        mem.PutU32(a.NetGameFlagMgrPtr, kFlagMgrAddr);
        mem.PutU32(a.NetGameDataPtr, kNetDataAddr);
        mem.PutU32(a.PlayerMgrPtr, kPlayerMgrAddr);
        mem.PutU32(a.WipeMgrTopPtr, kWipeTopAddr);
        mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(Nsmb2SceneId::TitleMenu));

        mem.PutU32(kTitleSceneAddr, kTitleSceneVtbl);
        mem.PutU32(kTitleSceneAddr + 0x40U, kModeCtrlAddr);
        mem.PutU32(kTitleSceneVtbl + 0x48U, kChangeStateFn);
        mem.PutU32(kModeCtrlAddr, kModeCtrlVtbl);
        mem.PutU32(kModeCtrlVtbl + 0x38U, kModeTickFn);

        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 0U, kP1Obj);
        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 4U, kP2Obj);
        mem.PutU32(kP1Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsOwnerOff, kP1Obj);
        mem.PutU32(kP1Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff,
                   a.PlayerBodyCollideOrigPc);
        mem.PutU32(kP2Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsOwnerOff, kP2Obj);
        mem.PutU32(kP2Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff,
                   a.PlayerBodyCollideOrigPc);

        StarboardCtr::CoopPortInput mockP2{};
        mockP2.Joined = true;
        mockP2.Connected = true;
        mockP2.GuestButtons = (1U << 0U);
        uint32_t mockCtrlCount = 2U;

        Nsmb2CoopHooks coop;
        coop.SetEnabled(true);
        coop.SetPlayerCollisionEnabled(false);
        coop.SetPort1Source([](void* ctx) noexcept {
            return *static_cast<StarboardCtr::CoopPortInput*>(ctx);
        }, &mockP2);
        coop.SetTwoControllersLinkedSource([](void*) noexcept { return true; }, nullptr);
        coop.SetConnectedControllerCountSource([](void* ctx) noexcept {
            return *static_cast<uint32_t*>(ctx);
        }, &mockCtrlCount);

        Require(coop.Update(mem), "Regional CoopHooks::Update must report initial match and patch");
        Require(coop.Support() == Nsmb2CoopHooks::BuildSupport::Supported &&
                    coop.Region() == build.Region && coop.Build() == &build &&
                    coop.HooksPatched() && coop.GetStats().TitleMatchPatched &&
                    coop.GetStats().TitleModePatched &&
                    coop.GetStats().CoursePausePatched &&
                    coop.GetStats().PlayerCollisionHookPatched,
                "All 10 worldwide builds must patch RootTask, WipeMgr, TitleMatch, TitleMode, CoursePause, and Collision slots");
        Require(mem.GetU32(a.RootTaskCalcVtableSlot) == kCoopMainLoopPreHookPc &&
                    mem.GetU32(a.WipeMgrCalcVtableSlot) == kCoopMidFramePreHookPc &&
                    mem.GetU32(a.TitleMatchBeginSlot) == kCoopTitleMatchBeginPc &&
                    mem.GetU32(a.TitleMatchExecSlot) == kCoopTitleMatchExecPc &&
                    mem.GetU32(a.TitleModeExecSlot) == kCoopTitleModeExecPc &&
                    mem.GetU32(a.PlayerBodyCollideSlot) == kCoopPlayerBodyCollideHookPc &&
                    mem.GetU32(a.PlayerAttackCollideSlot) == kCoopPlayerAttackCollideHookPc &&
                    mem.GetU32(a.PlayerBubbleCollideSlot) == kCoopPlayerBodyCollideHookPc &&
                    mem.GetU32(a.CoursePauseMainBeginSlot) == kCoopCoursePauseMainBeginPc &&
                    mem.GetU32(kP1Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff) ==
                        kCoopPlayerBodyCollideHookPc,
                "Every regional .rodata slot and live player callback must hold its exact synthetic PC");

        // 1. Hook 1 (RootTask::calc): 0 -> 50 and branch to regional RootTaskCalcOrigPc.
        uint32_t regs[16]{};
        StarboardCtr::TitleCheatGuestState st{regs};
        uint32_t nextPc = 0U;
        regs[14] = 0x00137900U;
        Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                    nextPc == a.RootTaskCalcOrigPc &&
                    mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive,
                "RootTask hook must activate co-op (0->50) and branch to regional RootTaskCalcOrigPc");

        // 2. Hook 2 (WipeMgr::calc): GuestCallChain invokes regional NetGameDataPackLocalPc and
        //    returns to regional WipeMgrCalcOrigPc.
        regs[0] = kWipeTopAddr;
        regs[14] = 0x00255600U;
        Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                    nextPc == a.NetGameDataPackLocalPc &&
                    regs[0] == kNetDataAddr && regs[14] == kCoopPackPacketPostPc,
                "WipeMgr hook must invoke regional NetGameDataPackLocalPc");
        Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc) &&
                    nextPc == a.WipeMgrCalcOrigPc,
                "PackPacket post-hook must branch to regional WipeMgrCalcOrigPc");

        // 3. Solo 2-controller picker hook: invokes regional TitleModeIsFinishedPc and
        //    transitions to regional TitleFileSelectStateAddr after confirm!
        regs[0] = kTitleSceneAddr;
        regs[14] = 0x0024B100U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == kModeTickFn && regs[14] == kCoopTitleModeTickDonePc,
                "TitleMode hook must invoke controller tick");
        regs[0] = 5U; // Solo Play
        Require(coop.ExecuteHook(kCoopTitleModeTickDonePc, st, mem, &nextPc) &&
                    nextPc == a.TitleModeIsFinishedPc && regs[14] == kCoopTitleModeFinishPc,
                "TitleModeTickDone must call regional TitleModeIsFinishedPc");
        regs[0] = 1U; // finished
        Require(coop.ExecuteHook(kCoopTitleModeFinishPc, st, mem, &nextPc) &&
                    nextPc == 0x0024B100U &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Requested,
                "Solo selection with 2+ controllers must request 1P picker on every region");
        coop.CompleteSoloPairing(true);
        regs[0] = kTitleSceneAddr;
        regs[14] = 0x0024B100U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == kChangeStateFn && regs[1] == a.TitleFileSelectStateAddr,
                "Confirming Solo picker must transition to regional TitleFileSelectStateAddr");

        // 4. Player collision bypass suppresses P1<->P2, passes P1<->enemy to regional OrigPc.
        regs[0] = kP1Obj + Off::kPlayerMainActivePhysicsOff;
        regs[1] = kP2Obj + Off::kPlayerMainActivePhysicsOff;
        regs[14] = 0x00435500U;
        Require(coop.ExecuteHook(kCoopPlayerBodyCollideHookPc, st, mem, &nextPc) &&
                    nextPc == 0x00435500U && coop.GetStats().PlayerCollisionsSuppressed == 1U,
                "Player collision Off must suppress P1<->P2 bump on every region");

        // 5. Course Pause "Return to Map" hook enables button 8 on normal Main Game stage across all 10 regions!
        constexpr uint32_t kScCourseObj = 0x14030000U;
        constexpr uint32_t kAreaTaskObj = 0x14031000U;
        constexpr uint32_t kCwObj       = 0x14032000U;
        mem.MapRange(kScCourseObj, 0x200U, 0U);
        mem.MapRange(kAreaTaskObj, 0x80U, 0U);
        mem.MapRange(kCwObj, 0x80U, 0U);
        mem.PutU32(a.ScCoursePtr, kScCourseObj);
        mem.PutU32(a.AreaTaskPtr, kAreaTaskObj);
        mem.PutU32(a.CommonWindowAPtr, kCwObj);
        mem.PutU8(kScCourseObj + Off::kScCourseGameMode, 0U);      // Main Game
        mem.PutU8(kAreaTaskObj + Off::kAreaTaskToadHouseFlag, 0U); // Normal course
        regs[0] = 0x14033000U; // CoursePauseMenu*
        regs[14] = 0x0036A000U;
        Require(coop.ExecuteHook(kCoopCoursePauseMainBeginPc, st, mem, &nextPc) &&
                    nextPc == a.CoursePauseMainBeginOrigPc &&
                    regs[14] == kCoopCoursePauseMainBeginPostPc,
                "CoursePause hook must invoke regional CoursePauseMainBeginOrigPc on every region");
        Require(coop.ExecuteHook(kCoopCoursePauseMainBeginPostPc, st, mem, &nextPc) &&
                    nextPc == a.CommonWindowSetBtnDisabledPc &&
                    regs[0] == kCwObj && regs[1] == Off::kCommonWindowBtnReturnToMap &&
                    regs[2] == 0U && regs[14] == kCoopCoursePauseMainBeginDonePc,
                "CoursePause post-hook must invoke regional CommonWindowA::setButtonDisabled(cw, 8, 0)");
        Require(coop.ExecuteHook(kCoopCoursePauseMainBeginDonePc, st, mem, &nextPc) &&
                    nextPc == 0x0036A000U && coop.GetStats().CoopReturnToMapEnabled == 1U,
                "CoursePause done-hook must restore caller LR and count enabled Return to Map");

        coop.SetPlayerCollisionEnabled(true);
        Require(coop.Update(mem) && !coop.GetStats().PlayerCollisionHookPatched &&
                    mem.GetU32(a.PlayerBodyCollideSlot) == a.PlayerBodyCollideOrigPc &&
                    mem.GetU32(kP1Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff) ==
                        a.PlayerBodyCollideOrigPc,
                "Restoring PlayerCollision On must cleanly revert .rodata and live callbacks on every region");
    }
}

void TestCoopUxFixesReserveReturnToMapAndP2Pause() {
    using Off = Nsmb2CoopOffsets;
    const auto& build = kNsmb2CoopBuilds[0]; // Europe v0
    const auto& a = build.Addresses;

    FakeGuestMemory mem;
    mem.WritableDataStart = build.Segments.DataAddress;
    PopulateCoopBuildSignatures(mem, build);

    constexpr uint32_t kNetMgrAddr   = 0x14001000U;
    constexpr uint32_t kErrMgrAddr   = 0x14001200U;
    constexpr uint32_t kFlagMgrAddr  = 0x14001400U;
    constexpr uint32_t kNetDataAddr  = 0x14001600U;
    constexpr uint32_t kGameInfoAddr = 0x14001800U;
    constexpr uint32_t kScCourseAddr = 0x14001A00U;
    constexpr uint32_t kStockIcon    = 0x14002000U;
    constexpr uint32_t kAreaTaskAddr = 0x14002800U;
    constexpr uint32_t kCwAddr       = 0x14002A00U;
    constexpr uint32_t kWipeTopAddr  = 0x14002C00U;
    constexpr uint32_t kWmMgrAddr    = 0x14002E00U;

    mem.MapRange(kNetMgrAddr, 0x80U, 0U);
    mem.MapRange(kErrMgrAddr, 0x80U, 0U);
    mem.MapRange(kFlagMgrAddr, 0x40U, 0U);
    mem.MapRange(kNetDataAddr, 0x1C0U, 0U);
    mem.MapRange(kGameInfoAddr, 0xC0U, 0U);
    mem.MapRange(kScCourseAddr, 0x200U, 0U);
    mem.MapRange(kStockIcon, 0x700U, 0U);
    mem.MapRange(kAreaTaskAddr, 0x80U, 0U);
    mem.MapRange(kCwAddr, 0x80U, 0U);
    mem.MapRange(kWipeTopAddr, 0x40U, 0U);
    mem.MapRange(kWmMgrAddr, 0x40U, 0U);
    mem.MapRange(a.SceneMgrStateAddr, 0x20U, 0U);
    mem.MapRange(a.SyncedPadP1Addr, 40U, 0U);

    mem.PutU32(a.NetGameMgrPtr, kNetMgrAddr);
    mem.PutU32(a.NetGameErrMgrPtr, kErrMgrAddr);
    mem.PutU32(a.NetGameFlagMgrPtr, kFlagMgrAddr);
    mem.PutU32(a.NetGameDataPtr, kNetDataAddr);
    mem.PutU32(a.GameInfoPtr, kGameInfoAddr);
    mem.PutU32(a.ScCoursePtr, kScCourseAddr);
    mem.PutU32(a.StockIconPtr, kStockIcon);
    mem.PutU32(a.AreaTaskPtr, kAreaTaskAddr);
    mem.PutU32(a.CommonWindowAPtr, kCwAddr);
    mem.PutU32(a.WipeMgrTopPtr, kWipeTopAddr);
    mem.PutU32(a.WorldMapMgrPtr, kWmMgrAddr);
    mem.PutU32(kWmMgrAddr + Off::kWorldMapMgrCurrentEvent, Off::kWorldMapEventIdle);

    StarboardCtr::CoopPortInput mockP2{};
    mockP2.Joined = true;
    mockP2.Connected = true;
    bool coursePaused = false;
    bool worldMapOverlayPause = false;
    bool guestPauseMenu = false;

    Nsmb2CoopHooks coop;
    coop.SetEnabled(true);
    coop.SetPort1Source([](void* ctx) noexcept {
        return *static_cast<StarboardCtr::CoopPortInput*>(ctx);
    }, &mockP2);
    coop.SetTwoControllersLinkedSource([](void*) noexcept { return true; }, nullptr);
    coop.SetP1CoursePausedSource([](void* ctx) noexcept {
        return *static_cast<const bool*>(ctx);
    }, &coursePaused);
    coop.SetWorldMapOverlayPauseSource([](void* ctx) noexcept {
        return *static_cast<const bool*>(ctx);
    }, &worldMapOverlayPause);
    coop.SetGuestPauseMenuSource([](void* ctx) noexcept {
        return *static_cast<const bool*>(ctx);
    }, &guestPauseMenu);

    Require(coop.Update(mem) && coop.HooksPatched() && coop.GetStats().CoursePausePatched,
            "UX test setup must match and patch RootTask, WipeMgr, and CoursePauseMainBegin");

    uint32_t regs[16]{};
    StarboardCtr::TitleCheatGuestState st{regs};
    uint32_t nextPc = 0U;
    const auto runFrame = [&](uint32_t p1Hold = 0U, uint32_t p1Trig = 0U) {
        mem.PutU32(a.SyncedPadP1Addr + 0x00U, 0U);
        mem.PutU32(a.SyncedPadP1Addr + 0x04U, 0U);
        mem.PutU32(a.SyncedPadP1Addr + 0x08U, p1Hold);
        mem.PutU32(a.SyncedPadP1Addr + 0x0CU, p1Trig);
        mem.PutU32(a.SyncedPadP1Addr + 0x10U, 0U);
        regs[14] = 0x00137900U;
        Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "MainLoopPre");
        regs[0] = kWipeTopAddr;
        regs[14] = 0x00255600U;
        Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc), "MidFramePre");
        if (nextPc == a.NetGameDataPackLocalPc) {
            Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc), "PackPacketPost");
        }
    };

    // Enter active Co-op on World Map first (0 -> 50).
    mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    mem.PutU8(kGameInfoAddr + Off::kGameInfoReserveP1, Off::kReserveItemNone);
    mem.PutU8(kGameInfoAddr + Off::kGameInfoReserveP2, Off::kReserveItemNone);
    runFrame();
    Require(mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive,
            "Co-op must reach active state 50 on World Map");

    // --- Issue #1: Shared Co-op Reserve Item (Course + StockIcon_00 + World Map + Solo carryover) ---
    mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::Course));
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveP1, Off::kReserveItemNone);
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveP2, Off::kReserveItemNone);
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveMirrorP1, Off::kReserveItemNone);
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveMirrorP2, Off::kReserveItemNone);
    mem.PutU8(kStockIcon + Off::kStockIconNextItem, Off::kReserveItemNone);
    mem.PutU8(kStockIcon + Off::kStockIconChanged, 0U);
    runFrame();

    // 1a. P2 picks up a Fire Flower (1) -> mirrors to P1 + display mirror + refreshes StockIcon_00!
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveP2, 1U);
    runFrame();
    Require(mem.GetU8(kScCourseAddr + Off::kScCourseReserveP1) == 1U &&
                mem.GetU8(kScCourseAddr + Off::kScCourseReserveP2) == 1U &&
                mem.GetU8(kScCourseAddr + Off::kScCourseReserveMirrorP1) == 1U &&
                mem.GetU8(kStockIcon + Off::kStockIconNextItem) == 1U &&
                mem.GetU8(kStockIcon + Off::kStockIconChanged) == 1U,
            "P2 reserve pickup in-course must mirror to P1 and refresh StockIcon_00 HUD");

    // 1b. P1 picks up a Super Leaf (6) -> mirrors to P2 + display mirror!
    mem.PutU8(kStockIcon + Off::kStockIconChanged, 0U);
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveP1, 6U);
    runFrame();
    Require(mem.GetU8(kScCourseAddr + Off::kScCourseReserveP1) == 6U &&
                mem.GetU8(kScCourseAddr + Off::kScCourseReserveP2) == 6U &&
                mem.GetU8(kScCourseAddr + Off::kScCourseReserveMirrorP2) == 6U,
            "P1 reserve pickup in-course must mirror to P2");

    // 1c. P2 deploys reserve item (P2 -> 9) -> clears P1 to 9 without forcing StockIcon mChanged=1!
    mem.PutU8(kStockIcon + Off::kStockIconChanged, 0U);
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveP2, Off::kReserveItemNone);
    runFrame();
    Require(mem.GetU8(kScCourseAddr + Off::kScCourseReserveP1) == Off::kReserveItemNone &&
                mem.GetU8(kScCourseAddr + Off::kScCourseReserveP2) == Off::kReserveItemNone &&
                mem.GetU8(kScCourseAddr + Off::kScCourseReserveMirrorP1) == Off::kReserveItemNone &&
                mem.GetU8(kStockIcon + Off::kStockIconChanged) == 0U,
            "P2 deploying reserve item must clear P1 cleanly and let StockIcon_00 handle empty natively");

    // 1d. Simultaneous deploy + pickup conflict: P1 clears to 9 while P2 changes -> clears both (no dupe)!
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveP1, 0U); // Mushroom
    runFrame();
    Require(mem.GetU8(kScCourseAddr + Off::kScCourseReserveP2) == 0U, "Synced Mushroom");
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveP1, Off::kReserveItemNone);
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveP2, 7U); // Gold Flower same frame
    runFrame();
    Require(mem.GetU8(kScCourseAddr + Off::kScCourseReserveP1) == Off::kReserveItemNone &&
                mem.GetU8(kScCourseAddr + Off::kScCourseReserveP2) == Off::kReserveItemNone,
            "Simultaneous deploy/change must clear both slots to prevent item duplication");

    // 1e. World Map sync promotes P2 reserve item to P1 when P1 is empty!
    mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    mem.PutU8(kGameInfoAddr + Off::kGameInfoReserveP1, Off::kReserveItemNone);
    mem.PutU8(kGameInfoAddr + Off::kGameInfoReserveP2, 7U); // Gold Flower on P2
    runFrame();
    Require(mem.GetU8(kGameInfoAddr + Off::kGameInfoReserveP1) == 7U &&
                mem.GetU8(kGameInfoAddr + Off::kGameInfoReserveP2) == 7U,
            "World Map Co-op sync must promote P2 reserve item to P1 when P1 slot is empty");

    // --- Issue #2: Co-op Course Pause "Return to Map" guardrails ---
    // 2a. Coin Rush (ScCourse + 0x5C == 1) must pass straight through without enabling button 8!
    mem.PutU8(kScCourseAddr + Off::kScCourseGameMode, 1U);
    mem.PutU8(kAreaTaskAddr + Off::kAreaTaskToadHouseFlag, 0U);
    regs[0] = 0x14033000U;
    regs[14] = 0x0036A000U;
    Require(coop.ExecuteHook(kCoopCoursePauseMainBeginPc, st, mem, &nextPc) &&
                nextPc == a.CoursePauseMainBeginOrigPc && regs[14] == 0x0036A000U,
            "CoursePause hook must NOT intercept Coin Rush mode");

    // 2b. Toad House (AreaTask + 0x4D != 0) must pass straight through!
    mem.PutU8(kScCourseAddr + Off::kScCourseGameMode, 0U);
    mem.PutU8(kAreaTaskAddr + Off::kAreaTaskToadHouseFlag, 1U);
    regs[0] = 0x14033000U;
    regs[14] = 0x0036A000U;
    Require(coop.ExecuteHook(kCoopCoursePauseMainBeginPc, st, mem, &nextPc) &&
                nextPc == a.CoursePauseMainBeginOrigPc && regs[14] == 0x0036A000U,
            "CoursePause hook must preserve Toad House Return to Map lock");

    // 2c. Normal Main Game stage enables button 8 via CommonWindowA::setButtonDisabled(cw, 8, 0)!
    mem.PutU8(kAreaTaskAddr + Off::kAreaTaskToadHouseFlag, 0U);
    regs[0] = 0x14033000U;
    regs[14] = 0x0036A000U;
    Require(coop.ExecuteHook(kCoopCoursePauseMainBeginPc, st, mem, &nextPc) &&
                nextPc == a.CoursePauseMainBeginOrigPc &&
                regs[14] == kCoopCoursePauseMainBeginPostPc,
            "Normal Co-op course must chain CoursePauseMainBeginOrigPc");
    Require(coop.ExecuteHook(kCoopCoursePauseMainBeginPostPc, st, mem, &nextPc) &&
                nextPc == a.CommonWindowSetBtnDisabledPc &&
                regs[0] == kCwAddr && regs[1] == Off::kCommonWindowBtnReturnToMap && regs[2] == 0U,
            "Normal Co-op course must re-enable Return to Map button 8");
    Require(coop.ExecuteHook(kCoopCoursePauseMainBeginDonePc, st, mem, &nextPc) &&
                nextPc == 0x0036A000U && coop.GetStats().CoopReturnToMapEnabled == 1U,
            "CoursePause hook must return cleanly to caller LR");

    // --- Issue #3: P2 Pause Menu Navigation (Course Pause + World Map + Sideways Joy-Con) ---
    mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::Course));
    // 3a. P2 holding B (dash) during gameplay when Pause opens must NOT fire spurious B cancel on Pause Frame 1!
    coursePaused = false;
    guestPauseMenu = false;
    mockP2.GuestButtons = (1U << 1U); // B held in gameplay
    mockP2.CirclePadX = 0;
    mockP2.CirclePadY = 0;
    mockP2.Sideways = false;
    runFrame();

    coursePaused = true;
    guestPauseMenu = true;
    runFrame(); // Pause Frame 1 with B still held from gameplay
    Require((mem.GetU32(a.SyncedPadP1Addr + 0x08U) & kSeadBtnB) == 0U &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & kSeadBtnB) == 0U,
            "Buttons P2 already held in gameplay (e.g. dash B) must NOT bleed into Pause Frame 1");

    // 3b. P2 releases B, then presses D-Pad Down -> merges into SyncedPadP1 (navigates to Return to Map)!
    mockP2.GuestButtons = 0U;
    runFrame();
    mockP2.GuestButtons = (1U << 7U); // HID D-Pad Down
    runFrame();
    Require((mem.GetU32(a.SyncedPadP1Addr + 0x08U) & kSeadBtnDown) != 0U &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & kSeadBtnDown) != 0U,
            "P2 D-Pad Down while Course Pause is open must pass through into SyncedPadP1");

    // 3c. P2 diagonal Left Stick (slightly right, strongly down) strips horizontal minor axis!
    mockP2.GuestButtons = (1U << 28U) | (1U << 31U); // Stick Right + Down
    mockP2.CirclePadX = 45;
    mockP2.CirclePadY = -130;
    runFrame();
    Require((mem.GetU32(a.SyncedPadP1Addr + 0x08U) & kSeadStickDown) != 0U &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x08U) & kSeadStickRight) == 0U,
            "P2 Pause stick navigation must strip minor horizontal axis so vertical menus never swallow diagonals");

    // 3d. P2 presses A -> confirms menu option; P2 presses B -> cancels; L+R & Select suppressed while paused!
    const uint64_t bubBefore = coop.GetStats().P2Bubbles;
    const uint64_t resBefore = coop.GetStats().P2ReserveItems;
    mockP2.CirclePadX = 0;
    mockP2.CirclePadY = 0;
    mockP2.GuestButtons = (1U << 0U) | (1U << 2U) | (1U << 8U) | (1U << 9U); // A + Select + L + R
    runFrame();
    Require((mem.GetU32(a.SyncedPadP1Addr + 0x08U) & kSeadBtnA) != 0U &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & kSeadBtnA) != 0U &&
                coop.GetStats().P2Bubbles == bubBefore &&
                coop.GetStats().P2ReserveItems == resBefore,
            "P2 A confirms in Course Pause while Bubble & Reserve Item stay gated while paused");

    // 3e. Sideways single Joy-Con (JoyLeft): Minus (Select) pauses WITHOUT dropping Reserve Item!
    coursePaused = false;
    guestPauseMenu = false;
    mockP2.GuestButtons = 0U;
    mockP2.Sideways = true;
    mockP2.ReserveItemTriggered = false;
    runFrame();
    const uint64_t pausesBeforeSideways = coop.GetStats().P2Pauses;
    const uint64_t resBeforeSideways = coop.GetStats().P2ReserveItems;
    mockP2.GuestButtons = (1U << 2U); // HID Select (Minus on JoyLeft)
    runFrame();
    Require(coop.GetStats().P2Pauses == pausesBeforeSideways + 1U &&
                coop.GetStats().P2ReserveItems == resBeforeSideways &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & kSeadBtnStart) != 0U,
            "Sideways JoyLeft Minus must trigger Pause cleanly without also dropping Reserve Item");

    // 3f. World Map Pause: P2 + opens World Map Pause; while WorldMapOverlayPause is true,
    //     guest SyncedPadP1 is NOT poked (overlay owns P2 input); when native Save/Quit confirm
    //     sub-dialog opens (guestPauseMenu=true, worldMapOverlayPause=false), P2 controls it!
    mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    mockP2.Sideways = false;
    mockP2.GuestButtons = 0U;
    worldMapOverlayPause = false;
    guestPauseMenu = false;
    runFrame();
    const uint64_t wmPausesBefore = coop.GetStats().P2Pauses;
    mockP2.GuestButtons = (1U << 3U); // HID Start (+)
    runFrame();
    Require(coop.GetStats().P2Pauses == wmPausesBefore + 1U &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & kSeadBtnStart) != 0U,
            "P2 + on World Map must open World Map Pause via SyncedPadP1");

    // Overlay open -> P2 D-pad/A/Start stay out of SyncedPadP1!
    worldMapOverlayPause = true;
    guestPauseMenu = true;
    mockP2.GuestButtons = 0U;
    runFrame();
    mockP2.GuestButtons = (1U << 3U) | (1U << 0U);
    runFrame();
    Require(coop.GetStats().P2Pauses == wmPausesBefore + 1U &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & (kSeadBtnStart | kSeadBtnA)) == 0U,
            "While WorldMapPause overlay owns Pause, P2 buttons must not leak into SyncedPadP1");

    // Native World Map confirm dialog -> P2 A passes through cleanly into SyncedPadP1!
    worldMapOverlayPause = false;
    guestPauseMenu = true;
    mockP2.GuestButtons = 0U;
    runFrame();
    mockP2.GuestButtons = (1U << 0U); // A
    runFrame();
    Require((mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & kSeadBtnA) != 0U,
            "During World Map native Save/Quit confirm dialog, P2 A must pass through into SyncedPadP1");

    // 3g. Pure helper CoopPortToOverlayPauseButtons maps D-pad, filtered stick, A, B, and Pause!
    {
        namespace OB = StarboardCtr::TitleOverlayButton;
        StarboardCtr::CoopPortInput p2{};
        p2.Joined = true;
        p2.Connected = true;
        p2.GuestButtons = (1U << 0U) | (1U << 3U); // A + Start
        p2.CirclePadX = 35;
        p2.CirclePadY = -120; // Down dominates over slight Right
        const uint32_t mapped = CoopPortToOverlayPauseButtons(p2);
        Require((mapped & OB::A) != 0U && (mapped & OB::Plus) != 0U &&
                    (mapped & OB::Down) != 0U && (mapped & OB::Right) == 0U,
                "CoopPortToOverlayPauseButtons must map A, Plus, and dominant stick axis cleanly");
        p2.Connected = false;
        Require(CoopPortToOverlayPauseButtons(p2) == 0U,
                "Disconnected P2 port must produce zero overlay pause buttons");
    }

    // 1f. Co-op -> Solo transition carries P2 reserve item over to P1 when P1 is empty!
    mem.PutU8(kGameInfoAddr + Off::kGameInfoReserveP1, Off::kReserveItemNone);
    mem.PutU8(kGameInfoAddr + Off::kGameInfoReserveP2, 4U); // Mini Mushroom on P2
    coop.SetEnabled(false);
    mockP2.Joined = false;
    worldMapOverlayPause = false;
    guestPauseMenu = false;
    runFrame();
    Require(mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateSolo &&
                mem.GetU8(kGameInfoAddr + Off::kGameInfoReserveP1) == 4U,
            "Switching Co-op -> Solo must carry P2's reserve item over to P1");
}

void TestRealRegionalCodeBinsIfConfigured() {
    const char* codeDirEnv = std::getenv("NSMB2_TEST_CODE_DIR");
    if (codeDirEnv == nullptr || codeDirEnv[0] == '\0') {
        return;
    }

    struct RegionalBinSpec {
        Nsmb2BuildRegion Region;
        const char* Filename;
        size_t ExpectedSize;
    };
    constexpr std::array<RegionalBinSpec, 10U> kBinSpecs{{
        {Nsmb2BuildRegion::Europe,           "EUR_code.bin",      5255168U},
        {Nsmb2BuildRegion::NorthAmerica,     "USA_code.bin",      5255168U},
        {Nsmb2BuildRegion::Japan,            "JPN_code.bin",      5255168U},
        {Nsmb2BuildRegion::Korea,            "KOR_code.bin",      5255168U},
        {Nsmb2BuildRegion::Taiwan,           "TWN_code.bin",      5255168U},
        {Nsmb2BuildRegion::EuropeSpecial,    "EUR_GOLD_code.bin", 5263360U},
        {Nsmb2BuildRegion::NorthAmericaGold, "USA_GOLD_code.bin", 5263360U},
        {Nsmb2BuildRegion::JapanGold,        "JPN_GOLD_code.bin", 5263360U},
        {Nsmb2BuildRegion::KoreaGold,        "KOR_GOLD_code.bin", 5263360U},
        {Nsmb2BuildRegion::TaiwanGold,       "TWN_GOLD_code.bin", 5263360U},
    }};

    struct WritableCodeBin {
        std::vector<uint8_t> Data;

        [[nodiscard]] bool IsMapped(uint32_t addr, size_t size) const noexcept {
            if (addr < 0x00100000U || size == 0U) return false;
            const size_t off = static_cast<size_t>(addr - 0x00100000U);
            return off <= Data.size() && size <= (Data.size() - off);
        }
        [[nodiscard]] bool Read32(uint32_t addr, uint32_t* out) const noexcept {
            if (!IsMapped(addr, 4U) || (addr & 3U) != 0U) return false;
            const size_t off = static_cast<size_t>(addr - 0x00100000U);
            if (out != nullptr) {
                *out = StarboardCtr::ReadLe32(Data.data() + off);
            }
            return true;
        }
        [[nodiscard]] bool Write32(uint32_t addr, uint32_t val) noexcept {
            if (!IsMapped(addr, 4U) || (addr & 3U) != 0U) return false;
            const size_t off = static_cast<size_t>(addr - 0x00100000U);
            StarboardCtr::WriteLe32(Data.data() + off, val);
            return true;
        }
        [[nodiscard]] bool WriteHostBytes(uint32_t addr, std::span<const uint8_t> bytes) noexcept {
            if (!IsMapped(addr, bytes.size())) return false;
            const size_t off = static_cast<size_t>(addr - 0x00100000U);
            std::memcpy(Data.data() + off, bytes.data(), bytes.size());
            return true;
        }
    };

    const std::filesystem::path dir(codeDirEnv);
    for (size_t i = 0U; i < kBinSpecs.size(); ++i) {
        const auto& spec = kBinSpecs[i];
        const auto& build = kNsmb2CoopBuilds[i];
        const std::filesystem::path binPath = dir / spec.Filename;
        std::ifstream in(binPath, std::ios::binary);
        Require(in.good(), "NSMB2_TEST_CODE_DIR must provide all 10 worldwide code.bin files");
        if (!in.good()) continue;

        WritableCodeBin bin;
        bin.Data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        Require(bin.Data.size() == spec.ExpectedSize,
                "Real code.bin must match exact Standard (5,255,168) or Gold/Special (5,263,360) size");

        // 100% of 47 signatures (188 words) must match bit-for-bit on the exact build!
        Require(VerifyAllCoopSignaturesForBuild(bin, build),
                "Real code.bin must match 47/47 co-op signatures (188/188 words) bit-for-bit");
        const auto probe = ProbeNsmb2CoopBuild(bin);
        Require(probe.Status == CoopSigProbe::Matched && probe.Build == &build &&
                    probe.Build->Region == spec.Region,
                "ProbeNsmb2CoopBuild must identify exact build on real code.bin");

        // Zero cross-build matches against any of the other 9 builds!
        for (size_t j = 0U; j < kNsmb2CoopBuilds.size(); ++j) {
            if (i == j) continue;
            Require(ProbeCoopSignaturesForBuild(bin, kNsmb2CoopBuilds[j]) == CoopSigProbe::Mismatch,
                    "Real code.bin must mismatch all 9 other worldwide co-op signature tables");
        }

        // Verify all 9 .rodata hook slots match their exact OrigPc bit-for-bit!
        const auto& a = build.Addresses;
        uint32_t slotWord = 0U;
        Require(bin.Read32(a.RootTaskCalcVtableSlot, &slotWord) && slotWord == a.RootTaskCalcOrigPc &&
                    bin.Read32(a.WipeMgrCalcVtableSlot, &slotWord) && slotWord == a.WipeMgrCalcOrigPc &&
                    bin.Read32(a.TitleMatchBeginSlot, &slotWord) && slotWord == a.TitleMatchBeginOrigPc &&
                    bin.Read32(a.TitleMatchExecSlot, &slotWord) && slotWord == a.TitleMatchExecOrigPc &&
                    bin.Read32(a.TitleModeExecSlot, &slotWord) && slotWord == a.TitleModeExecOrigPc &&
                    bin.Read32(a.PlayerBodyCollideSlot, &slotWord) && slotWord == a.PlayerBodyCollideOrigPc &&
                    bin.Read32(a.PlayerAttackCollideSlot, &slotWord) && slotWord == a.PlayerAttackCollideOrigPc &&
                    bin.Read32(a.PlayerBubbleCollideSlot, &slotWord) && slotWord == a.PlayerBubbleCollideOrigPc &&
                    bin.Read32(a.CoursePauseMainBeginSlot, &slotWord) && slotWord == a.CoursePauseMainBeginOrigPc,
                "All 9 .rodata hook slots in real code.bin must match OrigPc bit-for-bit");

        // Patch via Nsmb2CoopHooks::Update, verify savestate re-probe succeeds while patched,
        // and verify disabling reverts every revertible slot cleanly!
        Nsmb2CoopHooks coop;
        coop.SetEnabled(true);
        coop.SetPlayerCollisionEnabled(false);
        Require(coop.Update(bin) && coop.Region() == spec.Region && coop.HooksPatched() &&
                    coop.GetStats().TitleMatchPatched && coop.GetStats().TitleModePatched &&
                    coop.GetStats().CoursePausePatched &&
                    coop.GetStats().PlayerCollisionHookPatched,
                "Nsmb2CoopHooks::Update must patch all hook slots cleanly on real code.bin");
        const auto patchedProbe = ProbeNsmb2CoopBuild(bin);
        Require(patchedProbe.Status == CoopSigProbe::Matched && patchedProbe.Build == &build,
                "Patched real code.bin must still re-verify cleanly after savestate restore");
        coop.SetEnabled(false);
        coop.SetPlayerCollisionEnabled(true);
        (void)coop.Update(bin);
        Require(bin.Read32(a.RootTaskCalcVtableSlot, &slotWord) && slotWord == a.RootTaskCalcOrigPc &&
                    bin.Read32(a.CoursePauseMainBeginSlot, &slotWord) && slotWord == a.CoursePauseMainBeginOrigPc &&
                    bin.Read32(a.PlayerBodyCollideSlot, &slotWord) && slotWord == a.PlayerBodyCollideOrigPc &&
                    bin.Read32(a.PlayerAttackCollideSlot, &slotWord) && slotWord == a.PlayerAttackCollideOrigPc &&
                    bin.Read32(a.PlayerBubbleCollideSlot, &slotWord) && slotWord == a.PlayerBubbleCollideOrigPc,
                "Disabling co-op and collision bypass must restore original real code.bin bytes");
    }
    std::printf("nsmb2_coop_tests: verified 10/10 real worldwide code.bin binaries (47/47 sigs each) via NSMB2_TEST_CODE_DIR\n");
}

} // namespace

namespace StarboardCtr {
uint32_t RegisterTitleOverlayTexture(uint32_t, std::span<const uint8_t>, uint32_t, uint32_t) { return 0U; }
uint32_t RegisterTitleOverlayTextureMove(uint32_t, std::vector<uint8_t>&&, uint32_t, uint32_t) { return 0U; }
void UnregisterTitleOverlayTexture(uint32_t) {}
std::optional<std::vector<uint8_t>> ReadTitleGameFile(std::string_view) { return std::nullopt; }
std::string TitleActiveLanguageCode() { return "en"; }
uint64_t TitleOverlayAssetGeneration() noexcept { return 1ULL; }
std::optional<TitleOverlayPixels> DecodeTitlePicaTexture(
    std::span<const uint8_t>, uint32_t, uint32_t, uint8_t, uint32_t) {
    return std::nullopt;
}
} // namespace StarboardCtr

int main() {
    TestSignaturesAndProbing();
    TestHidTranslationAndStateMachine();
    TestEndToEndCoopHooks();
    TestAllTenBuildsCoopHooksEndToEnd();
    TestCoopUxFixesReserveReturnToMapAndP2Pause();
    TestRealRegionalCodeBinsIfConfigured();
    Test2pOverlayAndRgba8Decoder();

    if (gFailures != 0) {
        std::fprintf(stderr, "nsmb2_coop_tests: %d failure(s)\n", gFailures);
        return 1;
    }
    std::printf("nsmb2_coop_tests: PASS\n");
    return 0;
}
