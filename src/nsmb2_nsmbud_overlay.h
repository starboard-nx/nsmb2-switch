#pragma once

// New Super Mario Bros. U Deluxe (NSMBUD)-inspired native single-screen UI
// overlay for New Super Mario Bros. 2 (Starboard Switch port).
//
// Replaces dual-screen 4:3 lower-screen boxes and greyed-out backgrounds with
// bright, bold, native 16:9 Switch UI synchronized directly to NSMB2's live
// guest state (zero timed or frame-counted synthetic button presses):
//   - Title Mode Select (Solo Play / Co-op Play / Options): floating NSMBUD
//     pill cards over 100% bright undimmed 16:9 Title Screen using NSMB2's own
//     Mario/Luigi RomFS art.
//   - Mode Select (Mario Game / Coin Rush): floating NSMBUD cards over bright Title.
//   - File Select (File 1 / 2 / 3 + Copy / Delete): 3 wide side-by-side NSMBUD
//     file cards showing live World, Lives, Stars, and Quick Save status.
//   - Options (Controls Type 1 / Type 2 + SpotPass): bright floating Switch
//     ABXY diagram card.
//   - Opening Cutscene (ScOpeningDemo): immediate suppression (zero black box).
//   - World Map (ScCourseSelect, USER-011): generous 0.185H (~35.5% screen width)
//     framed NSMBUD World Map overview strip via ScreenRegion + Switch action bar.
//   - Full World Map (USER-016): native 16:9 NSMBUD course-line map + 9-World
//     branching switcher opened by Minus (-) or tapping the map strip.
//   - Pause (World Map & In-Course, USER-012): ONE single clean native NSMBUD
//     Pause card (zero CourseSelect bleed-through, zero double bezels).
//   - In-Course HUD (USER-013 & USER-015): Top-Left dashed Star Coin slots
//     (1P & 2P PlaySceneInfoMeter_2P compatible) directly underneath Lives +
//     player-driven ZL/ZR pass-through hold to drop Reserve Item + [ZL] cap badge
//     + 2P Co-op [Bubble] L+R pill.

#include "nsmb2_ui_guest_state.h"
#include "starboard_title_overlay.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace StarboardTitle {

enum class Nsmb2OverlayMode : uint8_t {
    None = 0U,
    CutsceneClean = 1U,        // ScOpeningDemo / ScBoot / ScCourseIn -> suppress raw lower modal
    TitlePlayerSelect = 2U,    // Solo Play / Co-op Play / Options floating pills (0% dim!)
    TitleMarioSelect = 3U,     // Mario Game / Coin Rush floating pills (0% dim!)
    TitleFileSelect = 4U,      // 3 side-by-side NSMBUD File Cards (0% dim!)
    TitleOption = 5U,          // Controls Type 1/2 + SpotPass floating card (0% dim!)
    WorldMapHud = 6U,          // Large NSMBUD World Map overview strip + action bar
    WorldMapFullView = 7U,     // USER-016: Native NSMBUD Full World Map & 9-World Switcher (Minus)
    WorldMapPause = 8U,        // Single-layer NSMBUD World Map Pause card
    CoursePause = 9U,          // Single-layer NSMBUD In-Course Pause card
    CourseHud = 10U,           // Top-Left NSMBUD Star Coin slots + Reserve Item [ZL] + 2P Bubble
};

struct Nsmb2StarCoinSlotRect {
    float CenterX = 0.0F;
    float CenterY = 0.0F;
    float Diameter = 0.0F;
};

struct Nsmb2TouchHitBox {
    StarboardCtr::TitleOverlayRect Rect{};
    uint16_t LowerTouchX = 0U;
    uint16_t LowerTouchY = 0U;

    [[nodiscard]] constexpr bool ContainsNorm(float nx, float ny, float w, float h) const noexcept {
        if (!Rect.Valid() || w <= 0.0F || h <= 0.0F) {
            return false;
        }
        const float px = nx * w;
        const float py = ny * h;
        return px >= Rect.X && px <= (Rect.X + Rect.W) &&
               py >= Rect.Y && py <= (Rect.Y + Rect.H);
    }
};

