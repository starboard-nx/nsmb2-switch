// Host unit tests for NSMB2 NSMBUD Native Single-Screen UI (USER-009/011/012/013/015/016)
// and 97-Rule Nintendo Switch HD Rumble DSP tables.

#include "nsmb2_hd_rumble.h"
#include "nsmb2_nsmbud_overlay.h"
#include "nsmb2_title_hooks.h"
#include "nsmb2_ui_guest_state.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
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
        auto it = mBytes.find(addr);
        if (it == mBytes.end()) {
            return false;
        }
        *out = it->second;
        return true;
    }
    bool Read16(uint32_t addr, uint16_t* out) const noexcept {
        uint8_t b0 = 0U, b1 = 0U;
        if (!Read8(addr, &b0) || !Read8(addr + 1U, &b1)) {
            return false;
        }
        *out = static_cast<uint16_t>(b0 | (static_cast<uint16_t>(b1) << 8U));
        return true;
    }
    bool Read32(uint32_t addr, uint32_t* out) const noexcept {
        uint16_t lo = 0U, hi = 0U;
        if (!Read16(addr, &lo) || !Read16(addr + 2U, &hi)) {
            return false;
        }
        *out = static_cast<uint32_t>(lo) | (static_cast<uint32_t>(hi) << 16U);
        return true;
    }

  private:
    mutable std::unordered_map<uint32_t, uint8_t> mBytes;
};

class RecordingCanvas final : public StarboardCtr::TitleOverlayCanvas {
  public:
    RecordingCanvas(float w, float h) : mW(w), mH(h) {}
    float Width() const noexcept override { return mW; }
    float Height() const noexcept override { return mH; }

