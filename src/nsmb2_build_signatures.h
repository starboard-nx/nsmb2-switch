#pragma once

// Verified worldwide code.bin build signatures and ExHeader segment layouts for
// all 10 New Super Mario Bros. 2 (BIGRED, Nintendo EAD) releases:
//   - Standard Edition (5): EUR, USA, JPN, KOR, TWN
//   - Gold / Special Edition (5): EUR SE, USA GE, JPN GE, KOR GE, TWN GE
//
// All 10 signature words per build lie strictly inside immutable .text and
// .rodata segments (never mutable .data/.bss, never patchable vtable slots) and
// mismatch on all 10/10 words across every distinct pair (zero cross-build
// collisions across all 45 pairs). Unknown builds fail signature verification
// cleanly and are left untouched.

#include "starboard_build_signature.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace StarboardTitle {

enum class Nsmb2BuildRegion : uint8_t {
    Unknown = 0,
    Europe = 1,
    NorthAmerica = 2,
    Japan = 3,
    Korea = 4,
    Taiwan = 5,
    EuropeSpecial = 6,
    NorthAmericaGold = 7,
    JapanGold = 8,
    KoreaGold = 9,
    TaiwanGold = 10,
};

struct Nsmb2BuildInfo {
    Nsmb2BuildRegion Region = Nsmb2BuildRegion::Unknown;
    uint64_t TitleId = 0ULL;
    const char* ProductCode = "";
    std::array<std::array<uint32_t, 2>, 10> Words{};

    // ExHeader segment map (contiguous virtual addresses starting at 0x00100000).
    StarboardCtr::CodeSegmentMap Segments{};

    // 16:9 foreground tilemap culling hook targets (verified across all 10
    // worldwide code.bin dumps, zero direct callers to CourseScene::draw):
    //   CourseSceneDrawVtableSlot: .rodata vtable slot holding CourseScene::draw
    //   CourseSceneDrawOrigPc:     .text entry of CourseScene::draw
    //   CourseViewRectPtr:         .data global holding the view-rect singleton
    //                              whose [ptr + 0x10..0x1C] is {L, T, R, B}.
    uint32_t CourseSceneDrawVtableSlot = 0U;
    uint32_t CourseSceneDrawOrigPc = 0U;
    uint32_t CourseViewRectPtr = 0U;

    // Title Screen 3D logo scaling hook (ScTitleMenu::execute vtable slot ->
    // scales OpeningDemoMgr::sInstance + 0x2650 [slot 22 = title_logo*.bcres] smoothly
    // BEFORE OpeningDemoMgr::calc evaluates bone matrices from frame 0; verified
    // across all 10 worldwide code.bin dumps).
    uint32_t TitleMenuDrawVtableSlot = 0U;
    uint32_t TitleMenuDrawOrigPc = 0U;
    uint32_t OpeningDemoMgrPtr = 0U;

    [[nodiscard]] constexpr bool IsImmutableAddress(uint32_t addr) const noexcept {
        return Segments.IsImmutableAddress(addr);
    }

    [[nodiscard]] constexpr bool IsDataAddress(uint32_t addr) const noexcept {
        return Segments.IsDataAddress(addr);
    }
};

