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

// Draws a crisp Switch D-Pad Up cross badge matching CtrButtonHintKind::DpadUp
// (dark circular backing + bright warm rim + recessed cross arms + lit bright
// white upper arm + recessed center dimple; never a generic circle arrow!).
void DrawSwitchDpadUpBadge(Canvas& canvas, float cx, float cy, float radius,
                           float s, float alpha) noexcept {
    const float rad = std::max(5.0F, radius);
    const float rimW = std::max(1.0F, 1.05F * s);
    canvas.FillCircle(cx, cy + 1.0F * s, rad, ScaleAlpha(Rgba(10, 12, 18, 145), alpha));
    canvas.FillCircle(cx, cy, rad, ScaleAlpha(Rgba(18, 22, 32, 224), alpha));
    canvas.StrokeCircle(cx, cy, rad, ScaleAlpha(Rgba(248, 240, 210, 224), alpha), rimW);

    const float arm = rad * 0.26F;
    const float reach = rad * 0.74F;
    const float rounding = arm * 0.35F;
    const uint32_t dimCross = ScaleAlpha(Rgba(114, 122, 138, 232), alpha);
    const uint32_t litUp = ScaleAlpha(Rgba(255, 255, 255, 255), alpha);
    // Base horizontal + vertical cross arms
    canvas.FillRect({cx - reach, cy - arm, reach * 2.0F, arm * 2.0F}, dimCross, rounding);
    canvas.FillRect({cx - arm, cy - reach, arm * 2.0F, reach * 2.0F}, dimCross, rounding);
    // Highlighted upper arm (D-Pad Up!)
    canvas.FillRect({cx - arm, cy - reach, arm * 2.0F, reach - arm * 0.18F}, litUp, rounding);
    // Subtle recessed center dimple
    canvas.FillCircle(cx, cy, arm * 0.42F, ScaleAlpha(Rgba(26, 30, 42, 220), alpha));
}

// Draws a crisp Switch Left Stick Up badge (matching Switch charcoal + warm rim
// palette: bold pure-white upward arrow over a two-tone analog thumbstick dome).
void DrawSwitchStickUpBadge(Canvas& canvas, float cx, float cy, float radius,
                            float s, float alpha) noexcept {
    const float rad = std::max(5.0F, radius);
    const float rimW = std::max(1.0F, 1.05F * s);
    canvas.FillCircle(cx, cy + 1.0F * s, rad, ScaleAlpha(Rgba(10, 12, 18, 145), alpha));
    canvas.FillCircle(cx, cy, rad, ScaleAlpha(Rgba(18, 22, 32, 224), alpha));
    canvas.StrokeCircle(cx, cy, rad, ScaleAlpha(Rgba(248, 240, 210, 224), alpha), rimW);

    // Crisp upward arrow above the analog stick dome.
    const uint32_t litUp = ScaleAlpha(Rgba(255, 255, 255, 255), alpha);
    canvas.FillTriangle(
        cx, cy - rad * 0.78F,
        cx - rad * 0.38F, cy - rad * 0.32F,
        cx + rad * 0.38F, cy - rad * 0.32F,
        litUp);

    // Analog thumbstick cap below center (clean separation from arrow base).
    const float stickCy = cy + rad * 0.24F;
    const float stickR = rad * 0.42F;
    canvas.FillCircle(cx, stickCy, stickR, ScaleAlpha(Rgba(170, 178, 194, 240), alpha));
    canvas.FillCircle(cx, stickCy, stickR * 0.68F, ScaleAlpha(Rgba(68, 76, 94, 236), alpha));
    canvas.StrokeCircle(cx, stickCy, stickR, ScaleAlpha(Rgba(248, 248, 252, 235), alpha),
                        std::max(1.0F, 0.95F * s));
}

// Draws a compact Switch button-cap badge with soft dark circle backing (SM3DL style).
void DrawCompactSwitchBadge(Canvas& canvas, uint32_t buttonBit, float cx, float cy,
                            float glyphSize, float s, float alpha) noexcept {
    const bool wide = (buttonBit == B::ZL || buttonBit == B::ZR ||
                       buttonBit == B::L || buttonBit == B::R ||
                       buttonBit == B::L3 || buttonBit == B::R3);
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

[[nodiscard]] StarboardCtr::TitleOverlayPoint MeasureCenteredTextOrigin(
    Canvas& canvas, Font font, float size, std::string_view text, float cx, float cy) noexcept {
    StarboardCtr::TitleOverlayInkBounds ink = canvas.MeasureTextInkBounds(font, size, text);
    if (!ink.Valid && ink.AdvanceW <= 0.0F && !text.empty()) {
        const StarboardCtr::TitleOverlaySize fallback = canvas.MeasureText(font, size, text);
        ink.AdvanceW = fallback.W;
        ink.LineH = fallback.H > 0.0F ? fallback.H : size;
    }
    return StarboardCtr::ComputeCenteredInkOrigin(ink, cx, cy);
}

// Reserve Item hint badge matching the active trigger: D-Pad Up cross, Left
// Stick Up dome+arrow, Minus (-) cap, R3 wide pill cap, or X cap for single
// sideways Joy-Con.
void DrawReserveHintBadge(Canvas& canvas, Nsmb2ReserveBadgeKind kind, float cx, float cy,
                          float radius, float s, float alpha) noexcept {
    const float rad = std::max(5.0F, radius);
    switch (kind) {
    case Nsmb2ReserveBadgeKind::DpadUp:
        DrawSwitchDpadUpBadge(canvas, cx, cy, rad, s, alpha);
        return;
    case Nsmb2ReserveBadgeKind::StickUp:
        DrawSwitchStickUpBadge(canvas, cx, cy, rad, s, alpha);
        return;
    case Nsmb2ReserveBadgeKind::Minus:
        DrawCompactSwitchBadge(canvas, B::Minus, cx, cy, rad / 0.56F, s, alpha);
        return;
    case Nsmb2ReserveBadgeKind::R3:
        DrawCompactSwitchBadge(canvas, B::R3, cx, cy, rad / 0.50F, s, alpha);
        return;
    case Nsmb2ReserveBadgeKind::X:
        DrawCompactSwitchBadge(canvas, B::X, cx, cy, rad / 0.56F, s, alpha);
        return;
    }
}

// Draws a compact Switch button-cap + label hint pair, returning total width consumed.
float DrawSwitchHintPair(Canvas& canvas, uint32_t buttonBit, std::string_view label,
                         float x, float cy, float glyphSize, float fontSize,
                         uint32_t textCol, float s, float alpha) noexcept {
    const bool wide = (buttonBit == B::ZL || buttonBit == B::ZR ||
                       buttonBit == B::L || buttonBit == B::R ||
                       buttonBit == B::L3 || buttonBit == B::R3);
    const float halfW = wide ? glyphSize * 0.72F : glyphSize * 0.52F;
    canvas.ButtonGlyph(buttonBit, x + halfW, cy, glyphSize, alpha);
    const float textX = x + halfW * 2.0F + 6.0F * s;
    const auto ts = canvas.MeasureText(Font::Text, fontSize, label);
    const float textY = MeasureCenteredTextOrigin(canvas, Font::Text, fontSize, label, 0.0F, cy).Y;
    canvas.Text(Font::Text, fontSize, textX, textY, ScaleAlpha(textCol, alpha), label);
    return (textX - x) + ts.W;
}

// Fast analytic SDF rounded-box distance helper.
[[nodiscard]] inline float SdRoundedBox(float px, float py, float cx, float cy,
                                        float hx, float hy, float r) noexcept {
    const float qx = std::fabs(px - cx) - (hx - r);
    const float qy = std::fabs(py - cy) - (hy - r);
    if (qx > 0.0F && qy > 0.0F) {
        return std::sqrt(qx * qx + qy * qy) - r;
    }
    return std::max(qx, qy) - r;
}

} // namespace

// Generates a razor-smooth 256x256 analytic-SDF circular glossy gold Reserve
// Item medallion ring with a 100% transparent interior (alpha == 0 inside the
// inner opening so PICA's live P_Item_00 sprite renders cleanly at full
// brightness with zero tint and zero jagged low-res edges).
// Analytic circular SDF + bounding-annulus early-out drops CPU work ~35x vs
// 4x4 SSAA (1,048,576 hypot calls -> ~28k fast sqrt ops, <1 ms on Switch!).
StarboardCtr::TitleOverlayPixels Nsmb2NsmbudOverlay::BuildReserveRingPixels() noexcept {
    constexpr uint32_t kSize = 256U;
    StarboardCtr::TitleOverlayPixels out{};
    out.Width = kSize;
    out.Height = kSize;
    out.Rgba8.assign(static_cast<size_t>(kSize) * kSize * 4U, 0U);

    constexpr float kHalf = static_cast<float>(kSize) * 0.5F;
    constexpr float kInvHalf = 1.0F / kHalf;
    constexpr float kOuterR = 0.875F;
    constexpr float kInnerR = 0.745F;
    constexpr float kRimWidth = kOuterR - kInnerR;
    constexpr float kInvRimWidth = 1.0F / kRimWidth;
    constexpr float kShadowOffY = 0.032F;
    constexpr float kAa = 0.012F;
    constexpr float kMinR2 = (kInnerR - 0.025F) * (kInnerR - 0.025F);
    constexpr float kMaxShadowR2 = (kOuterR + 0.095F + kShadowOffY) * (kOuterR + 0.095F + kShadowOffY);

    for (uint32_t py = 0U; py < kSize; ++py) {
        const float ny = (static_cast<float>(py) + 0.5F - kHalf) * kInvHalf;
        const float ny2 = ny * ny;
        const float nys = ny - kShadowOffY;
        const float nys2 = nys * nys;
        const float light = std::clamp(0.55F - 0.45F * ny, 0.0F, 1.0F);
        const float topArc = std::clamp((-ny - 0.15F) / 0.85F, 0.0F, 1.0F);
        const float topArc2 = topArc * topArc;
        const size_t rowBase = static_cast<size_t>(py) * kSize * 4U;

        for (uint32_t px = 0U; px < kSize; ++px) {
            const float nx = (static_cast<float>(px) + 0.5F - kHalf) * kInvHalf;
            const float r2 = nx * nx + ny2;
            if (r2 < kMinR2 || r2 > kMaxShadowR2) {
                continue;
            }
            const float r = std::sqrt(r2);
            const float rs = std::sqrt(nx * nx + nys2);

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
                const float u = std::clamp((r - kInnerR) * kInvRimWidth, 0.0F, 1.0F);
                const float du = 2.0F * u - 1.0F;
                const float dome = 1.0F - du * du;
                const float borderMask =
                    Smoothstep(0.06F, 0.20F, u) * (1.0F - Smoothstep(0.80F, 0.94F, u));

                float br = (128.0F + 125.0F * borderMask) * (1.0F / 255.0F);
                float bg = (74.0F + 132.0F * borderMask) * (1.0F / 255.0F);
                float bb = (16.0F + 38.0F * borderMask) * (1.0F / 255.0F);

                const float gloss = dome * (0.28F + 0.52F * light);
                br = std::min(1.0F, br + gloss * 0.28F);
                bg = std::min(1.0F, bg + gloss * 0.24F);
                bb = std::min(1.0F, bb + gloss * 0.42F * light);

                const float spec = topArc2 * Smoothstep(0.28F, 0.52F, u) *
                                   (1.0F - Smoothstep(0.52F, 0.76F, u)) * 0.45F;
                br = std::min(1.0F, br + spec);
                bg = std::min(1.0F, bg + spec);
                bb = std::min(1.0F, bb + spec * 0.85F);

                const float outA = ringA + sa * (1.0F - ringA);
                if (outA > 0.0001F) {
                    const float invOutA = 1.0F / outA;
                    sr = (br * ringA + sr * sa * (1.0F - ringA)) * invOutA;
                    sg = (bg * ringA + sg * sa * (1.0F - ringA)) * invOutA;
                    sb = (bb * ringA + sb * sa * (1.0F - ringA)) * invOutA;
                    sa = outA;
                }
            }

            if (sa > 0.0005F) {
                const size_t idx = rowBase + static_cast<size_t>(px) * 4U;
                out.Rgba8[idx + 0U] = static_cast<uint8_t>(std::clamp(sr * 255.0F + 0.5F, 0.0F, 255.0F));
                out.Rgba8[idx + 1U] = static_cast<uint8_t>(std::clamp(sg * 255.0F + 0.5F, 0.0F, 255.0F));
                out.Rgba8[idx + 2U] = static_cast<uint8_t>(std::clamp(sb * 255.0F + 0.5F, 0.0F, 255.0F));
                out.Rgba8[idx + 3U] = static_cast<uint8_t>(std::clamp(sa * 255.0F + 0.5F, 0.0F, 255.0F));
            }
        }
    }
    return out;
}

// Fast analytic-SDF full NSMB2 CommonWindowA Pause card background (512x364 for
// 4-button World Map Pause / 3-button Coin Rush, or 512x252 compact for 2-button
// Course Pause): soft outer drop shadow, single muted dark gray-brown rounded
// border directly meeting the sunny-yellow 45-degree striped interior, subtle
// inner bevel shade, and 4 circular dark metallic corner screws.
StarboardCtr::TitleOverlayPixels Nsmb2NsmbudOverlay::BuildNsmb2PauseCardBgPixels(
    uint32_t w, uint32_t h) noexcept {
    if (w < 64U || h < 64U) {
        return {};
    }
    const uint32_t kW = w;
    const uint32_t kH = h;
    constexpr float kPadX = 6.0F;
    constexpr float kPadTop = 4.0F;
    constexpr float kPadBot = 8.0F;
    constexpr float kLeft = kPadX;
    const float kRight = static_cast<float>(kW) - kPadX;
    constexpr float kTop = kPadTop;
    const float kBottom = static_cast<float>(kH) - kPadBot;
    const float kHalfW = (kRight - kLeft) * 0.5F;
    const float kHalfH = (kBottom - kTop) * 0.5F;
    const float kCx = (kLeft + kRight) * 0.5F;
    const float kCy = (kTop + kBottom) * 0.5F;
    constexpr float kCornerR = 13.0F;
    constexpr float kOuterRim = 3.6F;
    constexpr float kAa = 0.85F;

    const std::array<std::pair<float, float>, 4> rivets = {{
        {kLeft + 14.0F, kTop + 14.0F},
        {kRight - 14.0F, kTop + 14.0F},
        {kLeft + 14.0F, kBottom - 14.0F},
        {kRight - 14.0F, kBottom - 14.0F},
    }};
    constexpr float kRivetR = 5.4F;
    constexpr float kRivetBound = kRivetR + 2.2F;
    constexpr float kRivetBound2 = kRivetBound * kRivetBound;

    StarboardCtr::TitleOverlayPixels out{};
    out.Width = kW;
    out.Height = kH;
    out.Rgba8.assign(static_cast<size_t>(kW) * kH * 4U, 0U);

    for (uint32_t py = 0U; py < kH; ++py) {
        const float fy = static_cast<float>(py) + 0.5F;
        const float normY = std::clamp((fy - kTop) / (kBottom - kTop), 0.0F, 1.0F);
        const float topShade = (1.0F - Smoothstep(0.0F, 0.16F, normY)) * 0.06F;
        const float botGlow = Smoothstep(0.78F, 1.0F, normY) * 0.05F;
        const size_t rowBase = static_cast<size_t>(py) * kW * 4U;

        for (uint32_t px = 0U; px < kW; ++px) {
            const float fx = static_cast<float>(px) + 0.5F;
            const float d = SdRoundedBox(fx, fy, kCx, kCy, kHalfW, kHalfH, kCornerR);

            float sr = 0.0F;
            float sg = 0.0F;
            float sb = 0.0F;
            float sa = 0.0F;

            // 1. Soft dark elevation drop shadow around and below the card.
            if (d > -kAa) {
                const float ds = SdRoundedBox(fx, fy - 2.6F, kCx, kCy,
                                              kHalfW + 0.8F, kHalfH + 0.8F, kCornerR + 1.0F);
                if (ds < 6.0F) {
                    sa = (1.0F - Smoothstep(-1.5F, 5.5F, ds)) * 0.44F;
                    sr = 12.0F / 255.0F;
                    sg = 10.0F / 255.0F;
                    sb = 8.0F / 255.0F;
                }
            }

            // 2. Card body: single muted dark gray-brown border directly meeting
            //    NSMB2's diagonal sunny-yellow striped interior.
            const float cardA = 1.0F - Smoothstep(-kAa, kAa, d);
            if (cardA > 0.001F) {
                const float diag = std::fmod(fx + fy + 1024.0F, 15.0F);
                const float stripe = Smoothstep(6.6F, 7.6F, diag) *
                                     (1.0F - Smoothstep(14.0F, 15.0F, diag));
                float br = (255.0F - 3.0F * stripe) * (1.0F / 255.0F);
                float bg = (238.0F - 16.0F * stripe) * (1.0F / 255.0F);
                float bb = (48.0F - 16.0F * stripe) * (1.0F / 255.0F);

                br = std::clamp(br - topShade + botGlow, 0.0F, 1.0F);
                bg = std::clamp(bg - topShade + botGlow * 0.9F, 0.0F, 1.0F);
                bb = std::clamp(bb - topShade * 0.5F + botGlow * 0.4F, 0.0F, 1.0F);

                if (px < 36U || px >= kW - 36U) {
                    for (const auto& rv : rivets) {
                        const float rdx = fx - rv.first;
                        const float rdy = fy - rv.second;
                        const float rd2 = rdx * rdx + rdy * rdy;
                        if (rd2 < kRivetBound2) {
                            const float rd = std::sqrt(rd2);
                            const float rdyRec = fy - (rv.second + 0.9F);
                            const float recess = 1.0F - Smoothstep(kRivetR - 0.4F, kRivetR + 1.8F,
                                                                   std::sqrt(rdx * rdx + rdyRec * rdyRec));
                            br = br * (1.0F - recess * 0.18F) + 0.55F * (recess * 0.18F);
                            bg = bg * (1.0F - recess * 0.18F) + 0.44F * (recess * 0.18F);
                            bb = bb * (1.0F - recess * 0.18F) + 0.10F * (recess * 0.18F);

                            const float rm = 1.0F - Smoothstep(kRivetR - 0.65F, kRivetR + 0.55F, rd);
                            const float innerDisk = 1.0F - Smoothstep(kRivetR - 1.8F, kRivetR - 0.8F, rd);
                            const float gx = fx - (rv.first - 1.5F);
                            const float gy = fy - (rv.second - 1.5F);
                            const float glint = 1.0F - Smoothstep(0.6F, 2.8F, std::sqrt(gx * gx + gy * gy));
                            const float rR = (38.0F + 34.0F * innerDisk + 42.0F * glint * innerDisk) * (1.0F / 255.0F);
                            const float rG = (34.0F + 30.0F * innerDisk + 38.0F * glint * innerDisk) * (1.0F / 255.0F);
                            const float rB = (30.0F + 26.0F * innerDisk + 32.0F * glint * innerDisk) * (1.0F / 255.0F);
                            br = br * (1.0F - rm) + rR * rm;
                            bg = bg * (1.0F - rm) + rG * rm;
                            bb = bb * (1.0F - rm) + rB * rm;
                        }
                    }
                }

                if (d > -(kOuterRim + 2.0F)) {
                    const float creaseMask = Smoothstep(-(kOuterRim + 1.4F), -(kOuterRim + 0.2F), d) *
                                             (1.0F - Smoothstep(-(kOuterRim + 0.3F), -(kOuterRim - 0.5F), d));
                    br = br * (1.0F - creaseMask * 0.35F) + (165.0F / 255.0F) * (creaseMask * 0.35F);
                    bg = bg * (1.0F - creaseMask * 0.35F) + (138.0F / 255.0F) * (creaseMask * 0.35F);
                    bb = bb * (1.0F - creaseMask * 0.35F) + (34.0F / 255.0F) * (creaseMask * 0.35F);

                    const float rimMask = Smoothstep(-(kOuterRim + 0.6F), -(kOuterRim - 0.6F), d);
                    br = br * (1.0F - rimMask) + (56.0F / 255.0F) * rimMask;
                    bg = bg * (1.0F - rimMask) + (50.0F / 255.0F) * rimMask;
                    bb = bb * (1.0F - rimMask) + (42.0F / 255.0F) * rimMask;
                }

                const float outA = cardA + sa * (1.0F - cardA);
                if (outA > 0.0001F) {
                    const float invOutA = 1.0F / outA;
                    sr = (br * cardA + sr * sa * (1.0F - cardA)) * invOutA;
                    sg = (bg * cardA + sg * sa * (1.0F - cardA)) * invOutA;
                    sb = (bb * cardA + sb * sa * (1.0F - cardA)) * invOutA;
                    sa = outA;
                }
            }

            if (sa > 0.0005F) {
                const size_t idx = rowBase + static_cast<size_t>(px) * 4U;
                out.Rgba8[idx + 0U] = static_cast<uint8_t>(std::clamp(sr * 255.0F + 0.5F, 0.0F, 255.0F));
                out.Rgba8[idx + 1U] = static_cast<uint8_t>(std::clamp(sg * 255.0F + 0.5F, 0.0F, 255.0F));
                out.Rgba8[idx + 2U] = static_cast<uint8_t>(std::clamp(sb * 255.0F + 0.5F, 0.0F, 255.0F));
                out.Rgba8[idx + 3U] = static_cast<uint8_t>(std::clamp(sa * 255.0F + 0.5F, 0.0F, 255.0F));
            }
        }
    }
    return out;
}

