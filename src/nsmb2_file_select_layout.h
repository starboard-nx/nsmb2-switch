#pragma once

// In-memory RomFS layout patcher for New Super Mario Bros. 2's File Select
// (Layout/FileSelect.arc -> FileSelect_00.bclyt).
//
// 1. Lives digits (T_MarioNumber_00..04): in vanilla 3DS FileSelect_00.bclyt,
//    each save-file card's lives digits pane (38u MarioFont inside a 94x38 txt1
//    box) is authored at scale=(0.50, 0.50) and trans=(109, -5), rendering
//    noticeably shorter (~20 px at 720p) than WORLD name (~29 px) and Mario
//    head icon (~31 px). Scaling to scale=(0.56, 0.60) and trans=(113.5, -2.5)
//    keeps digits comfortably inside P_ButtonR (299.8 < 304.5).
// 2. Header bar contrast ("Choose a file.", Copy/Delete prompts): vanilla
//    P_BasePattern_01 starts with a bright grey top gradient [110, 110, 110]
//    behind T_Message_00/01's silver-grey bottom color [180, 180, 180], yielding
//    soft contrast compared to the darker footer bar behind Copy/Delete.
//    Deepening P_BasePattern_01's top vertex colors to sleek dark slate
//    [62, 70, 80], brightening T_Message_00/01's bottom color to [242, 242, 242],
//    and reinforcing T_MessageS_00's drop-shadow alpha (128 -> 208) delivers
//    crisp high-contrast legibility across all 10 worldwide ROMs and languages
//    with zero copyrighted bytes in git.

#include "starboard_title_hooks.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace StarboardTitle {

inline constexpr std::string_view kNsmb2FileSelectArcPath = "Layout/FileSelect.arc";

struct Nsmb2FileSelectLayoutPatchResult {
    bool Rewritten = false;
    uint32_t PatchedPanes = 0U;
};

