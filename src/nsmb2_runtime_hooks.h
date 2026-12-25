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
//       left/right IEEE-754 bits before returning using compare-before-write
//       (never clobbering an in-call view-rect update or reused pointer).
//   Nested calls (sp < EntrySp) pass through untouched, Update()/ResetIdleState()
//   never drop an in-flight sentinel LR, and SaveStateBlob persists active hook
//   state across mid-call savestates.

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
    static constexpr uint32_t kTitleDrawPreHookPc = 0xFFFF0218U;
    static constexpr float kTitleLogoScale = 0.75F;
    static constexpr float kTitleLogoLiftY = 22.0F;
    // Slot 22 (22 * 0x1BC + 0x28 = 0x2650) = Model/Demo/title_logo.bcres.
    static constexpr uint32_t kOpeningDemoTitleLogoOff = 0x2650U;
    static constexpr uint32_t kAnimModelNwModelOff = 0x08U;
    static constexpr uint32_t kNwModelMatrixOff = 0x4CU;
    static constexpr uint32_t kNwModelDirtyFlagsOff = 0x88U;
    static constexpr uint32_t kNwModelDirtyBit = 0x800U;
    static constexpr float kTileCullExtraHalfWidth = 24.0F;
    static constexpr float kMinValidViewWidth = 160.0F;
    static constexpr float kMaxValidViewWidth = 1200.0F;
    static constexpr uint32_t kSaveBlobMagic = 0x4E534D32U; // "NSM2"
    static constexpr uint32_t kSaveBlobVersion = 1U;
    static constexpr size_t kSaveBlobSize = 40U;

    struct Stats {
        bool SignatureChecked = false;
        bool SignatureMatches = false;
        bool VtableHookPatched = false;
        bool TitleLogoHookPatched = false;
        Nsmb2BuildRegion Region = Nsmb2BuildRegion::Unknown;
        uint32_t UnreadableChecks = 0U;
        uint32_t TileCullWidenedCalls = 0U;
        uint32_t TileCullRestoredCalls = 0U;
        uint32_t TileCullPassthroughCalls = 0U;
        uint32_t TileCullStaleRestores = 0U;
        uint32_t TileCullSkippedWrites = 0U;
        uint32_t TitleLogoScaledCalls = 0U;
    };

    [[nodiscard]] const Stats& GetStats() const noexcept { return mStats; }
    [[nodiscard]] const Nsmb2BuildInfo* Build() const noexcept { return mBuild; }
    [[nodiscard]] bool HasActiveSavedCall() const noexcept { return mSaved.Active; }

    [[nodiscard]] bool HandlesPc(uint32_t pc) const noexcept {
        return pc == kBgDrawPreHookPc || pc == kBgDrawPostHookPc ||
               pc == kTitleDrawPreHookPc;
    }

    [[nodiscard]] bool ShouldUpdate() const noexcept {
        return !mStats.SignatureChecked || mStats.SignatureMatches;
    }

    void NoteStateRestored() noexcept {
        mSaved = {};
        ResetCachedBuild();
    }

    void ResetIdleState() noexcept {
        // Never discard an active in-flight sentinel LR in mSaved; let the
        // post-hook restore guest memory and return to OrigLr cleanly.
        ResetCachedBuild();
    }

    [[nodiscard]] size_t SaveStateBlob(uint8_t* out, size_t capacity) const noexcept {
        if (!mSaved.Active || out == nullptr || capacity < kSaveBlobSize) {
            return 0U;
        }
        const std::array<uint32_t, 10U> words{
            kSaveBlobMagic,
            kSaveBlobVersion,
            1U,
            mSaved.CamPtr,
            mSaved.OrigLeftBits,
            mSaved.OrigRightBits,
            mSaved.WidenedLeftBits,
            mSaved.WidenedRightBits,
            mSaved.OrigLr,
            mSaved.EntrySp,
        };
        for (size_t i = 0U; i < words.size(); ++i) {
            WriteLe32(out + i * 4U, words[i]);
        }
        return kSaveBlobSize;
    }

    void NoteStateRestoredWithBlob(const uint8_t* data, size_t size) noexcept {
        mSaved = {};
        ResetCachedBuild();
        if (data == nullptr || size != kSaveBlobSize) {
            return;
        }
        const uint32_t magic = ReadLe32(data + 0U);
        const uint32_t version = ReadLe32(data + 4U);
        const uint32_t active = ReadLe32(data + 8U);
        if (magic != kSaveBlobMagic || version != kSaveBlobVersion || active != 1U) {
            return;
        }
        mSaved.Active = true;
        mSaved.CamPtr = ReadLe32(data + 12U);
        mSaved.OrigLeftBits = ReadLe32(data + 16U);
        mSaved.OrigRightBits = ReadLe32(data + 20U);
        mSaved.WidenedLeftBits = ReadLe32(data + 24U);
        mSaved.WidenedRightBits = ReadLe32(data + 28U);
        mSaved.OrigLr = ReadLe32(data + 32U);
        mSaved.EntrySp = ReadLe32(data + 36U);
    }

    template <typename Memory>
    bool Update(const Memory& memory) noexcept {
        const bool wasChecked = mStats.SignatureChecked;
        if (!EnsureSignatureChecked(memory)) {
            return !wasChecked && mStats.SignatureChecked;
        }

        SyncVtableSlot(memory, mBuild->CourseSceneDrawVtableSlot,
                       mBuild->CourseSceneDrawOrigPc, kBgDrawPreHookPc,
                       mStats.VtableHookPatched);
        if (mBuild->TitleMenuDrawVtableSlot != 0U && mBuild->TitleMenuDrawOrigPc != 0U) {
            SyncVtableSlot(memory, mBuild->TitleMenuDrawVtableSlot,
                           mBuild->TitleMenuDrawOrigPc, kTitleDrawPreHookPc,
                           mStats.TitleLogoHookPatched);
        }
        return !wasChecked && mStats.SignatureChecked;
    }

    template <typename GuestState, typename Memory>
    bool ExecuteHook(uint32_t pc, GuestState& state,
                     const Memory& memory, uint32_t* nextPc) noexcept {
        if (!HandlesPc(pc) || state.r == nullptr) {
            return false;
        }
        // Handle post-hook before build lookup so a mid-call savestate restored
        // via NoteStateRestoredWithBlob unwinds cleanly even before Update() runs.
        if (pc == kBgDrawPostHookPc) {
            return ExecuteBgDrawPostHook(state, memory, nextPc);
        }
        if (mBuild == nullptr && !mStats.SignatureChecked) {
            (void)EnsureSignatureChecked(memory);
        }
        if (mBuild == nullptr) {
            return false;
        }
        if (pc == kTitleDrawPreHookPc) {
            return ExecuteTitleDrawPreHook(state, memory, nextPc);
        }
        return ExecuteBgDrawPreHook(state, memory, nextPc);
    }

    [[nodiscard]] size_t FormatPerfMetrics(char* out, size_t size) const noexcept {
        if (out == nullptr || size == 0U || !mStats.SignatureChecked) {
            return 0U;
        }
        const int written = std::snprintf(
            out, size,
            "nsmb2_bg_widen=%d calls=%u restored=%u stale=%u logo_hook=%d logo_scaled=%u",
            mStats.VtableHookPatched ? 1 : 0,
            mStats.TileCullWidenedCalls,
            mStats.TileCullRestoredCalls,
            mStats.TileCullStaleRestores,
            mStats.TitleLogoHookPatched ? 1 : 0,
            mStats.TitleLogoScaledCalls);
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
        uint32_t WidenedLeftBits = 0U;
        uint32_t WidenedRightBits = 0U;
        uint32_t OrigLr = 0U;
        uint32_t EntrySp = 0U;
    };

    void ResetCachedBuild() noexcept {
        mBuild = nullptr;
        mStats.SignatureChecked = false;
        mStats.SignatureMatches = false;
        mStats.VtableHookPatched = false;
        mStats.TitleLogoHookPatched = false;
        mStats.Region = Nsmb2BuildRegion::Unknown;
        mLastScaledLogoNwModel = 0U;
    }

    static void WriteLe32(uint8_t* dst, uint32_t val) noexcept {
        dst[0] = static_cast<uint8_t>(val & 0xFFU);
        dst[1] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
        dst[2] = static_cast<uint8_t>((val >> 16U) & 0xFFU);
        dst[3] = static_cast<uint8_t>((val >> 24U) & 0xFFU);
    }

    [[nodiscard]] static uint32_t ReadLe32(const uint8_t* src) noexcept {
        return static_cast<uint32_t>(src[0]) |
               (static_cast<uint32_t>(src[1]) << 8U) |
               (static_cast<uint32_t>(src[2]) << 16U) |
               (static_cast<uint32_t>(src[3]) << 24U);
    }

    template <typename Memory>
    bool EnsureSignatureChecked(const Memory& memory) noexcept {
        if (mStats.SignatureChecked) {
            return mStats.SignatureMatches && mBuild != nullptr;
        }
        // Three-way probe (Unreadable vs Mismatch vs Match): require every
        // signature word to be readable and at least one word non-zero before
        // latching SignatureChecked so early unmapped/zeroed pages retry cleanly.
        bool anyNonZero = false;
        for (const auto& [addr, _expected] : kNsmb2KnownBuilds[0].Words) {
            uint32_t word = 0U;
            if (!memory.Read32(addr, &word)) {
                ++mStats.UnreadableChecks;
                return false;
            }
            if (word != 0U) {
                anyNonZero = true;
            }
        }
        if (!anyNonZero) {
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
        std::array<uint8_t, 4U> bytes{};
        WriteLe32(bytes.data(), val);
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
    void RestoreIfUnchanged(const Memory& memory, uint32_t addr,
                            uint32_t expectedWidenedBits, uint32_t origBits) noexcept {
        uint32_t current = 0U;
        if (memory.IsMapped(addr, 4U) && memory.Read32(addr, &current) &&
            current == expectedWidenedBits) {
            (void)memory.Write32(addr, origBits);
        } else {
            ++mStats.TileCullSkippedWrites;
        }
    }

    template <typename Memory>
    void RestoreSavedViewRect(const Memory& memory, bool isStale) noexcept {
        if (!mSaved.Active) {
            return;
        }
        if (mSaved.CamPtr >= 0x00100000U && (mSaved.CamPtr & 3U) == 0U) {
            RestoreIfUnchanged(memory, mSaved.CamPtr + 0x10U,
                               mSaved.WidenedLeftBits, mSaved.OrigLeftBits);
            RestoreIfUnchanged(memory, mSaved.CamPtr + 0x18U,
                               mSaved.WidenedRightBits, mSaved.OrigRightBits);
        }
        mSaved = {};
        if (isStale) {
            ++mStats.TileCullStaleRestores;
        } else {
            ++mStats.TileCullRestoredCalls;
        }
    }

    template <typename GuestState, typename Memory>
    bool ExecuteTitleDrawPreHook(GuestState& state, const Memory& memory,
                                 uint32_t* nextPc) noexcept {
        const uint32_t origPc = mBuild->TitleMenuDrawOrigPc;
        const auto branchOrig = [&]() noexcept -> bool {
            state.r[15] = origPc;
            if (nextPc != nullptr) {
                *nextPc = origPc;
            }
            return true;
        };

        // Smoothly scale title_logo.bcres (OpeningDemoMgr + 0x29E8 -> ModelAnim ->
        // nw::gfx::Model at +0x08 -> 3x4 row-major world matrix at +0x4C) to 0.75x
        // from Frame 0 so the 3D Title Logo sits cleanly above the vertical menu
        // with zero sudden jump during fade-in!
        uint32_t demoPtr = 0U;
        uint32_t animPtr = 0U;
        uint32_t nwModel = 0U;
        if (mBuild->OpeningDemoMgrPtr != 0U &&
            memory.Read32(mBuild->OpeningDemoMgrPtr, &demoPtr) &&
            demoPtr >= 0x00100000U && (demoPtr & 3U) == 0U &&
            memory.Read32(demoPtr + kOpeningDemoTitleLogoOff, &animPtr) &&
            animPtr >= 0x00100000U && (animPtr & 3U) == 0U &&
            memory.Read32(animPtr + kAnimModelNwModelOff, &nwModel) &&
            nwModel >= 0x00100000U && (nwModel & 3U) == 0U &&
            memory.IsMapped(nwModel + kNwModelMatrixOff, 0x40U)) {
            uint32_t m00Bits = 0U;
            uint32_t m11Bits = 0U;
            uint32_t m22Bits = 0U;
            uint32_t tyBits = 0U;
            if (memory.Read32(nwModel + kNwModelMatrixOff + 0x00U, &m00Bits) &&
                memory.Read32(nwModel + kNwModelMatrixOff + 0x14U, &m11Bits) &&
                memory.Read32(nwModel + kNwModelMatrixOff + 0x28U, &m22Bits) &&
                memory.Read32(nwModel + kNwModelMatrixOff + 0x1CU, &tyBits)) {
                const float m00 = std::bit_cast<float>(m00Bits);
                const float m11 = std::bit_cast<float>(m11Bits);
                const float m22 = std::bit_cast<float>(m22Bits);
                const float ty = std::bit_cast<float>(tyBits);
                const bool nearUnitScale =
                    std::isfinite(m00) && std::isfinite(m11) && std::isfinite(m22) &&
                    std::isfinite(ty) &&
                    std::fabs(m00 - 1.0F) <= 0.05F &&
                    std::fabs(m11 - 1.0F) <= 0.05F &&
                    std::fabs(m22 - 1.0F) <= 0.05F;
                if (nearUnitScale) {
                    const uint32_t scBits = std::bit_cast<uint32_t>(kTitleLogoScale);
                    const uint32_t newTyBits = std::bit_cast<uint32_t>(ty + kTitleLogoLiftY);
                    (void)memory.Write32(nwModel + kNwModelMatrixOff + 0x00U, scBits);
                    (void)memory.Write32(nwModel + kNwModelMatrixOff + 0x14U, scBits);
                    (void)memory.Write32(nwModel + kNwModelMatrixOff + 0x28U, scBits);
                    (void)memory.Write32(nwModel + kNwModelMatrixOff + 0x1CU, newTyBits);
                    uint32_t dirty = 0U;
                    if (memory.Read32(nwModel + kNwModelDirtyFlagsOff, &dirty)) {
                        (void)memory.Write32(nwModel + kNwModelDirtyFlagsOff,
                                             dirty | kNwModelDirtyBit);
                    }
                    mLastScaledLogoNwModel = nwModel;
                    ++mStats.TitleLogoScaledCalls;
                }
            }
        }
        return branchOrig();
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

        const uint32_t entrySp = state.r[13];
        if (mSaved.Active) {
            if (entrySp < mSaved.EntrySp) {
                // Nested call while outer frame is still on stack: passthrough
                // without disturbing mSaved, LR, or guest memory.
                ++mStats.TileCullPassthroughCalls;
                return branchOrig();
            }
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
        mSaved.WidenedLeftBits = wideLeftBits;
        mSaved.WidenedRightBits = wideRightBits;
        mSaved.OrigLr = callerLr;
        mSaved.EntrySp = entrySp;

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
    uint32_t mLastScaledLogoNwModel = 0U;
    SavedViewRect mSaved{};
    Stats mStats{};
};

} // namespace StarboardTitle