struct Nsmb2WorldMapCardLayout {
    StarboardCtr::TitleOverlayRect OuterCard{};
    StarboardCtr::TitleOverlayRect MapScreenRect{};
    StarboardCtr::TitleOverlayRect ActionBar{};
};

struct Nsmb2LocalizedUiStrings {
    std::string_view SoloPlay = "Solo Play";
    std::string_view CoopPlay = "Co-op Play";
    std::string_view Options = "Options";
    std::string_view MarioGame = "Mario Game";
    std::string_view CoinRush = "Coin Rush";
    std::string_view ChooseFile = "Choose a file";
    std::string_view NewGame = "New Game";
    std::string_view QuickSaveBadge = "Quick Save";
    std::string_view Back = "Back";
    std::string_view Copy = "Copy";
    std::string_view Delete = "Delete";
    std::string_view Controls = "Controls";
    std::string_view Type1 = "Type 1";
    std::string_view Type2 = "Type 2";
    std::string_view Dash = "Run / Fire";
    std::string_view Jump = "Jump";
    std::string_view SpotPass = "SpotPass";
    std::string_view OnLabel = "ON";
    std::string_view OffLabel = "OFF";
    std::string_view OkLabel = "OK";
    std::string_view PauseTitle = "PAUSE";
    std::string_view ContinueLabel = "Continue";
    std::string_view QuickSaveLabel = "Quick Save";
    std::string_view ExitCourseLabel = "Return to Map";
    std::string_view QuitLabel = "Quit";
    std::string_view WorldsHint = "Worlds";
    std::string_view PauseHint = "Pause";
    std::string_view EnterHint = "Enter";
    std::string_view SelectHint = "Select";
    std::string_view ResumeHint = "Resume";
    std::string_view WorldPrefix = "World ";
    std::string_view WorldMushroom = "World Mushroom";
    std::string_view WorldFlower = "World Flower";
    std::string_view WorldStar = "World Star";
    std::string_view CourseMapSuffix = "Course Map";
    std::string_view TravelHint = "Travel";
    std::string_view CloseHint = "Close";
    std::string_view ChooseWorldHint = "World";
};

[[nodiscard]] constexpr Nsmb2LocalizedUiStrings GetNsmb2LocalizedStrings(std::string_view lang) noexcept {
    Nsmb2LocalizedUiStrings s{};
    if (lang == "fr") {
        s.SoloPlay = "1 joueur";
        s.CoopPlay = "2 joueurs";
        s.Options = "Options";
        s.NewGame = "Nouvelle partie";
        s.Back = "Retour";
        s.Copy = "Copier";
        s.Delete = "Effacer";
        s.Controls = "Commandes";
        s.ContinueLabel = "Continuer";
        s.QuickSaveLabel = "Sauv. rapide";
        s.ExitCourseLabel = "Quitter";
        s.QuitLabel = "Quitter";
        s.WorldsHint = "Mondes";
        s.SelectHint = "Valider";
        s.ResumeHint = "Reprendre";
        s.WorldPrefix = "Monde ";
    } else if (lang == "de") {
        s.SoloPlay = "1 Spieler";
        s.CoopPlay = "2 Spieler";
        s.Options = "Optionen";
        s.NewGame = "Neues Spiel";
        s.Back = "Zurueck";
        s.Copy = "Kopieren";
        s.Delete = "Loeschen";
        s.Controls = "Steuerung";
        s.ContinueLabel = "Weiter";
        s.QuickSaveLabel = "Schnellspeich.";
        s.ExitCourseLabel = "Level verlassen";
        s.QuitLabel = "Beenden";
        s.WorldsHint = "Welten";
        s.SelectHint = "Waehlen";
        s.ResumeHint = "Fortsetzen";
        s.WorldPrefix = "Welt ";
    } else if (lang == "es") {
        s.SoloPlay = "1 jugador";
        s.CoopPlay = "2 jugadores";
        s.Options = "Opciones";
        s.NewGame = "Nueva partida";
        s.Back = "Atras";
        s.Copy = "Copiar";
        s.Delete = "Borrar";
        s.Controls = "Controles";
        s.ContinueLabel = "Continuar";
        s.QuickSaveLabel = "Guard. rapido";
        s.ExitCourseLabel = "Salir del nivel";
        s.QuitLabel = "Salir";
        s.WorldsHint = "Mundos";
        s.SelectHint = "Elegir";
        s.ResumeHint = "Reanudar";
        s.WorldPrefix = "Mundo ";
    } else if (lang == "it") {
        s.SoloPlay = "1 giocatore";
        s.CoopPlay = "2 giocatori";
        s.Options = "Opzioni";
        s.NewGame = "Nuova partita";
        s.Back = "Indietro";
        s.Copy = "Copia";
        s.Delete = "Cancella";
        s.Controls = "Comandi";
        s.ContinueLabel = "Continua";
        s.QuickSaveLabel = "Salvat. rapido";
        s.ExitCourseLabel = "Esci dal livello";
        s.QuitLabel = "Esci";
        s.WorldsHint = "Mondi";
        s.SelectHint = "Seleziona";
        s.ResumeHint = "Riprendi";
        s.WorldPrefix = "Mondo ";
    }
    return s;
}

