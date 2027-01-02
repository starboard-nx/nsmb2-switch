#pragma once

// RAM-safe two-phase virtual RomFS boot preload + non-blocking background warm
// planner for New Super Mario Bros. 2.
//
// Two-phase zero-regression boot architecture:
//   Phase 1 (synchronous mount-time, overlapped on romFsSetupThread):
//     BuildNsmb2BootVirtualRomFsFiles caps mount-time payload reads at <= 4 MiB
//     across all Switch RAM tiers (Applet, Lean, Medium, Full): covering 100%
//     of boot-critical engine shaders/effects/fonts/BgmInfoData/Env/LUT,
//     localized /Message/ text, and Boot/Title/Wipe/FileSelect UI + Title logo
//     (~3.998 MiB EUR, ~3.5 MiB CJK), read sequentially in one ascending-offset
//     sweep while renderer, shaders, and audio init run in parallel.
//   Phase 2 (non-blocking background warm via PlanBootRomFsWarmRanges):
//     Pure metadata-only planning (zero payload reads on the boot critical path)
//     for Applet (16 MiB total -> +12 MiB async), Lean (32 MiB total -> +28 MiB
//     async), Medium (48 MiB total -> +44 MiB async), and Full (116 MiB total
//     -> +112 MiB async) Switch sessions. Emits Band 0 async head first
//     (BigRedSound.bcsar, Player/Item models, remaining Layouts, and all 182
//     Course definitions), followed by Band 1 (W1 Map/tilesets/backdrops and 10
//     hot boot/jingle streams) and Band 2 (all remaining World Maps, stage
//     objects, tilesets, enemies, Distant_View backdrops & Demo cutscenes, so
//     all 1,142 non-stream + hot-stream archives ~112.90 MiB reside in RAM with
//     zero gameplay microSD stalls while giant looping BGM .bcstm tracks stay
//     streamed). CtrRomFsWarmWorker streams these ranges in preemptible 128 KiB
//     chunks into the shared 192 MiB CtrRomFsBlockCache during Title/FileSelect.
//
// Budget tiers scale automatically with effective Switch heap capacity via
// Fast::Deko3d::MemoryPolicy::EffectiveRamBytes so constrained Album applet
// sessions (~380-440 MiB heap) and 1.5 GiB emulator heaps never OOM while full
// Title-Override sessions (~3.2 GiB heap) keep all 1,142 non-stream + hot-stream
// RomFS archives warm in RAM without blocking cold boot.
//
// Pre-override savestates remain 100% compatible via Starboard's base RomFS
// fallback (ResolveRestoredRomFsBinding), all tiers produce bit-identical
// virtual RomFS layouts/sizes (unmodified base payloads), and user mods in
// sdmc:/switch/nsmb2/mods always take higher priority than virtual files.

#include "fast/backends/gfx_deko3d_memory_policy.h"
#include "starboard_title_hooks.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace StarboardTitle {

// RAM thresholds mirroring Fast::Deko3d::MemoryPolicy tiers.
inline constexpr uint64_t kNsmb2PreloadAppletRamThresholdBytes = 768ULL << 20;
inline constexpr uint64_t kNsmb2PreloadMediumRamThresholdBytes = 1408ULL << 20;
inline constexpr uint64_t kNsmb2PreloadFullRamThresholdBytes =
    Fast::Deko3d::MemoryPolicy::kFullRamBytes;

// Per-tier RomFS RAM preload caps. CtrLayeredRomFs reads through
// CtrRomFsBlockCache during boot, so peak RAM before block-cache eviction can
// reach ~2x the preloaded byte count; every tier preserves generous headroom
// for Deko3D slabs, 4K HD texture packs, and guest FCRAM.
inline constexpr uint64_t kNsmb2RomFsPreloadBudgetAppletBytes = 16ULL * 1024ULL * 1024ULL;
inline constexpr uint64_t kNsmb2RomFsPreloadBudgetLeanBytes   = 32ULL * 1024ULL * 1024ULL;
inline constexpr uint64_t kNsmb2RomFsPreloadBudgetMediumBytes = 48ULL * 1024ULL * 1024ULL;
inline constexpr uint64_t kNsmb2RomFsPreloadBudgetFullBytes   = 116ULL * 1024ULL * 1024ULL;

// Synchronous mount-time preload cap (<= 4 MiB) so cold boot stays snappy
// across all Switch RAM tiers while remaining Applet (16 MiB) / Lean (32 MiB) /
// Medium (48 MiB) / Full (116 MiB) RomFS archives warm asynchronously via
// TitleHooks::PlanBootRomFsWarmRanges.
inline constexpr uint64_t kNsmb2RomFsSyncBootPreloadCapBytes  = 4ULL * 1024ULL * 1024ULL;

