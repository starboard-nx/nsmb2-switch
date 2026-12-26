#pragma once

// ROMFS-driven sub-tile HD texture-pack registration for NSMB2's dynamically
// updated 1024x1024 ETC1A4 stage tileset atlas (Pa0..Pa3).
//
// At runtime, NSMB2 animates gold coins by copying 24x24 (3x3 8x8 ETC1A4 tile
// blocks) frames from /Unit/J_*.sarc -> BG_tex/coin.ctpk (32x512, fmt=13, 16
// frames stacked vertically at y = frame * 24) verbatim into Pa0 cell (15, 0)
// at pixel coordinates (360, 0) of the 1024x1024 dynamic VRAM atlas.
//
// This header reads BG_tex/coin.ctpk directly from the player's own mounted
// RomFS at boot (zero copyrighted bytes shipped) and hashes each 24x24 frame's
// raw 8x8 ETC1A4 blocks so Deko3D's sub-tile compositor blits matching 4x AI
// gold coin frames directly from the user's installed HD texture pack
// (legacy Azahar hash 89F2E13743A47619), falling back cleanly to xBRZ
// Freescale whenever no HD pack is installed or ready.

#include "fast/backends/gfx_deko3d_dirty_atlas_plan.h"
#include "starboard_title_hooks.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

