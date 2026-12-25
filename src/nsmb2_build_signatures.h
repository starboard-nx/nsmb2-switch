#pragma once

// Verified EUR / USA / JPN / KOR / TWN code.bin build signatures and ExHeader
// segment layouts for New Super Mario Bros. 2 (BIGRED, Nintendo EAD).
//
// All 10 signature words per build lie strictly inside immutable .text and
// .rodata segments (never mutable .data/.bss) and mismatch on all 10/10 words
// across every distinct regional pair (zero cross-region collisions). Unknown
// builds fail signature verification cleanly and are left untouched.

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
};

struct Nsmb2BuildInfo {
    Nsmb2BuildRegion Region = Nsmb2BuildRegion::Unknown;
    uint64_t TitleId = 0ULL;
    const char* ProductCode = "";
    std::array<std::array<uint32_t, 2>, 10> Words{};

    // ExHeader segment map (contiguous virtual addresses starting at 0x00100000).
    uint32_t TextAddress = 0U;
    uint32_t TextSize = 0U;
    uint32_t RodataAddress = 0U;
    uint32_t RodataSize = 0U;
    uint32_t DataAddress = 0U;
    uint32_t DataSize = 0U;

    // 16:9 foreground tilemap culling hook targets (verified across all 5
    // regional code.bin dumps, zero direct callers to CourseScene::draw):
    //   CourseSceneDrawVtableSlot: .rodata vtable slot holding CourseScene::draw
    //   CourseSceneDrawOrigPc:     .text entry of CourseScene::draw
    //   CourseViewRectPtr:         .data global holding the view-rect singleton
    //                              whose [ptr + 0x10..0x1C] is {L, T, R, B}.
    uint32_t CourseSceneDrawVtableSlot = 0U;
    uint32_t CourseSceneDrawOrigPc = 0U;
    uint32_t CourseViewRectPtr = 0U;

    // Optional Title Screen 3D logo scaling hook (ScTitleMenu::execute vtable slot ->
    // scales OpeningDemoMgr::sInstance + 0x2650 [slot 22 = title_logo.bcres] smoothly
    // to 0.75x BEFORE OpeningDemoMgr::calc evaluates bone matrices from frame 0!).
    // Zero on unverified regions.
    uint32_t TitleMenuDrawVtableSlot = 0U;
    uint32_t TitleMenuDrawOrigPc = 0U;
    uint32_t OpeningDemoMgrPtr = 0U;

    [[nodiscard]] constexpr bool IsImmutableAddress(uint32_t addr) const noexcept {
        if ((addr & 3U) != 0U) {
            return false;
        }
        const bool inText = TextSize >= 4U && addr >= TextAddress &&
                            (addr - TextAddress) <= (TextSize - 4U);
        const bool inRodata = RodataSize >= 4U && addr >= RodataAddress &&
                              (addr - RodataAddress) <= (RodataSize - 4U);
        return inText || inRodata;
    }

    [[nodiscard]] constexpr bool IsDataAddress(uint32_t addr) const noexcept {
        return (addr & 3U) == 0U && DataSize >= 4U && addr >= DataAddress &&
               (addr - DataAddress) <= (DataSize - 4U);
    }
};