// Single-file safety caps (largest non-stream archive is BigRedSound.bcsar at
// 7.25 MiB; largest model/stream entry in the preload set is CS_W2.bcres at
// 1.96 MiB and STRM_BGM_TITLE.bcstm at 1.60 MiB).
inline constexpr uint64_t kNsmb2RomFsMaxFileBytes         = 4ULL * 1024ULL * 1024ULL;
inline constexpr uint64_t kNsmb2RomFsMaxSoundArchiveBytes = 12ULL * 1024ULL * 1024ULL;

[[nodiscard]] constexpr uint64_t SelectNsmb2RomFsPreloadBudgetBytes(
    uint64_t processTotalBytes, uint64_t heapCapacityBytes) noexcept {
    const uint64_t effective =
        Fast::Deko3d::MemoryPolicy::EffectiveRamBytes(processTotalBytes, heapCapacityBytes);
    if (effective >= kNsmb2PreloadFullRamThresholdBytes) {
        return kNsmb2RomFsPreloadBudgetFullBytes;
    }
    if (effective >= kNsmb2PreloadMediumRamThresholdBytes) {
        return kNsmb2RomFsPreloadBudgetMediumBytes;
    }
    if (effective != 0U && effective < kNsmb2PreloadAppletRamThresholdBytes) {
        return kNsmb2RomFsPreloadBudgetAppletBytes;
    }
    return kNsmb2RomFsPreloadBudgetLeanBytes;
}

[[nodiscard]] constexpr uint64_t SelectNsmb2SyncBootPreloadBudgetBytes(
    uint64_t processTotalBytes, uint64_t heapCapacityBytes) noexcept {
    const uint64_t total =
        SelectNsmb2RomFsPreloadBudgetBytes(processTotalBytes, heapCapacityBytes);
    return total < kNsmb2RomFsSyncBootPreloadCapBytes
               ? total
               : kNsmb2RomFsSyncBootPreloadCapBytes;
}

[[nodiscard]] inline uint64_t QueryNsmb2RomFsPreloadBudgetBytes() noexcept {
#if defined(__SWITCH__)
    return SelectNsmb2RomFsPreloadBudgetBytes(
        Fast::Deko3d::MemoryPolicy::QueryProcessTotalBytes(),
        Fast::Deko3d::MemoryPolicy::QueryHeapCapacityBytes());
#else
    return SelectNsmb2RomFsPreloadBudgetBytes(0U, 0U);
#endif
}

[[nodiscard]] inline uint64_t QueryNsmb2SyncBootPreloadBudgetBytes() noexcept {
#if defined(__SWITCH__)
    return SelectNsmb2SyncBootPreloadBudgetBytes(
        Fast::Deko3d::MemoryPolicy::QueryProcessTotalBytes(),
        Fast::Deko3d::MemoryPolicy::QueryHeapCapacityBytes());
#else
    return SelectNsmb2SyncBootPreloadBudgetBytes(0U, 0U);
#endif
}

// Band 0a (Phase 1 sync boot core, <= 4 MiB across Western & CJK ROMs):
// Boot-critical shaders, effects, fonts, route/demo tables, icons, and Env/LUT
// (~2.07 MiB EUR with /Sound/BgmInfoData/ directory sweep).
inline constexpr std::array<std::string_view, 31U> kNsmb2CoreRomFsPaths{{
    "Shader/CflShader.shbin",
    "Shader/custom_shader.shbin",
    "Shader/nwfont_RectDrawerShader.shbin",
    "Shader/nwfont_TextWriterShader.shbin",
    "Shader/nwgfx_DefaultShader.bcsdr",
    "Shader/nwlyt_ConstColorShader.shbin",
    "Shader/nwlyt_PaneShader.shbin",
    "Shader/primitive_renderer/primitive_renderer_ctr.bsm",
    "Effect/Common.param",
    "Effect/Common_Ctr.ptcl",
    "Font/MarioFont32.bcfnt",
    "Font/MarioFontCn32.bcfnt",
    "Font/MarioFontTw32.bcfnt",
    "Font/MarioFontKr32.bcfnt",
    "Font/MessageFont14.bcfnt",
    "Font/MessageFont20.bcfnt",
    "Font/MessageFontCn16.bcfnt",
    "Font/MessageFontTw16.bcfnt",
    "Font/MessageFontKr16.bcfnt",
    "Font/RP_PictureFont.bcfnt",
    "CourseSelect/routeInfo.sarc",
    "Demo/000data.sarc",
    "DefaultContents/Tga_L1.bctex",
    "DefaultContents/Tga_L2.bctex",
    "DefaultContents/Tga_L3.bctex",
    "Icon/cec_icon40x40.ctpk",
    "Icon/cec_icon48x48.ctpk",
    "Icon/ext_save.icn",
    "Model/Env/Fog.bcres",
    "Model/Env/Light.bcres",
    "Model/LUT/LUT.bcres",
}};

