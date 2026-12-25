#pragma once

// New Super Mario Bros. 2 (3DS) Nintendo Switch HD Rumble DSP Tables.
//
// Strictly ascending 64-bit DSP waveform fingerprint table (kNsmb2DspHaptics)
// with landing-latch / footstep-suppressor flags matching SM3DL's verified
// landing model, plus short music-jingle hashes (kNsmb2DspMusicWaveHashes).
//
// Pure ASCII C++20. Zero copyrighted asset strings or audio sample bytes.

#include "starboard_hd_rumble.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace StarboardTitle {

inline constexpr std::array<StarboardCtr::DspHapticRule, 97> kNsmb2DspHaptics{{
    {0x0072df0005636569ULL, StarboardCtr::HdRumblePreset::GoalFanfare, 0.90F, 100U}, // Course clear flagpole slide
    {0x0272b0564655a21aULL, StarboardCtr::HdRumblePreset::CoinSparkle, 0.50F, 40U}, // Gold block chime
    {0x0667c55c98cfec39ULL, StarboardCtr::HdRumblePreset::CrispSnap, 0.58F, 40U}, // Fireball throw
    {0x06b81aaa90b433d8ULL, StarboardCtr::HdRumblePreset::CrispSnap, 0.68F, 50U, StarboardCtr::kDspHapticFlagArmLanding}, // Note block high bounce
    {0x075ffd054b03b2e9ULL, StarboardCtr::HdRumblePreset::PowerUpSweep, 0.86F, 80U}, // Gold Flower transform
    {0x08b2648ec7f57434ULL, StarboardCtr::HdRumblePreset::MediumImpact, 0.74F, 55U}, // Gold fireball launch
    {0x097978b28677f1e0ULL, StarboardCtr::HdRumblePreset::None, 0.00F, 0U, StarboardCtr::kDspHapticFlagDisarmLanding}, // Suppressor: stone step
    {0x0d59e9fc9e374457ULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.88F, 80U}, // Skeletal boss ground-pound hit
    {0x0f6a043f0cf106dfULL, StarboardCtr::HdRumblePreset::DamageHit, 0.96F, 120U}, // Player defeat / knock out
    {0x0ffbee352dfc9f30ULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.90F, 65U, StarboardCtr::kDspHapticFlagDisarmLanding}, // Metal ground pound impact
    {0x1518d06b66cbe414ULL, StarboardCtr::HdRumblePreset::MediumImpact, 0.76F, 45U}, // Shell kick / enemy knock
    {0x1750abdbca676d7fULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.92F, 90U}, // Giant boss stomp / crash
    {0x17c8da42884edfe5ULL, StarboardCtr::HdRumblePreset::None, 0.00F, 0U, StarboardCtr::kDspHapticFlagDisarmLanding}, // Suppressor: dirt step
    {0x186da393d750cf4aULL, StarboardCtr::HdRumblePreset::LightTap, 0.46F, 45U}, // Fireball splash
    {0x19f479002c28eda3ULL, StarboardCtr::HdRumblePreset::Explosion, 0.82F, 65U}, // Bill Blaster cannon shot
    {0x1d7ce05aea74c3ceULL, StarboardCtr::HdRumblePreset::DamageHit, 0.86F, 85U}, // Player damage cry 1
    {0x1e52b488149a2216ULL, StarboardCtr::HdRumblePreset::PowerUpSweep, 0.70F, 70U}, // Mini Mushroom shrink
    {0x24ae65b89053b4d7ULL, StarboardCtr::HdRumblePreset::LightTap, 0.54F, 45U, StarboardCtr::kDspHapticFlagArmLanding}, // Jump / bounce takeoff
    {0x24c0b45bd770c0dbULL, StarboardCtr::HdRumblePreset::Explosion, 0.92F, 85U}, // Warp cannon blast
    {0x297416de541e8b43ULL, StarboardCtr::HdRumblePreset::Explosion, 0.84F, 70U}, // Goal fireworks burst 1
    {0x2d7abd8087ba30c6ULL, StarboardCtr::HdRumblePreset::MediumImpact, 0.84F, 70U}, // Boss damage impact 2
    {0x31ba3d46491b9deaULL, StarboardCtr::HdRumblePreset::CoinSparkle, 0.52F, 28U}, // Coin pickup chime
    {0x31cff70107797f27ULL, StarboardCtr::HdRumblePreset::PowerUpSweep, 0.88F, 80U}, // Super Star pickup
    {0x34bdda28fbdc97fcULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.88F, 75U}, // Boss landing quake
    {0x359b1bc4742825e3ULL, StarboardCtr::HdRumblePreset::Explosion, 0.78F, 70U}, // Goal fireworks burst 2
    {0x3752a800e37d37e4ULL, StarboardCtr::HdRumblePreset::CrispSnap, 0.72F, 45U, StarboardCtr::kDspHapticFlagArmLanding}, // Wall kick push-off
    {0x38839ea39470dadaULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.76F, 65U, StarboardCtr::kDspHapticFlagArmLanding}, // Mega jump takeoff
    {0x3ae4ae47cd795f94ULL, StarboardCtr::HdRumblePreset::BreakShatter, 0.88F, 65U}, // Heavy stone enemy shatter 1
    {0x3ce787f9ce698058ULL, StarboardCtr::HdRumblePreset::WarpShimmer, 0.74F, 80U}, // Mega Mushroom end
    {0x3e76ea7eadb5be69ULL, StarboardCtr::HdRumblePreset::BreakShatter, 0.86F, 65U}, // Heavy stone enemy shatter 2
    {0x4065f24c486b6414ULL, StarboardCtr::HdRumblePreset::DamageHit, 0.84F, 80U}, // Power-down shrink hit
    {0x41a1d300b439e150ULL, StarboardCtr::HdRumblePreset::BreakShatter, 0.84F, 45U}, // Brick shatter 1
    {0x444bf66d5aed7c89ULL, StarboardCtr::HdRumblePreset::DamageHit, 0.86F, 85U}, // Player shock hit 1
    {0x49a7d24d5f37346cULL, StarboardCtr::HdRumblePreset::None, 0.00F, 0U, StarboardCtr::kDspHapticFlagDisarmLanding}, // Suppressor: climb step
    {0x49bded07d4bde9e7ULL, StarboardCtr::HdRumblePreset::BreakShatter, 0.92F, 65U}, // Mega structure demolish
    {0x4e955fbdca0ad1efULL, StarboardCtr::HdRumblePreset::PowerUpSweep, 0.56F, 55U}, // Power-up sprout
    {0x4f0bf9d3275ede0dULL, StarboardCtr::HdRumblePreset::LightTap, 0.54F, 45U}, // Raccoon tail whip
    {0x5353c27f90b8b12eULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.90F, 85U}, // Giant boss heavy swipe
    {0x55580587517e3ebeULL, StarboardCtr::HdRumblePreset::CrispSnap, 0.66F, 50U, StarboardCtr::kDspHapticFlagArmLanding}, // Triple jump takeoff
    {0x55cfd37648477c87ULL, StarboardCtr::HdRumblePreset::CrispSnap, 0.62F, 55U}, // Treasure chest pop
    {0x5a229cc9c93c448cULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.90F, 80U}, // Giant boss floor slam
    {0x5c38c28fbf397b81ULL, StarboardCtr::HdRumblePreset::GoalFanfare, 0.80F, 80U}, // Goal pole grab
    {0x5ca9a631a10aee71ULL, StarboardCtr::HdRumblePreset::None, 0.00F, 0U, StarboardCtr::kDspHapticFlagDisarmLanding}, // Suppressor: wood step
    {0x68a3fc52cb30e643ULL, StarboardCtr::HdRumblePreset::WarpShimmer, 0.78F, 80U}, // Gold Ring pass-through
    {0x68bd199ca4181e9eULL, StarboardCtr::HdRumblePreset::PowerUpSweep, 0.80F, 75U}, // Super Mushroom grow
    {0x6ed9af3e921d7638ULL, StarboardCtr::HdRumblePreset::WallClink, 0.56F, 45U}, // Fireball wall fizzle
    {0x6fd98750f8c971deULL, StarboardCtr::HdRumblePreset::BreakShatter, 0.82F, 45U}, // Brick shatter 2
    {0x75a47c8a4de694eeULL, StarboardCtr::HdRumblePreset::GoalFanfare, 0.94F, 100U}, // All three star coins complete
    {0x79880a433000236bULL, StarboardCtr::HdRumblePreset::MediumImpact, 0.68F, 60U}, // Treasure chest land
    {0x7992d272c0f25be7ULL, StarboardCtr::HdRumblePreset::BreakShatter, 0.90F, 65U}, // Mega pipe / flagpole smash
    {0x7a70e9107a8e9c7dULL, StarboardCtr::HdRumblePreset::DamageHit, 0.86F, 85U}, // Co-op player burn hit 2
    {0x82c11a532108421dULL, StarboardCtr::HdRumblePreset::Explosion, 0.84F, 70U}, // Gold blast burst
    {0x833b1b17c4fc9019ULL, StarboardCtr::HdRumblePreset::CoinSparkle, 0.58F, 35U}, // Coin burst / sparkle
    {0x849cd07a118dea89ULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.92F, 65U, StarboardCtr::kDspHapticFlagDisarmLanding}, // Ground pound slam
    {0x86fad28ee01df7afULL, StarboardCtr::HdRumblePreset::SoftLand, 0.52F, 45U, StarboardCtr::kDspHapticFlagConsumeLanding}, // Sand / snow landing
    {0x8b76464c4253275eULL, StarboardCtr::HdRumblePreset::MediumImpact, 0.72F, 45U, StarboardCtr::kDspHapticFlagArmLanding}, // Enemy stomp rebound
    {0x90093b3d4772d7ecULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.84F, 75U}, // Warp cannon recoil
    {0x914b6217b7ef3d17ULL, StarboardCtr::HdRumblePreset::DamageHit, 0.86F, 85U}, // Player hazard hit 1
    {0x93a050fea700b1c4ULL, StarboardCtr::HdRumblePreset::DamageHit, 0.86F, 85U}, // Co-op player damage cry 2
    {0x94c0ba6e1b4e4955ULL, StarboardCtr::HdRumblePreset::PowerUpSweep, 0.94F, 95U}, // Mega Mushroom transform
    {0x95e05166931b0d93ULL, StarboardCtr::HdRumblePreset::BreakShatter, 0.72F, 50U}, // Gold head block crack
    {0x9cf25b4b26e7ec3eULL, StarboardCtr::HdRumblePreset::BreakShatter, 0.92F, 85U}, // Boss arena floor break
    {0x9d1ef3acdc1048f1ULL, StarboardCtr::HdRumblePreset::SoftLand, 0.60F, 45U, StarboardCtr::kDspHapticFlagConsumeLanding}, // Stone / rock landing
    {0x9defe0b748b601a8ULL, StarboardCtr::HdRumblePreset::CoinSparkle, 0.78F, 80U}, // 100-coin jackpot cascade
    {0x9f307a5b195792d6ULL, StarboardCtr::HdRumblePreset::None, 0.00F, 0U, StarboardCtr::kDspHapticFlagDisarmLanding}, // Suppressor: cloud step
    {0xa0cfb630f0b6efe6ULL, StarboardCtr::HdRumblePreset::DamageHit, 0.86F, 85U}, // Player burn hit 1
    {0xa4710d212fdaf5e0ULL, StarboardCtr::HdRumblePreset::CoinSparkle, 0.66F, 35U}, // Red coin chime
    {0xad5e33da6fd3298dULL, StarboardCtr::HdRumblePreset::DamageHit, 0.86F, 85U}, // Co-op player hazard hit 2
    {0xaf7d2c2d8a6fd774ULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.90F, 75U}, // Thwomp / POW / boss slam
    {0xb08c28ef12677af9ULL, StarboardCtr::HdRumblePreset::SoftLand, 0.56F, 45U, StarboardCtr::kDspHapticFlagConsumeLanding}, // Dirt / grass landing
    {0xb4a00d54d6f5111eULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.88F, 80U}, // Boss ground-pound hit
    {0xbd47f1fa908ec7c4ULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.86F, 65U, StarboardCtr::kDspHapticFlagDisarmLanding}, // Ground pound heavy thud
    {0xbf86bddbc85d392bULL, StarboardCtr::HdRumblePreset::PowerUpSweep, 0.82F, 75U}, // Raccoon Leaf transform
    {0xc339245635693a7aULL, StarboardCtr::HdRumblePreset::WarpShimmer, 0.64F, 75U}, // Warp pipe enter / exit
    {0xc3d75ba4ba975d46ULL, StarboardCtr::HdRumblePreset::SoftLand, 0.46F, 45U, StarboardCtr::kDspHapticFlagConsumeLanding}, // Cloud / soft surface landing
    {0xca24ae91df0c4871ULL, StarboardCtr::HdRumblePreset::Explosion, 0.94F, 75U}, // Bob-omb explosion
    {0xcb1ccef234d4c11cULL, StarboardCtr::HdRumblePreset::HeavyThud, 1.00F, 80U, StarboardCtr::kDspHapticFlagDisarmLanding}, // Mega ground pound shock
    {0xd0f021ca8ccf2b87ULL, StarboardCtr::HdRumblePreset::SoftLand, 0.52F, 45U, StarboardCtr::kDspHapticFlagConsumeLanding}, // Soft platform landing
    {0xd1b149498554ea48ULL, StarboardCtr::HdRumblePreset::Explosion, 0.88F, 65U}, // Gold fireball shockwave
    {0xd1e1fc5582620076ULL, StarboardCtr::HdRumblePreset::SoftLand, 0.58F, 45U, StarboardCtr::kDspHapticFlagConsumeLanding}, // Wood surface landing
    {0xd335af06e4e09df0ULL, StarboardCtr::HdRumblePreset::WallClink, 0.70F, 45U}, // Block head bump
    {0xd4f10f6657ad76f9ULL, StarboardCtr::HdRumblePreset::DamageHit, 0.86F, 85U}, // Co-op player shock hit 2
    {0xd6fcedc3cc20363eULL, StarboardCtr::HdRumblePreset::CoinSparkle, 0.74F, 45U}, // Double gold coin chime
    {0xd94b11d603a253a3ULL, StarboardCtr::HdRumblePreset::None, 0.00F, 0U, StarboardCtr::kDspHapticFlagDisarmLanding}, // Suppressor: sand / snow step
    {0xda0f75ceb416fa83ULL, StarboardCtr::HdRumblePreset::DamageHit, 0.82F, 75U}, // Petrify / heavy recoil hit
    {0xe1c5ba58076a73fdULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.72F, 60U, StarboardCtr::kDspHapticFlagDisarmLanding}, // Soft ground pound impact
    {0xe9e3e56593707e54ULL, StarboardCtr::HdRumblePreset::CrispSnap, 0.66F, 45U}, // Bounce block hit
    {0xea414d647eededd0ULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.86F, 110U}, // Boss arena tremor
    {0xea42644f41eaf668ULL, StarboardCtr::HdRumblePreset::MediumImpact, 0.78F, 45U, StarboardCtr::kDspHapticFlagArmLanding}, // Enemy stomp crush
    {0xed0b5df11d17a8f1ULL, StarboardCtr::HdRumblePreset::HeavyThud, 0.84F, 75U}, // Skeletal boss stomp
    {0xedb4ee9cdf38e826ULL, StarboardCtr::HdRumblePreset::MediumImpact, 0.80F, 65U}, // Boss damage impact 1
    {0xee66a7fc658753d9ULL, StarboardCtr::HdRumblePreset::WallClink, 0.68F, 45U}, // Solid block bonk
    {0xf0d13fd6eb6b94daULL, StarboardCtr::HdRumblePreset::CoinSparkle, 0.54F, 40U}, // Gold block coin burst
    {0xf24326eed37a2ca3ULL, StarboardCtr::HdRumblePreset::BreakShatter, 0.80F, 45U}, // Brick shatter 3
    {0xf604a677851f5bdfULL, StarboardCtr::HdRumblePreset::MediumImpact, 0.74F, 50U}, // Enemy impact / projectile hit
    {0xf7154e769ad2a7e1ULL, StarboardCtr::HdRumblePreset::GoalFanfare, 0.84F, 80U}, // Star coin collected
    {0xfbbc5d0d22d3eb52ULL, StarboardCtr::HdRumblePreset::CoinSparkle, 0.70F, 50U}, // Roulette coin appear
}};