// Fast analytic-SDF transparent-interior rounded yellow frame matching NSMB2's
// CommonWindowA W_Fuchi_00 + BuildNsmb2YellowBarPixels pixel-for-pixel. Wraps
// the cropped ScreenRegion ([17..303, 16.5..217.5]) so the 4 square ScreenRegion
// corners stay strictly inside the opaque rounded rim while the 4 outer corners
// are 100% transparent over NSMB2's dimmed 3D scene (zero PlaySceneInfoMeter bleed
// and zero rectangular dark-rim box!).
StarboardCtr::TitleOverlayPixels Nsmb2NsmbudOverlay::BuildNsmb2PauseCardFramePixels() noexcept {
    constexpr uint32_t kW = 512U;
    constexpr uint32_t kH = 364U;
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
    constexpr float kInnerFeatherStart = 7.8F;
    constexpr float kInnerFeatherEnd = 9.8F;
    constexpr float kAa = 0.85F;

    StarboardCtr::TitleOverlayPixels out{};
    out.Width = kW;
    out.Height = kH;
    out.Rgba8.assign(static_cast<size_t>(kW) * kH * 4U, 0U);

    constexpr uint32_t kSkipLeft = 22U;
    constexpr uint32_t kSkipRight = kW - 22U;
    constexpr uint32_t kSkipTop = 20U;
    constexpr uint32_t kSkipBottom = kH - 24U;

    for (uint32_t py = 0U; py < kH; ++py) {
        const float fy = static_cast<float>(py) + 0.5F;
        const bool midRow = (py >= kSkipTop && py < kSkipBottom);
        const size_t rowBase = static_cast<size_t>(py) * kW * 4U;

        for (uint32_t px = 0U; px < kW; ++px) {
            if (midRow && px >= kSkipLeft && px < kSkipRight) {
                px = kSkipRight - 1U;
                continue;
            }
            const float fx = static_cast<float>(px) + 0.5F;
            const float d = SdRoundedBox(fx, fy, kCx, kCy, kHalfW, kHalfH, kCornerR);
            if (d < -(kInnerFeatherEnd + 0.5F)) {
                continue;
            }

            float sr = 0.0F;
            float sg = 0.0F;
            float sb = 0.0F;
            float sa = 0.0F;

            // 1. Soft dark elevation drop shadow strictly outside the card rim.
            if (d > -kAa) {
                const float ds = SdRoundedBox(fx, fy - 2.6F, kCx, kCy,
                                              kHalfW + 0.8F, kHalfH + 0.8F, kCornerR + 1.0F);
                if (ds < 6.0F) {
                    sa = (1.0F - Smoothstep(-1.5F, 5.5F, ds)) * 0.44F;
                    sr = 12.0F / 255.0F;
                    sg = 10.0F / 255.0F;
                    sb = 8.0F / 255.0F;
                }
            }

            // 2. Rounded yellow rim + dark gray-brown outer border, smoothly
            //    feathering to alpha == 0 strictly inside P_YellowBase_00!
            const float outerCov = 1.0F - Smoothstep(-kAa, kAa, d);
            const float innerCov = Smoothstep(-kInnerFeatherEnd, -kInnerFeatherStart, d);
            const float frameA = outerCov * innerCov;
            if (frameA > 0.001F) {
                const float diag = std::fmod(fx + fy + 1024.0F, 15.0F);
                const float stripe = Smoothstep(6.6F, 7.6F, diag) *
                                     (1.0F - Smoothstep(14.0F, 15.0F, diag));
                float br = (255.0F - 3.0F * stripe) * (1.0F / 255.0F);
                float bg = (238.0F - 16.0F * stripe) * (1.0F / 255.0F);
                float bb = (48.0F - 16.0F * stripe) * (1.0F / 255.0F);

                const float creaseMask = Smoothstep(-(kOuterRim + 1.4F), -(kOuterRim + 0.2F), d) *
                                         (1.0F - Smoothstep(-(kOuterRim + 0.3F), -(kOuterRim - 0.5F), d));
                br = br * (1.0F - creaseMask * 0.35F) + (165.0F / 255.0F) * (creaseMask * 0.35F);
                bg = bg * (1.0F - creaseMask * 0.35F) + (138.0F / 255.0F) * (creaseMask * 0.35F);
                bb = bb * (1.0F - creaseMask * 0.35F) + (34.0F / 255.0F) * (creaseMask * 0.35F);

                const float rimMask = Smoothstep(-(kOuterRim + 0.6F), -(kOuterRim - 0.6F), d);
                br = br * (1.0F - rimMask) + (56.0F / 255.0F) * rimMask;
                bg = bg * (1.0F - rimMask) + (50.0F / 255.0F) * rimMask;
                bb = bb * (1.0F - rimMask) + (42.0F / 255.0F) * rimMask;

                const float outA = frameA + sa * (1.0F - frameA);
                if (outA > 0.0001F) {
                    const float invOutA = 1.0F / outA;
                    sr = (br * frameA + sr * sa * (1.0F - frameA)) * invOutA;
                    sg = (bg * frameA + sg * sa * (1.0F - frameA)) * invOutA;
                    sb = (bb * frameA + sb * sa * (1.0F - frameA)) * invOutA;
                    sa = outA;
                }
            }

            if (sa > 0.0005F) {
                const size_t idx = rowBase + static_cast<size_t>(px) * 4U;
                out.Rgba8[idx + 0U] = static_cast<uint8_t>(std::clamp(sr * 255.0F + 0.5F, 0.0F, 255.0F));
                out.Rgba8[idx + 1U] = static_cast<uint8_t>(std::clamp(sg * 255.0F + 0.5F, 0.0F, 255.0F));
                out.Rgba8[idx + 2U] = static_cast<uint8_t>(std::clamp(sb * 255.0F + 0.5F, 0.0F, 255.0F));
                out.Rgba8[idx + 3U] = static_cast<uint8_t>(std::clamp(sa * 255.0F + 0.5F, 0.0F, 255.0F));
            }
        }
    }
    return out;
}

namespace {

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

} // namespace

