#pragma once

// ROMFS-driven sub-tile HD texture-pack registration for NSMB2's dynamically
// updated 1024x1024 ETC1A4 stage tileset atlas (Pa0..Pa3).
//
// At runtime, NSMB2 composites up to four 512x512 tilesets into a 1024x1024
// ETC1A4 dynamic VRAM atlas:
//   - Pa0 (J_*.sarc):  origin (0,   0),   512x512 (core tiles + animated strips)
//   - Pa1 (M_*.sarc):  origin (512, 0),   512x512 (main stage terrain/stone/castle)
//   - Pa2 (S1_*.sarc): origin (0,   512), 512x512 (sub tileset 1, e.g. mushrooms)
//   - Pa3 (S2_*.sarc): origin (512, 512), 512x512 (sub tileset 2, details/extras)
//
// In addition, NSMB2 animates 24x24 (3x3 8x8 ETC1A4 tile blocks) cells inside
// Pa0 & Pa1 by copying frames from BG_tex/*.ctpk strips (coin, tsuta vines,
// block_hatena, block_renga, block_gold, coin_blue, coin_red, coin_tsuuka,
// Jumpblock, beltconveyor) directly into the 1024x1024 dynamic VRAM atlas.
//
// This header scans /Unit/*.sarc directly from the player's mounted RomFS at
// boot (zero copyrighted bytes shipped in git), hashes each static band and
// animated frame's raw 8x8 ETC1A4 blocks, and pairs them with the corresponding
// Azahar legacy pack hash so Deko3D's sub-tile compositor blits crisp 4x HD
// pack tiles onto all foreground terrain, bricks, stone walls, mushrooms,
// pipes, coins, and vines (falling back cleanly to xBRZ Freescale whenever a
// texture pack does not provide a sheet).

#include "fast/backends/gfx_deko3d_dirty_atlas_plan.h"
#include "starboard_title_hooks.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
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

// Fallback Pa0 unit archive list used when TitleRomFsReader::ListFiles is null.
inline constexpr std::array<std::string_view, 6U> kNsmb2CoinUnitArchives = {
    "/Unit/J_Kihon.sarc",
    "/Unit/J_Chika.sarc",
    "/Unit/J_Gold.sarc",
    "/Unit/J_Setsugen.sarc",
    "/Unit/J_Suichu.sarc",
    "/Unit/J_Yougan.sarc",
};

// Optional callback that computes the Azahar texture-pack lookup hash for a
// parsed BG_tex/*.ctpk base level (width x height, PICA format 13 = ETC1A4).
using Nsmb2CtpkPackHashFn = uint64_t (*)(uint16_t width, uint16_t height,
                                         uint8_t format,
                                         std::span<const uint8_t> rawBlocks,
                                         void* ctx) noexcept;

struct Nsmb2CtpkImageView {
    uint16_t Width = 0U;
    uint16_t Height = 0U;
    uint8_t Format = 0U;
    std::span<const uint8_t> RawBlocks{};
};