class Nsmb2NsmbudOverlay {
  public:
    // Lower draw probe indices matching nsmb2_title_hooks.h (<= 4 quads total!).
    static constexpr uint8_t kProbeStarCoin = 0U;
    static constexpr uint8_t kProbeMarioIcon = 1U;
    static constexpr uint8_t kProbeWorldMapCoin = 2U;

    // Verified CourseSelect_00 B_OnOff_00..08 touch centers (320x240) indexed by
    // internal World ID (0=W1..5=W6, 6=Mushroom, 7=Flower, 8=Star).
    struct WorldNodeSpec {
        uint8_t WorldId = 0U;      // 0..8
        uint16_t TouchX = 0U;      // CourseSelect_00 B_OnOff center X
        uint16_t TouchY = 0U;      // CourseSelect_00 B_OnOff center Y
        float LayoutX = 0.0F;      // Normalized X inside Full World Map switcher [0..1]
        float LayoutY = 0.0F;      // Normalized Y inside Full World Map switcher [0..1]
        std::string_view ShortTag; // "W1".."W6", "W-M", "W-F", "W-S"
    };
    static constexpr std::array<WorldNodeSpec, 9> kWorldNodes = {{
        {0U,  33U, 149U, 0.08F, 0.50F, "W1"},
        {1U,  81U, 110U, 0.22F, 0.20F, "W2"},
        {2U, 128U, 149U, 0.36F, 0.50F, "W3"},
        {3U, 176U, 110U, 0.50F, 0.20F, "W4"},
        {4U, 225U, 149U, 0.64F, 0.50F, "W5"},
        {5U, 285U, 150U, 0.78F, 0.50F, "W6"},
        {6U,  81U, 188U, 0.22F, 0.80F, "W-M"},
        {7U, 176U, 188U, 0.50F, 0.80F, "W-F"},
        {8U, 304U, 187U, 0.92F, 0.50F, "W-S"},
    }};

    // 1P PlaySceneInfoMeter_00 Star Coin geometry (lower 320x240) -> USER-013 Top-Left Row 2.
    static constexpr std::array<float, 3> kSlot1PLowerCentersX = {45.0F, 96.0F, 147.0F};
    static constexpr float kSlot1PLowerCenterY = 119.0F;
    // 2P PlaySceneInfoMeter_2P_00 Star Coin geometry (lower 320x240).
    static constexpr std::array<float, 3> kSlot2PLowerCentersX = {110.0F, 160.0F, 210.0F};
    static constexpr float kSlot2PLowerCenterY = 118.0F;
    static constexpr float kSlotLowerDiameter = 40.0F;

    // Synced 1:1 with LowerHudRegion 3 in nsmb2_title_hooks.h (Top-Left Row 2).
    static constexpr float kStarCoinAnchorX1P = 25.0F;
    static constexpr float kStarCoinAnchorX2P = 90.0F;
    static constexpr float kStarCoinAnchorY = 99.0F;
    static constexpr float kStarCoinTargetX = 12.0F;
    static constexpr float kStarCoinTargetY = 29.5F;
    static constexpr float kStarCoinScale = 0.43F;

