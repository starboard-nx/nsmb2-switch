// Lightweight single-screen HUD & World Map overlay renderer and input router
// for New Super Mario Bros. 2.
//
// Zero custom ImGui menus: Title Mode Select, Mario Select, File Select,
// Options, Pause, and Dialogs render NSMB2's REAL 3DS layouts directly!

#include "nsmb2_nsmbud_overlay.h"

#include "nsmb2_star_coin_slots.h"
#include "nsmb2_ui_i18n.h"
#include "starboard_title_hooks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace StarboardTitle {
namespace {

using Canvas = StarboardCtr::TitleOverlayCanvas;
using Rect = StarboardCtr::TitleOverlayRect;
using Font = StarboardCtr::TitleOverlayFont;
namespace B = StarboardCtr::TitleOverlayButton;

[[nodiscard]] constexpr uint32_t Rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255U) noexcept {
    return StarboardCtr::PackRgba32(r, g, b, a);
}

[[nodiscard]] constexpr uint32_t ScaleAlpha(uint32_t col, float factor) noexcept {
    const float clamped = factor < 0.0F ? 0.0F : (factor > 1.0F ? 1.0F : factor);
    const uint8_t a = static_cast<uint8_t>((col >> 24U) & 0xFFU);
    const uint8_t scaled = static_cast<uint8_t>(static_cast<float>(a) * clamped + 0.5F);
    return (col & 0x00FFFFFFU) | (static_cast<uint32_t>(scaled) << 24U);
}

[[nodiscard]] inline float EaseOutQuad(float t) noexcept {
    const float c = std::clamp(t, 0.0F, 1.0F);
    return 1.0F - (1.0F - c) * (1.0F - c);
}

[[nodiscard]] inline float Smoothstep(float edge0, float edge1, float x) noexcept {
    if (edge1 <= edge0) {
        return x >= edge1 ? 1.0F : 0.0F;
    }
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0F, 1.0F);
    return t * t * (3.0F - 2.0F * t);
}

inline constexpr uint32_t kColCoinGold = Rgba(250, 200, 32, 255);
inline constexpr uint32_t kColWhite = Rgba(255, 255, 255, 255);
inline constexpr uint32_t kColShadow = Rgba(16, 12, 8, 132);

// Draws a compact Switch button-cap badge with soft dark circle backing (SM3DL style).
void DrawCompactSwitchBadge(Canvas& canvas, uint32_t buttonBit, float cx, float cy,
                            float glyphSize, float s, float alpha) noexcept {
    const bool wide = (buttonBit == B::ZL || buttonBit == B::ZR ||
                       buttonBit == B::L || buttonBit == B::R);
    if (wide) {
        const float pw = glyphSize * 1.44F;
        const float ph = glyphSize * 0.88F;
        canvas.FillRect({cx - pw * 0.5F, cy - ph * 0.5F + 1.0F * s, pw, ph},
                        ScaleAlpha(Rgba(10, 12, 18, 135), alpha), ph * 0.45F);
        canvas.FillRect({cx - pw * 0.5F, cy - ph * 0.5F, pw, ph},
                        ScaleAlpha(Rgba(18, 22, 32, 208), alpha), ph * 0.45F);
        canvas.StrokeRect({cx - pw * 0.5F, cy - ph * 0.5F, pw, ph},
                          ScaleAlpha(Rgba(248, 240, 210, 210), alpha), ph * 0.45F, std::max(1.0F, 1.1F * s));
    } else {
        const float rad = glyphSize * 0.56F;
        canvas.FillCircle(cx, cy + 1.0F * s, rad, ScaleAlpha(Rgba(10, 12, 18, 135), alpha));
        canvas.FillCircle(cx, cy, rad, ScaleAlpha(Rgba(18, 22, 32, 208), alpha));
        canvas.StrokeCircle(cx, cy, rad, ScaleAlpha(Rgba(248, 240, 210, 210), alpha), std::max(1.0F, 1.1F * s));
    }
    canvas.ButtonGlyph(buttonBit, cx, cy, glyphSize, alpha);
}

// Draws a compact Switch button-cap + label hint pair, returning total width consumed.
float DrawSwitchHintPair(Canvas& canvas, uint32_t buttonBit, std::string_view label,
                         float x, float cy, float glyphSize, float fontSize,
                         uint32_t textCol, float s, float alpha) noexcept {
    const bool wide = (buttonBit == B::ZL || buttonBit == B::ZR ||
                       buttonBit == B::L || buttonBit == B::R);
    const float halfW = wide ? glyphSize * 0.72F : glyphSize * 0.52F;
    canvas.ButtonGlyph(buttonBit, x + halfW, cy, glyphSize, alpha);
    const float textX = x + halfW * 2.0F + 6.0F * s;
    const auto ts = canvas.MeasureText(Font::Text, fontSize, label);
    canvas.Text(Font::Text, fontSize, textX, cy - ts.H * 0.5F, ScaleAlpha(textCol, alpha), label);
    return (textX - x) + ts.W;
}

// Generates a razor-smooth 256x256 4x4 supersampled SDF circular glossy gold
// Reserve Item medallion ring with a 100% transparent interior (alpha == 0
// inside the inner opening so PICA's live P_Item_00 sprite renders cleanly
// at full brightness with zero tint and zero jagged low-res edges!).
uint32_t BuildSupersampledReserveRingTexture(uint32_t existingKey) noexcept {
    constexpr uint32_t kSize = 256U;
    std::vector<uint8_t> rgba(static_cast<size_t>(kSize) * kSize * 4U, 0U);
    constexpr float kHalf = static_cast<float>(kSize) * 0.5F;
    constexpr float kOuterR = 0.875F;
    constexpr float kInnerR = 0.745F;
    constexpr float kRimWidth = kOuterR - kInnerR;
    constexpr float kShadowOffY = 0.032F;
    constexpr float kAa = 0.010F;

    for (uint32_t py = 0U; py < kSize; ++py) {
        for (uint32_t px = 0U; px < kSize; ++px) {
            float accR = 0.0F;
            float accG = 0.0F;
            float accB = 0.0F;
            float accA = 0.0F;

            // 4x4 stratified supersampling per texel for silk-smooth curves at all scales.
            for (int sy = 0; sy < 4; ++sy) {
                const float ny = ((static_cast<float>(py) + (static_cast<float>(sy) + 0.5F) * 0.25F) - kHalf) / kHalf;
                for (int sx = 0; sx < 4; ++sx) {
                    const float nx = ((static_cast<float>(px) + (static_cast<float>(sx) + 0.5F) * 0.25F) - kHalf) / kHalf;
                    const float r = std::hypot(nx, ny);
                    const float rs = std::hypot(nx, ny - kShadowOffY);

                    float sr = 0.0F;
                    float sg = 0.0F;
                    float sb = 0.0F;
                    float sa = 0.0F;

                    // 1. Soft outer drop shadow (strictly outside inner ring opening).
                    const float shOuter = 1.0F - Smoothstep(kOuterR - 0.015F, kOuterR + 0.085F, rs);
                    const float shMask = Smoothstep(kInnerR - 0.010F, kInnerR + 0.025F, r);
                    const float shA = shOuter * shMask * 0.50F;
                    if (shA > 0.001F) {
                        sr = 12.0F / 255.0F;
                        sg = 10.0F / 255.0F;
                        sb = 8.0F / 255.0F;
                        sa = shA;
                    }

                    // 2. Crisp dark-gold outer & inner bevel ring body.
                    const float ringOuter = 1.0F - Smoothstep(kOuterR - kAa, kOuterR + kAa, r);
                    const float ringInner = Smoothstep(kInnerR - kAa, kInnerR + kAa, r);
                    const float ringA = ringOuter * ringInner;
                    if (ringA > 0.001F) {
                        // Radial bevel profile [0 = inner edge .. 1 = outer edge].
                        const float u = std::clamp((r - kInnerR) / kRimWidth, 0.0F, 1.0F);
                        // Vertical light gradient (top bright coin gold, bottom warm amber).
                        const float light = std::clamp(0.55F - 0.45F * ny, 0.0F, 1.0F);
                        // Dome curvature highlight across the ring band.
                        const float dome = 1.0F - (2.0F * u - 1.0F) * (2.0F * u - 1.0F);
                        // Crisp dark outline on outer/inner rim edges.
                        const float borderMask =
                            Smoothstep(0.06F, 0.20F, u) * (1.0F - Smoothstep(0.80F, 0.94F, u));

                        float br = (128.0F + 125.0F * borderMask) / 255.0F;
                        float bg = (74.0F + 132.0F * borderMask) / 255.0F;
                        float bb = (16.0F + 38.0F * borderMask) / 255.0F;

                        // Warm gold gradient + specular sheen across upper arc.
                        const float gloss = dome * (0.28F + 0.52F * light);
                        br = std::min(1.0F, br + gloss * 0.28F);
                        bg = std::min(1.0F, bg + gloss * 0.24F);
                        bb = std::min(1.0F, bb + gloss * 0.42F * light);

                        // Top rim crisp white specular highlight.
                        const float topArc = std::clamp((-ny - 0.15F) / 0.85F, 0.0F, 1.0F);
                        const float spec = topArc * topArc * Smoothstep(0.28F, 0.52F, u) *
                                           (1.0F - Smoothstep(0.52F, 0.76F, u)) * 0.45F;
                        br = std::min(1.0F, br + spec);
                        bg = std::min(1.0F, bg + spec);
                        bb = std::min(1.0F, bb + spec * 0.85F);

                        // Alpha-composite ring over drop shadow (premultiplied).
                        const float outA = ringA + sa * (1.0F - ringA);
                        if (outA > 0.0001F) {
                            sr = (br * ringA + sr * sa * (1.0F - ringA)) / outA;
                            sg = (bg * ringA + sg * sa * (1.0F - ringA)) / outA;
                            sb = (bb * ringA + sb * sa * (1.0F - ringA)) / outA;
                            sa = outA;
                        }
                    }

                    accR += sr * sa;
                    accG += sg * sa;
                    accB += sb * sa;
                    accA += sa;
                }
            }

            const float avgA = accA * (1.0F / 16.0F);
            const size_t idx = (static_cast<size_t>(py) * kSize + px) * 4U;
            if (avgA > 0.0005F) {
                const float invA = 1.0F / accA;
                rgba[idx + 0U] = static_cast<uint8_t>(std::clamp(accR * invA * 255.0F + 0.5F, 0.0F, 255.0F));
                rgba[idx + 1U] = static_cast<uint8_t>(std::clamp(accG * invA * 255.0F + 0.5F, 0.0F, 255.0F));
                rgba[idx + 2U] = static_cast<uint8_t>(std::clamp(accB * invA * 255.0F + 0.5F, 0.0F, 255.0F));
                rgba[idx + 3U] = static_cast<uint8_t>(std::clamp(avgA * 255.0F + 0.5F, 0.0F, 255.0F));
            }
        }
    }
    return StarboardCtr::RegisterTitleOverlayTextureMove(existingKey, std::move(rgba), kSize, kSize);
}

