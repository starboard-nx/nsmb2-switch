#pragma once

// Procedural in-place 3D CGFX (.bcres) vertex/index & TEV rewrite for NSMB2's
// floating door enter-icon prompt (/Model/Map_obj/obj_door.bcres and
// /Model/Map_obj/obj_door_kinopio.bcres).
//
// In vanilla 3DS NSMB2, every standard door and Toad's House door renders a
// floating 3D D-Pad "+" cross beneath an upward triangle arrow "^", and its
// material (Normal_door / mat_door_kinopio) ignores vertex color RGB in TEV
// Stage 0 while leaving TEV Stage 5 (0x0F8) as an unused pass-through and
// keeping alpha-test & blending disabled (all vanilla door vertices have
// alpha == 255). Because Starboard maps L-Stick Up to doors/vines/up-pipes and
// reserves D-Pad Up for Reserve Items, this header parses each door's CGFX SOBJ
// shape & MTOB fragment commands dynamically at boot (zero hardcoded file
// offsets, zero copyrighted bytes in git, works across all 10 worldwide ROMs):
//   1. Rewrites ONLY the 44 isolated D-Pad "+" triangles into a high-contrast
//      3D beveled circular medallion with a bold centered pure-white Up-Arrow
//      glyph (40 triangles / 45 vertices + 4 degenerate trailing triangles,
//      vertex alpha = 0).
//   2. Patches each door MTOB's unused TEV Stage 5 (0x804F00F8) to PICA200
//      RGB = Interpolate(Previous, PrimaryColor, PrimaryColor.a), A = Const(1.0).
//      Every vanilla door vertex (alpha = 255) renders bit-exact vanilla wood,
//      lighting, "^" arrow, and HD texture pack art, while the Up-Arrow
//      medallion (alpha = 0) renders crisp true-color Switch charcoal, bright
//      white bevel rim, and an unmistakable bold pure-white Up-Arrow with zero
//      grayish-green tint.

#include "starboard_title_hooks.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