// Band 0a (Phase 1 sync boot UI & Title logo, immediately after /Message/):
// Completes the <= 4.00 MiB synchronous boot core (~3.998 MiB EUR, ~3.5 MiB CJK)
// so Title, Wipe, Title Logo (Standard + Gold/Special Edition), FileSelect (also
// patched in-place without extra I/O), and BgGrassland are RAM-resident on Frame 0.
inline constexpr std::array<std::string_view, 7U> kNsmb2BootUiRomFsPaths{{
    "Layout/TitleTop.arc",
    "Layout/WipeTop.arc",
    "Model/Map_obj/title_logo.bcres",
    "Model/Demo/title_logo_ge.bcres",
    "Model/Demo/title_logo_se.bcres",
    "Layout/FileSelect.arc",
    "Layout/BgGrassland.arc",
}};

// Band 0b (Head of Phase 2 async warm): Main sound bank (7.25 MiB) plus Player
// and Item models (~2.46 MiB), streamed immediately after mount in the background.
inline constexpr std::array<std::string_view, 14U> kNsmb2WarmCoreRomFsPaths{{
    "Sound/BigRedSound.bcsar",
    "Model/Player/Mario.bcres",
    "Model/Player/Luigi.bcres",
    "Model/Player/Mario_Big.bcres",
    "Model/Player/Luigi_Big.bcres",
    "Model/Player/Anim_Common.bcres",
    "Model/Player/Anim_Luigi.bcres",
    "Model/Item/I_kinoko.bcres",
    "Model/Item/I_fireflower.bcres",
    "Model/Item/I_goldflower.bcres",
    "Model/Item/I_leaf.bcres",
    "Model/Item/I_star.bcres",
    "Model/Item/I_bigKinoko.bcres",
    "Model/Item/I_goldkinoko.bcres",
}};

// Band 0b (Head of Phase 2 async warm): Remaining priority Menu / World Map /
// Course HUD layouts (remaining layouts follow via /Layout/ directory sweep).
inline constexpr std::array<std::string_view, 28U> kNsmb2HotLayoutRomFsPaths{{
    "Layout/NumberSelect.arc",
    "Layout/CommonWindowA.arc",
    "Layout/Option.arc",
    "Layout/CourseSelect.arc",
    "Layout/CourseSelectParts.arc",
    "Layout/MapSceneTop.arc",
    "Layout/MapCursorTop.arc",
    "Layout/PlaySceneTop.arc",
    "Layout/PlaySceneInfoMeter.arc",
    "Layout/PlaySceneInfoMeter_2P.arc",
    "Layout/PlaySceneMarioIcon.arc",
    "Layout/PlaySceneLuijiIcon.arc",
    "Layout/PlaySceneRadar.arc",
    "Layout/PauseTop.arc",
    "Layout/CourseInTop.arc",
    "Layout/CourseClearTop.arc",
    "Layout/StockIcon.arc",
    "Layout/StarCoin_00.arc",
    "Layout/StarCoin_01.arc",
    "Layout/TotalCoin.arc",
    "Layout/BubbleIcon.arc",
    "Layout/GameOverTop.arc",
    "Layout/ContinueWindowTop.arc",
    "Layout/SaveConfirmWindow.arc",
    "Layout/WaitParts.arc",
    "Layout/WaitPartsTop.arc",
    "Layout/PlayerSelect.arc",
    "Layout/MarioSelect.arc",
}};