StarboardCtr::TitleOverlayInputResult Nsmb2NsmbudOverlay::HandleInput(
    const StarboardCtr::TitleOverlayInput& input,
    const Nsmb2UiGuestSnapshot& snap) noexcept {
    StarboardCtr::TitleOverlayInputResult res{};
    mSnap = snap;
    mHudScale = ClampHudScale(input.HudScale);
    mSettingsMenuOpen = input.SettingsMenuOpen;
    mCoopToggleRequested = false;
    mTitleLowerScreenShown = input.LowerScreenShown;
    mTitleFadeAlpha = EffectiveTitleFadeAlpha(input, snap);
    if (snap.Valid && snap.Scene == Nsmb2SceneId::StartUp &&
        snap.CommonWindowState == Nsmb2PanelLifecycle::Closing) {
        if (!mStartUpClosingActive) {
            mStartUpClosingActive = true;
            mStartUpClosingStartedAt = input.Seconds;
        }
        const double dt = std::max(0.0, input.Seconds - mStartUpClosingStartedAt);
        // Smooth 0.14s ramp reaches 1.0 just before AutoModal Rule 2 exits (~9 frames)
        // so the SD card "Please wait..." dialog fades smoothly to black with zero hard cut!
        const float timeRamp = std::clamp(static_cast<float>(dt / 0.14), 0.0F, 1.0F);
        const float animRamp = snap.CommonWindowAnimValid
            ? std::clamp(1.0F - snap.CommonWindowAlpha, 0.0F, 1.0F)
            : 0.0F;
        mTitleFadeAlpha = std::clamp(std::max({mTitleFadeAlpha, timeRamp, animRamp}), 0.0F, 1.0F);
    } else {
        mStartUpClosingActive = false;
    }
    const bool prevPointerDown = mPrevPointerDown;
    mPrevPointerDown = input.PointerDown;

    // Kick off asynchronous background asset preloading on first unblocked
    // HandleInput() (right after boot preparation finishes, during OpeningDemo
    // or Title -- thousands of frames before World 1 Map!) so Frame 1 GPU
    // texture upload takes <1 ms instead of a 582 ms synchronous stall!
    if (!input.Blocked) {
        StartAssetPreload();
    }

    // Suppress LowerHudRegion composition on non-course screens EXCEPT
    // WorldMapHud (which uses LowerHudRegion 6/7 for the transparent floating
    // World Map strip; set cleanly right after ClassifyMode below!).

    // Inspect lower-screen draw probes (<= 4 quads total!).
    bool mario1PSeen = false;
    bool mario2PSeen = false;
    bool worldMapCoinSeen = false;
    bool worldMapStripSeen = false;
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
                worldMapCoinSeen = true;
            }
        } else if (m.Probe == kProbeWorldMapStrip) {
            if (m.Left >= 34.0F && m.Right <= 286.0F &&
                m.Top >= -100.0F && m.Bottom <= 94.0F) {
                worldMapStripSeen = true;
            }
        }
    }
    const bool stripMaskMatched =
        (input.LowerHudMatchedMask & kWorldMapStripRegionMask) != 0U;
    const bool stripComposed = IsWorldMapStripComposed(input);
    const bool stripUncomposed = stripMaskMatched && !input.LowerHudComposedActive;
    const bool worldMapProbeSeen =
        stripComposed || (!stripUncomposed && (worldMapStripSeen || worldMapCoinSeen));

    // Refresh mIs2PCourse authoritatively from snap whenever inside Course (even
    // when HideHud==true or before CourseStarCoinsValid latches), and preserve it
    // on probe-absent HideHud frames when !snap.Valid so 2P D-Pad Up Reserve Item
    // always taps kReserve2P accurately.
    if (snap.Valid && snap.Scene == Nsmb2SceneId::Course) {
        mIs2PCourse = snap.CourseIs2P || snap.NetCoopActive;
    } else if (mario2PSeen && !mario1PSeen) {
        mIs2PCourse = true;
    } else if (mario1PSeen && !mario2PSeen) {
        mIs2PCourse = false;
    } else if (snap.Valid) {
        mIs2PCourse = false;
    }
    const bool is2P = mIs2PCourse;
    mIsMoonCoinCourse = snap.Valid && snap.CourseStarCoinsValid && snap.CourseIsMoonCoin;
    mProbeStarCoinSeen = is2P ? collected2P : collected1P;
    if (snap.Valid && snap.CourseStarCoinsValid) {
        const uint8_t effectiveLive =
            (snap.CourseStarCoinsLiveMask != 0U || snap.CourseStarCoinsSavedMask != 0U)
                ? snap.CourseStarCoinsLiveMask
                : snap.CourseStarCoinsMask;
        for (size_t s = 0U; s < 3U; ++s) {
            const uint8_t bit = static_cast<uint8_t>(1U << s);
            mLiveCollected[s] = ((effectiveLive & bit) != 0U);
            mSavedCollected[s] = ((snap.CourseStarCoinsSavedMask & bit) != 0U);
            mCollected[s] = mLiveCollected[s] || mSavedCollected[s];
        }
    } else {
        mLiveCollected = mProbeStarCoinSeen;
        mSavedCollected = {false, false, false};
        mCollected = mProbeStarCoinSeen;
    }
    const bool courseActiveSeen = mario1PSeen || mario2PSeen ||
                                  (snap.Valid && snap.CourseStarCoinsValid);

    const bool onWorldMap = (snap.Valid && snap.Scene == Nsmb2SceneId::CourseSelect &&
                             !IsPanelVisible(snap.CommonWindowState) &&
                             !IsPanelVisible(snap.CoursePauseTopState)) ||
                            (!snap.Valid && worldMapProbeSeen && !input.LowerHudPresent);
    const bool worldMapWipeActive =
        snap.Valid && (snap.TopWipeActive || snap.BottomWipeActive ||
                       snap.TopWipeClosed || snap.BottomWipeClosed);
    if (!onWorldMap || worldMapWipeActive || input.SettingsMenuOpen || input.Blocked ||
        (!snap.Valid && input.LowerScreenShown) ||
        input.UpperFadeAlpha >= 0.50F) {
        mFullWorldMapOpen = false;
    }

    const uint32_t pressedButtons = input.GuestPadValid ? input.GuestPressed : input.Pressed;
    const uint32_t heldButtons = input.GuestPadValid ? input.GuestHeld : input.Held;

    // Pure state-driven button-release swallow latch on TitleMenu:
    // During live attract playback (TitleAttractDemoState == 3), NSMB2 keeps
    // TitleModeSelect (Solo/Co-op/Options) active on the hidden lower screen,
    // so passing A through would simultaneously click Solo Play and bleed
    // straight into FileSelect. Swallow all buttons/touch during state 3 and
    // trigger OpeningDemoMgr's native fadeout directly via guest state instead,
    // holding the release latch until the Title fade-in finishes and buttons
    // are released.
    const Nsmb2SceneId prevSnapScene = mPrevSnapScene;
    {
        constexpr uint32_t kTitleActionMask =
            B::A | B::B | B::X | B::Y | B::Plus | B::Minus;
        constexpr uint32_t kTitleSwallowMask =
            kTitleActionMask | B::Up | B::Down | B::Left | B::Right;
        if (snap.Valid && snap.Scene == Nsmb2SceneId::TitleMenu) {
            const bool attractPlaying =
                (snap.TitleAttractDemoState == 3U) ||
                (snap.TitleAttractDemoActive && snap.TitleAttractDemoState == 0U);
            const bool attractFlippedOff =
                mPrevTitleAttractActive && !snap.TitleAttractDemoActive;
            const bool fromOpeningDemo =
                (mPrevSnapScene == Nsmb2SceneId::OpeningDemo);
            const bool attractExiting =
                (snap.TitleAttractDemoState == 4U || snap.TitleAttractDemoState == 5U);
            const bool titleWipeOrFade =
                !attractPlaying &&
                (snap.TopWipeActive || snap.BottomWipeActive || mTitleFadeAlpha > 0.01F);

            if (attractPlaying) {
                res.SwallowButtons |= kTitleSwallowMask;
                res.SwallowSticks = true;
                res.SwallowPointer = true;
                const bool skipPressed =
                    !input.Blocked && !input.SettingsMenuOpen &&
                    (((pressedButtons & kTitleActionMask) != 0U) ||
                     (input.PointerDown && !prevPointerDown));
                if (skipPressed) {
                    mTitleAttractSkipRequested = true;
                    mTitleInputSwallowLatch = true;
                }
            } else {
                if (attractFlippedOff || fromOpeningDemo || attractExiting || titleWipeOrFade) {
                    mTitleInputSwallowLatch = true;
                }
                if (mTitleInputSwallowLatch) {
                    const bool fadeFinished =
                        !snap.TitleAttractDemoActive &&
                        !snap.TopWipeActive && !snap.BottomWipeActive &&
                        mTitleFadeAlpha <= 0.01F;
                    const bool buttonsReleased =
                        ((heldButtons & kTitleActionMask) == 0U) &&
                        ((pressedButtons & kTitleActionMask) == 0U) &&
                        !input.PointerDown;
                    if (fadeFinished && buttonsReleased) {
                        mTitleInputSwallowLatch = false;
                    } else {
                        res.SwallowButtons |= kTitleSwallowMask;
                        res.SwallowSticks = true;
                        res.SwallowPointer = true;
                    }
                }
            }
        } else {
            mTitleInputSwallowLatch = false;
            mTitleAttractSkipRequested = false;
        }
        if (snap.Valid) {
            if (static_cast<uint16_t>(snap.Scene) != 0U &&
                snap.Scene != Nsmb2SceneId::Unknown) {
                mPrevSnapScene = snap.Scene;
            }
            mPrevTitleAttractActive =
                (snap.Scene == Nsmb2SceneId::TitleMenu) && snap.TitleAttractDemoActive;
        }
    }

    // Single sideways Joy-Con face buttons (see SetP1SidewaysJoyCon): fresh
    // presses are tracked here so a button already held when a scene starts
    // (A held from entering a course on the map) never takes a new meaning.
    mSidewaysSpinHeld = false;
    mSidewaysReserveHeld = false;
    const bool sidewaysXHeld = mP1Sideways && SidewaysFaceHeld(input, B::X);
    const bool sidewaysAHeld = mP1Sideways && SidewaysFaceHeld(input, B::A);
    const bool sidewaysXFresh = sidewaysXHeld && (mPrevSidewaysFaceMask & B::X) == 0U;
    const bool sidewaysAFresh = sidewaysAHeld && (mPrevSidewaysFaceMask & B::A) == 0U;
    mPrevSidewaysFaceMask = (sidewaysXHeld ? B::X : 0U) | (sidewaysAHeld ? B::A : 0U);

    // Minus (-) toggles the full real 3DS CourseSelect_00 world graph on World Map
    // (decoupled from HideHud so Show HUD = Off never breaks World Map travel!).
    // A single sideways Joy-Con has no Select: its X (top face button) does it.
    if (onWorldMap && !worldMapWipeActive && !input.SettingsMenuOpen && !input.Blocked &&
        (!snap.Valid ? !input.LowerScreenShown : true)) {
        const bool worldMapModal = snap.Valid && (IsPanelVisible(snap.CoursePauseTopState) ||
                                                  IsPanelVisible(snap.CommonWindowState));
        const bool sidewaysToggle = sidewaysXFresh && !worldMapModal && !input.DialogVisible;
        if ((pressedButtons & B::Minus) != 0U || sidewaysToggle) {
            mFullWorldMapOpen = !mFullWorldMapOpen;
            res.SwallowButtons |= sidewaysToggle ? B::X : B::Minus;
            if (mFullWorldMapOpen) {
                mWorldMapCursor = ResolveInitialWorldMapCursor(snap);
            }
        }
    }

    const Nsmb2OverlayMode nextMode = ClassifyMode(
        input, snap, worldMapProbeSeen, courseActiveSeen, mFullWorldMapOpen, prevSnapScene);
    if (nextMode != mMode) {
        mPrevHidHud = (mMode == Nsmb2OverlayMode::CoursePauseHideHud) ||
                      (mMode == Nsmb2OverlayMode::CutsceneClean && mCutsceneHidesHud);
        mPrevMode = mMode;
        mMode = nextMode;
        mModeFrames = 0U;
        mModeEnteredAt = input.Seconds;
        if (mMode == Nsmb2OverlayMode::WorldMapPause) {
            mWorldMapPauseCursor = 0U;
            mPendingPauseButtonId = -1;
            mPauseConfirmSlot = 0xFFU;
        } else if (mMode == Nsmb2OverlayMode::CoursePauseHideHud) {
            mCoursePauseCursor = 0U;
        } else if (mMode == Nsmb2OverlayMode::CourseHud) {
            mCourseHudSeenLowerHud = false;
        }
    } else if (mModeFrames < 0xFFFFFFFFU) {
        ++mModeFrames;
    }

    if (mMode != Nsmb2OverlayMode::CutsceneClean) {
        mCutsceneHidesHud = false;
    }
    if (mMode != Nsmb2OverlayMode::CourseHud) {
        mCourseHudWarmupHide = false;
        mCourseHudSeenLowerHud = false;
    }

    const bool allowWorldMapHold =
        onWorldMap && !stripUncomposed &&
        !(snap.Valid && (snap.TopWipeActive || snap.BottomWipeActive)) &&
        input.UpperFadeAlpha < 0.05F;
    UpdateWorldMapStripPresence(worldMapProbeSeen, allowWorldMapHold);

    // Maintain rock-steady ~50% Pause modal dim scrim across BOTH World Map
    // (Pause / Save / Saving / Progress-Saved) AND Course (Pause / confirm
    // sub-dialogs). Native PauseTop_00 N_Bg_00 is only 25% dim -> complement
    // with 0.66x scrim [alpha ~84 -> 0.75*(1-84/255)=0.50]; when N_Bg_00 is
    // absent -> 1.0x scrim [alpha 128 -> 0.50], giving 1:1 matched dimming
    // with zero brightness jump across bright courses and sub-dialogs!
    const bool modalScrimActive =
        snap.Valid &&
        (snap.Scene == Nsmb2SceneId::CourseSelect ||
         snap.Scene == Nsmb2SceneId::Course ||
         IsCoinRushScene(snap.Scene)) &&
        (mMode == Nsmb2OverlayMode::WorldMapPause ||
         mMode == Nsmb2OverlayMode::CoursePauseHideHud);
    if (modalScrimActive) {
        const float targetScrim =
            IsCoinRushScene(snap.Scene) ? 0.68F : (snap.PauseTopBgVisible ? 0.66F : 1.0F);
        if (mPauseModalScrimAlpha <= 0.01F && mMode == Nsmb2OverlayMode::CoursePauseHideHud) {
            mPauseModalScrimAlpha = targetScrim;
        } else {
            mPauseModalScrimAlpha += (targetScrim - mPauseModalScrimAlpha) * 0.45F;
            if (std::fabs(targetScrim - mPauseModalScrimAlpha) < 0.02F) {
                mPauseModalScrimAlpha = targetScrim;
            }
        }
    } else {
        mPauseModalScrimAlpha = 0.0F;
    }

    // Prevent LowerHudRegion lifting on Title/FileSelect/Option/Shop/CoinRush/
    // FullWorldMap/Pause/Cutscene while permitting CourseHud (Regions 0..2) and
    // WorldMapHud (rounded map-strip card Regions 3..4)!
    if (mMode != Nsmb2OverlayMode::CourseHud && mMode != Nsmb2OverlayMode::WorldMapHud &&
        snap.Valid && snap.Scene != Nsmb2SceneId::Course) {
        res.SuppressLowerHud = true;
    }

    switch (mMode) {
    case Nsmb2OverlayMode::CutsceneClean:
        res.SuppressAutoModal = true;
        mCutsceneHidesHud =
            (snap.Valid && (snap.Scene == Nsmb2SceneId::Course ||
                            snap.Scene == Nsmb2SceneId::CourseIn ||
                            snap.Scene == Nsmb2SceneId::CourseSelect)) ||
            input.UpperFadeAlpha >= 0.85F;
        if (mCutsceneHidesHud) {
            res.HideHud = true;
            res.SuppressLowerHud = true;
        }
        break;

    case Nsmb2OverlayMode::CoursePauseHideHud:
        // Suppress AutoModal (eliminates dark-rim rectangular chrome AND enables
        // SetHideHud(true) to drop upper Coins/Timer/TotalCoins cleanly!).
        // Main Course Pause (Menu2/Menu3) renders 100% natively via DrawNativeCoursePause
        // with zero ScreenRegion bleed; confirm/wait sub-dialogs use DrawPauseCard!
        res.SuppressAutoModal = true;
        res.HideHud = true;
        res.SuppressLowerHud = true;
        if (IsNativeCoursePauseMenu(snap)) {
            const uint8_t btnCount = (snap.CommonWindowLayoutType == 1U) ? 3U : 2U;
            if (snap.CommonWindowState == Nsmb2PanelLifecycle::Opening) {
                mCoursePauseCursor = 0U;
            } else if (snap.CommonWindowState == Nsmb2PanelLifecycle::Active ||
                       snap.CommonWindowState == Nsmb2PanelLifecycle::SubState) {
                if (snap.CommonWindowCursor >= 0 &&
                    snap.CommonWindowCursor < static_cast<int32_t>(btnCount)) {
                    mCoursePauseCursor = static_cast<uint8_t>(snap.CommonWindowCursor);
                }
            }
            if (mCoursePauseCursor >= btnCount) {
                mCoursePauseCursor = 0U;
            }
            if (snap.CommonWindowBtnEnabledValid &&
                (snap.CommonWindowMenuBtnEnabledMask & static_cast<uint8_t>(1U << mCoursePauseCursor)) == 0U) {
                mCoursePauseCursor = 0U;
            }
        }
        RoutePauseCardTouch(input, res);
        break;

    case Nsmb2OverlayMode::WorldMapHud:
        res.SuppressAutoModal = true;
        if (!mHudVis.ShowWorldMap) {
            res.SuppressLowerHud = true;
        }
        if (mHudVis.ShowWorldMap && ShouldShowWorldMapHudBadge() &&
            !input.SettingsMenuOpen && !input.Blocked && input.PointerDown) {
            const auto card = ComputeWorldMapCardLayout(mLastCanvasW, mLastCanvasH, mHudScale);
            const float px = input.PointerX * mLastCanvasW;
            const float py = input.PointerY * mLastCanvasH;
            const float cornerPad = 12.0F * (mLastCanvasH / 720.0F) * mHudScale;
            if (px >= card.OuterCard.X && px <= card.OuterCard.X + card.OuterCard.W + cornerPad &&
                py >= card.OuterCard.Y - cornerPad && py <= card.OuterCard.Y + card.OuterCard.H) {
                res.SwallowPointer = true;
                res.SuppressLowerHud = true;
                mFullWorldMapOpen = true;
                mWorldMapCursor = ResolveInitialWorldMapCursor(snap);
                mMode = Nsmb2OverlayMode::WorldMapFullView;
                mModeEnteredAt = input.Seconds;
            }
        }
        break;

    case Nsmb2OverlayMode::WorldMapFullView: {
        // Full real 3DS CourseSelect_00 world graph with D-Pad/A/B travel + 1:1 touch!
        res.SuppressAutoModal = true;
        res.SuppressLowerHud = true;
        if (!input.SettingsMenuOpen && !input.Blocked) {
            res.SwallowSticks = true;
            res.SwallowButtons |= (B::Up | B::Down | B::Left | B::Right |
                                   B::A | B::B | B::Minus | B::L | B::R | B::ZL | B::ZR |
                                   (mP1Sideways ? B::X : 0U));

            if ((pressedButtons & B::B) != 0U) {
                mFullWorldMapOpen = false;
                mMode = input.HideHud ? Nsmb2OverlayMode::None : Nsmb2OverlayMode::WorldMapHud;
                mModeEnteredAt = input.Seconds;
                break;
            }

            if (mWorldMapCursor >= kWorldNodes.size() || !IsWorldUnlocked(mWorldMapCursor)) {
                mWorldMapCursor = ResolveInitialWorldMapCursor(snap);
            }

            const uint32_t navDir = input.Pressed | input.Repeated;
            const int step = ((navDir & (B::Right | B::Down | B::R | B::ZR)) != 0U) ? 1
                           : (((navDir & (B::Left | B::Up | B::L | B::ZL)) != 0U) ? -1 : 0);
            if (step != 0 && (heldButtons & B::A) == 0U) {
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
                const Nsmb2Point touchPt = ResolveWorldNodeTouchCenter(mWorldMapCursor, mSnap);
                res.GuestTouch = true;
                res.GuestTouchX = static_cast<uint16_t>(std::clamp(touchPt.X, 0.0F, 319.0F) + 0.5F);
                res.GuestTouchY = static_cast<uint16_t>(std::clamp(touchPt.Y, 0.0F, 239.0F) + 0.5F);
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
                    uint8_t bestNode = 0xFFU;
                    float bestDist2 = 28.0F * 28.0F;
                    for (uint8_t i = 0U; i < kWorldNodes.size(); ++i) {
                        if (!IsWorldUnlocked(i)) {
                            continue;
                        }
                        const Nsmb2Point nodePt = ResolveWorldNodeTouchCenter(i, mSnap);
                        const float dx = lx - nodePt.X;
                        const float dy = ly - nodePt.Y;
                        const float d2 = dx * dx + dy * dy;
                        if (d2 <= bestDist2) {
                            bestDist2 = d2;
                            bestNode = i;
                        }
                    }
                    if (bestNode < kWorldNodes.size()) {
                        mWorldMapCursor = bestNode;
                    }
                }
            }
        }
        break;
    }

    case Nsmb2OverlayMode::WorldMapPause: {
        // Unified recentered 4-option World Map Pause menu:
        //   0: Continue (guest button ID 6)
        //   1: Quick Save / Save (guest button ID 8)
        //   2: Switch to Co-op (1P) / Switch to Solo (2P)
        //   3: Quit (guest button ID 10)
        // Swallows Pause navigation/action buttons while open so guest CommonWindowA
        // never moves out of sync; dispatches native options via direct guest state
        // (ZERO timed synthetic button presses!).
        res.SuppressAutoModal = true;
        res.HideHud = true;
        res.SuppressLowerHud = true;
        if (!input.SettingsMenuOpen && !input.Blocked) {
            res.SwallowButtons |= (B::Up | B::Down | B::Left | B::Right |
                                   B::A | B::B | B::Y | B::Plus);
            res.SwallowSticks = true;
            if (snap.CommonWindowState != Nsmb2PanelLifecycle::Closing) {
                const auto activateOption = [&](uint8_t slot) noexcept {
                    mWorldMapPauseCursor = slot;
                    mPauseConfirmSlot = slot;
                    mPauseConfirmFlashAt = input.Seconds;
                    switch (slot) {
                    case 0U:
                        mPendingPauseButtonId = Nsmb2UiOffsets::kCommonWindowBtnIdContinue;
                        res.SoundEffect = StarboardCtr::UiSfxEvent::Confirm;
                        break;
                    case 1U:
                        mPendingPauseButtonId = Nsmb2UiOffsets::kCommonWindowBtnIdSave;
                        res.SoundEffect = StarboardCtr::UiSfxEvent::Confirm;
                        break;
                    case 2U:
                        mCoopToggleRequested = true;
                        break;
                    case 3U:
                        mPendingPauseButtonId = Nsmb2UiOffsets::kCommonWindowBtnIdQuit;
                        res.SoundEffect = StarboardCtr::UiSfxEvent::Confirm;
                        break;
                    default:
                        break;
                    }
                };

                const uint32_t navDir = input.Pressed | input.Repeated;
                if ((navDir & B::Down) != 0U && mWorldMapPauseCursor < 3U) {
                    ++mWorldMapPauseCursor;
                    res.SoundEffect = StarboardCtr::UiSfxEvent::Cursor;
                } else if ((navDir & B::Up) != 0U && mWorldMapPauseCursor > 0U) {
                    --mWorldMapPauseCursor;
                    res.SoundEffect = StarboardCtr::UiSfxEvent::Cursor;
                }

                if ((pressedButtons & B::A) != 0U) {
                    activateOption(mWorldMapPauseCursor);
                } else if (mModeFrames > 0U && (pressedButtons & (B::B | B::Plus)) != 0U) {
                    mPendingPauseButtonId = Nsmb2UiOffsets::kCommonWindowBtnIdContinue;
                    res.SoundEffect = StarboardCtr::UiSfxEvent::Cancel;
                } else if (input.PointerDown &&
                           !(snap.CommonWindowAnimValid && snap.CommonWindowAlpha <= 0.02F)) {
                    const auto layout = ComputePauseMenuLayout(mLastCanvasW, mLastCanvasH);
                    const float px = input.PointerX * mLastCanvasW;
                    const float py = input.PointerY * mLastCanvasH;
                    bool hitBtn = false;
                    for (uint8_t i = 0U; i < 4U; ++i) {
                        const Rect& btn = layout.ButtonRects[i];
                        if (btn.Valid() && px >= btn.X && px <= btn.X + btn.W &&
                            py >= btn.Y && py <= btn.Y + btn.H) {
                            res.SwallowPointer = true;
                            mWorldMapPauseCursor = i;
                            if (!prevPointerDown) {
                                activateOption(i);
                            }
                            hitBtn = true;
                            break;
                        }
                    }
                    if (!hitBtn && layout.PauseCardRect.Valid() &&
                        px >= layout.PauseCardRect.X &&
                        px <= layout.PauseCardRect.X + layout.PauseCardRect.W &&
                        py >= layout.PauseCardRect.Y &&
                        py <= layout.PauseCardRect.Y + layout.PauseCardRect.H) {
                        res.SwallowPointer = true;
                    }
                }
            }
        }
        break;
    }

    case Nsmb2OverlayMode::TitleFade:
        // Keep AutoModal alive while smoothly fading the Title bottom menu or
        // StartUp SD card dialog to black; once StartUp Closing hits full black
        // OR TitleMenu reaches full black (>= 0.95F / Closed wipe), arm
        // SuppressAutoModal and hold an opaque black scrim (alpha = 1.0F) until
        // AutoModal finishes tearing down (!LowerScreenShown) so Choose a file /
        // Title Mode Select can never pop bright for 1 frame!
        if (snap.Valid && snap.Scene == Nsmb2SceneId::StartUp &&
            mTitleFadeAlpha >= 0.99F) {
            res.SuppressAutoModal = true;
        } else if (snap.Valid && snap.Scene == Nsmb2SceneId::TitleMenu &&
                   (snap.TopWipeClosed || snap.BottomWipeClosed || mTitleFadeAlpha >= 0.95F)) {
            mTitleFadeAlpha = 1.0F;
            res.SuppressAutoModal = true;
        }
        break;

    case Nsmb2OverlayMode::CoinRushMenu: {
        // Clean single-screen 16:9 Coin Rush menus: suppress AutoModal completely
        // (eliminating the opaque yellow 4:3 cutout box and Rule 2 -> Rule 5
        // empty-box transitions), lift real 3DS alpha-blended controls via PICA
        // LowerMenuLifts, and map handheld touch 1:1 into 320x240 guest space.
        res.SuppressAutoModal = true;
        res.SuppressLowerHud = true;
        if (snap.Valid) {
            res.LowerMenuLifts = ComputeCoinRushLowerLifts(snap.Scene);
            if (!input.SettingsMenuOpen && !input.Blocked && input.PointerDown) {
                uint16_t tx = 0U;
                uint16_t ty = 0U;
                if (TryMapLowerLiftTouch(res.LowerMenuLifts, input.PointerX, input.PointerY,
                                         mLastCanvasW, mLastCanvasH, tx, ty)) {
                    res.SwallowPointer = true;
                    res.GuestTouch = true;
                    res.GuestTouchX = tx;
                    res.GuestTouchY = ty;
                }
            }
        }
        break;
    }

    case Nsmb2OverlayMode::CourseHud: {
        // Never allow LowerAutoModeRules[5] fallback AutoModal to pop the raw 3DS
        // bottom-screen PlaySceneInfoMeter card into the center of gameplay (e.g.
        // on non-256x512 CJK/fan-translated font sheets, Coin Rush, or transient
        // lower-pass dips).
        res.SuppressAutoModal = true;
        // In Coin Rush gameplay (PlaySceneInfoMeterCoin1P_00 / StreetPass),
        // there is no T_ScoreNumber_00 or P_MarioA lives counter, so lift
        // "Course 1/2/3" (T_World_00) into Top-Left Row 1 (or offscreen when
        // Lives is toggled off, keeping CountsForHudPresence=true so Coins &
        // Timer stay visible!), and lift the StreetPass rival target record card
        // cleanly beneath Top-Right Timer (or Row 1 when Timer is hidden) when
        // Score is enabled.
        const bool isCoinRush = snap.Valid && snap.CourseIsCoinRush;
        const auto topLeftCompact = ComputeTopLeftHudCompactOffsets(
            mHudVis.ShowLives, mHudVis.ShowStarCoins, isCoinRush, mHudVis.ShowCoins);
        // Compact Top-Left Coins (UpperHudRegions[0]: 1P & 2P Coins) and the 2P
        // Coins golden underline (UpperHudRegions[14]: P_Coin2PBase) upward cleanly
        // when Lives and/or Star Coins are hidden, or park both off screen when
        // Coins is hidden.
        res.UpperHudRegionOffsetY[0] = topLeftCompact.CoinsOffsetY;
        res.UpperHudRegionOffsetY[14] = topLeftCompact.CoinsOffsetY;
        if (isCoinRush) {
            res.LowerMenuLifts[0] = mHudVis.ShowLives
                ? ComputeCoinRushCourseHudLift()
                : ComputeHiddenCoinRushCourseHudLift();
            if (mHudVis.ShowScore) {
                res.LowerMenuLifts[1] = ComputeCoinRushTargetRecordLift(mHideTimerForDisplay);
            }
        } else {
            size_t liftSlot = 0U;
            if (!mHudVis.ShowScore) {
                res.LowerMenuLifts[liftSlot++] = ComputeHiddenScoreLift(mIs2PCourse);
            } else if (mHideTimerForDisplay) {
                res.LowerMenuLifts[liftSlot++] = ComputeTopRightScoreLift(mIs2PCourse);
            }
            if (!mHudVis.ShowLives) {
                res.LowerMenuLifts[liftSlot++] = ComputeHiddenLivesLift(mIs2PCourse);
            }
        }
        // Synchronize custom CourseHud (Star Coins + bottom-corner Reserve/P-Meter)
        // to the exact frame native LowerHud (Lives/Score/Coins/Timer) latches after
        // level entry, pipe transitions, or unpause so nothing pops in 1 frame early!
        // Capped at 6 frames so fallback never stays stuck hidden. NEVER set
        // res.HideHud or res.SuppressLowerHud here (HideHud blocks LowerHudCompose).
        const bool prevHideFrame0 = mPrevHidHud && (mModeFrames == 0U);
        if (!prevHideFrame0 && input.LowerHudPresent) {
            mCourseHudSeenLowerHud = true;
        }
        mCourseHudWarmupHide = prevHideFrame0 || (!mCourseHudSeenLowerHud && mModeFrames < 6U);
        break;
    }

    case Nsmb2OverlayMode::None:
    default: {
        // When Show HUD is Off (input.HideHud == true) during active Course or
        // World Map gameplay, keep AutoModal suppressed so neither Coin Rush
        // (no static LowerHudRegion presence anchor) nor World Map return (during
        // the post-course Total Coin tally animation) can ever pop the raw 3DS
        // bottom screen on top of the screen!
        const bool effectiveHideHud = input.HideHud || input.SettingsMenuOpen;
        const bool hiddenCourseGameplay =
            (snap.Valid && snap.Scene == Nsmb2SceneId::Course &&
             !IsPanelVisible(snap.CoursePauseTopState) &&
             !IsPanelVisible(snap.CommonWindowState)) ||
            (!snap.Valid && effectiveHideHud && input.LowerHudPresent &&
             !input.LowerScreenShown && !input.DialogVisible && courseActiveSeen);
        const bool hiddenWorldMapGameplay =
            (snap.Valid && snap.Scene == Nsmb2SceneId::CourseSelect &&
             !IsPanelVisible(snap.CoursePauseTopState) &&
             !IsPanelVisible(snap.CommonWindowState)) ||
            (!snap.Valid && effectiveHideHud && worldMapProbeSeen &&
             !input.LowerHudPresent && !input.LowerScreenShown && !input.DialogVisible);
        if (hiddenCourseGameplay || hiddenWorldMapGameplay) {
            res.SuppressAutoModal = true;
            if (hiddenWorldMapGameplay) {
                res.SuppressLowerHud = true;
            }
        }
        break;
    }
    }

    if (input.SettingsMenuOpen) {
        // Strip gameplay HUD (upper Coins/Timer/TotalCoins + lower Lives/Score/
        // World Map strip) and custom overlay HUD draws cleanly behind the paused
        // Settings panel so HUD elements never leak past or get sliced by panel
        // edges; closing Settings immediately restores everything.
        res.HideHud = true;
        res.SuppressLowerHud = true;
    }

    // Active unpaused gameplay D-Pad Up Reserve Item trigger (decoupled from
    // HideHud and per-element Reserve Item visibility so hiding the HUD NEVER
    // breaks D-Pad Up releasing the stored inventory item!).
    //   - Strip ONLY 3DS DpadUp (B::Up -> HID bit 6) so L-Stick Up enters
    //     doors/vines/up-pipes 100% natively while D-Pad Up NEVER enters doors!
    //   - Trigger P1 Reserve Item cleanly on physical Switch D-Pad Up hold
    //     (pure player-driven pass-through touch, ZERO timers!).
    const bool allowCourseReserveDpadUp =
        !input.SettingsMenuOpen && !input.Blocked &&
        (mMode == Nsmb2OverlayMode::CourseHud ||
         (mMode == Nsmb2OverlayMode::None && input.HideHud &&
          ((snap.Valid && snap.Scene == Nsmb2SceneId::Course &&
            !IsPanelVisible(snap.CoursePauseTopState) &&
            !IsPanelVisible(snap.CommonWindowState) &&
            !snap.TopWipeActive && !snap.TopWipeClosed &&
            input.UpperFadeAlpha < 0.05F) ||
           (!snap.Valid && input.LowerHudPresent && !input.LowerScreenShown &&
            !input.DialogVisible && input.UpperFadeAlpha < 0.05F && courseActiveSeen))));
    // Single sideways Joy-Con in active course gameplay: X = Drop Reserve Item
    // (stripped from the guest so it never Runs / throws a Fireball) and A =
    // Spin Jump (stripped from the guest; the caller mirrors it into R, so SL /
    // SR keep spinning and SL + SR stays the 2P Bubble). B stays Jump and Swim,
    // Y stays Run / Fireball / Grab. Toad Houses keep A as a plain Jump.
    const bool inToadHouse = mSnap.Valid && mSnap.IsToadHouse;
    const bool sidewaysCourse = mP1Sideways && allowCourseReserveDpadUp && !input.DialogVisible;
    if (!sidewaysXHeld) {
        mSidewaysReserveLatch = false;
    } else if (sidewaysXFresh && sidewaysCourse) {
        mSidewaysReserveLatch = true;
    }
    if (!sidewaysAHeld) {
        mSidewaysSpinLatch = false;
    } else if (sidewaysAFresh && sidewaysCourse && !inToadHouse) {
        mSidewaysSpinLatch = true;
    }
    // A latched button stays hidden from the guest until released (also if
    // the course pauses meanwhile), so it never reaches the pause menu as A / X.
    if (mSidewaysReserveLatch) {
        res.SwallowButtons |= B::X;
    }
    if (mSidewaysSpinLatch) {
        res.SwallowButtons |= B::A;
    }
    mSidewaysReserveHeld = mSidewaysReserveLatch && sidewaysCourse;
    mSidewaysSpinHeld = mSidewaysSpinLatch && sidewaysCourse;

    const bool fullReserveActive =
        allowCourseReserveDpadUp && !mP1Sideways &&
        IsFullControllerReserveTriggerHeld(input, mReserveItemTrigger);
    if (fullReserveActive || mSidewaysReserveHeld) {
        if (fullReserveActive) {
            switch (mReserveItemTrigger) {
            case Nsmb2ReserveItemTrigger::DpadUp:
                res.SwallowButtons |= B::Up;
                break;
            case Nsmb2ReserveItemTrigger::StickUp:
                res.SwallowSticks = true;
                break;
            case Nsmb2ReserveItemTrigger::Minus:
                res.SwallowButtons |= B::Minus;
                break;
            case Nsmb2ReserveItemTrigger::R3:
                break;
            }
        }
        if (!inToadHouse) {
            res.GuestTouch = true;
            if (mSnap.Valid && mSnap.CourseIsCoinRush) {
                res.GuestTouchX = kReserveCoinRushTouchX;
                res.GuestTouchY = kReserveCoinRushTouchY;
            } else {
                res.GuestTouchX = mIs2PCourse ? kReserve2PTouchX : kReserve1PTouchX;
                res.GuestTouchY = mIs2PCourse ? kReserve2PTouchY : kReserve1PTouchY;
            }
        }
    }

    return res;
}