inline constexpr std::array<Nsmb2BuildInfo, 10> kNsmb2KnownBuilds{{
    // Europe, v0 (CTR-P-ABEP, title 000400000007AF00)
    {
        Nsmb2BuildRegion::Europe,
        0x000400000007AF00ULL,
        "CTR-P-ABEP",
        {{
            {0x001000E0U, 0xFA28F1FFU}, // .text
            {0x00150000U, 0x006A15B0U}, // .text
            {0x00200000U, 0xE2800F9FU}, // .text
            {0x002B0000U, 0xE2800020U}, // .text
            {0x00360004U, 0xE1A00004U}, // .text
            {0x00410004U, 0xE2400F72U}, // .text
            {0x004C0000U, 0x00310EE8U}, // .text
            {0x00540000U, 0x0A000004U}, // .text
            {0x0056CA4CU, 0x0025E404U}, // .rodata
            {0x00599584U, 0x0047EB2CU}, // .rodata
        }},
        {0x00100000U, 0x00469484U, 0x0056A000U, 0x0006F5CCU, 0x005DA000U, 0x00028F40U},
        0x005C4CACU, 0x003CE45CU, 0x005E64C0U,
        0x005A731CU, 0x0024AEA0U, 0x005E5080U,
    },
    // North America, v0 (CTR-P-ABEE, title 000400000007AE00)
    {
        Nsmb2BuildRegion::NorthAmerica,
        0x000400000007AE00ULL,
        "CTR-P-ABEE",
        {{
            {0x001000E0U, 0xFA66F1FFU}, // .text
            {0x00150000U, 0xE1A00006U}, // .text
            {0x00200000U, 0xE2800F5AU}, // .text
            {0x002B0000U, 0xE2400014U}, // .text
            {0x00360004U, 0xE3110020U}, // .text
            {0x00410004U, 0x379FF101U}, // .text
            {0x004C0000U, 0x006067F0U}, // .text
            {0x00540000U, 0xE5953414U}, // .text
            {0x0056CA4CU, 0x0025E3D4U}, // .rodata
            {0x00599584U, 0x0047EAFCU}, // .rodata
        }},
        {0x00100000U, 0x00469454U, 0x0056A000U, 0x0006F5CCU, 0x005DA000U, 0x00028F40U},
        0x005C4CACU, 0x003CE42CU, 0x005E64C0U,
        0x005A731CU, 0x0024AE70U, 0x005E5080U,
    },
    // Japan, v0 (CTR-P-ABEJ, title 000400000007AD00)
    {
        Nsmb2BuildRegion::Japan,
        0x000400000007AD00ULL,
        "CTR-P-ABEJ",
        {{
            {0x001000E0U, 0xFA5EF1FFU}, // .text
            {0x00150000U, 0xE3100001U}, // .text
            {0x00200000U, 0xE2800F43U}, // .text
            {0x002B0000U, 0xE8BD4010U}, // .text
            {0x00360004U, 0xEB0001F6U}, // .text
            {0x00410004U, 0xE5C0108CU}, // .text
            {0x004C0000U, 0x00310EA0U}, // .text
            {0x00540000U, 0xE5902000U}, // .text
            {0x0056CA4CU, 0x0025E3C4U}, // .rodata
            {0x00599584U, 0x0047EA6CU}, // .rodata
        }},
        {0x00100000U, 0x004693C4U, 0x0056A000U, 0x0006F5CCU, 0x005DA000U, 0x00028F40U},
        0x005C4CACU, 0x003CE39CU, 0x005E64C0U,
        0x005A731CU, 0x0024AE60U, 0x005E5080U,
    },
    // Korea, v0 (CTR-P-ABEK, title 00040000000B8900)
    {
        Nsmb2BuildRegion::Korea,
        0x00040000000B8900ULL,
        "CTR-P-ABEK",
        {{
            {0x001000E0U, 0xFA44F1FFU}, // .text
            {0x00150000U, 0xEBFF14BBU}, // .text
            {0x00200000U, 0xE2840B05U}, // .text
            {0x002B0000U, 0xEB07C2C1U}, // .text
            {0x00360004U, 0xE20510FFU}, // .text
            {0x00410004U, 0x3D000000U}, // .text
            {0x004C0000U, 0xE2802008U}, // .text
            {0x00540000U, 0xE1510000U}, // .text
            {0x0056CA4CU, 0x0025E59CU}, // .rodata
            {0x00599584U, 0x00564718U}, // .rodata
        }},
        {0x00100000U, 0x00469D84U, 0x0056A000U, 0x0006F754U, 0x005DA000U, 0x00028F78U},
        0x005C4E2CU, 0x003CEB50U, 0x005E64C0U,
        0x005A749CU, 0x0024B038U, 0x005E5080U,
    },
    // Taiwan, v0 (CTR-P-ABEW, title 00040000000B8A00)
    {
        Nsmb2BuildRegion::Taiwan,
        0x00040000000B8A00ULL,
        "CTR-P-ABEW",
        {{
            {0x001000E0U, 0xFA3BF1FFU}, // .text
            {0x00150000U, 0x0A00000AU}, // .text
            {0x00200000U, 0xE1A01000U}, // .text
            {0x002B0000U, 0xE28000A4U}, // .text
            {0x00360004U, 0x33A00073U}, // .text
            {0x00410004U, 0xECBD8B04U}, // .text
            {0x004C0000U, 0x6F6B5F73U}, // .text
            {0x00540000U, 0xE59DC000U}, // .text
            {0x0056CA4CU, 0x0025E5CCU}, // .rodata
            {0x00599584U, 0x00564888U}, // .rodata
        }},
        {0x00100000U, 0x00469EF4U, 0x0056A000U, 0x0006F754U, 0x005DA000U, 0x00028F78U},
        0x005C4E2CU, 0x003CEB88U, 0x005E64C0U,
        0x005A749CU, 0x0024B068U, 0x005E5080U,
    },
    // Europe Special Edition, v0.1.0 (CTR-P-BMAP, title 0004000000137F00)
    {
        Nsmb2BuildRegion::EuropeSpecial,
        0x0004000000137F00ULL,
        "CTR-P-BMAP",
        {{
            {0x001000E0U, 0xFAE6F1FFU}, // .text
            {0x00150000U, 0xE1A00004U}, // .text
            {0x00200000U, 0xED840A16U}, // .text
            {0x002B0000U, 0xE1A00005U}, // .text
            {0x00360004U, 0x005ED308U}, // .text
            {0x00410004U, 0x41800000U}, // .text
            {0x004C0000U, 0xE5804030U}, // .text
            {0x00540000U, 0x9A00000BU}, // .text
            {0x0056CA4CU, 0x003D18D8U}, // .rodata
            {0x00599584U, 0x00562BE8U}, // .rodata
        }},
        {0x00100000U, 0x0046A554U, 0x0056B000U, 0x0006FBB8U, 0x005DB000U, 0x00029020U},
        0x005C5FACU, 0x003CEB0CU, 0x005E74F0U,
        0x005A861CU, 0x0024ADB8U, 0x005E6080U,
    },
    // North America Gold Edition, v0 (CTR-P-BMAE, title 0004000000137E00)
    {
        Nsmb2BuildRegion::NorthAmericaGold,
        0x0004000000137E00ULL,
        "CTR-P-BMAE",
        {{
            {0x001000E0U, 0xFACDF1FFU}, // .text
            {0x00150000U, 0xE1A04000U}, // .text
            {0x00200000U, 0xE5930088U}, // .text
            {0x002B0000U, 0xE59400C4U}, // .text
            {0x00360004U, 0xEB0001E0U}, // .text
            {0x00410004U, 0xE12FFF31U}, // .text
            {0x004C0000U, 0xE28F20ECU}, // .text
            {0x00540000U, 0xE1500001U}, // .text
            {0x0056CA4CU, 0x003D18A0U}, // .rodata
            {0x00599584U, 0x00562BB0U}, // .rodata
        }},
        {0x00100000U, 0x0046A51CU, 0x0056B000U, 0x0006FBB8U, 0x005DB000U, 0x00029020U},
        0x005C5FACU, 0x003CEAD4U, 0x005E74F0U,
        0x005A861CU, 0x0024AD88U, 0x005E6080U,
    },
    // Japan Gold Edition, v0 (CTR-P-BMAJ, title 0004000000137D00)
    {
        Nsmb2BuildRegion::JapanGold,
        0x0004000000137D00ULL,
        "CTR-P-BMAJ",
        {{
            {0x001000E0U, 0xFAC5F1FFU}, // .text
            {0x00150000U, 0xE59F50B8U}, // .text
            {0x00200000U, 0xE8BD8030U}, // .text
            {0x002B0000U, 0xE28DD07CU}, // .text
            {0x00360004U, 0xE2849C1AU}, // .text
            {0x00410004U, 0xE8BD8070U}, // .text
            {0x004C0000U, 0x006C6169U}, // .text
            {0x00540000U, 0xE1A03100U}, // .text
            {0x0056CA4CU, 0x003D1810U}, // .rodata
            {0x00599584U, 0x00562B20U}, // .rodata
        }},
        {0x00100000U, 0x0046A48CU, 0x0056B000U, 0x0006FBB8U, 0x005DB000U, 0x00029020U},
        0x005C5FACU, 0x003CEA44U, 0x005E74F0U,
        0x005A861CU, 0x0024AD78U, 0x005E6080U,
    },
    // Korea Gold Edition, v0 (CTR-P-BMAK, title 0004000000143300)
    {
        Nsmb2BuildRegion::KoreaGold,
        0x0004000000143300ULL,
        "CTR-P-BMAK",
        {{
            {0x001000E0U, 0xFA43F1FFU}, // .text
            {0x00150000U, 0x0059CA1CU}, // .text
            {0x00200000U, 0xE28D0010U}, // .text
            {0x002B0000U, 0xE5901000U}, // .text
            {0x00360004U, 0xE3100002U}, // .text
            {0x00410004U, 0xE3A00502U}, // .text
            {0x004C0000U, 0xE5801004U}, // .text
            {0x00540000U, 0xE3A0A00CU}, // .text
            {0x0056CA4CU, 0x003D1E4CU}, // .rodata
            {0x00599584U, 0x00563170U}, // .rodata
        }},
        {0x00100000U, 0x0046AADCU, 0x0056B000U, 0x0006FBB8U, 0x005DB000U, 0x00029020U},
        0x005C5FACU, 0x003CF080U, 0x005E74F0U,
        0x005A861CU, 0x0024AEC8U, 0x005E6080U,
    },
    // Taiwan Gold Edition, v0 (CTR-P-BMAW, title 0004000000143400)
    {
        Nsmb2BuildRegion::TaiwanGold,
        0x0004000000143400ULL,
        "CTR-P-BMAW",
        {{
            {0x001000E0U, 0xFA5CF1FFU}, // .text
            {0x00150000U, 0xE5C01000U}, // .text
            {0x00200000U, 0xED9F1A33U}, // .text
            {0x002B0000U, 0xE92D4070U}, // .text
            {0x00360004U, 0xE3A02017U}, // .text
            {0x00410004U, 0xEA000004U}, // .text
            {0x004C0000U, 0xE5802024U}, // .text
            {0x00540000U, 0xE7803002U}, // .text
            {0x0056CA4CU, 0x003D1E7CU}, // .rodata
            {0x00599584U, 0x005632D8U}, // .rodata
        }},
        {0x00100000U, 0x0046AC44U, 0x0056B000U, 0x0006FBB8U, 0x005DB000U, 0x00029020U},
        0x005C5FACU, 0x003CF0B0U, 0x005E74F0U,
        0x005A861CU, 0x0024AEF8U, 0x005E6080U,
    },
}};

