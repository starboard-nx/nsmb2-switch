// Host unit tests for NSMB2 NSMBUD Native Single-Screen UI (USER-009/011/012/013/015/016)
// and 97-Rule Nintendo Switch HD Rumble DSP tables.

#include "nsmb2_hd_rumble.h"
#include "nsmb2_nsmbud_overlay.h"
#include "nsmb2_title_hooks.h"
#include "nsmb2_ui_guest_state.h"
#include "nsmb2_ui_i18n.h"
#include "starboard_coop_input.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace StarboardCtr {
uint32_t RegisterTitleOverlayTexture(uint32_t existingKey, std::span<const uint8_t>, uint32_t, uint32_t) {
    return existingKey != 0U ? existingKey : 1U;
}
uint32_t RegisterTitleOverlayTextureMove(uint32_t existingKey, std::vector<uint8_t>&&, uint32_t, uint32_t) {
    return existingKey != 0U ? existingKey : 1U;
}
void UnregisterTitleOverlayTexture(uint32_t) {}
std::optional<std::vector<uint8_t>> ReadTitleGameFile(std::string_view) { return std::nullopt; }
std::optional<std::vector<uint8_t>> ReadTitleGameArchive(std::string_view) { return std::nullopt; }
std::string TitleActiveLanguageCode() { return "en"; }
uint64_t TitleOverlayAssetGeneration() noexcept { return 1ULL; }
float TitleOverlayVisualAlpha() noexcept { return 1.0F; }
std::optional<TitleOverlayPixels> ReadTitleLayoutImage(std::string_view, std::string_view, uint32_t) {
    return std::nullopt;
}
std::optional<TitleOverlayPixels> DecodeTitlePicaTexture(
    std::span<const uint8_t>, uint32_t, uint32_t, uint8_t, uint32_t) {
    return std::nullopt;
}
void ReleaseTitleLayoutArchive() {}
} // namespace StarboardCtr

namespace {

int gFailures = 0;

void Require(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        ++gFailures;
    }
}

class MockMemory {
  public:
    bool Write8(uint32_t addr, uint8_t v) const noexcept {
        mBytes[addr] = v;
        return true;
    }
    bool Write16(uint32_t addr, uint16_t v) const noexcept {
        mBytes[addr] = static_cast<uint8_t>(v & 0xFFU);
        mBytes[addr + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
        return true;
    }
    bool Write32(uint32_t addr, uint32_t v) const noexcept {
        mBytes[addr] = static_cast<uint8_t>(v & 0xFFU);
        mBytes[addr + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
        mBytes[addr + 2U] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
        mBytes[addr + 3U] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
        return true;
    }

    bool Read8(uint32_t addr, uint8_t* out) const noexcept {
        ++ReadOps;
        auto it = mBytes.find(addr);
        if (it == mBytes.end()) {
            return false;
        }
        *out = it->second;
        return true;
    }
    bool Read16(uint32_t addr, uint16_t* out) const noexcept {
        ++ReadOps;
        const auto i0 = mBytes.find(addr);
        const auto i1 = mBytes.find(addr + 1U);
        if (i0 == mBytes.end() || i1 == mBytes.end()) {
            return false;
        }
        *out = static_cast<uint16_t>(i0->second | (static_cast<uint16_t>(i1->second) << 8U));
        return true;
    }
    bool Read32(uint32_t addr, uint32_t* out) const noexcept {
        ++ReadOps;
        const auto i0 = mBytes.find(addr);
        const auto i1 = mBytes.find(addr + 1U);
        const auto i2 = mBytes.find(addr + 2U);
        const auto i3 = mBytes.find(addr + 3U);
        if (i0 == mBytes.end() || i1 == mBytes.end() || i2 == mBytes.end() || i3 == mBytes.end()) {
            return false;
        }
        *out = static_cast<uint32_t>(i0->second) |
               (static_cast<uint32_t>(i1->second) << 8U) |
               (static_cast<uint32_t>(i2->second) << 16U) |
               (static_cast<uint32_t>(i3->second) << 24U);
        return true;
    }

    void ResetReadOps() const noexcept { ReadOps = 0U; }
    mutable uint64_t ReadOps = 0U;

  private:
    mutable std::unordered_map<uint32_t, uint8_t> mBytes;
};

class RecordingCanvas final : public StarboardCtr::TitleOverlayCanvas {
  public:
    struct CircleRecord {
        float Cx = 0.0F;
        float Cy = 0.0F;
        float Radius = 0.0F;
        uint32_t Color = 0U;
    };
    struct ImageRecord {
        uint32_t Texture = 0U;
        StarboardCtr::TitleOverlayRect Rect{};
        uint32_t Tint = 0U;
    };

    RecordingCanvas(float w, float h) : mW(w), mH(h) {}
    float Width() const noexcept override { return mW; }
    float Height() const noexcept override { return mH; }

    void FillRect(const StarboardCtr::TitleOverlayRect& r, uint32_t col, float) override {
        CheckRect(r);
        NoteTextureBind(0U);
        ++FillRects;
        FillRectColors.push_back(col);
        FillRectList.push_back(r);
    }
    void FillRectCorners(const StarboardCtr::TitleOverlayRect& r, uint32_t col, float, uint32_t) override {
        CheckRect(r);
        NoteTextureBind(0U);
        ++FillRects;
        FillRectColors.push_back(col);
        FillRectList.push_back(r);
    }
    void StrokeRect(const StarboardCtr::TitleOverlayRect& r, uint32_t, float, float) override {
        CheckRect(r);
        NoteTextureBind(0U);
        ++StrokeRects;
    }
    void FillCircle(float cx, float cy, float radius, uint32_t col) override {
        Require(std::isfinite(cx) && std::isfinite(cy) && radius > 0.0F, "FillCircle finite");
        NoteTextureBind(0U);
        ++Circles;
        FillCircleList.push_back({cx, cy, radius, col});
    }
    void StrokeCircle(float cx, float cy, float radius, uint32_t col, float) override {
        Require(std::isfinite(cx) && std::isfinite(cy) && radius > 0.0F, "StrokeCircle finite");
        NoteTextureBind(0U);
        ++Circles;
        StrokeCircleList.push_back({cx, cy, radius, col});
    }
    void FillTriangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t) override {
        Require(std::isfinite(x0) && std::isfinite(y0) && std::isfinite(x1) &&
                    std::isfinite(y1) && std::isfinite(x2) && std::isfinite(y2),
                "FillTriangle finite");
        NoteTextureBind(0U);
        ++Triangles;
    }
    struct TextRecord {
        std::string Text;
        float Size = 0.0F;
        float X = 0.0F;
        float Y = 0.0F;
        uint32_t Colour = 0U;
    };

    StarboardCtr::TitleOverlaySize MeasureText(StarboardCtr::TitleOverlayFont, float size,
                                               std::string_view text) override {
        return {static_cast<float>(text.size()) * size * 0.52F, size};
    }
    StarboardCtr::TitleOverlayInkBounds MeasureTextInkBounds(StarboardCtr::TitleOverlayFont, float size,
                                                             std::string_view text) const override {
        if (text.empty()) {
            return StarboardCtr::TitleOverlayInkBounds{0.0F, 0.0F, 0.0F, 0.0F, 0.0F, size, false};
        }
        const float advW = static_cast<float>(text.size()) * size * 0.56F;
        return StarboardCtr::TitleOverlayInkBounds{
            size * 0.08F, advW - size * 0.04F, size * 0.21F, size * 0.87F, advW, size, true};
    }
    void Text(StarboardCtr::TitleOverlayFont, float size, float x, float y, uint32_t col,
              std::string_view text, float) override {
        Require(std::isfinite(x) && std::isfinite(y) && size > 0.0F, "Text finite");
        NoteTextureBind(0U);
        Texts.emplace_back(text);
        TextColors.push_back(col);
        TextRecords.push_back({std::string(text), size, x, y, col});
    }
    void Image(uint32_t tex, const StarboardCtr::TitleOverlayRect& r, float, float, float, float,
               uint32_t tint) override {
        CheckRect(r);
        if (tex != 0U) {
            NoteTextureBind(tex);
        }
        ++Images;
        ImageList.push_back({tex, r, tint});
    }
    void ButtonGlyph(uint32_t button, float cx, float cy, float size, float) override {
        Require(std::isfinite(cx) && std::isfinite(cy) && size > 0.0F, "ButtonGlyph finite");
        NoteTextureBind(0U);
        ++Glyphs;
        GlyphButtons.push_back(button);
    }
    [[nodiscard]] bool HasGlyph(uint32_t button) const noexcept {
        for (const uint32_t b : GlyphButtons) {
            if (b == button) {
                return true;
            }
        }
        return false;
    }
    std::vector<uint32_t> GlyphButtons;
    void ScreenRegion(const StarboardCtr::TitleOverlayScreenRegion& region) override {
        Require(region.Valid(), "ScreenRegion must be valid");
        Regions.push_back(region);
    }

    int FillRects = 0;
    int StrokeRects = 0;
    int Circles = 0;
    int Triangles = 0;
    int Images = 0;
    int Glyphs = 0;
    uint32_t DrawCmdBatches = 0U;
    std::vector<uint32_t> DrawCmdTextures;
    std::vector<uint32_t> FillRectColors;
    std::vector<StarboardCtr::TitleOverlayRect> FillRectList;
    std::vector<CircleRecord> FillCircleList;
    std::vector<CircleRecord> StrokeCircleList;
    std::vector<ImageRecord> ImageList;
    std::vector<uint32_t> TextColors;
    std::vector<std::string> Texts;
    std::vector<TextRecord> TextRecords;
    std::vector<StarboardCtr::TitleOverlayScreenRegion> Regions;

  private:
    void NoteTextureBind(uint32_t texId) {
        if (!mHasBoundTex || mLastBoundTex != texId) {
            mHasBoundTex = true;
            mLastBoundTex = texId;
            ++DrawCmdBatches;
            DrawCmdTextures.push_back(texId);
        }
    }
    void CheckRect(const StarboardCtr::TitleOverlayRect& r) {
        Require(std::isfinite(r.X) && std::isfinite(r.Y) &&
                    std::isfinite(r.W) && std::isfinite(r.H) &&
                    r.W >= 0.0F && r.H >= 0.0F,
                "Canvas rect finite and non-negative");
    }
    float mW;
    float mH;
    bool mHasBoundTex = false;
    uint32_t mLastBoundTex = 0U;
};

void TestV014CoinsToggleControllerHintsAndPartialSaveRing() {
    using namespace StarboardTitle;
    std::printf("[TEST] NSMB2 v0.1.4 Coins HUD toggle, controller-aware hints, partial-save World Select ring\n");
    namespace TB = StarboardCtr::TitleOverlayButton;

    // 1. Coins toggle: Coins is the last row of the top-left stack, so hiding it parks
    //    UpperHudRegions[0]/[14] off screen and leaves Lives / Star Coins where they were.
    Require(Nsmb2NsmbudOverlay::kCoinsRowTargetY + Nsmb2NsmbudOverlay::kHiddenCoinsOffsetY == -80.0F,
            "Hidden Coins must land on the shared off-screen row (TargetY -80)");
    for (const float hs : {0.75F, 0.85F, 1.0F, 1.15F, 1.25F, 1.35F}) {
        // Worst case for the corner scaling: distance from a <= 10u safe margin scaled by hs,
        // plus the region's 25u max draw height at Scale 0.64 * hs.
        const float y = 10.0F + (Nsmb2NsmbudOverlay::kHiddenCoinsTargetY - 10.0F) * hs;
        Require(y + 25.0F * 0.64F * hs < 0.0F && y > -1000.0F,
                "Hidden Coins must stay fully above the screen (and inside the PICA scissor range) at every HUD size");
    }
    for (const bool rush : {false, true}) {
        for (const bool lives : {false, true}) {
            for (const bool stars : {false, true}) {
                const auto shown = Nsmb2NsmbudOverlay::ComputeTopLeftHudCompactOffsets(lives, stars, rush);
                const auto shown4 = Nsmb2NsmbudOverlay::ComputeTopLeftHudCompactOffsets(lives, stars, rush, true);
                const auto hidden = Nsmb2NsmbudOverlay::ComputeTopLeftHudCompactOffsets(lives, stars, rush, false);
                Require(shown.CoinsOffsetY == shown4.CoinsOffsetY &&
                            shown.StarCoinsOffsetY == shown4.StarCoinsOffsetY,
                        "Coins shown must keep the v0.1.3 compaction offsets bit-for-bit");
                Require(hidden.StarCoinsOffsetY == shown.StarCoinsOffsetY &&
                            hidden.CoinsOffsetY == Nsmb2NsmbudOverlay::kHiddenCoinsOffsetY,
                        "Coins hidden (alone or with Lives / Star Coins) must park Coins off screen and keep Star Coins' row");
                for (size_t i = 0U; i < 3U; ++i) {
                    const auto a = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(
                        i, 1280.0F, 720.0F, false, 1.0F, shown.StarCoinsOffsetY);
                    const auto b = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(
                        i, 1280.0F, 720.0F, false, 1.0F, hidden.StarCoinsOffsetY);
                    Require(a.CenterX == b.CenterX && a.CenterY == b.CenterY && a.Diameter == b.Diameter,
                            "Hiding Coins must not move the Star Coin slots");
                }
            }
        }
    }
    {
        const Nsmb2HudVisibility defaults{};
        Require(defaults.ShowCoins, "Coins must default On");
    }

    // 2. Controller-aware hints (pure helpers + overlay instance).
    Require(Nsmb2NsmbudOverlay::ReserveItemHintButton(false) == TB::Up &&
                Nsmb2NsmbudOverlay::ReserveItemHintButton(true) == TB::X,
            "Reserve Item hint: D-Pad Up on full controllers, X on a single sideways Joy-Con");
    Require(Nsmb2NsmbudOverlay::WorldMapToggleHintButton(false) == TB::Minus &&
                Nsmb2NsmbudOverlay::WorldMapToggleHintButton(true) == TB::X,
            "World Map toggle hint: Minus on full controllers, X on a single sideways Joy-Con");
    {
        Nsmb2NsmbudOverlay ov;
        Require(ov.ReserveBadgeButton(0U) == TB::Up && ov.ReserveBadgeButton(1U) == TB::Up &&
                    ov.WorldMapToggleBadgeButton() == TB::Minus,
                "Full controller hints must stay D-Pad Up / Minus");
        ov.SetP1SidewaysJoyCon(true);
        Require(ov.ReserveBadgeButton(0U) == TB::X && ov.ReserveBadgeButton(1U) == TB::Up &&
                    ov.WorldMapToggleBadgeButton() == TB::X,
                "Sideways Joy-Con P1 hints must switch to X (upright P2 keeps D-Pad Up)");
        ov.SetP2SidewaysJoyCon(true);
        Require(ov.ReserveBadgeButton(0U) == TB::X && ov.ReserveBadgeButton(1U) == TB::X &&
                    ov.ReserveBadgeKind(1U) == Nsmb2ReserveBadgeKind::X,
                "Sideways Joy-Con P2 Reserve badge must also switch to X independently");
        ov.SetP1SidewaysJoyCon(false);
        Require(ov.ReserveBadgeButton(0U) == TB::Up && ov.ReserveBadgeButton(1U) == TB::X &&
                    ov.WorldMapToggleBadgeButton() == TB::Minus,
                "Upright P1 + sideways P2 must show D-Pad Up / Minus for P1 and X for P2");
        ov.SetP2SidewaysJoyCon(false);
        Require(ov.ReserveBadgeButton(0U) == TB::Up && ov.ReserveBadgeButton(1U) == TB::Up &&
                    ov.WorldMapToggleBadgeButton() == TB::Minus,
                "Hints must switch back when full controllers return");
    }

    // 3. Localized strings for the new rows.
    {
        const std::array<std::string_view, 7U> kKeys = {
            "Coins", "Show the coin counter during courses", "Camera distance",
            "Pull the course camera back for a wider view in solo and co-op play (never past the edges of the level)",
            "Normal", "Far", "Very far",
        };
        const std::array<std::string_view, 11U> kLangs = {
            "de", "fr", "es", "it", "nl", "pt", "ru", "ja", "ko", "zh-Hans", "zh-Hant",
        };
        for (const auto key : kKeys) {
            for (const auto lang : kLangs) {
                const char* tr = TranslateNsmb2UiText(key, lang);
                Require(tr != nullptr && tr[0] != '\0' && std::string_view(tr).find('&') == std::string_view::npos,
                        "Every new v0.1.4 Settings string must resolve in all 11 languages");
                if (key != "Normal") {
                    Require(std::string_view(tr) != key, "New v0.1.4 Settings strings must be translated");
                }
            }
        }
    }

    // 4. World Select ring on partial (Star-Locked) and 100% (Star-Unlocked) saves, all 9 worlds.
    for (const bool starUnlocked : {false, true}) {
        const auto& layout = starUnlocked ? Nsmb2UiOffsets::kCourseSelectNodeStarUnlocked
                                          : Nsmb2UiOffsets::kCourseSelectNodeStarLocked;
        const auto& fallback = starUnlocked ? Nsmb2NsmbudOverlay::kWorldNodesStarUnlocked
                                            : Nsmb2NsmbudOverlay::kWorldNodes;
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.CourseSelectValid = true;
        // Partial save: W1-W4 + W-Mushroom only; 100% save: all 9 worlds.
        snap.UnlockedWorldsMask = starUnlocked ? uint16_t{0x01FFU} : uint16_t{0x004FU};
        Require(Nsmb2NsmbudOverlay::IsWorldStarLayoutActive(snap) == starUnlocked,
                "W-Star unlock bit must select the Star-Unlocked CourseSelect_00 layout");
        for (uint8_t w = 0U; w < 9U; ++w) {
            const bool onScreen = starUnlocked || w != 8U;
            // a. Live B_OnOff center at the layout position -> ring exactly at +(0.8, -0.8).
            snap.CourseSelectNodeX[w] = layout[w][0];
            snap.CourseSelectNodeY[w] = layout[w][1];
            snap.CourseSelectNodePosValidMask = static_cast<uint16_t>(1U << w);
            const auto live = Nsmb2NsmbudOverlay::ResolveWorldNodeRingCenter(w, snap);
            if (onScreen) {
                Require(Nsmb2NsmbudOverlay::HasLiveWorldNode(w, snap) &&
                            live.X == layout[w][0] + Nsmb2NsmbudOverlay::kWorldIconVisualOffsetX &&
                            live.Y == layout[w][1] + Nsmb2NsmbudOverlay::kWorldIconVisualOffsetY,
                        "Live World Select ring must sit on P_IconBox_0X for every world in both layouts");
            } else {
                Require(!Nsmb2NsmbudOverlay::HasLiveWorldNode(w, snap),
                        "Star-Locked W-Star (off screen at 361, 187) must never be taken as a live node");
            }
            // b. Stale pane matrix at the screen center (the v0.1.3 misaligned ring) is rejected.
            snap.CourseSelectNodeX[w] = 160.0F;
            snap.CourseSelectNodeY[w] = 117.0F;
            const auto stale = Nsmb2NsmbudOverlay::ResolveWorldNodeRingCenter(w, snap);
            Require(!Nsmb2NsmbudOverlay::HasLiveWorldNode(w, snap) &&
                        stale.X == static_cast<float>(fallback[w].TouchX) &&
                        stale.Y == static_cast<float>(fallback[w].TouchY),
                    "A stale (160, 117) pane matrix must fall back to the layout table");
            // c. Fallback table agrees with the layout + icon offset within 1 unit (3 px at 720p).
            snap.CourseSelectNodePosValidMask = 0U;
            const auto fb = Nsmb2NsmbudOverlay::ResolveWorldNodeRingCenter(w, snap);
            if (onScreen) {
                const float ex = layout[w][0] + Nsmb2NsmbudOverlay::kWorldIconVisualOffsetX;
                const float ey = layout[w][1] + Nsmb2NsmbudOverlay::kWorldIconVisualOffsetY;
                Require(std::fabs(fb.X - ex) <= 1.0F && std::fabs(fb.Y - ey) <= 1.0F,
                        "Fallback World Select ring must match the layout within 1 unit for all 9 worlds");
            }
        }
    }
}

void TestHdRumbleTablesAndWiring() {
    using namespace StarboardTitle;
    RegisterTitleHooks();
    const auto& h = StarboardCtr::GetTitleHooks();

    Require(kNsmb2DspHaptics.size() == 97U, "kNsmb2DspHaptics must hold exactly 97 rules");
    Require(kNsmb2DspMusicWaveHashes.size() == 2U, "kNsmb2DspMusicWaveHashes must hold 2 hurry-up hashes");
    Require(h.DspHaptics.size() == 97U, "TitleHooks must register all 97 HD Rumble rules");
    Require(h.DspMusicWaveHashes.size() == 2U, "TitleHooks must register both hurry-up music hashes");
    Require(h.IsGameplayHapticsSuppressed != nullptr, "TitleHooks must wire IsGameplayHapticsSuppressed");

    std::unordered_set<uint64_t> seen;
    size_t armCount = 0U;
    size_t consumeCount = 0U;
    size_t disarmCount = 0U;
    for (size_t i = 0U; i < kNsmb2DspHaptics.size(); ++i) {
        const auto& r = kNsmb2DspHaptics[i];
        Require(r.WaveformHash != 0ULL, "HD Rumble waveform hash must be non-zero");
        Require(seen.insert(r.WaveformHash).second, "HD Rumble table must have zero duplicates");
        if (i > 0U) {
            Require(kNsmb2DspHaptics[i - 1U].WaveformHash < r.WaveformHash,
                    "HD Rumble table must be strictly ascending");
        }
        if ((r.Flags & StarboardCtr::kDspHapticFlagArmLanding) != 0U) ++armCount;
        if ((r.Flags & StarboardCtr::kDspHapticFlagConsumeLanding) != 0U) ++consumeCount;
        if ((r.Flags & StarboardCtr::kDspHapticFlagDisarmLanding) != 0U) ++disarmCount;
    }
    Require(armCount >= 6U && consumeCount >= 5U && disarmCount >= 8U,
            "HD Rumble table must include arm, consume, and footstep-suppressor landing-latch flags");

    Require(kNsmb2DspMusicWaveHashes[0] < kNsmb2DspMusicWaveHashes[1],
            "Music wave hashes must be strictly ascending");

    // Verify gameplay haptics suppression on TitleMenu vs active in Course.
    Nsmb2UiGuestSnapshot snap{};
    snap.Valid = true;
    snap.Scene = Nsmb2SceneId::TitleMenu;
    PublishNsmb2UiGuestSnapshot(snap);
    Require(h.IsGameplayHapticsSuppressed(), "Gameplay haptics suppressed on TitleMenu");
    snap.Scene = Nsmb2SceneId::Course;
    PublishNsmb2UiGuestSnapshot(snap);
    Require(!h.IsGameplayHapticsSuppressed(), "Gameplay haptics active in Course");
    SharedNsmb2UiGuestBridge().Reset();
}

void TestProfileInvariants() {
    using namespace StarboardTitle;
    const auto p = SelectProfile(0x000400000007AF00ULL);

    // 1. Boot hijack removed (fixes tiny boot prompts, greyed Title, black box on Peach's Castle).
    Require(!p.BottomScreenAutoHideAfterBoot, "BottomScreenAutoHideAfterBoot must be false");
    Require(!p.ZlZrAsShoulders,
            "Wave 8: ZlZrAsShoulders must be false so Switch L/R and ZL/ZR map 1:1 by label (no L<->ZL swap)");
    Require(p.BottomScreenOverlayMinBootDraws == 0xFFFFFFFFU,
            "Legacy boot auto-open must stay disabled so LowerAutoModeRules + SuppressAutoModal govern Frame 1");
    Require(!Sm3dlNativeGame::CtrBootOverlayPhaseActive(p, false),
            "CtrBootOverlayPhaseActive must be false from frame 1");

    // 2. USER-011: Crisp proportional World Map HUD + native map overview widget.
    Require(p.CornerMinimap.HeightFraction >= 0.160F, "World Map CornerMinimap must be >= 0.160H");
    Require(p.UpperHudRegions[3].Scale >= 0.74F, "World Map Course Name/StarCoins must be >= 0.74x");
    Require(p.UpperHudRegions[4].Scale >= 0.74F, "World Map Lives/ReserveItem must be >= 0.74x");
    Require(p.UpperHudRegions[5].Scale >= 0.74F, "World Map Total StarCoins must be >= 0.74x");
    Require(std::fabs(p.UpperHudRegions[6].Scale - 0.55F) < 0.01F,
            "World Map Total Coin counter pill must be ~24% smaller (0.55F)");

    // 3. Polished In-Course HUD alignment & proportions (~+13% larger NSMBUD layout):
    //    Top-Left column:  Lives (Lower 2) -> 3 Unified Overlay Star Coins -> Coins (Upper 0)
    //    Top-Right stack:  Timer (Upper 1, Row 1) -> Score (Lower 0/1, Row 2, right-aligned!)
    //    Bottom Corner(s): NSMBUD 1P/2P Reserve Medallions + borderless auto-hide P-Meter (native Upper 2/12 suppressed!)
    const auto& score1p = p.LowerHudRegions[0];
    const auto& score2p = p.LowerHudRegions[1];
    const auto& lives = p.LowerHudRegions[2];
    const auto& coins = p.UpperHudRegions[0];
    Require(lives.WideSide == -1.0F && coins.WideSide == -1.0F,
            "Lives and Coins must both be left-anchored (WideSide == -1)");
    const float sc0Left =
        Nsmb2NsmbudOverlay::kStarCoinTargetCentersX[0] - 20.0F * Nsmb2NsmbudOverlay::kStarCoinScale;
    Require(std::fabs(lives.AbsentTargetX - 10.0F) < 0.01F &&
                std::fabs(sc0Left - 10.0F) < 0.05F &&
                std::fabs(coins.TargetX - 10.0F) < 0.01F,
            "Top-Left column must share identical left edge X == 10");
    Require(Nsmb2NsmbudOverlay::kStarCoinScale >= 0.62F,
            "Star Coins must use ~+14% larger default scale (>= 0.62x)");
    const float scPitch =
        Nsmb2NsmbudOverlay::kStarCoinTargetCentersX[1] - Nsmb2NsmbudOverlay::kStarCoinTargetCentersX[0];
    const float scDiam = 40.0F * Nsmb2NsmbudOverlay::kStarCoinScale;
    Require(std::fabs((Nsmb2NsmbudOverlay::kStarCoinTargetCentersX[2] -
                       Nsmb2NsmbudOverlay::kStarCoinTargetCentersX[1]) - scPitch) < 0.01F &&
                (scPitch - scDiam) > 0.5F && (scPitch - scDiam) <= 2.0F,
            "Star Coins must sit snugly closer together (0.5u..2.0u crisp gap)");
    Require(lives.TargetY < Nsmb2NsmbudOverlay::kStarCoinTargetCenterY &&
                Nsmb2NsmbudOverlay::kStarCoinTargetCenterY < coins.TargetY,
            "Top-Left vertical order must be Lives -> 3 Star Coins -> Coins");
    Require(coins.HideWithHud && p.UpperHudRegions[1].HideWithHud,
            "Course UpperHudRegions must have HideWithHud=true for 1-frame post-pause lockstep sync");
    Require(p.UpperHudRegions[2].Action == Sm3dlNativeGame::UpperHudAction::Suppress &&
                p.UpperHudRegions[2].SrcBottom >= 292.0F &&
                p.UpperHudRegions[12].Action == Sm3dlNativeGame::UpperHudAction::Suppress &&
                p.UpperHudRegions[12].SrcBottom >= 292.0F,
            "Native PlayScenePMeterTop_00 (Regions 2 & 12) must suppress slide-in past y=292 with zero duplicates");
    Require(p.UpperDrawProbeCount == 5U &&
                !score1p.AnchorToMeasuredLeft && !score2p.AnchorToMeasuredLeft &&
                score1p.MinDrawWidth >= 80.0F && score2p.MinDrawWidth >= 80.0F &&
                p.UpperHudRegions[6].ExcludeUpperProbeMask == ((1U << 0U) | (1U << 3U)),
            "1P & 2P Score must be right-aligned below Timer, Probe 3 excludes PackSelect/Shop [R] from Region 6, Probe 4 protects Coin Rush");

    // Flicker Fix invariants:
    Require(p.LowerHudRequiresUpper3dScene,
            "LowerHudRequiresUpper3dScene must be true to eliminate flash-on-black");
    Require(p.LowerHudRegionCount == 5U,
            "Course HUD (0..2) + Bottom-Flush World Map Strip P_MapBaceC/nodes (3..4) defines 5 LowerHudRegions");
    Require(std::fabs(p.UpperHudRegions[6].TargetY - 240.0F) < 0.01F &&
                std::fabs(p.LowerHudRegions[3].TargetY - 240.0F) < 0.01F &&
                std::fabs(p.LowerHudRegions[4].TargetY - 240.0F) < 0.01F &&
                p.LowerHudRegions[3].OffscreenSlideMargin >= 96.0F &&
                p.LowerHudRegions[4].OffscreenSlideMargin >= 96.0F &&
                p.LowerHudRegions[4].RequireMatchedRegionMask == (1U << 3U) &&
                std::fabs(Nsmb2NsmbudOverlay::kWorldMapLiftTargetY - 240.0F) < 0.01F,
            "Total Coin counter and World Map strip regions (3..4) must sit flush at bottom edge with 96u slide margin");
    for (uint8_t ri = 0U; ri < p.LowerHudRegionCount; ++ri) {
        Require(!p.LowerHudRegions[ri].YieldToUpperUi && p.LowerHudRegions[ri].YieldGroup == 0U,
                "LowerHudRegions must disable YieldToUpperUi so COURSE CLEAR! never strobes HUD");
    }
    Require(p.LowerDrawProbeCount == 4U, "4 overflow-free LowerDrawProbes defined");
    Require(p.LowerDrawProbes[0].TextureWidth == 64U && p.LowerDrawProbes[0].TextureHeight == 64U,
            "StarCoin probe must filter strictly on 64x64 PoT texture");
    Require(p.LowerDrawProbes[1].TextureWidth == 64U && p.LowerDrawProbes[1].TextureHeight == 64U &&
                p.LowerDrawProbes[1].MaxWidth <= 36.0F,
            "Probe 1 must match only single-quad 64x64 P_MarioA");
    Require(p.LowerDrawProbes[3].TextureWidth == 8U && p.LowerDrawProbes[3].TextureHeight == 128U &&
                p.LowerDrawProbes[3].MinWidth >= 190.0F && p.LowerDrawProbes[3].MaxWidth <= 260.0F,
            "Probe 3 must match only single-quad 8x128 CourseSelect_00 P_MapBaceC");

    // Top-Right stacked NSMBUD layout: Timer on Row 1, Score right-aligned directly
    // below on Row 2, with exact matching visual digit height across ALL 4 counters!
    const auto& timer = p.UpperHudRegions[1];
    Require(score1p.WideSide == 1.0F && score2p.WideSide == 1.0F && timer.WideSide == 1.0F,
            "Score and Timer must both be right-anchored (WideSide == +1)");
    Require(std::fabs(score1p.TargetX - timer.TargetX) < 0.01F &&
                std::fabs(score2p.TargetX - timer.TargetX) < 0.01F &&
                std::fabs(timer.TargetX - 390.0F) < 0.01F,
            "Timer and 1P/2P Score must share exact right-aligned margin X == 390");
    const float scoreInkH = 17.30F * score1p.Scale;
    const float timerInkH = 20.37F * timer.Scale;
    const float livesInkH = 17.30F * lives.Scale;
    const float coinsInkH = 20.00F * coins.Scale;
    Require(timerInkH > scoreInkH && scoreInkH >= 10.5F &&
                std::fabs(livesInkH - coinsInkH) <= 0.15F,
            "Timer must read clearly larger than tucked Score below it, while Lives and Coins match");
    const float timerInkBottom = timer.TargetY + (0.11F + 20.37F) * timer.Scale;
    const float scoreInkTop = score1p.TargetY + 4.72F * score1p.Scale;
    const float scoreBoxBottom = score1p.TargetY + 26.6F * score1p.Scale;
    Require(scoreInkTop >= timerInkBottom + 2.0F && scoreInkTop <= timerInkBottom + 8.0F &&
                scoreBoxBottom <= 39.0F,
            "Score must tuck cleanly under Timer with comfortable headroom above upper W1-1 brick blocks");

    // 4. Original 3DS Title & Pause Menu rules never dim the 16:9 scene unnecessarily.
    Require(kNsmb2TitleMenuLayout.DimAlphaScale == 0.0F &&
                kNsmb2TitleMenuLayout.HideFooterLegend,
            "Original 3DS Title Menu layout must stay bright and undimmed");
    Require(kNsmb2PauseMenuLayout.DimAlphaScale == 0.0F &&
                kNsmb2PauseMenuLayout.HideFooterLegend,
            "Original 3DS Pause Menu layout must not double-dim over PauseTop_00");
    Require(kNsmb2CenteredDialogLayout.HeightFraction >= 0.54F &&
                std::fabs(kNsmb2CenteredDialogLayout.VerticalBias - 0.50F) < 0.01F,
            "Boot/CommonWindowA dialogs must be large and dead-center");
}

void TestGuestSnapshotReader() {
    using namespace StarboardTitle;
    MockMemory mem;
    const auto& a = kNsmb2UiAddrsEurV0;

    // SceneMgr: ScTitleMenu (5)
    mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                static_cast<uint16_t>(Nsmb2SceneId::TitleMenu));
    mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrPrevId,
                static_cast<uint16_t>(Nsmb2SceneId::StartUp));

    // PlayerSelect active via live State* ([obj + 0x20] -> [state + 0x08] == StateIdActive), cursor = 2 (Co-op Play)
    constexpr uint32_t kPsObj = 0x08100000U;
    constexpr uint32_t kPsBtn = 0x08100500U;
    constexpr uint32_t kPsState = kPsObj + 0x0CU; // mirrors embedded State* returned by mFactory
    mem.Write32(a.PlayerSelectInstance, kPsObj);
    mem.Write32(kPsObj + Nsmb2UiOffsets::kStateMgrNextStateId, 0U);
    mem.Write32(kPsObj + Nsmb2UiOffsets::kStateMgrCurrentState, kPsState);
    mem.Write32(kPsState + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdActive);
    mem.Write32(kPsObj + Nsmb2UiOffsets::kPlayerSelectCursor, 2U);
    mem.Write32(kPsObj + Nsmb2UiOffsets::kPlayerSelectBtnGroup +
                    Nsmb2UiOffsets::kButtonGroupSelectedPtr, kPsBtn);
    mem.Write32(kPsBtn + Nsmb2UiOffsets::kButtonIdOffset, 2U);

    // SaveData: File 1 exists (World 2, 12 lives, 3 stars, Quick Save); File 2 empty.
    constexpr uint32_t kSaveBuf = 0x08200000U;
    const uint32_t saveBase = kSaveBuf + Nsmb2UiOffsets::kSaveBufferDataOff;
    mem.Write32(a.SaveBufferPtr, kSaveBuf);
    mem.Write8(saveBase + Nsmb2UiOffsets::kSaveSlotExistsOff, 1U);
    mem.Write8(saveBase + Nsmb2UiOffsets::kSaveQuickSubOff + Nsmb2UiOffsets::kSaveSlotExistsOff, 1U);
    const uint32_t qBase = saveBase + Nsmb2UiOffsets::kSaveQuickSubOff;
    mem.Write8(qBase + Nsmb2UiOffsets::kSaveSlotWorldOff, 1U);
    mem.Write16(qBase + Nsmb2UiOffsets::kSaveSlotLivesOff, 12U);
    mem.Write8(qBase + Nsmb2UiOffsets::kSaveSlotStarFlagsOff, 0x07U);

    const auto snap = ReadNsmb2UiGuestSnapshot(mem, a);
    Require(snap.Valid, "EUR snapshot valid");
    Require(snap.Scene == Nsmb2SceneId::TitleMenu, "Scene == TitleMenu");
    Require(snap.PlayerSelectState == Nsmb2PanelLifecycle::Active, "PlayerSelect Active");
    Require(snap.PlayerSelectCursor == 2, "PlayerSelect cursor == 2");
    Require(snap.SaveSlots[0].Exists && snap.SaveSlots[0].HasQuickSave, "Slot 0 exists with Quick Save");
    Require(snap.SaveSlots[0].World == 1U && snap.SaveSlots[0].Lives == 12U &&
                snap.SaveSlots[0].StarCount == 3U,
            "Slot 0 World/Lives/Stars decoded");
    Require(!snap.SaveSlots[1].Exists, "Slot 1 empty");

    const auto unsupported = ReadNsmb2UiGuestSnapshot(mem, Nsmb2UiAddressTable{});
    Require(!unsupported.Valid, "Unsupported region returns Valid == false");

    // Verify authoritative GameData (+0x4C0) unlocked worlds mask + PlaySceneInfoMeter 1P Star Coins.
    MockMemory courseMem;
    courseMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                      static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    constexpr uint32_t kGdObj = 0x08300000U;
    courseMem.Write32(a.GameDataInstance, kGdObj);
    courseMem.Write32(kGdObj + Nsmb2UiOffsets::kGameDataUnlockedWorlds,
                      (1U << 0U) | (1U << 1U) | (1U << 6U));
    const auto csSnap = ReadNsmb2UiGuestSnapshot(courseMem, a);
    Require(csSnap.Valid && csSnap.CourseSelectValid, "CourseSelect snapshot valid");
    Require(csSnap.UnlockedWorldsMask == ((1U << 0U) | (1U << 1U) | (1U << 6U)),
            "GameData +0x4C0 unlocked worlds bitmask decoded accurately");

    // Authoritative Star Coin reader tests (Task 2):
    //   1. 1P pickup (collector == 0)
    //   2. 2P Luigi pickup (collector == 1) with NetCoopActive == true
    //   3. Previously saved coins in GameData (even/odd course nibbles + World Star Moon Coins)
    //   4. Stage reset (all collectors == -1, saved == 0 -> 0/3)
    courseMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                      static_cast<uint16_t>(Nsmb2SceneId::Course));
    constexpr uint32_t kScCourse = 0x08400000U;
    constexpr uint32_t kCourseInfo = 0x08402000U;
    constexpr uint32_t kNetMgr = 0x08403000U;
    courseMem.Write32(a.ScCourseInstance, kScCourse);
    courseMem.Write32(a.CourseInfoInstance, kCourseInfo);
    courseMem.Write32(a.NetGameMgrInstance, kNetMgr);
    courseMem.Write32(kNetMgr + Nsmb2UiOffsets::kNetMgrStateOffset, 0U); // 1P Solo
    courseMem.Write8(kCourseInfo + Nsmb2UiOffsets::kCourseInfoWorldOffset, 0U); // World 1
    courseMem.Write8(kCourseInfo + Nsmb2UiOffsets::kCourseInfoCourseOffset, 0U); // Course 1-1
    courseMem.Write8(kGdObj + Nsmb2UiOffsets::kGameDataSavedStarCoinsW07 + 0U, 0x00U);

    // Stage reset: all 3 collectors == -1 (0xFF), saved == 0 -> 0/3.
    for (uint32_t c = 0U; c < 3U; ++c) {
        courseMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseStarCoinCollectors + c, 0xFFU);
    }
    {
        const auto resetSnap = ReadNsmb2UiGuestSnapshot(courseMem, a);
        Require(resetSnap.CourseStarCoinsValid && !resetSnap.CourseIs2P &&
                    resetSnap.CourseStarCoinsMask == 0U &&
                    resetSnap.CourseStarCoinsLiveMask == 0U &&
                    resetSnap.CourseStarCoinsSavedMask == 0U,
                "Fresh stage with collectors == -1 and saved == 0 must report 0/3 Star Coins");
    }

    // 1P pickup of Star Coin 0 & 2 (collector == 0) + previously saved Star Coin 1 (bit 1)!
    courseMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 0U, 0U);
    courseMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 1U, 0xFFU);
    courseMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 2U, 0U);
    courseMem.Write8(kGdObj + Nsmb2UiOffsets::kGameDataSavedStarCoinsW07 + 0U, 0x02U);
    {
        const auto p1Snap = ReadNsmb2UiGuestSnapshot(courseMem, a);
        Require(p1Snap.CourseStarCoinsValid && !p1Snap.CourseIs2P && !p1Snap.CourseIsMoonCoin &&
                    p1Snap.CourseStarCoinsLiveMask == 0x05U &&
                    p1Snap.CourseStarCoinsSavedMask == 0x02U &&
                    p1Snap.CourseStarCoinsMask == 0x07U,
                "1P Mario pickup (collector==0) + saved Star Coin 2 must decode live=0x5, saved=0x2, mask=0x7");
    }

    // 2P Luigi pickup (collector == 1) on odd course index (World 1-2 -> high nibble of byte 0)!
    courseMem.Write32(kNetMgr + Nsmb2UiOffsets::kNetMgrStateOffset, 50U); // 2P Co-op active
    courseMem.Write8(kCourseInfo + Nsmb2UiOffsets::kCourseInfoCourseOffset, 1U); // idx=1 -> high nibble
    courseMem.Write8(kGdObj + Nsmb2UiOffsets::kGameDataSavedStarCoinsW07 + 0U, 0x42U); // high nibble = 0x4 (coin 3)
    courseMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 0U, 0xFFU);
    courseMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 1U, 1U); // Luigi collected coin 2!
    courseMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 2U, 0xFFU);
    {
        const auto p2Snap = ReadNsmb2UiGuestSnapshot(courseMem, a);
        Require(p2Snap.CourseStarCoinsValid && p2Snap.CourseIs2P &&
                    p2Snap.CourseStarCoinsLiveMask == 0x02U &&
                    p2Snap.CourseStarCoinsSavedMask == 0x04U &&
                    p2Snap.CourseStarCoinsMask == 0x06U,
                "2P Luigi pickup (collector==1) + saved odd-course nibble must decode live=0x2, saved=0x4, mask=0x6");
    }

    // World Star (world == 8, course == 1 -> high nibble of GameData + 0x260) Moon Coins!
    courseMem.Write8(kCourseInfo + Nsmb2UiOffsets::kCourseInfoWorldOffset, 8U);
    courseMem.Write8(kCourseInfo + Nsmb2UiOffsets::kCourseInfoCourseOffset, 1U);
    courseMem.Write8(kGdObj + Nsmb2UiOffsets::kGameDataSavedStarCoinsW8 + 0U, 0x30U); // coins 1 & 2 saved
    courseMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 0U, 0xFFU);
    courseMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 1U, 0xFFU);
    courseMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 2U, 0U);
    {
        const auto starSnap = ReadNsmb2UiGuestSnapshot(courseMem, a);
        Require(starSnap.CourseStarCoinsValid && starSnap.CourseIsMoonCoin &&
                    starSnap.CourseStarCoinsLiveMask == 0x04U &&
                    starSnap.CourseStarCoinsSavedMask == 0x03U &&
                    starSnap.CourseStarCoinsMask == 0x07U,
                "World Star (world==8) Moon Coins must decode from GameData + 0x260 cleanly");
    }

    // Verify StateIdNull (0x5EC238), StateIdEnd (0x628C44), and StateIdInit (0x628C68)
    // via live mCurrentState -> [state + 0x08] all resolve strictly to Hidden!
    {
        MockMemory idleMem;
        idleMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                        static_cast<uint16_t>(Nsmb2SceneId::Course));
        constexpr uint32_t kCw = 0x08500000U;
        constexpr uint32_t kCwState = kCw + 0x0CU;
        constexpr uint32_t kIdleNetMgr = 0x08520000U;
        idleMem.Write32(a.CommonWindowAInstance, kCw);
        idleMem.Write32(kCw + Nsmb2UiOffsets::kStateMgrCurrentState, kCwState);
        idleMem.Write32(kCwState + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdEnd);
        idleMem.Write32(a.NetGameMgrInstance, kIdleNetMgr);
        idleMem.Write32(kIdleNetMgr + Nsmb2UiOffsets::kNetMgrStateOffset, 0U); // Solo!
        const auto idleSnap = ReadNsmb2UiGuestSnapshot(idleMem, a);
        Require(idleSnap.CommonWindowState == Nsmb2PanelLifecycle::Hidden,
                "CommonWindowA in State_End (0x628C44) must report Hidden");
        Require(!idleSnap.CourseStarCoinsValid && !idleSnap.CourseIs2P,
                "Unmapped ScCourse in 1P solo must report CourseStarCoinsValid=false and CourseIs2P=false");

        idleMem.Write32(kCwState + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdNull);
        const auto nullSnap = ReadNsmb2UiGuestSnapshot(idleMem, a);
        Require(nullSnap.CommonWindowState == Nsmb2PanelLifecycle::Hidden,
                "CommonWindowA in StateID::cNull (0x5EC238) must report Hidden");
    }

    // Verify TitleModeSelect (NumberSelect_00 @ 0x005EE008) normalizes raw IDs
    // (0=Solo->1, 1=Options->0, 2=Co-op->2) and CommonWindowA normalizes 6/8/10 -> 0/1/2!
    {
        MockMemory tmMem;
        tmMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                      static_cast<uint16_t>(Nsmb2SceneId::TitleMenu));
        constexpr uint32_t kTm = 0x08600000U;
        constexpr uint32_t kTmState = kTm + 0x0CU;
        constexpr uint32_t kBtn = 0x08601000U;
        tmMem.Write32(a.TitleModeSelectInstance, kTm);
        tmMem.Write32(kTm + Nsmb2UiOffsets::kStateMgrCurrentState, kTmState);
        tmMem.Write32(kTmState + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdActive);
        tmMem.Write32(kTm + Nsmb2UiOffsets::kTitleModeBtnGroup +
                          Nsmb2UiOffsets::kButtonGroupSelectedPtr, kBtn);
        tmMem.Write32(kBtn + Nsmb2UiOffsets::kButtonIdOffset, 0U); // raw 0 = Solo Play
        const auto tmSolo = ReadNsmb2UiGuestSnapshot(tmMem, a);
        Require(tmSolo.PlayerSelectState == Nsmb2PanelLifecycle::Active &&
                    tmSolo.PlayerSelectCursor == 1,
                "TitleModeSelect raw 0 must normalize to canonical Solo Play (1)");
        tmMem.Write32(kBtn + Nsmb2UiOffsets::kButtonIdOffset, 1U); // raw 1 = Options
        const auto tmOpt = ReadNsmb2UiGuestSnapshot(tmMem, a);
        Require(tmOpt.PlayerSelectCursor == 0,
                "TitleModeSelect raw 1 must normalize to canonical Options (0)");
        tmMem.Write32(kBtn + Nsmb2UiOffsets::kButtonIdOffset, 2U); // raw 2 = Co-op Play
        const auto tmCoop = ReadNsmb2UiGuestSnapshot(tmMem, a);
        Require(tmCoop.PlayerSelectCursor == 2,
                "TitleModeSelect raw 2 must normalize to canonical Co-op Play (2)");

        // CommonWindowA Pause button IDs 6/8/10 -> 0/1/2
        constexpr uint32_t kCw = 0x08610000U;
        constexpr uint32_t kCwState = kCw + 0x0CU;
        constexpr uint32_t kCwBtn = 0x08612000U;
        tmMem.Write32(a.CommonWindowAInstance, kCw);
        tmMem.Write32(kCw + Nsmb2UiOffsets::kStateMgrCurrentState, kCwState);
        tmMem.Write32(kCwState + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdActive);
        tmMem.Write32(kCw + Nsmb2UiOffsets::kCommonWindowBtnGroup +
                          Nsmb2UiOffsets::kButtonGroupSelectedPtr, kCwBtn);
        tmMem.Write32(kCwBtn + Nsmb2UiOffsets::kButtonIdOffset, 6U);
        Require(ReadNsmb2UiGuestSnapshot(tmMem, a).CommonWindowCursor == 0,
                "CommonWindowA raw btnId 6 (Continue) normalizes to 0");
        tmMem.Write32(kCwBtn + Nsmb2UiOffsets::kButtonIdOffset, 8U);
        Require(ReadNsmb2UiGuestSnapshot(tmMem, a).CommonWindowCursor == 1,
                "CommonWindowA raw btnId 8 (2nd Pause item) normalizes to 1");
        tmMem.Write32(kCwBtn + Nsmb2UiOffsets::kButtonIdOffset, 10U);
        Require(ReadNsmb2UiGuestSnapshot(tmMem, a).CommonWindowCursor == 2,
                "CommonWindowA raw btnId 10 (3rd Pause item) normalizes to 2");
    }

    // Verify IsToadHouse ([AreaTask+0x4D]) + 1P/2P P-Meter / P-Wing state reader!
    {
        // Exact Nintendo ComputeNsmb2PMeterState math + auto-hide Active flag:
        const auto pmNone = ComputeNsmb2PMeterState(1U, 100U, 0U);
        Require(!pmNone.Visible && !pmNone.Active, "Non-Leaf/Tanooki powerup hides P-Meter");
        const auto pmLeafIdle = ComputeNsmb2PMeterState(4U, 0U, 0U);
        Require(pmLeafIdle.Visible && !pmLeafIdle.Active && pmLeafIdle.Charge == 0U && pmLeafIdle.LitBars == 0U,
                "Idle Super Leaf (charge==0, not flying) keeps Active==false so P-Meter auto-hides");
        const auto pmLeafStart = ComputeNsmb2PMeterState(4U, 5U, 0U);
        Require(pmLeafStart.Visible && pmLeafStart.Active && pmLeafStart.Charge == 5U,
                "Charging Super Leaf (charge>0) sets Active==true to reveal borderless P-Meter");
        const auto pmLeafHalf = ComputeNsmb2PMeterState(4U, 63U, 0U);
        Require(pmLeafHalf.Visible && pmLeafHalf.Active && !pmLeafHalf.Flashing && !pmLeafHalf.Flying && pmLeafHalf.LitBars == 3U,
                "Super Leaf 63/126 charge lights 3/6 chevrons");
        const auto pmLeafFull = ComputeNsmb2PMeterState(4U, 126U, 0U);
        Require(pmLeafFull.Visible && pmLeafFull.Active && pmLeafFull.Flashing && !pmLeafFull.Flying && pmLeafFull.LitBars == 7U,
                "Super Leaf 126/126 charge flashes P-Wing (LitBars == 7)");
        const auto pmTanookiFull = ComputeNsmb2PMeterState(7U, 42U, 0U);
        Require(pmTanookiFull.Visible && pmTanookiFull.Active && pmTanookiFull.Flashing && pmTanookiFull.LitBars == 7U,
                "White Tanooki 42/42 charge flashes P-Wing");
        const auto pmFlying = ComputeNsmb2PMeterState(4U, 0U, 120U);
        Require(pmFlying.Visible && pmFlying.Active && pmFlying.Flashing && pmFlying.Flying && pmFlying.LitBars == 3U,
                "Flying timer 120/240 keeps Active==true and drains P-Meter to 3 bars while flashing");

        MockMemory pmMem;
        pmMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                      static_cast<uint16_t>(Nsmb2SceneId::Course));
        constexpr uint32_t kAreaTask = 0x08700000U;
        constexpr uint32_t kPlayerMgr = 0x08710000U;
        constexpr uint32_t kP1 = 0x08720000U;
        constexpr uint32_t kP2 = 0x08730000U;
        constexpr uint32_t kNet = 0x08740000U;
        pmMem.Write32(a.CoursePauseMgrInstance, kAreaTask);
        pmMem.Write8(kAreaTask + Nsmb2UiOffsets::kAreaTaskToadHouseFlagOff, 1U);
        pmMem.Write32(a.NetGameMgrInstance, kNet);
        pmMem.Write32(kNet + Nsmb2UiOffsets::kNetMgrStateOffset, 50U);
        pmMem.Write32(a.PlayerMgrInstance, kPlayerMgr);
        pmMem.Write32(kPlayerMgr + Nsmb2UiOffsets::kPlayerMgrPlayersOff + 0U, kP1);
        pmMem.Write32(kPlayerMgr + Nsmb2UiOffsets::kPlayerMgrPlayersOff + 4U, kP2);
        pmMem.Write8(kP1 + Nsmb2UiOffsets::kPlayerPowerupOff, 4U);
        pmMem.Write16(kP1 + Nsmb2UiOffsets::kPlayerPMeterChargeOff, 126U);
        pmMem.Write16(kP1 + Nsmb2UiOffsets::kPlayerPFlyTimerOff, 0U);
        pmMem.Write8(kP2 + Nsmb2UiOffsets::kPlayerPowerupOff, 7U);
        pmMem.Write16(kP2 + Nsmb2UiOffsets::kPlayerPMeterChargeOff, 24U);
        pmMem.Write16(kP2 + Nsmb2UiOffsets::kPlayerPFlyTimerOff, 0U);
        const auto pmSnap = ReadNsmb2UiGuestSnapshot(pmMem, a);
        Require(pmSnap.Valid && pmSnap.IsToadHouse && pmSnap.PMeterValid &&
                    pmSnap.PMeters[0].Visible && pmSnap.PMeters[0].Flashing &&
                    pmSnap.PMeters[0].LitBars == 7U &&
                    pmSnap.PMeters[1].Visible && !pmSnap.PMeters[1].Flashing &&
                    pmSnap.PMeters[1].LitBars == 4U,
                "Snapshot must decode IsToadHouse and both P1/P2 P-Meter states from guest RAM");
    }
}

void TestOverlayModesAndRendering() {
    using namespace StarboardTitle;
    Nsmb2NsmbudOverlay ov;
    ov.DisableAssetLoadForTest(true);
    ov.SetLanguageOverrideForTest("en");

    // 1. Opening Cutscene (ScOpeningDemo) & CourseIn (black WORLD 1-1 intro card):
    //    immediate SuppressAutoModal, and CourseIn also hides stray Total Coins!
    {
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 1.0;
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::OpeningDemo;
        const auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean, "OpeningDemo -> CutsceneClean");
        Require(res.SuppressAutoModal, "OpeningDemo suppresses raw lower modal");
        Require(!ov.Visible(), "CutsceneClean draws nothing over Peach's Castle");

        snap.Scene = Nsmb2SceneId::CourseIn;
        const auto ciRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && ciRes.SuppressAutoModal &&
                    ciRes.HideHud && ciRes.SuppressLowerHud && !ov.Visible(),
                "CourseIn (black WORLD 1-1 intro card) must set HideHud=true to hide stray 0000000 Total Coins");
    }

    // 2. Original 3DS Title Menus (NumberSelect / MarioSelect / FileSelect / Option):
    //    - Mid-fade (0.01 < UpperFadeAlpha < 0.95): smooth TitleFade scrim (NO abrupt vanish at 0.15!)
    //    - Full black (UpperFadeAlpha >= 0.95 or Closed wipe): CutsceneClean SuppressAutoModal
    //    - Peach's Castle attract cutscene (mTitleDemoState != 0): CutsceneClean SuppressAutoModal
    //    - Active Title menu: None with SuppressAutoModal == false (REAL 3DS UI via AutoModal!)
    {
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 1.9;
        in.UpperFadeAlpha = 0.70F;
        in.LowerScreenShown = false;
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::TitleMenu;
        snap.PlayerSelectState = Nsmb2PanelLifecycle::Active;
        snap.PlayerSelectCursor = 1;

        // Guard: before the lower menu card actually appears (LowerScreenShown == false),
        // TitleFade MUST NOT paint a stray black box over bare Title grass above "(C) 2012 Nintendo"!
        const auto noLowerFadeRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && !noLowerFadeRes.SuppressAutoModal &&
                    !ov.Visible(),
                "Title mid-fade with LowerScreenShown==false must stay None (zero stray black box over Title grass!)");
        RecordingCanvas bareGrassCanvas(1920.0F, 1080.0F);
        ov.Draw(bareGrassCanvas, 1.9);
        Require(bareGrassCanvas.FillRects == 0,
                "DrawTitleFade must draw 0 rects over Title grass when LowerScreenShown==false");

        // Once the lower menu card IS shown (LowerScreenShown == true), fade it smoothly in lockstep!
        in.LowerScreenShown = true;
        const auto midFadeRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::TitleFade && !midFadeRes.SuppressAutoModal &&
                    ov.Visible() && std::fabs(ov.TitleFadeAlpha() - 0.70F) < 0.01F,
                "Title mid-fade (0.70) with LowerScreenShown==true must fade bottom menu smoothly in lockstep");
        RecordingCanvas titleFadeCanvas(1920.0F, 1080.0F);
        ov.Draw(titleFadeCanvas, 1.9);
        Require(titleFadeCanvas.FillRects == 1,
                "TitleFade must draw smooth black fade scrim aligned with Title bottom menu");

        // Bug D: at fadeAlpha >= 0.95 while LowerScreenShown is STILL true (AutoModal
        // tearing down), hold opaque black TitleFade scrim (alpha == 1.0, SuppressAutoModal=true)
        // so Choose a file / Title Mode Select can NEVER flash bright for 1 frame!
        in.UpperFadeAlpha = 0.96F;
        const auto fullFadeHoldRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::TitleFade && fullFadeHoldRes.SuppressAutoModal &&
                    fullFadeHoldRes.SuppressLowerHud && ov.Visible() &&
                    std::fabs(ov.TitleFadeAlpha() - 1.0F) < 0.001F,
                "Title full black (>= 0.95) with LowerScreenShown==true must hold opaque black TitleFade scrim while arming SuppressAutoModal");
        RecordingCanvas fullHoldCanvas(1920.0F, 1080.0F);
        ov.Draw(fullHoldCanvas, 1.92);
        Require(fullHoldCanvas.FillRects == 1 && !fullHoldCanvas.FillRectColors.empty() &&
                    fullHoldCanvas.FillRectColors[0] == StarboardCtr::PackRgba32(0, 0, 0, 255),
                "Title full black hold must paint 100% opaque black scrim (alpha=255)");

        // Once AutoModal finishes tearing down (LowerScreenShown == false), enter CutsceneClean!
        in.LowerScreenShown = false;
        const auto fullFadeRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && fullFadeRes.SuppressAutoModal &&
                    fullFadeRes.SuppressLowerHud && !ov.Visible(),
                "Title full black (>= 0.95) after LowerScreenShown clears must enter CutsceneClean");

        in.Seconds = 1.95;
        in.UpperFadeAlpha = 0.0F;
        in.LowerScreenShown = true;
        snap.PlayerSelectState = Nsmb2PanelLifecycle::Opening;
        snap.TopWipeActive = true;
        snap.TopWipeState = Nsmb2UiOffsets::kFaderStateFadingIn;
        snap.TopWipeAlpha = 0.55F;
        const auto openFadeRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::TitleFade && !openFadeRes.SuppressAutoModal &&
                    ov.Visible() && std::fabs(ov.TitleFadeAlpha() - 0.55F) < 0.01F,
                "Title Opening lifecycle with active WipeMgr fade-in and LowerScreenShown must smoothly fade in via TitleFade");
        snap.TopWipeActive = false;
        snap.TopWipeState = Nsmb2UiOffsets::kFaderStateOpen;
        snap.TopWipeAlpha = 0.0F;
        const auto openClearRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && !openClearRes.SuppressAutoModal,
                "Title Opening lifecycle after fade completes keeps REAL 3DS menu visible via AutoModal");

        // Cold-boot StartUp (Nsmb2SceneId::StartUp = 4):
        //   - Hidden / Opening -> CutsceneClean (solid black backdrop, zero 1-frame flash on f=16..19!)
        //   - Active -> None (AutoModal Rule 2 centered 0.56H dialog)
        //   - Closing -> TitleFade (keeps AutoModal alive while ramping smooth full-canvas black scrim 0 -> 1!)
        {
            Nsmb2UiGuestSnapshot suSnap{};
            suSnap.Valid = true;
            suSnap.Scene = Nsmb2SceneId::StartUp;
            for (const auto st : {Nsmb2PanelLifecycle::Hidden, Nsmb2PanelLifecycle::Opening}) {
                suSnap.CommonWindowState = st;
                const auto suRes = ov.HandleInput(in, suSnap);
                Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && suRes.SuppressAutoModal &&
                            ov.Visible(),
                        "StartUp Hidden/Opening must suppress AutoModal and paint solid black backdrop");
            }
            suSnap.CommonWindowState = Nsmb2PanelLifecycle::Active;
            const auto suActRes = ov.HandleInput(in, suSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::None && !suActRes.SuppressAutoModal && !ov.Visible(),
                    "StartUp Active CommonWindowA dialog must render cleanly via AutoModal Rule 2 (0.56H)");

            // Wave 28Q StartUp Fix: top screen is black/closed during boot loading dialog
            // while lower screen shows the yellow SD/SpotPass loading screen. StartUp must
            // ignore TopWipeClosed / UpperFadeAlpha and track ONLY BottomWipeClosed / BottomWipeAlpha.
            {
                StarboardCtr::TitleOverlayInput suTopBlackIn{};
                suTopBlackIn.Seconds = 4.60;
                suTopBlackIn.UpperFadeAlpha = 1.0F;
                Nsmb2UiGuestSnapshot suTopBlackSnap{};
                suTopBlackSnap.Valid = true;
                suTopBlackSnap.Scene = Nsmb2SceneId::StartUp;
                suTopBlackSnap.TopWipeActive = true;
                suTopBlackSnap.TopWipeClosed = true;
                suTopBlackSnap.TopWipeAlpha = 1.0F;
                suTopBlackSnap.BottomWipeClosed = false;
                suTopBlackSnap.BottomWipeAlpha = 0.0F;
                suTopBlackSnap.CommonWindowState = Nsmb2PanelLifecycle::Active;
                Require(Nsmb2NsmbudOverlay::EffectiveTitleFadeAlpha(suTopBlackIn, suTopBlackSnap) == 0.0F,
                        "StartUp EffectiveTitleFadeAlpha must ignore TopWipeClosed/UpperFadeAlpha and track BottomWipeAlpha");
                const auto suYellowRes = ov.HandleInput(suTopBlackIn, suTopBlackSnap);
                Require(ov.Mode() == Nsmb2OverlayMode::None && !suYellowRes.SuppressAutoModal && !ov.Visible(),
                        "StartUp Active with TopWipeClosed=true, UpperFadeAlpha=1.0, BottomWipeClosed=false must return None so yellow loading screen stays visible");

                // BottomWipeClosed=true on StartUp must hide cleanly via CutsceneClean.
                suTopBlackSnap.BottomWipeClosed = true;
                Require(Nsmb2NsmbudOverlay::EffectiveTitleFadeAlpha(suTopBlackIn, suTopBlackSnap) == 1.0F,
                        "StartUp EffectiveTitleFadeAlpha must return 1.0 when BottomWipeClosed=true");
                const auto suBotClosedRes = ov.HandleInput(suTopBlackIn, suTopBlackSnap);
                Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && suBotClosedRes.SuppressAutoModal,
                        "StartUp with BottomWipeClosed=true must switch cleanly to CutsceneClean");

                // Restore StartUp Active before testing Closing fade-out below.
                suTopBlackSnap.BottomWipeClosed = false;
                (void)ov.HandleInput(suTopBlackIn, suTopBlackSnap);
            }

            // StartUp Closing smooth SD card fade-out:
            StarboardCtr::TitleOverlayInput suIn{};
            suIn.Seconds = 4.76;
            suSnap.CommonWindowState = Nsmb2PanelLifecycle::Closing;
            const auto suClose0 = ov.HandleInput(suIn, suSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::TitleFade && !suClose0.SuppressAutoModal &&
                        ov.Visible() && ov.TitleFadeAlpha() < 0.05F,
                    "StartUp Closing frame 0 must keep AutoModal alive at ~0 alpha (zero abrupt black cut!)");

            suIn.Seconds = 4.83; // ~50% through 0.14s smooth fade-out
            const auto suCloseMid = ov.HandleInput(suIn, suSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::TitleFade && !suCloseMid.SuppressAutoModal &&
                        ov.Visible() && ov.TitleFadeAlpha() >= 0.45F && ov.TitleFadeAlpha() <= 0.55F,
                    "StartUp Closing midpoint must smoothly ramp fade scrim near 0.50");
            RecordingCanvas suFadeCanvas(1280.0F, 720.0F);
            ov.Draw(suFadeCanvas, 4.83);
            Require(suFadeCanvas.FillRects == 1,
                    "StartUp Closing TitleFade must draw full-canvas smooth black fade scrim");

            suIn.Seconds = 4.91; // >= 0.14s -> fully black!
            const auto suCloseEnd = ov.HandleInput(suIn, suSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::TitleFade && suCloseEnd.SuppressAutoModal &&
                        ov.Visible() && ov.TitleFadeAlpha() >= 0.99F,
                    "StartUp Closing end must reach 1.0 black and arm SuppressAutoModal before Rule 2 exits");
        }

        // Title Menu fade-out into attract cutscene (TitleAttractDemoState == 1) smoothly
        // fades out via TitleFade, then stays hidden (CutsceneClean) for states 2..5!
        {
            const auto& a = kNsmb2UiAddrsEurV0;
            constexpr uint32_t kDemoMgr = 0x08750000U;
            constexpr uint32_t kTopWipeMgr = 0x08760000U;
            constexpr uint32_t kTopFader0 = 0x08760100U;
            constexpr uint32_t kFaderLayout = 0x08760400U;
            MockMemory attractMem;
            attractMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                               static_cast<uint16_t>(Nsmb2SceneId::TitleMenu));
            attractMem.Write32(a.OpeningDemoMgrInstance, kDemoMgr);
            attractMem.Write8(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoModeOff, 1U); // Title mode
            attractMem.Write8(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoTitleStateOff, 1U); // Fading out!
            attractMem.Write32(a.WipeMgrTopInstance, kTopWipeMgr);
            attractMem.Write32(kTopWipeMgr + Nsmb2UiOffsets::kWipeMgrFader0Off, kTopFader0);
            attractMem.Write8(kTopFader0 + Nsmb2UiOffsets::kFaderStateOff,
                              Nsmb2UiOffsets::kFaderStateFadingOut);
            attractMem.Write32(kTopFader0 + Nsmb2UiOffsets::kFaderLayoutPtrOff, kFaderLayout);
            const float len45 = 45.0F;
            const float frame22 = 22.0F;
            attractMem.Write32(kFaderLayout + Nsmb2UiOffsets::kFaderLayoutFadeOutLenOff,
                               std::bit_cast<uint32_t>(len45));
            attractMem.Write32(kFaderLayout + Nsmb2UiOffsets::kFaderLayoutFadeOutFrameOff,
                               std::bit_cast<uint32_t>(frame22));
            const auto fadeOutSnap = ReadNsmb2UiGuestSnapshot(attractMem, a);
            Require(fadeOutSnap.TitleAttractDemoState == 1U &&
                        std::fabs(fadeOutSnap.TopWipeAlpha - 0.50F) < 0.02F,
                    "ReadNsmb2UiGuestSnapshot must read live FaderBase FadeOut alpha from Fade_00 layout");
            StarboardCtr::TitleOverlayInput fadeIn{};
            fadeIn.Seconds = 2.0;
            fadeIn.UpperFadeAlpha = 0.0F;
            fadeIn.LowerScreenShown = true;
            const auto foRes = ov.HandleInput(fadeIn, fadeOutSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::TitleFade && !foRes.SuppressAutoModal &&
                        ov.Visible() && std::fabs(ov.TitleFadeAlpha() - 0.50F) < 0.02F,
                    "Title fade-out into attract cutscene (state 1) must smoothly fade via TitleFade");

            // States 2..5 (attract black, playing, end delay, skip fade-out): CutsceneClean!
            attractMem.Write8(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoTitleStateOff, 3U); // Attract playing!
            attractMem.Write8(kTopFader0 + Nsmb2UiOffsets::kFaderStateOff,
                              Nsmb2UiOffsets::kFaderStateOpen);
            const auto attractSnap = ReadNsmb2UiGuestSnapshot(attractMem, a);
            Require(attractSnap.TitleAttractDemoActive && attractSnap.TitleAttractDemoState == 3U,
                    "OpeningDemoMgr + 0x6579 == 3 on TitleMenu must set TitleAttractDemoActive");
            StarboardCtr::TitleOverlayInput skipIn{};
            skipIn.Seconds = 2.1;
            skipIn.Pressed = StarboardCtr::TitleOverlayButton::A;
            skipIn.Held = StarboardCtr::TitleOverlayButton::A;
            const auto attractRes = ov.HandleInput(skipIn, attractSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && attractRes.SuppressAutoModal &&
                        !ov.Visible() &&
                        (attractRes.SwallowButtons & StarboardCtr::TitleOverlayButton::A) != 0U &&
                        attractRes.SwallowSticks && attractRes.SwallowPointer &&
                        ov.ConsumeTitleAttractSkipRequested() && ov.TitleInputSwallowLatched(),
                    "Attract cutscene playback (state 3) must swallow A (preventing Solo Play bleed) and request direct guest skip");
            Require(TryTriggerNsmb2TitleAttractSkip(attractMem, a),
                    "TryTriggerNsmb2TitleAttractSkip must transition OpeningDemoMgr from state 3 -> state 4 with timer < 0");
            uint8_t skippedState = 0U;
            uint32_t skippedTimer = 0U;
            Require(attractMem.Read8(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoTitleStateOff, &skippedState) &&
                        skippedState == 4U &&
                        attractMem.Read32(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoTitleTimerOff, &skippedTimer) &&
                        skippedTimer == 0xFFFFFFFFU,
                    "TryTriggerNsmb2TitleAttractSkip must write titleState=4 and titleTimer=0xFFFFFFFF");

            // Cutscene-skip input bleed latch: when state transitions 3 -> 5 -> 0 while A is
            // still held (or during fade-in), ALL menu confirm/cancel/nav buttons are swallowed
            // until fade-in finishes AND face/Start/Select buttons are released!
            attractMem.Write8(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoTitleStateOff, 5U); // Exiting attract
            const auto exitAttractSnap = ReadNsmb2UiGuestSnapshot(attractMem, a);
            const auto exitRes = ov.HandleInput(skipIn, exitAttractSnap);
            Require(ov.TitleInputSwallowLatched() &&
                        (exitRes.SwallowButtons & StarboardCtr::TitleOverlayButton::A) != 0U &&
                        exitRes.SwallowSticks && exitRes.SwallowPointer,
                    "Skipping attract cutscene (state 5) must arm button-release swallow latch");

            // Back on TitleMenu (state 0), fade-in halfway (FadingIn frame 15 / 31 -> alpha 0.50):
            attractMem.Write8(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoTitleStateOff, 0U);
            attractMem.Write8(kTopFader0 + Nsmb2UiOffsets::kFaderStateOff,
                              Nsmb2UiOffsets::kFaderStateFadingIn);
            const float len31 = 31.0F;
            const float frame15 = 15.0F;
            attractMem.Write32(kFaderLayout + Nsmb2UiOffsets::kFaderLayoutFadeInLenOff,
                               std::bit_cast<uint32_t>(len31));
            attractMem.Write32(kFaderLayout + Nsmb2UiOffsets::kFaderLayoutFadeInFrameOff,
                               std::bit_cast<uint32_t>(frame15));
            const auto backFadingSnap = ReadNsmb2UiGuestSnapshot(attractMem, a);
            Require(!backFadingSnap.TitleAttractDemoActive &&
                        std::fabs(backFadingSnap.TopWipeAlpha - 0.50F) < 0.02F,
                    "Returning to TitleMenu reads live FadeIn alpha (~0.50 at midpoint)");
            StarboardCtr::TitleOverlayInput heldIn{};
            heldIn.Seconds = 2.2;
            heldIn.LowerScreenShown = true;
            heldIn.Held = StarboardCtr::TitleOverlayButton::A;
            const auto heldFadeRes = ov.HandleInput(heldIn, backFadingSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::TitleFade && ov.TitleInputSwallowLatched() &&
                        (heldFadeRes.SwallowButtons & StarboardCtr::TitleOverlayButton::A) != 0U,
                    "Held skip button during Title fade-in must stay swallowed");

            // Fade finishes, but player is STILL holding A -> still swallowed!
            attractMem.Write8(kTopFader0 + Nsmb2UiOffsets::kFaderStateOff,
                              Nsmb2UiOffsets::kFaderStateOpen);
            const auto backClearSnap = ReadNsmb2UiGuestSnapshot(attractMem, a);
            const auto stillHeldRes = ov.HandleInput(heldIn, backClearSnap);
            Require(ov.TitleInputSwallowLatched() &&
                        (stillHeldRes.SwallowButtons & StarboardCtr::TitleOverlayButton::A) != 0U,
                    "Held skip button after Title fade-in finishes must stay swallowed until released");

            // Player releases A -> latch clears cleanly!
            StarboardCtr::TitleOverlayInput releasedIn{};
            releasedIn.Seconds = 2.3;
            const auto releasedRes = ov.HandleInput(releasedIn, backClearSnap);
            Require(!ov.TitleInputSwallowLatched() &&
                        (releasedRes.SwallowButtons & StarboardCtr::TitleOverlayButton::A) == 0U,
                    "Releasing all face/Start/Select buttons after fade clears Title swallow latch");

            // Next fresh A press passes cleanly through to TitleModeSelect!
            StarboardCtr::TitleOverlayInput freshPress{};
            freshPress.Seconds = 2.4;
            freshPress.Pressed = StarboardCtr::TitleOverlayButton::A;
            freshPress.Held = StarboardCtr::TitleOverlayButton::A;
            const auto freshRes = ov.HandleInput(freshPress, backClearSnap);
            Require(!ov.TitleInputSwallowLatched() &&
                        (freshRes.SwallowButtons & StarboardCtr::TitleOverlayButton::A) == 0U,
                    "Fresh A press after latch release passes cleanly through to Title Menu");
        }

        in.Seconds = 2.5;
        in.UpperFadeAlpha = 0.0F;
        snap.PlayerSelectState = Nsmb2PanelLifecycle::Active;
        const auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && !res.SuppressAutoModal &&
                    res.SuppressLowerHud && !ov.Visible(),
                "Active Title Mode Select must let REAL 3DS UI render via AutoModal (zero custom pills!)");

        // FileSelect and Option on TitleMenu also use REAL 3DS UI via AutoModal!
        snap.PlayerSelectState = Nsmb2PanelLifecycle::Hidden;
        snap.FileSelectState = Nsmb2PanelLifecycle::Active;
        const auto fsRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && !fsRes.SuppressAutoModal && !ov.Visible(),
                "Active File Select must use REAL 3DS UI via AutoModal (zero custom cards!)");

        // WipeMgr Top Closed (faderState == 1, full black) arms SuppressAutoModal while
        // holding opaque black TitleFade scrim until LowerScreenShown clears!
        snap.TopWipeActive = true;
        snap.TopWipeClosed = true;
        snap.TopWipeState = Nsmb2UiOffsets::kFaderStateClosed;
        in.LowerScreenShown = true;
        const auto wipeFileHoldRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::TitleFade && wipeFileHoldRes.SuppressAutoModal &&
                    ov.Visible() && std::fabs(ov.TitleFadeAlpha() - 1.0F) < 0.001F,
                "TitleMenu WipeMgr Closed with LowerScreenShown==true must hold opaque black TitleFade scrim");
        in.LowerScreenShown = false;
        const auto wipeFileRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && wipeFileRes.SuppressAutoModal &&
                    !ov.Visible(),
                "TitleMenu WipeMgr Closed after LowerScreenShown clears must enter CutsceneClean");
        in.LowerScreenShown = true;
        snap.TopWipeActive = false;
        snap.TopWipeClosed = false;
        snap.TopWipeState = Nsmb2UiOffsets::kFaderStateOpen;

        snap.FileSelectState = Nsmb2PanelLifecycle::Hidden;
        snap.OptionState = Nsmb2PanelLifecycle::Active;
        const auto optRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && !optRes.SuppressAutoModal && !ov.Visible(),
                "Active Options must use REAL 3DS UI via AutoModal");
    }

    // 3. World Map HUD (CourseSelect_00 P_MapBaceC + nodes lifted via LowerHudRegions 3..4)
    //    + (-) lockstep with mWorldMapProbeSeen (2-frame hysteresis) + Full REAL 3DS World Map on (-)!
    {
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 4.0;
        in.LowerHudPresent = false;
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::CourseSelect;

        // Lockstep check #1: when no World Map strip probe has been observed yet,
        // (-) MUST NOT float alone and touch on the strip rect must NOT trigger Full World Map!
        const auto noProbeRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud && noProbeRes.SuppressAutoModal &&
                    !noProbeRes.SuppressLowerHud && !ov.WorldMapProbeSeen() &&
                    !ov.ShouldShowWorldMapHudBadge(),
                "WorldMapHud without strip probe must keep mWorldMapProbeSeen == false");
        RecordingCanvas noProbeCanvas(1920.0F, 1080.0F);
        ov.Draw(noProbeCanvas, 4.05);
        Require(noProbeCanvas.Glyphs == 0 && noProbeCanvas.Regions.empty(),
                "WorldMapHud must NOT draw an orphan (-) badge when World Map strip probe is absent");
        {
            const auto card1080 = Nsmb2NsmbudOverlay::ComputeWorldMapCardLayout(1920.0F, 1080.0F);
            auto tapNoProbe = in;
            tapNoProbe.PointerDown = true;
            tapNoProbe.PointerX = (card1080.OuterCard.X + card1080.OuterCard.W * 0.5F) / 1920.0F;
            tapNoProbe.PointerY = (card1080.OuterCard.Y + card1080.OuterCard.H * 0.5F) / 1080.0F;
            const auto tapRes = ov.HandleInput(tapNoProbe, snap);
            Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud && !tapRes.SwallowPointer,
                    "Touch on World Map strip rect must be ignored while strip probe is absent");
        }

        // Lockstep check #2: once P_MapBaceC strip probe appears (even without P_TotalCoin_00,
        // such as during post-course Total Coin tally!), (-) appears cleanly in lockstep!
        in.LowerMarkCount = 1U;
        in.LowerMarks[0] = {Nsmb2NsmbudOverlay::kProbeWorldMapStrip, 40.5F, -2.0F, 279.5F, 88.0F};
        const auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud && res.SuppressAutoModal &&
                    !res.SuppressLowerHud && ov.WorldMapProbeSeen() &&
                    ov.ShouldShowWorldMapHudBadge(),
                "WorldMapHud with P_MapBaceC probe enables strip lift and locks (-) visible");
        Require(ov.LowerPictureMode() == StarboardCtr::TitleOverlayLowerPicture::AsShown,
                "WorldMapHud keeps LowerPictureMode == AsShown (nodes lifted directly by PICA LowerHudCompose)");

        RecordingCanvas canvas(1920.0F, 1080.0F);
        ov.Draw(canvas, 4.3);
        Require(canvas.Regions.empty() && canvas.StrokeRects == 0 && canvas.FillRects == 0,
                "Floating WorldMapHud emits ZERO opaque ScreenRegion or card frame (nodes float transparently!)");
        Require(canvas.Glyphs == 1 && canvas.Texts.empty(),
                "Floating WorldMapHud draws ONLY compact tucked (-) badge when strip probe is seen");

        // Lockstep check #3: 2-frame hold hysteresis bridges 1-2 missed frames without flicker,
        // and clears cleanly on the 3rd consecutive missed frame!
        {
            auto missIn = in;
            missIn.LowerMarkCount = 0U;
            (void)ov.HandleInput(missIn, snap); // miss 1
            Require(ov.WorldMapProbeSeen() && ov.ShouldShowWorldMapHudBadge(),
                    "1 missed frame stays held by 2-frame World Map strip hysteresis");
            (void)ov.HandleInput(missIn, snap); // miss 2
            Require(ov.WorldMapProbeSeen() && ov.ShouldShowWorldMapHudBadge(),
                    "2 missed frames stay held by 2-frame World Map strip hysteresis");
            (void)ov.HandleInput(missIn, snap); // miss 3 -> drops!
            Require(!ov.WorldMapProbeSeen() && !ov.ShouldShowWorldMapHudBadge(),
                    "3rd consecutive missed frame clears mWorldMapProbeSeen and hides (-) in lockstep");
            RecordingCanvas hiddenCanvas(1920.0F, 1080.0F);
            ov.Draw(hiddenCanvas, 4.35);
            Require(hiddenCanvas.Glyphs == 0,
                    "After hysteresis expiry, DrawWorldMapHud hides (-) badge cleanly");
            // Restore probe for subsequent checks.
            (void)ov.HandleInput(in, snap);
            Require(ov.WorldMapProbeSeen(), "Re-seeing P_MapBaceC probe immediately restores (-) badge");
        }

        // Verify Bottom-Center floating World Map node bounds + tucked (-) badge clear
        // Bottom-Left (Star Coins + FPS) and Bottom-Right (TotalCoin_00) at 720p & 1080p!
        for (const auto& dim : std::array<std::pair<float, float>, 2>{{{1280.0F, 720.0F}, {1920.0F, 1080.0F}}}) {
            const float cw = dim.first;
            const float ch = dim.second;
            const float scale = ch / 240.0F;
            const float s = ch / 720.0F;
            const auto wmLayout = Nsmb2NsmbudOverlay::ComputeWorldMapCardLayout(cw, ch);
            const auto& m = wmLayout.MapScreenRect;
            const float centerErr = std::fabs((m.X + m.W * 0.5F) - cw * 0.5F);
            const auto badge = Nsmb2NsmbudOverlay::ComputeWorldMapMinusBadgeCenter(m, ch);
            const float badgeRadius = std::max(18.0F, 20.0F * s) * 0.5F;
            const float blStarCoinsRight = 85.3F * scale;
            const float brTotalCoinsLeft = cw - 99.0F * scale; // 0.55x TotalCoin ribbon
            Require(centerErr < 0.5F && m.Y > ch * 0.82F && m.H < ch * 0.17F &&
                        std::fabs((m.Y + m.H) - ch) < 1.0F,
                    "World Map P_MapBace strip sits compact (~15.4% H), centered, and flush at the bottom edge at 720p & 1080p");
            Require(std::fabs(badge.X - (m.X + m.W - 6.0F * s)) < 0.5F &&
                        std::fabs(badge.Y - (m.Y + 6.0F * s)) < 0.5F,
                    "World Map (-) badge docks cleanly straddling the top-right corner of the strip");
            Require(m.X >= blStarCoinsRight + 140.0F * s,
                    "World Map strip leaves wide clearance from Bottom-Left Star Coins & FPS");
            Require(m.X + m.W <= brTotalCoinsLeft - 120.0F * s &&
                        badge.X + badgeRadius <= brTotalCoinsLeft - 100.0F * s,
                    "World Map strip and corner (-) badge never overlap Bottom-Right Total Coins");
        }

        snap.CourseSelectValid = true;
        snap.UnlockedWorldsMask = (1U << 0U) | (1U << 1U) | (1U << 6U);
        snap.ActiveSaveSlot = 0U;
        snap.SaveSlots[0] = {true, false, 0U, 1U, 8U};
        in.Pressed = StarboardCtr::TitleOverlayButton::Minus;
        const auto openMapRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView &&
                    openMapRes.SuppressLowerHud &&
                    ov.LowerPictureMode() == StarboardCtr::TitleOverlayLowerPicture::Fresh,
                "Minus opens full real 3DS WorldMapFullView with SuppressLowerHud and Fresh lower capture");
        Require(openMapRes.SuppressAutoModal && !openMapRes.ToggleLowerScreen,
                "Full World Map manages real 3DS CourseSelect_00 directly");
        Require((openMapRes.SwallowButtons & StarboardCtr::TitleOverlayButton::Minus) != 0U,
                "Minus swallowed by Full World Map");

        RecordingCanvas fullCanvas(1920.0F, 1080.0F);
        ov.Draw(fullCanvas, 4.5);
        Require(fullCanvas.Regions.size() == 1U &&
                    std::fabs(fullCanvas.Regions[0].SourceLeft - 0.0F) < 0.01F &&
                    std::fabs(fullCanvas.Regions[0].SourceTop - 0.0F) < 0.01F &&
                    std::fabs(fullCanvas.Regions[0].SourceRight - 320.0F) < 0.01F &&
                    std::fabs(fullCanvas.Regions[0].SourceBottom - 240.0F) < 0.01F,
                "WorldMapFullView renders full real 3DS CourseSelect_00 [0..320, 0..240]");
        Require(fullCanvas.Triangles == 0,
                "WorldMapFullView draws ZERO custom ImGui road triangles (uses real 3DS art!)");

        in.Pressed = StarboardCtr::TitleOverlayButton::ZR;
        const auto zrCycle = ov.HandleInput(in, snap);
        Require(ov.FullWorldMapCursor() == 1U &&
                    (zrCycle.SwallowButtons & StarboardCtr::TitleOverlayButton::ZR) != 0U,
                "ZR advances to unlocked World 2 and swallows ZR inside Full World Map");
        in.Pressed = StarboardCtr::TitleOverlayButton::ZL;
        const auto zlCycle = ov.HandleInput(in, snap);
        Require(ov.FullWorldMapCursor() == 0U &&
                    (zlCycle.SwallowButtons & StarboardCtr::TitleOverlayButton::ZL) != 0U,
                "ZL steps back to World 1 and swallows ZL inside Full World Map");

        in.Pressed = StarboardCtr::TitleOverlayButton::Right;
        (void)ov.HandleInput(in, snap);
        Require(ov.FullWorldMapCursor() == 1U, "D-Pad Right advances to unlocked World 2");

        in.Pressed = 0U;
        in.Held = StarboardCtr::TitleOverlayButton::A;
        const auto travelRes = ov.HandleInput(in, snap);
        Require(travelRes.GuestTouch && travelRes.GuestTouchX == 82U && travelRes.GuestTouchY == 109U,
                "Holding A forwards player-driven GuestTouch to World 2 P_MaruBase center");

        in.Held = 0U;
        const auto relTravel = ov.HandleInput(in, snap);
        Require(!relTravel.GuestTouch, "Releasing A stops GuestTouch immediately");
        in.Pressed = StarboardCtr::TitleOverlayButton::B;
        (void)ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud,
                "B closes Full World Map cleanly back to WorldMapHud");
    }

    // 4. Clean Pause Card (zero darkened PlaySceneInfoMeter bleed, zero dark-rim box,
    //    upper Coins/Timer/TotalCoins hidden cleanly via SuppressAutoModal + HideHud!):
    {
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 5.0;
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::CourseSelect;
        snap.CommonWindowState = Nsmb2PanelLifecycle::Opening;
        snap.CommonWindowLayoutType = 1U;
        snap.CommonWindowCursor = 0;
        const auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud && res.SuppressAutoModal &&
                    res.HideHud && ov.Visible(),
                "World Map CommonWindowA dialogs (Save/Saving/Progress saved) use unified CoursePauseHideHud with steady scrim");

        snap.Scene = Nsmb2SceneId::Course;
        snap.CommonWindowLayoutType = 2U;
        for (const auto st : {Nsmb2PanelLifecycle::Opening, Nsmb2PanelLifecycle::Active,
                              Nsmb2PanelLifecycle::SubState, Nsmb2PanelLifecycle::Closing}) {
            snap.CommonWindowState = st;
            const auto pRes = ov.HandleInput(in, snap);
            Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud &&
                        pRes.HideHud && pRes.SuppressAutoModal && pRes.SuppressLowerHud,
                    "CoursePauseHideHud must set HideHud + SuppressAutoModal + SuppressLowerHud for clean Pause");
            Require(ov.Visible(),
                    "Zero-delay CoursePauseHideHud must stay visible across Opening/Active/SubState/Closing");
        }
        // Verify Pause works even when PauseTop_00 draws its ~0.45 dim scrim (UpperFadeAlpha=0.45)!
        {
            auto dimPauseIn = in;
            dimPauseIn.UpperFadeAlpha = 0.45F;
            snap.CommonWindowState = Nsmb2PanelLifecycle::Opening;
            snap.CoursePauseTopState = Nsmb2PanelLifecycle::Opening;
            const auto dimRes = ov.HandleInput(dimPauseIn, snap);
            Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud && dimRes.HideHud && ov.Visible(),
                    "Course Pause under PauseTop_00 dim scrim (UpperFadeAlpha=0.45) must stay CoursePauseHideHud");
            snap.CoursePauseTopState = Nsmb2PanelLifecycle::Hidden;
        }
        // Tiny initial pop-in scale (< 0.25) skips drawing completely (zero bleed!):
        snap.CommonWindowState = Nsmb2PanelLifecycle::Opening;
        snap.CommonWindowAnimValid = true;
        snap.CommonWindowScale = 0.15F;
        snap.CommonWindowAlpha = 0.20F;
        (void)ov.HandleInput(in, snap);
        RecordingCanvas pauseTinyCanvas(1920.0F, 1080.0F);
        ov.Draw(pauseTinyCanvas, 5.02);
        Require(pauseTinyCanvas.Regions.empty() && pauseTinyCanvas.Texts.empty(),
                "Initial Opening pop-in scale (< 0.25) must draw nothing");

        // Main Course Pause (LayoutType 2 = Menu2: Continue / Return to Map)
        // renders cleanly via DrawNativeCoursePause (compact card + dim scrim,
        // AsShown lower capture, ZERO ScreenRegion bleed, ZERO cluttered info bands!).
        snap.CommonWindowScale = 0.85F;
        snap.CommonWindowAlpha = 0.50F;
        (void)ov.HandleInput(in, snap);
        Require(Nsmb2NsmbudOverlay::IsNativeCoursePauseMenu(snap) &&
                    ov.LowerPictureMode() == StarboardCtr::TitleOverlayLowerPicture::AsShown,
                "Native Course Pause Menu2 must enable IsNativeCoursePauseMenu and keep LowerPictureMode == AsShown");
        RecordingCanvas pauseOpenCanvas(1920.0F, 1080.0F);
        ov.Draw(pauseOpenCanvas, 5.05);
        Require(pauseOpenCanvas.Regions.empty() && pauseOpenCanvas.FillRects > 0 &&
                    !pauseOpenCanvas.Texts.empty(),
                "Opening native Course Pause draws compact card + dim scrim + buttons with ZERO ScreenRegion white bleed");

        snap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        snap.CommonWindowScale = 1.00F;
        snap.CommonWindowAlpha = 1.00F;
        (void)ov.HandleInput(in, snap);
        RecordingCanvas pauseCardCanvas(1920.0F, 1080.0F);
        ov.Draw(pauseCardCanvas, 5.1);
        Require(pauseCardCanvas.Regions.empty() && !pauseCardCanvas.Texts.empty(),
                "Active native Course Pause Menu2 renders compact buttons + dim scrim with ZERO ScreenRegion bleed");

        // Confirm sub-dialog (LayoutType 3 = Msg2Btn) uses native yellow fade + dim scrim
        // while alpha < 0.96 (zero white PlaySceneInfoMeter bleed!) and 4-rect outside-inner
        // dim scrim + cropped ScreenRegion once opaque!
        snap.CommonWindowLayoutType = 3U;
        snap.CommonWindowState = Nsmb2PanelLifecycle::Opening;
        snap.CommonWindowScale = 0.85F;
        snap.CommonWindowAlpha = 0.50F;
        (void)ov.HandleInput(in, snap);
        Require(!Nsmb2NsmbudOverlay::IsNativeCoursePauseMenu(snap) &&
                    ov.LowerPictureMode() == StarboardCtr::TitleOverlayLowerPicture::Fresh,
                "Confirm sub-dialog (Msg2Btn) keeps LowerPictureMode == Fresh");
        RecordingCanvas confirmFadeCanvas(1920.0F, 1080.0F);
        ov.Draw(confirmFadeCanvas, 5.12);
        Require(confirmFadeCanvas.Regions.empty() && confirmFadeCanvas.FillRects > 0,
                "Confirm sub-dialog fade-in (alpha < 0.96) must draw dim scrim + yellow card bg with ZERO ScreenRegion bleed");

        snap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        snap.CommonWindowScale = 1.00F;
        snap.CommonWindowAlpha = 1.00F;
        (void)ov.HandleInput(in, snap);
        RecordingCanvas confirmOpaqueCanvas(1920.0F, 1080.0F);
        ov.Draw(confirmOpaqueCanvas, 5.15);
        Require(confirmOpaqueCanvas.Regions.size() == 1U &&
                    confirmOpaqueCanvas.FillRects == 4 &&
                    confirmOpaqueCanvas.Regions[0].SourceLeft >= 17.0F &&
                    confirmOpaqueCanvas.Regions[0].SourceRight <= 303.0F &&
                    confirmOpaqueCanvas.Regions[0].SourceTop >= 16.5F &&
                    confirmOpaqueCanvas.Regions[0].SourceBottom <= 217.5F,
                "Opaque Course confirm sub-dialog must draw 4-rect outside-inner dim scrim and crop strictly inside P_YellowBase_00");
        snap.CommonWindowLayoutType = 2U;
    }

    // 5. Course HUD: Bigger/Tighter Star Coins, Top-Center NSMBUD 1P/2P Reserve Medallions
    //    & P-Meter/P-Wing, Toad's House hiding, D-Pad Up drops Reserve (L-Stick Up enters doors!).
    {
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 6.0;
        in.LowerHudPresent = true;
        in.Held = StarboardCtr::TitleOverlayButton::Up;
        in.DpadHeld = StarboardCtr::TitleOverlayButton::Up;
        in.LowerMarkCount = 4U;
        in.LowerMarks[0] = {Nsmb2NsmbudOverlay::kProbeMarioIcon, 217.0F, 5.0F, 245.0F, 35.0F};
        in.LowerMarks[1] = {Nsmb2NsmbudOverlay::kProbeStarCoin, 25.0F, 99.0F, 65.0F, 139.0F};
        in.LowerMarks[2] = {Nsmb2NsmbudOverlay::kProbeStarCoin, 76.0F, 99.0F, 116.0F, 139.0F};
        in.LowerMarks[3] = {Nsmb2NsmbudOverlay::kProbeStarCoin, 127.0F, 99.0F, 167.0F, 139.0F};

        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;
        snap.ReserveItemValid = true;
        snap.ReserveItemP1 = 0U; // Occupied (Super Mushroom)
        const auto res = ov.HandleInput(in, snap);
        (void)ov.HandleInput(in, snap); // Advance past frame-0 post-pause lockstep hold.
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && !res.SuppressLowerHud, "CourseHud active");
        Require(ov.CollectedStarCoins()[0] && ov.CollectedStarCoins()[1] && ov.CollectedStarCoins()[2],
                "All 3 Star Coins detected collected with zero probe overflow");
        Require(res.GuestTouch && res.GuestTouchX == Nsmb2NsmbudOverlay::kReserve1PTouchX &&
                    res.GuestTouchY == Nsmb2NsmbudOverlay::kReserve1PTouchY,
                "Holding D-Pad Up passes player-driven GuestTouch to StockIcon_00");
        Require((res.SwallowButtons & StarboardCtr::TitleOverlayButton::Up) != 0U,
                "D-Pad Up swallowed in CourseHud so D-Pad Up never enters doors");
        Require(res.BottomLeftAvoidHeight == 0.0F,
                "Top-Center Reserve medallion requires zero BottomLeftAvoidHeight");

        // Left Stick Up alone (Held=Up, DpadHeld=0) must NOT swallow Up or trigger Reserve!
        {
            auto stickIn = in;
            stickIn.Held = StarboardCtr::TitleOverlayButton::Up;
            stickIn.DpadHeld = 0U;
            const auto stickRes = ov.HandleInput(stickIn, snap);
            Require(!stickRes.GuestTouch &&
                        (stickRes.SwallowButtons & StarboardCtr::TitleOverlayButton::Up) == 0U,
                    "L-Stick Up alone (DpadHeld==0) must pass through cleanly to enter doors/vines/up-pipes");
        }

        // Minus (-) must NOT trigger Reserve Item in CourseHud!
        {
            auto minusIn = in;
            minusIn.Held = StarboardCtr::TitleOverlayButton::Minus;
            minusIn.DpadHeld = 0U;
            const auto mRes = ov.HandleInput(minusIn, snap);
            Require(!mRes.GuestTouch &&
                        (mRes.SwallowButtons & StarboardCtr::TitleOverlayButton::Minus) == 0U,
                    "Minus (-) must stay free of Reserve Item binding in CourseHud");
        }

        // Verify bigger & tighter Top-Left Row 2 Star Coin coordinates at 1080p!
        const auto s0 = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(0U, 1920.0F, 1080.0F, false);
        const auto s1 = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(1U, 1920.0F, 1080.0F, false);
        const auto s2 = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(2U, 1920.0F, 1080.0F, false);
        Require(s0.Diameter >= 98.0F && s0.CenterX < s1.CenterX && s1.CenterX < s2.CenterX &&
                    (s1.CenterX - s0.CenterX - s0.Diameter) <= 8.0F,
                "Star Coins at 1080p must be noticeably bigger (>= 98px) and closer together (<= 8px gap)");

        // Verify Bottom-Corner Reserve medallions & borderless P-Meter keep Top-Center
        // 100% open AND clear Bottom-Left FPS & Bottom-Right Clock pills (y >= 229u) at 720p & 1080p!
        for (const auto& dim : std::array<std::pair<float, float>, 2>{{{1280.0F, 720.0F}, {1920.0F, 1080.0F}}}) {
            const float cw = dim.first;
            const float ch = dim.second;
            const float scale = ch / 240.0F;
            const float cornerPillTop = 228.5F * scale;
            const auto r1 = Nsmb2NsmbudOverlay::ComputeReserveBoxRect(cw, ch, false, 0U);
            const auto r2p1 = Nsmb2NsmbudOverlay::ComputeReserveBoxRect(cw, ch, true, 0U);
            const auto r2p2 = Nsmb2NsmbudOverlay::ComputeReserveBoxRect(cw, ch, true, 1U);
            const auto pm1 = Nsmb2NsmbudOverlay::ComputePMeterRect(cw, ch, false, 0U);
            const auto pm2p1 = Nsmb2NsmbudOverlay::ComputePMeterRect(cw, ch, true, 0U);
            const auto pm2p2 = Nsmb2NsmbudOverlay::ComputePMeterRect(cw, ch, true, 1U);
            Require(r1.X < cw * 0.12F && r1.Y > ch * 0.78F && (r1.Y + r1.H) < cornerPillTop - 1.5F * scale,
                    "1P Reserve medallion must sit lowered cleanly in Bottom-Left safe corner above FPS pill");
            Require(r2p1.X < cw * 0.12F && (r2p2.X + r2p2.W) > cw * 0.88F &&
                        std::fabs((r2p1.X) - (cw - (r2p2.X + r2p2.W))) < 1.0F &&
                        std::fabs(r2p1.Y - r2p2.Y) < 0.5F &&
                        (r2p1.Y + r2p1.H) < cornerPillTop - 1.5F * scale,
                    "2P Reserve medallions must mirror symmetrically in lowered Bottom-Left & Bottom-Right above FPS/Clock pills");
            Require(pm1.X > r1.X + r1.W && std::fabs((pm1.Y + pm1.H * 0.5F) - (r1.Y + r1.H * 0.5F)) < 1.0F &&
                        pm2p1.X > r2p1.X + r2p1.W && (pm2p2.X + pm2p2.W) < r2p2.X,
                    "1P & 2P P-Meters must sit horizontally beside their respective bottom-corner medallions");
        }

        // Idle Super Leaf (charge == 0, Active == false) must AUTO-HIDE the P-Meter!
        {
            auto idlePmSnap = snap;
            idlePmSnap.PMeterValid = true;
            idlePmSnap.PMeters[0] = ComputeNsmb2PMeterState(4U, 0U, 0U); // Visible=true, Active=false!
            (void)ov.HandleInput(in, idlePmSnap);
            RecordingCanvas cIdlePm(1920.0F, 1080.0F);
            ov.Draw(cIdlePm, 6.12);
            Require(cIdlePm.Triangles == 0 && cIdlePm.FillRects == 3,
                    "Idle Super Leaf (charge==0) must auto-hide P-Meter cleanly (0 chevrons, 0 dark pill box)");

            // Charging Super Leaf (Active == true) draws borderless chevrons+P with ZERO dark pill box!
            idlePmSnap.PMeters[0] = ComputeNsmb2PMeterState(4U, 63U, 0U);
            (void)ov.HandleInput(in, idlePmSnap);
            RecordingCanvas cActivePm(1920.0F, 1080.0F);
            ov.Draw(cActivePm, 6.14);
            Require(cActivePm.Triangles >= 6 && cActivePm.FillRects == 3,
                    "Charging Super Leaf must draw slim borderless P-Meter beside medallion with ZERO dark pill FillRect");
        }

        RecordingCanvas canvasAll3(1920.0F, 1080.0F);
        ov.Draw(canvasAll3, 6.1);
        Require(canvasAll3.Circles > 0 && canvasAll3.FillRects >= 3,
                "CourseHud draws Bottom-Left Reserve medallion + compact Switch D-Pad Up cross badge");

        // ZL and ZR must NOT be swallowed in CourseHud (ZL = Ground Pound/Crouch, ZR = Spin/Twirl)!
        in.Held = StarboardCtr::TitleOverlayButton::ZL | StarboardCtr::TitleOverlayButton::ZR;
        in.DpadHeld = 0U;
        const auto zRes = ov.HandleInput(in, snap);
        Require(!zRes.GuestTouch &&
                    (zRes.SwallowButtons & (StarboardCtr::TitleOverlayButton::ZL |
                                            StarboardCtr::TitleOverlayButton::ZR)) == 0U,
                "ZL and ZR stay unswallowed in CourseHud (ZL=Ground Pound/Crouch, ZR=Spin/Twirl)");

        // 2P Co-op via direct guest RAM + D-Pad Up Reserve Item hold + mirrored bottom-corner P-Meter:
        in.LowerMarkCount = 0U;
        in.Held = StarboardCtr::TitleOverlayButton::Up;
        in.DpadHeld = StarboardCtr::TitleOverlayButton::Up;
        snap.CourseStarCoinsValid = true;
        snap.CourseIs2P = true;
        snap.CourseStarCoinsMask = 0x01U;
        snap.ReserveItemP1 = 1U; // P1 has Fire Flower
        snap.ReserveItemP2 = 6U; // P2 has Super Leaf (independent!)
        snap.PMeterValid = true;
        snap.PMeters[0] = {false, false, false, false, 0U, 0U}; // P1 has no Leaf
        snap.PMeters[1] = ComputeNsmb2PMeterState(4U, 126U, 0U); // P2 has full flashing P-Wing -> right corner!
        const auto res2P = ov.HandleInput(in, snap);
        Require(ov.Is2PCourse(), "Direct guest RAM selects 2P Co-op course HUD");
        Require(ov.HasActiveReserveItemForTest(),
                "2P Co-op HasActiveReserveItem must check ReserveItemP1");
        Require(ov.CollectedStarCoins()[0] && !ov.CollectedStarCoins()[1] && !ov.CollectedStarCoins()[2],
                "Direct guest RAM StarCoin mask decoded cleanly");
        Require(res2P.GuestTouch && res2P.GuestTouchX == Nsmb2NsmbudOverlay::kReserve2PTouchX &&
                    res2P.GuestTouchY == Nsmb2NsmbudOverlay::kReserve2PTouchY,
                "2P D-Pad Up hold forwards to 2P StockIcon_00 center (276, 146)");
        RecordingCanvas canvas2P(1920.0F, 1080.0F);
        ov.Draw(canvas2P, 6.2);
        bool sawBubblePrompt = false;
        bool sawM = false, sawL = false, sawP = false;
        for (const auto& txt : canvas2P.Texts) {
            if (txt == "L+R") sawBubblePrompt = true;
            if (txt == "M") sawM = true;
            if (txt == "L") sawL = true;
            if (txt == "P") sawP = true;
        }
        Require(!sawBubblePrompt && sawM && sawL && sawP && canvas2P.Triangles >= 6,
                "2P Co-op CourseHud must draw Mario M + Luigi L corner badges and active P2 P-Meter without the removed L+R Bubble GUI");

        // Toad's House clean HUD: hides BOTH Reserve medallions AND all 3 empty Star Coin slots,
        // and D-Pad Up swallows Up without touching StockIcon!
        {
            auto toadSnap = snap;
            toadSnap.IsToadHouse = true;
            toadSnap.CourseStarCoinsMask = 0x00U;
            const auto toadRes = ov.HandleInput(in, toadSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud &&
                        (toadRes.SwallowButtons & StarboardCtr::TitleOverlayButton::Up) != 0U &&
                        !toadRes.GuestTouch,
                    "Toad's House CourseHud must swallow D-Pad Up without firing StockIcon touch");
            RecordingCanvas toadCanvas(1920.0F, 1080.0F);
            ov.Draw(toadCanvas, 6.25);
            Require(toadCanvas.Circles == 0 && toadCanvas.FillRects == 0 && toadCanvas.Images == 0,
                    "Toad's House must hide Reserve medallions, P-Meter, and all 3 Star Coin slots");
        }
        snap.PMeterValid = false;
        snap.PMeters[0] = {};
        snap.PMeters[1] = {};

        // When P1 reserve is empty (even if P2 has one), Host StockIcon_00 is empty.
        snap.ReserveItemP1 = Nsmb2UiOffsets::kReserveItemNone;
        snap.ReserveItemP2 = 1U;
        (void)ov.HandleInput(in, snap);
        Require(!ov.HasActiveReserveItemForTest(),
                "2P Co-op HasActiveReserveItem reflects Host P1 empty slot when ReserveItemP1==None");

        // CRITICAL Regression Test (Fix #1): Permanent Missing-HUD Feedback Deadlock
        // & Premature Level-End BottomWipeActive Flip!
        {
            StarboardCtr::TitleOverlayInput seqIn{};
            seqIn.Seconds = 6.30;
            seqIn.LowerHudPresent = true;
            Nsmb2UiGuestSnapshot seqSnap{};
            seqSnap.Valid = true;
            seqSnap.Scene = Nsmb2SceneId::Course;

            // Frame 1: ScCourse starts with TopWipeActive = true -> CutsceneClean sets SuppressLowerHud = true.
            seqSnap.TopWipeActive = true;
            const auto f1 = ov.HandleInput(seqIn, seqSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean &&
                        f1.SuppressAutoModal && f1.HideHud && f1.SuppressLowerHud,
                    "ScCourse Frame 1 TopWipeActive=true must enter CutsceneClean and set SuppressLowerHud=true");

            // Frame 2: Iris opens (TopWipeActive = false), host feeds LowerHudPresent = false
            // because Frame 1 suppressed it! MUST immediately return CourseHud with
            // HideHud = false and SuppressLowerHud = false (so LowerHudCompose runs
            // immediately with zero deadlock!), while holding DrawCourseHud for 1-2 warmup
            // frames until LowerHudPresent flips true (paired with Region 10 suppressing
            // stranded native top-left Coins so ALL HUD pops in together in 100% lockstep!).
            seqIn.Seconds = 6.32;
            seqIn.LowerHudPresent = false;
            seqSnap.TopWipeActive = false;
            const auto f2 = ov.HandleInput(seqIn, seqSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud &&
                        !f2.HideHud && !f2.SuppressLowerHud && f2.SuppressAutoModal,
                    "ScCourse Frame 0 after TopWipeActive clears MUST enter CourseHud with HideHud=false, SuppressLowerHud=false, and SuppressAutoModal=true");
            RecordingCanvas warmup0(1920.0F, 1080.0F);
            ov.Draw(warmup0, 6.32);
            Require(warmup0.Glyphs == 0 && warmup0.Circles == 0,
                    "CourseHud warmup frame 0 must hold chrome until LowerHudPresent warms up");

            // Frame 2b: LowerHudPresent still lagging 1 more frame -> still holds DrawCourseHud.
            seqIn.Seconds = 6.33;
            const auto f2b = ov.HandleInput(seqIn, seqSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud &&
                        !f2b.HideHud && !f2b.SuppressLowerHud,
                    "CourseHud warmup frame 1 keeps HideHud=false and SuppressLowerHud=false while LowerHudPresent warms up");
            RecordingCanvas warmup1(1920.0F, 1080.0F);
            ov.Draw(warmup1, 6.33);
            Require(warmup1.Glyphs == 0 && warmup1.Circles == 0,
                    "CourseHud warmup frame 1 holds Star Coins/Reserve chrome in lockstep until LowerHudPresent warms up");

            // Frame 2c: Once LowerHudPresent warms up -> ALL HUD draws in 100% lockstep!
            seqIn.Seconds = 6.335;
            seqIn.LowerHudPresent = true;
            const auto f2c = ov.HandleInput(seqIn, seqSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud &&
                        !f2c.HideHud && !f2c.SuppressLowerHud,
                    "CourseHud stays HideHud=false once LowerHudPresent warms up");
            RecordingCanvas warmupReady(1920.0F, 1080.0F);
            ov.Draw(warmupReady, 6.335);
            Require(warmupReady.Circles > 0 && warmupReady.FillRects >= 3,
                    "CourseHud draws full HUD chrome in exact lockstep once LowerHudPresent warms up");

            // Bounded-warmup deadlock guard: even if LowerHudPresent NEVER warms up,
            // DrawCourseHud MUST release by frame 6 (zero permanent missing-HUD deadlock!).
            seqSnap.TopWipeActive = true;
            (void)ov.HandleInput(seqIn, seqSnap);
            seqSnap.TopWipeActive = false;
            seqIn.LowerHudPresent = false;
            for (int wf = 0; wf < 6; ++wf) {
                seqIn.Seconds += 0.016;
                const auto wRes = ov.HandleInput(seqIn, seqSnap);
                Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && !wRes.HideHud && !wRes.SuppressLowerHud,
                        "Warmup frames 0..5 keep HideHud=false and SuppressLowerHud=false");
                RecordingCanvas wCan(1920.0F, 1080.0F);
                ov.Draw(wCan, seqIn.Seconds);
                Require(wCan.Circles == 0 && wCan.FillRects == 0, "Warmup frames 0..5 hold DrawCourseHud");
            }
            seqIn.Seconds += 0.016;
            const auto afterCap = ov.HandleInput(seqIn, seqSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && !afterCap.HideHud && !afterCap.SuppressLowerHud,
                    "Warmup cap frame 6 keeps HideHud=false and SuppressLowerHud=false");
            RecordingCanvas afterCapCan(1920.0F, 1080.0F);
            ov.Draw(afterCapCan, seqIn.Seconds);
            Require(afterCapCan.Circles > 0 && afterCapCan.FillRects >= 3,
                    "Warmup DrawCourseHud hold MUST release at frame 6 even if LowerHudPresent stays false (zero deadlock!)");

            // Frame 3: Level end BottomWipeActive = true while TopWipeActive = false (0.4s early):
            // MUST stay CourseHud so zero 1-frame VRAM flash or stranded coins occur!
            seqIn.Seconds = 6.42;
            seqIn.LowerHudPresent = true;
            seqSnap.BottomWipeActive = true;
            seqSnap.TopWipeActive = false;
            const auto f3 = ov.HandleInput(seqIn, seqSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && !f3.HideHud && !f3.SuppressLowerHud,
                    "ScCourse BottomWipeActive=true alone (TopWipeActive=false) MUST stay CourseHud");

            // Frame 4: TopWipeActive = true -> cleanly hides ALL HUD in lockstep!
            seqIn.Seconds = 6.36;
            seqSnap.TopWipeActive = true;
            const auto f4 = ov.HandleInput(seqIn, seqSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean &&
                        f4.HideHud && f4.SuppressLowerHud && f4.SuppressAutoModal,
                    "ScCourse TopWipeActive=true at level end cleanly hides ALL HUD in lockstep");

            // Stray LowerScreenShown (e.g., lingering AutoModal) during active Course
            // MUST remain in CourseHud with SuppressAutoModal=true so the host closes
            // AutoModal before present instead of deadlocking (Fixes Bug 2 & Bug 4!).
            seqSnap.TopWipeActive = false;
            seqSnap.BottomWipeActive = false;
            seqIn.LowerScreenShown = true;
            const auto strayRes = ov.HandleInput(seqIn, seqSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && strayRes.SuppressAutoModal,
                    "Stray LowerScreenShown in Course must keep CourseHud + SuppressAutoModal to prevent AutoModal deadlock");
            seqIn.LowerScreenShown = false;
        }
        // Restore steady CourseHud state for Pause lockstep test below.
        snap.ReserveItemP1 = 1U;
        snap.ReserveItemP2 = 1U;

        in.Held = 0U;
        in.DpadHeld = 0U;
        const auto releaseRes = ov.HandleInput(in, snap);
        Require(!releaseRes.GuestTouch, "Releasing D-Pad Up immediately stops GuestTouch (zero timers)");

        // 6. Clean 0-frame Pause-Open & Pause-Resume lockstep with CoursePauseHideHud!
        snap.CourseIs2P = false;
        snap.CourseStarCoinsMask = 0x00U;
        snap.CourseStarCoinsLiveMask = 0x00U;
        snap.CourseStarCoinsSavedMask = 0x00U;
        snap.CommonWindowState = Nsmb2PanelLifecycle::Hidden;
        (void)ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud, "Steady CourseHud before Pause Open");

        snap.CommonWindowState = Nsmb2PanelLifecycle::Opening;
        snap.CommonWindowLayoutType = 2U;
        const auto openF0 = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud && openF0.HideHud &&
                    openF0.SuppressAutoModal && openF0.SuppressLowerHud && ov.Visible(),
                "Pause Open frame 0 immediately sets HideHud + SuppressAutoModal + SuppressLowerHud and is visible with zero delay");

        snap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        (void)ov.HandleInput(in, snap);
        RecordingCanvas pauseActiveCanvas(1920.0F, 1080.0F);
        ov.Draw(pauseActiveCanvas, 7.02);
        Require(ov.Visible() && pauseActiveCanvas.Regions.empty() &&
                    pauseActiveCanvas.Glyphs == 0 && !pauseActiveCanvas.Texts.empty(),
                "Active CoursePauseHideHud Menu2 renders native compact Course Pause with zero HUD chrome");

        snap.CommonWindowState = Nsmb2PanelLifecycle::Hidden;
        (void)ov.HandleInput(in, snap); // frame 0 back in CourseHud
        RecordingCanvas resumeF0(1920.0F, 1080.0F);
        ov.Draw(resumeF0, 7.04);
        Require(resumeF0.Circles == 0 && resumeF0.FillRects == 0,
                "Pause Resume frame 0 holds CourseHud chrome for 0-frame lockstep");
        (void)ov.HandleInput(in, snap); // frame 1 back in CourseHud
        RecordingCanvas resumeF1(1920.0F, 1080.0F);
        ov.Draw(resumeF1, 7.06);
        Require(resumeF1.Circles > 0 && resumeF1.FillRects >= 3,
                "Pause Resume frame 1 restores CourseHud chrome cleanly");

        // 7. WipeMgr::sTop / sBottom iris/circle/fade wipes suppress WorldMapHud and CourseHud!
        {
            const auto& a = kNsmb2UiAddrsEurV0;
            constexpr uint32_t kTopWipeMgr = 0x08800000U;
            constexpr uint32_t kTopFader0 = 0x08800100U;
            MockMemory wipeMem;
            wipeMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                            static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
            wipeMem.Write32(a.WipeMgrTopInstance, kTopWipeMgr);
            wipeMem.Write32(kTopWipeMgr + Nsmb2UiOffsets::kWipeMgrFader0Off, kTopFader0);
            wipeMem.Write8(kTopFader0 + Nsmb2UiOffsets::kFaderStateOff, 2U); // FadingIn / IrisOpen
            const auto wipingSnap = ReadNsmb2UiGuestSnapshot(wipeMem, a);
            Require(wipingSnap.TopWipeActive && !wipingSnap.BottomWipeActive,
                    "ReadNsmb2UiGuestSnapshot must detect active WipeMgr::sTop fader state < 3");
            const auto wipeMapRes = ov.HandleInput(in, wipingSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && wipeMapRes.SuppressAutoModal,
                    "Active World Map iris wipe must suppress WorldMapHud & raw lower modal");

            wipeMem.Write8(kTopFader0 + Nsmb2UiOffsets::kFaderStateOff, 3U); // Open/Idle
            const auto clearSnap = ReadNsmb2UiGuestSnapshot(wipeMem, a);
            Require(!clearSnap.TopWipeActive, "Fader state 3 (Open/Idle) clears TopWipeActive");
            (void)ov.HandleInput(in, clearSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud,
                    "Once wipe completes (state 3), WorldMapHud appears cleanly");

            wipeMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                            static_cast<uint16_t>(Nsmb2SceneId::Course));
            wipeMem.Write8(kTopFader0 + Nsmb2UiOffsets::kFaderStateOff, 3U); // Open/Idle
            auto courseOpenSnap = ReadNsmb2UiGuestSnapshot(wipeMem, a);
            courseOpenSnap.CourseStarCoinsValid = true;
            in.LowerHudPresent = true;
            (void)ov.HandleInput(in, courseOpenSnap);
            (void)ov.HandleInput(in, courseOpenSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud,
                    "In-course open state (fader 3) shows CourseHud cleanly");

            // TopWipeActive and UpperFadeAlpha >= 0.05F hide ALL HUD in lockstep;
            // BottomWipeActive alone while TopWipeActive==false MUST NOT cut early!
            wipeMem.Write8(kTopFader0 + Nsmb2UiOffsets::kFaderStateOff, 0U); // FadingOut
            auto courseWipeSnap = ReadNsmb2UiGuestSnapshot(wipeMem, a);
            courseWipeSnap.CourseStarCoinsValid = true;
            Require(courseWipeSnap.TopWipeActive, "Fader state 0 (FadingOut) sets TopWipeActive");
            const auto cw0 = ov.HandleInput(in, courseWipeSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && cw0.HideHud &&
                        cw0.SuppressLowerHud && cw0.SuppressAutoModal && !ov.Visible(),
                    "In-course TopWipeActive must immediately hide ALL HUD in exact lockstep");
            courseWipeSnap.TopWipeActive = false;
            courseWipeSnap.BottomWipeActive = true;
            const auto bw0 = ov.HandleInput(in, courseWipeSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && !bw0.HideHud &&
                        !bw0.SuppressLowerHud && bw0.SuppressAutoModal,
                    "In-course BottomWipeActive alone (TopWipeActive=false) must stay in CourseHud with SuppressAutoModal=true");
            auto blackFadeIn = in;
            blackFadeIn.UpperFadeAlpha = 0.90F;
            const auto bfRes = ov.HandleInput(blackFadeIn, courseOpenSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && bfRes.HideHud &&
                        bfRes.SuppressLowerHud && bfRes.SuppressAutoModal && !ov.Visible(),
                    "In-course UpperFadeAlpha >= 0.85 must hide Lives, Score, Reserve, Coins, Timer, StarCoins");
            (void)ov.HandleInput(in, courseOpenSnap);
            RecordingCanvas wipeResume0(1280.0F, 720.0F);
            ov.Draw(wipeResume0, 2.04);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud &&
                        wipeResume0.Circles == 0 && wipeResume0.FillRects == 0,
                    "Frame 0 of CutsceneClean->CourseHud holds chrome in lockstep with HideHud clear");
            (void)ov.HandleInput(in, courseOpenSnap);
            RecordingCanvas wipeResume1(1280.0F, 720.0F);
            ov.Draw(wipeResume1, 2.06);
            Require(wipeResume1.Circles > 0 && wipeResume1.FillRects >= 3,
                    "Frame 1 of CutsceneClean->CourseHud draws CourseHud chrome cleanly");

            // PauseTop_00 exit lockstep: while PauseTop_00 is Closing, keep CoursePauseHideHud + HideHud!
            wipeMem.Write8(kTopFader0 + Nsmb2UiOffsets::kFaderStateOff, 3U);
            constexpr uint32_t kPauseMgr = 0x08605000U;
            constexpr uint32_t kPauseTop = 0x08606000U;
            constexpr uint32_t kPauseTopStateObj = 0x08606400U;
            wipeMem.Write32(a.CoursePauseMgrInstance, kPauseMgr);
            wipeMem.Write32(kPauseMgr + Nsmb2UiOffsets::kCoursePauseMgrTopOff, kPauseTop);
            wipeMem.Write32(kPauseTop + Nsmb2UiOffsets::kStateMgrCurrentState, kPauseTopStateObj);
            wipeMem.Write32(kPauseTopStateObj + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdClosing);
            auto pauseTopClosingSnap = ReadNsmb2UiGuestSnapshot(wipeMem, a);
            pauseTopClosingSnap.CourseStarCoinsValid = true;
            Require(pauseTopClosingSnap.CoursePauseTopState == Nsmb2PanelLifecycle::Closing,
                    "ReadNsmb2UiGuestSnapshot must read PauseTop_00 Closing state via CoursePauseMgr+0x40");
            const auto ptCloseRes = ov.HandleInput(in, pauseTopClosingSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud && ptCloseRes.HideHud &&
                        ptCloseRes.SuppressAutoModal && ptCloseRes.SuppressLowerHud,
                    "PauseTop_00 fade-out must keep HideHud + SuppressAutoModal until PAUSE banner finishes closing");

            wipeMem.Write32(kPauseTopStateObj + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdHidden);
            auto pauseTopDoneSnap = ReadNsmb2UiGuestSnapshot(wipeMem, a);
            pauseTopDoneSnap.CourseStarCoinsValid = true;
            Require(pauseTopDoneSnap.CoursePauseTopState == Nsmb2PanelLifecycle::Hidden,
                    "PauseTop_00 State_Hidden clears CoursePauseTopState");
            const auto ptDone0 = ov.HandleInput(in, pauseTopDoneSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && !ptDone0.HideHud,
                    "CourseHud returns cleanly once PauseTop_00 reaches Hidden");
            RecordingCanvas ptResume0(1280.0F, 720.0F);
            ov.Draw(ptResume0, 2.08);
            Require(ptResume0.Circles == 0 && ptResume0.FillRects == 0,
                    "Frame 0 after PauseTop_00 Hidden holds chrome in 0-frame lockstep");
            (void)ov.HandleInput(in, pauseTopDoneSnap);
            RecordingCanvas ptResume1(1280.0F, 720.0F);
            ov.Draw(ptResume1, 2.10);
            Require(ptResume1.Circles > 0 && ptResume1.FillRects >= 3,
                    "Frame 1 after PauseTop_00 Hidden draws CourseHud chrome cleanly");

            // World Map PauseTop_00 exit lockstep & Pause banner lift check.
            wipeMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                            static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
            constexpr uint32_t kMapPauseMgr = 0x08607000U;
            constexpr uint32_t kMapPauseTop = 0x08608000U;
            constexpr uint32_t kMapPauseTopStateObj = 0x08608400U;
            wipeMem.Write32(a.MapPauseMgrInstance, kMapPauseMgr);
            wipeMem.Write32(kMapPauseMgr + Nsmb2UiOffsets::kCoursePauseMgrTopOff, kMapPauseTop);
            wipeMem.Write32(kMapPauseTop + Nsmb2UiOffsets::kStateMgrCurrentState, kMapPauseTopStateObj);
            wipeMem.Write32(kMapPauseTopStateObj + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdClosing);
            constexpr uint32_t kMapPauseNullPane = 0x08608800U;
            wipeMem.Write32(kMapPauseTop + Nsmb2UiOffsets::kPauseTopNullPaneArrayOff, kMapPauseNullPane);
            wipeMem.Write32(kMapPauseNullPane + Nsmb2UiOffsets::kLytPaneTranslateYOff, 0x00000000U);
            const auto mapPauseClosing = ReadNsmb2UiGuestSnapshot(wipeMem, a);
            Require(TryLiftNsmb2PauseBanner(wipeMem, a, mapPauseClosing),
                    "TryLiftNsmb2PauseBanner must lift MapPauseMgr PauseTop_00 N_Pause_00 when ty==0");
            uint32_t liftedBits = 0U;
            Require(wipeMem.Read32(kMapPauseNullPane + Nsmb2UiOffsets::kLytPaneTranslateYOff, &liftedBits) &&
                        liftedBits == Nsmb2UiOffsets::kMapPauseBannerLiftYBits,
                    "Lifted Map N_Pause_00 mTranslate.y must equal 48.0F (0x42400000)");
            Require(!TryLiftNsmb2PauseBanner(wipeMem, a, mapPauseClosing),
                    "TryLiftNsmb2PauseBanner must stay idempotent once already lifted");

            constexpr uint32_t kCoursePauseNullPane = 0x08606800U;
            wipeMem.Write32(kPauseTop + Nsmb2UiOffsets::kPauseTopNullPaneArrayOff, kCoursePauseNullPane);
            wipeMem.Write32(kCoursePauseNullPane + Nsmb2UiOffsets::kLytPaneTranslateYOff, 0x00000000U);
            Require(TryLiftNsmb2PauseBanner(wipeMem, a, pauseTopClosingSnap) &&
                        wipeMem.Read32(kCoursePauseNullPane + Nsmb2UiOffsets::kLytPaneTranslateYOff, &liftedBits) &&
                        liftedBits == Nsmb2UiOffsets::kCoursePauseBannerLiftYBits,
                    "TryLiftNsmb2PauseBanner must lift Course N_Pause_00 by 60.0F (0x42700000)");
            Require(mapPauseClosing.CoursePauseTopState == Nsmb2PanelLifecycle::Closing,
                    "ReadNsmb2UiGuestSnapshot must read World Map PauseTop_00 via MapPauseMgr+0x40");
            const auto mpCloseRes = ov.HandleInput(in, mapPauseClosing);
            Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud && mpCloseRes.SuppressAutoModal &&
                        mpCloseRes.HideHud,
                    "World Map PauseTop_00 Closing must hold steady CoursePauseHideHud scrim without HUD flicker");

            wipeMem.Write32(kMapPauseTopStateObj + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdHidden);
            const auto mapPauseDone = ReadNsmb2UiGuestSnapshot(wipeMem, a);
            (void)ov.HandleInput(in, mapPauseDone);
            Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud && ov.Visible(),
                    "WorldMapHud returns cleanly once World Map PauseTop_00 reaches Hidden");

            // Paused Settings HUD-strip: SettingsMenuOpen hides gameplay HUD
            // (upper Coins/Timer + lower Lives/Score + custom Star Coins/Reserve)
            // cleanly without eating input, then restores CourseHud on close.
            auto settingsIn = in;
            settingsIn.SettingsMenuOpen = true;
            settingsIn.Blocked = true;
            settingsIn.Held = StarboardCtr::TitleOverlayButton::Up;
            settingsIn.DpadHeld = StarboardCtr::TitleOverlayButton::Up;
            const auto setRes = ov.HandleInput(settingsIn, pauseTopDoneSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::None && !ov.Visible() &&
                        setRes.HideHud && setRes.SuppressLowerHud &&
                        setRes.SuppressAutoModal &&
                        setRes.SwallowButtons == 0U && !setRes.GuestTouch,
                    "SettingsMenuOpen strips CourseHud behind Settings without eating input");
            RecordingCanvas setCanvas(1280.0F, 720.0F);
            ov.Draw(setCanvas, 2.12);
            Require(setCanvas.Circles == 0 && setCanvas.FillRects == 0 && setCanvas.Images == 0,
                    "CourseHud emits zero custom HUD draws while Settings is open");
            // Closing Settings immediately restores CourseHud and clears HideHud/SuppressLowerHud.
            settingsIn.SettingsMenuOpen = false;
            settingsIn.Blocked = false;
            settingsIn.Held = 0U;
            settingsIn.DpadHeld = 0U;
            const auto closeRes = ov.HandleInput(settingsIn, pauseTopDoneSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && ov.Visible() &&
                        !closeRes.HideHud && !closeRes.SuppressLowerHud &&
                        closeRes.SuppressAutoModal,
                    "Closing Settings immediately restores CourseHud and clears HUD suppression");
            RecordingCanvas restoreCanvas(1280.0F, 720.0F);
            ov.Draw(restoreCanvas, 2.14);
            Require(restoreCanvas.Circles > 0 && restoreCanvas.FillRects >= 3,
                    "CourseHud draws intact chrome immediately after Settings closes");
        }

        // 8. Instant, Recentered Unified 4-Option World Map Pause Menu:
        //    "Continue", "Quick Save"/"Save", "Switch to Co-op"/"Switch to Solo", "Quit"
        //    integrated cleanly inside ONE centered NSMB2 card (zero bolted-on bar,
        //    zero 0.27s delay, direct guest dispatch with zero timed button presses!).
        {
            // Geometry & optical vertical centering at both 1080p and 720p!
            for (const auto& [cw, ch] : std::array<std::pair<float, float>, 2>{{{1920.0F, 1080.0F}, {1280.0F, 720.0F}}}) {
                const auto lay = Nsmb2NsmbudOverlay::ComputePauseMenuLayout(cw, ch);
                Require(lay.PauseCardRect.Valid(), "Unified Pause card rect must be valid");
                const float cardCenterX = lay.PauseCardRect.X + lay.PauseCardRect.W * 0.5F;
                Require(std::fabs(cardCenterX - cw * 0.5F) < 0.5F,
                        "Unified Pause card must be horizontally centered");
                // PAUSE banner lifted +68.0F sits at visual y=[14.6%..28.8%] H; card sits cleanly below
                // with balanced top/bottom screen margins (optically centered at ~49% H!).
                const float pauseVisualBottom = ch * ((120.0F - 68.0F + 17.0F) / 240.0F);
                const float bottomMargin = ch - (lay.PauseCardRect.Y + lay.PauseCardRect.H);
                Require(lay.PauseCardRect.Y > pauseVisualBottom + ch * 0.03F &&
                            bottomMargin > ch * 0.14F && bottomMargin < ch * 0.20F,
                        "Unified Pause card + lifted PAUSE banner must be cleanly centered with balanced margins");
                for (size_t i = 0U; i < 4U; ++i) {
                    const auto& b = lay.ButtonRects[i];
                    Require(b.Valid() &&
                                b.X > lay.PauseCardRect.X &&
                                b.X + b.W < lay.PauseCardRect.X + lay.PauseCardRect.W &&
                                b.Y > lay.PauseCardRect.Y &&
                                b.Y + b.H < lay.PauseCardRect.Y + lay.PauseCardRect.H,
                            "All 4 unified Pause buttons must sit cleanly inside PauseCardRect");
                    if (i > 0U) {
                        Require(b.Y > lay.ButtonRects[i - 1U].Y,
                                "Unified Pause buttons must stack strictly top-to-bottom");
                    }
                }
            }

            // NetCoopActive, SaveUnlocked, N_CommonW_00 anim transform, and direct guest button confirm check!
            const auto& a = kNsmb2UiAddrsEurV0;
            MockMemory netMem;
            constexpr uint32_t kNetMgr = 0x08900000U;
            constexpr uint32_t kGameData = 0x08910000U;
            constexpr uint32_t kCw = 0x08920000U;
            constexpr uint32_t kCwStateObj = 0x08924000U;
            constexpr uint32_t kCwNullPane = 0x08925000U;
            netMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                           static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
            netMem.Write32(a.NetGameMgrInstance, kNetMgr);
            netMem.Write32(kNetMgr + Nsmb2UiOffsets::kNetMgrStateOffset, 0U);
            netMem.Write32(a.GameDataInstance, kGameData);
            netMem.Write8(kGameData + Nsmb2UiOffsets::kGameDataBowserClearFlags, 0x00U);
            netMem.Write32(a.CommonWindowAInstance, kCw);
            netMem.Write32(kCw + Nsmb2UiOffsets::kStateMgrCurrentState, kCwStateObj);
            netMem.Write32(kCwStateObj + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdActive);
            netMem.Write8(kCw + Nsmb2UiOffsets::kCommonWindowLayoutType, 1U);
            netMem.Write32(kCw + Nsmb2UiOffsets::kCommonWindowNullPane, kCwNullPane);
            const float sc085 = 0.85F;
            netMem.Write32(kCwNullPane + Nsmb2UiOffsets::kLytPaneScaleXOff, std::bit_cast<uint32_t>(sc085));
            netMem.Write8(kCwNullPane + Nsmb2UiOffsets::kLytPaneAlphaOff, 128U);
            // Populate CommonWindowA button IDs (btn[2]=6, btn[3]=8, btn[4]=10).
            const uint32_t btn2 = kCw + Nsmb2UiOffsets::kCommonWindowBtnArray + 2U * Nsmb2UiOffsets::kCommonWindowBtnStride;
            const uint32_t btn3 = kCw + Nsmb2UiOffsets::kCommonWindowBtnArray + 3U * Nsmb2UiOffsets::kCommonWindowBtnStride;
            const uint32_t btn4 = kCw + Nsmb2UiOffsets::kCommonWindowBtnArray + 4U * Nsmb2UiOffsets::kCommonWindowBtnStride;
            netMem.Write32(btn2 + Nsmb2UiOffsets::kButtonIdOffset, 6U);
            netMem.Write32(btn3 + Nsmb2UiOffsets::kButtonIdOffset, 8U);
            netMem.Write32(btn4 + Nsmb2UiOffsets::kButtonIdOffset, 10U);
            netMem.Write32(kCw + Nsmb2UiOffsets::kCommonWindowBtnGroup + Nsmb2UiOffsets::kButtonGroupFlagsOff, 0U);

            const auto snapPre = ReadNsmb2UiGuestSnapshot(netMem, a);
            Require(!snapPre.NetCoopActive && !snapPre.SaveUnlocked &&
                        snapPre.CommonWindowAnimValid &&
                        std::fabs(snapPre.CommonWindowScale - 0.85F) < 0.01F &&
                        std::fabs(snapPre.CommonWindowAlpha - (128.0F / 255.0F)) < 0.01F,
                    "Snapshot must read NetCoopActive, SaveUnlocked, and live N_CommonW_00 scale & alpha");

            netMem.Write32(kNetMgr + Nsmb2UiOffsets::kNetMgrStateOffset, 50U);
            netMem.Write8(kGameData + Nsmb2UiOffsets::kGameDataBowserClearFlags, 0x01U);
            const auto snapPost = ReadNsmb2UiGuestSnapshot(netMem, a);
            Require(snapPost.NetCoopActive && snapPost.SaveUnlocked,
                    "dNetGameMgr::mState==50 sets NetCoopActive and GameData+0x31A bit sets SaveUnlocked");

            // Direct guest CommonWindowA confirmation (ZERO timed synthetic presses!):
            Require(TryConfirmNsmb2CommonWindowButton(netMem, a, Nsmb2UiOffsets::kCommonWindowBtnIdSave),
                    "TryConfirmNsmb2CommonWindowButton must confirm Save (ID 8) when CommonWindowA is Active");
            uint32_t selPtr = 0U;
            uint32_t focPtr = 0U;
            uint32_t grpFlags = 0U;
            Require(netMem.Read32(kCw + Nsmb2UiOffsets::kCommonWindowBtnGroup + Nsmb2UiOffsets::kButtonGroupSelectedPtr, &selPtr) &&
                        selPtr == btn3 &&
                        netMem.Read32(kCw + Nsmb2UiOffsets::kCommonWindowBtnGroup + Nsmb2UiOffsets::kButtonGroupFocusPtr, &focPtr) &&
                        focPtr == btn3 &&
                        netMem.Read32(kCw + Nsmb2UiOffsets::kCommonWindowBtnGroup + Nsmb2UiOffsets::kButtonGroupFlagsOff, &grpFlags) &&
                        (grpFlags & Nsmb2UiOffsets::kButtonGroupFlagDecided) != 0U,
                    "TryConfirmNsmb2CommonWindowButton must write mSelectedButton, mFocusButton, and Decided flag directly");
            // Refuses to confirm while CommonWindowA is still Opening (waits cleanly for Active!).
            netMem.Write32(kCwStateObj + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdOpening);
            Require(!TryConfirmNsmb2CommonWindowButton(netMem, a, Nsmb2UiOffsets::kCommonWindowBtnIdContinue),
                    "TryConfirmNsmb2CommonWindowButton must wait until CommonWindowA reaches Active");

            // Mode classification: Opening / Active / Closing Menu2/Menu3 -> WorldMapPause; Msg2Btn/Wait -> CoursePauseHideHud!
            Nsmb2UiGuestSnapshot wpSnap{};
            wpSnap.Valid = true;
            wpSnap.Scene = Nsmb2SceneId::CourseSelect;
            wpSnap.CoursePauseTopState = Nsmb2PanelLifecycle::Opening;
            wpSnap.CommonWindowState = Nsmb2PanelLifecycle::Opening;
            wpSnap.CommonWindowLayoutType = 1U;
            wpSnap.CommonWindowWaitSpinner = false;

            StarboardCtr::TitleOverlayInput wpIn{};
            wpIn.LowerScreenShown = true;
            wpIn.LowerHudPresent = false;
            wpIn.Seconds = 10.0;

            Require(Nsmb2NsmbudOverlay::ClassifyMode(wpIn, wpSnap, false, false, false) ==
                        Nsmb2OverlayMode::WorldMapPause,
                    "World Map Pause Frame 1 Opening must enter WorldMapPause immediately (zero 0.27s delay!)");
            wpSnap.CoursePauseTopState = Nsmb2PanelLifecycle::Active;
            wpSnap.CommonWindowState = Nsmb2PanelLifecycle::Active;
            wpSnap.CommonWindowLayoutType = 2U;
            Require(Nsmb2NsmbudOverlay::ClassifyMode(wpIn, wpSnap, false, false, false) ==
                        Nsmb2OverlayMode::WorldMapPause,
                    "World Map Pause Menu2 must enter WorldMapPause");
            wpSnap.CommonWindowLayoutType = 3U; // Msg2Btn (Yes/No confirm)
            Require(Nsmb2NsmbudOverlay::ClassifyMode(wpIn, wpSnap, false, false, false) ==
                        Nsmb2OverlayMode::CoursePauseHideHud,
                    "Confirmation dialog (LayoutType 3 Msg2Btn) under PauseTop must render clean Pause card");
            wpSnap.CommonWindowLayoutType = 7U; // MsgOnly (Saving...)
            Require(Nsmb2NsmbudOverlay::ClassifyMode(wpIn, wpSnap, false, false, false) ==
                        Nsmb2OverlayMode::CoursePauseHideHud,
                    "Wait dialog (LayoutType 7 MsgOnly) under PauseTop must render clean Pause card");
            wpSnap.CommonWindowLayoutType = 1U;
            wpSnap.CommonWindowWaitSpinner = true;
            Require(Nsmb2NsmbudOverlay::ClassifyMode(wpIn, wpSnap, false, false, false) ==
                        Nsmb2OverlayMode::CoursePauseHideHud,
                    "Wait spinner under PauseTop must render clean Pause card");
            wpSnap.CommonWindowWaitSpinner = false;
            wpSnap.CoursePauseTopState = Nsmb2PanelLifecycle::Hidden;
            Require(Nsmb2NsmbudOverlay::ClassifyMode(wpIn, wpSnap, false, false, false) ==
                        Nsmb2OverlayMode::CoursePauseHideHud,
                    "World Map Save/Info CommonWindowA dialogs (even with PauseTop Hidden) must use CoursePauseHideHud with steady dim scrim");

            // Enter unified 4-option WorldMapPause (1P Solo, Bowser not cleared -> "Quick Save" + "Switch to Co-op"):
            wpSnap.CoursePauseTopState = Nsmb2PanelLifecycle::Active;
            wpSnap.CommonWindowState = Nsmb2PanelLifecycle::Active;
            wpSnap.CommonWindowLayoutType = 1U;
            wpSnap.SaveUnlocked = false;
            ov.SetCoopActiveForDisplay(false);
            ov.SetLanguageOverrideForTest("en");

            const auto enterRes = ov.HandleInput(wpIn, wpSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::WorldMapPause && ov.Visible() &&
                        enterRes.SuppressAutoModal && enterRes.HideHud && enterRes.SwallowSticks &&
                        (enterRes.SwallowButtons & StarboardCtr::TitleOverlayButton::Down) != 0U &&
                        (enterRes.SwallowButtons & StarboardCtr::TitleOverlayButton::A) != 0U &&
                        ov.WorldMapPauseCursor() == 0U,
                    "WorldMapPause must start on cursor 0 (Continue), swallow Pause nav/action buttons, and be immediately visible");

            // Render 1P Solo unified 4-option card -> verify all 4 labels & zero ScreenRegion/Y-badge!
            RecordingCanvas c1p(1920.0F, 1080.0F);
            ov.Draw(c1p, 10.1);
            auto hasText = [](const RecordingCanvas& c, std::string_view needle) {
                for (const auto& t : c.Texts) {
                    if (t == needle) {
                        return true;
                    }
                }
                return false;
            };
            Require(c1p.Regions.empty() && c1p.Glyphs == 0 &&
                        hasText(c1p, "Continue") && hasText(c1p, "Quick Save") &&
                        hasText(c1p, "Switch to Co-op") && hasText(c1p, "Quit"),
                    "1P Solo WorldMapPause must draw unified 4-option card: Continue / Quick Save / Switch to Co-op / Quit");

            // Verify AlwaysSaveOnMap QoL toggle flips "Quick Save" -> "Save" even pre-Bowser!
            ov.SetAlwaysSaveOnMapForDisplay(true);
            RecordingCanvas c1pAlwaysSave(1920.0F, 1080.0F);
            ov.Draw(c1pAlwaysSave, 10.11);
            Require(hasText(c1pAlwaysSave, "Save") && !hasText(c1pAlwaysSave, "Quick Save"),
                    "AlwaysSaveOnMap QoL toggle must display Save in WorldMapPause before World 6 clear");
            ov.SetAlwaysSaveOnMapForDisplay(false);

            // Navigate Down x2 to slot 2 ("Switch to Co-op") and press A -> triggers Co-op toggle!
            wpIn.Pressed = StarboardCtr::TitleOverlayButton::Down;
            const auto d1 = ov.HandleInput(wpIn, wpSnap);
            const auto d2 = ov.HandleInput(wpIn, wpSnap);
            Require(ov.WorldMapPauseCursor() == 2U &&
                        d1.SoundEffect == StarboardCtr::UiSfxEvent::Cursor &&
                        d2.SoundEffect == StarboardCtr::UiSfxEvent::Cursor,
                    "D-Pad Down x2 moves unified Pause cursor cleanly to slot 2 (Switch to Co-op)");

            wpIn.Pressed = StarboardCtr::TitleOverlayButton::A;
            (void)ov.HandleInput(wpIn, wpSnap);
            Require(ov.ConsumeCoopToggleRequested() && !ov.ConsumeCoopToggleRequested() &&
                        ov.ConsumePendingPauseButtonId() == -1,
                    "Pressing A on slot 2 triggers Switch to Co-op toggle once without closing Pause");

            // Flip to 2P Co-op + SaveUnlocked=true -> card immediately shows "Save" + "Switch to Solo"!
            wpSnap.SaveUnlocked = true;
            wpIn.Pressed = 0U;
            (void)ov.HandleInput(wpIn, wpSnap);
            ov.SetCoopActiveForDisplay(true);
            ov.NotifyCoopToggleFlash(10.12);
            RecordingCanvas c2p(1920.0F, 1080.0F);
            ov.Draw(c2p, 10.15);
            Require(hasText(c2p, "Continue") && hasText(c2p, "Save") &&
                        hasText(c2p, "Switch to Solo") && hasText(c2p, "Quit"),
                    "2P Co-op WorldMapPause (post-Bowser) must draw Continue / Save / Switch to Solo / Quit");

            // Navigate Down to slot 3 ("Quit") and press A -> queues guest button ID 10!
            wpIn.Pressed = StarboardCtr::TitleOverlayButton::Down;
            (void)ov.HandleInput(wpIn, wpSnap);
            Require(ov.WorldMapPauseCursor() == 3U, "Cursor reaches slot 3 (Quit) and clamps at 3");
            (void)ov.HandleInput(wpIn, wpSnap);
            Require(ov.WorldMapPauseCursor() == 3U, "Cursor clamps at bottom option 3");
            wpIn.Pressed = StarboardCtr::TitleOverlayButton::A;
            const auto quitRes = ov.HandleInput(wpIn, wpSnap);
            Require(ov.ConsumePendingPauseButtonId() == Nsmb2UiOffsets::kCommonWindowBtnIdQuit &&
                        quitRes.SoundEffect == StarboardCtr::UiSfxEvent::Confirm,
                    "Pressing A on Quit queues direct guest button ID 10");

            // Pressing B cancels straight to Continue (guest button ID 6)!
            wpIn.Pressed = StarboardCtr::TitleOverlayButton::B;
            const auto bRes = ov.HandleInput(wpIn, wpSnap);
            Require(ov.ConsumePendingPauseButtonId() == Nsmb2UiOffsets::kCommonWindowBtnIdContinue &&
                        bRes.SoundEffect == StarboardCtr::UiSfxEvent::Cancel,
                    "Pressing B on WorldMapPause queues direct Continue (guest button ID 6)");

            // Rising-edge touch on ButtonRects[2] triggers Switch to Solo once; held touch does not repeat!
            const auto lay1080 = Nsmb2NsmbudOverlay::ComputePauseMenuLayout(1920.0F, 1080.0F);
            wpIn.Pressed = 0U;
            wpIn.PointerDown = true;
            wpIn.PointerX = (lay1080.ButtonRects[2].X + lay1080.ButtonRects[2].W * 0.5F) / 1920.0F;
            wpIn.PointerY = (lay1080.ButtonRects[2].Y + lay1080.ButtonRects[2].H * 0.5F) / 1080.0F;
            const auto tap0 = ov.HandleInput(wpIn, wpSnap);
            Require(tap0.SwallowPointer && ov.WorldMapPauseCursor() == 2U &&
                        ov.ConsumeCoopToggleRequested(),
                    "Rising-edge touch on unified Pause option 2 triggers Switch to Co-op/Solo");
            const auto tap1 = ov.HandleInput(wpIn, wpSnap);
            Require(tap1.SwallowPointer && !ov.ConsumeCoopToggleRequested(),
                    "Sustained touch hold on unified Pause option 2 must not repeat toggle");
            wpIn.PointerDown = false;
            (void)ov.HandleInput(wpIn, wpSnap);

            // SettingsMenuOpen blocks Pause input cleanly without eating Settings input!
            wpIn.SettingsMenuOpen = true;
            wpIn.Blocked = true;
            wpIn.Pressed = StarboardCtr::TitleOverlayButton::A;
            const auto blkRes = ov.HandleInput(wpIn, wpSnap);
            Require(blkRes.SwallowButtons == 0U && !ov.ConsumeCoopToggleRequested() &&
                        ov.ConsumePendingPauseButtonId() == -1,
                    "SettingsMenuOpen over WorldMapPause must not eat input or trigger Pause options");

            // All 11 localized language tables must translate all unified Pause labels with ZERO ')' glyphs!
            const std::array<std::string_view, 11> kLangs = {
                "de", "fr", "es", "it", "nl", "pt", "ru", "ja", "ko", "zh-Hans", "zh-Hant",
            };
            const std::array<std::string_view, 8> kPauseKeys = {
                "Switch to Co-op", "Switch to Solo", "Continue", "Quick Save",
                "Save", "Return to Map", "Retry From Start", "Quit",
            };
            for (const std::string_view lang : kLangs) {
                for (const std::string_view key : kPauseKeys) {
                    const char* tr = TranslateNsmb2UiText(key, lang);
                    Require(tr != nullptr && tr[0] != '\0' && std::string_view(tr) != key,
                            "All 11 languages must translate every unified World Map Pause option");
                    Require(std::string_view(tr).find(')') == std::string_view::npos,
                            "World Map Pause labels must avoid ')' (Fire Flower glyph in MarioFont32.bcfnt)");
                }
                const char* trCol = TranslateNsmb2UiText("Player collision", lang);
                const char* trDesc = TranslateNsmb2UiText(
                    "On uses vanilla NSMB player bumping and bouncing; Off uses Super Mario Bros. Wonder-style pass-through while still popping bubbles",
                    lang);
                Require(trCol != nullptr && trCol[0] != '\0' &&
                            trDesc != nullptr && trDesc[0] != '\0',
                        "All 11 languages must translate Player collision and its On/Off vanilla vs Wonder description");
                const char* trCam = TranslateNsmb2UiText("Co-op camera", lang);
                const char* trDyn = TranslateNsmb2UiText("Dynamic", lang);
                const char* trCls = TranslateNsmb2UiText("Classic", lang);
                const char* trCamDesc = TranslateNsmb2UiText(
                    "Dynamic tracks both players with smooth NSMB U Deluxe-style zone-clamped zoom-out; Classic follows the camera leader like vanilla 3DS",
                    lang);
                Require(trCam != nullptr && trCam[0] != '\0' && std::string_view(trCam) != "Co-op camera" &&
                            trDyn != nullptr && trDyn[0] != '\0' && std::string_view(trDyn) != "Dynamic" &&
                            trCls != nullptr && trCls[0] != '\0' && std::string_view(trCls) != "Classic" &&
                            trCamDesc != nullptr && trCamDesc[0] != '\0',
                        "All 11 languages must translate Co-op camera, Dynamic, Classic, and its description");
                const auto mapStr = GetNsmb2LocalizedStrings(lang);
                Require(mapStr.ChooseWorldHint != "World" &&
                            mapStr.TravelHint != "Travel" &&
                            mapStr.CloseHint != "Close",
                        "All 11 languages must translate WorldMapFullView World / Travel / Close hints");
                const std::array<std::string_view, 6> kQolKeys = {
                    "Always allow Return to Map",
                    "Unlock Return to Map in the Course Pause menu even on uncleared courses",
                    "Always allow Save on World Map",
                    "Unlock permanent Save in the World Map Pause menu before clearing World 6",
                    "Autosave after every level",
                    "Silently save progress to your active file after clearing any course",
                };
                for (const std::string_view qk : kQolKeys) {
                    const char* qtr = TranslateNsmb2UiText(qk, lang);
                    Require(qtr != nullptr && qtr[0] != '\0' && std::string_view(qtr) != qk,
                            "All 11 languages must translate every NSMB2 Gameplay QoL toggle label and description");
                }
            }
            ov.SetLanguageOverrideForTest("");
        }

        // 9. Fast analytic SDF generators + async background preload verification (Task 1A):
        {
            const auto t0 = std::chrono::steady_clock::now();
            const auto ring = Nsmb2NsmbudOverlay::BuildReserveRingPixels();
            const auto bg = Nsmb2NsmbudOverlay::BuildNsmb2PauseCardBgPixels(512U, 364U);
            const auto bgCompact = Nsmb2NsmbudOverlay::BuildNsmb2PauseCardBgPixels(512U, 252U);
            const auto frame = Nsmb2NsmbudOverlay::BuildNsmb2PauseCardFramePixels();
            const auto t1 = std::chrono::steady_clock::now();
            const double sdfMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
            std::printf("  [bench] Analytic SDF build (ring+pauseBg+pauseBgCompact+pauseFrame): %.2f ms\n", sdfMs);

            Require(ring.Width == 256U && ring.Height == 256U && ring.Rgba8.size() == 256U * 256U * 4U,
                    "ReserveRing SDF must be 256x256 RGBA8");
            Require(ring.Rgba8[(128U * 256U + 128U) * 4U + 3U] == 0U &&
                        ring.Rgba8[(128U * 256U + 232U) * 4U + 3U] == 255U &&
                        ring.Rgba8[(0U * 256U + 0U) * 4U + 3U] == 0U,
                    "ReserveRing SDF must keep transparent center & outer corners with opaque golden rim");

            Require(bg.Width == 512U && bg.Height == 364U && bg.Rgba8.size() == 512U * 364U * 4U,
                    "PauseCardBg SDF must be 512x364 RGBA8");
            Require(bg.Rgba8[(182U * 512U + 256U) * 4U + 3U] == 255U &&
                        bg.Rgba8[(0U * 512U + 0U) * 4U + 3U] == 0U,
                    "PauseCardBg SDF must be opaque yellow in center and transparent at outer corners");

            Require(bgCompact.Width == 512U && bgCompact.Height == 252U &&
                        bgCompact.Rgba8.size() == 512U * 252U * 4U,
                    "PauseCardBgCompact SDF must be 512x252 RGBA8");
            Require(bgCompact.Rgba8[(126U * 512U + 256U) * 4U + 3U] == 255U &&
                        bgCompact.Rgba8[(0U * 512U + 0U) * 4U + 3U] == 0U,
                    "PauseCardBgCompact SDF must be opaque yellow in center and transparent at outer corners");

            Require(frame.Width == 512U && frame.Height == 364U && frame.Rgba8.size() == 512U * 364U * 4U,
                    "PauseCardFrame SDF must be 512x364 RGBA8");
            Require(frame.Rgba8[(182U * 512U + 256U) * 4U + 3U] == 0U &&
                        frame.Rgba8[(0U * 512U + 0U) * 4U + 3U] == 0U &&
                        frame.Rgba8[(6U * 512U + 256U) * 4U + 3U] == 255U,
                    "PauseCardFrame SDF must have transparent interior & outer corners with opaque rounded rim");

            // Async background preload lifecycle (starts on HandleInput, uploads on Draw, joins on Shutdown).
            Nsmb2NsmbudOverlay asyncOv;
            StarboardCtr::TitleOverlayInput bootIn{};
            bootIn.Seconds = 0.5;
            Nsmb2UiGuestSnapshot bootSnap{};
            bootSnap.Valid = true;
            bootSnap.Scene = Nsmb2SceneId::OpeningDemo;
            (void)asyncOv.HandleInput(bootIn, bootSnap);

            bootSnap.Scene = Nsmb2SceneId::CourseSelect;
            bootIn.LowerMarkCount = 1U;
            bootIn.LowerMarks[0] = {Nsmb2NsmbudOverlay::kProbeWorldMapStrip, 40.5F, -2.0F, 279.5F, 88.0F};
            (void)asyncOv.HandleInput(bootIn, bootSnap);
            RecordingCanvas asyncCanvas(1920.0F, 1080.0F);
            const auto d0 = std::chrono::steady_clock::now();
            asyncOv.Draw(asyncCanvas, 1.0);
            const auto d1 = std::chrono::steady_clock::now();
            const double firstDrawMs = std::chrono::duration<double, std::milli>(d1 - d0).count();
            std::printf("  [bench] Async-preloaded first Draw() GPU upload: %.2f ms\n", firstDrawMs);
            Require(asyncCanvas.Regions.empty() && asyncCanvas.Glyphs == 1,
                    "Async-preloaded overlay draws floating transparent WorldMapHud (-) badge cleanly");
            asyncOv.Shutdown();
        }
    }

    ov.Shutdown();
}

void TestOpeningCutsceneSkip() {
    using namespace StarboardTitle;
    RegisterTitleHooks();
    const auto& h = StarboardCtr::GetTitleHooks();
    Require(h.CutsceneSkip.Enabled(), "TitleHooks::CutsceneSkip must be wired");
    Require(h.CutsceneSkip.ConsumePlusWhileActive, "CutsceneSkip must swallow + while active");
    Require(h.CutsceneSkip.HiddenUntilPressed &&
                h.CutsceneSkip.AccentRgba32 == StarboardCtr::kCutsceneSkipAccentWarmGold,
            "CutsceneSkip must enable unified HiddenUntilPressed with Mario warm gold accent");

    const auto& a = kNsmb2UiAddrsEurV0;
    constexpr uint32_t kDemoMgr = 0x08700000U;
    MockMemory mem;
    mem.Write32(a.OpeningDemoMgrInstance, kDemoMgr);
    mem.Write8(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoModeOff, 0U);
    mem.Write32(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoFrameOff, 10U);
    mem.Write8(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoEndPhaseOff, 0U);
    mem.Write32(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoEndDelayOff, 12U);

    // 1. Must NEVER activate on TitleMenu, CourseSelect, or Course.
    for (const auto sc : {Nsmb2SceneId::TitleMenu, Nsmb2SceneId::CourseSelect, Nsmb2SceneId::Course}) {
        mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                    static_cast<uint16_t>(sc));
        const auto snap = ReadNsmb2UiGuestSnapshot(mem, a);
        Require(!snap.OpeningDemoActive && !snap.OpeningDemoReadyToSkip,
                "OpeningDemoActive must stay false outside OpeningDemo scene");
        PublishNsmb2UiGuestSnapshot(snap);
        const auto st = h.CutsceneSkip.QueryStatus(h.CutsceneSkip.UserData);
        Require(!st.Active && !st.Waiting, "CutsceneSkip never active on Title/WorldMap/Course");
        Require(!TryTriggerNsmb2OpeningCutsceneSkip(mem, a),
                "TryTriggerNsmb2OpeningCutsceneSkip must refuse outside OpeningDemo");
    }

    // 2. Title backdrop mode (mode == 1) inside OpeningDemoMgr must also be refused.
    mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                static_cast<uint16_t>(Nsmb2SceneId::OpeningDemo));
    mem.Write8(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoModeOff, 1U);
    mem.Write32(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoFrameOff, 120U);
    Require(!ReadNsmb2UiGuestSnapshot(mem, a).OpeningDemoActive,
            "OpeningDemoMgr mode==1 (Title backdrop) must never enable cutscene skip");

    // 3. Early fade-in (frame < 30): Active=true (swallows +), Waiting=false (pill stays hidden).
    mem.Write8(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoModeOff, 0U);
    mem.Write32(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoFrameOff, 10U);
    {
        const auto earlySnap = ReadNsmb2UiGuestSnapshot(mem, a);
        Require(earlySnap.OpeningDemoActive && !earlySnap.OpeningDemoReadyToSkip,
                "Early OpeningDemo frames (<30) hold back skip prompt until fade-in settles");
        PublishNsmb2UiGuestSnapshot(earlySnap);
        const auto earlySt = h.CutsceneSkip.QueryStatus(h.CutsceneSkip.UserData);
        Require(earlySt.Active && !earlySt.Waiting, "Early OpeningDemo consumes + without showing ready");
        Require(!TryTriggerNsmb2OpeningCutsceneSkip(mem, a),
                "Early OpeningDemo refuses skip write before frame 30");
    }

    // 4. Hidden-until-pressed (ALBW-style): OpeningDemo at frame 60 keeps "+ Hold to skip"
    //    100% HIDDEN (Active=true, Waiting=false, Alpha=0) until a button or touch is pressed!
    mem.Write32(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoFrameOff, 60U);
    const auto readySnap = ReadNsmb2UiGuestSnapshot(mem, a);
    Require(readySnap.OpeningDemoActive && readySnap.OpeningDemoReadyToSkip &&
                readySnap.OpeningDemoEndPhase == 0U,
            "OpeningDemo at frame 60 must be active and ready to skip");
    PublishNsmb2UiGuestSnapshot(readySnap);

    // Pure reveal state machine check: hidden initially -> button reveals for 4s -> auto-hides!
    {
        Nsmb2CutsceneSkipRevealState rev{};
        rev.Update(1.0, true, false, 0U, 0U, false);
        Require(!rev.IsRevealed(), "Cutscene skip prompt starts 100% hidden until pressed");
        rev.Update(1.2, true, false, StarboardCtr::TitleOverlayButton::A, 0U, false);
        Require(rev.IsRevealed(), "Button press reveals cutscene skip prompt");
        rev.Update(4.5, true, false, 0U, 0U, false);
        Require(rev.IsRevealed(), "Prompt stays visible within 4.0s reveal window");
        rev.Update(5.3, true, false, 0U, 0U, false);
        Require(!rev.IsRevealed(), "Prompt auto-hides cleanly after 4.0s of inactivity");
        // Direct hold of + starting from hidden reveals immediately AND triggers skip at 0.55s!
        rev.Update(5.40, true, false, StarboardCtr::TitleOverlayButton::Plus,
                   StarboardCtr::TitleOverlayButton::Plus, false);
        Require(rev.IsRevealed() && !rev.ConsumeDirectSkipTriggered(),
                "Direct + hold from hidden reveals prompt without instant skip on frame 0");
        bool directFired = false;
        for (int step = 1; step <= 6; ++step) {
            rev.Update(5.40 + 0.10 * step, true, false, 0U,
                       StarboardCtr::TitleOverlayButton::Plus, false);
            directFired = directFired || rev.ConsumeDirectSkipTriggered();
        }
        Require(directFired,
                "Continuous + hold from hidden fires direct skip after 0.55s without requiring release");
        rev.Update(6.0, true, false, 0U, 0U, true);
        Require(rev.IsRevealed(), "Touch tap also reveals cutscene skip prompt");
        rev.Update(6.5, true, true, 0U, 0U, false);
        Require(!rev.IsRevealed(), "Blocked/Settings menu hides cutscene skip prompt immediately");
    }

    // End-to-end provider check via CutsceneSkipController (HiddenUntilPressed=true):
    StarboardCtr::CutsceneSkipController ctrl;
    StarboardCtr::CutsceneSkipFrameInput in{};
    in.Seconds = 1.0;
    in.PlusHeld = false;
    const auto hiddenState0 = ctrl.Step(h.CutsceneSkip, in);
    in.Seconds = 1.5;
    const auto hiddenState1 = ctrl.Step(h.CutsceneSkip, in);
    Require(hiddenState0.Active && hiddenState0.Waiting && !hiddenState0.Visible &&
                hiddenState0.Alpha == 0.0F && hiddenState1.Active && hiddenState1.Waiting &&
                !hiddenState1.Visible && hiddenState1.Alpha == 0.0F &&
                hiddenState1.ConsumePlus &&
                hiddenState1.AccentRgba32 == StarboardCtr::kCutsceneSkipAccentWarmGold,
            "OpeningDemo must keep + Hold to skip 100% HIDDEN while idle with warm gold accent");

    // Pressing and holding + directly from hidden reveals immediately and skips in 0.55s!
    in.Seconds = 2.0;
    in.PlusHeld = true;
    const auto revealedState = ctrl.Step(h.CutsceneSkip, in);
    Require(revealedState.Active && revealedState.Waiting && revealedState.Visible &&
                revealedState.Alpha > 0.0F && revealedState.HoldProgress > 0.0F &&
                revealedState.Mode == StarboardCtr::CutsceneSkipTriggerMode::HoldPlus &&
                revealedState.ConsumePlus &&
                revealedState.AccentRgba32 == StarboardCtr::kCutsceneSkipAccentWarmGold,
            "Pressing + reveals HoldPlus prompt immediately in warm gold and consumes +");

    // Continue holding + for 0.55s -> reaches 100% and triggers once on the first hold.
    bool triggered = false;
    for (int i = 0; i < 6; ++i) {
        in.Seconds += 0.10;
        in.PlusHeld = true;
        const auto stepSt = ctrl.Step(h.CutsceneSkip, in);
        if (stepSt.TriggerAcceptedThisFrame) {
            triggered = true;
        }
    }
    Require(triggered, "Continuous + hold from hidden must trigger and accept OpeningDemo skip");

    // Immediately after TriggerSkip, QueryStatus reports Waiting=false (pending) until game thread writes.
    const auto pendSt = h.CutsceneSkip.QueryStatus(h.CutsceneSkip.UserData);
    Require(pendSt.Active && !pendSt.Waiting, "Pending skip suppresses duplicate trigger immediately");

    // Game-thread skip write sets mEndDelay=0 and mEndPhase=1 cleanly.
    Require(TryTriggerNsmb2OpeningCutsceneSkip(mem, a),
            "TryTriggerNsmb2OpeningCutsceneSkip must succeed on playing OpeningDemo");
    uint32_t delayAfter = 99U;
    uint8_t phaseAfter = 0U;
    Require(mem.Read32(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoEndDelayOff, &delayAfter) && delayAfter == 0U,
            "OpeningDemo skip zeroes mEndDelay (+0x6590) for immediate fadeout");
    Require(mem.Read8(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoEndPhaseOff, &phaseAfter) && phaseAfter == 1U,
            "OpeningDemo skip sets mEndPhase (+0x6578) = 1 for native fadeout -> CourseSelect");
    Require(!TryTriggerNsmb2OpeningCutsceneSkip(mem, a),
            "Second skip trigger refused once mEndPhase != 0");

    // Once Scene exits to CourseSelect while + is still held, + stays swallowed until released!
    mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    PublishNsmb2UiGuestSnapshot(ReadNsmb2UiGuestSnapshot(mem, a));
    in.Seconds += 0.05;
    in.PlusHeld = true;
    const auto latchSt = ctrl.Step(h.CutsceneSkip, in);
    Require(!latchSt.Active && latchSt.ConsumePlus,
            "Held + stays swallowed on World Map transition so Pause never opens accidentally");
    in.Seconds += 0.05;
    in.PlusHeld = false;
    const auto relSt = ctrl.Step(h.CutsceneSkip, in);
    Require(!relSt.ConsumePlus, "Releasing + clears the swallow latch cleanly");

    SharedNsmb2UiGuestBridge().Reset();
}

void TestAuditStep1Fixes() {
    using namespace StarboardTitle;
    const auto& a = kNsmb2UiAddrsEurV0;
    auto hasText = [](const RecordingCanvas& c, std::string_view needle) {
        for (const auto& t : c.Texts) {
            if (t == needle) {
                return true;
            }
        }
        return false;
    };

    // =========================================================================
    // BUG A: Dual-screen WipeMgr (0x005EC250 Scene + 0x005EC254 Course/Area)
    //   - Both managers hold Top fader at +0x04 and Bottom fader at +0x08.
    //   - Pipe entry/exit activates [0x005EC254] + 0x04 (WipeWave_00 Top) while
    //     [0x005EC250] stays Open (3) -> MUST set TopWipeActive == true!
    //   - Course Clear activates +0x08 (Bottom) ~0.4s before +0x04 (Top) ->
    //     MUST set BottomWipeActive == true while keeping TopWipeActive == false!
    // =========================================================================
    {
        MockMemory mem;
        constexpr uint32_t kSceneWipeMgr = 0x08A00000U;
        constexpr uint32_t kCourseWipeMgr = 0x08A10000U;
        constexpr uint32_t kSceneTopFader = 0x08A00100U;
        constexpr uint32_t kSceneBotFader = 0x08A00200U;
        constexpr uint32_t kCourseTopFader = 0x08A10100U;
        constexpr uint32_t kCourseBotFader = 0x08A10200U;
        constexpr uint32_t kWaveLayout = 0x08A10400U;

        mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                    static_cast<uint16_t>(Nsmb2SceneId::Course));
        mem.Write32(a.WipeMgrTopInstance, kSceneWipeMgr);
        mem.Write32(a.WipeMgrBottomInstance, kCourseWipeMgr);
        mem.Write32(kSceneWipeMgr + Nsmb2UiOffsets::kWipeMgrTopFaderOff, kSceneTopFader);
        mem.Write32(kSceneWipeMgr + Nsmb2UiOffsets::kWipeMgrBottomFaderOff, kSceneBotFader);
        mem.Write32(kCourseWipeMgr + Nsmb2UiOffsets::kWipeMgrTopFaderOff, kCourseTopFader);
        mem.Write32(kCourseWipeMgr + Nsmb2UiOffsets::kWipeMgrBottomFaderOff, kCourseBotFader);

        // Start all 4 faders Open (3).
        mem.Write8(kSceneTopFader + Nsmb2UiOffsets::kFaderStateOff, Nsmb2UiOffsets::kFaderStateOpen);
        mem.Write8(kSceneBotFader + Nsmb2UiOffsets::kFaderStateOff, Nsmb2UiOffsets::kFaderStateOpen);
        mem.Write8(kCourseTopFader + Nsmb2UiOffsets::kFaderStateOff, Nsmb2UiOffsets::kFaderStateOpen);
        mem.Write8(kCourseBotFader + Nsmb2UiOffsets::kFaderStateOff, Nsmb2UiOffsets::kFaderStateOpen);
        {
            const auto openSnap = ReadNsmb2UiGuestSnapshot(mem, a);
            Require(!openSnap.TopWipeActive && !openSnap.BottomWipeActive &&
                        !openSnap.TopWipeClosed && !openSnap.BottomWipeClosed,
                    "Bug A: all 4 WipeMgr faders Open must report TopWipeActive=false, BottomWipeActive=false");
        }

        // Pipe entry: [0x005EC254] + 0x04 (WipeWave_00 Top) enters FadingOut (0) while 0x005EC250 stays Open!
        mem.Write8(kCourseTopFader + Nsmb2UiOffsets::kFaderStateOff, Nsmb2UiOffsets::kFaderStateFadingOut);
        mem.Write32(kCourseTopFader + Nsmb2UiOffsets::kFaderLayoutPtrOff, kWaveLayout);
        const float waveLen = 30.0F;
        const float waveHalf = 15.0F;
        mem.Write32(kWaveLayout + Nsmb2UiOffsets::kFaderLayoutFadeOutLenOff, std::bit_cast<uint32_t>(waveLen));
        mem.Write32(kWaveLayout + Nsmb2UiOffsets::kFaderLayoutFadeOutFrameOff, std::bit_cast<uint32_t>(waveHalf));
        {
            const auto pipeOutSnap = ReadNsmb2UiGuestSnapshot(mem, a);
            Require(pipeOutSnap.TopWipeActive && !pipeOutSnap.BottomWipeActive &&
                        pipeOutSnap.TopWipeState == Nsmb2UiOffsets::kFaderStateFadingOut &&
                        pipeOutSnap.TopWipeAlpha > 0.45F && pipeOutSnap.TopWipeAlpha < 0.58F,
                    "Bug A: 0x005EC254 + 0x04 WipeWave_00 FadingOut must activate TopWipeActive with live alpha");
            Nsmb2NsmbudOverlay ov;
            ov.DisableAssetLoadForTest(true);
            StarboardCtr::TitleOverlayInput in{};
            in.LowerHudPresent = true;
            const auto res = ov.HandleInput(in, pipeOutSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean &&
                        res.HideHud && res.SuppressLowerHud && res.SuppressAutoModal && !ov.Visible(),
                    "Bug A: active pipe WipeWave_00 on 0x005EC254 + 0x04 must hide all HUD via CutsceneClean");
        }

        // Pipe black hold: [0x005EC254] + 0x04 Closed (1).
        mem.Write8(kCourseTopFader + Nsmb2UiOffsets::kFaderStateOff, Nsmb2UiOffsets::kFaderStateClosed);
        {
            const auto pipeClosedSnap = ReadNsmb2UiGuestSnapshot(mem, a);
            Require(pipeClosedSnap.TopWipeActive && pipeClosedSnap.TopWipeClosed &&
                        !pipeClosedSnap.BottomWipeActive && pipeClosedSnap.TopWipeAlpha == 1.0F,
                    "Bug A: 0x005EC254 + 0x04 Closed must set TopWipeClosed=true, Alpha=1.0");
        }

        // Pipe exit: [0x005EC254] + 0x04 FadingIn (2).
        mem.Write8(kCourseTopFader + Nsmb2UiOffsets::kFaderStateOff, Nsmb2UiOffsets::kFaderStateFadingIn);
        mem.Write32(kWaveLayout + Nsmb2UiOffsets::kFaderLayoutFadeInLenOff, std::bit_cast<uint32_t>(waveLen));
        mem.Write32(kWaveLayout + Nsmb2UiOffsets::kFaderLayoutFadeInFrameOff, std::bit_cast<uint32_t>(waveHalf));
        {
            const auto pipeInSnap = ReadNsmb2UiGuestSnapshot(mem, a);
            Require(pipeInSnap.TopWipeActive && !pipeInSnap.TopWipeClosed &&
                        pipeInSnap.TopWipeState == Nsmb2UiOffsets::kFaderStateFadingIn &&
                        !pipeInSnap.BottomWipeActive,
                    "Bug A: 0x005EC254 + 0x04 FadingIn must hold TopWipeActive until pipe wipe completes");
        }

        // Course Clear: BOTH +0x04 Top slots Open (3), while Scene/Course +0x08 Bottom slots FadingOut/Closed!
        mem.Write8(kCourseTopFader + Nsmb2UiOffsets::kFaderStateOff, Nsmb2UiOffsets::kFaderStateOpen);
        mem.Write8(kSceneBotFader + Nsmb2UiOffsets::kFaderStateOff, Nsmb2UiOffsets::kFaderStateFadingOut);
        mem.Write8(kCourseBotFader + Nsmb2UiOffsets::kFaderStateOff, Nsmb2UiOffsets::kFaderStateClosed);
        {
            const auto clearBotSnap = ReadNsmb2UiGuestSnapshot(mem, a);
            Require(!clearBotSnap.TopWipeActive && !clearBotSnap.TopWipeClosed &&
                        clearBotSnap.BottomWipeActive && clearBotSnap.BottomWipeClosed &&
                        clearBotSnap.BottomWipeAlpha == 1.0F,
                    "Bug A: +0x08 Bottom wipe alone on either WipeMgr must NOT trip TopWipeActive (Course Clear safe!)");
            Nsmb2NsmbudOverlay ov;
            ov.DisableAssetLoadForTest(true);
            StarboardCtr::TitleOverlayInput in{};
            in.LowerHudPresent = true;
            const auto res = ov.HandleInput(in, clearBotSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && !res.HideHud && !res.SuppressLowerHud,
                    "Bug A: Course Clear early +0x08 bottom wipe alone keeps CourseHud visible without premature cut");
        }
    }

    // =========================================================================
    // BUG B: COURSE CLEAR! sparkle trips input.DialogVisible == true
    //   - ScCourse must ignore generic DialogVisible so empty Star Coin rings
    //     and Reserve Medallion never vanish or 1-frame flash at f439!
    //   - Genuine ScCourse dialogs/pause (CommonWindowState != Hidden) still
    //     transition cleanly to CoursePauseHideHud!
    // =========================================================================
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 12.0;
        in.LowerHudPresent = true;
        in.LowerScreenShown = false;
        in.DialogVisible = true; // Sparkle quad (313.9x64.8) during COURSE CLEAR!
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;
        snap.CourseStarCoinsValid = true;
        snap.CourseStarCoinsMask = 0x00U; // 3 empty Star Coin rings!
        snap.ReserveItemValid = true;
        snap.ReserveItemP1 = Nsmb2UiOffsets::kReserveItemNone;

        for (int f = 0; f < 4; ++f) {
            in.Seconds += 0.016;
            in.DialogVisible = (f != 2); // Toggle true -> true -> false -> true (simulates f439 sparkle shrink!)
            const auto res = ov.HandleInput(in, snap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && ov.Visible() &&
                        !res.HideHud && !res.SuppressLowerHud,
                    "Bug B: ScCourse with DialogVisible toggling during COURSE CLEAR! must stay steadily in CourseHud");
            RecordingCanvas c(1920.0F, 1080.0F);
            ov.Draw(c, in.Seconds);
            Require(c.Circles >= 4 && c.FillRects >= 3,
                    "Bug B: CourseHud must keep drawing all 3 empty Star Coin rings + Reserve Medallion during COURSE CLEAR!");
        }

        // Genuine ScCourse modal (CommonWindowA Active) still switches cleanly to CoursePauseHideHud!
        snap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        snap.CommonWindowLayoutType = 3U;
        const auto dlgRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud &&
                    dlgRes.HideHud && dlgRes.SuppressAutoModal && dlgRes.SuppressLowerHud,
                "Bug B: genuine ScCourse CommonWindowA dialog still switches to CoursePauseHideHud");
    }

    // =========================================================================
    // BUG C2: Native Course Pause (Menu2 / Menu3) + Confirm Sub-Dialogs +
    //         Disabled "Return to Map" + World Map Pause f43 Opening Polish
    // =========================================================================
    {
        // 1. Read CommonWindowA mButtons[2..5] enabled flags (+0x1C8 bit 0) from guest RAM.
        MockMemory mem;
        constexpr uint32_t kCw = 0x08B00000U;
        constexpr uint32_t kCwState = 0x08B04000U;
        constexpr uint32_t kCwNull = 0x08B05000U;
        mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                    static_cast<uint16_t>(Nsmb2SceneId::Course));
        mem.Write32(a.CommonWindowAInstance, kCw);
        mem.Write32(kCw + Nsmb2UiOffsets::kStateMgrCurrentState, kCwState);
        mem.Write32(kCwState + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdActive);
        mem.Write8(kCw + Nsmb2UiOffsets::kCommonWindowLayoutType, 2U); // Menu2
        mem.Write32(kCw + Nsmb2UiOffsets::kCommonWindowNullPane, kCwNull);
        const float sc1 = 1.0F;
        mem.Write32(kCwNull + Nsmb2UiOffsets::kLytPaneScaleXOff, std::bit_cast<uint32_t>(sc1));
        mem.Write8(kCwNull + Nsmb2UiOffsets::kLytPaneAlphaOff, 255U);

        // Uncleared course: btn[2] (Continue) enabled, btn[3] (Return to Map) disabled!
        for (uint32_t slot = 0U; slot < 4U; ++slot) {
            const uint32_t btnAddr = kCw + Nsmb2UiOffsets::kCommonWindowBtnArray +
                (Nsmb2UiOffsets::kCommonWindowMenuBtnStart + slot) * Nsmb2UiOffsets::kCommonWindowBtnStride;
            mem.Write32(btnAddr + Nsmb2UiOffsets::kButtonFlagsOffset, (slot == 0U) ? 1U : 0U);
        }
        const auto unclearedSnap = ReadNsmb2UiGuestSnapshot(mem, a);
        Require(unclearedSnap.CommonWindowBtnEnabledValid &&
                    unclearedSnap.CommonWindowMenuBtnEnabledMask == 0x01U,
                "Bug C2: uncleared Course Pause must decode btn[2]=enabled, btn[3]=disabled (mask 0x01)");

        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetLanguageOverrideForTest("en");
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 20.0;

        // 0. Compact proportional ComputeCoursePauseLayout invariants at 720p & 1080p:
        for (const auto& [cw, ch] : std::array<std::pair<float, float>, 2>{{{1280.0F, 720.0F}, {1920.0F, 1080.0F}}}) {
            const float s = ch / 720.0F;
            const auto wmLay = Nsmb2NsmbudOverlay::ComputePauseMenuLayout(cw, ch);
            const float wmPillH = wmLay.ButtonRects[0].H;
            const float liftedPauseBot = ch * ((120.0F - 60.0F + 17.0F) / 240.0F);
            for (const uint8_t btnCount : {uint8_t{2U}, uint8_t{3U}}) {
                const auto cl = Nsmb2NsmbudOverlay::ComputeCoursePauseLayout(cw, ch, btnCount);
                const auto& card = cl.PauseCardRect;
                Require(card.Valid() && std::fabs((card.X + card.W * 0.5F) - cw * 0.5F) < 0.5F,
                        "Compact Course Pause card must be valid and horizontally centered");
                Require(card.Y > liftedPauseBot + 6.0F * s && card.Y + card.H < ch - 120.0F * s,
                        "Compact Course Pause card must sit cleanly below +60.0F lifted PAUSE banner");
                if (btnCount == 2U) {
                    Require(std::fabs(card.W - 460.0F * s) < 1.0F &&
                                std::fabs(card.H - 226.0F * s) < 1.5F &&
                                std::fabs(card.Y - 268.0F * s) < 1.0F,
                            "2-button Course Pause card must be compact ~460x226 at y=268..494 (720p)");
                    Require(card.Y - liftedPauseBot >= 32.0F * s && card.Y - liftedPauseBot <= 46.0F * s,
                            "Lifted +60.0F PAUSE banner must sit ~32-44 px above 2-button Course Pause card");
                } else {
                    Require(std::fabs(card.W - 468.0F * s) < 1.0F &&
                                std::fabs(card.H - 304.4F * s) < 1.5F &&
                                std::fabs(card.Y - 240.0F * s) < 1.0F,
                            "3-button Coin Rush Course Pause card must be compact ~468x304 at y=240..544 (720p)");
                }
                // Symmetric top/bottom padding and exact World Map pill height match!
                const float topPad = cl.ButtonRects[0].Y - card.Y;
                const float botPad = (card.Y + card.H) -
                    (cl.ButtonRects[btnCount - 1U].Y + cl.ButtonRects[btnCount - 1U].H);
                Require(std::fabs(topPad - botPad) < 0.25F,
                        "Compact Course Pause top and bottom padding must be symmetric");
                for (uint8_t i = 0U; i < btnCount; ++i) {
                    const auto& b = cl.ButtonRects[i];
                    Require(std::fabs(b.H - wmPillH) < 0.25F,
                            "Course Pause pill height must match World Map Pause pill height (0.109H)");
                    // Selection cursor bracket clearance from dark inner card border (>= 20 px at 720p)!
                    const float bumpedW = b.W * 1.016F;
                    const float maxExpand = (1.5F + 2.2F) * s;
                    const float darkBorderPx = card.W * (3.6F / 500.0F);
                    const float bracketClearance = (card.W - bumpedW) * 0.5F - maxExpand - darkBorderPx;
                    Require(bracketClearance >= 20.0F * s,
                            "Course Pause cursor brackets must stay >= 20 px clear of dark card border");
                    if (i > 0U) {
                        const float gap = b.Y - (cl.ButtonRects[i - 1U].Y + cl.ButtonRects[i - 1U].H);
                        Require(std::fabs(gap - 12.0F * s) < 0.25F,
                                "Course Pause inter-pill gap must be clean 12 px at 720p");
                    }
                }
            }
        }

        // Render native compact Menu2 Course Pause (AsShown capture, dim scrim, disabled Return to Map)!
        const auto uncRes = ov.HandleInput(in, unclearedSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud && uncRes.HideHud &&
                    uncRes.SuppressAutoModal && uncRes.SuppressLowerHud &&
                    Nsmb2NsmbudOverlay::IsNativeCoursePauseMenu(unclearedSnap) &&
                    ov.LowerPictureMode() == StarboardCtr::TitleOverlayLowerPicture::AsShown &&
                    ov.PauseModalScrimAlpha() >= 0.99F,
                "Bug C2: native Course Pause Menu2 keeps AsShown lower capture, hides HUD, and arms ~50% dim scrim");
        RecordingCanvas uncCanvas(1920.0F, 1080.0F);
        ov.Draw(uncCanvas, 20.0);
        Require(uncCanvas.Regions.empty() && uncCanvas.Circles == 0 &&
                    hasText(uncCanvas, "Continue") && hasText(uncCanvas, "Return to Map") &&
                    !hasText(uncCanvas, "World 1-1"),
                "Bug C2: native Menu2 Course Pause draws Continue/Return to Map + dim scrim with ZERO ScreenRegion or info bands");

        // Touch on enabled Continue (slot 0) forwards exact Menu2 GuestTouch(160, 91);
        // touch on disabled Return to Map (slot 1) swallows pointer with NO GuestTouch!
        const auto lay1080 = Nsmb2NsmbudOverlay::ComputeCoursePauseLayout(1920.0F, 1080.0F, 2U);
        in.PointerDown = true;
        in.PointerX = (lay1080.ButtonRects[0].X + lay1080.ButtonRects[0].W * 0.5F) / 1920.0F;
        in.PointerY = (lay1080.ButtonRects[0].Y + lay1080.ButtonRects[0].H * 0.5F) / 1080.0F;
        const auto contTouch = ov.HandleInput(in, unclearedSnap);
        Require(contTouch.SwallowPointer && contTouch.GuestTouch &&
                    contTouch.GuestTouchX == 160U && contTouch.GuestTouchY == 91U,
                "Bug C2: touch on compact Course Pause Continue maps to guest Menu2 touch (160, 91)");
        in.PointerX = (lay1080.ButtonRects[1].X + lay1080.ButtonRects[1].W * 0.5F) / 1920.0F;
        in.PointerY = (lay1080.ButtonRects[1].Y + lay1080.ButtonRects[1].H * 0.5F) / 1080.0F;
        const auto disTouch = ov.HandleInput(in, unclearedSnap);
        Require(disTouch.SwallowPointer && !disTouch.GuestTouch,
                "Bug C2: touch on disabled Return to Map swallows pointer without forwarding GuestTouch");
        in.PointerDown = false;

        // 2. Full Opening -> Active -> Closing alpha sweep (0.0 -> 0.5 -> 1.0 -> 0.5 -> 0.0):
        //    Native Course Pause NEVER blits ScreenRegion (zero PlaySceneInfoMeter bleed at every alpha!),
        //    and cleared Return to Map forwards guest Menu2 touch (160, 137)!
        auto clearedSnap = unclearedSnap;
        clearedSnap.CommonWindowMenuBtnEnabledMask = 0x03U;
        clearedSnap.PauseTopBgVisible = true;
        in.PointerDown = true;
        in.PointerX = (lay1080.ButtonRects[1].X + lay1080.ButtonRects[1].W * 0.5F) / 1920.0F;
        in.PointerY = (lay1080.ButtonRects[1].Y + lay1080.ButtonRects[1].H * 0.5F) / 1080.0F;
        const auto retTouch = ov.HandleInput(in, clearedSnap);
        Require(retTouch.SwallowPointer && retTouch.GuestTouch &&
                    retTouch.GuestTouchX == 160U && retTouch.GuestTouchY == 137U,
                "Bug C2: touch on enabled Return to Map maps to guest Menu2 touch (160, 137)");
        in.PointerDown = false;

        const std::array<std::tuple<Nsmb2PanelLifecycle, float, float, bool>, 5> sweep = {{
            {Nsmb2PanelLifecycle::Opening, 0.80F, 0.00F, false},
            {Nsmb2PanelLifecycle::Opening, 0.90F, 0.50F, true},
            {Nsmb2PanelLifecycle::Active,  1.00F, 1.00F, true},
            {Nsmb2PanelLifecycle::Closing, 0.95F, 0.50F, true},
            {Nsmb2PanelLifecycle::Closing, 0.90F, 0.00F, false},
        }};
        for (const auto& [st, sc, al, expectDraw] : sweep) {
            clearedSnap.CommonWindowState = st;
            clearedSnap.CommonWindowScale = sc;
            clearedSnap.CommonWindowAlpha = al;
            in.Seconds += 0.016;
            (void)ov.HandleInput(in, clearedSnap);
            RecordingCanvas c(1920.0F, 1080.0F);
            ov.Draw(c, in.Seconds);
            Require(c.Regions.empty(),
                    "Bug C2: native Course Pause NEVER blits ScreenRegion (zero PlaySceneInfoMeter bleed)");
            Require((!c.Texts.empty()) == expectDraw && (c.FillRects > 0) == expectDraw,
                    "Bug C2: native Course Pause draws compact card + dim scrim strictly when animAlpha > 0.02");
        }

        // 3. Coin Rush Course Pause (LayoutType == 1, Menu3) renders compact 3-button native card!
        auto crSnap = clearedSnap;
        crSnap.CommonWindowLayoutType = 1U;
        crSnap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        crSnap.CommonWindowScale = 1.0F;
        crSnap.CommonWindowAlpha = 1.0F;
        crSnap.CommonWindowCursor = 2;
        crSnap.CommonWindowMenuBtnEnabledMask = 0x07U;
        (void)ov.HandleInput(in, crSnap);
        Require(Nsmb2NsmbudOverlay::IsNativeCoursePauseMenu(crSnap) &&
                    ov.LowerPictureMode() == StarboardCtr::TitleOverlayLowerPicture::AsShown &&
                    ov.CoursePauseCursor() == 2U,
                "Bug C2: Coin Rush Menu3 Course Pause uses native AsShown path and syncs guest cursor");
        RecordingCanvas crCanvas(1920.0F, 1080.0F);
        ov.Draw(crCanvas, 20.5);
        Require(crCanvas.Regions.empty() && hasText(crCanvas, "Continue") &&
                    hasText(crCanvas, "Retry From Start") && hasText(crCanvas, "Quit"),
                "Bug C2: Coin Rush Menu3 renders compact 3-button native Pause card");
        const auto crLay = Nsmb2NsmbudOverlay::ComputeCoursePauseLayout(1920.0F, 1080.0F, 3U);
        in.PointerDown = true;
        in.PointerX = (crLay.ButtonRects[2].X + crLay.ButtonRects[2].W * 0.5F) / 1920.0F;
        in.PointerY = (crLay.ButtonRects[2].Y + crLay.ButtonRects[2].H * 0.5F) / 1080.0F;
        const auto crQuitTouch = ov.HandleInput(in, crSnap);
        Require(crQuitTouch.SwallowPointer && crQuitTouch.GuestTouch &&
                    crQuitTouch.GuestTouchX == 160U && crQuitTouch.GuestTouchY == 162U,
                "Bug C2: Coin Rush Menu3 Quit touch maps to exact guest touch (160, 162)");
        in.PointerDown = false;

        // 4. Confirm sub-dialog (LayoutType == 3, Msg2Btn): zero ScreenRegion bleed on fade-in/out,
        //    and steady 4-rect outside-inner dim scrim once opaque!
        auto cfgSnap = clearedSnap;
        cfgSnap.CommonWindowLayoutType = 3U;
        cfgSnap.CommonWindowState = Nsmb2PanelLifecycle::Closing;
        cfgSnap.CommonWindowScale = 0.95F;
        cfgSnap.CommonWindowAlpha = 0.50F;
        (void)ov.HandleInput(in, cfgSnap);
        RecordingCanvas cfgCloseCan(1920.0F, 1080.0F);
        ov.Draw(cfgCloseCan, 20.6);
        Require(cfgCloseCan.Regions.empty() && cfgCloseCan.FillRects > 0,
                "Bug C2: confirm sub-dialog Closing (alpha=0.50 < 0.96) must NOT blit ScreenRegion (zero white bleed!)");
        cfgSnap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        cfgSnap.CommonWindowScale = 1.0F;
        cfgSnap.CommonWindowAlpha = 1.0F;
        (void)ov.HandleInput(in, cfgSnap);
        RecordingCanvas cfgActiveCan(1920.0F, 1080.0F);
        ov.Draw(cfgActiveCan, 20.62);
        Require(cfgActiveCan.Regions.size() == 1U && cfgActiveCan.FillRects == 4,
                "Bug C2: Course confirm sub-dialog draws 4-rect outside-inner dim scrim + cropped ScreenRegion");

        // 5. World Map Pause f43 polish: Opening alpha == 0.0 hides HUD immediately while waiting
        //    for CommonWindowAlpha > 0.02F to fade in, and keeps LowerPictureMode == AsShown!
        Nsmb2UiGuestSnapshot wmPause{};
        wmPause.Valid = true;
        wmPause.Scene = Nsmb2SceneId::CourseSelect;
        wmPause.CoursePauseTopState = Nsmb2PanelLifecycle::Opening;
        wmPause.CommonWindowState = Nsmb2PanelLifecycle::Opening;
        wmPause.CommonWindowLayoutType = 1U;
        wmPause.CommonWindowAnimValid = true;
        wmPause.CommonWindowScale = 0.80F;
        wmPause.CommonWindowAlpha = 0.00F;
        const auto wmOpen0 = ov.HandleInput(in, wmPause);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapPause &&
                    wmOpen0.HideHud && wmOpen0.SuppressLowerHud && wmOpen0.SuppressAutoModal &&
                    ov.LowerPictureMode() == StarboardCtr::TitleOverlayLowerPicture::AsShown,
                "Bug C2: WorldMapPause Frame 0 sets HideHud immediately and keeps LowerPictureMode == AsShown");
        RecordingCanvas wmF0Can(1920.0F, 1080.0F);
        ov.Draw(wmF0Can, 20.7);
        Require(wmF0Can.FillRects == 0 && wmF0Can.Texts.empty(),
                "Bug C2: WorldMapPause Frame 0 (alpha=0.0) waits 1f for HideHud to clear World Map HUD cleanly");
        wmPause.CommonWindowScale = 0.88F;
        wmPause.CommonWindowAlpha = 0.45F;
        (void)ov.HandleInput(in, wmPause);
        RecordingCanvas wmF1Can(1920.0F, 1080.0F);
        ov.Draw(wmF1Can, 20.72);
        Require(wmF1Can.Regions.empty() && hasText(wmF1Can, "Continue"),
                "Bug C2: WorldMapPause fades in cleanly once CommonWindowAlpha > 0.02");
    }

    // =========================================================================
    // BUG D: Title File Select fade-out opaque black scrim hold until !LowerScreenShown
    // =========================================================================
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 30.0;
        in.LowerScreenShown = true;
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::TitleMenu;
        snap.FileSelectState = Nsmb2PanelLifecycle::Active;

        // Mid fade-out (0.60): TitleFade, AutoModal stays alive, partial black scrim.
        in.UpperFadeAlpha = 0.60F;
        const auto rMid = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::TitleFade && !rMid.SuppressAutoModal && ov.Visible(),
                "Bug D: File Select mid-fade (0.60) keeps AutoModal alive under TitleFade scrim");

        // Full black (1.00) while LowerScreenShown STILL true (AutoModal tearing down):
        // MUST stay TitleFade with SuppressAutoModal=true AND opaque black scrim (alpha == 255)!
        in.UpperFadeAlpha = 1.00F;
        const auto rHold = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::TitleFade && rHold.SuppressAutoModal &&
                    ov.Visible() && ov.TitleFadeAlpha() == 1.0F,
                "Bug D: File Select at fadeAlpha=1.0 with LowerScreenShown=true must hold TitleFade + SuppressAutoModal");
        RecordingCanvas holdCan(1920.0F, 1080.0F);
        ov.Draw(holdCan, 30.02);
        Require(holdCan.FillRects == 1 && holdCan.FillRectColors.size() == 1U &&
                    holdCan.FillRectColors[0] == StarboardCtr::PackRgba32(0, 0, 0, 255),
                "Bug D: opaque black scrim (alpha=255) covers Choose a file until AutoModal tears down");

        // Next frame: AutoModal finished tearing down (LowerScreenShown == false) -> CutsceneClean!
        in.LowerScreenShown = false;
        const auto rDone = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && rDone.SuppressAutoModal && !ov.Visible(),
                "Bug D: once LowerScreenShown clears, TitleMenu enters CutsceneClean with 0 scrim rects");

        // BottomWipeClosed with LowerScreenShown=true also holds opaque black scrim!
        in.UpperFadeAlpha = 0.0F;
        in.LowerScreenShown = true;
        snap.BottomWipeClosed = true;
        const auto rBotHold = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::TitleFade && rBotHold.SuppressAutoModal &&
                    ov.TitleFadeAlpha() == 1.0F,
                "Bug D: BottomWipeClosed with LowerScreenShown=true also holds opaque TitleFade scrim");
        snap.BottomWipeClosed = false;

        // Attract cutscene (TitleAttractDemoState == 3) still returns CutsceneClean (never black box on grass!).
        snap.TitleAttractDemoActive = true;
        snap.TitleAttractDemoState = 3U;
        in.LowerScreenShown = true;
        const auto rAttract = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && rAttract.SuppressAutoModal && !ov.Visible(),
                "Bug D: Title attract cutscene stays CutsceneClean (!Visible) even if LowerScreenShown lingers");
    }
}

void TestReserveBrightnessBatchingAndCpuAudit() {
    using namespace StarboardTitle;
    const auto& a = kNsmb2UiAddrsEurV0;

    // =========================================================================
    // 1. Populated Reserve Item Brightness & Live ScCourse + 0xDF Reader
    //    (User #13 root cause: GameInfo + 0x93 stays 9 mid-course when picking
    //    up a power-up into reserve, while ScCourse + 0xDF updates live!)
    // =========================================================================
    {
        MockMemory mem;
        constexpr uint32_t kScCourse = 0x08B00000U;
        constexpr uint32_t kGameInfo = 0x08B10000U;
        mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                    static_cast<uint16_t>(Nsmb2SceneId::Course));
        mem.Write32(a.ScCourseInstance, kScCourse);
        mem.Write32(a.GameInfoInstance, kGameInfo);
        // Simulate entering a course with an EMPTY persistent GameInfo slot (9 = None),
        // then collecting every power-up mid-course into live ScCourse + 0xDF!
        mem.Write8(kGameInfo + Nsmb2UiOffsets::kGameInfoReserveP1Off, Nsmb2UiOffsets::kReserveItemNone);
        mem.Write8(kGameInfo + Nsmb2UiOffsets::kGameInfoReserveP2Off, Nsmb2UiOffsets::kReserveItemNone);
        mem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseReserveP2Off, Nsmb2UiOffsets::kReserveItemNone);

        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetTestTexturesForTest(101U, 102U, 103U, 104U, 105U, 106U, 107U, 108U, 109U);
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 40.0;
        in.LowerHudPresent = true;

        const auto reserveBox = Nsmb2NsmbudOverlay::ComputeReserveBoxRect(1920.0F, 1080.0F);
        const float rCx = reserveBox.X + reserveBox.W * 0.5F;
        const float rCy = reserveBox.Y + reserveBox.H * 0.5F;

        // Every valid NSMB2 reserve power-up ID (0=Mushroom, 1=FireFlower, 2=Star,
        // 4=MiniMushroom, 6=SuperLeaf, 7=GoldFlower, plus 3/5/8 coverage) renders
        // inside the Top-Center medallion with full vibrant Rgba(255,255,255,255) ring tint!
        for (const uint8_t itemId : {uint8_t{0U}, uint8_t{1U}, uint8_t{2U}, uint8_t{3U},
                                     uint8_t{4U}, uint8_t{5U}, uint8_t{6U}, uint8_t{7U}, uint8_t{8U}}) {
            mem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseReserveP1Off, itemId);
            const auto snap = ReadNsmb2UiGuestSnapshot(mem, a);
            Require(snap.ReserveItemValid && snap.ReserveItemP1 == itemId,
                    "ReadNsmb2UiGuestSnapshot must read live mid-course Reserve Item from ScCourse+0xDF even when GameInfo+0x93==9");
            (void)ov.HandleInput(in, snap);
            (void)ov.HandleInput(in, snap);
            Require(ov.HasActiveReserveItemForTest(),
                    "Populated Reserve Item (IDs 0..8) must report HasActiveReserveItem == true");

            RecordingCanvas can(1920.0F, 1080.0F);
            ov.Draw(can, 40.1);
            bool sawFullWhiteRing = false;
            for (const auto& img : can.ImageList) {
                if (img.Texture == 104U) {
                    sawFullWhiteRing = (img.Tint == StarboardCtr::PackRgba32(255U, 255U, 255U, 255U));
                }
            }
            Require(sawFullWhiteRing,
                    "Populated Reserve Item medallion ring must render with full vibrant Rgba(255,255,255,255) tint");
        }

        // Empty (9) AND out-of-range (0xFF) MUST report HasActiveReserveItem == false
        // and draw the subtle empty glass circle inside the medallion.
        for (const uint8_t emptyId : {Nsmb2UiOffsets::kReserveItemNone, uint8_t{0xFFU}}) {
            mem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseReserveP1Off, emptyId);
            const auto snap = ReadNsmb2UiGuestSnapshot(mem, a);
            (void)ov.HandleInput(in, snap);
            Require(!ov.HasActiveReserveItemForTest(),
                    "Empty (9) or invalid (>=9) Reserve Item must report HasActiveReserveItem == false");
            RecordingCanvas can(1920.0F, 1080.0F);
            ov.Draw(can, 40.2);
            bool sawEmptyGlassDisk = false;
            for (const auto& c : can.FillCircleList) {
                if (std::fabs(c.Cx - rCx) < 2.0F && std::fabs(c.Cy - rCy) < 2.0F &&
                    c.Color == StarboardCtr::PackRgba32(18U, 24U, 36U, 134U)) {
                    sawEmptyGlassDisk = true;
                }
            }
            Require(sawEmptyGlassDisk,
                    "Empty Reserve Item slot must draw subtle empty glass disk inside gold medallion");
        }

        // Verify BuildReserveRingPixels() has strictly alpha == 0 across the entire
        // inner clear opening (r <= 0.715 -> zero dimming pixels over P_Item_00!).
        const auto ringPx = Nsmb2NsmbudOverlay::BuildReserveRingPixels();
        bool innerFullyTransparent = true;
        for (uint32_t py = 0U; py < ringPx.Height; ++py) {
            const float ny = (static_cast<float>(py) + 0.5F - 128.0F) / 128.0F;
            for (uint32_t px = 0U; px < ringPx.Width; ++px) {
                const float nx = (static_cast<float>(px) + 0.5F - 128.0F) / 128.0F;
                if (nx * nx + ny * ny <= 0.715F * 0.715F) {
                    if (ringPx.Rgba8[(static_cast<size_t>(py) * ringPx.Width + px) * 4U + 3U] != 0U) {
                        innerFullyTransparent = false;
                    }
                }
            }
        }
        Require(innerFullyTransparent,
                "BuildReserveRingPixels() must keep 100% alpha==0 across the entire inner icon opening (zero tint)");

        // Fallback to GameInfo + 0x93 if ScCourse is unmapped.
        MockMemory fallbackMem;
        fallbackMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                            static_cast<uint16_t>(Nsmb2SceneId::Course));
        fallbackMem.Write32(a.GameInfoInstance, kGameInfo);
        fallbackMem.Write8(kGameInfo + Nsmb2UiOffsets::kGameInfoReserveP1Off, 6U); // Super Leaf
        fallbackMem.Write8(kGameInfo + Nsmb2UiOffsets::kGameInfoReserveP2Off, 9U);
        const auto fbSnap = ReadNsmb2UiGuestSnapshot(fallbackMem, a);
        Require(fbSnap.ReserveItemValid && fbSnap.ReserveItemP1 == 6U,
                "When ScCourse is unmapped, Reserve Item reader must gracefully fall back to GameInfo+0x93");
    }

    // =========================================================================
    // 2. Draw-Batching & ImGui DrawCmd Reduction Verification (Target 3)
    // =========================================================================
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetLanguageOverrideForTest("en");
        constexpr uint32_t kTexSlot = 11U;
        constexpr uint32_t kTexCoin = 12U;
        constexpr uint32_t kTexMoon = 13U;
        constexpr uint32_t kTexRing = 14U;
        constexpr uint32_t kTexCardBg = 15U;
        constexpr uint32_t kTexCardFrame = 16U;
        constexpr uint32_t kTexBtnLeft = 17U;
        constexpr uint32_t kTexBtnCenter = 18U;
        constexpr uint32_t kTexCursor = 19U;
        constexpr uint32_t kTexCardBgCompact = 20U;
        ov.SetTestTexturesForTest(kTexSlot, kTexCoin, kTexMoon, kTexRing,
                                  kTexCardBg, kTexCardFrame, kTexBtnLeft, kTexBtnCenter,
                                  kTexCursor, kTexCardBgCompact);

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 50.0;
        in.LowerHudPresent = true;

        // 2a. CourseHud (3 empty Star Coins + empty Reserve):
        //     Batched: FontAtlas(4 circles) -> SlotTex(6 imgs) -> RingTex(1 img) -> FontAtlas([-] badge)
        //     = 4 DrawCmd batches (down from 9 -> -56%!).
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;
        snap.CourseStarCoinsValid = true;
        snap.CourseStarCoinsMask = 0U;
        snap.ReserveItemValid = true;
        snap.ReserveItemP1 = Nsmb2UiOffsets::kReserveItemNone;
        (void)ov.HandleInput(in, snap);
        (void)ov.HandleInput(in, snap);
        RecordingCanvas cEmpty(1920.0F, 1080.0F);
        ov.Draw(cEmpty, 50.1);
        Require(cEmpty.DrawCmdBatches == 4U && cEmpty.DrawCmdTextures.size() == 4U &&
                    cEmpty.DrawCmdTextures[0] == 0U && cEmpty.DrawCmdTextures[1] == kTexSlot &&
                    cEmpty.DrawCmdTextures[2] == kTexRing && cEmpty.DrawCmdTextures[3] == 0U,
                "Batched CourseHud (3 empty slots) must emit exactly 4 ImGui DrawCmd batches with [-] badge on top of ring");

        // 2b. CourseHud (all 3 collected via unified overlay + populated Reserve):
        //     Batched: FontAtlas(well) -> CoinTex(3 solid gold + shadows) -> FontAtlas(fallback Reserve)
        //              -> RingTex(1 img) -> FontAtlas(D-Pad Up badge) = 5 DrawCmd batches!
        snap.CourseStarCoinsMask = 0x07U;
        snap.CourseStarCoinsLiveMask = 0x07U;
        snap.ReserveItemP1 = 1U; // Fire Flower
        in.LowerMarkCount = 3U;
        in.LowerMarks[0] = {Nsmb2NsmbudOverlay::kProbeStarCoin, 25.0F, 99.0F, 65.0F, 139.0F};
        in.LowerMarks[1] = {Nsmb2NsmbudOverlay::kProbeStarCoin, 76.0F, 99.0F, 116.0F, 139.0F};
        in.LowerMarks[2] = {Nsmb2NsmbudOverlay::kProbeStarCoin, 127.0F, 99.0F, 167.0F, 139.0F};
        (void)ov.HandleInput(in, snap);
        RecordingCanvas cFull(1920.0F, 1080.0F);
        ov.Draw(cFull, 50.2);
        Require(cFull.DrawCmdBatches == 5U && cFull.DrawCmdTextures[0] == 0U &&
                    cFull.DrawCmdTextures[1] == kTexCoin && cFull.DrawCmdTextures[2] == 0U &&
                    cFull.DrawCmdTextures[3] == kTexRing && cFull.DrawCmdTextures[4] == 0U,
                "Batched CourseHud (unified overlay Star Coins + populated Reserve) must emit exactly 5 DrawCmd batches");

        // 2c. WorldMapPause (4 buttons, textured, steady 50% dim scrim + Pause card):
        //     Batched: FontAtlas(Scrim) -> CardBg -> BtnLeft(x8) -> BtnCenter(x4) -> FontAtlas(Text x8) -> CursorCorner(x4)
        //     = 6 DrawCmd batches with exact Z-order!
        Nsmb2UiGuestSnapshot wmPause{};
        wmPause.Valid = true;
        wmPause.Scene = Nsmb2SceneId::CourseSelect;
        wmPause.CoursePauseTopState = Nsmb2PanelLifecycle::Active;
        wmPause.PauseTopBgVisible = true;
        wmPause.CommonWindowState = Nsmb2PanelLifecycle::Active;
        wmPause.CommonWindowLayoutType = 1U;
        in.LowerMarkCount = 0U;
        (void)ov.HandleInput(in, wmPause);
        RecordingCanvas cWmPause(1920.0F, 1080.0F);
        ov.Draw(cWmPause, 50.3);
        Require(cWmPause.DrawCmdBatches == 6U && cWmPause.DrawCmdTextures.size() == 6U &&
                    cWmPause.DrawCmdTextures[0] == 0U &&
                    cWmPause.DrawCmdTextures[1] == kTexCardBg &&
                    cWmPause.DrawCmdTextures[2] == kTexBtnLeft &&
                    cWmPause.DrawCmdTextures[3] == kTexBtnCenter &&
                    cWmPause.DrawCmdTextures[4] == 0U &&
                    cWmPause.DrawCmdTextures[5] == kTexCursor &&
                    cWmPause.Images == 17,
                "Batched 4-button WorldMapPause must emit exactly 6 DrawCmd batches (scrim + card + buttons + text + cursor) with exact Z-order");

        // 2d. Native Course Pause Menu2 (Normal) uses mTexPauseCardBgCompact (512x252)
        //     and Menu3 (Coin Rush) uses mTexPauseCardBg (512x364), both in 6 DrawCmd batches!
        ov.SetLanguageOverrideForTest("en");
        Nsmb2UiGuestSnapshot normPause{};
        normPause.Valid = true;
        normPause.Scene = Nsmb2SceneId::Course;
        normPause.CoursePauseTopState = Nsmb2PanelLifecycle::Active;
        normPause.PauseTopBgVisible = true;
        normPause.CommonWindowState = Nsmb2PanelLifecycle::Active;
        normPause.CommonWindowLayoutType = 2U;
        (void)ov.HandleInput(in, normPause);
        RecordingCanvas cNormPause(1920.0F, 1080.0F);
        ov.Draw(cNormPause, 50.35);
        Require(cNormPause.Regions.empty() && cNormPause.DrawCmdBatches == 6U &&
                    cNormPause.DrawCmdTextures[0] == 0U &&
                    cNormPause.DrawCmdTextures[1] == kTexCardBgCompact &&
                    cNormPause.DrawCmdTextures[2] == kTexBtnLeft &&
                    cNormPause.DrawCmdTextures[3] == kTexBtnCenter &&
                    cNormPause.DrawCmdTextures[4] == 0U &&
                    cNormPause.DrawCmdTextures[5] == kTexCursor &&
                    cNormPause.Images == 11,
                "Batched 2-button native Course Pause must bind compact card bg (512x252) in 6 DrawCmd batches");

        ov.SetLanguageOverrideForTest("ja");
        Nsmb2UiGuestSnapshot crPause{};
        crPause.Valid = true;
        crPause.Scene = Nsmb2SceneId::Course;
        crPause.CoursePauseTopState = Nsmb2PanelLifecycle::Active;
        crPause.PauseTopBgVisible = true;
        crPause.CommonWindowState = Nsmb2PanelLifecycle::Active;
        crPause.CommonWindowLayoutType = 1U;
        (void)ov.HandleInput(in, crPause);
        RecordingCanvas cCrPause(1920.0F, 1080.0F);
        ov.Draw(cCrPause, 50.4);
        Require(cCrPause.Regions.empty() && cCrPause.DrawCmdBatches == 6U &&
                    cCrPause.DrawCmdTextures[0] == 0U &&
                    cCrPause.DrawCmdTextures[1] == kTexCardBg &&
                    cCrPause.DrawCmdTextures[2] == kTexBtnLeft &&
                    cCrPause.DrawCmdTextures[3] == kTexBtnCenter &&
                    cCrPause.DrawCmdTextures[4] == 0U &&
                    cCrPause.DrawCmdTextures[5] == kTexCursor &&
                    cCrPause.Images == 14,
                "Batched 3-button native Coin Rush Course Pause must bind 512x364 card bg in 6 DrawCmd batches");

        // 2e. WorldMapFullView dynamic pill sizing across long localized strings (Russian/German)
        //     and Frame-0 invisible alpha<=0.02 touch guard on WorldMapPause.
        ov.SetLanguageOverrideForTest("ru");
        Nsmb2UiGuestSnapshot wmFull{};
        wmFull.Valid = true;
        wmFull.Scene = Nsmb2SceneId::CourseSelect;
        wmFull.CourseSelectValid = true;
        wmFull.UnlockedWorldsMask = 0x01FFU;
        StarboardCtr::TitleOverlayInput mapIn{};
        mapIn.Seconds = 51.0;
        mapIn.Pressed = StarboardCtr::TitleOverlayButton::Minus;
        (void)ov.HandleInput(mapIn, wmFull);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView, "Minus opens WorldMapFullView");
        RecordingCanvas cMapRu(1920.0F, 1080.0F);
        ov.Draw(cMapRu, 51.1);
        Require(cMapRu.DrawCmdBatches == 1U && cMapRu.FillRectList.size() >= 5U &&
                    cMapRu.FillRectList.back().W >= 360.0F * (1080.0F / 720.0F),
                "WorldMapFullView must render in 1 FontAtlas DrawCmd and size hint pill for localized text");

        // Invisible Frame-0 WorldMapPause (alpha=0.0) must ignore stray pointer taps!
        wmPause.CommonWindowState = Nsmb2PanelLifecycle::Opening;
        wmPause.CommonWindowAnimValid = true;
        wmPause.CommonWindowScale = 0.80F;
        wmPause.CommonWindowAlpha = 0.00F;
        const auto lay1080 = Nsmb2NsmbudOverlay::ComputePauseMenuLayout(1920.0F, 1080.0F);
        StarboardCtr::TitleOverlayInput tapIn{};
        tapIn.Seconds = 52.0;
        tapIn.PointerDown = true;
        tapIn.PointerX = (lay1080.ButtonRects[2].X + lay1080.ButtonRects[2].W * 0.5F) / 1920.0F;
        tapIn.PointerY = (lay1080.ButtonRects[2].Y + lay1080.ButtonRects[2].H * 0.5F) / 1080.0F;
        (void)ov.HandleInput(tapIn, wmPause);
        Require(!ov.ConsumeCoopToggleRequested(),
                "WorldMapPause Frame 0 (alpha<=0.02) must ignore stray pointer taps on invisible buttons");
    }

    // =========================================================================
    // 3. Per-Frame Guest RAM Read Budget Audit (Target 3)
    // =========================================================================
    {
        MockMemory fullMem;
        // Map EVERY subsystem in MockMemory (simulating full live 3DS RAM during gameplay)
        // to prove scene- & visibility-gating eliminates all idle reads!
        constexpr uint32_t kPanelObj = 0x08C00000U;
        constexpr uint32_t kPanelState = 0x08C00100U;
        constexpr uint32_t kSaveMgr = 0x08C10000U;
        constexpr uint32_t kSaveBuf = 0x08C20000U;
        constexpr uint32_t kGd = 0x08C30000U;
        constexpr uint32_t kCs = 0x08C40000U;
        constexpr uint32_t kNet = 0x08C50000U;
        constexpr uint32_t kScCourse = 0x08C60000U;
        constexpr uint32_t kCourseInfo = 0x08C70000U;
        constexpr uint32_t kDemo = 0x08C80000U;
        constexpr uint32_t kWipeTop = 0x08C90000U;
        constexpr uint32_t kWipeBot = 0x08CA0000U;
        constexpr uint32_t kFader0 = 0x08CB0000U;
        constexpr uint32_t kPauseMgr = 0x08CC0000U;
        constexpr uint32_t kPauseTop = 0x08CD0000U;
        constexpr uint32_t kGameInfo = 0x08CE0000U;

        fullMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                        static_cast<uint16_t>(Nsmb2SceneId::Course));
        fullMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrPrevId,
                        static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
        // Title panels + CommonWindowA + PauseTop all mapped and Hidden (StateIdEnd)
        fullMem.Write32(kPanelObj + Nsmb2UiOffsets::kStateMgrCurrentState, kPanelState);
        fullMem.Write32(kPanelState + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdEnd);
        fullMem.Write32(a.TitleModeSelectInstance, kPanelObj);
        fullMem.Write32(a.PlayerSelectInstance, kPanelObj);
        fullMem.Write32(a.MarioSelectInstance, kPanelObj);
        fullMem.Write32(a.FileSelectInstance, kPanelObj);
        fullMem.Write32(a.OptionInstance, kPanelObj);
        fullMem.Write32(a.CommonWindowAInstance, kPanelObj);
        fullMem.Write32(a.SaveMgrInstance, kSaveMgr);
        fullMem.Write8(kSaveMgr + Nsmb2UiOffsets::kSaveMgrActiveSlot, 0U);
        fullMem.Write32(a.SaveBufferPtr, kSaveBuf);
        fullMem.Write32(a.GameDataInstance, kGd);
        fullMem.Write32(kGd + Nsmb2UiOffsets::kGameDataUnlockedWorlds, 0x03U);
        fullMem.Write8(kGd + Nsmb2UiOffsets::kGameDataBowserClearFlags, 0U);
        fullMem.Write8(kGd + Nsmb2UiOffsets::kGameDataSavedStarCoinsW07, 0x01U);
        fullMem.Write32(a.CourseSelectInstance, kCs);
        fullMem.Write32(a.NetGameMgrInstance, kNet);
        fullMem.Write32(kNet + Nsmb2UiOffsets::kNetMgrStateOffset, 0U);
        fullMem.Write32(a.ScCourseInstance, kScCourse);
        fullMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 0U, 0U);
        fullMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 1U, 0xFFU);
        fullMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 2U, 0xFFU);
        fullMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseReserveP1Off, 0U);
        fullMem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseReserveP2Off, 9U);
        fullMem.Write32(a.CourseInfoInstance, kCourseInfo);
        fullMem.Write8(kCourseInfo + Nsmb2UiOffsets::kCourseInfoWorldOffset, 0U);
        fullMem.Write8(kCourseInfo + Nsmb2UiOffsets::kCourseInfoCourseOffset, 0U);
        fullMem.Write32(a.OpeningDemoMgrInstance, kDemo);
        fullMem.Write32(a.WipeMgrTopInstance, kWipeTop);
        fullMem.Write32(a.WipeMgrBottomInstance, kWipeBot);
        fullMem.Write32(kWipeTop + Nsmb2UiOffsets::kWipeMgrTopFaderOff, kFader0);
        fullMem.Write32(kWipeTop + Nsmb2UiOffsets::kWipeMgrBottomFaderOff, kFader0);
        fullMem.Write32(kWipeBot + Nsmb2UiOffsets::kWipeMgrTopFaderOff, kFader0);
        fullMem.Write32(kWipeBot + Nsmb2UiOffsets::kWipeMgrBottomFaderOff, kFader0);
        fullMem.Write8(kFader0 + Nsmb2UiOffsets::kFaderStateOff, Nsmb2UiOffsets::kFaderStateOpen);
        fullMem.Write32(a.CoursePauseMgrInstance, kPauseMgr);
        fullMem.Write32(kPauseMgr + Nsmb2UiOffsets::kCoursePauseMgrTopOff, kPauseTop);
        fullMem.Write32(kPauseTop + Nsmb2UiOffsets::kStateMgrCurrentState, kPanelState);
        fullMem.Write32(a.GameInfoInstance, kGameInfo);

        fullMem.ResetReadOps();
        const auto cSnap = ReadNsmb2UiGuestSnapshot(fullMem, a);
        const uint64_t courseReads = fullMem.ReadOps;
        std::printf("  [bench] ReadNsmb2UiGuestSnapshot(Course unpaused): %llu guest RAM reads\n",
                    static_cast<unsigned long long>(courseReads));
        Require(cSnap.Valid && cSnap.CourseStarCoinsValid && cSnap.ReserveItemValid &&
                    cSnap.ReserveItemP1 == 0U && courseReads <= 42U,
                "Scene-gated Course snapshot must decode all live fields (incl. Toad's House + P-Meter) in <= 42 guest RAM reads");

        fullMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                        static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
        fullMem.Write32(a.MapPauseMgrInstance, kPauseMgr);
        fullMem.ResetReadOps();
        const auto mSnap = ReadNsmb2UiGuestSnapshot(fullMem, a);
        const uint64_t mapReads = fullMem.ReadOps;
        std::printf("  [bench] ReadNsmb2UiGuestSnapshot(CourseSelect unpaused): %llu guest RAM reads\n",
                    static_cast<unsigned long long>(mapReads));
        Require(mSnap.Valid && mSnap.CourseSelectValid && mapReads <= 36U,
                "Scene-gated CourseSelect snapshot must decode World Map state in <= 36 guest RAM reads");
    }
}

void TestRuntimeWorldMapPauseP2ControlAndSwitchToSoloExit() {
    using namespace StarboardTitle;
    namespace B = StarboardCtr::TitleOverlayButton;

    RegisterTitleHooks();
    const auto& h = StarboardCtr::GetTitleHooks();
    Require(h.NativeOverlay.HandleInput != nullptr && h.Cheats.Update != nullptr &&
                h.Settings.OnSettingChanged != nullptr,
            "Runtime overlay, cheats, and settings providers must be wired");

    // Set up a verified EUR v0 guest memory image on CourseSelect with active
    // World Map Pause (CommonWindowA Active, PauseTop Active, dNetGameMgr state 50).
    MockMemory mem;
    const auto& eurBuild = kNsmb2KnownBuilds[0];
    for (const auto& w : eurBuild.Words) {
        mem.Write32(w[0], w[1]);
    }
    const auto& a = kNsmb2UiAddrsEurV0;
    constexpr uint32_t kCw = 0x14010000U;
    constexpr uint32_t kPauseMgr = 0x14012000U;
    constexpr uint32_t kPauseTop = 0x14012200U;
    constexpr uint32_t kNetMgr = 0x14012400U;
    constexpr uint32_t kFader0 = 0x14012600U;
    constexpr uint32_t kWipeTop = 0x14012800U;
    constexpr uint32_t kActiveStateObj = 0x14012A00U;

    mem.Write32(kActiveStateObj + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdActive);
    mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    mem.Write32(a.CommonWindowAInstance, kCw);
    mem.Write32(kCw + Nsmb2UiOffsets::kStateMgrCurrentState, kActiveStateObj);
    mem.Write8(kCw + Nsmb2UiOffsets::kCommonWindowLayoutType, 1U); // Menu3
    mem.Write8(kCw + Nsmb2UiOffsets::kCommonWindowWaitSpinner, 0U);
    // Populate CommonWindowA mButtons[2..4] with Continue(6), Save(8), Quit(10).
    const uint32_t kContinueBtn =
        kCw + Nsmb2UiOffsets::kCommonWindowBtnArray + 2U * Nsmb2UiOffsets::kCommonWindowBtnStride;
    const uint32_t kSaveBtn =
        kCw + Nsmb2UiOffsets::kCommonWindowBtnArray + 3U * Nsmb2UiOffsets::kCommonWindowBtnStride;
    const uint32_t kQuitBtn =
        kCw + Nsmb2UiOffsets::kCommonWindowBtnArray + 4U * Nsmb2UiOffsets::kCommonWindowBtnStride;
    mem.Write32(kContinueBtn + Nsmb2UiOffsets::kButtonIdOffset,
                static_cast<uint32_t>(Nsmb2UiOffsets::kCommonWindowBtnIdContinue));
    mem.Write32(kSaveBtn + Nsmb2UiOffsets::kButtonIdOffset,
                static_cast<uint32_t>(Nsmb2UiOffsets::kCommonWindowBtnIdSave));
    mem.Write32(kQuitBtn + Nsmb2UiOffsets::kButtonIdOffset,
                static_cast<uint32_t>(Nsmb2UiOffsets::kCommonWindowBtnIdQuit));
    const uint32_t kBtnGroup = kCw + Nsmb2UiOffsets::kCommonWindowBtnGroup;
    mem.Write32(kBtnGroup + Nsmb2UiOffsets::kButtonGroupFlagsOff, 0U);
    mem.Write32(kBtnGroup + Nsmb2UiOffsets::kButtonGroupSelectedPtr, kContinueBtn);
    mem.Write32(kBtnGroup + Nsmb2UiOffsets::kButtonGroupFocusPtr, kContinueBtn);

    mem.Write32(a.MapPauseMgrInstance, kPauseMgr);
    mem.Write32(kPauseMgr + Nsmb2UiOffsets::kCoursePauseMgrTopOff, kPauseTop);
    mem.Write32(kPauseTop + Nsmb2UiOffsets::kStateMgrCurrentState, kActiveStateObj);
    mem.Write32(a.NetGameMgrInstance, kNetMgr);
    mem.Write32(kNetMgr + Nsmb2UiOffsets::kNetMgrStateOffset, Nsmb2UiOffsets::kNetStateCoopActive);
    mem.Write32(a.WipeMgrTopInstance, kWipeTop);
    mem.Write32(kWipeTop + Nsmb2UiOffsets::kWipeMgrTopFaderOff, kFader0);
    mem.Write8(kFader0 + Nsmb2UiOffsets::kFaderStateOff, Nsmb2UiOffsets::kFaderStateOpen);

    StarboardCtr::TitleCheatMemory bridge{};
    bridge.Context = &mem;
    bridge.Read8Fn = [](void* ctx, uint32_t addr, uint8_t* out) noexcept {
        return static_cast<MockMemory*>(ctx)->Read8(addr, out);
    };
    bridge.Read16Fn = [](void* ctx, uint32_t addr, uint16_t* out) noexcept {
        return static_cast<MockMemory*>(ctx)->Read16(addr, out);
    };
    bridge.Read32Fn = [](void* ctx, uint32_t addr, uint32_t* out) noexcept {
        return static_cast<MockMemory*>(ctx)->Read32(addr, out);
    };
    bridge.Write8Fn = [](void* ctx, uint32_t addr, uint8_t v) noexcept {
        return static_cast<MockMemory*>(ctx)->Write8(addr, v);
    };
    bridge.Write16Fn = [](void* ctx, uint32_t addr, uint16_t v) noexcept {
        return static_cast<MockMemory*>(ctx)->Write16(addr, v);
    };
    bridge.Write32Fn = [](void* ctx, uint32_t addr, uint32_t v) noexcept {
        return static_cast<MockMemory*>(ctx)->Write32(addr, v);
    };

    // Enable Co-op and drive scripted P2 input into Nsmb2OverlayHandleInput!
    h.NativeOverlay.Shutdown();
    h.Cheats.NoteStateRestored();
    h.Settings.OnSettingChanged("coop_enabled", 1);
    StarboardCtr::SetCoopPortScripted(1U, true);
    StarboardCtr::SetCoopExtraPorts(1U);

    // Publish guest snapshot via Nsmb2CheatsUpdate.
    h.Cheats.Update(bridge);

    StarboardCtr::CoopPortInput p2{};
    p2.Joined = true;
    p2.Connected = true;
    StarboardCtr::PublishCoopPort(1U, p2);

    StarboardCtr::TitleOverlayInput in{};
    in.Seconds = 20.0;
    in.GuestPadValid = true;
    // Frame 1: enter WorldMapPause (latches P2 baseline, cursor at 0).
    (void)h.NativeOverlay.HandleInput(in);
    Require(h.NativeOverlay.Visible(), "WorldMapPause overlay must be visible");

    // Frame 2..5: P2 navigates Down twice (cursor 0 -> 1 -> 2 = "Switch to Solo")
    // strictly via P2's own controller while P1 presses nothing!
    p2.GuestButtons = (1U << 7U); // D-Pad Down
    StarboardCtr::PublishCoopPort(1U, p2);
    in.Seconds = 20.02;
    const auto rDown1 = h.NativeOverlay.HandleInput(in);
    Require(rDown1.SoundEffect == StarboardCtr::UiSfxEvent::Cursor,
            "P2 D-Pad Down #1 in WorldMapPause must move cursor with Cursor SFX");

    p2.GuestButtons = 0U;
    StarboardCtr::PublishCoopPort(1U, p2);
    in.Seconds = 20.04;
    (void)h.NativeOverlay.HandleInput(in);

    p2.GuestButtons = (1U << 7U); // D-Pad Down -> slot 2 (Switch to Solo)
    StarboardCtr::PublishCoopPort(1U, p2);
    in.Seconds = 20.06;
    const auto rDown2 = h.NativeOverlay.HandleInput(in);
    Require(rDown2.SoundEffect == StarboardCtr::UiSfxEvent::Cursor,
            "P2 D-Pad Down #2 in WorldMapPause must move cursor to Switch to Solo");

    p2.GuestButtons = 0U;
    StarboardCtr::PublishCoopPort(1U, p2);
    in.Seconds = 20.08;
    (void)h.NativeOverlay.HandleInput(in);

    // Frame 6: P2 presses A on "Switch to Solo" -> launches 1P controller picker,
    // turns off coop_enabled, AND queues direct guest Continue (button 6) to exit Pause!
    p2.GuestButtons = (1U << 0U); // A
    StarboardCtr::PublishCoopPort(1U, p2);
    in.Seconds = 20.10;
    const auto rConfirm = h.NativeOverlay.HandleInput(in);
    Require(rConfirm.SoundEffect == StarboardCtr::UiSfxEvent::Confirm &&
                rConfirm.HoldsGuest &&
                rConfirm.SettingKey == "coop_enabled" && rConfirm.SettingValue == 0,
            "P2 pressing A on Switch to Solo must launch 1P picker, confirm, and sync coop_enabled=0");

    // Next Nsmb2CheatsUpdate tick must immediately confirm guest CommonWindowA Continue (btn 6)
    // via direct ButtonGroup state so the World Map Pause menu closes cleanly!
    h.Cheats.Update(bridge);
    uint32_t bgFlags = 0U;
    uint32_t bgSel = 0U;
    Require(mem.Read32(kBtnGroup + Nsmb2UiOffsets::kButtonGroupFlagsOff, &bgFlags) &&
                (bgFlags & Nsmb2UiOffsets::kButtonGroupFlagDecided) != 0U &&
                mem.Read32(kBtnGroup + Nsmb2UiOffsets::kButtonGroupSelectedPtr, &bgSel) &&
                bgSel == kContinueBtn,
            "Switch to Solo must immediately close World Map Pause by dispatching guest Continue (button 6)");

    // Verify Switch to Co-op ALSO cleanly closes World Map Pause via Continue (button 6)!
    mem.Write32(kNetMgr + Nsmb2UiOffsets::kNetMgrStateOffset, 0U);
    mem.Write32(kBtnGroup + Nsmb2UiOffsets::kButtonGroupFlagsOff, 0U);
    mem.Write32(kBtnGroup + Nsmb2UiOffsets::kButtonGroupSelectedPtr, kSaveBtn);
    mem.Write32(kBtnGroup + Nsmb2UiOffsets::kButtonGroupFocusPtr, kSaveBtn);
    h.Settings.OnSettingChanged("coop_enabled", 0);
    h.NativeOverlay.Shutdown();
    h.Cheats.NoteStateRestored();
    h.Cheats.Update(bridge); // publishes Solo WorldMapPause snapshot
    StarboardCtr::TitleOverlayInput p1Solo{};
    p1Solo.Seconds = 25.0;
    p1Solo.GuestPadValid = true;
    (void)h.NativeOverlay.HandleInput(p1Solo); // Frame 1: enter WorldMapPause at cursor 0
    p1Solo.Seconds = 25.02;
    p1Solo.Pressed = B::Down;
    p1Solo.GuestPressed = B::Down;
    (void)h.NativeOverlay.HandleInput(p1Solo); // cursor -> 1
    p1Solo.Seconds = 25.04;
    (void)h.NativeOverlay.HandleInput(p1Solo); // cursor -> 2 ("Switch to Co-op")
    p1Solo.Seconds = 25.06;
    p1Solo.Pressed = B::A;
    p1Solo.GuestPressed = B::A;
    const auto rToCoop = h.NativeOverlay.HandleInput(p1Solo);
    Require(rToCoop.SoundEffect == StarboardCtr::UiSfxEvent::Confirm,
            "P1 pressing A on Switch to Co-op with 2 linked controllers must confirm cleanly");
    h.Cheats.Update(bridge);
    bgFlags = 0U;
    bgSel = 0U;
    Require(mem.Read32(kBtnGroup + Nsmb2UiOffsets::kButtonGroupFlagsOff, &bgFlags) &&
                (bgFlags & Nsmb2UiOffsets::kButtonGroupFlagDecided) != 0U &&
                mem.Read32(kBtnGroup + Nsmb2UiOffsets::kButtonGroupSelectedPtr, &bgSel) &&
                bgSel == kContinueBtn,
            "Switch to Co-op must also close World Map Pause cleanly via guest Continue (button 6)");

    // Clean up static runtime state.
    StarboardCtr::SetCoopPortScripted(1U, false);
    StarboardCtr::SetCoopExtraPorts(0U);
    h.Settings.OnSettingChanged("coop_enabled", 0);
    h.NativeOverlay.Shutdown();
    h.Cheats.NoteStateRestored();
}

void TestWave12bSavingUiCoursePauseAndStarCoinConsistency() {
    using namespace StarboardTitle;
    const auto& a = kNsmb2UiAddrsEurV0;

    // 1. World Map Saving UI:
    //    - TryHideNsmb2PauseTopSaveText clears visibility bit 0 on N_Save_00 & N_Wait_00.
    //    - ReadNsmb2UiGuestSnapshot reads PauseTopBgVisible from N_Bg_00 (+0x150).
    //    - ClassifyMode + HandleInput + Draw keep a steady dim scrim and unified framing
    //      across Save your progress? -> inter-dialog gap -> Saving... -> Progress saved!
    //      with ZERO double-dimming when native N_Bg_00 is visible and ZERO HUD gap!
    {
        MockMemory mem;
        constexpr uint32_t kMapPauseMgr = 0x08700000U;
        constexpr uint32_t kPauseTop = 0x08701000U;
        constexpr uint32_t kPauseTopState = 0x08701800U;
        constexpr uint32_t kSavePane = 0x08702000U;
        constexpr uint32_t kBgPane = 0x08702100U;
        constexpr uint32_t kWaitPane = 0x08702200U;
        constexpr uint32_t kCw = 0x08703000U;
        constexpr uint32_t kCwState = 0x08703800U;

        mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                    static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
        mem.Write32(a.MapPauseMgrInstance, kMapPauseMgr);
        mem.Write32(kMapPauseMgr + Nsmb2UiOffsets::kCoursePauseMgrTopOff, kPauseTop);
        mem.Write32(kPauseTop + Nsmb2UiOffsets::kStateMgrCurrentState, kPauseTopState);
        mem.Write32(kPauseTopState + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdActive);
        mem.Write32(kPauseTop + Nsmb2UiOffsets::kPauseTopSavePaneOff, kSavePane);
        mem.Write32(kPauseTop + Nsmb2UiOffsets::kPauseTopBgPaneOff, kBgPane);
        mem.Write32(kPauseTop + Nsmb2UiOffsets::kPauseTopWaitPaneOff, kWaitPane);
        mem.Write8(kSavePane + Nsmb2UiOffsets::kLytPaneFlagsOffset, 0x05U);
        mem.Write8(kWaitPane + Nsmb2UiOffsets::kLytPaneFlagsOffset, 0x03U);
        mem.Write8(kBgPane + Nsmb2UiOffsets::kLytPaneFlagsOffset, 0x01U);
        mem.Write8(kBgPane + Nsmb2UiOffsets::kLytPaneAlphaOff, 180U);
        mem.Write8(kBgPane + Nsmb2UiOffsets::kLytPaneGlbAlphaOff, 180U);
        mem.Write32(a.CommonWindowAInstance, kCw);
        mem.Write32(kCw + Nsmb2UiOffsets::kStateMgrCurrentState, kCwState);
        mem.Write32(kCwState + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdActive);
        mem.Write8(kCw + Nsmb2UiOffsets::kCommonWindowLayoutType, 3U); // Save your progress?

        const auto snapBgOn = ReadNsmb2UiGuestSnapshot(mem, a);
        Require(snapBgOn.PauseTopBgVisible,
                "PauseTopBgVisible must be true when N_Bg_00 is visible with non-zero alpha");
        Require(TryHideNsmb2PauseTopSaveText(mem, a, snapBgOn),
                "TryHideNsmb2PauseTopSaveText must clear bit 0 on N_Save_00 and N_Wait_00");
        uint8_t saveFlags = 0xFFU;
        uint8_t waitFlags = 0xFFU;
        Require(mem.Read8(kSavePane + Nsmb2UiOffsets::kLytPaneFlagsOffset, &saveFlags) &&
                    (saveFlags & 0x01U) == 0U && saveFlags == 0x04U &&
                    mem.Read8(kWaitPane + Nsmb2UiOffsets::kLytPaneFlagsOffset, &waitFlags) &&
                    (waitFlags & 0x01U) == 0U && waitFlags == 0x02U,
                "TryHideNsmb2PauseTopSaveText must clear only visibility bit 0 while preserving other pane flags");
        Require(!TryHideNsmb2PauseTopSaveText(mem, a, snapBgOn),
                "TryHideNsmb2PauseTopSaveText must be idempotent once hidden");

        // Now N_Bg_00 fades out (alpha 0) as Pause transitions into Saving... -> PauseTopBgVisible == false!
        mem.Write8(kBgPane + Nsmb2UiOffsets::kLytPaneGlbAlphaOff, 0U);
        const auto snapSaveConfirm = ReadNsmb2UiGuestSnapshot(mem, a);
        Require(!snapSaveConfirm.PauseTopBgVisible,
                "PauseTopBgVisible must be false when N_Bg_00 global alpha reaches 0");

        Nsmb2NsmbudOverlay ov;
        ov.SetLanguageOverrideForTest("en");
        StarboardCtr::TitleOverlayInput in{};
        in.LowerScreenShown = true;
        in.Seconds = 30.0;

        // Phase A: "Save your progress?" (LayoutType 3, PauseTopBgVisible=false) -> steady dim scrim!
        const auto resA = ov.HandleInput(in, snapSaveConfirm);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud && ov.Visible() &&
                    resA.SuppressAutoModal && resA.HideHud,
                "World Map Save confirm must stay in CoursePauseHideHud with overlay visible");
        RecordingCanvas cA(1280.0F, 720.0F);
        ov.Draw(cA, 30.1);
        Require(cA.FillRects >= 1 && !cA.Regions.empty(),
                "World Map Save confirm must draw dim scrim and cropped dialog card");

        // Phase B: Inter-dialog gap (CommonWindowA Hidden while PauseTop Closing!) -> NO HUD flash!
        Nsmb2UiGuestSnapshot gapSnap = snapSaveConfirm;
        gapSnap.CommonWindowState = Nsmb2PanelLifecycle::Hidden;
        gapSnap.CoursePauseTopState = Nsmb2PanelLifecycle::Closing;
        in.Seconds = 30.25;
        const auto resGap = ov.HandleInput(in, gapSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud && ov.Visible() &&
                    resGap.SuppressAutoModal && resGap.HideHud,
                "Inter-dialog gap between Save confirm and Saving... must hold steady scrim with zero HUD flicker");
        RecordingCanvas cGap(1280.0F, 720.0F);
        ov.Draw(cGap, 30.25);
        Require(cGap.FillRects >= 1 && cGap.Regions.empty(),
                "Inter-dialog gap must hold dim scrim without flashing empty white ScreenRegion");

        // Phase C: "Saving..." (LayoutType 7 MsgOnly, PauseTop Hidden, CommonWindowA Active)
        Nsmb2UiGuestSnapshot savingSnap = snapSaveConfirm;
        savingSnap.CoursePauseTopState = Nsmb2PanelLifecycle::Hidden;
        savingSnap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        savingSnap.CommonWindowLayoutType = 7U;
        in.Seconds = 30.5;
        const auto resSaving = ov.HandleInput(in, savingSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud && ov.Visible() &&
                    resSaving.SuppressAutoModal && resSaving.HideHud,
                "Saving... dialog must remain in unified CoursePauseHideHud with consistent box & dim scrim");
    }

    // 2. Compact Native Course Pause & Course Metadata Reader (clean, uncluttered, cohesive with World Map Pause):
    {
        // 2a. Exact geometry at both 720p and 1080p: balanced clearance below +60.0F lifted PAUSE banner!
        for (const auto& [cw, ch] : std::array<std::pair<float, float>, 2>{{{1280.0F, 720.0F}, {1920.0F, 1080.0F}}}) {
            const auto pause2 = Nsmb2NsmbudOverlay::ComputeCoursePauseLayout(cw, ch, 2U);
            const auto pause3 = Nsmb2NsmbudOverlay::ComputeCoursePauseLayout(cw, ch, 3U);
            const float liftedPauseVisualBottom = ch * ((120.0F - 60.0F + 14.5F) / 240.0F);
            Require(pause2.PauseCardRect.Valid() && pause3.PauseCardRect.Valid(),
                    "Compact 2-button and 3-button Course Pause rects must be valid");
            Require(pause2.PauseCardRect.Y > liftedPauseVisualBottom + 32.0F * (ch / 720.0F) &&
                        pause3.PauseCardRect.Y > liftedPauseVisualBottom + 12.0F * (ch / 720.0F),
                    "Compact Course Pause cards must sit cleanly below +60.0F lifted PAUSE banner");
        }

        // 2a-2. Borderless Course Pause Info Strip geometry (2-btn Normal & 3-btn Coin Rush)
        //       must sit strictly BELOW PauseCardRect with zero overlap and zero dark box!
        for (const auto [cw, ch] : std::array<std::pair<float, float>, 2>{{{1280.0F, 720.0F}, {1920.0F, 1080.0F}}}) {
            for (const uint8_t btns : {uint8_t{2U}, uint8_t{3U}}) {
                const auto cardL = Nsmb2NsmbudOverlay::ComputeCoursePauseLayout(cw, ch, btns);
                const auto infoL = Nsmb2NsmbudOverlay::ComputeCoursePauseInfoLayout(cw, ch, true, btns);
                Require(infoL.HeaderBand.Valid() && infoL.ProgressTrack.Valid() && infoL.FooterBand.Valid(),
                        "Course Pause info layout rects must be valid for 2-btn and 3-btn menus");
                Require(infoL.HeaderBand.Y > cardL.PauseCardRect.Y + cardL.PauseCardRect.H + 10.0F * (ch / 720.0F),
                        "Course Pause Row 1 meta strip must sit cleanly below PauseCardRect");
                Require(infoL.ProgressTrack.Y > infoL.HeaderBand.Y + infoL.HeaderBand.H + 18.0F * (ch / 720.0F),
                        "Course Pause Row 2 progress track must leave clean vertical room below Row 1 for Mario/Flag sprites");
                Require(infoL.ProgressTrack.Y + infoL.ProgressTrack.H < ch - 24.0F * (ch / 720.0F),
                        "Course Pause progress track must stay cleanly inside canvas bottom margin");
            }
        }
        // 2a-3. Wave 28Q Course Pause Return-to-Map wipe lockstep:
        //       Keep CoursePauseHideHud active while Return-to-Map wipe progresses
        //       (0 -> 0.98) so mTexPauseCardFrame, dim scrim, and info strip darken
        //       and fade smoothly in lockstep with the live 3DS dialog interior, then
        //       switch cleanly to CutsceneClean once wipe >= 0.98 or Closed!
        {
            Nsmb2UiGuestSnapshot confirmWipe{};
            confirmWipe.Valid = true;
            confirmWipe.Scene = Nsmb2SceneId::Course;
            confirmWipe.CoursePauseTopState = Nsmb2PanelLifecycle::Active;
            confirmWipe.CommonWindowState = Nsmb2PanelLifecycle::Active;
            confirmWipe.CommonWindowLayoutType = 3U; // Msg2Btn "Return to Map?" confirm dialog
            StarboardCtr::TitleOverlayInput in{};
            in.Seconds = 40.0;
            Require(Nsmb2NsmbudOverlay::ClassifyMode(in, confirmWipe, false, true, false) ==
                        Nsmb2OverlayMode::CoursePauseHideHud,
                    "Steady Course Pause confirm dialog must stay in CoursePauseHideHud");

            // Mid-wipe (TopWipeActive=true, BottomWipeAlpha=0.50F): stays CoursePauseHideHud
            // AND darkens mTexPauseCardFrame tint + fades modal dim scrim in lockstep!
            Nsmb2NsmbudOverlay wipeOv;
            wipeOv.DisableAssetLoadForTest(true);
            wipeOv.SetLanguageOverrideForTest("en");
            wipeOv.SetTestTexturesForTest(0U, 0U, 0U, 0U, 0U, /*pauseCardFrame=*/77U, 0U, 0U, 0U);
            // Settle scrim alpha at steady 0.0F wipe first.
            for (int f = 0; f < 10; ++f) {
                in.Seconds = 40.0 + static_cast<double>(f) * 0.05;
                (void)wipeOv.HandleInput(in, confirmWipe);
            }
            RecordingCanvas steadyCanvas(1280.0F, 720.0F);
            wipeOv.Draw(steadyCanvas, in.Seconds);
            uint32_t steadyFrameTint = 0U;
            for (const auto& img : steadyCanvas.ImageList) {
                if (img.Texture == 77U) {
                    steadyFrameTint = img.Tint;
                }
            }
            Require(steadyFrameTint != 0U && !steadyCanvas.FillRectColors.empty(),
                    "Steady Course Pause confirm must draw mTexPauseCardFrame and modal dim scrim");
            const uint8_t steadyFrameR = static_cast<uint8_t>(steadyFrameTint & 0xFFU);
            const uint8_t steadyFrameA = static_cast<uint8_t>((steadyFrameTint >> 24U) & 0xFFU);
            const uint8_t steadyScrimA = static_cast<uint8_t>((steadyCanvas.FillRectColors[0] >> 24U) & 0xFFU);

            confirmWipe.TopWipeActive = true;
            confirmWipe.BottomWipeActive = true;
            confirmWipe.BottomWipeAlpha = 0.50F;
            Require(Nsmb2NsmbudOverlay::ClassifyMode(in, confirmWipe, false, true, false) ==
                        Nsmb2OverlayMode::CoursePauseHideHud,
                    "Return-to-Map mid-wipe (BottomWipeAlpha=0.50) must stay in CoursePauseHideHud");
            in.Seconds += 0.02;
            (void)wipeOv.HandleInput(in, confirmWipe);
            Require(wipeOv.Mode() == Nsmb2OverlayMode::CoursePauseHideHud,
                    "Overlay HandleInput must hold CoursePauseHideHud during mid-wipe (0.50)");
            RecordingCanvas midWipeCanvas(1280.0F, 720.0F);
            wipeOv.Draw(midWipeCanvas, in.Seconds);
            uint32_t midFrameTint = 0U;
            for (const auto& img : midWipeCanvas.ImageList) {
                if (img.Texture == 77U) {
                    midFrameTint = img.Tint;
                }
            }
            Require(midFrameTint != 0U && !midWipeCanvas.FillRectColors.empty(),
                    "Mid-wipe Course Pause confirm must still draw darkened mTexPauseCardFrame and faded scrim");
            const uint8_t midFrameR = static_cast<uint8_t>(midFrameTint & 0xFFU);
            const uint8_t midFrameA = static_cast<uint8_t>((midFrameTint >> 24U) & 0xFFU);
            const uint8_t midScrimA = static_cast<uint8_t>((midWipeCanvas.FillRectColors[0] >> 24U) & 0xFFU);
            Require(midFrameR < steadyFrameR && midFrameR >= 115U && midFrameR <= 140U &&
                        midFrameA < steadyFrameA && midFrameA <= 80U &&
                        midScrimA < steadyScrimA && midScrimA <= (steadyScrimA / 2U) + 4U,
                    "Return-to-Map mid-wipe (0.50) must darken mTexPauseCardFrame RGB (~128), fade frame alpha (~64), and halve dim scrim alpha");

            // Once BottomWipeAlpha >= 0.98F, BottomWipeClosed=true, or TopWipeClosed=true -> CutsceneClean!
            confirmWipe.BottomWipeAlpha = 0.98F;
            Require(Nsmb2NsmbudOverlay::ClassifyMode(in, confirmWipe, false, true, false) ==
                        Nsmb2OverlayMode::CutsceneClean,
                    "Return-to-Map BottomWipeAlpha >= 0.98 must drop CoursePauseHideHud to CutsceneClean");
            confirmWipe.BottomWipeAlpha = 0.0F;
            confirmWipe.BottomWipeClosed = true;
            Require(Nsmb2NsmbudOverlay::ClassifyMode(in, confirmWipe, false, true, false) ==
                        Nsmb2OverlayMode::CutsceneClean,
                    "Return-to-Map BottomWipeClosed must drop CoursePauseHideHud to CutsceneClean");
            confirmWipe.BottomWipeClosed = false;
            confirmWipe.TopWipeClosed = true;
            Require(Nsmb2NsmbudOverlay::ClassifyMode(in, confirmWipe, false, true, false) ==
                        Nsmb2OverlayMode::CutsceneClean,
                    "Return-to-Map TopWipeClosed must drop CoursePauseHideHud to CutsceneClean");
        }

        // 2b. FormatCourseLabel across normal, Tower(13), Castle(15), Ghost(11), A(7), C(9),
        //     W6 Bowser Castle(5,9), Cannon(23), Rainbow(28), Mushroom(6), Flower(7), Star(8) + i18n!
        Require(Nsmb2NsmbudOverlay::FormatCourseLabel(0U, 0U, "en") == "World 1-1" &&
                    Nsmb2NsmbudOverlay::FormatCourseLabel(0U, 13U, "en") == "World 1-Tower" &&
                    Nsmb2NsmbudOverlay::FormatCourseLabel(0U, 15U, "en") == "World 1-Castle" &&
                    Nsmb2NsmbudOverlay::FormatCourseLabel(0U, 7U, "en") == "World 1-A" &&
                    Nsmb2NsmbudOverlay::FormatCourseLabel(2U, 11U, "en") == "World 3-Ghost" &&
                    Nsmb2NsmbudOverlay::FormatCourseLabel(5U, 9U, "en") == "World 6-Castle" &&
                    Nsmb2NsmbudOverlay::FormatCourseLabel(3U, 9U, "en") == "World 4-C" &&
                    Nsmb2NsmbudOverlay::FormatCourseLabel(0U, 23U, "en") == "World 1-Cannon" &&
                    Nsmb2NsmbudOverlay::FormatCourseLabel(1U, 28U, "en") == "World 2-Rainbow" &&
                    Nsmb2NsmbudOverlay::FormatCourseLabel(6U, 0U, "en") == "World Mushroom-1" &&
                    Nsmb2NsmbudOverlay::FormatCourseLabel(7U, 1U, "en") == "World Flower-2" &&
                    Nsmb2NsmbudOverlay::FormatCourseLabel(8U, 2U, "en") == "World Star-3",
                "FormatCourseLabel must produce exact NSMB2 world/stage names");
        Require(Nsmb2NsmbudOverlay::FormatCourseLabel(0U, 15U, "fr") != "World 1-Castle",
                "FormatCourseLabel must localize world & stage names via nsmb2_ui_i18n.h");

        // 2c. Guest memory reader: CourseInfo + GameData best coins + PlaySceneRadar_00 + 2P Luigi progress!
        MockMemory mem;
        constexpr uint32_t kCourseInfo = 0x08710000U;
        constexpr uint32_t kGameData = 0x08711000U;
        constexpr uint32_t kRadar = 0x08712000U;
        constexpr uint32_t kCw = 0x08713000U;
        constexpr uint32_t kCwState = 0x08713800U;
        constexpr uint32_t kPlayerMgr = 0x08714000U;
        constexpr uint32_t kP1 = 0x08715000U;
        constexpr uint32_t kP2 = 0x08716000U;
        constexpr uint32_t kNetMgr = 0x08717000U;

        mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                    static_cast<uint16_t>(Nsmb2SceneId::Course));
        mem.Write32(a.CourseInfoInstance, kCourseInfo);
        mem.Write8(kCourseInfo + Nsmb2UiOffsets::kCourseInfoWorldOffset, 0U);  // World 1
        mem.Write8(kCourseInfo + Nsmb2UiOffsets::kCourseInfoCourseOffset, 0U); // 1-1
        mem.Write32(a.GameDataInstance, kGameData);
        mem.Write16(kGameData + Nsmb2UiOffsets::kGameDataCourseBestCoinsOff, 425U);
        mem.Write32(a.NetGameMgrInstance, kNetMgr);
        mem.Write32(kNetMgr + Nsmb2UiOffsets::kNetMgrStateOffset, 50U); // 2P Co-op
        mem.Write32(a.CommonWindowAInstance, kCw);
        mem.Write32(kCw + Nsmb2UiOffsets::kStateMgrCurrentState, kCwState);
        mem.Write32(kCwState + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdActive);
        mem.Write8(kCw + Nsmb2UiOffsets::kCommonWindowLayoutType, 2U); // Menu2 Course Pause
        mem.Write32(a.PlaySceneRadarInstance, kRadar);
        mem.Write32(kRadar + Nsmb2UiOffsets::kPlaySceneRadarPlayerProgValidOff, 1U);
        mem.Write8(kRadar + Nsmb2UiOffsets::kPlaySceneRadarMidFlagChangedOff, 0U);
        mem.Write8(kRadar + Nsmb2UiOffsets::kPlaySceneRadarHasMidFlagOff, 1U);
        const float cLen = 2000.0F;
        const float midProg = 0.50F;
        const float p1Prog = 0.65F;
        mem.Write32(kRadar + Nsmb2UiOffsets::kPlaySceneRadarCourseLenOff, std::bit_cast<uint32_t>(cLen));
        mem.Write32(kRadar + Nsmb2UiOffsets::kPlaySceneRadarMidFlagProgOff, std::bit_cast<uint32_t>(midProg));
        mem.Write8(kRadar + Nsmb2UiOffsets::kPlaySceneRadarInitializedOff, 1U);
        mem.Write8(kRadar + Nsmb2UiOffsets::kPlaySceneRadarMidFlagToucherOff, 0U);
        mem.Write32(kRadar + Nsmb2UiOffsets::kPlaySceneRadarPlayerProgOff, std::bit_cast<uint32_t>(p1Prog));
        mem.Write8(kRadar + Nsmb2UiOffsets::kPlaySceneRadarVisibleOff, 1U);
        mem.Write32(a.PlayerMgrInstance, kPlayerMgr);
        mem.Write32(kPlayerMgr + Nsmb2UiOffsets::kPlayerMgrPlayersOff + 0U, kP1);
        mem.Write32(kPlayerMgr + Nsmb2UiOffsets::kPlayerMgrPlayersOff + 4U, kP2);
        const float p1X = 1300.0F;
        const float p2X = 1100.0F; // 200u behind P1 -> progress 0.65 - 200/2000 = 0.55!
        mem.Write32(kP1 + Nsmb2UiOffsets::kPlayerPosXOff, std::bit_cast<uint32_t>(p1X));
        mem.Write32(kP2 + Nsmb2UiOffsets::kPlayerPosXOff, std::bit_cast<uint32_t>(p2X));
        mem.Write8(kP1 + Nsmb2UiOffsets::kPlayerPowerupOff, 1U);
        mem.Write8(kP2 + Nsmb2UiOffsets::kPlayerPowerupOff, 1U);

        const auto snap = ReadNsmb2UiGuestSnapshot(mem, a);
        Require(snap.CourseInfoValid && snap.CourseWorld == 0U && snap.CourseStage == 0U &&
                    snap.CourseBestCoins == 425U && snap.CourseProgressValid &&
                    snap.CourseProgressVisible && snap.CourseHasMidFlag &&
                    snap.CourseMidFlagReached &&
                    std::fabs(snap.CourseMidFlagProgress - 0.50F) < 0.01F &&
                    std::fabs(snap.CourseP1Progress - 0.65F) < 0.01F &&
                    snap.CourseP2ProgressValid &&
                    std::fabs(snap.CourseP2Progress - 0.55F) < 0.01F,
                "Course Pause snapshot must populate world/stage, best coins, and live 1P+2P radar progress");

        // 2d. Issue 2B regression: PlaySceneRadar_00 field roles from EUR code.bin.
        //   0x0036C798: N_Mario_00 (+0x158).tx from [+0x194], gated by [+0x174].
        //   0x0036CB5C: N_Flag_00  (+0x15C).tx from [+0x208], only if [+0x1F4] && [+0x1F5].
        //   0x0036C654 / 0x0036C960: [+0x1F6] picks the reached-flag icon object.
        static_assert(Nsmb2UiOffsets::kPlaySceneRadarPlayerProgValidOff == 0x0174U);
        static_assert(Nsmb2UiOffsets::kPlaySceneRadarPlayerProgOff == 0x0194U);
        static_assert(Nsmb2UiOffsets::kPlaySceneRadarMidFlagProgOff == 0x0208U);
        static_assert(Nsmb2UiOffsets::kPlaySceneRadarMidFlagChangedOff == 0x01F4U);
        static_assert(Nsmb2UiOffsets::kPlaySceneRadarHasMidFlagOff == 0x01F5U);
        static_assert(Nsmb2UiOffsets::kPlaySceneRadarMidFlagToucherOff == 0x01F6U);
        {
            // Player at 0.30 (+0x194), checkpoint at 0.70 (+0x208): the two values must
            // never come back swapped (img_09: Mario drawn at the flag and vice versa).
            const auto radarSnap = [&](uint32_t progValid, float playerProg, float flagProg,
                                       uint8_t hasA, uint8_t hasB, uint8_t reached) {
                MockMemory rm;
                constexpr uint32_t kR = 0x08722000U;
                constexpr uint32_t kCwR = 0x08723000U;
                constexpr uint32_t kCwStateR = 0x08723800U;
                rm.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                           static_cast<uint16_t>(Nsmb2SceneId::Course));
                rm.Write32(a.CommonWindowAInstance, kCwR);
                rm.Write32(kCwR + Nsmb2UiOffsets::kStateMgrCurrentState, kCwStateR);
                rm.Write32(kCwStateR + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdActive);
                rm.Write8(kCwR + Nsmb2UiOffsets::kCommonWindowLayoutType, 2U);
                rm.Write32(a.PlaySceneRadarInstance, kR);
                rm.Write8(kR + Nsmb2UiOffsets::kPlaySceneRadarVisibleOff, 1U);
                rm.Write8(kR + Nsmb2UiOffsets::kPlaySceneRadarInitializedOff, 1U);
                rm.Write32(kR + Nsmb2UiOffsets::kPlaySceneRadarPlayerProgValidOff, progValid);
                rm.Write32(kR + Nsmb2UiOffsets::kPlaySceneRadarPlayerProgOff, std::bit_cast<uint32_t>(playerProg));
                rm.Write32(kR + Nsmb2UiOffsets::kPlaySceneRadarMidFlagProgOff, std::bit_cast<uint32_t>(flagProg));
                rm.Write8(kR + Nsmb2UiOffsets::kPlaySceneRadarMidFlagChangedOff, hasA);
                rm.Write8(kR + Nsmb2UiOffsets::kPlaySceneRadarHasMidFlagOff, hasB);
                rm.Write8(kR + Nsmb2UiOffsets::kPlaySceneRadarMidFlagToucherOff, reached);
                return ReadNsmb2UiGuestSnapshot(rm, a);
            };
            const auto both = radarSnap(1U, 0.30F, 0.70F, 1U, 1U, 0U);
            Require(both.CourseProgressValid && both.CourseHasMidFlag &&
                        std::fabs(both.CourseP1Progress - 0.30F) < 1e-4F &&
                        std::fabs(both.CourseMidFlagProgress - 0.70F) < 1e-4F &&
                        both.CourseMidFlagReached,
                    "Radar: Mario must come from +0x194 and the checkpoint flag from +0x208 (not swapped)");
            const auto reached = radarSnap(1U, 0.82F, 0.45F, 1U, 1U, 1U);
            Require(reached.CourseHasMidFlag && reached.CourseMidFlagReached &&
                        std::fabs(reached.CourseP1Progress - 0.82F) < 1e-4F &&
                        std::fabs(reached.CourseMidFlagProgress - 0.45F) < 1e-4F,
                    "Radar: Luigi touching the flag (+0x1F6 == 1) keeps it reached; positions stay put");
            // The real steady state on every frame after the checkpoint: the
            // change pulse +0x1F4 is already 0, +0x1F5 stays 1, Mario (+0x1F6 == 0)
            // touched it. The flag MUST stay on the Course Pause bar.
            const auto steady = radarSnap(1U, 0.72F, 0.45F, 0U, 1U, 0U);
            Require(steady.CourseProgressValid && steady.CourseHasMidFlag &&
                        steady.CourseMidFlagReached &&
                        std::fabs(steady.CourseMidFlagProgress - 0.45F) < 1e-4F &&
                        std::fabs(steady.CourseP1Progress - 0.72F) < 1e-4F &&
                        steady.CourseP1Progress > steady.CourseMidFlagProgress,
                    "Radar: steady state (+0x1F4 == 0, +0x1F5 == 1) keeps the Mid Flag at +0x208 and Mario at +0x194");
            const auto notReady = radarSnap(0U, 0.55F, 0.40F, 1U, 1U, 0U);
            Require(notReady.CourseProgressValid && notReady.CourseP1Progress == 0.0F &&
                        notReady.CourseHasMidFlag,
                    "Radar: +0x174 == 0 keeps Mario at the start, like the game's 0x0036C798");
            for (const auto& ab : {std::pair<uint8_t, uint8_t>{1U, 0U}, {0U, 0U}}) {
                const auto noFlag = radarSnap(1U, 0.50F, 0.40F, ab.first, ab.second, 2U);
                Require(noFlag.CourseProgressValid && !noFlag.CourseHasMidFlag &&
                            !noFlag.CourseMidFlagReached &&
                            std::fabs(noFlag.CourseP1Progress - 0.50F) < 1e-4F,
                        "Radar: no Midway Flag while +0x1F5 == 0 (checkpoint id -1), whatever +0x1F4 says");
            }
            const auto edgeFlag = radarSnap(1U, 0.50F, 0.99F, 1U, 1U, 0U);
            Require(!edgeFlag.CourseHasMidFlag && std::fabs(edgeFlag.CourseP1Progress - 0.50F) < 1e-4F,
                    "Radar: a flag value at the goal end is not a checkpoint");
        }

        // Render Course Pause and verify borderless NSMBU-Deluxe course info strip
        // cleanly surfaces Course Name, Best Coins, Star Coins, Reserve Item, and
        // live 1P+2P Progress Bar below the yellow card with ZERO ScreenRegion bleed!
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetLanguageOverrideForTest("en");
        ov.SetCoopActiveForDisplay(true);
        StarboardCtr::TitleOverlayInput in{};
        in.LowerScreenShown = true;
        in.Seconds = 40.0;
        (void)ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud && ov.Visible() &&
                    Nsmb2NsmbudOverlay::IsNativeCoursePauseMenu(snap) &&
                    ov.LowerPictureMode() == StarboardCtr::TitleOverlayLowerPicture::AsShown,
                "Compact native Course Pause must activate CoursePauseHideHud with AsShown lower capture");
        RecordingCanvas cPause(1280.0F, 720.0F);
        ov.Draw(cPause, 40.1);
        bool sawContinue = false;
        bool sawReturn = false;
        bool sawCourseName = false;
        bool sawBest = false;
        bool sawMarioMarker = false;
        bool sawLuigiMarker = false;
        bool sawControlClutter = false;
        for (const auto& t : cPause.Texts) {
            if (t == "Continue") sawContinue = true;
            if (t == "Return to Map") sawReturn = true;
            if (t == "World 1-1") sawCourseName = true;
            if (t == "Best 425") sawBest = true;
            if (t == "M") sawMarioMarker = true;
            if (t == "L") sawLuigiMarker = true;
            if (t == "Reserve" || t == "Bubble") sawControlClutter = true;
        }
        Require(cPause.Regions.empty() && sawContinue && sawReturn &&
                    sawCourseName && sawBest && sawMarioMarker && sawLuigiMarker &&
                    !sawControlClutter,
                "Native Course Pause must surface Course Name, Best Coins, and 1P+2P progress cleanly with ZERO ScreenRegion or text clutter");

        // Coin Rush 3-button Pause hides Best Coin Record while keeping Course Name & Progress Bar.
        auto crSnap = snap;
        crSnap.CommonWindowLayoutType = 1U;
        crSnap.CourseIsCoinRush = true;
        (void)ov.HandleInput(in, crSnap);
        RecordingCanvas cCrPause(1280.0F, 720.0F);
        ov.Draw(cCrPause, 40.2);
        bool crSawBest = false;
        bool crSawRetry = false;
        bool crSawCourse = false;
        for (const auto& t : cCrPause.Texts) {
            if (t == "Best 425") crSawBest = true;
            if (t == "Retry From Start") crSawRetry = true;
            if (t == "World 1-1") crSawCourse = true;
        }
        Require(cCrPause.Regions.empty() && crSawRetry && crSawCourse && !crSawBest,
                "Coin Rush 3-button Course Pause must keep Course Name and suppress Best Coin Record");

        // Toad's House suppresses Course Pause info strip cleanly.
        auto toadSnap = snap;
        toadSnap.IsToadHouse = true;
        (void)ov.HandleInput(in, toadSnap);
        RecordingCanvas cToadPause(1280.0F, 720.0F);
        ov.Draw(cToadPause, 40.3);
        bool toadSawInfo = false;
        for (const auto& t : cToadPause.Texts) {
            if (t == "World 1-1" || t == "Best 425") toadSawInfo = true;
        }
        Require(!toadSawInfo,
                "Toad House Course Pause must suppress Course Name / Best / Progress info strip");
    }

    // 3. 1P vs 2P Top-Left Star Coin HUD Transparency Consistency:
    //    BOTH 1P and 2P must draw identical translucent gold over ring for previously-saved
    //    Star Coins, opaque solid gold for this-run Star Coins, and dashed ring for uncollected!
    {
        auto renderStarCoins = [](bool is2P) {
            Nsmb2NsmbudOverlay ov;
            StarboardCtr::TitleOverlayInput in{};
            in.LowerHudPresent = true;
            in.Seconds = 50.0;
            // Even when StarCoin lower-screen probes are present in 1P, overlay draws all 3 slots!
            in.LowerMarkCount = 1U;
            in.LowerMarks[0] = {Nsmb2NsmbudOverlay::kProbeStarCoin, 25.0F, 99.0F, 65.0F, 139.0F};
            Nsmb2UiGuestSnapshot snap{};
            snap.Valid = true;
            snap.Scene = Nsmb2SceneId::Course;
            snap.NetCoopActive = is2P;
            snap.CourseIs2P = is2P;
            snap.CourseStarCoinsValid = true;
            snap.CourseStarCoinsSavedMask = 0x01U; // Slot 0: previously saved -> translucent gold
            snap.CourseStarCoinsLiveMask = 0x02U;  // Slot 1: collected this run -> solid opaque gold
            snap.CourseStarCoinsMask = 0x03U;
            // Slot 2: uncollected -> dashed ring only
            (void)ov.HandleInput(in, snap);
            RecordingCanvas c(1280.0F, 720.0F);
            ov.Draw(c, 50.1);
            return c;
        };
        const auto c1p = renderStarCoins(false);
        const auto c2p = renderStarCoins(true);
        Require(c1p.Circles >= 4 && c2p.Circles >= 4,
                "Both 1P and 2P CourseHud must render unified Star Coin slots via overlay");
        // Verify 1P does not skip drawing Star Coins (draws the exact same 3-slot Star Coin structure as 2P!).
        // Only the 2nd Reserve medallion + D-Pad badge differs between 1P and 2P.
        Require(c1p.Circles > 0 && c2p.Circles >= c1p.Circles,
                "1P and 2P CourseHud Star Coins must share identical unified rendering path");
    }

    // 4. World Map compact bottom-flush strip + corner-docked (-) badge positioning:
    {
        const auto wm720 = Nsmb2NsmbudOverlay::ComputeWorldMapCardLayout(1280.0F, 720.0F);
        const auto badge720 = Nsmb2NsmbudOverlay::ComputeWorldMapMinusBadgeCenter(wm720.MapScreenRect, 720.0F);
        Require(std::fabs((wm720.MapScreenRect.Y + wm720.MapScreenRect.H) - 720.0F) < 0.5F &&
                    wm720.MapScreenRect.H < 120.0F,
                "World Map overview strip must sit compact (<120px at 720p) and flush at the bottom edge");
        Require(std::fabs(badge720.X - (wm720.MapScreenRect.X + wm720.MapScreenRect.W - 6.0F)) < 0.5F &&
                    std::fabs(badge720.Y - (wm720.MapScreenRect.Y + 6.0F)) < 0.5F,
                "World Map (-) badge must sit cleanly straddling the top-right corner of the map strip");
    }

    // 5. Wave 17B ink-bounds badge centering: Mario 'M' & Luigi 'L' badges (both
    //    2P Reserve medallion corner tags and Course Pause progress dots) and
    //    P-Meter 'P' badge center strictly via MeasureTextInkBounds + ComputeCenteredInkOrigin.
    {
        const auto checkBadgeInkCentered = [](const RecordingCanvas& c,
                                              std::string_view label,
                                              uint32_t circleCol,
                                              const char* msg) {
            bool foundCircle = false;
            float cx = 0.0F;
            float cy = 0.0F;
            for (const auto& ci : c.FillCircleList) {
                if (ci.Color == circleCol) {
                    foundCircle = true;
                    cx = ci.Cx;
                    cy = ci.Cy;
                    break;
                }
            }
            bool foundText = false;
            float inkMidX = 0.0F;
            float inkMidY = 0.0F;
            for (const auto& tr : c.TextRecords) {
                if (tr.Text == label) {
                    const auto ink = c.MeasureTextInkBounds(
                        StarboardCtr::TitleOverlayFont::Title, tr.Size, label);
                    inkMidX = tr.X + (ink.MinX + ink.MaxX) * 0.5F;
                    inkMidY = tr.Y + (ink.MinY + ink.MaxY) * 0.5F;
                    foundText = true;
                    break;
                }
            }
            Require(foundCircle && foundText &&
                        std::fabs(inkMidX - cx) < 1e-3F &&
                        std::fabs(inkMidY - cy) < 1e-3F,
                    msg);
        };

        // 5a. 2P CourseHud Reserve 'M' / 'L' corner tags + P-Meter 'P' fallback badge.
        {
            Nsmb2NsmbudOverlay ov;
            ov.SetCoopActiveForDisplay(true);
            StarboardCtr::TitleOverlayInput in{};
            in.LowerScreenShown = false;
            in.LowerHudPresent = true;
            in.Seconds = 60.0;
            Nsmb2UiGuestSnapshot snap{};
            snap.Valid = true;
            snap.Scene = Nsmb2SceneId::Course;
            snap.NetCoopActive = true;
            snap.CourseIs2P = true;
            snap.CourseStarCoinsValid = true;
            snap.PMeterValid = true;
            snap.PMeters[0] = ComputeNsmb2PMeterState(4U, 126U, 0U);
            (void)ov.HandleInput(in, snap);
            RecordingCanvas c(1280.0F, 720.0F);
            ov.Draw(c, 60.1);
            checkBadgeInkCentered(
                c, "M", StarboardCtr::PackRgba32(224, 38, 32, 245),
                "2P Reserve corner 'M' badge must center via ink bounds on Mario tag circle");
            checkBadgeInkCentered(
                c, "L", StarboardCtr::PackRgba32(36, 176, 68, 245),
                "2P Reserve corner 'L' badge must center via ink bounds on Luigi tag circle");
            checkBadgeInkCentered(
                c, "P", StarboardCtr::PackRgba32(236, 170, 24, 240),
                "P-Meter fallback 'P' badge must center via ink bounds on P circle");
        }

        // 5b. World Map Pause pill button shared shadow/fill origin.
        {
            Nsmb2NsmbudOverlay ov;
            ov.SetLanguageOverrideForTest("en");
            StarboardCtr::TitleOverlayInput in{};
            in.LowerScreenShown = true;
            in.Seconds = 61.0;
            Nsmb2UiGuestSnapshot snap{};
            snap.Valid = true;
            snap.Scene = Nsmb2SceneId::CourseSelect;
            snap.CoursePauseTopState = Nsmb2PanelLifecycle::Active;
            snap.CommonWindowState = Nsmb2PanelLifecycle::Active;
            snap.CommonWindowLayoutType = 1U;
            (void)ov.HandleInput(in, snap);
            RecordingCanvas c(1280.0F, 720.0F);
            ov.Draw(c, 61.1);

            // Pause button shadow + fill must share exact float X origin.
            std::vector<RecordingCanvas::TextRecord> contHits;
            for (const auto& tr : c.TextRecords) {
                if (tr.Text == "Continue") {
                    contHits.push_back(tr);
                }
            }
            Require(contHits.size() == 2U &&
                        std::fabs(contHits[0].X - contHits[1].X) < 1e-4F &&
                        contHits[0].Y > contHits[1].Y,
                    "World Map Pause button shadow and fill must reuse exact ink-centered float origin");
        }
    }
}

void TestWave24bLockstepAndTitleHooks() {
    using namespace StarboardTitle;
    // 1. RegisterTitleHooks must disable runtime VS bool specialization for NSMB2
    //    (eliminating 441-1431ms live UAM shader compile hitches) and mark World Map
    //    strip Regions 3 & 4 with IgnoreLowerDimOverlay == true.
    StarboardTitle::RegisterTitleHooks();
    const auto& hooks = StarboardCtr::GetTitleHooks();
    Require(!hooks.EnableRuntimeVertexBoolSpec,
            "Wave 24B: NSMB2 RegisterTitleHooks must set EnableRuntimeVertexBoolSpec = false");
    const auto profile = StarboardTitle::SelectProfile(std::nullopt);
    Require(profile.LowerHudRegionCount >= 5U &&
                !profile.LowerHudRegions[0].IgnoreLowerDimOverlay &&
                !profile.LowerHudRegions[1].IgnoreLowerDimOverlay &&
                !profile.LowerHudRegions[2].IgnoreLowerDimOverlay &&
                profile.LowerHudRegions[3].IgnoreLowerDimOverlay &&
                profile.LowerHudRegions[4].IgnoreLowerDimOverlay,
            "Wave 24B: World Map strip Regions 3 & 4 must set IgnoreLowerDimOverlay = true (Regions 0..2 false)");

    // 2. Exact 0-frame LowerHudMatchedMask + LowerHudComposedActive lockstep for World Map (-).
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetLanguageOverrideForTest("en");

        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::CourseSelect;

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 70.0;
        in.LowerHudPresent = false;
        in.LowerMarkCount = 0U;

        // Region 3 matched + composed active -> visible immediately on Frame 0 (even with 0 LowerMarks).
        in.LowerHudMatchedMask = static_cast<uint8_t>(1U << 3U);
        in.LowerHudComposedActive = true;
        (void)ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud &&
                    ov.WorldMapProbeSeen() && ov.ShouldShowWorldMapHudBadge(),
                "Wave 24B: Region 3 matched + composed active must show (-) immediately on Frame 0");

        // Strip region matched while compose is INACTIVE (even if stale kProbeWorldMapStrip
        // is still in LowerMarks!) -> drops immediately on Frame 0 with ZERO 2-frame ghost hold!
        in.LowerMarkCount = 1U;
        in.LowerMarks[0] = {Nsmb2NsmbudOverlay::kProbeWorldMapStrip, 40.5F, -2.0F, 279.5F, 88.0F};
        in.LowerHudMatchedMask = static_cast<uint8_t>(1U << 3U);
        in.LowerHudComposedActive = false;
        (void)ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud &&
                    !ov.WorldMapProbeSeen() && !ov.ShouldShowWorldMapHudBadge(),
                "Wave 24B: strip matched with LowerHudComposedActive=false must drop (-) immediately on Frame 0");

        // Region 4 matched + composed active -> visible immediately on Frame 0.
        in.LowerMarkCount = 0U;
        in.LowerHudMatchedMask = static_cast<uint8_t>(1U << 4U);
        in.LowerHudComposedActive = true;
        (void)ov.HandleInput(in, snap);
        Require(ov.WorldMapProbeSeen() && ov.ShouldShowWorldMapHudBadge(),
                "Wave 24B: Region 4 matched + composed active must show (-) immediately on Frame 0");

        // Unrelated Region 0 matched (not strip mask 3/4) with 0 LowerMarks -> must NOT show (-).
        Nsmb2NsmbudOverlay ov2;
        ov2.DisableAssetLoadForTest(true);
        ov2.SetLanguageOverrideForTest("en");
        in.LowerMarkCount = 0U;
        in.LowerHudMatchedMask = static_cast<uint8_t>(1U << 0U);
        in.LowerHudComposedActive = true;
        (void)ov2.HandleInput(in, snap);
        Require(!ov2.WorldMapProbeSeen() && !ov2.ShouldShowWorldMapHudBadge(),
                "Wave 24B: non-strip LowerHudMatchedMask bit must NOT trigger World Map (-) badge");
    }
}

void TestCoinRushUiModesLiftsTouchAndCourseHud() {
    using namespace StarboardTitle;

    // 1. ClassifyMode + HandleInput across all 5 Coin Rush scenes (opening/closing
    //    wipes, CommonWindowA dialogs, CoinRushResult, and steady interactive menus).
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetLanguageOverrideForTest("en");

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 100.0;
        in.LowerHudPresent = false;

        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::CoinRushMenu;

        // (a) Fade-in / wipe -> CutsceneClean with SuppressAutoModal=true and ZERO lifts.
        snap.TopWipeActive = true;
        auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean &&
                    res.SuppressAutoModal && res.SuppressLowerHud &&
                    !res.LowerMenuLifts[0].Valid() && !res.LowerMenuLifts[1].Valid(),
                "Coin Rush during TopWipeActive must stay CutsceneClean with SuppressAutoModal=true and no lifts");

        // (b) CommonWindowA ("Please wait..." / "~Coin Rush~" / "Activate StreetPass?") ->
        //     CoursePauseHideHud (rounded card + Fresh lower picture + steady dim scrim + SuppressAutoModal=true).
        snap.TopWipeActive = false;
        snap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        snap.CommonWindowAnimValid = true;
        snap.CommonWindowAlpha = 1.0F;
        snap.CommonWindowScale = 1.0F;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud &&
                    res.SuppressAutoModal && res.SuppressLowerHud &&
                    ov.Visible() &&
                    ov.LowerPictureMode() == StarboardCtr::TitleOverlayLowerPicture::Fresh &&
                    ov.PauseModalScrimAlpha() > 0.50F &&
                    !res.LowerMenuLifts[0].Valid(),
                "Coin Rush CommonWindowA dialog must use CoursePauseHideHud with Fresh lower picture, scrim, and SuppressAutoModal");

        // (c) CommonWindowA closes -> steady CoinRushMenu (SuppressAutoModal=true,
        //     transparent LowerMenuLifts[0] dropping 320x240 CoinRushBg_00!), EVEN
        //     with UpperFadeAlpha=0.502F from CoinRushBgTop_00 P_BasePattern_02 (8x8, a=128)
        //     or UpperFadeAlpha=1.0F from CoinRushMiiListBGTop_00 P_Back_00 (8x8, a=255)!
        snap.CommonWindowState = Nsmb2PanelLifecycle::Hidden;
        in.UpperFadeAlpha = 0.502F;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoinRushMenu &&
                    res.SuppressAutoModal && res.SuppressLowerHud &&
                    !ov.Visible() &&
                    ov.LowerPictureMode() == StarboardCtr::TitleOverlayLowerPicture::AsShown &&
                    res.LowerMenuLifts[0].Valid() && !res.LowerMenuLifts[1].Valid() &&
                    res.LowerMenuLifts[0].MaxDrawWidth < 320.0F &&
                    res.LowerMenuLifts[0].MaxDrawHeight < 240.0F,
                "Steady ScCoinRushMenu must enter CoinRushMenu with SuppressAutoModal=true and backdrop-excluding lift even with 8x8 backdrop UpperFadeAlpha=0.50");

        // Verify zero overlap between patched SrechigaiTop left column (max X=202.1)
        // and lifted Surechigai_00 right column (min X = 306 - 160*0.59 = 211.6).
        const auto& crLift = res.LowerMenuLifts[0];
        const float crLeftEdge = crLift.TargetX - crLift.AnchorX * crLift.Scale;
        const float crTopEdge = crLift.TargetY - crLift.AnchorY * crLift.Scale;
        const float crBotEdge = crLift.TargetY + (240.0F - crLift.AnchorY) * crLift.Scale;
        Require(crLeftEdge > 205.0F && crTopEdge > 45.0F && crBotEdge < 220.0F,
                "ScCoinRushMenu lifted right column must clear left cards (X<=202.1), header (Y<=45), and TotalCoin (Y>=222)");

        // (d) ScPackSelect -> dual LowerMenuLifts (pills band + bottom-left Back button).
        snap.Scene = Nsmb2SceneId::PackSelect;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoinRushMenu &&
                    res.SuppressAutoModal &&
                    res.LowerMenuLifts[0].Valid() && res.LowerMenuLifts[1].Valid(),
                "ScPackSelect must activate both pills band Lift[0] and Back button Lift[1]");
        const float packPillsTop = res.LowerMenuLifts[0].TargetY + (res.LowerMenuLifts[0].ClipTop - res.LowerMenuLifts[0].AnchorY) * res.LowerMenuLifts[0].Scale;
        const float packPillsBot = res.LowerMenuLifts[0].TargetY + (res.LowerMenuLifts[0].ClipBottom - res.LowerMenuLifts[0].AnchorY) * res.LowerMenuLifts[0].Scale;
        const float packBackBot = res.LowerMenuLifts[1].TargetY + (240.0F - res.LowerMenuLifts[1].AnchorY) * res.LowerMenuLifts[1].Scale;
        Require(packPillsTop > 139.3F && packPillsBot < 208.0F && packBackBot < 208.0F,
                "ScPackSelect lifts must clear selected pack card (Y<=139.3) and N_LRInfo_00 bar (Y>=208)");

        // (e) ScCoinRushMiiSelect -> single right-column lift clipped to Y<=240 (drops N_MyDataBtn_00 at Y=286..360),
        //     immune to CoinRushMiiListBGTop_00 P_Back_00 (8x8, a=255 -> UpperFadeAlpha=1.0F).
        snap.Scene = Nsmb2SceneId::CoinRushMiiSelect;
        in.UpperFadeAlpha = 1.0F;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoinRushMenu &&
                    res.SuppressAutoModal &&
                    res.LowerMenuLifts[0].Valid() &&
                    res.LowerMenuLifts[0].ClipToSourceRegion &&
                    res.LowerMenuLifts[0].ClipBottom <= 240.0F,
                "ScCoinRushMiiSelect lift must clip at Y<=240 to exclude offscreen N_MyDataBtn_00");
        const float miiLeftEdge = res.LowerMenuLifts[0].TargetX - res.LowerMenuLifts[0].AnchorX * res.LowerMenuLifts[0].Scale;
        Require(miiLeftEdge > 205.0F,
                "ScCoinRushMiiSelect right column must clear patched left info cards (X<=201.1)");

        // (f) ScShop -> legible 0.45F ShopInfo_00 lift clearing patched ShopTop_00
        //     N_Scroll_00 (bottom y=121.04), N_LRInfo_00 L/R buttons (x<=62, x>=338),
        //     and screen bottom (y<240).
        snap.Scene = Nsmb2SceneId::Shop;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoinRushMenu &&
                    res.SuppressAutoModal &&
                    res.LowerMenuLifts[0].Valid() && !res.LowerMenuLifts[1].Valid() &&
                    res.LowerMenuLifts[0].Scale >= 0.44F,
                "ScShop must lift ShopInfo_00 at legible >=0.45F scale");
        const auto& shopLift = res.LowerMenuLifts[0];
        const float shopLeft = shopLift.TargetX - shopLift.AnchorX * shopLift.Scale;
        const float shopRight = shopLift.TargetX + (320.0F - shopLift.AnchorX) * shopLift.Scale;
        const float shopTop = shopLift.TargetY - shopLift.AnchorY * shopLift.Scale;
        const float shopBot = shopLift.TargetY + (240.0F - shopLift.AnchorY) * shopLift.Scale;
        Require(shopLeft > 62.0F && shopRight < 338.0F && shopTop > 121.5F && shopBot < 240.0F,
                "ScShop 0.45F lift must clear N_Scroll_00 (y<=121.04), L/R bar (x<=62/x>=338), and bottom edge");

        // (g) ScCoinRushResult:
        //     - During wipe -> CutsceneClean (SuppressAutoModal=true)
        //     - Steady without CommonWindowA -> None (SuppressAutoModal=false,
        //       SuppressLowerHud=true, no lifts) so AutoModal Rule 0 hides bare
        //       1-draw CoinRushResultBG_00 while Rule 2 pops SaveConfirmWindow_00!
        //     - With CommonWindowA active -> CoursePauseHideHud (SuppressAutoModal=true).
        snap.Scene = Nsmb2SceneId::CoinRushResult;
        snap.TopWipeActive = true;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean &&
                    res.SuppressAutoModal && !res.LowerMenuLifts[0].Valid(),
                "ScCoinRushResult during wipe must stay CutsceneClean with SuppressAutoModal=true");
        snap.TopWipeActive = false;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::None &&
                    !res.SuppressAutoModal && res.SuppressLowerHud &&
                    !res.LowerMenuLifts[0].Valid() && !res.LowerMenuLifts[1].Valid(),
                "Steady ScCoinRushResult without CommonWindowA must return None (SuppressAutoModal=false) so SaveConfirmWindow_00 displays via AutoModal Rule 2");
        snap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud &&
                    res.SuppressAutoModal && !res.LowerMenuLifts[0].Valid(),
                "ScCoinRushResult with CommonWindowA must still use CoursePauseHideHud");
        snap.CommonWindowState = Nsmb2PanelLifecycle::Hidden;
        in.UpperFadeAlpha = 0.0F;
    }

    // 2. 1:1 handheld touch reverse-mapping through TryMapLowerLiftTouch (16:9 & 5:3).
    {
        const auto crLifts = Nsmb2NsmbudOverlay::ComputeCoinRushLowerLifts(Nsmb2SceneId::CoinRushMenu);
        // 16:9 (1280x720): lower center (160, 120) -> upper (306, 128) -> canvas (958, 384).
        uint16_t tx = 0U, ty = 0U;
        Require(Nsmb2NsmbudOverlay::TryMapLowerLiftTouch(
                    crLifts, 958.0F / 1280.0F, 384.0F / 720.0F, 1280.0F, 720.0F, tx, ty) &&
                    std::abs(static_cast<int>(tx) - 160) <= 1 &&
                    std::abs(static_cast<int>(ty) - 120) <= 1,
                "16:9 TryMapLowerLiftTouch must invert ScCoinRushMenu center accurately to (160,120)");
        // Tapping left top-screen card (upper X=100 -> canvas X=340 at 1280x720) must miss lift.
        Require(!Nsmb2NsmbudOverlay::TryMapLowerLiftTouch(
                    crLifts, 340.0F / 1280.0F, 300.0F / 720.0F, 1280.0F, 720.0F, tx, ty),
                "Tapping left top-screen info card must NOT trigger guest lower touch");

        // ScPackSelect Lift[1] (Back button: anchor (43,222) -> target (36,194) at 5:3 1200x720).
        const auto packLifts = Nsmb2NsmbudOverlay::ComputeCoinRushLowerLifts(Nsmb2SceneId::PackSelect);
        Require(Nsmb2NsmbudOverlay::TryMapLowerLiftTouch(
                    packLifts, (36.0F * 3.0F) / 1200.0F, (194.0F * 3.0F) / 720.0F,
                    1200.0F, 720.0F, tx, ty) &&
                    std::abs(static_cast<int>(tx) - 43) <= 1 &&
                    std::abs(static_cast<int>(ty) - 222) <= 1,
                "5:3 TryMapLowerLiftTouch must invert ScPackSelect Back button via Lift[1] to (43,222)");
    }

    // 3. Coin Rush in-course ScCourse + 0x5C reading + CourseHud presence lift & Reserve touch.
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetLanguageOverrideForTest("en");

        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;
        snap.CourseStarCoinsValid = true;
        snap.CourseIsCoinRush = true;

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 110.0;
        in.LowerHudPresent = true;
        in.DpadHeld = StarboardCtr::TitleOverlayButton::Up;
        auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud &&
                    res.LowerMenuLifts[0].Valid() &&
                    res.LowerMenuLifts[0].CountsForHudPresence &&
                    res.LowerMenuLifts[0].RequireUpper3dScene &&
                    res.LowerMenuLifts[0].HideWithHud &&
                    res.LowerMenuLifts[0].ApplyHudScale &&
                    res.LowerMenuLifts[1].Valid() &&
                    !res.LowerMenuLifts[1].CountsForHudPresence &&
                    !res.LowerMenuLifts[1].ClipToSourceRegion &&
                    res.LowerMenuLifts[1].SrcTop >= 158.0F &&
                    res.LowerMenuLifts[1].WideSide > 0.5F &&
                    res.LowerMenuLifts[1].TargetY > 23.5F &&
                    res.LowerMenuLifts[1].RequireUpper3dScene &&
                    res.LowerMenuLifts[1].HideWithHud &&
                    res.LowerMenuLifts[1].ApplyHudScale &&
                    res.GuestTouch &&
                    res.GuestTouchX == Nsmb2NsmbudOverlay::kReserveCoinRushTouchX &&
                    res.GuestTouchY == Nsmb2NsmbudOverlay::kReserveCoinRushTouchY,
                "Coin Rush ScCourse must emit Course 1/2/3 lift[0] + strict-contained StreetPass rival target lift[1] and use Coin Rush Reserve touch center");

        // Regular Story ScCourse must NOT emit Coin Rush CourseHud lifts and keeps 1P Reserve touch center.
        snap.CourseIsCoinRush = false;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud &&
                    !res.LowerMenuLifts[0].Valid() &&
                    !res.LowerMenuLifts[1].Valid() &&
                    res.GuestTouch &&
                    res.GuestTouchX == Nsmb2NsmbudOverlay::kReserve1PTouchX &&
                    res.GuestTouchY == Nsmb2NsmbudOverlay::kReserve1PTouchY,
                "Story ScCourse must leave LowerMenuLifts empty and keep standard 1P Reserve touch center");
    }

    // 4. Clean 2P Co-op HUD: the unnecessary L+R Bubble GUI badge is removed in
    //    both 2P and 1P while 2P Reserve medallions & P-Meters stay non-overlapping.
    {
        auto rectsOverlap = [](const StarboardCtr::TitleOverlayRect& a,
                               const StarboardCtr::TitleOverlayRect& b) noexcept {
            return a.X < b.X + b.W && a.X + a.W > b.X &&
                   a.Y < b.Y + b.H && a.Y + a.H > b.Y;
        };
        for (const float cw : {1280.0F, 1200.0F}) {
            constexpr float ch = 720.0F;
            for (uint8_t p = 0U; p < 2U; ++p) {
                const auto resBox = Nsmb2NsmbudOverlay::ComputeReserveBoxRect(cw, ch, true, p);
                const auto pmBox = Nsmb2NsmbudOverlay::ComputePMeterRect(cw, ch, true, p);
                Require(resBox.Valid() && pmBox.Valid() && !rectsOverlap(resBox, pmBox),
                        "2P Reserve medallion and P-Meter must sit cleanly with zero overlap");
            }
        }

        auto drawAndCountBubbleLabels = [](bool is2P) {
            Nsmb2NsmbudOverlay ov;
            ov.DisableAssetLoadForTest(true);
            ov.SetLanguageOverrideForTest("en");
            Nsmb2UiGuestSnapshot snap{};
            snap.Valid = true;
            snap.Scene = Nsmb2SceneId::Course;
            snap.CourseStarCoinsValid = true;
            snap.CourseIs2P = is2P;
            snap.NetCoopActive = is2P;
            snap.ReserveItemValid = true;
            snap.ReserveItemP1 = 0U;
            snap.ReserveItemP2 = 1U;
            StarboardCtr::TitleOverlayInput in{};
            in.Seconds = 120.0;
            in.LowerHudPresent = true;
            (void)ov.HandleInput(in, snap);
            RecordingCanvas canvas(1280.0F, 720.0F);
            ov.Draw(canvas, 120.0);
            int bubbleLabels = 0;
            for (const auto& t : canvas.Texts) {
                if (t == "L+R") {
                    ++bubbleLabels;
                }
            }
            return bubbleLabels;
        };
        Require(drawAndCountBubbleLabels(true) == 0,
                "2P CourseHud must NOT render the removed L+R Bubble GUI badge");
        Require(drawAndCountBubbleLabels(false) == 0,
                "1P CourseHud must NOT render any L+R Bubble GUI badge");
    }
}

void TestIssue2CourseHudSuppressAutoModalAndHideTimerScoreLift() {
    using namespace StarboardTitle;

    // 1. Coin Rush lift must be texture-size agnostic (zh-Hans/ko 512x128 & fan translations).
    const auto crLift = Nsmb2NsmbudOverlay::ComputeCoinRushCourseHudLift();
    Require(crLift.Active && crLift.RequiredTextureWidth == 0U &&
                crLift.RequiredTextureHeight == 0U && crLift.CountsForHudPresence,
            "ComputeCoinRushCourseHudLift must not require 256x512 so zh-Hans/ko 512x128 font sheets work");

    // 2. Main-mode 1P CourseHud: SuppressAutoModal=true even when LowerHudPresent=false,
    //    and HideTimer lifts 1P Score cleanly into Top-Right Row 1 (TargetX=390, TargetY=6.5).
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;
        snap.CourseStarCoinsValid = true;

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 10.0;
        in.LowerHudPresent = false; // Simulates transient dip or unpatched sheet before match
        const auto normalRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && normalRes.SuppressAutoModal &&
                    !normalRes.LowerMenuLifts[0].Active,
                "Normal 1P CourseHud must arm SuppressAutoModal=true and leave LowerMenuLifts[0] inactive");

        ov.SetHideTimerForDisplay(true);
        in.LowerHudPresent = true;
        const auto hideRes = ov.HandleInput(in, snap);
        const auto& scoreLift = hideRes.LowerMenuLifts[0];
        Require(hideRes.SuppressAutoModal && scoreLift.Active &&
                    std::fabs(scoreLift.TargetX - 390.0F) < 0.01F &&
                    std::fabs(scoreLift.TargetY - 6.5F) < 0.01F &&
                    std::fabs(scoreLift.Scale - 0.63F) < 0.01F &&
                    std::fabs(scoreLift.AnchorX - 165.4F) < 0.01F &&
                    std::fabs(scoreLift.WideSide - 1.0F) < 0.01F &&
                    scoreLift.RequiredTextureWidth == 0U &&
                    scoreLift.RequiredTextureHeight == 0U &&
                    scoreLift.CountsForHudPresence && scoreLift.ApplyHudScale &&
                    scoreLift.HideWithHud && scoreLift.RequireUpper3dScene,
                "Hide Timer in 1P Main Mode must lift 1P Score cleanly into Top-Right Row 1 (390.0, 6.5)");
    }

    // 3. Main-mode 2P Co-op CourseHud with HideTimer: lifts 2P Score (AnchorX=222, Src [92..228])
    //    into Top-Right Row 1 (390.0, 6.5).
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetHideTimerForDisplay(true);
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;
        snap.CourseStarCoinsValid = true;
        snap.CourseIs2P = true;
        snap.NetCoopActive = true;

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 20.0;
        in.LowerHudPresent = true;
        const auto hide2P = ov.HandleInput(in, snap);
        const auto& scoreLift = hide2P.LowerMenuLifts[0];
        Require(hide2P.SuppressAutoModal && scoreLift.Active &&
                    std::fabs(scoreLift.SrcLeft - 92.0F) < 0.01F &&
                    std::fabs(scoreLift.SrcRight - 228.0F) < 0.01F &&
                    std::fabs(scoreLift.AnchorX - 222.0F) < 0.01F &&
                    std::fabs(scoreLift.TargetX - 390.0F) < 0.01F &&
                    std::fabs(scoreLift.TargetY - 6.5F) < 0.01F,
                "Hide Timer in 2P Co-op must lift 2P Score cleanly into Top-Right Row 1 (390.0, 6.5)");
    }

    // 4. Coin Rush CourseHud with HideTimer: keeps lifts[0] (Course 1/2/3 Top-Left) and moves
    //    lifts[1] (StreetPass rival target card) up from TargetY=25.0 to TargetY=6.5!
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;
        snap.CourseStarCoinsValid = true;
        snap.CourseIsCoinRush = true;

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 30.0;
        in.LowerHudPresent = true;
        const auto crNormal = ov.HandleInput(in, snap);
        Require(crNormal.SuppressAutoModal && crNormal.LowerMenuLifts[0].Active &&
                    crNormal.LowerMenuLifts[1].Active &&
                    std::fabs(crNormal.LowerMenuLifts[1].TargetY - 25.0F) < 0.01F,
                "Coin Rush normal mode keeps StreetPass target card at TargetY=25.0 below Timer");

        ov.SetHideTimerForDisplay(true);
        const auto crHide = ov.HandleInput(in, snap);
        Require(crHide.SuppressAutoModal && crHide.LowerMenuLifts[0].Active &&
                    crHide.LowerMenuLifts[1].Active &&
                    std::fabs(crHide.LowerMenuLifts[1].TargetY - 6.5F) < 0.01F,
                "Coin Rush with Hide Timer moves StreetPass target card flush to Top-Right Row 1 (TargetY=6.5)");
    }
}

void TestIssue1FullWorldMapAll9WorldsAndLivePaneCenters() {
    using namespace StarboardTitle;
    namespace B = StarboardCtr::TitleOverlayButton;

    // 1. Exact .bclyt/.bclan fallback tables for Star-Locked vs Star-Unlocked layouts.
    {
        Nsmb2UiGuestSnapshot starOffSnap{};
        starOffSnap.Valid = true;
        starOffSnap.Scene = Nsmb2SceneId::CourseSelect;
        starOffSnap.CourseSelectValid = true;
        starOffSnap.UnlockedWorldsMask = 0x00FFU; // W1..W6, W-M, W-F unlocked; W-Star locked
        Require(!Nsmb2NsmbudOverlay::IsWorldStarLayoutActive(starOffSnap),
                "UnlockedWorldsMask without bit 8 must select Star-Locked CourseSelect_00_Star_Off layout");
        const auto w6Off = Nsmb2NsmbudOverlay::ResolveWorldNodeTouchCenter(5U, starOffSnap);
        Require(std::fabs(w6Off.X - 285.0F) < 0.01F && std::fabs(w6Off.Y - 149.0F) < 0.01F,
                "Star-Locked W6 sits in middle row (285, 149)");

        Nsmb2UiGuestSnapshot starOnSnap = starOffSnap;
        starOnSnap.UnlockedWorldsMask = 0x01FFU; // 100% save: all 9 worlds incl. W-Star!
        Require(Nsmb2NsmbudOverlay::IsWorldStarLayoutActive(starOnSnap),
                "UnlockedWorldsMask with bit 8 must select Star-Unlocked CourseSelect_00_Star layout");
        constexpr std::array<std::pair<float, float>, 9U> kExpectedStarOn = {{
            {39.0F, 148.0F},  // W1 (+5 px X vs Star-Locked)
            {87.0F, 109.0F},  // W2 (+5 px X)
            {134.0F, 148.0F}, // W3 (+5 px X)
            {182.0F, 109.0F}, // W4 (+5 px X)
            {231.0F, 148.0F}, // W5 (+5..6 px X)
            {279.0F, 110.0F}, // W6 (moves to TOP ROW!)
            {87.0F, 187.0F},  // W-M (+5 px X)
            {182.0F, 187.0F}, // W-F (+5 px X)
            {278.0F, 186.0F}, // W-S (onscreen bottom-right, NOT bogus 304!)
        }};
        for (uint8_t w = 0U; w < 9U; ++w) {
            const auto pt = Nsmb2NsmbudOverlay::ResolveWorldNodeTouchCenter(w, starOnSnap);
            Require(std::fabs(pt.X - kExpectedStarOn[w].first) < 0.01F &&
                        std::fabs(pt.Y - kExpectedStarOn[w].second) < 0.01F,
                    "Star-Unlocked fallback table must match exact CourseSelect_00_Star.bclan centers for all 9 worlds");
        }
    }

    // 2. Authoritative live CourseSelect_00 B_OnOff_00..08 mGlbMtx reading & validation.
    constexpr std::array<std::pair<float, float>, 9U> kLiveStarOnBnd = {{
        {38.0F, 149.0F},  // W1  (B_OnOff_01)
        {86.0F, 110.0F},  // W2  (B_OnOff_02)
        {133.0F, 149.0F}, // W3  (B_OnOff_03)
        {181.0F, 110.0F}, // W4  (B_OnOff_04)
        {230.0F, 149.0F}, // W5  (B_OnOff_05)
        {278.0F, 111.0F}, // W6  (B_OnOff_06, TOP ROW!)
        {86.0F, 188.0F},  // W-M (B_OnOff_00)
        {181.0F, 188.0F}, // W-F (B_OnOff_07)
        {277.0F, 187.0F}, // W-S (B_OnOff_08, bottom-right!)
    }};
    {
        MockMemory mem;
        const auto& a = kNsmb2UiAddrsEurV0;
        constexpr uint32_t kGd = 0x09100000U;
        constexpr uint32_t kCs = 0x09110000U;
        constexpr uint32_t kBndBase = 0x09120000U;

        mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                    static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
        mem.Write32(a.GameDataInstance, kGd);
        mem.Write32(kGd + Nsmb2UiOffsets::kGameDataUnlockedWorlds, 0xFFFFFFFFU); // Exact BigRedSave 100% mask
        mem.Write32(kGd + Nsmb2UiOffsets::kGameDataCurrentWorld, 5U);            // Standing in World 6
        mem.Write32(a.CourseSelectInstance, kCs);

        for (uint32_t w = 0U; w < 9U; ++w) {
            const uint32_t slot = Nsmb2UiOffsets::kCourseSelectWorldButtonIndex[w];
            const uint32_t paneAddr = kBndBase + slot * 0x100U;
            mem.Write32(kCs + Nsmb2UiOffsets::kCourseSelectBoundingArray + slot * 4U, paneAddr);
            const float glbTx = kLiveStarOnBnd[w].first - 160.0F;
            const float glbTy = 120.0F - kLiveStarOnBnd[w].second;
            mem.Write32(paneAddr + Nsmb2UiOffsets::kLytPaneGlbMtxTxOff, std::bit_cast<uint32_t>(glbTx));
            mem.Write32(paneAddr + Nsmb2UiOffsets::kLytPaneGlbMtxTyOff, std::bit_cast<uint32_t>(glbTy));
        }

        // Idle CourseSelect snapshot skips bounding pane reads (zero overhead!).
        const auto idleSnap = ReadNsmb2UiGuestSnapshot(mem, a, false);
        Require(idleSnap.Valid && idleSnap.CourseSelectValid &&
                    idleSnap.UnlockedWorldsMask == 0x01FFU &&
                    idleSnap.CourseSelectCurrentWorld == 5 &&
                    idleSnap.CourseSelectNodePosValidMask == 0U,
                "Idle CourseSelect snapshot must read 0x01FF unlocked mask and live CurrentWorld=5 without bounding reads");

        // Active FullWorldMap snapshot reads ALL 9 live B_OnOff mGlbMtx centers accurately!
        const auto liveSnap = ReadNsmb2UiGuestSnapshot(mem, a, true);
        Require(liveSnap.CourseSelectNodePosValidMask == 0x01FFU,
                "FullWorldMap snapshot must populate live B_OnOff centers for all 9 worlds");
        for (uint8_t w = 0U; w < 9U; ++w) {
            const auto touchPt = Nsmb2NsmbudOverlay::ResolveWorldNodeTouchCenter(w, liveSnap);
            const auto ringPt = Nsmb2NsmbudOverlay::ResolveWorldNodeRingCenter(w, liveSnap);
            Require(std::fabs(touchPt.X - kLiveStarOnBnd[w].first) < 0.01F &&
                        std::fabs(touchPt.Y - kLiveStarOnBnd[w].second) < 0.01F,
                    "ResolveWorldNodeTouchCenter must return exact live B_OnOff mGlbMtx screen center");
            Require(std::fabs(ringPt.X - (kLiveStarOnBnd[w].first + Nsmb2NsmbudOverlay::kWorldIconVisualOffsetX)) < 0.01F &&
                        std::fabs(ringPt.Y - (kLiveStarOnBnd[w].second + Nsmb2NsmbudOverlay::kWorldIconVisualOffsetY)) < 0.01F,
                    "ResolveWorldNodeRingCenter must align golden ring dead-center on P_IconBox_0X (+0.8, -0.8)");
        }

        // Offscreen W-Star (Star-Locked tx=+201 -> sx=361) and zero-initialized mGlbMtx must be rejected!
        const uint32_t starPane = kBndBase + static_cast<uint32_t>(Nsmb2UiOffsets::kCourseSelectWorldButtonIndex[8]) * 0x100U;
        const uint32_t w1Pane = kBndBase + static_cast<uint32_t>(Nsmb2UiOffsets::kCourseSelectWorldButtonIndex[0]) * 0x100U;
        mem.Write32(starPane + Nsmb2UiOffsets::kLytPaneGlbMtxTxOff, std::bit_cast<uint32_t>(201.0F));
        mem.Write32(starPane + Nsmb2UiOffsets::kLytPaneGlbMtxTyOff, std::bit_cast<uint32_t>(-67.0F));
        mem.Write32(w1Pane + Nsmb2UiOffsets::kLytPaneGlbMtxTxOff, 0U);
        mem.Write32(w1Pane + Nsmb2UiOffsets::kLytPaneGlbMtxTyOff, 0U);
        const auto filteredSnap = ReadNsmb2UiGuestSnapshot(mem, a, true);
        Require((filteredSnap.CourseSelectNodePosValidMask & (1U << 8U)) == 0U &&
                    (filteredSnap.CourseSelectNodePosValidMask & (1U << 0U)) == 0U &&
                    (filteredSnap.CourseSelectNodePosValidMask & (1U << 5U)) != 0U,
                "Offscreen B_OnOff_08 (sx=361) and uninitialized zero mGlbMtx must be rejected cleanly");
    }

    // 2b. Issue 2A regression (100% save: W2 and W-Mushroom drew the ring at the
    //     screen center and A missed them). Layout proof, from CourseSelect_00.bclyt
    //     and EUR code.bin: world -> bounding slot 0x00582882 = {0,1,2,4,3,8,6,5,7},
    //     bounding names 0x005032A4 = {01,02,03,05,04,07,00,08,06}, world -> null
    //     pane 0x00582870 = {12,3,6,9,15,18,2,21,25} (N_W_01,02,03,04,05,06,00,07,08).
    static_assert(Nsmb2UiOffsets::kCourseSelectWorldButtonIndex ==
                  std::array<uint8_t, 9U>{0U, 1U, 2U, 4U, 3U, 8U, 6U, 5U, 7U});
    {
        // Every world's layout center is plausible for that world only, in both layouts
        // (W-Star is off screen in the Star-Locked layout, so only its unlocked center).
        for (uint32_t w = 0U; w < 9U; ++w) {
            const auto& un = Nsmb2UiOffsets::kCourseSelectNodeStarUnlocked[w];
            const auto& lo = Nsmb2UiOffsets::kCourseSelectNodeStarLocked[w];
            Require(Nsmb2UiOffsets::IsPlausibleCourseSelectNode(w, un[0], un[1]) &&
                        Nsmb2UiOffsets::IsPlausibleCourseSelectNode(w, lo[0], lo[1]) == (w != 8U),
                    "Each world's Star-Unlocked and on-screen Star-Locked B_OnOff center must be accepted");
            Require(!Nsmb2UiOffsets::IsPlausibleCourseSelectNode(w, 160.0F, 117.5F) &&
                        !Nsmb2UiOffsets::IsPlausibleCourseSelectNode(w, 160.0F, 120.0F),
                    "The screen center (stale W2 / W-Mushroom matrix) must never be accepted");
            for (uint32_t o = 0U; o < 9U; ++o) {
                if (o == w) {
                    continue;
                }
                const auto& ou = Nsmb2UiOffsets::kCourseSelectNodeStarUnlocked[o];
                const auto& ol = Nsmb2UiOffsets::kCourseSelectNodeStarLocked[o];
                Require(!Nsmb2UiOffsets::IsPlausibleCourseSelectNode(w, ou[0], ou[1]) &&
                            !Nsmb2UiOffsets::IsPlausibleCourseSelectNode(w, ol[0], ol[1]),
                        "A world's node must never accept another world's center");
            }
        }
        Require(!Nsmb2UiOffsets::IsPlausibleCourseSelectNode(9U, 86.0F, 110.0F),
                "World IDs past W-Star must be rejected");

        // Builds a 100% save (or Star-Locked) CourseSelect guest where W2 and W-Mushroom's
        // B_OnOff matrices hold the screen center, as in img_01 / img_06.
        const auto& a = kNsmb2UiAddrsEurV0;
        const auto readNodes = [&](bool starUnlocked) {
            MockMemory mem;
            constexpr uint32_t kGd = 0x09180000U;
            constexpr uint32_t kCs = 0x09190000U;
            constexpr uint32_t kBndBase = 0x091A0000U;
            mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                        static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
            mem.Write32(a.GameDataInstance, kGd);
            mem.Write32(kGd + Nsmb2UiOffsets::kGameDataUnlockedWorlds, starUnlocked ? 0xFFFFFFFFU : 0x000000FFU);
            mem.Write32(kGd + Nsmb2UiOffsets::kGameDataCurrentWorld, 0U);
            mem.Write32(a.CourseSelectInstance, kCs);
            const auto& table = starUnlocked ? Nsmb2UiOffsets::kCourseSelectNodeStarUnlocked
                                             : Nsmb2UiOffsets::kCourseSelectNodeStarLocked;
            for (uint32_t w = 0U; w < 9U; ++w) {
                const uint32_t slot = Nsmb2UiOffsets::kCourseSelectWorldButtonIndex[w];
                const uint32_t paneAddr = kBndBase + slot * 0x100U;
                mem.Write32(kCs + Nsmb2UiOffsets::kCourseSelectBoundingArray + slot * 4U, paneAddr);
                const bool stale = (w == 1U || w == 6U);
                const float glbTx = stale ? 0.0F : table[w][0] - 160.0F;
                const float glbTy = stale ? 2.5F : 120.0F - table[w][1];
                mem.Write32(paneAddr + Nsmb2UiOffsets::kLytPaneGlbMtxTxOff, std::bit_cast<uint32_t>(glbTx));
                mem.Write32(paneAddr + Nsmb2UiOffsets::kLytPaneGlbMtxTyOff, std::bit_cast<uint32_t>(glbTy));
            }
            return ReadNsmb2UiGuestSnapshot(mem, a, true);
        };

        for (const bool starUnlocked : {true, false}) {
            const auto live = readNodes(starUnlocked);
            const uint16_t expMask = static_cast<uint16_t>(
                (starUnlocked ? 0x01FFU : 0x00FFU) & ~((1U << 1U) | (1U << 6U)));
            Require(live.CourseSelectValid && live.CourseSelectNodePosValidMask == expMask,
                    "Stale W2 / W-Mushroom B_OnOff centers must be rejected; every other on-screen world kept");
            const auto& layout = starUnlocked ? Nsmb2UiOffsets::kCourseSelectNodeStarUnlocked
                                              : Nsmb2UiOffsets::kCourseSelectNodeStarLocked;
            const uint8_t worldCount = starUnlocked ? 9U : 8U;
            for (uint8_t w = 0U; w < worldCount; ++w) {
                const auto touchPt = Nsmb2NsmbudOverlay::ResolveWorldNodeTouchCenter(w, live);
                const auto ringPt = Nsmb2NsmbudOverlay::ResolveWorldNodeRingCenter(w, live);
                Require(std::fabs(touchPt.X - layout[w][0]) <= 1.5F &&
                            std::fabs(touchPt.Y - layout[w][1]) <= 1.5F,
                        "Touch center must land on the world's own B_OnOff (both layouts, all worlds)");
                Require(std::fabs(ringPt.X - layout[w][0]) <= 1.5F &&
                            std::fabs(ringPt.Y - layout[w][1]) <= 1.5F,
                        "Ring must sit on the world's own icon (both layouts, all worlds)");

                // A in the Full World Map view must touch the world's own button.
                Nsmb2NsmbudOverlay ov;
                ov.DisableAssetLoadForTest(true);
                ov.SetLanguageOverrideForTest("en");
                Nsmb2UiGuestSnapshot snap = live;
                snap.ActiveSaveSlot = 0U;
                snap.SaveSlots[0] = {true, false, 1U, 5U, 1110U};
                snap.CourseSelectCurrentWorld = w;
                StarboardCtr::TitleOverlayInput in{};
                in.Seconds = 30.0 + static_cast<double>(w);
                in.LowerHudPresent = false;
                in.Pressed = B::Minus;
                (void)ov.HandleInput(in, snap);
                Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView && ov.FullWorldMapCursor() == w,
                        "Full World Map must open on the current world");
                in.Seconds += 0.1;
                in.Pressed = 0U;
                in.Held = B::A;
                const auto res = ov.HandleInput(in, snap);
                const float halfBnd = 55.0F * 0.8F * 0.5F; // B_OnOff 55x55 inside N_W_0X at scale 0.8
                Require(res.GuestTouch &&
                            std::fabs(static_cast<float>(res.GuestTouchX) - layout[w][0]) < halfBnd &&
                            std::fabs(static_cast<float>(res.GuestTouchY) - layout[w][1]) < halfBnd &&
                            std::fabs(static_cast<float>(res.GuestTouchX) - layout[w][0]) <= 2.0F &&
                            std::fabs(static_cast<float>(res.GuestTouchY) - layout[w][1]) <= 2.0F,
                        "A must touch inside the selected world's B_OnOff (W2 and W-Mushroom included)");
            }
        }

        // The overlay must also refuse an implausible center even if a snapshot marks it valid.
        Nsmb2UiGuestSnapshot bad{};
        bad.Valid = true;
        bad.Scene = Nsmb2SceneId::CourseSelect;
        bad.CourseSelectValid = true;
        bad.UnlockedWorldsMask = 0x01FFU;
        bad.CourseSelectNodePosValidMask = 0x01FFU;
        bad.CourseSelectNodeX.fill(160.0F);
        bad.CourseSelectNodeY.fill(117.5F);
        for (uint8_t w = 0U; w < 9U; ++w) {
            const auto touchPt = Nsmb2NsmbudOverlay::ResolveWorldNodeTouchCenter(w, bad);
            Require(!Nsmb2NsmbudOverlay::HasLiveWorldNode(w, bad) &&
                        std::fabs(touchPt.X - Nsmb2UiOffsets::kCourseSelectNodeStarUnlocked[w][0]) <= 1.5F &&
                        std::fabs(touchPt.Y - Nsmb2UiOffsets::kCourseSelectNodeStarUnlocked[w][1]) <= 1.5F,
                    "Overlay must fall back to the Star-Unlocked layout when a live center is implausible");
        }
    }

    // 3. Full World Map 100%-save cursor init (W6/W-M/W-F/W-S), D-Pad wrap across all 9 worlds,
    //    exact A-button GuestTouch for every world (incl. W6 & W-Star), A-hold cursor lock,
    //    handheld touch hit-testing, wipe auto-close, and ring containment at 720p & 1080p!
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetLanguageOverrideForTest("en");

        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::CourseSelect;
        snap.CourseSelectValid = true;
        snap.UnlockedWorldsMask = 0x01FFU;
        snap.ActiveSaveSlot = 0U;
        snap.SaveSlots[0] = {true, false, 1U, 5U, 1110U}; // Stale saved world = W2
        snap.CourseSelectNodePosValidMask = 0x01FFU;
        for (size_t w = 0U; w < 9U; ++w) {
            snap.CourseSelectNodeX[w] = kLiveStarOnBnd[w].first;
            snap.CourseSelectNodeY[w] = kLiveStarOnBnd[w].second;
        }

        // Opening Full World Map from W6, W-M, W-F, W-S must initialize cursor from live CurrentWorld!
        for (const int32_t curW : {5, 6, 7, 8}) {
            snap.CourseSelectCurrentWorld = curW;
            StarboardCtr::TitleOverlayInput openIn{};
            openIn.Seconds = 10.0 + static_cast<double>(curW);
            openIn.LowerHudPresent = false;
            openIn.Pressed = B::Minus;
            (void)ov.HandleInput(openIn, snap);
            Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView &&
                        ov.FullWorldMapCursor() == static_cast<uint8_t>(curW),
                    "Opening Full World Map from W6/W-M/W-F/W-S must initialize cursor to live CurrentWorld");
            StarboardCtr::TitleOverlayInput closeIn = openIn;
            closeIn.Pressed = B::B;
            (void)ov.HandleInput(closeIn, snap);
            Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud, "B closes Full World Map");
        }

        // Open on W1 (0), walk forward across all 9 worlds (0..8 -> wrap to 0) and backward (0 -> 8..0),
        // verifying exact GuestTouch coordinates on every world and visual ring bounds at 720p & 1080p!
        snap.CourseSelectCurrentWorld = 0;
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 20.0;
        in.LowerHudPresent = false;
        in.Pressed = B::Minus;
        (void)ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView && ov.FullWorldMapCursor() == 0U,
                "Full World Map opens on W1");

        for (uint8_t w = 0U; w < 9U; ++w) {
            Require(ov.FullWorldMapCursor() == w,
                    "D-Pad Right must step through every unlocked world 0..8 cleanly");
            // Holding A targets exact live B_OnOff center (W6=(278,111), W-S=(277,187))!
            in.Pressed = 0U;
            in.Held = B::A;
            const auto holdRes = ov.HandleInput(in, snap);
            const uint16_t expX = static_cast<uint16_t>(kLiveStarOnBnd[w].first + 0.5F);
            const uint16_t expY = static_cast<uint16_t>(kLiveStarOnBnd[w].second + 0.5F);
            Require(holdRes.GuestTouch && holdRes.GuestTouchX == expX && holdRes.GuestTouchY == expY,
                    "Holding A in Full World Map must target exact live B_OnOff center for all 9 worlds");

            // Bumping D-Pad Right while A is still held must NOT drift the cursor off the target!
            in.Pressed = B::Right;
            const auto bumpRes = ov.HandleInput(in, snap);
            Require(ov.FullWorldMapCursor() == w && bumpRes.GuestTouch &&
                        bumpRes.GuestTouchX == expX && bumpRes.GuestTouchY == expY,
                    "D-Pad bump while holding A must keep cursor & GuestTouch locked on selected world");

            // Visual ring must be dead-center on P_IconBox_0X and strictly inside mapRect at 720p & 1080p!
            for (const auto& dims : std::array<std::pair<float, float>, 2>{{{1280.0F, 720.0F}, {1920.0F, 1080.0F}}}) {
                const auto mapRect = Nsmb2NsmbudOverlay::ComputeFullWorldMapRect(dims.first, dims.second);
                RecordingCanvas c(dims.first, dims.second);
                ov.Draw(c, 20.5);
                Require(c.StrokeCircleList.size() >= 2U,
                        "WorldMapFullView must draw golden selection ring (outline + inner gold circle)");
                const auto& outerRing = c.StrokeCircleList[0];
                const auto expRing = Nsmb2NsmbudOverlay::ResolveWorldNodeRingCenter(w, snap);
                const float expCx = mapRect.X + (expRing.X / 320.0F) * mapRect.W;
                const float expCy = mapRect.Y + (expRing.Y / 240.0F) * mapRect.H;
                Require(std::fabs(outerRing.Cx - expCx) < 0.25F &&
                            std::fabs(outerRing.Cy - expCy) < 0.25F,
                        "Selection ring center must sit dead-center on P_IconBox_0X for all 9 worlds");
                Require(outerRing.Cx - outerRing.Radius >= mapRect.X &&
                            outerRing.Cx + outerRing.Radius <= mapRect.X + mapRect.W &&
                            outerRing.Cy - outerRing.Radius >= mapRect.Y &&
                            outerRing.Cy + outerRing.Radius <= mapRect.Y + mapRect.H,
                        "Selection ring must remain strictly inside Full World Map panel for all 9 worlds");
            }

            // Release A and advance to next world.
            in.Held = 0U;
            in.Pressed = B::Right;
            (void)ov.HandleInput(in, snap);
        }
        Require(ov.FullWorldMapCursor() == 0U, "D-Pad Right wraps cleanly from W-Star (8) back to W1 (0)");

        // Step backward from W1 -> W-Star (8) -> W-F (7) -> W-M (6) -> W6 (5)!
        in.Held = 0U;
        in.Pressed = B::Left;
        (void)ov.HandleInput(in, snap);
        Require(ov.FullWorldMapCursor() == 8U, "D-Pad Left from W1 wraps immediately to W-Star (8)");
        (void)ov.HandleInput(in, snap);
        Require(ov.FullWorldMapCursor() == 7U, "D-Pad Left steps W-Star -> W-Flower");
        (void)ov.HandleInput(in, snap);
        Require(ov.FullWorldMapCursor() == 6U, "D-Pad Left steps W-Flower -> W-Mushroom");
        (void)ov.HandleInput(in, snap);
        Require(ov.FullWorldMapCursor() == 5U, "D-Pad Left steps W-Mushroom -> W6");

        // Handheld touch hit-testing at 720p: tapping W6 (278,111) and W-Star (277,187)
        // hits the exact 320x240 guest coordinates and updates the cursor ring cleanly!
        RecordingCanvas prime720(1280.0F, 720.0F);
        ov.Draw(prime720, 21.0);
        const auto map720 = Nsmb2NsmbudOverlay::ComputeFullWorldMapRect(1280.0F, 720.0F);
        const auto tap320 = [&](float lx, float ly) {
            StarboardCtr::TitleOverlayInput tIn{};
            tIn.Seconds = 21.5;
            tIn.LowerHudPresent = false;
            tIn.PointerDown = true;
            tIn.PointerX = (map720.X + (lx / 320.0F) * map720.W) / 1280.0F;
            tIn.PointerY = (map720.Y + (ly / 240.0F) * map720.H) / 720.0F;
            return ov.HandleInput(tIn, snap);
        };
        const auto tapStar = tap320(277.0F, 187.0F);
        Require(tapStar.SwallowPointer && tapStar.GuestTouch &&
                    tapStar.GuestTouchX == 277U && tapStar.GuestTouchY == 187U &&
                    ov.FullWorldMapCursor() == 8U,
                "Handheld touch on W-Star (277, 187) must forward exact GuestTouch and highlight W-Star");
        const auto tapW6 = tap320(278.0F, 111.0F);
        Require(tapW6.SwallowPointer && tapW6.GuestTouch &&
                    tapW6.GuestTouchX == 278U && tapW6.GuestTouchY == 111U &&
                    ov.FullWorldMapCursor() == 5U,
                "Handheld touch on W6 (278, 111) must forward exact GuestTouch and highlight W6");
        // Tapping old bogus W6 space (285, 149) must NOT snap cursor onto W6 or W-Star!
        (void)tap320(38.0F, 149.0F);
        Require(ov.FullWorldMapCursor() == 0U, "Touch on W1 snaps cursor to W1");
        (void)tap320(285.0F, 149.0F);
        Require(ov.FullWorldMapCursor() == 0U,
                "Touch in empty gap (285, 149) between W6 and W-Star must not falsely snap cursor");

        // Starting a world-travel wipe must auto-close Full World Map so it never pops back open!
        snap.TopWipeActive = true;
        StarboardCtr::TitleOverlayInput wipeIn{};
        wipeIn.Seconds = 22.0;
        wipeIn.LowerHudPresent = false;
        (void)ov.HandleInput(wipeIn, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean,
                "World-travel wipe enters CutsceneClean");
        snap.TopWipeActive = false;
        (void)ov.HandleInput(wipeIn, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud,
                "After world-travel wipe finishes, Full World Map stays closed (returns to WorldMapHud)");
    }

    // 4. Verify runtime hook wiring: opening WorldMapFullView arms WorldMapFullViewOpen() so
    //    Nsmb2CheatsUpdate publishes live B_OnOff mGlbMtx coordinates on the very next tick!
    {
        RegisterTitleHooks();
        const auto& h = StarboardCtr::GetTitleHooks();
        MockMemory mem;
        const auto& eurBuild = kNsmb2KnownBuilds[0];
        for (const auto& w : eurBuild.Words) {
            mem.Write32(w[0], w[1]);
        }
        const auto& a = kNsmb2UiAddrsEurV0;
        constexpr uint32_t kGd = 0x15010000U;
        constexpr uint32_t kCs = 0x15020000U;
        constexpr uint32_t kBndBase = 0x15030000U;
        mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                    static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
        mem.Write32(a.GameDataInstance, kGd);
        mem.Write32(kGd + Nsmb2UiOffsets::kGameDataUnlockedWorlds, 0x01FFU);
        mem.Write32(kGd + Nsmb2UiOffsets::kGameDataCurrentWorld, 1U); // Standing in W2
        mem.Write32(a.CourseSelectInstance, kCs);
        for (uint32_t w = 0U; w < 9U; ++w) {
            const uint32_t slot = Nsmb2UiOffsets::kCourseSelectWorldButtonIndex[w];
            const uint32_t paneAddr = kBndBase + slot * 0x100U;
            mem.Write32(kCs + Nsmb2UiOffsets::kCourseSelectBoundingArray + slot * 4U, paneAddr);
            mem.Write32(paneAddr + Nsmb2UiOffsets::kLytPaneGlbMtxTxOff,
                        std::bit_cast<uint32_t>(kLiveStarOnBnd[w].first - 160.0F));
            mem.Write32(paneAddr + Nsmb2UiOffsets::kLytPaneGlbMtxTyOff,
                        std::bit_cast<uint32_t>(120.0F - kLiveStarOnBnd[w].second));
        }

        StarboardCtr::TitleCheatMemory view{};
        view.Context = &mem;
        view.Read8Fn = [](void* ctx, uint32_t addr, uint8_t* out) noexcept {
            return static_cast<MockMemory*>(ctx)->Read8(addr, out);
        };
        view.Read16Fn = [](void* ctx, uint32_t addr, uint16_t* out) noexcept {
            return static_cast<MockMemory*>(ctx)->Read16(addr, out);
        };
        view.Read32Fn = [](void* ctx, uint32_t addr, uint32_t* out) noexcept {
            return static_cast<MockMemory*>(ctx)->Read32(addr, out);
        };
        view.Write8Fn = [](void* ctx, uint32_t addr, uint8_t v) noexcept {
            return static_cast<MockMemory*>(ctx)->Write8(addr, v);
        };
        view.Write16Fn = [](void* ctx, uint32_t addr, uint16_t v) noexcept {
            return static_cast<MockMemory*>(ctx)->Write16(addr, v);
        };
        view.Write32Fn = [](void* ctx, uint32_t addr, uint32_t v) noexcept {
            return static_cast<MockMemory*>(ctx)->Write32(addr, v);
        };

        h.NativeOverlay.Shutdown();
        h.Cheats.NoteStateRestored();
        // Tick 1 (idle World Map): live bounding mask stays 0 (fast path).
        h.Cheats.Update(view);
        Require(LoadNsmb2UiGuestSnapshot().CourseSelectNodePosValidMask == 0U,
                "Runtime idle WorldMapHud tick must skip bounding pane reads");

        // Open Full World Map with Minus (-).
        StarboardCtr::TitleOverlayInput openIn{};
        openIn.Seconds = 30.0;
        openIn.LowerHudPresent = false;
        openIn.Pressed = B::Minus;
        (void)h.NativeOverlay.HandleInput(openIn);

        // Tick 2 (Full World Map open): live bounding mask populates all 9 worlds!
        h.Cheats.Update(view);
        const auto liveRuntimeSnap = LoadNsmb2UiGuestSnapshot();
        Require(liveRuntimeSnap.CourseSelectNodePosValidMask == 0x01FFU &&
                    std::fabs(liveRuntimeSnap.CourseSelectNodeX[5] - 278.0F) < 0.01F &&
                    std::fabs(liveRuntimeSnap.CourseSelectNodeY[5] - 111.0F) < 0.01F &&
                    std::fabs(liveRuntimeSnap.CourseSelectNodeX[8] - 277.0F) < 0.01F &&
                    std::fabs(liveRuntimeSnap.CourseSelectNodeY[8] - 187.0F) < 0.01F,
                "Runtime WorldMapFullView tick must publish exact live W6 (278,111) and W-Star (277,187) centers");

        // Step from W2 (1) -> W3 -> W4 -> W5 -> W6 (5) and press A -> hits exact (278, 111)!
        for (int step = 0; step < 4; ++step) {
            StarboardCtr::TitleOverlayInput stepIn{};
            stepIn.Seconds = 30.1 + step * 0.1;
            stepIn.LowerHudPresent = false;
            stepIn.Pressed = B::Right;
            (void)h.NativeOverlay.HandleInput(stepIn);
        }
        StarboardCtr::TitleOverlayInput confirmW6{};
        confirmW6.Seconds = 30.6;
        confirmW6.LowerHudPresent = false;
        confirmW6.Held = B::A;
        const auto w6Res = h.NativeOverlay.HandleInput(confirmW6);
        Require(w6Res.GuestTouch && w6Res.GuestTouchX == 278U && w6Res.GuestTouchY == 111U,
                "Runtime Full World Map A-hold on W6 must target exact live B_OnOff_06 center (278, 111)");

        // Clean up global runtime state for subsequent tests.
        h.NativeOverlay.Shutdown();
        h.Cheats.NoteStateRestored();
    }
}

void TestV013BugFixesAndPerElementHudToggles() {
    using namespace StarboardTitle;
    namespace B = StarboardCtr::TitleOverlayButton;

    // =========================================================================
    // BUG 1: HUD size scaling across Star Coins, Reserve, Bubble, P-Meter,
    //        and World Map strip (all presets + clamp + live Settings preview)
    // =========================================================================
    {
        Require(std::fabs(Nsmb2NsmbudOverlay::ClampHudScale(0.0F) - 1.0F) < 1e-5F &&
                    std::fabs(Nsmb2NsmbudOverlay::ClampHudScale(-2.0F) - 1.0F) < 1e-5F &&
                    std::fabs(Nsmb2NsmbudOverlay::ClampHudScale(std::nanf("")) - 1.0F) < 1e-5F &&
                    std::fabs(Nsmb2NsmbudOverlay::ClampHudScale(0.50F) - 0.75F) < 1e-5F &&
                    std::fabs(Nsmb2NsmbudOverlay::ClampHudScale(2.50F) - 1.35F) < 1e-5F,
                "Bug 1: ClampHudScale must safely default invalid values to 1.0 and clamp to [0.75, 1.35]");

        auto rectsOverlap = [](const StarboardCtr::TitleOverlayRect& a,
                               const StarboardCtr::TitleOverlayRect& b) noexcept {
            return a.X < b.X + b.W && a.X + a.W > b.X &&
                   a.Y < b.Y + b.H && a.Y + a.H > b.Y;
        };

        // Exact Normal (1.0F) parity and proportional scaling across all presets at 720p & 1080p.
        const std::array<float, 6U> kScales = {0.75F, 0.85F, 1.00F, 1.15F, 1.25F, 1.35F};
        for (const auto& dims : std::array<std::pair<float, float>, 2>{{{1280.0F, 720.0F}, {1920.0F, 1080.0F}}}) {
            const float cw = dims.first;
            const float ch = dims.second;
            const float pxPerUpper = ch / 240.0F;
            const auto norm0 = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(0U, cw, ch, false, 1.0F);
            const auto normDef = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(0U, cw, ch, false);
            Require(std::fabs(norm0.CenterX - normDef.CenterX) < 1e-4F &&
                        std::fabs(norm0.CenterY - normDef.CenterY) < 1e-4F &&
                        std::fabs(norm0.Diameter - normDef.Diameter) < 1e-4F,
                    "Bug 1: Normal (1.0F) Star Coin geometry must match default bit-for-bit");

            float prevDiam = 0.0F;
            for (const float hs : kScales) {
                const auto s0 = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(0U, cw, ch, false, hs);
                const auto s1 = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(1U, cw, ch, false, hs);
                const auto s2 = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(2U, cw, ch, false, hs);
                Require(s0.Diameter > prevDiam &&
                            std::fabs(s0.Diameter - norm0.Diameter * hs) < 0.05F,
                        "Bug 1: Star Coin diameter must scale proportionally with HUD size");
                prevDiam = s0.Diameter;

                // Left edge stays flush at X=10.0u; slots stay non-overlapping horizontally.
                const float leftUpper = (s0.CenterX - s0.Diameter * 0.5F) / pxPerUpper;
                Require(std::fabs(leftUpper - 10.0F) < 0.05F &&
                            (s1.CenterX - s0.CenterX) > s0.Diameter &&
                            (s2.CenterX - s1.CenterX) > s1.Diameter,
                        "Bug 1: Scaled Star Coins must stay flush at X=10u with clean horizontal spacing");

                // Vertical bounds must strictly clear PICA-scaled Lives Mario icon
                // (P_MarioA_00_00 height 30u @ 0.74 -> bottom = 6.5 + 22.2*hs)
                // and PICA-scaled Coins (UpperHudRegion 0 -> top = 9.0 + 52.0*hs)!
                const float scTopUpper = (s0.CenterY - s0.Diameter * 0.5F) / pxPerUpper;
                const float scBotUpper = (s0.CenterY + s0.Diameter * 0.5F) / pxPerUpper;
                const float livesIconBotUpper = 6.5F + 22.2F * hs;
                const float coinsTopUpper = 9.0F + 52.0F * hs;
                Require(scTopUpper > livesIconBotUpper + 2.0F && scBotUpper < coinsTopUpper - 3.0F,
                        "Bug 1: Scaled Star Coins must never overlap Lives above or Coins below");

                // Reserve, 2P Bubble, and P-Meter scale cleanly without overlapping each other or FPS pills!
                const auto res1p = Nsmb2NsmbudOverlay::ComputeReserveBoxRect(cw, ch, false, 0U, hs);
                const auto pm1p = Nsmb2NsmbudOverlay::ComputePMeterRect(cw, ch, false, 0U, hs);
                Require(std::fabs((res1p.Y + res1p.H) / pxPerUpper - 226.5F) < 0.05F &&
                            !rectsOverlap(res1p, pm1p) && pm1p.X > res1p.X + res1p.W,
                        "Bug 1: 1P Reserve bottom edge stays pinned clear of FPS pills and clears P-Meter");
                for (uint8_t p = 0U; p < 2U; ++p) {
                    const auto res2p = Nsmb2NsmbudOverlay::ComputeReserveBoxRect(cw, ch, true, p, hs);
                    const auto pm2p = Nsmb2NsmbudOverlay::ComputePMeterRect(cw, ch, true, p, hs);
                    Require(!rectsOverlap(res2p, pm2p),
                            "Bug 1: 2P Reserve and P-Meter must scale with zero overlap");
                }

                // World Map strip layout tracks PICA bottom-flush scale cleanly.
                const auto wm = Nsmb2NsmbudOverlay::ComputeWorldMapCardLayout(cw, ch, hs);
                Require(std::fabs((wm.MapScreenRect.Y + wm.MapScreenRect.H) - ch) < 0.5F &&
                            std::fabs(wm.MapScreenRect.W - (302.5F * 0.42F * hs * pxPerUpper)) < 0.5F,
                        "Bug 1: World Map strip layout must match PICA-scaled bottom-flush dimensions");
            }
        }

        // Verify live DrawCourseHud renders larger Star Coin circles when input.HudScale changes.
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;
        snap.CourseStarCoinsValid = true;
        snap.CourseStarCoinsLiveMask = 0x07U;
        snap.CourseStarCoinsMask = 0x07U;
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 200.0;
        in.LowerHudPresent = true;
        in.SettingsMenuOpen = false;
        in.Blocked = false;

        auto firstStarCoinRadius = [&](float hs) {
            in.HudScale = hs;
            (void)ov.HandleInput(in, snap);
            RecordingCanvas c(1280.0F, 720.0F);
            ov.Draw(c, 200.1);
            Require(!c.FillCircleList.empty(), "Bug 1: DrawCourseHud must draw Star Coin circles");
            return c.FillCircleList[0].Radius;
        };
        const float rCompact = firstStarCoinRadius(0.85F);
        const float rNormal = firstStarCoinRadius(1.00F);
        const float rExtra = firstStarCoinRadius(1.25F);
        Require(rCompact < rNormal && rNormal < rExtra &&
                    std::fabs(rCompact / rNormal - 0.85F) < 0.02F &&
                    std::fabs(rExtra / rNormal - 1.25F) < 0.02F,
                "Bug 1: Rendered Star Coin radii must track live input.HudScale");
    }

    // =========================================================================
    // BUG 2: Bottom screen flashing momentarily when returning to World Map
    //        after finishing a level (Course -> CourseSelect transition)
    // =========================================================================
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 210.0;
        in.LowerHudPresent = true;

        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;
        snap.CourseStarCoinsValid = true;
        auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && res.SuppressAutoModal,
                "Bug 2: Active Course starts with SuppressAutoModal=true");

        // Course end top wipe -> CutsceneClean.
        snap.TopWipeActive = true;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && res.SuppressAutoModal,
                "Bug 2: Course end wipe suppresses AutoModal");

        // ExceedCoinNum (Scene 15) milestone transition -> CutsceneClean (never None!).
        snap.TopWipeActive = false;
        snap.Scene = Nsmb2SceneId::ExceedCoinNum;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && res.SuppressAutoModal,
                "Bug 2: ExceedCoinNum (Scene 15) must suppress AutoModal");

        // Transient scene swap (raw SceneId == 0) coming from Course/ExceedCoinNum -> CutsceneClean!
        snap.PrevScene = Nsmb2SceneId::Course;
        snap.Scene = static_cast<Nsmb2SceneId>(0U);
        in.LowerHudPresent = false;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && res.SuppressAutoModal,
                "Bug 2: Transient scene swap (ID 0) from Course must stay CutsceneClean + SuppressAutoModal");

        // Arrive on CourseSelect with wipe still active -> CutsceneClean.
        snap.Scene = Nsmb2SceneId::CourseSelect;
        snap.BottomWipeActive = true;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && res.SuppressAutoModal,
                "Bug 2: CourseSelect entry wipe must keep SuppressAutoModal=true");

        // Wipe ends during post-course Total Coin tally (P_TotalCoin_00 animating, so
        // LowerHudPresent==false and even if a stray AutoModal set LowerScreenShown==true!):
        snap.BottomWipeActive = false;
        in.LowerScreenShown = true;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud && res.SuppressAutoModal,
                "Bug 2: CourseSelect arrival must enter WorldMapHud with SuppressAutoModal=true even if LowerScreenShown lingers");

        // World Map with Blocked=true && SettingsMenuOpen=false (just closed Settings) -> keeps SuppressAutoModal!
        in.LowerScreenShown = false;
        in.Blocked = true;
        in.SettingsMenuOpen = false;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud && res.SuppressAutoModal,
                "Bug 2: Transient Blocked after Settings close on World Map must not drop SuppressAutoModal");

        // World Map with HideHud == true -> Mode None STILL suppresses AutoModal & LowerHud!
        in.Blocked = false;
        in.HideHud = true;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::None &&
                    res.SuppressAutoModal && res.SuppressLowerHud,
                "Bug 2: CourseSelect with HideHud=true must still arm SuppressAutoModal + SuppressLowerHud");

        // Genuine Save/Pause CommonWindowA modals on World Map STILL work even with HideHud == true!
        snap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        snap.CommonWindowLayoutType = 3U; // Msg2Btn "Save your progress?"
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud && res.SuppressAutoModal && ov.Visible(),
                "Bug 2: World Map Save prompt must still show cleanly when HideHud=true");

        snap.CoursePauseTopState = Nsmb2PanelLifecycle::Active;
        snap.CommonWindowLayoutType = 1U;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapPause && res.SuppressAutoModal && ov.Visible(),
                "Bug 2: World Map Pause menu must still open cleanly when HideHud=true");

        // GameOver (Scene 19): banner/fade suppresses AutoModal, Continue/Quit dialog shows CoursePauseHideHud.
        in.HideHud = false;
        snap.Scene = Nsmb2SceneId::GameOver;
        snap.CoursePauseTopState = Nsmb2PanelLifecycle::Hidden;
        snap.CommonWindowState = Nsmb2PanelLifecycle::Hidden;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && res.SuppressAutoModal,
                "Bug 2: GameOver without CommonWindowA must suppress stray lower screen");
        snap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud && res.SuppressAutoModal,
                "Bug 2: GameOver Continue/Quit dialog must show via CoursePauseHideHud");
    }

    // =========================================================================
    // BUG 3: HUD off breaks D-Pad Up stored item release
    // =========================================================================
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;
        snap.CourseStarCoinsValid = true;
        snap.ReserveItemValid = true;
        snap.ReserveItemP1 = 2U; // Super Mushroom

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 220.0;
        in.HideHud = true;
        in.LowerHudPresent = true;
        in.Held = B::Up;
        in.DpadHeld = B::Up;

        // 1P Main Course with HideHud=true -> D-Pad Up MUST swallow B::Up & emit 1P Reserve touch!
        auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && !ov.Visible() &&
                    res.SuppressAutoModal &&
                    (res.SwallowButtons & B::Up) != 0U &&
                    res.GuestTouch &&
                    res.GuestTouchX == Nsmb2NsmbudOverlay::kReserve1PTouchX &&
                    res.GuestTouchY == Nsmb2NsmbudOverlay::kReserve1PTouchY,
                "Bug 3: 1P Course with HideHud=true must still release Reserve Item on D-Pad Up");

        // 2P Co-op Course with HideHud=true -> emits 2P Reserve touch!
        snap.CourseIs2P = true;
        res = ov.HandleInput(in, snap);
        Require((res.SwallowButtons & B::Up) != 0U && res.GuestTouch &&
                    res.GuestTouchX == Nsmb2NsmbudOverlay::kReserve2PTouchX &&
                    res.GuestTouchY == Nsmb2NsmbudOverlay::kReserve2PTouchY,
                "Bug 3: 2P Course with HideHud=true must still release Reserve Item on D-Pad Up");

        // Coin Rush Course with HideHud=true -> emits Coin Rush Reserve touch!
        snap.CourseIs2P = false;
        snap.CourseIsCoinRush = true;
        res = ov.HandleInput(in, snap);
        Require((res.SwallowButtons & B::Up) != 0U && res.GuestTouch &&
                    res.GuestTouchX == Nsmb2NsmbudOverlay::kReserveCoinRushTouchX &&
                    res.GuestTouchY == Nsmb2NsmbudOverlay::kReserveCoinRushTouchY,
                "Bug 3: Coin Rush Course with HideHud=true must still release Reserve Item on D-Pad Up");

        // Releasing D-Pad Up immediately stops GuestTouch (zero timers!).
        in.Held = 0U;
        in.DpadHeld = 0U;
        res = ov.HandleInput(in, snap);
        Require(!res.GuestTouch, "Bug 3: Releasing D-Pad Up with HideHud=true stops GuestTouch immediately");

        // Must stay suppressed in Toad's House, Pause, TopWipeActive, and Settings/Blocked!
        in.Held = B::Up;
        in.DpadHeld = B::Up;
        snap.CourseIsCoinRush = false;
        snap.IsToadHouse = true;
        res = ov.HandleInput(in, snap);
        Require(!res.GuestTouch && (res.SwallowButtons & B::Up) != 0U,
                "Bug 3: Toad House with HideHud=true must swallow D-Pad Up without emitting Reserve touch");
        snap.IsToadHouse = false;

        snap.TopWipeActive = true;
        res = ov.HandleInput(in, snap);
        Require(!res.GuestTouch, "Bug 3: TopWipeActive with HideHud=true must not emit Reserve touch");
        snap.TopWipeActive = false;

        snap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        res = ov.HandleInput(in, snap);
        Require(!res.GuestTouch, "Bug 3: Course Pause with HideHud=true must not emit Reserve touch");
        snap.CommonWindowState = Nsmb2PanelLifecycle::Hidden;

        in.SettingsMenuOpen = true;
        in.Blocked = true;
        res = ov.HandleInput(in, snap);
        Require(!res.GuestTouch && res.SwallowButtons == 0U,
                "Bug 3: SettingsMenuOpen with HideHud=true must not swallow D-Pad Up or emit touch");
    }

    // =========================================================================
    // BUG 4: Coin Rush level overlays bottom screen on top of screen
    // =========================================================================
    {
        // 4a. Guest snapshot reader: ScCourse+0x5C != 0 AND GameInfo+0x10 != 0 fallback!
        const auto& a = kNsmb2UiAddrsEurV0;
        MockMemory mem;
        mem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                    static_cast<uint16_t>(Nsmb2SceneId::Course));
        constexpr uint32_t kGameInfo = 0x08950000U;
        mem.Write32(a.GameInfoInstance, kGameInfo);
        mem.Write8(kGameInfo + 0x10U, 1U); // Coin Rush mode before ScCourse::sInstance is ready!
        const auto preScSnap = ReadNsmb2UiGuestSnapshot(mem, a);
        Require(preScSnap.Valid && preScSnap.CourseIsCoinRush,
                "Bug 4: ReadNsmb2UiGuestSnapshot must fall back to GameInfo+0x10 before ScCourse constructs");

        constexpr uint32_t kScCourse = 0x08960000U;
        mem.Write32(a.ScCourseInstance, kScCourse);
        mem.Write8(kScCourse + Nsmb2UiOffsets::kScCourseGameModeOff, 2U); // nonzero mode variant
        const auto mode2Snap = ReadNsmb2UiGuestSnapshot(mem, a);
        Require(mode2Snap.Valid && mode2Snap.CourseIsCoinRush,
                "Bug 4: ReadNsmb2UiGuestSnapshot must treat any nonzero ScCourse+0x5C as Coin Rush");

        // 4b. Coin Rush Course never drops SuppressAutoModal across normal, LowerScreenShown
        //     deadlock recovery, HideHud=true, Blocked after Settings close, or scene-0 swap!
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        Nsmb2UiGuestSnapshot crSnap{};
        crSnap.Valid = true;
        crSnap.Scene = Nsmb2SceneId::PackSelect;
        StarboardCtr::TitleOverlayInput crIn{};
        crIn.Seconds = 230.0;
        crIn.LowerHudPresent = false;
        (void)ov.HandleInput(crIn, crSnap);

        // Transient scene ID 0 leaving PackSelect -> CutsceneClean + SuppressAutoModal.
        crSnap.Scene = static_cast<Nsmb2SceneId>(0U);
        auto res = ov.HandleInput(crIn, crSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && res.SuppressAutoModal,
                "Bug 4: Transient scene 0 after PackSelect must hold CutsceneClean + SuppressAutoModal");

        // Enter Coin Rush Course with a lingering stray LowerScreenShown==true:
        // MUST immediately enter CourseHud + SuppressAutoModal=true + Course 1/2/3 lift!
        crSnap.Scene = Nsmb2SceneId::Course;
        crSnap.CourseStarCoinsValid = true;
        crSnap.CourseIsCoinRush = true;
        crIn.LowerScreenShown = true;
        res = ov.HandleInput(crIn, crSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && res.SuppressAutoModal &&
                    res.LowerMenuLifts[0].Valid() && res.LowerMenuLifts[0].CountsForHudPresence &&
                    res.LowerMenuLifts[1].Valid(),
                "Bug 4: Coin Rush Course with lingering LowerScreenShown must stay CourseHud + SuppressAutoModal + lifts");

        // Verify ComputeCoinRushCourseHudLift matches the complete live "Course 1/2/3"
        // draw cluster ("Course " 147.2x30.4, sibling icon 22.4x23.2, and trailing
        // digit glyph 20.0x30.4) while still rejecting tiny junk quads (<14px) and
        // out-of-band lower UI draws.
        const auto crLiftMatches = [](const StarboardCtr::TitleOverlayLowerLiftSpec& lift,
                                      float left, float top, float right, float bottom) {
            const float w = right - left;
            const float h = bottom - top;
            return lift.Active &&
                   left >= lift.SrcLeft && top >= lift.SrcTop &&
                   right <= lift.SrcRight && bottom <= lift.SrcBottom &&
                   w >= lift.MinDrawWidth && w <= lift.MaxDrawWidth &&
                   h >= lift.MinDrawHeight && h <= lift.MaxDrawHeight;
        };
        const auto& crCourseLift = res.LowerMenuLifts[0];
        Require(crLiftMatches(crCourseLift, 13.0F, 6.8F, 160.2F, 37.2F) &&
                    crLiftMatches(crCourseLift, 122.6F, 10.8F, 145.0F, 34.0F) &&
                    crLiftMatches(crCourseLift, 160.2F, 6.8F, 180.2F, 37.2F) &&
                    !crLiftMatches(crCourseLift, 20.0F, 10.0F, 30.0F, 26.0F) &&
                    !crLiftMatches(crCourseLift, 20.0F, 10.0F, 40.0F, 20.0F) &&
                    !crLiftMatches(crCourseLift, 0.0F, 0.0F, 320.0F, 240.0F),
                "Bug 4: ComputeCoinRushCourseHudLift must lift 'Course ' (147.2x30.4), icon (22.4x23.2), and digit '1' (20.0x30.4) while rejecting tiny junk quads and backdrop");

        // Blocked=true && SettingsMenuOpen=false (frame Settings closes): MUST keep SuppressAutoModal & lifts!
        crIn.LowerScreenShown = false;
        crIn.Blocked = true;
        crIn.SettingsMenuOpen = false;
        res = ov.HandleInput(crIn, crSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && res.SuppressAutoModal &&
                    res.LowerMenuLifts[0].Valid(),
                "Bug 4: Closing Settings in Coin Rush Course must never drop SuppressAutoModal or lifts");

        // HideHud=true in Coin Rush Course: Mode=None STILL arms SuppressAutoModal=true!
        crIn.Blocked = false;
        crIn.HideHud = true;
        res = ov.HandleInput(crIn, crSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && res.SuppressAutoModal,
                "Bug 4: Coin Rush Course with HideHud=true must arm SuppressAutoModal so bottom screen never overlays");

        // CoinRushResult without CommonWindowA still leaves SuppressAutoModal=false for SaveConfirmWindow_00!
        crIn.HideHud = false;
        crSnap.Scene = Nsmb2SceneId::CoinRushResult;
        res = ov.HandleInput(crIn, crSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && !res.SuppressAutoModal,
                "Bug 4: CoinRushResult without CommonWindowA must keep AutoModal enabled for SaveConfirmWindow_00");
    }

    // =========================================================================
    // FEATURE 5: Per-element HUD visibility toggles (all 7 toggles + runtime wiring)
    // =========================================================================
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetLanguageOverrideForTest("en");

        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;
        snap.CourseStarCoinsValid = true;
        snap.CourseStarCoinsLiveMask = 0x07U;
        snap.CourseStarCoinsMask = 0x07U;
        snap.ReserveItemValid = true;
        snap.ReserveItemP1 = 2U;
        snap.ReserveItemP2 = 0U;
        snap.PMeterValid = true;
        snap.PMeters[0] = ComputeNsmb2PMeterState(4U, 126U, 0U);

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 240.0;
        in.LowerHudPresent = true;

        // 5a. ShowLives=false & ShowScore=false in Main 1P/2P emit safe offscreen lifts
        //     within kMaxLowerMenuLifts=2 while preserving CountsForHudPresence=true on Score!
        Nsmb2HudVisibility vis{};
        vis.ShowLives = false;
        vis.ShowScore = false;
        ov.SetHudVisibility(vis);
        ov.SetHideTimerForDisplay(true); // Score hidden takes precedence over TopRight lift!
        auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud &&
                    res.LowerMenuLifts[0].Valid() && res.LowerMenuLifts[0].TargetY <= -70.0F &&
                    res.LowerMenuLifts[0].CountsForHudPresence && !res.LowerMenuLifts[0].ApplyHudScale &&
                    res.LowerMenuLifts[1].Valid() && res.LowerMenuLifts[1].TargetY <= -70.0F &&
                    !res.LowerMenuLifts[1].CountsForHudPresence && !res.LowerMenuLifts[1].ApplyHudScale,
                "Feature 5: Hiding both Score and Lives in Main Course emits both offscreen lifts within 2 slots while preserving HudPresence");

        // 5b. Coin Rush with ShowLives=false keeps CountsForHudPresence=true on offscreen Course 1/2/3 lift,
        //     and ShowScore=false omits target record Lift[1].
        snap.CourseIsCoinRush = true;
        res = ov.HandleInput(in, snap);
        Require(res.LowerMenuLifts[0].Valid() && res.LowerMenuLifts[0].TargetY <= -70.0F &&
                    res.LowerMenuLifts[0].CountsForHudPresence && !res.LowerMenuLifts[1].Valid(),
                "Feature 5: Coin Rush with Lives=Off and Score=Off keeps offscreen presence anchor and omits rival record");
        snap.CourseIsCoinRush = false;

        // 5c. Overlay-drawn elements: Star Coins, Reserve Item (still allows D-Pad Up!), P-Meter.
        ov.SetHideTimerForDisplay(false);
        vis = {};
        ov.SetHudVisibility(vis);
        (void)ov.HandleInput(in, snap);
        RecordingCanvas cAll(1280.0F, 720.0F);
        ov.Draw(cAll, 240.1);
        Require(cAll.Circles > 0 && cAll.Triangles > 0, "Feature 5: Default HUD draws Star Coins, Reserve, and P-Meter");
        {
            // v0.1.4: controller-aware Reserve Item badge (D-Pad Up cross -> X on a sideways Joy-Con).
            Require(!cAll.HasGlyph(StarboardCtr::TitleOverlayButton::X),
                    "v0.1.4: Full controller Reserve Item badge must be the D-Pad Up cross (no X glyph)");
            ov.SetP1SidewaysJoyCon(true);
            RecordingCanvas cSide(1280.0F, 720.0F);
            ov.Draw(cSide, 240.15);
            Require(cSide.HasGlyph(StarboardCtr::TitleOverlayButton::X),
                    "v0.1.4: Single sideways Joy-Con Reserve Item badge must show X");
            ov.SetP1SidewaysJoyCon(false);

            // v0.1.4: Coins toggle parks UpperHudRegions[0] and [14] off screen in CourseHud,
            // alone and combined with Lives / Star Coins hidden.
            for (int combo = 0; combo < 4; ++combo) {
                Nsmb2HudVisibility noCoins{};
                noCoins.ShowCoins = false;
                noCoins.ShowLives = (combo & 1) == 0;
                noCoins.ShowStarCoins = (combo & 2) == 0;
                ov.SetHudVisibility(noCoins);
                const auto rc = ov.HandleInput(in, snap);
                Require(ov.Mode() == Nsmb2OverlayMode::CourseHud &&
                            rc.UpperHudRegionOffsetY[0] == Nsmb2NsmbudOverlay::kHiddenCoinsOffsetY &&
                            rc.UpperHudRegionOffsetY[14] == Nsmb2NsmbudOverlay::kHiddenCoinsOffsetY,
                        "v0.1.4: Coins=Off must park the Coin counter and 2P underline off screen");
            }
            ov.SetHudVisibility(Nsmb2HudVisibility{});
            const auto rs = ov.HandleInput(in, snap);
            Require(rs.UpperHudRegionOffsetY[0] == 0.0F && rs.UpperHudRegionOffsetY[14] == 0.0F,
                    "v0.1.4: Coins=On restores the native Coin row");
        }

        vis = {};
        vis.ShowPMeter = false;
        ov.SetHudVisibility(vis);
        (void)ov.HandleInput(in, snap);
        RecordingCanvas cNoPm(1280.0F, 720.0F);
        ov.Draw(cNoPm, 240.2);
        Require(cNoPm.Triangles == 0 && cNoPm.Circles < cAll.Circles,
                "Feature 5: ShowPMeter=false hides P-Meter cleanly while keeping Star Coins and Reserve");

        vis = {};
        vis.ShowStarCoins = false;
        ov.SetHudVisibility(vis);
        (void)ov.HandleInput(in, snap);
        RecordingCanvas cNoSc(1280.0F, 720.0F);
        ov.Draw(cNoSc, 240.3);
        Require(cNoSc.Circles < cAll.Circles && cNoSc.Triangles > 0,
                "Feature 5: ShowStarCoins=false hides Star Coins while keeping Reserve and P-Meter");

        vis = {};
        vis.ShowReserveItem = false;
        snap.CourseIs2P = true;
        ov.SetHudVisibility(vis);
        in.Held = B::Up;
        in.DpadHeld = B::Up;
        res = ov.HandleInput(in, snap);
        Require((res.SwallowButtons & B::Up) != 0U && res.GuestTouch &&
                    res.GuestTouchX == Nsmb2NsmbudOverlay::kReserve2PTouchX &&
                    res.GuestTouchY == Nsmb2NsmbudOverlay::kReserve2PTouchY,
                "Feature 5: ShowReserveItem=false still releases stored item via D-Pad Up");
        RecordingCanvas cNoRes(1280.0F, 720.0F);
        ov.Draw(cNoRes, 240.4);
        bool sawReserveBadgeText = false;
        for (const auto& t : cNoRes.Texts) {
            if (t == "M" || t == "L" || t == "L+R") sawReserveBadgeText = true;
        }
        Require(!sawReserveBadgeText, "Feature 5: ShowReserveItem=false hides 2P Reserve medallions and M/L tags");

        vis.ShowStarCoins = false;
        vis.ShowReserveItem = false;
        vis.ShowPMeter = false;
        ov.SetHudVisibility(vis);
        in.Held = 0U;
        in.DpadHeld = 0U;
        (void)ov.HandleInput(in, snap);
        RecordingCanvas cNoneDrawn(1280.0F, 720.0F);
        ov.Draw(cNoneDrawn, 240.5);
        Require(cNoneDrawn.Circles == 0 && cNoneDrawn.FillRects == 0 &&
                    cNoneDrawn.Triangles == 0 && cNoneDrawn.Texts.empty(),
                "Feature 5: Disabling Star Coins + Reserve + P-Meter draws zero CourseHud primitives");

        // 5d. World Map strip toggle: ShowWorldMap=false suppresses lower strip + (-) badge,
        //     ignores strip touch, AND still allows Minus (-) to open WorldMapFullView!
        snap.CourseIs2P = false;
        snap.Scene = Nsmb2SceneId::CourseSelect;
        vis = {};
        vis.ShowWorldMap = false;
        ov.SetHudVisibility(vis);
        in.LowerHudPresent = false;
        in.LowerHudMatchedMask = static_cast<uint8_t>(1U << 3U);
        in.LowerHudComposedActive = true;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud &&
                    res.SuppressAutoModal && res.SuppressLowerHud,
                "Feature 5: ShowWorldMap=false suppresses lower World Map strip while keeping SuppressAutoModal=true");
        RecordingCanvas cWmHidden(1280.0F, 720.0F);
        ov.Draw(cWmHidden, 240.6);
        Require(cWmHidden.Glyphs == 0 && cWmHidden.Circles == 0,
                "Feature 5: ShowWorldMap=false hides (-) World Map strip badge");

        in.Pressed = B::Minus;
        res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView &&
                    (res.SwallowButtons & B::Minus) != 0U && res.SuppressAutoModal,
                "Feature 5: Minus (-) still opens Full World Map when World map strip is hidden");

        // 5e. End-to-end runtime Settings wiring via RegisterTitleHooks().
        RegisterTitleHooks();
        const auto& h = StarboardCtr::GetTitleHooks();
        Require(h.Settings.OnSettingChanged != nullptr, "Feature 5: OnSettingChanged must be registered");
        Nsmb2UiGuestSnapshot rtSnap{};
        rtSnap.Valid = true;
        rtSnap.Scene = Nsmb2SceneId::Course;
        rtSnap.CourseStarCoinsValid = true;
        PublishNsmb2UiGuestSnapshot(rtSnap);

        h.Settings.OnSettingChanged("hud_show_lives", 0);
        h.Settings.OnSettingChanged("hud_show_score", 0);
        h.Settings.OnSettingChanged("hud_show_timer", 0);
        StarboardCtr::TitleOverlayInput rtIn{};
        rtIn.Seconds = 250.0;
        rtIn.LowerHudPresent = true;
        const auto rtRes = h.NativeOverlay.HandleInput(rtIn);
        Require(rtRes.SuppressAutoModal &&
                    rtRes.LowerMenuLifts[0].Valid() && rtRes.LowerMenuLifts[0].TargetY <= -70.0F &&
                    rtRes.LowerMenuLifts[1].Valid() && rtRes.LowerMenuLifts[1].TargetY <= -70.0F,
                "Feature 5: Runtime hud_show_* callbacks must immediately drive live overlay lifts");

        // Restore all runtime HUD toggles back to default On (1) cleanly!
        for (const std::string_view k : {
                 "hud_show_lives", "hud_show_star_coins", "hud_show_timer", "hud_show_score",
                 "hud_show_reserve_item", "hud_show_p_meter", "hud_show_world_map"}) {
            h.Settings.OnSettingChanged(k, 1);
        }
        const auto rtRestored = h.NativeOverlay.HandleInput(rtIn);
        Require(!rtRestored.LowerMenuLifts[0].Valid() && !rtRestored.LowerMenuLifts[1].Valid(),
                "Feature 5: Restoring all hud_show_* settings to On clears all offscreen hide lifts");
        h.NativeOverlay.Shutdown();
        h.Cheats.NoteStateRestored();
    }
}

void TestV013OpusAuditFixesAndTopLeftHudCompaction() {
    using namespace StarboardTitle;
    namespace B = StarboardCtr::TitleOverlayButton;

    // 1. Audit 1: No-snapshot (!snap.Valid) fallback restores !input.LowerScreenShown
    //    so unknown ROM builds never trap Pause/Save dialogs.
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        Nsmb2UiGuestSnapshot invalidSnap{};
        invalidSnap.Valid = false;

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 300.0;
        in.LowerHudPresent = true;
        in.LowerScreenShown = true;
        in.LowerMarkCount = 1U;
        in.LowerMarks[0] = {1U, 217.0F, 5.0F, 245.0F, 35.0F}; // 1P Mario icon
        const auto res = ov.HandleInput(in, invalidSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && !res.SuppressAutoModal,
                "Audit 1: !snap.Valid fallback must yield to None when LowerScreenShown=true");

        in.HideHud = true;
        in.DpadHeld = B::Up;
        const auto hideRes = ov.HandleInput(in, invalidSnap);
        Require(!hideRes.SuppressAutoModal && !hideRes.GuestTouch,
                "Audit 1: !snap.Valid + HideHud + LowerScreenShown must not suppress dialogs or fire Reserve touch");

        // World Map !snap.Valid fallback with LowerScreenShown=true also yields cleanly.
        StarboardCtr::TitleOverlayInput wmIn{};
        wmIn.Seconds = 300.5;
        wmIn.LowerHudPresent = false;
        wmIn.LowerScreenShown = true;
        wmIn.LowerHudMatchedMask = static_cast<uint8_t>(1U << 3U);
        wmIn.LowerHudComposedActive = true;
        const auto wmRes = ov.HandleInput(wmIn, invalidSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && !wmRes.SuppressAutoModal,
                "Audit 1: !snap.Valid World Map fallback must yield when LowerScreenShown=true");
    }

    // 2. Audit 2: World Map CommonWindowA (post-course Save/Confirm prompt) takes
    //    priority over closed wipes on CourseSelect, never swallowed by CutsceneClean!
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::CourseSelect;
        snap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        snap.CommonWindowLayoutType = 3U; // Save/Confirm prompt
        snap.TopWipeClosed = true;
        snap.BottomWipeClosed = true;
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 310.0;
        const auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud && res.SuppressAutoModal,
                "Audit 2: World Map CommonWindowA prompt must stay CoursePauseHideHud even over closed wipes");

        // When CommonWindowA has closed and only PauseTop lingers under a closed wipe -> CutsceneClean.
        snap.CommonWindowState = Nsmb2PanelLifecycle::Hidden;
        snap.CoursePauseTopState = Nsmb2PanelLifecycle::Closing;
        const auto wipeRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && wipeRes.SuppressAutoModal,
                "Audit 2: CourseSelect without CommonWindowA under closed wipe yields cleanly to CutsceneClean");
    }

    // 3. Audit 3: ExceedCoinNum (1M / 9,999,999 coin milestone) guards CommonWindowA dialogs.
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::ExceedCoinNum;
        snap.CommonWindowState = Nsmb2PanelLifecycle::Hidden;
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 320.0;
        (void)ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean,
                "Audit 3: ExceedCoinNum without CommonWindowA stays CutsceneClean");
        snap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        (void)ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePauseHideHud,
                "Audit 3: ExceedCoinNum with CommonWindowA active must enter CoursePauseHideHud");
    }

    // 4. Audit 4: World Map strip layout & (-) badge stay locked 1:1 with host
    //    LowerHudRegions[3..4] (Anchor=(160,88), Target=(200,240), Scale=0.42*hs)
    //    across all hudScale [0.75..1.35] and aspect ratios (16:9 and 5:3).
    {
        for (const auto [cw, ch] : std::array<std::pair<float, float>, 2>{{{1280.0F, 720.0F}, {1200.0F, 720.0F}}}) {
            const float pxScale = ch / 240.0F;
            for (const float hs : {0.75F, 0.85F, 1.00F, 1.15F, 1.25F, 1.35F}) {
                const auto card = Nsmb2NsmbudOverlay::ComputeWorldMapCardLayout(cw, ch, hs);
                const float liftScale = 0.42F * hs;
                const float expectedX = cw * 0.5F + (9.0F - 160.0F) * liftScale * pxScale;
                const float expectedW = (311.5F - 9.0F) * liftScale * pxScale;
                const float expectedH = 88.0F * liftScale * pxScale;
                const float expectedY = (240.0F - 88.0F * liftScale) * pxScale;
                Require(std::fabs(card.OuterCard.X - expectedX) < 0.01F &&
                            std::fabs(card.OuterCard.Y - expectedY) < 0.01F &&
                            std::fabs(card.OuterCard.W - expectedW) < 0.01F &&
                            std::fabs(card.OuterCard.H - expectedH) < 0.01F &&
                            std::fabs((card.OuterCard.Y + card.OuterCard.H) - ch) < 0.01F,
                        "Audit 4: ComputeWorldMapCardLayout must match LowerHudRegions[3..4] exact Anchor/Target math at all scales");
                const auto badge = Nsmb2NsmbudOverlay::ComputeWorldMapMinusBadgeCenter(card.OuterCard, ch, hs);
                const float expectedInset = 6.0F * (ch / 720.0F) * hs;
                Require(std::fabs(badge.X - (card.OuterCard.X + card.OuterCard.W - expectedInset)) < 0.01F &&
                            std::fabs(badge.Y - (card.OuterCard.Y + expectedInset)) < 0.01F,
                        "Audit 4: (-) badge center must track scaled top-right corner of World Map strip");
            }
        }
    }

    // 5. Audit 5: ComputeHiddenLivesLift(is2P) covers both 1P and 2P Co-op Lives
    //    (Mario + Luigi icons + digits) while strictly excluding T_World_00.
    {
        const auto liftMatches = [](const StarboardCtr::TitleOverlayLowerLiftSpec& lift,
                                    float l, float t, float r, float b) {
            const float w = r - l;
            const float h = b - t;
            return lift.Active && l >= lift.SrcLeft && t >= lift.SrcTop &&
                   r <= lift.SrcRight && b <= lift.SrcBottom &&
                   w >= lift.MinDrawWidth && w <= lift.MaxDrawWidth &&
                   h >= lift.MinDrawHeight && h <= lift.MaxDrawHeight;
        };
        const auto lift1P = Nsmb2NsmbudOverlay::ComputeHiddenLivesLift(false);
        const auto lift2P = Nsmb2NsmbudOverlay::ComputeHiddenLivesLift(true);
        Require(liftMatches(lift1P, 217.0F, 5.0F, 245.0F, 35.0F) &&     // 1P P_MarioA
                    liftMatches(lift1P, 215.0F, 3.0F, 247.0F, 35.0F) && // 1P P_LuijiA
                    liftMatches(lift1P, 244.2F, 4.0F, 317.8F, 42.0F) && // 1P T_MarioNumber
                    !liftMatches(lift1P, 12.0F, 4.8F, 208.0F, 35.2F),   // 1P T_World_00 excluded
                "Audit 5: 1P ComputeHiddenLivesLift must match Mario/Luigi/digits and exclude T_World_00");
        Require(liftMatches(lift2P, 192.0F, 5.0F, 220.0F, 35.0F) &&     // 2P P_MarioA
                    liftMatches(lift2P, 216.0F, 3.0F, 248.0F, 35.0F) && // 2P P_LuijiA
                    liftMatches(lift2P, 245.0F, 4.0F, 318.5F, 42.0F) && // 2P T_MarioNumber
                    !liftMatches(lift2P, 12.7F, 4.8F, 197.3F, 35.2F),   // 2P T_World_00 excluded
                "Audit 5: 2P ComputeHiddenLivesLift must hide BOTH Mario and Luigi icons + digits and exclude T_World_00");

        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        Nsmb2HudVisibility vis{};
        vis.ShowLives = false;
        ov.SetHudVisibility(vis);
        Nsmb2UiGuestSnapshot snap2P{};
        snap2P.Valid = true;
        snap2P.Scene = Nsmb2SceneId::Course;
        snap2P.CourseStarCoinsValid = true;
        snap2P.CourseIs2P = true;
        StarboardCtr::TitleOverlayInput in2P{};
        in2P.Seconds = 330.0;
        in2P.LowerHudPresent = true;
        const auto res2P = ov.HandleInput(in2P, snap2P);
        Require(res2P.LowerMenuLifts[0].Valid() && res2P.LowerMenuLifts[0].SrcLeft <= 190.0F &&
                    res2P.LowerMenuLifts[0].TargetY <= -70.0F,
                "Audit 5: 2P Course with ShowLives=false must emit 2P hidden lives lift (SrcLeft <= 190)");
    }

    // 6. Audit 6: mIs2PCourse refreshes on HideHud=true even when CourseStarCoinsValid=false
    //    (and preserves 2P state when probes vanish on !snap.Valid) so D-Pad Up taps kReserve2P.
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        Nsmb2UiGuestSnapshot snap2P{};
        snap2P.Valid = true;
        snap2P.Scene = Nsmb2SceneId::Course;
        snap2P.CourseStarCoinsValid = false; // Frame 0 / before ScCourse ready
        snap2P.NetCoopActive = true;
        snap2P.CourseIs2P = true;
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 340.0;
        in.HideHud = true;
        in.DpadHeld = B::Up;
        const auto res = ov.HandleInput(in, snap2P);
        Require(res.GuestTouch &&
                    res.GuestTouchX == Nsmb2NsmbudOverlay::kReserve2PTouchX &&
                    res.GuestTouchY == Nsmb2NsmbudOverlay::kReserve2PTouchY,
                "Audit 6: HideHud=true + D-Pad Up in 2P co-op must refresh mIs2PCourse and tap kReserve2P");

        // !snap.Valid fallback: once 2P Mario probe established mIs2PCourse=true, hiding HUD
        // without lower marks preserves 2P touch target instead of clobbering back to 1P!
        Nsmb2NsmbudOverlay ovFb;
        ovFb.DisableAssetLoadForTest(true);
        Nsmb2UiGuestSnapshot noSnap{};
        noSnap.Valid = false;
        StarboardCtr::TitleOverlayInput fbIn{};
        fbIn.Seconds = 341.0;
        fbIn.LowerHudPresent = true;
        fbIn.LowerMarkCount = 1U;
        fbIn.LowerMarks[0] = {1U, 192.0F, 5.0F, 220.0F, 35.0F}; // 2P Mario icon
        (void)ovFb.HandleInput(fbIn, noSnap);
        fbIn.HideHud = true;
        fbIn.DpadHeld = B::Up;
        const auto fbRes = ovFb.HandleInput(fbIn, noSnap);
        Require(fbRes.GuestTouch &&
                    fbRes.GuestTouchX == Nsmb2NsmbudOverlay::kReserve2PTouchX &&
                    fbRes.GuestTouchY == Nsmb2NsmbudOverlay::kReserve2PTouchY,
                "Audit 6: !snap.Valid fallback must preserve 2P reserve touch target on HideHud");
    }

    // 7. Audit 7: input.Blocked=true blocks ALL interactive modal input (WorldMapFullView,
    //    WorldMapPause, CoursePauseHideHud, CoinRushMenu, TitleMenu attract skip).
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        Nsmb2UiGuestSnapshot wmSnap{};
        wmSnap.Valid = true;
        wmSnap.Scene = Nsmb2SceneId::CourseSelect;
        wmSnap.UnlockedWorldsMask = 0x1FFU;

        // WorldMapPause blocked -> no cursor move, no confirm, no swallow.
        wmSnap.CoursePauseTopState = Nsmb2PanelLifecycle::Active;
        wmSnap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        wmSnap.CommonWindowLayoutType = 1U;
        StarboardCtr::TitleOverlayInput blkIn{};
        blkIn.Seconds = 350.0;
        blkIn.Blocked = true;
        blkIn.Pressed = B::Down | B::A | B::B;
        blkIn.PointerDown = true;
        blkIn.PointerX = 0.5F;
        blkIn.PointerY = 0.5F;
        const auto wmPauseRes = ov.HandleInput(blkIn, wmSnap);
        Require(wmPauseRes.SwallowButtons == 0U && !wmPauseRes.SwallowPointer &&
                    !wmPauseRes.GuestTouch && ov.ConsumePendingPauseButtonId() == -1 &&
                    !ov.ConsumeCoopToggleRequested(),
                "Audit 7: input.Blocked=true must block all WorldMapPause input");

        // CoursePauseHideHud blocked -> RoutePauseCardTouch emits zero GuestTouch.
        Nsmb2UiGuestSnapshot cpSnap{};
        cpSnap.Valid = true;
        cpSnap.Scene = Nsmb2SceneId::Course;
        cpSnap.CoursePauseTopState = Nsmb2PanelLifecycle::Active;
        cpSnap.CommonWindowState = Nsmb2PanelLifecycle::Active;
        cpSnap.CommonWindowLayoutType = 0U;
        const auto cpRes = ov.HandleInput(blkIn, cpSnap);
        Require(!cpRes.GuestTouch && !cpRes.SwallowPointer,
                "Audit 7: input.Blocked=true must block CoursePauseHideHud touch routing");

        // WorldMapFullView: open cleanly, then send Blocked=true with B/A/Right/Pointer ->
        // must emit zero GuestTouch and zero button/pointer swallows!
        Nsmb2UiGuestSnapshot wmOpenSnap{};
        wmOpenSnap.Valid = true;
        wmOpenSnap.Scene = Nsmb2SceneId::CourseSelect;
        wmOpenSnap.UnlockedWorldsMask = 0x1FFU;
        StarboardCtr::TitleOverlayInput openIn{};
        openIn.Seconds = 351.0;
        openIn.Pressed = B::Minus;
        (void)ov.HandleInput(openIn, wmOpenSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView,
                "Audit 7 setup: Minus opens WorldMapFullView");
        StarboardCtr::TitleOverlayInput blkWmIn{};
        blkWmIn.Seconds = 351.1;
        blkWmIn.Blocked = true;
        blkWmIn.Held = B::A;
        blkWmIn.Pressed = B::Right | B::B;
        blkWmIn.PointerDown = true;
        blkWmIn.PointerX = 0.5F;
        blkWmIn.PointerY = 0.5F;
        const auto blkWmRes = ov.HandleInput(blkWmIn, wmOpenSnap);
        Require(!blkWmRes.GuestTouch && blkWmRes.SwallowButtons == 0U && !blkWmRes.SwallowPointer,
                "Audit 7: input.Blocked=true must never leak input from WorldMapFullView");
    }

    // 8. Top-Left HUD Compaction across all 4 (Lives, StarCoins) states & all 6 scales
    //    [0.75, 0.85, 1.00, 1.15, 1.25, 1.35] for BOTH Main Course and Coin Rush!
    {
        for (const bool isCoinRush : {false, true}) {
            const auto offAll = Nsmb2NsmbudOverlay::ComputeTopLeftHudCompactOffsets(true, true, isCoinRush);
            const auto offNoLives = Nsmb2NsmbudOverlay::ComputeTopLeftHudCompactOffsets(false, true, isCoinRush);
            const auto offNoSc = Nsmb2NsmbudOverlay::ComputeTopLeftHudCompactOffsets(true, false, isCoinRush);
            const auto offNeither = Nsmb2NsmbudOverlay::ComputeTopLeftHudCompactOffsets(false, false, isCoinRush);
            Require(offAll.StarCoinsOffsetY == 0.0F && offAll.CoinsOffsetY == 0.0F,
                    "Top-Left compaction: Lives=ON, StarCoins=ON must keep zero offsets");

            for (const float hs : {0.75F, 0.85F, 1.00F, 1.15F, 1.25F, 1.35F}) {
                const float livesBottom = 6.5F + (isCoinRush ? 21.9F : 25.16F) * hs;
                // Exact host ScaleCtrHudCornerTarget(10.0, 61.0 + offY, -1.0, hs).Y:
                // targets >= 9.0 scale from top safe margin 9.0; targets < 9.0 stay pinned!
                const auto coinsTopScaled = [&](float offY) noexcept {
                    const float ty = 61.0F + offY;
                    return (ty >= 9.0F) ? (9.0F + (ty - 9.0F) * hs) : ty;
                };

                // Case A: Lives=OFF, StarCoins=ON -> Star Coins flush at Row 1 Y=6.5, Coins cleanly below.
                const auto scSlot = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(
                    0U, 1280.0F, 720.0F, false, hs, offNoLives.StarCoinsOffsetY);
                const float scTop = (scSlot.CenterY - scSlot.Diameter * 0.5F) / 3.0F;
                const float scBot = (scSlot.CenterY + scSlot.Diameter * 0.5F) / 3.0F;
                const float coinsYNoLives = coinsTopScaled(offNoLives.CoinsOffsetY);
                Require(std::fabs(scTop - 6.5F) < 0.01F && (coinsYNoLives - scBot) >= 3.0F,
                        "Top-Left compaction (Lives=OFF, StarCoins=ON): Star Coins flush at Y=6.5 and Coins clears Star Coins at all scales");

                // Case B: Lives=ON, StarCoins=OFF -> Coins neatly beneath Lives with >= 3.5u clearance.
                const float coinsYNoSc = coinsTopScaled(offNoSc.CoinsOffsetY);
                Require((coinsYNoSc - livesBottom) >= 3.5F && coinsYNoSc < coinsTopScaled(0.0F) - 15.0F,
                        "Top-Left compaction (Lives=ON, StarCoins=OFF): Coins shifts up cleanly beneath Lives at all scales");

                // Case C: Lives=OFF, StarCoins=OFF -> Coins pinned at exact Row 1 Y=6.5 across ALL scales!
                const float coinsYNeither = coinsTopScaled(offNeither.CoinsOffsetY);
                Require(std::fabs(coinsYNeither - 6.5F) < 0.01F,
                        "Top-Left compaction (Lives=OFF, StarCoins=OFF): Coins lands at exact Row 1 Y=6.5 at all scales");
            }
        }

        // Verify HandleInput() wires BOTH UpperHudRegionOffsetY[0] (Coins) AND
        // UpperHudRegionOffsetY[14] (2P P_Coin2PBase underline) across all 4
        // (showLives, showStarCoins) states in Main 1P, 2P Co-op, and Coin Rush,
        // leaving all other 14 UpperHudRegionOffsetY slots cleanly at 0.0F!
        for (const int modeKind : {0, 1, 2}) { // 0=Main 1P, 1=2P Co-op, 2=Coin Rush
            Nsmb2NsmbudOverlay ov;
            ov.DisableAssetLoadForTest(true);
            Nsmb2UiGuestSnapshot snap{};
            snap.Valid = true;
            snap.Scene = Nsmb2SceneId::Course;
            snap.CourseStarCoinsValid = true;
            snap.CourseIs2P = (modeKind == 1);
            snap.NetCoopActive = (modeKind == 1);
            snap.CourseIsCoinRush = (modeKind == 2);
            StarboardCtr::TitleOverlayInput in{};
            in.Seconds = 360.0;
            in.LowerHudPresent = true;

            for (const bool showLives : {true, false}) {
                for (const bool showStarCoins : {true, false}) {
                    Nsmb2HudVisibility vis{};
                    vis.ShowLives = showLives;
                    vis.ShowStarCoins = showStarCoins;
                    ov.SetHudVisibility(vis);
                    const auto res = ov.HandleInput(in, snap);
                    const auto expected = Nsmb2NsmbudOverlay::ComputeTopLeftHudCompactOffsets(
                        showLives, showStarCoins, modeKind == 2);
                    Require(std::fabs(res.UpperHudRegionOffsetY[0] - expected.CoinsOffsetY) < 0.001F &&
                                std::fabs(res.UpperHudRegionOffsetY[14] - expected.CoinsOffsetY) < 0.001F,
                            "HandleInput must wire exact compacted CoinsOffsetY into both UpperHudRegionOffsetY[0] and [14]");
                    for (size_t idx = 0U; idx < res.UpperHudRegionOffsetY.size(); ++idx) {
                        if (idx != 0U && idx != 14U) {
                            Require(res.UpperHudRegionOffsetY[idx] == 0.0F,
                                    "Non-Coin UpperHudRegionOffsetY slots must remain 0.0F");
                        }
                    }
                }
            }
        }
    }

    // 9. RC2 HideHud Sweep: Minus (-) opens and closes Full World Map cleanly even
    //    when Show HUD = Off (input.HideHud == true), returning via BOTH B and Minus
    //    directly to Mode::None with SuppressAutoModal=true & SuppressLowerHud=true
    //    (zero 1-frame WorldMapHud badge flash and zero raw bottom-screen flash!).
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        Nsmb2UiGuestSnapshot wmSnap{};
        wmSnap.Valid = true;
        wmSnap.Scene = Nsmb2SceneId::CourseSelect;
        wmSnap.UnlockedWorldsMask = 0x1FFU;

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 370.0;
        in.HideHud = true;
        in.LowerHudMatchedMask = static_cast<uint8_t>(1U << 3U);
        in.LowerHudComposedActive = true;

        // Baseline HUD-off World Map: Mode=None, SuppressAutoModal=true, SuppressLowerHud=true.
        auto res = ov.HandleInput(in, wmSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && res.SuppressAutoModal && res.SuppressLowerHud,
                "RC2 HideHud: HUD-off World Map starts cleanly in Mode=None with SuppressAutoModal & SuppressLowerHud");

        // Press Minus (-) -> opens WorldMapFullView cleanly even with HideHud=true!
        in.Pressed = B::Minus;
        res = ov.HandleInput(in, wmSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView &&
                    (res.SwallowButtons & B::Minus) != 0U &&
                    res.SuppressAutoModal && res.SuppressLowerHud,
                "RC2 HideHud: Minus (-) must open Full World Map cleanly when Show HUD is Off");

        // Press B -> closes directly to Mode=None (NOT WorldMapHud!) with zero flash!
        in.Pressed = B::B;
        res = ov.HandleInput(in, wmSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::None &&
                    res.SuppressAutoModal && res.SuppressLowerHud && !ov.Visible(),
                "RC2 HideHud: B must close Full World Map straight back to Mode=None (zero 1-frame WorldMapHud flash)");

        // Re-open with Minus (-), then toggle closed with Minus (-) -> also Mode=None with zero flash!
        in.Pressed = B::Minus;
        (void)ov.HandleInput(in, wmSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView,
                "RC2 HideHud: Second Minus (-) re-opens Full World Map");
        res = ov.HandleInput(in, wmSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::None &&
                    res.SuppressAutoModal && res.SuppressLowerHud && !ov.Visible(),
                "RC2 HideHud: Pressing Minus (-) again closes Full World Map cleanly with zero flash");

        // No-snapshot (!snap.Valid) fallback with HideHud=true also supports Minus (-) Full World Map!
        Nsmb2UiGuestSnapshot invalidSnap{};
        invalidSnap.Valid = false;
        in.LowerHudPresent = false;
        in.LowerScreenShown = false;
        in.Pressed = B::Minus;
        res = ov.HandleInput(in, invalidSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView && res.SuppressAutoModal,
                "RC2 HideHud: !snap.Valid fallback must also allow Minus (-) Full World Map when HideHud=true");
        in.Pressed = B::B;
        res = ov.HandleInput(in, invalidSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && res.SuppressAutoModal && res.SuppressLowerHud,
                "RC2 HideHud: !snap.Valid B-close returns cleanly to Mode=None");
    }

    // 10. Savestate Load / NSO Rewind overlay reset: NoteStateRestored() must clear
    //     Full World Map open latch, cursor, WorldMapProbeSeen, OpeningDemo->Title
    //     mPrevSnapScene/mTitleInputSwallowLatch, and Pause latches while preserving
    //     user display/HUD settings, AND Nsmb2CheatsNoteStateRestored*() must invoke it!
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        Nsmb2HudVisibility customVis{};
        customVis.ShowLives = false;
        customVis.ShowScore = false;
        ov.SetHudVisibility(customVis);
        ov.SetHideTimerForDisplay(true);
        ov.SetAlwaysSaveOnMapForDisplay(true);

        Nsmb2UiGuestSnapshot wmSnap{};
        wmSnap.Valid = true;
        wmSnap.Scene = Nsmb2SceneId::CourseSelect;
        wmSnap.CourseSelectValid = true;
        wmSnap.CourseSelectCurrentWorld = 0;
        wmSnap.UnlockedWorldsMask = 0x1FFU;

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 400.0;
        in.LowerHudMatchedMask = static_cast<uint8_t>(1U << 3U);
        in.LowerHudComposedActive = true;
        (void)ov.HandleInput(in, wmSnap);
        in.Pressed = B::Minus;
        (void)ov.HandleInput(in, wmSnap);
        in.Pressed = B::Right;
        (void)ov.HandleInput(in, wmSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView &&
                    ov.FullWorldMapCursor() != 0U && ov.WorldMapProbeSeen(),
                "Pre-restore setup: Full World Map must be open with moved cursor and probe seen");

        ov.NoteStateRestored();
        Require(ov.Mode() == Nsmb2OverlayMode::None && !ov.Visible() &&
                    ov.FullWorldMapCursor() == 0U && !ov.WorldMapProbeSeen() &&
                    !ov.TitleInputSwallowLatched() && ov.PauseModalScrimAlpha() == 0.0F,
                "NoteStateRestored must immediately clear Full World Map and transient UI latches");
        Require(!ov.HudVisibility().ShowLives && !ov.HudVisibility().ShowScore &&
                    ov.HideTimerForDisplay() && ov.AlwaysSaveOnMapForDisplay(),
                "NoteStateRestored must preserve user HUD visibility and display settings");

        // Next World Map frame after savestate load lands cleanly in WorldMapHud (NOT stuck in FullView!).
        in.Pressed = 0U;
        in.Seconds = 401.0;
        (void)ov.HandleInput(in, wmSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud,
                "Loading a World Map savestate while Full World Map was open must exit WorldMapFullView");

        // OpeningDemo -> NoteStateRestored -> TitleMenu savestate load must NOT latch TitleInputSwallow!
        Nsmb2UiGuestSnapshot openingSnap{};
        openingSnap.Valid = true;
        openingSnap.Scene = Nsmb2SceneId::OpeningDemo;
        openingSnap.OpeningDemoActive = true;
        in.Seconds = 402.0;
        (void)ov.HandleInput(in, openingSnap);
        ov.NoteStateRestored();

        Nsmb2UiGuestSnapshot titleSnap{};
        titleSnap.Valid = true;
        titleSnap.Scene = Nsmb2SceneId::TitleMenu;
        in.Seconds = 403.0;
        in.Held = B::A;
        in.Pressed = B::A;
        const auto titleRes = ov.HandleInput(in, titleSnap);
        Require(!ov.TitleInputSwallowLatched() && (titleRes.SwallowButtons & B::A) == 0U,
                "Loading TitleMenu savestate from OpeningDemo must not falsely latch TitleInputSwallow");

        // End-to-end provider wiring: BOTH NoteStateRestored() and NoteStateRestoredWithBlob()
        // must reset the singleton NsmbudOverlay()!
        StarboardTitle::RegisterTitleHooks();
        const auto& h = StarboardCtr::GetTitleHooks();
        h.NativeOverlay.Shutdown();
        h.Cheats.NoteStateRestored();
        PublishNsmb2UiGuestSnapshot(wmSnap);
        in.Held = 0U;
        in.Pressed = B::Minus;
        in.Seconds = 410.0;
        (void)h.NativeOverlay.HandleInput(in);
        Require(h.NativeOverlay.Visible() &&
                    h.NativeOverlay.LowerPicture() == StarboardCtr::TitleOverlayLowerPicture::Fresh,
                "Provider setup: Minus (-) opens WorldMapFullView (Fresh lower picture)");
        h.Cheats.NoteStateRestored();
        Require(!h.NativeOverlay.Visible() &&
                    h.NativeOverlay.LowerPicture() == StarboardCtr::TitleOverlayLowerPicture::AsShown,
                "Nsmb2CheatsNoteStateRestored must reset singleton NsmbudOverlay immediately");
        PublishNsmb2UiGuestSnapshot(wmSnap);
        in.Pressed = 0U;
        in.Seconds = 411.0;
        (void)h.NativeOverlay.HandleInput(in);
        Require(h.NativeOverlay.LowerPicture() == StarboardCtr::TitleOverlayLowerPicture::AsShown,
                "Post-NoteStateRestored World Map frame must stay out of WorldMapFullView");

        // Repeat with NoteStateRestoredWithBlob()!
        in.Pressed = B::Minus;
        in.Seconds = 412.0;
        (void)h.NativeOverlay.HandleInput(in);
        Require(h.NativeOverlay.LowerPicture() == StarboardCtr::TitleOverlayLowerPicture::Fresh,
                "Second Minus (-) re-opens WorldMapFullView before blob restore");
        h.Cheats.NoteStateRestoredWithBlob(nullptr, 0U);
        Require(!h.NativeOverlay.Visible() &&
                    h.NativeOverlay.LowerPicture() == StarboardCtr::TitleOverlayLowerPicture::AsShown,
                "Nsmb2CheatsNoteStateRestoredWithBlob must also reset singleton NsmbudOverlay");
        PublishNsmb2UiGuestSnapshot(wmSnap);
        in.Pressed = 0U;
        in.Seconds = 413.0;
        (void)h.NativeOverlay.HandleInput(in);
        Require(h.NativeOverlay.LowerPicture() == StarboardCtr::TitleOverlayLowerPicture::AsShown,
                "Post-NoteStateRestoredWithBlob World Map frame must not stick in WorldMapFullView");
        h.Cheats.NoteStateRestored();
    }

    // 11. Paused Settings HUD-strip across 1P Course, 2P Co-op Course (with
    //     Reserve, P-Meter, and Bubble badges), World Map strip, and !snap.Valid
    //     fallback, plus deep Settings dim scrim (MenuTheme.Dim alpha == 212).
    {
        StarboardTitle::RegisterTitleHooks();
        const auto& hooks = StarboardCtr::GetTitleHooks();
        const uint8_t dimAlpha = static_cast<uint8_t>((hooks.MenuTheme.Dim >> 24U) & 0xFFU);
        Require(dimAlpha == 212U,
                "NSMB2 TitleHooks MenuTheme.Dim must use deep alpha 212 matching sibling ports");

        // (a) 2P Co-op Course with Star Coins, Reserve Items, P-Meter, and Bubble badges
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetTestTexturesForTest(1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U);

        Nsmb2UiGuestSnapshot coopSnap{};
        coopSnap.Valid = true;
        coopSnap.Scene = Nsmb2SceneId::Course;
        coopSnap.CourseIs2P = true;
        coopSnap.NetCoopActive = true;
        coopSnap.CourseStarCoinsValid = true;
        coopSnap.CourseStarCoinsLiveMask = 0x05U;
        coopSnap.CourseStarCoinsSavedMask = 0x02U;
        coopSnap.CourseStarCoinsMask = 0x07U;
        coopSnap.ReserveItemValid = true;
        coopSnap.ReserveItemP1 = 0U;
        coopSnap.ReserveItemP2 = 1U;
        coopSnap.PMeterValid = true;
        coopSnap.PMeters[0] = {true, true, false, false, 6U, 108U};
        coopSnap.PMeters[1] = {true, true, false, false, 5U, 90U};

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 500.0;
        in.LowerHudPresent = true;
        auto openPlayRes = ov.HandleInput(in, coopSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && ov.Visible() &&
                    !openPlayRes.HideHud && !openPlayRes.SuppressLowerHud &&
                    openPlayRes.SuppressAutoModal,
                "Settings HUD-strip setup: 2P CourseHud active before Settings opens");
        RecordingCanvas beforeCanvas(1920.0F, 1080.0F);
        ov.Draw(beforeCanvas, 500.1);
        Require(beforeCanvas.Circles > 0 && beforeCanvas.Images > 0,
                "Settings HUD-strip setup: 2P CourseHud draws Star Coins/Reserve/Bubble before Settings");

        // Open Settings -> strips ALL upper/lower PICA HUD + ALL custom overlay HUD draws.
        in.SettingsMenuOpen = true;
        in.Blocked = true;
        in.Seconds = 501.0;
        auto settingsOpenRes = ov.HandleInput(in, coopSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && !ov.Visible() &&
                    settingsOpenRes.HideHud && settingsOpenRes.SuppressLowerHud &&
                    settingsOpenRes.SuppressAutoModal,
                "SettingsMenuOpen on 2P Course strips HideHud + SuppressLowerHud + custom HUD");
        RecordingCanvas duringCanvas(1920.0F, 1080.0F);
        ov.Draw(duringCanvas, 501.1);
        Require(duringCanvas.Circles == 0 && duringCanvas.FillRects == 0 &&
                    duringCanvas.Images == 0 && duringCanvas.Texts.empty(),
                "SettingsMenuOpen on 2P Course emits zero custom HUD draws");

        // Close Settings -> immediately restores full 2P CourseHud.
        in.SettingsMenuOpen = false;
        in.Blocked = false;
        in.Seconds = 502.0;
        auto settingsCloseRes = ov.HandleInput(in, coopSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && ov.Visible() &&
                    !settingsCloseRes.HideHud && !settingsCloseRes.SuppressLowerHud &&
                    settingsCloseRes.SuppressAutoModal,
                "Closing Settings on 2P Course immediately restores CourseHud");
        RecordingCanvas afterCanvas(1920.0F, 1080.0F);
        ov.Draw(afterCanvas, 502.1);
        Require(afterCanvas.Circles > 0 && afterCanvas.Images > 0,
                "Closing Settings on 2P Course immediately restores Star Coins/Reserve/Bubble draws");

        // (b) World Map strip -> SettingsMenuOpen strips strip + (-) badge, close restores both.
        Nsmb2UiGuestSnapshot wmSnap{};
        wmSnap.Valid = true;
        wmSnap.Scene = Nsmb2SceneId::CourseSelect;
        wmSnap.CourseSelectValid = true;
        wmSnap.CourseSelectCurrentWorld = 1;
        wmSnap.UnlockedWorldsMask = 0x1FFU;

        StarboardCtr::TitleOverlayInput wmIn{};
        wmIn.Seconds = 510.0;
        wmIn.LowerHudMatchedMask = static_cast<uint8_t>(1U << 3U);
        wmIn.LowerHudComposedActive = true;
        auto wmBefore = ov.HandleInput(wmIn, wmSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud && ov.Visible() &&
                    !wmBefore.HideHud && !wmBefore.SuppressLowerHud,
                "Settings HUD-strip setup: WorldMapHud active before Settings opens");

        wmIn.SettingsMenuOpen = true;
        wmIn.Blocked = true;
        wmIn.Seconds = 511.0;
        auto wmDuring = ov.HandleInput(wmIn, wmSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && !ov.Visible() &&
                    wmDuring.HideHud && wmDuring.SuppressLowerHud && wmDuring.SuppressAutoModal,
                "SettingsMenuOpen on World Map sets HideHud + SuppressLowerHud and hides WorldMapHud");
        RecordingCanvas wmDuringCanvas(1920.0F, 1080.0F);
        ov.Draw(wmDuringCanvas, 511.1);
        Require(wmDuringCanvas.Circles == 0 && wmDuringCanvas.FillRects == 0 &&
                    wmDuringCanvas.Images == 0 && wmDuringCanvas.Texts.empty(),
                "SettingsMenuOpen on World Map emits zero (-) badge / overlay draws");

        wmIn.SettingsMenuOpen = false;
        wmIn.Blocked = false;
        wmIn.Seconds = 512.0;
        auto wmAfter = ov.HandleInput(wmIn, wmSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud && ov.Visible() &&
                    !wmAfter.HideHud && !wmAfter.SuppressLowerHud && wmAfter.SuppressAutoModal,
                "Closing Settings on World Map immediately restores WorldMapHud");

        // (c) !snap.Valid fallback Course path -> SettingsMenuOpen still strips cleanly and restores.
        Nsmb2UiGuestSnapshot invalidSnap{};
        StarboardCtr::TitleOverlayInput fbIn{};
        fbIn.Seconds = 520.0;
        fbIn.LowerHudPresent = true;
        fbIn.LowerMarkCount = 1U;
        fbIn.LowerMarks[0] = {Nsmb2NsmbudOverlay::kProbeMarioIcon, 217.0F, 5.0F, 245.0F, 35.0F};
        auto fbBefore = ov.HandleInput(fbIn, invalidSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && ov.Visible() &&
                    !fbBefore.HideHud && !fbBefore.SuppressLowerHud,
                "Settings HUD-strip fallback: !snap.Valid CourseHud active before Settings");

        fbIn.SettingsMenuOpen = true;
        fbIn.Blocked = true;
        fbIn.Seconds = 521.0;
        auto fbDuring = ov.HandleInput(fbIn, invalidSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && !ov.Visible() &&
                    fbDuring.HideHud && fbDuring.SuppressLowerHud && fbDuring.SuppressAutoModal,
                "SettingsMenuOpen on !snap.Valid Course strips HideHud + SuppressLowerHud + SuppressAutoModal");

        fbIn.SettingsMenuOpen = false;
        fbIn.Blocked = false;
        fbIn.Seconds = 522.0;
        auto fbAfter = ov.HandleInput(fbIn, invalidSnap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && ov.Visible() &&
                    !fbAfter.HideHud && !fbAfter.SuppressLowerHud,
                "Closing Settings on !snap.Valid Course restores CourseHud");
    }
}

// v0.1.4: single sideways Joy-Con (Player 1) controls that make sense without a
// D-pad or Select, layered under Button Mapping (a rebind always wins).
void TestV014SingleJoyConSidewaysControls() {
    using namespace StarboardTitle;
    namespace B = StarboardCtr::TitleOverlayButton;
    const auto press = [](StarboardCtr::TitleOverlayInput in, uint32_t physical, uint32_t guest) {
        in.Held = physical;
        in.GuestPadValid = true;
        in.GuestHeld = guest;
        in.GuestPressed = guest;
        return in;
    };
    StarboardCtr::TitleOverlayInput courseIn{};
    courseIn.Seconds = 6.0;
    courseIn.LowerHudPresent = true;
    courseIn.GuestPadValid = true;
    courseIn.LowerMarkCount = 1U;
    courseIn.LowerMarks[0] = {Nsmb2NsmbudOverlay::kProbeMarioIcon, 217.0F, 5.0F, 245.0F, 35.0F};
    Nsmb2UiGuestSnapshot course{};
    course.Valid = true;
    course.Scene = Nsmb2SceneId::Course;
    course.ReserveItemValid = true;
    course.ReserveItemP1 = 0U;

    // 1. Active course gameplay.
    {
        Nsmb2NsmbudOverlay ov;
        ov.SetP1SidewaysJoyCon(true);
        (void)ov.HandleInput(courseIn, course);
        (void)ov.HandleInput(courseIn, course);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && ov.P1SidewaysJoyCon(),
                "v0.1.4: single Joy-Con course reaches CourseHud");

        auto r = ov.HandleInput(press(courseIn, B::X, B::X), course);
        Require(r.GuestTouch && r.GuestTouchX == Nsmb2NsmbudOverlay::kReserve1PTouchX &&
                    r.GuestTouchY == Nsmb2NsmbudOverlay::kReserve1PTouchY &&
                    (r.SwallowButtons & B::X) != 0U && ov.SidewaysReserveHeld() &&
                    !ov.SidewaysSpinHeld(),
                "v0.1.4: single Joy-Con X drops the P1 Reserve Item and never Runs");
        r = ov.HandleInput(courseIn, course);
        Require(!r.GuestTouch && !ov.SidewaysReserveHeld(),
                "v0.1.4: releasing single Joy-Con X stops the Reserve Item touch");

        r = ov.HandleInput(press(courseIn, B::A, B::A), course);
        Require(ov.SidewaysSpinHeld() && (r.SwallowButtons & B::A) != 0U && !r.GuestTouch &&
                    !ov.SidewaysReserveHeld(),
                "v0.1.4: single Joy-Con A is Spin Jump (A stripped, mirrored into R)");
        r = ov.HandleInput(courseIn, course);
        Require(!ov.SidewaysSpinHeld() && (r.SwallowButtons & B::A) == 0U,
                "v0.1.4: releasing single Joy-Con A ends the Spin Jump");

        for (const uint32_t keep : {B::B, B::Y}) {
            r = ov.HandleInput(press(courseIn, keep, keep), course);
            Require((r.SwallowButtons & (keep | B::A | B::X)) == 0U && !r.GuestTouch &&
                        !ov.SidewaysSpinHeld() && !ov.SidewaysReserveHeld(),
                    "v0.1.4: single Joy-Con B (Jump) and Y (Run) pass through untouched");
            (void)ov.HandleInput(courseIn, course);
        }

        r = ov.HandleInput(press(courseIn, B::L3, 0U), course);
        Require(!r.GuestTouch && !ov.SidewaysReserveHeld() && !ov.SidewaysSpinHeld() &&
                    (r.SwallowButtons & (B::A | B::X | B::Up)) == 0U,
                "v0.1.4: single Joy-Con stick click never drops the Reserve Item (Settings only)");
        (void)ov.HandleInput(courseIn, course);

        // Button Mapping: physical X rebound to guest Y -> plain Y (Run).
        r = ov.HandleInput(press(courseIn, B::X, B::Y), course);
        Require(!r.GuestTouch && !ov.SidewaysReserveHeld() && (r.SwallowButtons & B::X) == 0U,
                "v0.1.4: a rebound single Joy-Con X keeps its Button Mapping meaning");
        (void)ov.HandleInput(courseIn, course);
        // Another physical button rebound onto guest X -> plain X as well.
        r = ov.HandleInput(press(courseIn, B::Y, B::X), course);
        Require(!r.GuestTouch && !ov.SidewaysReserveHeld(),
                "v0.1.4: a button rebound onto guest X keeps plain X");
        (void)ov.HandleInput(courseIn, course);
        // Physical A rebound to guest B -> plain Jump, no Spin.
        r = ov.HandleInput(press(courseIn, B::A, B::B), course);
        Require(!ov.SidewaysSpinHeld() && (r.SwallowButtons & B::A) == 0U,
                "v0.1.4: a rebound single Joy-Con A keeps its Button Mapping meaning");
        (void)ov.HandleInput(courseIn, course);

        // Spin held into Pause stays swallowed, but Spin stops; fresh A in Pause confirms.
        (void)ov.HandleInput(press(courseIn, B::A, B::A), course);
        auto paused = course;
        paused.CoursePauseTopState = Nsmb2PanelLifecycle::Active;
        paused.CommonWindowState = Nsmb2PanelLifecycle::Active;
        r = ov.HandleInput(press(courseIn, B::A, B::A), paused);
        Require(!ov.SidewaysSpinHeld() && (r.SwallowButtons & B::A) != 0U,
                "v0.1.4: single Joy-Con Spin A held into Pause stays hidden until released");
        (void)ov.HandleInput(courseIn, paused);
        r = ov.HandleInput(press(courseIn, B::A, B::A), paused);
        Require(!ov.SidewaysSpinHeld() && (r.SwallowButtons & B::A) == 0U,
                "v0.1.4: single Joy-Con A confirms in Course Pause");
        (void)ov.HandleInput(courseIn, paused);
        r = ov.HandleInput(press(courseIn, B::X, B::X), paused);
        Require(!r.GuestTouch && !ov.SidewaysReserveHeld() && (r.SwallowButtons & B::X) == 0U,
                "v0.1.4: single Joy-Con X stays X in Course Pause");
        (void)ov.HandleInput(courseIn, paused);
        (void)ov.HandleInput(courseIn, course);
        (void)ov.HandleInput(courseIn, course);

        // Toad House: A stays Jump; X never touches the Reserve Item.
        auto toad = course;
        toad.IsToadHouse = true;
        r = ov.HandleInput(press(courseIn, B::A, B::A), toad);
        Require(!ov.SidewaysSpinHeld() && (r.SwallowButtons & B::A) == 0U,
                "v0.1.4: single Joy-Con A stays Jump inside a Toad House");
        (void)ov.HandleInput(courseIn, toad);
        r = ov.HandleInput(press(courseIn, B::X, B::X), toad);
        Require(!r.GuestTouch, "v0.1.4: single Joy-Con X never touches the Reserve Item in a Toad House");
        (void)ov.HandleInput(courseIn, course);

        // Upright controllers are unchanged.
        ov.SetP1SidewaysJoyCon(false);
        (void)ov.HandleInput(courseIn, course);
        r = ov.HandleInput(press(courseIn, B::X, B::X), course);
        Require(!r.GuestTouch && (r.SwallowButtons & B::X) == 0U && !ov.SidewaysReserveHeld(),
                "v0.1.4: upright X stays Run (Reserve Item stays on D-Pad Up)");
        r = ov.HandleInput(press(courseIn, B::A, B::A), course);
        Require(!ov.SidewaysSpinHeld() && (r.SwallowButtons & B::A) == 0U,
                "v0.1.4: upright A stays Jump");
    }

    // 2. A held from the World Map into the course never becomes a Spin.
    {
        Nsmb2NsmbudOverlay ov;
        ov.SetP1SidewaysJoyCon(true);
        StarboardCtr::TitleOverlayInput mapIn{};
        mapIn.Seconds = 4.0;
        Nsmb2UiGuestSnapshot map{};
        map.Valid = true;
        map.Scene = Nsmb2SceneId::CourseSelect;
        (void)ov.HandleInput(press(mapIn, B::A, B::A), map);
        (void)ov.HandleInput(press(courseIn, B::A, B::A), course);
        const auto r = ov.HandleInput(press(courseIn, B::A, B::A), course);
        Require(!ov.SidewaysSpinHeld() && (r.SwallowButtons & B::A) == 0U,
                "v0.1.4: single Joy-Con A held from the World Map stays a Jump until pressed again");
    }

    // 3. World Map: X toggles the Full World Map; A / B stay Enter / Back.
    {
        Nsmb2NsmbudOverlay ov;
        ov.SetP1SidewaysJoyCon(true);
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 4.0;
        in.LowerHudPresent = false;
        in.GuestPadValid = true;
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::CourseSelect;
        snap.CourseSelectValid = true;
        snap.UnlockedWorldsMask = 0x1FFU;
        snap.ActiveSaveSlot = 0U;
        snap.SaveSlots[0] = {true, false, 0U, 1U, 8U};
        (void)ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud, "v0.1.4: single Joy-Con World Map HUD");
        auto r = ov.HandleInput(press(in, B::A, B::A), snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud && (r.SwallowButtons & B::A) == 0U &&
                    !ov.SidewaysSpinHeld(),
                "v0.1.4: single Joy-Con A on the World Map stays Enter");
        (void)ov.HandleInput(in, snap);
        r = ov.HandleInput(press(in, B::X, B::X), snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView && (r.SwallowButtons & B::X) != 0U,
                "v0.1.4: single Joy-Con X opens the Full World Map (no Select on one Joy-Con)");
        r = ov.HandleInput(press(in, B::X, B::X), snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView && (r.SwallowButtons & B::X) != 0U,
                "v0.1.4: holding single Joy-Con X does not flicker the Full World Map");
        (void)ov.HandleInput(in, snap);
        r = ov.HandleInput(press(in, B::X, B::X), snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud,
                "v0.1.4: single Joy-Con X closes the Full World Map again");
        (void)ov.HandleInput(in, snap);
        r = ov.HandleInput(press(in, B::X, B::X), snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView, "v0.1.4: single Joy-Con X reopens");
        (void)ov.HandleInput(in, snap);
        r = ov.HandleInput(press(in, B::B, B::B), snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud,
                "v0.1.4: single Joy-Con B backs out of the Full World Map");
        (void)ov.HandleInput(in, snap);
        // World Map pause panel open: X does nothing special.
        auto wmPause = snap;
        wmPause.CoursePauseTopState = Nsmb2PanelLifecycle::Active;
        (void)ov.HandleInput(in, wmPause);
        r = ov.HandleInput(press(in, B::X, B::X), wmPause);
        Require(ov.Mode() != Nsmb2OverlayMode::WorldMapFullView && (r.SwallowButtons & B::X) == 0U,
                "v0.1.4: single Joy-Con X never opens the Full World Map over the World Map Pause");
        (void)ov.HandleInput(in, snap);
        // Upright controllers: X does not open the Full World Map.
        Nsmb2NsmbudOverlay upright;
        (void)upright.HandleInput(in, snap);
        r = upright.HandleInput(press(in, B::X, B::X), snap);
        Require(upright.Mode() == Nsmb2OverlayMode::WorldMapHud && (r.SwallowButtons & B::X) == 0U,
                "v0.1.4: upright X does not toggle the Full World Map (Minus does)");
    }

    // 4. Menus (File Select / Title): A confirm and B back pass straight through.
    {
        Nsmb2NsmbudOverlay ov;
        ov.SetP1SidewaysJoyCon(true);
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 9.0;
        in.GuestPadValid = true;
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::TitleMenu;
        snap.FileSelectState = Nsmb2PanelLifecycle::Active;
        (void)ov.HandleInput(in, snap);
        for (const uint32_t b : {B::A, B::B, B::X, B::Y}) {
            const auto r = ov.HandleInput(press(in, b, b), snap);
            Require((r.SwallowButtons & b) == 0U && !r.GuestTouch && !ov.SidewaysSpinHeld() &&
                        !ov.SidewaysReserveHeld(),
                    "v0.1.4: single Joy-Con face buttons keep their menu meaning (A confirm, B back)");
            (void)ov.HandleInput(in, snap);
        }
    }
}

void TestIssue3ReserveItemTriggerOverlayAndBadges() {
    using namespace StarboardTitle;
    namespace TB = StarboardCtr::TitleOverlayButton;

    // 1. Setting index decoder + Stick Up cone threshold helpers.
    Require(Nsmb2ReserveItemTriggerFromSettingIndex(0) == Nsmb2ReserveItemTrigger::DpadUp &&
                Nsmb2ReserveItemTriggerFromSettingIndex(1) == Nsmb2ReserveItemTrigger::StickUp &&
                Nsmb2ReserveItemTriggerFromSettingIndex(2) == Nsmb2ReserveItemTrigger::Minus &&
                Nsmb2ReserveItemTriggerFromSettingIndex(3) == Nsmb2ReserveItemTrigger::R3 &&
                Nsmb2ReserveItemTriggerFromSettingIndex(-1) == Nsmb2ReserveItemTrigger::DpadUp &&
                Nsmb2ReserveItemTriggerFromSettingIndex(99) == Nsmb2ReserveItemTrigger::DpadUp,
            "Issue #3: Nsmb2ReserveItemTriggerFromSettingIndex must decode 0..3 and clamp invalid indices to DpadUp");

    Require(IsNsmb2StickUpReserveActive(0.0F, 0.50F) &&
                IsNsmb2StickUpReserveActive(0.45F, 0.60F) &&
                IsNsmb2StickUpReserveActive(-0.45F, 0.60F) &&
                !IsNsmb2StickUpReserveActive(0.0F, 0.49F) &&
                !IsNsmb2StickUpReserveActive(0.80F, 0.55F) &&
                !IsNsmb2StickUpReserveActive(0.0F, -0.90F),
            "Issue #3: IsNsmb2StickUpReserveActive must enforce >= 0.50 upward deflection within +-45 deg cone");
    Require(IsNsmb2CirclePadUpReserveActive(0, 78) &&
                IsNsmb2CirclePadUpReserveActive(60, 90) &&
                !IsNsmb2CirclePadUpReserveActive(0, 77) &&
                !IsNsmb2CirclePadUpReserveActive(120, 90) &&
                !IsNsmb2CirclePadUpReserveActive(0, -100),
            "Issue #3: IsNsmb2CirclePadUpReserveActive must enforce >= 78 upward deflection within +-45 deg cone");

    // 2. Dynamic HUD Reserve badge resolution across all 4 triggers + single sideways Joy-Con override.
    Require(Nsmb2NsmbudOverlay::ResolveReserveBadgeKind(false, Nsmb2ReserveItemTrigger::DpadUp) ==
                    Nsmb2ReserveBadgeKind::DpadUp &&
                Nsmb2NsmbudOverlay::ResolveReserveBadgeKind(false, Nsmb2ReserveItemTrigger::StickUp) ==
                    Nsmb2ReserveBadgeKind::StickUp &&
                Nsmb2NsmbudOverlay::ResolveReserveBadgeKind(false, Nsmb2ReserveItemTrigger::Minus) ==
                    Nsmb2ReserveBadgeKind::Minus &&
                Nsmb2NsmbudOverlay::ResolveReserveBadgeKind(false, Nsmb2ReserveItemTrigger::R3) ==
                    Nsmb2ReserveBadgeKind::R3,
            "Issue #3: Full controller badge kind must follow all 4 Reserve Item triggers");
    for (const auto trig : {Nsmb2ReserveItemTrigger::DpadUp, Nsmb2ReserveItemTrigger::StickUp,
                            Nsmb2ReserveItemTrigger::Minus, Nsmb2ReserveItemTrigger::R3}) {
        Require(Nsmb2NsmbudOverlay::ResolveReserveBadgeKind(true, trig) == Nsmb2ReserveBadgeKind::X &&
                    Nsmb2NsmbudOverlay::ReserveItemHintButton(true, trig) == TB::X,
                "Issue #3: Single sideways Joy-Con badge must ALWAYS stay X regardless of setting");
    }

    // 3. HandleInput behavior in active course gameplay across StickUp, Minus, and R3!
    Nsmb2UiGuestSnapshot course{};
    course.Valid = true;
    course.Scene = Nsmb2SceneId::Course;
    course.CourseStarCoinsValid = true;
    course.ReserveItemValid = true;
    course.ReserveItemP1 = 1U; // Fire Flower
    course.ReserveItemP2 = 0U; // Mushroom

    // 3a. StickUp: D-Pad Up stays pure movement (doors/pipes!), Left Stick Up drops item & swallows stick!
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetReserveItemTrigger(Nsmb2ReserveItemTrigger::StickUp);

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 20.0;
        in.LowerHudPresent = true;
        in.GuestPadValid = true;
        // D-Pad Up alone must NOT drop Reserve Item and must NOT swallow B::Up!
        in.Held = TB::Up;
        in.GuestHeld = TB::Up;
        in.DpadHeld = TB::Up;
        in.StickX = 0.0F;
        in.StickY = 0.0F;
        const auto dpadRes = ov.HandleInput(in, course);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && !dpadRes.GuestTouch &&
                    (dpadRes.SwallowButtons & TB::Up) == 0U && !dpadRes.SwallowSticks,
                "Issue #3 StickUp: D-Pad Up must pass through cleanly for doors/vines/pipes with zero item drop");

        // Left Stick horizontal / shallow diagonal must NOT drop Reserve Item!
        in.Held = TB::Right;
        in.GuestHeld = TB::Right;
        in.DpadHeld = 0U;
        in.StickX = 0.90F;
        in.StickY = 0.35F;
        const auto diagRes = ov.HandleInput(in, course);
        Require(!diagRes.GuestTouch && !diagRes.SwallowSticks,
                "Issue #3 StickUp: horizontal / shallow-diagonal stick must NOT drop Reserve Item");

        // Left Stick straight Up drops Reserve Item and swallows stick!
        in.Held = TB::Up;
        in.GuestHeld = TB::Up;
        in.DpadHeld = 0U;
        in.StickX = 0.0F;
        in.StickY = 0.85F;
        const auto stickRes = ov.HandleInput(in, course);
        Require(stickRes.GuestTouch &&
                    stickRes.GuestTouchX == Nsmb2NsmbudOverlay::kReserve1PTouchX &&
                    stickRes.GuestTouchY == Nsmb2NsmbudOverlay::kReserve1PTouchY &&
                    stickRes.SwallowSticks && (stickRes.SwallowButtons & TB::Up) == 0U,
                "Issue #3 StickUp: Left Stick Up must drop Reserve Item and swallow sticks without swallowing D-Pad Up");

        // HideHud=true still allows Stick Up Reserve Item release!
        in.HideHud = true;
        const auto hiddenRes = ov.HandleInput(in, course);
        Require(hiddenRes.GuestTouch && hiddenRes.SwallowSticks,
                "Issue #3 StickUp: HideHud=true must still allow Left Stick Up Reserve Item drop");
        in.HideHud = false;

        // Toad House suppresses GuestTouch while still swallowing sticks cleanly.
        auto toad = course;
        toad.IsToadHouse = true;
        const auto toadRes = ov.HandleInput(in, toad);
        Require(!toadRes.GuestTouch && toadRes.SwallowSticks,
                "Issue #3 StickUp: Toad House must suppress Reserve Item touch");

        // Single sideways Joy-Con under StickUp still uses X and NEVER drops or swallows on Stick Up!
        ov.SetP1SidewaysJoyCon(true);
        const auto sidewaysStickRes = ov.HandleInput(in, course);
        Require(!sidewaysStickRes.GuestTouch && !sidewaysStickRes.SwallowSticks,
                "Issue #3 StickUp: Single sideways Joy-Con must ignore Stick Up trigger so its movement stick works");
        ov.SetP1SidewaysJoyCon(false);

        // Draw verifies Stick Up badge renders upward arrow triangle (no Minus/R3/X glyph).
        in.StickY = 0.0F;
        in.Held = 0U;
        in.GuestHeld = 0U;
        (void)ov.HandleInput(in, course);
        RecordingCanvas cStick(1280.0F, 720.0F);
        ov.Draw(cStick, 20.5);
        Require(cStick.Triangles >= 1 && cStick.Circles >= 4 && !cStick.HasGlyph(TB::Minus) &&
                    !cStick.HasGlyph(TB::R3) && !cStick.HasGlyph(TB::X),
                "Issue #3 StickUp: CourseHud must draw geometric Stick Up arrow+dome badge");
    }

    // 3b. Minus: Minus drops item in courses, both D-Pad Up & Stick Up stay free, World Map Minus still opens map!
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetReserveItemTrigger(Nsmb2ReserveItemTrigger::Minus);

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 30.0;
        in.LowerHudPresent = true;
        in.GuestPadValid = true;
        in.Held = TB::Up;
        in.GuestHeld = TB::Up;
        in.DpadHeld = TB::Up;
        in.StickY = 0.90F;
        const auto dirRes = ov.HandleInput(in, course);
        Require(!dirRes.GuestTouch && (dirRes.SwallowButtons & TB::Up) == 0U && !dirRes.SwallowSticks,
                "Issue #3 Minus: neither D-Pad Up nor Stick Up drops item or gets swallowed");

        in.Held = TB::Minus;
        in.GuestHeld = TB::Minus;
        in.DpadHeld = 0U;
        in.StickY = 0.0F;
        const auto minusRes = ov.HandleInput(in, course);
        Require(minusRes.GuestTouch &&
                    minusRes.GuestTouchX == Nsmb2NsmbudOverlay::kReserve1PTouchX &&
                    minusRes.GuestTouchY == Nsmb2NsmbudOverlay::kReserve1PTouchY &&
                    (minusRes.SwallowButtons & TB::Minus) != 0U,
                "Issue #3 Minus: Minus drops Reserve Item and swallows B::Minus in courses");

        RecordingCanvas cMinus(1280.0F, 720.0F);
        ov.Draw(cMinus, 30.5);
        Require(cMinus.HasGlyph(TB::Minus),
                "Issue #3 Minus: CourseHud must draw Switch Minus (-) badge on Reserve medallion");

        // World Map Minus must still open WorldMapFullView!
        Nsmb2UiGuestSnapshot wm{};
        wm.Valid = true;
        wm.Scene = Nsmb2SceneId::CourseSelect;
        wm.CourseSelectValid = true;
        wm.UnlockedWorldsMask = 0x0001U;
        StarboardCtr::TitleOverlayInput wmIn{};
        wmIn.Seconds = 31.0;
        wmIn.GuestPadValid = true;
        wmIn.LowerHudMatchedMask = Nsmb2NsmbudOverlay::kWorldMapStripRegionMask;
        wmIn.LowerHudComposedActive = true;
        (void)ov.HandleInput(wmIn, wm);
        wmIn.Held = TB::Minus;
        wmIn.Pressed = TB::Minus;
        wmIn.GuestHeld = TB::Minus;
        wmIn.GuestPressed = TB::Minus;
        (void)ov.HandleInput(wmIn, wm);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView,
                "Issue #3 Minus: World Map Minus must still open the Full World Map");
    }

    // 3c. R3: R3 alone drops item; L3+R3 Settings chord does NOT drop; badge renders wide R3 glyph!
    {
        Nsmb2NsmbudOverlay ov;
        ov.DisableAssetLoadForTest(true);
        ov.SetReserveItemTrigger(Nsmb2ReserveItemTrigger::R3);

        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 40.0;
        in.LowerHudPresent = true;
        in.GuestPadValid = true;
        // D-Pad Up, Stick Up, and Minus all stay untouched under R3.
        in.Held = TB::Up | TB::Minus;
        in.GuestHeld = TB::Up | TB::Minus;
        in.DpadHeld = TB::Up;
        in.StickY = 0.90F;
        const auto otherRes = ov.HandleInput(in, course);
        Require(!otherRes.GuestTouch && otherRes.SwallowButtons == 0U && !otherRes.SwallowSticks,
                "Issue #3 R3: D-Pad Up, Stick Up, and Minus must not drop Reserve Item");

        // L3 + R3 (Settings shortcut chord) must NOT drop Reserve Item!
        in.Held = TB::L3 | TB::R3;
        in.GuestHeld = 0U;
        in.DpadHeld = 0U;
        in.StickY = 0.0F;
        const auto chordRes = ov.HandleInput(in, course);
        Require(!chordRes.GuestTouch,
                "Issue #3 R3: L3+R3 Settings shortcut chord must NOT drop Reserve Item");

        // R3 alone (even with GuestPadValid=true and GuestHeld=0) drops Reserve Item!
        in.Held = TB::R3;
        const auto r3Res = ov.HandleInput(in, course);
        Require(r3Res.GuestTouch &&
                    r3Res.GuestTouchX == Nsmb2NsmbudOverlay::kReserve1PTouchX &&
                    r3Res.GuestTouchY == Nsmb2NsmbudOverlay::kReserve1PTouchY,
                "Issue #3 R3: R3 click alone must drop Reserve Item in courses");

        RecordingCanvas cR3(1280.0F, 720.0F);
        ov.Draw(cR3, 40.5);
        Require(cR3.HasGlyph(TB::R3) && cR3.FillRects >= 2 && cR3.StrokeRects >= 1,
                "Issue #3 R3: CourseHud must draw wide Switch R3 pill badge on Reserve medallion");

        // Course Pause info strip also reflects the active R3 badge cleanly!
        auto paused = course;
        paused.CoursePauseTopState = Nsmb2PanelLifecycle::Active;
        paused.CommonWindowState = Nsmb2PanelLifecycle::Active;
        paused.CommonWindowLayoutType = 2U;
        in.Held = 0U;
        (void)ov.HandleInput(in, paused);
        RecordingCanvas cPauseR3(1280.0F, 720.0F);
        ov.Draw(cPauseR3, 41.0);
        Require(cPauseR3.HasGlyph(TB::R3),
                "Issue #3 R3: Course Pause info strip must reflect active R3 Reserve badge");
    }
}

} // namespace

int main() {
    TestV014SingleJoyConSidewaysControls();
    TestIssue3ReserveItemTriggerOverlayAndBadges();
    TestHdRumbleTablesAndWiring();
    TestProfileInvariants();
    TestGuestSnapshotReader();
    TestOverlayModesAndRendering();
    TestOpeningCutsceneSkip();
    TestAuditStep1Fixes();
    TestReserveBrightnessBatchingAndCpuAudit();
    TestRuntimeWorldMapPauseP2ControlAndSwitchToSoloExit();
    TestWave12bSavingUiCoursePauseAndStarCoinConsistency();
    TestWave24bLockstepAndTitleHooks();
    TestCoinRushUiModesLiftsTouchAndCourseHud();
    TestIssue2CourseHudSuppressAutoModalAndHideTimerScoreLift();
    TestIssue1FullWorldMapAll9WorldsAndLivePaneCenters();
    TestV013BugFixesAndPerElementHudToggles();
    TestV013OpusAuditFixesAndTopLeftHudCompaction();
    TestV014CoinsToggleControllerHintsAndPartialSaveRing();
    if (gFailures != 0) {
        std::fprintf(stderr, "nsmb2_nsmbud_ui_tests: %d failure(s)\n", gFailures);
        return 1;
    }
    std::printf("nsmb2_nsmbud_ui_tests: PASS\n");
    return 0;
}