void Nsmb2NsmbudOverlay::RoutePauseCardTouch(
    const StarboardCtr::TitleOverlayInput& input,
    StarboardCtr::TitleOverlayInputResult& res) noexcept {
    if (input.SettingsMenuOpen || input.Blocked || !input.PointerDown ||
        !IsPanelVisible(mSnap.CommonWindowState) ||
        mSnap.CommonWindowState == Nsmb2PanelLifecycle::Closing ||
        (mSnap.CommonWindowAnimValid && mSnap.CommonWindowAlpha <= 0.02F)) {
        return;
    }
    const float px = input.PointerX * mLastCanvasW;
    const float py = input.PointerY * mLastCanvasH;
    if (IsNativeCoursePauseMenu(mSnap)) {
        const uint8_t btnCount = (mSnap.CommonWindowLayoutType == 1U) ? 3U : 2U;
        const auto courseLayout = ComputeCoursePauseLayout(mLastCanvasW, mLastCanvasH, btnCount);
        // Exact 3DS CommonWindowA N_BtnAll_02..04 touch Y centers (120 - y_bclan):
        //   Menu2: y=+29 -> 91, y=-17 -> 137
        //   Menu3: y=+50 -> 70, y=+4 -> 116, y=-42 -> 162
        constexpr std::array<uint16_t, 2> kMenu2TouchY = {91U, 137U};
        constexpr std::array<uint16_t, 3> kMenu3TouchY = {70U, 116U, 162U};
        for (uint8_t i = 0U; i < btnCount; ++i) {
            const Rect& btn = courseLayout.ButtonRects[i];
            if (btn.Valid() && px >= btn.X && px <= btn.X + btn.W &&
                py >= btn.Y && py <= btn.Y + btn.H) {
                res.SwallowPointer = true;
                const bool enabled = !mSnap.CommonWindowBtnEnabledValid ||
                    (mSnap.CommonWindowMenuBtnEnabledMask & static_cast<uint8_t>(1U << i)) != 0U;
                if (enabled) {
                    res.GuestTouch = true;
                    res.GuestTouchX = 160U;
                    res.GuestTouchY = (btnCount == 3U) ? kMenu3TouchY[i] : kMenu2TouchY[i];
                }
                return;
            }
        }
        if (courseLayout.PauseCardRect.Valid() &&
            px >= courseLayout.PauseCardRect.X &&
            px <= courseLayout.PauseCardRect.X + courseLayout.PauseCardRect.W &&
            py >= courseLayout.PauseCardRect.Y &&
            py <= courseLayout.PauseCardRect.Y + courseLayout.PauseCardRect.H) {
            res.SwallowPointer = true;
        }
        return;
    }
    const auto layout = ComputePauseMenuLayout(mLastCanvasW, mLastCanvasH);
    const Rect inner = ComputePauseCardInnerRect(layout.PauseCardRect);
    if (!inner.Valid()) {
        return;
    }
    if (px >= inner.X && px <= inner.X + inner.W &&
        py >= inner.Y && py <= inner.Y + inner.H) {
        res.SwallowPointer = true;
        const float u = std::clamp((px - inner.X) / inner.W, 0.0F, 1.0F);
        const float v = std::clamp((py - inner.Y) / inner.H, 0.0F, 1.0F);
        const float lx = kPauseSrcLeft + u * (kPauseSrcRight - kPauseSrcLeft);
        const float ly = kPauseSrcTop + v * (kPauseSrcBottom - kPauseSrcTop);
        res.GuestTouch = true;
        res.GuestTouchX = static_cast<uint16_t>(std::clamp(lx + 0.5F, 0.0F, 319.0F));
        res.GuestTouchY = static_cast<uint16_t>(std::clamp(ly + 0.5F, 0.0F, 239.0F));
    }
}

bool Nsmb2NsmbudOverlay::Visible() const noexcept {
    switch (mMode) {
    case Nsmb2OverlayMode::WorldMapHud:
    case Nsmb2OverlayMode::CourseHud:
        return !mSettingsMenuOpen;
    case Nsmb2OverlayMode::WorldMapFullView:
    case Nsmb2OverlayMode::WorldMapPause:
    case Nsmb2OverlayMode::TitleFade:
        return true;
    case Nsmb2OverlayMode::CoursePauseHideHud:
        return IsPanelVisible(mSnap.CommonWindowState) ||
               (mSnap.Valid && mSnap.Scene == Nsmb2SceneId::CourseSelect &&
                IsPanelVisible(mSnap.CoursePauseTopState));
    case Nsmb2OverlayMode::CutsceneClean:
        // ScBoot / ScStartUp upper screen is always pure black on 3DS hardware;
        // cover any 1-frame shared-VRAM lower-screen leak while CommonWindowA
        // is Hidden or Opening (Active/Closing StartUp dialogs run in None/TitleFade).
        return mSnap.Valid &&
               (mSnap.Scene == Nsmb2SceneId::Boot || mSnap.Scene == Nsmb2SceneId::StartUp);
    case Nsmb2OverlayMode::None:
    default:
        return false;
    }
}

Nsmb2NsmbudOverlay::PreloadedAssetBundle
Nsmb2NsmbudOverlay::BuildPreloadedAssetBundle() noexcept {
    PreloadedAssetBundle bundle{};
    bundle.ReserveRing = BuildReserveRingPixels();
    bundle.PauseCardBg = BuildNsmb2PauseCardBgPixels(512U, 364U);
    bundle.PauseCardBgCompact = BuildNsmb2PauseCardBgPixels(512U, 252U);
    bundle.PauseCardFrame = BuildNsmb2PauseCardFramePixels();

    DarcArchiveCache cache{};
    bundle.StarCoinSlot = LoadDarcBclimPixels(
        cache, "Layout/MapSceneTop.arc", "ft_StarCoinNo_00.bclim", 128U);
    bundle.StarCoinGold = LoadDarcBclimPixels(
        cache, "Layout/StarCoin_00.arc", "km_StarCoin40_00.bclim", 128U);
    bundle.MoonCoinGold = LoadDarcBclimPixels(
        cache, "Layout/StarCoin_00.arc", "km_MoonCoin40_00.bclim", 128U);

    // Real NSMB2 CommonWindowA 3DS Pause button slices colorized with exact
    // CommonWindowA_00.bclyt CLYT Black=(114,61,10) / White=(255,255,255).
    if (auto px = LoadDarcBclimPixels(
            cache, "Layout/CommonWindowA.arc", "tt_WhiteButtonB_L_00.bclim", 256U);
        px.has_value()) {
        ApplyClytBlackWhiteColors(px->Rgba8, 114U, 61U, 10U, 255U, 255U, 255U);
        bundle.PauseBtnLeft = std::move(px);
    }
    if (auto px = LoadDarcBclimPixels(
            cache, "Layout/CommonWindowA.arc", "tt_WhiteButtonB_C_00.bclim", 256U);
        px.has_value()) {
        ApplyClytBlackWhiteColors(px->Rgba8, 114U, 61U, 10U, 255U, 255U, 255U);
        bundle.PauseBtnCenter = std::move(px);
    }
    if (auto px = LoadDarcBclimPixels(
            cache, "Layout/CommonWindowA.arc", "os_CoinRushSelectCursor_01.bclim", 64U);
        px.has_value()) {
        ApplyClytBlackWhiteColors(px->Rgba8, 110U, 70U, 0U, 110U, 70U, 0U);
        bundle.SelectCursorCorner = std::move(px);
    }

    // Preload all 6 StockIcon.arc Reserve Item .bclim sprites + 2 PlaySceneTop.arc
    // P-Meter .bclim sprites on the background preload thread (zero frame hitch!).
    static constexpr std::array<std::string_view, kReserveIconCount> kStockIconNames = {{
        "tt_FireFlower_00.bclim",
        "tt_GoldenFlower_00.bclim",
        "tt_Kinoko_00.bclim",
        "tt_MameKinoko_00.bclim",
        "tt_Konoha_00.bclim",
        "ft_Star_00.bclim",
    }};
    for (size_t i = 0U; i < kReserveIconCount; ++i) {
        bundle.ReserveIcons[i] = LoadDarcBclimPixels(
            cache, "Layout/StockIcon.arc", kStockIconNames[i], 128U);
    }
    bundle.PMeterTriangle = LoadDarcBclimPixels(
        cache, "Layout/PlaySceneTop.arc", "ft_TailMeterTriangle_00.bclim", 128U);
    bundle.PMeterP = LoadDarcBclimPixels(
        cache, "Layout/PlaySceneTop.arc", "ft_TailMeterP_00.bclim", 128U);
    bundle.RadarMario = LoadDarcBclimPixels(
        cache, "Layout/PlaySceneMarioIcon.arc", "tt_IconMario_00.bclim", 128U);
    bundle.RadarLuigi = LoadDarcBclimPixels(
        cache, "Layout/PlaySceneLuijiIcon.arc", "tt_LuijiSide_00.bclim", 128U);
    bundle.RadarFlag = LoadDarcBclimPixels(
        cache, "Layout/Flag.arc", "tt_FlagBeta2_00.bclim", 128U);
    bundle.RadarBowser = LoadDarcBclimPixels(
        cache, "Layout/PlaySceneRadar.arc", "tr_KuppaFront_00.bclim", 128U);
    bundle.CoinIcon = LoadDarcBclimPixels(
        cache, "Layout/TotalCoin.arc", "os_TotalCoin32_00.bclim", 128U);
    return bundle;
}

void Nsmb2NsmbudOverlay::StartAssetPreload() noexcept {
    if (mSkipAssetLoadForTest) {
        return;
    }
    PreloadState expected = PreloadState::Idle;
    if (!mPreloadState.compare_exchange_strong(expected, PreloadState::Running,
                                               std::memory_order_acq_rel)) {
        return;
    }
    mPreloadedBundle = std::make_unique<PreloadedAssetBundle>();
    try {
        mPreloadThread = std::thread([this]() noexcept {
            *mPreloadedBundle = BuildPreloadedAssetBundle();
            mPreloadState.store(PreloadState::Ready, std::memory_order_release);
        });
    } catch (...) {
        mPreloadedBundle.reset();
        mPreloadState.store(PreloadState::Idle, std::memory_order_release);
    }
}

void Nsmb2NsmbudOverlay::JoinPreloadThread() noexcept {
    if (mPreloadThread.joinable()) {
        mPreloadThread.join();
    }
}

void Nsmb2NsmbudOverlay::UploadPreloadedBundle(PreloadedAssetBundle& bundle) noexcept {
    const auto upload = [](uint32_t& tex, std::optional<StarboardCtr::TitleOverlayPixels>& px) {
        if (px.has_value() && !px->Rgba8.empty() && px->Width > 0U && px->Height > 0U) {
            tex = StarboardCtr::RegisterTitleOverlayTextureMove(
                tex, std::move(px->Rgba8), px->Width, px->Height);
        }
    };
    upload(mTexStarCoinSlot, bundle.StarCoinSlot);
    upload(mTexStarCoinGold, bundle.StarCoinGold);
    upload(mTexMoonCoinGold, bundle.MoonCoinGold);
    upload(mTexReserveRing, bundle.ReserveRing);
    upload(mTexPauseCardBg, bundle.PauseCardBg);
    upload(mTexPauseCardBgCompact, bundle.PauseCardBgCompact);
    upload(mTexPauseCardFrame, bundle.PauseCardFrame);
    upload(mTexPauseBtnLeft, bundle.PauseBtnLeft);
    upload(mTexPauseBtnCenter, bundle.PauseBtnCenter);
    upload(mTexSelectCursorCorner, bundle.SelectCursorCorner);
    for (size_t i = 0U; i < kReserveIconCount; ++i) {
        upload(mTexReserveIcons[i], bundle.ReserveIcons[i]);
    }
    upload(mTexPMeterTriangle, bundle.PMeterTriangle);
    upload(mTexPMeterP, bundle.PMeterP);
    upload(mTexRadarMario, bundle.RadarMario);
    upload(mTexRadarLuigi, bundle.RadarLuigi);
    upload(mTexRadarFlag, bundle.RadarFlag);
    upload(mTexRadarBowser, bundle.RadarBowser);
    upload(mTexCoinIcon, bundle.CoinIcon);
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

    const PreloadState st = mPreloadState.load(std::memory_order_acquire);
    if (st == PreloadState::Running || st == PreloadState::Ready) {
        JoinPreloadThread();
        if (mPreloadedBundle != nullptr) {
            UploadPreloadedBundle(*mPreloadedBundle);
            mPreloadedBundle.reset();
        }
        mPreloadState.store(PreloadState::Consumed, std::memory_order_release);
        return;
    }

    // Synchronous fallback (e.g., renderer generation reset after initial upload).
    auto bundle = BuildPreloadedAssetBundle();
    UploadPreloadedBundle(bundle);
    mPreloadState.store(PreloadState::Consumed, std::memory_order_release);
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
    if (mMode == Nsmb2OverlayMode::CutsceneClean) {
        if (mSnap.Valid &&
            (mSnap.Scene == Nsmb2SceneId::Boot || mSnap.Scene == Nsmb2SceneId::StartUp)) {
            canvas.FillRect({0.0F, 0.0F, w, h}, Rgba(0, 0, 0, 255));
        }
        return;
    }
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
        DrawPauseCard(canvas, seconds);
        break;
    case Nsmb2OverlayMode::TitleFade:
        DrawTitleFade(canvas);
        break;
    default:
        break;
    }
}

