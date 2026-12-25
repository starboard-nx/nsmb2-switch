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
inline constexpr uint32_t kColMarioRedDark = Rgba(168, 22, 18, 255);
inline constexpr uint32_t kColLuigiGreen = Rgba(38, 174, 68, 255);
inline constexpr uint32_t kColCoinGold = Rgba(250, 200, 32, 255);
inline constexpr uint32_t kColCoinGoldGlow = Rgba(255, 236, 124, 255);
inline constexpr uint32_t kColCream = Rgba(255, 251, 240, 252);
inline constexpr uint32_t kColWhite = Rgba(255, 255, 255, 255);
inline constexpr uint32_t kColPillIdle = Rgba(252, 248, 236, 244);
inline constexpr uint32_t kColPillBorder = Rgba(188, 168, 134, 225);
inline constexpr uint32_t kColInk = Rgba(44, 28, 18, 255);
inline constexpr uint32_t kColInkMuted = Rgba(110, 88, 66, 255);
inline constexpr uint32_t kColShadow = Rgba(16, 12, 8, 132);
inline constexpr uint32_t kColDarkPill = Rgba(24, 28, 38, 212);

// Draws centered text with crisp shadow (for light text on red/gold) or direct ink.
void DrawCenteredText(Canvas& canvas, Font font, float size, const Rect& box,
                      uint32_t col, std::string_view text,
                      bool dropShadow = false, float s = 1.0F) noexcept {
    if (text.empty() || !box.Valid()) {
        return;
    }
    const auto sz = canvas.MeasureText(font, size, text);
    const float tx = box.X + (box.W - sz.W) * 0.5F;
    const float ty = box.Y + (box.H - sz.H) * 0.5F;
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

// Draws NSMBUD animated golden corner brackets hugging a selected card/pill.
void DrawNsmbudCornerBrackets(Canvas& canvas, const Rect& r, float s,
                              double seconds, float alpha) noexcept {
    const float pulse = 0.5F + 0.5F * static_cast<float>(std::sin(seconds * 7.2));
    const float pad = (3.5F + 2.5F * pulse) * s;
    const float arm = std::min(16.0F * s, std::min(r.W, r.H) * 0.28F);
    const float thick = std::max(3.0F, 4.0F * s);
    const uint32_t col = ScaleAlpha(kColCoinGold, alpha);
    const uint32_t rim = ScaleAlpha(Rgba(138, 66, 8, 235), alpha);

    const float x0 = r.X - pad;
    const float y0 = r.Y - pad;
    const float x1 = r.X + r.W + pad;
    const float y1 = r.Y + r.H + pad;

    const auto drawArm = [&](float rx, float ry, float rw, float rh) {
        canvas.FillRect({rx - 1.0F * s, ry - 1.0F * s, rw + 2.0F * s, rh + 2.0F * s}, rim, thick * 0.45F);
        canvas.FillRect({rx, ry, rw, rh}, col, thick * 0.40F);
    };

    // Top-left
    drawArm(x0, y0, arm, thick);
    drawArm(x0, y0, thick, arm);
    // Top-right
    drawArm(x1 - arm, y0, arm, thick);
    drawArm(x1 - thick, y0, thick, arm);
    // Bottom-left
    drawArm(x0, y1 - thick, arm, thick);
    drawArm(x0, y1 - arm, thick, arm);
    // Bottom-right
    drawArm(x1 - arm, y1 - thick, arm, thick);
    drawArm(x1 - thick, y1 - arm, thick, arm);
}

// Draws a crisp floating NSMBUD pill button (no greyed-out backdrop needed).
void DrawNsmbudPill(Canvas& canvas, const Rect& rect, bool selected, float s,
                    double seconds, float alpha, uint32_t accentCol = kColMarioRed) noexcept {
    const float lift = selected ? -2.5F * s : 0.0F;
    const Rect r{rect.X, rect.Y + lift, rect.W, rect.H};
    const float rad = std::min(r.H * 0.46F, 18.0F * s);

    // Warm drop shadow directly beneath the pill.
    canvas.FillRect({r.X, r.Y + (selected ? 6.0F : 3.5F) * s, r.W, r.H},
                    ScaleAlpha(kColShadow, (selected ? 0.92F : 0.72F) * alpha), rad);

    // Main bright pill body.
    canvas.FillRect(r, ScaleAlpha(selected ? kColWhite : kColPillIdle, alpha), rad);

    // Top gloss highlight band for crisp Nintendo Switch tactile feel.
    canvas.FillRectCorners({r.X + 3.0F * s, r.Y + 2.0F * s, r.W - 6.0F * s, r.H * 0.36F},
                           ScaleAlpha(Rgba(255, 255, 255, selected ? 185 : 120), alpha),
                           rad * 0.75F, C::Top);

    // Rim stroke (bright Mario Red + Gold inner rim when selected).
    if (selected) {
        canvas.StrokeRect(r, ScaleAlpha(accentCol, alpha), rad, std::max(2.5F, 3.6F * s));
        canvas.StrokeRect({r.X + 2.5F * s, r.Y + 2.5F * s, r.W - 5.0F * s, r.H - 5.0F * s},
                          ScaleAlpha(kColCoinGold, 0.92F * alpha), std::max(2.0F, rad - 2.5F * s),
                          std::max(1.5F, 1.8F * s));
        DrawNsmbudCornerBrackets(canvas, r, s, seconds, alpha);
    } else {
        canvas.StrokeRect(r, ScaleAlpha(kColPillBorder, alpha), rad, std::max(1.5F, 2.0F * s));
    }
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
        mPrevMode = mMode;
        mMode = nextMode;
        mModeEnteredAt = input.Seconds;
        ClearHitBoxes();
    }

    switch (mMode) {
    case Nsmb2OverlayMode::CutsceneClean:
        // Zero black 4:3 box or dim overlay over Peach's Castle / boot transitions!
        res.SuppressAutoModal = true;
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
        // Player-driven handheld touch pass-through: tapping a floating NSMBUD
        // pill forwards directly to the matching lower-screen button center.
        if (input.PointerDown) {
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
        if (input.PointerDown) {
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
                               B::A | B::B | B::Minus | B::L | B::R);

        if ((pressedButtons & B::B) != 0U) {
            mFullWorldMapOpen = false;
            mMode = Nsmb2OverlayMode::WorldMapHud;
            mModeEnteredAt = input.Seconds;
            ClearHitBoxes();
            break;
        }

        // Navigate unlocked worlds cleanly with D-Pad / Stick (or L / R).
        const uint32_t navDir = input.Pressed | input.Repeated;
        const int step = ((navDir & (B::Right | B::Down | B::R)) != 0U) ? 1
                       : (((navDir & (B::Left | B::Up | B::L)) != 0U) ? -1 : 0);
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
        // USER-015: Pure player-driven pass-through hold on ZL or ZR drops the
        // Reserve Item directly by holding StockIcon_00's touch center while
        // the button is physically held (ZERO timed/frame-counted injection!).
        const bool holdReserve = ((heldButtons & (B::ZL | B::ZR)) != 0U);
        if (holdReserve) {
            res.SwallowButtons |= (B::ZL | B::ZR);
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
        DrawPauseCard(canvas, seconds, false);
        break;
    default:
        break;
    }
}

void Nsmb2NsmbudOverlay::DrawCourseHud(Canvas& canvas, double /*seconds*/) noexcept {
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

    // 2. USER-015: Subtle Switch [ZL] cap docked cleanly on the bottom rim of
    //    the Top-Center Reserve Item box so players know ZL/ZR drops their item.
    const Rect reserve = ComputeReserveBoxRect(w, h);
    const float capSz = std::max(16.0F, 20.0F * s);
    const float badgeCx = reserve.X + reserve.W * 0.5F;
    const float badgeCy = reserve.Y + reserve.H + capSz * 0.32F;
    const float pillW = capSz * 1.56F;
    const float pillH = capSz * 0.92F;
    canvas.FillRect({badgeCx - pillW * 0.5F, badgeCy - pillH * 0.5F, pillW, pillH},
                    Rgba(14, 18, 28, 178), pillH * 0.48F);
    canvas.StrokeRect({badgeCx - pillW * 0.5F, badgeCy - pillH * 0.5F, pillW, pillH},
                      Rgba(248, 202, 52, 220), pillH * 0.48F, std::max(1.0F, 1.3F * s));
    canvas.ButtonGlyph(mGlyphZl, badgeCx, badgeCy, capSz, 0.96F);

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

void Nsmb2NsmbudOverlay::DrawWorldMapHud(Canvas& canvas, double seconds) noexcept {
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const float t = EaseOutQuad(static_cast<float>((seconds - mModeEnteredAt) / 0.05));
    const std::string lang = mLangOverride.empty()
        ? StarboardCtr::TitleActiveLanguageCode()
        : std::string(mLangOverride);
    const auto str = GetNsmb2LocalizedStrings(lang);

    // USER-011: Large, bold NSMBUD World Map overview strip (0.185H -> ~35.5% width).
    const auto card = ComputeWorldMapCardLayout(w, h);
    const float outerRad = 14.0F * s;
    const float mapRad = 9.0F * s;

    // 1. Live animated CourseSelect_00 path overview via ScreenRegion.
    StarboardCtr::TitleOverlayScreenRegion region{};
    region.Target = card.MapScreenRect;
    region.SourceLeft = kWorldMapSrcLeft;
    region.SourceTop = kWorldMapSrcTop;
    region.SourceRight = kWorldMapSrcRight;
    region.SourceBottom = kWorldMapSrcBottom;
    region.Round = false;
    canvas.ScreenRegion(region);

    // 2. Crisp NSMBUD outer frame painted around the live map cutout (leaves MapScreenRect unpainted).
    const Rect& o = card.OuterCard;
    const Rect& m = card.MapScreenRect;
    const uint32_t frameCol = ScaleAlpha(kColCream, t);
    const uint32_t barBg = ScaleAlpha(kColMarioRedDark, 0.96F * t);

    // Soft outer shadow ring.
    canvas.StrokeRect({o.X - 1.5F * s, o.Y + 2.0F * s, o.W + 3.0F * s, o.H + 3.0F * s},
                      ScaleAlpha(kColShadow, 0.85F * t), outerRad + 2.0F * s, 5.0F * s);
    // Top, left, right frame strips around MapScreenRect.
    canvas.FillRectCorners({o.X, o.Y, o.W, m.Y - o.Y}, frameCol, outerRad, C::Top);
    canvas.FillRect({o.X, m.Y, m.X - o.X, m.H}, frameCol, 0.0F);
    canvas.FillRect({m.X + m.W, m.Y, (o.X + o.W) - (m.X + m.W), m.H}, frameCol, 0.0F);
    // Bottom action bar band (rounded bottom corners).
    const float botBandY = m.Y + m.H;
    canvas.FillRectCorners({o.X, botBandY, o.W, (o.Y + o.H) - botBandY},
                           barBg, outerRad, C::Bottom);
    // Crisp inner gold trim around the map viewport & outer Mario gold rim.
    canvas.StrokeRect(m, ScaleAlpha(kColCoinGold, 0.95F * t), mapRad, std::max(1.5F, 2.2F * s));
    canvas.StrokeRect(o, ScaleAlpha(kColCoinGold, t), outerRad, std::max(2.0F, 3.0F * s));

    // 3. Integrated Switch button prompt bar inside bottom crimson footer:
    //    (-) Worlds    (+) Pause    (A) Enter
    const float cy = card.ActionBar.Y + card.ActionBar.H * 0.5F;
    const float glyphSz = std::max(16.0F, 19.0F * s);
    const float fontSz = std::max(13.0F, 15.0F * s);
    float x = card.ActionBar.X + 8.0F * s;
    const float gap = 16.0F * s;
    x += DrawSwitchHintPair(canvas, B::Minus, str.WorldsHint, x, cy, glyphSz, fontSz, kColWhite, s, t) + gap;
    x += DrawSwitchHintPair(canvas, B::Plus, str.PauseHint, x, cy, glyphSz, fontSz, kColWhite, s, t) + gap;
    (void)DrawSwitchHintPair(canvas, B::A, str.EnterHint, x, cy, glyphSz, fontSz, kColCoinGoldGlow, s, t);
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

    // 1. Live magnified Course-Line Map cropped strictly inside P_MapBace [16..304, 6..83]
    //    at exact native aspect ratio so zero 3DS stripes or blurriness appear!
    const float headerH = 52.0F * s * pop;
    const float mapPadX = 28.0F * s * pop;
    const float mapTopY = panel.Y + headerH + 12.0F * s * pop;
    const float mapW = std::min(panelW - mapPadX * 2.0F, 640.0F * s * pop);
    const float mapH = mapW * (77.0F / 288.0F);
    const Rect mapRect{panel.X + (panelW - mapW) * 0.5F, mapTopY, mapW, mapH};

    // Soft atmospheric vignette strictly OUTSIDE mapRect (4 strips) so:
    //   - All 4 rounded outer corners of `panel` sit over uniform dimmed backdrop
    //   - Opaque cream/red `panel` fills paint cleanly over the scrim inside `panel`
    //   - ZERO scrim pixels ever touch `mapRect`'s ScreenRegion (crisp bright white!)
    const uint32_t scrim = ScaleAlpha(Rgba(12, 20, 38, 118), t);
    canvas.FillRect({0.0F, 0.0F, w, mapRect.Y}, scrim, 0.0F);
    canvas.FillRect({0.0F, mapRect.Y + mapRect.H, w, h - (mapRect.Y + mapRect.H)}, scrim, 0.0F);
    canvas.FillRect({0.0F, mapRect.Y, mapRect.X, mapRect.H}, scrim, 0.0F);
    canvas.FillRect({mapRect.X + mapRect.W, mapRect.Y, w - (mapRect.X + mapRect.W), mapRect.H}, scrim, 0.0F);

    StarboardCtr::TitleOverlayScreenRegion region{};
    region.Target = mapRect;
    region.SourceLeft = 16.0F;
    region.SourceTop = 6.0F;
    region.SourceRight = 304.0F;
    region.SourceBottom = 83.0F;
    region.Round = false;
    canvas.ScreenRegion(region);

    // 2. Paint NSMBUD cream-and-gold shell AROUND mapRect (keeping mapRect unobstructed!).
    const uint32_t cream = ScaleAlpha(kColCream, t);
    canvas.StrokeRect({panel.X - 1.5F * s, panel.Y + 1.5F * s, panel.W + 3.0F * s, panel.H + 3.5F * s},
                      ScaleAlpha(kColShadow, 0.90F * t), rad + 1.5F * s, 9.0F * s);
    // Header + strips above/left/right/below mapRect (1px interior overlap prevents subpixel seams).
    const Rect hdr{panel.X, panel.Y, panel.W, headerH};
    canvas.FillRectCorners(hdr, ScaleAlpha(kColMarioRed, t), rad, C::Top);
    canvas.FillRect({panel.X, hdr.Y + hdr.H - 1.0F * s, panel.W, mapRect.Y - (hdr.Y + hdr.H) + 2.0F * s}, cream, 0.0F);
    canvas.FillRect({panel.X, mapRect.Y - 1.0F * s, mapRect.X - panel.X + 1.0F * s, mapRect.H + 2.0F * s}, cream, 0.0F);
    canvas.FillRect({mapRect.X + mapRect.W - 1.0F * s, mapRect.Y - 1.0F * s,
                     (panel.X + panel.W) - (mapRect.X + mapRect.W) + 1.0F * s, mapRect.H + 2.0F * s}, cream, 0.0F);
    const float lowerY = mapRect.Y + mapRect.H;
    const float footerH = 44.0F * s * pop;
    const float switcherH = (panel.Y + panel.H - footerH) - lowerY;
    canvas.FillRect({panel.X, lowerY - 1.0F * s, panel.W, switcherH + 3.0F * s}, cream, 0.0F);
    const Rect ftr{panel.X, panel.Y + panel.H - footerH, panel.W, footerH};
    canvas.FillRectCorners(ftr, ScaleAlpha(Rgba(242, 232, 206, 255), t), rad, C::Bottom);

    // Gold trim lines (tight 2px radius hugs square ScreenRegion with zero corner bleed).
    canvas.FillRect({hdr.X, hdr.Y + hdr.H - 3.0F * s, hdr.W, 3.0F * s},
                    ScaleAlpha(kColCoinGold, t), 0.0F);
    canvas.StrokeRect(mapRect, ScaleAlpha(kColCoinGold, 0.96F * t), 2.0F * s, std::max(2.5F, 3.5F * s));
    canvas.StrokeRect(panel, ScaleAlpha(kColCoinGold, t), rad, std::max(2.5F, 3.8F * s));

    // Header title: "<Current World> - Course Map".
    const uint8_t curWorld = (mSnap.Valid && mSnap.ActiveSaveSlot < 3U &&
                              mSnap.SaveSlots[mSnap.ActiveSaveSlot].World < 9U)
        ? mSnap.SaveSlots[mSnap.ActiveSaveSlot].World : 0U;
    std::string hdrTitle = FormatWorldLabel(curWorld, str);
    hdrTitle += " - ";
    hdrTitle += str.CourseMapSuffix;
    DrawCenteredText(canvas, Font::Title, 26.0F * s, hdr,
                     ScaleAlpha(kColWhite, t), hdrTitle, true, s);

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
            DrawNsmbudPill(canvas, wr, sel, s * 0.85F, seconds, t,
                           isCurrent ? kColMarioRed : kColCoinGold);
            const float lift = sel ? -2.0F * s : 0.0F;
            if (mTexWorldArt[i] != 0U) {
                const Rect artRect{wr.X + 6.0F * s, wr.Y + lift + 5.0F * s,
                                   wr.W - 12.0F * s, (wr.H - 10.0F * s) * 0.52F};
                canvas.Image(mTexWorldArt[i], artRect, 0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, t));
            }
            const Rect lblRect{wr.X + 4.0F * s, wr.Y + lift + wr.H * 0.50F,
                               wr.W - 8.0F * s, wr.H * 0.48F};
            DrawCenteredText(canvas, sel ? Font::Title : Font::Text,
                             (sel ? 16.5F : 16.0F) * s, lblRect,
                             ScaleAlpha(sel ? kColMarioRed : kColInk, t),
                             kWorldNodes[i].ShortTag, false, s);
            if (isCurrent) {
                // Dock Mario badge inside top-left of card so it never touches corner brackets.
                const float headSz = 19.0F * s;
                const Rect headRect{wr.X + 5.0F * s, wr.Y + lift + 4.0F * s, headSz, headSz};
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
            DrawCenteredText(canvas, Font::Text, 16.5F * s, wr,
                             ScaleAlpha(Rgba(136, 126, 112, 235), t), "W?", false, s);
        }
    }

    // 4. Clean Switch button footer inside the native card.
    const float fcy = ftr.Y + ftr.H * 0.5F;
    const float gSz = 19.0F * s;
    const float fSz = 16.0F * s;
    float fx = ftr.X + 36.0F * s;
    canvas.ButtonGlyph(B::Left, fx + gSz * 0.52F, fcy, gSz, t);
    fx += gSz * 1.15F;
    fx += DrawSwitchHintPair(canvas, B::Right, str.ChooseWorldHint, fx, fcy, gSz, fSz, kColInk, s, t) + 28.0F * s;
    fx += DrawSwitchHintPair(canvas, B::A, str.TravelHint, fx, fcy, gSz, fSz, kColInk, s, t) + 28.0F * s;
    (void)DrawSwitchHintPair(canvas, B::B, str.CloseHint, fx, fcy, gSz, fSz, kColInk, s, t);
}

void Nsmb2NsmbudOverlay::DrawTitlePlayerSelect(Canvas& canvas, double seconds) noexcept {
    // 100% BRIGHT, UNDIMMED 16:9 TITLE SCREEN! Zero full-screen scrim, zero 4:3 3DS box!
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

    // Normalize PlayerSelect cursor (0=Options, 1=Solo Play, 2=Co-op Play).
    const int32_t cur = mSnap.PlayerSelectCursor;
    const bool soloSel = (cur == 1);
    const bool coopSel = (cur == 2);
    const bool optSel = (cur == 0);

    // Two wide floating NSMBUD cards side-by-side below the giant 3D logo.
    const float cardW = 290.0F * s;
    const float cardH = 82.0F * s;
    const float gapX = 28.0F * s;
    const float rowW = cardW * 2.0F + gapX;
    const float rowX = (w - rowW) * 0.5F;
    const float rowY = h * 0.625F;

    const Rect soloRect{rowX, rowY, cardW, cardH};
    const Rect coopRect{rowX + cardW + gapX, rowY, cardW, cardH};
    const float optW = 220.0F * s;
    const float optH = 44.0F * s;
    const Rect optRect{(w - optW) * 0.5F, rowY + cardH + 18.0F * s, optW, optH};

    // Register exact PlayerSelect_00 lower-screen touch centers for handheld taps.
    AddHitBox(soloRect, 160U, 96U);
    AddHitBox(coopRect, 160U, 163U);
    AddHitBox(optRect, 160U, 224U);

    // Card 1: Solo Play (Mario Crimson accent + ht_MarioSideL_00 art).
    DrawNsmbudPill(canvas, soloRect, soloSel, s, seconds, alpha, kColMarioRed);
    const float artH = cardH * 0.74F;
    const float artW = artH * 0.80F;
    if (mTexMarioSide != 0U) {
        canvas.Image(mTexMarioSide,
                     {soloRect.X + soloRect.W - artW - 14.0F * s,
                      soloRect.Y + (cardH - artH) * 0.5F - 2.0F * s - (soloSel ? 2.5F * s : 0.0F),
                      artW, artH},
                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
    } else {
        canvas.FillCircle(soloRect.X + soloRect.W - 38.0F * s, soloRect.Y + cardH * 0.5F,
                          20.0F * s, ScaleAlpha(kColMarioRed, alpha));
    }
    const Rect soloLabel{soloRect.X + 18.0F * s, soloRect.Y - (soloSel ? 2.5F * s : 0.0F),
                         soloRect.W - artW - 32.0F * s, cardH};
    DrawCenteredText(canvas, soloSel ? Font::Title : Font::Text,
                     (soloSel ? 26.0F : 24.0F) * s, soloLabel,
                     ScaleAlpha(soloSel ? kColMarioRed : kColInk, alpha), str.SoloPlay, false, s);

    // Card 2: Co-op Play (Mario + Luigi art + Emerald/Crimson accents).
    DrawNsmbudPill(canvas, coopRect, coopSel, s, seconds, alpha, kColLuigiGreen);
    const float art2H = cardH * 0.74F;
    const float art2W = art2H * 0.80F;
    if (mTexMarioSide != 0U && mTexLuigiSide != 0U) {
        const float lift = coopSel ? -2.5F * s : 0.0F;
        canvas.Image(mTexLuigiSide,
                     {coopRect.X + coopRect.W - art2W - 10.0F * s,
                      coopRect.Y + (cardH - art2H) * 0.5F + lift, art2W, art2H},
                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
        canvas.Image(mTexMarioSide,
                     {coopRect.X + coopRect.W - art2W * 1.55F - 10.0F * s,
                      coopRect.Y + (cardH - art2H) * 0.5F + lift + 1.5F * s, art2W, art2H},
                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
    } else {
        canvas.FillCircle(coopRect.X + coopRect.W - 52.0F * s, coopRect.Y + cardH * 0.5F,
                          16.0F * s, ScaleAlpha(kColMarioRed, alpha));
        canvas.FillCircle(coopRect.X + coopRect.W - 28.0F * s, coopRect.Y + cardH * 0.5F,
                          16.0F * s, ScaleAlpha(kColLuigiGreen, alpha));
    }
    const Rect coopLabel{coopRect.X + 16.0F * s, coopRect.Y - (coopSel ? 2.5F * s : 0.0F),
                         coopRect.W - art2W * 1.65F - 24.0F * s, cardH};
    DrawCenteredText(canvas, coopSel ? Font::Title : Font::Text,
                     (coopSel ? 25.0F : 23.5F) * s, coopLabel,
                     ScaleAlpha(coopSel ? kColLuigiGreen : kColInk, alpha), str.CoopPlay, false, s);

    // Card 3: Centered Options pill cleanly above (C) 2012 Nintendo bar.
    DrawNsmbudPill(canvas, optRect, optSel, s, seconds, alpha, kColCoinGold);
    DrawCenteredText(canvas, Font::Text, 20.0F * s,
                     {optRect.X, optRect.Y - (optSel ? 2.5F * s : 0.0F), optRect.W, optRect.H},
                     ScaleAlpha(optSel ? kColMarioRed : kColInk, alpha), str.Options, false, s);
}

void Nsmb2NsmbudOverlay::DrawTitleMarioSelect(Canvas& canvas, double seconds) noexcept {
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

    const float cardW = 300.0F * s;
    const float cardH = 86.0F * s;
    const float gapX = 28.0F * s;
    const float rowX = (w - (cardW * 2.0F + gapX)) * 0.5F;
    const float rowY = h * 0.635F;

    const Rect marioRect{rowX, rowY, cardW, cardH};
    const Rect coinRect{rowX + cardW + gapX, rowY, cardW, cardH};
    AddHitBox(marioRect, 160U, 78U);
    AddHitBox(coinRect, 160U, 126U);

    DrawNsmbudPill(canvas, marioRect, marioSel, s, seconds, alpha, kColMarioRed);
    if (mTexMarioSide != 0U) {
        const float ah = cardH * 0.84F;
        const float aw = ah * 0.80F;
        canvas.Image(mTexMarioSide,
                     {marioRect.X + marioRect.W - aw - 14.0F * s,
                      marioRect.Y + (cardH - ah) * 0.5F, aw, ah},
                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
    }
    DrawCenteredText(canvas, Font::Title, 26.0F * s,
                     {marioRect.X + 16.0F * s, marioRect.Y, marioRect.W - 84.0F * s, cardH},
                     ScaleAlpha(marioSel ? kColMarioRed : kColInk, alpha), str.MarioGame, false, s);

    DrawNsmbudPill(canvas, coinRect, coinSel, s, seconds, alpha, kColCoinGold);
    if (mTexTotalCoin != 0U) {
        const float ic = 44.0F * s;
        canvas.Image(mTexTotalCoin,
                     {coinRect.X + coinRect.W - ic - 18.0F * s,
                      coinRect.Y + (cardH - ic) * 0.5F, ic, ic},
                     0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
    }
    DrawCenteredText(canvas, Font::Title, 26.0F * s,
                     {coinRect.X + 16.0F * s, coinRect.Y, coinRect.W - 76.0F * s, cardH},
                     ScaleAlpha(coinSel ? Rgba(188, 122, 0, 255) : kColInk, alpha),
                     str.CoinRush, false, s);

    // Compact (A) Select / (B) Back pill cleanly above copyright bar.
    const float barW = 240.0F * s;
    const float barH = 32.0F * s;
    const Rect bar{(w - barW) * 0.5F, rowY + cardH + 18.0F * s, barW, barH};
    canvas.FillRect(bar, ScaleAlpha(kColDarkPill, alpha), barH * 0.5F);
    float hx = bar.X + 20.0F * s;
    const float hcy = bar.Y + barH * 0.5F;
    hx += DrawSwitchHintPair(canvas, B::A, str.SelectHint, hx, hcy, 19.0F * s, 15.0F * s, kColWhite, s, alpha) + 22.0F * s;
    (void)DrawSwitchHintPair(canvas, B::B, str.Back, hx, hcy, 19.0F * s, 15.0F * s, kColWhite, s, alpha);
}

void Nsmb2NsmbudOverlay::DrawTitleFileSelect(Canvas& canvas, double seconds) noexcept {
    // Bright 100% undimmed 16:9 Title Screen with 3 side-by-side NSMBUD Save Cards!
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

    const float cardW = 278.0F * s;
    const float cardH = 112.0F * s;
    const float gapX = 22.0F * s;
    const float totalW = cardW * 3.0F + gapX * 2.0F;
    const float startX = (w - totalW) * 0.5F;
    const float cardY = h * 0.635F;

    constexpr std::array<uint16_t, 3> kFileTouchY = {65U, 119U, 173U};

    for (size_t i = 0U; i < 3U; ++i) {
        const Rect r{startX + static_cast<float>(i) * (cardW + gapX), cardY, cardW, cardH};
        const bool sel = (mSnap.FileSelectCursor == static_cast<int32_t>(i));
        AddHitBox(r, 160U, kFileTouchY[i]);
        DrawNsmbudPill(canvas, r, sel, s, seconds, alpha, kColMarioRed);

        const float lift = sel ? -2.5F * s : 0.0F;
        // File number badge (top-left gold/red medallion).
        const float badgeR = 16.5F * s;
        const float bx = r.X + 26.0F * s;
        const float by = r.Y + lift + 25.0F * s;
        canvas.FillCircle(bx, by, badgeR, ScaleAlpha(sel ? kColMarioRed : kColCoinGold, alpha));
        const char numBuf[2] = {static_cast<char>('1' + i), '\0'};
        DrawCenteredText(canvas, sel ? Font::Title : Font::Text, (sel ? 20.0F : 19.0F) * s,
                         {bx - badgeR, by - badgeR, badgeR * 2.0F, badgeR * 2.0F},
                         ScaleAlpha(sel ? kColWhite : kColInk, alpha), numBuf, false, s);

        const auto& slot = mSnap.SaveSlots[i];
        if (!slot.Exists) {
            DrawCenteredText(canvas, sel ? Font::Title : Font::Text, (sel ? 23.0F : 22.0F) * s,
                             {r.X + 46.0F * s, r.Y + lift + 10.0F * s,
                              r.W - 58.0F * s, r.H - 20.0F * s},
                             ScaleAlpha(sel ? kColMarioRed : kColInk, alpha),
                             str.NewGame, false, s);
        } else {
            const std::string worldStr = FormatWorldLabel(slot.World, str);
            canvas.Text(sel ? Font::Title : Font::Text, (sel ? 21.0F : 20.0F) * s,
                        r.X + 52.0F * s, r.Y + lift + 14.0F * s,
                        ScaleAlpha(sel ? kColMarioRed : kColInk, alpha), worldStr);

            // Profile stars row (up to 5 stars).
            const float starSz = 16.0F * s;
            for (uint8_t st = 0U; st < slot.StarCount && st < 5U; ++st) {
                const float sx = r.X + 52.0F * s + static_cast<float>(st) * (starSz + 4.0F * s);
                const float sy = r.Y + lift + 43.0F * s;
                if (mTexGoldStar != 0U) {
                    canvas.Image(mTexGoldStar, {sx, sy, starSz, starSz},
                                 0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
                } else {
                    canvas.FillCircle(sx + starSz * 0.5F, sy + starSz * 0.5F,
                                      starSz * 0.45F, ScaleAlpha(kColCoinGold, alpha));
                }
            }

            // Bottom-left Quick Save tag (if quick-saved) + Bottom-right Mario x Lives.
            if (slot.HasQuickSave) {
                const Rect qs{r.X + 14.0F * s, r.Y + lift + cardH - 32.0F * s, 96.0F * s, 21.0F * s};
                canvas.FillRect(qs, ScaleAlpha(kColCoinGold, alpha), 10.5F * s);
                DrawCenteredText(canvas, Font::Text, 12.5F * s, qs,
                                 ScaleAlpha(kColInk, alpha), str.QuickSaveBadge, false, s);
            }

            const float headSz = 24.0F * s;
            const float hx = r.X + cardW - 102.0F * s;
            const float hy = r.Y + lift + cardH - 34.0F * s;
            if (mTexMarioHead != 0U) {
                canvas.Image(mTexMarioHead, {hx, hy, headSz, headSz},
                             0.0F, 0.0F, 1.0F, 1.0F, ScaleAlpha(kColWhite, alpha));
            } else {
                canvas.FillCircle(hx + headSz * 0.5F, hy + headSz * 0.5F,
                                  headSz * 0.45F, ScaleAlpha(kColMarioRed, alpha));
            }
            char livesBuf[16];
            std::snprintf(livesBuf, sizeof(livesBuf), "x%02u", static_cast<unsigned>(slot.Lives));
            canvas.Text(Font::Text, 19.0F * s, hx + headSz + 6.0F * s, hy + 2.0F * s,
                        ScaleAlpha(kColInk, alpha), livesBuf);
        }
    }

    // Action row directly underneath the 3 File Cards: Back / Copy / Delete pills.
    const float btnW = 148.0F * s;
    const float btnH = 36.0F * s;
    const float btnGap = 18.0F * s;
    const float btnRowW = btnW * 3.0F + btnGap * 2.0F;
    const float btnX = (w - btnRowW) * 0.5F;
    const float btnY = cardY + cardH + 14.0F * s;

    const std::array<std::string_view, 3> labels = {str.Back, str.Copy, str.Delete};
    const std::array<uint16_t, 3> touchX = {48U, 158U, 268U};
    for (size_t b = 0U; b < 3U; ++b) {
        const Rect br{btnX + static_cast<float>(b) * (btnW + btnGap), btnY, btnW, btnH};
        const bool sel = (mSnap.FileSelectCursor == static_cast<int32_t>(3U + b));
        AddHitBox(br, touchX[b], 224U);
        DrawNsmbudPill(canvas, br, sel, s, seconds, alpha,
                       b == 2U ? kColMarioRed : kColCoinGold);
        DrawCenteredText(canvas, Font::Text, 17.5F * s,
                         {br.X, br.Y - (sel ? 2.5F * s : 0.0F), br.W, br.H},
                         ScaleAlpha(sel ? kColMarioRed : kColInk, alpha), labels[b], false, s);
    }
}

void Nsmb2NsmbudOverlay::DrawTitleOption(Canvas& canvas, double seconds) noexcept {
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
    const float cardH = 200.0F * s;
    const Rect card{(w - cardW) * 0.5F, h * 0.625F, cardW, cardH};
    const float rad = 18.0F * s;

    canvas.FillRect({card.X, card.Y + 6.0F * s, card.W, card.H}, ScaleAlpha(kColShadow, alpha), rad);
    canvas.FillRect(card, ScaleAlpha(kColCream, alpha), rad);
    canvas.StrokeRect(card, ScaleAlpha(kColCoinGold, alpha), rad, 3.0F * s);

    // Row 0: Controls (Type 1 / Type 2) + crisp visual Switch ABXY hint.
    const bool ctrlSel = (mSnap.OptionCursor == 0);
    const Rect row0{card.X + 18.0F * s, card.Y + 12.0F * s, cardW - 36.0F * s, 68.0F * s};
    AddHitBox(row0, 160U, 72U);
    DrawNsmbudPill(canvas, row0, ctrlSel, s, seconds, alpha, kColMarioRed);

    canvas.Text(Font::Text, 20.0F * s, row0.X + 18.0F * s, row0.Y + 9.0F * s,
                ScaleAlpha(ctrlSel ? kColMarioRed : kColInk, alpha), str.Controls);
    const bool isType2 = (mSnap.OptionControlsType != 0U);
    const std::string_view typeText = isType2 ? str.Type2 : str.Type1;
    const std::string_view mapDesc = isType2 ? "B / Y: Run    A / X: Jump" : "Y / X: Run    B / A: Jump";
    const Rect typeChip{row0.X + row0.W - 134.0F * s, row0.Y + 8.0F * s, 116.0F * s, 28.0F * s};
    canvas.FillRect(typeChip, ScaleAlpha(kColCoinGold, alpha), 14.0F * s);
    DrawCenteredText(canvas, Font::Text, 16.0F * s, typeChip, ScaleAlpha(kColInk, alpha), typeText, false, s);
    canvas.Text(Font::Text, 15.5F * s, row0.X + 18.0F * s, row0.Y + 39.0F * s,
                ScaleAlpha(kColInkMuted, alpha), mapDesc);

    // Row 1: SpotPass ON / OFF.
    const bool spSel = (mSnap.OptionCursor == 1);
    const Rect row1{card.X + 18.0F * s, row0.Y + row0.H + 10.0F * s, cardW - 36.0F * s, 42.0F * s};
    AddHitBox(row1, 160U, 172U);
    DrawNsmbudPill(canvas, row1, spSel, s, seconds, alpha, kColMarioRed);
    canvas.Text(Font::Text, 20.0F * s, row1.X + 18.0F * s, row1.Y + 10.0F * s,
                ScaleAlpha(spSel ? kColMarioRed : kColInk, alpha), str.SpotPass);
    const bool spOn = (mSnap.OptionSpotPass != 0U);
    const Rect spChip{row1.X + row1.W - 106.0F * s, row1.Y + 7.0F * s, 88.0F * s, 28.0F * s};
    canvas.FillRect(spChip, ScaleAlpha(spOn ? kColLuigiGreen : kColPillBorder, alpha), 14.0F * s);
    DrawCenteredText(canvas, Font::Text, 16.0F * s, spChip,
                     ScaleAlpha(spOn ? kColWhite : kColInk, alpha),
                     spOn ? str.OnLabel : str.OffLabel, false, s);

    // Row 2: OK confirm pill (generous 20px breathing room so corner brackets clear Row 1).
    const bool okSel = (mSnap.OptionCursor == 2);
    const Rect row2{(w - 176.0F * s) * 0.5F, row1.Y + row1.H + 20.0F * s, 176.0F * s, 36.0F * s};
    AddHitBox(row2, 160U, 224U);
    DrawNsmbudPill(canvas, row2, okSel, s, seconds, alpha, kColMarioRed);
    DrawCenteredText(canvas, okSel ? Font::Title : Font::Text, (okSel ? 19.0F : 18.0F) * s,
                     {row2.X, row2.Y - (okSel ? 2.5F * s : 0.0F), row2.W, row2.H},
                     ScaleAlpha(okSel ? kColMarioRed : kColInk, alpha), str.OkLabel, false, s);
}

void Nsmb2NsmbudOverlay::DrawPauseCard(Canvas& canvas, double seconds, bool isWorldMap) noexcept {
    // USER-012: ONE SINGLE CLEAN NATIVE NSMBUD PAUSE CARD!
    // Zero CourseSelect bleed-through, zero double grey bezels, zero stacked dim!
    const float w = canvas.Width();
    const float h = canvas.Height();
    const float s = h / 720.0F;
    const float t = EaseOutQuad(static_cast<float>((seconds - mModeEnteredAt) / 0.05));
    const std::string lang = mLangOverride.empty()
        ? StarboardCtr::TitleActiveLanguageCode()
        : std::string(mLangOverride);
    const auto str = GetNsmb2LocalizedStrings(lang);

    ClearHitBoxes();

    // Soft single-layer scrim on World Map (In-Course PauseTop_00 already dims softly).
    if (isWorldMap) {
        canvas.FillRect({0.0F, 0.0F, w, h}, ScaleAlpha(Rgba(12, 14, 24, 96), t), 0.0F);
    }

    const float cardW = 420.0F * s;
    const float headerH = 60.0F * s;
    const float btnH = 54.0F * s;
    const float btnGap = 14.0F * s;
    const float footerH = 40.0F * s;
    const float bodyPad = 24.0F * s;
    const size_t btnCount = isWorldMap
        ? 3U
        : ((mSnap.CommonWindowLayoutType == 5U) ? 1U : 2U);
    const float cardH = headerH + bodyPad +
                        static_cast<float>(btnCount) * btnH +
                        static_cast<float>(btnCount - 1U) * btnGap +
                        bodyPad + footerH;

    // Gentle native Switch pop-in scale (0.94 -> 1.00).
    const float pop = 0.94F + 0.06F * t;
    const float rw = cardW * pop;
    const float rh = cardH * pop;
    const Rect card{(w - rw) * 0.5F, (h - rh) * 0.5F, rw, rh};
    const float rad = 20.0F * s;

    // Elevation shadow + warm cream card body.
    canvas.FillRect({card.X, card.Y + 10.0F * s, card.W, card.H},
                    ScaleAlpha(Rgba(10, 8, 6, 155), t), rad);
    canvas.FillRect(card, ScaleAlpha(kColCream, t), rad);

    // Vibrant NSMBUD Mario Crimson header band with rounded top corners.
    const Rect hdr{card.X, card.Y, card.W, headerH * pop};
    canvas.FillRectCorners(hdr, ScaleAlpha(kColMarioRed, t), rad, C::Top);
    canvas.FillRect({hdr.X, hdr.Y + hdr.H - 3.0F * s, hdr.W, 3.0F * s},
                    ScaleAlpha(kColCoinGold, t), 0.0F);
    DrawCenteredText(canvas, Font::Title, 28.0F * s, hdr,
                     ScaleAlpha(kColWhite, t), str.PauseTitle, true, s);

    // Footer band inside the single card.
    const Rect ftr{card.X, card.Y + card.H - footerH * pop, card.W, footerH * pop};
    canvas.FillRectCorners(ftr, ScaleAlpha(Rgba(242, 232, 206, 255), t), rad, C::Bottom);
    const float fcy = ftr.Y + ftr.H * 0.5F;
    float fx = ftr.X + 44.0F * s;
    fx += DrawSwitchHintPair(canvas, B::A, str.SelectHint, fx, fcy, 19.0F * s, 15.0F * s, kColInk, s, t) + 34.0F * s;
    (void)DrawSwitchHintPair(canvas, B::B, str.ResumeHint, fx, fcy, 19.0F * s, 15.0F * s, kColInk, s, t);

    // Single outer golden rim around the whole Pause card.
    canvas.StrokeRect(card, ScaleAlpha(kColCoinGold, t), rad, std::max(2.5F, 3.5F * s));

    // Clean NSMBUD pill buttons synced live to CommonWindowA's cursor:
    //   World Map Pause: Continue / Quick Save / Quit (3 buttons)
    //   In-Course Pause: Continue / Return to Map (2 buttons)
    const std::array<std::string_view, 3> labels = isWorldMap
        ? std::array<std::string_view, 3>{str.ContinueLabel, str.QuickSaveLabel, str.QuitLabel}
        : std::array<std::string_view, 3>{str.ContinueLabel, str.ExitCourseLabel, std::string_view{}};
    const std::array<uint16_t, 3> pauseTouchY = isWorldMap
        ? std::array<uint16_t, 3>{72U, 118U, 164U}
        : std::array<uint16_t, 3>{92U, 144U, 164U};

    const float bx = card.X + 28.0F * s;
    const float bw = card.W - 56.0F * s;
    float by = hdr.Y + hdr.H + bodyPad * pop;

    for (size_t i = 0U; i < btnCount; ++i) {
        const Rect br{bx, by, bw, btnH * pop};
        const bool sel = (mSnap.CommonWindowCursor == static_cast<int32_t>(i));
        AddHitBox(br, 160U, pauseTouchY[i]);
        DrawNsmbudPill(canvas, br, sel, s, seconds, t, kColMarioRed);
        DrawCenteredText(canvas, sel ? Font::Title : Font::Text, (sel ? 23.0F : 22.0F) * s,
                         {br.X, br.Y - (sel ? 2.5F * s : 0.0F), br.W, br.H},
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
    for (auto& wt : mTexWorldArt) {
        freeTex(wt);
    }
    mAssetsLoaded = false;
    mFullWorldMapOpen = false;
    mWorldMapCursor = 0U;
    mMode = Nsmb2OverlayMode::None;
    mPrevMode = Nsmb2OverlayMode::None;
    mCollected = {false, false, false};
    ClearHitBoxes();
}

} // namespace StarboardTitle