inline constexpr std::array<Nsmb2BuildInfo, 5> kNsmb2KnownBuilds{{
    // Europe v0 (CTR-P-ABEP, title 000400000007AF00)
    {
        Nsmb2BuildRegion::Europe,
        0x000400000007AF00ULL,
        "CTR-P-ABEP",
        {{
            {0x001000E0U, 0xFA28F1FFU}, // .text
            {0x00150000U, 0x006A15B0U}, // .text
            {0x00200000U, 0xE2800F9FU}, // .text
            {0x002B0000U, 0xE2800020U}, // .text
            {0x00360000U, 0xE3A01000U}, // .text
            {0x00410000U, 0xEBF8358AU}, // .text
            {0x004C0000U, 0x00310EE8U}, // .text
            {0x00540000U, 0x0A000004U}, // .text
            {0x0056B968U, 0x0021F658U}, // .rodata
            {0x00598234U, 0x00561A78U}, // .rodata
        }},
        0x00100000U, 0x00469484U,
        0x0056A000U, 0x0006F5CCU,
        0x005DA000U, 0x00028F40U,
        0x005C4CACU, 0x003CE45CU, 0x005E64C0U,
        0x005A731CU, 0x0024AEA0U, 0x005E5080U,
    },
    // North America v0 (CTR-P-ABEE, title 000400000007AE00)
    {
        Nsmb2BuildRegion::NorthAmerica,
        0x000400000007AE00ULL,
        "CTR-P-ABEE",
        {{
            {0x001000E0U, 0xFA66F1FFU}, // .text
            {0x00150000U, 0xE1A00006U}, // .text
            {0x00200000U, 0xE2800F5AU}, // .text
            {0x002B0000U, 0xE2400014U}, // .text
            {0x00360000U, 0xE59014C0U}, // .text
            {0x00410000U, 0xE3510009U}, // .text
            {0x004C0000U, 0x006067F0U}, // .text
            {0x00540000U, 0xE5953414U}, // .text
            {0x0056B968U, 0x0021F628U}, // .rodata
            {0x00598234U, 0x00561A48U}, // .rodata
        }},
        0x00100000U, 0x00469454U,
        0x0056A000U, 0x0006F5CCU,
        0x005DA000U, 0x00028F40U,
        0x005C4CACU, 0x003CE42CU, 0x005E64C0U,
    },
    // Japan v0 (CTR-P-ABEJ, title 000400000007AD00)
    {
        Nsmb2BuildRegion::Japan,
        0x000400000007AD00ULL,
        "CTR-P-ABEJ",
        {{
            {0x001000E0U, 0xFA5EF1FFU}, // .text
            {0x00150000U, 0xE3100001U}, // .text
            {0x00200000U, 0xE2800F43U}, // .text
            {0x002B0000U, 0xE8BD4010U}, // .text
            {0x00360000U, 0xE1A00004U}, // .text
            {0x00410000U, 0xE3A01000U}, // .text
            {0x004C0000U, 0x00310EA0U}, // .text
            {0x00540000U, 0xE5902000U}, // .text
            {0x0056B968U, 0x0021F618U}, // .rodata
            {0x00598234U, 0x005619B8U}, // .rodata
        }},
        0x00100000U, 0x004693C4U,
        0x0056A000U, 0x0006F5CCU,
        0x005DA000U, 0x00028F40U,
        0x005C4CACU, 0x003CE39CU, 0x005E64C0U,
    },
    // Korea v0 (CTR-P-ABEK, title 00040000000B8900)
    {
        Nsmb2BuildRegion::Korea,
        0x00040000000B8900ULL,
        "CTR-P-ABEK",
        {{
            {0x001000E0U, 0xFA44F1FFU}, // .text
            {0x00150000U, 0xEBFF14BBU}, // .text
            {0x00200000U, 0xE2840B05U}, // .text
            {0x002B0000U, 0xEB07C2C1U}, // .text
            {0x00360000U, 0xE3A05000U}, // .text
            {0x00410000U, 0x00572778U}, // .text
            {0x004C0000U, 0xE2802008U}, // .text
            {0x00540000U, 0xE1510000U}, // .text
            {0x0056B968U, 0x0021F7F0U}, // .rodata
            {0x00598234U, 0x0045FD24U}, // .rodata
        }},
        0x00100000U, 0x00469D84U,
        0x0056A000U, 0x0006F754U,
        0x005DA000U, 0x00028F78U,
        0x005C4E2CU, 0x003CEB50U, 0x005E64C0U,
    },
    // Taiwan v0 (CTR-P-ABEW, title 00040000000B8A00)
    {
        Nsmb2BuildRegion::Taiwan,
        0x00040000000B8A00ULL,
        "CTR-P-ABEW",
        {{
            {0x001000E0U, 0xFA3BF1FFU}, // .text
            {0x00150000U, 0x0A00000AU}, // .text
            {0x00200000U, 0xE1A01000U}, // .text
            {0x002B0000U, 0xE28000A4U}, // .text
            {0x00360000U, 0xE35C0009U}, // .text
            {0x00410000U, 0xE3A00002U}, // .text
            {0x004C0000U, 0x6F6B5F73U}, // .text
            {0x00540000U, 0xE59DC000U}, // .text
            {0x0056B968U, 0x0021F824U}, // .rodata
            {0x00598234U, 0x0045FE80U}, // .rodata
        }},
        0x00100000U, 0x00469EF4U,
        0x0056A000U, 0x0006F754U,
        0x005DA000U, 0x00028F78U,
        0x005C4E2CU, 0x003CEB88U, 0x005E64C0U,
    },
}};