void Nsmb2NsmbudOverlay::DrawCourseHud(Canvas& canvas, double seconds) noexcept {
    if (mSettingsMenuOpen) {
        return;
    }
    // Single-frame lockstep with native LowerHud (Lives/Score/Coins/Timer).
    if (mCourseHudWarmupHide) {
        return;
    }
    // Toad's House Clean HUD: hide the 3 empty Star Coin slots AND Reserve
    // medallion(s) completely so only Lives + Coins (top-left) and flush-right
    // Score (top-right via UpperDrawProbe 2) stay visible!
    if (mSnap.Valid && mSnap.IsToadHouse) {
        return;
    }
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float hs = mHudScale;
    const float scale = h / 240.0F;
    const float s = h / 720.0F;
    const float sHud = s * hs;

    const bool showStarCoins = mHudVis.ShowStarCoins;
    const bool showReserve = mHudVis.ShowReserveItem;
    const bool showPMeter = mHudVis.ShowPMeter;
    if (!showStarCoins && !showReserve && !showPMeter) {
        return;
    }

    // 1. Precompute Top-Left Row 2 Star/Moon Coin slot geometry & Bottom-Corner
    //    NSMBUD 1P/2P Reserve Item medallion geometry, emitting batched passes
    //    grouped by texture binding for minimal DrawCmd switches.
    //    BOTH 1P and 2P render all 3 Star/Moon Coins uniformly here so:
    //      - Uncollected:       dashed empty slot ring
    //      - Previously saved:  translucent gold Star/Moon Coin over subtle ring
    //      - Collected this run: full 100% opaque bright gold Star/Moon Coin!
    const uint32_t diskFill = Rgba(18, 22, 30, 64);
    const uint32_t savedDiskFill = Rgba(18, 22, 30, 56);
    const uint32_t shadowTint = Rgba(12, 10, 6, 110);
    const uint32_t ringTint = Rgba(248, 244, 226, 148);
    const uint32_t savedRingTint = Rgba(248, 244, 226, 86);
    const uint32_t savedCoinTint = Rgba(255, 246, 200, 142);
    const float shadowOffY = std::max(1.0F, scale * 0.35F * hs);
    const uint32_t coinTex =
        (mIsMoonCoinCourse && mTexMoonCoinGold != 0U) ? mTexMoonCoinGold : mTexStarCoinGold;

    std::array<Nsmb2StarCoinSlotRect, 3> slotGeom{};
    std::array<bool, 3> drawUncollected{};
    std::array<bool, 3> drawCollectedIcon{};
    if (showStarCoins) {
        const float starCoinOffsetY = ComputeTopLeftHudCompactOffsets(
            mHudVis.ShowLives, mHudVis.ShowStarCoins,
            mSnap.Valid && mSnap.CourseIsCoinRush, mHudVis.ShowCoins).StarCoinsOffsetY;
        for (size_t i = 0U; i < 3U; ++i) {
            slotGeom[i] = ComputeStarCoinSlotRect(i, w, h, mIs2PCourse, hs, starCoinOffsetY);
            if (mCollected[i]) {
                drawCollectedIcon[i] = true;
            } else {
                drawUncollected[i] = true;
            }
        }
    }

    const uint8_t medallionCount = showReserve ? (mIs2PCourse ? 2U : 1U) : 0U;
    std::array<Rect, 2U> reserveRects{};
    std::array<int, 2U> reserveIconIdx{{-1, -1}};
    std::array<bool, 2U> reserveOccupied{{false, false}};
    for (uint8_t p = 0U; p < medallionCount; ++p) {
        reserveRects[p] = ComputeReserveBoxRect(w, h, mIs2PCourse, p, hs);
        if (mSnap.Valid && mSnap.ReserveItemValid) {
            const uint8_t rawId = (p == 0U) ? mSnap.ReserveItemP1 : mSnap.ReserveItemP2;
            reserveIconIdx[p] = ReserveIconIndexForItemId(rawId);
            reserveOccupied[p] = (reserveIconIdx[p] >= 0);
        }
    }

    // Pass 1 (FontAtlas): Star Coin backing disks + Bottom-Corner Reserve medallion wells.
    const float fallbackStroke = std::max(1.5F, scale * 0.58F * hs);
    if (showStarCoins) {
        for (size_t i = 0U; i < 3U; ++i) {
            const auto& g = slotGeom[i];
            const float radius = g.Diameter * 0.5F;
            if (drawCollectedIcon[i]) {
                const bool liveNow = mLiveCollected[i];
                if (!liveNow) {
                    canvas.FillCircle(g.CenterX, g.CenterY, radius * 0.88F, savedDiskFill);
                }
                if (coinTex == 0U) {
                    canvas.FillCircle(g.CenterX, g.CenterY, radius * 0.88F,
                                      liveNow ? kColCoinGold : Rgba(250, 200, 32, 165));
                }
            } else if (drawUncollected[i]) {
                canvas.FillCircle(g.CenterX, g.CenterY, radius * 0.88F, diskFill);
                if (mTexStarCoinSlot == 0U) {
                    canvas.StrokeCircle(g.CenterX, g.CenterY, radius * 0.84F, ringTint, fallbackStroke);
                }
            }
        }
    }
    for (uint8_t p = 0U; p < medallionCount; ++p) {
        const Rect& r = reserveRects[p];
        const float cx = r.X + r.W * 0.5F;
        const float cy = r.Y + r.H * 0.5F;
        const float outerR = r.W * 0.5F;
        // Soft glass backing well (slightly darker when empty, subtle contrast well when populated).
        canvas.FillCircle(cx, cy, outerR * 0.84F,
                          reserveOccupied[p] ? Rgba(16, 20, 32, 108) : Rgba(18, 24, 36, 134));
    }

    // Pass 2 (mTexStarCoinSlot): uncollected AND subtle backing ring behind
    // previously-saved (not yet collected this run) Star Coins so translucent
    // saved coins read unmistakably distinct from solid this-run gold coins!
    if (showStarCoins && mTexStarCoinSlot != 0U) {
        for (size_t i = 0U; i < 3U; ++i) {
            const bool isSavedOnly = drawCollectedIcon[i] && !mLiveCollected[i];
            if (!drawUncollected[i] && !isSavedOnly) {
                continue;
            }
            const auto& g = slotGeom[i];
            const float radius = g.Diameter * 0.5F;
            const Rect shadowRect{g.CenterX - radius, g.CenterY - radius + shadowOffY,
                                  g.Diameter, g.Diameter};
            const Rect iconRect{g.CenterX - radius, g.CenterY - radius,
                                g.Diameter, g.Diameter};
            if (drawUncollected[i]) {
                canvas.Image(mTexStarCoinSlot, shadowRect, 0.0F, 0.0F, 1.0F, 1.0F, shadowTint);
                canvas.Image(mTexStarCoinSlot, iconRect, 0.0F, 0.0F, 1.0F, 1.0F, ringTint);
            } else {
                canvas.Image(mTexStarCoinSlot, iconRect, 0.0F, 0.0F, 1.0F, 1.0F, savedRingTint);
            }
        }
    }

    // Pass 3 (coinTex): overlay-drawn collected Star/Moon Coin icons (both 1P & 2P).
    if (showStarCoins && coinTex != 0U) {
        for (size_t i = 0U; i < 3U; ++i) {
            if (!drawCollectedIcon[i]) {
                continue;
            }
            const auto& g = slotGeom[i];
            const float radius = g.Diameter * 0.5F;
            const Rect coinRect{g.CenterX - radius, g.CenterY - radius, g.Diameter, g.Diameter};
            if (mLiveCollected[i]) {
                const Rect shRect{coinRect.X, coinRect.Y + shadowOffY, coinRect.W, coinRect.H};
                canvas.Image(coinTex, shRect, 0.0F, 0.0F, 1.0F, 1.0F, shadowTint);
                canvas.Image(coinTex, coinRect, 0.0F, 0.0F, 1.0F, 1.0F, kColWhite);
            } else {
                canvas.Image(coinTex, coinRect, 0.0F, 0.0F, 1.0F, 1.0F, savedCoinTint);
            }
        }
    }

    // Pass 4 (StockIcon .bclim sprites): crisp independent P1 & P2 Reserve Item artwork!
    for (uint8_t p = 0U; p < medallionCount; ++p) {
        const int idx = reserveIconIdx[p];
        if (idx < 0 || idx >= static_cast<int>(kReserveIconCount)) {
            continue;
        }
        const uint32_t iconTex = mTexReserveIcons[static_cast<size_t>(idx)];
        const Rect& r = reserveRects[p];
        const float cx = r.X + r.W * 0.5F;
        const float cy = r.Y + r.H * 0.5F;
        const float iconSz = r.W * 0.72F;
        if (iconTex != 0U) {
            canvas.Image(iconTex,
                         {cx - iconSz * 0.5F, cy - iconSz * 0.5F + shadowOffY, iconSz, iconSz},
                         0.0F, 0.0F, 1.0F, 1.0F, Rgba(12, 10, 8, 140));
            canvas.Image(iconTex,
                         {cx - iconSz * 0.5F, cy - iconSz * 0.5F, iconSz, iconSz},
                         0.0F, 0.0F, 1.0F, 1.0F, kColWhite);
        } else {
            // Host-test vector fallback when .bclim assets are disabled.
            static constexpr std::array<uint32_t, kReserveIconCount> kFallbackItemCols = {{
                Rgba(248, 92, 32, 255),  // Fire Flower
                Rgba(255, 214, 52, 255), // Gold Flower
                Rgba(228, 42, 36, 255),  // Mushroom
                Rgba(72, 168, 252, 255), // Mini Mushroom
                Rgba(218, 128, 44, 255), // Super Leaf
                Rgba(255, 232, 64, 255), // Star
            }};
            canvas.FillCircle(cx, cy, iconSz * 0.38F, kFallbackItemCols[static_cast<size_t>(idx)]);
        }
    }

    // Pass 5 (mTexReserveRing / 2P player-colored rings): silky SDF gold rim (1P)
    // or Mario Red / Luigi Green colored rings (2P).
    for (uint8_t p = 0U; p < medallionCount; ++p) {
        const Rect& r = reserveRects[p];
        const float cx = r.X + r.W * 0.5F;
        const float cy = r.Y + r.H * 0.5F;
        const float outerR = r.W * 0.5F;
        const uint32_t ringCol = !mIs2PCourse
            ? kColWhite
            : ((p == 0U) ? Rgba(255, 92, 82, 255) : Rgba(74, 224, 106, 255));
        if (mTexReserveRing != 0U) {
            const float texSpan = r.W / 0.875F;
            canvas.Image(mTexReserveRing,
                         {cx - texSpan * 0.5F, cy - texSpan * 0.5F, texSpan, texSpan},
                         0.0F, 0.0F, 1.0F, 1.0F, ringCol);
            if (mIs2PCourse) {
                const uint32_t accentCol = (p == 0U)
                    ? Rgba(228, 38, 32, 240)
                    : Rgba(38, 186, 68, 240);
                canvas.StrokeCircle(cx, cy, outerR * 0.90F, accentCol, std::max(1.5F, 2.2F * sHud));
            }
        } else {
            const uint32_t strokeCol = !mIs2PCourse
                ? Rgba(248, 210, 74, 240)
                : ((p == 0U) ? Rgba(228, 38, 32, 245) : Rgba(38, 186, 68, 245));
            canvas.StrokeCircle(cx, cy, outerR * 0.90F, strokeCol, std::max(2.0F, 3.6F * sHud));
        }
    }

    // Pass 6 (FontAtlas): compact Switch D-Pad Up cross badges docked on the
    // medallion rim (1P/P1 bottom-right rim, 2P P2 mirrored bottom-left rim) +
    // subtle 2P M / L corner tags.
    for (uint8_t p = 0U; p < medallionCount; ++p) {
        const Rect& r = reserveRects[p];
        const float cx = r.X + r.W * 0.5F;
        const float cy = r.Y + r.H * 0.5F;
        const float outerR = r.W * 0.5F;
        const bool isRightCorner = (mIs2PCourse && p == 1U);
        const float badgeR =
            (mIs2PCourse ? kReserveDpadBadgeRadius2P : kReserveDpadBadgeRadius1P) * scale * hs;
        const float badgeCx = isRightCorner
            ? (cx - outerR * 0.72F)
            : (cx + outerR * 0.72F);
        const float badgeCy = cy + outerR * 0.72F;
        DrawReserveHintBadge(canvas, ReserveBadgeKind(p), badgeCx, badgeCy, badgeR, sHud, 0.98F);

        if (mIs2PCourse) {
            const float tagR = 4.2F * scale * hs;
            const float tagCx = isRightCorner
                ? (cx + outerR * 0.72F)
                : (cx - outerR * 0.72F);
            const float tagCy = cy - outerR * 0.72F;
            const uint32_t tagFill = (p == 0U) ? Rgba(224, 38, 32, 245) : Rgba(36, 176, 68, 245);
            const std::string_view tagText = (p == 0U) ? "M" : "L";
            canvas.FillCircle(tagCx, tagCy + 0.8F * sHud, tagR, Rgba(12, 14, 20, 150));
            canvas.FillCircle(tagCx, tagCy, tagR, tagFill);
            canvas.StrokeCircle(tagCx, tagCy, tagR, Rgba(255, 250, 232, 235), std::max(1.0F, 1.0F * sHud));
            const float fSz = tagR * 1.38F;
            canvas.TextCentered(Font::Title, fSz, tagCx, tagCy, kColWhite, tagText);
        }
    }

    // Pass 7: Slim, borderless, auto-hide P-Meter beside each player's bottom-corner
    // Reserve medallion. Hidden completely at idle (Charge == 0 && !Flashing && !Flying)
    // so it never clutters the corner; appears cleanly without any dark pill backing
    // as soon as Mario or Luigi charges P-speed, reaches full P-speed, or flies!
    if (showPMeter && mSnap.Valid && mSnap.PMeterValid) {
        const auto drawBorderlessPMeter = [&](uint8_t playerIdx) noexcept {
            const Nsmb2PMeterState& pm = mSnap.PMeters[playerIdx];
            if (!pm.Visible || !pm.Active) {
                return;
            }
            const Rect box = ComputePMeterRect(w, h, mIs2PCourse, playerIdx, hs);
            const float rowCy = box.Y + box.H * 0.5F;
            const bool flashBright = !pm.Flashing || (std::fmod(seconds * 12.0, 2.0) < 1.0);
            const float shDy = std::max(1.0F, 1.2F * sHud);
            const uint32_t dropShadow = Rgba(10, 12, 18, 175);

            const float pIconSz = box.H * 0.96F;
            const float arrowsAvailW = std::max(12.0F, box.W - pIconSz - 2.0F * sHud);
            const float triPitch = arrowsAvailW / 6.0F;
            const float triSz = std::min(box.H * 0.78F, triPitch * 0.96F);
            const uint32_t litTriCol = pm.Flashing
                ? (flashBright ? Rgba(255, 232, 74, 255) : Rgba(255, 255, 255, 255))
                : Rgba(255, 252, 232, 255);
            const uint32_t dimTriCol = Rgba(210, 218, 232, 115);

            for (uint8_t b = 0U; b < 6U; ++b) {
                const bool lit = (pm.LitBars > b);
                const float ax = box.X + (static_cast<float>(b) + 0.5F) * triPitch;
                if (mTexPMeterTriangle != 0U) {
                    canvas.Image(mTexPMeterTriangle,
                                 {ax - triSz * 0.5F, rowCy - triSz * 0.5F + shDy, triSz, triSz},
                                 0.0F, 0.0F, 1.0F, 1.0F, dropShadow);
                    canvas.Image(mTexPMeterTriangle,
                                 {ax - triSz * 0.5F, rowCy - triSz * 0.5F, triSz, triSz},
                                 0.0F, 0.0F, 1.0F, 1.0F, lit ? litTriCol : dimTriCol);
                } else {
                    const float half = triSz * 0.44F;
                    canvas.FillTriangle(ax - half, rowCy - half + shDy,
                                        ax + half, rowCy + shDy,
                                        ax - half, rowCy + half + shDy,
                                        dropShadow);
                    canvas.FillTriangle(ax - half, rowCy - half,
                                        ax + half, rowCy,
                                        ax - half, rowCy + half,
                                        lit ? litTriCol : dimTriCol);
                }
            }

            const float pCx = box.X + box.W - pIconSz * 0.5F;
            const bool pLit = pm.Flashing || (pm.LitBars >= 7U);
            const uint32_t pCol = pLit
                ? (flashBright ? Rgba(255, 228, 64, 255) : Rgba(255, 255, 255, 255))
                : Rgba(210, 218, 232, 130);
            if (mTexPMeterP != 0U) {
                canvas.Image(mTexPMeterP,
                             {pCx - pIconSz * 0.5F, rowCy - pIconSz * 0.5F + shDy, pIconSz, pIconSz},
                             0.0F, 0.0F, 1.0F, 1.0F, dropShadow);
                canvas.Image(mTexPMeterP,
                             {pCx - pIconSz * 0.5F, rowCy - pIconSz * 0.5F, pIconSz, pIconSz},
                             0.0F, 0.0F, 1.0F, 1.0F, pCol);
            } else {
                canvas.FillCircle(pCx, rowCy + shDy, pIconSz * 0.44F, dropShadow);
                canvas.FillCircle(pCx, rowCy, pIconSz * 0.44F,
                                  pLit ? Rgba(236, 170, 24, 240) : Rgba(46, 52, 68, 175));
                const float pfSz = pIconSz * 0.68F;
                canvas.TextCentered(Font::Title, pfSz, pCx, rowCy, pCol, "P");
            }
        };

        drawBorderlessPMeter(0U);
        if (mIs2PCourse) {
            drawBorderlessPMeter(1U);
        }
    }
}

void Nsmb2NsmbudOverlay::DrawWorldMapHud(Canvas& canvas, double /*seconds*/) noexcept {
    // CourseSelect_00 P_MapBace card & nodes/paths are lifted directly by PICA
    // LowerHudRegions 3 & 4. Gate (-) strictly on strip probe presence, HUD toggle,
    // & open wipes so (-) never floats alone when the World Map strip is hidden!
    if (mSettingsMenuOpen || !mHudVis.ShowWorldMap || !ShouldShowWorldMapHudBadge()) {
        return;
    }
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const float sHud = s * mHudScale;

    const auto card = ComputeWorldMapCardLayout(w, h, mHudScale);
    const Rect& m = card.MapScreenRect;
    const float glyphSz = std::max(14.0F, 18.0F * sHud);
    const Nsmb2Point badgeCenter = ComputeWorldMapMinusBadgeCenter(m, h, mHudScale);
    DrawCompactSwitchBadge(canvas, WorldMapToggleBadgeButton(), badgeCenter.X, badgeCenter.Y,
                           glyphSz, sHud, 1.0F);
}