namespace StarboardTitle {

inline constexpr uint32_t kNsmb2PaAtlasWidth = 1024U;
inline constexpr uint32_t kNsmb2PaAtlasHeight = 1024U;
inline constexpr uint8_t kNsmb2PaAtlasFormat = 13U; // PICA ETC1A4

inline constexpr uint16_t kNsmb2CoinCellX = 360U; // Pa0 cell (15, 0) -> 15 * 24
inline constexpr uint16_t kNsmb2CoinCellY = 0U;
inline constexpr uint16_t kNsmb2CoinCellW = 24U;
inline constexpr uint16_t kNsmb2CoinCellH = 24U;

inline constexpr uint32_t kNsmb2CoinStripWidth = 32U;
inline constexpr uint32_t kNsmb2CoinStripHeight = 512U;
inline constexpr uint8_t kNsmb2CoinStripFormat = 13U; // PICA ETC1A4
inline constexpr uint32_t kNsmb2CoinFrameCount = 16U;

// Azahar legacy texture-pack hash for NSMB2's 32x512 ETC1A4 BG_tex/coin.ctpk
// (matches NSMB2_HD_0.9.9/intro/tex1_32x512_89F2E13743A47619_13*.png).
inline constexpr uint64_t kNsmb2CoinPackSourceHash = 0x89F2E13743A47619ULL;

inline constexpr std::string_view kNsmb2CoinSarcEntryPath = "BG_tex/coin.ctpk";

// All shipped stage Pa0 unit archives share the exact same BG_tex/coin.ctpk
// strip at Pa0 cell (15, 0) = (360, 0). J_Kihon.sarc is tried first; the
// remaining J_* archives act as graceful fallbacks if J_Kihon.sarc is absent.
inline constexpr std::array<std::string_view, 6U> kNsmb2CoinUnitArchives = {
    "/Unit/J_Kihon.sarc",
    "/Unit/J_Chika.sarc",
    "/Unit/J_Gold.sarc",
    "/Unit/J_Setsugen.sarc",
    "/Unit/J_Suichu.sarc",
    "/Unit/J_Yougan.sarc",
};

namespace subtile_detail {

[[nodiscard]] inline uint16_t ReadLe16(std::span<const uint8_t> data, size_t off) noexcept {
    return static_cast<uint16_t>(data[off]) |
           static_cast<uint16_t>(static_cast<uint16_t>(data[off + 1U]) << 8U);
}

[[nodiscard]] inline uint16_t ReadBe16(std::span<const uint8_t> data, size_t off) noexcept {
    return static_cast<uint16_t>(static_cast<uint16_t>(data[off]) << 8U) |
           static_cast<uint16_t>(data[off + 1U]);
}

[[nodiscard]] inline uint32_t ReadLe32(std::span<const uint8_t> data, size_t off) noexcept {
    return static_cast<uint32_t>(data[off]) |
           (static_cast<uint32_t>(data[off + 1U]) << 8U) |
           (static_cast<uint32_t>(data[off + 2U]) << 16U) |
           (static_cast<uint32_t>(data[off + 3U]) << 24U);
}

[[nodiscard]] inline uint32_t ReadBe32(std::span<const uint8_t> data, size_t off) noexcept {
    return (static_cast<uint32_t>(data[off]) << 24U) |
           (static_cast<uint32_t>(data[off + 1U]) << 16U) |
           (static_cast<uint32_t>(data[off + 2U]) << 8U) |
           static_cast<uint32_t>(data[off + 3U]);
}

[[nodiscard]] constexpr uint32_t CalcSarcNameHash(std::string_view name, uint32_t multiplier) noexcept {
    uint32_t hash = 0U;
    for (const char ch : name) {
        hash = hash * multiplier + static_cast<uint8_t>(ch);
    }
    return hash;
}

} // namespace subtile_detail

// Parses a SARC archive's header + SFAT + SFNT prefix (at least dataOffset
// bytes) and returns the archive-relative offset and byte size of `targetName`.
[[nodiscard]] inline bool FindNsmb2SarcEntryBounds(std::span<const uint8_t> sarcPrefix,
                                                   uint64_t totalArchiveSize,
                                                   std::string_view targetName,
                                                   uint64_t& outOffset,
                                                   uint64_t& outSize) noexcept {
    outOffset = 0U;
    outSize = 0U;
    if (sarcPrefix.size() < 0x20U || totalArchiveSize < sarcPrefix.size() ||
        sarcPrefix[0] != 'S' || sarcPrefix[1] != 'A' || sarcPrefix[2] != 'R' || sarcPrefix[3] != 'C') {
        return false;
    }
    const uint16_t bom = subtile_detail::ReadLe16(sarcPrefix, 0x06U);
    const bool littleEndian = (bom == 0xFEFFU);
    if (!littleEndian && bom != 0xFFFEU) {
        return false;
    }
    const auto r16 = [&](size_t off) noexcept -> uint16_t {
        return littleEndian ? subtile_detail::ReadLe16(sarcPrefix, off) : subtile_detail::ReadBe16(sarcPrefix, off);
    };
    const auto r32 = [&](size_t off) noexcept -> uint32_t {
        return littleEndian ? subtile_detail::ReadLe32(sarcPrefix, off) : subtile_detail::ReadBe32(sarcPrefix, off);
    };

    const uint16_t headerSize = r16(0x04U);
    const uint32_t dataOffset = r32(0x0CU);
    if (headerSize < 0x14U || dataOffset < static_cast<uint32_t>(headerSize) + 0x14U ||
        dataOffset > sarcPrefix.size() || static_cast<uint64_t>(dataOffset) > totalArchiveSize) {
        return false;
    }

    const size_t sfatOff = static_cast<size_t>(headerSize);
    if (sfatOff + 0x0CU > sarcPrefix.size() ||
        sarcPrefix[sfatOff] != 'S' || sarcPrefix[sfatOff + 1U] != 'F' ||
        sarcPrefix[sfatOff + 2U] != 'A' || sarcPrefix[sfatOff + 3U] != 'T') {
        return false;
    }
    const uint16_t sfatHeaderSize = r16(sfatOff + 0x04U);
    const uint16_t nodeCount = r16(sfatOff + 0x06U);
    const uint32_t hashMultiplier = r32(sfatOff + 0x08U);
    if (sfatHeaderSize < 0x0CU) {
        return false;
    }
    const size_t nodesBase = sfatOff + static_cast<size_t>(sfatHeaderSize);
    const uint64_t nodesBytes = static_cast<uint64_t>(nodeCount) * 16ULL;
    if (nodesBase > sarcPrefix.size() || nodesBytes > sarcPrefix.size() - nodesBase) {
        return false;
    }
    const size_t sfntOff = nodesBase + static_cast<size_t>(nodesBytes);
    size_t sfntStringsBase = 0U;
    bool hasSfnt = false;
    if (sfntOff + 0x08U <= dataOffset &&
        sarcPrefix[sfntOff] == 'S' && sarcPrefix[sfntOff + 1U] == 'F' &&
        sarcPrefix[sfntOff + 2U] == 'N' && sarcPrefix[sfntOff + 3U] == 'T') {
        const uint16_t sfntHeaderSize = r16(sfntOff + 0x04U);
        if (sfntHeaderSize >= 0x08U && sfntOff + sfntHeaderSize <= dataOffset) {
            sfntStringsBase = sfntOff + static_cast<size_t>(sfntHeaderSize);
            hasSfnt = true;
        }
    }

    const uint32_t targetHash = subtile_detail::CalcSarcNameHash(targetName, hashMultiplier);
    for (uint16_t i = 0U; i < nodeCount; ++i) {
        const size_t noff = nodesBase + static_cast<size_t>(i) * 16U;
        const uint32_t nameHash = r32(noff + 0x00U);
        const uint32_t fileAttr = r32(noff + 0x04U);
        const uint32_t startRel = r32(noff + 0x08U);
        const uint32_t endRel = r32(noff + 0x0CU);
        if (startRel > endRel) {
            continue;
        }
        const uint64_t absStart = static_cast<uint64_t>(dataOffset) + startRel;
        const uint64_t absEnd = static_cast<uint64_t>(dataOffset) + endRel;
        if (absEnd > totalArchiveSize) {
            continue;
        }

        bool matched = false;
        if (hasSfnt && (fileAttr & 0x01000000U) != 0U) {
            const size_t nameRel = static_cast<size_t>(fileAttr & 0x00FFFFFFU) * 4U;
            if (nameRel < dataOffset - sfntStringsBase) {
                const size_t namePos = sfntStringsBase + nameRel;
                size_t nameEnd = namePos;
                while (nameEnd < dataOffset && sarcPrefix[nameEnd] != 0U) {
                    ++nameEnd;
                }
                if (nameEnd < dataOffset) {
                    const std::string_view entryName(
                        reinterpret_cast<const char*>(sarcPrefix.data() + namePos),
                        nameEnd - namePos);
                    matched = (entryName == targetName);
                }
            }
        } else if (nameHash == targetHash) {
            matched = true;
        }

        if (matched) {
            outOffset = absStart;
            outSize = absEnd - absStart;
            return true;
        }
    }
    return false;
}

// Validates a CTPK container and returns the raw base-level 32x512 ETC1A4
// tile-block payload (16384 bytes) for NSMB2's 16-frame gold coin strip.
[[nodiscard]] inline bool ParseNsmb2CoinCtpkRawBlocks(std::span<const uint8_t> ctpk,
                                                      std::span<const uint8_t>& outRawBlocks) noexcept {
    outRawBlocks = {};
    if (ctpk.size() < 0x40U ||
        ctpk[0] != 'C' || ctpk[1] != 'T' || ctpk[2] != 'P' || ctpk[3] != 'K') {
        return false;
    }
    const uint16_t texCount = subtile_detail::ReadLe16(ctpk, 0x06U);
    const uint32_t texSectionOffset = subtile_detail::ReadLe32(ctpk, 0x08U);
    if (texCount == 0U || texSectionOffset > ctpk.size()) {
        return false;
    }

    // CTPK texture entry 0 begins at 0x20 (0x20 bytes per entry).
    const uint32_t dataSize = subtile_detail::ReadLe32(ctpk, 0x24U);
    const uint32_t dataOffsetRel = subtile_detail::ReadLe32(ctpk, 0x28U);
    const uint32_t format = subtile_detail::ReadLe32(ctpk, 0x2CU);
    const uint16_t width = subtile_detail::ReadLe16(ctpk, 0x30U);
    const uint16_t height = subtile_detail::ReadLe16(ctpk, 0x32U);
    if (format != kNsmb2CoinStripFormat ||
        width != kNsmb2CoinStripWidth ||
        height != kNsmb2CoinStripHeight) {
        return false;
    }
    const size_t baseBytes = Fast::Deko3d::DirtyTileBaseLevelBytes(
        kNsmb2CoinStripFormat, kNsmb2CoinStripWidth, kNsmb2CoinStripHeight);
    if (baseBytes == 0U || dataSize < baseBytes) {
        return false;
    }
    const uint64_t payloadOffset = static_cast<uint64_t>(texSectionOffset) + dataOffsetRel;
    if (payloadOffset > ctpk.size() || baseBytes > ctpk.size() - static_cast<size_t>(payloadOffset)) {
        return false;
    }
    outRawBlocks = ctpk.subspan(static_cast<size_t>(payloadOffset), baseBytes);
    return true;
}

// Builds the 16 sub-tile HD pack compositing rules from a validated coin.ctpk.
[[nodiscard]] inline std::vector<Fast::Deko3d::DynamicAtlasSubTileReplacement>
BuildNsmb2CoinSubTileRulesFromCtpk(std::span<const uint8_t> ctpk) {
    std::span<const uint8_t> rawBlocks;
    if (!ParseNsmb2CoinCtpkRawBlocks(ctpk, rawBlocks)) {
        return {};
    }
    std::vector<Fast::Deko3d::DynamicAtlasSubTileReplacement> rules;
    rules.reserve(kNsmb2CoinFrameCount);
    for (uint32_t frame = 0U; frame < kNsmb2CoinFrameCount; ++frame) {
        const uint16_t frameSrcY = static_cast<uint16_t>(frame * kNsmb2CoinCellH);
        const uint64_t rawTileHash = Fast::Deko3d::HashSubTileRawBlocks(
            rawBlocks, kNsmb2CoinStripWidth, kNsmb2CoinStripHeight, kNsmb2CoinStripFormat,
            0U, frameSrcY, kNsmb2CoinCellW, kNsmb2CoinCellH);
        if (rawTileHash == 0U) {
            return {};
        }
        Fast::Deko3d::DynamicAtlasSubTileReplacement rule{};
        rule.AtlasWidth = kNsmb2PaAtlasWidth;
        rule.AtlasHeight = kNsmb2PaAtlasHeight;
        rule.AtlasFormat = kNsmb2PaAtlasFormat;
        rule.CellX = kNsmb2CoinCellX;
        rule.CellY = kNsmb2CoinCellY;
        rule.CellW = kNsmb2CoinCellW;
        rule.CellH = kNsmb2CoinCellH;
        rule.RawTileHash = rawTileHash;
        rule.PackSourceWidth = kNsmb2CoinStripWidth;
        rule.PackSourceHeight = kNsmb2CoinStripHeight;
        rule.PackSourceFormat = kNsmb2CoinStripFormat;
        rule.PackSourceHash = kNsmb2CoinPackSourceHash;
        rule.PackSrcX = 0U;
        rule.PackSrcY = frameSrcY;
        rule.PackSrcW = kNsmb2CoinCellW;
        rule.PackSrcH = kNsmb2CoinCellH;
        rules.push_back(rule);
    }
    return rules;
}

// Extracts BG_tex/coin.ctpk from an in-memory SARC buffer and builds all 16 rules.
[[nodiscard]] inline std::vector<Fast::Deko3d::DynamicAtlasSubTileReplacement>
BuildNsmb2CoinSubTileRulesFromSarc(std::span<const uint8_t> sarc) {
    uint64_t entryOff = 0U;
    uint64_t entrySize = 0U;
    if (!FindNsmb2SarcEntryBounds(sarc, sarc.size(), kNsmb2CoinSarcEntryPath, entryOff, entrySize)) {
        return {};
    }
    if (entryOff > sarc.size() || entrySize > sarc.size() - static_cast<size_t>(entryOff)) {
        return {};
    }
    return BuildNsmb2CoinSubTileRulesFromCtpk(
        sarc.subspan(static_cast<size_t>(entryOff), static_cast<size_t>(entrySize)));
}

// Reads only the SARC directory prefix (~1 KiB) and BG_tex/coin.ctpk (~16.5 KiB)
// from the player's mounted base RomFS, failing gracefully with 0 rules if absent
// or malformed.
[[nodiscard]] inline std::vector<Fast::Deko3d::DynamicAtlasSubTileReplacement>
BuildNsmb2CoinSubTileRulesFromRomFs(const StarboardCtr::TitleRomFsReader& reader) {
    if (reader.LocateFile == nullptr || reader.ReadRange == nullptr) {
        return {};
    }
    constexpr uint64_t kMaxSarcDirectoryBytes = 256ULL * 1024ULL;
    constexpr uint64_t kMaxCoinCtpkBytes = 256ULL * 1024ULL;

    for (const std::string_view archivePath : kNsmb2CoinUnitArchives) {
        uint64_t sarcOffset = 0U;
        uint64_t sarcSize = 0U;
        if (!reader.LocateFile(reader.Context, archivePath, &sarcOffset, &sarcSize) ||
            sarcSize < 0x20U) {
            continue;
        }
        std::array<uint8_t, 0x14U> hdr{};
        if (!reader.ReadRange(reader.Context, sarcOffset, hdr) ||
            hdr[0] != 'S' || hdr[1] != 'A' || hdr[2] != 'R' || hdr[3] != 'C') {
            continue;
        }
        const uint16_t bom = subtile_detail::ReadLe16(hdr, 0x06U);
        const bool littleEndian = (bom == 0xFEFFU);
        if (!littleEndian && bom != 0xFFFEU) {
            continue;
        }
        const uint32_t dataOffset =
            littleEndian ? subtile_detail::ReadLe32(hdr, 0x0CU) : subtile_detail::ReadBe32(hdr, 0x0CU);
        if (dataOffset < 0x20U || dataOffset > kMaxSarcDirectoryBytes ||
            static_cast<uint64_t>(dataOffset) > sarcSize) {
            continue;
        }
        std::vector<uint8_t> sarcPrefix(dataOffset);
        if (!reader.ReadRange(reader.Context, sarcOffset, sarcPrefix)) {
            continue;
        }
        uint64_t entryRelOff = 0U;
        uint64_t entrySize = 0U;
        if (!FindNsmb2SarcEntryBounds(sarcPrefix, sarcSize, kNsmb2CoinSarcEntryPath, entryRelOff, entrySize) ||
            entrySize < 0x40U || entrySize > kMaxCoinCtpkBytes ||
            entryRelOff > sarcSize || entrySize > sarcSize - entryRelOff) {
            continue;
        }
        std::vector<uint8_t> coinCtpk(static_cast<size_t>(entrySize));
        if (!reader.ReadRange(reader.Context, sarcOffset + entryRelOff, coinCtpk)) {
            continue;
        }
        auto rules = BuildNsmb2CoinSubTileRulesFromCtpk(coinCtpk);
        if (!rules.empty()) {
            return rules;
        }
    }
    return {};
}

} // namespace StarboardTitle