[[nodiscard]] constexpr std::string_view Nsmb2BuildRegionName(Nsmb2BuildRegion region) noexcept {
    switch (region) {
    case Nsmb2BuildRegion::Europe:           return "Europe";
    case Nsmb2BuildRegion::NorthAmerica:     return "NorthAmerica";
    case Nsmb2BuildRegion::Japan:            return "Japan";
    case Nsmb2BuildRegion::Korea:            return "Korea";
    case Nsmb2BuildRegion::Taiwan:           return "Taiwan";
    case Nsmb2BuildRegion::EuropeSpecial:    return "EuropeSpecial";
    case Nsmb2BuildRegion::NorthAmericaGold: return "NorthAmericaGold";
    case Nsmb2BuildRegion::JapanGold:        return "JapanGold";
    case Nsmb2BuildRegion::KoreaGold:        return "KoreaGold";
    case Nsmb2BuildRegion::TaiwanGold:       return "TaiwanGold";
    default:                                 return "Unknown";
    }
}

[[nodiscard]] constexpr const Nsmb2BuildInfo* FindNsmb2BuildByTitleId(uint64_t titleId) noexcept {
    for (const auto& build : kNsmb2KnownBuilds) {
        if (build.TitleId == titleId) {
            return &build;
        }
    }
    return nullptr;
}