[[nodiscard]] constexpr std::string_view Nsmb2BuildRegionName(Nsmb2BuildRegion region) noexcept {
    switch (region) {
    case Nsmb2BuildRegion::Europe:       return "Europe";
    case Nsmb2BuildRegion::NorthAmerica: return "NorthAmerica";
    case Nsmb2BuildRegion::Japan:        return "Japan";
    case Nsmb2BuildRegion::Korea:        return "Korea";
    case Nsmb2BuildRegion::Taiwan:       return "Taiwan";
    default:                             return "Unknown";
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
[[nodiscard]] inline const Nsmb2BuildInfo* DetectNsmb2Build(const Mem& mem) noexcept {
    for (const auto& build : kNsmb2KnownBuilds) {
        bool match = true;
        for (const auto& [addr, expected] : build.Words) {
            uint32_t actual = 0U;
            if (!mem.Read32(addr, &actual) || actual != expected) {
                match = false;
                break;
            }
        }
        if (match) {
            return &build;
        }
    }
    return nullptr;
}

// Compile-time invariants: immutable addresses, non-trivial words, unique
// regions/title IDs, and zero cross-region collisions across all 5 builds.
static_assert([]() constexpr {
    for (size_t i = 0U; i < kNsmb2KnownBuilds.size(); ++i) {
        const auto& b = kNsmb2KnownBuilds[i];
        if (b.Region == Nsmb2BuildRegion::Unknown || b.TitleId == 0ULL) {
            return false;
        }
        if (!b.IsImmutableAddress(b.CourseSceneDrawVtableSlot) ||
            !b.IsImmutableAddress(b.CourseSceneDrawOrigPc) ||
            !b.IsDataAddress(b.CourseViewRectPtr)) {
            return false;
        }
        for (size_t w = 0U; w < b.Words.size(); ++w) {
            const uint32_t addr = b.Words[w][0];
            const uint32_t word = b.Words[w][1];
            if (!b.IsImmutableAddress(addr) || word == 0U || word == 0xFFFFFFFFU) {
                return false;
            }
            if (w > 0U && addr <= b.Words[w - 1U][0]) {
                return false;
            }
        }
        for (size_t j = i + 1U; j < kNsmb2KnownBuilds.size(); ++j) {
            const auto& other = kNsmb2KnownBuilds[j];
            if (b.Region == other.Region || b.TitleId == other.TitleId) {
                return false;
            }
            size_t diffs = 0U;
            for (size_t w = 0U; w < b.Words.size(); ++w) {
                if (b.Words[w][0] != other.Words[w][0] || b.Words[w][1] != other.Words[w][1]) {
                    ++diffs;
                }
            }
            if (diffs == 0U) {
                return false;
            }
        }
    }
    return true;
}(), "kNsmb2KnownBuilds must have valid immutable signatures with zero cross-region collisions");

} // namespace StarboardTitle