[[nodiscard]] constexpr bool IsNsmb2DspHapticsStrictlySorted() noexcept {
    for (size_t i = 1U; i < kNsmb2DspHaptics.size(); ++i) {
        if (kNsmb2DspHaptics[i - 1U].WaveformHash >= kNsmb2DspHaptics[i].WaveformHash) {
            return false;
        }
    }
    return true;
}
static_assert(IsNsmb2DspHapticsStrictlySorted(),
              "kNsmb2DspHaptics must remain strictly sorted ascending by WaveformHash");

// Short streamed/WSD hurry-up jingle hashes (sorted ascending).
inline constexpr std::array<uint64_t, 2> kNsmb2DspMusicWaveHashes{{
    0x4f985c8990f7528aULL, // Course hurry-up jingle
    0xfa16e57c16f7f892ULL, // Coin Rush hurry-up jingle
}};

[[nodiscard]] constexpr bool IsNsmb2MusicHashesStrictlySorted() noexcept {
    for (size_t i = 1U; i < kNsmb2DspMusicWaveHashes.size(); ++i) {
        if (kNsmb2DspMusicWaveHashes[i - 1U] >= kNsmb2DspMusicWaveHashes[i]) {
            return false;
        }
    }
    return true;
}
static_assert(IsNsmb2MusicHashesStrictlySorted(),
              "kNsmb2DspMusicWaveHashes must remain strictly sorted ascending");

} // namespace StarboardTitle