struct Nsmb2SarcEntryMeta {
    std::string Name;
    uint64_t Offset = 0U;
    uint64_t Size = 0U;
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

[[nodiscard]] inline uint64_t HashRawFnv1a64(std::span<const uint8_t> bytes) noexcept {
    uint64_t h = 14695981039346656037ULL;
    for (const uint8_t b : bytes) {
        h ^= static_cast<uint64_t>(b);
        h *= 1099511628211ULL;
    }
    return h == 0ULL ? 1ULL : h;
}

struct RectU16 {
    uint16_t X = 0U;
    uint16_t Y = 0U;
    uint16_t W = 0U;
    uint16_t H = 0U;
};

// Non-overlapping 8px-aligned static bands inside Pa0 (512x512, origin 0,0)
// that strictly avoid every animated 24x24 cell:
//   - Row 0 (y=0..24):    coin(360,0), coin_blue(384,0), coin_tsuuka(408,0), block_renga(480,0)
//   - Row 1 (y=24..48):   block_hatena(0,24), block_gold(312,24)
//   - Row 3 (y=72..96):   tsuta vines(240,72)
//   - Row 9 (y=216..240): coin_red(96,216), coin_red2(480,216)
//   - Row 10 (y=240..264): coin_blue2(0,240)
//   - Row 12 (y=288..312): animated stage cell at (384,288)
// Because none of these 15 bands overlap any animated tile, Pa0 static terrain
// matches immediately on FullRefresh AND incurs zero re-hashing on animated frames!
inline constexpr std::array<RectU16, 15U> kPa0StaticBands = {{
    {  0U,   0U, 360U,  24U},
    {432U,   0U,  48U,  24U},
    { 24U,  24U, 288U,  24U},
    {336U,  24U, 176U,  24U},
    {  0U,  48U, 512U,  24U},
    {  0U,  72U, 240U,  24U},
    {264U,  72U, 248U,  24U},
    {  0U,  96U, 512U, 120U},
    {  0U, 216U,  96U,  24U},
    {120U, 216U, 360U,  24U},
    { 24U, 240U, 488U,  24U},
    {  0U, 264U, 512U,  24U},
    {  0U, 288U, 384U,  24U},
    {408U, 288U, 104U,  24U},
    {  0U, 312U, 512U, 200U},
}};

// Non-overlapping 8px-aligned static bands inside animated Pa1 (512x512, origin
// 512,0; e.g. M_Toride/M_Nohara) that strictly avoid animated cells:
//   - Row 2 (y=48..72):  (360,48) 144x24 -> atlas (872,48)
//   - Row 3 (y=72..96):  (96,72)  144x24 -> atlas (608,72)
//   - Row 4 (y=96..120): Jumpblock (336,96) 24x24 -> atlas (848,96)
inline constexpr std::array<RectU16, 12U> kPa1AnimStaticBands = {{
    {  0U,   0U, 512U,  48U},
    {  0U,  48U, 360U,  24U},
    {  0U,  72U,  96U,  24U},
    {240U,  72U, 272U,  24U},
    {  0U,  96U, 336U,  24U},
    {360U,  96U, 152U,  24U},
    {  0U, 120U, 512U,  72U},
    {  0U, 192U, 512U,  64U},
    {  0U, 256U, 512U,  64U},
    {  0U, 320U, 512U,  64U},
    {  0U, 384U, 512U,  64U},
    {  0U, 448U, 512U,  64U},
}};

// Verified animated 24x24 tile strip placements inside NSMB2's 1024x1024 ETC1A4
// stage atlas (from EUR code.bin 0x402140..0x402438 & 0x402D24..0x402DB8).
struct AnimStripSpec {
    std::string_view EntryPath;
    uint16_t ExpectedWidth = 0U;
    uint16_t ExpectedHeight = 0U;
    uint16_t FrameW = 24U;
    uint16_t FrameH = 24U;
    uint16_t FrameCount = 0U;
    uint16_t DestCount = 1U;
    std::array<std::pair<uint16_t, uint16_t>, 2U> Dests{};
    // Optional fallback HD pack source + HSV recolor transform used ONLY when
    // no dedicated pack PNG exists for EntryPath (both coin_red.ctpk and
    // coin_blue.ctpk share 100.0% bit-exact 16,384/16,384 alpha geometry with
    // coin.ctpk across all 16 frames).
    uint64_t FallbackPackSourceHash = 0U;
    float FallbackHueShiftDeg = 0.0F;
    float FallbackSatScale = 1.0F;
    float FallbackValScale = 1.0F;
};

inline constexpr std::array<AnimStripSpec, 9U> kNsmb2AnimStripSpecs = {{
    {"BG_tex/coin.ctpk",         32U, 512U, 24U, 24U, 16U, 1U, {{{360U,   0U}, {  0U,   0U}}}, 0ULL, 0.0F, 1.0F, 1.0F},
    {"BG_tex/coin_blue.ctpk",    32U, 512U, 24U, 24U, 16U, 2U, {{{384U,   0U}, {  0U, 240U}}}, kNsmb2CoinPackSourceHash, +158.6F, 1.05F, 0.90F},
    {"BG_tex/coin_tsuuka.ctpk",  32U, 256U, 24U, 24U,  8U, 1U, {{{408U,   0U}, {  0U,   0U}}}, 0ULL, 0.0F, 1.0F, 1.0F},
    {"BG_tex/coin_red.ctpk",     32U, 512U, 24U, 24U, 16U, 2U, {{{ 96U, 216U}, {480U, 216U}}}, kNsmb2CoinPackSourceHash,  -52.0F, 0.85F, 1.00F},
    {"BG_tex/block_hatena.ctpk", 32U, 512U, 24U, 24U, 16U, 1U, {{{  0U,  24U}, {  0U,   0U}}}, 0ULL, 0.0F, 1.0F, 1.0F},
    {"BG_tex/block_renga.ctpk",  32U, 128U, 24U, 24U,  4U, 1U, {{{480U,   0U}, {  0U,   0U}}}, 0ULL, 0.0F, 1.0F, 1.0F},
    {"BG_tex/block_gold.ctpk",   32U, 128U, 24U, 24U,  4U, 1U, {{{312U,  24U}, {  0U,   0U}}}, 0ULL, 0.0F, 1.0F, 1.0F},
    {"BG_tex/tsuta.ctpk",        32U, 128U, 24U, 24U,  4U, 1U, {{{240U,  72U}, {  0U,   0U}}}, 0ULL, 0.0F, 1.0F, 1.0F},
    {"BG_tex/Jumpblock.ctpk",    32U, 256U, 24U, 24U,  8U, 1U, {{{848U,  96U}, {  0U,   0U}}}, 0ULL, 0.0F, 1.0F, 1.0F},
}};

[[nodiscard]] inline bool ResolvePaQuadrantOrigin(std::string_view unitFilename,
                                                  uint16_t& outQx,
                                                  uint16_t& outQy,
                                                  uint8_t& outQuadIndex) noexcept {
    // Strip optional directory prefix ("/Unit/" or "Unit/").
    const size_t slash = unitFilename.rfind('/');
    const std::string_view base =
        (slash != std::string_view::npos) ? unitFilename.substr(slash + 1U) : unitFilename;
    if (base.starts_with("J_")) {
        outQx = 0U;
        outQy = 0U;
        outQuadIndex = 0U;
        return true;
    }
    if (base.starts_with("M_")) {
        outQx = 512U;
        outQy = 0U;
        outQuadIndex = 1U;
        return true;
    }
    if (base.starts_with("S1_")) {
        outQx = 0U;
        outQy = 512U;
        outQuadIndex = 2U;
        return true;
    }
    if (base.starts_with("S2_")) {
        outQx = 512U;
        outQy = 512U;
        outQuadIndex = 3U;
        return true;
    }
    return false;
}

} // namespace subtile_detail