// Generates a 2x2 supersampled SDF companion card matching NSMB2's CommonWindowA
// 3DS Pause panel pixel-for-pixel: soft outer drop shadow, single muted dark
// gray-brown rounded border directly meeting the sunny-yellow 45-degree striped
// interior, subtle inner bevel shade, and 4 bold dark metallic corner screws
// (matching P_YellowBase_00 + W_Fuchi_00 + P_Circle*!).
uint32_t BuildNsmb2YellowBarTexture(uint32_t existingKey) noexcept {
    constexpr uint32_t kW = 512U;
    constexpr uint32_t kH = 92U;
    constexpr float kPadX = 6.0F;
    constexpr float kPadTop = 4.0F;
    constexpr float kPadBot = 8.0F;
    constexpr float kLeft = kPadX;
    constexpr float kRight = static_cast<float>(kW) - kPadX;
    constexpr float kTop = kPadTop;
    constexpr float kBottom = static_cast<float>(kH) - kPadBot;
    constexpr float kHalfW = (kRight - kLeft) * 0.5F;
    constexpr float kHalfH = (kBottom - kTop) * 0.5F;
    constexpr float kCx = (kLeft + kRight) * 0.5F;
    constexpr float kCy = (kTop + kBottom) * 0.5F;
    constexpr float kCornerR = 13.0F;
    constexpr float kOuterRim = 3.6F;
    constexpr float kAa = 0.85F;

    auto sdRoundedBox = [](float px, float py, float cx, float cy,
                           float hx, float hy, float r) noexcept -> float {
        const float qx = std::fabs(px - cx) - (hx - r);
        const float qy = std::fabs(py - cy) - (hy - r);
        const float ox = qx > 0.0F ? qx : 0.0F;
        const float oy = qy > 0.0F ? qy : 0.0F;
        const float inside = std::min(std::max(qx, qy), 0.0F);
        return std::hypot(ox, oy) + inside - r;
    };

    // 4 bold metallic corner rivets matching CommonWindowA's P_CircleLU/RU/LD/RD.
    const std::array<std::pair<float, float>, 4> rivets = {{
        {kLeft + 14.0F, kTop + 13.0F},
        {kRight - 14.0F, kTop + 13.0F},
        {kLeft + 14.0F, kBottom - 13.0F},
        {kRight - 14.0F, kBottom - 13.0F},
    }};
    constexpr float kRivetR = 5.4F;

    std::vector<uint8_t> rgba(static_cast<size_t>(kW) * kH * 4U, 0U);
    for (uint32_t py = 0U; py < kH; ++py) {
        for (uint32_t px = 0U; px < kW; ++px) {
            float accR = 0.0F;
            float accG = 0.0F;
            float accB = 0.0F;
            float accA = 0.0F;
            for (int sy = 0; sy < 2; ++sy) {
                const float fy = static_cast<float>(py) + (static_cast<float>(sy) + 0.5F) * 0.5F;
                for (int sx = 0; sx < 2; ++sx) {
                    const float fx = static_cast<float>(px) + (static_cast<float>(sx) + 0.5F) * 0.5F;
                    const float d = sdRoundedBox(fx, fy, kCx, kCy, kHalfW, kHalfH, kCornerR);
                    const float ds = sdRoundedBox(fx, fy - 2.6F, kCx, kCy, kHalfW + 0.8F, kHalfH + 0.8F, kCornerR + 1.0F);

                    float sr = 0.0F;
                    float sg = 0.0F;
                    float sb = 0.0F;
                    float sa = 0.0F;

                    // 1. Soft dark elevation drop shadow around and below the card.
                    if (ds < 6.0F) {
                        const float shA = (1.0F - Smoothstep(-1.5F, 5.5F, ds)) * 0.44F;
                        sr = 12.0F / 255.0F;
                        sg = 10.0F / 255.0F;
                        sb = 8.0F / 255.0F;
                        sa = shA;
                    }

                    // 2. Card body: single muted dark gray-brown border directly
                    //    meeting NSMB2's diagonal sunny-yellow striped interior.
                    const float cardA = 1.0F - Smoothstep(-kAa, kAa, d);
                    if (cardA > 0.001F) {
                        const float diag = std::fmod(fx + fy + 1024.0F, 15.0F);
                        const float stripe = Smoothstep(6.6F, 7.6F, diag) *
                                             (1.0F - Smoothstep(14.0F, 15.0F, diag));
                        float br = (255.0F - 3.0F * stripe) / 255.0F;
                        float bg = (238.0F - 16.0F * stripe) / 255.0F;
                        float bb = (48.0F - 16.0F * stripe) / 255.0F;

                        // Subtle top inner shade & warm bottom glow (P_FuchiShadow_00 / _01).
                        const float normY = std::clamp((fy - kTop) / (kBottom - kTop), 0.0F, 1.0F);
                        const float topShade = (1.0F - Smoothstep(0.0F, 0.16F, normY)) * 0.06F;
                        const float botGlow = Smoothstep(0.78F, 1.0F, normY) * 0.05F;
                        br = std::clamp(br - topShade + botGlow, 0.0F, 1.0F);
                        bg = std::clamp(bg - topShade + botGlow * 0.9F, 0.0F, 1.0F);
                        bb = std::clamp(bb - topShade * 0.5F + botGlow * 0.4F, 0.0F, 1.0F);

                        // Bold dark metallic corner screws matching CommonWindowA.
                        for (const auto& rv : rivets) {
                            const float rd = std::hypot(fx - rv.first, fy - rv.second);
                            if (rd < kRivetR + 2.2F) {
                                // Subtle warm rim recess beneath the screw head.
                                const float recess = 1.0F - Smoothstep(kRivetR - 0.4F, kRivetR + 1.8F,
                                                                       std::hypot(fx - rv.first, fy - (rv.second + 0.9F)));
                                br = br * (1.0F - recess * 0.18F) + 0.55F * (recess * 0.18F);
                                bg = bg * (1.0F - recess * 0.18F) + 0.44F * (recess * 0.18F);
                                bb = bb * (1.0F - recess * 0.18F) + 0.10F * (recess * 0.18F);

                                // Dark metallic rivet body with crisp outer ring & subtle specular glint.
                                const float rm = 1.0F - Smoothstep(kRivetR - 0.65F, kRivetR + 0.55F, rd);
                                const float innerDisk = 1.0F - Smoothstep(kRivetR - 1.8F, kRivetR - 0.8F, rd);
                                const float glint = 1.0F - Smoothstep(0.6F, 2.8F,
                                                                      std::hypot(fx - (rv.first - 1.5F), fy - (rv.second - 1.5F)));
                                const float rR = (38.0F + 34.0F * innerDisk + 42.0F * glint * innerDisk) / 255.0F;
                                const float rG = (34.0F + 30.0F * innerDisk + 38.0F * glint * innerDisk) / 255.0F;
                                const float rB = (30.0F + 26.0F * innerDisk + 32.0F * glint * innerDisk) / 255.0F;
                                br = br * (1.0F - rm) + rR * rm;
                                bg = bg * (1.0F - rm) + rG * rm;
                                bb = bb * (1.0F - rm) + rB * rm;
                            }
                        }

                        // Subtle inner amber-brown crease directly inside the outer border.
                        const float creaseMask = Smoothstep(-(kOuterRim + 1.4F), -(kOuterRim + 0.2F), d) *
                                                 (1.0F - Smoothstep(-(kOuterRim + 0.3F), -(kOuterRim - 0.5F), d));
                        br = br * (1.0F - creaseMask * 0.35F) + (165.0F / 255.0F) * (creaseMask * 0.35F);
                        bg = bg * (1.0F - creaseMask * 0.35F) + (138.0F / 255.0F) * (creaseMask * 0.35F);
                        bb = bb * (1.0F - creaseMask * 0.35F) + (34.0F / 255.0F) * (creaseMask * 0.35F);

                        // Single muted dark gray-brown rounded border matching CommonWindowA.
                        const float rimMask = Smoothstep(-(kOuterRim + 0.6F), -(kOuterRim - 0.6F), d);
                        br = br * (1.0F - rimMask) + (56.0F / 255.0F) * rimMask;
                        bg = bg * (1.0F - rimMask) + (50.0F / 255.0F) * rimMask;
                        bb = bb * (1.0F - rimMask) + (42.0F / 255.0F) * rimMask;

                        const float outA = cardA + sa * (1.0F - cardA);
                        if (outA > 0.0001F) {
                            sr = (br * cardA + sr * sa * (1.0F - cardA)) / outA;
                            sg = (bg * cardA + sg * sa * (1.0F - cardA)) / outA;
                            sb = (bb * cardA + sb * sa * (1.0F - cardA)) / outA;
                            sa = outA;
                        }
                    }

                    accR += sr * sa;
                    accG += sg * sa;
                    accB += sb * sa;
                    accA += sa;
                }
            }
            const float avgA = accA * 0.25F;
            const size_t idx = (static_cast<size_t>(py) * kW + px) * 4U;
            if (avgA > 0.0005F) {
                const float invA = 1.0F / accA;
                rgba[idx + 0U] = static_cast<uint8_t>(std::clamp(accR * invA * 255.0F + 0.5F, 0.0F, 255.0F));
                rgba[idx + 1U] = static_cast<uint8_t>(std::clamp(accG * invA * 255.0F + 0.5F, 0.0F, 255.0F));
                rgba[idx + 2U] = static_cast<uint8_t>(std::clamp(accB * invA * 255.0F + 0.5F, 0.0F, 255.0F));
                rgba[idx + 3U] = static_cast<uint8_t>(std::clamp(avgA * 255.0F + 0.5F, 0.0F, 255.0F));
            }
        }
    }
    return StarboardCtr::RegisterTitleOverlayTextureMove(existingKey, std::move(rgba), kW, kH);
}