    // Top-Center Reserve Item box center in 400x240 logical coords (LowerHudRegion 0).
    // Compact NSMBUD scale (0.165 -> ~57x57 px at 720p) framed with NSMB2's own
    // ht_ItemWindowLT/LD_00.bclim chrome!
    static constexpr float kReserveTargetX = 200.0F;
    static constexpr float kReserveTargetY = 6.0F;
    static constexpr float kReserveScale = 0.165F;
    static constexpr float kReserveLowerSize = 116.0F;

    // Exact StockIcon_00 lower-screen touch centers (player-driven ZL hold).
    static constexpr uint16_t kReserve1PTouchX = 248U;
    static constexpr uint16_t kReserve1PTouchY = 147U;
    static constexpr uint16_t kReserve2PTouchX = 276U;
    static constexpr uint16_t kReserve2PTouchY = 146U;

    // World Map overview crop strictly inside CourseSelect_00 P_MapBace's grey
    // bevel crease [20.5..299.5, 9.5..80.5] so zero outer white canvas corners
    // leak on either WorldMapHud or WorldMapFullView.
    static constexpr float kWorldMapSrcLeft = 20.5F;
    static constexpr float kWorldMapSrcTop = 9.5F;
    static constexpr float kWorldMapSrcRight = 299.5F;
    static constexpr float kWorldMapSrcBottom = 80.5F;
    // Native NSMB2 World Map overview widget (no synthetic outer card or footer).
    static constexpr float kWorldMapHeightFrac = 0.162F;

    // Pure geometry helpers (unit-tested directly on host).
    [[nodiscard]] static constexpr Nsmb2StarCoinSlotRect ComputeStarCoinSlotRect(
        size_t slotIndex, float canvasWidth, float canvasHeight, bool is2PMode = false) noexcept {
        if (slotIndex >= kSlot1PLowerCentersX.size() || canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return {};
        }
        const float scale = canvasHeight / 240.0F;
        // WideSide = -1.0F (left-anchored directly beneath Mario Lives in Top-Left column).
        const float cx = is2PMode ? kSlot2PLowerCentersX[slotIndex] : kSlot1PLowerCentersX[slotIndex];
        const float cy = is2PMode ? kSlot2PLowerCenterY : kSlot1PLowerCenterY;
        const float anchorX = is2PMode ? kStarCoinAnchorX2P : kStarCoinAnchorX1P;
        const float ucx = kStarCoinTargetX + (cx - anchorX) * kStarCoinScale;
        const float ucy = kStarCoinTargetY + (cy - kStarCoinAnchorY) * kStarCoinScale;
        return {
            ucx * scale,
            ucy * scale,
            kSlotLowerDiameter * kStarCoinScale * scale,
        };
    }