namespace file_select_layout_detail {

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

[[nodiscard]] inline bool NearF(float a, float b, float eps = 0.05F) noexcept {
    return std::fabs(a - b) <= eps;
}

[[nodiscard]] inline bool IsTargetMarioNumberPane(std::string_view name) noexcept {
    return name == "T_MarioNumber_00" ||
           name == "T_MarioNumber_01" ||
           name == "T_MarioNumber_02" ||
           name == "T_MarioNumber_03" ||
           name == "T_MarioNumber_04";
}

[[nodiscard]] inline bool MatchRgba4(std::span<const uint8_t> buf, size_t off,
                                     uint8_t r, uint8_t g, uint8_t b, uint8_t a) noexcept {
    return buf[off + 0U] == r && buf[off + 1U] == g &&
           buf[off + 2U] == b && buf[off + 3U] == a;
}

inline void WriteRgba4(std::span<uint8_t> buf, size_t off,
                       uint8_t r, uint8_t g, uint8_t b, uint8_t a) noexcept {
    buf[off + 0U] = r;
    buf[off + 1U] = g;
    buf[off + 2U] = b;
    buf[off + 3U] = a;
}

[[nodiscard]] inline uint32_t PatchFileSelectBclytInPlace(std::span<uint8_t> clyt) noexcept {
    // CLYT header: magic "CLYT" (4), BOM 0xFEFF (2), headerSize (2), ver (4),
    // fileSize (4), sectionCount (2), pad (2) -> first section at headerSize (0x14).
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

    // Target proportions for T_MarioNumber_00..04 (larger than vanilla while
    // strictly inside each file slot card's P_ButtonR right boundary 304.5!):
    //   Vanilla:  trans=(109.0, -5.0), scale=(0.50, 0.50), size=(94.0, 38.0) -> 47.0x19.0u
    //   Polished: trans=(113.5, -2.5), scale=(0.56, 0.60) -> 52.64x22.8u
    //   Screen X = [247.18..299.82] (right of P_MarioIcon 246.78, inside P_ButtonR 304.5);
    //   Screen Y = [54.1..76.9] (centered cleanly with P_MarioIcon [52.3..77.7] inside [36..94]).
    constexpr float kTargetTransX = 113.5F;
    constexpr float kTargetTransY = -2.5F;
    constexpr float kTargetScaleX = 0.56F;
    constexpr float kTargetScaleY = 0.60F;

    uint32_t patched = 0U;
    size_t pos = headerSize;
    while (pos + 8U <= clyt.size()) {
        const uint32_t secSize = ReadLe32(clyt, pos + 4U);
        if (secSize < 8U || pos + secSize > clyt.size()) {
            break;
        }
        if (clyt[pos + 0U] == 't' && clyt[pos + 1U] == 'x' &&
            clyt[pos + 2U] == 't' && clyt[pos + 3U] == '1' &&
            secSize >= 0x4CU) {
            char nameBuf[17]{};
            std::memcpy(nameBuf, clyt.data() + pos + 0x0CU, 16U);
            const std::string_view paneName(nameBuf);
            if (IsTargetMarioNumberPane(paneName)) {
                const float tx = ReadLeF32(clyt, pos + 0x24U);
                const float ty = ReadLeF32(clyt, pos + 0x28U);
                const float sx = ReadLeF32(clyt, pos + 0x3CU);
                const float sy = ReadLeF32(clyt, pos + 0x40U);
                const float pw = ReadLeF32(clyt, pos + 0x44U);
                const float ph = ReadLeF32(clyt, pos + 0x48U);
                if (NearF(tx, 109.0F, 2.0F) && NearF(ty, -5.0F, 2.0F) &&
                    NearF(sx, 0.50F, 0.05F) && NearF(sy, 0.50F, 0.05F) &&
                    NearF(pw, 94.0F, 2.0F) && NearF(ph, 38.0F, 2.0F)) {
                    WriteLeF32(clyt, pos + 0x24U, kTargetTransX);
                    WriteLeF32(clyt, pos + 0x28U, kTargetTransY);
                    WriteLeF32(clyt, pos + 0x3CU, kTargetScaleX);
                    WriteLeF32(clyt, pos + 0x40U, kTargetScaleY);
                    ++patched;
                }
            } else if ((paneName == "T_Message_00" || paneName == "T_Message_01") &&
                       secSize >= 0x64U) {
                const float pw = ReadLeF32(clyt, pos + 0x44U);
                const float ph = ReadLeF32(clyt, pos + 0x48U);
                if (NearF(pw, 300.0F, 2.0F) && NearF(ph, 25.0F, 2.0F) &&
                    MatchRgba4(clyt, pos + 0x5CU, 255U, 255U, 255U, 255U) &&
                    MatchRgba4(clyt, pos + 0x60U, 180U, 180U, 180U, 255U)) {
                    WriteRgba4(clyt, pos + 0x60U, 242U, 242U, 242U, 255U);
                    ++patched;
                }
            } else if (paneName == "T_MessageS_00" && secSize >= 0x64U) {
                const float pw = ReadLeF32(clyt, pos + 0x44U);
                const float ph = ReadLeF32(clyt, pos + 0x48U);
                if (NearF(pw, 300.0F, 2.0F) && NearF(ph, 25.0F, 2.0F) &&
                    clyt[pos + 0x0AU] == 128U) {
                    clyt[pos + 0x0AU] = 208U;
                    ++patched;
                }
            }
        } else if (clyt[pos + 0U] == 'p' && clyt[pos + 1U] == 'i' &&
                   clyt[pos + 2U] == 'c' && clyt[pos + 3U] == '1' &&
                   secSize >= 0x5CU) {
            char nameBuf[17]{};
            std::memcpy(nameBuf, clyt.data() + pos + 0x0CU, 16U);
            const std::string_view paneName(nameBuf);
            if (paneName == "P_BasePattern_01") {
                const float pw = ReadLeF32(clyt, pos + 0x44U);
                const float ph = ReadLeF32(clyt, pos + 0x48U);
                if (NearF(pw, 320.0F, 2.0F) && NearF(ph, 34.0F, 2.0F) &&
                    MatchRgba4(clyt, pos + 0x4CU, 110U, 110U, 110U, 255U) &&
                    MatchRgba4(clyt, pos + 0x50U, 110U, 110U, 110U, 255U) &&
                    MatchRgba4(clyt, pos + 0x54U, 13U, 23U, 32U, 255U) &&
                    MatchRgba4(clyt, pos + 0x58U, 13U, 23U, 32U, 255U)) {
                    WriteRgba4(clyt, pos + 0x4CU, 62U, 70U, 80U, 255U);
                    WriteRgba4(clyt, pos + 0x50U, 62U, 70U, 80U, 255U);
                    ++patched;
                }
            }
        }
        pos += secSize;
    }
    return patched;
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

} // namespace file_select_layout_detail

// Scans a DARC archive (Layout/FileSelect.arc) in-place for FileSelect_00.bclyt
// and scales T_MarioNumber_00..04 cleanly to match WORLD / Mario icon height.
[[nodiscard]] inline Nsmb2FileSelectLayoutPatchResult RewriteNsmb2FileSelectArcLivesDigits(
    std::span<uint8_t> darc) noexcept {
    using namespace file_select_layout_detail;
    Nsmb2FileSelectLayoutPatchResult result{};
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
            continue; // directory entry
        }
        const size_t nameOff = strBase + static_cast<size_t>(nameField & 0x00FFFFFFU);
        if (!MatchUtf16LeAscii(darc, nameOff, "FileSelect_00.bclyt")) {
            continue;
        }
        const size_t dataOff = ReadLe32(darc, ent + 4U);
        const size_t dataSize = ReadLe32(darc, ent + 8U);
        if (dataOff >= darc.size() || dataSize > darc.size() - dataOff) {
            return result;
        }
        const uint32_t patched = PatchFileSelectBclytInPlace(darc.subspan(dataOff, dataSize));
        if (patched > 0U) {
            result.Rewritten = true;
            result.PatchedPanes = patched;
        }
        return result;
    }
    return result;
}