// Applies CTR NW4C CLYT material BlackColor / WhiteColor linear interpolation
// (out = black + (white - black) * in / 255) to decoded RGBA8 pixels so native
// LA8/LA4 3DS UI textures match NSMB2's exact PICA200 TEV combiner output!
void ApplyClytBlackWhiteColors(std::vector<uint8_t>& rgba,
                               uint8_t blkR, uint8_t blkG, uint8_t blkB,
                               uint8_t whtR, uint8_t whtG, uint8_t whtB) noexcept {
    for (size_t i = 0U; i + 3U < rgba.size(); i += 4U) {
        const float r = static_cast<float>(rgba[i + 0U]) * (1.0F / 255.0F);
        const float g = static_cast<float>(rgba[i + 1U]) * (1.0F / 255.0F);
        const float b = static_cast<float>(rgba[i + 2U]) * (1.0F / 255.0F);
        rgba[i + 0U] = static_cast<uint8_t>(std::clamp(
            static_cast<float>(blkR) + (static_cast<float>(whtR) - static_cast<float>(blkR)) * r + 0.5F,
            0.0F, 255.0F));
        rgba[i + 1U] = static_cast<uint8_t>(std::clamp(
            static_cast<float>(blkG) + (static_cast<float>(whtG) - static_cast<float>(blkG)) * g + 0.5F,
            0.0F, 255.0F));
        rgba[i + 2U] = static_cast<uint8_t>(std::clamp(
            static_cast<float>(blkB) + (static_cast<float>(whtB) - static_cast<float>(blkB)) * b + 0.5F,
            0.0F, 255.0F));
    }
}

[[nodiscard]] bool IsCjkLanguage(std::string_view lang) noexcept {
    return lang == "ja" || lang == "ko" || lang == "zh-Hans" || lang == "zh-Hant";
}

// Maps 3DS CLIM (.bclim) format enum to PICA200 texture format (0..13), or 0xFF.
[[nodiscard]] constexpr uint8_t ClimFormatToPicaFormat(uint32_t climFormat) noexcept {
    switch (climFormat) {
    case 0U: return 7U;   // L8
    case 1U: return 8U;   // A8
    case 2U: return 9U;   // LA4
    case 3U: return 5U;   // LA8
    case 4U: return 6U;   // HILO8
    case 5U: return 3U;   // RGB565
    case 6U: return 1U;   // RGB8
    case 7U: return 2U;   // RGB5A1
    case 8U: return 4U;   // RGBA4
    case 9U: return 0U;   // RGBA8
    case 10U: return 12U; // ETC1
    case 11U: return 13U; // ETC1A4
    case 12U:
    case 18U: return 10U; // L4
    case 13U:
    case 19U: return 11U; // A4
    default: return 0xFFU;
    }
}

struct DarcArchiveCache {
    std::string Path;
    std::vector<uint8_t> Bytes;
};

// Decodes a 3DS .bclim texture out of an uncompressed NSMB2 Layout/*.arc darc
// archive via StarboardCtr::DecodeTitlePicaTexture and crops PoT padding.
std::optional<StarboardCtr::TitleOverlayPixels> LoadDarcBclimPixels(
    DarcArchiveCache& cache, std::string_view arcPath, std::string_view imgPath,
    uint32_t maxExtent) noexcept {
    if (cache.Path != arcPath) {
        cache.Path.assign(arcPath);
        cache.Bytes.clear();
        auto raw = StarboardCtr::ReadTitleGameFile(arcPath);
        if (raw.has_value()) {
            cache.Bytes = std::move(*raw);
        }
    }
    if (cache.Bytes.empty()) {
        return std::nullopt;
    }
    std::string_view leafName = imgPath;
    if (const size_t slash = leafName.rfind('/'); slash != std::string_view::npos) {
        leafName.remove_prefix(slash + 1U);
    }
    const auto clim = FindNsmb2DarcFile(cache.Bytes, leafName);
    if (!clim.has_value() || clim->size() < 0x28U) {
        return std::nullopt;
    }
    const size_t footerOff = clim->size() - 0x28U;
    if (std::memcmp(clim->data() + footerOff, "CLIM", 4U) != 0 ||
        detail::ReadLe16(*clim, footerOff + 4U) != 0xFEFFU ||
        std::memcmp(clim->data() + footerOff + 0x14U, "imag", 4U) != 0) {
        return std::nullopt;
    }
    const uint32_t width = detail::ReadLe16(*clim, footerOff + 0x1CU);
    const uint32_t height = detail::ReadLe16(*clim, footerOff + 0x1EU);
    const uint32_t climFormat = detail::ReadLe32(*clim, footerOff + 0x20U);
    const uint8_t picaFormat = ClimFormatToPicaFormat(climFormat);
    if (width == 0U || height == 0U || width > 1024U || height > 1024U || picaFormat > 13U) {
        return std::nullopt;
    }
    const uint32_t storedW = detail::NextPow2AtLeast8(width);
    const uint32_t storedH = detail::NextPow2AtLeast8(height);
    auto decoded = StarboardCtr::DecodeTitlePicaTexture(
        clim->subspan(0U, footerOff), storedW, storedH, picaFormat, maxExtent);
    if (!decoded.has_value() || decoded->Rgba8.empty() ||
        decoded->Width == 0U || decoded->Height == 0U) {
        return std::nullopt;
    }
    const uint32_t outW = std::clamp(
        static_cast<uint32_t>((static_cast<uint64_t>(width) * decoded->Width + storedW / 2U) / storedW),
        1U, decoded->Width);
    const uint32_t outH = std::clamp(
        static_cast<uint32_t>((static_cast<uint64_t>(height) * decoded->Height + storedH / 2U) / storedH),
        1U, decoded->Height);
    if (outW == decoded->Width && outH == decoded->Height) {
        return decoded;
    }
    std::vector<uint8_t> cropped(static_cast<size_t>(outW) * outH * 4U);
    for (uint32_t y = 0U; y < outH; ++y) {
        const uint8_t* src = decoded->Rgba8.data() + static_cast<size_t>(y) * decoded->Width * 4U;
        uint8_t* dst = cropped.data() + static_cast<size_t>(y) * outW * 4U;
        std::memcpy(dst, src, static_cast<size_t>(outW) * 4U);
    }
    StarboardCtr::TitleOverlayPixels out{};
    out.Width = outW;
    out.Height = outH;
    out.Rgba8 = std::move(cropped);
    return out;
}