void Nsmb2NsmbudOverlay::DrawWorldMapFullView(Canvas& canvas, double seconds) noexcept {
    // Full real 3DS CourseSelect_00 world graph (320x240) presented cleanly with
    // soft backdrop vignette outside the screen rect, subtle golden selection ring
    // over the highlighted 3DS World medallion, and minimal Switch footer hints!
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const float dt = std::max(0.020F, static_cast<float>(seconds - mModeEnteredAt));
    const float t = EaseOutQuad(dt / 0.06F);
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
        const Nsmb2Point ringPt = ResolveWorldNodeRingCenter(mWorldMapCursor, mSnap);
        const float ncx = mapRect.X + (ringPt.X / 320.0F) * mapRect.W;
        const float ncy = mapRect.Y + (ringPt.Y / 240.0F) * mapRect.H;
        const float pulse = 0.5F + 0.5F * static_cast<float>(std::sin(seconds * 7.0));
        const float ringR = (26.5F + 2.0F * pulse) * (mapRect.H / 240.0F);
        canvas.StrokeCircle(ncx, ncy, ringR + 1.5F * s, ScaleAlpha(Rgba(120, 56, 8, 220), t), std::max(3.0F, 5.5F * s));
        canvas.StrokeCircle(ncx, ncy, ringR, ScaleAlpha(kColCoinGold, t), std::max(2.0F, 3.5F * s));
    }

    // Minimal Switch button hint pill directly underneath the real 3DS screen,
    // sized dynamically from measured localized labels so all 11 languages fit cleanly!
    const float pillH = 38.0F * s;
    const float gSz = 18.0F * s;
    const float fSz = 15.5F * s;
    const float pairGap = 20.0F * s;
    const float glyphW = gSz * 1.04F + 6.0F * s;
    const auto tsChoose = canvas.MeasureText(Font::Text, fSz, str.ChooseWorldHint);
    const auto tsTravel = canvas.MeasureText(Font::Text, fSz, str.TravelHint);
    const auto tsClose = canvas.MeasureText(Font::Text, fSz, str.CloseHint);
    const float contentW = gSz * 1.10F + (glyphW + tsChoose.W) + pairGap +
                           (glyphW + tsTravel.W) + pairGap + (glyphW + tsClose.W);
    const float pillW = std::min(w - 32.0F * s, std::max(360.0F * s, contentW + 44.0F * s));
    const Rect pill{(w - pillW) * 0.5F, mapRect.Y + mapRect.H + 16.0F * s, pillW, pillH};
    canvas.FillRect(pill, ScaleAlpha(Rgba(18, 22, 32, 212), t), pillH * 0.5F);
    canvas.StrokeRect(pill, ScaleAlpha(Rgba(246, 198, 48, 190), t), pillH * 0.5F, std::max(1.2F, 1.6F * s));

    const float fcy = pill.Y + pill.H * 0.5F;
    float fx = pill.X + std::max(16.0F * s, (pill.W - contentW) * 0.5F);
    canvas.ButtonGlyph(B::Left, fx + gSz * 0.52F, fcy, gSz, t);
    fx += gSz * 1.10F;
    fx += DrawSwitchHintPair(canvas, B::Right, str.ChooseWorldHint, fx, fcy, gSz, fSz, kColWhite, s, t) + pairGap;
    fx += DrawSwitchHintPair(canvas, B::A, str.TravelHint, fx, fcy, gSz, fSz, kColWhite, s, t) + pairGap;
    (void)DrawSwitchHintPair(canvas, B::B, str.CloseHint, fx, fcy, gSz, fSz, kColWhite, s, t);
}

void Nsmb2NsmbudOverlay::DrawPauseCardBackground(
    Canvas& canvas, const Rect& card, float s, float animAlpha, bool compact) const noexcept {
    const bool useCompact = compact && (mTexPauseCardBgCompact != 0U);
    const uint32_t tex = useCompact ? mTexPauseCardBgCompact : mTexPauseCardBg;
    if (tex != 0U) {
        const float texInnerH = useCompact ? 240.0F : 352.0F;
        const float padX = card.W * (6.0F / 500.0F);
        const float padTop = card.H * (4.0F / texInnerH);
        const float padBot = card.H * (8.0F / texInnerH);
        canvas.Image(tex,
                     {card.X - padX, card.Y - padTop, card.W + 2.0F * padX, card.H + padTop + padBot},
                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, animAlpha));
    } else {
        const float rad = std::max(8.0F, 12.0F * s);
        canvas.FillRect({card.X, card.Y + 3.0F * s, card.W, card.H},
                        ScaleAlpha(Rgba(12, 10, 8, 128), animAlpha), rad);
        canvas.FillRect(card, ScaleAlpha(Rgba(255, 236, 44, 255), animAlpha), rad);
        canvas.StrokeRect(card, ScaleAlpha(Rgba(56, 50, 42, 255), animAlpha),
                          rad, std::max(3.0F, 4.5F * s));
    }
}

void Nsmb2NsmbudOverlay::DrawPausePillButtons(
    Canvas& canvas, const PausePillButtonSpec* buttons, size_t count,
    float cardH, float s, float animAlpha,
    std::string_view lang, float cursorPulse) const noexcept {
    if (buttons == nullptr || count == 0U) {
        return;
    }

    // Batched multi-pass rendering across all vertically disjoint Pause pills:
    //   Pass 1: all mTexPauseBtnLeft left & right caps (1 bind instead of 2*N!)
    //   Pass 2: all mTexPauseBtnCenter stretched centers (1 bind instead of N!)
    //   Pass 3: all FontAtlas text shadows, CJK outlines, and gold labels (1 bind!)
    //   Pass 4: selected button's 4 mTexSelectCursorCorner brackets (1 bind!)
    // Cuts a 4-button Pause card from 18 ImGui DrawCmds down to 5 (-72%) with
    // 100% pixel-identical Z-order and visuals!
    if (mTexPauseBtnLeft != 0U && mTexPauseBtnCenter != 0U) {
        for (size_t i = 0U; i < count; ++i) {
            const auto& btn = buttons[i];
            const Rect& pill = btn.Pill;
            const float capW = std::min(pill.H * 0.5F, pill.W * 0.25F);
            const uint32_t tint = ScaleAlpha(btn.Disabled ? Rgba(200, 200, 200, 255) : kColWhite, animAlpha);
            canvas.Image(mTexPauseBtnLeft, {pill.X, pill.Y, capW, pill.H},
                         0.0F, 0.0F, 0.98F, 1.0F, tint);
            canvas.Image(mTexPauseBtnLeft, {pill.X + pill.W - capW, pill.Y, capW, pill.H},
                         0.98F, 0.0F, 0.0F, 1.0F, tint);
        }
        for (size_t i = 0U; i < count; ++i) {
            const auto& btn = buttons[i];
            const Rect& pill = btn.Pill;
            const float capW = std::min(pill.H * 0.5F, pill.W * 0.25F);
            const uint32_t tint = ScaleAlpha(btn.Disabled ? Rgba(200, 200, 200, 255) : kColWhite, animAlpha);
            canvas.Image(mTexPauseBtnCenter, {pill.X + capW, pill.Y, pill.W - 2.0F * capW, pill.H},
                         0.25F, 0.0F, 0.75F, 1.0F, tint);
        }
    } else {
        for (size_t i = 0U; i < count; ++i) {
            const auto& btn = buttons[i];
            const Rect& pill = btn.Pill;
            const float pRad = pill.H * 0.48F;
            canvas.FillRect({pill.X, pill.Y + 2.5F * s, pill.W, pill.H},
                            ScaleAlpha(Rgba(114, 61, 10, 110), animAlpha), pRad);
            canvas.FillRect(pill,
                            ScaleAlpha(btn.Disabled ? Rgba(208, 206, 200, 255) : Rgba(255, 255, 254, 255), animAlpha),
                            pRad);
            canvas.StrokeRect(pill, ScaleAlpha(Rgba(148, 128, 108, 215), animAlpha),
                              pRad, std::max(1.5F, 1.8F * s));
        }
    }

    // Pass 3 (FontAtlas): centered NSMB2 MarioFont32 gold labels (or muted gray
    // 160,160,160 matching CommonWindowA_00_Ng.bclan when disabled) with drop shadow.
    const bool isCjk = IsCjkLanguage(lang);
    const float shadowDy = std::max(1.5F, 2.0F * (cardH / 204.0F));
    const float cjkOut = std::max(1.5F, 2.2F * s);
    for (size_t i = 0U; i < count; ++i) {
        const auto& btn = buttons[i];
        const Rect& pill = btn.Pill;
        const float capW = std::min(pill.H * 0.5F, pill.W * 0.25F);
        const float contentCy = pill.Y + pill.H * 0.425F;
        const float sidePad = capW * 0.72F;
        const float availTextW = std::max(40.0F, pill.W - 2.0F * sidePad);
        float fontSz = pill.H * 0.56F;
        const auto ts = canvas.MeasureText(Font::Title, fontSz, btn.Label);
        if (ts.W > availTextW && ts.W > 1.0F) {
            fontSz *= (availTextW / ts.W);
        }
        const auto origin = MeasureCenteredTextOrigin(
            canvas, Font::Title, fontSz, btn.Label, pill.X + pill.W * 0.5F, contentCy);
        const float textX = origin.X;
        const float textY = origin.Y;
        canvas.Text(Font::Title, fontSz, textX, textY + shadowDy,
                    ScaleAlpha(Rgba(0, 0, 0, btn.Disabled ? 56 : 88), animAlpha), btn.Label);
        if (isCjk) {
            const uint32_t outlineCol = ScaleAlpha(Rgba(30, 22, 14, btn.Disabled ? 160 : 240), animAlpha);
            for (const auto& d : std::array<std::pair<float, float>, 8>{{
                     {-cjkOut, 0.0F}, {cjkOut, 0.0F}, {0.0F, -cjkOut}, {0.0F, cjkOut},
                     {-cjkOut * 0.7F, -cjkOut * 0.7F}, {cjkOut * 0.7F, -cjkOut * 0.7F},
                     {-cjkOut * 0.7F, cjkOut * 0.7F}, {cjkOut * 0.7F, cjkOut * 0.7F}}}) {
                canvas.Text(Font::Title, fontSz, textX + d.first, textY + d.second, outlineCol, btn.Label);
            }
        }
        const uint32_t textCol = btn.Disabled ? Rgba(160, 160, 160, 255) : Rgba(255, 215, 0, 255);
        canvas.Text(Font::Title, fontSz, textX, textY, ScaleAlpha(textCol, animAlpha), btn.Label);
    }

    // Pass 4 (mTexSelectCursorCorner / FontAtlas fallback): native NSMB2 golden-
    // brown corner selection brackets on the active enabled option.
    for (size_t i = 0U; i < count; ++i) {
        const auto& btn = buttons[i];
        if (!btn.Selected || btn.Disabled) {
            continue;
        }
        const Rect& pill = btn.Pill;
        const float expand = (1.5F + 2.2F * cursorPulse + 3.0F * btn.SlotFlash) * s;
        const float cSz = std::max(16.0F, pill.H * 0.34F);
        const float l = pill.X - expand;
        const float t = pill.Y - expand * 0.6F;
        const float r = pill.X + pill.W + expand;
        const float b = pill.Y + pill.H - pill.H * 0.10F + expand * 0.6F;
        if (mTexSelectCursorCorner != 0U) {
            const uint32_t cTint = ScaleAlpha(kColWhite, animAlpha);
            canvas.Image(mTexSelectCursorCorner, {l, t, cSz, cSz}, 0.0F, 0.0F, 1.0F, 1.0F, cTint);
            canvas.Image(mTexSelectCursorCorner, {r - cSz, t, cSz, cSz}, 1.0F, 0.0F, 0.0F, 1.0F, cTint);
            canvas.Image(mTexSelectCursorCorner, {l, b - cSz, cSz, cSz}, 0.0F, 1.0F, 1.0F, 0.0F, cTint);
            canvas.Image(mTexSelectCursorCorner, {r - cSz, b - cSz, cSz, cSz}, 1.0F, 1.0F, 0.0F, 0.0F, cTint);
        } else {
            canvas.StrokeRect({l, t, r - l, b - t},
                              ScaleAlpha(Rgba(110, 70, 0, 240), animAlpha),
                              pill.H * 0.45F, std::max(2.5F, 3.5F * s));
        }
    }
}

std::string Nsmb2NsmbudOverlay::FormatCourseLabel(
    uint8_t world, uint8_t stage, std::string_view lang) noexcept {
    const auto tr = [&](std::string_view key) noexcept -> std::string_view {
        const char* t = TranslateNsmb2UiText(key, lang);
        return (t != nullptr && t[0] != '\0') ? std::string_view(t) : key;
    };

    std::string out;
    out.reserve(32U);
    out.append(tr("World"));
    out.push_back(' ');

    if (world <= 5U) {
        out.push_back(static_cast<char>('1' + world));
    } else if (world == 6U) {
        out.append(tr("Mushroom"));
    } else if (world == 7U) {
        out.append(tr("Flower"));
    } else if (world == 8U) {
        out.append(tr("Star"));
    } else {
        out.push_back('?');
    }

    out.push_back('-');
    if (stage <= 6U) {
        out.push_back(static_cast<char>('1' + stage));
    } else if (stage == 7U) {
        out.push_back('A');
    } else if (stage == 8U) {
        out.push_back('B');
    } else if (stage == 9U) {
        if (world == 5U) {
            out.append(tr("Castle")); // World 6 Final Bowser's Castle (6-10.sarc)
        } else {
            out.push_back('C');
        }
    } else if (stage == 11U) {
        out.append(tr("Ghost"));
    } else if (stage == 13U) {
        out.append(tr("Tower"));
    } else if (stage == 15U) {
        out.append(tr("Castle"));
    } else if (stage == 23U) {
        out.append(tr("Cannon"));
    } else if (stage == 28U) {
        out.append(tr("Rainbow"));
    } else {
        out.pop_back(); // Omit trailing '-' for Toad Houses / unknown stage IDs.
    }
    return out;
}

void Nsmb2NsmbudOverlay::DrawPauseModalScrim(
    Canvas& canvas, float scrimAlpha) const noexcept {
    if (scrimAlpha <= 0.01F) {
        return;
    }
    const uint8_t a = static_cast<uint8_t>(std::clamp(scrimAlpha * 128.0F + 0.5F, 0.0F, 136.0F));
    canvas.FillRect({0.0F, 0.0F, canvas.Width(), canvas.Height()}, Rgba(6, 10, 22, a), 0.0F);
}

