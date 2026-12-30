#pragma once

// In-memory RomFS layout patcher for New Super Mario Bros. 2's Coin Rush
// top-screen layouts (Layout/SurechigaiTop.arc, Layout/PackSelectTop.arc,
// Layout/CoinRushMiiListTop.arc, and Layout/ShopTop.arc).
//
// Moves and scales top-screen information cards cleanly into non-overlapping
// regions on 16:9 (and 5:3) so NSMB2's real 3DS lower-screen buttons float
// seamlessly alongside them via transparent PICA LowerMenuLifts with ZERO
// covered text, ZERO opaque yellow cutout box, and 100% preserved .bclan
// animations across all 10 worldwide ROMs and all 11 languages.
//
// Verified .bclan animation safety for every patched pane:
//   - SrechigaiTop_00.bclyt:
//       N_MyInfo_00 (CLVC[16] alpha only) -> t=(-98, +26), s=(0.55, 0.55)
//       N_Msg_00    (CLVC[16] alpha only; child N_MsgWin_00 animates TY) -> t=(-98, -44), s=(0.60, 0.60)
//   - PackSelectTop_00.bclyt:
//       N_Scroll_00 (ZERO .bclan tracks; children N_Dummy1..4 animate scroll) -> t=(0, +2.5), s=(0.63, 0.63)
//                   (0.63 pushes off-screen N_Dummy3/4 carousel cards to X>=418.7 / X<=-18.7,
//                    completely outside 16:9 [-13.33..413.33] with zero edge sliver!)
//   - CoinRushMiiListMiiInfoTop_00.bclyt:
//       N_Open_00   (CLVC[16] alpha only; child N_Info_00 animates TY) -> t=(-99, 0), s=(0.55, 0.55)
//       N_Hatena_01 (ZERO .bclan tracks; children animate scale) -> t=(-99, 0), s=(0.60, 0.60)
//   - CoinRushMiiListMyInfoTop_00.bclyt:
//       N_Info_00   (InOut animates TY + CLVC[16] ONLY, NOT TX/SX/SY; groups
//                    N_MyInfo_00 + P_WinLine + N_TortalInfo + N_WinInfo cleanly
//                    inside X=[0.9..201.1]!) -> t=(-99, +24), s=(0.55, 0.55)
//   - CoinRushABtnTop_00.bclyt:
//       N_BtnIcon_00 (InOut/Decide animate SX/SY ONLY, NOT TX/TY) -> t=(-18, -100)
//                    (SX/SY untouched; spans X=[43..198], Y=[203..239] clearing
//                    P_DotLB_00 [26..42], right-half Mii grid [212..404], and
//                    bottom screen edge cleanly!)
//   - ShopTop_00.bclyt:
//       N_Scroll_00 (ZERO .bclan tracks) -> t=(0, +46), s=(0.48, 0.48)

#include "starboard_title_hooks.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace StarboardTitle {

inline constexpr std::string_view kNsmb2SurechigaiTopArcPath = "Layout/SurechigaiTop.arc";
inline constexpr std::string_view kNsmb2PackSelectTopArcPath = "Layout/PackSelectTop.arc";
inline constexpr std::string_view kNsmb2CoinRushMiiListTopArcPath = "Layout/CoinRushMiiListTop.arc";
inline constexpr std::string_view kNsmb2ShopTopArcPath = "Layout/ShopTop.arc";

struct Nsmb2CoinRushLayoutPatchResult {
    bool Rewritten = false;
    uint32_t PatchedPanes = 0U;
};