uint32_t LoadDarcBclimTexture(DarcArchiveCache& cache, uint32_t existingKey,
                              std::string_view arcPath, std::string_view imgPath,
                              uint32_t maxExtent) noexcept {
    auto px = LoadDarcBclimPixels(cache, arcPath, imgPath, maxExtent);
    if (!px.has_value()) {
        return existingKey;
    }
    return StarboardCtr::RegisterTitleOverlayTextureMove(
        existingKey, std::move(px->Rgba8), px->Width, px->Height);
}

} // namespace

StarboardCtr::TitleOverlayInputResult Nsmb2NsmbudOverlay::HandleInput(
    const StarboardCtr::TitleOverlayInput& input,
    const Nsmb2UiGuestSnapshot& snap) noexcept {
    StarboardCtr::TitleOverlayInputResult res{};
    mSnap = snap;
    mCoopToggleRequested = false;
    const bool prevPointerDown = mPrevPointerDown;
    mPrevPointerDown = input.PointerDown;

    // Prevent LowerHudRegion matches from ever triggering on non-course screens
    // (TitleMenu, FileSelect, Option, World Map, OpeningDemo, etc.).
    if (snap.Valid && snap.Scene != Nsmb2SceneId::Course) {
        res.SuppressLowerHud = true;
    }

    // Inspect lower-screen draw probes (<= 4 quads total!).
    bool mario1PSeen = false;
    bool mario2PSeen = false;
    bool worldMapProbeSeen = false;
    std::array<bool, 3> collected1P = {false, false, false};
    std::array<bool, 3> collected2P = {false, false, false};

    for (uint8_t i = 0U; i < input.LowerMarkCount; ++i) {
        const auto& m = input.LowerMarks[i];
        if (m.Probe == kProbeMarioIcon) {
            if (m.Top >= 1.0F && m.Bottom <= 42.0F) {
                if (m.Left >= 210.0F && m.Right <= 252.0F) {
                    mario1PSeen = true;
                } else if (m.Left >= 186.0F && m.Right <= 228.0F) {
                    mario2PSeen = true;
                }
            }
        } else if (m.Probe == kProbeStarCoin) {
            const float cx = (m.Left + m.Right) * 0.5F;
            if (m.Top >= 88.0F && m.Bottom <= 156.0F) {
                if (m.Left >= 10.0F && m.Right <= 186.0F) {
                    for (size_t s = 0U; s < kSlot1PLowerCentersX.size(); ++s) {
                        if (std::fabs(cx - kSlot1PLowerCentersX[s]) <= 22.0F) {
                            collected1P[s] = true;
                        }
                    }
                }
                if (m.Left >= 82.0F && m.Right <= 238.0F) {
                    for (size_t s = 0U; s < kSlot2PLowerCentersX.size(); ++s) {
                        if (std::fabs(cx - kSlot2PLowerCentersX[s]) <= 22.0F) {
                            collected2P[s] = true;
                        }
                    }
                }
            }
        } else if (m.Probe == kProbeWorldMapCoin) {
            if (m.Left >= 182.0F && m.Right <= 218.0F &&
                m.Top >= 206.0F && m.Bottom <= 240.0F) {
                worldMapProbeSeen = true;
            }
        }
    }

    const bool is2P = (snap.Valid && snap.CourseStarCoinsValid)
        ? snap.CourseIs2P
        : (mario2PSeen && !mario1PSeen);
    mIs2PCourse = is2P;
    if (snap.Valid && snap.CourseStarCoinsValid) {
        for (size_t s = 0U; s < 3U; ++s) {
            mCollected[s] = ((snap.CourseStarCoinsMask & static_cast<uint8_t>(1U << s)) != 0U);
        }
    } else {
        mCollected = is2P ? collected2P : collected1P;
    }
    const bool courseActiveSeen = mario1PSeen || mario2PSeen ||
                                  (snap.Valid && snap.CourseStarCoinsValid);

    const bool onWorldMap = (snap.Valid && snap.Scene == Nsmb2SceneId::CourseSelect &&
                             !IsPanelVisible(snap.CommonWindowState)) ||
                            (!snap.Valid && worldMapProbeSeen && !input.LowerHudPresent);
    if (!onWorldMap || input.SettingsMenuOpen || input.Blocked || input.HideHud ||
        input.LowerScreenShown || input.UpperFadeAlpha >= 0.50F) {
        mFullWorldMapOpen = false;
    }

    const uint32_t pressedButtons = input.GuestPadValid ? input.GuestPressed : input.Pressed;
    const uint32_t heldButtons = input.GuestPadValid ? input.GuestHeld : input.Held;

    // Minus (-) toggles the full real 3DS CourseSelect_00 world graph on World Map.
    if (onWorldMap && !input.SettingsMenuOpen && !input.Blocked && !input.LowerScreenShown) {
        if ((pressedButtons & B::Minus) != 0U) {
            mFullWorldMapOpen = !mFullWorldMapOpen;
            res.SwallowButtons |= B::Minus;
            if (mFullWorldMapOpen) {
                const uint8_t curW = (snap.Valid && snap.ActiveSaveSlot < 3U &&
                                      snap.SaveSlots[snap.ActiveSaveSlot].World < 9U)
                    ? snap.SaveSlots[snap.ActiveSaveSlot].World : 0U;
                mWorldMapCursor = curW;
            }
        }
    }

    const Nsmb2OverlayMode nextMode = ClassifyMode(
        input, snap, worldMapProbeSeen, courseActiveSeen, mFullWorldMapOpen);
    if (nextMode != mMode) {
        mPrevHidHud = (mMode == Nsmb2OverlayMode::CoursePauseHideHud) ||
                      (mMode == Nsmb2OverlayMode::CutsceneClean && mCutsceneHidesHud);
        mPrevMode = mMode;
        mMode = nextMode;
        mModeFrames = 0U;
        mModeEnteredAt = input.Seconds;
    } else if (mModeFrames < 0xFFFFFFFFU) {
        ++mModeFrames;
    }

    if (mMode != Nsmb2OverlayMode::CutsceneClean) {
        mCutsceneHidesHud = false;
    }

    switch (mMode) {
    case Nsmb2OverlayMode::CutsceneClean:
        res.SuppressAutoModal = true;
        mCutsceneHidesHud = snap.Valid && snap.Scene == Nsmb2SceneId::Course && snap.TopWipeActive;
        if (mCutsceneHidesHud) {
            res.HideHud = true;
        }
        break;

    case Nsmb2OverlayMode::CoursePauseHideHud:
        // Do NOT set SuppressAutoModal: let NSMB2's REAL 3DS CommonWindowA Pause
        // menu render via AutoModal while hiding relocated gameplay HUD in lockstep!
        res.HideHud = true;
        break;

    case Nsmb2OverlayMode::WorldMapHud:
        res.SuppressAutoModal = true;
        if (!input.SettingsMenuOpen && input.PointerDown) {
            const auto card = ComputeWorldMapCardLayout(mLastCanvasW, mLastCanvasH);
            const float px = input.PointerX * mLastCanvasW;
            const float py = input.PointerY * mLastCanvasH;
            if (px >= card.OuterCard.X && px <= card.OuterCard.X + card.OuterCard.W &&
                py >= card.OuterCard.Y && py <= card.OuterCard.Y + card.OuterCard.H) {
                res.SwallowPointer = true;
                mFullWorldMapOpen = true;
                const uint8_t curW = (snap.Valid && snap.ActiveSaveSlot < 3U &&
                                      snap.SaveSlots[snap.ActiveSaveSlot].World < 9U)
                    ? snap.SaveSlots[snap.ActiveSaveSlot].World : 0U;
                mWorldMapCursor = curW;
                mMode = Nsmb2OverlayMode::WorldMapFullView;
                mModeEnteredAt = input.Seconds;
            }
        }
        break;

    case Nsmb2OverlayMode::WorldMapFullView: {
        // Full real 3DS CourseSelect_00 world graph with D-Pad/A/B travel + 1:1 touch!
        res.SuppressAutoModal = true;
        res.SwallowSticks = true;
        res.SwallowButtons |= (B::Up | B::Down | B::Left | B::Right |
                               B::A | B::B | B::Minus | B::L | B::R | B::ZL | B::ZR);

        if ((pressedButtons & B::B) != 0U) {
            mFullWorldMapOpen = false;
            mMode = Nsmb2OverlayMode::WorldMapHud;
            mModeEnteredAt = input.Seconds;
            break;
        }

        const uint32_t navDir = input.Pressed | input.Repeated;
        const int step = ((navDir & (B::Right | B::Down | B::R | B::ZR)) != 0U) ? 1
                       : (((navDir & (B::Left | B::Up | B::L | B::ZL)) != 0U) ? -1 : 0);
        if (step != 0) {
            for (int tries = 1; tries <= 9; ++tries) {
                const uint8_t cand = static_cast<uint8_t>((static_cast<int>(mWorldMapCursor) + step * tries + 9) % 9);
                if (IsWorldUnlocked(cand)) {
                    mWorldMapCursor = cand;
                    break;
                }
            }
        }

        if ((heldButtons & B::A) != 0U && mWorldMapCursor < kWorldNodes.size() &&
            IsWorldUnlocked(mWorldMapCursor)) {
            res.GuestTouch = true;
            res.GuestTouchX = kWorldNodes[mWorldMapCursor].TouchX;
            res.GuestTouchY = kWorldNodes[mWorldMapCursor].TouchY;
        } else if (input.PointerDown) {
            res.SwallowPointer = true;
            const Rect mapRect = ComputeFullWorldMapRect(mLastCanvasW, mLastCanvasH);
            const float px = input.PointerX * mLastCanvasW;
            const float py = input.PointerY * mLastCanvasH;
            if (mapRect.Valid() && px >= mapRect.X && px <= mapRect.X + mapRect.W &&
                py >= mapRect.Y && py <= mapRect.Y + mapRect.H) {
                const float lx = std::clamp((px - mapRect.X) / mapRect.W * 320.0F, 0.0F, 319.0F);
                const float ly = std::clamp((py - mapRect.Y) / mapRect.H * 240.0F, 0.0F, 239.0F);
                res.GuestTouch = true;
                res.GuestTouchX = static_cast<uint16_t>(lx + 0.5F);
                res.GuestTouchY = static_cast<uint16_t>(ly + 0.5F);
                for (size_t i = 0U; i < kWorldNodes.size(); ++i) {
                    const float dx = lx - static_cast<float>(kWorldNodes[i].TouchX);
                    const float dy = ly - static_cast<float>(kWorldNodes[i].TouchY);
                    if (dx * dx + dy * dy <= 28.0F * 28.0F && IsWorldUnlocked(static_cast<uint8_t>(i))) {
                        mWorldMapCursor = static_cast<uint8_t>(i);
                        break;
                    }
                }
            }
        }
        break;
    }

    case Nsmb2OverlayMode::WorldMapPause: {
        // Do NOT set SuppressAutoModal: NSMB2's REAL 3DS CommonWindowA Pause
        // menu renders above via AutoModal with 100% untouched D-Pad/A/B/+ nav!
        // Dedicated Y button or direct touch on our 3DS companion Co-op bar
        // toggles 1P Solo <-> 2P Co-op cleanly with zero cursor desync.
        if (!input.SettingsMenuOpen && !input.Blocked) {
            if ((pressedButtons & B::Y) != 0U) {
                res.SwallowButtons |= B::Y;
                mCoopToggleRequested = true;
            } else if (input.PointerDown) {
                const auto layout = ComputeWorldMapPauseCoopLayout(mLastCanvasW, mLastCanvasH);
                const float px = input.PointerX * mLastCanvasW;
                const float py = input.PointerY * mLastCanvasH;
                const auto& bar = layout.OuterBarRect;
                if (bar.Valid() && px >= bar.X && px <= bar.X + bar.W &&
                    py >= bar.Y && py <= bar.Y + bar.H) {
                    res.SwallowPointer = true;
                    if (!prevPointerDown) {
                        mCoopToggleRequested = true;
                    }
                }
            }
        }
        break;
    }

    case Nsmb2OverlayMode::CourseHud: {
        // Pure player-driven pass-through hold on Minus (-) drops the Reserve Item
        // cleanly (while ZL maps to Ground Pound / Crouch in Nsmb2CoopHooks!).
        const bool holdReserve = !input.SettingsMenuOpen && ((heldButtons & B::Minus) != 0U);
        if (holdReserve) {
            res.SwallowButtons |= B::Minus;
            res.GuestTouch = true;
            res.GuestTouchX = mIs2PCourse ? kReserve2PTouchX : kReserve1PTouchX;
            res.GuestTouchY = mIs2PCourse ? kReserve2PTouchY : kReserve1PTouchY;
        }
        break;
    }

    case Nsmb2OverlayMode::None:
    default:
        break;
    }

    return res;
}