    void FillRect(const StarboardCtr::TitleOverlayRect& r, uint32_t, float) override {
        CheckRect(r);
        ++FillRects;
    }
    void FillRectCorners(const StarboardCtr::TitleOverlayRect& r, uint32_t, float, uint32_t) override {
        CheckRect(r);
        ++FillRects;
    }
    void StrokeRect(const StarboardCtr::TitleOverlayRect& r, uint32_t, float, float) override {
        CheckRect(r);
        ++StrokeRects;
    }
    void FillCircle(float cx, float cy, float radius, uint32_t) override {
        Require(std::isfinite(cx) && std::isfinite(cy) && radius > 0.0F, "FillCircle finite");
        ++Circles;
    }
    void StrokeCircle(float cx, float cy, float radius, uint32_t, float) override {
        Require(std::isfinite(cx) && std::isfinite(cy) && radius > 0.0F, "StrokeCircle finite");
        ++Circles;
    }
    void FillTriangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t) override {
        Require(std::isfinite(x0) && std::isfinite(y0) && std::isfinite(x1) &&
                    std::isfinite(y1) && std::isfinite(x2) && std::isfinite(y2),
                "FillTriangle finite");
        ++Triangles;
    }
    StarboardCtr::TitleOverlaySize MeasureText(StarboardCtr::TitleOverlayFont, float size,
                                               std::string_view text) override {
        return {static_cast<float>(text.size()) * size * 0.52F, size};
    }
    void Text(StarboardCtr::TitleOverlayFont, float size, float x, float y, uint32_t,
              std::string_view text, float) override {
        Require(std::isfinite(x) && std::isfinite(y) && size > 0.0F, "Text finite");
        Texts.emplace_back(text);
    }
    void Image(uint32_t, const StarboardCtr::TitleOverlayRect& r, float, float, float, float, uint32_t) override {
        CheckRect(r);
        ++Images;
    }
    void ButtonGlyph(uint32_t, float cx, float cy, float size, float) override {
        Require(std::isfinite(cx) && std::isfinite(cy) && size > 0.0F, "ButtonGlyph finite");
        ++Glyphs;
    }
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
    std::vector<std::string> Texts;
    std::vector<StarboardCtr::TitleOverlayScreenRegion> Regions;

  private:
    void CheckRect(const StarboardCtr::TitleOverlayRect& r) {
        Require(std::isfinite(r.X) && std::isfinite(r.Y) &&
                    std::isfinite(r.W) && std::isfinite(r.H) &&
                    r.W >= 0.0F && r.H >= 0.0F,
                "Canvas rect finite and non-negative");
    }
    float mW;
    float mH;
};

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

    // 3. USER-013 & Wave 6: Exact NSMBUD In-Course HUD alignment & proportions!
    const auto& lives = p.LowerHudRegions[2];
    const auto& starCoins = p.LowerHudRegions[3];
    const auto& coins = p.UpperHudRegions[0];
    Require(lives.WideSide == -1.0F && starCoins.WideSide == -1.0F && coins.WideSide == -1.0F,
            "Lives, Star Coins, and Coins must all be left-anchored (WideSide == -1)");
    Require(std::fabs(lives.AbsentTargetX - 12.0F) < 0.01F &&
                std::fabs(starCoins.TargetX - 12.0F) < 0.01F &&
                std::fabs(coins.TargetX - 12.0F) < 0.01F,
            "Top-Left column must share identical left edge TargetX == 12");
    Require(lives.TargetY < starCoins.TargetY && starCoins.TargetY < coins.TargetY,
            "Top-Left vertical order must be Lives -> 3 Star Coins -> Coins");
    Require(coins.HideWithHud && p.UpperHudRegions[1].HideWithHud && p.UpperHudRegions[2].HideWithHud,
            "Course UpperHudRegions must have HideWithHud=true for 1-frame post-pause lockstep sync");
    Require(p.LowerHudRegions[0].Scale <= 0.175F,
            "Reserve Item box must use compact NSMBUD scale (<= 0.175x)");

    // Clip 5 Flicker Fix invariants:
    Require(p.LowerHudRequiresUpper3dScene,
            "Clip 5 fix: LowerHudRequiresUpper3dScene must be true to eliminate flash-on-black");
    Require(p.LowerHudRegionCount == 8U, "1P + 2P course HUD defines 8 LowerHudRegions");
    for (uint8_t ri = 0U; ri < p.LowerHudRegionCount; ++ri) {
        Require(p.LowerHudRegions[ri].YieldGroup == 1U,
                "Clip 5 fix: all course LowerHudRegions must share YieldGroup=1U for lockstep wipes");
    }
    Require(p.LowerDrawProbeCount == 3U, "3 overflow-free LowerDrawProbes defined");
    Require(p.LowerDrawProbes[0].TextureWidth == 64U && p.LowerDrawProbes[0].TextureHeight == 64U,
            "Clip 5/6 fix: StarCoin probe must filter strictly on 64x64 PoT texture");
    Require(p.LowerDrawProbes[1].TextureWidth == 64U && p.LowerDrawProbes[1].TextureHeight == 64U &&
                p.LowerDrawProbes[1].MaxWidth <= 36.0F,
            "Clip 5/6 fix: Probe 1 must match only single-quad 64x64 P_MarioA (zero 256x512 glyph overflow)");

    // Top-Right horizontal row: Score (Lower 5) left of Timer (Upper 1) on same
    // measured visible ink baseline AND exact matching visual digit height across
    // ALL 4 counters (Lives 17.30*0.66, Score 17.30*0.66, Coins 20.00*0.57, Timer 20.37*0.56)!
    const auto& score = p.LowerHudRegions[5];
    const auto& timer = p.UpperHudRegions[1];
    Require(score.WideSide == 1.0F && timer.WideSide == 1.0F,
            "Score and Timer must both be right-anchored (WideSide == +1)");
    Require(score.TargetX < timer.TargetX - 80.0F,
            "Score must sit cleanly to the left of Timer with breathing room");
    const float scoreInkH = 17.30F * score.Scale;
    const float timerInkH = 20.37F * timer.Scale;
    const float livesInkH = 17.30F * lives.Scale;
    const float coinsInkH = 20.00F * coins.Scale;
    Require(std::fabs(scoreInkH - timerInkH) <= 0.15F &&
                std::fabs(livesInkH - coinsInkH) <= 0.15F &&
                std::fabs(livesInkH - scoreInkH) <= 0.15F,
            "All 4 in-course digit counters must match measured visible ink height within 0.15u");
    const float scoreInkTop = score.TargetY + 4.72F * score.Scale;
    const float timerInkTop = timer.TargetY + 0.11F * timer.Scale;
    Require(std::fabs(scoreInkTop - timerInkTop) <= 0.35F,
            "Score and Timer visible ink tops must align within 0.35u (<1.6px at 1080p)");

    // 4. USER-015 & Wave 8: ZlZrAsShoulders=false keeps Switch L/R and ZL/ZR 1:1
    //    by label (fixing physical L<->ZL swap & 2P L+R Bubble) while OnMidFramePre
    //    mirrors live ZR -> kSeadBtnR for Spin Jump & World Next!
    Require(!p.ZlZrAsShoulders, "ZlZrAsShoulders must be false so Switch L/R and ZL/ZR map 1:1 by label");

    // 5. Fallback Title Menu never greys out the screen.
    Require(kNsmb2UndimmedTitleFallbackLayout.DimAlphaScale == 0.0F,
            "Title Menu fallback dim scale must be 0.0F");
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

    courseMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                      static_cast<uint16_t>(Nsmb2SceneId::Course));
    constexpr uint32_t kMeter1P = 0x08400000U;
    constexpr uint32_t kMeter1PState = kMeter1P + 0x0CU;
    courseMem.Write32(a.PlaySceneInfoMeter1PInstance, kMeter1P);
    courseMem.Write32(kMeter1P + Nsmb2UiOffsets::kStateMgrCurrentState, kMeter1PState);
    courseMem.Write32(kMeter1PState + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdActive);
    for (uint32_t c = 0U; c < 3U; ++c) {
        const uint32_t scPtr = 0x08410000U + c * 0x200U;
        courseMem.Write32(kMeter1P + Nsmb2UiOffsets::kInfoMeter1PStarCoinArray + c * 4U, scPtr);
        courseMem.Write8(scPtr + Nsmb2UiOffsets::kStarCoinVisibleFlag, 1U);
    }
    const auto cSnap = ReadNsmb2UiGuestSnapshot(courseMem, a);
    Require(cSnap.CourseStarCoinsValid && !cSnap.CourseIs2P && cSnap.CourseStarCoinsMask == 0x07U,
            "PlaySceneInfoMeter_00 StarCoin[0..2]+0x191 reports all 3 coins collected");

    // Verify StateIdNull (0x5EC238), StateIdEnd (0x628C44), and StateIdInit (0x628C68)
    // via live mCurrentState -> [state + 0x08] all resolve strictly to Hidden!
    {
        MockMemory idleMem;
        idleMem.Write16(a.SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                        static_cast<uint16_t>(Nsmb2SceneId::Course));
        constexpr uint32_t kCw = 0x08500000U;
        constexpr uint32_t kCwState = kCw + 0x0CU;
        constexpr uint32_t kMeter2P = 0x08510000U;
        constexpr uint32_t kMeter2PState = kMeter2P + 0x0CU;
        constexpr uint32_t kNetMgr = 0x08520000U;
        idleMem.Write32(a.CommonWindowAInstance, kCw);
        idleMem.Write32(kCw + Nsmb2UiOffsets::kStateMgrCurrentState, kCwState);
        idleMem.Write32(kCwState + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdEnd);
        idleMem.Write32(a.PlaySceneInfoMeter2PInstance, kMeter2P);
        idleMem.Write32(kMeter2P + Nsmb2UiOffsets::kStateMgrCurrentState, kMeter2PState);
        idleMem.Write32(kMeter2PState + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdInit);
        idleMem.Write32(a.NetGameMgrInstance, kNetMgr);
        idleMem.Write32(kNetMgr + Nsmb2UiOffsets::kNetMgrStateOffset, 0U); // Solo!
        const auto idleSnap = ReadNsmb2UiGuestSnapshot(idleMem, a);
        Require(idleSnap.CommonWindowState == Nsmb2PanelLifecycle::Hidden,
                "CommonWindowA in State_End (0x628C44) must report Hidden");
        Require(!idleSnap.CourseStarCoinsValid && !idleSnap.CourseIs2P,
                "Idle PlaySceneInfoMeter_2P (0x628C68) in 1P solo must never set CourseIs2P");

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
}