namespace coin_rush_layout_detail {

[[nodiscard]] inline uint32_t ReadLe32(std::span<const uint8_t> buf, size_t off) noexcept {
    return static_cast<uint32_t>(buf[off]) |
           (static_cast<uint32_t>(buf[off + 1U]) << 8U) |
           (static_cast<uint32_t>(buf[off + 2U]) << 16U) |
           (static_cast<uint32_t>(buf[off + 3U]) << 24U);
}

[[nodiscard]] inline float ReadLeF32(std::span<const uint8_t> buf, size_t off) noexcept {
    const uint32_t bits = ReadLe32(buf, off);
    float v = 0.0F;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

inline void WriteLeF32(std::span<uint8_t> buf, size_t off, float v) noexcept {
    uint32_t bits = 0U;
    std::memcpy(&bits, &v, sizeof(bits));
    buf[off + 0U] = static_cast<uint8_t>(bits & 0xFFU);
    buf[off + 1U] = static_cast<uint8_t>((bits >> 8U) & 0xFFU);
    buf[off + 2U] = static_cast<uint8_t>((bits >> 16U) & 0xFFU);
    buf[off + 3U] = static_cast<uint8_t>((bits >> 24U) & 0xFFU);
}

[[nodiscard]] inline bool NearF(float a, float b, float eps = 0.25F) noexcept {
    return std::fabs(a - b) <= eps;
}

[[nodiscard]] inline bool MatchUtf16LeAscii(std::span<const uint8_t> data, size_t off,
                                            std::string_view ascii) noexcept {
    if (off + (ascii.size() + 1U) * 2U > data.size()) {
        return false;
    }
    for (size_t i = 0U; i < ascii.size(); ++i) {
        if (data[off + i * 2U] != static_cast<uint8_t>(ascii[i]) ||
            data[off + i * 2U + 1U] != 0U) {
            return false;
        }
    }
    return data[off + ascii.size() * 2U] == 0U &&
           data[off + ascii.size() * 2U + 1U] == 0U;
}

struct PanePatchRule {
    std::string_view PaneName;
    float ExpectTx = 0.0F;
    float ExpectTy = 0.0F;
    float ExpectSx = 1.0F;
    float ExpectSy = 1.0F;
    float TargetTx = 0.0F;
    float TargetTy = 0.0F;
    float TargetSx = 1.0F;
    float TargetSy = 1.0F;
    bool PatchScale = true;
};

[[nodiscard]] inline uint32_t PatchPan1RulesInPlace(
    std::span<uint8_t> clyt,
    std::span<const PanePatchRule> rules) noexcept {
    if (clyt.size() < 0x18U ||
        clyt[0] != 'C' || clyt[1] != 'L' || clyt[2] != 'Y' || clyt[3] != 'T' ||
        clyt[4] != 0xFFU || clyt[5] != 0xFEU) {
        return 0U;
    }
    const size_t headerSize =
        static_cast<size_t>(clyt[6]) | (static_cast<size_t>(clyt[7]) << 8U);
    if (headerSize < 0x14U || headerSize >= clyt.size()) {
        return 0U;
    }
    uint32_t patched = 0U;
    size_t pos = headerSize;
    while (pos + 8U <= clyt.size()) {
        const uint32_t secSize = ReadLe32(clyt, pos + 4U);
        if (secSize < 8U || pos + secSize > clyt.size()) {
            break;
        }
        if (clyt[pos + 0U] == 'p' && clyt[pos + 1U] == 'a' &&
            clyt[pos + 2U] == 'n' && clyt[pos + 3U] == '1' &&
            secSize >= 0x4CU) {
            char nameBuf[17]{};
            std::memcpy(nameBuf, clyt.data() + pos + 0x0CU, 16U);
            const std::string_view paneName(nameBuf);
            for (const auto& rule : rules) {
                if (paneName != rule.PaneName) {
                    continue;
                }
                const float tx = ReadLeF32(clyt, pos + 0x24U);
                const float ty = ReadLeF32(clyt, pos + 0x28U);
                const float sx = ReadLeF32(clyt, pos + 0x3CU);
                const float sy = ReadLeF32(clyt, pos + 0x40U);
                if (NearF(tx, rule.ExpectTx, 1.5F) &&
                    NearF(ty, rule.ExpectTy, 1.5F) &&
                    NearF(sx, rule.ExpectSx, 0.05F) &&
                    NearF(sy, rule.ExpectSy, 0.05F)) {
                    WriteLeF32(clyt, pos + 0x24U, rule.TargetTx);
                    WriteLeF32(clyt, pos + 0x28U, rule.TargetTy);
                    if (rule.PatchScale) {
                        WriteLeF32(clyt, pos + 0x3CU, rule.TargetSx);
                        WriteLeF32(clyt, pos + 0x40U, rule.TargetSy);
                    }
                    ++patched;
                }
                break;
            }
        }
        pos += secSize;
    }
    return patched;
}

struct FilePatchTarget {
    std::string_view BclytName;
    std::span<const PanePatchRule> Rules;
};

inline constexpr std::array<PanePatchRule, 2> kSurechigaiTopRules = {{
    {"N_MyInfo_00", 0.0F, 25.0F, 1.0F, 1.0F, -98.0F, 26.0F, 0.55F, 0.55F, true},
    {"N_Msg_00", 0.0F, -59.0F, 1.0F, 1.0F, -98.0F, -44.0F, 0.60F, 0.60F, true},
}};

inline constexpr std::array<PanePatchRule, 1> kPackSelectTopRules = {{
    {"N_Scroll_00", 0.0F, -52.0F, 1.0F, 1.0F, 0.0F, 2.5F, 0.63F, 0.63F, true},
}};

inline constexpr std::array<PanePatchRule, 2> kMiiInfoTopRules = {{
    {"N_Open_00", 0.0F, 0.0F, 1.0F, 1.0F, -99.0F, 0.0F, 0.55F, 0.55F, true},
    {"N_Hatena_01", 0.0F, 0.0F, 1.0F, 1.0F, -99.0F, 0.0F, 0.60F, 0.60F, true},
}};

inline constexpr std::array<PanePatchRule, 1> kMyInfoTopRules = {{
    // Patch N_Info_00 TX/SX/SY (keep resting TY=+24 for InOut.bclan TY track)
    // so N_MyInfo_00 + divider line + N_TortalInfo_00 + N_WinInfo_00 all stay
    // inside the left half clear of the lifted right-half Mii grid!
    {"N_Info_00", 0.0F, 24.0F, 1.0F, 1.0F, -99.0F, 24.0F, 0.55F, 0.55F, true},
}};

inline constexpr std::array<PanePatchRule, 1> kABtnTopRules = {{
    // Patch TX/TY only: CoinRushABtnTop_00_InOut/Decide .bclan animate SX/SY!
    // (-18, -100) places [Challenge! >] (A) at X=[43..198], Y=[203..239],
    // clearing P_DotLB_00 (X<=42), the lifted Mii grid (X>=212), and y=240.
    {"N_BtnIcon_00", 0.0F, -103.0F, 1.0F, 1.0F, -18.0F, -100.0F, 1.0F, 1.0F, false},
}};

inline constexpr std::array<PanePatchRule, 1> kShopTopRules = {{
    {"N_Scroll_00", 0.0F, 4.0F, 1.0F, 1.0F, 0.0F, 46.0F, 0.48F, 0.48F, true},
}};

[[nodiscard]] inline Nsmb2CoinRushLayoutPatchResult RewriteDarcFilesInPlace(
    std::span<uint8_t> darc,
    std::span<const FilePatchTarget> targets) noexcept {
    Nsmb2CoinRushLayoutPatchResult result{};
    if (darc.size() < 0x28U ||
        darc[0] != 'd' || darc[1] != 'a' || darc[2] != 'r' || darc[3] != 'c' ||
        darc[4] != 0xFFU || darc[5] != 0xFEU) {
        return result;
    }
    const size_t tableOff = ReadLe32(darc, 0x10U);
    const size_t tableLen = ReadLe32(darc, 0x14U);
    if (tableOff < 0x1CU || tableLen < 12U || tableOff + tableLen > darc.size()) {
        return result;
    }
    const size_t entryCount = ReadLe32(darc, tableOff + 8U);
    if (entryCount == 0U || entryCount > 512U || entryCount * 12U > tableLen) {
        return result;
    }
    const size_t strBase = tableOff + entryCount * 12U;
    for (size_t i = 0U; i < entryCount; ++i) {
        const size_t ent = tableOff + i * 12U;
        const uint32_t nameField = ReadLe32(darc, ent + 0U);
        if ((nameField & 0x01000000U) != 0U) {
            continue;
        }
        const size_t nameOff = strBase + static_cast<size_t>(nameField & 0x00FFFFFFU);
        for (const auto& target : targets) {
            if (!MatchUtf16LeAscii(darc, nameOff, target.BclytName)) {
                continue;
            }
            const size_t dataOff = ReadLe32(darc, ent + 4U);
            const size_t dataSize = ReadLe32(darc, ent + 8U);
            if (dataOff < darc.size() && dataSize <= darc.size() - dataOff) {
                const uint32_t patched =
                    PatchPan1RulesInPlace(darc.subspan(dataOff, dataSize), target.Rules);
                if (patched > 0U) {
                    result.Rewritten = true;
                    result.PatchedPanes += patched;
                }
            }
            break;
        }
    }
    return result;
}

} // namespace coin_rush_layout_detail

[[nodiscard]] inline Nsmb2CoinRushLayoutPatchResult RewriteNsmb2CoinRushArc(
    std::string_view arcPath,
    std::span<uint8_t> darc) noexcept {
    using namespace coin_rush_layout_detail;
    if (arcPath == kNsmb2SurechigaiTopArcPath) {
        const std::array<FilePatchTarget, 1> targets = {{
            {"SrechigaiTop_00.bclyt", kSurechigaiTopRules},
        }};
        return RewriteDarcFilesInPlace(darc, targets);
    }
    if (arcPath == kNsmb2PackSelectTopArcPath) {
        const std::array<FilePatchTarget, 1> targets = {{
            {"PackSelectTop_00.bclyt", kPackSelectTopRules},
        }};
        return RewriteDarcFilesInPlace(darc, targets);
    }
    if (arcPath == kNsmb2CoinRushMiiListTopArcPath) {
        const std::array<FilePatchTarget, 3> targets = {{
            {"CoinRushMiiListMiiInfoTop_00.bclyt", kMiiInfoTopRules},
            {"CoinRushMiiListMyInfoTop_00.bclyt", kMyInfoTopRules},
            {"CoinRushABtnTop_00.bclyt", kABtnTopRules},
        }};
        return RewriteDarcFilesInPlace(darc, targets);
    }
    if (arcPath == kNsmb2ShopTopArcPath) {
        const std::array<FilePatchTarget, 1> targets = {{
            {"ShopTop_00.bclyt", kShopTopRules},
        }};
        return RewriteDarcFilesInPlace(darc, targets);
    }
    return {};
}

// Applies all Coin Rush top-screen .bclyt layout overrides in-place to
// preloaded Layout/*.arc entries (or loads them from RomFS when not preloaded).
inline uint32_t ApplyNsmb2CoinRushLayoutOverrides(
    const StarboardCtr::TitleRomFsReader& reader,
    std::vector<StarboardCtr::TitleVirtualRomFsFile>& outFiles) {
    constexpr std::array<std::string_view, 4> kArcPaths = {{
        kNsmb2SurechigaiTopArcPath,
        kNsmb2PackSelectTopArcPath,
        kNsmb2CoinRushMiiListTopArcPath,
        kNsmb2ShopTopArcPath,
    }};
    constexpr uint64_t kMaxArcBytes = 2048ULL * 1024ULL;
    uint32_t totalPatched = 0U;

    for (std::string_view arcPath : kArcPaths) {
        bool handledPreloaded = false;
        for (auto& vf : outFiles) {
            if (vf.Path == arcPath && !vf.StaticData.empty()) {
                const auto res = RewriteNsmb2CoinRushArc(arcPath, vf.StaticData);
                totalPatched += res.PatchedPanes;
                handledPreloaded = true;
                break;
            }
        }
        if (handledPreloaded || reader.LocateFile == nullptr || reader.ReadRange == nullptr) {
            continue;
        }
        const std::string absPath = "/" + std::string(arcPath);
        uint64_t fileOff = 0U;
        uint64_t fileSize = 0U;
        if (!reader.LocateFile(reader.Context, absPath, &fileOff, &fileSize) ||
            fileSize < 0x40U || fileSize > kMaxArcBytes) {
            continue;
        }
        std::vector<uint8_t> data(static_cast<size_t>(fileSize));
        if (!reader.ReadRange(reader.Context, fileOff, data)) {
            continue;
        }
        const auto res = RewriteNsmb2CoinRushArc(arcPath, data);
        if (!res.Rewritten) {
            continue;
        }
        StarboardCtr::TitleVirtualRomFsFile vf{};
        vf.Path = std::string(arcPath);
        vf.VirtualSize = data.size();
        vf.StaticData = std::move(data);
        outFiles.push_back(std::move(vf));
        totalPatched += res.PatchedPanes;
    }
    return totalPatched;
}

} // namespace StarboardTitle