namespace StarboardTitle {

inline constexpr std::array<std::string_view, 2U> kNsmb2DoorBcresPaths = {
    "Model/Map_obj/obj_door.bcres",
    "Model/Map_obj/obj_door_kinopio.bcres",
};

struct Nsmb2DoorIconRewriteResult {
    bool Rewritten = false;
    uint32_t ReplacedTriangles = 0U;
    uint32_t ReplacedVertices = 0U;
    uint32_t NewTriangles = 0U;
    uint32_t NewVertices = 0U;
    uint32_t PatchedMaterials = 0U;
};

namespace door_icon_detail {

inline constexpr uint32_t kCgfxShapeFlags = 0x10000001U;
inline constexpr uint32_t kCgfxInterleavedFlags = 0x40000002U;
inline constexpr uint32_t kExpectedStride = 36U;
inline constexpr size_t kExpectedDpadTriCount = 44U;
inline constexpr size_t kMinDpadVertCount = 45U;
inline constexpr float kPi = 3.14159265358979323846F;

struct Vertex36 {
    float X = 0.0F;
    float Y = 0.0F;
    float Z = 0.0F;
    float Nx = 0.0F;
    float Ny = 0.0F;
    float Nz = 1.0F;
    float U = 0.0F;
    float V = 0.0F;
    uint8_t R = 255U;
    uint8_t G = 255U;
    uint8_t B = 255U;
    uint8_t A = 255U;
};

[[nodiscard]] inline uint16_t ReadLe16(std::span<const uint8_t> d, size_t off) noexcept {
    return static_cast<uint16_t>(d[off]) |
           static_cast<uint16_t>(static_cast<uint16_t>(d[off + 1U]) << 8U);
}

[[nodiscard]] inline uint32_t ReadLe32(std::span<const uint8_t> d, size_t off) noexcept {
    return static_cast<uint32_t>(d[off]) |
           (static_cast<uint32_t>(d[off + 1U]) << 8U) |
           (static_cast<uint32_t>(d[off + 2U]) << 16U) |
           (static_cast<uint32_t>(d[off + 3U]) << 24U);
}

[[nodiscard]] inline int32_t ReadLeS32(std::span<const uint8_t> d, size_t off) noexcept {
    return static_cast<int32_t>(ReadLe32(d, off));
}

[[nodiscard]] inline float ReadLeF32(std::span<const uint8_t> d, size_t off) noexcept {
    return std::bit_cast<float>(ReadLe32(d, off));
}

inline void WriteLe16(std::span<uint8_t> d, size_t off, uint16_t v) noexcept {
    d[off + 0U] = static_cast<uint8_t>(v & 0xFFU);
    d[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
}

inline void WriteLe32(std::span<uint8_t> d, size_t off, uint32_t v) noexcept {
    d[off + 0U] = static_cast<uint8_t>(v & 0xFFU);
    d[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
    d[off + 2U] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
    d[off + 3U] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
}

inline void WriteLeF32(std::span<uint8_t> d, size_t off, float v) noexcept {
    WriteLe32(d, off, std::bit_cast<uint32_t>(v));
}

[[nodiscard]] inline bool ResolveRelOffset(size_t fieldOff, int32_t rel, size_t totalSize,
                                           size_t minSpan, size_t& outOff) noexcept {
    const int64_t target = static_cast<int64_t>(fieldOff) + static_cast<int64_t>(rel);
    if (target < 0 || static_cast<uint64_t>(target) > totalSize ||
        minSpan > totalSize - static_cast<size_t>(target)) {
        return false;
    }
    outOff = static_cast<size_t>(target);
    return true;
}

[[nodiscard]] inline Vertex36 ReadVertex(std::span<const uint8_t> buf, size_t vOff) noexcept {
    Vertex36 v{};
    v.X = ReadLeF32(buf, vOff + 0U);
    v.Y = ReadLeF32(buf, vOff + 4U);
    v.Z = ReadLeF32(buf, vOff + 8U);
    v.Nx = ReadLeF32(buf, vOff + 12U);
    v.Ny = ReadLeF32(buf, vOff + 16U);
    v.Nz = ReadLeF32(buf, vOff + 20U);
    v.U = ReadLeF32(buf, vOff + 24U);
    v.V = ReadLeF32(buf, vOff + 28U);
    v.R = buf[vOff + 32U];
    v.G = buf[vOff + 33U];
    v.B = buf[vOff + 34U];
    v.A = buf[vOff + 35U];
    return v;
}

inline void WriteVertex(std::span<uint8_t> buf, size_t vOff, const Vertex36& v) noexcept {
    WriteLeF32(buf, vOff + 0U, v.X);
    WriteLeF32(buf, vOff + 4U, v.Y);
    WriteLeF32(buf, vOff + 8U, v.Z);
    WriteLeF32(buf, vOff + 12U, v.Nx);
    WriteLeF32(buf, vOff + 16U, v.Ny);
    WriteLeF32(buf, vOff + 20U, v.Nz);
    WriteLeF32(buf, vOff + 24U, v.U);
    WriteLeF32(buf, vOff + 28U, v.V);
    buf[vOff + 32U] = v.R;
    buf[vOff + 33U] = v.G;
    buf[vOff + 34U] = v.B;
    buf[vOff + 35U] = v.A;
}

inline constexpr uint32_t kPicaCmdTevStage5Header = 0x804F00F8U;
inline constexpr uint32_t kPicaTevPassThroughSources = 0x0E1F0E1FU;
inline constexpr uint32_t kPicaTevConstOpaqueWhite = 0xFF000000U;
// Stage 5 true-color alpha-select:
//   RGB: Interpolate(a=Previous(0xF), b=PrimaryColor(0x0), c=PrimaryColor.aaa(0x0, mod=2))
//        -> mix(PrimaryColor.rgb, Previous.rgb, PrimaryColor.a)
//   A:   Replace(Const(0xE) = 1.0)
inline constexpr uint32_t kPicaTevStage5TrueColorSources = 0x0EEE000FU;
inline constexpr uint32_t kPicaTevStage5TrueColorModifiers = 0x00000200U;
inline constexpr uint32_t kPicaTevStage5TrueColorOperations = 0x00000004U;

// Dynamically locates every CGFX MTOB fragment shader block whose TEV Stage 5
// (0x804F00F8) is an unused pass-through and patches it to blend between
// Previous (vanilla textured/lit door when v.A == 255) and true-color
// PrimaryColor.rgb (crisp Up-Arrow medallion when v.A == 0).
[[nodiscard]] inline uint32_t PatchDoorMtobTevStage5(std::span<uint8_t> bcres) noexcept {
    if (bcres.size() < 0x300U) {
        return 0U;
    }
    uint32_t patched = 0U;
    for (size_t pos = 0U; pos + 0x300U <= bcres.size(); ++pos) {
        if (bcres[pos] != 'M' || bcres[pos + 1U] != 'T' ||
            bcres[pos + 2U] != 'O' || bcres[pos + 3U] != 'B') {
            continue;
        }
        const size_t scanStart = (pos + 0x280U + 3U) & ~size_t{3U};
        const size_t scanEnd = std::min(pos + 0x520U, bcres.size() - 20U);
        for (size_t p = scanStart; p + 20U <= scanEnd; p += 4U) {
            if (p < 4U) {
                continue;
            }
            if (ReadLe32(bcres, p) != kPicaCmdTevStage5Header) {
                continue;
            }
            if (ReadLe32(bcres, p - 4U) == kPicaTevPassThroughSources &&
                ReadLe32(bcres, p + 4U) == 0U &&
                ReadLe32(bcres, p + 8U) == 0U &&
                ReadLe32(bcres, p + 12U) == kPicaTevConstOpaqueWhite &&
                ReadLe32(bcres, p + 16U) == 0U) {
                WriteLe32(bcres, p - 4U, kPicaTevStage5TrueColorSources);
                WriteLe32(bcres, p + 4U, kPicaTevStage5TrueColorModifiers);
                WriteLe32(bcres, p + 8U, kPicaTevStage5TrueColorOperations);
                ++patched;
                break;
            }
        }
    }
    return patched;
}

} // namespace door_icon_detail

// Dynamically locates the isolated 44-triangle 3D D-Pad "+" cross inside a
// CGFX door .bcres buffer and rewrites it in-place into a clean 3D beveled
// circular medallion with a bold centered pure-white Up-Arrow (40 triangles /
// 45 vertices + 4 degenerate trailing triangles), preserving exact buffer size,
// remaining bit-exact idempotent on repeated calls, and leaving the "^" arrow
// and door geometry untouched.
[[nodiscard]] inline Nsmb2DoorIconRewriteResult RewriteNsmb2DoorBcresStickIcon(
    std::span<uint8_t> bcres) noexcept {
    using namespace door_icon_detail;
    Nsmb2DoorIconRewriteResult result{};
    if (bcres.size() < 0x80U) {
        return result;
    }

    for (size_t pos = 4U; pos + 0x40U <= bcres.size(); ++pos) {
        if (bcres[pos] != 'S' || bcres[pos + 1U] != 'O' ||
            bcres[pos + 2U] != 'B' || bcres[pos + 3U] != 'J') {
            continue;
        }
        const size_t base = pos - 4U;
        if (ReadLe32(bcres, base) != kCgfxShapeFlags) {
            continue;
        }
        const uint32_t psCnt = ReadLe32(bcres, base + 0x2CU);
        const int32_t psRel = ReadLeS32(bcres, base + 0x30U);
        const uint32_t vbCnt = ReadLe32(bcres, base + 0x38U);
        const int32_t vbRel = ReadLeS32(bcres, base + 0x3CU);
        if (psCnt == 0U || psCnt > 32U || vbCnt == 0U || vbCnt > 32U) {
            continue;
        }

        size_t vbList = 0U;
        size_t psList = 0U;
        if (!ResolveRelOffset(base + 0x3CU, vbRel, bcres.size(), static_cast<size_t>(vbCnt) * 4U, vbList) ||
            !ResolveRelOffset(base + 0x30U, psRel, bcres.size(), static_cast<size_t>(psCnt) * 4U, psList)) {
            continue;
        }

        size_t vertDataOff = 0U;
        uint32_t vertCount = 0U;
        bool foundInterleaved = false;
        for (uint32_t vi = 0U; vi < vbCnt; ++vi) {
            const size_t ep = vbList + static_cast<size_t>(vi) * 4U;
            size_t vb = 0U;
            if (!ResolveRelOffset(ep, ReadLeS32(bcres, ep), bcres.size(), 0x2CU, vb)) {
                continue;
            }
            if (ReadLe32(bcres, vb) != kCgfxInterleavedFlags) {
                continue;
            }
            const uint32_t rawSize = ReadLe32(bcres, vb + 0x14U);
            const int32_t rawRel = ReadLeS32(bcres, vb + 0x18U);
            const uint32_t stride = ReadLe32(bcres, vb + 0x24U);
            if (stride != kExpectedStride || rawSize < kMinDpadVertCount * kExpectedStride ||
                (rawSize % kExpectedStride) != 0U) {
                continue;
            }
            size_t dPos = 0U;
            if (!ResolveRelOffset(vb + 0x18U, rawRel, bcres.size(), rawSize, dPos)) {
                continue;
            }
            vertDataOff = dPos;
            vertCount = rawSize / kExpectedStride;
            foundInterleaved = true;
            break;
        }
        if (!foundInterleaved) {
            continue;
        }

        for (uint32_t pi = 0U; pi < psCnt; ++pi) {
            const size_t psEp = psList + static_cast<size_t>(pi) * 4U;
            size_t ps = 0U;
            if (!ResolveRelOffset(psEp, ReadLeS32(bcres, psEp), bcres.size(), 0x14U, ps)) {
                continue;
            }
            const uint32_t prCnt = ReadLe32(bcres, ps + 0x0CU);
            const int32_t prRel = ReadLeS32(bcres, ps + 0x10U);
            size_t prList = 0U;
            if (prCnt == 0U || prCnt > 32U ||
                !ResolveRelOffset(ps + 0x10U, prRel, bcres.size(), static_cast<size_t>(prCnt) * 4U, prList)) {
                continue;
            }
            for (uint32_t pri = 0U; pri < prCnt; ++pri) {
                const size_t prEp = prList + static_cast<size_t>(pri) * 4U;
                size_t pr = 0U;
                if (!ResolveRelOffset(prEp, ReadLeS32(bcres, prEp), bcres.size(), 0x08U, pr)) {
                    continue;
                }
                const uint32_t isCnt = ReadLe32(bcres, pr + 0x00U);
                const int32_t isRel = ReadLeS32(bcres, pr + 0x04U);
                size_t isList = 0U;
                if (isCnt == 0U || isCnt > 32U ||
                    !ResolveRelOffset(pr + 0x04U, isRel, bcres.size(), static_cast<size_t>(isCnt) * 4U, isList)) {
                    continue;
                }
                for (uint32_t ii = 0U; ii < isCnt; ++ii) {
                    const size_t isEp = isList + static_cast<size_t>(ii) * 4U;
                    size_t ist = 0U;
                    if (!ResolveRelOffset(isEp, ReadLeS32(bcres, isEp), bcres.size(), 0x10U, ist)) {
                        continue;
                    }
                    const uint8_t idxFmt = bcres[ist + 0x00U];
                    const uint32_t idxBytes = (idxFmt == 1U) ? 1U : ((idxFmt == 3U) ? 2U : 0U);
                    if (idxBytes == 0U) {
                        continue;
                    }
                    const uint32_t faceDataSize = ReadLe32(bcres, ist + 0x08U);
                    const int32_t faceDataRel = ReadLeS32(bcres, ist + 0x0CU);
                    size_t faceDataOff = 0U;
                    if (faceDataSize < kExpectedDpadTriCount * 3U * idxBytes ||
                        !ResolveRelOffset(ist + 0x0CU, faceDataRel, bcres.size(), faceDataSize, faceDataOff)) {
                        continue;
                    }
                    const uint32_t triCount = (faceDataSize / idxBytes) / 3U;

                    std::vector<uint32_t> dpadTris;
                    std::vector<uint8_t> usedByDpad(vertCount, 0U);
                    std::vector<uint8_t> usedByOther(vertCount, 0U);
                    uint32_t degenerateDpadTris = 0U;
                    bool indicesValid = true;

                    for (uint32_t t = 0U; t < triCount; ++t) {
                        const size_t tOff = faceDataOff + static_cast<size_t>(t) * 3U * idxBytes;
                        const uint32_t i0 = (idxBytes == 1U) ? bcres[tOff + 0U] : ReadLe16(bcres, tOff + 0U);
                        const uint32_t i1 = (idxBytes == 1U) ? bcres[tOff + 1U] : ReadLe16(bcres, tOff + 2U);
                        const uint32_t i2 = (idxBytes == 1U) ? bcres[tOff + 2U] : ReadLe16(bcres, tOff + 4U);
                        if (i0 >= vertCount || i1 >= vertCount || i2 >= vertCount) {
                            indicesValid = false;
                            break;
                        }
                        const Vertex36 v0 = ReadVertex(bcres, vertDataOff + static_cast<size_t>(i0) * kExpectedStride);
                        const Vertex36 v1 = ReadVertex(bcres, vertDataOff + static_cast<size_t>(i1) * kExpectedStride);
                        const Vertex36 v2 = ReadVertex(bcres, vertDataOff + static_cast<size_t>(i2) * kExpectedStride);

                        const float minU = std::min({v0.U, v1.U, v2.U});
                        const float maxU = std::max({v0.U, v1.U, v2.U});
                        const float minV = std::min({v0.V, v1.V, v2.V});
                        const float minZ = std::min({v0.Z, v1.Z, v2.Z});
                        const float maxZ = std::max({v0.Z, v1.Z, v2.Z});
                        const float maxY = std::max({v0.Y, v1.Y, v2.Y});

                        // Strict geometric & UV signature matching ONLY the floating 3D
                        // D-Pad "+" cross (excludes door body, doorknob/lock at U=-1.47,
                        // and the "^" up-arrow sitting at Y > 36.15).
                        if (minU >= -0.25F && maxU <= 0.25F && minV > 0.70F &&
                            minZ >= 1.70F && maxZ <= 5.40F && maxY <= 36.15F) {
                            dpadTris.push_back(t);
                            if (i0 == i1 || i1 == i2 || i0 == i2) {
                                ++degenerateDpadTris;
                            }
                            usedByDpad[i0] = 1U;
                            usedByDpad[i1] = 1U;
                            usedByDpad[i2] = 1U;
                        } else {
                            usedByOther[i0] = 1U;
                            usedByOther[i1] = 1U;
                            usedByOther[i2] = 1U;
                        }
                    }
                    // Reject already-rewritten buffers (which carry 4 trailing degenerate
                    // triangle slots, whereas vanilla D-Pad meshes have 0 degenerate tris)
                    // so repeated calls stay 100% bit-exact idempotent.
                    if (!indicesValid || dpadTris.size() != kExpectedDpadTriCount ||
                        degenerateDpadTris != 0U) {
                        continue;
                    }

                    std::vector<uint32_t> pool;
                    bool hasShared = false;
                    float minX = 1.0e9F;
                    float maxX = -1.0e9F;
                    float minY = 1.0e9F;
                    float maxY = -1.0e9F;
                    float minZ = 1.0e9F;
                    float maxZ = -1.0e9F;
                    for (uint32_t vi = 0U; vi < vertCount; ++vi) {
                        if (usedByDpad[vi] == 0U) {
                            continue;
                        }
                        if (usedByOther[vi] != 0U) {
                            hasShared = true;
                            break;
                        }
                        pool.push_back(vi);
                        const Vertex36 v = ReadVertex(bcres, vertDataOff + static_cast<size_t>(vi) * kExpectedStride);
                        minX = std::min(minX, v.X);
                        maxX = std::max(maxX, v.X);
                        minY = std::min(minY, v.Y);
                        maxY = std::max(maxY, v.Y);
                        minZ = std::min(minZ, v.Z);
                        maxZ = std::max(maxZ, v.Z);
                    }
                    if (hasShared || pool.size() < kMinDpadVertCount) {
                        continue;
                    }

                    const float cx = 0.5F * (minX + maxX);
                    const float cy = 0.5F * (minY + maxY);
                    const float radius = 0.495F * std::min(maxX - minX, maxY - minY);
                    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(radius) || radius < 4.0F) {
                        continue;
                    }

                    // Build 45 vertices & 40 CCW front-facing triangles for a crisp 3D
                    // high-contrast circular Up-Arrow medallion (vertex alpha = 0 so
                    // patched TEV Stage 5 renders pure true-color PrimaryColor.rgb with
                    // zero grayish-green texture tint while vanilla door vertices keep
                    // alpha = 255 and render 100% bit-exact textured/lit door wood):
                    //   - [0..11]  Outer beveled ring perimeter (12-gon, cool silver-white)
                    //   - [12..23] Inner bevel ring crest       (12-gon, pure bright white)
                    //   - [24..35] Recessed charcoal cap rim    (12-gon, deep Switch charcoal)
                    //   - [36]     Recessed charcoal cap center (1 vert, subtle dome slate)
                    //   - [37..44] Bold raised pure-white Up-Arrow (shaft quad + 2-tri
                    //              symmetric arrowhead = 8 verts, 4 tris)
                    // Triangles:
                    //   - 24 tris: outer beveled ring strip (12 quads)
                    //   - 12 tris: recessed inner charcoal cap fan (12 tris)
                    //   -  4 tris: raised bold pure-white Up-Arrow (2 shaft + 2 head)
                    //   Total = 40 tris / 45 verts; remaining 4 slots -> degenerate (p0, p0, p0).
                    constexpr uint32_t kSegs = 12U;
                    constexpr float kNeutralU = -0.1583F;
                    constexpr float kNeutralV = 0.7419F;

                    const float zRimBack = std::max(minZ + 1.0F, maxZ - 1.55F);
                    const float zRimFront = maxZ - 0.60F;
                    const float zCap = maxZ - 0.55F;
                    const float zGlyph = maxZ;

                    const float rOuter = radius;
                    const float rInner = radius * 0.77F;

                    // Patch unused MTOB TEV Stage 5 first so we know whether true-color
                    // alpha-0 override is active on this .bcres (real doors have MTOB;
                    // synthetic shape-only unit tests without MTOB fall back cleanly to A=255).
                    const uint32_t patchedMaterials = PatchDoorMtobTevStage5(bcres);
                    const uint8_t iconAlpha = (patchedMaterials > 0U) ? 0U : 255U;

                    std::array<Vertex36, 45U> newVerts{};
                    for (uint32_t k = 0U; k < kSegs; ++k) {
                        const float ang = (2.0F * kPi * static_cast<float>(k)) / static_cast<float>(kSegs);
                        const float ca = std::cos(ang);
                        const float sa = std::sin(ang);

                        // Outer beveled skirt (bright silver-white rim)
                        newVerts[k] = {
                            cx + rOuter * ca, cy + rOuter * sa, zRimBack,
                            0.55F * ca, 0.55F * sa, 0.835F,
                            kNeutralU, kNeutralV,
                            214U, 220U, 232U, iconAlpha,
                        };
                        // Bright pure-white ring lip
                        newVerts[kSegs + k] = {
                            cx + rInner * ca, cy + rInner * sa, zRimFront,
                            0.18F * ca, 0.18F * sa, 0.984F,
                            kNeutralU, kNeutralV,
                            252U, 253U, 255U, iconAlpha,
                        };
                        // Deep matte Switch charcoal inner cap rim
                        newVerts[2U * kSegs + k] = {
                            cx + rInner * ca, cy + rInner * sa, zCap,
                            0.0F, 0.0F, 1.0F,
                            kNeutralU, kNeutralV,
                            26U, 30U, 40U, iconAlpha,
                        };
                    }
                    // Center of recessed charcoal cap (subtle slate dome highlight)
                    newVerts[36U] = {
                        cx, cy, zCap + 0.14F,
                        0.0F, 0.0F, 1.0F,
                        kNeutralU, kNeutralV,
                        48U, 54U, 68U, iconAlpha,
                    };

                    // Bold, high-contrast centered pure-white Up-Arrow glyph (CCW front
                    // winding, strictly symmetric around cx and comfortably inside rInner):
                    //   - Shaft quad [37..40]: slightly overlaps arrowhead base (yShaftTop >
                    //     yHeadBase) so zero subpixel crack ever forms between shaft and head.
                    //   - Arrowhead [41..44]: symmetric left + right triangles meeting at
                    //     centerline (cx, yHeadBase) -> (cx, yTip).
                    const float shaftHalfW = radius * 0.17F;
                    const float headHalfW = radius * 0.42F;
                    const float yBot = cy - radius * 0.44F;
                    const float yHeadBase = cy + radius * 0.02F;
                    const float yShaftTop = cy + radius * 0.05F;
                    const float yTip = cy + radius * 0.48F;

                    const auto makeGlyphVert = [&](float x, float y) noexcept -> Vertex36 {
                        return {x, y, zGlyph, 0.0F, 0.0F, 1.0F, kNeutralU, kNeutralV,
                                255U, 255U, 255U, iconAlpha};
                    };
                    // Shaft quad: [cx-shaftHalfW .. cx+shaftHalfW, yBot .. yShaftTop]
                    newVerts[37U] = makeGlyphVert(cx - shaftHalfW, yBot);
                    newVerts[38U] = makeGlyphVert(cx + shaftHalfW, yBot);
                    newVerts[39U] = makeGlyphVert(cx + shaftHalfW, yShaftTop);
                    newVerts[40U] = makeGlyphVert(cx - shaftHalfW, yShaftTop);
                    // Symmetric arrowhead: left wing, center base, right wing, apex tip
                    newVerts[41U] = makeGlyphVert(cx - headHalfW, yHeadBase);
                    newVerts[42U] = makeGlyphVert(cx, yHeadBase);
                    newVerts[43U] = makeGlyphVert(cx + headHalfW, yHeadBase);
                    newVerts[44U] = makeGlyphVert(cx, yTip);

                    // Write all 45 new vertices into the first 45 isolated vertex slots;
                    // park any surplus unused D-Pad vertices cleanly at center.
                    for (size_t i = 0U; i < newVerts.size(); ++i) {
                        WriteVertex(bcres, vertDataOff + static_cast<size_t>(pool[i]) * kExpectedStride, newVerts[i]);
                    }
                    for (size_t i = newVerts.size(); i < pool.size(); ++i) {
                        WriteVertex(bcres, vertDataOff + static_cast<size_t>(pool[i]) * kExpectedStride, newVerts[36U]);
                    }

                    std::array<std::array<uint32_t, 3U>, 40U> newTris{};
                    size_t ti = 0U;
                    // 1. 24 beveled outer ring triangles (CCW looking from +Z)
                    for (uint32_t k = 0U; k < kSegs; ++k) {
                        const uint32_t kn = (k + 1U) % kSegs;
                        const uint32_t o0 = pool[k];
                        const uint32_t o1 = pool[kn];
                        const uint32_t i0 = pool[kSegs + k];
                        const uint32_t i1 = pool[kSegs + kn];
                        newTris[ti++] = {o0, o1, i1};
                        newTris[ti++] = {o0, i1, i0};
                    }
                    // 2. 12 recessed dark charcoal cap triangles (CCW fan from center)
                    const uint32_t cIdx = pool[36U];
                    for (uint32_t k = 0U; k < kSegs; ++k) {
                        const uint32_t kn = (k + 1U) % kSegs;
                        newTris[ti++] = {cIdx, pool[2U * kSegs + k], pool[2U * kSegs + kn]};
                    }
                    // 3. 4 raised bright Up-Arrow glyph triangles (CCW: 2 shaft + 2 head)
                    newTris[ti++] = {pool[37U], pool[38U], pool[39U]};
                    newTris[ti++] = {pool[37U], pool[39U], pool[40U]};
                    newTris[ti++] = {pool[41U], pool[42U], pool[44U]};
                    newTris[ti++] = {pool[42U], pool[43U], pool[44U]};

                    // Overwrite the exact 44 original D-Pad triangle slots in-place
                    // (40 active + 4 degenerate trailing slots).
                    for (size_t s = 0U; s < dpadTris.size(); ++s) {
                        const size_t tOff = faceDataOff + static_cast<size_t>(dpadTris[s]) * 3U * idxBytes;
                        const uint32_t a = (s < newTris.size()) ? newTris[s][0] : pool[0];
                        const uint32_t b = (s < newTris.size()) ? newTris[s][1] : pool[0];
                        const uint32_t c = (s < newTris.size()) ? newTris[s][2] : pool[0];
                        if (idxBytes == 1U) {
                            bcres[tOff + 0U] = static_cast<uint8_t>(a);
                            bcres[tOff + 1U] = static_cast<uint8_t>(b);
                            bcres[tOff + 2U] = static_cast<uint8_t>(c);
                        } else {
                            WriteLe16(bcres, tOff + 0U, static_cast<uint16_t>(a));
                            WriteLe16(bcres, tOff + 2U, static_cast<uint16_t>(b));
                            WriteLe16(bcres, tOff + 4U, static_cast<uint16_t>(c));
                        }
                    }

                    result.Rewritten = true;
                    result.ReplacedTriangles = static_cast<uint32_t>(dpadTris.size());
                    result.ReplacedVertices = static_cast<uint32_t>(pool.size());
                    result.NewTriangles = static_cast<uint32_t>(newTris.size());
                    result.NewVertices = static_cast<uint32_t>(newVerts.size());
                    result.PatchedMaterials = patchedMaterials;
                    return result;
                }
            }
        }
    }
    return result;
}

// Reads /Model/Map_obj/obj_door.bcres and /Model/Map_obj/obj_door_kinopio.bcres
// from the mounted RomFS, applies the procedural 3D Up-Arrow medallion rewrite
// in-place, and inserts or replaces them inside `outFiles` so both doors render
// the Up-Arrow medallion from frame 1 (zero copyrighted bytes in git).
inline uint32_t ApplyNsmb2DoorStickIconOverrides(
    const StarboardCtr::TitleRomFsReader& reader,
    std::vector<StarboardCtr::TitleVirtualRomFsFile>& outFiles) {
    if (reader.LocateFile == nullptr || reader.ReadRange == nullptr) {
        return 0U;
    }
    constexpr uint64_t kMaxDoorBcresBytes = 512ULL * 1024ULL;
    uint32_t applied = 0U;

    for (const std::string_view relPath : kNsmb2DoorBcresPaths) {
        // Check if already preloaded into outFiles (in-place patch avoids extra SD I/O!).
        StarboardCtr::TitleVirtualRomFsFile* existing = nullptr;
        for (auto& vf : outFiles) {
            if (vf.Path == relPath) {
                existing = &vf;
                break;
            }
        }
        if (existing != nullptr && !existing->StaticData.empty()) {
            const auto res = RewriteNsmb2DoorBcresStickIcon(existing->StaticData);
            if (res.Rewritten) {
                ++applied;
            }
            continue;
        }

        const std::string absPath = "/" + std::string(relPath);
        uint64_t fileOff = 0U;
        uint64_t fileSize = 0U;
        if (!reader.LocateFile(reader.Context, absPath, &fileOff, &fileSize) ||
            fileSize < 0x80U || fileSize > kMaxDoorBcresBytes) {
            continue;
        }
        std::vector<uint8_t> data(static_cast<size_t>(fileSize));
        if (!reader.ReadRange(reader.Context, fileOff, data)) {
            continue;
        }
        const auto res = RewriteNsmb2DoorBcresStickIcon(data);
        if (!res.Rewritten) {
            continue;
        }
        StarboardCtr::TitleVirtualRomFsFile vf{};
        vf.Path = std::string(relPath);
        vf.VirtualSize = data.size();
        vf.StaticData = std::move(data);
        outFiles.push_back(std::move(vf));
        ++applied;
    }
    return applied;
}

} // namespace StarboardTitle