bool Nsmb2NsmbudOverlay::Visible() const noexcept {
    switch (mMode) {
    case Nsmb2OverlayMode::WorldMapHud:
    case Nsmb2OverlayMode::WorldMapFullView:
    case Nsmb2OverlayMode::WorldMapPause:
    case Nsmb2OverlayMode::CourseHud:
        return true;
    case Nsmb2OverlayMode::CoursePauseHideHud:
        return mPrevMode == Nsmb2OverlayMode::CourseHud && mModeFrames == 0U;
    case Nsmb2OverlayMode::CutsceneClean:
        return mPrevMode == Nsmb2OverlayMode::CourseHud && mModeFrames == 0U && mCutsceneHidesHud;
    case Nsmb2OverlayMode::None:
    default:
        return false;
    }
}

void Nsmb2NsmbudOverlay::EnsureAssetsLoaded() noexcept {
    if (mSkipAssetLoadForTest) {
        return;
    }
    const uint64_t gen = StarboardCtr::TitleOverlayAssetGeneration();
    if (mAssetsLoaded && gen == mAssetGeneration) {
        return;
    }
    mAssetsLoaded = true;
    mAssetGeneration = gen;

    DarcArchiveCache cache{};
    mTexStarCoinSlot = LoadDarcBclimTexture(
        cache, mTexStarCoinSlot, "Layout/MapSceneTop.arc", "ft_StarCoinNo_00.bclim", 128U);
    mTexStarCoinGold = LoadDarcBclimTexture(
        cache, mTexStarCoinGold, "Layout/StarCoin_00.arc", "km_StarCoin40_00.bclim", 128U);
    mTexBubbleIcon = LoadDarcBclimTexture(
        cache, mTexBubbleIcon, "Layout/BubbleIcon.arc", "ht_Bubble_00.bclim", 128U);
    mTexReserveRing = BuildSupersampledReserveRingTexture(mTexReserveRing);
    mTexPauseYellowBar = BuildNsmb2YellowBarTexture(mTexPauseYellowBar);

    // Real NSMB2 CommonWindowA 3DS Pause button slices colorized with exact
    // CommonWindowA_00.bclyt CLYT Black=(114,61,10) / White=(255,255,255).
    if (auto px = LoadDarcBclimPixels(
            cache, "Layout/CommonWindowA.arc", "tt_WhiteButtonB_L_00.bclim", 256U);
        px.has_value()) {
        ApplyClytBlackWhiteColors(px->Rgba8, 114U, 61U, 10U, 255U, 255U, 255U);
        mTexPauseBtnLeft = StarboardCtr::RegisterTitleOverlayTextureMove(
            mTexPauseBtnLeft, std::move(px->Rgba8), px->Width, px->Height);
    }
    if (auto px = LoadDarcBclimPixels(
            cache, "Layout/CommonWindowA.arc", "tt_WhiteButtonB_C_00.bclim", 256U);
        px.has_value()) {
        ApplyClytBlackWhiteColors(px->Rgba8, 114U, 61U, 10U, 255U, 255U, 255U);
        mTexPauseBtnCenter = StarboardCtr::RegisterTitleOverlayTextureMove(
            mTexPauseBtnCenter, std::move(px->Rgba8), px->Width, px->Height);
    }
    if (auto px = LoadDarcBclimPixels(
            cache, "Layout/CommonWindowA.arc", "os_CoinRushSelectCursor_01.bclim", 64U);
        px.has_value()) {
        ApplyClytBlackWhiteColors(px->Rgba8, 110U, 70U, 0U, 110U, 70U, 0U);
        mTexSelectCursorCorner = StarboardCtr::RegisterTitleOverlayTextureMove(
            mTexSelectCursorCorner, std::move(px->Rgba8), px->Width, px->Height);
    }
    // Real NSMB2 NumberSelect 3DS Mario + Luigi & Solo Mario character icons.
    if (auto px = LoadDarcBclimPixels(
            cache, "Layout/NumberSelect.arc", "ht_MarioLuigiSideL_00.bclim", 256U);
        px.has_value()) {
        StarboardCtr::TrimRgba8AlphaBounds(px->Rgba8, px->Width, px->Height, 16U, 2U);
        if (px->Height > 0U) {
            mMarioLuigiAspect = static_cast<float>(px->Width) / static_cast<float>(px->Height);
        }
        mTexCoopMarioLuigi = StarboardCtr::RegisterTitleOverlayTextureMove(
            mTexCoopMarioLuigi, std::move(px->Rgba8), px->Width, px->Height);
    }
    if (auto px = LoadDarcBclimPixels(
            cache, "Layout/NumberSelect.arc", "ht_MarioSideL_00.bclim", 256U);
        px.has_value()) {
        StarboardCtr::TrimRgba8AlphaBounds(px->Rgba8, px->Width, px->Height, 16U, 2U);
        if (px->Height > 0U) {
            mMarioSoloAspect = static_cast<float>(px->Width) / static_cast<float>(px->Height);
        }
        mTexCoopMarioSolo = StarboardCtr::RegisterTitleOverlayTextureMove(
            mTexCoopMarioSolo, std::move(px->Rgba8), px->Width, px->Height);
    }
}