// Band 1 (Stage 3a): Priority Title 3D, World 1 Map + shared map objects, core
// Pa0/W1 tilesets, and W1 + pipe sub-area Distant_View backdrops (directly
// targets real-Switch f=161, f=5505/f=7487, f=15627, f=18312 dv_Sora, and
// f=26686 dv_Chika stalls even on Lean/Medium RAM tiers).
inline constexpr std::array<std::string_view, 39U> kNsmb2HotGameplayRomFsPaths{{
    // Title & opening backdrop objects (Title logos are in kNsmb2BootUiRomFsPaths).
    "Model/Map_obj/coin_tower.bcres",
    "Model/Map_obj/Demo_obj_castle_terrace.bcres",
    "Model/Map_obj/Demo_obj_nohara_jimen.bcres",
    "Model/Map_obj/goal_set.bcres",
    // World 1 Map & shared course-select objects.
    "Model/CourseSelect/CS_W1.bcres",
    "Model/CourseSelect/cobCourse.bcres",
    "Model/CourseSelect/cobCastle.bcres",
    "Model/CourseSelect/cobTower.bcres",
    "Model/CourseSelect/cobPeachCastle.bcres",
    "Model/CourseSelect/cobDokan.bcres",
    "Model/CourseSelect/cobShadow.bcres",
    "Model/CourseSelect/cobStart.bcres",
    "Model/CourseSelect/cobKinokoRed.bcres",
    "Model/CourseSelect/cobKinoko1up.bcres",
    "Model/CourseSelect/cobKinokoSpecial.bcres",
    "Model/CourseSelect/cobKanban.bcres",
    "Model/CourseSelect/cobCloud.bcres",
    "Model/CourseSelect/cobBoard.bcres",
    "Model/CourseSelect/cobGhost.bcres",
    "Model/CourseSelect/cobCannon.bcres",
    "Model/CourseSelect/cobBlockGoldPata.bcres",
    "Model/CourseSelect/cobSurrender.bcres",
    // Universal Pa0 + World 1 / common Pa1 tileset archives.
    "Unit/J_Kihon.sarc",
    "Unit/J_Chika.sarc",
    "Unit/J_Gold.sarc",
    "Unit/J_Setsugen.sarc",
    "Unit/J_Suichu.sarc",
    "Unit/J_Yougan.sarc",
    "Unit/M_Nohara.sarc",
    "Unit/M_Chika.sarc",
    "Unit/M_Toride.sarc",
    "Unit/M_Shiro.sarc",
    // Title, World 1, and underground/sky pipe sub-area backdrops.
    "Model/Distant_View/dv_Nohara.bcres",
    "Model/Distant_View/dv_Chika.bcres",
    "Model/Distant_View/dv_Sora.bcres",
    "Model/Distant_View/dv_Nohara_Castle.bcres",
    "Model/Distant_View/dv_Toride.bcres",
    "Model/Distant_View/dv_Shiro.bcres",
    "Model/Distant_View/dv_Suichu.bcres",
}};

// Stage 3b: Core boot, Title, World 1 Map, and short gameplay jingle streams
// (~4.12 MiB total; giant 4-8 MiB looping BGM .bcstm tracks stay streamed via
// CtrRomFsWarmWorker + PlanPostReadPrefetch on the guest audio thread).
inline constexpr std::array<std::string_view, 10U> kNsmb2HotStreamRomFsPaths{{
    "Sound/stream/STRM_BGM_NULL.bcstm",
    "Sound/stream/STRM_BGM_TITLE.bcstm",
    "Sound/stream/STRM_BGM_SELECT_W1.bcstm",
    "Sound/stream/STRM_BGM_DOWN.bcstm",
    "Sound/stream/STRM_BGM_COURSE_CLEAR.bcstm",
    "Sound/stream/STRM_BGM_COURSE_CLEAR_BIG_MARIO.bcstm",
    "Sound/stream/STRM_BGM_COURSE_OUT_ALL_BUBBLE.bcstm",
    "Sound/stream/STRM_BGM_GAMEOVER.bcstm",
    "Sound/stream/STRM_BGM_STAR.bcstm",
    "Sound/stream/STRM_BGM_BIG_MARIO.bcstm",
}};

// Region-agnostic directory sweeps (CtrLayeredRomFs ListFiles prefixes paths with '/').
inline constexpr std::array<std::string_view, 10U> kNsmb2CoreDirPrefixes{{
    "/Shader/",
    "/Effect/",
    "/Font/",
    "/Sound/BgmInfoData/",
    "/CourseSelect/",
    "/Demo/",
    "/DefaultContents/",
    "/Icon/",
    "/Model/Env/",
    "/Model/LUT/",
}};

inline constexpr std::array<std::string_view, 2U> kNsmb2WarmCoreDirPrefixes{{
    "/Model/Player/",
    "/Model/Item/",
}};

inline constexpr std::array<std::string_view, 6U> kNsmb2GameplayDirPrefixes{{
    "/Model/CourseSelect/",
    "/Model/Map_obj/",
    "/Unit/",
    "/Model/Enemy/",
    "/Model/Distant_View/",
    "/Model/Demo/",
}};

namespace boot_romfs_detail {

[[nodiscard]] constexpr bool IsValidRomFsRelativePath(std::string_view path) noexcept {
    if (path.empty() || path.front() == '/' || path.back() == '/') {
        return false;
    }
    char prev = '\0';
    for (const char ch : path) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (u < 0x20U || u > 0x7EU || ch == '\\') {
            return false;
        }
        if (prev == '.' && ch == '.') {
            return false;
        }
        if (prev == '/' && ch == '/') {
            return false;
        }
        prev = ch;
    }
    return true;
}

[[nodiscard]] constexpr bool IsValidRomFsDirPrefix(std::string_view prefix) noexcept {
    if (prefix.size() < 3U || prefix.front() != '/' || prefix.back() != '/') {
        return false;
    }
    return IsValidRomFsRelativePath(prefix.substr(1U, prefix.size() - 2U));
}