void Nsmb2NsmbudOverlay::DrawCoursePauseInfoStrip(
    Canvas& canvas, uint8_t btnCount, float animAlpha, float s,
    std::string_view lang) const noexcept {
    // Borderless NSMBU-Deluxe course info footer directly beneath the yellow
    // Course Pause card: surfaces every piece of original 3DS bottom-screen
    // PlaySceneInfoMeter info missing or hidden during Course Pause (Course
    // Name, 3 Star/Moon Coins, Best Coin Record, Reserve Item medallion(s),
    // and live PlaySceneRadar course progress bar) using original 3DS .bclim
    // sprites + crisp outlined MarioFont32 with ZERO dark backing box!
    if (!mSnap.Valid || mSnap.Scene != Nsmb2SceneId::Course || mSnap.IsToadHouse ||
        animAlpha <= 0.02F) {
        return;
    }
    const float w = canvas.Width();
    const float h = canvas.Height();
    const bool isThreeBtn = (btnCount == 3U);
    const bool showProgress = mSnap.CourseProgressValid && mSnap.CourseProgressVisible;
    const auto info = ComputeCoursePauseInfoLayout(w, h, showProgress, btnCount);
    const auto tr = [&](std::string_view key) noexcept -> std::string_view {
        const char* t = TranslateNsmb2UiText(key, lang);
        return (t != nullptr && t[0] != '\0') ? std::string_view(t) : key;
    };
    const auto drawOutlinedTitle = [&](float fontSz, float x, float y,
                                       uint32_t col, std::string_view text) noexcept {
        const float out = std::max(1.2F, 1.6F * s);
        const uint32_t outCol = ScaleAlpha(Rgba(14, 16, 26, 215), animAlpha);
        const uint32_t shCol = ScaleAlpha(Rgba(6, 8, 14, 165), animAlpha);
        canvas.Text(Font::Title, fontSz, x, y + 2.2F * s, shCol, text);
        canvas.Text(Font::Title, fontSz, x - out, y, outCol, text);
        canvas.Text(Font::Title, fontSz, x + out, y, outCol, text);
        canvas.Text(Font::Title, fontSz, x, y - out, outCol, text);
        canvas.Text(Font::Title, fontSz, x, y + out, outCol, text);
        canvas.Text(Font::Title, fontSz, x, y, ScaleAlpha(col, animAlpha), text);
    };

    // 1. Row 1 (Meta strip): [Course Name]  [3 Star/Moon Coins]  [Best Coins]  [Reserve Item(s)]
    if (info.HeaderBand.Valid()) {
        const Rect& meta = info.HeaderBand;
        const float cy = meta.Y + meta.H * 0.5F;
        const float maxRowW = std::max(320.0F * s, w - 72.0F * s);

        const bool hasCourseName = mSnap.CourseInfoValid;
        const std::string stageLabel = hasCourseName
            ? FormatCourseLabel(mSnap.CourseWorld, mSnap.CourseStage, lang)
            : std::string{};
        float titleSz = (isThreeBtn ? 28.0F : 32.0F) * s;
        float titleW = 0.0F;
        if (hasCourseName && !stageLabel.empty()) {
            const float maxTitleW = 320.0F * s;
            auto ts = canvas.MeasureText(Font::Title, titleSz, stageLabel);
            if (ts.W > maxTitleW && ts.W > 1.0F) {
                titleSz *= (maxTitleW / ts.W);
                ts = canvas.MeasureText(Font::Title, titleSz, stageLabel);
            }
            titleW = ts.W;
        }

        const bool hasStarCoins = mSnap.CourseStarCoinsValid || mCollected[0] || mCollected[1] || mCollected[2];
        const float coinDiam = (isThreeBtn ? 40.0F : 46.0F) * s;
        const float coinGap = 7.0F * s;
        const float coinsW = hasStarCoins ? (3.0F * coinDiam + 2.0F * coinGap) : 0.0F;

        const bool hasBest = mSnap.CourseInfoValid && !mSnap.CourseIsCoinRush;
        char bestBuf[48]{};
        std::string_view bestStr{};
        float bestSz = (isThreeBtn ? 24.0F : 27.5F) * s;
        const float bestIconSz = (isThreeBtn ? 28.0F : 32.0F) * s;
        const float bestIconGap = 8.0F * s;
        float bestW = 0.0F;
        if (hasBest) {
            const std::string_view bestLbl = tr("Best");
            if (mSnap.CourseBestCoins > 0U) {
                std::snprintf(bestBuf, sizeof(bestBuf), "%.*s %u",
                              static_cast<int>(bestLbl.size()), bestLbl.data(),
                              static_cast<unsigned>(mSnap.CourseBestCoins));
            } else {
                std::snprintf(bestBuf, sizeof(bestBuf), "%.*s --",
                              static_cast<int>(bestLbl.size()), bestLbl.data());
            }
            bestStr = bestBuf;
            const float maxBestTextW = 210.0F * s;
            auto bts = canvas.MeasureText(Font::Title, bestSz, bestStr);
            if (bts.W > maxBestTextW && bts.W > 1.0F) {
                bestSz *= (maxBestTextW / bts.W);
                bts = canvas.MeasureText(Font::Title, bestSz, bestStr);
            }
            bestW = bestIconSz + bestIconGap + bts.W;
        }

        const bool hasReserve = mSnap.ReserveItemValid;
        const uint8_t reserveCount = (mIs2PCourse || mSnap.CourseIs2P) ? 2U : 1U;
        const float resDiam = (isThreeBtn ? 46.0F : 54.0F) * s;
        const float resGap = 10.0F * s;
        const float reserveW = hasReserve
            ? (static_cast<float>(reserveCount) * resDiam +
               static_cast<float>(reserveCount - 1U) * resGap)
            : 0.0F;

        const uint32_t itemCount =
            (titleW > 0.0F ? 1U : 0U) +
            (coinsW > 0.0F ? 1U : 0U) +
            (bestW > 0.0F ? 1U : 0U) +
            (reserveW > 0.0F ? 1U : 0U);
        const float contentSum = titleW + coinsW + bestW + reserveW;
        float groupGap = (isThreeBtn ? 26.0F : 34.0F) * s;
        if (itemCount > 1U) {
            const float gaps = static_cast<float>(itemCount - 1U);
            if (contentSum + gaps * groupGap > maxRowW) {
                groupGap = std::max(12.0F * s, (maxRowW - contentSum) / gaps);
            }
        }
        const float totalRowW = contentSum + (itemCount > 1U ? static_cast<float>(itemCount - 1U) * groupGap : 0.0F);
        float cursorX = (w - totalRowW) * 0.5F;
        const float shDy = std::max(1.2F, 1.8F * s);

        // 1a. Course Name (e.g. "World 1-Castle")
        if (titleW > 0.0F) {
            const float ty = MeasureCenteredTextOrigin(
                canvas, Font::Title, titleSz, stageLabel, 0.0F, cy).Y;
            drawOutlinedTitle(titleSz, cursorX, ty, Rgba(255, 250, 224, 255), stageLabel);
            cursorX += titleW + groupGap;
        }

        // 1b. 3 Original 3DS Star/Moon Coins (uncollected / translucent-saved / opaque-live)
        if (coinsW > 0.0F) {
            const uint32_t coinTex =
                (mIsMoonCoinCourse && mTexMoonCoinGold != 0U) ? mTexMoonCoinGold : mTexStarCoinGold;
            for (size_t i = 0U; i < 3U; ++i) {
                const float ccx = cursorX + coinDiam * 0.5F + static_cast<float>(i) * (coinDiam + coinGap);
                const float r = coinDiam * 0.5F;
                const Rect cr{ccx - r, cy - r, coinDiam, coinDiam};
                const bool live = mLiveCollected[i];
                const bool saved = mSavedCollected[i];
                if (!live) {
                    canvas.FillCircle(ccx, cy, r * 0.86F, ScaleAlpha(Rgba(12, 16, 26, 86), animAlpha));
                    if (mTexStarCoinSlot != 0U) {
                        canvas.Image(mTexStarCoinSlot,
                                     {cr.X, cr.Y + shDy, cr.W, cr.H},
                                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(Rgba(10, 10, 8, 120), animAlpha));
                        canvas.Image(mTexStarCoinSlot, cr, 0.0F, 0.0F, 1.0F, 1.0F,
                                     ScaleAlpha(saved ? Rgba(248, 244, 226, 92) : Rgba(248, 244, 226, 190), animAlpha));
                    } else {
                        canvas.StrokeCircle(ccx, cy, r * 0.84F,
                                            ScaleAlpha(Rgba(248, 244, 226, 190), animAlpha), std::max(1.4F, 1.8F * s));
                    }
                }
                if (live || saved) {
                    if (coinTex != 0U) {
                        if (live) {
                            canvas.Image(coinTex, {cr.X, cr.Y + shDy, cr.W, cr.H},
                                         0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(Rgba(10, 10, 8, 135), animAlpha));
                        }
                        const uint32_t tint = ScaleAlpha(live ? kColWhite : Rgba(255, 246, 200, 148), animAlpha);
                        canvas.Image(coinTex, cr, 0.0F, 0.0F, 1.0F, 1.0F, tint);
                    } else {
                        canvas.FillCircle(ccx, cy, r * 0.84F,
                                          ScaleAlpha(live ? kColCoinGold : Rgba(250, 200, 32, 152), animAlpha));
                    }
                }
            }
            cursorX += coinsW + groupGap;
        }

        // 1c. Best Coin Record (original 3DS gold coin + "Best 142")
        if (bestW > 0.0F) {
            const Rect iconRect{cursorX, cy - bestIconSz * 0.5F, bestIconSz, bestIconSz};
            if (mTexCoinIcon != 0U) {
                canvas.Image(mTexCoinIcon, {iconRect.X, iconRect.Y + shDy, iconRect.W, iconRect.H},
                             0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(Rgba(10, 10, 8, 140), animAlpha));
                canvas.Image(mTexCoinIcon, iconRect, 0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, animAlpha));
            } else {
                const float coinR = bestIconSz * 0.44F;
                const float coinCx = iconRect.X + iconRect.W * 0.5F;
                canvas.FillCircle(coinCx, cy + shDy, coinR, ScaleAlpha(Rgba(10, 10, 8, 130), animAlpha));
                canvas.FillCircle(coinCx, cy, coinR, ScaleAlpha(Rgba(252, 208, 42, 255), animAlpha));
                canvas.StrokeCircle(coinCx, cy, coinR, ScaleAlpha(Rgba(158, 96, 12, 240), animAlpha), std::max(1.0F, 1.5F * s));
            }
            const float bestTextX = cursorX + bestIconSz + bestIconGap;
            const float bestTextY = MeasureCenteredTextOrigin(
                canvas, Font::Title, bestSz, bestStr, 0.0F, cy).Y;
            drawOutlinedTitle(bestSz, bestTextX, bestTextY, Rgba(255, 224, 92, 255), bestStr);
            cursorX += bestW + groupGap;
        }

        // 1d. Reserve Item medallion(s) (original 3DS StockIcon sprite + crisp gold/2P ring + D-Pad Up rim badge)
        if (reserveW > 0.0F) {
            const bool is2P = (reserveCount == 2U);
            for (uint8_t p = 0U; p < reserveCount; ++p) {
                const float rx = cursorX + static_cast<float>(p) * (resDiam + resGap);
                const float rcx = rx + resDiam * 0.5F;
                const float rcy = cy;
                const float outerR = resDiam * 0.5F;
                const uint8_t rawId = (p == 0U) ? mSnap.ReserveItemP1 : mSnap.ReserveItemP2;
                const int iconIdx = ReserveIconIndexForItemId(rawId);
                const bool occupied = (iconIdx >= 0 && iconIdx < static_cast<int>(kReserveIconCount));

                canvas.FillCircle(rcx, rcy, outerR * 0.84F,
                                  ScaleAlpha(occupied ? Rgba(16, 20, 32, 112) : Rgba(18, 24, 36, 134), animAlpha));
                if (occupied) {
                    const uint32_t iconTex = mTexReserveIcons[static_cast<size_t>(iconIdx)];
                    const float iconSz = resDiam * 0.72F;
                    if (iconTex != 0U) {
                        canvas.Image(iconTex,
                                     {rcx - iconSz * 0.5F, rcy - iconSz * 0.5F + shDy, iconSz, iconSz},
                                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(Rgba(12, 10, 8, 140), animAlpha));
                        canvas.Image(iconTex,
                                     {rcx - iconSz * 0.5F, rcy - iconSz * 0.5F, iconSz, iconSz},
                                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, animAlpha));
                    } else {
                        canvas.FillCircle(rcx, rcy, iconSz * 0.36F, ScaleAlpha(kColCoinGold, animAlpha));
                    }
                }
                const uint32_t ringCol = !is2P
                    ? kColWhite
                    : ((p == 0U) ? Rgba(255, 92, 82, 255) : Rgba(74, 224, 106, 255));
                if (mTexReserveRing != 0U) {
                    const float texSpan = resDiam / 0.875F;
                    canvas.Image(mTexReserveRing,
                                 {rcx - texSpan * 0.5F, rcy - texSpan * 0.5F, texSpan, texSpan},
                                 0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(ringCol, animAlpha));
                } else {
                    const uint32_t strokeCol = !is2P
                        ? Rgba(248, 210, 74, 240)
                        : ((p == 0U) ? Rgba(228, 38, 32, 245) : Rgba(38, 186, 68, 245));
                    canvas.StrokeCircle(rcx, rcy, outerR * 0.90F, ScaleAlpha(strokeCol, animAlpha),
                                        std::max(1.8F, 2.6F * s));
                }
                if (p == 0U || is2P) {
                    const float badgeR = 8.0F * s;
                    DrawReserveHintBadge(canvas, ReserveBadgeKind(p),
                                         rcx + outerR * 0.72F, rcy + outerR * 0.72F,
                                         badgeR, s, animAlpha * 0.96F);
                }
            }
        }
    }

    // 2. Row 2: Original 3DS Course Progress Bar (Start -> Checkpoint Flag -> Mario/Luigi -> Goal/Bowser)
    if (showProgress && info.ProgressTrack.Valid()) {
        const Rect& trk = info.ProgressTrack;
        const float trkCy = trk.Y + trk.H * 0.5F;
        const float trkRad = trk.H * 0.5F;
        const float shDy = std::max(1.4F, 2.0F * s);

        // Soft drop shadow + translucent bright pill track directly over dimmed course (ZERO dark box!)
        canvas.FillRect({trk.X, trk.Y + shDy, trk.W, trk.H},
                        ScaleAlpha(Rgba(6, 8, 14, 155), animAlpha), trkRad);
        canvas.FillRect(trk, ScaleAlpha(Rgba(235, 240, 252, 92), animAlpha), trkRad);

        // Warm gold fill up to furthest active player
        const float leadProg = mSnap.CourseP2ProgressValid
            ? std::max(mSnap.CourseP1Progress, mSnap.CourseP2Progress)
            : mSnap.CourseP1Progress;
        const float fillW = std::clamp(leadProg, 0.0F, 1.0F) * trk.W;
        if (fillW > 2.0F * s) {
            canvas.FillRect({trk.X, trk.Y, fillW, trk.H},
                            ScaleAlpha(Rgba(255, 214, 52, 245), animAlpha), trkRad);
        }
        canvas.StrokeRect(trk, ScaleAlpha(Rgba(20, 24, 38, 210), animAlpha),
                          trkRad, std::max(1.2F, 1.6F * s));

        // Subtle 3DS course-meter notch ticks along the track
        for (uint32_t t = 1U; t < 10U; ++t) {
            const float tx = trk.X + (static_cast<float>(t) * 0.1F) * trk.W;
            canvas.FillRect({tx - 0.8F * s, trk.Y + 1.5F * s, 1.6F * s, trk.H - 3.0F * s},
                            ScaleAlpha(Rgba(24, 28, 42, 96), animAlpha), 0.5F * s);
        }

        // Start cap dot (left end)
        const float startX = trk.X;
        const float goalX = trk.X + trk.W;
        canvas.FillCircle(startX, trkCy + shDy, 8.5F * s, ScaleAlpha(Rgba(6, 8, 14, 150), animAlpha));
        canvas.FillCircle(startX, trkCy, 8.5F * s, ScaleAlpha(Rgba(250, 252, 255, 248), animAlpha));
        canvas.StrokeCircle(startX, trkCy, 8.5F * s, ScaleAlpha(Rgba(26, 32, 48, 235), animAlpha),
                            std::max(1.4F, 2.2F * s));

        // Checkpoint Flag along the track (original 3DS Flag.arc sprite when available)
        if (mSnap.CourseHasMidFlag) {
            const float flagX = trk.X + std::clamp(mSnap.CourseMidFlagProgress, 0.06F, 0.94F) * trk.W;
            if (mTexRadarFlag != 0U) {
                const float flagH = (isThreeBtn ? 46.0F : 54.0F) * s;
                const float flagW = flagH * 0.5F;
                const Rect fr{flagX - flagW * 0.28F, trkCy - flagH * 0.86F, flagW, flagH};
                canvas.Image(mTexRadarFlag, {fr.X + 1.4F * s, fr.Y + shDy, fr.W, fr.H},
                             0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(Rgba(8, 10, 16, 145), animAlpha));
                const uint32_t flagTint = mSnap.CourseMidFlagReached
                    ? ScaleAlpha(kColWhite, animAlpha)
                    : ScaleAlpha(Rgba(168, 178, 196, 215), animAlpha);
                canvas.Image(mTexRadarFlag, fr, 0.0F, 0.0F, 1.0F, 1.0F, flagTint);
            } else {
                const float fTop = trkCy - 24.0F * s;
                const float fBot = trkCy + 6.0F * s;
                canvas.FillRect({flagX - 1.5F * s, fTop, 3.0F * s, fBot - fTop},
                                ScaleAlpha(Rgba(242, 246, 255, 240), animAlpha), 1.0F * s);
                const uint32_t flagCol = mSnap.CourseMidFlagReached
                    ? Rgba(244, 62, 52, 255)
                    : Rgba(175, 188, 210, 225);
                canvas.FillTriangle(flagX + 1.2F * s, fTop + 0.5F * s,
                                    flagX + 17.0F * s, fTop + 6.4F * s,
                                    flagX + 1.2F * s, fTop + 12.6F * s,
                                    ScaleAlpha(flagCol, animAlpha));
            }
        }

        // Goal Emblem at right end: original 3DS mirrored Bowser emblem on Castle/Tower,
        // or crisp Mario Goal Flagpole on standard courses!
        const bool isBossStage =
            mSnap.CourseInfoValid &&
            (mSnap.CourseStage == 13U || mSnap.CourseStage == 15U ||
             (mSnap.CourseWorld == 5U && mSnap.CourseStage == 9U));
        if (isBossStage && mTexRadarBowser != 0U) {
            const float bw = (isThreeBtn ? 40.0F : 46.0F) * s;
            const float bh = bw * (26.0F / 32.0F);
            const float bx = goalX - bw * 0.5F;
            const float by = trkCy - bh * 0.55F;
            const uint32_t bSh = ScaleAlpha(Rgba(8, 10, 16, 175), animAlpha);
            const uint32_t bCol = ScaleAlpha(Rgba(255, 246, 214, 255), animAlpha);
            canvas.Image(mTexRadarBowser, {bx, by + shDy, bw * 0.5F, bh}, 0.0F, 0.0F, 1.0F, 1.0F, bSh);
            canvas.Image(mTexRadarBowser, {bx + bw * 0.5F, by + shDy, bw * 0.5F, bh}, 1.0F, 0.0F, 0.0F, 1.0F, bSh);
            canvas.Image(mTexRadarBowser, {bx, by, bw * 0.5F, bh}, 0.0F, 0.0F, 1.0F, 1.0F, bCol);
            canvas.Image(mTexRadarBowser, {bx + bw * 0.5F, by, bw * 0.5F, bh}, 1.0F, 0.0F, 0.0F, 1.0F, bCol);
        } else {
            const float poleTop = trkCy - 27.0F * s;
            const float poleBot = trkCy + 8.0F * s;
            canvas.FillRect({goalX - 2.0F * s, poleTop + shDy, 4.0F * s, poleBot - poleTop},
                            ScaleAlpha(Rgba(8, 10, 16, 145), animAlpha), 1.2F * s);
            canvas.FillRect({goalX - 2.0F * s, poleTop, 4.0F * s, poleBot - poleTop},
                            ScaleAlpha(Rgba(248, 250, 255, 250), animAlpha), 1.2F * s);
            canvas.FillCircle(goalX, poleTop, 4.8F * s, ScaleAlpha(Rgba(255, 218, 58, 255), animAlpha));
            canvas.FillTriangle(goalX + 1.8F * s, poleTop + 1.6F * s,
                                goalX + 21.0F * s, poleTop + 8.0F * s,
                                goalX + 1.8F * s, poleTop + 14.8F * s,
                                ScaleAlpha(Rgba(236, 52, 42, 250), animAlpha));
        }

        // Live Mario & (2P) Luigi head markers perched along the track using real 3DS sprites!
        const auto drawPlayerMarker = [&](float prog, float dxOff, float dyOff,
                                          uint32_t tex, float aspectH,
                                          uint32_t fallbackFill, std::string_view fallbackTag) noexcept {
            const float px = trk.X + std::clamp(prog, 0.0F, 1.0F) * trk.W + dxOff;
            const float py = trkCy + dyOff;
            if (tex != 0U) {
                const float iw = (isThreeBtn ? 40.0F : 46.0F) * s;
                const float ih = iw * aspectH;
                const Rect ir{px - iw * 0.5F, py - ih * 0.72F, iw, ih};
                canvas.Image(tex, {ir.X + 1.6F * s, ir.Y + shDy, ir.W, ir.H},
                             0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(Rgba(8, 10, 16, 165), animAlpha));
                canvas.Image(tex, ir, 0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, animAlpha));
            } else {
                const float dotR = 12.5F * s;
                canvas.FillCircle(px, py + shDy, dotR, ScaleAlpha(Rgba(8, 10, 16, 150), animAlpha));
                canvas.FillCircle(px, py, dotR, ScaleAlpha(fallbackFill, animAlpha));
                canvas.StrokeCircle(px, py, dotR, ScaleAlpha(Rgba(255, 250, 235, 245), animAlpha),
                                    std::max(1.4F, 2.2F * s));
                canvas.TextCentered(Font::Title, 16.0F * s, px, py,
                                    ScaleAlpha(kColWhite, animAlpha), fallbackTag);
            }
        };
        const bool closePlayers = mSnap.CourseP2ProgressValid &&
                                  std::fabs(mSnap.CourseP1Progress - mSnap.CourseP2Progress) < 0.055F;
        if (mSnap.CourseP2ProgressValid) {
            drawPlayerMarker(mSnap.CourseP2Progress,
                             closePlayers ? 12.0F * s : 0.0F,
                             closePlayers ? -4.0F * s : 0.0F,
                             mTexRadarLuigi, 40.0F / 32.0F,
                             Rgba(38, 178, 68, 255), "L");
        }
        drawPlayerMarker(mSnap.CourseP1Progress,
                         closePlayers ? -12.0F * s : 0.0F,
                         0.0F,
                         mTexRadarMario, 1.0F,
                         Rgba(226, 40, 34, 255), "M");
    }
}

void Nsmb2NsmbudOverlay::DrawNativeCoursePause(Canvas& canvas, double seconds) noexcept {
    // 100% native compact Course Pause card cohesive with DrawWorldMapPause
    // (zero ScreenRegion -> zero white PlaySceneInfoMeter bleed, zero cluttered
    // info bands, steady ~50% dim scrim over bright courses!):
    //   - Menu2 (LayoutType 2, Normal):    Continue / Return to Map (512x252 compact card)
    //   - Menu3 (LayoutType 1, Coin Rush): Continue / Retry From Start / Quit (512x364 card)
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const bool isCoinRushMenu = (mSnap.CommonWindowLayoutType == 1U);
    const uint8_t btnCount = isCoinRushMenu ? 3U : 2U;
    const auto layout = ComputeCoursePauseLayout(w, h, btnCount);
    const Rect& baseCard = layout.PauseCardRect;
    if (!baseCard.Valid()) {
        return;
    }

    float animScale = 1.0F;
    float animAlpha = 1.0F;
    if (mSnap.CommonWindowAnimValid) {
        if (mSnap.CommonWindowScale < 0.25F || mSnap.CommonWindowAlpha <= 0.02F) {
            return;
        }
        animScale = std::clamp(mSnap.CommonWindowScale, 0.80F, 1.06F);
        animAlpha = std::clamp(mSnap.CommonWindowAlpha, 0.0F, 1.0F);
    } else if (mSnap.CommonWindowState == Nsmb2PanelLifecycle::Closing) {
        animScale = 0.94F;
        animAlpha = 0.50F;
    } else if (mSnap.CommonWindowState == Nsmb2PanelLifecycle::Opening) {
        const float dt = std::max(0.016F, static_cast<float>(seconds - mModeEnteredAt));
        const float enterT = EaseOutQuad(dt / 0.08F);
        animScale = 0.92F + 0.08F * enterT;
        animAlpha = enterT;
    }

    const float cardCx = baseCard.X + baseCard.W * 0.5F;
    const float cardCy = baseCard.Y + baseCard.H * 0.5F;
    const auto scaleRect = [&](const Rect& r) noexcept -> Rect {
        return {
            cardCx + (r.X - cardCx) * animScale,
            cardCy + (r.Y - cardCy) * animScale,
            r.W * animScale,
            r.H * animScale,
        };
    };

    const float courseWipe =
        (mSnap.Valid && mSnap.Scene == Nsmb2SceneId::Course)
            ? std::clamp(std::max(mSnap.BottomWipeAlpha, mSnap.TopWipeAlpha), 0.0F, 1.0F)
            : 0.0F;
    const float wipeVis = 1.0F - courseWipe;
    animAlpha *= wipeVis;
    if (animAlpha <= 0.005F) {
        return;
    }

    const Rect card = scaleRect(baseCard);

    // 0. Steady ~50% dim scrim over bright courses (modulated smoothly with animAlpha).
    if (mSnap.Valid && mSnap.Scene == Nsmb2SceneId::Course && mPauseModalScrimAlpha > 0.01F) {
        DrawPauseModalScrim(canvas, mPauseModalScrimAlpha * animAlpha);
    }

    // 1. Authentic NSMB2 CommonWindowA yellow-striped card background
    //    (512x252 compact for 2-button Normal, 512x364 for 3-button Coin Rush).
    DrawPauseCardBackground(canvas, card, s, animAlpha, btnCount == 2U);

    const std::string lang = mLangOverride.empty()
        ? StarboardCtr::TitleActiveLanguageCode()
        : std::string(mLangOverride);
    const std::array<std::string_view, 3> enKeys = isCoinRushMenu
        ? std::array<std::string_view, 3>{{"Continue", "Retry From Start", "Quit"}}
        : std::array<std::string_view, 3>{{"Continue", "Return to Map", ""}};

    const float cursorPulse = 0.5F + 0.5F * static_cast<float>(std::sin(seconds * 7.5));
    std::array<PausePillButtonSpec, 3> specs{};
    for (uint8_t i = 0U; i < btnCount; ++i) {
        const bool disabled = mSnap.CommonWindowBtnEnabledValid &&
            (mSnap.CommonWindowMenuBtnEnabledMask & static_cast<uint8_t>(1U << i)) == 0U;
        const bool selected = !disabled && (i == mCoursePauseCursor);
        const float bump = 1.0F + (selected ? 0.016F : 0.0F);
        const Rect baseBtn = scaleRect(layout.ButtonRects[i]);
        const char* localizedPtr = TranslateNsmb2UiText(enKeys[i], lang);
        specs[i] = {
            {
                baseBtn.X + baseBtn.W * (1.0F - bump) * 0.5F,
                baseBtn.Y + baseBtn.H * (1.0F - bump) * 0.5F,
                baseBtn.W * bump,
                baseBtn.H * bump,
            },
            (localizedPtr != nullptr && localizedPtr[0] != '\0') ? std::string_view(localizedPtr) : enKeys[i],
            selected,
            disabled,
            0.0F,
        };
    }
    // Use 4-button reference height (0.50H * animScale) so text drop-shadow
    // thickness matches DrawWorldMapPause identically.
    const float refCardH = h * 0.50F * animScale;
    DrawPausePillButtons(canvas, specs.data(), btnCount, refCardH, s, animAlpha, lang, cursorPulse);

    // 2. Borderless NSMBU-Deluxe original-3DS course info footer cleanly below
    //    the yellow Pause card (Course Name, Star/Moon Coins, Best Coin Record,
    //    Reserve Item(s), and live 3DS Course Progress Bar -- ZERO dark box!).
    DrawCoursePauseInfoStrip(canvas, btnCount, animAlpha, s, lang);
}

