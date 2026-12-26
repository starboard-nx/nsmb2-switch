#pragma once

// RAM-safe virtual RomFS boot preload for New Super Mario Bros. 2.
//
// Reads NSMB2's hot non-streaming RomFS archives (BigRedSound.bcsar, Shaders,
// Effects, Fonts, Messages, Courses, Layouts, Player/Item/WorldMap/Stage/Enemy/
// Distant_View/Demo models, Unit tilesets, and core boot/title/jingle streams)
// sequentially once at RomFS mount time (during the loading screen) into
// CtrLayeredRomFs static memory extents so Core-0 gameplay, World Map entry,
// course loads, and pipe sub-area transitions hit RAM with zero microSD stalls.
//
// Budget tiers scale automatically with effective Switch heap capacity via
// Fast::Deko3d::MemoryPolicy::EffectiveRamBytes so constrained Album applet
// sessions (~380-440 MiB heap) and 1.5 GiB emulator heaps never OOM while full
// Title-Override sessions (~3.2 GiB heap) keep all 1,132 non-stream RomFS
// archives + core boot/jingle streams resident in RAM from frame 0.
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

[[nodiscard]] inline uint64_t QueryNsmb2RomFsPreloadBudgetBytes() noexcept {
#if defined(__SWITCH__)
    return SelectNsmb2RomFsPreloadBudgetBytes(
        Fast::Deko3d::MemoryPolicy::QueryProcessTotalBytes(),
        Fast::Deko3d::MemoryPolicy::QueryHeapCapacityBytes());
#else
    return SelectNsmb2RomFsPreloadBudgetBytes(0U, 0U);
#endif
}

// Stage 1: Core engine, sound bank, shaders, effects, fonts, players & items
// (~11.78 MiB). Always fits even in constrained 16 MiB Applet Mode.
inline constexpr std::array<std::string_view, 39U> kNsmb2CoreRomFsPaths{{
    "Sound/BigRedSound.bcsar",
    "Effect/Common.param",
    "Effect/Common_Ctr.ptcl",
    "Font/MarioFont32.bcfnt",
    "Font/MessageFont14.bcfnt",
    "Font/MessageFont20.bcfnt",
    "Font/RP_PictureFont.bcfnt",
    "CourseSelect/routeInfo.sarc",
    "Demo/000data.sarc",
    "Shader/CflShader.shbin",
    "Shader/custom_shader.shbin",
    "Shader/nwfont_RectDrawerShader.shbin",
    "Shader/nwfont_TextWriterShader.shbin",
    "Shader/nwgfx_DefaultShader.bcsdr",
    "Shader/nwlyt_ConstColorShader.shbin",
    "Shader/nwlyt_PaneShader.shbin",
    "Shader/primitive_renderer/primitive_renderer_ctr.bsm",
    "Model/Env/Fog.bcres",
    "Model/Env/Light.bcres",
    "Model/LUT/LUT.bcres",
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
    "DefaultContents/Tga_L1.bctex",
    "DefaultContents/Tga_L2.bctex",
    "DefaultContents/Tga_L3.bctex",
    "Icon/cec_icon40x40.ctpk",
    "Icon/cec_icon48x48.ctpk",
    "Icon/ext_save.icn",
}};