// Applies the File Select lives-digits layout patch in-place to preloaded
// Layout/FileSelect.arc (or loads it directly from RomFS if not yet preloaded).
inline uint32_t ApplyNsmb2FileSelectLayoutOverrides(
    const StarboardCtr::TitleRomFsReader& reader,
    std::vector<StarboardCtr::TitleVirtualRomFsFile>& outFiles) {
    for (auto& vf : outFiles) {
        if (vf.Path == kNsmb2FileSelectArcPath && !vf.StaticData.empty()) {
            const auto res = RewriteNsmb2FileSelectArcLivesDigits(vf.StaticData);
            return res.PatchedPanes;
        }
    }
    if (reader.LocateFile == nullptr || reader.ReadRange == nullptr) {
        return 0U;
    }
    constexpr uint64_t kMaxFileSelectArcBytes = 1024ULL * 1024ULL;
    const std::string absPath = "/" + std::string(kNsmb2FileSelectArcPath);
    uint64_t fileOff = 0U;
    uint64_t fileSize = 0U;
    if (!reader.LocateFile(reader.Context, absPath, &fileOff, &fileSize) ||
        fileSize < 0x40U || fileSize > kMaxFileSelectArcBytes) {
        return 0U;
    }
    std::vector<uint8_t> data(static_cast<size_t>(fileSize));
    if (!reader.ReadRange(reader.Context, fileOff, data)) {
        return 0U;
    }
    const auto res = RewriteNsmb2FileSelectArcLivesDigits(data);
    if (!res.Rewritten) {
        return 0U;
    }
    StarboardCtr::TitleVirtualRomFsFile vf{};
    vf.Path = std::string(kNsmb2FileSelectArcPath);
    vf.VirtualSize = data.size();
    vf.StaticData = std::move(data);
    outFiles.push_back(std::move(vf));
    return res.PatchedPanes;
}

} // namespace StarboardTitle