void TestOverlayModesAndRendering() {
    using namespace StarboardTitle;
    Nsmb2NsmbudOverlay ov;
    ov.DisableAssetLoadForTest(true);
    ov.SetLanguageOverrideForTest("en");

    // 1. Opening Cutscene (ScOpeningDemo): immediate SuppressAutoModal, zero black box!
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
    }

    // 2. Title PlayerSelect: fade-locked during Title fade-in, then bright undimmed pills + touch!
    {
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 1.9;
        in.UpperFadeAlpha = 0.70F;
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::TitleMenu;
        snap.PlayerSelectState = Nsmb2PanelLifecycle::Active;
        snap.PlayerSelectCursor = 1;
        const auto fadeRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && fadeRes.SuppressAutoModal && !ov.Visible(),
                "Title fade-in must hold back floating pills while suppressing raw 3DS modal");

        in.Seconds = 1.95;
        in.UpperFadeAlpha = 0.0F;
        snap.PlayerSelectState = Nsmb2PanelLifecycle::Opening;
        const auto openRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && openRes.SuppressAutoModal && !ov.Visible(),
                "Title Opening lifecycle must hold back floating pills until fade-in finishes");

        in.Seconds = 2.0;
        snap.PlayerSelectState = Nsmb2PanelLifecycle::Active;
        const auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::TitlePlayerSelect, "TitlePlayerSelect active");
        Require(res.SuppressAutoModal, "TitlePlayerSelect suppresses greyed-out 3DS box");
        Require(ov.Visible(), "TitlePlayerSelect visible");

        RecordingCanvas canvas(1920.0F, 1080.0F);
        ov.Draw(canvas, 2.2);
        Require(canvas.FillRects >= 6 && canvas.Texts.size() >= 3U, "PlayerSelect drew all 3 vertical buttons");

        // Vertical stack: tapping top-center (Solo Play, y ~ 0.61H) forwards to button 0 (160, 96),
        // middle-center (Co-op Play, y ~ 0.72H) forwards to button 1 (160, 163),
        // bottom-center (Options, y ~ 0.82H) forwards to button 2 (160, 224).
        in.PointerDown = true;
        in.PointerX = 0.50F;
        in.PointerY = 0.61F;
        const auto touchSolo = ov.HandleInput(in, snap);
        Require(touchSolo.GuestTouch && touchSolo.GuestTouchX == 160U && touchSolo.GuestTouchY == 96U,
                "Tapping vertical top Solo Play button forwards directly to PlayerSelect_00 button 0");
        in.PointerY = 0.72F;
        const auto touchCoop = ov.HandleInput(in, snap);
        Require(touchCoop.GuestTouch && touchCoop.GuestTouchX == 160U && touchCoop.GuestTouchY == 163U,
                "Tapping vertical middle Co-op Play button forwards directly to PlayerSelect_00 button 1");
        in.PointerY = 0.82F;
        const auto touchOpt = ov.HandleInput(in, snap);
        Require(touchOpt.GuestTouch && touchOpt.GuestTouchX == 160U && touchOpt.GuestTouchY == 224U,
                "Tapping vertical bottom Options button forwards directly to PlayerSelect_00 button 2");
    }

    // 3. Title FileSelect & Title Option.
    {
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 3.0;
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::TitleMenu;
        snap.FileSelectState = Nsmb2PanelLifecycle::Active;
        snap.FileSelectCursor = 0;
        snap.SaveSlots[0] = {true, true, 0U, 3U, 15U};
        const auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::TitleFileSelect && res.SuppressAutoModal,
                "FileSelect suppresses greyed-out 3DS box");
        RecordingCanvas canvas(1280.0F, 720.0F);
        ov.Draw(canvas, 3.2);
        Require(canvas.Texts.size() >= 8U, "FileSelect renders 3 cards + Back/Copy/Delete");

        // Selecting a file triggers WipeMgr::sTop fade-out: FileSelect must hide via CutsceneClean!
        snap.TopWipeActive = true;
        const auto wipeFileRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && wipeFileRes.SuppressAutoModal &&
                    !ov.Visible(),
                "TitleMenu WipeMgr::sTop fade-out must suppress FileSelect cards (zero floating on black)");
        snap.TopWipeActive = false;

        snap.OptionState = Nsmb2PanelLifecycle::Active;
        snap.OptionControlsType = 0U;
        snap.OptionSpotPass = 1U;
        snap.OptionCursor = 0;
        const auto optRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::TitleOption && optRes.SuppressAutoModal,
                "Option suppresses greyed-out 3DS box");
        RecordingCanvas optCanvas(1280.0F, 720.0F);
        ov.Draw(optCanvas, 3.5);
        Require(optCanvas.Texts.size() >= 5U, "Option renders Controls/SpotPass/OK");
    }

    // 4. USER-011 & USER-016: World Map HUD + Native Full World Map View!
    {
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 4.0;
        in.LowerHudPresent = false;
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::CourseSelect;
        const auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud && res.SuppressAutoModal,
                "WorldMapHud active");
        Require(ov.LowerPictureMode() == StarboardCtr::TitleOverlayLowerPicture::Fresh,
                "WorldMapHud keeps lower map strip fresh");

        RecordingCanvas canvas(1920.0F, 1080.0F);
        ov.Draw(canvas, 4.3);
        Require(canvas.Regions.size() == 1U, "WorldMapHud emits 1 ScreenRegion for native map widget");
        const auto& reg = canvas.Regions[0];
        Require(!reg.Round,
                "WorldMapHud must keep P_MapBace rectangular (no elliptical bevel clipping)");
        Require((reg.Target.W / 1920.0F) >= 0.30F && (reg.Target.H / 1080.0F) >= 0.16F,
                "Wave 6: Native World Map overview widget is cleanly sized without synthetic outer card");
        Require(canvas.Glyphs == 1 && canvas.Texts.empty(),
                "Wave 6: Native World Map HUD draws ONLY compact (-) badge with zero red-footer card");

        snap.CourseSelectValid = true;
        snap.UnlockedWorldsMask = (1U << 0U) | (1U << 1U) | (1U << 6U);
        snap.ActiveSaveSlot = 0U;
        snap.SaveSlots[0] = {true, false, 0U, 1U, 8U};
        in.Pressed = StarboardCtr::TitleOverlayButton::Minus;
        const auto openMapRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapFullView,
                "USER-016: Minus opens native WorldMapFullView");
        Require(openMapRes.SuppressAutoModal && !openMapRes.ToggleLowerScreen,
                "USER-016: Native Full World Map NEVER triggers raw 3DS ToggleLowerScreen");
        Require((openMapRes.SwallowButtons & StarboardCtr::TitleOverlayButton::Minus) != 0U,
                "Minus swallowed by native Full World Map");

        RecordingCanvas fullCanvas(1920.0F, 1080.0F);
        ov.Draw(fullCanvas, 4.5);
        Require(fullCanvas.Regions.size() == 1U && fullCanvas.Regions[0].Target.W >= 1920.0F * 0.48F,
                "USER-016: Magnified Course-Line Map spans >= 48% of 16:9 screen width");
        Require(std::fabs(fullCanvas.Regions[0].SourceLeft - Nsmb2NsmbudOverlay::kWorldMapSrcLeft) < 0.01F &&
                    std::fabs(fullCanvas.Regions[0].SourceTop - Nsmb2NsmbudOverlay::kWorldMapSrcTop) < 0.01F &&
                    std::fabs(fullCanvas.Regions[0].SourceRight - Nsmb2NsmbudOverlay::kWorldMapSrcRight) < 0.01F &&
                    std::fabs(fullCanvas.Regions[0].SourceBottom - Nsmb2NsmbudOverlay::kWorldMapSrcBottom) < 0.01F,
                "WorldMapFullView must crop tightly inside P_MapBace bevel with zero white corners");
        Require(fullCanvas.Triangles >= 18, "WorldMapFullView draws world-graph roads");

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
        Require(travelRes.GuestTouch && travelRes.GuestTouchX == 81U && travelRes.GuestTouchY == 110U,
                "USER-016: Holding A forwards player-driven GuestTouch to World 2 button center");

        in.Held = 0U;
        const auto relTravel = ov.HandleInput(in, snap);
        Require(!relTravel.GuestTouch, "Releasing A stops GuestTouch immediately");
        in.Pressed = StarboardCtr::TitleOverlayButton::B;
        (void)ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud,
                "B closes native Full World Map cleanly back to WorldMapHud");
    }

    // 5. USER-012: Single-layer Pause card even on Frame 1 (State_Opening),
    //    while Yes/No sub-confirmations (LayoutType == 3) pass through cleanly!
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
        Require(ov.Mode() == Nsmb2OverlayMode::WorldMapPause && res.SuppressAutoModal,
                "USER-012: WorldMapPause suppresses raw CourseSelect bleed-through on State_Opening");
        RecordingCanvas canvas(1280.0F, 720.0F);
        ov.Draw(canvas, 5.1);
        Require(canvas.Regions.empty(), "Single-layer Pause emits ZERO raw 3DS ScreenRegions");
        Require(canvas.Texts.size() == 3U,
                "Unified World Map Pause renders 3 buttons cleanly beneath lifted native PAUSE banner");

        // Wave 6 Post-Pause Lockstep Sync: In-Course Pause sets res.HideHud = true
        // for ALL of Opening, Active, AND Closing so every HUD element hides and
        // returns together in 1-frame lockstep!
        snap.Scene = Nsmb2SceneId::Course;
        snap.CommonWindowLayoutType = 2U;
        for (const auto st : {Nsmb2PanelLifecycle::Opening, Nsmb2PanelLifecycle::Active,
                              Nsmb2PanelLifecycle::Closing}) {
            snap.CommonWindowState = st;
            const auto pRes = ov.HandleInput(in, snap);
            Require(ov.Mode() == Nsmb2OverlayMode::CoursePause && pRes.HideHud && pRes.SuppressAutoModal,
                    "Wave 6: CoursePause must set HideHud=true across Opening/Active/Closing for lockstep return");
        }
        snap.CommonWindowState = Nsmb2PanelLifecycle::Opening;
        snap.Scene = Nsmb2SceneId::CourseSelect;
        // Sub-confirmation (Yes/No LayoutType == 3) must NOT be hidden behind Pause card!
        snap.CommonWindowLayoutType = 3U;
        const auto confirmRes = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::None && !confirmRes.SuppressAutoModal && !confirmRes.HideHud,
                "Yes/No confirmation dialog (LayoutType == 3) falls through cleanly");
    }

    // 6. USER-013, USER-015 & Clip 5/6 Fixes: 1P & 2P Star Coins, ZL Reserve hold, 2P Bubble pill!
    {
        StarboardCtr::TitleOverlayInput in{};
        in.Seconds = 6.0;
        in.LowerHudPresent = true;
        in.Held = StarboardCtr::TitleOverlayButton::ZL;
        in.LowerMarkCount = 4U;
        in.LowerMarks[0] = {Nsmb2NsmbudOverlay::kProbeMarioIcon, 217.0F, 5.0F, 245.0F, 35.0F};
        in.LowerMarks[1] = {Nsmb2NsmbudOverlay::kProbeStarCoin, 25.0F, 99.0F, 65.0F, 139.0F};
        in.LowerMarks[2] = {Nsmb2NsmbudOverlay::kProbeStarCoin, 76.0F, 99.0F, 116.0F, 139.0F};
        in.LowerMarks[3] = {Nsmb2NsmbudOverlay::kProbeStarCoin, 127.0F, 99.0F, 167.0F, 139.0F};

        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;
        const auto res = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud, "CourseHud active");
        Require(ov.CollectedStarCoins()[0] && ov.CollectedStarCoins()[1] && ov.CollectedStarCoins()[2],
                "All 3 Star Coins detected collected with zero probe overflow");
        Require(res.GuestTouch && res.GuestTouchX == Nsmb2NsmbudOverlay::kReserve1PTouchX &&
                    res.GuestTouchY == Nsmb2NsmbudOverlay::kReserve1PTouchY,
                "USER-015: Holding ZL passes player-driven GuestTouch to StockIcon_00");
        Require((res.SwallowButtons & StarboardCtr::TitleOverlayButton::ZL) != 0U,
                "ZL swallowed while dropping Reserve Item");

        // Verify exact Top-Left Row 2 coordinates at 1080p for BOTH 1P and 2P!
        const auto s0 = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(0U, 1920.0F, 1080.0F, false);
        const auto s1 = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(1U, 1920.0F, 1080.0F, false);
        const auto s2 = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(2U, 1920.0F, 1080.0F, false);
        const auto s2_2p = Nsmb2NsmbudOverlay::ComputeStarCoinSlotRect(2U, 1920.0F, 1080.0F, true);
        Require(s0.CenterX < 150.0F && s0.CenterX < s1.CenterX && s1.CenterX < s2.CenterX,
                "USER-013: 1P Star Coin slots sit left-to-right in Top-Left column");
        Require(std::fabs(s2_2p.CenterX - (12.0F + (210.0F - 90.0F) * 0.43F) * 4.5F) < 0.1F,
                "2P Star Coin slot 2 aligns sub-pixel accurately with LowerHudRegion 3");

        RecordingCanvas canvasAll3(1920.0F, 1080.0F);
        ov.Draw(canvasAll3, 6.1);
        Require(canvasAll3.Circles == 0,
                "ZERO dashed rings drawn when all 3 Star Coins are collected");
        Require(canvasAll3.Glyphs == 1, "CourseHud draws [ZL] cap under Reserve Item box");

        // Wave 6: ZR must NOT be swallowed by CourseHud so ZlZrAsShoulders mirrors ZR -> R (Spin Jump)!
        in.Held = StarboardCtr::TitleOverlayButton::ZR;
        const auto zrRes = ov.HandleInput(in, snap);
        Require(!zrRes.GuestTouch && (zrRes.SwallowButtons & StarboardCtr::TitleOverlayButton::ZR) == 0U,
                "Wave 6: ZR stays unswallowed in CourseHud for NSMBUD Spin Jump / Mid-Air Twirl");

        // 2P Co-op via direct guest RAM + ZL Reserve Item hold.
        in.LowerMarkCount = 0U;
        in.Held = StarboardCtr::TitleOverlayButton::ZL;
        snap.CourseStarCoinsValid = true;
        snap.CourseIs2P = true;
        snap.CourseStarCoinsMask = 0x01U;
        const auto res2P = ov.HandleInput(in, snap);
        Require(ov.Is2PCourse(), "Direct guest RAM selects 2P Co-op course HUD");
        Require(ov.CollectedStarCoins()[0] && !ov.CollectedStarCoins()[1] && !ov.CollectedStarCoins()[2],
                "Direct guest RAM StarCoin mask decoded cleanly");
        Require(res2P.GuestTouch && res2P.GuestTouchX == Nsmb2NsmbudOverlay::kReserve2PTouchX &&
                    res2P.GuestTouchY == Nsmb2NsmbudOverlay::kReserve2PTouchY,
                "2P ZL hold forwards to 2P StockIcon_00 center (276, 146)");
        RecordingCanvas canvas2P(1920.0F, 1080.0F);
        ov.Draw(canvas2P, 6.2);
        bool sawBubblePrompt = false;
        for (const auto& txt : canvas2P.Texts) {
            if (txt == "L+R") {
                sawBubblePrompt = true;
            }
        }
        Require(sawBubblePrompt, "2P Co-op CourseHud renders bottom-right [Bubble] L+R pill");

        in.Held = 0U;
        const auto releaseRes = ov.HandleInput(in, snap);
        Require(!releaseRes.GuestTouch, "Releasing ZL immediately stops GuestTouch (zero timers)");

        // 7. Wave 8: Symmetric 0-frame Pause-Open & Pause-Resume lockstep!
        //    Entering CoursePause from CourseHud keeps DrawCourseHud on frame 0
        //    (matching CtrWidescreenFilter's 1-frame HideHud pipeline) and switches
        //    to DrawPauseCard on frame 1; resuming back holds frame 0 and draws
        //    CourseHud on frame 1 so every HUD piece hides & returns together!
        snap.CourseIs2P = false;
        snap.CourseStarCoinsMask = 0x00U;
        snap.CommonWindowState = Nsmb2PanelLifecycle::Hidden;
        (void)ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CourseHud, "Steady CourseHud before Pause Open");

        snap.CommonWindowState = Nsmb2PanelLifecycle::Opening;
        snap.CommonWindowLayoutType = 2U;
        const auto openF0 = ov.HandleInput(in, snap);
        Require(ov.Mode() == Nsmb2OverlayMode::CoursePause && openF0.HideHud,
                "Pause Open frame 0 sets HideHud");
        RecordingCanvas pauseOpenF0(1920.0F, 1080.0F);
        ov.Draw(pauseOpenF0, 7.0);
        Require(pauseOpenF0.Circles == 6 && pauseOpenF0.Glyphs == 1 && pauseOpenF0.Texts.empty(),
                "Wave 8: Pause Open frame 0 must keep CourseHud chrome intact for 0-frame lockstep");

        (void)ov.HandleInput(in, snap); // frame 1 in CoursePause
        RecordingCanvas pauseOpenF1(1920.0F, 1080.0F);
        ov.Draw(pauseOpenF1, 7.02);
        Require(pauseOpenF1.Circles == 0 && pauseOpenF1.Texts.size() == 2U,
                "Wave 8: Pause Open frame 1 switches cleanly to Pause card");

        snap.CommonWindowState = Nsmb2PanelLifecycle::Hidden;
        (void)ov.HandleInput(in, snap); // frame 0 back in CourseHud
        RecordingCanvas resumeF0(1920.0F, 1080.0F);
        ov.Draw(resumeF0, 7.04);
        Require(resumeF0.Circles == 0 && resumeF0.Glyphs == 0,
                "Wave 8: Pause Resume frame 0 holds CourseHud chrome for 0-frame lockstep");
        (void)ov.HandleInput(in, snap); // frame 1 back in CourseHud
        RecordingCanvas resumeF1(1920.0F, 1080.0F);
        ov.Draw(resumeF1, 7.06);
        Require(resumeF1.Circles == 6 && resumeF1.Glyphs == 1,
                "Wave 8: Pause Resume frame 1 restores all CourseHud chrome together");

        // 8. Wave 8: WipeMgr::sTop / sBottom iris/circle/fade wipes suppress both
        //    WorldMapHud and CourseHud via CutsceneClean (zero HUD floating on black wipe!).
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

            wipeMem.Write8(kTopFader0 + Nsmb2UiOffsets::kFaderStateOff, 0U); // FadingOut (pipe/death/exit)
            auto courseWipeSnap = ReadNsmb2UiGuestSnapshot(wipeMem, a);
            courseWipeSnap.CourseStarCoinsValid = true;
            Require(courseWipeSnap.TopWipeActive, "Fader state 0 (FadingOut) sets TopWipeActive");
            const auto cw0 = ov.HandleInput(in, courseWipeSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && cw0.HideHud && cw0.SuppressAutoModal,
                    "In-course pipe/death/exit wipe must suppress CourseHud AND set HideHud=true in lockstep");
            // Frame 0 of CourseHud -> CutsceneClean holds CourseHud chrome for 1 frame to match HideHud latency.
            RecordingCanvas wipeCanvas0(1280.0F, 720.0F);
            ov.Draw(wipeCanvas0, 2.0);
            Require(wipeCanvas0.Circles == 6U,
                    "Frame 0 of CourseHud->CutsceneClean holds Star Coin chrome in 0-frame lockstep with HideHud");
            // Frame 1 of CutsceneClean hides overlay chrome completely while native HUD is hidden.
            (void)ov.HandleInput(in, courseWipeSnap);
            RecordingCanvas wipeCanvas1(1280.0F, 720.0F);
            ov.Draw(wipeCanvas1, 2.02);
            Require(!ov.Visible() && wipeCanvas1.Circles == 0U && wipeCanvas1.FillRects == 0U,
                    "Frame 1+ of in-course iris wipe draws zero overlay chrome");
            // When iris wipe opens back to CourseHud, frame 0 holds chrome for 1 frame, frame 1 draws it.
            (void)ov.HandleInput(in, courseOpenSnap);
            RecordingCanvas wipeResume0(1280.0F, 720.0F);
            ov.Draw(wipeResume0, 2.04);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && wipeResume0.Circles == 0U,
                    "Frame 0 of CutsceneClean->CourseHud holds chrome in lockstep with HideHud clear");
            (void)ov.HandleInput(in, courseOpenSnap);
            RecordingCanvas wipeResume1(1280.0F, 720.0F);
            ov.Draw(wipeResume1, 2.06);
            Require(wipeResume1.Circles == 6U,
                    "Frame 1 of CutsceneClean->CourseHud draws CourseHud chrome cleanly");

            // PauseTop_00 exit lockstep: when CommonWindowA closes while PauseTop_00
            // is still fading out (Closing), keep CutsceneClean + HideHud=true until
            // PauseTop_00 reaches Hidden so gameplay HUD never collides with PAUSE!
            wipeMem.Write8(kTopFader0 + Nsmb2UiOffsets::kFaderStateOff, 3U); // Clear wipe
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
            Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && ptCloseRes.HideHud,
                    "PauseTop_00 fade-out must keep HideHud=true until PAUSE banner finishes closing");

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
            Require(ptResume0.Circles == 0U,
                    "Frame 0 after PauseTop_00 Hidden holds chrome in 0-frame lockstep with HideHud clear");
            (void)ov.HandleInput(in, pauseTopDoneSnap);
            RecordingCanvas ptResume1(1280.0F, 720.0F);
            ov.Draw(ptResume1, 2.10);
            Require(ptResume1.Circles == 6U,
                    "Frame 1 after PauseTop_00 Hidden draws full CourseHud chrome cleanly");

            // World Map PauseTop_00 exit lockstep (MapPauseMgr 0x005E47D8 + 0x40):
            // when CommonWindowA closes while native World Map PAUSE is fading out,
            // keep WorldMapHud hidden via CutsceneClean until PauseTop_00 reaches Hidden!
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

            // Also verify Course Pause lifts N_Pause_00 by +38.0F (0x42180000) for 2-button centering.
            constexpr uint32_t kCoursePauseNullPane = 0x08606800U;
            wipeMem.Write32(kPauseTop + Nsmb2UiOffsets::kPauseTopNullPaneArrayOff, kCoursePauseNullPane);
            wipeMem.Write32(kCoursePauseNullPane + Nsmb2UiOffsets::kLytPaneTranslateYOff, 0x00000000U);
            Require(TryLiftNsmb2PauseBanner(wipeMem, a, pauseTopClosingSnap) &&
                        wipeMem.Read32(kCoursePauseNullPane + Nsmb2UiOffsets::kLytPaneTranslateYOff, &liftedBits) &&
                        liftedBits == Nsmb2UiOffsets::kCoursePauseBannerLiftYBits,
                    "TryLiftNsmb2PauseBanner must lift Course N_Pause_00 by 38.0F (0x42180000)");
            Require(mapPauseClosing.CoursePauseTopState == Nsmb2PanelLifecycle::Closing,
                    "ReadNsmb2UiGuestSnapshot must read World Map PauseTop_00 via MapPauseMgr+0x40");
            const auto mpCloseRes = ov.HandleInput(in, mapPauseClosing);
            Require(ov.Mode() == Nsmb2OverlayMode::CutsceneClean && mpCloseRes.SuppressAutoModal &&
                        !ov.Visible(),
                    "World Map PauseTop_00 Closing must hold back WorldMapHud until PAUSE finishes fading");

            wipeMem.Write32(kMapPauseTopStateObj + Nsmb2UiOffsets::kStateObjectStateId, a.StateIdHidden);
            const auto mapPauseDone = ReadNsmb2UiGuestSnapshot(wipeMem, a);
            (void)ov.HandleInput(in, mapPauseDone);
            Require(ov.Mode() == Nsmb2OverlayMode::WorldMapHud && ov.Visible(),
                    "WorldMapHud returns cleanly once World Map PauseTop_00 reaches Hidden");

            // Settings modal background HUD preservation: CourseHud stays visible
            // behind Settings (dimmed cleanly under the Settings scrim) while
            // swallowing ZERO buttons and emitting ZERO GuestTouch.
            auto settingsIn = in;
            settingsIn.SettingsMenuOpen = true;
            settingsIn.Blocked = true; // Mirrors sm3dl_native_a32_window_frame.cpp HoldsInput()!
            settingsIn.Held = StarboardCtr::TitleOverlayButton::ZL;
            const auto setRes = ov.HandleInput(settingsIn, pauseTopDoneSnap);
            Require(ov.Mode() == Nsmb2OverlayMode::CourseHud && ov.Visible() &&
                        setRes.SwallowButtons == 0U && !setRes.GuestTouch,
                    "SettingsMenuOpen keeps CourseHud visible behind Settings without eating input");
            RecordingCanvas setCanvas(1280.0F, 720.0F);
            ov.Draw(setCanvas, 2.12);
            Require(setCanvas.Circles == 6U,
                    "CourseHud draws intact Star Coin slots & Reserve frame under Settings dim scrim");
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

    // 4. Ready during OpeningDemo (frame >= 30, endPhase == 0): HoldPlus 0.55s triggers clean fadeout!
    mem.Write32(kDemoMgr + Nsmb2UiOffsets::kOpeningDemoFrameOff, 60U);
    const auto readySnap = ReadNsmb2UiGuestSnapshot(mem, a);
    Require(readySnap.OpeningDemoActive && readySnap.OpeningDemoReadyToSkip &&
                readySnap.OpeningDemoEndPhase == 0U,
            "OpeningDemo at frame 60 must be active and ready to skip");
    PublishNsmb2UiGuestSnapshot(readySnap);

    StarboardCtr::CutsceneSkipController ctrl;
    StarboardCtr::CutsceneSkipFrameInput in{};
    in.Seconds = 1.0;
    in.PlusHeld = false;
    (void)ctrl.Step(h.CutsceneSkip, in);
    in.Seconds = 1.1;
    const auto idleState = ctrl.Step(h.CutsceneSkip, in);
    Require(idleState.Active && idleState.Waiting &&
                idleState.Mode == StarboardCtr::CutsceneSkipTriggerMode::HoldPlus &&
                idleState.ConsumePlus,
            "OpeningDemo shows HoldPlus prompt and consumes +");

    // Hold + for 0.60s in 0.10s steps -> reaches 100% and triggers once.
    bool triggered = false;
    for (int i = 0; i < 6; ++i) {
        in.Seconds += 0.10;
        in.PlusHeld = true;
        const auto stepSt = ctrl.Step(h.CutsceneSkip, in);
        if (stepSt.TriggerAcceptedThisFrame) {
            triggered = true;
        }
    }
    Require(triggered, "Holding + for 0.55s must trigger and accept OpeningDemo skip");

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

} // namespace

int main() {
    TestHdRumbleTablesAndWiring();
    TestProfileInvariants();
    TestGuestSnapshotReader();
    TestOverlayModesAndRendering();
    TestOpeningCutsceneSkip();
    if (gFailures != 0) {
        std::fprintf(stderr, "nsmb2_nsmbud_ui_tests: %d failure(s)\n", gFailures);
        return 1;
    }
    std::printf("nsmb2_nsmbud_ui_tests: PASS\n");
    return 0;
}