template <size_t N>
[[nodiscard]] constexpr bool ValidatePathList(
    const std::array<std::string_view, N>& list) noexcept {
    for (size_t i = 0U; i < N; ++i) {
        if (!IsValidRomFsRelativePath(list[i])) {
            return false;
        }
        for (size_t j = i + 1U; j < N; ++j) {
            if (list[i] == list[j]) {
                return false;
            }
        }
    }
    return true;
}

template <size_t N1, size_t N2>
[[nodiscard]] constexpr bool ArePathListsDisjoint(
    const std::array<std::string_view, N1>& a,
    const std::array<std::string_view, N2>& b) noexcept {
    for (size_t i = 0U; i < N1; ++i) {
        for (size_t j = 0U; j < N2; ++j) {
            if (a[i] == b[j]) {
                return false;
            }
        }
    }
    return true;
}

template <size_t N>
[[nodiscard]] constexpr bool ValidateDirPrefixList(
    const std::array<std::string_view, N>& list) noexcept {
    for (size_t i = 0U; i < N; ++i) {
        if (!IsValidRomFsDirPrefix(list[i])) {
            return false;
        }
        for (size_t j = i + 1U; j < N; ++j) {
            if (list[i] == list[j]) {
                return false;
            }
        }
    }
    return true;
}

} // namespace boot_romfs_detail

static_assert(
    boot_romfs_detail::ValidatePathList(kNsmb2CoreRomFsPaths) &&
        boot_romfs_detail::ValidatePathList(kNsmb2BootUiRomFsPaths) &&
        boot_romfs_detail::ValidatePathList(kNsmb2WarmCoreRomFsPaths) &&
        boot_romfs_detail::ValidatePathList(kNsmb2HotLayoutRomFsPaths) &&
        boot_romfs_detail::ValidatePathList(kNsmb2HotGameplayRomFsPaths) &&
        boot_romfs_detail::ValidatePathList(kNsmb2HotStreamRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2CoreRomFsPaths, kNsmb2BootUiRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2CoreRomFsPaths, kNsmb2WarmCoreRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2CoreRomFsPaths, kNsmb2HotLayoutRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2CoreRomFsPaths, kNsmb2HotGameplayRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2CoreRomFsPaths, kNsmb2HotStreamRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2BootUiRomFsPaths, kNsmb2WarmCoreRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2BootUiRomFsPaths, kNsmb2HotLayoutRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2BootUiRomFsPaths, kNsmb2HotGameplayRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2BootUiRomFsPaths, kNsmb2HotStreamRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2WarmCoreRomFsPaths, kNsmb2HotLayoutRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2WarmCoreRomFsPaths, kNsmb2HotGameplayRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2WarmCoreRomFsPaths, kNsmb2HotStreamRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2HotLayoutRomFsPaths, kNsmb2HotGameplayRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2HotLayoutRomFsPaths, kNsmb2HotStreamRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2HotGameplayRomFsPaths, kNsmb2HotStreamRomFsPaths) &&
        boot_romfs_detail::ValidateDirPrefixList(kNsmb2CoreDirPrefixes) &&
        boot_romfs_detail::ValidateDirPrefixList(kNsmb2WarmCoreDirPrefixes) &&
        boot_romfs_detail::ValidateDirPrefixList(kNsmb2GameplayDirPrefixes) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2CoreDirPrefixes, kNsmb2WarmCoreDirPrefixes) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2CoreDirPrefixes, kNsmb2GameplayDirPrefixes) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2WarmCoreDirPrefixes, kNsmb2GameplayDirPrefixes),
    "NSMB2 boot RomFS preload path lists and prefixes must be valid ASCII and duplicate-free");