void Nsmb2NsmbudOverlay::DrawPauseCard(Canvas& canvas, double seconds) noexcept {
    // Keep bright World Map and Course scenes evenly dimmed behind ALL Pause /
    // Save / Confirm / Saving / Progress-Saved phases (including brief World Map
    // transition gaps where CommonWindowA closes between "Save your progress?"
    // and "Saving...").
    const bool drawModalScrim =
        mSnap.Valid &&
        (mSnap.Scene == Nsmb2SceneId::CourseSelect ||
         mSnap.Scene == Nsmb2SceneId::Course ||
         IsCoinRushScene(mSnap.Scene)) &&
        mPauseModalScrimAlpha > 0.01F;
    // Render main Course Pause menus (Menu2/Menu3) 100% natively so Opening and
    // Closing fade smoothly with ZERO white PlaySceneInfoMeter bleed!
    if (!IsPanelVisible(mSnap.CommonWindowState)) {
        if (drawModalScrim && mSnap.Scene == Nsmb2SceneId::CourseSelect) {
            DrawPauseModalScrim(canvas, mPauseModalScrimAlpha);
        }
        return;
    }
    if (IsNativeCoursePauseMenu(mSnap)) {
        DrawNativeCoursePause(canvas, seconds);
        return;
    }
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const auto layout = ComputePauseMenuLayout(w, h);
    const Rect& baseCard = layout.PauseCardRect;
    if (!baseCard.Valid()) {
        if (drawModalScrim) {
            DrawPauseModalScrim(canvas, mPauseModalScrimAlpha);
        }
        return;
    }

    float animScale = 1.0F;
    float srcScale = 1.0F;
    float animAlpha = 1.0F;
    if (mSnap.CommonWindowAnimValid) {
        if (mSnap.CommonWindowScale < 0.25F || mSnap.CommonWindowAlpha <= 0.02F) {
            if (drawModalScrim) {
                DrawPauseModalScrim(canvas, mPauseModalScrimAlpha);
            }
            return;
        }
        animScale = std::clamp(mSnap.CommonWindowScale, 0.25F, 1.06F);
        srcScale = std::clamp(mSnap.CommonWindowScale, 0.25F, 1.00F);
        animAlpha = std::clamp(mSnap.CommonWindowAlpha, 0.0F, 1.0F);
    }

    const float cx = baseCard.X + baseCard.W * 0.5F;
    const float cy = baseCard.Y + baseCard.H * 0.5F;
    const Rect card{
        cx - baseCard.W * animScale * 0.5F,
        cy - baseCard.H * animScale * 0.5F,
        baseCard.W * animScale,
        baseCard.H * animScale,
    };

    // For confirm/wait sub-dialogs (Msg2Btn / Msg1Btn / MsgOnly / WaitSpinner),
    // P_YellowBase_00 blends over PlaySceneInfoMeter / CourseSelect_00 on the
    // 3DS lower screen whenever N_CommonW_00 alpha < 1.0. Draw our clean native
    // yellow card background modulated by animAlpha while fading in/out, and
    // blit ScreenRegion + rounded frame ONLY once P_YellowBase_00 is opaque
    // (animAlpha >= 0.96F) so white PlaySceneInfoMeter can NEVER bleed through!
    if (mSnap.CommonWindowAnimValid && animAlpha < 0.96F) {
        if (drawModalScrim) {
            DrawPauseModalScrim(canvas, mPauseModalScrimAlpha);
        }
        DrawPauseCardBackground(canvas, card, s, animAlpha);
        return;
    }

    const Rect inner = ComputePauseCardInnerRect(card);
    if (!inner.Valid()) {
        if (drawModalScrim) {
            DrawPauseModalScrim(canvas, mPauseModalScrimAlpha);
        }
        return;
    }

    const float courseWipe =
        (mSnap.Valid && mSnap.Scene == Nsmb2SceneId::Course)
            ? std::clamp(std::max(mSnap.BottomWipeAlpha, mSnap.TopWipeAlpha), 0.0F, 1.0F)
            : 0.0F;
    const float wipeVis = 1.0F - courseWipe;
    if (wipeVis <= 0.01F) {
        return;
    }

    // 0. Draw modal dim scrim strictly OUTSIDE `inner` because ScreenRegion
    //    blits underneath the ImGui overlay pass -- keeping the Save/Confirm/
    //    Saving dialog panel, white buttons, and spinner 100% crisp and bright!
    if (drawModalScrim) {
        const uint8_t a = static_cast<uint8_t>(
            std::clamp(mPauseModalScrimAlpha * wipeVis * 128.0F + 0.5F, 0.0F, 136.0F));
        const uint32_t scrim = Rgba(6, 10, 22, a);
        canvas.FillRect({0.0F, 0.0F, w, inner.Y}, scrim, 0.0F);
        canvas.FillRect({0.0F, inner.Y + inner.H, w, h - (inner.Y + inner.H)}, scrim, 0.0F);
        canvas.FillRect({0.0F, inner.Y, inner.X, inner.H}, scrim, 0.0F);
        canvas.FillRect({inner.X + inner.W, inner.Y, w - (inner.X + inner.W), inner.H}, scrim, 0.0F);
    }

    // 1. Live NSMB2 CommonWindowA confirm/wait dialog cropped strictly inside
    //    opaque P_YellowBase_00 (centered at (160, 117), 288x203 at scale 1.0).
    StarboardCtr::TitleOverlayScreenRegion region{};
    region.Target = inner;
    region.SourceLeft = std::clamp(160.0F - 142.0F * srcScale, kPauseSrcLeft, 150.0F);
    region.SourceRight = std::clamp(160.0F + 142.0F * srcScale, 170.0F, kPauseSrcRight);
    region.SourceTop = std::clamp(117.0F - 100.0F * srcScale, kPauseSrcTop, 110.0F);
    region.SourceBottom = std::clamp(117.0F + 100.0F * srcScale, 130.0F, kPauseSrcBottom);
    region.Round = false;
    canvas.ScreenRegion(region);

    // 2. Transparent-interior rounded NSMB2 yellow/brown frame covering the 4
    //    square ScreenRegion corners with silky-smooth transparent outer corners!
    //    During Return-to-Map iris/fade wipes, darken RGB & alpha in lockstep
    //    with BottomWipeAlpha so the yellow border fades to black cleanly with
    //    the live 3DS dialog interior instead of lingering on black.
    const uint8_t frameShade =
        static_cast<uint8_t>(std::clamp(wipeVis * 255.0F + 0.5F, 0.0F, 255.0F));
    const uint8_t frameAlpha =
        static_cast<uint8_t>(std::clamp(animAlpha * wipeVis * wipeVis * 255.0F + 0.5F, 0.0F, 255.0F));
    if (mTexPauseCardFrame != 0U) {
        const float padX = card.W * (6.0F / 500.0F);
        const float padTop = card.H * (4.0F / 352.0F);
        const float padBot = card.H * (8.0F / 352.0F);
        canvas.Image(mTexPauseCardFrame,
                     {card.X - padX, card.Y - padTop, card.W + 2.0F * padX, card.H + padTop + padBot},
                     0.0F, 0.0F, 1.0F, 1.0F, Rgba(frameShade, frameShade, frameShade, frameAlpha));
    } else {
        const float rad = std::max(8.0F, 12.0F * s);
        const uint8_t sr = static_cast<uint8_t>(std::clamp(56.0F * wipeVis + 0.5F, 0.0F, 56.0F));
        const uint8_t sg = static_cast<uint8_t>(std::clamp(50.0F * wipeVis + 0.5F, 0.0F, 50.0F));
        const uint8_t sb = static_cast<uint8_t>(std::clamp(42.0F * wipeVis + 0.5F, 0.0F, 42.0F));
        canvas.StrokeRect(card, Rgba(sr, sg, sb, frameAlpha),
                          rad, std::max(3.0F, 4.5F * s));
    }
}

void Nsmb2NsmbudOverlay::DrawTitleFade(Canvas& canvas) noexcept {
    if (mSnap.Valid && mSnap.Scene == Nsmb2SceneId::StartUp) {
        if (mTitleFadeAlpha <= 0.004F) {
            return;
        }
        const uint8_t a = static_cast<uint8_t>(std::clamp(mTitleFadeAlpha * 255.0F + 0.5F, 0.0F, 255.0F));
        canvas.FillRect({0.0F, 0.0F, canvas.Width(), canvas.Height()}, Rgba(0, 0, 0, a), 0.0F);
        return;
    }
    if (!mTitleLowerScreenShown || mTitleFadeAlpha <= 0.01F) {
        return;
    }
    const Rect menuRect = ComputeTitleMenuModalRect(canvas.Width(), canvas.Height());
    if (!menuRect.Valid()) {
        return;
    }
    const float pad = std::max(6.0F, canvas.Height() * 0.016F);
    const uint8_t a = static_cast<uint8_t>(std::clamp(mTitleFadeAlpha * 255.0F + 0.5F, 0.0F, 255.0F));
    canvas.FillRect({menuRect.X - pad, menuRect.Y - pad,
                     menuRect.W + 2.0F * pad, menuRect.H + 2.0F * pad},
                    Rgba(0, 0, 0, a), 0.0F);
}

void Nsmb2NsmbudOverlay::DrawWorldMapPause(Canvas& canvas, double seconds) noexcept {
    // Unified recentered 4-option NSMB2 World Map Pause card rendered natively
    // from Frame 1 of Opening (zero 0.27s delay, zero bolted-on companion bar!):
    //   0: Continue
    //   1: Quick Save (or Save after clearing Bowser)
    //   2: Switch to Co-op (1P) / Switch to Solo (2P)
    //   3: Quit
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const auto layout = ComputePauseMenuLayout(w, h);
    const Rect& baseCard = layout.PauseCardRect;
    if (!baseCard.Valid()) {
        return;
    }

    float animScale = 1.0F;
    float animAlpha = 1.0F;
    if (mSnap.CommonWindowAnimValid) {
        if (mSnap.CommonWindowScale < 0.25F || mSnap.CommonWindowAlpha <= 0.02F) {
            return;
        }
        animScale = std::clamp(mSnap.CommonWindowScale, 0.80F, 1.06F);
        animAlpha = std::clamp(mSnap.CommonWindowAlpha, 0.0F, 1.0F);
    } else if (mSnap.CommonWindowState == Nsmb2PanelLifecycle::Closing) {
        animScale = 0.94F;
        animAlpha = 0.50F;
    } else {
        const float dt = std::max(0.016F, static_cast<float>(seconds - mModeEnteredAt));
        const float enterT = EaseOutQuad(dt / 0.08F);
        animScale = 0.92F + 0.08F * enterT;
        animAlpha = enterT;
    }

    const float cardCx = baseCard.X + baseCard.W * 0.5F;
    const float cardCy = baseCard.Y + baseCard.H * 0.5F;
    const auto scaleRect = [&](const Rect& r) noexcept -> Rect {
        return {
            cardCx + (r.X - cardCx) * animScale,
            cardCy + (r.Y - cardCy) * animScale,
            r.W * animScale,
            r.H * animScale,
        };
    };

    const Rect card = scaleRect(baseCard);

    // 0. Steady World Map dim scrim when PauseTop_00's native N_Bg_00 is not visible.
    if (mSnap.Valid && mSnap.Scene == Nsmb2SceneId::CourseSelect && mPauseModalScrimAlpha > 0.01F) {
        DrawPauseModalScrim(canvas, mPauseModalScrimAlpha * animAlpha);
    }

    // 1. Authentic NSMB2 CommonWindowA yellow-striped card background (512x364).
    DrawPauseCardBackground(canvas, card, s, animAlpha);

    const std::string lang = mLangOverride.empty()
        ? StarboardCtr::TitleActiveLanguageCode()
        : std::string(mLangOverride);
    const std::array<std::string_view, 4> enKeys = {{
        "Continue",
        (mSnap.SaveUnlocked || mAlwaysSaveOnMapForDisplay) ? "Save" : "Quick Save",
        mCoopActiveForDisplay ? "Switch to Solo" : "Switch to Co-op",
        "Quit",
    }};

    const float cursorPulse = 0.5F + 0.5F * static_cast<float>(std::sin(seconds * 7.5));
    const double coopFlashDt = seconds - mCoopToggleFlashAt;
    const float coopFlash = (coopFlashDt >= 0.0 && coopFlashDt < 0.24)
        ? (1.0F - EaseOutQuad(static_cast<float>(coopFlashDt / 0.24)))
        : 0.0F;
    const double confirmDt = seconds - mPauseConfirmFlashAt;
    const float confirmFlash = (confirmDt >= 0.0 && confirmDt < 0.18)
        ? (1.0F - EaseOutQuad(static_cast<float>(confirmDt / 0.18)))
        : 0.0F;

    std::array<PausePillButtonSpec, 4> specs{};
    for (uint8_t i = 0U; i < 4U; ++i) {
        const bool selected = (i == mWorldMapPauseCursor);
        const float slotFlash = (i == 2U)
            ? std::max(coopFlash, (mPauseConfirmSlot == i) ? confirmFlash : 0.0F)
            : ((mPauseConfirmSlot == i) ? confirmFlash : 0.0F);
        const float bump = 1.0F + (selected ? 0.016F : 0.0F) + 0.026F * slotFlash;
        const Rect baseBtn = scaleRect(layout.ButtonRects[i]);
        const char* localizedPtr = TranslateNsmb2UiText(enKeys[i], lang);
        specs[i] = {
            {
                baseBtn.X + baseBtn.W * (1.0F - bump) * 0.5F,
                baseBtn.Y + baseBtn.H * (1.0F - bump) * 0.5F,
                baseBtn.W * bump,
                baseBtn.H * bump,
            },
            (localizedPtr != nullptr && localizedPtr[0] != '\0') ? std::string_view(localizedPtr) : enKeys[i],
            selected,
            false,
            slotFlash,
        };
    }
    DrawPausePillButtons(canvas, specs.data(), specs.size(), card.H, s, animAlpha, lang, cursorPulse);
}

void Nsmb2NsmbudOverlay::NoteStateRestored() noexcept {
    // Clear all transient scene, UI, probe, and input latches on savestate load
    // or NSO Rewind while preserving uploaded GPU textures, async asset preloader
    // state, and user display/HUD settings (mHudVis, mHudScale, mHideTimerForDisplay).
    mMode = Nsmb2OverlayMode::None;
    mPrevMode = Nsmb2OverlayMode::None;
    mCutsceneHidesHud = false;
    mPrevHidHud = false;
    mSettingsMenuOpen = false;
    mCourseHudWarmupHide = false;
    mCourseHudSeenLowerHud = false;
    mModeFrames = 0U;
    mModeEnteredAt = 0.0;
    mSnap = {};
    mIs2PCourse = false;
    mIsMoonCoinCourse = false;
    mCollected = {false, false, false};
    mLiveCollected = {false, false, false};
    mSavedCollected = {false, false, false};
    mProbeStarCoinSeen = {false, false, false};
    mTitleFadeAlpha = 0.0F;
    mPauseModalScrimAlpha = 0.0F;
    mWorldMapProbeSeen = false;
    mWorldMapProbeMissFrames = 0U;
    mTitleLowerScreenShown = false;
    mStartUpClosingActive = false;
    mStartUpClosingStartedAt = 0.0;
    mTitleInputSwallowLatch = false;
    mTitleAttractSkipRequested = false;
    mPrevTitleAttractActive = false;
    mPrevSnapScene = Nsmb2SceneId::Unknown;
    mFullWorldMapOpen = false;
    mWorldMapCursor = 0U;
    mWorldMapPauseCursor = 0U;
    mCoursePauseCursor = 0U;
    mPendingPauseButtonId = -1;
    mPauseConfirmSlot = 0xFFU;
    mPauseConfirmFlashAt = -10.0;
    mCoopToggleRequested = false;
    mPrevPointerDown = false;
    mCoopToggleFlashAt = -10.0;
}

void Nsmb2NsmbudOverlay::Shutdown() noexcept {
    JoinPreloadThread();
    mPreloadedBundle.reset();
    mPreloadState.store(PreloadState::Idle, std::memory_order_release);

    const auto freeTex = [](uint32_t& tex) {
        if (tex != 0U) {
            StarboardCtr::UnregisterTitleOverlayTexture(tex);
            tex = 0U;
        }
    };
    freeTex(mTexStarCoinSlot);
    freeTex(mTexStarCoinGold);
    freeTex(mTexMoonCoinGold);
    freeTex(mTexReserveRing);
    freeTex(mTexPauseCardBg);
    freeTex(mTexPauseCardBgCompact);
    freeTex(mTexPauseCardFrame);
    freeTex(mTexPauseBtnLeft);
    freeTex(mTexPauseBtnCenter);
    freeTex(mTexSelectCursorCorner);
    for (uint32_t& iconTex : mTexReserveIcons) {
        freeTex(iconTex);
    }
    freeTex(mTexPMeterTriangle);
    freeTex(mTexPMeterP);
    freeTex(mTexRadarMario);
    freeTex(mTexRadarLuigi);
    freeTex(mTexRadarFlag);
    freeTex(mTexRadarBowser);
    freeTex(mTexCoinIcon);
    mAssetsLoaded = false;
    NoteStateRestored();
    mCoopActiveForDisplay = false;
    mAlwaysSaveOnMapForDisplay = false;
}

} // namespace StarboardTitle
