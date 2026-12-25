// New Super Mario Bros. U Deluxe (NSMBUD)-inspired native single-screen UI
// overlay renderer and input router for New Super Mario Bros. 2.

#include "nsmb2_nsmbud_overlay.h"

#include "nsmb2_star_coin_slots.h"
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
namespace C = StarboardCtr::TitleOverlayCorner;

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

// NSMBUD palette tokens (bright Nintendo Switch Mario palette).
inline constexpr uint32_t kColMarioRed = Rgba(224, 38, 32, 255);
inline constexpr uint32_t kColLuigiGreen = Rgba(38, 174, 68, 255);
inline constexpr uint32_t kColCoinGold = Rgba(250, 200, 32, 255);
inline constexpr uint32_t kColCream = Rgba(255, 251, 240, 252);
inline constexpr uint32_t kColWhite = Rgba(255, 255, 255, 255);
inline constexpr uint32_t kColPillIdle = Rgba(252, 248, 236, 244);
inline constexpr uint32_t kColPillBorder = Rgba(188, 168, 134, 225);
inline constexpr uint32_t kColInk = Rgba(44, 28, 18, 255);
inline constexpr uint32_t kColInkMuted = Rgba(110, 88, 66, 255);
inline constexpr uint32_t kColShadow = Rgba(16, 12, 8, 132);

// Draws centered text with crisp shadow (for light text on red/gold) or direct ink.
void DrawCenteredText(Canvas& canvas, Font font, float size, const Rect& box,
                      uint32_t col, std::string_view text,
                      bool dropShadow = false, float s = 1.0F) noexcept {
    if (text.empty() || !box.Valid()) {
        return;
    }
    const auto sz = canvas.MeasureText(font, size, text);
    const float tx = box.X + (box.W - sz.W) * 0.5F;
    const float ty = box.Y + (box.H - sz.H) * 0.5F - size * 0.16F;
    if (dropShadow) {
        canvas.Text(font, size, tx, ty + std::max(1.0F, 1.5F * s),
                    ScaleAlpha(Rgba(18, 10, 6, 190), static_cast<float>((col >> 24U) & 0xFFU) / 255.0F),
                    text);
    }
    canvas.Text(font, size, tx, ty, col, text);
}

// Draws a thick road segment between two points using two FillTriangle primitives.
void DrawThickRoad(Canvas& canvas, float x0, float y0, float x1, float y1,
                   uint32_t col, float thickness) noexcept {
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float len = std::hypot(dx, dy);
    if (len < 0.5F || thickness <= 0.0F) {
        return;
    }
    const float nx = (-dy / len) * (thickness * 0.5F);
    const float ny = (dx / len) * (thickness * 0.5F);
    canvas.FillTriangle(x0 + nx, y0 + ny, x0 - nx, y0 - ny, x1 + nx, y1 + ny, col);
    canvas.FillTriangle(x0 - nx, y0 - ny, x1 - nx, y1 - ny, x1 + nx, y1 + ny, col);
}

// Draws NSMB2's authentic golden corner selection cursor using ht_SelectWindowT/B_00.bclim
// (falling back to compact golden corners in headless tests with asset loading disabled).
void DrawOgCursorBrackets(Canvas& canvas, const Rect& r, float s,
                          double seconds, float alpha,
                          uint32_t texTop, uint32_t texBot) noexcept {
    const float pulse = 0.5F + 0.5F * static_cast<float>(std::sin(seconds * 7.2));
    const float pad = (2.5F + 2.0F * pulse) * s;
    const float x0 = r.X - pad;
    const float y0 = r.Y - pad;
    const float x1 = r.X + r.W + pad;
    const float y1 = r.Y + r.H + pad;
    const uint32_t tint = ScaleAlpha(kColWhite, alpha);

    if (texTop != 0U && texBot != 0U) {
        const float cw = std::min(22.0F * s, r.W * 0.22F);
        const float ch = std::min(30.0F * s, r.H * 0.48F);
        // Top-left, Top-right (flipped U), Bottom-left, Bottom-right (flipped U).
        canvas.Image(texTop, {x0, y0, cw, ch}, 0.0F, 0.0F, 1.0F, 1.0F, tint);
        canvas.Image(texTop, {x1 - cw, y0, cw, ch}, 1.0F, 0.0F, 0.0F, 1.0F, tint);
        canvas.Image(texBot, {x0, y1 - ch, cw, ch}, 0.0F, 0.0F, 1.0F, 1.0F, tint);
        canvas.Image(texBot, {x1 - cw, y1 - ch, cw, ch}, 1.0F, 0.0F, 0.0F, 1.0F, tint);
        return;
    }

    const float arm = std::min(15.0F * s, std::min(r.W, r.H) * 0.28F);
    const float thick = std::max(3.0F, 3.8F * s);
    const uint32_t col = ScaleAlpha(kColCoinGold, alpha);
    const uint32_t rim = ScaleAlpha(Rgba(138, 66, 8, 235), alpha);
    const auto drawArm = [&](float rx, float ry, float rw, float rh) {
        canvas.FillRect({rx - 1.0F * s, ry - 1.0F * s, rw + 2.0F * s, rh + 2.0F * s}, rim, thick * 0.45F);
        canvas.FillRect({rx, ry, rw, rh}, col, thick * 0.40F);
    };
    drawArm(x0, y0, arm, thick);
    drawArm(x0, y0, thick, arm);
    drawArm(x1 - arm, y0, arm, thick);
    drawArm(x1 - thick, y0, thick, arm);
    drawArm(x0, y1 - thick, arm, thick);
    drawArm(x0, y1 - arm, thick, arm);
    drawArm(x1 - arm, y1 - thick, arm, thick);
    drawArm(x1 - thick, y1 - arm, thick, arm);
}

// Draws an authentic NSMB2 3-slice .bclim button (tr_ButtonParts2Left/Center_00 or
// tt_WhiteButtonB_L/C_00) with mirrored right cap and OG golden cursor brackets.
void DrawOgButton3Slice(Canvas& canvas, const Rect& rect, bool selected, float s,
                        double seconds, float alpha, uint32_t fillTint,
                        uint32_t texLeft, uint32_t texCenter,
                        uint32_t texCursorTop, uint32_t texCursorBot,
                        uint32_t selectedBorderCol = kColMarioRed) noexcept {
    const float lift = selected ? -2.0F * s : 0.0F;
    const Rect r{rect.X, rect.Y + lift, rect.W, rect.H};

    if (texLeft != 0U && texCenter != 0U) {
        const float capW = std::min(r.H * 0.50F, r.W * 0.30F);
        const float midW = std::max(0.0F, r.W - capW * 2.0F);
        const uint32_t shadowCol = ScaleAlpha(Rgba(16, 10, 6, selected ? 140 : 105), alpha);
        const float sy = (selected ? 4.5F : 2.5F) * s;
        // Soft drop shadow using the same 3-slice silhouette.
        canvas.Image(texLeft, {r.X, r.Y + sy, capW, r.H}, 0.0F, 0.0F, 1.0F, 1.0F, shadowCol);
        if (midW > 0.5F) {
            canvas.Image(texCenter, {r.X + capW, r.Y + sy, midW, r.H}, 0.0F, 0.0F, 1.0F, 1.0F, shadowCol);
        }
        canvas.Image(texLeft, {r.X + r.W - capW, r.Y + sy, capW, r.H}, 1.0F, 0.0F, 0.0F, 1.0F, shadowCol);

        // Authentic NSMB2 button body (bright white/gold tint when selected).
        const uint32_t bodyCol = ScaleAlpha(fillTint, alpha);
        canvas.Image(texLeft, {r.X, r.Y, capW, r.H}, 0.0F, 0.0F, 1.0F, 1.0F, bodyCol);
        if (midW > 0.5F) {
            canvas.Image(texCenter, {r.X + capW, r.Y, midW, r.H}, 0.0F, 0.0F, 1.0F, 1.0F, bodyCol);
        }
        canvas.Image(texLeft, {r.X + r.W - capW, r.Y, capW, r.H}, 1.0F, 0.0F, 0.0F, 1.0F, bodyCol);

        if (selected) {
            DrawOgCursorBrackets(canvas, r, s, seconds, alpha, texCursorTop, texCursorBot);
        }
        return;
    }

    // Minimal vector fallback for headless unit tests when RomFS assets aren't loaded.
    const float rad = std::min(r.H * 0.44F, 16.0F * s);
    canvas.FillRect({r.X, r.Y + (selected ? 4.5F : 2.5F) * s, r.W, r.H},
                    ScaleAlpha(kColShadow, (selected ? 0.85F : 0.65F) * alpha), rad);
    canvas.FillRect(r, ScaleAlpha(fillTint, alpha), rad);
    if (selected) {
        canvas.StrokeRect(r, ScaleAlpha(selectedBorderCol, alpha), rad, std::max(2.0F, 3.0F * s));
        DrawOgCursorBrackets(canvas, r, s, seconds, alpha, 0U, 0U);
    } else {
        canvas.StrokeRect(r, ScaleAlpha(kColPillBorder, alpha), rad, std::max(1.5F, 2.0F * s));
    }
}

// Draws NSMB2's authentic CommonWindowA rounded cream-white dialog panel using
// tt_CommonW2_LU_01 / tt_CommonW2_LD_01 (4 corners + clean interior, zero modern chrome).
void DrawOgWindowFrame(Canvas& canvas, const Rect& panel, float s, float alpha,
                       uint32_t texTopCorner, uint32_t texBotCorner) noexcept {
    const float rad = 18.0F * s;
    canvas.FillRect({panel.X, panel.Y + 6.0F * s, panel.W, panel.H},
                    ScaleAlpha(Rgba(12, 10, 8, 138), alpha), rad);
    canvas.FillRect(panel, ScaleAlpha(Rgba(252, 249, 240, 248), alpha), rad);
    if (texTopCorner != 0U && texBotCorner != 0U) {
        const float cs = std::min(28.0F * s, std::min(panel.W, panel.H) * 0.25F);
        const uint32_t tint = ScaleAlpha(Rgba(248, 220, 118, 235), alpha);
        canvas.Image(texTopCorner, {panel.X, panel.Y, cs, cs}, 0.0F, 0.0F, 1.0F, 1.0F, tint);
        canvas.Image(texTopCorner, {panel.X + panel.W - cs, panel.Y, cs, cs}, 1.0F, 0.0F, 0.0F, 1.0F, tint);
        canvas.Image(texBotCorner, {panel.X, panel.Y + panel.H - cs, cs, cs}, 0.0F, 0.0F, 1.0F, 1.0F, tint);
        canvas.Image(texBotCorner, {panel.X + panel.W - cs, panel.Y + panel.H - cs, cs, cs}, 1.0F, 0.0F, 0.0F, 1.0F, tint);
    }
    canvas.StrokeRect(panel, ScaleAlpha(Rgba(226, 186, 62, 240), alpha), rad, std::max(2.0F, 2.8F * s));
}

