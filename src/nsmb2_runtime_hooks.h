#pragma once

// Runtime guest hooks for New Super Mario Bros. 2 (BIGRED, Nintendo EAD).
//
// 16:9 foreground tilemap culling expansion:
//   NSMB2's BgRenderer::buildLayerMesh (EU 0x001C95F0) expands the 3DS 400px
//   camera view rect ([CourseViewRectPtr] + 0x10..0x1C = {L, T, R, B}) by 8.0
//   native units on left & right (416 units = 26 tiles of 16px), which is ~5.33
//   native units (~9-14px at 1080p) shy of 16:9 (426.67 native units).
//
//   We hook CourseScene::draw (called exclusively via its .rodata vtable slot
//   with zero direct callers across all 5 regional builds) using a pre/post LR
//   sentinel pair:
//     - Pre-hook  (kBgDrawPreHookPc):  temporarily widens [camPtr + 0x10].left
//       by -24.0 and [camPtr + 0x18].right by +24.0 (+2 full tile columns per
//       side; BgRenderer::buildLayerMesh clamps colStart >= 0 and bounds-checks
//       the vertex buffer at 1000 tiles/layer).
//     - Post-hook (kBgDrawPostHookPc): immediately restores the exact original
//       left/right IEEE-754 bits before returning to the caller, so gameplay
//       physics, camera scroll clamps, and actor spawn/despawn logic see the
//       unmodified native 3DS view rect.

#include "nsmb2_build_signatures.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>

namespace StarboardTitle {

class Nsmb2RuntimeHooks {
public:
    static constexpr uint32_t kBgDrawPreHookPc = 0xFFFF0210U;
    static constexpr uint32_t kBgDrawPostHookPc = 0xFFFF0214U;
    static constexpr float kTileCullExtraHalfWidth = 24.0F;
    static constexpr float kMinValidViewWidth = 160.0F;
    static constexpr float kMaxValidViewWidth = 1200.0F;

    struct Stats {
        bool SignatureChecked = false;
        bool SignatureMatches = false;
        bool VtableHookPatched = false;
        Nsmb2BuildRegion Region = Nsmb2BuildRegion::Unknown;
        uint32_t UnreadableChecks = 0U;
        uint32_t TileCullWidenedCalls = 0U;
        uint32_t TileCullRestoredCalls = 0U;
        uint32_t TileCullPassthroughCalls = 0U;
        uint32_t TileCullStaleRestores = 0U;
    };

    [[nodiscard]] const Stats& GetStats() const noexcept { return mStats; }
    [[nodiscard]] const Nsmb2BuildInfo* Build() const noexcept { return mBuild; }

    [[nodiscard]] bool HandlesPc(uint32_t pc) const noexcept {
        return pc == kBgDrawPreHookPc || pc == kBgDrawPostHookPc;
    }

    [[nodiscard]] bool ShouldUpdate() const noexcept {
        return !mStats.SignatureChecked || mStats.SignatureMatches;
    }

    void NoteStateRestored() noexcept {
        mSaved = {};
        mBuild = nullptr;
        mStats.SignatureChecked = false;
        mStats.SignatureMatches = false;
        mStats.VtableHookPatched = false;
        mStats.Region = Nsmb2BuildRegion::Unknown;
    }

    void ResetIdleState() noexcept {
        NoteStateRestored();
    }

    template <typename Memory>
    bool Update(const Memory& memory) noexcept {
        if (mSaved.Active) {
            RestoreSavedViewRect(memory, true);
        }

        const bool wasChecked = mStats.SignatureChecked;
        if (!EnsureSignatureChecked(memory)) {
            return !wasChecked && mStats.SignatureChecked;
        }

        SyncVtableSlot(memory, mBuild->CourseSceneDrawVtableSlot,
                       mBuild->CourseSceneDrawOrigPc, kBgDrawPreHookPc,
                       mStats.VtableHookPatched);
        return !wasChecked && mStats.SignatureChecked;
    }

    template <typename GuestState, typename Memory>
    bool ExecuteHook(uint32_t pc, GuestState& state,
                     const Memory& memory, uint32_t* nextPc) noexcept {
        if (!HandlesPc(pc)) {
            return false;
        }
        if (state.r == nullptr) {
            return false;
        }
        if (mBuild == nullptr && !mStats.SignatureChecked) {
            (void)EnsureSignatureChecked(memory);
        }
        if (mBuild == nullptr) {
            return false;
        }

        if (pc == kBgDrawPostHookPc) {
            return ExecuteBgDrawPostHook(state, memory, nextPc);
        }
        return ExecuteBgDrawPreHook(state, memory, nextPc);
    }

    [[nodiscard]] size_t FormatPerfMetrics(char* out, size_t size) const noexcept {
        if (out == nullptr || size == 0U || !mStats.SignatureChecked) {
            return 0U;
        }
        const int written = std::snprintf(
            out, size,
            "nsmb2_bg_widen=%d calls=%u restored=%u stale=%u",
            mStats.VtableHookPatched ? 1 : 0,
            mStats.TileCullWidenedCalls,
            mStats.TileCullRestoredCalls,
            mStats.TileCullStaleRestores);
        if (written <= 0) {
            return 0U;
        }
        return static_cast<size_t>(written) < size ? static_cast<size_t>(written) : (size - 1U);
    }

private:
    struct SavedViewRect {
        bool Active = false;
        uint32_t CamPtr = 0U;
        uint32_t OrigLeftBits = 0U;
        uint32_t OrigRightBits = 0U;
        uint32_t OrigLr = 0U;
    };

