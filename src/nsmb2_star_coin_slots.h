#pragma once

// NSMBUD-style transparent Star Coin slot overlay for New Super Mario Bros. 2.
//
// NSMB2's PlaySceneInfoMeter_00 bakes its uncollected Star Coin circles into
// an opaque white 320x240 bottom-screen backdrop (tr_PlaySceneInfoBack1P_00),
// so scissor-lifting that backdrop leaves an opaque white box floating over
// 16:9 gameplay skies and transitions. Instead, we extract NSMB2's own
// transparent dashed-ring empty-slot icon (ft_StarCoinNo_00.bclim, 32x32 LA4)
// at runtime from the player's installed Layout/MapSceneTop.arc darc archive
// and draw it via TitleNativeOverlayProvider strictly in uncollected 1P slots
// (detected from LowerDrawProbe marks) so collected Star Coins lifted by
// LowerHudRegion 3 land pixel-exactly in place with zero white box remnant.

#include "starboard_title_hooks.h"
#include "starboard_title_overlay.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace StarboardTitle {

struct Nsmb2DecodedIcon {
    uint32_t Width = 0U;
    uint32_t Height = 0U;
    std::vector<uint8_t> Rgba8;
};

struct Nsmb2StarCoinSlotGeometry {
    float CenterX = 0.0F;
    float CenterY = 0.0F;
    float Diameter = 0.0F;
};

namespace detail {

[[nodiscard]] inline uint16_t ReadLe16(std::span<const uint8_t> data, size_t offset) noexcept {
    return static_cast<uint16_t>(data[offset]) |
           static_cast<uint16_t>(static_cast<uint16_t>(data[offset + 1U]) << 8U);
}

[[nodiscard]] inline uint32_t ReadLe32(std::span<const uint8_t> data, size_t offset) noexcept {
    return static_cast<uint32_t>(data[offset]) |
           (static_cast<uint32_t>(data[offset + 1U]) << 8U) |
           (static_cast<uint32_t>(data[offset + 2U]) << 16U) |
           (static_cast<uint32_t>(data[offset + 3U]) << 24U);
}

[[nodiscard]] constexpr uint32_t NextPow2AtLeast8(uint32_t v) noexcept {
    uint32_t p = 8U;
    while (p < v && p < 1024U) {
        p <<= 1U;
    }
    return p;
}

[[nodiscard]] constexpr uint32_t MortonX8(uint32_t i) noexcept {
    return (i & 1U) | ((i >> 1U) & 2U) | ((i >> 2U) & 4U);
}

[[nodiscard]] constexpr uint32_t MortonY8(uint32_t i) noexcept {
    return ((i >> 1U) & 1U) | ((i >> 2U) & 2U) | ((i >> 3U) & 4U);
}

[[nodiscard]] inline bool Utf16LeMatchesAscii(std::span<const uint8_t> bytes, size_t offset,
                                              std::string_view ascii) noexcept {
    const size_t needed = (ascii.size() + 1U) * 2U;
    if (offset > bytes.size() || bytes.size() - offset < needed) {
        return false;
    }
    for (size_t i = 0U; i < ascii.size(); ++i) {
        const uint16_t ch = ReadLe16(bytes, offset + i * 2U);
        if (ch != static_cast<uint8_t>(ascii[i])) {
            return false;
        }
    }
    return ReadLe16(bytes, offset + ascii.size() * 2U) == 0U;
}

} // namespace detail

// Extracts a named file entry out of an uncompressed 3DS "darc" archive.
[[nodiscard]] inline std::optional<std::span<const uint8_t>> FindNsmb2DarcFile(
    std::span<const uint8_t> archive, std::string_view fileName) noexcept {
    if (archive.size() < 0x1CU || std::memcmp(archive.data(), "darc", 4U) != 0) {
        return std::nullopt;
    }
    if (detail::ReadLe16(archive, 4U) != 0xFEFFU) {
        return std::nullopt;
    }
    const uint32_t tableOffset = detail::ReadLe32(archive, 0x10U);
    const uint32_t tableLength = detail::ReadLe32(archive, 0x14U);
    if (tableOffset > archive.size() || tableLength < 12U ||
        archive.size() - tableOffset < tableLength) {
        return std::nullopt;
    }
    const uint32_t entryCount = detail::ReadLe32(archive, static_cast<size_t>(tableOffset) + 8U);
    if (entryCount == 0U || entryCount > 4096U ||
        static_cast<uint64_t>(entryCount) * 12ULL > tableLength) {
        return std::nullopt;
    }
    const size_t namesOffset = static_cast<size_t>(tableOffset) + static_cast<size_t>(entryCount) * 12U;
    const size_t tableEnd = static_cast<size_t>(tableOffset) + tableLength;
    for (uint32_t i = 0U; i < entryCount; ++i) {
        const size_t rec = static_cast<size_t>(tableOffset) + static_cast<size_t>(i) * 12U;
        const uint32_t nameAndFlags = detail::ReadLe32(archive, rec);
        if ((nameAndFlags & 0x01000000U) != 0U) {
            continue; // directory entry
        }
        const uint32_t nameRel = nameAndFlags & 0x00FFFFFFU;
        if (nameRel > tableEnd - namesOffset) {
            continue;
        }
        if (!detail::Utf16LeMatchesAscii(archive.subspan(0U, tableEnd), namesOffset + nameRel, fileName)) {
            continue;
        }
        const uint32_t dataOff = detail::ReadLe32(archive, rec + 4U);
        const uint32_t dataLen = detail::ReadLe32(archive, rec + 8U);
        if (dataOff > archive.size() || archive.size() - dataOff < dataLen) {
            return std::nullopt;
        }
        return archive.subspan(dataOff, dataLen);
    }
    return std::nullopt;
}

