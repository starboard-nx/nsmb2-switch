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

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace StarboardTitle {

class Nsmb2RuntimeHooks {
public:
    static constexpr uint32_t kBgDrawPreHookPc = 0xFFFF0210U;
    static constexpr uint32_t kBgDrawPostHookPc = 0xFFFF0214U;
    static constexpr uint32_t kTitleDrawPreHookPc = 0xFFFF0218U;
    static constexpr float kTitleLogoScale = 0.62F;
    static constexpr float kTitleLogoLiftY = 58.0F;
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
    static constexpr size_t kSaveBlobSize = StarboardCtr::ScopedTwoWordHookState::kSerializedSize;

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
    [[nodiscard]] const Nsmb2BuildInfo* Build() const noexcept { return mSignatureLatch.Build(); }
    [[nodiscard]] bool HasActiveSavedCall() const noexcept { return mSaved.Active; }

    [[nodiscard]] bool HandlesPc(uint32_t pc) const noexcept {
        return pc == kBgDrawPreHookPc || pc == kBgDrawPostHookPc ||
               pc == kTitleDrawPreHookPc;
    }

    [[nodiscard]] bool ShouldUpdate() const noexcept {
        return mSignatureLatch.ShouldUpdate();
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
        return mSaved.Serialize(kSaveBlobMagic, kSaveBlobVersion, out, capacity);
    }

    void NoteStateRestoredWithBlob(const uint8_t* data, size_t size) noexcept {
        ResetCachedBuild();
        (void)mSaved.Deserialize(kSaveBlobMagic, kSaveBlobVersion, data, size);
    }

    template <typename Memory>
    bool Update(const Memory& memory) noexcept {
        bool settledNow = false;
        if (!EnsureSignatureChecked(memory, &settledNow)) {
            return settledNow;
        }
        const Nsmb2BuildInfo* build = mSignatureLatch.Build();
        (void)StarboardCtr::PatchVtableSlot(
            memory,
            {build->CourseSceneDrawVtableSlot, build->CourseSceneDrawOrigPc, kBgDrawPreHookPc},
            mStats.VtableHookPatched);
        if (build->TitleMenuDrawVtableSlot != 0U && build->TitleMenuDrawOrigPc != 0U) {
            (void)StarboardCtr::PatchVtableSlot(
                memory,
                {build->TitleMenuDrawVtableSlot, build->TitleMenuDrawOrigPc, kTitleDrawPreHookPc},
                mStats.TitleLogoHookPatched);
        }
        return settledNow;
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
        if (!mSignatureLatch.Checked()) {
            (void)EnsureSignatureChecked(memory);
        }
        if (mSignatureLatch.Build() == nullptr) {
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
    void ResetCachedBuild() noexcept {
        mSignatureLatch.Reset();
        mStats.SignatureChecked = false;
        mStats.SignatureMatches = false;
        mStats.VtableHookPatched = false;
        mStats.TitleLogoHookPatched = false;
        mStats.Region = Nsmb2BuildRegion::Unknown;
        mStats.UnreadableChecks = 0U;
        mLastScaledLogoNwModel = 0U;
    }

    template <typename Memory>
    bool EnsureSignatureChecked(const Memory& memory, bool* settledNow = nullptr) noexcept {
        const bool matched = mSignatureLatch.Probe(memory, kNsmb2KnownBuilds, 0U, settledNow);
        mStats.SignatureChecked = mSignatureLatch.Checked();
        mStats.SignatureMatches = matched;
        mStats.UnreadableChecks = mSignatureLatch.UnreadableChecks();
        mStats.Region = matched ? mSignatureLatch.Build()->Region : Nsmb2BuildRegion::Unknown;
        return matched;
    }

    template <typename Memory>
    void RestoreSavedViewRect(const Memory& memory, bool isStale) noexcept {
        if (!mSaved.Active) {
            return;
        }
        if (mSaved.TargetPtr >= 0x00100000U && (mSaved.TargetPtr & 3U) == 0U) {
            (void)StarboardCtr::RestoreGuestWordIfUnchanged(
                memory, mSaved.TargetPtr + 0x10U,
                mSaved.PatchedWord0, mSaved.OrigWord0, &mStats.TileCullSkippedWrites);
            (void)StarboardCtr::RestoreGuestWordIfUnchanged(
                memory, mSaved.TargetPtr + 0x18U,
                mSaved.PatchedWord1, mSaved.OrigWord1, &mStats.TileCullSkippedWrites);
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
        const Nsmb2BuildInfo* build = mSignatureLatch.Build();
        const uint32_t origPc = build->TitleMenuDrawOrigPc;
        const auto branchOrig = [&]() noexcept -> bool {
            state.r[15] = origPc;
            if (nextPc != nullptr) {
                *nextPc = origPc;
            }
            return true;
        };

        // Smoothly scale title_logo.bcres (OpeningDemoMgr + 0x2650 -> ModelAnim ->
        // nw::gfx::Model at +0x08 -> 3x4 row-major world matrix at +0x4C) to 0.68x
        // and lift +44u from Frame 0 so the 3D Title Logo sits cleanly above both
        // the Title Screen and File Select vertical menus with zero overlap!
        uint32_t demoPtr = 0U;
        uint32_t animPtr = 0U;
        uint32_t nwModel = 0U;
        if (build->OpeningDemoMgrPtr != 0U &&
            memory.Read32(build->OpeningDemoMgrPtr, &demoPtr) &&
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
        const Nsmb2BuildInfo* build = mSignatureLatch.Build();
        const uint32_t origPc = build->CourseSceneDrawOrigPc;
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
        if (!memory.Read32(build->CourseViewRectPtr, &camPtr) ||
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

        mSaved = {true, camPtr, leftBits, rightBits, wideLeftBits, wideRightBits,
                  callerLr, entrySp};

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

    StarboardCtr::BuildSignatureLatch<Nsmb2BuildInfo> mSignatureLatch{};
    uint32_t mLastScaledLogoNwModel = 0U;
    StarboardCtr::ScopedTwoWordHookState mSaved{};
    Stats mStats{};
};

} // namespace StarboardTitle