void Nsmb2NsmbudOverlay::Draw(Canvas& canvas, double seconds) noexcept {
    if (!Visible()) {
        return;
    }
    const float w = canvas.Width();
    const float h = canvas.Height();
    if (w <= 0.0F || h <= 0.0F) {
        return;
    }
    mLastCanvasW = w;
    mLastCanvasH = h;
    EnsureAssetsLoaded();

    switch (mMode) {
    case Nsmb2OverlayMode::CourseHud:
        DrawCourseHud(canvas, seconds);
        break;
    case Nsmb2OverlayMode::WorldMapHud:
        DrawWorldMapHud(canvas, seconds);
        break;
    case Nsmb2OverlayMode::WorldMapFullView:
        DrawWorldMapFullView(canvas, seconds);
        break;
    case Nsmb2OverlayMode::WorldMapPause:
        DrawWorldMapPause(canvas, seconds);
        break;
    case Nsmb2OverlayMode::CoursePauseHideHud:
        if (mPrevMode == Nsmb2OverlayMode::CourseHud && mModeFrames == 0U) {
            DrawCourseHud(canvas, seconds);
        }
        break;
    case Nsmb2OverlayMode::CutsceneClean:
        if (mPrevMode == Nsmb2OverlayMode::CourseHud && mModeFrames == 0U && mCutsceneHidesHud) {
            DrawCourseHud(canvas, seconds);
        }
        break;
    default:
        break;
    }
}

void Nsmb2NsmbudOverlay::DrawCourseHud(Canvas& canvas, double /*seconds*/) noexcept {
    // 0-frame post-pause / post-wipe lockstep so every HUD element returns together.
    if (mPrevHidHud && mModeFrames == 0U) {
        return;
    }
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float scale = h / 240.0F;
    const float s = h / 720.0F;

    // 1. Bigger & tighter 3 Star Coin slots in Top-Left Row 2 directly under Lives.
    //    - Uncollected slots: native ft_StarCoinNo_00.bclim dashed ring.
    //    - Collected slots: 1P lifts live via LowerHudRegions 5..7; 2P renders
    //      native km_StarCoin40_00.bclim at the exact same bigger/tighter slots.
    const uint32_t diskFill = Rgba(18, 22, 30, 108);
    const uint32_t shadowTint = Rgba(12, 10, 6, 185);
    const uint32_t ringTint = Rgba(255, 250, 232, 238);
    const float shadowOffY = std::max(1.0F, scale * 0.35F);

    for (size_t i = 0U; i < 3U; ++i) {
        const auto g = ComputeStarCoinSlotRect(i, w, h, mIs2PCourse);
        const float radius = g.Diameter * 0.5F;
        if (mCollected[i]) {
            if (mIs2PCourse) {
                const Rect coinRect{g.CenterX - radius, g.CenterY - radius, g.Diameter, g.Diameter};
                if (mTexStarCoinGold != 0U) {
                    canvas.Image(mTexStarCoinGold, coinRect, 0.0F, 0.0F, 1.0F, 1.0F, kColWhite);
                } else {
                    canvas.FillCircle(g.CenterX, g.CenterY, radius * 0.88F, kColCoinGold);
                }
            }
            continue;
        }
        canvas.FillCircle(g.CenterX, g.CenterY, radius * 0.88F, diskFill);
        if (mTexStarCoinSlot != 0U) {
            const Rect shadowRect{g.CenterX - radius, g.CenterY - radius + shadowOffY,
                                  g.Diameter, g.Diameter};
            const Rect iconRect{g.CenterX - radius, g.CenterY - radius,
                                g.Diameter, g.Diameter};
            canvas.Image(mTexStarCoinSlot, shadowRect, 0.0F, 0.0F, 1.0F, 1.0F, shadowTint);
            canvas.Image(mTexStarCoinSlot, iconRect, 0.0F, 0.0F, 1.0F, 1.0F, ringTint);
        } else {
            const float stroke = std::max(1.5F, scale * 0.58F);
            canvas.StrokeCircle(g.CenterX, g.CenterY, radius * 0.84F, ringTint, stroke);
        }
    }

    // 2. Silky-smooth Bottom-Right Reserve Item Medallion (256x256 supersampled SDF
    //    ring with transparent interior so PICA's live P_Item_00 renders cleanly at
    //    full brightness) + subtle dark glass disk ONLY when empty + [-] badge.
    const Rect reserve = ComputeReserveBoxRect(w, h);
    const float cx = reserve.X + reserve.W * 0.5F;
    const float cy = reserve.Y + reserve.H * 0.5F;
    const float ringOuterR = reserve.W * 0.5F;

    if (!HasActiveReserveItem()) {
        canvas.FillCircle(cx, cy, ringOuterR * 0.83F, Rgba(18, 24, 36, 118));
    }
    if (mTexReserveRing != 0U) {
        // Expand draw rect slightly to encompass the outer drop shadow baked in the 256x256 SDF.
        const float texSpan = reserve.W / 0.875F;
        canvas.Image(mTexReserveRing,
                     {cx - texSpan * 0.5F, cy - texSpan * 0.5F, texSpan, texSpan},
                     0.0F, 0.0F, 1.0F, 1.0F, kColWhite);
    } else {
        canvas.StrokeCircle(cx, cy, ringOuterR * 0.92F, Rgba(248, 210, 74, 235), std::max(2.0F, 4.0F * s));
    }

    // Clean compact [-] Switch button badge tucked neatly on the bottom-right rim.
    const float capSz = std::max(16.0F, 19.0F * s);
    const float badgeCx = cx + ringOuterR * 0.68F;
    const float badgeCy = cy + ringOuterR * 0.68F;
    DrawCompactSwitchBadge(canvas, B::Minus, badgeCx, badgeCy, capSz, s, 0.98F);

    // 3. 2P Co-op: compact [Bubble] L+R pill tucked cleanly to the left of the
    //    Bottom-Right Reserve Item medallion (zero overlap, zero join badge).
    if (mIs2PCourse) {
        const float bPillH = 36.0F * s;
        const float iconD = 26.0F * s;
        const float padX = 10.0F * s;
        const float gap = 6.0F * s;
        const float fSz = 14.5F * s;
        const auto lblSz = canvas.MeasureText(Font::Text, fSz, "L+R");
        const float textW = lblSz.W > 1.0F ? lblSz.W : (28.0F * s);
        const float bPillW = padX + iconD + gap + textW + padX;
        const float px = reserve.X - 14.0F * s - bPillW;
        const float py = cy - bPillH * 0.5F;
        const float rad = bPillH * 0.5F;

        canvas.FillRect({px, py + 2.0F * s, bPillW, bPillH}, Rgba(10, 14, 24, 110), rad);
        canvas.FillRect({px, py, bPillW, bPillH}, Rgba(16, 26, 44, 188), rad);
        canvas.StrokeRect({px, py, bPillW, bPillH}, Rgba(170, 224, 255, 225),
                          rad, std::max(1.5F, 1.8F * s));

        const float iconX = px + padX;
        const float iconY = py + (bPillH - iconD) * 0.5F;
        if (mTexBubbleIcon != 0U) {
            canvas.Image(mTexBubbleIcon, {iconX, iconY, iconD, iconD},
                         0.0F, 0.0F, 1.0F, 1.0F, kColWhite);
        } else {
            canvas.FillCircle(iconX + iconD * 0.5F, iconY + iconD * 0.5F, iconD * 0.42F,
                              Rgba(140, 215, 255, 190));
            canvas.StrokeCircle(iconX + iconD * 0.5F, iconY + iconD * 0.5F, iconD * 0.44F,
                                Rgba(235, 250, 255, 240), std::max(1.5F, 1.6F * s));
        }
        canvas.Text(Font::Text, fSz, iconX + iconD + gap, py + (bPillH - fSz) * 0.5F - 1.0F * s,
                    Rgba(246, 252, 255, 255), "L+R");
    }
}

void Nsmb2NsmbudOverlay::DrawWorldMapHud(Canvas& canvas, double /*seconds*/) noexcept {
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;

    const auto card = ComputeWorldMapCardLayout(w, h);
    const Rect& m = card.MapScreenRect;

    StarboardCtr::TitleOverlayScreenRegion region{};
    region.Target = m;
    region.SourceLeft = kWorldMapSrcLeft;
    region.SourceTop = kWorldMapSrcTop;
    region.SourceRight = kWorldMapSrcRight;
    region.SourceBottom = kWorldMapSrcBottom;
    region.Round = false;
    canvas.ScreenRegion(region);

    canvas.StrokeRect({m.X - 1.0F * s, m.Y + 1.5F * s, m.W + 2.0F * s, m.H + 2.0F * s},
                      ScaleAlpha(kColShadow, 0.55F), 2.0F * s, std::max(2.0F, 3.0F * s));
    canvas.StrokeRect(m, Rgba(172, 172, 172, 245), 2.0F * s, std::max(1.5F, 2.0F * s));

    const float glyphSz = std::max(18.0F, 22.0F * s);
    const float badgeCx = m.X - glyphSz * 0.88F;
    const float badgeCy = m.Y + m.H - glyphSz * 0.56F;
    DrawCompactSwitchBadge(canvas, B::Minus, badgeCx, badgeCy, glyphSz, s, 1.0F);
}