static_assert(
    kNsmb2RomFsMaxFileBytes <= kNsmb2RomFsMaxSoundArchiveBytes &&
        kNsmb2RomFsMaxSoundArchiveBytes <= kNsmb2RomFsPreloadBudgetAppletBytes &&
        kNsmb2RomFsSyncBootPreloadCapBytes <= kNsmb2RomFsPreloadBudgetAppletBytes &&
        kNsmb2RomFsPreloadBudgetAppletBytes <= kNsmb2RomFsPreloadBudgetLeanBytes &&
        kNsmb2RomFsPreloadBudgetLeanBytes <= kNsmb2RomFsPreloadBudgetMediumBytes &&
        kNsmb2RomFsPreloadBudgetMediumBytes <= kNsmb2RomFsPreloadBudgetFullBytes &&
        SelectNsmb2RomFsPreloadBudgetBytes(440ULL << 20, 380ULL << 20) ==
            kNsmb2RomFsPreloadBudgetAppletBytes &&
        SelectNsmb2RomFsPreloadBudgetBytes(1024ULL << 20, 1024ULL << 20) ==
            kNsmb2RomFsPreloadBudgetLeanBytes &&
        SelectNsmb2RomFsPreloadBudgetBytes(3285ULL << 20, 1536ULL << 20) ==
            kNsmb2RomFsPreloadBudgetMediumBytes &&
        SelectNsmb2RomFsPreloadBudgetBytes(3189ULL << 20, 3159ULL << 20) ==
            kNsmb2RomFsPreloadBudgetFullBytes &&
        SelectNsmb2RomFsPreloadBudgetBytes(0U, 0U) == kNsmb2RomFsPreloadBudgetLeanBytes &&
        SelectNsmb2SyncBootPreloadBudgetBytes(440ULL << 20, 380ULL << 20) ==
            kNsmb2RomFsSyncBootPreloadCapBytes &&
        SelectNsmb2SyncBootPreloadBudgetBytes(1024ULL << 20, 1024ULL << 20) ==
            kNsmb2RomFsSyncBootPreloadCapBytes &&
        SelectNsmb2SyncBootPreloadBudgetBytes(3285ULL << 20, 1536ULL << 20) ==
            kNsmb2RomFsSyncBootPreloadCapBytes &&
        SelectNsmb2SyncBootPreloadBudgetBytes(3189ULL << 20, 3159ULL << 20) ==
            kNsmb2RomFsSyncBootPreloadCapBytes &&
        SelectNsmb2SyncBootPreloadBudgetBytes(0U, 0U) == kNsmb2RomFsSyncBootPreloadCapBytes,
    "NSMB2 boot RomFS preload budgets must scale cleanly across Switch RAM tiers");

struct Nsmb2RomFsPreloadStats {
    size_t FilesLoaded = 0U;
    uint64_t BytesLoaded = 0U;
    uint64_t BudgetBytes = 0U;
    size_t FilesSkippedBudget = 0U;
    size_t FilesFailedRead = 0U;
};

struct Nsmb2RomFsWarmPlanStats {
    size_t HotRanges = 0U;
    uint64_t HotBytes = 0U;
    size_t Stage4Ranges = 0U;
    uint64_t Stage4Bytes = 0U;
    size_t TotalRanges = 0U;
    uint64_t TotalBytes = 0U;
    uint64_t AsyncBudgetBytes = 0U;
    uint64_t TotalBudgetBytes = 0U;
    uint64_t SyncBudgetBytes = 0U;
    size_t FilesSkippedBudget = 0U;
};

namespace boot_romfs_detail {

struct PlannedRomFsExtent {
    std::string Path;
    uint64_t Offset = 0U;
    uint64_t Size = 0U;
    uint8_t Band = 0U;
};

template <typename EmitFn>
inline void VisitNsmb2BootRomFsCatalog(
    const StarboardCtr::TitleRomFsReader& reader,
    std::unordered_set<std::string>& seen,
    uint64_t budgetBytes,
    uint64_t& plannedBytes,
    size_t& filesSkippedBudget,
    EmitFn&& onAccepted) {
    const auto enqueuePath = [&](std::string_view rawPath, uint64_t maxSingleBytes,
                                 uint8_t band) {
        while (!rawPath.empty() && rawPath.front() == '/') {
            rawPath.remove_prefix(1U);
        }
        if (rawPath.empty()) {
            return;
        }
        std::string key(rawPath);
        if (seen.find(key) != seen.end()) {
            return;
        }
        uint64_t absOffset = 0U;
        uint64_t fileSize = 0U;
        if (!reader.LocateFile(reader.Context, key, &absOffset, &fileSize)) {
            return;
        }
        if (fileSize == 0U || fileSize > maxSingleBytes) {
            return;
        }
        if (fileSize > budgetBytes || plannedBytes > budgetBytes - fileSize) {
            ++filesSkippedBudget;
            return;
        }
        seen.insert(key);
        plannedBytes += fileSize;
        onAccepted(PlannedRomFsExtent{std::move(key), absOffset, fileSize, band});
    };

    const auto enqueueDir = [&](std::string_view dirPrefix, uint64_t maxSingleBytes,
                                bool excludeSoundStreams, uint8_t band) {
        if (reader.ListFiles == nullptr) {
            return;
        }
        std::vector<std::string> listed;
        reader.ListFiles(reader.Context, dirPrefix, listed);
        std::sort(listed.begin(), listed.end());
        for (const std::string& path : listed) {
            if (excludeSoundStreams && path.find("/stream/") != std::string::npos) {
                continue;
            }
            enqueuePath(path, maxSingleBytes, band);
        }
    };

    // Band 0a (Phase 1 sync boot core, <= 4 MiB across Western & CJK ROMs):
    // Shaders, effects, fonts, BgmInfoData, route/demo tables, DefaultContents,
    // icons, Env/LUT, localized /Message/ text, and Boot/Title/Wipe/FileSelect UI.
    for (std::string_view path : kNsmb2CoreRomFsPaths) {
        enqueuePath(path, kNsmb2RomFsMaxFileBytes, 0U);
    }
    for (std::string_view prefix : kNsmb2CoreDirPrefixes) {
        enqueueDir(prefix, kNsmb2RomFsMaxFileBytes, false, 0U);
    }
    enqueueDir("/Message/", kNsmb2RomFsMaxFileBytes, false, 0U);
    for (std::string_view path : kNsmb2BootUiRomFsPaths) {
        enqueuePath(path, kNsmb2RomFsMaxFileBytes, 0U);
    }

    // Band 0b (Head of Phase 2 async warm): Main sound bank (7.25 MiB), Player/
    // Item models, remaining Layouts, and all 182 Course definitions.
    for (std::string_view path : kNsmb2WarmCoreRomFsPaths) {
        enqueuePath(path, kNsmb2RomFsMaxSoundArchiveBytes, 0U);
    }
    for (std::string_view prefix : kNsmb2WarmCoreDirPrefixes) {
        enqueueDir(prefix, kNsmb2RomFsMaxFileBytes, false, 0U);
    }
    // Catch any regional non-stream Sound/ archives (e.g. BigRedSound.bcsar)
    // while excluding the ~225 MiB Sound/stream/*.bcstm directory.
    enqueueDir("/Sound/", kNsmb2RomFsMaxSoundArchiveBytes, true, 0U);
    for (std::string_view path : kNsmb2HotLayoutRomFsPaths) {
        enqueuePath(path, kNsmb2RomFsMaxFileBytes, 0U);
    }
    enqueueDir("/Layout/", kNsmb2RomFsMaxFileBytes, false, 0U);
    enqueueDir("/Course/", kNsmb2RomFsMaxFileBytes, false, 0U);

    // Band 1 (Stage 3): Priority Title 3D, World 1 Map, core tilesets, pipe
    // backdrops & boot/jingle streams.
    for (std::string_view path : kNsmb2HotGameplayRomFsPaths) {
        enqueuePath(path, kNsmb2RomFsMaxFileBytes, 1U);
    }
    for (std::string_view path : kNsmb2HotStreamRomFsPaths) {
        enqueuePath(path, kNsmb2RomFsMaxFileBytes, 1U);
    }

    // Band 2 (Stage 4): Remaining World Maps, stage objects, tilesets, enemies,
    // Distant_View backdrops & Demo cutscenes.
    for (std::string_view prefix : kNsmb2GameplayDirPrefixes) {
        enqueueDir(prefix, kNsmb2RomFsMaxFileBytes, false, 2U);
    }
}

} // namespace boot_romfs_detail