    template <typename Memory>
    bool EnsureSignatureChecked(const Memory& memory) noexcept {
        if (mStats.SignatureChecked) {
            return mStats.SignatureMatches && mBuild != nullptr;
        }
        // Wait until immutable .text/.rodata pages are mapped before locking in.
        uint32_t probe = 0U;
        if (!memory.Read32(kNsmb2KnownBuilds[0].Words[0][0], &probe)) {
            ++mStats.UnreadableChecks;
            return false;
        }
        mStats.SignatureChecked = true;
        mBuild = DetectNsmb2Build(memory);
        mStats.SignatureMatches = (mBuild != nullptr);
        mStats.Region = mBuild != nullptr ? mBuild->Region : Nsmb2BuildRegion::Unknown;
        return mStats.SignatureMatches;
    }

    template <typename Memory>
    static bool WriteHostU32(const Memory& memory, uint32_t addr, uint32_t val) noexcept {
        const std::array<uint8_t, 4U> bytes{
            static_cast<uint8_t>(val & 0xFFU),
            static_cast<uint8_t>((val >> 8U) & 0xFFU),
            static_cast<uint8_t>((val >> 16U) & 0xFFU),
            static_cast<uint8_t>((val >> 24U) & 0xFFU),
        };
        return memory.WriteHostBytes(addr, bytes);
    }

    template <typename Memory>
    static void SyncVtableSlot(const Memory& memory, uint32_t slotAddr,
                               uint32_t origPc, uint32_t hookPc,
                               bool& patchedFlag) noexcept {
        uint32_t current = 0U;
        if (!memory.Read32(slotAddr, &current)) {
            patchedFlag = false;
            return;
        }
        if (current == hookPc) {
            patchedFlag = true;
            return;
        }
        if (current == origPc) {
            patchedFlag = WriteHostU32(memory, slotAddr, hookPc);
            return;
        }
        patchedFlag = false;
    }

    template <typename Memory>
    void RestoreSavedViewRect(const Memory& memory, bool isStale) noexcept {
        if (!mSaved.Active) {
            return;
        }
        if (mSaved.CamPtr != 0U) {
            (void)memory.Write32(mSaved.CamPtr + 0x10U, mSaved.OrigLeftBits);
            (void)memory.Write32(mSaved.CamPtr + 0x18U, mSaved.OrigRightBits);
        }
        mSaved = {};
        if (isStale) {
            ++mStats.TileCullStaleRestores;
        } else {
            ++mStats.TileCullRestoredCalls;
        }
    }

    template <typename GuestState, typename Memory>
    bool ExecuteBgDrawPreHook(GuestState& state, const Memory& memory,
                              uint32_t* nextPc) noexcept {
        const uint32_t origPc = mBuild->CourseSceneDrawOrigPc;
        const auto branchOrig = [&]() noexcept -> bool {
            state.r[15] = origPc;
            if (nextPc != nullptr) {
                *nextPc = origPc;
            }
            return true;
        };

        if (mSaved.Active) {
            RestoreSavedViewRect(memory, true);
        }

        const uint32_t callerLr = state.r[14];
        if (callerLr == kBgDrawPostHookPc || callerLr == kBgDrawPreHookPc) {
            ++mStats.TileCullPassthroughCalls;
            return branchOrig();
        }

        uint32_t camPtr = 0U;
        if (!memory.Read32(mBuild->CourseViewRectPtr, &camPtr) ||
            camPtr < 0x00100000U || (camPtr & 3U) != 0U ||
            !memory.IsMapped(camPtr + 0x10U, 16U)) {
            ++mStats.TileCullPassthroughCalls;
            return branchOrig();
        }

        uint32_t leftBits = 0U;
        uint32_t rightBits = 0U;
        if (!memory.Read32(camPtr + 0x10U, &leftBits) ||
            !memory.Read32(camPtr + 0x18U, &rightBits)) {
            ++mStats.TileCullPassthroughCalls;
            return branchOrig();
        }

        const float left = std::bit_cast<float>(leftBits);
        const float right = std::bit_cast<float>(rightBits);
        const float width = right - left;
        if (!std::isfinite(left) || !std::isfinite(right) ||
            width < kMinValidViewWidth || width > kMaxValidViewWidth) {
            ++mStats.TileCullPassthroughCalls;
            return branchOrig();
        }

        const uint32_t wideLeftBits = std::bit_cast<uint32_t>(left - kTileCullExtraHalfWidth);
        const uint32_t wideRightBits = std::bit_cast<uint32_t>(right + kTileCullExtraHalfWidth);
        if (!memory.Write32(camPtr + 0x10U, wideLeftBits) ||
            !memory.Write32(camPtr + 0x18U, wideRightBits)) {
            (void)memory.Write32(camPtr + 0x10U, leftBits);
            (void)memory.Write32(camPtr + 0x18U, rightBits);
            ++mStats.TileCullPassthroughCalls;
            return branchOrig();
        }

        mSaved.Active = true;
        mSaved.CamPtr = camPtr;
        mSaved.OrigLeftBits = leftBits;
        mSaved.OrigRightBits = rightBits;
        mSaved.OrigLr = callerLr;

        state.r[14] = kBgDrawPostHookPc;
        ++mStats.TileCullWidenedCalls;
        return branchOrig();
    }

    template <typename GuestState, typename Memory>
    bool ExecuteBgDrawPostHook(GuestState& state, const Memory& memory,
                               uint32_t* nextPc) noexcept {
        if (!mSaved.Active) {
            return false;
        }
        const uint32_t origLr = mSaved.OrigLr;
        RestoreSavedViewRect(memory, false);
        state.r[15] = origLr;
        if (nextPc != nullptr) {
            *nextPc = origLr;
        }
        return true;
    }

    const Nsmb2BuildInfo* mBuild = nullptr;
    SavedViewRect mSaved{};
    Stats mStats{};
};

} // namespace StarboardTitle