void Nsmb2NsmbudOverlay::DrawWorldMapFullView(Canvas& canvas, double seconds) noexcept {
    // Full real 3DS CourseSelect_00 world graph (320x240) presented cleanly with
    // soft backdrop vignette outside the screen rect, subtle golden selection ring
    // over the highlighted 3DS World medallion, and minimal Switch footer hints!
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const float t = EaseOutQuad(static_cast<float>((seconds - mModeEnteredAt) / 0.06));
    const std::string lang = mLangOverride.empty()
        ? StarboardCtr::TitleActiveLanguageCode()
        : std::string(mLangOverride);
    const auto str = GetNsmb2LocalizedStrings(lang);

    const Rect mapRect = ComputeFullWorldMapRect(w, h);

    // Soft backdrop vignette strictly outside mapRect so the real 3DS screen stays 100% bright.
    const uint32_t scrim = ScaleAlpha(Rgba(12, 16, 26, 128), t);
    canvas.FillRect({0.0F, 0.0F, w, mapRect.Y}, scrim, 0.0F);
    canvas.FillRect({0.0F, mapRect.Y + mapRect.H, w, h - (mapRect.Y + mapRect.H)}, scrim, 0.0F);
    canvas.FillRect({0.0F, mapRect.Y, mapRect.X, mapRect.H}, scrim, 0.0F);
    canvas.FillRect({mapRect.X + mapRect.W, mapRect.Y, w - (mapRect.X + mapRect.W), mapRect.H}, scrim, 0.0F);

    StarboardCtr::TitleOverlayScreenRegion region{};
    region.Target = mapRect;
    region.SourceLeft = 0.0F;
    region.SourceTop = 0.0F;
    region.SourceRight = 320.0F;
    region.SourceBottom = 240.0F;
    region.Round = false;
    canvas.ScreenRegion(region);

    // Subtle elevation frame around the real 3DS CourseSelect_00 screen.
    canvas.StrokeRect({mapRect.X - 2.0F * s, mapRect.Y + 2.0F * s, mapRect.W + 4.0F * s, mapRect.H + 4.0F * s},
                      ScaleAlpha(kColShadow, 0.72F * t), 6.0F * s, std::max(3.0F, 5.0F * s));
    canvas.StrokeRect(mapRect, ScaleAlpha(Rgba(246, 198, 48, 240), t), 4.0F * s, std::max(2.0F, 3.0F * s));

    // Animated golden selection ring directly over the real 3DS World medallion.
    if (mWorldMapCursor < kWorldNodes.size() && IsWorldUnlocked(mWorldMapCursor)) {
        const auto& node = kWorldNodes[mWorldMapCursor];
        const float ncx = mapRect.X + (static_cast<float>(node.TouchX) / 320.0F) * mapRect.W;
        const float ncy = mapRect.Y + (static_cast<float>(node.TouchY) / 240.0F) * mapRect.H;
        const float pulse = 0.5F + 0.5F * static_cast<float>(std::sin(seconds * 7.0));
        const float ringR = (27.5F + 2.5F * pulse) * (mapRect.H / 240.0F);
        canvas.StrokeCircle(ncx, ncy, ringR + 1.5F * s, ScaleAlpha(Rgba(120, 56, 8, 220), t), std::max(3.0F, 5.5F * s));
        canvas.StrokeCircle(ncx, ncy, ringR, ScaleAlpha(kColCoinGold, t), std::max(2.0F, 3.5F * s));
    }

    // Minimal Switch button hint pill directly underneath the real 3DS screen.
    const float pillH = 38.0F * s;
    const float pillW = 360.0F * s;
    const Rect pill{(w - pillW) * 0.5F, mapRect.Y + mapRect.H + 16.0F * s, pillW, pillH};
    canvas.FillRect(pill, ScaleAlpha(Rgba(18, 22, 32, 212), t), pillH * 0.5F);
    canvas.StrokeRect(pill, ScaleAlpha(Rgba(246, 198, 48, 190), t), pillH * 0.5F, std::max(1.2F, 1.6F * s));

    const float fcy = pill.Y + pill.H * 0.5F;
    const float gSz = 18.0F * s;
    const float fSz = 15.5F * s;
    float fx = pill.X + 26.0F * s;
    canvas.ButtonGlyph(B::Left, fx + gSz * 0.52F, fcy, gSz, t);
    fx += gSz * 1.10F;
    fx += DrawSwitchHintPair(canvas, B::Right, str.ChooseWorldHint, fx, fcy, gSz, fSz, kColWhite, s, t) + 20.0F * s;
    fx += DrawSwitchHintPair(canvas, B::A, str.TravelHint, fx, fcy, gSz, fSz, kColWhite, s, t) + 20.0F * s;
    (void)DrawSwitchHintPair(canvas, B::B, str.CloseHint, fx, fcy, gSz, fSz, kColWhite, s, t);
}