// Decodes a 3DS CLIM (.bclim) LA4 (format 2) icon into top-down RGBA8 pixels.
[[nodiscard]] inline std::optional<Nsmb2DecodedIcon> DecodeNsmb2ClimLa4(
    std::span<const uint8_t> clim) {
    constexpr size_t kFooterSize = 0x28U;
    if (clim.size() < kFooterSize) {
        return std::nullopt;
    }
    const size_t footerOff = clim.size() - kFooterSize;
    if (std::memcmp(clim.data() + footerOff, "CLIM", 4U) != 0 ||
        detail::ReadLe16(clim, footerOff + 4U) != 0xFEFFU ||
        std::memcmp(clim.data() + footerOff + 0x14U, "imag", 4U) != 0) {
        return std::nullopt;
    }
    const uint32_t width = detail::ReadLe16(clim, footerOff + 0x1CU);
    const uint32_t height = detail::ReadLe16(clim, footerOff + 0x1EU);
    const uint32_t format = detail::ReadLe32(clim, footerOff + 0x20U);
    if (width == 0U || height == 0U || width > 128U || height > 128U || format != 2U) {
        return std::nullopt;
    }
    const uint32_t storedW = detail::NextPow2AtLeast8(width);
    const uint32_t storedH = detail::NextPow2AtLeast8(height);
    const size_t storedBytes = static_cast<size_t>(storedW) * storedH;
    if (footerOff < storedBytes) {
        return std::nullopt;
    }
    Nsmb2DecodedIcon out{};
    out.Width = width;
    out.Height = height;
    out.Rgba8.resize(static_cast<size_t>(width) * height * 4U, 0U);
    size_t srcIdx = 0U;
    for (uint32_t tileY = 0U; tileY < storedH; tileY += 8U) {
        for (uint32_t tileX = 0U; tileX < storedW; tileX += 8U) {
            for (uint32_t p = 0U; p < 64U; ++p) {
                const uint8_t b = clim[srcIdx++];
                const uint32_t sx = tileX + detail::MortonX8(p);
                const uint32_t sy = tileY + detail::MortonY8(p);
                if (sx >= width || sy >= height) {
                    continue;
                }
                const uint32_t outY = height - 1U - sy;
                const uint8_t l = static_cast<uint8_t>((b >> 4U) * 17U);
                const uint8_t a = static_cast<uint8_t>((b & 0x0FU) * 17U);
                uint8_t* dst = out.Rgba8.data() + (static_cast<size_t>(outY) * width + sx) * 4U;
                dst[0] = l;
                dst[1] = l;
                dst[2] = l;
                dst[3] = a;
            }
        }
    }
    return out;
}

class Nsmb2StarCoinSlotsOverlay {
  public:
    static constexpr uint8_t kProbeStarCoin = 0U;
    static constexpr uint8_t kProbeScore1P = 1U;
    static constexpr std::array<float, 3> kSlotLowerCentersX = {45.0F, 96.0F, 147.0F};
    static constexpr float kSlotLowerCenterY = 119.0F;
    static constexpr float kSlotLowerDiameter = 40.0F;
    // Matches LowerHudRegion 3 (StarCoin_00 1P) anchor, target, and scale.
    static constexpr float kRegionAnchorX = 172.0F;
    static constexpr float kRegionAnchorY = 99.0F;
    static constexpr float kRegionTargetX = 392.0F;
    static constexpr float kRegionTargetY = 24.0F;
    static constexpr float kRegionScale = 0.30F;

    [[nodiscard]] static constexpr Nsmb2StarCoinSlotGeometry ComputeSlotGeometry(
        size_t slotIndex, float canvasWidth, float canvasHeight) noexcept {
        if (slotIndex >= kSlotLowerCentersX.size() || canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return {};
        }
        const float scale = canvasHeight / 240.0F;
        // WideSide = +1.0 right-anchored 400x240 logical coordinates onto widescreen canvas.
        const float originX = canvasWidth - 400.0F * scale;
        const float ucx = kRegionTargetX + (kSlotLowerCentersX[slotIndex] - kRegionAnchorX) * kRegionScale;
        const float ucy = kRegionTargetY + (kSlotLowerCenterY - kRegionAnchorY) * kRegionScale;
        return {
            originX + ucx * scale,
            ucy * scale,
            kSlotLowerDiameter * kRegionScale * scale,
        };
    }