// Enumerates all named entries in a SARC directory prefix (at least dataOffset bytes).
[[nodiscard]] inline bool ListNsmb2SarcEntries(std::span<const uint8_t> sarcPrefix,
                                               uint64_t totalArchiveSize,
                                               std::vector<Nsmb2SarcEntryMeta>& outEntries) {
    outEntries.clear();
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
    if (!hasSfnt) {
        return false;
    }

    outEntries.reserve(nodeCount);
    for (uint16_t i = 0U; i < nodeCount; ++i) {
        const size_t noff = nodesBase + static_cast<size_t>(i) * 16U;
        const uint32_t fileAttr = r32(noff + 0x04U);
        const uint32_t startRel = r32(noff + 0x08U);
        const uint32_t endRel = r32(noff + 0x0CU);
        if (startRel > endRel || (fileAttr & 0x01000000U) == 0U) {
            continue;
        }
        const uint64_t absStart = static_cast<uint64_t>(dataOffset) + startRel;
        const uint64_t absEnd = static_cast<uint64_t>(dataOffset) + endRel;
        if (absEnd > totalArchiveSize) {
            continue;
        }
        const size_t nameRel = static_cast<size_t>(fileAttr & 0x00FFFFFFU) * 4U;
        if (nameRel >= dataOffset - sfntStringsBase) {
            continue;
        }
        const size_t namePos = sfntStringsBase + nameRel;
        size_t nameEnd = namePos;
        while (nameEnd < dataOffset && sarcPrefix[nameEnd] != 0U) {
            ++nameEnd;
        }
        if (nameEnd >= dataOffset) {
            continue;
        }
        outEntries.push_back({
            std::string(reinterpret_cast<const char*>(sarcPrefix.data() + namePos), nameEnd - namePos),
            absStart,
            absEnd - absStart,
        });
    }
    return !outEntries.empty();
}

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