void Nsmb2NsmbudOverlay::DrawWorldMapPause(Canvas& canvas, double seconds) noexcept {
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const auto layout = ComputeWorldMapPauseCoopLayout(w, h);
    const Rect& bar = layout.OuterBarRect;
    const Rect& basePill = layout.PillRect;
    if (!bar.Valid() || !basePill.Valid()) {
        return;
    }

    const float enterT = EaseOutQuad(static_cast<float>((seconds - mModeEnteredAt) / 0.08));
    const double flashDt = seconds - mCoopToggleFlashAt;
    const float flash = (flashDt >= 0.0 && flashDt < 0.24)
        ? (1.0F - EaseOutQuad(static_cast<float>(flashDt / 0.24)))
        : 0.0F;
    const float scaleBump = 1.0F + 0.028F * flash;
    const Rect pill{
        basePill.X + basePill.W * (1.0F - scaleBump) * 0.5F,
        basePill.Y + basePill.H * (1.0F - scaleBump) * 0.5F,
        basePill.W * scaleBump,
        basePill.H * scaleBump,
    };

    const std::string lang = mLangOverride.empty()
        ? StarboardCtr::TitleActiveLanguageCode()
        : std::string(mLangOverride);
    const std::string_view enKey = mCoopActiveForDisplay ? "Remove Player 2" : "Add Player 2";
    const char* localizedPtr = TranslateNsmb2UiText(enKey, lang);
    const std::string_view label = (localizedPtr != nullptr && localizedPtr[0] != '\0')
        ? std::string_view(localizedPtr) : enKey;

    // 1. Authentic NSMB2 CommonWindowA yellow-striped companion frame directly
    //    beneath the Pause card (identical width, border, bezel, stripes, rivets).
    if (mTexPauseYellowBar != 0U) {
        // Expand draw rect to include the baked outer shadow padding (6px/500px, 4/8px of 80px).
        const float padX = bar.W * (6.0F / 500.0F);
        const float padTop = bar.H * (4.0F / 80.0F);
        const float padBot = bar.H * (8.0F / 80.0F);
        canvas.Image(mTexPauseYellowBar,
                     {bar.X - padX, bar.Y - padTop, bar.W + 2.0F * padX, bar.H + padTop + padBot},
                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, enterT));
    } else {
        const float rad = std::max(8.0F, 12.0F * s);
        canvas.FillRect({bar.X, bar.Y + 3.0F * s, bar.W, bar.H},
                        ScaleAlpha(Rgba(12, 10, 8, 128), enterT), rad);
        canvas.FillRect(bar, ScaleAlpha(Rgba(255, 236, 44, 255), enterT), rad);
        canvas.StrokeRect({bar.X + 3.0F * s, bar.Y + 3.0F * s, bar.W - 6.0F * s, bar.H - 6.0F * s},
                          ScaleAlpha(Rgba(246, 242, 224, 255), enterT), rad * 0.8F, std::max(1.5F, 2.0F * s));
        canvas.StrokeRect(bar, ScaleAlpha(Rgba(28, 24, 20, 255), enterT), rad, std::max(2.5F, 3.8F * s));
    }

    // 2. Real NSMB2 3DS white cushioned pill button (tt_WhiteButtonB_L/C_00.bclim,
    //    exact width of Continue / Quick Save / Quit directly above!).
    const float capW = std::min(pill.H * 0.5F, pill.W * 0.25F);
    if (mTexPauseBtnLeft != 0U && mTexPauseBtnCenter != 0U) {
        const uint32_t tint = ScaleAlpha(kColWhite, enterT);
        canvas.Image(mTexPauseBtnLeft, {pill.X, pill.Y, capW, pill.H},
                     0.0F, 0.0F, 0.98F, 1.0F, tint);
        canvas.Image(mTexPauseBtnCenter, {pill.X + capW, pill.Y, pill.W - 2.0F * capW, pill.H},
                     0.25F, 0.0F, 0.75F, 1.0F, tint);
        canvas.Image(mTexPauseBtnLeft, {pill.X + pill.W - capW, pill.Y, capW, pill.H},
                     0.98F, 0.0F, 0.0F, 1.0F, tint);
    } else {
        const float pRad = pill.H * 0.48F;
        canvas.FillRect({pill.X, pill.Y + 2.5F * s, pill.W, pill.H},
                        ScaleAlpha(Rgba(114, 61, 10, 110), enterT), pRad);
        canvas.FillRect(pill, ScaleAlpha(Rgba(255, 255, 254, 255), enterT), pRad);
        canvas.StrokeRect(pill, ScaleAlpha(Rgba(148, 128, 108, 215), enterT),
                          pRad, std::max(1.5F, 1.8F * s));
    }

    // 3. Left icon: NSMB2's real 3DS Mario + Luigi (1P -> 2P) or Solo Mario (2P -> 1P).
    //    Visible pure-white face of tt_WhiteButtonB spans ~[8%..77%] vertically
    //    (bottom ~16% is baked gray bevel/shadow), so pure-white center sits at 42.5% of pill.H.
    const float contentCy = pill.Y + pill.H * 0.425F;
    const float sidePad = capW * 0.72F;
    const float iconH = pill.H * 0.54F;
    const float iconSlotW = iconH * 1.05F;
    const uint32_t charTex = mCoopActiveForDisplay ? mTexCoopMarioSolo : mTexCoopMarioLuigi;
    const float charAspect = mCoopActiveForDisplay ? mMarioSoloAspect : mMarioLuigiAspect;
    const float iconW = std::clamp(iconH * charAspect, iconH * 0.60F, iconSlotW);
    const float iconX = pill.X + sidePad + (iconSlotW - iconW) * 0.5F;
    const float iconY = contentCy - iconH * 0.5F;
    if (charTex != 0U) {
        canvas.Image(charTex, {iconX, iconY, iconW, iconH},
                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, enterT));
    } else {
        const float r = iconH * 0.36F;
        canvas.FillCircle(iconX + r, contentCy, r, ScaleAlpha(Rgba(226, 40, 32, 255), enterT));
        if (!mCoopActiveForDisplay) {
            canvas.FillCircle(iconX + r * 2.15F, contentCy, r * 0.92F,
                              ScaleAlpha(Rgba(40, 176, 68, 255), enterT));
        }
    }

    // 4. Right [Y] button badge harmonized with NSMB2's warm 3DS gold/brown palette,
    //    horizontally mirrored against the left icon slot and vertically dead-center.
    const float glyphSz = std::max(20.0F, pill.H * 0.40F);
    const float badgeOuterR = glyphSz * 0.56F;
    const float badgeCx = pill.X + pill.W - sidePad - iconSlotW * 0.5F;
    const float badgeCy = contentCy;
    canvas.FillCircle(badgeCx, badgeCy + 1.8F * s, badgeOuterR,
                      ScaleAlpha(Rgba(114, 61, 10, 96), enterT));
    canvas.FillCircle(badgeCx, badgeCy, badgeOuterR,
                      ScaleAlpha(Rgba(255, 224, 52, 255), enterT));
    canvas.StrokeCircle(badgeCx, badgeCy, badgeOuterR,
                        ScaleAlpha(Rgba(114, 61, 10, 235), enterT), std::max(1.5F, 2.0F * s));
    canvas.ButtonGlyph(B::Y, badgeCx, badgeCy, glyphSz * 0.92F, enterT);

    // 5. Center label in NSMB2's native MarioFont32.bcfnt (Font::Title) with exact
    //    CommonWindowA T_Menu_02 gold fill RGB(255, 215, 0) + T_MenuS_02 drop shadow!
    const float textLeftBound = pill.X + sidePad + iconSlotW + 10.0F * s;
    const float textRightBound = badgeCx - badgeOuterR - 10.0F * s;
    const float availTextW = std::max(40.0F, textRightBound - textLeftBound);
    float fontSz = pill.H * 0.60F;
    auto ts = canvas.MeasureText(Font::Title, fontSz, label);
    if (ts.W > availTextW && ts.W > 1.0F) {
        fontSz *= (availTextW / ts.W);
        ts = canvas.MeasureText(Font::Title, fontSz, label);
    }
    const float pillMidX = pill.X + pill.W * 0.5F;
    // Slight -1.5s horizontal nudge offsets MarioFont32's trailing glyph advance.
    float textX = pillMidX - ts.W * 0.5F - 1.5F * s;
    if (textX < textLeftBound || textX + ts.W > textRightBound) {
        textX = textLeftBound + (availTextW - ts.W) * 0.5F;
    }
    // Compensate for MarioFont32.bcfnt's top ascender headroom so visible gold
    // letters sit vertically dead-center inside the pure-white pill face.
    const float textY = contentCy - ts.H * 0.57F;
    const float shadowDy = std::max(1.5F, 2.0F * (layout.PauseCardRect.H / 204.0F));
    canvas.Text(Font::Title, fontSz, textX, textY + shadowDy,
                ScaleAlpha(Rgba(0, 0, 0, 88), enterT), label);
    if (IsCjkLanguage(lang)) {
        const float o = std::max(1.5F, 2.2F * s);
        const uint32_t outlineCol = ScaleAlpha(Rgba(30, 22, 14, 240), enterT);
        for (const auto& d : std::array<std::pair<float, float>, 8>{{
                 {-o, 0.0F}, {o, 0.0F}, {0.0F, -o}, {0.0F, o},
                 {-o * 0.7F, -o * 0.7F}, {o * 0.7F, -o * 0.7F},
                 {-o * 0.7F, o * 0.7F}, {o * 0.7F, o * 0.7F}}}) {
            canvas.Text(Font::Title, fontSz, textX + d.first, textY + d.second, outlineCol, label);
        }
    }
    canvas.Text(Font::Title, fontSz, textX, textY,
                ScaleAlpha(Rgba(255, 215, 0, 255), enterT), label);

    // 6. Brief NSMB2 3DS golden-brown corner-bracket selection flash on toggle
    //    (matching W_SelectW_02 os_CoinRushSelectCursor_01!).
    if (flash > 0.01F) {
        const float expand = (1.0F - flash) * 5.0F * s;
        const float cSz = std::max(18.0F, pill.H * 0.34F);
        const float l = pill.X - expand;
        const float t = pill.Y - expand;
        const float r = pill.X + pill.W + expand;
        const float b = pill.Y + pill.H + expand;
        if (mTexSelectCursorCorner != 0U) {
            const uint32_t cTint = ScaleAlpha(kColWhite, flash);
            canvas.Image(mTexSelectCursorCorner, {l, t, cSz, cSz}, 0.0F, 0.0F, 1.0F, 1.0F, cTint);
            canvas.Image(mTexSelectCursorCorner, {r - cSz, t, cSz, cSz}, 1.0F, 0.0F, 0.0F, 1.0F, cTint);
            canvas.Image(mTexSelectCursorCorner, {l, b - cSz, cSz, cSz}, 0.0F, 1.0F, 1.0F, 0.0F, cTint);
            canvas.Image(mTexSelectCursorCorner, {r - cSz, b - cSz, cSz, cSz}, 1.0F, 1.0F, 0.0F, 0.0F, cTint);
        } else {
            canvas.StrokeRect({l, t, r - l, b - t},
                              ScaleAlpha(Rgba(110, 70, 0, 240), flash),
                              pill.H * 0.45F, std::max(2.5F, 3.5F * s));
        }
    }
}

void Nsmb2NsmbudOverlay::Shutdown() noexcept {
    const auto freeTex = [](uint32_t& tex) {
        if (tex != 0U) {
            StarboardCtr::UnregisterTitleOverlayTexture(tex);
            tex = 0U;
        }
    };
    freeTex(mTexStarCoinSlot);
    freeTex(mTexStarCoinGold);
    freeTex(mTexBubbleIcon);
    freeTex(mTexReserveRing);
    freeTex(mTexPauseYellowBar);
    freeTex(mTexPauseBtnLeft);
    freeTex(mTexPauseBtnCenter);
    freeTex(mTexSelectCursorCorner);
    freeTex(mTexCoopMarioLuigi);
    freeTex(mTexCoopMarioSolo);
    mAssetsLoaded = false;
    mFullWorldMapOpen = false;
    mWorldMapCursor = 0U;
    mCoopActiveForDisplay = false;
    mCoopToggleRequested = false;
    mPrevPointerDown = false;
    mCoopToggleFlashAt = -10.0;
    mMode = Nsmb2OverlayMode::None;
    mPrevMode = Nsmb2OverlayMode::None;
    mCutsceneHidesHud = false;
    mPrevHidHud = false;
    mModeFrames = 0U;
    mCollected = {false, false, false};
}

} // namespace StarboardTitle