    StarboardCtr::TitleOverlayInputResult HandleInput(const StarboardCtr::TitleOverlayInput& input) noexcept {
        StarboardCtr::TitleOverlayInputResult res{};
        const bool hudEligible = input.LowerHudPresent && !input.LowerScreenShown &&
                                 !input.HideHud && !input.SettingsMenuOpen &&
                                 !input.DialogVisible && input.UpperFadeAlpha < 0.05F;
        if (!hudEligible) {
            mShowSlots = false;
            mCollected = {false, false, false};
            return res;
        }
        bool score1PSeen = false;
        std::array<bool, 3> collected = {false, false, false};
        for (uint8_t i = 0U; i < input.LowerMarkCount; ++i) {
            const auto& m = input.LowerMarks[i];
            if (m.Probe == kProbeScore1P) {
                if (m.Left >= 26.5F && m.Right <= 170.5F &&
                    m.Top >= 163.5F && m.Bottom <= 202.5F) {
                    score1PSeen = true;
                }
            } else if (m.Probe == kProbeStarCoin) {
                if (m.Left >= 10.0F && m.Right <= 186.0F &&
                    m.Top >= 90.0F && m.Bottom <= 156.0F) {
                    const float cx = (m.Left + m.Right) * 0.5F;
                    for (size_t s = 0U; s < kSlotLowerCentersX.size(); ++s) {
                        if (std::fabs(cx - kSlotLowerCentersX[s]) <= 22.0F) {
                            collected[s] = true;
                        }
                    }
                }
            }
        }
        mShowSlots = score1PSeen;
        mCollected = collected;
        return res;
    }

    [[nodiscard]] bool Visible() const noexcept {
        if (!mShowSlots) {
            return false;
        }
        return !mCollected[0] || !mCollected[1] || !mCollected[2];
    }

    [[nodiscard]] const std::array<bool, 3>& Collected() const noexcept { return mCollected; }

    void Draw(StarboardCtr::TitleOverlayCanvas& canvas, double /*seconds*/) noexcept {
        if (!Visible()) {
            return;
        }
        EnsureSlotTexture();
        const float w = canvas.Width();
        const float h = canvas.Height();
        if (w <= 0.0F || h <= 0.0F) {
            return;
        }
        const float scale = h / 240.0F;
        const uint32_t diskFill = StarboardCtr::PackRgba32(18, 22, 30, 108);
        const uint32_t shadowTint = StarboardCtr::PackRgba32(12, 10, 6, 185);
        const uint32_t ringTint = StarboardCtr::PackRgba32(255, 248, 226, 232);
        const float shadowOffY = std::max(1.0F, scale * 0.35F);

        for (size_t i = 0U; i < kSlotLowerCentersX.size(); ++i) {
            if (mCollected[i]) {
                continue;
            }
            const auto g = ComputeSlotGeometry(i, w, h);
            const float radius = g.Diameter * 0.5F;
            canvas.FillCircle(g.CenterX, g.CenterY, radius * 0.88F, diskFill);
            if (mSlotTexture != 0U) {
                const StarboardCtr::TitleOverlayRect shadowRect{
                    g.CenterX - radius, g.CenterY - radius + shadowOffY, g.Diameter, g.Diameter};
                const StarboardCtr::TitleOverlayRect iconRect{
                    g.CenterX - radius, g.CenterY - radius, g.Diameter, g.Diameter};
                canvas.Image(mSlotTexture, shadowRect, 0.0F, 0.0F, 1.0F, 1.0F, shadowTint);
                canvas.Image(mSlotTexture, iconRect, 0.0F, 0.0F, 1.0F, 1.0F, ringTint);
            } else {
                const float stroke = std::max(1.5F, scale * 0.55F);
                canvas.StrokeCircle(g.CenterX, g.CenterY, radius * 0.84F, ringTint, stroke);
            }
        }
    }

    void Shutdown() noexcept {
        if (mSlotTexture != 0U) {
            StarboardCtr::UnregisterTitleOverlayTexture(mSlotTexture);
            mSlotTexture = 0U;
        }
        mTextureLoaded = false;
        mShowSlots = false;
        mCollected = {false, false, false};
    }

  private:
    void EnsureSlotTexture() noexcept {
        if (mTextureLoaded) {
            return;
        }
        mTextureLoaded = true;
        const auto arc = StarboardCtr::ReadTitleGameFile("Layout/MapSceneTop.arc");
        if (!arc.has_value()) {
            return;
        }
        const auto entry = FindNsmb2DarcFile(*arc, "ft_StarCoinNo_00.bclim");
        if (!entry.has_value()) {
            return;
        }
        auto decoded = DecodeNsmb2ClimLa4(*entry);
        if (!decoded.has_value() || decoded->Rgba8.empty()) {
            return;
        }
        mSlotTexture = StarboardCtr::RegisterTitleOverlayTextureMove(
            mSlotTexture, std::move(decoded->Rgba8), decoded->Width, decoded->Height);
    }

    bool mShowSlots = false;
    std::array<bool, 3> mCollected = {false, false, false};
    bool mTextureLoaded = false;
    uint32_t mSlotTexture = 0U;
};

} // namespace StarboardTitle