// Generic CTPK header parser returning dimensions, format, and base-level raw blocks.
[[nodiscard]] inline bool ParseNsmb2CtpkImage(std::span<const uint8_t> ctpk,
                                              Nsmb2CtpkImageView& outView) noexcept {
    outView = {};
    if (ctpk.size() < 0x40U ||
        ctpk[0] != 'C' || ctpk[1] != 'T' || ctpk[2] != 'P' || ctpk[3] != 'K') {
        return false;
    }
    const uint16_t texCount = subtile_detail::ReadLe16(ctpk, 0x06U);
    const uint32_t texSectionOffset = subtile_detail::ReadLe32(ctpk, 0x08U);
    if (texCount == 0U || texSectionOffset > ctpk.size()) {
        return false;
    }
    const uint32_t dataSize = subtile_detail::ReadLe32(ctpk, 0x24U);
    const uint32_t dataOffsetRel = subtile_detail::ReadLe32(ctpk, 0x28U);
    const uint32_t format = subtile_detail::ReadLe32(ctpk, 0x2CU);
    const uint16_t width = subtile_detail::ReadLe16(ctpk, 0x30U);
    const uint16_t height = subtile_detail::ReadLe16(ctpk, 0x32U);
    if (format > 13U || width == 0U || height == 0U || (width % 8U) != 0U || (height % 8U) != 0U) {
        return false;
    }
    const size_t baseBytes = Fast::Deko3d::DirtyTileBaseLevelBytes(
        static_cast<uint8_t>(format), width, height);
    if (baseBytes == 0U || dataSize < baseBytes) {
        return false;
    }
    const uint64_t payloadOffset = static_cast<uint64_t>(texSectionOffset) + dataOffsetRel;
    if (payloadOffset > ctpk.size() || baseBytes > ctpk.size() - static_cast<size_t>(payloadOffset)) {
        return false;
    }
    outView.Width = width;
    outView.Height = height;
    outView.Format = static_cast<uint8_t>(format);
    outView.RawBlocks = ctpk.subspan(static_cast<size_t>(payloadOffset), baseBytes);
    return true;
}

// Validates a CTPK container and returns the raw base-level 32x512 ETC1A4
// tile-block payload (16384 bytes) for NSMB2's 16-frame gold coin strip.
[[nodiscard]] inline bool ParseNsmb2CoinCtpkRawBlocks(std::span<const uint8_t> ctpk,
                                                      std::span<const uint8_t>& outRawBlocks) noexcept {
    outRawBlocks = {};
    Nsmb2CtpkImageView view{};
    if (!ParseNsmb2CtpkImage(ctpk, view) ||
        view.Format != kNsmb2CoinStripFormat ||
        view.Width != kNsmb2CoinStripWidth ||
        view.Height != kNsmb2CoinStripHeight) {
        return false;
    }
    outRawBlocks = view.RawBlocks;
    return true;
}