[[nodiscard]] constexpr bool IsNsmb2TitleId(uint64_t titleId) noexcept {
    return FindNsmb2BuildByTitleId(titleId) != nullptr;
}

template <typename Mem>
[[nodiscard]] inline StarboardCtr::SignatureProbeOutcome<Nsmb2BuildInfo>
ProbeNsmb2Build(const Mem& mem) noexcept {
    return StarboardCtr::ProbeBuildSignatures(mem, kNsmb2KnownBuilds);
}

template <typename Mem>
[[nodiscard]] inline const Nsmb2BuildInfo* DetectNsmb2Build(const Mem& mem) noexcept {
    return ProbeNsmb2Build(mem).Build;
}

// Compile-time invariants: immutable addresses, non-trivial words, 10/10
// pairwise build separation, unique regions/title IDs, and valid hook targets.
static_assert(StarboardCtr::ValidateBuildSignatureTable(kNsmb2KnownBuilds, 10U),
              "kNsmb2KnownBuilds must have valid immutable signatures with zero cross-build collisions");
static_assert([]() constexpr {
    for (size_t i = 0U; i < kNsmb2KnownBuilds.size(); ++i) {
        const auto& b = kNsmb2KnownBuilds[i];
        if (b.Region == Nsmb2BuildRegion::Unknown || b.TitleId == 0ULL ||
            !b.IsImmutableAddress(b.CourseSceneDrawVtableSlot) ||
            !b.IsImmutableAddress(b.CourseSceneDrawOrigPc) ||
            !b.IsDataAddress(b.CourseViewRectPtr)) {
            return false;
        }
        if (!b.IsImmutableAddress(b.TitleMenuDrawVtableSlot) ||
            !b.IsImmutableAddress(b.TitleMenuDrawOrigPc) ||
            !b.IsDataAddress(b.OpeningDemoMgrPtr)) {
            return false;
        }
        for (size_t j = i + 1U; j < kNsmb2KnownBuilds.size(); ++j) {
            if (b.Region == kNsmb2KnownBuilds[j].Region ||
                b.TitleId == kNsmb2KnownBuilds[j].TitleId) {
                return false;
            }
        }
    }
    return true;
}(), "kNsmb2KnownBuilds must have unique regions/title IDs and valid hook targets");

} // namespace StarboardTitle