// Stage 2: Priority Title / FileSelect / World Map / Course HUD layouts
// (~2.1 MiB; remaining layouts follow via /Layout/ directory sweep).
inline constexpr std::array<std::string_view, 32U> kNsmb2HotLayoutRomFsPaths{{
    "Layout/TitleTop.arc",
    "Layout/FileSelect.arc",
    "Layout/NumberSelect.arc",
    "Layout/CommonWindowA.arc",
    "Layout/Option.arc",
    "Layout/BgGrassland.arc",
    "Layout/WipeTop.arc",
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

// Stage 3a: Priority Title 3D, World 1 Map + shared map objects, core Pa0/W1
// tilesets, and W1 + pipe sub-area Distant_View backdrops (directly targets
// real-Switch f=161, f=5505/f=7487, f=15627, f=18312 dv_Sora, and f=26686
// dv_Chika stalls even on Lean/Medium RAM tiers).
inline constexpr std::array<std::string_view, 42U> kNsmb2HotGameplayRomFsPaths{{
    // Title & opening backdrop/logo objects (Standard + Gold/Special Edition).
    "Model/Map_obj/title_logo.bcres",
    "Model/Demo/title_logo_ge.bcres",
    "Model/Demo/title_logo_se.bcres",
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
inline constexpr std::array<std::string_view, 12U> kNsmb2CoreDirPrefixes{{
    "/Sound/BgmInfoData/",
    "/Shader/",
    "/Effect/",
    "/Font/",
    "/Model/Env/",
    "/Model/LUT/",
    "/Model/Player/",
    "/Model/Item/",
    "/CourseSelect/",
    "/Demo/",
    "/DefaultContents/",
    "/Icon/",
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
        boot_romfs_detail::ValidatePathList(kNsmb2HotLayoutRomFsPaths) &&
        boot_romfs_detail::ValidatePathList(kNsmb2HotGameplayRomFsPaths) &&
        boot_romfs_detail::ValidatePathList(kNsmb2HotStreamRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2CoreRomFsPaths, kNsmb2HotLayoutRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2CoreRomFsPaths, kNsmb2HotGameplayRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2CoreRomFsPaths, kNsmb2HotStreamRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2HotLayoutRomFsPaths, kNsmb2HotGameplayRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2HotLayoutRomFsPaths, kNsmb2HotStreamRomFsPaths) &&
        boot_romfs_detail::ArePathListsDisjoint(kNsmb2HotGameplayRomFsPaths, kNsmb2HotStreamRomFsPaths) &&
        boot_romfs_detail::ValidateDirPrefixList(kNsmb2CoreDirPrefixes) &&
        boot_romfs_detail::ValidateDirPrefixList(kNsmb2GameplayDirPrefixes),
    "NSMB2 boot RomFS preload path lists and prefixes must be valid ASCII and duplicate-free");

static_assert(
    kNsmb2RomFsMaxFileBytes <= kNsmb2RomFsMaxSoundArchiveBytes &&
        kNsmb2RomFsMaxSoundArchiveBytes <= kNsmb2RomFsPreloadBudgetAppletBytes &&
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
        SelectNsmb2RomFsPreloadBudgetBytes(0U, 0U) == kNsmb2RomFsPreloadBudgetLeanBytes,
    "NSMB2 boot RomFS preload budgets must scale cleanly across Switch RAM tiers");

struct Nsmb2RomFsPreloadStats {
    size_t FilesLoaded = 0U;
    uint64_t BytesLoaded = 0U;
    uint64_t BudgetBytes = 0U;
    size_t FilesSkippedBudget = 0U;
    size_t FilesFailedRead = 0U;
};

inline Nsmb2RomFsPreloadStats BuildNsmb2BootVirtualRomFsFiles(
    const StarboardCtr::TitleRomFsReader& reader,
    std::vector<StarboardCtr::TitleVirtualRomFsFile>& outFiles,
    uint64_t budgetBytes = QueryNsmb2RomFsPreloadBudgetBytes()) {
    Nsmb2RomFsPreloadStats stats{};
    stats.BudgetBytes = budgetBytes;
    if (reader.LocateFile == nullptr || reader.ReadRange == nullptr || budgetBytes == 0U) {
        return stats;
    }

    struct PendingRead {
        std::string Path;
        uint64_t Offset = 0U;
        uint64_t Size = 0U;
    };

    std::vector<PendingRead> pending;
    pending.reserve(kNsmb2CoreRomFsPaths.size() + kNsmb2HotLayoutRomFsPaths.size() +
                    kNsmb2HotGameplayRomFsPaths.size() + kNsmb2HotStreamRomFsPaths.size() + 256U);
    std::unordered_set<std::string> seen;
    uint64_t plannedBytes = 0U;

    const auto enqueuePath = [&](std::string_view rawPath, uint64_t maxSingleBytes) {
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
            ++stats.FilesSkippedBudget;
            return;
        }
        seen.insert(key);
        plannedBytes += fileSize;
        pending.push_back(PendingRead{std::move(key), absOffset, fileSize});
    };

    const auto enqueueDir = [&](std::string_view dirPrefix, uint64_t maxSingleBytes,
                                bool excludeSoundStreams) {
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
            enqueuePath(path, maxSingleBytes);
        }
    };

    // Stage 1: Core sound bank, shaders, effects, fonts, players & items.
    for (std::string_view path : kNsmb2CoreRomFsPaths) {
        enqueuePath(path, kNsmb2RomFsMaxSoundArchiveBytes);
    }
    for (std::string_view prefix : kNsmb2CoreDirPrefixes) {
        enqueueDir(prefix, kNsmb2RomFsMaxFileBytes, false);
    }
    // Catch any regional non-stream Sound/ archives (e.g. BigRedSound.bcsar)
    // while excluding the ~225 MiB Sound/stream/*.bcstm directory.
    enqueueDir("/Sound/", kNsmb2RomFsMaxSoundArchiveBytes, true);

    // Stage 2: Messages, all 182 Course definitions, priority HUD layouts, then remaining layouts.
    enqueueDir("/Message/", kNsmb2RomFsMaxFileBytes, false);
    enqueueDir("/Course/", kNsmb2RomFsMaxFileBytes, false);
    for (std::string_view path : kNsmb2HotLayoutRomFsPaths) {
        enqueuePath(path, kNsmb2RomFsMaxFileBytes);
    }
    enqueueDir("/Layout/", kNsmb2RomFsMaxFileBytes, false);

    // Stage 3: Priority Title 3D, World 1 Map, core tilesets, pipe backdrops & boot/jingle streams.
    for (std::string_view path : kNsmb2HotGameplayRomFsPaths) {
        enqueuePath(path, kNsmb2RomFsMaxFileBytes);
    }
    for (std::string_view path : kNsmb2HotStreamRomFsPaths) {
        enqueuePath(path, kNsmb2RomFsMaxFileBytes);
    }

    // Stage 4: Remaining World Maps, stage objects, tilesets, enemies, backdrops & cutscenes.
    for (std::string_view prefix : kNsmb2GameplayDirPrefixes) {
        enqueueDir(prefix, kNsmb2RomFsMaxFileBytes, false);
    }

    // Sort by base RomFS byte offset so Switch microSD reads execute in a
    // forward sequential sweep with minimal seeks.
    std::sort(pending.begin(), pending.end(),
              [](const PendingRead& a, const PendingRead& b) noexcept {
                  return a.Offset < b.Offset;
              });

    outFiles.reserve(outFiles.size() + pending.size());
    for (const PendingRead& item : pending) {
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

} // namespace StarboardTitle