    [[nodiscard]] static constexpr StarboardCtr::TitleOverlayRect ComputeReserveBoxRect(
        float canvasWidth, float canvasHeight) noexcept {
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return {};
        }
        const float scale = canvasHeight / 240.0F;
        const float boxSize = kReserveLowerSize * kReserveScale * scale;
        const float cx = canvasWidth * 0.5F;
        const float top = kReserveTargetY * scale;
        return {cx - boxSize * 0.5F, top, boxSize, boxSize};
    }

    [[nodiscard]] static constexpr Nsmb2WorldMapCardLayout ComputeWorldMapCardLayout(
        float canvasWidth, float canvasHeight) noexcept {
        Nsmb2WorldMapCardLayout out{};
        if (canvasWidth <= 0.0F || canvasHeight <= 0.0F) {
            return out;
        }
        const float s = canvasHeight / 720.0F;
        const float mapH = canvasHeight * kWorldMapHeightFrac;
        const float aspect = (kWorldMapSrcRight - kWorldMapSrcLeft) /
                             (kWorldMapSrcBottom - kWorldMapSrcTop);
        const float mapW = mapH * aspect;
        const float marginX = 36.0F * s;
        const float marginY = 30.0F * s;
        const float mapX = canvasWidth - marginX - mapW;
        const float mapY = canvasHeight - marginY - mapH;

        // 100% native CourseSelect_00 map widget: zero synthetic outer card or
        // red action bar! OuterCard mirrors MapScreenRect for touch hit-testing.
        out.OuterCard = {mapX, mapY, mapW, mapH};
        out.MapScreenRect = {mapX, mapY, mapW, mapH};
        out.ActionBar = {};
        return out;
    }

    // Determines active NSMBUD overlay mode strictly from live guest snapshot + probes.
    [[nodiscard]] static constexpr Nsmb2OverlayMode ClassifyMode(
        const StarboardCtr::TitleOverlayInput& input,
        const Nsmb2UiGuestSnapshot& snap,
        bool worldMapProbeSeen,
        bool courseActiveSeen,
        bool fullWorldMapOpen = false) noexcept {
        if ((input.Blocked && !input.SettingsMenuOpen) || input.UpperFadeAlpha >= 0.85F) {
            return Nsmb2OverlayMode::None;
        }

        if (snap.Valid) {
            // Opening cutscene / boot / course-in transitions: suppress any raw lower box!
            if (snap.Scene == Nsmb2SceneId::OpeningDemo ||
                snap.Scene == Nsmb2SceneId::Boot ||
                snap.Scene == Nsmb2SceneId::CourseIn ||
                snap.Scene == Nsmb2SceneId::Congratulation) {
                return Nsmb2OverlayMode::CutsceneClean;
            }

            // Pause card (World Map or In-Course) ONLY for vertical Pause menus:
            //   World Map: LayoutType 1 (3-btn Continue / Quick Save / Quit)
            //   Course:    LayoutType 2 (2-btn Continue / Return to Map) or 5 (1-btn Continue)
            // Yes/No confirmations (LayoutType 3), OK notices (4), and Saving spinners (6)
            // fall through cleanly to kNsmb2CenteredDialogLayout so prompts stay readable!
            if (IsPanelVisible(snap.CommonWindowState) && !snap.CommonWindowWaitSpinner &&
                snap.CommonWindowState != Nsmb2PanelLifecycle::SubState) {
                if (snap.Scene == Nsmb2SceneId::CourseSelect &&
                    snap.CommonWindowLayoutType == 1U) {
                    return Nsmb2OverlayMode::WorldMapPause;
                }
                if (snap.Scene == Nsmb2SceneId::Course &&
                    (snap.CommonWindowLayoutType == 2U || snap.CommonWindowLayoutType == 5U)) {
                    return Nsmb2OverlayMode::CoursePause;
                }
            }

            // Title Screen menus (100% bright undimmed 16:9 Title Screen!).
            // Hold back floating pills while WipeMgr::sTop / sBottom or upper fade
            // is transitioning to/from black so File Select / Title cards never
            // float brightly on a dark wipe, while suppressing legacy 4:3 boxes.
            if (snap.Scene == Nsmb2SceneId::TitleMenu) {
                if (snap.TopWipeActive || snap.BottomWipeActive ||
                    input.UpperFadeAlpha >= 0.15F) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                if (IsPanelVisible(snap.CommonWindowState)) {
                    return Nsmb2OverlayMode::None;
                }
                if (IsPanelVisible(snap.OptionState)) {
                    return Nsmb2OverlayMode::TitleOption;
                }
                if (snap.FileSelectState == Nsmb2PanelLifecycle::Opening ||
                    snap.FileSelectState == Nsmb2PanelLifecycle::Active ||
                    snap.FileSelectState == Nsmb2PanelLifecycle::Closing) {
                    return Nsmb2OverlayMode::TitleFileSelect;
                }
                if (IsPanelVisible(snap.MarioSelectState)) {
                    return Nsmb2OverlayMode::TitleMarioSelect;
                }
                if (snap.PlayerSelectState == Nsmb2PanelLifecycle::Active ||
                    snap.PlayerSelectState == Nsmb2PanelLifecycle::Closing) {
                    return Nsmb2OverlayMode::TitlePlayerSelect;
                }
                if (snap.PlayerSelectState == Nsmb2PanelLifecycle::Opening) {
                    // Hold back floating pills while Title Screen finishes
                    // fading in from black, while still suppressing the raw 4:3 card.
                    return Nsmb2OverlayMode::CutsceneClean;
                }
            }

            // World Map: native Full World Map view (Minus) or clean native World Map HUD!
            // Hold back during iris/circle/fade wipes AND while MapPauseMgr's
            // PauseTop_00 PAUSE banner is still fading out so the minimap and (-)
            // badge never pop brightly over a black wipe or fading PAUSE scrim.
            if (snap.Scene == Nsmb2SceneId::CourseSelect && !input.LowerScreenShown &&
                !input.HideHud && !IsPanelVisible(snap.CommonWindowState)) {
                if (snap.TopWipeActive || snap.BottomWipeActive ||
                    IsPanelVisible(snap.CoursePauseTopState) ||
                    input.UpperFadeAlpha >= 0.05F) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                return fullWorldMapOpen ? Nsmb2OverlayMode::WorldMapFullView
                                        : Nsmb2OverlayMode::WorldMapHud;
            }

            // In-Course HUD (Top-Left NSMBUD Star Coin slots + Reserve Item [ZL] + 2P Bubble).
            if (snap.Scene == Nsmb2SceneId::Course) {
                if (snap.TopWipeActive || IsPanelVisible(snap.CoursePauseTopState)) {
                    return Nsmb2OverlayMode::CutsceneClean;
                }
                if (input.LowerHudPresent && !input.LowerScreenShown && !input.HideHud &&
                    !input.DialogVisible && input.UpperFadeAlpha < 0.05F &&
                    (courseActiveSeen || snap.CourseStarCoinsValid)) {
                    return Nsmb2OverlayMode::CourseHud;
                }
            }
            return Nsmb2OverlayMode::None;
        }

        // Probe-only fallback when guest snapshot is unavailable (non-EUR regions).
        if (input.LowerHudPresent && !input.LowerScreenShown && !input.HideHud &&
            !input.DialogVisible && input.UpperFadeAlpha < 0.05F && courseActiveSeen) {
            return Nsmb2OverlayMode::CourseHud;
        }
        if (worldMapProbeSeen && !input.LowerHudPresent && !input.LowerScreenShown &&
            !input.HideHud && !input.DialogVisible && input.UpperFadeAlpha < 0.05F) {
            return fullWorldMapOpen ? Nsmb2OverlayMode::WorldMapFullView
                                    : Nsmb2OverlayMode::WorldMapHud;
        }
        return Nsmb2OverlayMode::None;
    }

    StarboardCtr::TitleOverlayInputResult HandleInput(
        const StarboardCtr::TitleOverlayInput& input,
        const Nsmb2UiGuestSnapshot& snap) noexcept;

    [[nodiscard]] bool Visible() const noexcept;

    [[nodiscard]] StarboardCtr::TitleOverlayLowerPicture LowerPictureMode() const noexcept {
        return (mMode == Nsmb2OverlayMode::WorldMapHud ||
                mMode == Nsmb2OverlayMode::WorldMapFullView)
            ? StarboardCtr::TitleOverlayLowerPicture::Fresh
            : StarboardCtr::TitleOverlayLowerPicture::AsShown;
    }

    void Draw(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void Shutdown() noexcept;

    // Inspection accessors for host unit tests.
    [[nodiscard]] Nsmb2OverlayMode Mode() const noexcept { return mMode; }
    [[nodiscard]] bool Is2PCourse() const noexcept { return mIs2PCourse; }
    [[nodiscard]] const std::array<bool, 3>& CollectedStarCoins() const noexcept { return mCollected; }
    [[nodiscard]] uint8_t FullWorldMapCursor() const noexcept { return mWorldMapCursor; }
    void SetLanguageOverrideForTest(std::string_view lang) noexcept { mLangOverride = lang; }
    void DisableAssetLoadForTest(bool disable) noexcept { mSkipAssetLoadForTest = disable; }

  private:
    void EnsureAssetsLoaded() noexcept;
    void DrawCourseHud(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawWorldMapHud(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawWorldMapFullView(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawTitlePlayerSelect(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawTitleMarioSelect(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawTitleFileSelect(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawTitleOption(StarboardCtr::TitleOverlayCanvas& canvas, double seconds) noexcept;
    void DrawPauseCard(StarboardCtr::TitleOverlayCanvas& canvas, double seconds, bool isWorldMap) noexcept;

    [[nodiscard]] bool IsWorldUnlocked(uint8_t worldId) const noexcept {
        if (worldId >= 9U) {
            return false;
        }
        if (mSnap.Valid && mSnap.CourseSelectValid) {
            return (mSnap.UnlockedWorldsMask & static_cast<uint16_t>(1U << worldId)) != 0U;
        }
        // Fallback when CourseSelect panes aren't readable: W1..current world unlocked.
        const uint8_t curW = (mSnap.Valid && mSnap.ActiveSaveSlot < 3U)
            ? mSnap.SaveSlots[mSnap.ActiveSaveSlot].World : 0U;
        return worldId <= curW || worldId == 0U;
    }

    void ClearHitBoxes() noexcept { mHitBoxCount = 0U; }
    void AddHitBox(const StarboardCtr::TitleOverlayRect& rect, uint16_t tx, uint16_t ty) noexcept {
        if (mHitBoxCount < mHitBoxes.size() && rect.Valid()) {
            mHitBoxes[mHitBoxCount++] = {rect, tx, ty};
        }
    }

    Nsmb2OverlayMode mMode = Nsmb2OverlayMode::None;
    Nsmb2OverlayMode mPrevMode = Nsmb2OverlayMode::None;
    bool mCutsceneHidesHud = false;
    bool mPrevHidHud = false;
    uint32_t mModeFrames = 0U;
    double mModeEnteredAt = 0.0;
    Nsmb2UiGuestSnapshot mSnap{};

    bool mIs2PCourse = false;
    std::array<bool, 3> mCollected = {false, false, false};
    bool mFullWorldMapOpen = false;
    uint8_t mWorldMapCursor = 0U;
    uint32_t mGlyphZl = StarboardCtr::TitleOverlayButton::ZL;
    uint32_t mGlyphZr = StarboardCtr::TitleOverlayButton::ZR;
    uint32_t mGlyphL = StarboardCtr::TitleOverlayButton::L;
    uint32_t mGlyphR = StarboardCtr::TitleOverlayButton::R;

    // Cached last canvas size & touch hitboxes for direct player-driven GuestTouch.
    float mLastCanvasW = 1280.0F;
    float mLastCanvasH = 720.0F;
    float mUpperFadeAlpha = 0.0F;
    std::array<Nsmb2TouchHitBox, 12> mHitBoxes{};
    size_t mHitBoxCount = 0U;

    // Decoded RomFS .bclim texture keys (0 = vector fallback).
    bool mAssetsLoaded = false;
    bool mSkipAssetLoadForTest = false;
    uint64_t mAssetGeneration = 0ULL;
    uint32_t mTexStarCoinSlot = 0U;
    uint32_t mTexBubbleIcon = 0U;
    uint32_t mTexMarioSide = 0U;
    uint32_t mTexLuigiSide = 0U;
    uint32_t mTexMarioHead = 0U;
    uint32_t mTexGoldStar = 0U;
    uint32_t mTexTotalCoin = 0U;
    uint32_t mTexBtnLeft = 0U;
    uint32_t mTexBtnCenter = 0U;
    uint32_t mTexWhiteBtnLeft = 0U;
    uint32_t mTexWhiteBtnCenter = 0U;
    uint32_t mTexCursorTop = 0U;
    uint32_t mTexCursorBot = 0U;
    uint32_t mTexWinCornerTop = 0U;
    uint32_t mTexWinCornerBot = 0U;
    uint32_t mTexItemWinTop = 0U;
    uint32_t mTexItemWinBot = 0U;
    std::array<uint32_t, 9> mTexWorldArt{};

    std::string_view mLangOverride{};
};

} // namespace StarboardTitle