inline Nsmb2RomFsPreloadStats BuildNsmb2BootVirtualRomFsFiles(
    const StarboardCtr::TitleRomFsReader& reader,
    std::vector<StarboardCtr::TitleVirtualRomFsFile>& outFiles,
    uint64_t budgetBytes = QueryNsmb2SyncBootPreloadBudgetBytes()) {
    Nsmb2RomFsPreloadStats stats{};
    stats.BudgetBytes = budgetBytes;
    if (reader.LocateFile == nullptr || reader.ReadRange == nullptr || budgetBytes == 0U) {
        return stats;
    }

    std::vector<boot_romfs_detail::PlannedRomFsExtent> pending;
    pending.reserve(kNsmb2CoreRomFsPaths.size() + kNsmb2BootUiRomFsPaths.size() +
                    kNsmb2WarmCoreRomFsPaths.size() + kNsmb2HotLayoutRomFsPaths.size() +
                    kNsmb2HotGameplayRomFsPaths.size() + kNsmb2HotStreamRomFsPaths.size() + 256U);
    std::unordered_set<std::string> seen;
    seen.reserve(1024U);
    uint64_t plannedBytes = 0U;

    boot_romfs_detail::VisitNsmb2BootRomFsCatalog(
        reader, seen, budgetBytes, plannedBytes, stats.FilesSkippedBudget,
        [&](boot_romfs_detail::PlannedRomFsExtent extent) {
            pending.push_back(std::move(extent));
        });

    // Sort by base RomFS byte offset so Switch microSD reads execute in a
    // forward sequential sweep with minimal seeks.
    std::sort(pending.begin(), pending.end(),
              [](const boot_romfs_detail::PlannedRomFsExtent& a,
                 const boot_romfs_detail::PlannedRomFsExtent& b) noexcept {
                  if (a.Offset != b.Offset) {
                      return a.Offset < b.Offset;
                  }
                  return a.Size < b.Size;
              });

    outFiles.reserve(outFiles.size() + pending.size());
    for (const auto& item : pending) {
        std::vector<uint8_t> bytes(static_cast<size_t>(item.Size));
        if (!reader.ReadRange(reader.Context, item.Offset, bytes)) {
            ++stats.FilesFailedRead;
            continue;
        }
        StarboardCtr::TitleVirtualRomFsFile vf{};
        vf.Path = item.Path;
        vf.VirtualSize = item.Size;
        vf.StaticData = std::move(bytes);
        outFiles.push_back(std::move(vf));
        ++stats.FilesLoaded;
        stats.BytesLoaded += item.Size;
    }

    return stats;
}