// Builds the 16 sub-tile HD pack compositing rules from a validated coin.ctpk.
[[nodiscard]] inline std::vector<Fast::Deko3d::DynamicAtlasSubTileReplacement>
BuildNsmb2CoinSubTileRulesFromCtpk(std::span<const uint8_t> ctpk,
                                   uint64_t packSourceHash = kNsmb2CoinPackSourceHash) {
    std::span<const uint8_t> rawBlocks;
    if (!ParseNsmb2CoinCtpkRawBlocks(ctpk, rawBlocks) || packSourceHash == 0ULL) {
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
        rule.PackSourceHash = packSourceHash;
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

// Appends Pa0..Pa3 512x512 quadrant rules and animated sub-tile rules from a
// single in-memory /Unit/*.sarc archive. Deduplicates identical (cell, rawHash)
// entries across archives via `seenKeys` so repeated strips (like J_*/coin.ctpk)
// are registered cleanly once.
inline void AppendNsmb2UnitSarcSubTileRules(
    std::string_view unitArchivePath,
    std::span<const uint8_t> sarcBytes,
    Nsmb2CtpkPackHashFn packHashFn,
    void* packHashCtx,
    std::unordered_map<uint64_t, uint64_t>& packHashCache,
    std::unordered_set<uint64_t>& seenRuleKeys,
    std::vector<Fast::Deko3d::DynamicAtlasSubTileReplacement>& outRules) {
    uint16_t qx = 0U;
    uint16_t qy = 0U;
    uint8_t quadIdx = 0U;
    const bool hasQuad = subtile_detail::ResolvePaQuadrantOrigin(unitArchivePath, qx, qy, quadIdx);

    std::vector<Nsmb2SarcEntryMeta> entries;
    if (!ListNsmb2SarcEntries(sarcBytes, sarcBytes.size(), entries)) {
        return;
    }

    const auto computePackHash = [&](std::string_view entryName,
                                     const Nsmb2CtpkImageView& img) noexcept -> uint64_t {
        if (entryName == kNsmb2CoinSarcEntryPath && packHashFn == nullptr) {
            return kNsmb2CoinPackSourceHash;
        }
        const uint64_t cacheKey =
            subtile_detail::HashRawFnv1a64(img.RawBlocks) ^
            (static_cast<uint64_t>(img.Width) << 48U) ^
            (static_cast<uint64_t>(img.Height) << 32U) ^
            static_cast<uint64_t>(img.Format);
        if (const auto it = packHashCache.find(cacheKey); it != packHashCache.end()) {
            return it->second;
        }
        uint64_t h = 0ULL;
        if (packHashFn != nullptr) {
            h = packHashFn(img.Width, img.Height, img.Format, img.RawBlocks, packHashCtx);
        } else {
            h = (entryName == kNsmb2CoinSarcEntryPath) ? kNsmb2CoinPackSourceHash : cacheKey;
        }
        packHashCache.emplace(cacheKey, h);
        return h;
    };

    const auto emitRule = [&](const Fast::Deko3d::DynamicAtlasSubTileReplacement& rule) {
        if (rule.RawTileHash == 0ULL || rule.PackSourceHash == 0ULL) {
            return;
        }
        const uint64_t dedup =
            rule.RawTileHash ^
            (static_cast<uint64_t>(rule.CellX) << 48U) ^
            (static_cast<uint64_t>(rule.CellY) << 32U) ^
            (static_cast<uint64_t>(rule.CellW) << 16U) ^
            static_cast<uint64_t>(rule.CellH);
        if (seenRuleKeys.insert(dedup).second) {
            outRules.push_back(rule);
        }
    };

    // Determine whether this Pa1 (M_*) archive also carries animated tiles that
    // mutate cells inside the 512x512 sheet.
    bool hasPa1Anim = false;
    for (const auto& e : entries) {
        if (e.Name.starts_with("BG_tex/") && e.Name.ends_with(".ctpk") &&
            e.Offset <= sarcBytes.size() && e.Size <= sarcBytes.size() - static_cast<size_t>(e.Offset)) {
            Nsmb2CtpkImageView img{};
            if (ParseNsmb2CtpkImage(sarcBytes.subspan(static_cast<size_t>(e.Offset), static_cast<size_t>(e.Size)), img) &&
                img.Format == kNsmb2PaAtlasFormat &&
                !(img.Width == 512U && img.Height == 512U)) {
                if (quadIdx == 1U) {
                    hasPa1Anim = true;
                }
            }
        }
    }

    for (const auto& e : entries) {
        if (!e.Name.starts_with("BG_tex/") || !e.Name.ends_with(".ctpk") ||
            e.Offset > sarcBytes.size() || e.Size > sarcBytes.size() - static_cast<size_t>(e.Offset)) {
            continue;
        }
        Nsmb2CtpkImageView img{};
        if (!ParseNsmb2CtpkImage(sarcBytes.subspan(static_cast<size_t>(e.Offset), static_cast<size_t>(e.Size)), img) ||
            img.Format != kNsmb2PaAtlasFormat) {
            continue;
        }

        // 1. 512x512 Pa0..Pa3 stage tileset quadrant sheet!
        if (img.Width == 512U && img.Height == 512U && hasQuad) {
            const uint64_t packHash = computePackHash(e.Name, img);
            if (packHash == 0ULL) {
                continue;
            }
            if (quadIdx == 0U) {
                // Pa0 (J_*): emit 15 non-overlapping static bands avoiding all
                // animated 24x24 cells so Pa0 matches immediately even after
                // frame-0 coin/block/vine/castle updates and adds 0 per-frame hash cost.
                for (const auto& band : subtile_detail::kPa0StaticBands) {
                    const uint64_t rawHash = Fast::Deko3d::HashSubTileRawBlocks(
                        img.RawBlocks, 512U, 512U, kNsmb2PaAtlasFormat,
                        band.X, band.Y, band.W, band.H);
                    Fast::Deko3d::DynamicAtlasSubTileReplacement rule{};
                    rule.AtlasWidth = kNsmb2PaAtlasWidth;
                    rule.AtlasHeight = kNsmb2PaAtlasHeight;
                    rule.AtlasFormat = kNsmb2PaAtlasFormat;
                    rule.CellX = static_cast<uint16_t>(qx + band.X);
                    rule.CellY = static_cast<uint16_t>(qy + band.Y);
                    rule.CellW = band.W;
                    rule.CellH = band.H;
                    rule.RawTileHash = rawHash;
                    rule.PackSourceWidth = 512U;
                    rule.PackSourceHeight = 512U;
                    rule.PackSourceFormat = kNsmb2PaAtlasFormat;
                    rule.PackSourceHash = packHash;
                    rule.PackSrcX = band.X;
                    rule.PackSrcY = band.Y;
                    rule.PackSrcW = band.W;
                    rule.PackSrcH = band.H;
                    emitRule(rule);
                }
            } else if (quadIdx == 1U && hasPa1Anim) {
                // Pa1 (M_* with animated tiles like M_Toride/M_Nohara): emit 12
                // non-overlapping static bands avoiding animated conveyor/jump
                // cells so static castle/terrain rows match immediately with
                // zero per-frame hash/blit collision.
                for (const auto& band : subtile_detail::kPa1AnimStaticBands) {
                    const uint64_t rawHash = Fast::Deko3d::HashSubTileRawBlocks(
                        img.RawBlocks, 512U, 512U, kNsmb2PaAtlasFormat,
                        band.X, band.Y, band.W, band.H);
                    Fast::Deko3d::DynamicAtlasSubTileReplacement rule{};
                    rule.AtlasWidth = kNsmb2PaAtlasWidth;
                    rule.AtlasHeight = kNsmb2PaAtlasHeight;
                    rule.AtlasFormat = kNsmb2PaAtlasFormat;
                    rule.CellX = static_cast<uint16_t>(qx + band.X);
                    rule.CellY = static_cast<uint16_t>(qy + band.Y);
                    rule.CellW = band.W;
                    rule.CellH = band.H;
                    rule.RawTileHash = rawHash;
                    rule.PackSourceWidth = 512U;
                    rule.PackSourceHeight = 512U;
                    rule.PackSourceFormat = kNsmb2PaAtlasFormat;
                    rule.PackSourceHash = packHash;
                    rule.PackSrcX = band.X;
                    rule.PackSrcY = band.Y;
                    rule.PackSrcW = band.W;
                    rule.PackSrcH = band.H;
                    emitRule(rule);
                }
            } else {
                // Static Pa1 (M_Kinopio_Normal, etc.), Pa2 (S1_*), and Pa3 (S2_*):
                // 1 whole-quadrant 512x512 rule -> 1 single GPU blit per stage load!
                const uint64_t rawHash = Fast::Deko3d::HashSubTileRawBlocks(
                    img.RawBlocks, 512U, 512U, kNsmb2PaAtlasFormat,
                    0U, 0U, 512U, 512U);
                Fast::Deko3d::DynamicAtlasSubTileReplacement rule{};
                rule.AtlasWidth = kNsmb2PaAtlasWidth;
                rule.AtlasHeight = kNsmb2PaAtlasHeight;
                rule.AtlasFormat = kNsmb2PaAtlasFormat;
                rule.CellX = qx;
                rule.CellY = qy;
                rule.CellW = 512U;
                rule.CellH = 512U;
                rule.RawTileHash = rawHash;
                rule.PackSourceWidth = 512U;
                rule.PackSourceHeight = 512U;
                rule.PackSourceFormat = kNsmb2PaAtlasFormat;
                rule.PackSourceHash = packHash;
                rule.PackSrcX = 0U;
                rule.PackSrcY = 0U;
                rule.PackSrcW = 512U;
                rule.PackSrcH = 512U;
                emitRule(rule);
            }
            continue;
        }

        // 2. Animated 24x24 strips (coin, tsuta vines, block_hatena, block_renga,
        //    block_gold, coin_blue, coin_red, coin_tsuuka, Jumpblock).
        for (const auto& spec : subtile_detail::kNsmb2AnimStripSpecs) {
            if (e.Name != spec.EntryPath ||
                img.Width != spec.ExpectedWidth || img.Height != spec.ExpectedHeight) {
                continue;
            }
            const uint64_t packHash = computePackHash(e.Name, img);
            if (packHash == 0ULL) {
                break;
            }
            for (uint16_t fr = 0U; fr < spec.FrameCount; ++fr) {
                const uint16_t srcY = static_cast<uint16_t>(fr * spec.FrameH);
                const uint64_t rawHash = Fast::Deko3d::HashSubTileRawBlocks(
                    img.RawBlocks, img.Width, img.Height, img.Format,
                    0U, srcY, spec.FrameW, spec.FrameH);
                if (rawHash == 0ULL) {
                    continue;
                }
                for (uint16_t d = 0U; d < spec.DestCount; ++d) {
                    Fast::Deko3d::DynamicAtlasSubTileReplacement rule{};
                    rule.AtlasWidth = kNsmb2PaAtlasWidth;
                    rule.AtlasHeight = kNsmb2PaAtlasHeight;
                    rule.AtlasFormat = kNsmb2PaAtlasFormat;
                    rule.CellX = spec.Dests[d].first;
                    rule.CellY = spec.Dests[d].second;
                    rule.CellW = spec.FrameW;
                    rule.CellH = spec.FrameH;
                    rule.RawTileHash = rawHash;
                    rule.PackSourceWidth = img.Width;
                    rule.PackSourceHeight = img.Height;
                    rule.PackSourceFormat = img.Format;
                    rule.PackSourceHash = packHash;
                    rule.PackSrcX = 0U;
                    rule.PackSrcY = srcY;
                    rule.PackSrcW = spec.FrameW;
                    rule.PackSrcH = spec.FrameH;
#if defined(STARBOARD_HAS_SUBTILE_FALLBACK_RECOLOR)
                    rule.FallbackPackSourceHash = spec.FallbackPackSourceHash;
                    rule.FallbackHueShiftDeg = spec.FallbackHueShiftDeg;
                    rule.FallbackSatScale = spec.FallbackSatScale;
                    rule.FallbackValScale = spec.FallbackValScale;
#endif
                    emitRule(rule);
                }
            }
            break;
        }
    }
}

// Reads only the SARC directory prefix (~1 KiB) and BG_tex/coin.ctpk (~16.5 KiB)
// from the player's mounted base RomFS (legacy coin-only entry point).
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

// Scans all /Unit/*.sarc stage tileset archives in ascending base RomFS offset
// order (sequential microSD sweep) and generates RomFS-derived sub-tile HD
// compositing rules for ALL Pa0..Pa3 512x512 tileset quadrants + animated
// tiles (coin, tsuta vines, block_hatena, block_renga, block_gold, coin_blue,
// coin_red, coin_tsuuka, Jumpblock). Zero copyrighted bytes in git!
[[nodiscard]] inline std::vector<Fast::Deko3d::DynamicAtlasSubTileReplacement>
BuildNsmb2StageAtlasSubTileRulesFromRomFs(
    const StarboardCtr::TitleRomFsReader& reader,
    Nsmb2CtpkPackHashFn packHashFn = nullptr,
    void* packHashCtx = nullptr,
    std::span<const StarboardCtr::TitleVirtualRomFsFile> preloadedFiles = {}) {
    if (reader.LocateFile == nullptr || reader.ReadRange == nullptr) {
        return {};
    }
    constexpr uint64_t kMaxUnitSarcBytes = 2ULL * 1024ULL * 1024ULL;

    // Fast lookup for Unit/*.sarc already resident in sync-preloaded virtual files
    // so we avoid reading them twice from microSD!
    std::unordered_map<std::string_view, std::span<const uint8_t>> preloadedMap;
    for (const auto& vf : preloadedFiles) {
        if (!vf.StaticData.empty() && vf.Path.starts_with("Unit/") && vf.Path.ends_with(".sarc")) {
            preloadedMap.emplace(vf.Path, vf.StaticData);
        }
    }

    std::vector<std::string> candidatePaths;
    if (reader.ListFiles != nullptr) {
        reader.ListFiles(reader.Context, "/Unit/", candidatePaths);
    }
    if (candidatePaths.empty()) {
        for (const std::string_view fallback : kNsmb2CoinUnitArchives) {
            candidatePaths.emplace_back(fallback);
        }
    }

    struct LocatedUnit {
        std::string Path;
        std::string RelPath;
        uint64_t Offset = 0U;
        uint64_t Size = 0U;
        std::span<const uint8_t> Preloaded{};
    };
    std::vector<LocatedUnit> units;
    units.reserve(candidatePaths.size());
    std::unordered_set<std::string> seenPaths;

    for (const std::string& rawPath : candidatePaths) {
        std::string_view sv = rawPath;
        while (!sv.empty() && sv.front() == '/') {
            sv.remove_prefix(1U);
        }
        if (!sv.starts_with("Unit/") || !sv.ends_with(".sarc")) {
            continue;
        }
        if (!seenPaths.insert(std::string(sv)).second) {
            continue;
        }
        LocatedUnit u{};
        u.RelPath = std::string(sv);
        u.Path = "/" + u.RelPath;
        if (const auto it = preloadedMap.find(u.RelPath); it != preloadedMap.end()) {
            u.Preloaded = it->second;
            u.Size = it->second.size();
            units.push_back(std::move(u));
            continue;
        }
        uint64_t off = 0U;
        uint64_t sz = 0U;
        if (reader.LocateFile(reader.Context, u.Path, &off, &sz) &&
            sz >= 0x40U && sz <= kMaxUnitSarcBytes) {
            u.Offset = off;
            u.Size = sz;
            units.push_back(std::move(u));
        }
    }

    // Sort disk-backed units by ascending RomFS offset for minimal microSD seeks.
    std::sort(units.begin(), units.end(), [](const LocatedUnit& a, const LocatedUnit& b) noexcept {
        if (a.Preloaded.empty() != b.Preloaded.empty()) {
            return !a.Preloaded.empty();
        }
        return a.Offset < b.Offset;
    });

    std::vector<Fast::Deko3d::DynamicAtlasSubTileReplacement> rules;
    std::unordered_map<uint64_t, uint64_t> packHashCache;
    std::unordered_set<uint64_t> seenRuleKeys;
    std::vector<uint8_t> readBuf;

    for (const auto& u : units) {
        std::span<const uint8_t> bytes = u.Preloaded;
        if (bytes.empty()) {
            readBuf.resize(static_cast<size_t>(u.Size));
            if (!reader.ReadRange(reader.Context, u.Offset, readBuf)) {
                continue;
            }
            bytes = readBuf;
        }
        AppendNsmb2UnitSarcSubTileRules(
            u.Path, bytes, packHashFn, packHashCtx, packHashCache, seenRuleKeys, rules);
    }

    // Fallback safety: if ListFiles only found non-coin SARCs or empty, ensure coin rules exist.
    if (rules.empty()) {
        return BuildNsmb2CoinSubTileRulesFromRomFs(reader);
    }
    return rules;
}

} // namespace StarboardTitle
