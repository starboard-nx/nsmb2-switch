#include "fast/backends/gfx_deko3d_pica_pipeline.h"
#include "fast/backends/gfx_deko3d_pica_plan.h"
#include "nsmb2_boot_romfs.h"
#include "nsmb2_build_signatures.h"
#include "nsmb2_cheats.h"
#include "nsmb2_coin_rush_layout.h"
#include "nsmb2_coop_signatures.h"
#include "nsmb2_door_stick_icon.h"
#include "nsmb2_dynamic_atlas_subtiles.h"
#include "nsmb2_extra_fragment_states.h"
#include "nsmb2_file_select_layout.h"
#include "nsmb2_runtime_hooks.h"
#include "nsmb2_star_coin_slots.h"
#include "nsmb2_title_hooks.h"
#include "nsmb2_ui_guest_state.h"
#include "nsmb2_ui_i18n.h"
#include "sm3dl_native_settings_menu.h"
#include "starboard_config_defaults.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>

namespace {

using namespace StarboardTitle;
using Sm3dlNativeGame::CtrTitleProfile;
using Sm3dlNativeGame::LowerScreenAutoAction;

int gFailures = 0;

void Require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++gFailures;
    }
}

struct FakeMemory {
    std::unordered_map<uint32_t, uint32_t> Words;
    uint64_t Reads = 0U;

    void PutU32(uint32_t addr, uint32_t value) { Words[addr] = value; }

    [[nodiscard]] bool Read32(uint32_t addr, uint32_t* out) const noexcept {
        const auto it = Words.find(addr);
        if (it == Words.end()) {
            return false;
        }
        *out = it->second;
        return true;
    }

    [[nodiscard]] StarboardCtr::TitleCheatMemory AsBridge() noexcept {
        StarboardCtr::TitleCheatMemory bridge{};
        bridge.Context = this;
        bridge.Read32Fn = [](void* ctx, uint32_t addr, uint32_t* out) noexcept {
            auto* self = static_cast<FakeMemory*>(ctx);
            ++self->Reads;
            return self->Read32(addr, out);
        };
        return bridge;
    }
};

struct DrawRect {
    float Left = 0.0F;
    float Top = 0.0F;
    float Right = 0.0F;
    float Bottom = 0.0F;
    uint16_t TexW = 0U;
    uint16_t TexH = 0U;

    [[nodiscard]] constexpr float Width() const noexcept { return Right - Left; }
    [[nodiscard]] constexpr float Height() const noexcept { return Bottom - Top; }
};

constexpr float kFilterTol = 2.5F;

[[nodiscard]] int MatchUpperRegion(const CtrTitleProfile& p, const DrawRect& d,
                                   bool lowerHudPresent,
                                   uint8_t upperProbeMask = 0U) noexcept {
    const float w = d.Width();
    const float h = d.Height();
    for (uint8_t i = 0U; i < p.UpperHudRegionCount; ++i) {
        const auto& r = p.UpperHudRegions[i];
        if (r.RequireUpperProbeMask != 0U &&
            (upperProbeMask & r.RequireUpperProbeMask) != r.RequireUpperProbeMask) {
            continue;
        }
        if (r.ExcludeUpperProbeMask != 0U &&
            (upperProbeMask & r.ExcludeUpperProbeMask) != 0U) {
            continue;
        }
        if (r.RequireLowerHudPresent && !lowerHudPresent) {
            continue;
        }
        if (r.RequiredTextureWidth != 0U && d.TexW != r.RequiredTextureWidth) {
            continue;
        }
        if (r.RequiredTextureHeight != 0U && d.TexH != r.RequiredTextureHeight) {
            continue;
        }
        if (r.MinRight > 0.0F && d.Right < r.MinRight) {
            continue;
        }
        const float padL = (r.OffscreenSlideMargin > 0.0F && d.Left < 0.0F) ? r.OffscreenSlideMargin : 0.0F;
        const float padT = (r.OffscreenSlideMargin > 0.0F && d.Top < 0.0F) ? r.OffscreenSlideMargin : 0.0F;
        const float padR = (r.OffscreenSlideMargin > 0.0F && d.Right > 320.0F) ? r.OffscreenSlideMargin : 0.0F;
        const float padB = (r.OffscreenSlideMargin > 0.0F && d.Bottom > 240.0F) ? r.OffscreenSlideMargin : 0.0F;
        if (d.Left >= r.SrcLeft - kFilterTol - padL && d.Right <= r.SrcRight + kFilterTol + padR &&
            d.Top >= r.SrcTop - kFilterTol - padT && d.Bottom <= r.SrcBottom + kFilterTol + padB &&
            w >= r.MinDrawWidth && w <= r.MaxDrawWidth &&
            h >= r.MinDrawHeight && h <= r.MaxDrawHeight) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

[[nodiscard]] int MatchLowerRegion(const CtrTitleProfile& p, const DrawRect& d,
                                   bool hudPresenceActive,
                                   uint8_t matchedMask = 0xFFU) noexcept {
    const float w = d.Width();
    const float h = d.Height();
    const uint8_t effMask = (matchedMask == 0xFFU)
                                ? (hudPresenceActive ? uint8_t{1U} : uint8_t{0U})
                                : matchedMask;
    for (uint8_t i = 0U; i < p.LowerHudRegionCount; ++i) {
        const auto& r = p.LowerHudRegions[i];
        if (r.RequireHudPresence && !hudPresenceActive) {
            continue;
        }
        if (r.RequireMatchedRegionMask != 0U &&
            (effMask & r.RequireMatchedRegionMask) != r.RequireMatchedRegionMask) {
            continue;
        }
        if (r.RequiredTextureWidth != 0U && d.TexW != r.RequiredTextureWidth) {
            continue;
        }
        if (r.RequiredTextureHeight != 0U && d.TexH != r.RequiredTextureHeight) {
            continue;
        }
        if (r.MinRight > 0.0F && d.Right < r.MinRight) {
            continue;
        }
        const float padL = (r.OffscreenSlideMargin > 0.0F && d.Left < 0.0F) ? r.OffscreenSlideMargin : 0.0F;
        const float padT = (r.OffscreenSlideMargin > 0.0F && d.Top < 0.0F) ? r.OffscreenSlideMargin : 0.0F;
        const float padR = (r.OffscreenSlideMargin > 0.0F && d.Right > 320.0F) ? r.OffscreenSlideMargin : 0.0F;
        const float padB = (r.OffscreenSlideMargin > 0.0F && d.Bottom > 240.0F) ? r.OffscreenSlideMargin : 0.0F;
        if (d.Left >= r.SrcLeft - kFilterTol - padL && d.Right <= r.SrcRight + kFilterTol + padR &&
            d.Top >= r.SrcTop - kFilterTol - padT && d.Bottom <= r.SrcBottom + kFilterTol + padB &&
            w >= r.MinDrawWidth && w <= r.MaxDrawWidth &&
            h >= r.MinDrawHeight && h <= r.MaxDrawHeight) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

[[nodiscard]] int ClassifyLowerAutoMode(const CtrTitleProfile& p, uint32_t totalDraws,
                                        std::span<const DrawRect> draws) noexcept {
    bool hudMatched = false;
    uint8_t matchedMask = 0U;
    for (const auto& d : draws) {
        const int idx = MatchLowerRegion(p, d, hudMatched, matchedMask);
        if (idx >= 0) {
            matchedMask = static_cast<uint8_t>(matchedMask | (1U << static_cast<uint8_t>(idx)));
            if (p.LowerHudRegions[static_cast<size_t>(idx)].CountsForHudPresence) {
                hudMatched = true;
            }
        }
    }
    for (uint8_t i = 0U; i < p.LowerAutoModeRuleCount; ++i) {
        const auto& rule = p.LowerAutoModeRules[i];
        if (!rule.Valid()) {
            continue;
        }
        if (rule.RequireNoLowerHudMatch && hudMatched) {
            continue;
        }
        if (totalDraws < rule.MinTexturedDraws || totalDraws > rule.MaxTexturedDraws) {
            continue;
        }
        const bool needsProbe = rule.HasProbeRect() || rule.RequiredTextureWidth != 0U ||
                                rule.RequiredTextureHeight != 0U;
        bool probeHit = !needsProbe;
        if (needsProbe) {
            for (const auto& d : draws) {
                if (rule.RequiredTextureWidth != 0U && d.TexW != rule.RequiredTextureWidth) {
                    continue;
                }
                if (rule.RequiredTextureHeight != 0U && d.TexH != rule.RequiredTextureHeight) {
                    continue;
                }
                if (rule.HasProbeRect()) {
                    if (d.Left < rule.ProbeLeft - kFilterTol ||
                        d.Right > rule.ProbeRight + kFilterTol ||
                        d.Top < rule.ProbeTop - kFilterTol ||
                        d.Bottom > rule.ProbeBottom + kFilterTol ||
                        d.Width() > rule.MaxProbeDrawWidth ||
                        d.Height() > rule.MaxProbeDrawHeight) {
                        continue;
                    }
                }
                probeHit = true;
                break;
            }
        }
        if (probeHit) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void TestIdentityAndHooks() {
    StarboardTitle::RegisterTitleHooks();
    const auto& hooks = StarboardCtr::GetTitleHooks();
    Require(hooks.Identity.Slug == "nsmb2", "slug should be nsmb2");
    Require(hooks.Identity.DisplayName == "New Super Mario Bros. 2",
            "display name should be New Super Mario Bros. 2");
    Require(hooks.Identity.SwitchRootDir == "sdmc:/switch/nsmb2",
            "switch root dir should be sdmc:/switch/nsmb2");
    Require(hooks.Identity.NroFilename == "nsmb2.nro",
            "nro filename should be nsmb2.nro");
    Require(hooks.Identity.PluginFilename == "nsmb2_title_aot.so",
            "plugin filename should be nsmb2_title_aot.so");
    Require(hooks.Identity.ProcessManifestFilename == "nsmb2_native_process_manifest.json",
            "process manifest filename should be nsmb2_native_process_manifest.json");
    Require(hooks.Identity.GameFontArchive.empty(),
            "game font archive should be empty on Day-1 bringup");
    Require(hooks.Identity.GameFontArchives().empty(),
            "game font archive fallbacks should be empty on Day-1 bringup");
    Require(hooks.Native60Hz, "NSMB2 runs natively at 60 Hz");
    Require(!hooks.EnableRightEyeSkip, "right eye skip starts disabled for Day-1 bringup");
    Require(!hooks.EnableWidescreenFrustum, "widescreen frustum starts disabled for 2D bringup");
    Require(!hooks.UseNw4cViewMatrixUniforms,
            "NW4C view matrix uniforms stay off until camera rows are verified");
    Require(!hooks.ShowMotionSettings, "gyro aiming motion settings should be hidden for NSMB2");
    Require(hooks.ShowMiiSettings, "Mii settings should be shown for NSMB2 Coin Rush");
    Require(hooks.DefaultPostBloomOff && hooks.DefaultPostAoOff,
            "NSMB2 Settings > Reset must keep crisp grade defaults (post_bloom=0, post_ao=0)");
    Require(hooks.UpscaleUnmipmappedWorldTextures,
            "NSMB2 must opt in to async 2D-world smart texture upscaling");
    Require(hooks.GpuScaleForceWorldTextures,
            "NSMB2 must opt in to Maxwell GPU 2x ScaleForce world & dynamic-atlas upscaling");
    Require(hooks.DefaultDeko3dMsaa == 2U,
            "NSMB2 must default to Tegra X1 GM20B hardware 2x MSAA (docked & handheld) for locked 60 FPS");
    Require(std::fabs(hooks.InitialDockedDrsScale - 3.0F) < 1e-5F,
            "NSMB2 must start docked DRS at 3.0F for smooth zero-hitch boot climb");
    Require(Fast::Deko3d::ResolveDeko3dMsaaSamples(hooks.DefaultDeko3dMsaa, true, false) == 2U &&
                Fast::Deko3d::ResolveDeko3dMsaaSamples(hooks.DefaultDeko3dMsaa, false, false) == 2U,
            "DefaultDeko3dMsaa = 2U must resolve to 2x MSAA in both docked and handheld modes");
    Require(!Fast::Deko3d::PicaPostFxaaActiveForTarget(true, true, 0.0F, 4.5F, 4.5F, 4U) &&
                !Fast::Deko3d::PicaPostFxaaActiveForTarget(true, true, 0.0F, 4.5F, 4.5F, 2U) &&
                !Fast::Deko3d::PicaPostFxaaActiveForTarget(true, true, 0.0F, 3.0F, 3.0F, 2U) &&
                Fast::Deko3d::PicaPostFxaaActiveForTarget(true, true, 0.0F, 4.5F, 4.5F, 1U),
            "NSMB2 MSAA targets (2x default / 4x optional) must auto-disable FXAA while keeping fxaa=1 fallback at 1x");
    Require(hooks.BuildVirtualRomFsFiles != nullptr &&
                hooks.PlanBootRomFsWarmRanges != nullptr,
            "NSMB2 must wire both BuildVirtualRomFsFiles (sync <= 4 MiB) and PlanBootRomFsWarmRanges (async)");
    Require(hooks.InstallGraphicsDefaults != nullptr,
            "NSMB2 must wire InstallGraphicsDefaults for one-time Switch SD graphics migration");
    Require(hooks.DefaultConfigFiles.size() == 8U,
            "NSMB2 DefaultConfigFiles must seed all 8 v5 zero-hitch 4K graphics defaults");
    const auto findDefaultConfig = [&](std::string_view name) -> std::optional<std::string_view> {
        for (const auto& entry : hooks.DefaultConfigFiles) {
            if (entry.Filename == name) {
                return entry.Contents;
            }
        }
        return std::nullopt;
    };
    Require(findDefaultConfig("post_tune") ==
                    std::optional<std::string_view>(
                        "look=neutral ev=-0.04 gamma=1.05 sat=0.02 vib=0.18 cas=0.0 casfar=0.0\n") &&
                findDefaultConfig("fxaa") == std::optional<std::string_view>("1\n") &&
                findDefaultConfig("deko3d_aniso") == std::optional<std::string_view>("8\n") &&
                findDefaultConfig("hd_texture_max_dim") == std::optional<std::string_view>("2048\n") &&
                findDefaultConfig("deko3d_early_submit") == std::optional<std::string_view>("40\n") &&
                findDefaultConfig("post_grade") == std::optional<std::string_view>("1\n") &&
                findDefaultConfig("post_ao") == std::optional<std::string_view>("0\n") &&
                findDefaultConfig("post_bloom") == std::optional<std::string_view>("0\n") &&
                !findDefaultConfig("gl_texture_budget_mb").has_value(),
            "NSMB2 DefaultConfigFiles must seed Wave 13G fxaa=1, 4K-matched neutral post_tune, aniso=8, hd_texture_max_dim=2048, deko3d_early_submit=64, crisp grade, and must NOT hardcode gl_texture_budget_mb");
    const Fast::Deko3d::PicaPostTuning parsedTune =
        Fast::Deko3d::ParsePicaPostTuning(kNsmb2DefaultPostTune);
    Require(std::fabs(parsedTune.Exposure - std::exp2(-0.04F)) < 1e-4F &&
                std::fabs(parsedTune.Gamma - 1.05F) < 1e-5F &&
                std::fabs(parsedTune.Saturation - 0.02F) < 1e-5F &&
                std::fabs(parsedTune.Vibrance - 0.18F) < 1e-5F &&
                std::fabs(parsedTune.LightroomStrength - 0.0F) < 1e-5F &&
                std::fabs(parsedTune.Lift - 1.0F) < 1e-5F &&
                std::fabs(parsedTune.SharpenStrength - 0.0F) < 1e-5F &&
                std::fabs(parsedTune.CasFarFade - 0.0F) < 1e-5F &&
                std::fabs(parsedTune.EdgeAa - 0.0F) < 1e-5F &&
                !parsedTune.MsaaEdgeAaOverride,
            "kNsmb2DefaultPostTune must parse to Wave 13G neutral 4K-matched grade with cas=0.0, casfar=0.0, and msaa_edgeaa=0");
    Require(Fast::Deko3d::IsPicaPostGradeNonIdentity(parsedTune, /*bloomMode=*/false) &&
                !Fast::Deko3d::ShouldEnablePicaMsaaEdgeAa(2U, parsedTune) &&
                Fast::Deko3d::CanUseFastMsaa2xResolveGradePass(
                    /*useFusedMsaa2x=*/true, /*grade=*/true,
                    /*sharpen=*/parsedTune.SharpenStrength > 0.0F,
                    /*bloomPost=*/false, /*aoRendered=*/false,
                    /*wantEdgeAa=*/Fast::Deko3d::ShouldEnablePicaMsaaEdgeAa(2U, parsedTune),
                    /*wantDepthCas=*/parsedTune.SharpenStrength > 0.0F && parsedTune.CasFarFade > 0.0F,
                    /*lightroomActive=*/false, /*hasFastShader=*/true),
            "Wave 13G default post_tune must preserve the 9-GPR scanout_resolve_grade_msaa fast path on 2x MSAA");
    {
        Fast::Deko3d::PicaScanoutPostParams msaa4Params{};
        Fast::Deko3d::EnablePicaScanoutPostEdgeAa(msaa4Params, parsedTune, 4U);
        Fast::Deko3d::PicaScanoutPostParams msaa2Params{};
        Fast::Deko3d::EnablePicaScanoutPostEdgeAa(msaa2Params, parsedTune, 2U);
        Fast::Deko3d::PicaScanoutPostParams singleSampleParams{};
        Fast::Deko3d::EnablePicaScanoutPostEdgeAa(singleSampleParams, parsedTune, 1U);
        Require(std::fabs(msaa4Params.EdgeAa - 0.0F) < 1e-5F &&
                    std::fabs(msaa2Params.EdgeAa - 0.0F) < 1e-5F &&
                    std::fabs(singleSampleParams.EdgeAa - 0.0F) < 1e-5F,
                "kNsmb2DefaultPostTune must keep EdgeAA off across 4x/2x/1x targets for crisp 2x MSAA resolve");
    }
    Require(hooks.DspHaptics.size() == 97U,
            "NSMB2 must register all 97 bit-exact HD Rumble DSP rules");
    Require(hooks.DspMusicWaveHashes.size() == 2U,
            "NSMB2 must register both hurry-up music wave hashes");
    Require(hooks.CutsceneSkip.Enabled() && hooks.CutsceneSkip.ConsumePlusWhileActive &&
                hooks.CutsceneSkip.HiddenUntilPressed &&
                hooks.CutsceneSkip.AccentRgba32 == StarboardCtr::kCutsceneSkipAccentWarmGold,
            "NSMB2 CutsceneSkip must wire unified HiddenUntilPressed in warm Mario gold");
    Require(hooks.IsGameplayHapticsSuppressed != nullptr,
            "NSMB2 must wire gameplay haptics suppression callback");
    Require(hooks.Settings.OnSettingChanged != nullptr,
            "settings change callback should be registered");
    Require(hooks.Settings.TranslateText != nullptr,
            "title settings translator should be registered");
    Require(hooks.Settings.TranslateText("Two-player co-op", "en") == nullptr,
            "English lookup should pass through");
    Require(hooks.Settings.TranslateText("Two-player co-op", "zh-Hant") != nullptr &&
                std::string_view(hooks.Settings.TranslateText("Two-player co-op", "zh-Hant")) ==
                    "\xE9\x9B\x99\xE4\xBA\xBA\xE5\x90\x88\xE4\xBD\x9C\xE6\xA8\xA1\xE5\xBC\x8F",
            "zh-Hant lookup must translate Two-player co-op cleanly");
    Require(hooks.Settings.TranslateText(
                "Mario & Luigi local co-op (connect 2 controllers via Co-op Play)", "zh-Hant") != nullptr,
            "zh-Hant lookup must translate co-op description");
    for (size_t i = 1U; i < hooks.DspHaptics.size(); ++i) {
        Require(hooks.DspHaptics[i - 1U].WaveformHash < hooks.DspHaptics[i].WaveformHash,
                "kNsmb2DspHaptics must be strictly ascending with zero duplicates");
    }
    for (size_t i = 1U; i < hooks.DspMusicWaveHashes.size(); ++i) {
        Require(hooks.DspMusicWaveHashes[i - 1U] < hooks.DspMusicWaveHashes[i],
                "kNsmb2DspMusicWaveHashes must be strictly ascending with zero duplicates");
    }
}

void TestBuildSignaturesAllRegions() {
    constexpr std::array<Nsmb2BuildRegion, 10> kExpectedRegions{{
        Nsmb2BuildRegion::Europe,
        Nsmb2BuildRegion::NorthAmerica,
        Nsmb2BuildRegion::Japan,
        Nsmb2BuildRegion::Korea,
        Nsmb2BuildRegion::Taiwan,
        Nsmb2BuildRegion::EuropeSpecial,
        Nsmb2BuildRegion::NorthAmericaGold,
        Nsmb2BuildRegion::JapanGold,
        Nsmb2BuildRegion::KoreaGold,
        Nsmb2BuildRegion::TaiwanGold,
    }};
    constexpr std::array<uint64_t, 10> kExpectedTitleIds{{
        0x000400000007AF00ULL,
        0x000400000007AE00ULL,
        0x000400000007AD00ULL,
        0x00040000000B8900ULL,
        0x00040000000B8A00ULL,
        0x0004000000137F00ULL,
        0x0004000000137E00ULL,
        0x0004000000137D00ULL,
        0x0004000000143300ULL,
        0x0004000000143400ULL,
    }};

    Require(kNsmb2KnownBuilds.size() == 10U,
            "all 10 worldwide NSMB2 builds (5 Standard + 5 Gold/Special) should be listed");
    Require(!IsNsmb2TitleId(0x00040000001BFB00ULL), "non-NSMB2 title ID must not match");
    Require(Nsmb2BuildRegionName(Nsmb2BuildRegion::Unknown) == "Unknown",
            "unknown build region name should be Unknown");

    for (size_t i = 0U; i < kNsmb2KnownBuilds.size(); ++i) {
        const auto& build = kNsmb2KnownBuilds[i];
        Require(build.Region == kExpectedRegions[i],
                "build order should be 5 Standard (EU/US/JP/KR/TW) + 5 Gold/Special (EU/US/JP/KR/TW)");
        Require(build.TitleId == kExpectedTitleIds[i], "build title ID should match region/edition");
        Require(IsNsmb2TitleId(build.TitleId), "regional title ID should be recognized");
        Require(FindNsmb2BuildByTitleId(build.TitleId) == &build,
                "FindNsmb2BuildByTitleId should resolve exact build entry");
        Require(!Nsmb2BuildRegionName(build.Region).empty() &&
                    Nsmb2BuildRegionName(build.Region) != "Unknown",
                "known region name should be non-empty");

        // All 10 signature words must sit in immutable .text/.rodata.
        for (const auto& [addr, word] : build.Words) {
            Require(build.IsImmutableAddress(addr),
                    "every NSMB2 signature word must be inside immutable .text/.rodata");
            Require(word != 0U && word != 0xFFFFFFFFU,
                    "signature word must be non-trivial");
        }
        // Boundary and overflow checks on IsImmutableAddress.
        Require(!build.IsImmutableAddress(build.Segments.DataAddress),
                "mutable .data must never count as immutable");
        Require(!build.IsImmutableAddress(build.Segments.TextAddress + 1U),
                "unaligned address must not count as immutable");
        Require(!build.IsImmutableAddress(build.Segments.TextAddress + build.Segments.TextSize),
                "end-of-.text boundary must not count as immutable");
        Require(!build.IsImmutableAddress(0xFFFFFFFCU),
                "high wraparound address must not count as immutable");

        // Exact detection via direct memory and via TitleCheatMemory bridge.
        FakeMemory mem;
        for (const auto& [addr, word] : build.Words) {
            mem.PutU32(addr, word);
        }
        const auto* detected = DetectNsmb2Build(mem);
        Require(detected == &build, "DetectNsmb2Build must detect exact regional build");

        const auto bridge = mem.AsBridge();
        const auto* detectedBridge = DetectNsmb2Build(bridge);
        Require(detectedBridge == &build,
                "DetectNsmb2Build must work through TitleCheatMemory bridge");
        Require(mem.Reads >= 10U, "signature verification should read signature words");

        // Zero cross-region collisions: verify every other region mismatches on all 10 words.
        for (size_t j = 0U; j < kNsmb2KnownBuilds.size(); ++j) {
            if (i == j) {
                continue;
            }
            const auto& other = kNsmb2KnownBuilds[j];
            size_t mismatches = 0U;
            for (const auto& [addr, expected] : other.Words) {
                uint32_t actual = 0U;
                if (!mem.Read32(addr, &actual) || actual != expected) {
                    ++mismatches;
                }
            }
            Require(mismatches == 10U,
                    "every distinct NSMB2 regional pair must mismatch on all 10 signature words");
        }

        // Single-bit mutation on ANY of the 10 words must reject cleanly.
        for (size_t w = 0U; w < build.Words.size(); ++w) {
            FakeMemory mutated = mem;
            const uint32_t addr = build.Words[w][0];
            mutated.PutU32(addr, build.Words[w][1] ^ 0x00000001U);
            Require(DetectNsmb2Build(mutated) == nullptr,
                    "single-bit signature mismatch must fail NSMB2 build detection");
        }

        // Unmapped word must report Unreadable (not Mismatch) and reject detection.
        FakeMemory partial = mem;
        partial.Words.erase(build.Words[9][0]);
        const auto partialOutcome = ProbeNsmb2Build(partial);
        Require(partialOutcome.Status == StarboardCtr::SignatureProbeStatus::Unreadable &&
                    partialOutcome.Build == nullptr && DetectNsmb2Build(partial) == nullptr,
                "unmapped signature word must report Unreadable and fail NSMB2 build detection");
    }
}

void TestProfileAndLayoutBounds() {
    const auto& hooks = StarboardCtr::GetTitleHooks();
    const auto profile = hooks.SelectProfile(0x000400000007AF00ULL);

    Require(profile.Name == "nsmb2", "profile name should be nsmb2");
    Require(!profile.SingleScreen, "Day-1 bringup starts in dual-screen PiP mode");
    Require(profile.WidescreenUpperScreen, "NSMB2 should run in true 16:9 widescreen");
    Require(profile.FilterSkipsRightEye,
            "NSMB2 must set FilterSkipsRightEye=true to eliminate World Map/Title/Pause/Wipe right-eye spikes");
    Require(profile.BottomScreenPictureInPicture, "lower screen PiP should be enabled");
    Require(profile.BottomScreenCenteredOverlay, "centered overlay mode should be configured");
    Require(!profile.BottomScreenAutoHideAfterBoot,
            "NSMBUD UI disables legacy boot hijack so LowerAutoModeRules + SuppressAutoModal govern Frame 1");
    Require(profile.BottomScreenOverlayMinBootDraws == 0xFFFFFFFFU,
            "legacy boot auto-open must stay disabled from Frame 1");
    Require(profile.StubUnknownServices, "unknown CTR services should auto-stub");
    Require(!profile.ZlZrAsShoulders,
            "ZlZrAsShoulders=false keeps Switch L/R and ZL/ZR 1:1 by label while OnMidFramePre mirrors ZR -> R");
    Require(profile.ForegroundSpinSlices == 8U, "foreground spin slices should be 8");
    Require(profile.AsyncBackgroundFileReads,
            "NSMB2 should offload background thread RomFS reads to avoid live SD stalls");
    Require(profile.CornerMinimap.HasCrop(), "World Map corner minimap crop should be valid");
    Require(profile.OverlayModalDarkRim,
            "modals must use dark rim so black fades and native metal bezels never show an orange frame");
    Require(profile.UpperHudRegionCount == 16U,
            "profile should register 10 relocated/suppressed + 4 pause-suppress + 2 2P-underline UpperHudRegions");
    Require(profile.UpperDrawProbeCount == 5U,
            "profile should register 5 UpperDrawProbes (PauseTop_00 + MapSceneTop_00 + Course Timer + PackSelect/Shop L-bar + Coin Rush P_CoinTitleC_00)");
    Require(profile.UpperHudRegions[2].Action == Sm3dlNativeGame::UpperHudAction::Suppress &&
                profile.UpperHudRegions[2].SrcTop <= 196.0F &&
                profile.UpperHudRegions[2].SrcBottom >= 292.0F &&
                profile.UpperHudRegions[12].Action == Sm3dlNativeGame::UpperHudAction::Suppress &&
                profile.UpperHudRegions[12].SrcTop <= 196.0F &&
                profile.UpperHudRegions[12].SrcBottom >= 292.0F &&
                !profile.UpperHudRegions[12].RequireLowerHudPresent &&
                profile.UpperHudRegions[12].ExcludeUpperProbeMask == ((1U << 1U) | (1U << 4U)),
            "Native PlayScenePMeterTop_00 (Regions 2 & 12) must widen suppression past y=292 for slide-in & Pause while excluding World Map and Coin Rush");
    Require(std::fabs(profile.UpperHudRegions[6].Scale - 0.55F) < 0.01F &&
                std::fabs(profile.UpperHudRegions[6].TargetX - 400.0F) < 0.01F &&
                std::fabs(profile.UpperHudRegions[6].TargetY - 240.0F) < 0.01F &&
                profile.UpperHudRegions[6].OffscreenSlideMargin >= 40.0F,
            "Total Coin ribbon must be 0.55F, flush bottom-right at (400,240), and keep slide margin");
    Require(profile.UpperHudRegions[3].HideWithHud &&
                profile.UpperHudRegions[4].HideWithHud &&
                profile.UpperHudRegions[5].HideWithHud &&
                profile.UpperHudRegions[6].HideWithHud &&
                profile.UpperHudRegions[7].HideWithHud &&
                profile.UpperHudRegions[8].HideWithHud,
            "All World Map UpperHudRegions (3..8) must set HideWithHud=true for 0-frame World Map Pause hide");
    Require(profile.UpperHudRegions[6].ExcludeUpperProbeMask == ((1U << 0U) | (1U << 3U)) &&
                profile.UpperHudRegions[10].Action == Sm3dlNativeGame::UpperHudAction::Suppress &&
                profile.UpperHudRegions[11].Action == Sm3dlNativeGame::UpperHudAction::Suppress &&
                profile.UpperHudRegions[12].Action == Sm3dlNativeGame::UpperHudAction::Suppress &&
                profile.UpperHudRegions[13].Action == Sm3dlNativeGame::UpperHudAction::Suppress &&
                profile.UpperHudRegions[14].Action == Sm3dlNativeGame::UpperHudAction::Relocate &&
                profile.UpperHudRegions[15].Action == Sm3dlNativeGame::UpperHudAction::Suppress,
            "PauseTop_00 suppresses Pause HUD, Probe 3 excludes PackSelect/Shop [R] from Region 6, and Regions 14/15 handle 2P Coin underline cleanly");
    // Verify PackSelectTop_00 / ShopTop_00 bottom-right [R] (P_RInfo_00 [338..402, 208..240])
    // is NOT captured by Region 6 (TotalCoin_00) when UpperDrawProbe 3 (P_TitleBaseL/R_00
    // [-24..424, 208..240], 32x32) is active (including Page 1/3 where [L] is hidden!), AND
    // verify UpperDrawProbe 4 (P_CoinTitleC_00 [18..382, -6..42], PICA 8x128) protects
    // CoinRushABtnTop_00 (P_FukidashiL/C + T_Challenge) from Region 12!
    Require(profile.UpperDrawProbes[3].RequiredTextureWidth == 32U &&
                profile.UpperDrawProbes[3].RequiredTextureHeight == 32U &&
                profile.UpperDrawProbes[4].RequiredTextureWidth == 8U &&
                profile.UpperDrawProbes[4].RequiredTextureHeight == 128U &&
                MatchUpperRegion(profile, DrawRect{338.0F, 208.0F, 402.0F, 240.0F, 64U, 32U},
                                 false, static_cast<uint8_t>(1U << 3U)) == -1 &&
                MatchUpperRegion(profile, DrawRect{224.0F, 208.0F, 400.0F, 240.0F, 8U, 8U},
                                 false, 0U) == 6 &&
                MatchUpperRegion(profile, DrawRect{59.0F, 203.0F, 139.0F, 235.0F, 8U, 32U},
                                 false, static_cast<uint8_t>(1U << 4U)) == -1 &&
                MatchUpperRegion(profile, DrawRect{59.0F, 203.0F, 139.0F, 235.0F, 8U, 32U},
                                 false, 0U) == 12,
            "UpperDrawProbe 3 (32x32 bar) must protect PackSelect/Shop [R] on all pages and UpperDrawProbe 4 (8x128) must protect CoinRush Challenge prompt from Region 12");
    Require(profile.LowerHudRegionCount == 5U,
            "profile should register 5 verified LowerHudRegions (1P/2P Score, Lives, Bottom-Flush World Map Strip + P_TotalCoin gate)");
    Require(!profile.LowerHudRegions[0].AnchorToMeasuredLeft &&
                profile.LowerHudRegions[0].MinDrawWidth >= 108.0F &&
                profile.LowerHudRegions[0].MinRight >= 159.0F &&
                profile.LowerHudRegions[0].RequiredTextureWidth == 0U &&
                profile.LowerHudRegions[0].RequiredTextureHeight == 0U &&
                !profile.LowerHudRegions[1].AnchorToMeasuredLeft &&
                profile.LowerHudRegions[1].MinDrawWidth >= 108.0F &&
                profile.LowerHudRegions[1].MinRight >= 176.0F &&
                profile.LowerHudRegions[1].RequiredTextureWidth == 0U &&
                profile.LowerHudRegions[1].RequiredTextureHeight == 0U,
            "Score LowerHudRegions 0 & 1 must be right-aligned, texture-size agnostic (zh-Hans/ko 512x128 & fan translations), and immune to FileSelect/StreetPass/WorldMap labels");
    Require(profile.LowerHudRegions[3].RequireMatchedRegionMask == 0U &&
                !profile.LowerHudRegions[3].CountsForHudPresence &&
                profile.LowerHudRegions[3].MinDrawWidth >= 190.0F &&
                profile.LowerHudRegions[3].MaxDrawWidth <= 260.0F &&
                profile.LowerHudRegions[3].RequiredTextureWidth == 8U &&
                profile.LowerHudRegions[3].RequiredTextureHeight == 128U &&
                profile.LowerHudRegions[3].OffscreenSlideMargin >= 96.0F &&
                std::fabs(profile.LowerHudRegions[3].TargetY - 240.0F) < 0.01F &&
                profile.LowerHudRegions[3].OutlinePixels == 0.0F &&
                profile.LowerHudRegions[4].RequireMatchedRegionMask == (1U << 3U) &&
                !profile.LowerHudRegions[4].CountsForHudPresence &&
                profile.LowerHudRegions[4].MaxDrawHeight >= 90.0F &&
                profile.LowerHudRegions[4].MaxDrawHeight <= 100.0F &&
                profile.LowerHudRegions[4].Scale >= 0.40F &&
                profile.LowerHudRegions[4].Scale <= 0.46F &&
                profile.LowerHudRegions[4].OffscreenSlideMargin >= 96.0F &&
                std::fabs(profile.LowerHudRegions[4].TargetY - 240.0F) < 0.01F &&
                profile.LowerHudRegions[4].OutlinePixels == 0.0F,
            "World Map LowerHudRegions 3 (P_MapBaceC self-gate) & 4 (endcaps/nodes) must lift flush at bottom with 96u slide margin");
    Require(profile.LowerHudRequiresUpper3dScene,
            "LowerHudRequiresUpper3dScene must be true to eliminate solid-black pipe-warp flash");
    for (uint8_t i = 0U; i < profile.LowerHudRegionCount; ++i) {
        Require(!profile.LowerHudRegions[i].YieldToUpperUi &&
                    profile.LowerHudRegions[i].YieldGroup == 0U,
                "Course LowerHudRegions must disable YieldToUpperUi so COURSE CLEAR! sparkles never strobe HUD");
    }
    Require(profile.LowerDrawProbeCount == 4U,
            "profile should register 4 overflow-free LowerDrawProbes (StarCoin + MarioIcon + WorldMapCoin + WorldMapStrip)");
    Require(profile.LowerAutoModeRuleCount == 6U,
            "profile should register 6 verified LowerScreenAutoModeRules");
    Require(profile.LowerAutoModeRules[0].EnterStreak >= 20U,
            "Rule 0 blank-screen suppression must bridge ~15-frame Title sub-panel transitions without blinking");
    Require(profile.LowerAutoModeRules[4].ExitStreak >= 30U &&
                profile.LowerAutoModeRules[5].ExitStreak >= 30U &&
                profile.LowerAutoModeRules[5].MinTexturedDraws == 14U,
            "Rule 4 & Rule 5 must bridge the 4..13 / <=3 draw transition without flashing WaitParts_00");
    Require(profile.LowerAutoModeRules[2].EnterStreak <= profile.LowerAutoModeRules[5].EnterStreak &&
                profile.LowerAutoModeRules[2].EnterStreak == 2U &&
                profile.LowerAutoModeRules[5].EnterStreak >= 4U,
            "Rule 2 (0.56H CommonWindowA) must enter before Rule 5 (0.42H fallback) to prevent 1-frame cold-boot flash");
    Require(kNsmb2InteractiveMenuLayout.HeightFraction == kNsmb2TitleMenuLayout.HeightFraction &&
                kNsmb2InteractiveMenuLayout.HeightFraction == 0.42F,
            "TitleModeSelect and FileSelect must share exact 0.42H height (zero Co-op Play bounce)");
    Require(profile.LowerAutoModeRules[1].MinTexturedDraws <= 20U &&
                profile.LowerAutoModeRules[1].CardSpec.CropLeft >= 17U &&
                profile.LowerAutoModeRules[1].CardSpec.CropRight <= 303U,
            "Pause fallback rule must match 2-button Course Pause and crop strictly inside P_YellowBase_00");

    for (uint8_t i = 0U; i < profile.UpperHudRegionCount; ++i) {
        Require(profile.UpperHudRegions[i].Valid(), "every UpperHudRegion must be valid");
    }
    for (uint8_t i = 0U; i < profile.LowerHudRegionCount; ++i) {
        Require(profile.LowerHudRegions[i].Valid(), "every LowerHudRegion must be valid");
    }
    for (uint8_t i = 0U; i < profile.LowerAutoModeRuleCount; ++i) {
        Require(profile.LowerAutoModeRules[i].Valid(),
                "every LowerScreenAutoModeRule must be valid");
    }

    // Verify exact .bclyt upper-screen panes during in-course gameplay.
    Require(MatchUpperRegion(profile, {4.0F, 6.0F, 74.0F, 30.0F, 32U, 32U}, true) == 0,
            "PlaySceneTop1P T_CoinSuuji_00 (32x32) must match UpperHudRegion 0 (Course Coins)");
    Require(MatchUpperRegion(profile, {4.0F, 6.0F, 104.0F, 30.0F, 32U, 32U}, true) == 0,
            "PlaySceneTop1P T_Coin4Suuji_00 (32x32) must match UpperHudRegion 0 (Coin Rush 4-digit)");
    Require(MatchUpperRegion(profile, {89.2F, 11.2F, 102.8F, 24.8F, 32U, 32U}, true) == 0,
            "PlaySceneTop1P P_X2_00 (32x32) must match UpperHudRegion 0 (x2 badge)");
    // 2P golden underline (P_Coin2PBase_00/01, 8x8) relocates during active gameplay
    // and suppresses during iris transitions when lowerHudPresent == false!
    Require(MatchUpperRegion(profile, {5.0F, 26.0F, 57.0F, 30.0F, 8U, 8U}, true) == 14 &&
                MatchUpperRegion(profile, {4.0F, 26.0F, 74.0F, 30.0F, 8U, 8U}, true) == 14,
            "PlaySceneTop1P 2P yellow underline (8x8) must relocate via Region 14 during active gameplay");
    Require(MatchUpperRegion(profile, {5.0F, 26.0F, 57.0F, 30.0F, 8U, 8U}, false) == 15 &&
                MatchUpperRegion(profile, {4.0F, 28.0F, 74.0F, 32.0F, 8U, 8U}, false) == 15,
            "Stranded 2P yellow underline (8x8) must suppress via Region 15 during iris/pipe/exit transitions");
    // Rising flagpole scores (PointGetTop_00 T_M100_00 48.6x27.5 / T_M1000_00 48x29 /
    // T_M1UP_00 22x29 using 32x32 RP_PictureFont) must NEVER be captured by Region 0 or Region 3!
    Require(MatchUpperRegion(profile, {14.0F, 7.0F, 62.6F, 34.5F, 32U, 32U}, true, 0U) == -1 &&
                MatchUpperRegion(profile, {14.0F, 22.0F, 62.0F, 51.0F, 32U, 32U}, true, 0U) == -1 &&
                MatchUpperRegion(profile, {20.0F, 6.0F, 42.0F, 35.0F, 32U, 32U}, true, 0U) == -1 &&
                MatchUpperRegion(profile, {14.0F, 22.0F, 62.0F, 51.0F, 32U, 32U}, false, 0U) == -1,
            "Flagpole rising score popups (PointGetTop_00 27.5..29u tall) must NEVER be grabbed into top-left HUD");
    Require(MatchUpperRegion(profile, {327.0F, 7.0F, 395.0F, 31.0F, 32U, 32U}, true) == 1,
            "PlaySceneTop1P T_TimerSuuji_00 must match UpperHudRegion 1 (Course Timer)");
    Require(MatchUpperRegion(profile, {8.0F, 222.0F, 24.0F, 238.0F, 16U, 16U}, true) == 2,
            "PlayScenePMeterTop P_TMeterTri1_00 must match UpperHudRegion 2 (P-Meter)");
    Require(MatchUpperRegion(profile, {98.0F, 214.0F, 130.0F, 246.0F, 32U, 32U}, true) == 2,
            "PlayScenePMeterTop P_TMeterP_00 must match UpperHudRegion 2 (P-Meter P icon)");
    Require(MatchUpperRegion(profile, {98.0F, 250.0F, 130.0F, 282.0F, 32U, 32U}, true) == 2 &&
                MatchUpperRegion(profile, {8.0F, 258.0F, 24.0F, 274.0F, 16U, 16U}, false, 0U) == 12 &&
                MatchUpperRegion(profile, {98.0F, 250.0F, 130.0F, 282.0F, 32U, 32U}, false, 0U) == 12,
            "Sliding-in PlayScenePMeterTop_00 (y=250..282) must be suppressed before and after LowerHudPresent latches");

    // Verify exact .bclyt upper-screen panes on World Map (UpperDrawProbe 1 = MapSceneTop
    // P_StCoinIcon_00 active -> upperProbeMask = 1<<1) and Title Screen (lowerHudPresent=false).
    constexpr uint8_t kWorldMapProbeMask = (1U << 1U);
    Require(MatchUpperRegion(profile, {9.0F, 4.4F, 133.8F, 27.6F, 32U, 32U}, false, kWorldMapProbeMask) == 3,
            "MapSceneTop T_CourseNum_00 must match UpperHudRegion 3 when WorldMap probe is active");
    Require(MatchUpperRegion(profile, {1.0F, 44.0F, 33.0F, 76.0F, 32U, 32U}, false, kWorldMapProbeMask) == 3,
            "MapSceneTop P_StCoinAGet_00 must match UpperHudRegion 3 when WorldMap probe is active");
    Require(MatchUpperRegion(profile, {286.8F, 5.0F, 394.0F, 56.2F, 32U, 32U}, false, kWorldMapProbeMask) == 4,
            "MapSceneTop T_Mario_00 must match UpperHudRegion 4 (Map Lives)");
    Require(MatchUpperRegion(profile, {359.0F, 25.0F, 399.0F, 65.0F, 64U, 64U}, false, kWorldMapProbeMask) == 4,
            "MapSceneTop P_ItemBase_00 must match UpperHudRegion 4 (Map Reserve Item)");
    Require(MatchUpperRegion(profile, {3.0F, 205.0F, 35.0F, 237.0F, 32U, 32U}, false, kWorldMapProbeMask) == 5,
            "MapSceneTop P_StCoinIcon_00 must match UpperHudRegion 5 (Map Total Star Coins)");
    Require(MatchUpperRegion(profile, {6.0F, 208.0F, 134.0F, 240.0F, 128U, 32U}, false) == 9,
            "TitleTop P_Copylight_00 must match UpperHudRegion 9 (Title Copyright)");
    Require(profile.UpperHudRegionCount > 9U &&
                std::fabs(profile.UpperHudRegions[9].TargetY - 235.8F) < 1e-4F,
            "UpperHudRegion 9 (Title Copyright) must sit at TargetY=235.8 for clean bottom breathing room");
    Require(MatchUpperRegion(profile, {224.0F, 208.0F, 400.0F, 240.0F, 32U, 32U}, false) == 6,
            "TitleTop P_TCoinBase_01 must match UpperHudRegion 6 (Total Coin ribbon)");
    Require(MatchUpperRegion(profile, {243.0F, 204.0F, 275.0F, 236.0F, 32U, 32U}, false) == 6,
            "TitleTop P_TotalCoin_00 must match UpperHudRegion 6 (Total Coin icon)");
    Require(MatchUpperRegion(profile, {9.2F, 96.8F, 34.8F, 143.2F, 32U, 64U}, false, kWorldMapProbeMask) == 7,
            "MapCursorTop P_YajirushiL_00 must match UpperHudRegion 7 (Map Left Arrow)");
    Require(MatchUpperRegion(profile, {365.2F, 96.8F, 390.8F, 143.2F, 32U, 64U}, false, kWorldMapProbeMask) == 8,
            "MapCursorTop P_YajirushiR_00 must match UpperHudRegion 8 (Map Right Arrow)");
    // 16x16 CoinRushMiiListBGTop corner dots & CoinRushABtnTop_00 Challenge speech bubble
    // must NOT be eaten by Region 12 when UpperDrawProbe 4 (P_CoinTitleC_00, 4x96) is active!
    constexpr uint8_t kCoinRushTopProbeMask = (1U << 4U);
    Require(MatchUpperRegion(profile, {26.0F, 23.7F, 42.0F, 39.7F, 16U, 16U}, false, kCoinRushTopProbeMask) == -1,
            "16x16 CoinRushMiiListBGTop corner dot LT must not match UpperHudRegions");
    Require(MatchUpperRegion(profile, {358.0F, 199.7F, 374.0F, 215.7F, 16U, 16U}, false, kCoinRushTopProbeMask) == -1,
            "16x16 CoinRushMiiListBGTop corner dot RB must not match UpperHudRegions");
    Require(MatchUpperRegion(profile, {26.0F, 199.7F, 42.0F, 215.7F, 16U, 16U}, false, kCoinRushTopProbeMask) == -1 &&
                MatchUpperRegion(profile, {43.0F, 203.0F, 59.0F, 235.0F, 16U, 32U}, false, kCoinRushTopProbeMask) == -1 &&
                MatchUpperRegion(profile, {59.0F, 203.0F, 139.0F, 235.0F, 4U, 32U}, false, kCoinRushTopProbeMask) == -1 &&
                MatchUpperRegion(profile, {56.0F, 205.0F, 152.0F, 231.0F, 256U, 512U}, false, kCoinRushTopProbeMask) == -1,
            "UpperDrawProbe 4 (P_CoinTitleC_00) must protect CoinRushMiiListBGTop P_DotLB_00 and CoinRushABtnTop P_FukidashiL/C + T_Challenge from Region 12");

    // During Pause (UpperDrawProbe 0 = PauseTop_00 P_Bg_00 active, lowerHudPresent=false),
    // Coins, Timer, P-Meter, and bottom-right Total Coins must ALL match Suppress regions 10..13!
    Require(MatchUpperRegion(profile, {4.0F, 6.0F, 74.0F, 30.0F, 32U, 32U}, false, 1U) == 10 &&
                MatchUpperRegion(profile, {327.0F, 7.0F, 395.0F, 31.0F, 32U, 32U}, false, 1U) == 11 &&
                MatchUpperRegion(profile, {8.0F, 222.0F, 24.0F, 238.0F, 16U, 16U}, false, 1U) == 12 &&
                MatchUpperRegion(profile, {224.0F, 208.0F, 400.0F, 240.0F, 32U, 32U}, false, 1U) == 13,
            "PauseTop_00 UpperDrawProbe 0 must drop Coins, Timer, P-Meter, and Total Coins cleanly on Pause");
    // On fresh Course entry iris-open (lowerHudPresent=false for 1 frame, upperProbeMask=0),
    // Regions 10 & 11 suppress stranded giant Course Coins & Timer while keeping World Map
    // (probe 1 -> Regions 3 & 4) and rising flagpole scores (27.5..29u tall > 25u) untouched!
    Require(MatchUpperRegion(profile, {4.0F, 6.0F, 74.0F, 30.0F, 32U, 32U}, false, 0U) == 10 &&
                MatchUpperRegion(profile, {89.2F, 11.2F, 102.8F, 24.8F, 32U, 32U}, false, 0U) == 10 &&
                MatchUpperRegion(profile, {327.0F, 7.0F, 395.0F, 31.0F, 32U, 32U}, false, 0U) == 11 &&
                MatchUpperRegion(profile, {14.0F, 7.0F, 62.6F, 34.5F, 32U, 32U}, false, 0U) == -1 &&
                MatchUpperRegion(profile, {9.0F, 4.4F, 133.8F, 27.6F, 32U, 32U}, false, kWorldMapProbeMask) == 3 &&
                MatchUpperRegion(profile, {286.8F, 5.0F, 394.0F, 56.2F, 32U, 32U}, false, kWorldMapProbeMask) == 4,
            "Regions 10 & 11 must suppress stranded Course Coins & Timer during 1-frame LowerHud warmup without touching World Map or flagpole scores");

    // Verify exact .bclyt lower-screen gameplay HUD matching:
    //   0 = 1P Score (presence), 1 = 2P Score (presence), 2 = Lives,
    //   3..4 = World Map Strip + P_TotalCoin gate.
    //   Star Coins & Reserve render via unified NSMBUD overlay for identical 1P/2P transparency!
    Require(MatchLowerRegion(profile, {31.7F, 169.0F, 165.4F, 195.6F, 256U, 512U}, false) == 0,
            "1P T_ScoreNumber_00 (EUR/USA/JPN/TW 256x512) must match LowerHudRegion 0 (1P presence anchor)");
    Require(MatchLowerRegion(profile, {31.7F, 169.0F, 165.4F, 195.6F, 512U, 128U}, false) == 0 &&
                MatchLowerRegion(profile, {31.7F, 169.0F, 165.4F, 195.6F, 512U, 512U}, false) == 0,
            "1P T_ScoreNumber_00 must match LowerHudRegion 0 on zh-Hans/ko 512x128 and fan-translated 512x512 font sheets");
    Require(MatchLowerRegion(profile, {98.0F, 171.2F, 222.0F, 194.8F, 256U, 512U}, false) == 1 &&
                MatchLowerRegion(profile, {98.0F, 171.2F, 222.0F, 194.8F, 512U, 128U}, false) == 1 &&
                MatchLowerRegion(profile, {98.0F, 171.2F, 222.0F, 194.8F, 512U, 512U}, false) == 1,
            "2P T_ScoreNumber_00 ([98..222]) must match LowerHudRegion 1 across 256x512, 512x128 (CN/KR), and 512x512 font sheets");
    Require(MatchLowerRegion(profile, {55.2F, 168.8F, 157.6F, 194.8F, 512U, 128U}, false) == -1 &&
                MatchLowerRegion(profile, {57.0F, 166.5F, 171.0F, 189.0F, 512U, 128U}, false) == -1 &&
                MatchLowerRegion(profile, {47.0F, 167.0F, 146.0F, 188.0F, 512U, 128U}, false) == -1,
            "FileSelect_00::T_LeftBtn_00, FileSelect_00::T_WorldName_02, and CoinStreetPass::T_RecordText_00 must NOT false-positive on Score LowerHudRegion 0");
    Require(MatchLowerRegion(profile, {190.0F, 89.0F, 306.0F, 173.0F, 32U, 32U}, true, (1U << 0U)) == -1,
            "Rough 32x32 StockIcon W_Item_00 box must NOT be lifted into gameplay HUD");
    Require(MatchLowerRegion(profile, {192.5F, 93.5F, 303.5F, 172.5F, 64U, 64U}, true, (1U << 0U)) == -1,
            "Rough 111x79 W_SelectItemS_00 shadow frame must NOT be lifted into gameplay HUD");
    Require(MatchLowerRegion(profile, {211.1F, 109.5F, 283.1F, 181.5F, 64U, 64U}, true, (1U << 0U)) == -1,
            "1P StockIcon P_Item_00 must NOT be PICA-lifted (top-center NSMBUD overlay renders Reserve)");
    Require(MatchLowerRegion(profile, {250.2F, 118.4F, 300.6F, 168.8F, 64U, 64U}, true, (1U << 1U)) == -1,
            "2P StockIcon P_Item_00 must NOT be PICA-lifted (top-center NSMBUD overlay renders independent P1+P2 Reserve)");
    Require(MatchLowerRegion(profile, {192.0F, 72.0F, 242.0F, 122.0F, 64U, 64U}, true, (1U << 0U)) == -1 &&
                MatchLowerRegion(profile, {241.0F, 109.0F, 276.0F, 144.0F, 64U, 64U}, true, (1U << 1U)) == -1,
            "StockIcon W_SelectItem_00 corner quads must NOT match any LowerHudRegion");
    Require(MatchLowerRegion(profile, {235.4F, 104.4F, 316.6F, 163.2F, 32U, 32U}, true, (1U << 1U)) == -1,
            "2P rough 32x32 W_Item_00 box must NOT be lifted");
    Require(MatchLowerRegion(profile, {279.0F, 115.6F, 301.4F, 160.4F, 32U, 64U}, true, (1U << 0U)) == -1,
            "CommonWindowA Pause button right cap must NEVER match LowerHudRegions");
    Require(MatchLowerRegion(profile, {217.0F, 5.0F, 245.0F, 35.0F, 64U, 64U}, true, (1U << 0U)) == 2,
            "PlaySceneInfoMeter P_MarioA_00_00 must match LowerHudRegion 2 (Lives)");
    Require(MatchLowerRegion(profile, {244.2F, 4.0F, 317.8F, 42.0F, 256U, 512U}, true, (1U << 0U)) == 2,
            "PlaySceneInfoMeter T_MarioNumber_00 must match LowerHudRegion 2 (Lives digits)");
    Require(MatchLowerRegion(profile, {192.0F, 5.0F, 220.0F, 35.0F, 64U, 64U}, true, (1U << 1U)) == 2 &&
                MatchLowerRegion(profile, {216.0F, 3.0F, 248.0F, 35.0F, 64U, 64U}, true, (1U << 1U)) == 2,
            "2P Mario + Luigi life icons must both match Region 2");
    Require(MatchLowerRegion(profile, {25.0F, 99.0F, 65.0F, 139.0F, 64U, 64U}, true, (1U << 0U)) == -1 &&
                MatchLowerRegion(profile, {76.0F, 99.0F, 116.0F, 139.0F, 64U, 64U}, true, (1U << 0U)) == -1 &&
                MatchLowerRegion(profile, {127.0F, 99.0F, 167.0F, 139.0F, 64U, 64U}, true, (1U << 0U)) == -1,
            "1P StarCoin_00 quads must NOT be PICA-lifted so unified NSMBUD overlay gives identical 1P/2P transparency");
    Require(MatchLowerRegion(profile, {0.0F, 0.0F, 320.0F, 240.0F, 512U, 256U}, true, (1U << 0U)) == -1,
            "opaque PlaySceneInfoMeter P_Back_00 backdrop must not be lifted into gameplay HUD");
    Require(MatchLowerRegion(profile, {194.6F, 119.4F, 258.6F, 183.4F, 32U, 64U}, false, 0U) == -1 &&
                MatchLowerRegion(profile, {254.6F, 120.4F, 318.6F, 184.4F, 32U, 64U}, false, 0U) == -1,
            "CourseSelect_00 64x64 P_IconShadow must not match HUD presence");
    // World Map strip card (CourseSelect_00) verification:
    //   - P_MapBaceC (239x90, 8x128) matches self-gating Region 3 directly (even when
    //     P_TotalCoin_00 animates away during post-course coin tally, and during top-edge slide-in!)
    //   - P_MapBaceL/R endcaps (32x90 / batched 302.5x90) AND CourseSelectParts nodes/roads
    //     lift cleanly via Region 4 once Region 3 bit (1 << 3) matches
    //   - Outer lower-screen P_BasePattern_00 (320x240), World Select medallions (y=80..144),
    //     and W1..W8 labels (34.1x26.6) are 100% excluded!
    Require(MatchLowerRegion(profile, {40.5F, -2.0F, 279.5F, 88.0F, 8U, 128U}, false, 0U) == 3 &&
                MatchLowerRegion(profile, {40.5F, -60.0F, 279.5F, 30.0F, 8U, 128U}, false, 0U) == 3,
            "CourseSelect_00 P_MapBaceC must match self-gating LowerHudRegion 3 both steady and sliding in");
    Require(MatchLowerRegion(profile, {9.0F, -2.0F, 41.0F, 88.0F, 32U, 128U}, false, (1U << 3U)) == 4 &&
                MatchLowerRegion(profile, {9.0F, -2.0F, 311.5F, 88.0F, 32U, 128U}, false, (1U << 3U)) == 4 &&
                MatchLowerRegion(profile, {9.0F, -60.0F, 311.5F, 30.0F, 32U, 128U}, false, (1U << 3U)) == 4 &&
                MatchLowerRegion(profile, {279.5F, -2.0F, 311.5F, 88.0F, 32U, 128U}, false, (1U << 3U)) == 4 &&
                MatchLowerRegion(profile, {35.4F, 44.0F, 56.1F, 46.0F, 8U, 8U}, false, (1U << 3U)) == 4 &&
                MatchLowerRegion(profile, {48.1F, 37.0F, 64.2F, 53.0F, 16U, 16U}, false, (1U << 3U)) == 4 &&
                MatchLowerRegion(profile, {27.4F, 37.0F, 43.4F, 53.0F, 16U, 16U}, false, (1U << 3U)) == 4 &&
                MatchLowerRegion(profile, {152.0F, 37.0F, 168.0F, 53.0F, 16U, 16U}, false, (1U << 3U)) == 4 &&
                MatchLowerRegion(profile, {276.6F, 37.0F, 292.6F, 53.0F, 16U, 16U}, false, (1U << 3U)) == 4,
            "CourseSelect P_MapBaceL/R endcaps and CourseSelectParts nodes/roads must lift via LowerHudRegion 4");
    Require(MatchLowerRegion(profile, {35.4F, 44.0F, 56.1F, 46.0F, 8U, 8U}, false, 0U) == -1 &&
                MatchLowerRegion(profile, {0.0F, 0.0F, 320.0F, 240.0F, 8U, 8U}, false, (1U << 3U)) == -1 &&
                MatchLowerRegion(profile, {50.0F, 80.4F, 114.0F, 144.4F, 64U, 64U}, false, (1U << 3U)) == -1 &&
                MatchLowerRegion(profile, {66.0F, 174.0F, 100.1F, 200.6F, 256U, 512U}, false, (1U << 3U)) == -1 &&
                MatchLowerRegion(profile, {161.0F, 174.0F, 195.1F, 200.6F, 256U, 512U}, false, (1U << 3U)) == -1,
            "Outer P_BasePattern_00 (320x240), World Select medallions, and World labels must NEVER match LowerHudRegions");

    // Verify LowerScreenAutoModeRule classification across all major scenes.
    // 1. Title screen (BgGrassland_00 = 2 draws) -> Rule 0 (SuppressOverlay).
    const std::array<DrawRect, 2> titleBottom{{
        {0.0F, 0.0F, 320.0F, 240.0F, 8U, 8U},
        {0.0F, 0.0F, 320.0F, 240.0F, 8U, 8U},
    }};
    Require(ClassifyLowerAutoMode(profile, 2U, titleBottom) == 0 &&
                profile.LowerAutoModeRules[0].Action == LowerScreenAutoAction::SuppressOverlay,
            "Title BgGrassland_00 (2 draws) must classify as Rule 0 SuppressOverlay");

    // 2. In-course Pause (CommonWindowA over PlaySceneInfoMeter+StockIcon = 58 draws) ->
    //    Rule 1 (AutoModal) even while StockIcon presence anchor is still drawn underneath!
    const std::array<DrawRect, 3> coursePauseBottom{{
        {190.0F, 89.0F, 306.0F, 173.0F, 32U, 32U},  // StockIcon W_Item_00 underneath
        {38.6F, 69.2F, 281.4F, 114.9F, 8U, 64U},    // Continue button bar
        {41.0F, 115.6F, 279.0F, 160.4F, 8U, 64U},   // Exit Course button bar
    }};
    // Verify 2-button Course Pause (22 draws) also matches Rule 1 (never falls to Rule 5!).
    Require(ClassifyLowerAutoMode(profile, 22U, coursePauseBottom) == 1 &&
                profile.LowerAutoModeRules[1].Action == LowerScreenAutoAction::AutoModal,
            "2-button Course Pause (22 draws) must classify as Rule 1 AutoModal (never uncropped Rule 5)");

    // 3. CommonWindowA Yes/No confirmation & wait dialogs (Quick Save Yes/No,
    //    "Please wait...", "Saving...") and SaveConfirmWindow (probed by the
    //    NW4C-batched bottom corner rivet pair P_CircleLD_00+P_CircleRD_00,
    //    [16.1..303.9, 202..218], 287.9x16, 16x16) -> Rule 2 cropped AutoModal,
    //    even while CourseSelect P_TotalCoin_00 sits underneath!
    const std::array<DrawRect, 3> saveDialogBottom{{
        {186.6F, 210.0F, 213.8F, 237.2F, 32U, 32U},  // CourseSelect P_TotalCoin_00 underneath
        {16.0F, 15.5F, 304.0F, 218.5F, 8U, 8U},      // P_YellowBase_00
        {16.1F, 202.0F, 303.9F, 218.0F, 16U, 16U},   // Batched P_CircleLD_00 + P_CircleRD_00
    }};
    Require(ClassifyLowerAutoMode(profile, 80U, saveDialogBottom) == 2 &&
                profile.LowerAutoModeRules[2].Action == LowerScreenAutoAction::AutoModal &&
                profile.LowerAutoModeRules[2].CardSpec.HasCrop() &&
                profile.LowerAutoModeRules[2].ModalLayout.HideFooterLegend,
            "CommonWindowA confirmation/wait dialogs must classify as Rule 2 cropped AutoModal");

    // Verify FileSelect 16x16 cursor at y=224 does NOT false-match Rule 2!
    const std::array<DrawRect, 2> fileSelectCursorBottom{{
        {41.0F, 224.0F, 41.0F, 224.0F, 16U, 16U},    // W_SelectW_09 at y=224
        {15.5F, 36.0F, 304.5F, 94.0F, 32U, 64U},     // File 1 button
    }};
    Require(ClassifyLowerAutoMode(profile, 61U, fileSelectCursorBottom) == 5,
            "FileSelect 16x16 cursor at y=224 must NOT false-match Rule 2 commonDialog");

    // 4. World Map bottom screen (CourseSelect_00 = 99 draws, with P_TotalCoin_00 32x32) ->
    //    Rule 3 (SuppressOverlay so Nsmb2NsmbudOverlay::WorldMapHud draws ONE crisp card).
    const std::array<DrawRect, 3> worldMapBottom{{
        {40.5F, -2.0F, 279.5F, 88.0F, 4U, 90U},     // P_MapBaceC_0_00
        {194.6F, 119.4F, 258.6F, 183.4F, 32U, 64U}, // P_IconShadow_05 (64x64)
        {186.6F, 210.0F, 213.8F, 237.2F, 32U, 32U}, // P_TotalCoin_00 (32x32 PoT)
    }};
    Require(ClassifyLowerAutoMode(profile, 99U, worldMapBottom) == 3 &&
                profile.LowerAutoModeRules[3].Action == LowerScreenAutoAction::SuppressOverlay,
            "World Map CourseSelect_00 must classify as Rule 3 SuppressOverlay for native WorldMapHud");

    // 5. File Select / Mode Select (61/32 draws, no StockIcon, rivet, or TotalCoin32) ->
    //    Rule 5 (generic AutoModal).
    const std::array<DrawRect, 2> fileSelectBottom{{
        {15.5F, 36.0F, 304.5F, 94.0F, 32U, 64U},  // File 1 button
        {59.0F, 46.0F, 269.0F, 84.0F, 512U, 256U}, // File 1 text
    }};
    Require(ClassifyLowerAutoMode(profile, 61U, fileSelectBottom) == 5 &&
                profile.LowerAutoModeRules[5].Action == LowerScreenAutoAction::AutoModal,
            "FileSelect_00 (61 draws) must classify as Rule 5 generic AutoModal");
    Require(profile.LowerAutoModeRules[5].ModalLayout.HeightFraction ==
                    profile.OverlayBaseLayout.HeightFraction &&
                profile.LowerAutoModeRules[5].ModalLayout.VerticalBias ==
                    profile.OverlayBaseLayout.VerticalBias &&
                profile.OverlayBaseLayout.HeightFraction >= 0.42F,
            "original 3DS interactive menus (FileSelect/Options/Shop) stay generous and undimmed");
    // Boot layout uses large dead-center dialog (Welcome / SpotPass / Saving),
    // while Rule 4 Title Menu stays completely undimmed (DimAlphaScale == 0.0F).
    Require(profile.OverlayBootLayout.HeightFraction >= 0.54F &&
                profile.OverlayBootLayout.VerticalBias == 0.50F &&
                profile.OverlayBootLayout.HideFooterLegend,
            "boot/system dialogs must use large dead-center layout");
    Require(profile.LowerAutoModeRules[4].ModalLayout.DimAlphaScale == 0.0F &&
                profile.LowerAutoModeRules[4].ModalLayout.HideFooterLegend,
            "Title menu layout must never dim the 16:9 Title Screen");

    // 5b. Title mode select (Solo Play / Co-op Play / Options, 31 draws; dumped
    //     from hidden Ryujinx frame 1200) -> Rule 4 undimmed card BELOW the logo.
    const std::array<DrawRect, 4> titleModeSelectBottom{{
        {8.2F, 32.2F, 278.6F, 98.8F, 32U, 64U},     // Solo Play button frame
        {14.0F, 112.3F, 274.0F, 176.3F, 32U, 64U},  // Co-op Play button frame
        {-3.0F, 203.0F, 323.0F, 267.0F, 16U, 64U},  // Options tab bar (unique)
        {1.5F, 207.7F, 318.5F, 222.3F, 8U, 64U},    // Options bar highlight
    }};
    Require(ClassifyLowerAutoMode(profile, 31U, titleModeSelectBottom) == 4 &&
                profile.LowerAutoModeRules[4].Action == LowerScreenAutoAction::AutoModal,
            "Title mode select must classify as Rule 4 below-logo AutoModal");
    {
        const auto& lay = profile.LowerAutoModeRules[4].ModalLayout;
        const float hf = lay.HeightFraction;
        const float top = 0.025F + (1.0F - hf - 2.0F * 0.025F) * lay.VerticalBias;
        const float bottom = top + hf;
        const float width1080 = hf * 1080.0F * 320.0F / 240.0F;
        Require(lay.Anchor == Sm3dl::Renderer::UiOverlayAnchor::Center && lay.HideFooterLegend,
                "title menu card must be horizontally centered with no footer legend");
        Require(top >= 0.44F && bottom <= 0.96F,
                "title menu card must sit cleanly below the lifted 3D logo");
        Require(hf >= 0.42F && width1080 >= 600.0F,
                "original 3DS title menu card must stay crisp and legible (>= 0.42H, >= 600px at 1080p)");
    }
    // Options bar probe must not steal the pause/dialog/world-map rules.
    const std::array<DrawRect, 2> titleBarOnlyFewDraws{{
        {-3.0F, 203.0F, 323.0F, 267.0F, 16U, 64U},
        {1.5F, 207.7F, 318.5F, 222.3F, 8U, 64U},
    }};
    Require(ClassifyLowerAutoMode(profile, 10U, titleBarOnlyFewDraws) == -1,
            "title menu rule must respect the 14-draw floor (no flash during transitions)");

    // 4. Loading spinner (WaitParts_00 = 10 draws) -> no auto-mode flash.
    const std::array<DrawRect, 1> waitBottom{{
        {148.0F, 108.0F, 172.0F, 132.0F, 16U, 16U},
    }};
    Require(ClassifyLowerAutoMode(profile, 10U, waitBottom) == -1,
            "WaitParts_00 (10 draws) must not trigger SuppressOverlay or AutoModal");

    // 5. In-course gameplay (PlaySceneInfoMeter_00 T_ScoreNumber_00 + StarCoin) -> no auto-mode!
    const std::array<DrawRect, 2> courseBottom{{
        {31.7F, 169.0F, 165.4F, 195.6F, 256U, 512U}, // 1P T_ScoreNumber_00
        {25.0F, 99.0F, 65.0F, 139.0F, 64U, 64U},     // StarCoin 0
    }};
    Require(ClassifyLowerAutoMode(profile, 30U, courseBottom) == -1,
            "In-course gameplay with Score HUD must suppress all LowerScreenAutoModeRules");

    // Verify polished NSMBUD gameplay HUD layout:
    //   Top-left stack:   Lives (Lower 2) -> 3 Unified Overlay Star Coins -> Coins (Upper 0)
    //   Top-right stack:  Timer (Upper 1, Row 1) -> Score (Lower 0/1, Row 2, right-aligned!)
    //   Bottom corner(s): NSMBUD Reserve Medallions + auto-hide borderless P-Meter (native Upper 2/12 suppressed!)
    Require(profile.LowerHudRegions[2].TargetY < profile.UpperHudRegions[0].TargetY &&
                profile.LowerHudRegions[2].WideSide < 0.0F &&
                profile.UpperHudRegions[0].WideSide < 0.0F,
            "Top-left stack must order Lives above Coins with room for unified overlay Star Coins between them");
    Require(profile.LowerHudRegions[0].WideSide > 0.0F &&
                std::fabs(profile.LowerHudRegions[0].TargetX - profile.UpperHudRegions[1].TargetX) < 0.01F &&
                profile.LowerHudRegions[0].TargetY > profile.UpperHudRegions[1].TargetY + 12.0F &&
                std::fabs(profile.LowerHudRegions[1].TargetX - profile.UpperHudRegions[1].TargetX) < 0.01F &&
                profile.LowerHudRegions[1].TargetY > profile.UpperHudRegions[1].TargetY + 12.0F,
            "1P & 2P Score digits must stack right-aligned directly below Timer in top-right corner");
    Require(profile.UpperHudRegions[2].Action == Sm3dlNativeGame::UpperHudAction::Suppress &&
                profile.LowerHudRegionCount == 5U,
            "Native P-Meter is suppressed and LowerHudRegions hold Course HUD (0..2) + Bottom-Flush World Map Card (3..4)");
    Require(profile.UpperHudRegions[0].Scale >= 0.62F && profile.UpperHudRegions[0].Scale <= 0.68F &&
                profile.UpperHudRegions[1].Scale >= 0.67F && profile.UpperHudRegions[1].Scale <= 0.72F &&
                profile.LowerHudRegions[0].Scale >= 0.61F && profile.LowerHudRegions[0].Scale <= 0.66F,
            "upper gameplay HUD must use crisp Switch-native NSMBUD scale with Timer larger than tucked Score");
    Require(profile.CornerMinimap.HeightFraction >= 0.175F,
            "World Map overview strip scales boldly to >= 0.175H");
    Require(profile.LowerAutoModeRules[1].CardSpec.HasCrop() &&
                profile.LowerAutoModeRules[1].ModalLayout.DimAlphaScale == 0.0F &&
                profile.LowerAutoModeRules[1].ModalLayout.HeightFraction <= 0.55F,
            "Pause AutoModal crops cleanly to CommonWindowA without double-dimming");
    Require(!Sm3dlNativeGame::CtrBootOverlayPhaseActive(profile, false) &&
                !Sm3dlNativeGame::CtrBootOverlayPhaseActive(profile, true),
            "boot overlay hijack must remain disabled from Frame 1");
}

struct FakeHookMemory {
    std::unordered_map<uint32_t, uint32_t> Words;

    [[nodiscard]] bool IsMapped(uint32_t addr, size_t size) const noexcept {
        for (size_t off = 0U; off < size; off += 4U) {
            if (Words.find(addr + static_cast<uint32_t>(off)) == Words.end()) {
                return false;
            }
        }
        return size > 0U;
    }

    [[nodiscard]] bool Read32(uint32_t addr, uint32_t* out) const noexcept {
        const auto it = Words.find(addr);
        if (it == Words.end()) {
            return false;
        }
        if (out != nullptr) {
            *out = it->second;
        }
        return true;
    }

    [[nodiscard]] bool Write32(uint32_t addr, uint32_t val) const noexcept {
        // Mirror guest MMU permissions: immutable .text/.rodata reject Write32.
        if (addr < 0x005DA000U) {
            return false;
        }
        auto& self = const_cast<FakeHookMemory&>(*this);
        if (self.Words.find(addr) == self.Words.end()) {
            return false;
        }
        self.Words[addr] = val;
        return true;
    }

    [[nodiscard]] bool WriteHostBytes(uint32_t addr,
                                      std::span<const uint8_t> bytes) const noexcept {
        if ((addr & 3U) != 0U || bytes.size() != 4U) {
            return false;
        }
        auto& self = const_cast<FakeHookMemory&>(*this);
        if (self.Words.find(addr) == self.Words.end()) {
            return false;
        }
        self.Words[addr] = static_cast<uint32_t>(bytes[0]) |
                           (static_cast<uint32_t>(bytes[1]) << 8U) |
                           (static_cast<uint32_t>(bytes[2]) << 16U) |
                           (static_cast<uint32_t>(bytes[3]) << 24U);
        return true;
    }
};

void TestRuntimeTileCullHook() {
    using StarboardTitle::Nsmb2RuntimeHooks;

    // 1. Verify Cheats provider is registered and exposes pre/post PCs.
    const auto& hooks = StarboardCtr::GetTitleHooks();
    Require(hooks.Cheats.ShouldUpdate != nullptr && hooks.Cheats.Update != nullptr &&
                hooks.Cheats.HandlesPc != nullptr && hooks.Cheats.ExecuteHook != nullptr &&
                hooks.Cheats.NoteStateRestored != nullptr &&
                hooks.Cheats.SaveStateBlob != nullptr &&
                hooks.Cheats.NoteStateRestoredWithBlob != nullptr &&
                hooks.Cheats.FormatPerfMetrics != nullptr &&
                hooks.Cheats.OnSettingChanged != nullptr &&
                hooks.Cheats.Rows.size() == 6U &&
                hooks.Cheats.Rows[0].Key == "always_return_to_map" &&
                hooks.Cheats.Rows[1].Key == "always_save_on_map" &&
                hooks.Cheats.Rows[2].Key == "autosave_after_level" &&
                hooks.Cheats.Rows[3].Key == "cheat_pause_timer" &&
                hooks.Cheats.Rows[4].Key == "cheat_hide_timer" &&
                hooks.Cheats.Rows[5].Key == "cheat_select_powerup" &&
                hooks.Cheats.Rows[5].Options.size() == 11U &&
                hooks.Cheats.Rows[5].Options[0].Name == "Off" &&
                hooks.Cheats.Rows[5].Options[1].Name == "Small" &&
                hooks.Cheats.Rows[5].Options[6].Name == "Mega Mushroom" &&
                hooks.Cheats.Rows[5].Options[7].Name == "Gold Flower" &&
                hooks.Cheats.Rows[5].Options[8].Name == "Invincibility Leaf" &&
                hooks.Cheats.Rows[5].Options[9].Name == "Super Star" &&
                hooks.Cheats.Rows[5].Options[10].Name == "Gold Block",
            "NSMB2 TitleHooks must wire Nsmb2RuntimeHooks + 6 Cheats rows (3 QoL + Pause Timer + Hide Timer + 11-option Select Power-Up)");
    Require(hooks.Cheats.HandlesPc(Nsmb2RuntimeHooks::kBgDrawPreHookPc) &&
                hooks.Cheats.HandlesPc(Nsmb2RuntimeHooks::kBgDrawPostHookPc) &&
                hooks.Cheats.HandlesPc(StarboardTitle::nsmb2_cheats::kCheatPowerupStepPc) &&
                hooks.Cheats.HandlesPc(StarboardTitle::nsmb2_cheats::kCheatFallbackTickPreHookPc) &&
                !hooks.Cheats.HandlesPc(0x00100000U),
            "HandlesPc must match runtime tile-cull and gameplay-cheat sentinel PCs");

    // 2. Test all 10 worldwide builds: signature detection, vtable patch, pre/post widen+restore.
    constexpr uint32_t kCamObjAddr = 0x14001000U;
    for (const auto& build : StarboardTitle::kNsmb2KnownBuilds) {
        FakeHookMemory mem;
        for (const auto& [addr, word] : build.Words) {
            mem.Words[addr] = word;
        }
        mem.Words[build.CourseSceneDrawVtableSlot] = build.CourseSceneDrawOrigPc;
        mem.Words[build.CourseViewRectPtr] = kCamObjAddr;
        mem.Words[kCamObjAddr + 0x10U] = std::bit_cast<uint32_t>(100.0F);
        mem.Words[kCamObjAddr + 0x14U] = std::bit_cast<uint32_t>(0.0F);
        mem.Words[kCamObjAddr + 0x18U] = std::bit_cast<uint32_t>(500.0F);
        mem.Words[kCamObjAddr + 0x1CU] = std::bit_cast<uint32_t>(240.0F);

        Nsmb2RuntimeHooks runtime;
        Require(runtime.ShouldUpdate(), "unverified runtime should request Update");
        Require(runtime.Update(mem), "first Update on valid build should report signature check");
        Require(runtime.GetStats().SignatureMatches &&
                    runtime.GetStats().Region == build.Region &&
                    runtime.GetStats().VtableHookPatched,
                "valid build must verify signature and patch CourseScene::draw vtable slot");
        Require(mem.Words[build.CourseSceneDrawVtableSlot] == Nsmb2RuntimeHooks::kBgDrawPreHookPc,
                "CourseScene::draw vtable slot must point to pre-hook sentinel");

        uint32_t regs[16]{};
        regs[13] = 0x0FF00000U;
        regs[14] = 0x003CE900U;
        StarboardCtr::TitleCheatGuestState st{regs};
        uint32_t nextPc = 0U;
        Require(runtime.ExecuteHook(Nsmb2RuntimeHooks::kBgDrawPreHookPc, st, mem, &nextPc),
                "pre-hook must execute cleanly");
        Require(nextPc == build.CourseSceneDrawOrigPc && regs[15] == build.CourseSceneDrawOrigPc,
                "pre-hook must branch to original CourseScene::draw");
        Require(regs[14] == Nsmb2RuntimeHooks::kBgDrawPostHookPc,
                "pre-hook must redirect LR to post-hook sentinel");
        Require(std::bit_cast<float>(mem.Words[kCamObjAddr + 0x10U]) ==
                    100.0F - Nsmb2RuntimeHooks::kTileCullExtraHalfWidth &&
                std::bit_cast<float>(mem.Words[kCamObjAddr + 0x18U]) ==
                    500.0F + Nsmb2RuntimeHooks::kTileCullExtraHalfWidth,
                "pre-hook must widen left/right view rect by kTileCullExtraHalfWidth");

        // Update() and ResetIdleState() mid-call must NOT discard active mSaved/OrigLr.
        (void)runtime.Update(mem);
        runtime.ResetIdleState();
        Require(runtime.HasActiveSavedCall(),
                "Update/ResetIdleState must preserve active in-flight sentinel LR");

        // Nested call (sp < EntrySp) must passthrough without disturbing mSaved or LR.
        uint32_t nestedRegs[16]{};
        nestedRegs[13] = 0x0FEFFF80U;
        nestedRegs[14] = 0x003CE944U;
        StarboardCtr::TitleCheatGuestState nestedSt{nestedRegs};
        (void)runtime.Update(mem);
        Require(runtime.ExecuteHook(Nsmb2RuntimeHooks::kBgDrawPreHookPc, nestedSt, mem, &nextPc),
                "nested pre-hook must safely passthrough");
        Require(nextPc == build.CourseSceneDrawOrigPc && nestedRegs[14] == 0x003CE944U,
                "nested pre-hook must not overwrite LR or drop outer mSaved");

        // Mid-call SaveStateBlob + NoteStateRestoredWithBlob must preserve OrigLr
        // and let post-hook unwind cleanly even before Update() runs again.
        std::array<uint8_t, Nsmb2RuntimeHooks::kSaveBlobSize> blob{};
        Require(runtime.SaveStateBlob(blob.data(), blob.size()) == Nsmb2RuntimeHooks::kSaveBlobSize,
                "SaveStateBlob must serialize active in-flight hook state");
        Nsmb2RuntimeHooks restoredRuntime;
        restoredRuntime.NoteStateRestoredWithBlob(blob.data(), blob.size());
        nextPc = 0U;
        Require(restoredRuntime.ExecuteHook(Nsmb2RuntimeHooks::kBgDrawPostHookPc, st, mem, &nextPc),
                "post-hook after NoteStateRestoredWithBlob must restore and return to OrigLr");
        Require(nextPc == 0x003CE900U && regs[15] == 0x003CE900U,
                "post-hook must return to caller OrigLr");
        Require(mem.Words[kCamObjAddr + 0x10U] == std::bit_cast<uint32_t>(100.0F) &&
                mem.Words[kCamObjAddr + 0x18U] == std::bit_cast<uint32_t>(500.0F),
                "post-hook must restore exact original IEEE-754 left/right bits");

        // Compare-before-write: if guest updates right edge mid-call, post-hook must not clobber it.
        runtime.NoteStateRestored();
        (void)runtime.Update(mem);
        regs[13] = 0x0FF00000U;
        regs[14] = 0x003CE904U;
        Require(runtime.ExecuteHook(Nsmb2RuntimeHooks::kBgDrawPreHookPc, st, mem, &nextPc),
                "second pre-hook should succeed");
        const uint32_t newRightBits = std::bit_cast<uint32_t>(560.0F);
        mem.Words[kCamObjAddr + 0x18U] = newRightBits;
        Require(runtime.ExecuteHook(Nsmb2RuntimeHooks::kBgDrawPostHookPc, st, mem, &nextPc),
                "post-hook after guest view-rect update should succeed");
        Require(mem.Words[kCamObjAddr + 0x18U] == newRightBits &&
                    mem.Words[kCamObjAddr + 0x10U] == std::bit_cast<uint32_t>(100.0F) &&
                    runtime.GetStats().TileCullSkippedWrites == 1U,
                "compare-before-write must preserve guest view-rect updates while restoring unchanged fields");
        mem.Words[kCamObjAddr + 0x18U] = std::bit_cast<uint32_t>(500.0F);

        // Stale recovery on pre-hook when sp >= EntrySp (aborted previous frame).
        regs[13] = 0x0FF00000U;
        regs[14] = 0x003CE910U;
        Require(runtime.ExecuteHook(Nsmb2RuntimeHooks::kBgDrawPreHookPc, st, mem, &nextPc),
                "orphaned pre-hook setup should succeed");
        regs[13] = 0x0FF00000U;
        regs[14] = 0x003CE920U;
        Require(runtime.ExecuteHook(Nsmb2RuntimeHooks::kBgDrawPreHookPc, st, mem, &nextPc),
                "re-entry at same/higher SP must recover stale saved state");
        Require(runtime.GetStats().TileCullStaleRestores == 1U,
                "re-entry at same/higher SP must record stale restore");
        Require(runtime.ExecuteHook(Nsmb2RuntimeHooks::kBgDrawPostHookPc, st, mem, &nextPc) &&
                    nextPc == 0x003CE920U,
                "post-hook after stale recovery must return cleanly to new OrigLr");

        // Invalid width / null camPtr must passthrough without modifying RAM or LR.
        mem.Words[kCamObjAddr + 0x18U] = std::bit_cast<uint32_t>(120.0F);
        regs[13] = 0x0FF00000U;
        regs[14] = 0x003CE908U;
        Require(runtime.ExecuteHook(Nsmb2RuntimeHooks::kBgDrawPreHookPc, st, mem, &nextPc),
                "invalid width must safely passthrough");
        Require(nextPc == build.CourseSceneDrawOrigPc && regs[14] == 0x003CE908U &&
                mem.Words[kCamObjAddr + 0x10U] == std::bit_cast<uint32_t>(100.0F),
                "passthrough must leave LR and view rect untouched");

        // Perf metrics + NoteStateRestored reset.
        char perfBuf[128]{};
        const size_t perfLen = runtime.FormatPerfMetrics(perfBuf, sizeof(perfBuf));
        Require(perfLen > 0U && std::strstr(perfBuf, "nsmb2_bg_widen=1") != nullptr,
                "FormatPerfMetrics must emit nsmb2_bg_widen=1");
        runtime.NoteStateRestored();
        Require(!runtime.GetStats().SignatureChecked && !runtime.GetStats().VtableHookPatched,
                "NoteStateRestored must reset signature and vtable hook state");
    }

    // 3. Three-way probe: partial or all-zero signature pages must retry (not latch mismatch).
    {
        FakeHookMemory partialMem;
        for (size_t i = 0U; i < 9U; ++i) {
            const auto& [addr, word] = StarboardTitle::kNsmb2KnownBuilds[0].Words[i];
            partialMem.Words[addr] = word;
        }
        Nsmb2RuntimeHooks runtime;
        Require(!runtime.Update(partialMem) && !runtime.GetStats().SignatureChecked &&
                    runtime.GetStats().UnreadableChecks == 1U && runtime.ShouldUpdate(),
                "partially mapped signature must stay Unreadable and retry");

        FakeHookMemory zeroMem;
        for (const auto& [addr, _word] : StarboardTitle::kNsmb2KnownBuilds[0].Words) {
            zeroMem.Words[addr] = 0U;
        }
        Require(!runtime.Update(zeroMem) && !runtime.GetStats().SignatureChecked &&
                    runtime.GetStats().UnreadableChecks == 2U && runtime.ShouldUpdate(),
                "all-zero signature pages must stay Unreadable and retry");

        // Once guest code finishes mapping in, the same latch must match cleanly!
        FakeHookMemory readyMem;
        const auto& usa = StarboardTitle::kNsmb2KnownBuilds[1];
        for (const auto& [addr, word] : usa.Words) {
            readyMem.Words[addr] = word;
        }
        readyMem.Words[usa.CourseSceneDrawVtableSlot] = usa.CourseSceneDrawOrigPc;
        Require(runtime.Update(readyMem) && runtime.GetStats().SignatureChecked &&
                    runtime.GetStats().SignatureMatches &&
                    runtime.GetStats().Region == Nsmb2BuildRegion::NorthAmerica &&
                    runtime.GetStats().VtableHookPatched &&
                    runtime.GetStats().UnreadableChecks == 2U,
                "latch must transition from Unreadable retries to Match once code.bin maps");
    }

    // 4. Unknown build must never patch the vtable.
    {
        FakeHookMemory badMem;
        for (const auto& [addr, word] : StarboardTitle::kNsmb2KnownBuilds[0].Words) {
            badMem.Words[addr] = word ^ 0x12345678U;
        }
        const uint32_t slot = StarboardTitle::kNsmb2KnownBuilds[0].CourseSceneDrawVtableSlot;
        const uint32_t orig = StarboardTitle::kNsmb2KnownBuilds[0].CourseSceneDrawOrigPc;
        badMem.Words[slot] = orig;

        Nsmb2RuntimeHooks runtime;
        (void)runtime.Update(badMem);
        Require(runtime.GetStats().SignatureChecked && !runtime.GetStats().SignatureMatches &&
                    !runtime.GetStats().VtableHookPatched && !runtime.ShouldUpdate(),
                "unknown build must fail verification and disable updates");
        Require(badMem.Words[slot] == orig,
                "unknown build must never modify vtable memory");
    }
}

class RecordingCanvas final : public StarboardCtr::TitleOverlayCanvas {
  public:
    float W = 1920.0F;
    float H = 1080.0F;
    int Circles = 0;
    int Strokes = 0;
    int Images = 0;

    float Width() const noexcept override { return W; }
    float Height() const noexcept override { return H; }
    void FillRect(const StarboardCtr::TitleOverlayRect&, uint32_t, float) override {}
    void StrokeRect(const StarboardCtr::TitleOverlayRect&, uint32_t, float, float) override {}
    void FillCircle(float, float, float, uint32_t) override { ++Circles; }
    void StrokeCircle(float, float, float, uint32_t, float) override { ++Strokes; }
    void FillTriangle(float, float, float, float, float, float, uint32_t) override {}
    StarboardCtr::TitleOverlaySize MeasureText(StarboardCtr::TitleOverlayFont, float, std::string_view) override {
        return {};
    }
    void Text(StarboardCtr::TitleOverlayFont, float, float, float, uint32_t, std::string_view, float) override {}
    void Image(uint32_t, const StarboardCtr::TitleOverlayRect&, float, float, float, float, uint32_t) override {
        ++Images;
    }
    void ButtonGlyph(uint32_t, float, float, float, float) override {}
    void ScreenRegion(const StarboardCtr::TitleOverlayScreenRegion&) override {}
};

void TestStarCoinSlotsOverlayAndDecoders() {
    const auto& hooks = StarboardCtr::GetTitleHooks();
    Require(hooks.NativeOverlay.Enabled() && hooks.NativeOverlay.NeedsLowerScreen &&
                hooks.NativeOverlay.LowerPicture != nullptr,
            "NSMB2 must wire NSMBUD NativeOverlay with dynamic LowerPicture mode");

    // Verify 1080p and 720p slot alignment matches LowerHudRegion 3 (collected Star Coins)
    // in NSMBUD top-left Row 2 directly beneath Lives and above Coins.
    const auto s0 = Nsmb2StarCoinSlotsOverlay::ComputeSlotGeometry(0U, 1920.0F, 1080.0F);
    const auto s1 = Nsmb2StarCoinSlotsOverlay::ComputeSlotGeometry(1U, 1920.0F, 1080.0F);
    const auto s2 = Nsmb2StarCoinSlotsOverlay::ComputeSlotGeometry(2U, 1920.0F, 1080.0F);
    Require(s0.Diameter > 53.0F && s0.Diameter < 55.0F,
            "1080p Star Coin slot diameter must match 40*0.30*4.5 = 54 px");
    Require(s0.CenterX - s0.Diameter * 0.5F >= 38.0F &&
                s0.CenterX < s1.CenterX && s1.CenterX < s2.CenterX &&
                s2.CenterX + s2.Diameter * 0.5F < 280.0F,
            "Star Coin slots must order left-to-right cleanly in NSMBUD top-left Row 2");
    Require(s0.CenterY - s0.Diameter * 0.5F >= 100.0F &&
                s0.CenterY + s0.Diameter * 0.5F <= 165.0F,
            "Star Coin slots must sit cleanly between Lives (~88px) and Coins (~178px) at 1080p");
    const auto s0h = Nsmb2StarCoinSlotsOverlay::ComputeSlotGeometry(0U, 1280.0F, 720.0F);
    Require(s0h.Diameter > 35.0F && s0h.Diameter < 37.0F,
            "720p Star Coin slot diameter must match 40*0.30*3.0 = 36 px");

    // Verify visibility gating and per-slot collection hiding.
    Nsmb2StarCoinSlotsOverlay overlay;
    StarboardCtr::TitleOverlayInput in{};
    in.LowerHudPresent = true;
    in.LowerMarks[0] = {Nsmb2StarCoinSlotsOverlay::kProbeScore1P, 31.7F, 169.0F, 165.4F, 195.6F};
    in.LowerMarkCount = 1U;
    (void)overlay.HandleInput(in);
    Require(overlay.Visible(), "uncollected 1P course must show all 3 empty Star Coin slots");
    {
        RecordingCanvas canvas;
        overlay.Draw(canvas, 0.0);
        Require(canvas.Circles == 3 && canvas.Strokes == 3,
                "3 uncollected slots should draw 3 subtle circles + fallback rings when no RomFS");
    }

    // Collect slot 1 (middle Star Coin at lower X=96): only slots 0 and 2 remain drawn.
    in.LowerMarks[1] = {Nsmb2StarCoinSlotsOverlay::kProbeStarCoin, 76.0F, 99.0F, 116.0F, 139.0F};
    in.LowerMarkCount = 2U;
    (void)overlay.HandleInput(in);
    Require(overlay.Visible() && !overlay.Collected()[0] && overlay.Collected()[1] && !overlay.Collected()[2],
            "collecting middle Star Coin must mark slot 1 collected");
    {
        RecordingCanvas canvas;
        overlay.Draw(canvas, 0.0);
        Require(canvas.Circles == 2 && canvas.Strokes == 2,
                "only the 2 uncollected slots should draw");
    }

    // All 3 collected -> overlay hides completely.
    in.LowerMarks[2] = {Nsmb2StarCoinSlotsOverlay::kProbeStarCoin, 25.0F, 99.0F, 65.0F, 139.0F};
    in.LowerMarks[3] = {Nsmb2StarCoinSlotsOverlay::kProbeStarCoin, 127.0F, 99.0F, 167.0F, 139.0F};
    in.LowerMarkCount = 4U;
    (void)overlay.HandleInput(in);
    Require(!overlay.Visible(), "collecting all 3 Star Coins must hide empty slot overlay");

    // Coin Rush (no 1P Score mark), Pause (LowerScreenShown), Fade, and HideHud all hide.
    in.LowerMarkCount = 0U;
    (void)overlay.HandleInput(in);
    Require(!overlay.Visible(), "absent 1P Score mark (Coin Rush) must hide 1P Star Coin slots");
    in.LowerMarks[0] = {Nsmb2StarCoinSlotsOverlay::kProbeScore1P, 31.7F, 169.0F, 165.4F, 195.6F};
    in.LowerMarkCount = 1U;
    in.LowerScreenShown = true;
    (void)overlay.HandleInput(in);
    Require(!overlay.Visible(), "LowerScreenShown (Pause/Modal) must hide Star Coin slots");
    in.LowerScreenShown = false;
    in.UpperFadeAlpha = 0.5F;
    (void)overlay.HandleInput(in);
    Require(!overlay.Visible(), "UpperFadeAlpha must hide Star Coin slots during transitions");

    // Verify synthetic darc + CLIM LA4 decoding (8x8 Morton tile).
    std::vector<uint8_t> clim(64U + 0x28U, 0U);
    clim[0] = 0xF8U; // Morton pixel (0,0) -> outY = 7, outX = 0: L=255, A=136
    const size_t f = 64U;
    std::memcpy(clim.data() + f, "CLIM", 4U);
    clim[f + 4U] = 0xFFU;
    clim[f + 5U] = 0xFEU;
    std::memcpy(clim.data() + f + 0x14U, "imag", 4U);
    clim[f + 0x1CU] = 8U; // width
    clim[f + 0x1EU] = 8U; // height
    clim[f + 0x20U] = 2U; // LA4
    const auto decoded = DecodeNsmb2ClimLa4(clim);
    Require(decoded.has_value() && decoded->Width == 8U && decoded->Height == 8U &&
                decoded->Rgba8[(7U * 8U + 0U) * 4U + 0U] == 255U &&
                decoded->Rgba8[(7U * 8U + 0U) * 4U + 3U] == 136U,
            "DecodeNsmb2ClimLa4 must decode Morton LA4 with bottom-up CLIM Y-flip");

    // Wrap that CLIM in a minimal valid 2-entry darc (root + "icon.bclim").
    const std::string_view fname = "icon.bclim";
    std::vector<uint8_t> darc;
    const uint32_t tableOff = 0x1CU;
    const uint32_t namesOff = tableOff + 2U * 12U;
    const uint32_t nameBytes = 2U + static_cast<uint32_t>((fname.size() + 1U) * 2U);
    const uint32_t dataOff = (namesOff + nameBytes + 3U) & ~3U;
    darc.resize(dataOff + clim.size(), 0U);
    std::memcpy(darc.data(), "darc", 4U);
    darc[4] = 0xFFU;
    darc[5] = 0xFEU;
    darc[0x10] = static_cast<uint8_t>(tableOff);
    const uint32_t tableLen = dataOff - tableOff;
    darc[0x14] = static_cast<uint8_t>(tableLen);
    // Entry 0 (root dir): flags=0x01000000, count=2
    darc[tableOff + 3U] = 0x01U;
    darc[tableOff + 8U] = 2U;
    // Entry 1 (file): nameRel=2, dataOff, dataLen
    darc[tableOff + 12U] = 2U;
    darc[tableOff + 16U] = static_cast<uint8_t>(dataOff);
    darc[tableOff + 20U] = static_cast<uint8_t>(clim.size());
    for (size_t i = 0U; i < fname.size(); ++i) {
        darc[namesOff + 2U + i * 2U] = static_cast<uint8_t>(fname[i]);
    }
    std::memcpy(darc.data() + dataOff, clim.data(), clim.size());
    const auto found = FindNsmb2DarcFile(darc, fname);
    Require(found.has_value() && found->size() == clim.size() &&
                std::memcmp(found->data(), clim.data(), clim.size()) == 0,
            "FindNsmb2DarcFile must locate named file inside uncompressed darc archive");
    Require(!FindNsmb2DarcFile(darc, "missing.bclim").has_value(),
            "FindNsmb2DarcFile must return nullopt for absent files");
    overlay.Shutdown();
}

void TestTitleLogoScaleHook() {
    for (const auto& build : kNsmb2KnownBuilds) {
        Require(build.TitleMenuDrawVtableSlot != 0U &&
                    build.TitleMenuDrawOrigPc != 0U &&
                    build.OpeningDemoMgrPtr != 0U,
                "All 10 worldwide builds must expose verified ScTitleMenu::execute title logo hook targets");

        FakeHookMemory mem;
        for (const auto& [addr, word] : build.Words) {
            mem.Words[addr] = word;
        }
        mem.Words[build.CourseSceneDrawVtableSlot] = build.CourseSceneDrawOrigPc;
        mem.Words[build.TitleMenuDrawVtableSlot] = build.TitleMenuDrawOrigPc;

        constexpr uint32_t kDemoPtr = 0x14001000U;
        constexpr uint32_t kAnimPtr = 0x14005000U;
        constexpr uint32_t kNwModel = 0x14006000U;
        mem.Words[build.OpeningDemoMgrPtr] = kDemoPtr;
        mem.Words[kDemoPtr + Nsmb2RuntimeHooks::kOpeningDemoTitleLogoOff] = kAnimPtr;
        mem.Words[kAnimPtr + Nsmb2RuntimeHooks::kAnimModelNwModelOff] = kNwModel;
        // Populate 3x4 identity transform matrix + ty = 10.0F + dirtyFlags = 0.
        for (uint32_t off = 0U; off < 0x40U; off += 4U) {
            mem.Words[kNwModel + Nsmb2RuntimeHooks::kNwModelMatrixOff + off] = 0U;
        }
        mem.Words[kNwModel + Nsmb2RuntimeHooks::kNwModelMatrixOff + 0x00U] = std::bit_cast<uint32_t>(1.0F);
        mem.Words[kNwModel + Nsmb2RuntimeHooks::kNwModelMatrixOff + 0x14U] = std::bit_cast<uint32_t>(1.0F);
        mem.Words[kNwModel + Nsmb2RuntimeHooks::kNwModelMatrixOff + 0x28U] = std::bit_cast<uint32_t>(1.0F);
        mem.Words[kNwModel + Nsmb2RuntimeHooks::kNwModelMatrixOff + 0x1CU] = std::bit_cast<uint32_t>(10.0F);

        Nsmb2RuntimeHooks hooks;
        Require(hooks.Update(mem) && hooks.GetStats().Region == build.Region &&
                    hooks.GetStats().TitleLogoHookPatched,
                "Update() must patch ScTitleMenu::execute vtable slot on every regional build");
        Require(mem.Words[build.TitleMenuDrawVtableSlot] == Nsmb2RuntimeHooks::kTitleDrawPreHookPc,
                "ScTitleMenu::execute vtable slot must hold kTitleDrawPreHookPc");

        uint32_t regs[16]{};
        StarboardCtr::TitleCheatGuestState st{regs};
        uint32_t nextPc = 0U;
        Require(hooks.ExecuteHook(Nsmb2RuntimeHooks::kTitleDrawPreHookPc, st, mem, &nextPc) &&
                    nextPc == build.TitleMenuDrawOrigPc,
                "TitleLogo pre-hook must branch cleanly to regional ScTitleMenu::execute");
        Require(std::fabs(std::bit_cast<float>(mem.Words[kNwModel + Nsmb2RuntimeHooks::kNwModelMatrixOff + 0x00U]) -
                          Nsmb2RuntimeHooks::kTitleLogoScale) < 1e-5F &&
                    std::fabs(std::bit_cast<float>(mem.Words[kNwModel + Nsmb2RuntimeHooks::kNwModelMatrixOff + 0x14U]) -
                              Nsmb2RuntimeHooks::kTitleLogoScale) < 1e-5F &&
                    std::fabs(std::bit_cast<float>(mem.Words[kNwModel + Nsmb2RuntimeHooks::kNwModelMatrixOff + 0x28U]) -
                              Nsmb2RuntimeHooks::kTitleLogoScale) < 1e-5F,
                "TitleLogo pre-hook must smoothly scale title_logo.bcres to kTitleLogoScale on Frame 0");
        Require(std::fabs(std::bit_cast<float>(mem.Words[kNwModel + Nsmb2RuntimeHooks::kNwModelMatrixOff + 0x1CU]) -
                          (10.0F + Nsmb2RuntimeHooks::kTitleLogoLiftY)) < 1e-5F &&
                    (mem.Words[kNwModel + Nsmb2RuntimeHooks::kNwModelDirtyFlagsOff] &
                     Nsmb2RuntimeHooks::kNwModelDirtyBit) != 0U,
                "TitleLogo pre-hook must lift Y and mark nw::gfx::Model dirty bit 0x800");

        // Second frame with matrix already scaled must NOT compound scale or Y lift!
        Require(hooks.ExecuteHook(Nsmb2RuntimeHooks::kTitleDrawPreHookPc, st, mem, &nextPc) &&
                    hooks.GetStats().TitleLogoScaledCalls == 1U,
                "TitleLogo pre-hook must stay idempotent and never compound scale across frames");
    }
}

void TestUiGuestStateAndRealCodeBinsAllRegions() {
    // 1. Fail-closed Unknown lookup + all 10 builds resolve cleanly and stay
    //    100% consistent with kNsmb2KnownBuilds & kNsmb2CoopBuilds.
    Require(FindNsmb2UiAddresses(Nsmb2BuildRegion::Unknown) == nullptr,
            "FindNsmb2UiAddresses(Unknown) must fail closed with nullptr");
    Require(nsmb2_coop::FindNsmb2CoopBuild(Nsmb2BuildRegion::Unknown) == nullptr,
            "FindNsmb2CoopBuild(Unknown) must fail closed with nullptr");

    for (const auto& build : kNsmb2KnownBuilds) {
        const Nsmb2UiAddressTable* ui = FindNsmb2UiAddresses(build.Region);
        const nsmb2_coop::Nsmb2CoopBuild* coop = nsmb2_coop::FindNsmb2CoopBuild(build.Region);
        Require(ui != nullptr && ui->Supported && coop != nullptr,
                "All 10 worldwide builds must resolve non-null UI and Co-op address tables");
        if (ui == nullptr || coop == nullptr) {
            continue;
        }
        Require(ui->SceneMgrStateAddr != 0U && ui->StateIdNull != 0U &&
                    ui->StateIdHidden != 0U && ui->StateIdOpening != 0U &&
                    ui->StateIdActive != 0U && ui->StateIdClosing != 0U &&
                    ui->StateIdEnd != 0U && ui->StateIdInit != 0U &&
                    ui->TitleModeSelectInstance != 0U && ui->PlayerSelectInstance != 0U &&
                    ui->MarioSelectInstance != 0U && ui->FileSelectInstance != 0U &&
                    ui->OptionInstance != 0U && ui->CommonWindowAInstance != 0U &&
                    ui->CourseSelectInstance != 0U && ui->ScCourseInstance != 0U &&
                    ui->CourseInfoInstance != 0U && ui->NetGameMgrInstance != 0U &&
                    ui->GameDataInstance != 0U && ui->SaveMgrInstance != 0U &&
                    ui->SaveBufferPtr != 0U && ui->OpeningDemoMgrInstance != 0U &&
                    ui->WipeMgrTopInstance != 0U && ui->WipeMgrBottomInstance != 0U &&
                    ui->CoursePauseMgrInstance != 0U && ui->MapPauseMgrInstance != 0U &&
                    ui->GameInfoInstance != 0U,
                "All 27 UI guest-state addresses must be non-zero across all 10 builds");
        Require(ui->SceneMgrStateAddr == coop->Addresses.SceneMgrStateAddr &&
                    ui->StateIdHidden == coop->Addresses.TitleLayoutClosedStateId &&
                    ui->TitleModeSelectInstance == coop->Addresses.TitleModeLayoutPtr &&
                    ui->ScCourseInstance == coop->Addresses.ScCoursePtr &&
                    ui->NetGameMgrInstance == coop->Addresses.NetGameMgrPtr &&
                    ui->WipeMgrTopInstance == coop->Addresses.WipeMgrTopPtr &&
                    ui->WipeMgrBottomInstance == coop->Addresses.WipeMgrBottomPtr &&
                    ui->GameInfoInstance == coop->Addresses.GameInfoPtr &&
                    ui->OpeningDemoMgrInstance == build.OpeningDemoMgrPtr,
                "Shared singletons across UI, Co-op, and Build tables must agree bit-for-bit");
    }

    // Verify KOR/TWN Standard and all 5 Gold/Special builds carry their verified
    // shifted .data/.bss addresses vs EUR Standard.
    const auto* eurUi = FindNsmb2UiAddresses(Nsmb2BuildRegion::Europe);
    const auto* usaUi = FindNsmb2UiAddresses(Nsmb2BuildRegion::NorthAmerica);
    const auto* jpnUi = FindNsmb2UiAddresses(Nsmb2BuildRegion::Japan);
    const auto* korUi = FindNsmb2UiAddresses(Nsmb2BuildRegion::Korea);
    const auto* twnUi = FindNsmb2UiAddresses(Nsmb2BuildRegion::Taiwan);
    const auto* eurSeUi = FindNsmb2UiAddresses(Nsmb2BuildRegion::EuropeSpecial);
    const auto* usaGeUi = FindNsmb2UiAddresses(Nsmb2BuildRegion::NorthAmericaGold);
    const auto* jpnGeUi = FindNsmb2UiAddresses(Nsmb2BuildRegion::JapanGold);
    const auto* korGeUi = FindNsmb2UiAddresses(Nsmb2BuildRegion::KoreaGold);
    const auto* twnGeUi = FindNsmb2UiAddresses(Nsmb2BuildRegion::TaiwanGold);
    Require(eurUi != nullptr && usaUi != nullptr && jpnUi != nullptr &&
                korUi != nullptr && twnUi != nullptr &&
                eurSeUi != nullptr && usaGeUi != nullptr && jpnGeUi != nullptr &&
                korGeUi != nullptr && twnGeUi != nullptr,
            "All 10 worldwide UI address pointers must be non-null");
    if (eurUi != nullptr && korUi != nullptr && twnUi != nullptr &&
        eurSeUi != nullptr && usaGeUi != nullptr && jpnGeUi != nullptr &&
        korGeUi != nullptr && twnGeUi != nullptr) {
        Require(korUi->SceneMgrStateAddr == eurUi->SceneMgrStateAddr + 0x40U &&
                    korUi->StateIdHidden == eurUi->StateIdHidden + 0x78U &&
                    korUi->NetGameMgrInstance == eurUi->NetGameMgrInstance + 0x38U &&
                    korUi->WipeMgrTopInstance == eurUi->WipeMgrTopInstance + 0x40U &&
                    korUi->ScCourseInstance == eurUi->ScCourseInstance &&
                    korUi->OpeningDemoMgrInstance == eurUi->OpeningDemoMgrInstance &&
                    twnUi->SceneMgrStateAddr == korUi->SceneMgrStateAddr &&
                    twnUi->StateIdHidden == korUi->StateIdHidden &&
                    twnUi->NetGameMgrInstance == korUi->NetGameMgrInstance,
                "KOR/TWN shifted .data (+0x40/+0x38) and .bss (+0x78) UI addresses must match verified dumps");
        Require(eurSeUi->SceneMgrStateAddr == eurUi->SceneMgrStateAddr + 0x1070U &&
                    eurSeUi->StateIdHidden == eurUi->StateIdHidden + 0x13D8U &&
                    eurSeUi->NetGameMgrInstance == eurUi->NetGameMgrInstance + 0x10E0U &&
                    eurSeUi->WipeMgrTopInstance == eurUi->WipeMgrTopInstance + 0x1070U &&
                    eurSeUi->ScCourseInstance == eurUi->ScCourseInstance + 0x1028U &&
                    eurSeUi->OpeningDemoMgrInstance == eurUi->OpeningDemoMgrInstance + 0x1000U &&
                    usaGeUi->SceneMgrStateAddr == eurSeUi->SceneMgrStateAddr &&
                    jpnGeUi->SceneMgrStateAddr == eurSeUi->SceneMgrStateAddr &&
                    korGeUi->SceneMgrStateAddr == eurSeUi->SceneMgrStateAddr &&
                    twnGeUi->SceneMgrStateAddr == eurSeUi->SceneMgrStateAddr &&
                    korGeUi->StateIdHidden == eurSeUi->StateIdHidden &&
                    twnGeUi->NetGameMgrInstance == eurSeUi->NetGameMgrInstance,
                "All 5 Gold/Special Edition builds must match verified unified .data/.bss UI addresses");
    }

    // 2. End-to-end Nsmb2CheatsUpdate() across ALL 10 builds (Standard + Gold/Special)
    //    + Unknown fail-closed!
    struct ByteCheatMemory {
        std::unordered_map<uint32_t, uint8_t> Bytes;

        void PutU8(uint32_t addr, uint8_t val) { Bytes[addr] = val; }
        void PutU16(uint32_t addr, uint16_t val) {
            Bytes[addr] = static_cast<uint8_t>(val & 0xFFU);
            Bytes[addr + 1U] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
        }
        void PutU32(uint32_t addr, uint32_t val) {
            for (uint32_t i = 0U; i < 4U; ++i) {
                Bytes[addr + i] = static_cast<uint8_t>((val >> (i * 8U)) & 0xFFU);
            }
        }
        [[nodiscard]] uint32_t GetU32(uint32_t addr) const noexcept {
            uint32_t out = 0U;
            for (uint32_t i = 0U; i < 4U; ++i) {
                const auto it = Bytes.find(addr + i);
                if (it == Bytes.end()) return 0U;
                out |= static_cast<uint32_t>(it->second) << (i * 8U);
            }
            return out;
        }
        [[nodiscard]] StarboardCtr::TitleCheatMemory Bridge() noexcept {
            StarboardCtr::TitleCheatMemory m{};
            m.Context = this;
            m.IsMappedFn = [](void* ctx, uint32_t addr, size_t size) noexcept {
                const auto* self = static_cast<const ByteCheatMemory*>(ctx);
                for (size_t i = 0U; i < size; ++i) {
                    if (self->Bytes.find(addr + static_cast<uint32_t>(i)) == self->Bytes.end()) {
                        return false;
                    }
                }
                return size > 0U;
            };
            m.Read8Fn = [](void* ctx, uint32_t addr, uint8_t* out) noexcept {
                const auto* self = static_cast<const ByteCheatMemory*>(ctx);
                const auto it = self->Bytes.find(addr);
                if (it == self->Bytes.end()) return false;
                if (out != nullptr) *out = it->second;
                return true;
            };
            m.Read16Fn = [](void* ctx, uint32_t addr, uint16_t* out) noexcept {
                const auto* self = static_cast<const ByteCheatMemory*>(ctx);
                const auto i0 = self->Bytes.find(addr);
                const auto i1 = self->Bytes.find(addr + 1U);
                if (i0 == self->Bytes.end() || i1 == self->Bytes.end()) return false;
                if (out != nullptr) {
                    *out = static_cast<uint16_t>(i0->second | (static_cast<uint16_t>(i1->second) << 8U));
                }
                return true;
            };
            m.Read32Fn = [](void* ctx, uint32_t addr, uint32_t* out) noexcept {
                const auto* self = static_cast<const ByteCheatMemory*>(ctx);
                uint32_t val = 0U;
                for (uint32_t i = 0U; i < 4U; ++i) {
                    const auto it = self->Bytes.find(addr + i);
                    if (it == self->Bytes.end()) return false;
                    val |= static_cast<uint32_t>(it->second) << (i * 8U);
                }
                if (out != nullptr) *out = val;
                return true;
            };
            m.Write8Fn = [](void* ctx, uint32_t addr, uint8_t val) noexcept {
                auto* self = static_cast<ByteCheatMemory*>(ctx);
                if (self->Bytes.find(addr) == self->Bytes.end()) return false;
                self->Bytes[addr] = val;
                return true;
            };
            m.Write32Fn = [](void* ctx, uint32_t addr, uint32_t val) noexcept {
                auto* self = static_cast<ByteCheatMemory*>(ctx);
                for (uint32_t i = 0U; i < 4U; ++i) {
                    if (self->Bytes.find(addr + i) == self->Bytes.end()) return false;
                }
                self->PutU32(addr, val);
                return true;
            };
            return m;
        }
    };

    const auto& cheats = StarboardCtr::GetTitleHooks().Cheats;
    Require(cheats.Update != nullptr && cheats.NoteStateRestored != nullptr,
            "NSMB2 cheats provider must expose Update and NoteStateRestored");
    for (const auto& build : kNsmb2KnownBuilds) {
        const Nsmb2UiAddressTable* ui = FindNsmb2UiAddresses(build.Region);
        if (ui == nullptr) continue;

        ByteCheatMemory mem;
        for (const auto& [addr, word] : build.Words) {
            mem.PutU32(addr, word);
        }
        mem.PutU32(build.CourseSceneDrawVtableSlot, build.CourseSceneDrawOrigPc);
        mem.PutU32(build.TitleMenuDrawVtableSlot, build.TitleMenuDrawOrigPc);

        constexpr uint32_t kScCourseObj = 0x14100000U;
        constexpr uint32_t kPauseMgrObj = 0x14110000U;
        constexpr uint32_t kPauseTopObj = 0x14111000U;
        constexpr uint32_t kPauseStateObj = 0x14112000U;
        constexpr uint32_t kPausePaneObj = 0x14113000U;

        mem.PutU16(ui->SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrCurrentId,
                   static_cast<uint16_t>(Nsmb2SceneId::Course));
        mem.PutU16(ui->SceneMgrStateAddr + Nsmb2UiOffsets::kSceneMgrPrevId,
                   static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
        mem.PutU32(ui->ScCourseInstance, kScCourseObj);
        mem.PutU8(kScCourseObj + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 0U, 0U);
        mem.PutU8(kScCourseObj + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 1U, 0xFFU);
        mem.PutU8(kScCourseObj + Nsmb2UiOffsets::kScCourseStarCoinCollectors + 2U, 1U);
        mem.PutU8(kScCourseObj + Nsmb2UiOffsets::kScCourseReserveP1Off, 1U); // Fire Flower
        mem.PutU8(kScCourseObj + Nsmb2UiOffsets::kScCourseReserveP2Off, 6U); // Super Leaf

        mem.PutU32(ui->CoursePauseMgrInstance, kPauseMgrObj);
        mem.PutU32(kPauseMgrObj + Nsmb2UiOffsets::kCoursePauseMgrTopOff, kPauseTopObj);
        mem.PutU32(kPauseTopObj + Nsmb2UiOffsets::kStateMgrCurrentState, kPauseStateObj);
        mem.PutU32(kPauseStateObj + Nsmb2UiOffsets::kStateObjectStateId, ui->StateIdActive);
        mem.PutU32(kPauseTopObj + Nsmb2UiOffsets::kPauseTopNullPaneArrayOff, kPausePaneObj);
        mem.PutU32(kPausePaneObj + Nsmb2UiOffsets::kLytPaneTranslateYOff, 0U);

        cheats.NoteStateRestored();
        cheats.Update(mem.Bridge());

        const auto snap = LoadNsmb2UiGuestSnapshot();
        Require(snap.Valid && snap.Scene == Nsmb2SceneId::Course &&
                    snap.CourseStarCoinsValid && snap.CourseStarCoinsLiveMask == 0x05U &&
                    snap.ReserveItemValid && snap.ReserveItemP1 == 1U && snap.ReserveItemP2 == 6U &&
                    snap.CoursePauseTopState == Nsmb2PanelLifecycle::Active,
                "Nsmb2CheatsUpdate must publish valid live UI snapshot on all 10 worldwide builds");
        Require(mem.GetU32(kPausePaneObj + Nsmb2UiOffsets::kLytPaneTranslateYOff) ==
                    Nsmb2UiOffsets::kCoursePauseBannerLiftYBits,
                "Nsmb2CheatsUpdate must lift PauseTop_00 N_Pause_00 on all 10 worldwide builds");
    }

    // Fail-closed on Unknown build: snapshot stays invalid and Pause banner is untouched!
    {
        ByteCheatMemory badMem;
        for (const auto& [addr, word] : kNsmb2KnownBuilds[0].Words) {
            badMem.PutU32(addr, word ^ 0x55AA55AAU);
        }
        cheats.NoteStateRestored();
        cheats.Update(badMem.Bridge());
        const auto snap = LoadNsmb2UiGuestSnapshot();
        Require(!snap.Valid, "Unknown build must fail closed and never publish a UI guest snapshot");
    }
    cheats.NoteStateRestored();

    // 3. Optional real-binary bit-for-bit verification against all 10 worldwide code.bin dumps
    //    when NSMB2_TEST_CODE_DIR is set (never hardcodes local host paths).
    const char* codeDirEnv = std::getenv("NSMB2_TEST_CODE_DIR");
    if (codeDirEnv != nullptr && codeDirEnv[0] != '\0') {
        struct RegionalBinSpec {
            Nsmb2BuildRegion Region;
            const char* Filename;
            size_t ExpectedSize;
        };
        constexpr std::array<RegionalBinSpec, 10U> kBinSpecs{{
            {Nsmb2BuildRegion::Europe,           "EUR_code.bin",      5255168U},
            {Nsmb2BuildRegion::NorthAmerica,     "USA_code.bin",      5255168U},
            {Nsmb2BuildRegion::Japan,            "JPN_code.bin",      5255168U},
            {Nsmb2BuildRegion::Korea,            "KOR_code.bin",      5255168U},
            {Nsmb2BuildRegion::Taiwan,           "TWN_code.bin",      5255168U},
            {Nsmb2BuildRegion::EuropeSpecial,    "EUR_GOLD_code.bin", 5263360U},
            {Nsmb2BuildRegion::NorthAmericaGold, "USA_GOLD_code.bin", 5263360U},
            {Nsmb2BuildRegion::JapanGold,        "JPN_GOLD_code.bin", 5263360U},
            {Nsmb2BuildRegion::KoreaGold,        "KOR_GOLD_code.bin", 5263360U},
            {Nsmb2BuildRegion::TaiwanGold,       "TWN_GOLD_code.bin", 5263360U},
        }};

        struct CodeBinView {
            std::vector<uint8_t> Data;
            [[nodiscard]] bool Read32(uint32_t addr, uint32_t* out) const noexcept {
                if (addr < 0x00100000U || (addr & 3U) != 0U) return false;
                const size_t off = static_cast<size_t>(addr - 0x00100000U);
                if (off + 4U > Data.size()) return false;
                if (out != nullptr) {
                    *out = StarboardCtr::ReadLe32(Data.data() + off);
                }
                return true;
            }
        };

        const std::filesystem::path dir(codeDirEnv);
        for (size_t i = 0U; i < kBinSpecs.size(); ++i) {
            const auto& spec = kBinSpecs[i];
            const auto& build = kNsmb2KnownBuilds[i];
            const std::filesystem::path binPath = dir / spec.Filename;
            std::ifstream in(binPath, std::ios::binary);
            Require(in.good(), "NSMB2_TEST_CODE_DIR must contain all 10 worldwide code.bin files");
            if (!in.good()) continue;

            CodeBinView view;
            view.Data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            Require(view.Data.size() == spec.ExpectedSize,
                    "Worldwide code.bin size must match exact Standard (5,255,168) or Gold/Special (5,263,360) size");

            const auto outcome = ProbeNsmb2Build(view);
            Require(outcome.Status == StarboardCtr::SignatureProbeStatus::Match &&
                        outcome.Build == &build && outcome.Build->Region == spec.Region,
                    "Real code.bin must match its exact 10-word build signature");

            // Verify CourseScene::draw & ScTitleMenu::execute .rodata vtable slots and ARM32 prologues!
            uint32_t courseSlotWord = 0U;
            uint32_t coursePrologue = 0U;
            uint32_t titleSlotWord = 0U;
            uint32_t titlePrologue = 0U;
            Require(view.Read32(build.CourseSceneDrawVtableSlot, &courseSlotWord) &&
                        courseSlotWord == build.CourseSceneDrawOrigPc,
                    "Real code.bin CourseScene::draw vtable slot must match CourseSceneDrawOrigPc bit-for-bit");
            Require(view.Read32(build.CourseSceneDrawOrigPc, &coursePrologue) &&
                        (coursePrologue & 0xFFFF0000U) == 0xE92D0000U,
                    "Real code.bin CourseScene::draw must start with valid ARM32 push prologue");
            Require(view.Read32(build.TitleMenuDrawVtableSlot, &titleSlotWord) &&
                        titleSlotWord == build.TitleMenuDrawOrigPc,
                    "Real code.bin ScTitleMenu::execute vtable slot must match TitleMenuDrawOrigPc bit-for-bit");
            Require(view.Read32(build.TitleMenuDrawOrigPc, &titlePrologue) &&
                        (titlePrologue & 0xFFFF0000U) == 0xE92D0000U,
                    "Real code.bin ScTitleMenu::execute must start with valid ARM32 push prologue");

            // Confirm zero cross-build signature matches on real binaries.
            for (size_t j = 0U; j < kNsmb2KnownBuilds.size(); ++j) {
                if (i == j) continue;
                size_t matchedWords = 0U;
                for (const auto& [addr, expected] : kNsmb2KnownBuilds[j].Words) {
                    uint32_t actual = 0U;
                    if (view.Read32(addr, &actual) && actual == expected) {
                        ++matchedWords;
                    }
                }
                Require(matchedWords == 0U,
                        "Real code.bin must have 0/10 cross-build signature collisions");
            }
        }
        std::printf("nsmb2_hooks_tests: verified 10/10 real worldwide code.bin binaries via NSMB2_TEST_CODE_DIR\n");
    }
}

void TestGraphicsDefaultsAndMigration() {
    char tmpl[] = "/tmp/nsmb2_v4_mig_XXXXXX";
    const char* root = mkdtemp(tmpl);
    Require(root != nullptr, "mkdtemp for NSMB2 v4 migration test");
    if (root == nullptr) {
        return;
    }
    const std::filesystem::path dir(root);
    const auto writeFile = [](const std::filesystem::path& p, std::string_view s) {
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        f.write(s.data(), static_cast<std::streamsize>(s.size()));
    };
    const auto readFile = [](const std::filesystem::path& p) {
        std::ifstream f(p, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    const auto clearDir = [&](const std::filesystem::path& p) {
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(p, ec)) {
            std::filesystem::remove_all(entry.path(), ec);
        }
    };

    constexpr std::string_view kExpectedWave13PostTune =
        "look=neutral ev=-0.04 gamma=1.05 sat=0.02 vib=0.18 cas=0.0 casfar=0.0\n";

    // 1. Existing v6 Switch SD config (.nsmb2_v6_wave11_crisp + edgeaa=0.0 + early_submit=0):
    //    v6->v7 migration upgrades untouched post_tune -> Wave 13G 4K-matched grade and
    //    early_submit 0->64, preserves aniso=8, and writes v7 marker.
    writeFile(dir / ".nsmb2_v6_wave11_crisp", "1\n");
    writeFile(dir / "fxaa", "1\n");
    writeFile(dir / "post_tune", "look=neutral cas=0.0 edgeaa=0.0\n");
    writeFile(dir / "deko3d_aniso", "8\n");
    writeFile(dir / "hd_texture_max_dim", "2048\n");
    writeFile(dir / "deko3d_early_submit", "0\n");
    writeFile(dir / "post_grade", "1\n");
    writeFile(dir / "post_ao", "0\n");
    writeFile(dir / "post_bloom", "0\n");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root),
            "v6->v7 migration must run when .nsmb2_v7_wave13_4k_grade marker is absent");
    Require(readFile(dir / "fxaa") == "1\n" &&
                readFile(dir / "post_tune") == kExpectedWave13PostTune &&
                readFile(dir / "deko3d_aniso") == "8\n" &&
                readFile(dir / "hd_texture_max_dim") == "2048\n" &&
                readFile(dir / "deko3d_early_submit") == "40\n" &&
                readFile(dir / "post_grade") == "1\n" &&
                readFile(dir / "post_ao") == "0\n" &&
                readFile(dir / "post_bloom") == "0\n" &&
                std::filesystem::exists(dir / ".nsmb2_v6_wave11_crisp") &&
                std::filesystem::exists(dir / ".nsmb2_v7_wave13_4k_grade"),
            "v6->v7 migration must upgrade untouched v6 post_tune, early_submit 0->64, and write v7 marker");

    // 1a. Existing v5 Switch SD config (.nsmb2_v5_zero_hitch_4k + edgeaa=1.0 + aniso=4 + early_submit=0):
    //     v5->v7 migration upgrades post_tune -> Wave 13G, aniso 4->8, early_submit 0->64, writes v7 marker.
    clearDir(dir);
    writeFile(dir / ".nsmb2_v5_zero_hitch_4k", "1\n");
    writeFile(dir / "fxaa", "1\n");
    writeFile(dir / "post_tune", "look=neutral cas=0.0 edgeaa=1.0\n");
    writeFile(dir / "deko3d_aniso", "4\n");
    writeFile(dir / "hd_texture_max_dim", "2048\n");
    writeFile(dir / "deko3d_early_submit", "0\n");
    writeFile(dir / "post_grade", "1\n");
    writeFile(dir / "post_ao", "0\n");
    writeFile(dir / "post_bloom", "0\n");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root),
            "v5->v7 migration must run when .nsmb2_v7_wave13_4k_grade marker is absent");
    Require(readFile(dir / "fxaa") == "1\n" &&
                readFile(dir / "post_tune") == kExpectedWave13PostTune &&
                readFile(dir / "deko3d_aniso") == "8\n" &&
                readFile(dir / "hd_texture_max_dim") == "2048\n" &&
                readFile(dir / "deko3d_early_submit") == "40\n" &&
                readFile(dir / "post_grade") == "1\n" &&
                readFile(dir / "post_ao") == "0\n" &&
                readFile(dir / "post_bloom") == "0\n" &&
                std::filesystem::exists(dir / ".nsmb2_v5_zero_hitch_4k") &&
                std::filesystem::exists(dir / ".nsmb2_v6_wave11_crisp") &&
                std::filesystem::exists(dir / ".nsmb2_v7_wave13_4k_grade"),
            "v5->v7 migration must upgrade untouched post_tune, aniso 4->8, early_submit 0->64, and write v7 marker");

    // 1b. Existing v3 Switch SD config (.nsmb2_v3_1080p + default post_tune="look=neutral cas=0.20\n"):
    //     v3->v7 migration upgrades post_tune -> Wave 13G, preserves aniso=8, seeds dim=2048 & early_submit=64.
    clearDir(dir);
    writeFile(dir / ".nsmb2_v3_1080p", "1\n");
    writeFile(dir / "fxaa", "1\n");
    writeFile(dir / "post_tune", "look=neutral cas=0.20\n");
    writeFile(dir / "deko3d_aniso", "8\n");
    writeFile(dir / "post_grade", "1\n");
    writeFile(dir / "post_ao", "0\n");
    writeFile(dir / "post_bloom", "0\n");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root),
            "v3->v7 migration must run when .nsmb2_v7_wave13_4k_grade marker is absent");
    Require(readFile(dir / "fxaa") == "1\n" &&
                readFile(dir / "post_tune") == kExpectedWave13PostTune &&
                readFile(dir / "deko3d_aniso") == "8\n" &&
                readFile(dir / "hd_texture_max_dim") == "2048\n" &&
                readFile(dir / "deko3d_early_submit") == "40\n" &&
                readFile(dir / "post_grade") == "1\n" &&
                readFile(dir / "post_ao") == "0\n" &&
                readFile(dir / "post_bloom") == "0\n" &&
                std::filesystem::exists(dir / ".nsmb2_v3_1080p") &&
                std::filesystem::exists(dir / ".nsmb2_v7_wave13_4k_grade"),
            "v3->v7 migration must upgrade default v3 post_tune, keep aniso=8, seed 2048/early_submit=64, and write v7 marker");

    // 2. Idempotency: user editing fxaa/post_tune/aniso/dim/early_submit/budget AFTER v7
    //    migration must survive subsequent boots untouched.
    writeFile(dir / "fxaa", "0\n");
    writeFile(dir / "post_tune", "look=neutral cas=0.0 edgeaa=1.0\n");
    writeFile(dir / "deko3d_aniso", "4\n");
    writeFile(dir / "hd_texture_max_dim", "1024\n");
    writeFile(dir / "deko3d_early_submit", "0\n");
    writeFile(dir / "gl_texture_budget_mb", "192\n");
    Require(!Nsmb2MigrateGraphicsDefaultsInDir(root),
            "subsequent boot with .nsmb2_v7_wave13_4k_grade marker must be a no-op");
    Require(readFile(dir / "fxaa") == "0\n" &&
                readFile(dir / "post_tune") == "look=neutral cas=0.0 edgeaa=1.0\n" &&
                readFile(dir / "deko3d_aniso") == "4\n" &&
                readFile(dir / "hd_texture_max_dim") == "1024\n" &&
                readFile(dir / "deko3d_early_submit") == "0\n" &&
                readFile(dir / "gl_texture_budget_mb") == "192\n",
            "v7 marker must prevent re-migrating explicit user edits after migration");

    // 3. Existing v6 SD config WITH explicit user customizations (fxaa=0, custom post_tune,
    //    custom aniso=16, custom dim=1024, custom early_submit=32, grade/budget): must preserve ALL.
    clearDir(dir);
    writeFile(dir / ".nsmb2_v6_wave11_crisp", "1\n");
    writeFile(dir / "fxaa", "0\n");
    writeFile(dir / "post_tune", "look=cinematic cas=0.45\n");
    writeFile(dir / "deko3d_aniso", "16\n");
    writeFile(dir / "hd_texture_max_dim", "1024\n");
    writeFile(dir / "deko3d_early_submit", "32\n");
    writeFile(dir / "post_grade", "0\n");
    writeFile(dir / "post_ao", "1\n");
    writeFile(dir / "post_bloom", "1\n");
    writeFile(dir / "gl_texture_budget_mb", "192\n");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root),
            "v6 dir with custom user overrides must still write v7 marker once");
    Require(readFile(dir / "fxaa") == "0\n" &&
                readFile(dir / "post_tune") == "look=cinematic cas=0.45\n" &&
                readFile(dir / "deko3d_aniso") == "16\n" &&
                readFile(dir / "hd_texture_max_dim") == "1024\n" &&
                readFile(dir / "deko3d_early_submit") == "32\n" &&
                readFile(dir / "post_grade") == "0\n" &&
                readFile(dir / "post_ao") == "1\n" &&
                readFile(dir / "post_bloom") == "1\n" &&
                readFile(dir / "gl_texture_budget_mb") == "192\n" &&
                std::filesystem::exists(dir / ".nsmb2_v7_wave13_4k_grade"),
            "v6->v7 migration must preserve explicit custom fxaa, post_tune, aniso, hd_texture_max_dim, early_submit, grade, and budget");

    // 4. Existing v2 Switch SD config (.nsmb2_v2_1080p + fxaa=0, no post_tune/aniso):
    //    migration upgrades v2 fxaa 0->1, seeds Wave 13G post_tune, aniso=8, dim=2048, early_submit=64.
    clearDir(dir);
    writeFile(dir / ".nsmb2_v2_1080p", "1\n");
    writeFile(dir / "fxaa", "0\n");
    writeFile(dir / "post_grade", "1\n");
    writeFile(dir / "post_ao", "0\n");
    writeFile(dir / "post_bloom", "0\n");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root),
            "v2->v7 migration must run when .nsmb2_v7_wave13_4k_grade marker is absent");
    Require(readFile(dir / "fxaa") == "1\n" &&
                readFile(dir / "post_tune") == kExpectedWave13PostTune &&
                readFile(dir / "deko3d_aniso") == "8\n" &&
                readFile(dir / "hd_texture_max_dim") == "2048\n" &&
                readFile(dir / "deko3d_early_submit") == "40\n" &&
                readFile(dir / "post_grade") == "1\n" &&
                readFile(dir / "post_ao") == "0\n" &&
                readFile(dir / "post_bloom") == "0\n" &&
                std::filesystem::exists(dir / ".nsmb2_v2_1080p") &&
                std::filesystem::exists(dir / ".nsmb2_v7_wave13_4k_grade"),
            "v2->v7 migration must upgrade v2 fxaa=0->1, seed Wave 13G defaults, and write v7 marker");

    // 5. Existing v2 SD config WITH explicit user customizations away from v2 defaults:
    clearDir(dir);
    writeFile(dir / ".nsmb2_v2_1080p", "1\n");
    writeFile(dir / "fxaa", "0\n");
    writeFile(dir / "post_tune", "look=cinematic cas=0.45\n");
    writeFile(dir / "deko3d_aniso", "2\n");
    writeFile(dir / "post_grade", "0\n");
    writeFile(dir / "post_ao", "1\n");
    writeFile(dir / "post_bloom", "1\n");
    writeFile(dir / "gl_texture_budget_mb", "192\n");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root),
            "v2 dir with custom user overrides must still run one-time v7 migration");
    Require(readFile(dir / "fxaa") == "1\n" &&
                readFile(dir / "post_tune") == "look=cinematic cas=0.45\n" &&
                readFile(dir / "deko3d_aniso") == "2\n" &&
                readFile(dir / "hd_texture_max_dim") == "2048\n" &&
                readFile(dir / "deko3d_early_submit") == "40\n" &&
                readFile(dir / "post_grade") == "0\n" &&
                readFile(dir / "post_ao") == "1\n" &&
                readFile(dir / "post_bloom") == "1\n" &&
                readFile(dir / "gl_texture_budget_mb") == "192\n" &&
                std::filesystem::exists(dir / ".nsmb2_v7_wave13_4k_grade"),
            "v2->v7 migration must preserve all explicit user overrides away from v2 defaults");

    // 6. Direct pre-v2 (v1) SD upgrade (no markers, fxaa=1, stale budget=256):
    clearDir(dir);
    writeFile(dir / "fxaa", "1\n");
    writeFile(dir / "gl_texture_budget_mb", "256\n");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root),
            "pre-v2 dir without markers must run v7 migration");
    Require(readFile(dir / "fxaa") == "1\n" &&
                readFile(dir / "post_tune") == kExpectedWave13PostTune &&
                readFile(dir / "deko3d_aniso") == "8\n" &&
                readFile(dir / "hd_texture_max_dim") == "2048\n" &&
                readFile(dir / "deko3d_early_submit") == "40\n" &&
                readFile(dir / "post_grade") == "1\n" &&
                readFile(dir / "post_ao") == "0\n" &&
                readFile(dir / "post_bloom") == "0\n" &&
                !std::filesystem::exists(dir / "gl_texture_budget_mb") &&
                std::filesystem::exists(dir / ".nsmb2_v7_wave13_4k_grade"),
            "v1->v7 migration must clear stale gl_texture_budget_mb=256 and seed Wave 13G defaults");

    // 7. Direct pre-v2 SD with custom higher budget (512 MiB & 1024 MiB) & missing fxaa:
    clearDir(dir);
    writeFile(dir / "gl_texture_budget_mb", "512\n");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root),
            "pre-v2 dir with custom 512 MiB budget must run migration");
    Require(readFile(dir / "fxaa") == "1\n" &&
                readFile(dir / "post_tune") == kExpectedWave13PostTune &&
                readFile(dir / "gl_texture_budget_mb") == "512\n",
            "v7 migration must seed missing fxaa=1/post_tune and preserve custom 512 MiB budget");

    clearDir(dir);
    writeFile(dir / "fxaa", "0\n");
    writeFile(dir / "gl_texture_budget_mb", "1024\n");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root),
            "pre-v2 dir with custom 1024 MiB budget must run migration");
    Require(readFile(dir / "fxaa") == "1\n" &&
                readFile(dir / "gl_texture_budget_mb") == "1024\n",
            "v7 migration must preserve custom 1024 MiB budget");

    // 8. Direct pre-v2 SD with stale lower budget (128 MiB) & empty fxaa / whitespace post_tune:
    clearDir(dir);
    writeFile(dir / "fxaa", "");
    writeFile(dir / "post_tune", "  \n");
    writeFile(dir / "gl_texture_budget_mb", " 128 \n");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root),
            "pre-v2 dir with stale 128 MiB budget must run migration");
    Require(readFile(dir / "fxaa") == "1\n" &&
                readFile(dir / "post_tune") == kExpectedWave13PostTune &&
                !std::filesystem::exists(dir / "gl_texture_budget_mb"),
            "v7 migration must clear stale <=256 MiB budget and normalize empty fxaa/post_tune");

    // 9. Full Switch boot order (SeedMissingConfigFiles followed by migration) on a v2 card:
    clearDir(dir);
    writeFile(dir / ".nsmb2_v2_1080p", "1\n");
    writeFile(dir / "fxaa", "0\n");
    writeFile(dir / "post_grade", "1\n");
    writeFile(dir / "post_ao", "0\n");
    writeFile(dir / "post_bloom", "0\n");
    const auto seedRes = StarboardCtr::SeedMissingConfigFiles(dir, kNsmb2DefaultConfigFiles);
    Require(seedRes.Written == 4U && readFile(dir / "fxaa") == "0\n" &&
                readFile(dir / "post_tune") == kExpectedWave13PostTune &&
                readFile(dir / "deko3d_aniso") == "8\n" &&
                readFile(dir / "hd_texture_max_dim") == "2048\n" &&
                readFile(dir / "deko3d_early_submit") == "40\n",
            "SeedMissingConfigFiles must only seed missing post_tune, aniso, hd_texture_max_dim, and early_submit on a v2 SD card");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root) && readFile(dir / "fxaa") == "1\n" &&
                readFile(dir / "post_tune") == kExpectedWave13PostTune &&
                std::filesystem::exists(dir / ".nsmb2_v7_wave13_4k_grade"),
            "full Switch boot order must leave a v2 SD card cleanly upgraded to Wave 13G defaults");

    // 10. Full Switch boot order on a v6 card: SeedMissingConfigFiles writes nothing new,
    //     then migration upgrades v6 default post_tune & early_submit (0->64) and writes v7 marker.
    clearDir(dir);
    writeFile(dir / ".nsmb2_v6_wave11_crisp", "1\n");
    writeFile(dir / "fxaa", "1\n");
    writeFile(dir / "post_tune", "look=neutral cas=0.0 edgeaa=0.0\n");
    writeFile(dir / "deko3d_aniso", "8\n");
    writeFile(dir / "hd_texture_max_dim", "2048\n");
    writeFile(dir / "deko3d_early_submit", "0\n");
    writeFile(dir / "post_grade", "1\n");
    writeFile(dir / "post_ao", "0\n");
    writeFile(dir / "post_bloom", "0\n");
    const auto seedV6Res = StarboardCtr::SeedMissingConfigFiles(dir, kNsmb2DefaultConfigFiles);
    Require(seedV6Res.Written == 0U && readFile(dir / "post_tune") == "look=neutral cas=0.0 edgeaa=0.0\n",
            "SeedMissingConfigFiles must not overwrite existing v6 config files");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root) &&
                readFile(dir / "post_tune") == kExpectedWave13PostTune &&
                readFile(dir / "deko3d_aniso") == "8\n" &&
                readFile(dir / "deko3d_early_submit") == "40\n" &&
                std::filesystem::exists(dir / ".nsmb2_v7_wave13_4k_grade"),
            "full Switch boot order must upgrade a v6 SD card cleanly to Wave 13G defaults");

    // 10b. Existing v7 SD card (.nsmb2_v7_wave13_4k_grade present, early_submit=64) upgrades
    //      untouched early_submit 64->24 and writes .nsmb2_v8_wave28q_early_submit while
    //      preserving explicit user early_submit=0 or 32.
    clearDir(dir);
    writeFile(dir / ".nsmb2_v7_wave13_4k_grade", "1\n");
    writeFile(dir / "deko3d_early_submit", "64\n");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root) &&
                readFile(dir / "deko3d_early_submit") == "40\n" &&
                std::filesystem::exists(dir / ".nsmb2_v8_wave28q_early_submit"),
            "v7->v8 migration must upgrade untouched early_submit 64->24");
    clearDir(dir);
    writeFile(dir / ".nsmb2_v7_wave13_4k_grade", "1\n");
    writeFile(dir / "deko3d_early_submit", "0\n");
    Require(Nsmb2MigrateGraphicsDefaultsInDir(root) &&
                readFile(dir / "deko3d_early_submit") == "0\n" &&
                std::filesystem::exists(dir / ".nsmb2_v8_wave28q_early_submit"),
            "v7->v8 migration must preserve explicit user early_submit=0");

    // 11. Null / empty dir path safety.
    Require(!Nsmb2MigrateGraphicsDefaultsInDir(nullptr) &&
                !Nsmb2MigrateGraphicsDefaultsInDir(""),
            "null or empty configDir must safely return false");

    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

std::vector<uint8_t> MakeSyntheticCoinCtpk(uint16_t width, uint16_t height, uint32_t format,
                                           std::vector<uint8_t>* outRawBlocks = nullptr) {
    const auto putLe16 = [](std::vector<uint8_t>& buf, size_t off, uint16_t v) {
        buf[off + 0U] = static_cast<uint8_t>(v & 0xFFU);
        buf[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
    };
    const auto putLe32 = [](std::vector<uint8_t>& buf, size_t off, uint32_t v) {
        buf[off + 0U] = static_cast<uint8_t>(v & 0xFFU);
        buf[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
        buf[off + 2U] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
        buf[off + 3U] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
    };
    const size_t rawBytes = Fast::Deko3d::DirtyTileBaseLevelBytes(static_cast<uint8_t>(format), width, height);
    const size_t texSecOff = 0x80U;
    std::vector<uint8_t> ctpk(texSecOff + rawBytes, 0U);
    std::memcpy(ctpk.data(), "CTPK", 4U);
    putLe16(ctpk, 0x04U, 1U);                                // version
    putLe16(ctpk, 0x06U, 1U);                                // texCount
    putLe32(ctpk, 0x08U, static_cast<uint32_t>(texSecOff));  // texSectionOffset
    putLe32(ctpk, 0x0CU, static_cast<uint32_t>(rawBytes));   // texSectionSize
    putLe32(ctpk, 0x20U, 0x50U);                             // nameOffset
    putLe32(ctpk, 0x24U, static_cast<uint32_t>(rawBytes));   // dataSize
    putLe32(ctpk, 0x28U, 0U);                                // dataOffsetRel
    putLe32(ctpk, 0x2CU, format);                            // format
    putLe16(ctpk, 0x30U, width);                             // width
    putLe16(ctpk, 0x32U, height);                            // height
    ctpk[0x34U] = 1U;                                        // mipLevels
    std::memcpy(ctpk.data() + 0x50U, "coin.tga", 9U);

    // Populate each of the 16 24x24 frames (3x3 8x8 tiles) deterministically.
    const uint32_t tilesX = width / 8U;
    const uint32_t tilesY = height / 8U;
    const size_t tileCount = static_cast<size_t>(tilesX) * static_cast<size_t>(tilesY);
    const size_t tileBytes = (tileCount > 0U && rawBytes >= tileCount) ? (rawBytes / tileCount) : 0U;
    for (uint32_t fr = 0U; fr < kNsmb2CoinFrameCount; ++fr) {
        for (uint32_t dy = 0U; dy < 3U; ++dy) {
            const uint32_t ty = fr * 3U + dy;
            if (ty * 8U >= height) {
                continue;
            }
            for (uint32_t dx = 0U; dx < 3U; ++dx) {
                if (dx >= tilesX) {
                    continue;
                }
                const size_t tileOff = texSecOff + (static_cast<size_t>(ty) * tilesX + dx) * tileBytes;
                if (tileOff + tileBytes > ctpk.size()) {
                    continue;
                }
                for (size_t b = 0U; b < tileBytes; ++b) {
                    ctpk[tileOff + b] = static_cast<uint8_t>((fr * 19U + dy * 7U + dx * 3U + b) & 0xFFU);
                }
            }
        }
    }
    if (outRawBlocks != nullptr) {
        outRawBlocks->assign(ctpk.begin() + static_cast<std::ptrdiff_t>(texSecOff), ctpk.end());
    }
    return ctpk;
}

std::vector<uint8_t> MakeSyntheticSarc(std::string_view entryName, std::span<const uint8_t> entryPayload) {
    const auto putLe16 = [](std::vector<uint8_t>& buf, size_t off, uint16_t v) {
        buf[off + 0U] = static_cast<uint8_t>(v & 0xFFU);
        buf[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
    };
    const auto putLe32 = [](std::vector<uint8_t>& buf, size_t off, uint32_t v) {
        buf[off + 0U] = static_cast<uint8_t>(v & 0xFFU);
        buf[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
        buf[off + 2U] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
        buf[off + 3U] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
    };
    const size_t namePadded = ((entryName.size() + 1U) + 3U) & ~size_t{3U};
    const size_t sfatOff = 0x14U;
    const size_t sfntOff = sfatOff + 0x0CU + 16U;
    const size_t rawDataOff = sfntOff + 0x08U + namePadded;
    const size_t dataOff = (rawDataOff + 0x7FU) & ~size_t{0x7FU};
    const size_t totalSize = dataOff + entryPayload.size();

    std::vector<uint8_t> sarc(totalSize, 0U);
    std::memcpy(sarc.data(), "SARC", 4U);
    putLe16(sarc, 0x04U, 0x14U);
    putLe16(sarc, 0x06U, 0xFEFFU);
    putLe32(sarc, 0x08U, static_cast<uint32_t>(totalSize));
    putLe32(sarc, 0x0CU, static_cast<uint32_t>(dataOff));
    putLe16(sarc, 0x10U, 0x0100U);

    std::memcpy(sarc.data() + sfatOff, "SFAT", 4U);
    putLe16(sarc, sfatOff + 0x04U, 0x0CU);
    putLe16(sarc, sfatOff + 0x06U, 1U);
    putLe32(sarc, sfatOff + 0x08U, 0x65U);
    const size_t nodeOff = sfatOff + 0x0CU;
    putLe32(sarc, nodeOff + 0x00U, subtile_detail::CalcSarcNameHash(entryName, 0x65U));
    putLe32(sarc, nodeOff + 0x04U, 0x01000000U);
    putLe32(sarc, nodeOff + 0x08U, 0U);
    putLe32(sarc, nodeOff + 0x0CU, static_cast<uint32_t>(entryPayload.size()));

    std::memcpy(sarc.data() + sfntOff, "SFNT", 4U);
    putLe16(sarc, sfntOff + 0x04U, 0x08U);
    std::memcpy(sarc.data() + sfntOff + 0x08U, entryName.data(), entryName.size());
    std::memcpy(sarc.data() + dataOff, entryPayload.data(), entryPayload.size());
    return sarc;
}

void TestDynamicAtlasCoinSubTileRules() {
    RegisterTitleHooks();
    const auto& hooks = StarboardCtr::GetTitleHooks();
    Require(hooks.GpuScaleForceWorldTextures,
            "NSMB2 must keep GpuScaleForceWorldTextures enabled for xBRZ + sub-tile compositing");
    Require(hooks.GpuScaleForceLargeUnreplaced2d,
            "NSMB2 must enable GpuScaleForceLargeUnreplaced2d for 4x EASU upscaling of 1.0x backdrops");
    Require(hooks.BuildVirtualRomFsFiles != nullptr,
            "NSMB2 must register BuildVirtualRomFsFiles for boot-time RomFS sub-tile discovery");

    std::vector<uint8_t> coinRaw;
    const std::vector<uint8_t> coinCtpk = MakeSyntheticCoinCtpk(32U, 512U, 13U, &coinRaw);
    const std::vector<uint8_t> kihonSarc = MakeSyntheticSarc("BG_tex/coin.ctpk", coinCtpk);

    struct FakeRomFs {
        std::unordered_map<std::string, std::vector<uint8_t>> Files;
        std::vector<uint8_t> Backing;
        std::unordered_map<std::string, std::pair<uint64_t, uint64_t>> Extents;

        void Add(const std::string& path, const std::vector<uint8_t>& bytes) {
            const uint64_t off = Backing.size();
            Backing.insert(Backing.end(), bytes.begin(), bytes.end());
            Extents[path] = {off, bytes.size()};
            Files[path] = bytes;
        }

        StarboardCtr::TitleRomFsReader Reader() noexcept {
            StarboardCtr::TitleRomFsReader r{};
            r.Context = this;
            r.LocateFile = [](void* ctx, std::string_view path, uint64_t* outOff, uint64_t* outSz) -> bool {
                auto* self = static_cast<FakeRomFs*>(ctx);
                auto it = self->Extents.find(std::string(path));
                if (it == self->Extents.end() && !path.empty() && path.front() != '/') {
                    it = self->Extents.find("/" + std::string(path));
                }
                if (it == self->Extents.end()) {
                    return false;
                }
                if (outOff != nullptr) *outOff = it->second.first;
                if (outSz != nullptr) *outSz = it->second.second;
                return true;
            };
            r.ReadRange = [](void* ctx, uint64_t absOff, std::span<uint8_t> dst) -> bool {
                auto* self = static_cast<FakeRomFs*>(ctx);
                if (absOff > self->Backing.size() || dst.size() > self->Backing.size() - absOff) {
                    return false;
                }
                std::memcpy(dst.data(), self->Backing.data() + absOff, dst.size());
                return true;
            };
            return r;
        }
    };

    // 1. Primary path: /Unit/J_Kihon.sarc -> BG_tex/coin.ctpk produces 16 distinct valid rules.
    FakeRomFs romFs;
    romFs.Add("/Unit/J_Kihon.sarc", kihonSarc);
    const auto rules = BuildNsmb2CoinSubTileRulesFromRomFs(romFs.Reader());
    Require(rules.size() == 16U, "J_Kihon.sarc -> BG_tex/coin.ctpk must register exactly 16 coin rules");

    std::unordered_set<uint64_t> seenHashes;
    for (uint32_t fr = 0U; fr < 16U && fr < rules.size(); ++fr) {
        const auto& r = rules[fr];
        Require(r.AtlasWidth == 1024U && r.AtlasHeight == 1024U && r.AtlasFormat == 13U,
                "coin sub-tile rule must target 1024x1024 ETC1A4 Pa0 atlas");
        Require(r.CellX == 360U && r.CellY == 0U && r.CellW == 24U && r.CellH == 24U,
                "coin sub-tile rule must target Pa0 cell (15,0) = (360,0,24,24)");
        Require(r.PackSourceWidth == 32U && r.PackSourceHeight == 512U && r.PackSourceFormat == 13U &&
                    r.PackSourceHash == 0x89F2E13743A47619ULL,
                "coin sub-tile rule must point to 32x512 fmt=13 pack hash 89F2E13743A47619");
        Require(r.PackSrcX == 0U && r.PackSrcY == fr * 24U && r.PackSrcW == 24U && r.PackSrcH == 24U,
                "coin sub-tile rule PackSrc rect must align to upright frame y = fr * 24");
        Require(r.RawTileHash != 0U && seenHashes.insert(r.RawTileHash).second,
                "each of the 16 coin frames must produce a non-zero distinct FNV-1a tile hash");
    }

    // 2. End-to-end match in DynamicAtlasSubTileIndex + ComputeSubTileBlitPlan at 4x and 2x.
    Fast::Deko3d::DynamicAtlasSubTileIndex index;
    index.Build(rules);
    Require(index.RuleCount() == 16U && index.HasRulesForAtlas(1024U, 1024U, 13U),
            "DynamicAtlasSubTileIndex must index all 16 coin rules for 1024x1024 ETC1A4");

    std::vector<uint8_t> atlas1024(1024U * 1024U, 0U);
    std::vector<const Fast::Deko3d::DynamicAtlasSubTileReplacement*> matches;
    for (uint32_t fr = 0U; fr < 16U; ++fr) {
        // Copy frame fr's 3x3 8x8 ETC1A4 blocks from coin.ctpk into Pa0 (360, 0) = tile (45, 0).
        for (uint32_t dy = 0U; dy < 3U; ++dy) {
            const size_t srcOff = (static_cast<size_t>(fr * 3U + dy) * 4U) * 64U;
            const size_t dstOff = (static_cast<size_t>(dy) * 128U + 45U) * 64U;
            std::memcpy(atlas1024.data() + dstOff, coinRaw.data() + srcOff, 3U * 64U);
        }
        const std::array<Fast::Deko3d::DirtyAtlasRect, 1U> touched{{{358U, 0U, 28U, 26U}}};
        index.MatchTouchedCells(1024U, 1024U, 13U, atlas1024, touched, matches);
        Require(matches.size() == 1U && matches[0]->PackSrcY == fr * 24U,
                "live 1024x1024 atlas cell (360,0) must match exact coin frame rule");

        Fast::Deko3d::SubTileBlitPlan plan4x{};
        Require(Fast::Deko3d::ComputeSubTileBlitPlan(*matches[0], 128U, 2048U, 4U, 4096U, 4096U, plan4x) &&
                    plan4x.SrcRect == Fast::Deko3d::DirtyAtlasRect{0U, fr * 96U, 96U, 96U} &&
                    plan4x.DstRect == Fast::Deko3d::DirtyAtlasRect{1440U, 0U, 96U, 96U} &&
                    !plan4x.UseLinearFilter,
                "4x docked coin blit must map 1:1 nearest from 128x2048 pack strip into 4096x4096 atlas");

        Fast::Deko3d::SubTileBlitPlan plan2x{};
        Require(Fast::Deko3d::ComputeSubTileBlitPlan(*matches[0], 128U, 2048U, 2U, 2048U, 2048U, plan2x) &&
                    plan2x.SrcRect == Fast::Deko3d::DirtyAtlasRect{0U, fr * 96U, 96U, 96U} &&
                    plan2x.DstRect == Fast::Deko3d::DirtyAtlasRect{720U, 0U, 48U, 48U} &&
                    plan2x.UseLinearFilter,
                "2x handheld coin blit must downscale linearly into 2048x2048 atlas");
    }

    // Untouched cell region must produce 0 matches.
    const std::array<Fast::Deko3d::DirtyAtlasRect, 1U> untouched{{{0U, 0U, 64U, 64U}}};
    index.MatchTouchedCells(1024U, 1024U, 13U, atlas1024, untouched, matches);
    Require(matches.empty(), "untouched dirty rect must not match coin cell (360,0)");

    // 3. BuildVirtualRomFsFiles hook preloads located hot RomFS archives (such as Unit/J_Kihon.sarc)
    //    into static memory buffers with exact payload fidelity alongside coin sub-tile discovery.
    std::vector<StarboardCtr::TitleVirtualRomFsFile> virtualFiles;
    hooks.BuildVirtualRomFsFiles(romFs.Reader(), virtualFiles);
    Require(virtualFiles.size() == 1U &&
                virtualFiles[0].Path == "Unit/J_Kihon.sarc" &&
                virtualFiles[0].VirtualSize == kihonSarc.size() &&
                virtualFiles[0].StaticData == kihonSarc,
            "BuildNsmb2VirtualRomFsAndSubTileRules must preload located Unit/J_Kihon.sarc verbatim");

    // 4. Fallback archive (/Unit/J_Chika.sarc when J_Kihon.sarc is absent).
    FakeRomFs fallbackRomFs;
    fallbackRomFs.Add("/Unit/J_Chika.sarc", kihonSarc);
    Require(BuildNsmb2CoinSubTileRulesFromRomFs(fallbackRomFs.Reader()).size() == 16U,
            "fallback to /Unit/J_Chika.sarc must still produce 16 coin rules");

    // 5. Graceful failure on missing RomFS, bad magic, wrong format/size, truncated payloads.
    StarboardCtr::TitleRomFsReader emptyReader{};
    Require(BuildNsmb2CoinSubTileRulesFromRomFs(emptyReader).empty(),
            "null RomFS reader must gracefully return 0 rules");
    FakeRomFs missingRomFs;
    Require(BuildNsmb2CoinSubTileRulesFromRomFs(missingRomFs.Reader()).empty(),
            "RomFS without Unit/J_*.sarc must gracefully return 0 rules");
    const std::vector<uint8_t> badFmtCtpk = MakeSyntheticCoinCtpk(32U, 512U, 12U);
    Require(BuildNsmb2CoinSubTileRulesFromCtpk(badFmtCtpk).empty(),
            "non-ETC1A4 coin.ctpk must gracefully return 0 rules");
    const std::vector<uint8_t> badDimCtpk = MakeSyntheticCoinCtpk(32U, 256U, 13U);
    Require(BuildNsmb2CoinSubTileRulesFromCtpk(badDimCtpk).empty(),
            "wrong-dimension coin.ctpk must gracefully return 0 rules");
    std::vector<uint8_t> truncCtpk(coinCtpk.begin(), coinCtpk.begin() + 1024);
    Require(BuildNsmb2CoinSubTileRulesFromCtpk(truncCtpk).empty(),
            "truncated coin.ctpk must gracefully return 0 rules");
    const std::vector<uint8_t> wrongEntrySarc = MakeSyntheticSarc("BG_tex/other.ctpk", coinCtpk);
    Require(BuildNsmb2CoinSubTileRulesFromSarc(wrongEntrySarc).empty(),
            "SARC missing BG_tex/coin.ctpk must gracefully return 0 rules");

    // 6. Full 4-quadrant (Pa0..Pa3) + animated vines/blocks stage atlas discovery:
    //    Verify J_Kihon (Pa0 12 static bands + tsuta vines + hatena/renga/gold),
    //    M_Toride (Pa1 8 strips), S1_Kinoko (Pa2 512x512), S2_Test (Pa3 512x512).
    {
        auto makeMultiEntrySarc = [](const std::vector<std::pair<std::string, std::vector<uint8_t>>>& entries) {
            const auto putLe16 = [](std::vector<uint8_t>& buf, size_t off, uint16_t v) {
                buf[off + 0U] = static_cast<uint8_t>(v & 0xFFU);
                buf[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
            };
            const auto putLe32 = [](std::vector<uint8_t>& buf, size_t off, uint32_t v) {
                buf[off + 0U] = static_cast<uint8_t>(v & 0xFFU);
                buf[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
                buf[off + 2U] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
                buf[off + 3U] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
            };
            std::vector<size_t> nameOffs;
            size_t sfntBody = 0U;
            for (const auto& [name, _] : entries) {
                nameOffs.push_back(sfntBody);
                sfntBody += ((name.size() + 1U) + 3U) & ~size_t{3U};
            }
            const size_t sfatOff = 0x14U;
            const size_t sfntOff = sfatOff + 0x0CU + entries.size() * 16U;
            const size_t rawDataOff = sfntOff + 0x08U + sfntBody;
            const size_t dataOff = (rawDataOff + 0x7FU) & ~size_t{0x7FU};
            std::vector<size_t> payloadOffs;
            size_t relOff = 0U;
            for (const auto& [_, data] : entries) {
                payloadOffs.push_back(relOff);
                relOff = ((relOff + data.size()) + 0x7FU) & ~size_t{0x7FU};
            }
            std::vector<uint8_t> sarc(dataOff + relOff, 0U);
            std::memcpy(sarc.data(), "SARC", 4U);
            putLe16(sarc, 0x04U, 0x14U);
            putLe16(sarc, 0x06U, 0xFEFFU);
            putLe32(sarc, 0x08U, static_cast<uint32_t>(sarc.size()));
            putLe32(sarc, 0x0CU, static_cast<uint32_t>(dataOff));
            putLe16(sarc, 0x10U, 0x0100U);
            std::memcpy(sarc.data() + sfatOff, "SFAT", 4U);
            putLe16(sarc, sfatOff + 0x04U, 0x0CU);
            putLe16(sarc, sfatOff + 0x06U, static_cast<uint16_t>(entries.size()));
            putLe32(sarc, sfatOff + 0x08U, 0x65U);
            for (size_t i = 0U; i < entries.size(); ++i) {
                const size_t nOff = sfatOff + 0x0CU + i * 16U;
                putLe32(sarc, nOff + 0x00U, subtile_detail::CalcSarcNameHash(entries[i].first, 0x65U));
                putLe32(sarc, nOff + 0x04U, 0x01000000U | static_cast<uint32_t>(nameOffs[i] / 4U));
                putLe32(sarc, nOff + 0x08U, static_cast<uint32_t>(payloadOffs[i]));
                putLe32(sarc, nOff + 0x0CU, static_cast<uint32_t>(payloadOffs[i] + entries[i].second.size()));
            }
            std::memcpy(sarc.data() + sfntOff, "SFNT", 4U);
            putLe16(sarc, sfntOff + 0x04U, 0x08U);
            for (size_t i = 0U; i < entries.size(); ++i) {
                std::memcpy(sarc.data() + sfntOff + 0x08U + nameOffs[i],
                            entries[i].first.data(), entries[i].first.size());
                std::memcpy(sarc.data() + dataOff + payloadOffs[i],
                            entries[i].second.data(), entries[i].second.size());
            }
            return sarc;
        };

        auto makeSheet512 = [](uint8_t seed, std::vector<uint8_t>* outRaw = nullptr) {
            std::vector<uint8_t> raw;
            auto ctpk = MakeSyntheticCoinCtpk(512U, 512U, 13U, &raw);
            const size_t texSecOff = 0x80U;
            for (size_t i = 0U; i < raw.size(); ++i) {
                const uint8_t b = static_cast<uint8_t>((seed * 37U + (i >> 6U) * 13U + (i & 63U)) & 0xFFU);
                ctpk[texSecOff + i] = b;
                raw[i] = b;
            }
            if (outRaw != nullptr) {
                *outRaw = std::move(raw);
            }
            return ctpk;
        };

        std::vector<uint8_t> pa0Raw, pa1Raw, pa2Raw, pa3Raw, tsutaRaw;
        const auto pa0Ctpk = makeSheet512(1U, &pa0Raw);
        const auto pa1Ctpk = makeSheet512(2U, &pa1Raw);
        const auto pa2Ctpk = makeSheet512(3U, &pa2Raw);
        const auto pa3Ctpk = makeSheet512(4U, &pa3Raw);
        const auto tsutaCtpk = MakeSyntheticCoinCtpk(32U, 128U, 13U, &tsutaRaw);
        const auto hatenaCtpk = MakeSyntheticCoinCtpk(32U, 512U, 13U);

        struct FullUnitRomFs : FakeRomFs {
            StarboardCtr::TitleRomFsReader FullReader() noexcept {
                auto r = Reader();
                r.ListFiles = [](void* ctx, std::string_view dirPrefix,
                                 std::vector<std::string>& outPaths) {
                    auto* self = static_cast<FakeRomFs*>(ctx);
                    for (const auto& [path, _] : self->Files) {
                        if (dirPrefix.empty() || path.starts_with(dirPrefix)) {
                            outPaths.push_back(path);
                        }
                    }
                };
                return r;
            }
        };

        FullUnitRomFs stageRomFs;
        stageRomFs.Add("/Unit/J_Kihon.sarc", makeMultiEntrySarc({
            {"BG_tex/J_Kihon.ctpk", pa0Ctpk},
            {"BG_tex/coin.ctpk", coinCtpk},
            {"BG_tex/tsuta.ctpk", tsutaCtpk},
            {"BG_tex/block_hatena.ctpk", hatenaCtpk},
        }));
        stageRomFs.Add("/Unit/M_Toride.sarc", makeMultiEntrySarc({
            {"BG_tex/M_Toride.ctpk", pa1Ctpk},
            {"BG_tex/beltconveyor.ctpk", hatenaCtpk},
        }));
        stageRomFs.Add("/Unit/S1_Kinoko.sarc", makeMultiEntrySarc({
            {"BG_tex/S1_Kinoko.ctpk", pa2Ctpk},
        }));
        stageRomFs.Add("/Unit/S2_Test.sarc", makeMultiEntrySarc({
            {"BG_tex/S2_Test.ctpk", pa3Ctpk},
        }));

        const auto dummyPackHash = [](uint16_t w, uint16_t h, uint8_t fmt,
                                      std::span<const uint8_t> data, void*) noexcept -> uint64_t {
            uint64_t acc = 0x14650FB0739D0383ULL ^ (static_cast<uint64_t>(w) << 32U) ^
                           (static_cast<uint64_t>(h) << 16U) ^ fmt;
            const size_t step = std::max<size_t>(1U, data.size() / 256U);
            for (size_t i = 0U; i < data.size(); i += step) {
                acc = (acc ^ data[i]) * 0x100000001B3ULL;
            }
            return acc;
        };

        const auto stageRules = BuildNsmb2StageAtlasSubTileRulesFromRomFs(
            stageRomFs.FullReader(), dummyPackHash);
        bool sawPa0 = false, sawPa1 = false, sawPa2 = false, sawPa3 = false;
        bool sawVine = false, sawHatena = false, sawCoin = false;
        size_t pa0Count = 0U, pa1Count = 0U;
        for (const auto& r : stageRules) {
            Require(r.AtlasWidth == 1024U && r.AtlasHeight == 1024U && r.AtlasFormat == 13U &&
                        r.RawTileHash != 0U && r.PackSourceHash != 0U,
                    "Every stage atlas sub-tile rule must target 1024x1024 ETC1A4 with valid hashes");
            if (r.PackSourceWidth == 512U && r.PackSourceHeight == 512U) {
                if (r.CellX < 512U && r.CellY < 512U) { sawPa0 = true; ++pa0Count; }
                if (r.CellX >= 512U && r.CellY < 512U) { sawPa1 = true; ++pa1Count; }
                if (r.CellX < 512U && r.CellY >= 512U && r.CellW == 512U && r.CellH == 512U) { sawPa2 = true; }
                if (r.CellX >= 512U && r.CellY >= 512U && r.CellW == 512U && r.CellH == 512U) { sawPa3 = true; }
            }
            if (r.CellX == 360U && r.CellY == 0U && r.CellW == 24U && r.CellH == 24U) sawCoin = true;
            if (r.CellX == 240U && r.CellY == 72U && r.CellW == 24U && r.CellH == 24U) sawVine = true;
            if (r.CellX == 0U && r.CellY == 24U && r.CellW == 24U && r.CellH == 24U) sawHatena = true;
        }
        Require(sawPa0 && pa0Count == 15U && sawPa1 && pa1Count == 12U &&
                    sawPa2 && sawPa3 && sawCoin && sawVine && sawHatena,
                "Stage atlas discovery must emit Pa0 (15 static bands), Pa1 (12 M_Toride bands), Pa2 (512x512), Pa3 (512x512), coin, vines (tsuta), and block_hatena");

        // Verify live 1024x1024 atlas matching on Pa0, Pa1, Pa2, and Pa3 even after
        // castle animated cells mutate at Pa0(384,288) and Pa1(872,48)/(608,72)!
        Fast::Deko3d::DynamicAtlasSubTileIndex stageIndex;
        stageIndex.Build(stageRules);
        std::vector<uint8_t> liveAtlas(1024U * 1024U, 0U);
        // Copy 64x64 8x8 ETC1A4 tiles of Pa0/Pa1/Pa2/Pa3 into quadrants (0,0)/(512,0)/(0,512)/(512,512).
        for (uint32_t ty = 0U; ty < 64U; ++ty) {
            std::memcpy(liveAtlas.data() + (static_cast<size_t>(ty) * 128U + 0U) * 64U,
                        pa0Raw.data() + (static_cast<size_t>(ty) * 64U) * 64U, 64U * 64U);
            std::memcpy(liveAtlas.data() + (static_cast<size_t>(ty) * 128U + 64U) * 64U,
                        pa1Raw.data() + (static_cast<size_t>(ty) * 64U) * 64U, 64U * 64U);
            std::memcpy(liveAtlas.data() + (static_cast<size_t>(64U + ty) * 128U + 0U) * 64U,
                        pa2Raw.data() + (static_cast<size_t>(ty) * 64U) * 64U, 64U * 64U);
            std::memcpy(liveAtlas.data() + (static_cast<size_t>(64U + ty) * 128U + 64U) * 64U,
                        pa3Raw.data() + (static_cast<size_t>(ty) * 64U) * 64U, 64U * 64U);
        }
        // Mutate castle animated cells in Pa0(384,288 24x24) and Pa1(872,48 144x24, 608,72 144x24).
        const auto mutateRect = [&](uint32_t rx, uint32_t ry, uint32_t rw, uint32_t rh) {
            for (uint32_t ty = ry / 8U; ty < (ry + rh) / 8U; ++ty) {
                for (uint32_t tx = rx / 8U; tx < (rx + rw) / 8U; ++tx) {
                    const size_t off = (static_cast<size_t>(ty) * 128U + tx) * 64U;
                    liveAtlas[off] ^= 0xFFU;
                }
            }
        };
        mutateRect(384U, 288U, 24U, 24U);
        mutateRect(872U, 48U, 144U, 24U);
        mutateRect(608U, 72U, 144U, 24U);

        const std::array<Fast::Deko3d::DirtyAtlasRect, 1U> topDirty{{{0U, 0U, 1024U, 512U}}};
        std::vector<const Fast::Deko3d::DynamicAtlasSubTileReplacement*> topMatches;
        stageIndex.MatchTouchedCells(1024U, 1024U, 13U, liveAtlas, topDirty, topMatches);
        Require(topMatches.size() == 27U,
                "All 15 Pa0 static bands + 12 Pa1 static bands must still match after castle animated cells mutate");

        const std::array<Fast::Deko3d::DirtyAtlasRect, 3U> animDirty{{
            {384U, 288U, 24U, 24U},
            {872U, 48U, 144U, 24U},
            {608U, 72U, 144U, 24U},
        }};
        std::vector<const Fast::Deko3d::DynamicAtlasSubTileReplacement*> animCollisions;
        stageIndex.MatchTouchedCells(1024U, 1024U, 13U, liveAtlas, animDirty, animCollisions);
        Require(animCollisions.empty(),
                "Castle animated dirty rects must have zero overlap/collision with Pa0/Pa1 static bands");

        const std::array<Fast::Deko3d::DirtyAtlasRect, 1U> fullDirty{{{0U, 512U, 1024U, 512U}}};
        std::vector<const Fast::Deko3d::DynamicAtlasSubTileReplacement*> quadMatches;
        stageIndex.MatchTouchedCells(1024U, 1024U, 13U, liveAtlas, fullDirty, quadMatches);
        Require(quadMatches.size() == 2U,
                "Live 1024x1024 ETC1A4 atlas must match both Pa2 (S1_Kinoko) and Pa3 (S2_Test) quadrants");
    }

    // 7. Runtime 4x HD Red Coin & Blue Coin fallback HSV recolor synthesis from gold coin.ctpk.
    {
        bool checkedGold = false, checkedRed = false, checkedBlue = false, checkedHatena = false;
        for (const auto& spec : subtile_detail::kNsmb2AnimStripSpecs) {
            if (spec.EntryPath == "BG_tex/coin.ctpk") {
                checkedGold = true;
                Require(spec.FallbackPackSourceHash == 0ULL,
                        "Gold coin strip must not set a fallback pack hash");
            } else if (spec.EntryPath == "BG_tex/coin_red.ctpk") {
                checkedRed = true;
                Require(spec.FallbackPackSourceHash == kNsmb2CoinPackSourceHash &&
                            spec.FallbackHueShiftDeg < -40.0F && spec.FallbackSatScale > 0.7F &&
                            spec.FallbackValScale > 0.8F,
                        "Red coin strip must wire gold coin fallback hash and warm-to-red HSV shift");
            } else if (spec.EntryPath == "BG_tex/coin_blue.ctpk") {
                checkedBlue = true;
                Require(spec.FallbackPackSourceHash == kNsmb2CoinPackSourceHash &&
                            spec.FallbackHueShiftDeg > 140.0F && spec.FallbackSatScale > 0.9F &&
                            spec.FallbackValScale > 0.8F,
                        "Blue coin strip must wire gold coin fallback hash and warm-to-blue HSV shift");
            } else if (spec.EntryPath == "BG_tex/block_hatena.ctpk") {
                checkedHatena = true;
                Require(spec.FallbackPackSourceHash == 0ULL,
                        "Question block strip must not set a coin fallback pack hash");
            }
        }
        Require(checkedGold && checkedRed && checkedBlue && checkedHatena,
                "kNsmb2AnimStripSpecs must include gold, red, blue coins and hatena blocks");

        // Verify red/blue coin strip discovery emits 32 rules each (16 frames x 2 Pa0 dests).
        std::vector<uint8_t> redCtpk = MakeSyntheticCoinCtpk(32U, 512U, 13U);
        std::vector<uint8_t> blueCtpk = MakeSyntheticCoinCtpk(32U, 512U, 13U);
        redCtpk[0x80U] ^= 0x33U;
        blueCtpk[0x80U] ^= 0xCCU;
        const auto dummyHash = [](uint16_t w, uint16_t h, uint8_t fmt,
                                  std::span<const uint8_t> data, void*) noexcept -> uint64_t {
            uint64_t acc = 0x517CC1B727220A95ULL ^ (static_cast<uint64_t>(w) << 32U) ^
                           (static_cast<uint64_t>(h) << 16U) ^ fmt;
            for (size_t i = 0U; i < data.size(); i += 64U) {
                acc = (acc ^ data[i]) * 0x100000001B3ULL;
            }
            return acc;
        };
        struct MultiRomFs : FakeRomFs {
            StarboardCtr::TitleRomFsReader FullReader() noexcept {
                auto r = Reader();
                r.ListFiles = [](void* ctx, std::string_view dirPrefix,
                                 std::vector<std::string>& outPaths) {
                    auto* self = static_cast<FakeRomFs*>(ctx);
                    for (const auto& [path, _] : self->Files) {
                        if (dirPrefix.empty() || path.starts_with(dirPrefix)) {
                            outPaths.push_back(path);
                        }
                    }
                };
                return r;
            }
        };
        MultiRomFs coinVariantRomFs;
        coinVariantRomFs.Add("/Unit/J_Kihon.sarc", MakeSyntheticSarc("BG_tex/coin_red.ctpk", redCtpk));
        coinVariantRomFs.Add("/Unit/J_Chika.sarc", MakeSyntheticSarc("BG_tex/coin_blue.ctpk", blueCtpk));
        const auto variantRules = BuildNsmb2StageAtlasSubTileRulesFromRomFs(
            coinVariantRomFs.FullReader(), dummyHash);
        size_t redCount = 0U;
        size_t blueCount = 0U;
        for (const auto& r : variantRules) {
            if (((r.CellX == 96U && r.CellY == 216U) || (r.CellX == 480U && r.CellY == 216U)) &&
                r.CellW == 24U && r.CellH == 24U) {
                ++redCount;
#if defined(STARBOARD_HAS_SUBTILE_FALLBACK_RECOLOR)
                Require(r.FallbackPackSourceHash == kNsmb2CoinPackSourceHash &&
                            r.FallbackHueShiftDeg < -40.0F,
                        "emitted red coin sub-tile rule must carry gold coin fallback hash and red HSV shift");
                std::vector<uint8_t> px{245U, 204U, 0U, 255U};
                Fast::Deko3d::ApplySubTileHsvRecolorRgba8(
                    px, r.FallbackHueShiftDeg, r.FallbackSatScale, r.FallbackValScale);
                Require(px[0] > 220U && px[1] < 60U && px[2] < 60U && px[3] == 255U,
                        "red coin fallback HSV params must recolor 4x HD gold coin cleanly to red");
#endif
            } else if (((r.CellX == 384U && r.CellY == 0U) || (r.CellX == 0U && r.CellY == 240U)) &&
                       r.CellW == 24U && r.CellH == 24U) {
                ++blueCount;
#if defined(STARBOARD_HAS_SUBTILE_FALLBACK_RECOLOR)
                Require(r.FallbackPackSourceHash == kNsmb2CoinPackSourceHash &&
                            r.FallbackHueShiftDeg > 140.0F,
                        "emitted blue coin sub-tile rule must carry gold coin fallback hash and blue HSV shift");
                std::vector<uint8_t> px{245U, 204U, 0U, 255U};
                Fast::Deko3d::ApplySubTileHsvRecolorRgba8(
                    px, r.FallbackHueShiftDeg, r.FallbackSatScale, r.FallbackValScale);
                Require(px[0] < 25U && px[1] >= 90U && px[1] <= 145U && px[2] > 195U && px[3] == 255U,
                        "blue coin fallback HSV params must recolor 4x HD gold coin cleanly to blue");
#endif
            }
        }
        Require(redCount == 32U && blueCount == 32U,
                "Red and Blue coin strips must emit 32 sub-tile rules each across both Pa0 destinations");

        // 8. Sub-tile binary cache roundtrip, fingerprint invariance across
        //    preloaded vs disk tiers, corruption rejection, and split async
        //    backing-file parity + cancellation.
        {
            const std::vector<uint8_t> sarcA =
                MakeSyntheticSarc("BG_tex/coin_red.ctpk", redCtpk);
            const std::vector<uint8_t> sarcB =
                MakeSyntheticSarc("BG_tex/coin_blue.ctpk", blueCtpk);
            MultiRomFs splitRomFs;
            splitRomFs.Add("/Unit/J_Kihon.sarc", sarcA);
            splitRomFs.Add("/Unit/J_Chika.sarc", sarcB);

            const auto unitsNonePreloaded = LocateNsmb2UnitSarcs(splitRomFs.FullReader());
            std::vector<StarboardCtr::TitleVirtualRomFsFile> preloadedOne;
            {
                StarboardCtr::TitleVirtualRomFsFile vf{};
                vf.Path = "Unit/J_Kihon.sarc";
                vf.VirtualSize = sarcA.size();
                vf.StaticData = sarcA;
                preloadedOne.push_back(std::move(vf));
            }
            const auto unitsOnePreloaded =
                LocateNsmb2UnitSarcs(splitRomFs.FullReader(), preloadedOne);
            Require(unitsNonePreloaded.size() == 2U && unitsOnePreloaded.size() == 2U,
                    "LocateNsmb2UnitSarcs must return both Unit SARCs");
            const uint64_t fpNone = ComputeNsmb2UnitCatalogFingerprint(unitsNonePreloaded, true);
            const uint64_t fpOne = ComputeNsmb2UnitCatalogFingerprint(unitsOnePreloaded, true);
            const uint64_t fpHostMode = ComputeNsmb2UnitCatalogFingerprint(unitsOnePreloaded, false);
            Require(fpNone != 0ULL && fpNone == fpOne,
                    "Unit catalog fingerprint must be invariant across RAM preload tiers");
            Require(fpHostMode != fpOne,
                    "Unit catalog fingerprint must distinguish legacyHashMode true vs false");

            // Mutating a unit size must invalidate the catalog fingerprint.
            auto mutatedUnits = unitsOnePreloaded;
            mutatedUnits[1].Size += 16U;
            Require(ComputeNsmb2UnitCatalogFingerprint(mutatedUnits, true) != fpOne,
                    "Unit catalog fingerprint must change when any Unit SARC size changes");

            // Binary cache serialize/deserialize + atomic disk file roundtrip.
            std::vector<uint8_t> serialized;
            Require(SerializeNsmb2SubTileCache(fpOne, variantRules, serialized),
                    "SerializeNsmb2SubTileCache must succeed on valid rules");
            std::vector<Fast::Deko3d::DynamicAtlasSubTileReplacement> roundtripped;
            Require(DeserializeNsmb2SubTileCache(serialized, fpOne, roundtripped) &&
                        roundtripped == variantRules,
                    "DeserializeNsmb2SubTileCache must roundtrip all rules bit-identically");
            Require(!DeserializeNsmb2SubTileCache(serialized, fpOne ^ 1ULL, roundtripped),
                    "DeserializeNsmb2SubTileCache must reject fingerprint mismatch");
            {
                auto corrupted = serialized;
                corrupted.back() ^= 0x01U;
                Require(!DeserializeNsmb2SubTileCache(corrupted, fpOne, roundtripped),
                        "DeserializeNsmb2SubTileCache must reject single-bit payload corruption");
            }
            {
                auto truncated = serialized;
                truncated.pop_back();
                Require(!DeserializeNsmb2SubTileCache(truncated, fpOne, roundtripped),
                        "DeserializeNsmb2SubTileCache must reject truncated cache buffer");
            }

            const std::filesystem::path tmpDir =
                std::filesystem::temp_directory_path() / "nsmb2_subtile_cache_test";
            std::error_code ec;
            std::filesystem::remove_all(tmpDir, ec);
            const std::filesystem::path cachePath = tmpDir / "subtiles.v1.bin";
            Require(SaveNsmb2SubTileCacheFile(cachePath, fpOne, variantRules),
                    "SaveNsmb2SubTileCacheFile must write atomically");
            Require(!std::filesystem::exists(tmpDir / "subtiles.v1.bin.tmp", ec),
                    "SaveNsmb2SubTileCacheFile must leave no lingering .tmp file");
            std::vector<Fast::Deko3d::DynamicAtlasSubTileReplacement> loadedFromDisk;
            Require(LoadNsmb2SubTileCacheFile(cachePath, fpOne, loadedFromDisk) &&
                        loadedFromDisk == variantRules,
                    "LoadNsmb2SubTileCacheFile must reload identical rules");
            Require(!LoadNsmb2SubTileCacheFile(cachePath, fpOne ^ 0x55ULL, loadedFromDisk),
                    "LoadNsmb2SubTileCacheFile must reject mismatched fingerprint");

            // Split preloaded + backing RomFS file build parity and cancellation.
            const std::filesystem::path fakeRomFsPath = tmpDir / "romfs.bin";
            {
                std::ofstream out(fakeRomFsPath, std::ios::out | std::ios::binary | std::ios::trunc);
                out.write(reinterpret_cast<const char*>(splitRomFs.Backing.data()),
                          static_cast<std::streamsize>(splitRomFs.Backing.size()));
            }
            std::vector<Nsmb2LocatedUnitSarc> pendingDisk;
            std::vector<Fast::Deko3d::DynamicAtlasSubTileReplacement> splitRules;
            std::unordered_map<uint64_t, uint64_t> splitPackCache;
            std::unordered_set<uint64_t> splitSeenKeys;
            for (const auto& u : unitsOnePreloaded) {
                if (!u.Preloaded.empty()) {
                    AppendNsmb2UnitSarcSubTileRules(
                        u.Path, u.Preloaded, dummyHash, nullptr,
                        splitPackCache, splitSeenKeys, splitRules);
                } else {
                    pendingDisk.push_back(u);
                }
            }
            Require(pendingDisk.size() == 1U && splitRules.size() == 32U,
                    "Preloaded fast pass must emit rules for preloaded unit and queue 1 disk unit");
            Require(CanReadNsmb2PendingUnitsFromRomFsFile(fakeRomFsPath, pendingDisk),
                    "CanReadNsmb2PendingUnitsFromRomFsFile must accept matching backing RomFS");
            Require(!CanReadNsmb2PendingUnitsFromRomFsFile(cachePath, pendingDisk),
                    "CanReadNsmb2PendingUnitsFromRomFsFile must reject non-RomFS file");

            std::atomic<bool> stopTrue{true};
            Require(!AppendNsmb2PendingDiskUnitRulesFromFile(
                        fakeRomFsPath, pendingDisk, dummyHash, nullptr,
                        splitPackCache, splitSeenKeys, splitRules, &stopTrue) &&
                        splitRules.size() == 32U,
                    "AppendNsmb2PendingDiskUnitRulesFromFile must cancel immediately when stopFlag is set");

            std::atomic<bool> stopFalse{false};
            Require(AppendNsmb2PendingDiskUnitRulesFromFile(
                        fakeRomFsPath, pendingDisk, dummyHash, nullptr,
                        splitPackCache, splitSeenKeys, splitRules, &stopFalse) &&
                        splitRules == variantRules,
                    "Split preloaded + backing-file sub-tile build must match synchronous build identically");

            std::filesystem::remove_all(tmpDir, ec);
        }
    }
}

void TestDoorStickIconRewrite() {
    // Construct a minimal valid CGFX container with 2 SOBJ shapes:
    //   - Shape 0: 22-tri lock/handle at U=-1.467 (must stay 100% untouched!)
    //   - Shape 1: 44-tri / 52-vert isolated D-Pad '+' cross at U=[-0.16..0.06],
    //              V=[0.74..0.96], Y=[23.7..36.0], Z=[1.9..5.1] + 8-tri '^' arrow
    //              at Y=[36.5..43.0] (arrow must stay 100% untouched!).
    const auto putLe16 = [](std::vector<uint8_t>& b, size_t off, uint16_t v) {
        b[off + 0U] = static_cast<uint8_t>(v & 0xFFU);
        b[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
    };
    const auto putLe32 = [](std::vector<uint8_t>& b, size_t off, uint32_t v) {
        b[off + 0U] = static_cast<uint8_t>(v & 0xFFU);
        b[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
        b[off + 2U] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
        b[off + 3U] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
    };
    const auto putF32 = [&](std::vector<uint8_t>& b, size_t off, float v) {
        putLe32(b, off, std::bit_cast<uint32_t>(v));
    };

    const auto buildSyntheticDoorBcres = [&](bool useU16Indices) -> std::vector<uint8_t> {
        constexpr uint32_t kStride = 36U;
        // Shape 0: 12 lock verts (U=-1.467), 4 tris.
        // Shape 1: 52 cross verts + 10 arrow verts = 62 verts; 44 cross tris + 8 arrow tris = 52 tris.
        constexpr size_t kShape0Base = 0x40U;
        constexpr size_t kShape1Base = 0x140U;
        constexpr size_t kPs0Off = 0x240U;
        constexpr size_t kPs1Off = 0x280U;
        constexpr size_t kPr0Off = 0x2C0U;
        constexpr size_t kPr1Off = 0x2E0U;
        constexpr size_t kVStream0Off = 0x300U;
        constexpr size_t kVStream1Off = 0x340U;
        constexpr size_t kIStream0Off = 0x380U;
        constexpr size_t kIStream1Off = 0x3A0U;
        constexpr size_t kVert0DataOff = 0x400U;
        constexpr size_t kVert1DataOff = kVert0DataOff + 12U * kStride;
        const size_t kIdx0DataOff = kVert1DataOff + 62U * kStride;
        const size_t idxElem = useU16Indices ? 2U : 1U;
        const size_t kIdx1DataOff = kIdx0DataOff + 12U * idxElem;
        const size_t totalSize = kIdx1DataOff + 52U * 3U * idxElem + 64U;

        std::vector<uint8_t> buf(totalSize, 0U);
        std::memcpy(buf.data(), "CGFX", 4U);

        auto writeShape = [&](size_t sBase, size_t psOff, size_t prOff, size_t vStreamOff,
                              size_t iStreamOff, size_t vDataOff, uint32_t vCount,
                              size_t iDataOff, uint32_t idxCount) {
            putLe32(buf, sBase + 0x00U, 0x10000001U); // kCgfxShapeFlags
            std::memcpy(buf.data() + sBase + 0x04U, "SOBJ", 4U);
            // PrimitiveSet table: count=1 @+0x2C, rel @+0x30
            putLe32(buf, sBase + 0x2CU, 1U);
            const size_t psList = sBase + 0x60U;
            putLe32(buf, sBase + 0x30U, static_cast<uint32_t>(psList - (sBase + 0x30U)));
            putLe32(buf, psList, static_cast<uint32_t>(psOff - psList));
            // VertexStream table: count=1 @+0x38, rel @+0x3C
            putLe32(buf, sBase + 0x38U, 1U);
            const size_t vbList = sBase + 0x70U;
            putLe32(buf, sBase + 0x3CU, static_cast<uint32_t>(vbList - (sBase + 0x3CU)));
            putLe32(buf, vbList, static_cast<uint32_t>(vStreamOff - vbList));

            // PrimitiveSet -> Primitive list: count=1 @+0x0C, rel @+0x10
            putLe32(buf, psOff + 0x0CU, 1U);
            const size_t prList = psOff + 0x20U;
            putLe32(buf, psOff + 0x10U, static_cast<uint32_t>(prList - (psOff + 0x10U)));
            putLe32(buf, prList, static_cast<uint32_t>(prOff - prList));

            // Primitive -> IndexStream list: count=1 @+0x00, rel @+0x04
            putLe32(buf, prOff + 0x00U, 1U);
            const size_t isList = prOff + 0x10U;
            putLe32(buf, prOff + 0x04U, static_cast<uint32_t>(isList - (prOff + 0x04U)));
            putLe32(buf, isList, static_cast<uint32_t>(iStreamOff - isList));

            // InterleavedVertexStream (0x40000002): rawSize @+0x14, relOff @+0x18, stride @+0x24
            putLe32(buf, vStreamOff + 0x00U, 0x40000002U);
            putLe32(buf, vStreamOff + 0x14U, vCount * kStride);
            putLe32(buf, vStreamOff + 0x18U, static_cast<uint32_t>(vDataOff - (vStreamOff + 0x18U)));
            putLe32(buf, vStreamOff + 0x24U, kStride);

            // IndexStream: fmt @+0x00 (1=u8, 3=u16), faceDataSize @+0x08, faceDataRel @+0x0C
            buf[iStreamOff + 0x00U] = useU16Indices ? 3U : 1U;
            putLe32(buf, iStreamOff + 0x08U, idxCount * static_cast<uint32_t>(idxElem));
            putLe32(buf, iStreamOff + 0x0CU, static_cast<uint32_t>(iDataOff - (iStreamOff + 0x0CU)));
        };

        writeShape(kShape0Base, kPs0Off, kPr0Off, kVStream0Off, kIStream0Off,
                   kVert0DataOff, 12U, kIdx0DataOff, 12U);
        writeShape(kShape1Base, kPs1Off, kPr1Off, kVStream1Off, kIStream1Off,
                   kVert1DataOff, 62U, kIdx1DataOff, 52U * 3U);

        // Populate Shape 0 lock verts (U=-1.467 -> must NOT match!)
        for (uint32_t v = 0U; v < 12U; ++v) {
            const size_t off = kVert0DataOff + v * kStride;
            putF32(buf, off + 0U, -6.0F + static_cast<float>(v) * 0.5F);
            putF32(buf, off + 4U, 26.0F);
            putF32(buf, off + 8U, 3.0F);
            putF32(buf, off + 24U, -1.467F);
            putF32(buf, off + 28U, 0.80F);
        }
        for (uint32_t i = 0U; i < 12U; ++i) {
            if (useU16Indices) putLe16(buf, kIdx0DataOff + i * 2U, static_cast<uint16_t>(i));
            else buf[kIdx0DataOff + i] = static_cast<uint8_t>(i);
        }

        // Populate Shape 1 verts 0..51 (D-Pad cross) and 52..61 ('^' arrow above Y=36.5)
        for (uint32_t v = 0U; v < 52U; ++v) {
            const size_t off = kVert1DataOff + v * kStride;
            const float x = -6.0F + 12.0F * (static_cast<float>(v % 13U) / 12.0F);
            const float y = 23.7F + 12.2F * (static_cast<float>(v / 13U) / 3.0F);
            const float z = (v < 26U) ? 1.9F : 5.1F;
            putF32(buf, off + 0U, x);
            putF32(buf, off + 4U, y);
            putF32(buf, off + 8U, z);
            putF32(buf, off + 12U, 0.0F);
            putF32(buf, off + 16U, 0.0F);
            putF32(buf, off + 20U, 1.0F);
            putF32(buf, off + 24U, -0.05F);
            putF32(buf, off + 28U, 0.85F);
            putLe32(buf, off + 32U, 0xFFFFFFFFU);
        }
        for (uint32_t v = 52U; v < 62U; ++v) {
            const size_t off = kVert1DataOff + v * kStride;
            putF32(buf, off + 0U, -3.0F + static_cast<float>(v - 52U) * 0.6F);
            putF32(buf, off + 4U, 38.0F + static_cast<float>((v - 52U) % 3U) * 2.0F);
            putF32(buf, off + 8U, 3.5F);
            putF32(buf, off + 24U, -0.05F);
            putF32(buf, off + 28U, 0.85F);
            putLe32(buf, off + 32U, 0xAABBCCDDU);
        }
        // 44 cross tris using ALL verts 0..51, then 8 arrow tris using verts 52..61.
        for (uint32_t t = 0U; t < 44U; ++t) {
            const uint16_t a = static_cast<uint16_t>((t * 3U) % 52U);
            const uint16_t b = static_cast<uint16_t>((t * 3U + 1U) % 52U);
            const uint16_t c = static_cast<uint16_t>((t * 3U + 2U) % 52U);
            if (useU16Indices) {
                putLe16(buf, kIdx1DataOff + (t * 3U + 0U) * 2U, a);
                putLe16(buf, kIdx1DataOff + (t * 3U + 1U) * 2U, b);
                putLe16(buf, kIdx1DataOff + (t * 3U + 2U) * 2U, c);
            } else {
                buf[kIdx1DataOff + t * 3U + 0U] = static_cast<uint8_t>(a);
                buf[kIdx1DataOff + t * 3U + 1U] = static_cast<uint8_t>(b);
                buf[kIdx1DataOff + t * 3U + 2U] = static_cast<uint8_t>(c);
            }
        }
        for (uint32_t t = 0U; t < 8U; ++t) {
            const uint16_t a = static_cast<uint16_t>(52U + (t % 8U));
            const uint16_t b = static_cast<uint16_t>(52U + ((t + 1U) % 8U));
            const uint16_t c = static_cast<uint16_t>(52U + ((t + 2U) % 8U));
            const size_t ti = 44U + t;
            if (useU16Indices) {
                putLe16(buf, kIdx1DataOff + (ti * 3U + 0U) * 2U, a);
                putLe16(buf, kIdx1DataOff + (ti * 3U + 1U) * 2U, b);
                putLe16(buf, kIdx1DataOff + (ti * 3U + 2U) * 2U, c);
            } else {
                buf[kIdx1DataOff + ti * 3U + 0U] = static_cast<uint8_t>(a);
                buf[kIdx1DataOff + ti * 3U + 1U] = static_cast<uint8_t>(b);
                buf[kIdx1DataOff + ti * 3U + 2U] = static_cast<uint8_t>(c);
            }
        }
        return buf;
    };

    for (const bool u16 : {false, true}) {
        std::vector<uint8_t> orig = buildSyntheticDoorBcres(u16);
        std::vector<uint8_t> rewritten = orig;
        const Nsmb2DoorIconRewriteResult stats = RewriteNsmb2DoorBcresStickIcon(rewritten);
        Require(stats.Rewritten,
                "RewriteNsmb2DoorBcresStickIcon must succeed on both u8 and u16 CGFX door models");
        Require(rewritten.size() == orig.size(),
                "In-place CGFX door icon rewrite must preserve exact file size");
        Require(stats.ReplacedTriangles == 44U && stats.ReplacedVertices == 52U &&
                    stats.NewTriangles == 40U && stats.NewVertices == 45U,
                "3D Up-Arrow medallion rewrite must replace 44 tris / 52 verts with 40 active tris / 45 verts");
        Require(rewritten != orig, "Rewritten CGFX buffer must differ from original D-Pad mesh");
        // Verify Shape 0 lock verts (0x400..0x400+12*36) and Shape 1 '^' arrow verts stayed untouched!
        const size_t lockStart = 0x400U;
        const size_t lockEnd = lockStart + 12U * 36U;
        const size_t arrowStart = lockEnd + 52U * 36U;
        const size_t arrowEnd = arrowStart + 10U * 36U;
        Require(std::memcmp(orig.data() + lockStart, rewritten.data() + lockStart, lockEnd - lockStart) == 0 &&
                    std::memcmp(orig.data() + arrowStart, rewritten.data() + arrowStart, arrowEnd - arrowStart) == 0,
                "CGFX door rewrite must leave doorknob/lock and '^' Up arrow geometry 100% bit-identical");

        // Verify idempotency on shape-only rewritten buffer (0 bytes mutated on 2nd call!).
        {
            const std::vector<uint8_t> snapBefore = rewritten;
            const Nsmb2DoorIconRewriteResult second = RewriteNsmb2DoorBcresStickIcon(rewritten);
            Require(!second.Rewritten && rewritten == snapBefore,
                    "RewriteNsmb2DoorBcresStickIcon must be bit-exact idempotent on repeated calls");
        }

        // Verify MTOB TEV Stage 5 patch upgrades Up-Arrow medallion to full-contrast vertex color (v.A == 0)
        // while leaving non-D-Pad vertices untouched at v.A == 255!
        std::vector<uint8_t> withMtob = orig;
        const size_t mtobOff = (withMtob.size() + 3U) & ~size_t{3U};
        withMtob.resize(mtobOff + 0x340U, 0U);
        std::memcpy(withMtob.data() + mtobOff, "MTOB", 4U);
        // Real CGFX MTOB fragment command layout for unused pass-through TEV Stage 5:
        //   [p-4]=0x0E1F0E1F (src), [p]=0x804F00F8 (cmd), [p+4]=0 (mod), [p+8]=0 (op),
        //   [p+12]=0xFF000000 (const), [p+16]=0 (scale)
        const size_t tev5CmdOff = mtobOff + 0x2B0U;
        putLe32(withMtob, tev5CmdOff - 4U, 0x0E1F0E1FU);
        putLe32(withMtob, tev5CmdOff + 0U, 0x804F00F8U);
        putLe32(withMtob, tev5CmdOff + 4U, 0x00000000U);
        putLe32(withMtob, tev5CmdOff + 8U, 0x00000000U);
        putLe32(withMtob, tev5CmdOff + 12U, 0xFF000000U);
        putLe32(withMtob, tev5CmdOff + 16U, 0x00000000U);
        const Nsmb2DoorIconRewriteResult mtobStats = RewriteNsmb2DoorBcresStickIcon(withMtob);
        auto getLe32 = [](const std::vector<uint8_t>& b, size_t o) -> uint32_t {
            return static_cast<uint32_t>(b[o]) | (static_cast<uint32_t>(b[o + 1U]) << 8U) |
                   (static_cast<uint32_t>(b[o + 2U]) << 16U) | (static_cast<uint32_t>(b[o + 3U]) << 24U);
        };
        auto getLeF32 = [&](const std::vector<uint8_t>& b, size_t o) -> float {
            return std::bit_cast<float>(getLe32(b, o));
        };
        Require(mtobStats.Rewritten && mtobStats.PatchedMaterials == 1U &&
                    getLe32(withMtob, tev5CmdOff - 4U) == 0x0EEE000FU &&
                    getLe32(withMtob, tev5CmdOff + 4U) == 0x00000200U &&
                    getLe32(withMtob, tev5CmdOff + 8U) == 0x00000004U,
                "CGFX door rewrite must patch unused MTOB TEV Stage 5 to RGB=Interpolate(Prev,Primary,Primary.a), A=Const(1)");
        // Verify all 45 rewritten medallion vertices carry alpha == 0 (high-contrast vertex color)
        // and the white Up-Arrow glyph verts (indices 37..44) are pure white (255,255,255,0)!
        bool allZeroAlpha = true;
        bool allArrowWhite = true;
        for (uint32_t vi = 0U; vi < 45U; ++vi) {
            const size_t colOff = lockEnd + vi * 36U + 32U;
            if (withMtob[colOff + 3U] != 0U) {
                allZeroAlpha = false;
            }
            if (vi >= 37U && (withMtob[colOff + 0U] != 255U || withMtob[colOff + 1U] != 255U ||
                              withMtob[colOff + 2U] != 255U)) {
                allArrowWhite = false;
            }
        }
        Require(allZeroAlpha && allArrowWhite,
                "Patched MTOB Up-Arrow medallion vertices must use alpha==0 with bold pure-white Up-Arrow glyph");

        // Verify Up-Arrow symmetry, inner-circle bounds, upward orientation, and CCW winding!
        const float cx = getLeF32(withMtob, lockEnd + 36U * 36U + 0U);
        const float cy = getLeF32(withMtob, lockEnd + 36U * 36U + 4U);
        const float innerRimX = getLeF32(withMtob, lockEnd + 12U * 36U + 0U);
        const float innerRimY = getLeF32(withMtob, lockEnd + 12U * 36U + 4U);
        const float rInner = std::hypot(innerRimX - cx, innerRimY - cy);
        std::array<float, 8U> ax{};
        std::array<float, 8U> ay{};
        for (uint32_t k = 0U; k < 8U; ++k) {
            const size_t vOff = lockEnd + (37U + k) * 36U;
            ax[k] = getLeF32(withMtob, vOff + 0U);
            ay[k] = getLeF32(withMtob, vOff + 4U);
            const float dist = std::hypot(ax[k] - cx, ay[k] - cy);
            Require(dist < rInner * 0.85F,
                    "All 8 Up-Arrow glyph vertices must stay comfortably inside the inner charcoal medallion");
        }
        constexpr float kSymEps = 1.0e-4F;
        // Mirror symmetry around cx: (37<->38), (40<->39), (41<->43), and (42,44) on centerline
        Require(std::fabs((ax[0] + ax[1]) * 0.5F - cx) < kSymEps && std::fabs(ay[0] - ay[1]) < kSymEps &&
                    std::fabs((ax[3] + ax[2]) * 0.5F - cx) < kSymEps && std::fabs(ay[3] - ay[2]) < kSymEps &&
                    std::fabs((ax[4] + ax[6]) * 0.5F - cx) < kSymEps && std::fabs(ay[4] - ay[6]) < kSymEps &&
                    std::fabs(ax[5] - cx) < kSymEps && std::fabs(ax[7] - cx) < kSymEps,
                "Up-Arrow shaft and arrowhead must be bilaterally symmetric around medallion center cx");
        // Upward orientation: apex(44) > shaftTop(39,40) >= headBase(41,42,43) > shaftBot(37,38),
        // and arrowhead wings wider than shaft!
        Require(ay[7] > ay[2] && ay[2] >= ay[4] && ay[4] > ay[0] &&
                    (ax[6] - ax[4]) > (ax[1] - ax[0]) * 1.8F,
                "Up-Arrow geometry must point upward with bold winged arrowhead wider than shaft");
        // Positive CCW signed area for all 4 arrow triangles: {0,1,2}, {0,2,3}, {4,5,7}, {5,6,7}
        const auto triArea2 = [&](uint32_t i0, uint32_t i1, uint32_t i2) -> float {
            return (ax[i1] - ax[i0]) * (ay[i2] - ay[i0]) - (ay[i1] - ay[i0]) * (ax[i2] - ax[i0]);
        };
        Require(triArea2(0U, 1U, 2U) > 0.0F && triArea2(0U, 2U, 3U) > 0.0F &&
                    triArea2(4U, 5U, 7U) > 0.0F && triArea2(5U, 6U, 7U) > 0.0F,
                "All 4 Up-Arrow triangles must have strictly positive CCW front-facing winding");

        // Verify idempotency with patched MTOB (must NOT flip alpha back to 255 or mutate any byte!).
        {
            const std::vector<uint8_t> mtobBefore = withMtob;
            const Nsmb2DoorIconRewriteResult mtobSecond = RewriteNsmb2DoorBcresStickIcon(withMtob);
            Require(!mtobSecond.Rewritten && withMtob == mtobBefore,
                    "MTOB-patched Up-Arrow medallion rewrite must be 100% bit-exact idempotent");
        }
    }

    // Bad magic / truncated / empty buffers fail closed without modifying bytes.
    {
        std::vector<uint8_t> bad(64U, 0x5AU);
        const std::vector<uint8_t> badOrig = bad;
        Require(!RewriteNsmb2DoorBcresStickIcon(bad).Rewritten && bad == badOrig,
                "Non-CGFX buffer must fail closed without mutation");
        std::vector<uint8_t> empty;
        Require(!RewriteNsmb2DoorBcresStickIcon(empty).Rewritten, "Empty buffer must fail closed");
    }
}

void TestTitleSubPanelZeroBlinkAndBootPrewarm() {
    StarboardTitle::RegisterTitleHooks();
    const auto& hooks = StarboardCtr::GetTitleHooks();
    const auto profile = hooks.SelectProfile(0x000400000007AF00ULL);

    // Exact host mirror of CtrWidescreenFilter::UpdateLowerClassifiers state machine.
    struct ClassifierSim {
        const CtrTitleProfile& Profile;
        int Active = -1;
        std::array<uint8_t, 8U> EnterStreaks{};
        std::array<uint8_t, 8U> ExitStreaks{};

        int Step(uint32_t draws, uint8_t matchedHudMask, uint8_t probeHits) noexcept {
            int rawWinner = -1;
            for (uint8_t i = 0U; i < Profile.LowerAutoModeRuleCount; ++i) {
                const auto& rule = Profile.LowerAutoModeRules[i];
                const bool needsProbe = rule.HasProbeRect() || rule.RequiredTextureWidth != 0U ||
                                        rule.RequiredTextureHeight != 0U;
                const bool probeOk = !needsProbe || ((probeHits & static_cast<uint8_t>(1U << i)) != 0U);
                const bool hudOk = (!rule.RequireNoLowerHudMatch || (matchedHudMask == 0U)) &&
                                   (!rule.RequireLowerHudMatch || (matchedHudMask != 0U));
                const bool countOk = draws >= rule.MinTexturedDraws && draws <= rule.MaxTexturedDraws;
                if (rule.Valid() && probeOk && hudOk && countOk) {
                    rawWinner = static_cast<int>(i);
                    break;
                }
            }
            for (uint8_t i = 0U; i < Profile.LowerAutoModeRuleCount; ++i) {
                if (static_cast<int>(i) == rawWinner) {
                    if (EnterStreaks[i] < 255U) {
                        ++EnterStreaks[i];
                    }
                    ExitStreaks[i] = 0U;
                } else {
                    EnterStreaks[i] = 0U;
                    if (static_cast<int>(i) == Active && ExitStreaks[i] < 255U) {
                        ++ExitStreaks[i];
                    }
                }
            }
            if (Active >= 0 && Active < static_cast<int>(Profile.LowerAutoModeRuleCount)) {
                const auto& activeRule = Profile.LowerAutoModeRules[static_cast<size_t>(Active)];
                const bool fastHudExit =
                    (activeRule.RequireNoLowerHudMatch && matchedHudMask != 0U) ||
                    (activeRule.RequireLowerHudMatch && matchedHudMask == 0U && draws > 0U);
                const uint8_t exitNeed = fastHudExit ? 1U : std::max<uint8_t>(1U, activeRule.ExitStreak);
                if (ExitStreaks[static_cast<size_t>(Active)] >= exitNeed) {
                    ExitStreaks[static_cast<size_t>(Active)] = 0U;
                    Active = -1;
                }
            }
            if (rawWinner >= 0 && rawWinner != Active) {
                const uint8_t enterNeed =
                    std::max<uint8_t>(1U, Profile.LowerAutoModeRules[static_cast<size_t>(rawWinner)].EnterStreak);
                if (EnterStreaks[static_cast<size_t>(rawWinner)] >= enterNeed) {
                    if (Active >= 0) {
                        ExitStreaks[static_cast<size_t>(Active)] = 0U;
                    }
                    Active = rawWinner;
                }
            }
            return Active;
        }
    };

    // 1. Pressing Options / Solo Play / Co-op Play: 16 (Rule 4) -> 8 (x3) -> 2 (x15) -> 8 (x3) -> 16 (Rule 5).
    //    MUST stay in AutoModal (Rule 4 or Rule 5) on EVERY SINGLE FRAME (zero blink / zero dropout!).
    {
        ClassifierSim sim{profile};
        for (int i = 0; i < 3; ++i) {
            sim.Step(16U, 0U, (1U << 4U));
        }
        Require(sim.Active == 4, "TitleModeSelect starts active in Rule 4 (titleMenu AutoModal)");
        bool anyDrop = false;
        for (int i = 0; i < 3; ++i) {
            const int st = sim.Step(8U, 0U, 0U);
            anyDrop = anyDrop || (st != 4 && st != 5);
        }
        for (int i = 0; i < 15; ++i) {
            const int st = sim.Step(2U, 0U, 0U);
            anyDrop = anyDrop || (st != 4 && st != 5);
        }
        for (int i = 0; i < 3; ++i) {
            const int st = sim.Step(8U, 0U, 0U);
            anyDrop = anyDrop || (st != 4 && st != 5);
        }
        for (int i = 0; i < 4; ++i) {
            const int st = sim.Step(16U, 0U, 0U);
            anyDrop = anyDrop || (st != 4 && st != 5);
        }
        Require(!anyDrop && sim.Active == 5,
                "TitleModeSelect -> Option/FileSelect (16 -> 8 -> 2x15 -> 8 -> 16) must hand off with ZERO blink");

        // Return Option/FileSelect -> TitleModeSelect (Rule 5 -> 8 -> 2x15 -> 8 -> Rule 4): ZERO blink!
        bool anyReturnDrop = false;
        for (int i = 0; i < 3; ++i) {
            const int st = sim.Step(8U, 0U, 0U);
            anyReturnDrop = anyReturnDrop || (st != 4 && st != 5);
        }
        for (int i = 0; i < 15; ++i) {
            const int st = sim.Step(2U, 0U, 0U);
            anyReturnDrop = anyReturnDrop || (st != 4 && st != 5);
        }
        for (int i = 0; i < 3; ++i) {
            const int st = sim.Step(8U, 0U, 0U);
            anyReturnDrop = anyReturnDrop || (st != 4 && st != 5);
        }
        for (int i = 0; i < 3; ++i) {
            const int st = sim.Step(16U, 0U, (1U << 4U));
            anyReturnDrop = anyReturnDrop || (st != 4 && st != 5);
        }
        Require(!anyReturnDrop && sim.Active == 4,
                "Option/FileSelect -> TitleModeSelect return must hand off with ZERO blink");

        // Gameplay HUD arrival (matchedHudMask != 0) still exits AutoModal on Frame 1 (fastHudExit)!
        Require(sim.Step(10U, 0x01U, 0U) == -1,
                "Gameplay Lower HUD arrival must exit Title AutoModal immediately in 1 frame");
    }

    // 2. Sustained blank screen (>= 24 frames of <= 3 draws) still activates Rule 0 SuppressOverlay!
    {
        ClassifierSim sim{profile};
        for (int i = 0; i < 3; ++i) {
            sim.Step(16U, 0U, (1U << 4U));
        }
        Require(sim.Active == 4, "Start in Rule 4 before sustained blank");
        for (int i = 0; i < 24; ++i) {
            sim.Step(2U, 0U, 0U);
        }
        Require(sim.Active == 0, "Sustained 24-frame blank screen must activate Rule 0 SuppressOverlay");
    }

    // 3. Cold-boot CommonWindowA (2 -> 8x2 -> 20 probe2 x2): Rule 2 wins cleanly with ZERO Rule 5 flash!
    {
        ClassifierSim sim{profile};
        sim.Step(2U, 0U, 0U);
        Require(sim.Step(8U, 0U, 0U) == -1 && sim.Step(8U, 0U, 0U) == -1,
                "2 frames of 8-draw scale-in must NOT flash Rule 5 before Rule 2 enters");
        sim.Step(20U, 0U, (1U << 2U));
        Require(sim.Step(20U, 0U, (1U << 2U)) == 2,
                "Rule 2 (0.56H CommonWindowA) must win cleanly on cold boot");
    }

    // 4. BootPrewarmTextures verification: blocking Title UI ("(C) 2012 Nintendo", Title logos)
    //    + non-blocking Title 3D & World 1 Map UI/3D seeds within runtime caps (<=64 blocking, <=160 total).
    Require(!hooks.BootPrewarmTextures.empty() && hooks.BootPrewarmTextures.size() == 160U,
            "NSMB2 must register all 160 verified boot prewarm texture seeds");
    size_t blockingCount = 0U;
    size_t nonBlockingCount = 0U;
    bool sawCopyright = false;
    bool sawTitleLogo = false;
    bool sawWorldMapUi = false;
    bool sawWorld1Terrain = false;
    std::unordered_set<uint64_t> seenHashes;
    for (const auto& seed : hooks.BootPrewarmTextures) {
        Require(seenHashes.insert(seed.Hash).second, "BootPrewarmTextures hashes must be unique");
        Require(!seed.UseNewHash, "NSMB2 HD pack prewarm seeds must use legacy tex1 hashes");
        if (seed.Blocking) {
            Require(nonBlockingCount == 0U, "All blocking prewarm seeds must precede non-blocking seeds");
            ++blockingCount;
        } else {
            ++nonBlockingCount;
        }
        if (seed.Hash == 0xE6E63DA976107EBDULL && seed.UiTexture && seed.Blocking) {
            sawCopyright = true;
        }
        if (seed.Hash == 0x2B161046AC4FCD7EULL && seed.UiTexture && seed.Blocking) {
            sawTitleLogo = true;
        }
        if (seed.Hash == 0xE620E1106EC73ACBULL && seed.UiTexture && !seed.Blocking) {
            sawWorldMapUi = true;
        }
        if (seed.Hash == 0x1E5B356F2C0ACC88ULL && !seed.UiTexture && !seed.Blocking) {
            sawWorld1Terrain = true;
        }
    }
    Require(blockingCount == 59U && blockingCount <= 64U && nonBlockingCount == 101U,
            "NSMB2 BootPrewarmTextures must have 59 blocking UI seeds (<=64) and 101 non-blocking seeds");
    Require(sawCopyright && sawTitleLogo && sawWorldMapUi && sawWorld1Terrain,
            "BootPrewarmTextures must include ft_Copylight_00, Title logo (blocking) and World Map UI + CS_W1 3D (non-blocking)");
}

void TestBootRomFsPreload() {
    // 1. Verify all explicit RomFS preload lists: non-empty, pure printable ASCII,
    //    no leading/trailing slashes, no backslashes or "..", zero duplicates across all lists.
    Require(!kNsmb2CoreRomFsPaths.empty() && !kNsmb2BootUiRomFsPaths.empty() &&
                !kNsmb2WarmCoreRomFsPaths.empty() && !kNsmb2HotLayoutRomFsPaths.empty() &&
                !kNsmb2HotGameplayRomFsPaths.empty() && !kNsmb2HotStreamRomFsPaths.empty(),
            "All NSMB2 RomFS preload path lists must be non-empty");
    Require(!kNsmb2CoreDirPrefixes.empty() && !kNsmb2WarmCoreDirPrefixes.empty() &&
                !kNsmb2GameplayDirPrefixes.empty(),
            "All NSMB2 RomFS preload directory prefix lists must be non-empty");

    std::unordered_set<std::string_view> allExplicitPaths;
    const auto verifyExplicitList = [&](const auto& list) {
        for (std::string_view p : list) {
            Require(boot_romfs_detail::IsValidRomFsRelativePath(p),
                    "NSMB2 RomFS preload path must be valid relative ASCII");
            Require(allExplicitPaths.insert(p).second,
                    "NSMB2 RomFS preload path lists must have zero intra-list or cross-list duplicates");
        }
    };
    verifyExplicitList(kNsmb2CoreRomFsPaths);
    verifyExplicitList(kNsmb2BootUiRomFsPaths);
    verifyExplicitList(kNsmb2WarmCoreRomFsPaths);
    verifyExplicitList(kNsmb2HotLayoutRomFsPaths);
    verifyExplicitList(kNsmb2HotGameplayRomFsPaths);
    verifyExplicitList(kNsmb2HotStreamRomFsPaths);

    // 2. Verify RAM-tiered budget selection across all Switch memory profiles.
    constexpr uint64_t kMiB = 1024ULL * 1024ULL;
    Require(SelectNsmb2RomFsPreloadBudgetBytes(440ULL * kMiB, 380ULL * kMiB) ==
                kNsmb2RomFsPreloadBudgetAppletBytes,
            "Constrained Switch Applet mode (~380-440 MiB) must select 16 MiB RomFS preload budget");
    Require(SelectNsmb2RomFsPreloadBudgetBytes(1024ULL * kMiB, 1024ULL * kMiB) ==
                kNsmb2RomFsPreloadBudgetLeanBytes,
            "Standard 1 GiB heap must select 32 MiB RomFS preload budget");
    Require(SelectNsmb2RomFsPreloadBudgetBytes(3285ULL * kMiB, 1536ULL * kMiB) ==
                kNsmb2RomFsPreloadBudgetMediumBytes,
            "Ryujinx 1536 MiB heap inside 3285 MiB process must gate on heap capacity (48 MiB)");
    Require(SelectNsmb2RomFsPreloadBudgetBytes(2048ULL * kMiB, 2048ULL * kMiB) ==
                kNsmb2RomFsPreloadBudgetMediumBytes,
            "2 GiB dev heap must select 48 MiB RomFS preload budget");
    Require(SelectNsmb2RomFsPreloadBudgetBytes(3189ULL * kMiB, 3159ULL * kMiB) ==
                kNsmb2RomFsPreloadBudgetFullBytes,
            "Full Switch Title-Override (~3.2 GiB heap) must select 116 MiB RomFS preload budget");
    Require(SelectNsmb2RomFsPreloadBudgetBytes(0U, 0U) == kNsmb2RomFsPreloadBudgetLeanBytes,
            "Unknown memory info (0, 0) must default cleanly to 32 MiB lean budget");
    Require(kNsmb2RomFsSyncBootPreloadCapBytes == 4ULL * kMiB &&
                SelectNsmb2SyncBootPreloadBudgetBytes(440ULL * kMiB, 380ULL * kMiB) ==
                    kNsmb2RomFsSyncBootPreloadCapBytes &&
                SelectNsmb2SyncBootPreloadBudgetBytes(1024ULL * kMiB, 1024ULL * kMiB) ==
                    kNsmb2RomFsSyncBootPreloadCapBytes &&
                SelectNsmb2SyncBootPreloadBudgetBytes(3285ULL * kMiB, 1536ULL * kMiB) ==
                    kNsmb2RomFsSyncBootPreloadCapBytes &&
                SelectNsmb2SyncBootPreloadBudgetBytes(3189ULL * kMiB, 3159ULL * kMiB) ==
                    kNsmb2RomFsSyncBootPreloadCapBytes &&
                SelectNsmb2SyncBootPreloadBudgetBytes(0U, 0U) ==
                    kNsmb2RomFsSyncBootPreloadCapBytes,
            "Sync boot RomFS cap must stay 4 MiB across Applet/Lean/Medium/Full and unknown tiers");

    // 3. End-to-end preload against a synthetic multi-directory RomFS with out-of-order offsets,
    //    zero-byte entries, giant non-preloaded looping .bcstm streams, and oversized files.
    struct MockRomFs {
        struct Entry {
            uint64_t Offset = 0U;
            std::vector<uint8_t> Bytes;
        };
        std::unordered_map<std::string, Entry> Entries;
        std::vector<uint64_t> ReadOffsets;
        uint64_t FailOffset = UINT64_MAX;

        void Add(const std::string& relPath, uint64_t offset, size_t size, uint8_t seed) {
            std::vector<uint8_t> data(size);
            for (size_t i = 0U; i < size; ++i) {
                data[i] = static_cast<uint8_t>((seed + i * 31U) & 0xFFU);
            }
            Entries[relPath] = Entry{offset, std::move(data)};
        }

        StarboardCtr::TitleRomFsReader Reader() noexcept {
            StarboardCtr::TitleRomFsReader r{};
            r.Context = this;
            r.LocateFile = [](void* ctx, std::string_view path, uint64_t* outOff,
                              uint64_t* outSz) -> bool {
                auto* self = static_cast<MockRomFs*>(ctx);
                while (!path.empty() && path.front() == '/') {
                    path.remove_prefix(1U);
                }
                const auto it = self->Entries.find(std::string(path));
                if (it == self->Entries.end()) {
                    return false;
                }
                if (outOff != nullptr) *outOff = it->second.Offset;
                if (outSz != nullptr) *outSz = it->second.Bytes.size();
                return true;
            };
            r.ReadRange = [](void* ctx, uint64_t absOff, std::span<uint8_t> dst) -> bool {
                auto* self = static_cast<MockRomFs*>(ctx);
                self->ReadOffsets.push_back(absOff);
                if (absOff == self->FailOffset) {
                    return false;
                }
                for (const auto& [name, entry] : self->Entries) {
                    (void)name;
                    if (entry.Offset == absOff && entry.Bytes.size() == dst.size()) {
                        if (!dst.empty()) {
                            std::memcpy(dst.data(), entry.Bytes.data(), dst.size());
                        }
                        return true;
                    }
                }
                return false;
            };
            r.ListFiles = [](void* ctx, std::string_view dirPrefix,
                             std::vector<std::string>& outPaths) {
                auto* self = static_cast<MockRomFs*>(ctx);
                for (const auto& [name, entry] : self->Entries) {
                    (void)entry;
                    const std::string full = "/" + name;
                    if (dirPrefix.empty() || full.starts_with(dirPrefix)) {
                        outPaths.push_back(full);
                    }
                }
            };
            return r;
        }
    };

    MockRomFs mock;
    // Deliberately assign non-monotonic offsets to prove sequential offset sorting before I/O.
    mock.Add("Sound/BigRedSound.bcsar", 90000U, 4096U, 0x11U);
    mock.Add("Font/MarioFont32.bcfnt", 20000U, 1024U, 0x22U);
    mock.Add("Message/US_English/Common.msbt", 30000U, 512U, 0x33U);
    mock.Add("Course/1-1.sarc", 10000U, 768U, 0x44U);
    mock.Add("Layout/TitleTop.arc", 25000U, 640U, 0x55U);
    mock.Add("Model/CourseSelect/CS_W1.bcres", 40000U, 2048U, 0x66U);
    mock.Add("Model/Distant_View/dv_Chika.bcres", 60000U, 1536U, 0x77U);
    mock.Add("Model/Distant_View/dv_Sora.bcres", 55000U, 1280U, 0x88U);
    mock.Add("Unit/J_Kihon.sarc", 120000U, 2560U, 0x99U);
    mock.Add("Model/Demo/peach.bcres", 50000U, 3072U, 0xAAU);
    mock.Add("Sound/stream/STRM_BGM_TITLE.bcstm", 95000U, 1024U, 0xBBU);
    // Excluded: looping stage BGM stream (must remain streamed, not preloaded via /Sound/).
    mock.Add("Sound/stream/STRM_BGM_CHIJOU.bcstm", 100000U, 4096U, 0xCCU);
    // Excluded: 0-byte placeholder file.
    mock.Add("Net/upload_dust.dat", 80000U, 0U, 0xDDU);

    std::vector<StarboardCtr::TitleVirtualRomFsFile> fullOut;
    const auto fullStats = BuildNsmb2BootVirtualRomFsFiles(
        mock.Reader(), fullOut, kNsmb2RomFsPreloadBudgetFullBytes);

    Require(fullStats.FilesLoaded == 11U && fullOut.size() == 11U,
            "Full-budget preload must load all 11 eligible non-stream + hot-stream files");
    Require(fullStats.FilesSkippedBudget == 0U && fullStats.FilesFailedRead == 0U,
            "Full-budget preload must have zero budget skips and zero read failures");
    Require(fullStats.BytesLoaded == 18560U,
            "Full-budget BytesLoaded must equal exact sum of eligible file sizes");

    // Verify ReadRange executed in strictly ascending offset order (minimal microSD seeks).
    Require(mock.ReadOffsets.size() == 11U, "Expected exactly 11 ReadRange calls");
    for (size_t i = 1U; i < mock.ReadOffsets.size(); ++i) {
        Require(mock.ReadOffsets[i - 1U] < mock.ReadOffsets[i],
                "RomFS preload ReadRange calls must execute in strictly ascending byte-offset order");
    }

    // Verify exact byte fidelity, uniqueness, and exclusion of giant streaming BGM & 0-byte files.
    std::unordered_set<std::string> loadedPaths;
    for (const auto& vf : fullOut) {
        Require(loadedPaths.insert(vf.Path).second,
                "Emitted virtual RomFS files must not contain duplicate paths");
        const auto it = mock.Entries.find(vf.Path);
        Require(it != mock.Entries.end() && vf.VirtualSize == it->second.Bytes.size() &&
                    vf.StaticData == it->second.Bytes,
                "Emitted virtual RomFS payload must match base RomFS bytes verbatim");
    }
    Require(loadedPaths.count("Sound/BigRedSound.bcsar") == 1U &&
                loadedPaths.count("Model/CourseSelect/CS_W1.bcres") == 1U &&
                loadedPaths.count("Model/Distant_View/dv_Chika.bcres") == 1U &&
                loadedPaths.count("Model/Distant_View/dv_Sora.bcres") == 1U &&
                loadedPaths.count("Unit/J_Kihon.sarc") == 1U &&
                loadedPaths.count("Sound/stream/STRM_BGM_TITLE.bcstm") == 1U,
            "Core sound bank, World Map, pipe Distant_View, Unit, and Title stream must be preloaded");
    Require(loadedPaths.count("Sound/stream/STRM_BGM_CHIJOU.bcstm") == 0U,
            "Giant looping stage BGM .bcstm must NOT be preloaded by /Sound/ sweep");
    Require(loadedPaths.count("Net/upload_dust.dat") == 0U,
            "Zero-byte files must not be emitted as virtual RomFS entries");

    // 4. Tight budget enforcement: boot-critical Band 0a core (Font + Message + TitleTop = 2176 B)
    //    fits first, while Band 0b BigRedSound.bcsar (4096 B, deferred to async warm head) and
    //    Band 2 Model/Demo/peach.bcres (3072 B) are cleanly skipped within budget.
    mock.ReadOffsets.clear();
    std::vector<StarboardCtr::TitleVirtualRomFsFile> tightOut;
    constexpr uint64_t kTightBudget = 2500U;
    const auto tightStats = BuildNsmb2BootVirtualRomFsFiles(mock.Reader(), tightOut, kTightBudget);
    Require(tightStats.BytesLoaded <= kTightBudget && tightStats.FilesSkippedBudget > 0U,
            "Tight budget must strictly cap BytesLoaded and account skipped files");
    std::unordered_set<std::string> tightPaths;
    for (const auto& vf : tightOut) {
        tightPaths.insert(vf.Path);
    }
    Require(tightPaths.count("Font/MarioFont32.bcfnt") == 1U &&
                tightPaths.count("Message/US_English/Common.msbt") == 1U &&
                tightPaths.count("Layout/TitleTop.arc") == 1U &&
                tightPaths.count("Sound/BigRedSound.bcsar") == 0U &&
                tightPaths.count("Model/Demo/peach.bcres") == 0U,
            "Tight budget must prioritize Band 0a boot core (Font/Message/TitleTop) ahead of async BigRedSound and Stage 4 models");

    // 5. Graceful handling of null reader, zero budget, and partial ReadRange failure.
    StarboardCtr::TitleRomFsReader nullReader{};
    std::vector<StarboardCtr::TitleVirtualRomFsFile> emptyOut;
    const auto nullStats = BuildNsmb2BootVirtualRomFsFiles(nullReader, emptyOut, kNsmb2RomFsPreloadBudgetFullBytes);
    Require(nullStats.FilesLoaded == 0U && emptyOut.empty(),
            "Null RomFS reader must return cleanly with 0 loaded files");

    const auto zeroStats = BuildNsmb2BootVirtualRomFsFiles(mock.Reader(), emptyOut, 0U);
    Require(zeroStats.FilesLoaded == 0U && emptyOut.empty(),
            "Zero preload budget must return cleanly with 0 loaded files");

    mock.ReadOffsets.clear();
    mock.FailOffset = 50000U; // Model/Demo/peach.bcres fails read
    std::vector<StarboardCtr::TitleVirtualRomFsFile> partialOut;
    const auto partialStats = BuildNsmb2BootVirtualRomFsFiles(
        mock.Reader(), partialOut, kNsmb2RomFsPreloadBudgetFullBytes);
    Require(partialStats.FilesFailedRead == 1U && partialStats.FilesLoaded == 10U &&
                partialOut.size() == 10U,
            "Single ReadRange failure must increment FilesFailedRead without aborting other files");

    // 6. Two-phase async boot RomFS warm planner (PlanNsmb2BootRomFsWarmRanges):
    //    a) Masked reader (mirrors CtrLayeredRomFs::BuildWithWarmPlan where Phase 1
    //       sync-preloaded files are promoted to MemoryBuffer and hidden from LocateFile):
    //       must emit ZERO double-skips, ZERO ReadRange calls, *outSyncPrefixBytes == 0,
    //       exact disjoint union sync U async == full 11 files (18560 B), and priority-band
    //       ordering (Band 0b BigRedSound/Course before Band 1 hot gameplay/streams before
    //       Band 2 Stage 4, ascending base offset within each band).
    mock.FailOffset = UINT64_MAX;
    mock.ReadOffsets.clear();
    constexpr uint64_t kPhase1SyncCap = 2500U; // Fits Band 0a Font+Message+TitleTop = 2176 B
    std::vector<StarboardCtr::TitleVirtualRomFsFile> phase1Out;
    const auto phase1Stats = BuildNsmb2BootVirtualRomFsFiles(mock.Reader(), phase1Out, kPhase1SyncCap);
    Require(phase1Stats.BytesLoaded <= kPhase1SyncCap && phase1Stats.FilesLoaded == 3U &&
                phase1Stats.BytesLoaded == 2176U,
            "Phase 1 sync cap must load exactly the 3 Band 0a boot-core files (2176 B)");

    MockRomFs maskedMock = mock;
    maskedMock.ReadOffsets.clear();
    std::unordered_set<uint64_t> syncOffsets;
    for (const auto& vf : phase1Out) {
        const auto it = maskedMock.Entries.find(vf.Path);
        Require(it != maskedMock.Entries.end(), "Phase 1 file must exist in mock RomFS");
        if (it != maskedMock.Entries.end()) {
            syncOffsets.insert(it->second.Offset);
            maskedMock.Entries.erase(it);
        }
    }

    std::vector<StarboardCtr::TitleRomFsWarmRange> maskedRanges;
    uint64_t syncPrefixOut = 12345U;
    const auto maskedWarmStats = PlanNsmb2BootRomFsWarmRanges(
        maskedMock.Reader(), maskedRanges, &syncPrefixOut,
        /*totalBudgetBytes=*/32768U, /*syncBudgetBytes=*/kPhase1SyncCap,
        /*syncSkipBudgetBytes=*/0U);
    Require(syncPrefixOut == 0U,
            "PlanNsmb2BootRomFsWarmRanges must set *outSyncPrefixBytes = 0 (Phase 1 already ran)");
    Require(maskedMock.ReadOffsets.empty(),
            "PlanNsmb2BootRomFsWarmRanges must be pure metadata-only (0 ReadRange calls)");
    Require(maskedWarmStats.TotalRanges == maskedRanges.size() &&
                phase1Stats.FilesLoaded + maskedWarmStats.TotalRanges == 11U &&
                phase1Stats.BytesLoaded + maskedWarmStats.TotalBytes == 18560U,
            "Masked Phase 1 + Phase 2 warm plan must cover 100% of eligible files with zero double-skip");
    Require(maskedWarmStats.HotRanges == 7U && maskedWarmStats.Stage4Ranges == 1U,
            "Phase 2 warm plan must emit 2 Band 0b + 5 Band 1 hot ranges before 1 Stage 4 range");
    // Band 0b (Course/1-1.sarc @ 10000, BigRedSound.bcsar @ 90000) precedes Band 1 (5 ranges),
    // and Stage 4 Model/Demo/peach.bcres (offset 50000) follows all Band 0/1 hot ranges.
    Require(maskedRanges.size() == 8U &&
                maskedRanges[0].AbsoluteOffset == 10000U &&
                maskedRanges[1].AbsoluteOffset == 90000U &&
                maskedRanges[1].Size == 4096U &&
                maskedRanges.back().AbsoluteOffset == 50000U &&
                maskedRanges.back().Size == 3072U,
            "Band 0b (Course + BigRedSound) must lead Phase 2 async warm and Stage 4 must trail");
    // Verify ascending offset order within Band 1 (indices 2..6) and zero overlap with Phase 1.
    for (size_t i = 0U; i < maskedRanges.size(); ++i) {
        Require(syncOffsets.count(maskedRanges[i].AbsoluteOffset) == 0U,
                "Phase 2 warm plan must never duplicate a Phase 1 sync-resident file");
        if (i >= 3U && i < maskedWarmStats.HotRanges) {
            Require(maskedRanges[i - 1U].AbsoluteOffset < maskedRanges[i].AbsoluteOffset,
                    "Phase 2 Band 1 hot ranges must be sorted by ascending base RomFS byte offset");
        }
    }

    //    b) Standalone unfiltered reader with explicit syncSkipBudgetBytes must match the
    //       exact same ranges as the masked CtrLayeredRomFs path.
    mock.ReadOffsets.clear();
    std::vector<StarboardCtr::TitleRomFsWarmRange> standaloneRanges;
    uint64_t standaloneSyncPrefix = 999U;
    const auto standaloneStats = PlanNsmb2BootRomFsWarmRanges(
        mock.Reader(), standaloneRanges, &standaloneSyncPrefix,
        /*totalBudgetBytes=*/32768U, /*syncBudgetBytes=*/kPhase1SyncCap,
        /*syncSkipBudgetBytes=*/kPhase1SyncCap);
    Require(standaloneSyncPrefix == 0U && mock.ReadOffsets.empty() &&
                standaloneStats.TotalRanges == maskedWarmStats.TotalRanges &&
                standaloneStats.TotalBytes == maskedWarmStats.TotalBytes &&
                standaloneRanges.size() == maskedRanges.size(),
            "Standalone PlanNsmb2BootRomFsWarmRanges with syncSkipBudgetBytes must match masked path");
    for (size_t i = 0U; i < standaloneRanges.size(); ++i) {
        Require(standaloneRanges[i].AbsoluteOffset == maskedRanges[i].AbsoluteOffset &&
                    standaloneRanges[i].Size == maskedRanges[i].Size,
                "Standalone and masked warm plans must emit bit-identical offset/size ranges");
    }

    //    c) 0-async boundary (4 MiB total == 4 MiB sync), Applet tier (16 MiB total / 4 MiB sync
    //       -> 12 MiB async), null reader, and hooked PlanNsmb2BootRomFsWarm.
    std::vector<StarboardCtr::TitleRomFsWarmRange> zeroAsyncRanges;
    uint64_t zeroAsyncSyncPrefix = 77U;
    const auto zeroAsyncWarmStats = PlanNsmb2BootRomFsWarmRanges(
        maskedMock.Reader(), zeroAsyncRanges, &zeroAsyncSyncPrefix,
        kNsmb2RomFsSyncBootPreloadCapBytes, kNsmb2RomFsSyncBootPreloadCapBytes, 0U);
    Require(zeroAsyncSyncPrefix == 0U && zeroAsyncRanges.empty() &&
                zeroAsyncWarmStats.AsyncBudgetBytes == 0U && zeroAsyncWarmStats.TotalRanges == 0U,
            "Equal total/sync budget (4 MiB, 4 MiB) must emit 0 async warm ranges");

    std::vector<StarboardCtr::TitleRomFsWarmRange> appletRanges;
    uint64_t appletSyncPrefix = 88U;
    const auto appletWarmStats = PlanNsmb2BootRomFsWarmRanges(
        maskedMock.Reader(), appletRanges, &appletSyncPrefix,
        kNsmb2RomFsPreloadBudgetAppletBytes, kNsmb2RomFsSyncBootPreloadCapBytes, 0U);
    Require(appletSyncPrefix == 0U &&
                appletWarmStats.AsyncBudgetBytes ==
                    (kNsmb2RomFsPreloadBudgetAppletBytes - kNsmb2RomFsSyncBootPreloadCapBytes) &&
                appletRanges.size() == maskedRanges.size(),
            "Applet tier (16 MiB total / 4 MiB sync) must plan 12 MiB async warm ranges");

    std::vector<StarboardCtr::TitleRomFsWarmRange> nullRanges;
    const auto nullWarmStats = PlanNsmb2BootRomFsWarmRanges(
        nullReader, nullRanges, nullptr,
        kNsmb2RomFsPreloadBudgetFullBytes, kNsmb2RomFsSyncBootPreloadCapBytes, 0U);
    Require(nullRanges.empty() && nullWarmStats.TotalRanges == 0U,
            "Null reader must return 0 warm ranges cleanly");

    std::vector<StarboardCtr::TitleRomFsWarmRange> hookRanges;
    uint64_t hookSyncPrefix = 55U;
    PlanNsmb2BootRomFsWarm(maskedMock.Reader(), hookRanges, &hookSyncPrefix);
    Require(hookSyncPrefix == 0U && hookRanges.size() == maskedRanges.size() &&
                maskedMock.ReadOffsets.empty(),
            "PlanNsmb2BootRomFsWarm hook entry point must emit all post-sync ranges without I/O");

    // 7. Optional real NSMB2 romfs.bin end-to-end audit when NSMB2_TEST_ROMFS_BIN is provided:
    //    verifies <= 4 MiB Phase 1 sync boot core, Band 0b BigRedSound async warm priority,
    //    exact 100% Full-tier coverage (1,142 / 1,142 files = 112.90 MiB on EUR Standard, 0 dropped),
    //    and bit-identical masked vs standalone warm plans.
    if (const char* envRomFsPath = std::getenv("NSMB2_TEST_ROMFS_BIN");
        envRomFsPath != nullptr && envRomFsPath[0] != '\0') {
        struct RealRomFsIndex {
            struct Entry {
                uint64_t Offset = 0U;
                uint64_t Size = 0U;
            };
            std::ifstream File;
            std::unordered_map<std::string, Entry> Entries;
            std::unordered_set<std::string> MaskedPaths;
            size_t ReadCalls = 0U;
            std::vector<uint64_t> ReadOffsets;

            static uint32_t ReadLe32(const std::vector<uint8_t>& buf, size_t off) noexcept {
                return static_cast<uint32_t>(buf[off]) |
                       (static_cast<uint32_t>(buf[off + 1U]) << 8U) |
                       (static_cast<uint32_t>(buf[off + 2U]) << 16U) |
                       (static_cast<uint32_t>(buf[off + 3U]) << 24U);
            }

            static uint64_t ReadLe64(const std::vector<uint8_t>& buf, size_t off) noexcept {
                return static_cast<uint64_t>(ReadLe32(buf, off)) |
                       (static_cast<uint64_t>(ReadLe32(buf, off + 4U)) << 32U);
            }

            bool OpenAndIndex(const char* path) {
                File.open(path, std::ios::in | std::ios::binary);
                if (!File.is_open()) {
                    return false;
                }
                File.seekg(0, std::ios::end);
                const std::streamoff totalLen = File.tellg();
                if (totalLen < 0x28) {
                    return false;
                }
                const uint64_t fileSize = static_cast<uint64_t>(totalLen);
                std::vector<uint8_t> head(std::min<uint64_t>(fileSize, 0x60U));
                File.seekg(0, std::ios::beg);
                File.read(reinterpret_cast<char*>(head.data()),
                          static_cast<std::streamsize>(head.size()));
                if (!File) {
                    return false;
                }

                uint64_t level3Base = 0U;
                if (head.size() >= 0x60U && std::memcmp(head.data(), "IVFC", 4U) == 0) {
                    const uint32_t masterHashSize = ReadLe32(head, 0x08U);
                    const uint32_t blockBits = ReadLe32(head, 0x4CU);
                    if (blockBits > 30U) {
                        return false;
                    }
                    const uint64_t block = 1ULL << blockBits;
                    level3Base = (0x60ULL + static_cast<uint64_t>(masterHashSize) + block - 1ULL) &
                                 ~(block - 1ULL);
                }
                if (level3Base > fileSize || fileSize - level3Base < 0x28U) {
                    return false;
                }
                std::vector<uint8_t> l3Hdr(0x28U);
                File.seekg(static_cast<std::streamoff>(level3Base), std::ios::beg);
                File.read(reinterpret_cast<char*>(l3Hdr.data()), 0x28);
                if (!File || ReadLe32(l3Hdr, 0U) != 0x28U) {
                    return false;
                }

                const uint64_t dirMetaOff = ReadLe32(l3Hdr, 12U);
                const uint64_t dirMetaLen = ReadLe32(l3Hdr, 16U);
                const uint64_t fileMetaOff = ReadLe32(l3Hdr, 28U);
                const uint64_t fileMetaLen = ReadLe32(l3Hdr, 32U);
                const uint64_t dataOff = ReadLe32(l3Hdr, 36U);
                const uint64_t l3Size = fileSize - level3Base;
                if (dirMetaOff > l3Size || dirMetaLen > l3Size - dirMetaOff ||
                    fileMetaOff > l3Size || fileMetaLen > l3Size - fileMetaOff ||
                    dataOff > l3Size) {
                    return false;
                }

                std::vector<uint8_t> dirMeta(static_cast<size_t>(dirMetaLen));
                std::vector<uint8_t> fileMeta(static_cast<size_t>(fileMetaLen));
                File.seekg(static_cast<std::streamoff>(level3Base + dirMetaOff), std::ios::beg);
                File.read(reinterpret_cast<char*>(dirMeta.data()),
                          static_cast<std::streamsize>(dirMeta.size()));
                File.seekg(static_cast<std::streamoff>(level3Base + fileMetaOff), std::ios::beg);
                File.read(reinterpret_cast<char*>(fileMeta.data()),
                          static_cast<std::streamsize>(fileMeta.size()));
                if (!File) {
                    return false;
                }

                const auto decodeUtf16Ascii = [](const std::vector<uint8_t>& buf, size_t off,
                                                 size_t byteLen) -> std::string {
                    std::string out;
                    out.reserve(byteLen / 2U);
                    for (size_t i = 0U; i + 1U < byteLen; i += 2U) {
                        const uint16_t ch = static_cast<uint16_t>(
                            buf[off + i] | (static_cast<uint16_t>(buf[off + i + 1U]) << 8U));
                        out.push_back(ch < 0x80U ? static_cast<char>(ch) : '?');
                    }
                    return out;
                };

                const uint64_t absDataBase = level3Base + dataOff;
                const auto walkDir = [&](auto&& self, uint32_t dirOff,
                                         const std::string& prefix) -> void {
                    if (static_cast<size_t>(dirOff) + 24U > dirMeta.size()) {
                        return;
                    }
                    const uint32_t childDir = ReadLe32(dirMeta, dirOff + 8U);
                    const uint32_t childFile = ReadLe32(dirMeta, dirOff + 12U);
                    const uint32_t nameLen = ReadLe32(dirMeta, dirOff + 20U);
                    if (static_cast<size_t>(dirOff) + 24U + nameLen > dirMeta.size()) {
                        return;
                    }
                    const std::string name = decodeUtf16Ascii(dirMeta, dirOff + 24U, nameLen);
                    const std::string curPrefix =
                        name.empty() ? prefix : (prefix.empty() ? name : (prefix + "/" + name));

                    uint32_t foff = childFile;
                    while (foff != 0xFFFFFFFFU &&
                           static_cast<size_t>(foff) + 32U <= fileMeta.size()) {
                        const uint32_t fsib = ReadLe32(fileMeta, foff + 4U);
                        const uint64_t fdataOff = ReadLe64(fileMeta, foff + 8U);
                        const uint64_t fdataSz = ReadLe64(fileMeta, foff + 16U);
                        const uint32_t fnameLen = ReadLe32(fileMeta, foff + 28U);
                        if (static_cast<size_t>(foff) + 32U + fnameLen <= fileMeta.size()) {
                            const std::string fname =
                                decodeUtf16Ascii(fileMeta, foff + 32U, fnameLen);
                            const std::string rel =
                                curPrefix.empty() ? fname : (curPrefix + "/" + fname);
                            Entries[rel] = Entry{absDataBase + fdataOff, fdataSz};
                        }
                        foff = fsib;
                    }

                    uint32_t coff = childDir;
                    while (coff != 0xFFFFFFFFU &&
                           static_cast<size_t>(coff) + 24U <= dirMeta.size()) {
                        const uint32_t csib = ReadLe32(dirMeta, coff + 4U);
                        self(self, coff, curPrefix);
                        coff = csib;
                    }
                };
                walkDir(walkDir, 0U, "");
                return !Entries.empty();
            }

            StarboardCtr::TitleRomFsReader Reader() noexcept {
                StarboardCtr::TitleRomFsReader r{};
                r.Context = this;
                r.LocateFile = [](void* ctx, std::string_view path, uint64_t* outOff,
                                  uint64_t* outSz) -> bool {
                    auto* self = static_cast<RealRomFsIndex*>(ctx);
                    while (!path.empty() && path.front() == '/') {
                        path.remove_prefix(1U);
                    }
                    const std::string key(path);
                    if (self->MaskedPaths.count(key) != 0U) {
                        return false;
                    }
                    const auto it = self->Entries.find(key);
                    if (it == self->Entries.end()) {
                        return false;
                    }
                    if (outOff != nullptr) *outOff = it->second.Offset;
                    if (outSz != nullptr) *outSz = it->second.Size;
                    return true;
                };
                r.ReadRange = [](void* ctx, uint64_t absOff, std::span<uint8_t> dst) -> bool {
                    auto* self = static_cast<RealRomFsIndex*>(ctx);
                    ++self->ReadCalls;
                    self->ReadOffsets.push_back(absOff);
                    self->File.clear();
                    self->File.seekg(static_cast<std::streamoff>(absOff), std::ios::beg);
                    self->File.read(reinterpret_cast<char*>(dst.data()),
                                    static_cast<std::streamsize>(dst.size()));
                    return static_cast<bool>(self->File);
                };
                r.ListFiles = [](void* ctx, std::string_view dirPrefix,
                                 std::vector<std::string>& outPaths) {
                    auto* self = static_cast<RealRomFsIndex*>(ctx);
                    for (const auto& [name, entry] : self->Entries) {
                        (void)entry;
                        if (self->MaskedPaths.count(name) != 0U) {
                            continue;
                        }
                        const std::string full = "/" + name;
                        if (dirPrefix.empty() || full.starts_with(dirPrefix)) {
                            outPaths.push_back(full);
                        }
                    }
                };
                return r;
            }
        };

        RealRomFsIndex realRomFs;
        Require(realRomFs.OpenAndIndex(envRomFsPath),
                "NSMB2_TEST_ROMFS_BIN must open and parse as a valid CTR RomFS image");

        // Phase 1: Synchronous <= 4 MiB boot core preload.
        std::vector<StarboardCtr::TitleVirtualRomFsFile> realSyncOut;
        const auto realSyncStats = BuildNsmb2BootVirtualRomFsFiles(
            realRomFs.Reader(), realSyncOut, kNsmb2RomFsSyncBootPreloadCapBytes);
        Require(realSyncStats.BytesLoaded > 0U &&
                    realSyncStats.BytesLoaded <= kNsmb2RomFsSyncBootPreloadCapBytes &&
                    realSyncStats.FilesFailedRead == 0U &&
                    realSyncStats.FilesLoaded == realSyncOut.size(),
                "Real romfs.bin Phase 1 sync preload must stay strictly <= 4 MiB with 0 read failures");
        for (size_t i = 1U; i < realRomFs.ReadOffsets.size(); ++i) {
            Require(realRomFs.ReadOffsets[i - 1U] < realRomFs.ReadOffsets[i],
                    "Real romfs.bin Phase 1 ReadRange calls must execute in ascending offset order");
        }

        std::unordered_set<std::string> realSyncPaths;
        std::unordered_set<uint64_t> realSyncOffsets;
        bool hasSyncFont = false;
        bool hasSyncMessage = false;
        for (const auto& vf : realSyncOut) {
            realSyncPaths.insert(vf.Path);
            const auto it = realRomFs.Entries.find(vf.Path);
            if (it != realRomFs.Entries.end()) {
                realSyncOffsets.insert(it->second.Offset);
            }
            if (vf.Path.starts_with("Font/")) {
                hasSyncFont = true;
            }
            if (vf.Path.starts_with("Message/")) {
                hasSyncMessage = true;
            }
        }
        Require(hasSyncFont && hasSyncMessage &&
                    realSyncPaths.count("Shader/CflShader.shbin") == 1U &&
                    realSyncPaths.count("Effect/Common.param") == 1U &&
                    realSyncPaths.count("Layout/TitleTop.arc") == 1U &&
                    realSyncPaths.count("Layout/WipeTop.arc") == 1U &&
                    realSyncPaths.count("Model/Map_obj/title_logo.bcres") == 1U &&
                    realSyncPaths.count("Layout/FileSelect.arc") == 1U &&
                    realSyncPaths.count("Layout/BgGrassland.arc") == 1U &&
                    realSyncPaths.count("Sound/BigRedSound.bcsar") == 0U,
                "Real romfs.bin <= 4 MiB sync core must contain Shader/Effect/Font/Message/Title/Wipe/Logo/FileSelect/BgGrassland and defer BigRedSound.bcsar");

        // Compute full unfiltered catalog baseline for zero-drop verification.
        size_t fullCatalogCount = 0U;
        uint64_t fullCatalogBytes = 0U;
        {
            std::unordered_set<std::string> seenAll;
            uint64_t plannedAll = 0U;
            size_t skippedAll = 0U;
            boot_romfs_detail::VisitNsmb2BootRomFsCatalog(
                realRomFs.Reader(), seenAll, kNsmb2RomFsPreloadBudgetFullBytes, plannedAll,
                skippedAll, [&](boot_romfs_detail::PlannedRomFsExtent&& ext) {
                    ++fullCatalogCount;
                    fullCatalogBytes += ext.Size;
                });
            Require(skippedAll == 0U,
                    "Real romfs.bin Full 116 MiB catalog baseline must skip 0 eligible files");
        }

        // Mask Phase 1 sync files (mirroring CtrLayeredRomFs::BuildWithWarmPlan) and verify
        // Phase 2 async warm plans across all 4 tiers (Applet, Lean, Medium, Full).
        const auto bigRedIt = realRomFs.Entries.find("Sound/BigRedSound.bcsar");
        Require(bigRedIt != realRomFs.Entries.end(),
                "Real romfs.bin must contain Sound/BigRedSound.bcsar");
        const uint64_t bigRedOffset =
            bigRedIt != realRomFs.Entries.end() ? bigRedIt->second.Offset : 0U;

        realRomFs.MaskedPaths = realSyncPaths;
        realRomFs.ReadCalls = 0U;

        const auto verifyTierWarm = [&](uint64_t totalBudget,
                                        std::vector<StarboardCtr::TitleRomFsWarmRange>& ranges) {
            uint64_t syncPrefix = 999U;
            const auto ws = PlanNsmb2BootRomFsWarmRanges(
                realRomFs.Reader(), ranges, &syncPrefix, totalBudget,
                kNsmb2RomFsSyncBootPreloadCapBytes, 0U);
            Require(syncPrefix == 0U && realRomFs.ReadCalls == 0U &&
                        ws.TotalRanges == ranges.size() &&
                        ws.TotalBytes <= (totalBudget - kNsmb2RomFsSyncBootPreloadCapBytes),
                    "Real romfs.bin Phase 2 warm plan must stay within async budget with 0 ReadRange calls");
            bool sawBigRedInHot = false;
            for (size_t i = 0U; i < ranges.size(); ++i) {
                Require(realSyncOffsets.count(ranges[i].AbsoluteOffset) == 0U,
                        "Real romfs.bin Phase 2 warm plan must never overlap Phase 1 sync offsets");
                if (i < ws.HotRanges && ranges[i].AbsoluteOffset == bigRedOffset) {
                    sawBigRedInHot = true;
                }
            }
            Require(sawBigRedInHot,
                    "Real romfs.bin Phase 2 warm plan must include Sound/BigRedSound.bcsar in hot Band 0 prefix");
            return ws;
        };

        std::vector<StarboardCtr::TitleRomFsWarmRange> realAppletRanges;
        std::vector<StarboardCtr::TitleRomFsWarmRange> realLeanRanges;
        std::vector<StarboardCtr::TitleRomFsWarmRange> realMediumRanges;
        std::vector<StarboardCtr::TitleRomFsWarmRange> realFullRanges;
        const auto realAppletWarm = verifyTierWarm(kNsmb2RomFsPreloadBudgetAppletBytes, realAppletRanges);
        const auto realLeanWarm = verifyTierWarm(kNsmb2RomFsPreloadBudgetLeanBytes, realLeanRanges);
        const auto realMediumWarm = verifyTierWarm(kNsmb2RomFsPreloadBudgetMediumBytes, realMediumRanges);
        const auto realFullWarm = verifyTierWarm(kNsmb2RomFsPreloadBudgetFullBytes, realFullRanges);

        const size_t fullTotalFiles = realSyncStats.FilesLoaded + realFullWarm.TotalRanges;
        const uint64_t fullTotalBytes = realSyncStats.BytesLoaded + realFullWarm.TotalBytes;
        Require(realFullWarm.FilesSkippedBudget == 0U &&
                    fullTotalFiles == fullCatalogCount &&
                    fullTotalBytes == fullCatalogBytes,
                "Real romfs.bin Full 116 MiB sync + async must cover 100% of eligible files (0 dropped)");

        const bool isEurStandard =
            realRomFs.Entries.find("Message/EU_English/Common/Common_00/Common_00.msbt") !=
                realRomFs.Entries.end() &&
            realRomFs.Entries.find("Model/Demo/title_logo_se.bcres") == realRomFs.Entries.end();
        if (isEurStandard) {
            Require(fullTotalFiles == 1142U && fullTotalBytes == 118388223ULL,
                    "Real EUR Standard romfs.bin Full coverage must remain exactly 1,142 files (118,388,223 B / 112.90 MiB)");
        }

        // Verify standalone unfiltered warm planner matches masked path bit-for-bit on Full tier.
        realRomFs.MaskedPaths.clear();
        std::vector<StarboardCtr::TitleRomFsWarmRange> realStandaloneFullRanges;
        uint64_t realStandalonePrefix = 123U;
        const auto realStandaloneWarm = PlanNsmb2BootRomFsWarmRanges(
            realRomFs.Reader(), realStandaloneFullRanges, &realStandalonePrefix,
            kNsmb2RomFsPreloadBudgetFullBytes, kNsmb2RomFsSyncBootPreloadCapBytes,
            kNsmb2RomFsSyncBootPreloadCapBytes);
        Require(realStandalonePrefix == 0U && realRomFs.ReadCalls == 0U &&
                    realStandaloneWarm.TotalRanges == realFullWarm.TotalRanges &&
                    realStandaloneWarm.TotalBytes == realFullWarm.TotalBytes &&
                    realStandaloneFullRanges.size() == realFullRanges.size(),
                "Real romfs.bin standalone and masked Full warm plans must match identically");
        for (size_t i = 0U; i < realStandaloneFullRanges.size(); ++i) {
            Require(realStandaloneFullRanges[i].AbsoluteOffset == realFullRanges[i].AbsoluteOffset &&
                        realStandaloneFullRanges[i].Size == realFullRanges[i].Size,
                    "Real romfs.bin standalone and masked warm plan ranges must match bit-for-bit");
        }

        std::fprintf(
            stderr,
            "NSMB2_REAL_ROMFS_AUDIT sync=%zu(%.4f MiB/%llu B) "
            "applet_async=%zu(%.4f MiB) lean_async=%zu(%.4f MiB) "
            "medium_async=%zu(%.4f MiB) full_async=%zu(%.4f MiB/%llu B) "
            "full_total=%zu(%.4f MiB/%llu B)\n",
            realSyncStats.FilesLoaded,
            static_cast<double>(realSyncStats.BytesLoaded) / (1024.0 * 1024.0),
            static_cast<unsigned long long>(realSyncStats.BytesLoaded),
            realAppletWarm.TotalRanges,
            static_cast<double>(realAppletWarm.TotalBytes) / (1024.0 * 1024.0),
            realLeanWarm.TotalRanges,
            static_cast<double>(realLeanWarm.TotalBytes) / (1024.0 * 1024.0),
            realMediumWarm.TotalRanges,
            static_cast<double>(realMediumWarm.TotalBytes) / (1024.0 * 1024.0),
            realFullWarm.TotalRanges,
            static_cast<double>(realFullWarm.TotalBytes) / (1024.0 * 1024.0),
            static_cast<unsigned long long>(realFullWarm.TotalBytes),
            fullTotalFiles,
            static_cast<double>(fullTotalBytes) / (1024.0 * 1024.0),
            static_cast<unsigned long long>(fullTotalBytes));
    }
}

void TestFileSelectLayoutAndOpeningBgmFade() {
    using namespace StarboardTitle;

    // 1. Synthetic DARC + FileSelect_00.bclyt verifying T_MarioNumber_00..04 scaling.
    const auto putLe32 = [](std::vector<uint8_t>& b, size_t off, uint32_t v) {
        b[off + 0U] = static_cast<uint8_t>(v & 0xFFU);
        b[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
        b[off + 2U] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
        b[off + 3U] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
    };
    const auto putLeF32 = [&](std::vector<uint8_t>& b, size_t off, float f) {
        putLe32(b, off, std::bit_cast<uint32_t>(f));
    };
    const auto getLeF32 = [](const std::vector<uint8_t>& b, size_t off) -> float {
        const uint32_t v = static_cast<uint32_t>(b[off]) |
                           (static_cast<uint32_t>(b[off + 1U]) << 8U) |
                           (static_cast<uint32_t>(b[off + 2U]) << 16U) |
                           (static_cast<uint32_t>(b[off + 3U]) << 24U);
        return std::bit_cast<float>(v);
    };

    const auto appendTxt1 = [&](std::vector<uint8_t>& clyt, std::string_view name,
                                float tx, float ty, float sx, float sy, float pw, float ph,
                                uint8_t alpha = 255U,
                                std::array<uint8_t, 4> topC = {255U, 255U, 255U, 255U},
                                std::array<uint8_t, 4> botC = {255U, 255U, 255U, 255U}) -> size_t {
        const size_t base = clyt.size();
        clyt.resize(base + 0x74U, 0U);
        std::memcpy(clyt.data() + base, "txt1", 4U);
        putLe32(clyt, base + 4U, 0x74U);
        clyt[base + 0x0AU] = alpha;
        std::memcpy(clyt.data() + base + 0x0CU, name.data(), std::min<size_t>(name.size(), 16U));
        putLeF32(clyt, base + 0x24U, tx);
        putLeF32(clyt, base + 0x28U, ty);
        putLeF32(clyt, base + 0x3CU, sx);
        putLeF32(clyt, base + 0x40U, sy);
        putLeF32(clyt, base + 0x44U, pw);
        putLeF32(clyt, base + 0x48U, ph);
        std::memcpy(clyt.data() + base + 0x5CU, topC.data(), 4U);
        std::memcpy(clyt.data() + base + 0x60U, botC.data(), 4U);
        return base;
    };
    const auto appendPic1 = [&](std::vector<uint8_t>& clyt, std::string_view name,
                                float pw, float ph,
                                std::array<uint8_t, 4> tl, std::array<uint8_t, 4> tr,
                                std::array<uint8_t, 4> bl, std::array<uint8_t, 4> br) -> size_t {
        const size_t base = clyt.size();
        clyt.resize(base + 0x80U, 0U);
        std::memcpy(clyt.data() + base, "pic1", 4U);
        putLe32(clyt, base + 4U, 0x80U);
        clyt[base + 0x0AU] = 255U;
        std::memcpy(clyt.data() + base + 0x0CU, name.data(), std::min<size_t>(name.size(), 16U));
        putLeF32(clyt, base + 0x3CU, 1.0F);
        putLeF32(clyt, base + 0x40U, 1.0F);
        putLeF32(clyt, base + 0x44U, pw);
        putLeF32(clyt, base + 0x48U, ph);
        std::memcpy(clyt.data() + base + 0x4CU, tl.data(), 4U);
        std::memcpy(clyt.data() + base + 0x50U, tr.data(), 4U);
        std::memcpy(clyt.data() + base + 0x54U, bl.data(), 4U);
        std::memcpy(clyt.data() + base + 0x58U, br.data(), 4U);
        return base;
    };

    std::vector<uint8_t> clyt(0x14U, 0U);
    std::memcpy(clyt.data(), "CLYT", 4U);
    clyt[4] = 0xFFU;
    clyt[5] = 0xFEU;
    clyt[6] = 0x14U;
    const size_t worldRel = appendTxt1(clyt, "T_WorldName_00", -40.0F, -2.0F, 1.0F, 1.0F, 114.0F, 32.0F);
    const size_t headerBgRel = appendPic1(
        clyt, "P_BasePattern_01", 320.0F, 34.0F,
        {110U, 110U, 110U, 255U}, {110U, 110U, 110U, 255U},
        {13U, 23U, 32U, 255U}, {13U, 23U, 32U, 255U});
    const size_t msgShadowRel = appendTxt1(
        clyt, "T_MessageS_00", -1.0F, 1.0F, 1.0F, 1.0F, 300.0F, 25.0F, 128U);
    const size_t msg0Rel = appendTxt1(
        clyt, "T_Message_00", 0.0F, 0.0F, 1.0F, 1.0F, 300.0F, 25.0F, 255U,
        {255U, 255U, 255U, 255U}, {180U, 180U, 180U, 255U});
    const size_t msg1Rel = appendTxt1(
        clyt, "T_Message_01", 0.0F, 0.0F, 1.0F, 1.0F, 300.0F, 25.0F, 255U,
        {255U, 255U, 255U, 255U}, {180U, 180U, 180U, 255U});
    size_t lives0Rel = 0U;
    for (int i = 0; i < 5; ++i) {
        std::string pname = "T_MarioNumber_0" + std::to_string(i);
        const size_t rel = appendTxt1(clyt, pname, 109.0F, -5.0F, 0.50F, 0.50F, 94.0F, 38.0F);
        if (i == 0) {
            lives0Rel = rel;
        }
    }
    putLe32(clyt, 0x0CU, static_cast<uint32_t>(clyt.size()));

    const std::string_view fname = "FileSelect_00.bclyt";
    const uint32_t tableOff = 0x1CU;
    const uint32_t namesOff = tableOff + 2U * 12U;
    const uint32_t nameBytes = 2U + static_cast<uint32_t>((fname.size() + 1U) * 2U);
    const uint32_t dataOff = (namesOff + nameBytes + 3U) & ~3U;
    std::vector<uint8_t> darc(dataOff + clyt.size(), 0U);
    std::memcpy(darc.data(), "darc", 4U);
    darc[4] = 0xFFU;
    darc[5] = 0xFEU;
    putLe32(darc, 0x10U, tableOff);
    putLe32(darc, 0x14U, dataOff - tableOff);
    putLe32(darc, tableOff + 0U, 0x01000000U);
    putLe32(darc, tableOff + 8U, 2U);
    putLe32(darc, tableOff + 12U, 2U);
    putLe32(darc, tableOff + 16U, dataOff);
    putLe32(darc, tableOff + 20U, static_cast<uint32_t>(clyt.size()));
    for (size_t i = 0U; i < fname.size(); ++i) {
        darc[namesOff + 2U + i * 2U] = static_cast<uint8_t>(fname[i]);
    }
    std::memcpy(darc.data() + dataOff, clyt.data(), clyt.size());

    const auto patchRes = RewriteNsmb2FileSelectArcLivesDigits(darc);
    Require(patchRes.Rewritten && patchRes.PatchedPanes == 9U,
            "RewriteNsmb2FileSelectArcLivesDigits must patch all 5 T_MarioNumber panes plus 4 header contrast panes");
    const size_t worldOff = dataOff + worldRel;
    const size_t lives0Off = dataOff + lives0Rel;
    const size_t headerBgOff = dataOff + headerBgRel;
    const size_t msgShadowOff = dataOff + msgShadowRel;
    const size_t msg0Off = dataOff + msg0Rel;
    const size_t msg1Off = dataOff + msg1Rel;
    const float livesTx = getLeF32(darc, lives0Off + 0x24U);
    const float livesTy = getLeF32(darc, lives0Off + 0x28U);
    const float livesSx = getLeF32(darc, lives0Off + 0x3CU);
    const float livesSy = getLeF32(darc, lives0Off + 0x40U);
    const float livesScreenLeft = 160.0F + livesTx - 0.5F * 94.0F * livesSx;
    const float livesScreenRight = 160.0F + livesTx + 0.5F * 94.0F * livesSx;
    Require(std::fabs(getLeF32(darc, worldOff + 0x3CU) - 1.0F) < 0.01F &&
                std::fabs(livesTx - 113.5F) < 0.01F &&
                std::fabs(livesTy - (-2.5F)) < 0.01F &&
                std::fabs(livesSx - 0.56F) < 0.01F &&
                std::fabs(livesSy - 0.60F) < 0.01F &&
                livesScreenLeft > 246.78F && livesScreenRight < 304.5F,
            "FileSelect lives digits must scale to (0.56,0.60) at (113.5,-2.5) strictly inside file slot bounds (246.78..304.5)");
    Require(darc[headerBgOff + 0x4CU] == 62U && darc[headerBgOff + 0x4DU] == 70U &&
                darc[headerBgOff + 0x4EU] == 80U && darc[headerBgOff + 0x50U] == 62U &&
                darc[headerBgOff + 0x54U] == 13U && darc[msgShadowOff + 0x0AU] == 208U &&
                darc[msg0Off + 0x60U] == 242U && darc[msg1Off + 0x60U] == 242U,
            "FileSelect header polish must deepen P_BasePattern_01 top slate, brighten T_Message_00/01, and boost T_MessageS_00 shadow alpha");
    const auto secondRes = RewriteNsmb2FileSelectArcLivesDigits(darc);
    Require(!secondRes.Rewritten && secondRes.PatchedPanes == 0U,
            "RewriteNsmb2FileSelectArcLivesDigits must be idempotent on already-patched archives");

    // 2. OpeningDemo BGM SoundArchiveMgr resolution + dual-handle fade-out (EUR 0x1390C0).
    struct SimpleGuestMem {
        std::unordered_map<uint32_t, uint8_t> Bytes;
        void PutU8(uint32_t a, uint8_t v) { Bytes[a] = v; }
        void PutU32(uint32_t a, uint32_t v) {
            for (uint32_t i = 0U; i < 4U; ++i) {
                Bytes[a + i] = static_cast<uint8_t>((v >> (i * 8U)) & 0xFFU);
            }
        }
        bool Read8(uint32_t a, uint8_t* out) const noexcept {
            const auto it = Bytes.find(a);
            if (it == Bytes.end()) return false;
            if (out) *out = it->second;
            return true;
        }
        bool Read32(uint32_t a, uint32_t* out) const noexcept {
            uint32_t v = 0U;
            for (uint32_t i = 0U; i < 4U; ++i) {
                const auto it = Bytes.find(a + i);
                if (it == Bytes.end()) return false;
                v |= static_cast<uint32_t>(it->second) << (i * 8U);
            }
            if (out) *out = v;
            return true;
        }
        bool Write8(uint32_t a, uint8_t v) const noexcept {
            const_cast<SimpleGuestMem*>(this)->Bytes[a] = v;
            return true;
        }
        bool Write32(uint32_t a, uint32_t v) const noexcept {
            const_cast<SimpleGuestMem*>(this)->PutU32(a, v);
            return true;
        }
    };

    const auto& eurBuild = kNsmb2KnownBuilds[0];
    SimpleGuestMem bgmMem;
    const uint32_t sigPc = Nsmb2UiOffsets::kOpeningBgmSigFastPc;
    const uint32_t soundMgrPtrAddr = eurBuild.Segments.DataAddress + 0x80B0U;
    constexpr uint32_t kSoundMgrObj = 0x14200000U;
    constexpr uint32_t kAudioWrapper = 0x14201000U;
    constexpr uint32_t kPlayersArray = 0x14202000U;
    constexpr uint32_t kBasicSoundActive = 0x14210000U;    // handle0: actively playing BGM
    constexpr uint32_t kBasicSoundPrepared = 0x14220000U;  // handle1: pre-prepared unstarted BGM
    constexpr uint32_t kBasicSoundSeDemo = 0x14230000U;    // PLAYER_SE_DEMO (index 4) cutscene voice/SFX
    constexpr uint32_t kBasicSoundSeSystem = 0x14240000U;  // PLAYER_SE_SYSTEM (index 5) must stay untouched!
    constexpr uint32_t kBasicSoundSePlayer = 0x14250000U;  // PLAYER_SE_PLAYER (index 6)
    bgmMem.PutU32(sigPc + 0x00U, Nsmb2UiOffsets::kOpeningBgmSigWord0);
    bgmMem.PutU32(sigPc + 0x04U, Nsmb2UiOffsets::kOpeningBgmSigWord1);
    bgmMem.PutU32(sigPc + 0x08U, Nsmb2UiOffsets::kOpeningBgmSigWord2);
    bgmMem.PutU32(sigPc + Nsmb2UiOffsets::kOpeningBgmLiteralOff, soundMgrPtrAddr);
    bgmMem.PutU32(sigPc + Nsmb2UiOffsets::kOpeningBgmId0Off, Nsmb2UiOffsets::kOpeningBgmId0);
    bgmMem.PutU32(sigPc + Nsmb2UiOffsets::kOpeningBgmId1Off, Nsmb2UiOffsets::kOpeningBgmId1);
    bgmMem.PutU32(sigPc + Nsmb2UiOffsets::kOpeningBgmId2Off, Nsmb2UiOffsets::kOpeningBgmId2);
    bgmMem.PutU32(sigPc + Nsmb2UiOffsets::kOpeningBgmId3Off, Nsmb2UiOffsets::kOpeningBgmId3);
    bgmMem.PutU32(soundMgrPtrAddr, kSoundMgrObj);
    bgmMem.PutU32(kSoundMgrObj + Nsmb2UiOffsets::kSoundArchiveMgrPlayerWrapperOff, kAudioWrapper);
    bgmMem.PutU32(kSoundMgrObj + Nsmb2UiOffsets::kSoundArchiveMgrOpeningHandle0Off, kBasicSoundActive);
    bgmMem.PutU32(kSoundMgrObj + Nsmb2UiOffsets::kSoundArchiveMgrOpeningHandle1Off, kBasicSoundPrepared);
    bgmMem.PutU32(kAudioWrapper + Nsmb2UiOffsets::kSoundPlayerWrapperCountOff, 18U);
    bgmMem.PutU32(kAudioWrapper + Nsmb2UiOffsets::kSoundPlayerWrapperArrayOff, kPlayersArray);
    // Initialize empty intrusive sentinel heads for all 18 SoundPlayers
    for (uint32_t i = 0U; i < 18U; ++i) {
        const uint32_t head = kPlayersArray + i * Nsmb2UiOffsets::kSoundPlayerStride +
                              Nsmb2UiOffsets::kSoundPlayerListHeadOff;
        bgmMem.PutU32(head, head);
    }
    auto linkSoundToPlayer = [&](uint32_t playerIdx, uint32_t basicSound) {
        const uint32_t head = kPlayersArray + playerIdx * Nsmb2UiOffsets::kSoundPlayerStride +
                              Nsmb2UiOffsets::kSoundPlayerListHeadOff;
        const uint32_t node = basicSound + Nsmb2UiOffsets::kBasicSoundPlayerLinkOff;
        bgmMem.PutU32(head, node);
        bgmMem.PutU32(node, head);
    };
    auto initPlayingSound = [&](uint32_t basicSound) {
        bgmMem.PutU32(basicSound + Nsmb2UiOffsets::kBasicSoundFadeOriginOff, 0x3F800000U); // 1.0f
        bgmMem.PutU32(basicSound + Nsmb2UiOffsets::kBasicSoundFadeTargetOff, 0x3F800000U); // 1.0f
        bgmMem.PutU32(basicSound + Nsmb2UiOffsets::kBasicSoundFadeFramesOff, 0U);
        bgmMem.PutU32(basicSound + Nsmb2UiOffsets::kBasicSoundFadeCounterOff, 0U);
        bgmMem.PutU8(basicSound + Nsmb2UiOffsets::kBasicSoundStartFlagOff, 1U);
        bgmMem.PutU8(basicSound + Nsmb2UiOffsets::kBasicSoundStartedFlagOff, 1U);
        bgmMem.PutU8(basicSound + Nsmb2UiOffsets::kBasicSoundAutoStopFlagOff, 0U);
        bgmMem.PutU8(basicSound + Nsmb2UiOffsets::kBasicSoundFadeOutFlagOff, 0U);
        bgmMem.PutU8(basicSound + Nsmb2UiOffsets::kBasicSoundPauseStateOff, 0U);
        bgmMem.PutU32(basicSound + Nsmb2UiOffsets::kBasicSoundUpdateCounterOff, 120U);
    };
    // Handle 0: actively playing BGM (mStartedFlag=1, mUpdateCounter=120)
    initPlayingSound(kBasicSoundActive);
    // Handle 1: pre-prepared UNSTARTED next cutscene track (mStartedFlag=0, mStartFlag=0)
    bgmMem.PutU32(kBasicSoundPrepared + Nsmb2UiOffsets::kBasicSoundFadeOriginOff, 0x3F800000U);
    bgmMem.PutU32(kBasicSoundPrepared + Nsmb2UiOffsets::kBasicSoundFadeTargetOff, 0x3F800000U);
    bgmMem.PutU8(kBasicSoundPrepared + Nsmb2UiOffsets::kBasicSoundStartFlagOff, 0U);
    bgmMem.PutU8(kBasicSoundPrepared + Nsmb2UiOffsets::kBasicSoundStartedFlagOff, 0U);
    bgmMem.PutU8(kBasicSoundPrepared + Nsmb2UiOffsets::kBasicSoundAutoStopFlagOff, 0U);
    bgmMem.PutU8(kBasicSoundPrepared + Nsmb2UiOffsets::kBasicSoundFadeOutFlagOff, 0U);
    bgmMem.PutU8(kBasicSoundPrepared + Nsmb2UiOffsets::kBasicSoundPauseStateOff, 0U);
    bgmMem.PutU32(kBasicSoundPrepared + Nsmb2UiOffsets::kBasicSoundAutoStopCounterOff, 99U);
    // Cutscene SFX on PLAYER_SE_DEMO (4), PLAYER_SE_PLAYER (6), plus PLAYER_SE_SYSTEM (5)
    initPlayingSound(kBasicSoundSeDemo);
    initPlayingSound(kBasicSoundSePlayer);
    initPlayingSound(kBasicSoundSeSystem);
    linkSoundToPlayer(Nsmb2UiOffsets::kSoundPlayerIdxSeDemo, kBasicSoundSeDemo);
    linkSoundToPlayer(Nsmb2UiOffsets::kSoundPlayerIdxSePlayer, kBasicSoundSePlayer);
    linkSoundToPlayer(5U, kBasicSoundSeSystem);

    const uint32_t resolvedPtr = TryResolveOpeningBgmSoundMgrPtr(bgmMem, eurBuild);
    Require(resolvedPtr == soundMgrPtrAddr,
            "TryResolveOpeningBgmSoundMgrPtr must resolve SoundArchiveMgr::sInstance from ARM32 signature");
    Require(TryFadeOutNsmb2OpeningDemoBgm(bgmMem, resolvedPtr, 16U),
            "TryFadeOutNsmb2OpeningDemoBgm must fade active BGM/SFX and auto-stop pre-prepared streams");

    // 1. Active BGM must fade 1.0f -> 0.0f over 16 frames with mFadeOutFlag = 1!
    uint32_t orig0 = 0U, tgt0 = 1U, frames0 = 0U, ctr0 = 1U;
    uint8_t fadeOut0 = 0U, autoStop0 = 1U;
    Require(bgmMem.Read32(kBasicSoundActive + Nsmb2UiOffsets::kBasicSoundFadeOriginOff, &orig0) &&
                orig0 == 0x3F800000U &&
                bgmMem.Read32(kBasicSoundActive + Nsmb2UiOffsets::kBasicSoundFadeTargetOff, &tgt0) &&
                tgt0 == 0x00000000U &&
                bgmMem.Read32(kBasicSoundActive + Nsmb2UiOffsets::kBasicSoundFadeFramesOff, &frames0) &&
                frames0 == 16U &&
                bgmMem.Read32(kBasicSoundActive + Nsmb2UiOffsets::kBasicSoundFadeCounterOff, &ctr0) &&
                ctr0 == 0U &&
                bgmMem.Read8(kBasicSoundActive + Nsmb2UiOffsets::kBasicSoundFadeOutFlagOff, &fadeOut0) &&
                fadeOut0 == 1U &&
                bgmMem.Read8(kBasicSoundActive + Nsmb2UiOffsets::kBasicSoundAutoStopFlagOff, &autoStop0) &&
                autoStop0 == 0U,
            "Actively playing OpeningDemo BGM must fade 1.0->0.0 over 16 frames and set mFadeOutFlag=1");

    // 2. Pre-prepared UNSTARTED next track must NEVER set mStartFlag=1; must arm AutoStop Shutdown!
    uint8_t startPrep = 1U, autoStopPrep = 0U;
    uint32_t autoCtrPrep = 99U;
    Require(bgmMem.Read8(kBasicSoundPrepared + Nsmb2UiOffsets::kBasicSoundStartFlagOff, &startPrep) &&
                startPrep == 0U &&
                bgmMem.Read8(kBasicSoundPrepared + Nsmb2UiOffsets::kBasicSoundAutoStopFlagOff, &autoStopPrep) &&
                autoStopPrep == 1U &&
                bgmMem.Read32(kBasicSoundPrepared + Nsmb2UiOffsets::kBasicSoundAutoStopCounterOff, &autoCtrPrep) &&
                autoCtrPrep == 0U,
            "Pre-prepared unstarted OpeningDemo BGM must arm mAutoStopFlag=1/counter=0 without starting playback");

    // 3. Idempotency: advancing fade counter to 6 and re-calling must NOT restart the fade!
    bgmMem.PutU32(kBasicSoundActive + Nsmb2UiOffsets::kBasicSoundFadeCounterOff, 6U);
    Require(TryFadeOutNsmb2OpeningDemoBgm(bgmMem, resolvedPtr, 16U),
            "Repeated OpeningDemo audio fade call must remain idempotent");
    bgmMem.Read32(kBasicSoundActive + Nsmb2UiOffsets::kBasicSoundFadeCounterOff, &ctr0);
    Require(ctr0 == 6U, "Idempotent fade-out must not reset an already-running fade counter");

    // 4. Cutscene SFX on PLAYER_SE_DEMO (4) & PLAYER_SE_PLAYER (6) must fade; PLAYER_SE_SYSTEM (5) untouched!
    uint8_t fadeDemo = 0U, fadePlayer = 0U, fadeSystem = 1U;
    Require(bgmMem.Read8(kBasicSoundSeDemo + Nsmb2UiOffsets::kBasicSoundFadeOutFlagOff, &fadeDemo) &&
                fadeDemo == 1U &&
                bgmMem.Read8(kBasicSoundSePlayer + Nsmb2UiOffsets::kBasicSoundFadeOutFlagOff, &fadePlayer) &&
                fadePlayer == 1U &&
                bgmMem.Read8(kBasicSoundSeSystem + Nsmb2UiOffsets::kBasicSoundFadeOutFlagOff, &fadeSystem) &&
                fadeSystem == 0U,
            "OpeningDemo skip must fade PLAYER_SE_DEMO & PLAYER_SE_PLAYER while leaving PLAYER_SE_SYSTEM untouched");

    // 5. Title Attract skip must fade PLAYER_SE_DEMO (4) ONLY while leaving PLAYER_BGM_MAIN (0) untouched!
    initPlayingSound(kBasicSoundActive);
    initPlayingSound(kBasicSoundSeDemo);
    linkSoundToPlayer(Nsmb2UiOffsets::kSoundPlayerIdxBgmMain, kBasicSoundActive);
    Require(TryFadeOutNsmb2TitleAttractSfx(bgmMem, resolvedPtr, 16U),
            "TryFadeOutNsmb2TitleAttractSfx must fade PLAYER_SE_DEMO");
    uint8_t fadeBgm = 1U;
    Require(bgmMem.Read8(kBasicSoundSeDemo + Nsmb2UiOffsets::kBasicSoundFadeOutFlagOff, &fadeDemo) &&
                fadeDemo == 1U &&
                bgmMem.Read8(kBasicSoundActive + Nsmb2UiOffsets::kBasicSoundFadeOutFlagOff, &fadeBgm) &&
                fadeBgm == 0U,
            "Title Attract skip must fade PLAYER_SE_DEMO while keeping Title BGM playing");
}

void TestWave15DExtraFragmentStatesSeeding() {
    // 1. Validate banner, pure 7-bit ASCII, register tokens, priority weight,
    //    and exact 6-entry count (5 captured NSMB2 UI states + 1 real-Switch
    //    color_format=3 world fragment state).
    size_t stateLines = 0U;
    bool sawBanner = false;
    bool sawUi00 = false;
    bool sawUi04 = false;
    bool sawWorld05 = false;
    for (const char ch : kNsmb2ExtraFragmentStatesText) {
        Require(static_cast<unsigned char>(ch) < 0x80U,
                "kNsmb2ExtraFragmentStatesText must be pure 7-bit ASCII");
    }
    std::string_view rem = kNsmb2ExtraFragmentStatesText;
    while (!rem.empty()) {
        const size_t nl = rem.find('\n');
        const std::string_view line = (nl == std::string_view::npos) ? rem : rem.substr(0U, nl);
        rem = (nl == std::string_view::npos) ? std::string_view{} : rem.substr(nl + 1U);
        if (line.empty()) {
            continue;
        }
        if (line.front() == '#') {
            if (line == kNsmb2ExtraFragmentStatesBanner) {
                sawBanner = true;
            }
            continue;
        }
        ++stateLines;
        if (line.rfind("nsmb2_ui_00 ", 0U) == 0U) sawUi00 = true;
        if (line.rfind("nsmb2_ui_04 ", 0U) == 0U) sawUi04 = true;
        if (line.rfind("nsmb2_world_05 ", 0U) == 0U) {
            sawWorld05 = true;
            Require(line.find(" 080=3 ") != std::string_view::npos &&
                        line.find(" 0e0=400 ") != std::string_view::npos &&
                        line.find(" 104=10 ") != std::string_view::npos &&
                        line.find(" 0fc=1 ") != std::string_view::npos &&
                        line.find(" color_format=3 ") != std::string_view::npos,
                    "nsmb2_world_05 must carry verified real-Switch color_format=3 PICA registers");
        } else {
            Require(line.find(" 080=11003 ") != std::string_view::npos,
                    "UI extra fragment states must carry 080=11003");
        }
        Require(line.find(" 080=") != std::string_view::npos &&
                    line.find(" 0f0=") != std::string_view::npos &&
                    line.find(" 0f8=") != std::string_view::npos &&
                    line.find(" weight=50000") != std::string_view::npos,
                "every seeded NSMB2 fragment state line must include 080, 0f0, 0f8, and priority weight");
        // Verify every token after the label is a well-formed key=value pair.
        size_t pos = line.find(' ');
        Require(pos != std::string_view::npos, "state line must have label followed by tokens");
        while (pos < line.size()) {
            while (pos < line.size() && line[pos] == ' ') ++pos;
            if (pos >= line.size()) break;
            const size_t end = line.find(' ', pos);
            const std::string_view tok =
                (end == std::string_view::npos) ? line.substr(pos) : line.substr(pos, end - pos);
            const size_t eq = tok.find('=');
            Require(eq != std::string_view::npos && eq > 0U && eq + 1U < tok.size(),
                    "every token after state name must be key=value");
            pos = (end == std::string_view::npos) ? line.size() : end;
        }
    }
    Require(kNsmb2ExtraFragmentStatesBanner == "# nsmb2-extra-fragment-states v2" &&
                sawBanner && stateLines == 6U && sawUi00 && sawUi04 && sawWorld05,
            "kNsmb2ExtraFragmentStatesText must carry v2 banner and all 6 captured NSMB2 fragment states");

    // 2. Nsmb2SeedExtraFragmentStatesInDir edge cases, creation, idempotency,
    //    managed-version upgrade, and custom user-edit preservation.
    Require(!Nsmb2SeedExtraFragmentStatesInDir(nullptr) &&
                !Nsmb2SeedExtraFragmentStatesInDir(""),
            "null or empty NSMB2 shadercache dir must be rejected safely");

    const std::filesystem::path tmpDir =
        std::filesystem::temp_directory_path() / "nsmb2_extra_frag_seed_test";
    std::error_code ec;
    std::filesystem::remove_all(tmpDir, ec);
    const std::filesystem::path seedFile = tmpDir / "extra_fragment_states.txt";
    Require(Nsmb2SeedExtraFragmentStatesInDir(tmpDir.c_str()),
            "seeding into missing NSMB2 shadercache dir must create dir and write extra_fragment_states.txt");
    Require(std::filesystem::exists(seedFile, ec) && !ec,
            "NSMB2 extra_fragment_states.txt must exist after first seed");
    {
        std::ifstream in(seedFile, std::ios::binary);
        const std::string got((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        Require(got == kNsmb2ExtraFragmentStatesText,
                "seeded NSMB2 file contents must match kNsmb2ExtraFragmentStatesText byte-for-byte");
    }
    Require(!Nsmb2SeedExtraFragmentStatesInDir(tmpDir.c_str()),
            "second seed call on up-to-date managed NSMB2 file must be an idempotent no-op");
    {
        std::ofstream oldManaged(seedFile, std::ios::binary | std::ios::trunc);
        oldManaged << "# nsmb2-extra-fragment-states v1\nnsmb2_ui_00 080=11003 0f0=0 0f8=0 weight=50000\n";
    }
    Require(Nsmb2SeedExtraFragmentStatesInDir(tmpDir.c_str()),
            "older managed v1 NSMB2 banner must upgrade cleanly to current v2 seed list");
    {
        std::ifstream in(seedFile, std::ios::binary);
        const std::string got((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        Require(got == kNsmb2ExtraFragmentStatesText,
                "upgraded managed NSMB2 file must match current v2 seed list byte-for-byte");
    }
    // Truncated managed v2 file (valid v2 banner, cut short) must auto-repair atomically with no leftover .tmp!
    {
        std::ofstream truncated(seedFile, std::ios::binary | std::ios::trunc);
        truncated << kNsmb2ExtraFragmentStatesBanner << "\nnsmb2_ui_00 080=11003\n";
    }
    Require(Nsmb2SeedExtraFragmentStatesInDir(tmpDir.c_str()),
            "truncated managed v2 NSMB2 extra_fragment_states.txt must auto-repair");
    {
        std::ifstream in(seedFile, std::ios::binary);
        const std::string got((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::filesystem::path tmpFile = seedFile;
        tmpFile += ".tmp";
        Require(got == kNsmb2ExtraFragmentStatesText && !std::filesystem::exists(tmpFile, ec),
                "auto-repaired NSMB2 seed file must match byte-for-byte with zero stray .tmp file");
    }
    {
        std::ofstream customUser(seedFile, std::ios::binary | std::ios::trunc);
        customUser << "# user custom seed\nmy_custom 080=1 0c0=0\n";
    }
    Require(!Nsmb2SeedExtraFragmentStatesInDir(tmpDir.c_str()),
            "user-authored NSMB2 extra_fragment_states.txt without managed banner must be preserved");
    {
        std::ifstream in(seedFile, std::ios::binary);
        const std::string got((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        Require(got.find("my_custom 080=1 0c0=0") != std::string::npos,
                "preserved user NSMB2 extra_fragment_states.txt must remain intact");
    }
    std::filesystem::remove_all(tmpDir, ec);
}

void TestCoinRushLayoutPatcher() {
    using namespace StarboardTitle;

    const auto putLe32 = [](std::vector<uint8_t>& b, size_t off, uint32_t v) {
        b[off + 0U] = static_cast<uint8_t>(v & 0xFFU);
        b[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
        b[off + 2U] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
        b[off + 3U] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
    };
    const auto putLeF32 = [&](std::vector<uint8_t>& b, size_t off, float f) {
        putLe32(b, off, std::bit_cast<uint32_t>(f));
    };
    const auto getLeF32 = [](const std::vector<uint8_t>& b, size_t off) -> float {
        const uint32_t v = static_cast<uint32_t>(b[off]) |
                           (static_cast<uint32_t>(b[off + 1U]) << 8U) |
                           (static_cast<uint32_t>(b[off + 2U]) << 16U) |
                           (static_cast<uint32_t>(b[off + 3U]) << 24U);
        return std::bit_cast<float>(v);
    };

    struct PanSpec {
        std::string_view Name;
        float Tx;
        float Ty;
        float Sx;
        float Sy;
    };
    const auto makeClyt = [&](std::initializer_list<PanSpec> panes,
                              std::vector<size_t>& outRelOffsets) {
        std::vector<uint8_t> clyt(0x14U, 0U);
        std::memcpy(clyt.data(), "CLYT", 4U);
        clyt[4] = 0xFFU;
        clyt[5] = 0xFEU;
        clyt[6] = 0x14U;
        outRelOffsets.clear();
        for (const auto& p : panes) {
            const size_t base = clyt.size();
            outRelOffsets.push_back(base);
            clyt.resize(base + 0x4CU, 0U);
            std::memcpy(clyt.data() + base, "pan1", 4U);
            putLe32(clyt, base + 4U, 0x4CU);
            std::memcpy(clyt.data() + base + 0x0CU, p.Name.data(),
                        std::min<size_t>(p.Name.size(), 16U));
            putLeF32(clyt, base + 0x24U, p.Tx);
            putLeF32(clyt, base + 0x28U, p.Ty);
            putLeF32(clyt, base + 0x3CU, p.Sx);
            putLeF32(clyt, base + 0x40U, p.Sy);
        }
        putLe32(clyt, 0x0CU, static_cast<uint32_t>(clyt.size()));
        return clyt;
    };

    struct DarcInputFile {
        std::string_view Name;
        std::vector<uint8_t> Bytes;
    };
    const auto buildDarc = [&](const std::vector<DarcInputFile>& files,
                               std::vector<size_t>& outFileOffsets) {
        // Entry 0: root dir (""), Entries 1..N: files.
        const size_t entryCount = 1U + files.size();
        std::vector<uint8_t> strTable;
        std::vector<uint32_t> nameOffsets;
        const auto addStr = [&](std::string_view s) {
            nameOffsets.push_back(static_cast<uint32_t>(strTable.size()));
            for (char ch : s) {
                strTable.push_back(static_cast<uint8_t>(ch));
                strTable.push_back(0U);
            }
            strTable.push_back(0U);
            strTable.push_back(0U);
        };
        addStr("");
        for (const auto& f : files) {
            addStr(f.Name);
        }
        const size_t tableOff = 0x1CU;
        const size_t tableLen = entryCount * 12U + strTable.size();
        const size_t dataBase = (tableOff + tableLen + 0x1FU) & ~size_t{0x1FU};
        std::vector<uint8_t> darc(dataBase, 0U);
        std::memcpy(darc.data(), "darc", 4U);
        darc[4] = 0xFFU;
        darc[5] = 0xFEU;
        putLe32(darc, 0x10U, static_cast<uint32_t>(tableOff));
        putLe32(darc, 0x14U, static_cast<uint32_t>(tableLen));
        // Root dir entry
        putLe32(darc, tableOff + 0U, 0x01000000U | nameOffsets[0]);
        putLe32(darc, tableOff + 4U, 0U);
        putLe32(darc, tableOff + 8U, static_cast<uint32_t>(entryCount));
        outFileOffsets.clear();
        for (size_t i = 0U; i < files.size(); ++i) {
            const size_t fileOff = darc.size();
            outFileOffsets.push_back(fileOff);
            darc.insert(darc.end(), files[i].Bytes.begin(), files[i].Bytes.end());
            const size_t ent = tableOff + (i + 1U) * 12U;
            putLe32(darc, ent + 0U, nameOffsets[i + 1U]);
            putLe32(darc, ent + 4U, static_cast<uint32_t>(fileOff));
            putLe32(darc, ent + 8U, static_cast<uint32_t>(files[i].Bytes.size()));
        }
        std::memcpy(darc.data() + tableOff + entryCount * 12U, strTable.data(), strTable.size());
        putLe32(darc, 0x08U, static_cast<uint32_t>(darc.size()));
        return darc;
    };

    // 1. SurechigaiTop.arc (SrechigaiTop_00.bclyt)
    std::vector<size_t> sureRel, sureOff;
    auto sureClyt = makeClyt({
        {"N_Caption_00", 0.0F, 104.0F, 1.0F, 1.0F},
        {"N_MyInfo_00", 0.0F, 25.0F, 1.0F, 1.0F},
        {"N_Msg_00", 0.0F, -59.0F, 1.0F, 1.0F},
    }, sureRel);
    auto sureDarc = buildDarc({{"SrechigaiTop_00.bclyt", sureClyt}}, sureOff);
    const auto sureRes = RewriteNsmb2CoinRushArc(kNsmb2SurechigaiTopArcPath, sureDarc);
    Require(sureRes.Rewritten && sureRes.PatchedPanes == 2U,
            "SurechigaiTop patcher must patch N_MyInfo_00 and N_Msg_00");
    Require(std::fabs(getLeF32(sureDarc, sureOff[0] + sureRel[0] + 0x24U) - 0.0F) < 1e-4F &&
                std::fabs(getLeF32(sureDarc, sureOff[0] + sureRel[1] + 0x24U) - (-98.0F)) < 1e-4F &&
                std::fabs(getLeF32(sureDarc, sureOff[0] + sureRel[1] + 0x28U) - 26.0F) < 1e-4F &&
                std::fabs(getLeF32(sureDarc, sureOff[0] + sureRel[1] + 0x3CU) - 0.55F) < 1e-4F &&
                std::fabs(getLeF32(sureDarc, sureOff[0] + sureRel[2] + 0x24U) - (-98.0F)) < 1e-4F &&
                std::fabs(getLeF32(sureDarc, sureOff[0] + sureRel[2] + 0x28U) - (-44.0F)) < 1e-4F &&
                std::fabs(getLeF32(sureDarc, sureOff[0] + sureRel[2] + 0x3CU) - 0.60F) < 1e-4F,
            "SurechigaiTop patched coordinates must leave N_Caption_00 untouched and place N_MyInfo_00/N_Msg_00 cleanly in left column");
    const auto sureIdem = RewriteNsmb2CoinRushArc(kNsmb2SurechigaiTopArcPath, sureDarc);
    Require(!sureIdem.Rewritten && sureIdem.PatchedPanes == 0U,
            "SurechigaiTop patcher must be idempotent on already-patched DARC");

    // 2. PackSelectTop.arc (PackSelectTop_00.bclyt)
    std::vector<size_t> packRel, packOff;
    auto packClyt = makeClyt({{"N_Scroll_00", 0.0F, -52.0F, 1.0F, 1.0F}}, packRel);
    auto packDarc = buildDarc({{"PackSelectTop_00.bclyt", packClyt}}, packOff);
    const auto packRes = RewriteNsmb2CoinRushArc(kNsmb2PackSelectTopArcPath, packDarc);
    Require(packRes.Rewritten && packRes.PatchedPanes == 1U &&
                std::fabs(getLeF32(packDarc, packOff[0] + packRel[0] + 0x28U) - 2.5F) < 1e-4F &&
                std::fabs(getLeF32(packDarc, packOff[0] + packRel[0] + 0x3CU) - 0.63F) < 1e-4F,
            "PackSelectTop patcher must scale N_Scroll_00 to 0.63 at ty=+2.5 (clears 16:9 off-screen pack edge)");

    // 3. CoinRushMiiListTop.arc (3 .bclyt files; N_BtnIcon_00 patches TX/TY ONLY!)
    std::vector<size_t> miiRel, myRel, abtnRel, miiOff;
    auto miiClyt = makeClyt({
        {"N_Open_00", 0.0F, 0.0F, 1.0F, 1.0F},
        {"N_Hatena_01", 0.0F, 0.0F, 1.0F, 1.0F},
    }, miiRel);
    auto myClyt = makeClyt({{"N_Info_00", 0.0F, 24.0F, 1.0F, 1.0F}}, myRel);
    auto abtnClyt = makeClyt({{"N_BtnIcon_00", 0.0F, -103.0F, 1.0F, 1.0F}}, abtnRel);
    auto miiDarc = buildDarc({
        {"CoinRushMiiListMiiInfoTop_00.bclyt", miiClyt},
        {"CoinRushMiiListMyInfoTop_00.bclyt", myClyt},
        {"CoinRushABtnTop_00.bclyt", abtnClyt},
    }, miiOff);
    const auto miiRes = RewriteNsmb2CoinRushArc(kNsmb2CoinRushMiiListTopArcPath, miiDarc);
    Require(miiRes.Rewritten && miiRes.PatchedPanes == 4U &&
                std::fabs(getLeF32(miiDarc, miiOff[0] + miiRel[0] + 0x24U) - (-99.0F)) < 1e-4F &&
                std::fabs(getLeF32(miiDarc, miiOff[0] + miiRel[0] + 0x3CU) - 0.55F) < 1e-4F &&
                std::fabs(getLeF32(miiDarc, miiOff[0] + miiRel[1] + 0x24U) - (-99.0F)) < 1e-4F &&
                std::fabs(getLeF32(miiDarc, miiOff[0] + miiRel[1] + 0x3CU) - 0.60F) < 1e-4F &&
                std::fabs(getLeF32(miiDarc, miiOff[1] + myRel[0] + 0x24U) - (-99.0F)) < 1e-4F &&
                std::fabs(getLeF32(miiDarc, miiOff[1] + myRel[0] + 0x28U) - 24.0F) < 1e-4F &&
                std::fabs(getLeF32(miiDarc, miiOff[1] + myRel[0] + 0x3CU) - 0.55F) < 1e-4F &&
                std::fabs(getLeF32(miiDarc, miiOff[2] + abtnRel[0] + 0x24U) - (-18.0F)) < 1e-4F &&
                std::fabs(getLeF32(miiDarc, miiOff[2] + abtnRel[0] + 0x28U) - (-100.0F)) < 1e-4F &&
                std::fabs(getLeF32(miiDarc, miiOff[2] + abtnRel[0] + 0x3CU) - 1.0F) < 1e-4F &&
                std::fabs(getLeF32(miiDarc, miiOff[2] + abtnRel[0] + 0x40U) - 1.0F) < 1e-4F,
            "CoinRushMiiListTop patcher must patch all 4 panes, keep N_Info_00 TY=+24, and keep N_BtnIcon_00 SX/SY=1.0 for bclan safety");

    // 4. ShopTop.arc (ShopTop_00.bclyt) + ApplyNsmb2CoinRushLayoutOverrides on preloaded outFiles
    std::vector<size_t> shopRel, shopOff;
    auto shopClyt = makeClyt({{"N_Scroll_00", 0.0F, 4.0F, 1.0F, 1.0F}}, shopRel);
    auto shopDarc = buildDarc({{"ShopTop_00.bclyt", shopClyt}}, shopOff);
    std::vector<StarboardCtr::TitleVirtualRomFsFile> outFiles;
    StarboardCtr::TitleVirtualRomFsFile vf{};
    vf.Path = std::string(kNsmb2ShopTopArcPath);
    vf.VirtualSize = shopDarc.size();
    vf.StaticData = shopDarc;
    outFiles.push_back(std::move(vf));
    StarboardCtr::TitleRomFsReader emptyReader{};
    const uint32_t applied = ApplyNsmb2CoinRushLayoutOverrides(emptyReader, outFiles);
    Require(applied == 1U &&
                std::fabs(getLeF32(outFiles[0].StaticData, shopOff[0] + shopRel[0] + 0x28U) - 46.0F) < 1e-4F &&
                std::fabs(getLeF32(outFiles[0].StaticData, shopOff[0] + shopRel[0] + 0x3CU) - 0.48F) < 1e-4F,
            "ApplyNsmb2CoinRushLayoutOverrides must patch preloaded ShopTop.arc in-place");
}

void TestGameplayCheatsAllModesAndCoop() {
    using namespace StarboardTitle;
    using Off = nsmb2_cheats::Offsets;

    // 1. Verify all 11 i18n languages translate every new cheat key and option label cleanly.
    constexpr std::array<const char*, 11U> kLangs{{
        "de", "fr", "es", "it", "nl", "pt", "ru", "ja", "ko", "zh-Hans", "zh-Hant",
    }};
    constexpr std::array<const char*, 16U> kCheatStrings{{
        "Pause level timer",
        "Stop the course timer from counting down",
        "Hide level timer",
        "Hide the course timer and move the score to the top-right corner",
        "Select power-up",
        "Equip this power-up for Mario (and Luigi in co-op) during courses",
        "Small",
        "Super Mushroom",
        "Fire Flower",
        "Mini Mushroom",
        "Super Leaf",
        "Mega Mushroom",
        "Gold Flower",
        "Invincibility Leaf",
        "Super Star",
        "Gold Block",
    }};
    for (const char* lang : kLangs) {
        for (const char* en : kCheatStrings) {
            const char* tr = TranslateNsmb2UiText(en, lang);
            Require(tr != nullptr && tr[0] != '\0',
                    "Every new cheat label/description must exist in all 11 UI translation tables");
        }
    }

    // 2. Build a full mock guest RAM environment for EUR addresses (Pause Timer,
    //    Hide Timer, and 1P + 2P Co-op Select Power-Up GuestCallChain execution).
    struct MockCheatMem {
        std::unordered_map<uint32_t, uint8_t> Bytes;
        bool Read8(uint32_t addr, uint8_t* out) const noexcept {
            const auto it = Bytes.find(addr);
            if (it == Bytes.end()) return false;
            *out = it->second;
            return true;
        }
        bool Write8(uint32_t addr, uint8_t v) const noexcept {
            const_cast<MockCheatMem*>(this)->Bytes[addr] = v;
            return true;
        }
        bool Read16(uint32_t addr, uint16_t* out) const noexcept {
            uint8_t b0 = 0U, b1 = 0U;
            if (!Read8(addr, &b0) || !Read8(addr + 1U, &b1)) return false;
            *out = static_cast<uint16_t>(b0 | (static_cast<uint16_t>(b1) << 8U));
            return true;
        }
        bool Write16(uint32_t addr, uint16_t v) const noexcept {
            return Write8(addr, static_cast<uint8_t>(v & 0xFFU)) &&
                   Write8(addr + 1U, static_cast<uint8_t>(v >> 8U));
        }
        bool Read32(uint32_t addr, uint32_t* out) const noexcept {
            uint16_t lo = 0U, hi = 0U;
            if (!Read16(addr, &lo) || !Read16(addr + 2U, &hi)) return false;
            *out = static_cast<uint32_t>(lo) | (static_cast<uint32_t>(hi) << 16U);
            return true;
        }
        bool Write32(uint32_t addr, uint32_t v) const noexcept {
            return Write16(addr, static_cast<uint16_t>(v & 0xFFFFU)) &&
                   Write16(addr + 2U, static_cast<uint16_t>(v >> 16U));
        }
        bool WriteHostBytes(uint32_t addr, std::span<const uint8_t> data) const noexcept {
            for (size_t i = 0U; i < data.size(); ++i) {
                (void)Write8(addr + static_cast<uint32_t>(i), data[i]);
            }
            return true;
        }
    };

    const auto* eurBuild = &kNsmb2KnownBuilds[0];
    const auto* eurAddrs = nsmb2_cheats::FindCheatAddresses(Nsmb2BuildRegion::Europe);
    Require(eurAddrs != nullptr && eurAddrs->Valid, "EUR cheat table must be valid");

    constexpr uint32_t kStageTimerObj  = 0x14010000U;
    constexpr uint32_t kTopHudObj      = 0x14011000U;
    constexpr uint32_t kTimerPaneObj   = 0x14011800U;
    constexpr uint32_t kScCourseObj    = 0x14012000U;
    constexpr uint32_t kPlayerMgrObj   = 0x14013000U;
    constexpr uint32_t kGameInfoObj    = 0x14014000U;
    constexpr uint32_t kAreaTaskObj    = 0x14015000U;
    constexpr uint32_t kNetGameMgrObj  = 0x14016000U;
    constexpr uint32_t kWipeTopObj     = 0x14017000U;
    constexpr uint32_t kWipeBottomObj  = 0x14017100U;
    constexpr uint32_t kP1Obj          = 0x14020000U;
    constexpr uint32_t kP2Obj          = 0x14030000U;
    constexpr uint32_t kPlayerVtable   = 0x005A9B48U;
    constexpr uint32_t kP1ModelMgr     = 0x14040000U;
    constexpr uint32_t kP2ModelMgr     = 0x14041000U;
    constexpr uint32_t kModelMgrVtable = 0x005A8000U;
    constexpr uint32_t kStartStarPc    = 0x0027C064U;
    constexpr uint32_t kStopStarPc     = 0x0027C1ACU;
    constexpr uint32_t kStopMegaBlink  = 0x00280100U;

    MockCheatMem mem;
    auto initGuest = [&]() {
        mem.Bytes.clear();
        mem.Write16(eurAddrs->SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                    static_cast<uint16_t>(Nsmb2SceneId::Course));
        mem.Write32(eurAddrs->StageTimerInstance, kStageTimerObj);
        mem.Write32(kStageTimerObj + Off::kStageTimerStopFlags, 0U);
        mem.Write8(kStageTimerObj + Off::kStageTimerEnabled, 1U);
        mem.Write32(kStageTimerObj + Off::kStageTimerRemainingTicks, (399U << 12U) + 3900U); // displays 400
        mem.Write8(kStageTimerObj + Off::kStageTimerHurryUp, 0U);

        mem.Write32(eurAddrs->PlaySceneTop1PInstance, kTopHudObj);
        mem.Write32(kTopHudObj + Off::kPlaySceneTopTimerPane, kTimerPaneObj);
        mem.Write32(kTopHudObj + Off::kPlaySceneTopMode, 0U);
        mem.Write8(kTimerPaneObj + Off::kLytPaneFlagsOff, 0x01U);

        mem.Write32(eurAddrs->ScCourseInstance, kScCourseObj);
        mem.Write8(kScCourseObj + Off::kScCourseGameMode, 0U);
        mem.Write8(kScCourseObj + Off::kScCourseTimeBonusActive, 0U);

        mem.Write32(eurAddrs->GameInfoInstance, kGameInfoObj);
        mem.Write8(kGameInfoObj + Off::kGameInfoPowerupP1, 0U);
        mem.Write8(kGameInfoObj + Off::kGameInfoPowerupP2, 0U);

        mem.Write32(eurAddrs->AreaTaskInstance, kAreaTaskObj);
        mem.Write8(kAreaTaskObj + Off::kAreaTaskToadHouseFlag, 0U);

        mem.Write32(eurAddrs->NetGameMgrInstance, kNetGameMgrObj);
        mem.Write32(kNetGameMgrObj + Off::kNetMgrState, Off::kNetStateCoop);

        mem.Write32(eurAddrs->WipeMgrTopInstance, kWipeTopObj);

        mem.Write32(eurAddrs->PlayerMgrInstance, kPlayerMgrObj);
        mem.Write32(kPlayerMgrObj + Off::kPlayerMgrPlayers + 0U, kP1Obj);
        mem.Write32(kPlayerMgrObj + Off::kPlayerMgrPlayers + 4U, kP2Obj);

        mem.Write32(kPlayerVtable + Off::kPlayerVtableStartStarman, kStartStarPc);
        mem.Write32(kPlayerVtable + Off::kPlayerVtableStopStarman, kStopStarPc);
        mem.Write32(kModelMgrVtable + Off::kModelMgrVtableStopMega, kStopMegaBlink);

        for (const auto& [pObj, mmObj] : std::array<std::pair<uint32_t, uint32_t>, 2U>{
                 {{kP1Obj, kP1ModelMgr}, {kP2Obj, kP2ModelMgr}}}) {
            mem.Write32(pObj, kPlayerVtable);
            mem.Write32(pObj + Off::kPlayerFlags0, 0U);
            mem.Write32(pObj + Off::kPlayerFlags2, 0U);
            mem.Write32(pObj + Off::kPlayerFlags5, 0U);
            mem.Write8(pObj + Off::kPlayerPowerup, 1U);     // Super
            mem.Write8(pObj + Off::kPlayerNextPowerup, 1U); // idle
            mem.Write32(pObj + Off::kPlayerStarTimer, 0U);
            mem.Write32(pObj + Off::kPlayerModelMgr, mmObj);
            mem.Write32(mmObj, kModelMgrVtable);
            mem.Write32(pObj + Off::kPlayerMegaTimer, 0U);
            mem.Write16(pObj + Off::kPlayerGoldBlockCoins, 0U);
        }
    };

    // 2a. Pause Level Timer: ceiling latch, decrement freeze, Coin Rush +100s bonus,
    //     pipe stopFlags hold, and Goal Pole time-bonus tally release.
    {
        initGuest();
        Nsmb2Cheats cheats;
        cheats.SetPauseTimerEnabled(true);
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;

        cheats.Update(mem, eurBuild, snap, true);
        uint32_t ticks = 0U;
        mem.Read32(kStageTimerObj + Off::kStageTimerRemainingTicks, &ticks);
        Require(ticks == (400U << 12U),
                "Pause Timer must latch on upper << 12 ceiling boundary (zero 1-frame flicker)");

        // Simulate guest decrement (-92 ticks/frame); cheat restores exact 400 << 12.
        mem.Write32(kStageTimerObj + Off::kStageTimerRemainingTicks, ticks - 92U);
        cheats.Update(mem, eurBuild, snap, true);
        mem.Read32(kStageTimerObj + Off::kStageTimerRemainingTicks, &ticks);
        Require(ticks == (400U << 12U), "Pause Timer must restore decremented ticks");

        // Coin Rush +100s checkpoint bonus raises ticks upward -> latch must follow!
        mem.Write32(kStageTimerObj + Off::kStageTimerRemainingTicks, (499U << 12U) + 100U);
        cheats.Update(mem, eurBuild, snap, true);
        mem.Read32(kStageTimerObj + Off::kStageTimerRemainingTicks, &ticks);
        Require(ticks == (500U << 12U),
                "Pause Timer must preserve Coin Rush +100s/+10s bonuses upward");

        // Temporary non-goal stopFlags (pipe warp = 0x01) must skip writing while keeping latch.
        mem.Write32(kStageTimerObj + Off::kStageTimerStopFlags, 0x01U);
        mem.Write32(kStageTimerObj + Off::kStageTimerRemainingTicks, (500U << 12U) - 92U);
        const uint64_t writesBeforePipe = cheats.GetStats().TimerFreezeWrites;
        cheats.Update(mem, eurBuild, snap, true);
        Require(cheats.GetStats().TimerFreezeWrites == writesBeforePipe,
                "Pause Timer must not write during temporary non-goal stopFlags");

        // Goal Pole / Castle Axe tally (ScCourse +0x180 == 1) must NOT freeze timer!
        mem.Write32(kStageTimerObj + Off::kStageTimerStopFlags, 0x04U);
        mem.Write8(kScCourseObj + Off::kScCourseTimeBonusActive, 1U);
        mem.Write32(kStageTimerObj + Off::kStageTimerRemainingTicks, 350U << 12U);
        cheats.Update(mem, eurBuild, snap, true);
        mem.Read32(kStageTimerObj + Off::kStageTimerRemainingTicks, &ticks);
        Require(ticks == (350U << 12U),
                "Pause Timer must release during Goal Pole time-bonus tally");
    }

    // 2b. Hide Level Timer: CourseScene::draw pre-hook (zero 1-frame flash) + restore + Toad House guard.
    {
        initGuest();
        Nsmb2Cheats cheats;
        cheats.SetHideTimerEnabled(true);
        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;
        cheats.Update(mem, eurBuild, snap, true);

        uint8_t flags = 0xFFU;
        mem.Read8(kTimerPaneObj + Off::kLytPaneFlagsOff, &flags);
        Require((flags & 0x01U) == 0U, "Hide Timer Update() must clear N_TimerAll_00 visible bit 0");

        // Reset bit 0 to simulate fresh sub-area load -> CourseScene::draw pre-hook hides before Frame 1!
        mem.Write8(kTimerPaneObj + Off::kLytPaneFlagsOff, 0x01U);
        cheats.OnCourseDrawPreHook(mem);
        mem.Read8(kTimerPaneObj + Off::kLytPaneFlagsOff, &flags);
        Require((flags & 0x01U) == 0U,
                "Hide Timer OnCourseDrawPreHook must clear N_TimerAll_00 before Frame 1 renders");

        // Toggling off in normal course restores visibility bit 0.
        cheats.SetHideTimerEnabled(false);
        cheats.Update(mem, eurBuild, snap, true);
        mem.Read8(kTimerPaneObj + Off::kLytPaneFlagsOff, &flags);
        Require((flags & 0x01U) == 1U, "Toggling Hide Timer off in normal course restores N_TimerAll_00");

        // Toad House guard: toggling off in Toad House (IsToadHouse or mode == 2) must keep timer hidden!
        cheats.SetHideTimerEnabled(true);
        cheats.Update(mem, eurBuild, snap, true);
        snap.IsToadHouse = true;
        cheats.SetHideTimerEnabled(false);
        cheats.Update(mem, eurBuild, snap, true);
        mem.Read8(kTimerPaneObj + Off::kLytPaneFlagsOff, &flags);
        Require((flags & 0x01U) == 0U, "Hide Timer restore must NOT unhide timer inside Toad Houses");

        // Cutscene guard: if game already hid N_TimerAll_00 (bit 0 == 0), toggling Hide Timer
        // ON -> OFF must NOT falsely force bit 0 back to 1!
        snap.IsToadHouse = false;
        mem.Write8(kTimerPaneObj + Off::kLytPaneFlagsOff, 0x02U);
        cheats.SetHideTimerEnabled(true);
        cheats.Update(mem, eurBuild, snap, true);
        Require(cheats.ShouldShiftScoreForHiddenTimer(),
                "ShouldShiftScoreForHiddenTimer must be true when enabled and PlaySceneTop1P resolved");
        cheats.SetHideTimerEnabled(false);
        cheats.Update(mem, eurBuild, snap, true);
        mem.Read8(kTimerPaneObj + Off::kLytPaneFlagsOff, &flags);
        Require((flags & 0x01U) == 0U,
                "Hide Timer restore must NOT unhide timer pane that was already hidden by a cutscene");

        // Unresolved ROM guard: ShouldShiftScoreForHiddenTimer stays false when addresses are unresolved.
        Nsmb2Cheats unresolvedCheats;
        unresolvedCheats.SetHideTimerEnabled(true);
        Require(!unresolvedCheats.ShouldShiftScoreForHiddenTimer(),
                "ShouldShiftScoreForHiddenTimer must be false when PlaySceneTop1P has not resolved");
    }

    // Helper to execute a full GuestCallChain sequence triggered at WipeMgr::calc
    // and capture every invoked guest function + args while verifying AAPCS register restoration.
    struct RecordedCall {
        uint32_t Pc = 0U;
        uint32_t R0 = 0U;
        uint32_t R1 = 0U;
        uint32_t R2 = 0U;
    };
    auto runHookFrame = [&](Nsmb2Cheats& cheats, uint32_t wipeThis, bool isPaused) {
        std::vector<RecordedCall> calls;
        std::array<uint32_t, 16U> regs{};
        regs[0] = wipeThis;
        regs[1] = 0x11111111U;
        regs[2] = 0x22222222U;
        regs[3] = 0x33333333U;
        regs[12] = 0x44444444U;
        regs[13] = 0x0FFF8000U;
        regs[14] = 0x00137999U;
        const uint32_t resumePc = eurAddrs->FallbackWipeCalcOrigPc;
        uint32_t pc = cheats.TryRunPowerupHook(regs.data(), mem, resumePc, isPaused);
        StarboardCtr::TitleCheatGuestState st{};
        st.r = regs.data();
        while (pc != resumePc) {
            calls.push_back({pc, regs[0], regs[1], regs[2]});
            Require(regs[14] == nsmb2_cheats::kCheatPowerupStepPc && (regs[13] & 7U) == 0U,
                    "Power-up GuestCallChain must keep 8-byte aligned SP and return via kCheatPowerupStepPc");
            regs[0] = 1U; // mock guest return value
            uint32_t nextPc = 0U;
            Require(cheats.ExecuteHook(nsmb2_cheats::kCheatPowerupStepPc, st, mem, &nextPc, isPaused),
                    "ExecuteHook must step power-up GuestCallChain cleanly");
            pc = nextPc;
        }
        Require(regs[0] == wipeThis && regs[1] == 0x11111111U && regs[2] == 0x22222222U &&
                    regs[3] == 0x33333333U && regs[12] == 0x44444444U &&
                    regs[13] == 0x0FFF8000U && regs[14] == 0x00137999U,
                "Power-up GuestCallChain must restore r0..r3, r12, sp, lr before resuming WipeMgr::calc");
        return calls;
    };

    // 2c. Select Power-Up: ALL 10 forms in 2P Co-op (Mario + Luigi), guards, mutual exclusion, cleanup!
    {
        initGuest();
        Nsmb2Cheats cheats;
        cheats.SetAddressesForTest(*eurAddrs);

        // Guard checks: WipeMgr::sBottom, paused, Goal Pole tally, dead, pipe, bubble, in-flight transform.
        cheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::GoldFlower));
        Require(runHookFrame(cheats, kWipeBottomObj, false).empty(),
                "Power-up hook must skip WipeMgr::sBottom (strictly once per frame on sTop)");
        Require(runHookFrame(cheats, kWipeTopObj, true).empty(),
                "Power-up hook must defer while Course is paused");
        mem.Write8(kScCourseObj + Off::kScCourseTimeBonusActive, 1U);
        Require(runHookFrame(cheats, kWipeTopObj, false).empty(),
                "Power-up hook must defer during Goal Pole time-bonus tally");
        mem.Write8(kScCourseObj + Off::kScCourseTimeBonusActive, 0U);

        // P2 in bubble -> only P1 receives Gold Flower; once P2 pops bubble, P2 receives Silver Luigi (6)!
        mem.Write32(kP2Obj + Off::kPlayerFlags2, Off::kPlayerFlag2Bubble);
        auto calls = runHookFrame(cheats, kWipeTopObj, false);
        Require(calls.size() == 1U && calls[0].Pc == eurAddrs->RequestPowerupChangePc &&
                    calls[0].R0 == kP1Obj && calls[0].R1 == 6U,
                "Bubbled P2 must be skipped while active P1 receives Gold Flower (6)");
        mem.Write8(kP1Obj + Off::kPlayerPowerup, 6U);
        mem.Write8(kP1Obj + Off::kPlayerNextPowerup, 6U);
        mem.Write32(kP2Obj + Off::kPlayerFlags2, 0U);
        calls = runHookFrame(cheats, kWipeTopObj, false);
        Require(calls.size() == 1U && calls[0].Pc == eurAddrs->RequestPowerupChangePc &&
                    calls[0].R0 == kP2Obj && calls[0].R1 == 6U,
                "Once P2 exits bubble, P2 must automatically receive Gold Flower (Silver Luigi, 6)");

        // Both P1 & P2 receive Invincibility Leaf (7 = White Raccoon Mario / White Fox Luigi) in 1 frame!
        cheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::InvincibilityLeaf));
        calls = runHookFrame(cheats, kWipeTopObj, false);
        Require(calls.size() == 2U &&
                    calls[0].Pc == eurAddrs->RequestPowerupChangePc && calls[0].R0 == kP1Obj && calls[0].R1 == 7U &&
                    calls[1].Pc == eurAddrs->RequestPowerupChangePc && calls[1].R0 == kP2Obj && calls[1].R1 == 7U,
                "Both P1 and P2 must receive Invincibility Leaf (7) cleanly in 2P Co-op");

        // Mega Mushroom (5): both P1 & P2 grow, timer refreshes < 240 -> 840, and exiting Mega
        // cleanly calls stopMegaBgm (once) + stopMegaBlink (both) + RequestPowerupChange(Fire=2)!
        cheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::MegaMushroom));
        calls = runHookFrame(cheats, kWipeTopObj, false);
        Require(calls.size() == 2U &&
                    calls[0].Pc == eurAddrs->RequestPowerupChangePc && calls[0].R0 == kP1Obj && calls[0].R1 == 5U &&
                    calls[1].Pc == eurAddrs->RequestPowerupChangePc && calls[1].R0 == kP2Obj && calls[1].R1 == 5U,
                "Both P1 and P2 must receive Mega Mushroom (5)");
        mem.Write8(kP1Obj + Off::kPlayerPowerup, 5U);
        mem.Write8(kP1Obj + Off::kPlayerNextPowerup, 5U);
        mem.Write32(kP1Obj + Off::kPlayerMegaTimer, 210U);
        mem.Write8(kP2Obj + Off::kPlayerPowerup, 5U);
        mem.Write8(kP2Obj + Off::kPlayerNextPowerup, 5U);
        mem.Write32(kP2Obj + Off::kPlayerMegaTimer, 210U);
        Require(runHookFrame(cheats, kWipeTopObj, false).empty(),
                "Mega timer refresh needs zero guest function calls");
        uint32_t megaP1 = 0U, megaP2 = 0U;
        mem.Read32(kP1Obj + Off::kPlayerMegaTimer, &megaP1);
        mem.Read32(kP2Obj + Off::kPlayerMegaTimer, &megaP2);
        Require(megaP1 == 840U && megaP2 == 840U,
                "Mega Mushroom timer must refresh to 840 above the 200-frame blink threshold for both P1 and P2");

        mem.Write32(kP1ModelMgr + Off::kModelMgrBodySlot4, 0x15001000U);
        mem.Write32(kP2ModelMgr + Off::kModelMgrBodySlot4, 0x15002000U);
        cheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::FireFlower));
        calls = runHookFrame(cheats, kWipeTopObj, false);
        Require(calls.size() == 5U &&
                    calls[0].Pc == eurAddrs->PlayerMgrStopMegaBgmPc && calls[0].R0 == kPlayerMgrObj &&
                    calls[1].Pc == kStopMegaBlink && calls[1].R0 == kP1ModelMgr &&
                    calls[2].Pc == eurAddrs->RequestPowerupChangePc && calls[2].R0 == kP1Obj && calls[2].R1 == 1U &&
                    calls[3].Pc == kStopMegaBlink && calls[3].R0 == kP2ModelMgr &&
                    calls[4].Pc == eurAddrs->RequestPowerupChangePc && calls[4].R0 == kP2Obj && calls[4].R1 == 1U,
                "Leaving Mega Mushroom toward Fire Flower in 2P Co-op must stop Mega BGM once, stop Mega blink on both models, and shrink cleanly to Super (1) first");
        mem.Write8(kP1Obj + Off::kPlayerPowerup, 1U);
        mem.Write8(kP1Obj + Off::kPlayerNextPowerup, 1U);
        mem.Write8(kP2Obj + Off::kPlayerPowerup, 1U);
        mem.Write8(kP2Obj + Off::kPlayerNextPowerup, 1U);
        calls = runHookFrame(cheats, kWipeTopObj, false);
        Require(calls.size() == 2U &&
                    calls[0].Pc == eurAddrs->RequestPowerupChangePc && calls[0].R0 == kP1Obj && calls[0].R1 == 2U &&
                    calls[1].Pc == eurAddrs->RequestPowerupChangePc && calls[1].R0 == kP2Obj && calls[1].R1 == 2U,
                "After Mega Shrink completes to Super (1), both P1 and P2 must immediately transition to Fire Flower (2)");

        // Super Star (9): both P1 (silent=0) & P2 (silent=1) startStarman(660), refresh < 240 -> 600,
        // and cleanly stopStarman on both when switched to Off!
        mem.Write8(kP1Obj + Off::kPlayerPowerup, 2U);
        mem.Write8(kP1Obj + Off::kPlayerNextPowerup, 2U);
        mem.Write8(kP2Obj + Off::kPlayerPowerup, 2U);
        mem.Write8(kP2Obj + Off::kPlayerNextPowerup, 2U);
        cheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::SuperStar));
        calls = runHookFrame(cheats, kWipeTopObj, false);
        Require(calls.size() == 2U &&
                    calls[0].Pc == kStartStarPc && calls[0].R0 == kP1Obj && calls[0].R1 == 0U && calls[0].R2 == 660U &&
                    calls[1].Pc == kStartStarPc && calls[1].R0 == kP2Obj && calls[1].R1 == 1U && calls[1].R2 == 660U,
                "Super Star must call startStarman(660) on both P1 (SFX on) and P2 (silent=1)");
        mem.Write32(kP1Obj + Off::kPlayerStarTimer, 180U);
        mem.Write32(kP2Obj + Off::kPlayerStarTimer, 180U);
        Require(runHookFrame(cheats, kWipeTopObj, false).empty(),
                "Starman refresh writes timer directly without re-playing pickup SFX");
        uint32_t stP1 = 0U, stP2 = 0U;
        mem.Read32(kP1Obj + Off::kPlayerStarTimer, &stP1);
        mem.Read32(kP2Obj + Off::kPlayerStarTimer, &stP2);
        Require(stP1 == 600U && stP2 == 600U,
                "Super Star timer must refresh to 600 for both P1 and P2");

        cheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::Off));
        calls = runHookFrame(cheats, kWipeTopObj, false);
        Require(calls.size() == 2U &&
                    calls[0].Pc == kStopStarPc && calls[0].R0 == kP1Obj &&
                    calls[1].Pc == kStopStarPc && calls[1].R0 == kP2Obj,
                "Switching away from Super Star must call stopStarman on both P1 and P2");

        // Gold Block (10): equip on both P1 & P2, refresh coins < 50 -> 100, mutual exclusion with
        // Mega Mushroom, and clean removeGoldBlock when switched to Off!
        cheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::GoldBlock));
        calls = runHookFrame(cheats, kWipeTopObj, false);
        Require(calls.size() == 2U &&
                    calls[0].Pc == eurAddrs->EquipGoldBlockPc && calls[0].R0 == kP1Obj && calls[0].R1 == 0U && calls[0].R2 == 0U &&
                    calls[1].Pc == eurAddrs->EquipGoldBlockPc && calls[1].R0 == kP2Obj && calls[1].R1 == 0U && calls[1].R2 == 0U,
                "Gold Block must call equipGoldBlock(0, 0) on both P1 and P2 so P2 initializes mGoldBlockCoins=100 and equip state");
        mem.Write32(kP1Obj + Off::kPlayerFlags5, Off::kPlayerFlag5GoldBlock);
        mem.Write16(kP1Obj + Off::kPlayerGoldBlockCoins, 20U);
        mem.Write32(kP2Obj + Off::kPlayerFlags5, Off::kPlayerFlag5GoldBlock);
        mem.Write16(kP2Obj + Off::kPlayerGoldBlockCoins, 20U);
        Require(runHookFrame(cheats, kWipeTopObj, false).empty(),
                "Gold Block coin refresh needs zero guest function calls");
        uint16_t gbP1 = 0U, gbP2 = 0U;
        mem.Read16(kP1Obj + Off::kPlayerGoldBlockCoins, &gbP1);
        mem.Read16(kP2Obj + Off::kPlayerGoldBlockCoins, &gbP2);
        Require(gbP1 == 100U && gbP2 == 100U,
                "Gold Block coins must refresh to 100 for both P1 and P2");

        // Switching Gold Block -> Mega Mushroom removes Gold Block first cleanly (strictly 1 call per player!).
        cheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::MegaMushroom));
        calls = runHookFrame(cheats, kWipeTopObj, false);
        Require(calls.size() == 2U &&
                    calls[0].Pc == eurAddrs->RemoveGoldBlockPc && calls[0].R0 == kP1Obj &&
                    calls[1].Pc == eurAddrs->RemoveGoldBlockPc && calls[1].R0 == kP2Obj,
                "Switching Gold Block -> Mega Mushroom must remove Gold Block once per player before growing to Mega");
        mem.Write32(kP1Obj + Off::kPlayerFlags5, 0U);
        mem.Write32(kP2Obj + Off::kPlayerFlags5, 0U);
        calls = runHookFrame(cheats, kWipeTopObj, false);
        Require(calls.size() == 2U &&
                    calls[0].Pc == eurAddrs->RequestPowerupChangePc && calls[0].R0 == kP1Obj && calls[0].R1 == 5U &&
                    calls[1].Pc == eurAddrs->RequestPowerupChangePc && calls[1].R0 == kP2Obj && calls[1].R1 == 5U,
                "Once Gold Block clears, both P1 and P2 must grow to Mega Mushroom (5)");

        // Switching Mega Mushroom -> Off must cleanly shrink both P1 & P2 back to Super (1)!
        mem.Write8(kP1Obj + Off::kPlayerPowerup, 5U);
        mem.Write8(kP1Obj + Off::kPlayerNextPowerup, 5U);
        mem.Write8(kP2Obj + Off::kPlayerPowerup, 5U);
        mem.Write8(kP2Obj + Off::kPlayerNextPowerup, 5U);
        cheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::MegaMushroom));
        (void)runHookFrame(cheats, kWipeTopObj, false);
        cheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::Off));
        calls = runHookFrame(cheats, kWipeTopObj, false);
        Require(calls.size() == 5U &&
                    calls[0].Pc == eurAddrs->PlayerMgrStopMegaBgmPc &&
                    calls[2].Pc == eurAddrs->RequestPowerupChangePc && calls[2].R0 == kP1Obj && calls[2].R1 == 1U &&
                    calls[4].Pc == eurAddrs->RequestPowerupChangePc && calls[4].R0 == kP2Obj && calls[4].R1 == 1U,
                "Switching Mega Mushroom -> Off must cleanly shrink both P1 and P2 back to Super (1)");

        // World Map safe sync: writes Small..SuperLeaf (and maps InvincibilityLeaf -> SuperLeaf) to GameInfo P1 & P2,
        // NEVER writes Mega / GoldFlower / SuperStar / GoldBlock on World Map!
        Nsmb2UiGuestSnapshot mapSnap{};
        mapSnap.Valid = true;
        mapSnap.Scene = Nsmb2SceneId::CourseSelect;
        mapSnap.NetCoopActive = true;
        cheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::SuperLeaf));
        cheats.Update(mem, eurBuild, mapSnap, true);
        uint8_t giP1 = 0U, giP2 = 0U;
        mem.Read8(kGameInfoObj + Off::kGameInfoPowerupP1, &giP1);
        mem.Read8(kGameInfoObj + Off::kGameInfoPowerupP2, &giP2);
        Require(giP1 == 4U && giP2 == 4U,
                "World Map safe sync must write Super Leaf (4) to GameInfo P1 and P2 in Co-op");
        cheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::MegaMushroom));
        cheats.Update(mem, eurBuild, mapSnap, true);
        mem.Read8(kGameInfoObj + Off::kGameInfoPowerupP1, &giP1);
        mem.Read8(kGameInfoObj + Off::kGameInfoPowerupP2, &giP2);
        Require(giP1 == 4U && giP2 == 4U,
                "World Map safe sync must NEVER write course-only Mega Mushroom (5) to GameInfo");
        cheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::InvincibilityLeaf));
        cheats.Update(mem, eurBuild, mapSnap, true);
        mem.Read8(kGameInfoObj + Off::kGameInfoPowerupP1, &giP1);
        mem.Read8(kGameInfoObj + Off::kGameInfoPowerupP2, &giP2);
        Require(giP1 == 4U && giP2 == 4U,
                "World Map safe sync must map Invincibility Leaf to vanilla Super Leaf (4) on World Map");
    }

    // 2d. Verify ARM32 pattern-scan fallback for patched/fan-translated ROMs!
    {
        MockCheatMem patMem;
        auto writeWords = [&](uint32_t addr, std::initializer_list<uint32_t> ws) {
            uint32_t cur = addr;
            for (uint32_t w : ws) {
                patMem.Write32(cur, w);
                cur += 4U;
            }
        };
        constexpr uint32_t kTextEnd  = 0x00104000U;
        constexpr uint32_t kRodStart = 0x0056A000U;
        constexpr uint32_t kRodEnd   = 0x0056B000U;
        patMem.Write32(0x001000FCU, 0x005EC250U);
        writeWords(0x00100100U, {0xE59F2014U, 0xE1D210BAU, 0xE1C210B8U, 0xE5820014U,
                                 0xE59F0008U, 0xE1C010B0U, 0xE12FFF1EU, 0x005EE928U});
        writeWords(0x00100200U, {0xE92D47F0U, 0xE1A06000U, 0xE2807C01U, 0xE5D00180U,
                                 0xE3500000U, 0x0A00004CU, 0xE59F9010U, 0xE5990000U});
        patMem.Write32(0x00100230U, 0x005E6110U);
        writeWords(0x00100300U, {0xE92D4070U, 0xE59F501CU, 0xE5952004U, 0xE3520000U,
                                 0x11A00002U, 0x1A00000FU, 0xE1A01000U, 0xE59F0010U});
        patMem.Write32(0x00100328U, 0x005EE2D0U);
        writeWords(0x00100400U, {0xE92D41F0U, 0xE1A04000U, 0xE2845A01U, 0xE1A06002U,
                                 0xE5D521F1U, 0xE2800B11U, 0xE2800F5FU, 0xE5C02000U});
        patMem.Write32(0x00100598U, 0xE59F0010U);
        patMem.Write32(0x001005B0U, 0x005E61E8U);
        writeWords(0x00100600U, {0xE92D4070U, 0xE1A04000U, 0xE2800A01U, 0xE1A06001U,
                                 0xE5D001F1U, 0xE3500005U, 0x0A000003U, 0xE3560000U});
        patMem.Write32(0x00100678U, 0xE59F0010U);
        patMem.Write32(0x00100690U, 0x005EA4C0U);
        writeWords(0x00100700U, {0xE5900000U, 0xE3500000U, 0x1280505CU, 0x1A000002U,
                                 0xE59F0010U, 0xE5900000U, 0xE2805010U});
        patMem.Write32(0x00100728U, 0x005E6130U);
        writeWords(0x00100800U, {0xE59F205CU, 0xE92D4010U, 0xE7922000U, 0xE3120C02U,
                                 0x03120B02U, 0x03120A01U, 0x1A00000FU, 0xE2802C45U});
        patMem.Write32(0x00100848U, 0xE59F0010U);
        patMem.Write32(0x00100860U, 0x005E9158U);
        writeWords(0x00100900U, {0xE59F2010U, 0xE7C21000U, 0xE5902000U, 0xE59230DCU,
                                 0xE3A02000U, 0xE12FFF13U, 0x0000457DU});
        writeWords(0x00100A00U, {0xE92D41F0U, 0xE2805A01U, 0xE2855F5EU, 0xE1A04000U,
                                 0xE5950018U, 0xE1B06001U, 0xE24DD040U, 0xE3801008U});
        writeWords(0x00100B00U, {0xE92D47F0U, 0xE1A04000U, 0xE2800A01U, 0xE2800F5EU,
                                 0xE1A08001U, 0xE5901014U, 0xE2846901U, 0xE2866E8BU});
        writeWords(0x00100C00U, {0xE1D036B6U, 0xE3130002U, 0x0A000018U, 0xE5902040U,
                                 0xE2801040U, 0xE3520000U, 0x0A000004U, 0xE2822901U});
        writeWords(0x00100D00U, {0xE92D4070U, 0xE1A05000U, 0xE3A04000U, 0xE3540002U,
                                 0xE2850004U, 0x30800104U, 0xE5900000U, 0xE3500000U,
                                 0x0A000002U, 0xE5901000U, 0xE5911014U, 0xE12FFF31U});
        patMem.Write32(0x0056A100U, 0x00100D00U);
        // dPlayerModel_c Mega-fallback methods + vtable
        writeWords(0x00100E00U, {0xE92D4070U, 0xE1A04000U, 0xE1A05001U, 0xE5C0101CU});
        writeWords(0x00100E40U, {0xE5D0001CU, 0xE3500003U, 0x0D9F0A05U, 0x0A000003U, 0xE3500005U});
        patMem.Write32(0x0056A200U + 0x5CU, 0x00100E00U);
        patMem.Write32(0x0056A200U + 0x7CU, 0x00100E80U);
        patMem.Write32(0x0056A200U + 0x80U, 0x00100EC0U);
        patMem.Write32(0x0056A200U + 0x94U, 0x00100E40U);
        for (uint32_t a = 0x00100000U; a < kTextEnd; a += 4U) {
            uint32_t tmp = 0U;
            if (!patMem.Read32(a, &tmp)) patMem.Write32(a, 0U);
        }
        for (uint32_t a = kRodStart; a < kRodEnd; a += 4U) {
            uint32_t tmp = 0U;
            if (!patMem.Read32(a, &tmp)) patMem.Write32(a, 0U);
        }

        const auto scanned = nsmb2_cheats::TryResolveCheatAddressesByPatternScan(
            patMem, 0x00100000U, kTextEnd, kRodStart, kRodEnd);
        Require(scanned.Valid && scanned.FromPatternScan &&
                    scanned.SceneMgrStateAddr == 0x005EE928U &&
                    scanned.WipeMgrTopInstance == 0x005EC250U &&
                    scanned.StageTimerInstance == 0x005E6110U &&
                    scanned.PlaySceneTop1PInstance == 0x005EE2D4U &&
                    scanned.ScCourseInstance == 0x005E61E8U &&
                    scanned.PlayerMgrInstance == 0x005EA4C0U &&
                    scanned.GameInfoInstance == 0x005E6130U &&
                    scanned.CourseFreezeMgrInstance == 0x005E9158U &&
                    scanned.RequestPowerupChangePc == 0x00100800U &&
                    scanned.SetPowerupImmPc == 0x00100900U &&
                    scanned.EquipGoldBlockPc == 0x00100A00U &&
                    scanned.RemoveGoldBlockPc == 0x00100B00U &&
                    scanned.PlayerMgrStopMegaBgmPc == 0x00100C00U &&
                    scanned.FallbackWipeCalcOrigPc == 0x00100D00U &&
                    scanned.FallbackWipeCalcSlot0 == 0x0056A100U &&
                    scanned.ModelVtableAddr == 0x0056A200U &&
                    scanned.ModelSetPowerupOrigPc == 0x00100E00U &&
                    scanned.ModelStartMegaBlinkOrigPc == 0x00100E80U &&
                    scanned.ModelStopMegaBlinkOrigPc == 0x00100EC0U &&
                    scanned.ModelGetWorldScaleOrigPc == 0x00100E40U,
                "ARM32 pattern-scan fallback must uniquely resolve every singleton, function, and vtable slot on patched/fan-translated ROMs");

        // 2e. Verify Mega Mushroom fallback hooks when Player/Mario_Big is NOT loaded (e.g. World 1-1)!
        Nsmb2Cheats megaCheats;
        megaCheats.SetAddressesForTest(scanned);
        megaCheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::MegaMushroom));
        // Seed scene = Course and PlayerMgr/ModelMgr with NULL Mega archive / BodyModels[4].
        patMem.Write16(0x005EE928U + nsmb2_cheats::Offsets::kSceneMgrCurrentId, 16U);
        constexpr uint32_t kPMgr = 0x14080000U;
        constexpr uint32_t kP1Obj = 0x14081000U;
        constexpr uint32_t kM1Obj = 0x14086000U;
        patMem.Write32(0x005EA4C0U, kPMgr);
        patMem.Write32(kPMgr + nsmb2_cheats::Offsets::kPlayerMgrPlayers, kP1Obj);
        patMem.Write32(kP1Obj + nsmb2_cheats::Offsets::kPlayerModelMgr, kM1Obj);
        patMem.Write32(kM1Obj, 0x0056A200U);
        patMem.Write32(kM1Obj + nsmb2_cheats::Offsets::kModelMgrMegaArchive, 0U);
        patMem.Write32(kM1Obj + nsmb2_cheats::Offsets::kModelMgrBodySlot4, 0U);
        patMem.Write32(kM1Obj + nsmb2_cheats::Offsets::kModelMgrHeadSlot4, 0U);
        Nsmb2UiGuestSnapshot courseSnap{};
        courseSnap.Valid = true;
        courseSnap.Scene = Nsmb2SceneId::Course;
        megaCheats.Update(patMem, nullptr, courseSnap, true);
        uint32_t patched5c = 0U, patched7c = 0U, patched80 = 0U, patched94 = 0U;
        patMem.Read32(0x0056A200U + 0x5CU, &patched5c);
        patMem.Read32(0x0056A200U + 0x7CU, &patched7c);
        patMem.Read32(0x0056A200U + 0x80U, &patched80);
        patMem.Read32(0x0056A200U + 0x94U, &patched94);
        Require(megaCheats.GetStats().MegaFallbackHooksPatched &&
                    patched5c == nsmb2_cheats::kCheatModelSetPowerupHookPc &&
                    patched7c == nsmb2_cheats::kCheatModelStartMegaBlinkHookPc &&
                    patched80 == nsmb2_cheats::kCheatModelStopMegaBlinkHookPc &&
                    patched94 == nsmb2_cheats::kCheatModelGetWorldScaleHookPc,
                "Mega Mushroom must patch all 4 dPlayerModel_c fallback vtable slots");

        // Trigger setPowerup(kM1Obj, 5): must redirect r1 -> 1 (Super) and activate 3.5x scale!
        uint32_t regs[16]{};
        regs[0] = kM1Obj;
        regs[1] = 5U;
        regs[14] = 0x0027BEB8U;
        StarboardCtr::TitleCheatGuestState st{regs};
        uint32_t nextPc = 0U;
        Require(megaCheats.ExecuteHook(nsmb2_cheats::kCheatModelSetPowerupHookPc, st, patMem, &nextPc) &&
                    nextPc == 0x00100E00U && regs[1] == 1U &&
                    megaCheats.GetStats().MegaModelFallbacks == 1U,
                "setPowerup(Mega) with NULL BodyModels[4] must redirect r1=5 -> r1=1 safely");

        // Trigger getWorldScale(kM1Obj): must redirect r0 so [r0 + 0x1C] reads 0x05 (3.5f)!
        regs[0] = kM1Obj;
        regs[14] = 0x00315474U;
        Require(megaCheats.ExecuteHook(nsmb2_cheats::kCheatModelGetWorldScaleHookPc, st, patMem, &nextPc) &&
                    nextPc == 0x00100E40U && regs[0] == (0x00100E40U - 0x0CU),
                "getWorldScale in Mega fallback must redirect r0 to yield 0x05 -> 3.5f scale");
        uint8_t scaleByte = 0U;
        Require(patMem.Read8(regs[0] + 0x1CU, &scaleByte) && scaleByte == 0x05U,
                "[r0 + 0x1C] after getWorldScale redirect must literally read 0x05");

        // Trigger startMegaBlink / stopMegaBlink with NULL BodyModels[4]: must return to LR safely!
        patMem.Write8(kM1Obj + nsmb2_cheats::Offsets::kModelMgrMegaBlinking, 1U);
        regs[0] = kM1Obj;
        regs[14] = 0x0027C0FCU;
        Require(megaCheats.ExecuteHook(nsmb2_cheats::kCheatModelStartMegaBlinkHookPc, st, patMem, &nextPc) &&
                    nextPc == 0x0027C0FCU,
                "startMegaBlink with NULL BodyModels[4] must early-return to LR without crashing");
        Require(megaCheats.ExecuteHook(nsmb2_cheats::kCheatModelStopMegaBlinkHookPc, st, patMem, &nextPc) &&
                    nextPc == 0x0027C0FCU,
                "stopMegaBlink with NULL BodyModels[4] must early-return to LR without crashing");
        uint8_t blinkFlag = 99U;
        Require(patMem.Read8(kM1Obj + nsmb2_cheats::Offsets::kModelMgrMegaBlinking, &blinkFlag) &&
                    blinkFlag == 0U,
                "stopMegaBlink fallback must still clear mMegaBlinking flag");

        // Transitioning away from Mega (setPowerup(kM1Obj, 1)) must deactivate 3.5x scale!
        regs[0] = kM1Obj;
        regs[1] = 1U;
        Require(megaCheats.ExecuteHook(nsmb2_cheats::kCheatModelSetPowerupHookPc, st, patMem, &nextPc) &&
                    regs[1] == 1U,
                "Leaving Mega must leave r1 untouched");
        regs[0] = kM1Obj;
        Require(megaCheats.ExecuteHook(nsmb2_cheats::kCheatModelGetWorldScaleHookPc, st, patMem, &nextPc) &&
                    regs[0] == kM1Obj,
                "After leaving Mega, getWorldScale must restore normal 1.0f scale (r0 untouched)");

        // When Mario_Big IS loaded (non-null archive/body4/head4), Mega passes through untouched!
        patMem.Write32(kM1Obj + nsmb2_cheats::Offsets::kModelMgrMegaArchive, 0x15000000U);
        patMem.Write32(kM1Obj + nsmb2_cheats::Offsets::kModelMgrBodySlot4, 0x15001000U);
        patMem.Write32(kM1Obj + nsmb2_cheats::Offsets::kModelMgrHeadSlot4, 0x15002000U);
        regs[0] = kM1Obj;
        regs[1] = 5U;
        Require(megaCheats.ExecuteHook(nsmb2_cheats::kCheatModelSetPowerupHookPc, st, patMem, &nextPc) &&
                    regs[1] == 5U && megaCheats.GetStats().MegaModelFallbacks == 1U,
                "Courses with loaded Mario_Big must use authentic BodyModels[4] untouched");

        // Turning Select Power-Up OFF while player is still Mega must keep all 4 vtable hooks
        // alive (ShouldUpdate == true!) until Mega finishes, then cleanly revert all 4 slots!
        patMem.Write32(kM1Obj + nsmb2_cheats::Offsets::kModelMgrMegaArchive, 0U);
        patMem.Write32(kM1Obj + nsmb2_cheats::Offsets::kModelMgrBodySlot4, 0U);
        patMem.Write32(kM1Obj + nsmb2_cheats::Offsets::kModelMgrHeadSlot4, 0U);
        patMem.Write8(kP1Obj + nsmb2_cheats::Offsets::kPlayerPowerup, 5U);
        patMem.Write8(kP1Obj + nsmb2_cheats::Offsets::kPlayerNextPowerup, 5U);
        megaCheats.SetSelectPowerup(static_cast<uint8_t>(Nsmb2PowerupCheat::Off));
        Require(megaCheats.ShouldUpdate(),
                "ShouldUpdate must stay true while Mega fallback vtable hooks are patched");
        megaCheats.Update(patMem, nullptr, courseSnap, true);
        patMem.Read32(0x0056A200U + 0x5CU, &patched5c);
        Require(megaCheats.GetStats().MegaFallbackHooksPatched &&
                    patched5c == nsmb2_cheats::kCheatModelSetPowerupHookPc,
                "Mega vtable hooks must stay patched while player is still Mega after cheat turns Off");

        // Once Mega finishes (setPowerup(1) + curPowerup=1, nextPowerup=1), all 4 slots revert!
        regs[0] = kM1Obj;
        regs[1] = 1U;
        Require(megaCheats.ExecuteHook(nsmb2_cheats::kCheatModelSetPowerupHookPc, st, patMem, &nextPc),
                "Final Mega shrink setPowerup(1) must execute cleanly");
        patMem.Write8(kP1Obj + nsmb2_cheats::Offsets::kPlayerPowerup, 1U);
        patMem.Write8(kP1Obj + nsmb2_cheats::Offsets::kPlayerNextPowerup, 1U);
        megaCheats.Update(patMem, nullptr, courseSnap, true);
        patMem.Read32(0x0056A200U + 0x5CU, &patched5c);
        patMem.Read32(0x0056A200U + 0x7CU, &patched7c);
        patMem.Read32(0x0056A200U + 0x80U, &patched80);
        patMem.Read32(0x0056A200U + 0x94U, &patched94);
        Require(!megaCheats.GetStats().MegaFallbackHooksPatched &&
                    !megaCheats.ShouldUpdate() &&
                    patched5c == 0x00100E00U &&
                    patched7c == 0x00100E80U &&
                    patched80 == 0x00100EC0U &&
                    patched94 == 0x00100E40U,
                "Once Mega ends with cheats Off, all 4 dPlayerModel_c vtable slots must cleanly revert and ShouldUpdate become false");

        // Savestate restore safety: simulate loading a Mega savestate (with 0xFFFF02B8..C4
        // baked into guest vtable and curPowerup=5, NULL BodyModels[4]) into a fresh Nsmb2Cheats
        // instance with ALL cheats Off! Must survive immediate ExecuteHook, re-track 3.5x scale,
        // and revert all 4 slots cleanly upon exiting Course!
        patMem.Write32(0x0056A200U + 0x5CU, nsmb2_cheats::kCheatModelSetPowerupHookPc);
        patMem.Write32(0x0056A200U + 0x7CU, nsmb2_cheats::kCheatModelStartMegaBlinkHookPc);
        patMem.Write32(0x0056A200U + 0x80U, nsmb2_cheats::kCheatModelStopMegaBlinkHookPc);
        patMem.Write32(0x0056A200U + 0x94U, nsmb2_cheats::kCheatModelGetWorldScaleHookPc);
        patMem.Write8(kP1Obj + nsmb2_cheats::Offsets::kPlayerPowerup, 5U);
        patMem.Write8(kP1Obj + nsmb2_cheats::Offsets::kPlayerNextPowerup, 5U);
        Nsmb2Cheats restoredCheats;
        restoredCheats.SetAddressesForTest(scanned);
        restoredCheats.NoteStateRestored();
        Require(restoredCheats.ShouldUpdate(),
                "NoteStateRestored must arm one-shot post-restore hook probe even with all cheats Off");
        regs[0] = kM1Obj;
        Require(restoredCheats.ExecuteHook(nsmb2_cheats::kCheatModelGetWorldScaleHookPc, st, patMem, &nextPc) &&
                    nextPc == 0x00100E40U,
                "ExecuteHook immediately after savestate restore must never return 0 / crash");
        restoredCheats.Update(patMem, nullptr, courseSnap, true);
        Require(restoredCheats.GetStats().MegaFallbackHooksPatched && restoredCheats.ShouldUpdate(),
                "Post-restore probe must adopt patched Mega vtable slots and keep them alive during Mega");
        regs[0] = kM1Obj;
        Require(restoredCheats.ExecuteHook(nsmb2_cheats::kCheatModelGetWorldScaleHookPc, st, patMem, &nextPc) &&
                    regs[0] == (0x00100E40U - 0x0CU),
                "Restored Mega savestate must re-track modelMgr and preserve 3.5x world scale");
        Nsmb2UiGuestSnapshot mapSnap2{};
        mapSnap2.Valid = true;
        mapSnap2.Scene = Nsmb2SceneId::CourseSelect;
        restoredCheats.Update(patMem, nullptr, mapSnap2, true);
        patMem.Read32(0x0056A200U + 0x5CU, &patched5c);
        patMem.Read32(0x0056A200U + 0x94U, &patched94);
        Require(!restoredCheats.GetStats().MegaFallbackHooksPatched &&
                    !restoredCheats.ShouldUpdate() &&
                    patched5c == 0x00100E00U && patched94 == 0x00100E40U,
                "Exiting Course after restored Mega savestate must revert all 4 vtable slots and return to idle");
    }
}

void TestHudShowTimerAndI18nCoverage() {
    using namespace StarboardTitle;
    using Off = nsmb2_cheats::Offsets;

    // 1. HUD -> Level timer toggle interacts cleanly with Cheats -> Hide level timer
    //    on PlaySceneTop1P_00::N_TimerAll_00 (+0x158 -> +0xB7 bit 0) without clobbering.
    {
        struct TimerMockMem {
            mutable std::unordered_map<uint32_t, uint8_t> Bytes;
            bool Read8(uint32_t addr, uint8_t* out) const noexcept {
                const auto it = Bytes.find(addr);
                *out = (it != Bytes.end()) ? it->second : 0U;
                return true;
            }
            bool Read16(uint32_t addr, uint16_t* out) const noexcept {
                uint8_t b0 = 0U, b1 = 0U;
                Read8(addr, &b0);
                Read8(addr + 1U, &b1);
                *out = static_cast<uint16_t>(b0 | (static_cast<uint16_t>(b1) << 8U));
                return true;
            }
            bool Read32(uint32_t addr, uint32_t* out) const noexcept {
                uint8_t b0 = 0U, b1 = 0U, b2 = 0U, b3 = 0U;
                Read8(addr, &b0);
                Read8(addr + 1U, &b1);
                Read8(addr + 2U, &b2);
                Read8(addr + 3U, &b3);
                *out = static_cast<uint32_t>(b0) | (static_cast<uint32_t>(b1) << 8U) |
                       (static_cast<uint32_t>(b2) << 16U) | (static_cast<uint32_t>(b3) << 24U);
                return true;
            }
            bool Write8(uint32_t addr, uint8_t v) const noexcept {
                Bytes[addr] = v;
                return true;
            }
            bool Write16(uint32_t addr, uint16_t v) const noexcept {
                Bytes[addr] = static_cast<uint8_t>(v & 0xFFU);
                Bytes[addr + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
                return true;
            }
            bool Write32(uint32_t addr, uint32_t v) const noexcept {
                for (uint32_t i = 0U; i < 4U; ++i) {
                    Bytes[addr + i] = static_cast<uint8_t>((v >> (i * 8U)) & 0xFFU);
                }
                return true;
            }
        };

        const auto* eurAddrs = nsmb2_cheats::FindCheatAddresses(Nsmb2BuildRegion::Europe);
        Require(eurAddrs != nullptr && eurAddrs->Valid, "EUR cheats addresses must exist");
        Nsmb2Cheats cheats;
        cheats.SetAddressesForTest(*eurAddrs);

        TimerMockMem mem;
        constexpr uint32_t kTopHudObj = 0x14060000U;
        constexpr uint32_t kTimerNullPane = 0x14061000U;
        mem.Write16(eurAddrs->SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                    static_cast<uint16_t>(Nsmb2SceneId::Course));
        mem.Write32(eurAddrs->PlaySceneTop1PInstance, kTopHudObj);
        mem.Write32(kTopHudObj + Off::kPlaySceneTopTimerPane, kTimerNullPane);
        mem.Write8(kTimerNullPane + Off::kLytPaneFlagsOff, Off::kLytPaneVisibleBit);

        Nsmb2UiGuestSnapshot snap{};
        snap.Valid = true;
        snap.Scene = Nsmb2SceneId::Course;

        Require(cheats.HudShowTimer() && !cheats.EffectiveHideTimerEnabled() &&
                    !cheats.ShouldShiftScoreForHiddenTimer() && !cheats.ShouldUpdate(),
                "Default HUD timer state must be visible and zero-cost idle");

        // Turn HUD -> Level timer Off while cheat_hide_timer stays Off.
        cheats.SetHudShowTimer(false);
        Require(!cheats.HudShowTimer() && cheats.EffectiveHideTimerEnabled() &&
                    cheats.ShouldShiftScoreForHiddenTimer() && cheats.ShouldUpdate(),
                "HUD Level timer Off must arm EffectiveHideTimerEnabled and shift Score");
        cheats.Update(mem, nullptr, snap, true);
        uint8_t flags = 0xFFU;
        Require(mem.Read8(kTimerNullPane + Off::kLytPaneFlagsOff, &flags) &&
                    (flags & Off::kLytPaneVisibleBit) == 0U,
                "HUD Level timer Off must clear N_TimerAll_00 visible bit");

        // Turning cheat_hide_timer On and back Off while HUD Level timer is still Off
        // must keep N_TimerAll_00 hidden!
        cheats.SetHideTimerEnabled(true);
        cheats.Update(mem, nullptr, snap, true);
        cheats.SetHideTimerEnabled(false);
        cheats.Update(mem, nullptr, snap, true);
        Require(cheats.EffectiveHideTimerEnabled() && cheats.ShouldShiftScoreForHiddenTimer() &&
                    mem.Read8(kTimerNullPane + Off::kLytPaneFlagsOff, &flags) &&
                    (flags & Off::kLytPaneVisibleBit) == 0U,
                "Turning cheat_hide_timer Off while HUD Level timer is Off must keep timer hidden");

        // Turning HUD -> Level timer back On restores N_TimerAll_00 visible bit cleanly!
        cheats.SetHudShowTimer(true);
        Require(!cheats.EffectiveHideTimerEnabled() && !cheats.ShouldShiftScoreForHiddenTimer() &&
                    cheats.ShouldUpdate(),
                "Re-enabling HUD Level timer must arm one-shot restore");
        cheats.Update(mem, nullptr, snap, true);
        Require(mem.Read8(kTimerNullPane + Off::kLytPaneFlagsOff, &flags) &&
                    (flags & Off::kLytPaneVisibleBit) != 0U && !cheats.ShouldUpdate(),
                "Re-enabling HUD Level timer must restore N_TimerAll_00 visible bit and return idle");

        // Re-verify OnCourseDrawPreHook keeps timer hidden when HUD timer is Off.
        cheats.SetHudShowTimer(false);
        mem.Write8(kTimerNullPane + Off::kLytPaneFlagsOff, Off::kLytPaneVisibleBit);
        cheats.OnCourseDrawPreHook(mem);
        Require(mem.Read8(kTimerNullPane + Off::kLytPaneFlagsOff, &flags) &&
                    (flags & Off::kLytPaneVisibleBit) == 0U,
                "OnCourseDrawPreHook must re-hide N_TimerAll_00 before draw when HUD timer is Off");

        // Audit 8: Verify Coin Rush mode (PlaySceneTop1P +0x450 == 1) uses the exact same
        // N_TimerAll_00 pane and both hides AND restores cleanly (unlike Toad House mode == 2).
        mem.Write32(kTopHudObj + Off::kPlaySceneTopMode, 1U); // Coin Rush mode
        mem.Write8(kTimerNullPane + Off::kLytPaneFlagsOff, Off::kLytPaneVisibleBit);
        cheats.Update(mem, nullptr, snap, true);
        Require(mem.Read8(kTimerNullPane + Off::kLytPaneFlagsOff, &flags) &&
                    (flags & Off::kLytPaneVisibleBit) == 0U,
                "Audit 8: HUD Level timer Off must hide N_TimerAll_00 in Coin Rush (mode==1)");
        cheats.SetHudShowTimer(true);
        cheats.Update(mem, nullptr, snap, true);
        Require(mem.Read8(kTimerNullPane + Off::kLytPaneFlagsOff, &flags) &&
                    (flags & Off::kLytPaneVisibleBit) != 0U,
                "Audit 8: Re-enabling HUD Level timer must restore N_TimerAll_00 in Coin Rush (mode==1)");
        mem.Write32(kTopHudObj + Off::kPlaySceneTopMode, 0U);

        // Savestate / NSO Rewind restore: loading a state captured while timer was hidden
        // (N_TimerAll_00 bit 0 == 0 in guest RAM) while timer is now enabled must restore
        // bit 0 on the next Course frame and return idle (while safely skipping Toad House
        // and PlaySceneTop1P::mMode == 2 no-timer layouts!).
        {
            Nsmb2Cheats restoredCheats;
            restoredCheats.SetAddressesForTest(*eurAddrs);
            mem.Write32(kTopHudObj + Off::kPlaySceneTopMode, 0U);
            mem.Write8(kTimerNullPane + Off::kLytPaneFlagsOff, 0x00U); // hidden in savestate!
            restoredCheats.NoteStateRestored();
            Require(restoredCheats.ShouldUpdate(),
                    "NoteStateRestored with timer enabled must arm one-shot N_TimerAll_00 restore");
            restoredCheats.Update(mem, nullptr, snap, true);
            Require(mem.Read8(kTimerNullPane + Off::kLytPaneFlagsOff, &flags) &&
                        (flags & Off::kLytPaneVisibleBit) != 0U &&
                        restoredCheats.GetStats().TimerRestoreWrites == 1U &&
                        !restoredCheats.ShouldUpdate(),
                    "Restoring a timer-hidden savestate when timer is On must restore N_TimerAll_00 bit 0 and go idle");

            // Toad House savestate: must NOT touch bit 0!
            mem.Write8(kTimerNullPane + Off::kLytPaneFlagsOff, 0x00U);
            Nsmb2UiGuestSnapshot toadSnap = snap;
            toadSnap.IsToadHouse = true;
            restoredCheats.NoteStateRestored();
            restoredCheats.Update(mem, nullptr, toadSnap, true);
            Require(mem.Read8(kTimerNullPane + Off::kLytPaneFlagsOff, &flags) &&
                        (flags & Off::kLytPaneVisibleBit) == 0U &&
                        restoredCheats.GetStats().TimerRestoreWrites == 1U &&
                        !restoredCheats.ShouldUpdate(),
                    "Post-restore N_TimerAll_00 check must never force timer visible in Toad House");

            // PlaySceneTop1P::mMode == 2 no-timer layout: must NOT touch bit 0!
            mem.Write32(kTopHudObj + Off::kPlaySceneTopMode, 2U);
            mem.Write8(kTimerNullPane + Off::kLytPaneFlagsOff, 0x00U);
            restoredCheats.NoteStateRestored();
            restoredCheats.Update(mem, nullptr, snap, true);
            Require(mem.Read8(kTimerNullPane + Off::kLytPaneFlagsOff, &flags) &&
                        (flags & Off::kLytPaneVisibleBit) == 0U &&
                        restoredCheats.GetStats().TimerRestoreWrites == 1U &&
                        !restoredCheats.ShouldUpdate(),
                    "Post-restore N_TimerAll_00 check must skip PlaySceneTop1P::mMode == 2 layouts");

            // World Map restore clears pending timer restore cleanly without any write.
            mem.Write32(kTopHudObj + Off::kPlaySceneTopMode, 0U);
            Nsmb2UiGuestSnapshot wmSnap{};
            wmSnap.Valid = true;
            wmSnap.Scene = Nsmb2SceneId::CourseSelect;
            restoredCheats.NoteStateRestored();
            restoredCheats.Update(mem, nullptr, wmSnap, true);
            Require(!restoredCheats.ShouldUpdate(),
                    "Restoring a World Map savestate must clear pending timer restore cleanly");
        }
    }

    // 2. Verify all 7 per-element HUD toggles route cleanly into Display -> HUD
    //    sub-page (Category == "Display", SubPage == "HUD") with zero standalone
    //    HUD sidebar tab, and verify BuildStandardRowPlacements puts all 9 rows
    //    (Show HUD + HUD size + 7 toggles) inside Display > HUD!
    {
        StarboardTitle::RegisterTitleHooks();
        const auto& hooks = StarboardCtr::GetTitleHooks();
        Require(hooks.Settings.CategoryStyles.empty(),
                "Display -> HUD SubPage routing must not add a separate HUD sidebar tab");
        const std::array<std::string_view, 8U> kExpectedHudKeys = {
            "hud_show_lives", "hud_show_star_coins", "hud_show_coins", "hud_show_timer",
            "hud_show_score", "hud_show_reserve_item", "hud_show_p_meter", "hud_show_world_map",
        };
        size_t hudToggleCount = 0U;
        for (const auto& row : hooks.Settings.Rows) {
            if (row.Key.starts_with("hud_show_")) {
                Require(hudToggleCount < kExpectedHudKeys.size() &&
                            row.Key == kExpectedHudKeys[hudToggleCount] &&
                            row.Category == "Display" &&
                            row.SubPage != nullptr &&
                            std::string_view(row.SubPage) == "HUD" &&
                            row.DefaultOn && row.Options.empty(),
                        "All 8 hud_show_* rows must route to Category='Display', SubPage='HUD' and default On");
                ++hudToggleCount;
            } else {
                Require(row.SubPage == nullptr || row.SubPage[0] == '\0',
                        "Controls co-op rows must remain on main Controls page (SubPage unset)");
            }
        }
        Require(hudToggleCount == 8U,
                "NSMB2 must register exactly 8 per-element HUD toggles under Display -> HUD");

        // End-to-end verification against starboard-ctr's BuildStandardRowPlacements():
        // verify Display main page puts subpage_hud at index 2 (Native60Hz=true omits fps60),
        // Display -> HUD contains exactly 9 rows (hide_hud, hud_scale, + 7 hud_show_* toggles),
        // and no standalone "HUD" sidebar category is emitted!
        std::vector<Sm3dlNativeGame::SettingsMenu::Row> menuRows;
        auto titleRows = Sm3dlNativeGame::SettingsMenu::AppendTitleHookRows(
            menuRows, hooks,
            [](const char*, const char*) -> std::optional<std::string> { return std::nullopt; });
        Sm3dlNativeGame::SettingsMenu::StandardPlacementProfile placeProfile{};
        placeProfile.Native60Hz = hooks.Native60Hz;
        const auto profile = hooks.SelectProfile(std::nullopt);
        placeProfile.SingleScreen = profile.SingleScreen;
        placeProfile.HasLowerHud = profile.HasLowerHudRegions();
        placeProfile.HasHudOverlay = profile.HasLowerHudRegions() || profile.HasUpperHudRegions();
        placeProfile.HasNativeOverlay = hooks.NativeOverlay.Enabled();
        placeProfile.HasCornerMinimapCrop = profile.CornerMinimap.HasCrop();
        placeProfile.BottomScreenCenteredOverlay = profile.BottomScreenCenteredOverlay;
        const auto placements =
            Sm3dlNativeGame::SettingsMenu::BuildStandardRowPlacements(placeProfile, titleRows);

        std::vector<std::string> displayMainKeys;
        std::vector<std::string> displayHudKeys;
        std::vector<std::string> controlsMainKeys;
        bool foundStandaloneHudCategory = false;
        for (const auto& pl : placements) {
            if (pl.Category == "HUD") {
                foundStandaloneHudCategory = true;
            }
            if (pl.Category == "Display" && pl.SubPage.empty()) {
                displayMainKeys.push_back(pl.Key);
            } else if (pl.Category == "Display" && pl.SubPage == "hud") {
                displayHudKeys.push_back(pl.Key);
            } else if (pl.Category == "Controls" && pl.SubPage.empty()) {
                controlsMainKeys.push_back(pl.Key);
            }
        }
        Require(std::find(controlsMainKeys.begin(), controlsMainKeys.end(), "reserve_item_button") !=
                    controlsMainKeys.end(),
                "Issue #3: reserve_item_button must be placed on the main Controls page");
        for (int idx = 0; idx <= 3; ++idx) {
            StarboardTitle::OnNsmb2SettingChanged("reserve_item_button", idx);
        }
        StarboardTitle::OnNsmb2SettingChanged("reserve_item_button", 0);
        Require(!foundStandaloneHudCategory,
                "BuildStandardRowPlacements must not emit a standalone HUD sidebar category");
        Require(displayMainKeys.size() >= 3U &&
                    displayMainKeys[0] == "subpage_graphics" &&
                    displayMainKeys[1] == "hd_textures" &&
                    displayMainKeys[2] == "subpage_hud",
                "NSMB2 Display main page (Native60Hz=true) must place subpage_hud at row index 2");
        const std::array<std::string_view, 11U> kExpectedDisplayHud = {
            "hide_hud", "hud_scale", "bottom_screen_style",
            "hud_show_lives", "hud_show_star_coins", "hud_show_coins", "hud_show_timer", "hud_show_score",
            "hud_show_reserve_item", "hud_show_p_meter", "hud_show_world_map",
        };
        Require(displayHudKeys.size() == kExpectedDisplayHud.size(),
                "NSMB2 Display -> HUD sub-page must contain all 11 rows (Show HUD + HUD size + Bottom screen + 8 toggles)");
        Require(std::find(displayMainKeys.begin(), displayMainKeys.end(), "camera_distance") != displayMainKeys.end(),
                "Camera distance must be placed on the Display main page");
        for (size_t i = 0U; i < kExpectedDisplayHud.size(); ++i) {
            Require(displayHudKeys[i] == kExpectedDisplayHud[i],
                    "NSMB2 Display -> HUD row order must match Show HUD, HUD size, Bottom screen, and all 8 per-element toggles");
        }
    }

    // 3. All 14 per-element HUD Settings strings (7 labels + 7 descriptions) must
    //    resolve in all 12 languages (en + 11 tables) with non-empty text and zero ampersands.
    {
        const std::array<std::string_view, 27U> kHudStrings = {
            "Reserve item button",
            "Choose which button drops your stored item in courses (Stick Up lets D-Pad Up enter doors and pipes cleanly; single Joy-Con always uses X)",
            "D-Pad Up",
            "Stick Up",
            "Minus",
            "R3",
            "Coins",
            "Show the coin counter during courses",
            "Camera distance",
            "Pull the course camera back for a wider view in solo and co-op play (never past the edges of the level)",
            "Normal",
            "Far",
            "Very far",
            "Lives",
            "Show the lives counter (and Coin Rush course label) during courses",
            "Star Coins",
            "Show the Star Coin and Moon Coin slots during courses",
            "Level timer",
            "Show the course timer (hiding it moves the score to the top-right corner)",
            "Score",
            "Show the score counter (and Coin Rush target record) during courses",
            "Reserve item",
            "Show the stored item box and co-op bubble icon (D-Pad Up still releases items)",
            "P-Meter",
            "Show the auto-hide P-Meter when charging flight with Super Leaf",
            "World map strip",
            "Show the bottom-center course strip on the World Map (Minus still opens the full map)",
        };
        const std::array<std::string_view, 11U> kNonEnLangs = {
            "de", "fr", "es", "it", "nl", "pt", "ru", "ja", "ko", "zh-Hans", "zh-Hant",
        };
        for (const std::string_view key : kHudStrings) {
            Require(key.find('&') == std::string_view::npos,
                    "English HUD/Controls Settings string must not contain ampersand");
            for (const std::string_view lang : kNonEnLangs) {
                const char* tr = TranslateNsmb2UiText(key, lang);
                Require(tr != nullptr && tr[0] != '\0' &&
                            std::string_view(tr).find('&') == std::string_view::npos,
                        "Every HUD/Controls Settings string must have a non-empty, ampersand-free translation in all 11 languages");
                if (key != "Score" && key != "Normal" && key != "R3" &&
                    !(key == "Minus" && lang == "de")) {
                    Require(std::string_view(tr) != key,
                            "Localized Settings string must translate non-universal English labels/descriptions");
                }
            }
        }
    }
}

} // namespace

namespace StarboardCtr {
uint32_t RegisterTitleOverlayTexture(uint32_t, std::span<const uint8_t>, uint32_t, uint32_t) { return 0U; }
uint32_t RegisterTitleOverlayTextureMove(uint32_t, std::vector<uint8_t>&&, uint32_t, uint32_t) { return 0U; }
void UnregisterTitleOverlayTexture(uint32_t) {}
std::optional<std::vector<uint8_t>> ReadTitleGameFile(std::string_view) { return std::nullopt; }
std::string TitleActiveLanguageCode() { return "en"; }
uint64_t TitleOverlayAssetGeneration() noexcept { return 1ULL; }
std::optional<TitleOverlayPixels> DecodeTitlePicaTexture(
    std::span<const uint8_t>, uint32_t, uint32_t, uint8_t, uint32_t) {
    return std::nullopt;
}
} // namespace StarboardCtr

int main() {
    TestIdentityAndHooks();
    TestBuildSignaturesAllRegions();
    TestProfileAndLayoutBounds();
    TestRuntimeTileCullHook();
    TestTitleLogoScaleHook();
    TestUiGuestStateAndRealCodeBinsAllRegions();
    TestGraphicsDefaultsAndMigration();
    TestDynamicAtlasCoinSubTileRules();
    TestDoorStickIconRewrite();
    TestStarCoinSlotsOverlayAndDecoders();
    TestTitleSubPanelZeroBlinkAndBootPrewarm();
    TestBootRomFsPreload();
    TestFileSelectLayoutAndOpeningBgmFade();
    TestWave15DExtraFragmentStatesSeeding();
    TestCoinRushLayoutPatcher();
    TestGameplayCheatsAllModesAndCoop();
    TestHudShowTimerAndI18nCoverage();

    if (gFailures != 0) {
        std::fprintf(stderr, "nsmb2_hooks_tests: %d failure(s)\n", gFailures);
        return 1;
    }
    std::printf("nsmb2_hooks_tests: PASS\n");
    return 0;
}