// Draws a compact Switch button-cap badge with soft dark circle backing (SM3DL style).
void DrawCompactSwitchBadge(Canvas& canvas, uint32_t buttonBit, float cx, float cy,
                            float glyphSize, float s, float alpha) noexcept {
    const bool wide = (buttonBit == B::ZL || buttonBit == B::ZR ||
                       buttonBit == B::L || buttonBit == B::R);
    if (wide) {
        const float pw = glyphSize * 1.44F;
        const float ph = glyphSize * 0.88F;
        canvas.FillRect({cx - pw * 0.5F, cy - ph * 0.5F + 1.0F * s, pw, ph},
                        ScaleAlpha(Rgba(10, 12, 18, 130), alpha), ph * 0.45F);
        canvas.FillRect({cx - pw * 0.5F, cy - ph * 0.5F, pw, ph},
                        ScaleAlpha(Rgba(18, 22, 32, 200), alpha), ph * 0.45F);
        canvas.StrokeRect({cx - pw * 0.5F, cy - ph * 0.5F, pw, ph},
                          ScaleAlpha(Rgba(248, 240, 210, 200), alpha), ph * 0.45F, std::max(1.0F, 1.1F * s));
    } else {
        const float rad = glyphSize * 0.56F;
        canvas.FillCircle(cx, cy + 1.0F * s, rad, ScaleAlpha(Rgba(10, 12, 18, 125), alpha));
        canvas.FillCircle(cx, cy, rad, ScaleAlpha(Rgba(18, 22, 32, 198), alpha));
        canvas.StrokeCircle(cx, cy, rad, ScaleAlpha(Rgba(248, 240, 210, 200), alpha), std::max(1.0F, 1.1F * s));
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

std::string FormatWorldLabel(uint8_t worldIndex, const Nsmb2LocalizedUiStrings& str) {
    if (worldIndex <= 5U) {
        std::string out(str.WorldPrefix);
        out.push_back(static_cast<char>('1' + worldIndex));
        return out;
    }
    if (worldIndex == 6U) {
        return std::string(str.WorldMushroom);
    }
    if (worldIndex == 7U) {
        return std::string(str.WorldFlower);
    }
    return std::string(str.WorldStar);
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
// archive via StarboardCtr::DecodeTitlePicaTexture (supporting HD texture packs,
// 2x/4x UI upscaling, and all 14 PICA200 formats with exact non-PoT cropping).
uint32_t LoadDarcBclimTexture(DarcArchiveCache& cache, uint32_t existingKey,
                              std::string_view arcPath, std::string_view imgPath,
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
        return existingKey;
    }
    std::string_view leafName = imgPath;
    if (const size_t slash = leafName.rfind('/'); slash != std::string_view::npos) {
        leafName.remove_prefix(slash + 1U);
    }
    const auto clim = FindNsmb2DarcFile(cache.Bytes, leafName);
    if (!clim.has_value() || clim->size() < 0x28U) {
        return existingKey;
    }
    const size_t footerOff = clim->size() - 0x28U;
    if (std::memcmp(clim->data() + footerOff, "CLIM", 4U) != 0 ||
        detail::ReadLe16(*clim, footerOff + 4U) != 0xFEFFU ||
        std::memcmp(clim->data() + footerOff + 0x14U, "imag", 4U) != 0) {
        return existingKey;
    }
    const uint32_t width = detail::ReadLe16(*clim, footerOff + 0x1CU);
    const uint32_t height = detail::ReadLe16(*clim, footerOff + 0x1EU);
    const uint32_t climFormat = detail::ReadLe32(*clim, footerOff + 0x20U);
    const uint8_t picaFormat = ClimFormatToPicaFormat(climFormat);
    if (width == 0U || height == 0U || width > 1024U || height > 1024U || picaFormat > 13U) {
        return existingKey;
    }
    const uint32_t storedW = detail::NextPow2AtLeast8(width);
    const uint32_t storedH = detail::NextPow2AtLeast8(height);
    auto decoded = StarboardCtr::DecodeTitlePicaTexture(
        clim->subspan(0U, footerOff), storedW, storedH, picaFormat, maxExtent);
    if (!decoded.has_value() || decoded->Rgba8.empty() ||
        decoded->Width == 0U || decoded->Height == 0U) {
        return existingKey;
    }
    // Crop valid top-left (width, height) region out of PoT stored surface.
    const uint32_t outW = std::clamp(
        static_cast<uint32_t>((static_cast<uint64_t>(width) * decoded->Width + storedW / 2U) / storedW),
        1U, decoded->Width);
    const uint32_t outH = std::clamp(
        static_cast<uint32_t>((static_cast<uint64_t>(height) * decoded->Height + storedH / 2U) / storedH),
        1U, decoded->Height);
    if (outW == decoded->Width && outH == decoded->Height) {
        return StarboardCtr::RegisterTitleOverlayTextureMove(
            existingKey, std::move(decoded->Rgba8), outW, outH);
    }
    std::vector<uint8_t> cropped(static_cast<size_t>(outW) * outH * 4U);
    for (uint32_t y = 0U; y < outH; ++y) {
        const uint8_t* src = decoded->Rgba8.data() + static_cast<size_t>(y) * decoded->Width * 4U;
        uint8_t* dst = cropped.data() + static_cast<size_t>(y) * outW * 4U;
        std::memcpy(dst, src, static_cast<size_t>(outW) * 4U);
    }
    return StarboardCtr::RegisterTitleOverlayTextureMove(
        existingKey, std::move(cropped), outW, outH);
}

} // namespace

StarboardCtr::TitleOverlayInputResult Nsmb2NsmbudOverlay::HandleInput(
    const StarboardCtr::TitleOverlayInput& input,
    const Nsmb2UiGuestSnapshot& snap) noexcept {
    StarboardCtr::TitleOverlayInputResult res{};
    mSnap = snap;
    mGlyphZl = input.GlyphForGuestZl != 0U ? input.GlyphForGuestZl : B::ZL;
    mGlyphZr = input.GlyphForGuestZr != 0U ? input.GlyphForGuestZr : B::ZR;
    mGlyphL = input.GlyphForGuestL != 0U ? input.GlyphForGuestL : B::L;
    mGlyphR = input.GlyphForGuestR != 0U ? input.GlyphForGuestR : B::R;

    // Inspect lower-screen draw probes (Clip 5/6 OVERFLOW-FREE: <= 4 quads total!).
    // Probe 1 matches ONLY P_MarioA_00_00 (1 quad: 1P [217..245] vs 2P [192..220]).
    // Probe 0 matches ONLY StarCoin_00 64x64 sprites (<= 3 quads).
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

    // Prefer verified direct guest RAM (PlaySceneInfoMeter StarCoin[0..2]+0x191)
    // when available; fall back seamlessly to the 4-quad-max probe path on other builds!
    const bool is2P = (snap.Valid && snap.CourseStarCoinsValid)
        ? snap.CourseIs2P
        : (mario2PSeen && !mario1PSeen);
    mIs2PCourse = is2P;
    mUpperFadeAlpha = std::clamp(input.UpperFadeAlpha, 0.0F, 1.0F);
    if (snap.Valid && snap.CourseStarCoinsValid) {
        for (size_t s = 0U; s < 3U; ++s) {
            mCollected[s] = ((snap.CourseStarCoinsMask & static_cast<uint8_t>(1U << s)) != 0U);
        }
    } else {
        mCollected = is2P ? collected2P : collected1P;
    }
    const bool courseActiveSeen = mario1PSeen || mario2PSeen ||
                                  (snap.Valid && snap.CourseStarCoinsValid);

    // Auto-close Full World Map if we leave ScCourseSelect or a modal/pause appears.
    const bool onWorldMap = (snap.Valid && snap.Scene == Nsmb2SceneId::CourseSelect &&
                             !IsPanelVisible(snap.CommonWindowState)) ||
                            (!snap.Valid && worldMapProbeSeen && !input.LowerHudPresent);
    if (!onWorldMap || input.SettingsMenuOpen || input.Blocked || input.HideHud ||
        input.LowerScreenShown || input.UpperFadeAlpha >= 0.50F) {
        mFullWorldMapOpen = false;
    }

    const uint32_t pressedButtons = input.GuestPadValid ? input.GuestPressed : input.Pressed;
    const uint32_t heldButtons = input.GuestPadValid ? input.GuestHeld : input.Held;

    // USER-016: Minus (-) toggles our native NSMBUD Full World Map & World Switcher
    // on the World Map (NEVER opening the raw 3DS 4:3 CourseSelect bottom screen!).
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
        mPrevHidHud = (mMode == Nsmb2OverlayMode::CoursePause) ||
                      (mMode == Nsmb2OverlayMode::CutsceneClean && mCutsceneHidesHud);
        mPrevMode = mMode;
        mMode = nextMode;
        mModeFrames = 0U;
        mModeEnteredAt = input.Seconds;
        ClearHitBoxes();
    } else if (mModeFrames < 0xFFFFFFFFU) {
        ++mModeFrames;
    }

    if (mMode != Nsmb2OverlayMode::CutsceneClean) {
        mCutsceneHidesHud = false;
    }

    switch (mMode) {
    case Nsmb2OverlayMode::CutsceneClean:
        // Zero black 4:3 box or dim overlay over Peach's Castle / boot transitions!
        res.SuppressAutoModal = true;
        // During in-course iris/circle/pipe/death wipes OR while PauseTop_00
        // finishes fading out after CommonWindowA closes, hide all relocated
        // LowerHud/UpperHud regions in lockstep with our overlay so the native
        // grey Reserve Item square never floats over a black iris wipe and the
        // gameplay HUD + TotalCoin ribbon never collide with the PAUSE banner!
        mCutsceneHidesHud = snap.Valid && snap.Scene == Nsmb2SceneId::Course &&
                            (snap.TopWipeActive || IsPanelVisible(snap.CoursePauseTopState));
        if (mCutsceneHidesHud) {
            res.HideHud = true;
        }
        break;

    case Nsmb2OverlayMode::TitlePlayerSelect:
    case Nsmb2OverlayMode::TitleMarioSelect:
    case Nsmb2OverlayMode::TitleFileSelect:
    case Nsmb2OverlayMode::TitleOption:
    case Nsmb2OverlayMode::WorldMapPause:
    case Nsmb2OverlayMode::CoursePause:
        // Suppress raw 3DS 4:3 modal and its 58% grey dim scrim; native guest
        // D-Pad / L-Stick / A / B / + pass straight through with zero latency!
        res.SuppressAutoModal = true;
        // Post-pause lockstep sync: hide ALL relocated LowerHudRegions (Lives,
        // Star Coins, Score, Reserve Item) AND UpperHudRegions (Coins, Timer,
        // P-Meter) for the ENTIRE Opening/Active/Closing lifecycle of Pause so
        // every HUD element vanishes and returns together on the EXACT SAME frame!
        if (mMode == Nsmb2OverlayMode::CoursePause) {
            res.HideHud = true;
        }
        // Player-driven handheld touch pass-through: tapping an OG menu button
        // forwards directly to the matching lower-screen button center.
        if (!input.SettingsMenuOpen && input.PointerDown) {
            res.SwallowPointer = true;
            for (size_t i = 0U; i < mHitBoxCount; ++i) {
                if (mHitBoxes[i].ContainsNorm(input.PointerX, input.PointerY,
                                              mLastCanvasW, mLastCanvasH)) {
                    res.GuestTouch = true;
                    res.GuestTouchX = mHitBoxes[i].LowerTouchX;
                    res.GuestTouchY = mHitBoxes[i].LowerTouchY;
                    break;
                }
            }
        }
        break;

    case Nsmb2OverlayMode::WorldMapHud:
        // Keep the lower screen crisp for our large framed ScreenRegion map card
        // without double-showing Starboard's legacy small corner PiP.
        res.SuppressAutoModal = true;
        if (!input.SettingsMenuOpen && input.PointerDown) {
            const auto card = ComputeWorldMapCardLayout(mLastCanvasW, mLastCanvasH);
            const float px = input.PointerX * mLastCanvasW;
            const float py = input.PointerY * mLastCanvasH;
            if (px >= card.OuterCard.X && px <= card.OuterCard.X + card.OuterCard.W &&
                py >= card.OuterCard.Y && py <= card.OuterCard.Y + card.OuterCard.H) {
                res.SwallowPointer = true;
                // Tapping the World Map card opens our NATIVE NSMBUD Full World Map!
                mFullWorldMapOpen = true;
                const uint8_t curW = (snap.Valid && snap.ActiveSaveSlot < 3U &&
                                      snap.SaveSlots[snap.ActiveSaveSlot].World < 9U)
                    ? snap.SaveSlots[snap.ActiveSaveSlot].World : 0U;
                mWorldMapCursor = curW;
                mMode = Nsmb2OverlayMode::WorldMapFullView;
                mModeEnteredAt = input.Seconds;
                ClearHitBoxes();
            }
        }
        break;

    case Nsmb2OverlayMode::WorldMapFullView: {
        // USER-016: Native NSMBUD Full World Map & 9-World Switcher!
        // Suppress raw 3DS 4:3 bottom screen, swallow movement/face buttons so
        // Mario stays on his current node while browsing Worlds, and forward
        // direct player-driven GuestTouch ONLY while A or touchscreen is held!
        res.SuppressAutoModal = true;
        res.SwallowSticks = true;
        res.SwallowButtons |= (B::Up | B::Down | B::Left | B::Right |
                               B::A | B::B | B::Minus | B::L | B::R | B::ZL | B::ZR);

        if ((pressedButtons & B::B) != 0U) {
            mFullWorldMapOpen = false;
            mMode = Nsmb2OverlayMode::WorldMapHud;
            mModeEnteredAt = input.Seconds;
            ClearHitBoxes();
            break;
        }

        // Navigate unlocked worlds cleanly with D-Pad / Stick / L / R / ZL / ZR.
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

        // Pure player-driven pass-through hold on A -> touches the selected
        // World's exact CourseSelect_00 B_OnOff center ONLY while A is held!
        if ((heldButtons & B::A) != 0U && mWorldMapCursor < kWorldNodes.size() &&
            IsWorldUnlocked(mWorldMapCursor)) {
            res.GuestTouch = true;
            res.GuestTouchX = kWorldNodes[mWorldMapCursor].TouchX;
            res.GuestTouchY = kWorldNodes[mWorldMapCursor].TouchY;
        } else if (input.PointerDown) {
            res.SwallowPointer = true;
            for (size_t i = 0U; i < mHitBoxCount; ++i) {
                if (mHitBoxes[i].ContainsNorm(input.PointerX, input.PointerY,
                                              mLastCanvasW, mLastCanvasH)) {
                    if (i < kWorldNodes.size() && IsWorldUnlocked(static_cast<uint8_t>(i))) {
                        mWorldMapCursor = static_cast<uint8_t>(i);
                        res.GuestTouch = true;
                        res.GuestTouchX = mHitBoxes[i].LowerTouchX;
                        res.GuestTouchY = mHitBoxes[i].LowerTouchY;
                    }
                    break;
                }
            }
        }
        break;
    }

    case Nsmb2OverlayMode::CourseHud: {
        // USER-015: Pure player-driven pass-through hold on ZL ONLY drops the
        // Reserve Item directly by holding StockIcon_00's touch center while
        // ZL is physically held (ZERO timed/frame-counted injection!).
        // ZR stays unswallowed so ZlZrAsShoulders mirrors ZR -> R (Spin Jump /
        // Mid-Air Twirl) just like New Super Mario Bros. U Deluxe!
        const bool holdReserve = !input.SettingsMenuOpen && ((heldButtons & B::ZL) != 0U);
        if (holdReserve) {
            res.SwallowButtons |= B::ZL;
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
    case Nsmb2OverlayMode::TitlePlayerSelect:
    case Nsmb2OverlayMode::TitleMarioSelect:
    case Nsmb2OverlayMode::TitleFileSelect:
    case Nsmb2OverlayMode::TitleOption:
    case Nsmb2OverlayMode::WorldMapHud:
    case Nsmb2OverlayMode::WorldMapFullView:
    case Nsmb2OverlayMode::WorldMapPause:
    case Nsmb2OverlayMode::CoursePause:
    case Nsmb2OverlayMode::CourseHud:
        return true;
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
    mTexBubbleIcon = LoadDarcBclimTexture(
        cache, mTexBubbleIcon, "Layout/BubbleIcon.arc", "ht_Bubble_00.bclim", 128U);
    mTexMarioSide = LoadDarcBclimTexture(
        cache, mTexMarioSide, "Layout/PlayerSelect.arc", "ht_MarioSideL_00.bclim", 256U);
    mTexLuigiSide = LoadDarcBclimTexture(
        cache, mTexLuigiSide, "Layout/PlayerSelect.arc", "ht_LuigiSideL_00.bclim", 256U);
    mTexMarioHead = LoadDarcBclimTexture(
        cache, mTexMarioHead, "Layout/FileSelect.arc", "tt_MarioA_00.bclim", 128U);
    mTexGoldStar = LoadDarcBclimTexture(
        cache, mTexGoldStar, "Layout/FileSelect.arc", "tt_Star16_00.bclim", 64U);
    mTexTotalCoin = LoadDarcBclimTexture(
        cache, mTexTotalCoin, "Layout/CourseSelect.arc", "os_TotalCoin32_00.bclim", 128U);

    // Authentic OG NSMB2 button, cursor, dialog window, and item-box .bclim pieces.
    mTexBtnLeft = LoadDarcBclimTexture(
        cache, mTexBtnLeft, "Layout/PlayerSelect.arc", "tr_ButtonParts2Left_00.bclim", 128U);
    mTexBtnCenter = LoadDarcBclimTexture(
        cache, mTexBtnCenter, "Layout/PlayerSelect.arc", "tr_ButtonParts2Center_00.bclim", 128U);
    mTexCursorTop = LoadDarcBclimTexture(
        cache, mTexCursorTop, "Layout/PlayerSelect.arc", "ht_SelectWindowT_00.bclim", 128U);
    mTexCursorBot = LoadDarcBclimTexture(
        cache, mTexCursorBot, "Layout/PlayerSelect.arc", "ht_SelectWindowB_00.bclim", 128U);
    mTexWhiteBtnLeft = LoadDarcBclimTexture(
        cache, mTexWhiteBtnLeft, "Layout/CommonWindowA.arc", "tt_WhiteButtonB_L_00.bclim", 128U);
    mTexWhiteBtnCenter = LoadDarcBclimTexture(
        cache, mTexWhiteBtnCenter, "Layout/CommonWindowA.arc", "tt_WhiteButtonB_C_00.bclim", 128U);
    mTexWinCornerTop = LoadDarcBclimTexture(
        cache, mTexWinCornerTop, "Layout/CommonWindowA.arc", "tt_CommonW2_LU_01.bclim", 128U);
    mTexWinCornerBot = LoadDarcBclimTexture(
        cache, mTexWinCornerBot, "Layout/CommonWindowA.arc", "tt_CommonW2_LD_01.bclim", 128U);
    mTexItemWinTop = LoadDarcBclimTexture(
        cache, mTexItemWinTop, "Layout/StockIcon.arc", "ht_ItemWindowLT_00.bclim", 128U);
    mTexItemWinBot = LoadDarcBclimTexture(
        cache, mTexItemWinBot, "Layout/StockIcon.arc", "ht_ItemWindowLD_00.bclim", 128U);

    constexpr std::array<std::string_view, 9> kWorldTexNames = {
        "tt_World01_00.bclim",
        "tt_World02_00.bclim",
        "tt_World03_00.bclim",
        "tt_World04_00.bclim",
        "tt_World05_00.bclim",
        "tt_World06_00.bclim",
        "tt_WorldKinoko_00.bclim",
        "tt_WorldFlower_00.bclim",
        "tt_WorldStar_00.bclim",
    };
    for (size_t w = 0U; w < kWorldTexNames.size(); ++w) {
        mTexWorldArt[w] = LoadDarcBclimTexture(
            cache, mTexWorldArt[w], "Layout/CourseSelect.arc", kWorldTexNames[w], 256U);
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
    case Nsmb2OverlayMode::TitlePlayerSelect:
        DrawTitlePlayerSelect(canvas, seconds);
        break;
    case Nsmb2OverlayMode::TitleMarioSelect:
        DrawTitleMarioSelect(canvas, seconds);
        break;
    case Nsmb2OverlayMode::TitleFileSelect:
        DrawTitleFileSelect(canvas, seconds);
        break;
    case Nsmb2OverlayMode::TitleOption:
        DrawTitleOption(canvas, seconds);
        break;
    case Nsmb2OverlayMode::WorldMapPause:
        DrawPauseCard(canvas, seconds, true);
        break;
    case Nsmb2OverlayMode::CoursePause:
        // 0-frame pause-open lockstep (exact symmetric mirror of DrawCourseHud's
        // pause-resume hold): CtrWidescreenFilter applies HideHud=true on the next
        // presented frame, so keep CourseHud chrome visible on mModeFrames == 0U
        // so Lives, Star Coins, Coins, Reserve frame/[ZL], Score, and Timer all
        // vanish together on the exact same frame the Pause card opens.
        if (mPrevMode == Nsmb2OverlayMode::CourseHud && mModeFrames == 0U) {
            DrawCourseHud(canvas, seconds);
        } else {
            DrawPauseCard(canvas, seconds, false);
        }
        break;
    case Nsmb2OverlayMode::CutsceneClean:
        // 0-frame course-wipe lockstep: keep CourseHud chrome visible on frame 0
        // while CtrWidescreenFilter applies HideHud=true on the next presented frame.
        if (mPrevMode == Nsmb2OverlayMode::CourseHud && mModeFrames == 0U && mCutsceneHidesHud) {
            DrawCourseHud(canvas, seconds);
        }
        break;
    default:
        break;
    }
}

void Nsmb2NsmbudOverlay::DrawCourseHud(Canvas& canvas, double /*seconds*/) noexcept {
    // 0-frame post-pause / post-wipe lockstep: when leaving CoursePause or an
    // in-course CutsceneClean iris wipe, CtrWidescreenFilter re-enables
    // LowerHud/UpperHud composition on the next presented frame; hold overlay
    // HUD chrome (empty Star Coin rings + Reserve frame) for that 1 frame so
    // Lives, Star Coins, Coins, Reserve Item, Score, and Timer all return
    // together on the exact same presented frame!
    if (mPrevHidHud && mModeFrames == 0U) {
        return;
    }
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float scale = h / 240.0F;
    const float s = h / 720.0F;

    // 1. USER-013: Dashed transparent empty Star Coin slots in Top-Left Row 2
    //    directly beneath Mario's Lives (matching NSMBUD reference screenshot).
    const uint32_t diskFill = Rgba(18, 22, 30, 108);
    const uint32_t shadowTint = Rgba(12, 10, 6, 185);
    const uint32_t ringTint = Rgba(255, 250, 232, 238);
    const float shadowOffY = std::max(1.0F, scale * 0.35F);

    for (size_t i = 0U; i < 3U; ++i) {
        if (mCollected[i]) {
            continue;
        }
        const auto g = ComputeStarCoinSlotRect(i, w, h, mIs2PCourse);
        const float radius = g.Diameter * 0.5F;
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

    // 2. Authentic compact NSMB2 Reserve Item frame using ht_ItemWindowLT/LD_00.bclim
    //    (hollow center lets LowerHudRegion 1's live item sprite shine through cleanly)
    //    + compact SM3DL-style [ZL] hint badge tucked cleanly on the bottom rim.
    const Rect reserve = ComputeReserveBoxRect(w, h);
    const float framePad = 2.0F * s;
    const Rect frameRect{reserve.X - framePad, reserve.Y - framePad,
                         reserve.W + framePad * 2.0F, reserve.H + framePad * 2.0F};
    if (mTexItemWinTop != 0U && mTexItemWinBot != 0U) {
        const float halfW = frameRect.W * 0.5F;
        const float halfH = frameRect.H * 0.5F;
        const uint32_t frameTint = Rgba(255, 240, 178, 228);
        canvas.Image(mTexItemWinTop, {frameRect.X, frameRect.Y, halfW, halfH}, 0.0F, 0.0F, 1.0F, 1.0F, frameTint);
        canvas.Image(mTexItemWinTop, {frameRect.X + halfW, frameRect.Y, halfW, halfH}, 1.0F, 0.0F, 0.0F, 1.0F, frameTint);
        canvas.Image(mTexItemWinBot, {frameRect.X, frameRect.Y + halfH, halfW, halfH}, 0.0F, 0.0F, 1.0F, 1.0F, frameTint);
        canvas.Image(mTexItemWinBot, {frameRect.X + halfW, frameRect.Y + halfH, halfW, halfH}, 1.0F, 0.0F, 0.0F, 1.0F, frameTint);
    } else {
        canvas.StrokeRect(frameRect, Rgba(248, 212, 86, 225), 9.0F * s, std::max(1.5F, 2.0F * s));
    }
    const float capSz = std::max(14.0F, 17.0F * s);
    const float badgeCx = reserve.X + reserve.W * 0.5F;
    const float badgeCy = reserve.Y + reserve.H + capSz * 0.28F;
    DrawCompactSwitchBadge(canvas, mGlyphZl, badgeCx, badgeCy, capSz, s, 0.96F);

    // 3. 2P Couch Co-op compatibility: compact NSMBUD Bubble prompt pill in
    //    bottom-right using NSMB2's own ht_Bubble_00 sprite.
    if (mIs2PCourse) {
        const float bPillH = 38.0F * s;
        const float iconD = 28.0F * s;
        const float padX = 10.0F * s;
        const float gap = 6.0F * s;
        const float fSz = 15.0F * s;
        const auto lblSz = canvas.MeasureText(Font::Text, fSz, "L+R");
        const float textW = lblSz.W > 1.0F ? lblSz.W : (28.0F * s);
        const float bPillW = padX + iconD + gap + textW + padX;
        const float px = w - 18.0F * s - bPillW;
        const float py = h - 14.0F * s - bPillH;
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

    // 100% native CourseSelect_00 World Map overview widget (P_MapBace):
    // Keep rectangular (Round = false) and render hairline rim + (-) badge at
    // full alpha immediately so closing Full World Map never flashes a borderless
    // frame-0 minimap or smudged badge!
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

    // Subtle drop shadow + crisp hairline rim hugging the native map widget.
    canvas.StrokeRect({m.X - 1.0F * s, m.Y + 1.5F * s, m.W + 2.0F * s, m.H + 2.0F * s},
                      ScaleAlpha(kColShadow, 0.55F), 2.0F * s, std::max(2.0F, 3.0F * s));
    canvas.StrokeRect(m, Rgba(172, 172, 172, 245), 2.0F * s, std::max(1.5F, 2.0F * s));

    // Compact SM3DL-style (-) Switch button hint placed cleanly just outside the
    // lower-left corner of the native map widget so zero map pixels are covered.
    const float glyphSz = std::max(18.0F, 22.0F * s);
    const float badgeCx = m.X - glyphSz * 0.88F;
    const float badgeCy = m.Y + m.H - glyphSz * 0.56F;
    DrawCompactSwitchBadge(canvas, B::Minus, badgeCx, badgeCy, glyphSz, s, 1.0F);
}

void Nsmb2NsmbudOverlay::DrawWorldMapFullView(Canvas& canvas, double seconds) noexcept {
    // USER-016: Native NSMBUD Full World Map & 9-World Switcher!
    // ZERO raw 3DS 4:3 CourseSelect bottom-screen slab, ZERO striped 3DS box,
    // ZERO black rim, ZERO leaking Total Coin bar!
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const float t = EaseOutQuad(static_cast<float>((seconds - mModeEnteredAt) / 0.05));
    const std::string lang = mLangOverride.empty()
        ? StarboardCtr::TitleActiveLanguageCode()
        : std::string(mLangOverride);
    const auto str = GetNsmb2LocalizedStrings(lang);

    ClearHitBoxes();

    const float pop = 0.96F + 0.04F * t;
    const float panelW = 860.0F * s * pop;
    const float panelH = 474.0F * s * pop;
    const Rect panel{(w - panelW) * 0.5F, (h - panelH) * 0.5F, panelW, panelH};
    const float rad = 22.0F * s;

    // 1. Live magnified Course-Line Map cropped strictly inside P_MapBace's grey
    //    bevel crease [20.5..299.5, 9.5..80.5] at exact native aspect ratio so
    //    zero outer white corner pixels or 3DS stripes ever appear!
    const float headerH = 50.0F * s * pop;
    const float mapPadX = 28.0F * s * pop;
    const float mapTopY = panel.Y + headerH + 14.0F * s * pop;
    const float mapW = std::min(panelW - mapPadX * 2.0F, 650.0F * s * pop);
    const float mapH = mapW * ((kWorldMapSrcBottom - kWorldMapSrcTop) /
                               (kWorldMapSrcRight - kWorldMapSrcLeft));
    const Rect mapRect{panel.X + (panelW - mapW) * 0.5F, mapTopY, mapW, mapH};

    // Soft atmospheric vignette strictly OUTSIDE mapRect (4 strips) so:
    //   - All 4 rounded outer corners of `panel` sit over uniform dimmed backdrop
    //   - Opaque cream `panel` fills paint cleanly over the scrim inside `panel`
    //   - ZERO scrim pixels ever touch `mapRect`'s ScreenRegion (crisp native colors!)
    const uint32_t scrim = ScaleAlpha(Rgba(12, 20, 38, 118), t);
    canvas.FillRect({0.0F, 0.0F, w, mapRect.Y}, scrim, 0.0F);
    canvas.FillRect({0.0F, mapRect.Y + mapRect.H, w, h - (mapRect.Y + mapRect.H)}, scrim, 0.0F);
    canvas.FillRect({0.0F, mapRect.Y, mapRect.X, mapRect.H}, scrim, 0.0F);
    canvas.FillRect({mapRect.X + mapRect.W, mapRect.Y, w - (mapRect.X + mapRect.W), mapRect.H}, scrim, 0.0F);

    StarboardCtr::TitleOverlayScreenRegion region{};
    region.Target = mapRect;
    region.SourceLeft = kWorldMapSrcLeft;
    region.SourceTop = kWorldMapSrcTop;
    region.SourceRight = kWorldMapSrcRight;
    region.SourceBottom = kWorldMapSrcBottom;
    region.Round = false;
    canvas.ScreenRegion(region);

    // 2. Paint cohesive OG NSMB2 warm cream-and-gold window shell AROUND mapRect
    //    (matching DrawPauseCard / DrawTitleOption; zero modern red header bar!).
    const uint32_t cream = ScaleAlpha(kColCream, t);
    canvas.StrokeRect({panel.X - 1.5F * s, panel.Y + 2.0F * s, panel.W + 3.0F * s, panel.H + 3.5F * s},
                      ScaleAlpha(kColShadow, 0.86F * t), rad + 1.5F * s, 8.0F * s);
    // Header + strips above/left/right/below mapRect (1px interior overlap prevents subpixel seams).
    const Rect hdr{panel.X, panel.Y, panel.W, headerH};
    canvas.FillRectCorners(hdr, cream, rad, C::Top);
    canvas.FillRect({panel.X, hdr.Y + hdr.H - 1.0F * s, panel.W, mapRect.Y - (hdr.Y + hdr.H) + 2.0F * s}, cream, 0.0F);
    canvas.FillRect({panel.X, mapRect.Y - 1.0F * s, mapRect.X - panel.X + 1.0F * s, mapRect.H + 2.0F * s}, cream, 0.0F);
    canvas.FillRect({mapRect.X + mapRect.W - 1.0F * s, mapRect.Y - 1.0F * s,
                     (panel.X + panel.W) - (mapRect.X + mapRect.W) + 1.0F * s, mapRect.H + 2.0F * s}, cream, 0.0F);
    const float lowerY = mapRect.Y + mapRect.H;
    const float footerH = 44.0F * s * pop;
    const float switcherH = (panel.Y + panel.H - footerH) - lowerY;
    canvas.FillRect({panel.X, lowerY - 1.0F * s, panel.W, switcherH + 3.0F * s}, cream, 0.0F);
    const Rect ftr{panel.X, panel.Y + panel.H - footerH, panel.W, footerH};
    canvas.FillRectCorners(ftr, ScaleAlpha(Rgba(244, 236, 214, 252), t), rad, C::Bottom);

    // Authentic NSMB2 CommonWindowA corners + warm gold trim.
    if (mTexWinCornerTop != 0U && mTexWinCornerBot != 0U) {
        const float cs = 28.0F * s;
        const uint32_t cornerTint = ScaleAlpha(Rgba(248, 220, 118, 235), t);
        canvas.Image(mTexWinCornerTop, {panel.X, panel.Y, cs, cs}, 0.0F, 0.0F, 1.0F, 1.0F, cornerTint);
        canvas.Image(mTexWinCornerTop, {panel.X + panel.W - cs, panel.Y, cs, cs}, 1.0F, 0.0F, 0.0F, 1.0F, cornerTint);
        canvas.Image(mTexWinCornerBot, {panel.X, panel.Y + panel.H - cs, cs, cs}, 0.0F, 0.0F, 1.0F, 1.0F, cornerTint);
        canvas.Image(mTexWinCornerBot, {panel.X + panel.W - cs, panel.Y + panel.H - cs, cs, cs}, 1.0F, 0.0F, 0.0F, 1.0F, cornerTint);
    }
    canvas.FillRect({hdr.X + 26.0F * s, hdr.Y + hdr.H - 2.0F * s, hdr.W - 52.0F * s, 2.0F * s},
                    ScaleAlpha(Rgba(226, 186, 62, 220), t), 0.0F);
    canvas.StrokeRect(mapRect, ScaleAlpha(Rgba(172, 172, 172, 245), t), 4.0F * s, std::max(2.0F, 2.5F * s));
    canvas.StrokeRect(panel, ScaleAlpha(Rgba(226, 186, 62, 242), t), rad, std::max(2.5F, 3.2F * s));

    // Header title: "<Current World> - Course Map" in cohesive crimson ink.
    const uint8_t curWorld = (mSnap.Valid && mSnap.ActiveSaveSlot < 3U &&
                              mSnap.SaveSlots[mSnap.ActiveSaveSlot].World < 9U)
        ? mSnap.SaveSlots[mSnap.ActiveSaveSlot].World : 0U;
    std::string hdrTitle = FormatWorldLabel(curWorld, str);
    hdrTitle += " - ";
    hdrTitle += str.CourseMapSuffix;
    DrawCenteredText(canvas, Font::Title, 25.0F * s, {hdr.X, hdr.Y + 2.0F * s, hdr.W, hdr.H - 2.0F * s},
                     ScaleAlpha(kColMarioRed, t), hdrTitle, false, s);

    // 3. Native NSMBUD 9-World Branching Graph Switcher below the magnified map!
    const float swPadX = 36.0F * s * pop;
    const float swPadY = 18.0F * s * pop;
    const float swX = panel.X + swPadX;
    const float swY = lowerY + swPadY;
    const float swW = panel.W - swPadX * 2.0F;
    const float swH = std::max(100.0F * s, switcherH - swPadY * 2.0F);

    const float xCenterBias = IsWorldUnlocked(8U) ? 0.0F : 0.07F;
    const auto nodeCenter = [&](size_t idx) -> std::pair<float, float> {
        return {swX + (kWorldNodes[idx].LayoutX + xCenterBias) * swW, swY + kWorldNodes[idx].LayoutY * swH};
    };

    // Draw connecting world-graph roads (main path + Mushroom/Flower/Star branches).
    constexpr std::array<std::pair<uint8_t, uint8_t>, 9> kWorldEdges = {{
        {0U, 1U}, {1U, 2U}, {2U, 3U}, {3U, 4U}, {4U, 5U},
        {0U, 6U}, {6U, 2U}, {2U, 7U}, {7U, 4U},
    }};
    for (const auto& [a, b] : kWorldEdges) {
        const auto [ax, ay] = nodeCenter(a);
        const auto [bx, by] = nodeCenter(b);
        const bool unlockedEdge = IsWorldUnlocked(a) && IsWorldUnlocked(b);
        const uint32_t edgeCol = ScaleAlpha(unlockedEdge ? kColCoinGold : Rgba(202, 194, 178, 190), t);
        DrawThickRoad(canvas, ax, ay, bx, by, edgeCol, std::max(3.0F, 5.5F * s));
    }
    if (IsWorldUnlocked(8U)) {
        const auto [ax, ay] = nodeCenter(5U);
        const auto [bx, by] = nodeCenter(8U);
        DrawThickRoad(canvas, ax, ay, bx, by, ScaleAlpha(kColCoinGold, t), std::max(3.0F, 5.5F * s));
    }

    // Draw the 9 World Medallion cards (W1..W6, W-Mushroom, W-Flower, W-Star).
    const float cardW = 92.0F * s * pop;
    const float cardH = 52.0F * s * pop;
    for (size_t i = 0U; i < kWorldNodes.size(); ++i) {
        const bool unlocked = IsWorldUnlocked(static_cast<uint8_t>(i));
        if (i == 8U && !unlocked) {
            continue; // World Star stays hidden until unlocked, matching NSMB2!
        }
        const auto [cx, cy] = nodeCenter(i);
        const Rect wr{cx - cardW * 0.5F, cy - cardH * 0.5F, cardW, cardH};
        const bool sel = (mWorldMapCursor == static_cast<uint8_t>(i));
        const bool isCurrent = (curWorld == static_cast<uint8_t>(i));
        AddHitBox(wr, kWorldNodes[i].TouchX, kWorldNodes[i].TouchY);

        if (unlocked) {
            // tt_WhiteButtonB_L/C_00.bclim has built-in transparent outer shadow
            // padding (~6px H / ~5px V); expand draw rect so the visible card
            // body matches locked W? tiles in width, height, and vertical center!
            const float padX = 6.0F * s;
            const float padY = 5.0F * s;
            const Rect btnRect{wr.X - padX, wr.Y - padY, wr.W + padX * 2.0F, wr.H + padY * 2.0F};
            DrawOgButton3Slice(canvas, btnRect, sel, s, seconds, t,
                               sel ? kColWhite : kColPillIdle,
                               mTexWhiteBtnLeft, mTexWhiteBtnCenter,
                               mTexCursorTop, mTexCursorBot,
                               isCurrent ? kColMarioRed : kColCoinGold);
            const float lift = sel ? -2.0F * s : 0.0F;
            if (mTexWorldArt[i] != 0U) {
                const Rect artRect{wr.X + 4.0F * s, wr.Y + lift + 3.0F * s,
                                   wr.W - 8.0F * s, (wr.H - 6.0F * s) * 0.48F};
                canvas.Image(mTexWorldArt[i], artRect, 0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, t));
            }
            const Rect lblRect{wr.X + 4.0F * s, wr.Y + lift + wr.H * 0.48F,
                               wr.W - 8.0F * s, wr.H * 0.46F};
            DrawCenteredText(canvas, sel ? Font::Title : Font::Text,
                             (sel ? 15.5F : 15.0F) * s, lblRect,
                             ScaleAlpha(sel ? kColMarioRed : kColInk, t),
                             kWorldNodes[i].ShortTag, false, s);
            if (isCurrent) {
                // Dock Mario badge inside top-left of card well clear of corner brackets.
                const float headSz = 17.5F * s;
                const Rect headRect{wr.X + 5.5F * s, wr.Y + lift + 4.0F * s, headSz, headSz};
                if (mTexMarioHead != 0U) {
                    canvas.Image(mTexMarioHead, headRect, 0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, t));
                } else {
                    canvas.FillCircle(headRect.X + headSz * 0.5F, headRect.Y + headSz * 0.5F,
                                      headSz * 0.45F, ScaleAlpha(kColMarioRed, t));
                }
            }
        } else {
            const float lRad = 13.0F * s;
            canvas.FillRect(wr, ScaleAlpha(Rgba(234, 228, 214, 225), t), lRad);
            canvas.StrokeRect(wr, ScaleAlpha(Rgba(188, 180, 166, 210), t), lRad, std::max(1.5F, 2.0F * s));
            DrawCenteredText(canvas, Font::Text, 16.5F * s,
                             {wr.X, wr.Y + 2.5F * s, wr.W, wr.H},
                             ScaleAlpha(Rgba(136, 126, 112, 235), t), "W?", false, s);
        }
    }

    // 4. Clean Switch button footer inside the native card.
    const float fcy = ftr.Y + ftr.H * 0.5F;
    const float gSz = 19.0F * s;
    const float fSz = 16.0F * s;
    float fx = ftr.X + 48.0F * s;
    canvas.ButtonGlyph(B::Left, fx + gSz * 0.52F, fcy, gSz, t);
    fx += gSz * 1.15F;
    fx += DrawSwitchHintPair(canvas, B::Right, str.ChooseWorldHint, fx, fcy, gSz, fSz, kColInk, s, t) + 28.0F * s;
    fx += DrawSwitchHintPair(canvas, B::A, str.TravelHint, fx, fcy, gSz, fSz, kColInk, s, t) + 28.0F * s;
    (void)DrawSwitchHintPair(canvas, B::B, str.CloseHint, fx, fcy, gSz, fSz, kColInk, s, t);
}

void Nsmb2NsmbudOverlay::DrawTitlePlayerSelect(Canvas& canvas, double seconds) noexcept {
    // 100% BRIGHT, UNDIMMED 16:9 TITLE SCREEN with VERTICAL top-to-bottom layout
    // matching NSMB2's exact original Up/Down cursor navigation (Solo -> Co-op ->
    // Options), rendered with NSMB2's own tr_ButtonParts2 .bclim button artwork!
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const float alpha = EaseOutQuad(static_cast<float>((seconds - mModeEnteredAt) / 0.05)) *
                        std::clamp(1.0F - mUpperFadeAlpha, 0.0F, 1.0F);
    const std::string lang = mLangOverride.empty()
        ? StarboardCtr::TitleActiveLanguageCode()
        : std::string(mLangOverride);
    const auto str = GetNsmb2LocalizedStrings(lang);

    ClearHitBoxes();

    // PlayerSelect / TitleModeSelect cursor (1=Solo Play, 2=Co-op Play, 0=Options).
    const int32_t cur = mSnap.PlayerSelectCursor;
    const bool soloSel = (cur == 1);
    const bool coopSel = (cur == 2);
    const bool optSel = (cur == 0);

    // Vertical top-to-bottom stack cleanly below the 0.68x lifted 3D Title Logo
    // and above the (C) 2012 Nintendo copyright bar!
    const float cardW = 316.0F * s;
    const float cardH = 66.0F * s;
    const float gapY = 14.0F * s;
    const float optW = 244.0F * s;
    const float optH = 44.0F * s;
    const float startY = h * 0.570F;

    const Rect soloRect{(w - cardW) * 0.5F, startY, cardW, cardH};
    const Rect coopRect{(w - cardW) * 0.5F, startY + cardH + gapY, cardW, cardH};
    const Rect optRect{(w - optW) * 0.5F, coopRect.Y + cardH + gapY, optW, optH};

    // Register exact PlayerSelect_00 lower-screen touch centers for handheld taps.
    AddHitBox(soloRect, 160U, 96U);
    AddHitBox(coopRect, 160U, 163U);
    AddHitBox(optRect, 160U, 224U);

    // Button 1 (Top): Solo Play (authentic NSMB2 button + ht_MarioSideL_00 art).
    DrawOgButton3Slice(canvas, soloRect, soloSel, s, seconds, alpha,
                       soloSel ? Rgba(255, 248, 220, 255) : Rgba(250, 244, 228, 244),
                       mTexBtnLeft, mTexBtnCenter, mTexCursorTop, mTexCursorBot, kColMarioRed);
    const float artH = cardH * 0.78F;
    const float artW = artH * 0.80F;
    const float soloLift = soloSel ? -2.0F * s : 0.0F;
    if (mTexMarioSide != 0U) {
        canvas.Image(mTexMarioSide,
                     {soloRect.X + soloRect.W - artW - 18.0F * s,
                      soloRect.Y + (cardH - artH) * 0.5F + soloLift,
                      artW, artH},
                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
    } else {
        canvas.FillCircle(soloRect.X + soloRect.W - 38.0F * s, soloRect.Y + cardH * 0.5F,
                          18.0F * s, ScaleAlpha(kColMarioRed, alpha));
    }
    const Rect soloLabel{soloRect.X + 20.0F * s, soloRect.Y + soloLift,
                         soloRect.W - artW - 38.0F * s, cardH};
    DrawCenteredText(canvas, soloSel ? Font::Title : Font::Text,
                     (soloSel ? 24.0F : 22.5F) * s, soloLabel,
                     ScaleAlpha(soloSel ? kColMarioRed : kColInk, alpha), str.SoloPlay, false, s);

    // Button 2 (Middle): Co-op Play (authentic NSMB2 button + Mario & Luigi art).
    DrawOgButton3Slice(canvas, coopRect, coopSel, s, seconds, alpha,
                       coopSel ? Rgba(244, 255, 244, 255) : Rgba(250, 244, 228, 244),
                       mTexBtnLeft, mTexBtnCenter, mTexCursorTop, mTexCursorBot, kColLuigiGreen);
    const float art2H = cardH * 0.78F;
    const float art2W = art2H * 0.80F;
    const float coopLift = coopSel ? -2.0F * s : 0.0F;
    if (mTexMarioSide != 0U && mTexLuigiSide != 0U) {
        canvas.Image(mTexLuigiSide,
                     {coopRect.X + coopRect.W - art2W - 12.0F * s,
                      coopRect.Y + (cardH - art2H) * 0.5F + coopLift, art2W, art2H},
                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
        canvas.Image(mTexMarioSide,
                     {coopRect.X + coopRect.W - art2W * 1.55F - 12.0F * s,
                      coopRect.Y + (cardH - art2H) * 0.5F + coopLift + 1.0F * s, art2W, art2H},
                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
    } else {
        canvas.FillCircle(coopRect.X + coopRect.W - 50.0F * s, coopRect.Y + cardH * 0.5F,
                          15.0F * s, ScaleAlpha(kColMarioRed, alpha));
        canvas.FillCircle(coopRect.X + coopRect.W - 28.0F * s, coopRect.Y + cardH * 0.5F,
                          15.0F * s, ScaleAlpha(kColLuigiGreen, alpha));
    }
    const Rect coopLabel{coopRect.X + 18.0F * s, coopRect.Y + coopLift,
                         coopRect.W - art2W * 1.65F - 28.0F * s, cardH};
    DrawCenteredText(canvas, coopSel ? Font::Title : Font::Text,
                     (coopSel ? 23.5F : 22.0F) * s, coopLabel,
                     ScaleAlpha(coopSel ? kColLuigiGreen : kColInk, alpha), str.CoopPlay, false, s);

    // Button 3 (Bottom): Options (compact authentic NSMB2 button above copyright bar).
    DrawOgButton3Slice(canvas, optRect, optSel, s, seconds, alpha,
                       optSel ? Rgba(255, 248, 220, 255) : Rgba(250, 244, 228, 242),
                       mTexWhiteBtnLeft, mTexWhiteBtnCenter, mTexCursorTop, mTexCursorBot, kColCoinGold);
    DrawCenteredText(canvas, optSel ? Font::Title : Font::Text, 19.5F * s,
                     {optRect.X, optRect.Y - (optSel ? 2.0F * s : 0.0F), optRect.W, optRect.H},
                     ScaleAlpha(optSel ? kColMarioRed : kColInk, alpha), str.Options, false, s);
}

void Nsmb2NsmbudOverlay::DrawTitleMarioSelect(Canvas& canvas, double seconds) noexcept {
    // VERTICAL top-to-bottom stack matching MarioSelect_00 Up/Down navigation
    // (Mario Game top, Coin Rush bottom) using authentic NSMB2 .bclim buttons!
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const float alpha = EaseOutQuad(static_cast<float>((seconds - mModeEnteredAt) / 0.05)) *
                        std::clamp(1.0F - mUpperFadeAlpha, 0.0F, 1.0F);
    const std::string lang = mLangOverride.empty()
        ? StarboardCtr::TitleActiveLanguageCode()
        : std::string(mLangOverride);
    const auto str = GetNsmb2LocalizedStrings(lang);

    ClearHitBoxes();

    const bool marioSel = (mSnap.MarioSelectCursor == 0);
    const bool coinSel = (mSnap.MarioSelectCursor == 1);

    const float cardW = 324.0F * s;
    const float cardH = 70.0F * s;
    const float gapY = 16.0F * s;
    const float startY = h * 0.585F;

    const Rect marioRect{(w - cardW) * 0.5F, startY, cardW, cardH};
    const Rect coinRect{(w - cardW) * 0.5F, startY + cardH + gapY, cardW, cardH};
    AddHitBox(marioRect, 160U, 78U);
    AddHitBox(coinRect, 160U, 126U);

    DrawOgButton3Slice(canvas, marioRect, marioSel, s, seconds, alpha,
                       marioSel ? Rgba(255, 248, 220, 255) : Rgba(250, 244, 228, 244),
                       mTexBtnLeft, mTexBtnCenter, mTexCursorTop, mTexCursorBot, kColMarioRed);
    const float mLift = marioSel ? -2.0F * s : 0.0F;
    if (mTexMarioSide != 0U) {
        const float ah = cardH * 0.80F;
        const float aw = ah * 0.80F;
        canvas.Image(mTexMarioSide,
                     {marioRect.X + marioRect.W - aw - 18.0F * s,
                      marioRect.Y + (cardH - ah) * 0.5F + mLift, aw, ah},
                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
    }
    DrawCenteredText(canvas, marioSel ? Font::Title : Font::Text, 24.5F * s,
                     {marioRect.X + 18.0F * s, marioRect.Y + mLift, marioRect.W - 86.0F * s, cardH},
                     ScaleAlpha(marioSel ? kColMarioRed : kColInk, alpha), str.MarioGame, false, s);

    DrawOgButton3Slice(canvas, coinRect, coinSel, s, seconds, alpha,
                       coinSel ? Rgba(255, 248, 214, 255) : Rgba(250, 244, 228, 244),
                       mTexBtnLeft, mTexBtnCenter, mTexCursorTop, mTexCursorBot, kColCoinGold);
    const float cLift = coinSel ? -2.0F * s : 0.0F;
    if (mTexTotalCoin != 0U) {
        const float ic = 40.0F * s;
        canvas.Image(mTexTotalCoin,
                     {coinRect.X + coinRect.W - ic - 20.0F * s,
                      coinRect.Y + (cardH - ic) * 0.5F + cLift, ic, ic},
                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
    }
    DrawCenteredText(canvas, coinSel ? Font::Title : Font::Text, 24.5F * s,
                     {coinRect.X + 18.0F * s, coinRect.Y + cLift, coinRect.W - 80.0F * s, cardH},
                     ScaleAlpha(coinSel ? Rgba(188, 122, 0, 255) : kColInk, alpha),
                     str.CoinRush, false, s);
}

void Nsmb2NsmbudOverlay::DrawTitleFileSelect(Canvas& canvas, double seconds) noexcept {
    // Bright 100% undimmed 16:9 Title Screen with VERTICAL File 1 / 2 / 3 buttons
    // matching FileSelect_00's exact Up/Down cursor navigation + authentic .bclim art!
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const float alpha = EaseOutQuad(static_cast<float>((seconds - mModeEnteredAt) / 0.05)) *
                        std::clamp(1.0F - mUpperFadeAlpha, 0.0F, 1.0F);
    const std::string lang = mLangOverride.empty()
        ? StarboardCtr::TitleActiveLanguageCode()
        : std::string(mLangOverride);
    const auto str = GetNsmb2LocalizedStrings(lang);

    ClearHitBoxes();

    const float rowW = 436.0F * s;
    const float rowH = 50.0F * s;
    const float gapY = 8.0F * s;
    const float startX = (w - rowW) * 0.5F;
    const float startY = h * 0.560F;

    constexpr std::array<uint16_t, 3> kFileTouchY = {65U, 119U, 173U};

    for (size_t i = 0U; i < 3U; ++i) {
        const Rect r{startX, startY + static_cast<float>(i) * (rowH + gapY), rowW, rowH};
        const bool sel = (mSnap.FileSelectCursor == static_cast<int32_t>(i));
        AddHitBox(r, 160U, kFileTouchY[i]);
        DrawOgButton3Slice(canvas, r, sel, s, seconds, alpha,
                           sel ? Rgba(255, 250, 224, 255) : Rgba(252, 248, 236, 244),
                           mTexWhiteBtnLeft, mTexWhiteBtnCenter,
                           mTexCursorTop, mTexCursorBot, kColMarioRed);

        const float lift = sel ? -2.0F * s : 0.0F;
        // File number medallion centered on the visible white pill face (above
        // tt_WhiteButtonB's built-in bottom shadow bevel) with digit dead-centered!
        const float badgeR = 14.5F * s;
        const float bx = r.X + 28.0F * s;
        const float by = r.Y + lift + rowH * 0.44F;
        canvas.FillCircle(bx, by, badgeR, ScaleAlpha(sel ? kColMarioRed : kColCoinGold, alpha));
        const char numBuf[2] = {static_cast<char>('1' + i), '\0'};
        DrawCenteredText(canvas, sel ? Font::Title : Font::Text, (sel ? 18.5F : 17.5F) * s,
                         {bx - badgeR, by - badgeR + 2.8F * s, badgeR * 2.0F, badgeR * 2.0F},
                         ScaleAlpha(sel ? kColWhite : kColInk, alpha), numBuf, false, s);

        const auto& slot = mSnap.SaveSlots[i];
        if (!slot.Exists) {
            DrawCenteredText(canvas, sel ? Font::Title : Font::Text, (sel ? 21.0F : 20.0F) * s,
                             {r.X + 52.0F * s, r.Y + lift, r.W - 68.0F * s, rowH},
                             ScaleAlpha(sel ? kColMarioRed : kColInk, alpha),
                             str.NewGame, false, s);
        } else {
            const std::string worldStr = FormatWorldLabel(slot.World, str);
            canvas.Text(sel ? Font::Title : Font::Text, (sel ? 20.0F : 19.0F) * s,
                        r.X + 54.0F * s, r.Y + lift + (slot.StarCount > 0U ? 9.0F : 17.0F) * s,
                        ScaleAlpha(sel ? kColMarioRed : kColInk, alpha), worldStr);

            // Profile stars row (up to 5 stars).
            const float starSz = 14.0F * s;
            for (uint8_t st = 0U; st < slot.StarCount && st < 5U; ++st) {
                const float sx = r.X + 54.0F * s + static_cast<float>(st) * (starSz + 3.0F * s);
                const float sy = r.Y + lift + 34.0F * s;
                if (mTexGoldStar != 0U) {
                    canvas.Image(mTexGoldStar, {sx, sy, starSz, starSz},
                                 0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
                } else {
                    canvas.FillCircle(sx + starSz * 0.5F, sy + starSz * 0.5F,
                                      starSz * 0.45F, ScaleAlpha(kColCoinGold, alpha));
                }
            }

            // Quick Save tag (if quick-saved) + right-aligned Mario x Lives.
            if (slot.HasQuickSave) {
                const Rect qs{r.X + rowW - 196.0F * s, r.Y + lift + (rowH - 20.0F * s) * 0.5F,
                              88.0F * s, 20.0F * s};
                canvas.FillRect(qs, ScaleAlpha(kColCoinGold, alpha), 10.0F * s);
                DrawCenteredText(canvas, Font::Text, 12.0F * s, qs,
                                 ScaleAlpha(kColInk, alpha), str.QuickSaveBadge, false, s);
            }

            const float headSz = 22.0F * s;
            const float hx = r.X + rowW - 94.0F * s;
            const float hy = r.Y + lift + (rowH - headSz) * 0.5F;
            if (mTexMarioHead != 0U) {
                canvas.Image(mTexMarioHead, {hx, hy, headSz, headSz},
                             0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
            } else {
                canvas.FillCircle(hx + headSz * 0.5F, hy + headSz * 0.5F,
                                  headSz * 0.45F, ScaleAlpha(kColMarioRed, alpha));
            }
            char livesBuf[16];
            std::snprintf(livesBuf, sizeof(livesBuf), "x%02u", static_cast<unsigned>(slot.Lives));
            canvas.Text(Font::Text, 18.0F * s, hx + headSz + 6.0F * s, hy + 1.0F * s,
                        ScaleAlpha(kColInk, alpha), livesBuf);
        }
    }

    // Action row directly underneath the 3 File rows: Back / Copy / Delete.
    const float btnW = 136.0F * s;
    const float btnH = 34.0F * s;
    const float btnGap = 14.0F * s;
    const float btnRowW = btnW * 3.0F + btnGap * 2.0F;
    const float btnX = (w - btnRowW) * 0.5F;
    const float btnY = startY + 3.0F * (rowH + gapY) + 4.0F * s;

    const std::array<std::string_view, 3> labels = {str.Back, str.Copy, str.Delete};
    const std::array<uint16_t, 3> touchX = {48U, 158U, 268U};
    for (size_t b = 0U; b < 3U; ++b) {
        const Rect br{btnX + static_cast<float>(b) * (btnW + btnGap), btnY, btnW, btnH};
        const bool sel = (mSnap.FileSelectCursor == static_cast<int32_t>(3U + b));
        AddHitBox(br, touchX[b], 224U);
        DrawOgButton3Slice(canvas, br, sel, s, seconds, alpha,
                           sel ? Rgba(255, 250, 224, 255) : Rgba(250, 244, 228, 240),
                           mTexWhiteBtnLeft, mTexWhiteBtnCenter,
                           mTexCursorTop, mTexCursorBot,
                           b == 2U ? kColMarioRed : kColCoinGold);
        DrawCenteredText(canvas, Font::Text, 17.0F * s,
                         {br.X, br.Y - (sel ? 2.0F * s : 0.0F), br.W, br.H},
                         ScaleAlpha(sel ? kColMarioRed : kColInk, alpha), labels[b], false, s);
    }
}

void Nsmb2NsmbudOverlay::DrawTitleOption(Canvas& canvas, double seconds) noexcept {
    // Authentic NSMB2 Option_00 dialog using OG .bclim window & white buttons!
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const float alpha = EaseOutQuad(static_cast<float>((seconds - mModeEnteredAt) / 0.05)) *
                        std::clamp(1.0F - mUpperFadeAlpha, 0.0F, 1.0F);
    const std::string lang = mLangOverride.empty()
        ? StarboardCtr::TitleActiveLanguageCode()
        : std::string(mLangOverride);
    const auto str = GetNsmb2LocalizedStrings(lang);

    ClearHitBoxes();

    const float cardW = 540.0F * s;
    const float cardH = 202.0F * s;
    const Rect card{(w - cardW) * 0.5F, h * 0.590F, cardW, cardH};
    DrawOgWindowFrame(canvas, card, s, alpha, mTexWinCornerTop, mTexWinCornerBot);

    // Row 0: Controls (Type 1 / Type 2) + accurate NSMBUD Switch control legend.
    const bool ctrlSel = (mSnap.OptionCursor == 0);
    const Rect row0{card.X + 20.0F * s, card.Y + 14.0F * s, cardW - 40.0F * s, 68.0F * s};
    AddHitBox(row0, 160U, 72U);
    DrawOgButton3Slice(canvas, row0, ctrlSel, s, seconds, alpha,
                       ctrlSel ? Rgba(255, 250, 224, 255) : Rgba(250, 245, 234, 246),
                       mTexWhiteBtnLeft, mTexWhiteBtnCenter, mTexCursorTop, mTexCursorBot, kColMarioRed);

    const float r0Lift = ctrlSel ? -2.0F * s : 0.0F;
    canvas.Text(Font::Text, 19.5F * s, row0.X + 18.0F * s, row0.Y + 9.0F * s + r0Lift,
                ScaleAlpha(ctrlSel ? kColMarioRed : kColInk, alpha), str.Controls);
    const bool isType2 = (mSnap.OptionControlsType != 0U);
    const std::string_view typeText = isType2 ? str.Type2 : str.Type1;
    const std::string_view mapDesc = isType2
        ? "B/Y: Run   A/X/L/R/ZR: Jump   ZL: Item"
        : "Y/X: Run   B/A/L/R/ZR: Jump   ZL: Item";
    const Rect typeChip{row0.X + row0.W - 126.0F * s, row0.Y + 8.0F * s + r0Lift, 108.0F * s, 26.0F * s};
    canvas.FillRect(typeChip, ScaleAlpha(kColCoinGold, alpha), 13.0F * s);
    DrawCenteredText(canvas, Font::Text, 15.5F * s, typeChip, ScaleAlpha(kColInk, alpha), typeText, false, s);
    canvas.Text(Font::Text, 14.5F * s, row0.X + 18.0F * s, row0.Y + 39.0F * s + r0Lift,
                ScaleAlpha(kColInkMuted, alpha), mapDesc);

    // Row 1: SpotPass ON / OFF.
    const bool spSel = (mSnap.OptionCursor == 1);
    const Rect row1{card.X + 20.0F * s, row0.Y + row0.H + 10.0F * s, cardW - 40.0F * s, 44.0F * s};
    AddHitBox(row1, 160U, 172U);
    DrawOgButton3Slice(canvas, row1, spSel, s, seconds, alpha,
                       spSel ? Rgba(255, 250, 224, 255) : Rgba(250, 245, 234, 246),
                       mTexWhiteBtnLeft, mTexWhiteBtnCenter, mTexCursorTop, mTexCursorBot, kColMarioRed);
    const float r1Lift = spSel ? -2.0F * s : 0.0F;
    canvas.Text(Font::Text, 19.5F * s, row1.X + 18.0F * s, row1.Y + 11.0F * s + r1Lift,
                ScaleAlpha(spSel ? kColMarioRed : kColInk, alpha), str.SpotPass);
    const bool spOn = (mSnap.OptionSpotPass != 0U);
    const Rect spChip{row1.X + row1.W - 102.0F * s, row1.Y + 8.0F * s + r1Lift, 84.0F * s, 26.0F * s};
    canvas.FillRect(spChip, ScaleAlpha(spOn ? kColLuigiGreen : kColPillBorder, alpha), 13.0F * s);
    DrawCenteredText(canvas, Font::Text, 15.5F * s, spChip,
                     ScaleAlpha(spOn ? kColWhite : kColInk, alpha),
                     spOn ? str.OnLabel : str.OffLabel, false, s);

    // Row 2: OK confirm button.
    const bool okSel = (mSnap.OptionCursor == 2);
    const Rect row2{(w - 176.0F * s) * 0.5F, row1.Y + row1.H + 16.0F * s, 176.0F * s, 38.0F * s};
    AddHitBox(row2, 160U, 224U);
    DrawOgButton3Slice(canvas, row2, okSel, s, seconds, alpha,
                       okSel ? Rgba(255, 250, 224, 255) : Rgba(250, 245, 234, 246),
                       mTexWhiteBtnLeft, mTexWhiteBtnCenter, mTexCursorTop, mTexCursorBot, kColMarioRed);
    DrawCenteredText(canvas, okSel ? Font::Title : Font::Text, (okSel ? 19.0F : 18.0F) * s,
                     {row2.X, row2.Y - (okSel ? 2.0F * s : 0.0F), row2.W, row2.H},
                     ScaleAlpha(okSel ? kColMarioRed : kColInk, alpha), str.OkLabel, false, s);
}

void Nsmb2NsmbudOverlay::DrawPauseCard(Canvas& canvas, double seconds, bool isWorldMap) noexcept {
    // Unified authentic OG NSMB2 CommonWindowA Pause panel for BOTH World Map
    // and In-Course Pause using NSMB2's own .bclim window frame, white buttons,
    // and golden selection brackets!
    // Native PauseTop_00 renders the single-layer soft dim scrim (P_Bg_00) and
    // yellow PAUSE banner lifted cleanly to y=24%..35% via TryLiftNsmb2PauseBanner;
    // our button card sits dead-centered right beneath PAUSE with symmetric padding!
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const float t = EaseOutQuad(static_cast<float>((seconds - mModeEnteredAt) / 0.05));
    const std::string lang = mLangOverride.empty()
        ? StarboardCtr::TitleActiveLanguageCode()
        : std::string(mLangOverride);
    const auto str = GetNsmb2LocalizedStrings(lang);

    ClearHitBoxes();

    const float cardW = 372.0F * s;
    const float btnH = 54.0F * s;
    const float btnGap = 14.0F * s;
    const float bodyPad = 26.0F * s;
    const size_t btnCount = isWorldMap
        ? 3U
        : ((mSnap.CommonWindowLayoutType == 5U) ? 1U : 2U);
    const float cardH = static_cast<float>(btnCount) * btnH +
                        static_cast<float>(btnCount - 1U) * btnGap +
                        bodyPad * 2.0F;

    const float pop = 0.96F + 0.04F * t;
    const float rw = cardW * pop;
    const float rh = cardH * pop;
    // Place button card cleanly below lifted native yellow PAUSE (Map: +48u,
    // Course: +38u) so BOTH 3-button Map Pause and 2-button Course Pause are
    // balanced right around vertical screen center!
    const float cardTop = isWorldMap ? (h * 0.400F) : (h * 0.440F);
    const float cy = cardTop + cardH * 0.5F;
    const Rect card{(w - rw) * 0.5F, cy - rh * 0.5F, rw, rh};

    DrawOgWindowFrame(canvas, card, s, t, mTexWinCornerTop, mTexWinCornerBot);

    // Authentic NSMB2 white buttons synced live to CommonWindowA's cursor:
    //   World Map Pause: Continue / Quick Save / Quit (3 buttons)
    //   In-Course Pause: Continue / Return to Map (2 buttons)
    const std::array<std::string_view, 3> labels = isWorldMap
        ? std::array<std::string_view, 3>{str.ContinueLabel, str.QuickSaveLabel, str.QuitLabel}
        : std::array<std::string_view, 3>{str.ContinueLabel, str.ExitCourseLabel, std::string_view{}};
    const std::array<uint16_t, 3> pauseTouchY = isWorldMap
        ? std::array<uint16_t, 3>{72U, 118U, 164U}
        : std::array<uint16_t, 3>{92U, 144U, 164U};

    const float bx = card.X + 34.0F * s;
    const float bw = card.W - 68.0F * s;
    float by = card.Y + bodyPad * pop;

    for (size_t i = 0U; i < btnCount; ++i) {
        const Rect br{bx, by, bw, btnH * pop};
        const bool sel = (mSnap.CommonWindowCursor == static_cast<int32_t>(i));
        AddHitBox(br, 160U, pauseTouchY[i]);
        DrawOgButton3Slice(canvas, br, sel, s, seconds, t,
                           sel ? Rgba(255, 250, 224, 255) : Rgba(248, 244, 232, 245),
                           mTexWhiteBtnLeft, mTexWhiteBtnCenter,
                           mTexCursorTop, mTexCursorBot, kColMarioRed);
        DrawCenteredText(canvas, sel ? Font::Title : Font::Text, (sel ? 22.0F : 21.0F) * s,
                         {br.X, br.Y - (sel ? 2.0F * s : 0.0F), br.W, br.H},
                         ScaleAlpha(sel ? kColMarioRed : kColInk, t), labels[i], false, s);
        by += (btnH + btnGap) * pop;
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
    freeTex(mTexBubbleIcon);
    freeTex(mTexMarioSide);
    freeTex(mTexLuigiSide);
    freeTex(mTexMarioHead);
    freeTex(mTexGoldStar);
    freeTex(mTexTotalCoin);
    freeTex(mTexBtnLeft);
    freeTex(mTexBtnCenter);
    freeTex(mTexWhiteBtnLeft);
    freeTex(mTexWhiteBtnCenter);
    freeTex(mTexCursorTop);
    freeTex(mTexCursorBot);
    freeTex(mTexWinCornerTop);
    freeTex(mTexWinCornerBot);
    freeTex(mTexItemWinTop);
    freeTex(mTexItemWinBot);
    for (auto& wt : mTexWorldArt) {
        freeTex(wt);
    }
    mAssetsLoaded = false;
    mFullWorldMapOpen = false;
    mWorldMapCursor = 0U;
    mMode = Nsmb2OverlayMode::None;
    mPrevMode = Nsmb2OverlayMode::None;
    mCutsceneHidesHud = false;
    mPrevHidHud = false;
    mModeFrames = 0U;
    mCollected = {false, false, false};
    ClearHitBoxes();
}

} // namespace StarboardTitle