// Metadata-only planner for StarboardCtr::TitleHooks::PlanBootRomFsWarmRanges.
// Never invokes reader.ReadRange: collects priority-ordered remaining hot
// Stage 3 ranges (Band 0/1) followed by Stage 4 ranges (Band 2), each sorted
// by ascending base RomFS byte offset for minimal Switch microSD seeks and
// clean 64 KiB block coalescing in CtrRomFsWarmWorker.
//
// When invoked from CtrLayeredRomFs::BuildWithWarmPlan after BuildVirtualFiles,
// every synchronously preloaded file (<= 4 MiB) has already been promoted to
// ExtentSource::MemoryBuffer and is automatically omitted by reader.LocateFile,
// so syncSkipBudgetBytes defaults to 0 (preventing double-skip of post-sync
// hot gameplay assets). Standalone callers on an unfiltered RomFS reader may
// pass an explicit syncSkipBudgetBytes cap. Always sets *outSyncPrefixBytes = 0
// because Phase 1 (<= 4 MiB) already ran overlapped on romFsSetupThread.
inline Nsmb2RomFsWarmPlanStats PlanNsmb2BootRomFsWarmRanges(
    const StarboardCtr::TitleRomFsReader& reader,
    std::vector<StarboardCtr::TitleRomFsWarmRange>& outRanges,
    uint64_t* outSyncPrefixBytes = nullptr,
    uint64_t totalBudgetBytes = QueryNsmb2RomFsPreloadBudgetBytes(),
    uint64_t syncBudgetBytes = QueryNsmb2SyncBootPreloadBudgetBytes(),
    uint64_t syncSkipBudgetBytes = 0U) {
    outRanges.clear();
    if (outSyncPrefixBytes != nullptr) {
        *outSyncPrefixBytes = 0U;
    }

    const uint64_t cappedSync =
        syncBudgetBytes < totalBudgetBytes ? syncBudgetBytes : totalBudgetBytes;
    const uint64_t asyncBudget = totalBudgetBytes - cappedSync;

    Nsmb2RomFsWarmPlanStats stats{};
    stats.TotalBudgetBytes = totalBudgetBytes;
    stats.SyncBudgetBytes = cappedSync;
    stats.AsyncBudgetBytes = asyncBudget;
    if (reader.LocateFile == nullptr || asyncBudget == 0U) {
        return stats;
    }

    std::unordered_set<std::string> seen;
    seen.reserve(1536U);

    if (syncSkipBudgetBytes > 0U) {
        const uint64_t effectiveSkip =
            syncSkipBudgetBytes < cappedSync ? syncSkipBudgetBytes : cappedSync;
        uint64_t skippedSyncBytes = 0U;
        size_t skippedSyncCountUnused = 0U;
        boot_romfs_detail::VisitNsmb2BootRomFsCatalog(
            reader, seen, effectiveSkip, skippedSyncBytes, skippedSyncCountUnused,
            [](boot_romfs_detail::PlannedRomFsExtent&&) noexcept {});
    }

    std::vector<boot_romfs_detail::PlannedRomFsExtent> asyncPending;
    asyncPending.reserve(512U);
    uint64_t asyncPlannedBytes = 0U;

    boot_romfs_detail::VisitNsmb2BootRomFsCatalog(
        reader, seen, asyncBudget, asyncPlannedBytes, stats.FilesSkippedBudget,
        [&](boot_romfs_detail::PlannedRomFsExtent extent) {
            if (extent.Band <= 1U) {
                ++stats.HotRanges;
                stats.HotBytes += extent.Size;
            } else {
                ++stats.Stage4Ranges;
                stats.Stage4Bytes += extent.Size;
            }
            asyncPending.push_back(std::move(extent));
        });

    std::sort(asyncPending.begin(), asyncPending.end(),
              [](const boot_romfs_detail::PlannedRomFsExtent& a,
                 const boot_romfs_detail::PlannedRomFsExtent& b) noexcept {
                  if (a.Band != b.Band) {
                      return a.Band < b.Band;
                  }
                  if (a.Offset != b.Offset) {
                      return a.Offset < b.Offset;
                  }
                  return a.Size < b.Size;
              });

    outRanges.reserve(asyncPending.size());
    for (const auto& item : asyncPending) {
        outRanges.push_back(StarboardCtr::TitleRomFsWarmRange{item.Offset, item.Size});
    }

    stats.TotalRanges = outRanges.size();
    stats.TotalBytes = stats.HotBytes + stats.Stage4Bytes;
    return stats;
}

} // namespace StarboardTitle
