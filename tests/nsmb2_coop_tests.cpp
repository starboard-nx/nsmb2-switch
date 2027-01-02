// Comprehensive host unit tests for New Super Mario Bros. 2 native 2P couch co-op:
//   - All 47 per-build 4-word ARM32 opcode & .rodata vtable signatures across
//     all 10 worldwide builds (5 Standard + 5 Gold/Special Edition)
//   - Three-way multi-build signature probing (Unreadable, Mismatch, Matched,
//     savestate-patched, ambiguous fail-closed)
//   - HID -> sead::Controller bit translation, circle pad calibration, Hold/Trig/Release
//   - UDS-bypass state machine transitions (Join, Scene Exit/Enter, Disconnect)
//   - End-to-end Hook 1 (RootTask::calc), Hook 2 (WipeMgr::calc + GuestCallChain
//     packLocalPacket), independent P1/P2 Reserve Item & Bubble triggers, P2 Pause
//     forwarding, mid-course disconnect auto-bubble, Title Menu "Co-op Play"
//     redirect, Solo 2-controller picker, and Wonder-style Player collision toggle
//     verified across ALL 10 worldwide builds (Standard + Gold/Special Edition)
//   - Optional NSMB2_TEST_CODE_DIR real-binary bit-for-bit verification against
//     all 10 worldwide code.bin dumps
//   - 2P HUD layout parity (Lives, Coins, Star Coins, Score, Reserve Item, Bubble)
//   - 2P Star Coin slot overlay alignment and CLIM RGBA8 (format 9) decoding

#include "nsmb2_coop_camera.h"
#include "nsmb2_coop_hooks.h"
#include "nsmb2_coop_signatures.h"
#include "nsmb2_runtime_hooks.h"
#include "nsmb2_star_coin_slots.h"
#include "nsmb2_title_hooks.h"
#include "nsmb2_ui_guest_state.h"
#include "sm3dl_native_hid_edge_capture.h"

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
#include <unordered_map>
#include <vector>

namespace {

using namespace StarboardTitle;
using namespace StarboardTitle::nsmb2_coop;
using StarboardTitle::nsmb2_coop::Nsmb2SceneId;

int gFailures = 0;

void Require(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        ++gFailures;
    }
}

// Byte-addressable guest memory mock respecting .text/.rodata write protection.
struct FakeGuestMemory {
    std::unordered_map<uint32_t, uint8_t> Bytes;
    uint32_t WritableDataStart = kEurDataStart;
    mutable uint64_t ReadOps = 0U;
    uint64_t WriteOps = 0U;

    void ResetReadOps() const noexcept { ReadOps = 0U; }
    void ResetWriteOps() noexcept { WriteOps = 0U; }

    void MapRange(uint32_t base, size_t size, uint8_t fill = 0U) {
        for (size_t i = 0U; i < size; ++i) {
            Bytes[base + static_cast<uint32_t>(i)] = fill;
        }
    }

    void PutU32(uint32_t addr, uint32_t val) {
        Bytes[addr + 0U] = static_cast<uint8_t>(val & 0xFFU);
        Bytes[addr + 1U] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
        Bytes[addr + 2U] = static_cast<uint8_t>((val >> 16U) & 0xFFU);
        Bytes[addr + 3U] = static_cast<uint8_t>((val >> 24U) & 0xFFU);
    }

    void PutU16(uint32_t addr, uint16_t val) {
        Bytes[addr + 0U] = static_cast<uint8_t>(val & 0xFFU);
        Bytes[addr + 1U] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
    }

    void PutU8(uint32_t addr, uint8_t val) {
        Bytes[addr] = val;
    }

    [[nodiscard]] bool IsMapped(uint32_t addr, size_t size) const noexcept {
        for (size_t i = 0U; i < size; ++i) {
            if (Bytes.find(addr + static_cast<uint32_t>(i)) == Bytes.end()) {
                return false;
            }
        }
        return size > 0U;
    }

    [[nodiscard]] bool Read8(uint32_t addr, uint8_t* out) const noexcept {
        ++ReadOps;
        const auto it = Bytes.find(addr);
        if (it == Bytes.end()) {
            return false;
        }
        if (out != nullptr) {
            *out = it->second;
        }
        return true;
    }

    [[nodiscard]] bool Read16(uint32_t addr, uint16_t* out) const noexcept {
        ++ReadOps;
        const auto i0 = Bytes.find(addr);
        const auto i1 = Bytes.find(addr + 1U);
        if (i0 == Bytes.end() || i1 == Bytes.end()) {
            return false;
        }
        if (out != nullptr) {
            *out = static_cast<uint16_t>(i0->second | (static_cast<uint16_t>(i1->second) << 8U));
        }
        return true;
    }

    [[nodiscard]] bool Read32(uint32_t addr, uint32_t* out) const noexcept {
        ++ReadOps;
        const auto i0 = Bytes.find(addr + 0U);
        const auto i1 = Bytes.find(addr + 1U);
        const auto i2 = Bytes.find(addr + 2U);
        const auto i3 = Bytes.find(addr + 3U);
        if (i0 == Bytes.end() || i1 == Bytes.end() || i2 == Bytes.end() || i3 == Bytes.end()) {
            return false;
        }
        if (out != nullptr) {
            *out = static_cast<uint32_t>(i0->second) |
                   (static_cast<uint32_t>(i1->second) << 8U) |
                   (static_cast<uint32_t>(i2->second) << 16U) |
                   (static_cast<uint32_t>(i3->second) << 24U);
        }
        return true;
    }

    [[nodiscard]] bool Write8(uint32_t addr, uint8_t val) noexcept {
        if (addr < WritableDataStart || Bytes.find(addr) == Bytes.end()) {
            return false;
        }
        ++WriteOps;
        Bytes[addr] = val;
        return true;
    }

    [[nodiscard]] bool Write16(uint32_t addr, uint16_t val) noexcept {
        return Write8(addr, static_cast<uint8_t>(val & 0xFFU)) &&
               Write8(addr + 1U, static_cast<uint8_t>((val >> 8U) & 0xFFU));
    }

    [[nodiscard]] bool Write32(uint32_t addr, uint32_t val) noexcept {
        if (addr < WritableDataStart || !IsMapped(addr, 4U)) {
            return false;
        }
        ++WriteOps;
        PutU32(addr, val);
        return true;
    }

    [[nodiscard]] bool WriteHostBytes(uint32_t addr, std::span<const uint8_t> data) noexcept {
        if (!IsMapped(addr, data.size())) {
            return false;
        }
        for (size_t i = 0U; i < data.size(); ++i) {
            Bytes[addr + static_cast<uint32_t>(i)] = data[i];
        }
        return true;
    }

    [[nodiscard]] uint32_t GetU32(uint32_t addr) const noexcept {
        uint32_t v = 0U;
        (void)Read32(addr, &v);
        return v;
    }

    [[nodiscard]] uint16_t GetU16(uint32_t addr) const noexcept {
        uint16_t v = 0U;
        (void)Read16(addr, &v);
        return v;
    }

    [[nodiscard]] uint8_t GetU8(uint32_t addr) const noexcept {
        uint8_t v = 0U;
        (void)Read8(addr, &v);
        return v;
    }
};

void PopulateCoopBuildSignatures(FakeGuestMemory& mem, const Nsmb2CoopBuild& build) {
    for (const auto& sig : build.CoreSignatures) {
        for (size_t i = 0U; i < sig.Words.size(); ++i) {
            mem.PutU32(sig.Addr + static_cast<uint32_t>(i * 4U), sig.Words[i]);
        }
    }
    for (const auto& sig : build.ExtraSignatures) {
        for (size_t i = 0U; i < sig.Words.size(); ++i) {
            mem.PutU32(sig.Addr + static_cast<uint32_t>(i * 4U), sig.Words[i]);
        }
    }
}

void PopulateEurV0Signatures(FakeGuestMemory& mem) {
    PopulateCoopBuildSignatures(mem, kNsmb2CoopBuilds[0]);
}

void TestV014CameraDistanceSoloAndCoop() {
    std::printf("[TEST] NSMB2 v0.1.4 Camera distance (Normal / Far / Very far) in Solo and 2P Co-op\n");
    using Cam = Nsmb2DynamicCoopCamera;
    using Tun = Nsmb2CoopCameraTuning;
    using SR = Nsmb2DynamicCameraSuspendReason;

    Require(Cam::DistanceZoomForSetting(0U) == 1.00F && Cam::DistanceZoomForSetting(1U) == 1.15F &&
                Cam::DistanceZoomForSetting(2U) == 1.28F && Cam::DistanceZoomForSetting(7U) == 1.00F,
            "Camera distance must map Normal/Far/Very far to 1.00/1.15/1.28 (unknown -> Normal)");
    Require(Cam::SanitizeDistanceZoom(std::nanf("")) == 1.0F && Cam::SanitizeDistanceZoom(9.0F) == 1.28F &&
                Cam::SanitizeDistanceZoom(0.2F) == 1.0F,
            "Camera distance multiplier must be sanitized to [1.00, 1.28]");
    Require(Tun::kDistanceZoomVeryFar < Tun::kMaxDynamicZoom,
            "Very far must stay below the 1.45x dynamic cap so 2P zoom keeps headroom");

    const auto makeIn = [](float nativeCx, float nativeCy, Nsmb2CameraRect zone, float distance) {
        Nsmb2DynamicCameraInput in{};
        in.CourseActive = true;
        in.CoopCourseActive = false;
        in.DynamicSettingEnabled = true;
        in.DistanceZoom = distance;
        in.StageCameraAddr = 0x00200000U;
        in.CameraActive = true;
        in.NativeZoom = 1.0F;
        in.ZoneMaxZoom = 1.0F;
        in.ZoneBounds = zone;
        in.EffectiveBounds = zone;
        in.NativeRect = {nativeCx - 160.0F, nativeCy - 96.0F, nativeCx + 160.0F, nativeCy + 96.0F};
        in.P1Trackable = true;
        in.P1IsLeader = true;
        in.P1X = nativeCx;
        in.P1Y = nativeCy - 40.0F;
        return in;
    };
    // Zero void: the whole 16:9 visible area (341.333u * zoom wide) stays inside the zone.
    const auto visibleInside = [](const Nsmb2DynamicCameraOutput& o, const Nsmb2CameraRect& z) {
        const float hw = 0.5F * Tun::kWidescreenViewWidth * o.Zoom;
        const float hh = 0.5F * Tun::kBaseViewHeight * o.Zoom;
        const float cx = o.Rect.CenterX();
        const float cy = o.Rect.CenterY();
        return cx - hw >= z.Left - 0.01F && cx + hw <= z.Right + 0.01F &&
               cy - hh >= z.Bottom - 0.01F && cy + hh <= z.Top + 0.01F &&
               std::fabs(o.Rect.Width() - Tun::kBaseViewWidth * o.Zoom) < 0.05F &&
               std::fabs(o.Rect.Height() - Tun::kBaseViewHeight * o.Zoom) < 0.05F;
    };
    struct RunStats {
        Nsmb2DynamicCameraOutput Last{};
        bool StepOk = true;
        bool Inside = true;
        float PrevZoom = 1.0F;
    };
    const auto run = [&](Cam& cam, RunStats& st, int frames, const auto& inputFor) {
        for (int f = 0; f < frames; ++f) {
            const Nsmb2DynamicCameraInput in = inputFor(f);
            st.Last = cam.Step(in);
            const float z = st.Last.ApplyWrite ? st.Last.Zoom : in.NativeZoom;
            if (std::fabs(z - st.PrevZoom) > Tun::kMaxZoomStep + 0.0005F) {
                st.StepOk = false;
            }
            if (st.Last.ApplyWrite && !visibleInside(st.Last, in.ZoneBounds)) {
                st.Inside = false;
            }
            st.PrevZoom = z;
        }
    };
    const Nsmb2CameraRect bigZone{0.0F, 0.0F, 4000.0F, 1000.0F};

    // 1. Solo: Normal leaves the native camera untouched; Far / Very far widen it
    //    around NSMB2's own camera center, ramping in with no pop.
    {
        Cam cam;
        RunStats st;
        run(cam, st, 120, [&](int) { return makeIn(1000.0F, 300.0F, bigZone, 1.0F); });
        Require(!st.Last.Active && !st.Last.ApplyWrite && !st.Last.DistanceOnly &&
                    st.Last.SuspendReason == SR::NotInCoopCourse,
                "Solo + Normal must never write the StageCamera (vanilla framing)");
    }
    for (const float dist : {1.15F, 1.28F}) {
        Cam cam;
        RunStats st;
        run(cam, st, 180, [&](int) { return makeIn(1000.0F, 300.0F, bigZone, dist); });
        Require(st.Last.Active && st.Last.ApplyWrite && st.Last.DistanceOnly &&
                    std::fabs(st.Last.Zoom - dist) < 0.001F &&
                    std::fabs(st.Last.Rect.CenterX() - 1000.0F) < 0.5F &&
                    std::fabs(st.Last.Rect.CenterY() - 300.0F) < 0.5F,
                "Solo Far / Very far must settle at exactly 1.15x / 1.28x around the native camera center");
        Require(st.StepOk && st.Inside,
                "Solo camera distance must ramp in within the 0.024/frame zoom cap and never expose void");

        // 1b. Fast native scroll (12u/frame, faster than the 8.5u pan cap): the widened
        //     view rides along exactly, always containing the native view.
        bool tracks = true;
        run(cam, st, 60, [&](int f) {
            return makeIn(1000.0F + 12.0F * static_cast<float>(f + 1), 300.0F, bigZone, dist);
        });
        const float finalNativeCx = 1000.0F + 12.0F * 60.0F;
        tracks = std::fabs(st.Last.Rect.CenterX() - finalNativeCx) < 0.5F &&
                 st.Last.Rect.Left <= finalNativeCx - 160.0F + 0.01F &&
                 st.Last.Rect.Right >= finalNativeCx + 160.0F - 0.01F;
        Require(tracks && st.Inside && st.StepOk,
                "Solo camera distance must track fast native scrolling exactly (player always framed)");

        // 1c. Pause holds the exact framing.
        const float heldZoom = st.Last.Zoom;
        auto pausedIn = makeIn(finalNativeCx, 300.0F, bigZone, dist);
        pausedIn.Paused = true;
        const auto paused = cam.Step(pausedIn);
        Require(paused.ApplyWrite && paused.Zoom == heldZoom && paused.SuspendReason == SR::Paused,
                "Course Pause must hold the camera-distance framing steady");

        // 1d. Leaving the course resets cleanly.
        auto leave = makeIn(finalNativeCx, 300.0F, bigZone, dist);
        leave.CourseActive = false;
        const auto left = cam.Step(leave);
        Require(!left.Active && !left.ApplyWrite && cam.CurrentBlend() == 0.0F &&
                    left.SuspendReason == SR::NotInCoopCourse,
                "Leaving the course must restore the native camera and reset the solver");
    }

    // 2. Zone-bounds clamping: a 400x240 room caps Very far at 400 / 341.333 = 1.1719x
    //    (pinned to the left edge), and a 330u-wide room keeps native 1.0x.
    {
        const Nsmb2CameraRect room{0.0F, 0.0F, 400.0F, 240.0F};
        Cam cam;
        RunStats st;
        run(cam, st, 180, [&](int) { return makeIn(160.0F, 96.0F, room, 1.28F); });
        Require(std::fabs(st.Last.Zoom - 400.0F / Tun::kWidescreenViewWidth) < 0.001F &&
                    st.Inside && st.StepOk && st.Last.MaxZoneZoom < 1.28F,
                "Very far must clamp to the zone width (zero out-of-bounds void)");

        const Nsmb2CameraRect narrow{0.0F, 0.0F, 330.0F, 600.0F};
        Cam cam2;
        bool neverWider = true;
        for (int f = 0; f < 120; ++f) {
            const auto o = cam2.Step(makeIn(165.0F, 300.0F, narrow, 1.28F));
            if (o.ApplyWrite && o.Zoom > 1.0F + 0.0001F) {
                neverWider = false;
            }
        }
        Require(neverWider, "A room narrower than the 16:9 view must keep its native 1.0x framing");

        const Nsmb2CameraRect shortRoom{0.0F, 0.0F, 3000.0F, 200.0F};
        Cam cam3;
        RunStats st3;
        run(cam3, st3, 180, [&](int) { return makeIn(1000.0F, 100.0F, shortRoom, 1.28F); });
        Require(std::fabs(st3.Last.Zoom - 200.0F / Tun::kBaseViewHeight) < 0.001F && st3.Inside,
                "Very far must clamp to the zone height too");
    }

    // 3. Boss / fixed-zoom rooms, goal zoom and switching back to Normal yield smoothly.
    {
        struct Case {
            int Kind;
            SR Expect;
        };
        for (const Case c : {Case{0, SR::BossOrFixedRoom}, Case{1, SR::GoalOrSpecialZoom},
                             Case{2, SR::AutoScroller}, Case{3, SR::NotInCoopCourse}}) {
            Cam cam;
            RunStats st;
            run(cam, st, 180, [&](int) { return makeIn(1000.0F, 300.0F, bigZone, 1.28F); });
            bool monotonic = true;
            float prev = st.Last.Zoom;
            SR lastReason = SR::None;
            bool anyDistanceOnly = false;
            run(cam, st, 150, [&](int) {
                auto in = makeIn(1000.0F, 300.0F, bigZone, c.Kind == 3 ? 1.0F : 1.28F);
                in.BossOrFixedRoom = (c.Kind == 0);
                in.GoalOrSpecialZoom = (c.Kind == 1);
                in.AutoScrollActive = (c.Kind == 2);
                return in;
            });
            // Re-run a few frames to sample the steady state and reason.
            for (int f = 0; f < 5; ++f) {
                auto in = makeIn(1000.0F, 300.0F, bigZone, c.Kind == 3 ? 1.0F : 1.28F);
                in.BossOrFixedRoom = (c.Kind == 0);
                in.GoalOrSpecialZoom = (c.Kind == 1);
                in.AutoScrollActive = (c.Kind == 2);
                const auto o = cam.Step(in);
                const float z = o.ApplyWrite ? o.Zoom : 1.0F;
                monotonic = monotonic && z <= prev + 0.0001F;
                prev = z;
                lastReason = o.SuspendReason;
                anyDistanceOnly = anyDistanceOnly || o.DistanceOnly;
            }
            Require(st.StepOk && st.Inside && monotonic && !anyDistanceOnly &&
                        !st.Last.Active && lastReason == c.Expect && prev == 1.0F,
                    "Boss room / goal zoom / autoscroll / Normal must glide back to the native 1.0x camera");
        }
    }

    // 4. 2P Co-op Dynamic: the distance is the zoom floor and dynamic zoom stacks above it.
    {
        const auto coopIn = [&](float separation, float dist, bool dynamic, bool p2Trackable) {
            auto in = makeIn(1000.0F, 300.0F, bigZone, dist);
            in.CoopCourseActive = true;
            in.DynamicSettingEnabled = dynamic;
            in.P1X = 1000.0F - 0.5F * separation;
            in.P2X = 1000.0F + 0.5F * separation;
            in.P1Y = 260.0F;
            in.P2Y = 260.0F;
            in.P2Trackable = p2Trackable;
            return in;
        };
        for (const float dist : {1.0F, 1.15F, 1.28F}) {
            Cam cam;
            RunStats st;
            run(cam, st, 240, [&](int) { return coopIn(40.0F, dist, true, true); });
            Require(std::fabs(st.Last.Zoom - dist) < 0.002F && st.Last.SuspendReason == SR::None &&
                        !st.Last.DistanceOnly && st.StepOk && st.Inside,
                    "2P Dynamic with players together must sit exactly at the camera-distance floor");
            // 200u apart needs only (200 + 128) / 320 = 1.025x: the floor still wins.
            run(cam, st, 240, [&](int) { return coopIn(200.0F, dist, true, true); });
            Require(std::fabs(st.Last.Zoom - std::max(dist, 328.0F / 320.0F)) < 0.002F,
                    "2P Dynamic zoom must be max(camera distance floor, separation zoom)");
            // 600u apart: dynamic zoom opens up past the floor to the 1.45x zone-safe cap.
            run(cam, st, 300, [&](int) { return coopIn(600.0F, dist, true, true); });
            Require(std::fabs(st.Last.Zoom - Tun::kMaxDynamicZoom) < 0.002F && st.StepOk && st.Inside,
                    "2P Dynamic zoom must stack above the camera distance up to the 1.45x cap");
            // P2 bubbled: yield the midpoint but keep the camera distance, gliding 1.45 -> floor.
            run(cam, st, 300, [&](int) { return coopIn(600.0F, dist, true, false); });
            if (dist > 1.0F) {
                Require(st.Last.DistanceOnly && st.Last.SuspendReason == SR::SingleOrNoPlayer &&
                            std::fabs(st.Last.Zoom - dist) < 0.002F && st.StepOk && st.Inside,
                        "One bubbled player must keep the camera distance with a smooth glide down");
            } else {
                Require(!st.Last.Active && !st.Last.DistanceOnly && st.StepOk,
                        "Normal + one bubbled player must yield back to the native camera");
            }
        }
        // Classic co-op camera keeps the camera distance around the native leader camera.
        Cam cam;
        RunStats st;
        run(cam, st, 240, [&](int) { return coopIn(600.0F, 1.28F, false, true); });
        Require(st.Last.DistanceOnly && st.Last.SuspendReason == SR::DisabledOrClassic &&
                    std::fabs(st.Last.Zoom - 1.28F) < 0.002F &&
                    std::fabs(st.Last.Rect.CenterX() - 1000.0F) < 0.5F && st.Inside,
                "Classic co-op camera must apply the camera distance around the native camera");
        // Boss room in co-op suspends both dynamic zoom and the distance.
        run(cam, st, 150, [&](int) {
            auto in = coopIn(600.0F, 1.28F, true, true);
            in.BossOrFixedRoom = true;
            return in;
        });
        Require(!st.Last.Active && st.Last.SuspendReason == SR::BossOrFixedRoom && st.StepOk,
                "Co-op boss / fixed-zoom rooms must suspend dynamic zoom and camera distance");
    }

    // 5. Hooks store the setting (out-of-range -> Normal).
    {
        Nsmb2CoopHooks hooks;
        Require(hooks.CameraDistance() == 0U && !hooks.CameraDistanceActive(),
                "Camera distance must default to Normal");
        hooks.SetCameraDistance(2U);
        Require(hooks.CameraDistance() == 2U && hooks.CameraDistanceActive(),
                "SetCameraDistance(2) must select Very far");
        hooks.SetCameraDistance(9U);
        Require(hooks.CameraDistance() == 0U && !hooks.CameraDistanceActive(),
                "Out-of-range camera distance must fall back to Normal");
    }
}

void TestSignaturesAndProbing() {
    Require(kNsmb2CoopBuilds.size() == 10U,
            "kNsmb2CoopBuilds must cover all 10 worldwide NSMB2 builds (5 Standard + 5 Gold/Special)");
    Require(kEurV0CoopSignatures.size() + kEurV0CoopExtraSignatures.size() == 49U,
            "Co-op signature table should hold 49 verified 4-word signatures per build");
    Require(FindNsmb2CoopBuild(Nsmb2BuildRegion::Unknown) == nullptr,
            "FindNsmb2CoopBuild(Unknown) must fail closed with nullptr");
    Require(FindNsmb2CoopBuildByTitleId(0x00040000001BFB00ULL) == nullptr,
            "FindNsmb2CoopBuildByTitleId must return nullptr for unrelated title IDs");

    // Empty memory -> Unreadable.
    FakeGuestMemory emptyMem;
    Require(ProbeEurV0CoopSignatures(emptyMem) == CoopSigProbe::Unreadable &&
                ProbeNsmb2CoopBuild(emptyMem).Status == CoopSigProbe::Unreadable &&
                ProbeNsmb2CoopBuild(emptyMem).Build == nullptr,
            "unmapped memory must report Unreadable");

    // All-zero mapped signature words -> Unreadable (early boot retry).
    FakeGuestMemory zeroMem;
    for (const auto& build : kNsmb2CoopBuilds) {
        for (const auto& sig : build.CoreSignatures) {
            zeroMem.MapRange(sig.Addr, 16U, 0U);
        }
        for (const auto& sig : build.ExtraSignatures) {
            zeroMem.MapRange(sig.Addr, 16U, 0U);
        }
    }
    Require(ProbeEurV0CoopSignatures(zeroMem) == CoopSigProbe::Unreadable &&
                ProbeNsmb2CoopBuild(zeroMem).Status == CoopSigProbe::Unreadable &&
                ProbeNsmb2CoopBuild(zeroMem).Build == nullptr,
            "all-zero signature pages must report Unreadable");

    // Verify ALL 10 builds: exact match, single-bit fail-closed, partial retry, savestate-patched!
    for (const auto& build : kNsmb2CoopBuilds) {
        Require(FindNsmb2CoopBuild(build.Region) == &build &&
                    FindNsmb2CoopBuildByTitleId(build.TitleId) == &build,
                "Region and TitleId lookups must resolve exact Nsmb2CoopBuild");
        Require(FindNsmb2UiAddresses(build.Region) != nullptr,
                "Every co-op build must also have a verified UI address table");

        FakeGuestMemory regMem;
        regMem.WritableDataStart = build.Segments.DataAddress;
        PopulateCoopBuildSignatures(regMem, build);
        Require(VerifyAllCoopSignaturesForBuild(regMem, build),
                "VerifyAllCoopSignaturesForBuild must match complete 47-sig table");
        Require(ProbeCoopSignaturesForBuild(regMem, build) == CoopSigProbe::Matched,
                "ProbeCoopSignaturesForBuild must match complete 47-sig table");

        const auto multi = ProbeNsmb2CoopBuild(regMem);
        Require(multi.Status == CoopSigProbe::Matched && multi.Build == &build,
                "ProbeNsmb2CoopBuild must identify exact build among all 10 worldwide builds");

        // Partially mapped memory (first 20 sigs only) -> Unreadable (retry).
        FakeGuestMemory partialMem;
        for (size_t i = 0U; i < 20U; ++i) {
            const auto& sig = build.CoreSignatures[i];
            for (size_t w = 0U; w < sig.Words.size(); ++w) {
                partialMem.PutU32(sig.Addr + static_cast<uint32_t>(w * 4U), sig.Words[w]);
            }
        }
        Require(ProbeNsmb2CoopBuild(partialMem).Status == CoopSigProbe::Unreadable,
                "Partially mapped code.bin must report Unreadable and retry");

        // Single-bit mutation on any signature must report Mismatch (fail closed).
        FakeGuestMemory mutated = regMem;
        mutated.PutU32(build.CoreSignatures[10].Addr + 4U,
                       build.CoreSignatures[10].Words[1] ^ 1U);
        Require(ProbeCoopSignaturesForBuild(mutated, build) == CoopSigProbe::Mismatch &&
                    ProbeNsmb2CoopBuild(mutated).Status == CoopSigProbe::Mismatch &&
                    ProbeNsmb2CoopBuild(mutated).Build == nullptr,
                "1-bit signature mutation must fail closed with Mismatch on every build");

        // Patched hook slots (e.g. after savestate load) must still probe Matched!
        FakeGuestMemory patched = regMem;
        const auto& a = build.Addresses;
        patched.PutU32(a.RootTaskCalcVtableSlot, kCoopMainLoopPreHookPc);
        patched.PutU32(a.WipeMgrCalcVtableSlot, kCoopMidFramePreHookPc);
        patched.PutU32(a.TitleMatchBeginSlot, kCoopTitleMatchBeginPc);
        patched.PutU32(a.TitleMatchExecSlot, kCoopTitleMatchExecPc);
        patched.PutU32(a.TitleModeExecSlot, kCoopTitleModeExecPc);
        patched.PutU32(a.PlayerBodyCollideSlot, kCoopPlayerBodyCollideHookPc);
        patched.PutU32(a.PlayerAttackCollideSlot, kCoopPlayerAttackCollideHookPc);
        patched.PutU32(a.PlayerBubbleCollideSlot, kCoopPlayerBodyCollideHookPc);
        patched.PutU32(a.CoursePauseMainBeginSlot, kCoopCoursePauseMainBeginPc);
        patched.PutU32(a.CourseSceneExecVtableSlot, kCoopCamCourseExecPc);
        patched.PutU32(a.PlayerObjExecVtableSlot, kCoopCamPlayerExecPc);
        const auto patchedOutcome = ProbeNsmb2CoopBuild(patched);
        Require(patchedOutcome.Status == CoopSigProbe::Matched && patchedOutcome.Build == &build,
                "ProbeNsmb2CoopBuild must accept already-patched hook slots after savestate restore");
    }

    // Ambiguous dual-populated memory (impossible on real hardware) must fail closed!
    {
        FakeGuestMemory ambigMem;
        PopulateCoopBuildSignatures(ambigMem, kNsmb2CoopBuilds[0]); // EUR Std
        PopulateCoopBuildSignatures(ambigMem, kNsmb2CoopBuilds[5]); // EUR Special (disjoint addresses)
        const auto outcome = ProbeNsmb2CoopBuild(ambigMem);
        Require(outcome.Status == CoopSigProbe::Mismatch && outcome.Build == nullptr,
                "Ambiguous dual-build signature memory must fail closed with Mismatch");
    }
}

void TestHidTranslationAndStateMachine() {
    Require(HidToSeadControllerBits(1U << 0U) == kSeadBtnA, "A mapping");
    Require(HidToSeadControllerBits(1U << 1U) == kSeadBtnB, "B mapping");
    Require(HidToSeadControllerBits(1U << 2U) == kSeadBtnSelect, "Select mapping");
    Require(HidToSeadControllerBits(1U << 3U) == kSeadBtnStart, "Start mapping");
    Require(HidToSeadControllerBits(1U << 10U) == kSeadBtnX, "X mapping");
    Require(HidToSeadControllerBits(1U << 11U) == kSeadBtnY, "Y mapping");
    Require(HidToSeadControllerBits(1U << 9U) == kSeadBtnL, "L mapping");
    Require(HidToSeadControllerBits(1U << 8U) == kSeadBtnR, "R mapping");
    Require(HidToSeadControllerBits(1U << 14U) == kSeadBtnL, "ZL->L mapping");
    Require(HidToSeadControllerBits(1U << 15U) == kSeadBtnR, "ZR->R mapping");
    Require(HidToSeadControllerBits(1U << 4U) == 0x00080000U, "D-Pad Right mapping");
    Require(HidToSeadControllerBits(1U << 28U) == 0x00800000U, "C-Pad Right mapping");

    // Edge detection + deadzone + saturation + disconnect.
    Nsmb2CoopControllerState st{};
    UpdateControllerStateFromHid(st, true, true, (1U << 0U) | (1U << 9U), 20, -20, false, false);
    Require(st.Pad.Hold == (kSeadBtnA | kSeadBtnL) &&
                st.Pad.Trig == (kSeadBtnA | kSeadBtnL) &&
                st.Pad.Release == 0U,
            "Frame 1 hold/trig/release");
    Require(st.Pad.StickX == 0.0F && st.Pad.StickY == 0.0F,
            "Inner deadzone must clamp stick to 0");
    Require(!DetectChordRisingEdge(st.Pad.Hold, st.Pad.Trig, kSeadBubbleChord),
            "Single L must not trigger L+R bubble chord");

    // Frame 2: keep L, press R (completes L+R chord!), release A, full stick right.
    UpdateControllerStateFromHid(st, true, true, (1U << 9U) | (1U << 8U), 154, 0, false, false);
    Require(DetectChordRisingEdge(st.Pad.Hold, st.Pad.Trig, kSeadBubbleChord),
            "Pressing R while holding L must fire L+R chord rising edge");
    Require(st.Pad.Release == kSeadBtnA, "Releasing A must set Release bit");
    Require(std::fabs(st.Pad.StickX - 1.0F) < 1e-5F && std::fabs(st.Pad.StickY) < 1e-5F,
            "Full deflection stick must normalize to +1.0");

    // Frame 3: still holding L+R -> no second rising edge!
    UpdateControllerStateFromHid(st, true, true, (1U << 9U) | (1U << 8U), 0, 0, false, false);
    Require(!DetectChordRisingEdge(st.Pad.Hold, st.Pad.Trig, kSeadBubbleChord),
            "Held L+R must not repeat bubble chord rising edge");

    // Frame 4: disconnect -> neutral + clean release.
    UpdateControllerStateFromHid(st, true, false, 0xFFFFFFFFU, 154, 154, true, true);
    Require(st.Pad.Hold == 0U && st.Pad.Trig == 0U && st.Pad.Release == kSeadBubbleChord,
            "Disconnect must clear hold and emit release edge");

    // State machine transitions.
    Require(AdvanceBypassedNetState(kNetStateSolo, true, Nsmb2SceneId::TitleMenu) ==
                kNetStateCoopActive,
            "TitleMenu join -> 50");
    Require(AdvanceBypassedNetState(kNetStateSolo, true, Nsmb2SceneId::CourseSelect) ==
                kNetStateCoopActive,
            "CourseSelect join -> 50");
    Require(AdvanceBypassedNetState(kNetStatePauseSyncReq, true, Nsmb2SceneId::CourseSelect) ==
                kNetStateSyncPaused,
            "preDelete 32 -> 37");
    Require(AdvanceBypassedNetState(kNetStateResumeSyncReq, true, Nsmb2SceneId::Course) ==
                kNetStateCoopActive,
            "preCreate 39 -> 50");
    Require(AdvanceBypassedNetState(kNetStateCoopActive, false, Nsmb2SceneId::Course) ==
                kNetStateCoopActive &&
                AdvanceBypassedNetState(kNetStateCoopActive, false, Nsmb2SceneId::CourseIn) ==
                    kNetStateCoopActive,
            "Course / CourseIn must never drop mState mid-course");
    Require(AdvanceBypassedNetState(kNetStateCoopActive, false, Nsmb2SceneId::CourseSelect) ==
                kNetStateSolo,
            "CourseSelect with P2 gone -> 0");
    Require(AdvanceBypassedNetState(kNetStateDisconnectHost, true, Nsmb2SceneId::CourseSelect) ==
                kNetStateSolo &&
                AdvanceBypassedNetState(kNetStateDisconnectClient, true, Nsmb2SceneId::GameOver) ==
                    kNetStateSolo &&
                AdvanceBypassedNetState(kNetStateDisconnectForce, true, Nsmb2SceneId::TitleMenu) ==
                    kNetStateSolo,
            "Disconnect states 51/53/54 must reset to 0 in 1 frame");
}

void TestEndToEndCoopHooks() {
    using Off = Nsmb2CoopOffsets;
    constexpr auto kAddr = kEurV0CoopAddresses;

    // 1. Settings rows + Switch 2P Npad player cap verification.
    StarboardTitle::RegisterTitleHooks();
    const auto& titleHooks = StarboardCtr::GetTitleHooks();
    Require(titleHooks.Settings.Rows.size() == 13U &&
                titleHooks.Settings.Rows[0].Key == "reserve_item_button" &&
                titleHooks.Settings.Rows[0].File == "reserve_item_button" &&
                titleHooks.Settings.Rows[0].EnvVar == "NSMB2_RESERVE_ITEM_BUTTON" &&
                titleHooks.Settings.Rows[0].Label == "Reserve item button" &&
                titleHooks.Settings.Rows[0].Category == "Controls" &&
                titleHooks.Settings.Rows[0].SubPage == nullptr &&
                titleHooks.Settings.Rows[0].Options.size() == 4U &&
                titleHooks.Settings.Rows[0].Options[0].Name == "D-Pad Up" &&
                !titleHooks.Settings.Rows[0].Options[0].FileValue.has_value() &&
                titleHooks.Settings.Rows[0].Options[1].Name == "Stick Up" &&
                titleHooks.Settings.Rows[0].Options[1].FileValue == "stick_up" &&
                titleHooks.Settings.Rows[0].Options[2].Name == "Minus" &&
                titleHooks.Settings.Rows[0].Options[2].FileValue == "minus" &&
                titleHooks.Settings.Rows[0].Options[3].Name == "R3" &&
                titleHooks.Settings.Rows[0].Options[3].FileValue == "r3" &&
                titleHooks.Settings.Rows[0].Label.find('&') == std::string_view::npos &&
                titleHooks.Settings.Rows[0].Description.find('&') == std::string_view::npos &&
                titleHooks.Settings.Rows[1].Key == "coop_enabled" &&
                titleHooks.Settings.Rows[1].Category == "Controls" &&
                titleHooks.Settings.Rows[2].Key == "coop_camera" &&
                titleHooks.Settings.Rows[2].File == "coop_camera" &&
                titleHooks.Settings.Rows[2].EnvVar == "NSMB2_COOP_CAMERA" &&
                titleHooks.Settings.Rows[2].Label == "Co-op camera" &&
                titleHooks.Settings.Rows[2].Category == "Controls" &&
                titleHooks.Settings.Rows[2].Options.size() == 2U &&
                titleHooks.Settings.Rows[2].Options[0].Name == "Classic" &&
                titleHooks.Settings.Rows[2].Options[0].FileValue == "0" &&
                titleHooks.Settings.Rows[2].Options[1].Name == "Dynamic" &&
                !titleHooks.Settings.Rows[2].Options[1].FileValue.has_value() &&
                titleHooks.Settings.Rows[3].Key == "coop_player_collision" &&
                titleHooks.Settings.Rows[3].File == "coop_player_collision" &&
                titleHooks.Settings.Rows[3].EnvVar == "NSMB2_COOP_PLAYER_COLLISION" &&
                titleHooks.Settings.Rows[3].Label == "Player collision" &&
                titleHooks.Settings.Rows[3].Category == "Controls" &&
                titleHooks.Settings.Rows[3].Options.size() == 2U &&
                titleHooks.Settings.Rows[3].Options[0].Name == "Off" &&
                titleHooks.Settings.Rows[3].Options[0].FileValue == "0" &&
                titleHooks.Settings.Rows[3].Options[1].Name == "On" &&
                !titleHooks.Settings.Rows[3].Options[1].FileValue.has_value() &&
                titleHooks.Settings.Rows[4].Key == "camera_distance" &&
                titleHooks.Settings.Rows[4].File == "camera_distance" &&
                titleHooks.Settings.Rows[4].EnvVar == "NSMB2_CAMERA_DISTANCE" &&
                titleHooks.Settings.Rows[4].Label == "Camera distance" &&
                titleHooks.Settings.Rows[4].Category == "Display" &&
                titleHooks.Settings.Rows[4].SubPage == nullptr &&
                titleHooks.Settings.Rows[4].Options.size() == 3U &&
                titleHooks.Settings.Rows[4].Options[0].Name == "Normal" &&
                !titleHooks.Settings.Rows[4].Options[0].FileValue.has_value() &&
                titleHooks.Settings.Rows[4].Options[1].Name == "Far" &&
                titleHooks.Settings.Rows[4].Options[1].FileValue == "far" &&
                titleHooks.Settings.Rows[4].Options[2].Name == "Very far" &&
                titleHooks.Settings.Rows[4].Options[2].FileValue == "very_far" &&
                titleHooks.Settings.Rows[4].Description.find('&') == std::string_view::npos,
            "NSMB2 Settings provider must expose 4 Controls rows, Camera distance, and 8 per-element HUD toggles");
    {
        const std::array<std::string_view, 8U> kExpectedHudKeys = {
            "hud_show_lives", "hud_show_star_coins", "hud_show_coins", "hud_show_timer",
            "hud_show_score", "hud_show_reserve_item", "hud_show_p_meter", "hud_show_world_map",
        };
        for (size_t i = 0U; i < kExpectedHudKeys.size(); ++i) {
            const auto& row = titleHooks.Settings.Rows[5U + i];
            Require(row.Key == kExpectedHudKeys[i] && row.File == kExpectedHudKeys[i] &&
                        row.Category == "Display" &&
                        row.SubPage != nullptr && std::string_view(row.SubPage) == "HUD" &&
                        row.DefaultOn && row.Options.empty() &&
                        !row.Label.empty() && !row.Description.empty() &&
                        row.Label.find('&') == std::string_view::npos &&
                        row.Description.find('&') == std::string_view::npos,
                    "Each per-element HUD toggle must default On in Display -> HUD sub-page with zero ampersands");
        }
        Require(titleHooks.Settings.CategoryStyles.empty(),
                "NSMB2 Settings provider must not register a separate top-level HUD sidebar tab");
    }
    Require(titleHooks.Settings.Rows[2].Description.find("Dynamic") != std::string_view::npos &&
                titleHooks.Settings.Rows[2].Description.find("Classic") != std::string_view::npos &&
                titleHooks.Settings.Rows[2].Label.find('&') == std::string_view::npos &&
                titleHooks.Settings.Rows[2].Description.find('&') == std::string_view::npos,
            "Co-op camera label and footer description must explain Dynamic vs Classic with zero ampersands");
    Require(titleHooks.Settings.Rows[3].Description.find("vanilla") != std::string_view::npos &&
                titleHooks.Settings.Rows[3].Description.find("Wonder") != std::string_view::npos,
            "Player collision footer description must explain vanilla NSMB bumping vs Super Mario Bros. Wonder pass-through");
    Require(titleHooks.Settings.Rows[3].Label.find('&') == std::string_view::npos &&
                titleHooks.Settings.Rows[3].Description.find('&') == std::string_view::npos,
            "Player collision label and description must contain zero ampersands");
    Require(StarboardCtr::CoopSupportedNpadPlayers(0U) == 2U &&
                StarboardCtr::CoopSupportedNpadPlayers(1U) == 2U,
            "CoopSupportedNpadPlayers must cap Switch pairing to 2 players (default & 2P co-op)");

    // 2. Unsupported build must never patch any vtable slot.
    {
        FakeGuestMemory badMem;
        PopulateEurV0Signatures(badMem);
        badMem.PutU32(kEurV0CoopSignatures[4].Addr, 0xDEADBEEFU);
        Nsmb2CoopHooks coop;
        coop.SetEnabled(true);
        Require(coop.Update(badMem), "Unsupported detection should report state change");
        Require(coop.Support() == Nsmb2CoopHooks::BuildSupport::Unsupported &&
                    !coop.HooksPatched() && !coop.GetStats().TitleMatchPatched &&
                    coop.WantExtraPorts() == 0U && !coop.ShouldUpdate(),
                "Unsupported build must safely disable co-op and request 0 extra ports");
        Require(badMem.GetU32(kAddr.RootTaskCalcVtableSlot) == kAddr.RootTaskCalcOrigPc &&
                    badMem.GetU32(kAddr.WipeMgrCalcVtableSlot) == kAddr.WipeMgrCalcOrigPc &&
                    badMem.GetU32(kAddr.TitleMatchBeginSlot) == kAddr.TitleMatchBeginOrigPc,
                "Unsupported build must leave all .rodata slots unmodified");
    }

    // 3. Full verified EUR v0 guest RAM layout.
    FakeGuestMemory mem;
    PopulateEurV0Signatures(mem);

    constexpr uint32_t kNetMgrAddr    = 0x14001000U;
    constexpr uint32_t kErrMgrAddr    = 0x14001200U;
    constexpr uint32_t kFlagMgrAddr   = 0x14001400U;
    constexpr uint32_t kNetDataAddr   = 0x14001600U;
    constexpr uint32_t kPlayerMgrAddr = 0x14001A00U;
    constexpr uint32_t kInputMgrAddr  = 0x14001B00U;
    constexpr uint32_t kWipeTopAddr   = 0x14001C00U;
    constexpr uint32_t kWipeBotAddr   = 0x14001D00U;
    constexpr uint32_t kTitleScene    = 0x14002000U;
    constexpr uint32_t kTitleVtable   = 0x14002200U;
    constexpr uint32_t kChangeStateFn = 0x0024B000U;

    mem.MapRange(kNetMgrAddr, 0x80U, 0U);
    mem.MapRange(kErrMgrAddr, 0x80U, 0U);
    mem.MapRange(kFlagMgrAddr, 0x40U, 0U);
    mem.MapRange(kNetDataAddr, 0x200U, 0U);
    mem.MapRange(kPlayerMgrAddr, 0x80U, 0U);
    mem.MapRange(kInputMgrAddr, 0x340U, 0U);
    mem.MapRange(kWipeTopAddr, 0x40U, 0U);
    mem.MapRange(kWipeBotAddr, 0x40U, 0U);
    mem.MapRange(kTitleScene, 0x40U, 0U);
    mem.MapRange(kTitleVtable, 0x80U, 0U);
    mem.MapRange(kAddr.SceneMgrStateAddr, 0x20U, 0U);
    mem.MapRange(kAddr.SyncedPadP1Addr, 40U, 0U);

    mem.PutU32(kAddr.NetGameMgrPtr, kNetMgrAddr);
    mem.PutU32(kAddr.NetGameErrMgrPtr, kErrMgrAddr);
    mem.PutU32(kAddr.NetGameFlagMgrPtr, kFlagMgrAddr);
    mem.PutU32(kAddr.NetGameDataPtr, kNetDataAddr);
    mem.PutU32(kAddr.PlayerMgrPtr, kPlayerMgrAddr);
    mem.PutU32(kAddr.PlayerInputMgrPtr, kInputMgrAddr);
    mem.PutU32(kAddr.WipeMgrTopPtr, kWipeTopAddr);
    mem.PutU32(kAddr.WipeMgrBottomPtr, kWipeBotAddr);
    mem.PutU32(kTitleScene, kTitleVtable);
    mem.PutU32(kTitleVtable + 0x48U, kChangeStateFn);

    // Seed dirty error flags on dNetGameErrMgr & paused flag on dNetGameFlagMgr.
    mem.PutU32(kErrMgrAddr + Off::kErrMgrRes0, 0xC8A01234U);
    mem.PutU32(kErrMgrAddr + Off::kErrMgrState, 3U);
    mem.PutU8(kErrMgrAddr + Off::kErrMgrFlag1, 1U);
    mem.PutU8(kErrMgrAddr + Off::kErrMgrFlag3, 1U);
    mem.PutU32(kFlagMgrAddr + Off::kFlagMgrNetPaused, 1U);

    StarboardCtr::CoopPortInput mockP2{};
    bool mockP1Zr = false;
    bool mockP1Zl = false;
    bool mockP1Paused = false;
    Nsmb2CoopHooks coop;
    coop.SetPort1Source(
        [](void* ctx) noexcept { return *static_cast<StarboardCtr::CoopPortInput*>(ctx); },
        &mockP2);
    coop.SetP1ZrSource(
        [](void* ctx) noexcept { return *static_cast<bool*>(ctx); },
        &mockP1Zr);
    coop.SetP1ZlSource(
        [](void* ctx) noexcept { return *static_cast<bool*>(ctx); },
        &mockP1Zl);
    coop.SetP1CoursePausedSource(
        [](void* ctx) noexcept { return *static_cast<bool*>(ctx); },
        &mockP1Paused);

    // 3a. With Co-op OFF: Title Menu "Co-op Play" redirect & WipeMgr (1P shoulder
    //     Reserve Item shortcut) ARE patched, while RootTask stays UNPATCHED.
    Require(coop.Update(mem), "EUR v0 probe should succeed");
    Require(coop.Support() == Nsmb2CoopHooks::BuildSupport::Supported &&
                coop.GetStats().TitleMatchPatched && coop.GetStats().WipeMgrPatched &&
                !coop.GetStats().RootTaskPatched && !coop.HooksPatched() &&
                coop.WantExtraPorts() == 0U,
            "Co-op OFF must patch TitleMenu + WipeMgr while leaving RootTask untouched");
    Require(mem.GetU32(kAddr.TitleMatchBeginSlot) == kCoopTitleMatchBeginPc &&
                mem.GetU32(kAddr.TitleMatchExecSlot) == kCoopTitleMatchExecPc &&
                mem.GetU32(kAddr.WipeMgrCalcVtableSlot) == kCoopMidFramePreHookPc &&
                mem.GetU32(kAddr.RootTaskCalcVtableSlot) == kAddr.RootTaskCalcOrigPc,
            "Vtable slot words must match Co-op OFF policy");

    // 3a-bis. 1P Solo shoulder controls:
    //   - World Map: L/ZL pan left (kSeadBtnL) & R/ZR pan right (kSeadBtnR), zero Jump!
    //   - ScCourse (active gameplay): L/R/ZR mirror kSeadBtnA (Jump / Wall Jump /
    //     Swim / Raccoon Flutter) on BOTH ground AND air with crisp Release edges!
    //   - ScCourse (paused): L/R/ZR NEVER inject Jump/Confirm onto Pause menu!
    //   - ScCourse ZL: NEVER leaks kSeadBtnL or kSeadBtnA (dedicated Reserve Item)!
    uint32_t regs[16]{};
    regs[13] = 0x0FF00000U;
    StarboardCtr::TitleCheatGuestState st{regs};
    uint32_t nextPc = 0U;
    constexpr uint32_t kP1ObjAddr = 0x14100000U;
    mem.MapRange(kP1ObjAddr, 0x1200U, 0U);
    mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 0U, kP1ObjAddr);

    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, kSeadBtnR);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, kSeadBtnR);
    regs[0] = kWipeTopAddr;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.WipeMgrCalcOrigPc && mem.GetU8(kInputMgrAddr + 0x319U) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnA) == 0U,
            "World Map R press must stay pure World Switch (no Jump or Reserve Item)");

    // World Map ZL -> kSeadBtnL (pan left, no Jump).
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mockP1Zl = true;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnL) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) & kSeadBtnL) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnA) == 0U,
            "World Map P1 ZL must mirror cleanly to kSeadBtnL (pan left, zero Jump)");
    mockP1Zl = false;
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    (void)coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc); // release ZL

    // ScCourse: L / R / ZR keep native NSMB2 Spin/Twirl (NEVER inject kSeadBtnA ground jump!),
    // while ZL injects kSeadBtnDown (Ground Pound in mid-air / Crouch on ground)!
    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::Course));
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, kSeadBtnR);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, kSeadBtnR);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x10U, 0U);
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.WipeMgrCalcOrigPc && mem.GetU8(kInputMgrAddr + 0x319U) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnR) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnA) == 0U,
            "1P ScCourse R press must keep native Spin/Twirl without injecting kSeadBtnA jump");

    // ZL in ScCourse (not paused) -> kSeadBtnDown (Ground Pound / Crouch), NEVER kSeadBtnL or Jump!
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x10U, 0U);
    mockP1Zl = true;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnDown) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) & kSeadBtnDown) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & (kSeadBtnL | kSeadBtnA)) == 0U,
            "ScCourse P1 ZL must mirror cleanly to kSeadBtnDown (Ground Pound / Crouch)");
    // Releasing ZL emits clean kSeadBtnDown Release edge!
    mockP1Zl = false;
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x10U, 0U);
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnDown) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x10U) & kSeadBtnDown) != 0U,
            "Releasing P1 ZL in ScCourse must emit clean kSeadBtnDown Release edge");

    // Paused in ScCourse: ZL must NOT inject kSeadBtnDown (never moves Pause cursor)!
    mockP1Paused = true;
    mockP1Zl = true;
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x10U, 0U);
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & (kSeadBtnDown | kSeadBtnA)) == 0U,
            "Paused ScCourse must never inject kSeadBtnDown or kSeadBtnA from ZL");
    mockP1Zl = false;
    mockP1Paused = false;

    // 3a-ter. P1 live ZR -> kSeadBtnR mirroring works in 1P solo on BOTH
    //         World Map (World Next) and Course (native Spin / Twirl, zero kSeadBtnA)!
    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    mockP1Zr = true;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnR) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) & kSeadBtnR) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnA) == 0U,
            "P1 ZR on World Map mirrors cleanly to kSeadBtnR World Next");
    mockP1Zr = false;
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    (void)coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc); // release ZR

    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::Course));
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mockP1Zr = true;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnR) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) & kSeadBtnR) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnA) == 0U,
            "P1 ZR in ScCourse mirrors cleanly to native kSeadBtnR Spin/Twirl (never kSeadBtnA jump)");
    mockP1Zr = false;
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    (void)coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc); // release ZR
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x10U, 0U);

    // 3b. Native Switch 2-Controller Co-op Pairing Flow on Title Menu:
    //     - If < 2 controllers linked, TitleMatchFinish requests Controller Applet!
    //     - If user cancels applet -> cleanly returns to State_TitleModeSelect (0x0061BB38)!
    //     - If user confirms applet (or 2 controllers already linked) -> immediately
    //       enables 2P Co-op and transitions to State_FileSelect (0x0061BB58)!
    bool mockTwoLinked = false;
    coop.SetTwoControllersLinkedSource(
        [](void* ctx) noexcept -> bool { return *static_cast<const bool*>(ctx); },
        &mockTwoLinked);

    constexpr uint32_t kTitleLayout       = 0x14002400U;
    constexpr uint32_t kTitleLayoutVtable = 0x14002500U;
    constexpr uint32_t kTitleLayoutClose  = 0x00363100U;
    mem.MapRange(kTitleLayout, 0x40U, 0U);
    mem.MapRange(kTitleLayoutVtable, 0x80U, 0U);
    mem.PutU32(kAddr.TitleModeLayoutPtr, kTitleLayout);
    mem.PutU32(kTitleLayout, kTitleLayoutVtable);
    mem.PutU32(kTitleLayoutVtable + 0x5CU, kTitleLayoutClose);

    regs[0] = kTitleScene;
    regs[13] = 0x0FFFF000U;
    regs[14] = 0x0024AA00U;
    Require(coop.ExecuteHook(kCoopTitleMatchBeginPc, st, mem, &nextPc) &&
                nextPc == kTitleLayoutClose && regs[0] == kTitleLayout &&
                regs[14] == 0x0024AA00U,
            "TitleMatchBegin must tail-call TitleModeSelectLayout->vtable[+0x5C] close");

    // Frame 1: ModeSelect still animating out (curState != State_Closed) -> stay in state!
    regs[0] = kTitleScene;
    regs[14] = 0x0024AA00U;
    Require(coop.ExecuteHook(kCoopTitleMatchExecPc, st, mem, &nextPc) &&
                nextPc == kAddr.TitleLayoutTickPc && regs[0] == kTitleLayout &&
                regs[14] == kCoopTitleMatchCheckPc,
            "TitleMatchExec must call TitleLayoutTick(layout)");
    Require(coop.ExecuteHook(kCoopTitleMatchCheckPc, st, mem, &nextPc) &&
                nextPc == kAddr.TitleLayoutStateIdFnPc && regs[0] == kTitleLayout + 0x18U &&
                regs[14] == kCoopTitleMatchFinishPc,
            "TitleMatchCheck must call StateMgr::getCurrentStateId(layout + 0x18)");
    regs[0] = 0x00628BFCU; // State_Open / still closing
    Require(coop.ExecuteHook(kCoopTitleMatchFinishPc, st, mem, &nextPc) &&
                nextPc == 0x0024AA00U && !coop.Enabled() &&
                coop.GetStats().TitleCoopRedirects == 0U,
            "TitleMatchFinish must wait while ModeSelect out-animation is still playing");

    // Frame 2: ModeSelect closed with < 2 controllers linked -> requests Switch Controller Applet!
    regs[0] = kTitleScene;
    regs[14] = 0x0024AA00U;
    Require(coop.ExecuteHook(kCoopTitleMatchExecPc, st, mem, &nextPc) &&
                nextPc == kAddr.TitleLayoutTickPc,
            "Second TitleMatchExec must tick layout");
    Require(coop.ExecuteHook(kCoopTitleMatchCheckPc, st, mem, &nextPc) &&
                nextPc == kAddr.TitleLayoutStateIdFnPc,
            "Second TitleMatchCheck must query StateMgr::getCurrentStateId");
    regs[0] = kAddr.TitleLayoutClosedStateId; // State_Closed!
    Require(coop.ExecuteHook(kCoopTitleMatchFinishPc, st, mem, &nextPc) &&
                nextPc == 0x0024AA00U &&
                coop.CurrentPairingState() == Nsmb2CoopHooks::PairingState::Requested &&
                !coop.Enabled(),
            "With < 2 controllers linked, TitleMatchFinish must request Controller Support Applet");

    // User cancels Controller Applet -> cleanly returns to State_TitleModeSelect (0x0061BB38)!
    coop.CompletePairing(false);
    regs[0] = kTitleScene;
    regs[14] = 0x0024AA00U;
    Require(coop.ExecuteHook(kCoopTitleMatchExecPc, st, mem, &nextPc), "Cancel Exec");
    Require(coop.ExecuteHook(kCoopTitleMatchCheckPc, st, mem, &nextPc), "Cancel Check");
    regs[0] = kAddr.TitleLayoutClosedStateId;
    Require(coop.ExecuteHook(kCoopTitleMatchFinishPc, st, mem, &nextPc) &&
                nextPc == kChangeStateFn && regs[0] == kTitleScene &&
                regs[1] == kAddr.TitleModeSelectStateAddr && !coop.Enabled() &&
                coop.GetStats().TitleCoopCancellations == 1U,
            "Cancelling Controller Applet must return cleanly to State_TitleModeSelect (0x0061BB38)");

    // User clicks Co-op Play again and links 2 controllers -> immediate File Select + Co-op armed!
    mockTwoLinked = true;
    regs[0] = kTitleScene;
    regs[14] = 0x0024AA00U;
    Require(coop.ExecuteHook(kCoopTitleMatchExecPc, st, mem, &nextPc), "Confirm Exec");
    Require(coop.ExecuteHook(kCoopTitleMatchCheckPc, st, mem, &nextPc), "Confirm Check");
    regs[0] = kAddr.TitleLayoutClosedStateId;
    Require(coop.ExecuteHook(kCoopTitleMatchFinishPc, st, mem, &nextPc) &&
                nextPc == kChangeStateFn && regs[0] == kTitleScene &&
                regs[1] == kAddr.TitleFileSelectStateAddr && regs[14] == 0x0024AA00U,
            "With 2 controllers linked, TitleMatchFinish must transition cleanly to State_FileSelect");
    Require(coop.Enabled() && coop.TitleCoopSelected() &&
                coop.WantExtraPorts() == 0U && coop.GetStats().TitleCoopRedirects == 1U,
            "TitleMatchFinish arms 2P Co-op seamlessly with WantExtraPorts==0 (zero L+R corner toast)");

    // Returning to TitleModeSelect clears TitleCoopSelected back to solo, then re-arm for 3c..3h.
    coop.NotifyTitleModeSelectVisible();
    Require(!coop.Enabled() && !coop.TitleCoopSelected(),
            "Returning to TitleModeSelect must clear TitleCoopSelected so Solo Play stays 1P");
    regs[0] = kTitleScene;
    regs[14] = 0x0024AA00U;
    Require(coop.ExecuteHook(kCoopTitleMatchExecPc, st, mem, &nextPc), "Rearm Exec");
    Require(coop.ExecuteHook(kCoopTitleMatchCheckPc, st, mem, &nextPc), "Rearm Check");
    regs[0] = kAddr.TitleLayoutClosedStateId;
    Require(coop.ExecuteHook(kCoopTitleMatchFinishPc, st, mem, &nextPc) &&
                coop.Enabled() && coop.TitleCoopSelected(),
            "Re-selecting Co-op Play with 2 linked controllers re-arms 2P Co-op");

    // 3b-solo. Solo Play 1P Controller Picker Applet when 2+ controllers are connected:
    //   - 0 or 1 controller -> ShouldPromptSoloControllerPicker == false & instant passthrough!
    //   - 2+ controllers + Solo Play (choice == 5, finished == 1) -> requests 1P picker!
    //   - Cancel -> cleanly returns to State_TitleModeSelect (0x0061BB38).
    //   - Confirm -> enters State_FileSelect (0x0061BB58) without arming 2P co-op.
    {
        Require(!ShouldPromptSoloControllerPicker(0U) && !ShouldPromptSoloControllerPicker(1U) &&
                    ShouldPromptSoloControllerPicker(2U) && ShouldPromptSoloControllerPicker(3U) &&
                    ShouldPromptSoloControllerPicker(8U),
                "ShouldPromptSoloControllerPicker must return true iff >= 2 controllers connected");
        Require(coop.GetStats().TitleModePatched &&
                    mem.GetU32(kAddr.TitleModeExecSlot) == kCoopTitleModeExecPc,
                "State_TitleModeSelect::exec slot must be patched on verified EUR v0");

        uint32_t mockCtrlCount = 1U;
        coop.SetConnectedControllerCountSource(
            [](void* ctx) noexcept -> uint32_t { return *static_cast<const uint32_t*>(ctx); },
            &mockCtrlCount);

        constexpr uint32_t kModeCtrl       = 0x14002600U;
        constexpr uint32_t kModeCtrlVtable = 0x14002700U;
        constexpr uint32_t kModeCtrlTickFn = 0x00371CA0U;
        mem.MapRange(kModeCtrl, 0x40U, 0U);
        mem.MapRange(kModeCtrlVtable, 0x60U, 0U);
        mem.PutU32(kTitleScene + 0x40U, kModeCtrl);
        mem.PutU32(kModeCtrl, kModeCtrlVtable);
        mem.PutU32(kModeCtrlVtable + 0x38U, kModeCtrlTickFn);

        // 1 controller connected -> zero-friction direct passthrough to vanilla 0x0024A6C8!
        regs[0] = kTitleScene;
        regs[13] = 0x0FFFF000U;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == kAddr.TitleModeExecOrigPc &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Idle,
                "With 1 controller connected, Solo Play skips controller picker cleanly");

        // 2 controllers connected, still animating out (finished == 0) -> stay in state!
        mockCtrlCount = 2U;
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == kModeCtrlTickFn && regs[0] == kModeCtrl &&
                    regs[14] == kCoopTitleModeTickDonePc,
                "With 2+ controllers, TitleModeExec calls ctrl->vtable[+0x38]");
        regs[0] = 5U; // choice = Solo Play
        Require(coop.ExecuteHook(kCoopTitleModeTickDonePc, st, mem, &nextPc) &&
                    nextPc == kAddr.TitleModeIsFinishedPc && regs[0] == kModeCtrl &&
                    regs[14] == kCoopTitleModeFinishPc,
                "TitleModeTickDone calls isFinished(ctrl)");
        regs[0] = 0U; // not finished yet
        Require(coop.ExecuteHook(kCoopTitleModeFinishPc, st, mem, &nextPc) &&
                    nextPc == 0x0024AB00U &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Idle,
                "TitleModeFinish waits while ModeSelect animation is still running");

        // 2 controllers connected, Options (choice == 8, finished == 1) -> straight to Options!
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc), "Options Exec");
        regs[0] = 8U;
        Require(coop.ExecuteHook(kCoopTitleModeTickDonePc, st, mem, &nextPc), "Options TickDone");
        regs[0] = 1U;
        Require(coop.ExecuteHook(kCoopTitleModeFinishPc, st, mem, &nextPc) &&
                    nextPc == kChangeStateFn && regs[1] == kAddr.TitleOptionStateAddr &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Idle,
                "Options choice with 2+ controllers transitions straight to State_Option without picker");

        // 2 controllers connected, Solo Play (choice == 5, finished == 1) -> requests 1P picker!
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc), "Solo Exec");
        regs[0] = 5U;
        Require(coop.ExecuteHook(kCoopTitleModeTickDonePc, st, mem, &nextPc), "Solo TickDone");
        regs[0] = 1U;
        Require(coop.ExecuteHook(kCoopTitleModeFinishPc, st, mem, &nextPc) &&
                    nextPc == 0x0024AB00U &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Requested &&
                    coop.GetStats().TitleSoloPickerPrompts == 1U,
                "Solo Play with 2+ controllers requests 1-player Controller Support Applet");

        // While Requested, guest pauses cleanly on origLr.
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == 0x0024AB00U,
                "While 1P picker is open, TitleModeExec holds cleanly");

        // User cancels 1P picker -> cleanly returns to State_TitleModeSelect (0x0061BB38)!
        coop.CompleteSoloPairing(false);
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == kChangeStateFn && regs[0] == kTitleScene &&
                    regs[1] == kAddr.TitleModeSelectStateAddr &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Idle &&
                    coop.GetStats().TitleSoloPickerCancellations == 1U,
                "Cancelling 1P picker cleanly returns to State_TitleModeSelect");

        // User selects Solo Play again and confirms 1P picker -> enters State_FileSelect!
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc), "Solo2 Exec");
        regs[0] = 5U;
        Require(coop.ExecuteHook(kCoopTitleModeTickDonePc, st, mem, &nextPc), "Solo2 TickDone");
        regs[0] = 1U;
        Require(coop.ExecuteHook(kCoopTitleModeFinishPc, st, mem, &nextPc) &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Requested,
                "Second Solo Play with 2+ controllers requests 1P picker");
        coop.CompleteSoloPairing(true);
        regs[0] = kTitleScene;
        regs[14] = 0x0024AB00U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == kChangeStateFn && regs[0] == kTitleScene &&
                    regs[1] == kAddr.TitleFileSelectStateAddr &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Idle &&
                    coop.GetStats().TitleSoloPickerConfirms == 1U,
                "Confirming 1P picker enters State_FileSelect cleanly");
        coop.SetConnectedControllerCountSource(nullptr, nullptr);
    }

    // Next Update() patches RootTask::calc and WipeMgr::calc.
    Require(coop.Update(mem) && coop.HooksPatched(),
            "Enabling Co-op must patch RootTask::calc and WipeMgr::calc");
    Require(mem.GetU32(kAddr.RootTaskCalcVtableSlot) == kCoopMainLoopPreHookPc &&
                mem.GetU32(kAddr.WipeMgrCalcVtableSlot) == kCoopMidFramePreHookPc,
            "RootTask & WipeMgr vtable slots must hold synthetic hook PCs");

    // 3b-bis. Even on TitleMenu BEFORE P2 presses L+R (mockP2.Joined == false),
    //         TitleCoopSelected immediately arms dNetGameMgr::mState = 50 so Luigi
    //         ALWAYS spawns on Course 1!
    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::TitleMenu));
    mockP2.Joined = false;
    regs[0] = 0x14009000U;
    regs[14] = 0x00130000U;
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive,
            "TitleCoopSelected must arm dNetGameMgr::mState=50 immediately on TitleMenu before Course entry");
    // Reset to Solo to exercise 3c World Map activation cleanly.
    mem.PutU32(kNetMgrAddr + Off::kNetMgrState, kNetStateSolo);

    // 3c. World Map (CourseSelect=18) + P2 joined -> Hook 1 enters state 50, Host mode,
    //     clears ErrMgr & FlagMgr, temporarily clears mHidSyncState=0 for solo P1 update.
    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    mockP2.Joined = true;
    mockP2.Connected = true;
    mockP2.GuestButtons = (1U << 0U) | (1U << 4U); // A + D-Pad Right
    mockP2.CirclePadX = 154;
    mockP2.CirclePadY = 0;

    regs[0] = 0x14009000U;
    regs[14] = 0x00130000U;
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.RootTaskCalcOrigPc,
            "Hook 1 must execute and branch to RootTask::calc");
    Require(mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive &&
                mem.GetU8(kNetMgrAddr + Off::kNetMgrIsClient) == 0U &&
                mem.GetU8(kNetMgrAddr + Off::kNetMgrHidSyncActive) == 0U &&
                mem.GetU8(kNetMgrAddr + Off::kNetMgrHidSyncState) == kHidSyncStateIdle &&
                mem.GetU8(kNetMgrAddr + Off::kNetMgrStarted) == 1U,
            "Hook 1 must set Host state 50 with HidSync disabled and mHidSyncState=0");
    Require(mem.GetU32(kErrMgrAddr + Off::kErrMgrRes0) == 0U &&
                mem.GetU32(kErrMgrAddr + Off::kErrMgrState) == 0U &&
                mem.GetU8(kErrMgrAddr + Off::kErrMgrFlag1) == 0U &&
                mem.GetU8(kErrMgrAddr + Off::kErrMgrFlag3) == 0U &&
                mem.GetU32(kFlagMgrAddr + Off::kFlagMgrNetPaused) == 0U,
            "Hook 1 must zero all dNetGameErrMgr error fields and dNetGameFlagMgr pause flag");

    // 3d. Hook 2 on WipeMgr::sBottom must pass through untouched!
    regs[0] = kWipeBotAddr;
    regs[1] = 0x11111111U;
    regs[14] = 0x001376D0U;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.WipeMgrCalcOrigPc,
            "Hook 2 on WipeMgr::sBottom must passthrough directly to WipeMgr::calc");
    Require(mem.GetU8(kNetMgrAddr + Off::kNetMgrHidSyncState) == kHidSyncStateIdle,
            "WipeMgr::sBottom passthrough must not consume pending mid-frame sync");

    // 3e. Hook 2 on WipeMgr::sTop restores mHidSyncState=5, writes SyncedPad[1],
    //     and calls dNetGameData::packLocalPacket(netData) via GuestCallChain!
    regs[0] = kWipeTopAddr;
    regs[1] = 0x22222222U;
    regs[2] = 0x33333333U;
    regs[13] = 0x0FF00000U;
    regs[14] = 0x001376BCU;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.NetGameDataPackLocalPc &&
                regs[0] == kNetDataAddr && regs[14] == kCoopPackPacketPostPc,
            "Hook 2 on WipeMgr::sTop must invoke packLocalPacket(netData) via GuestCallChain");
    Require(mem.GetU8(kNetMgrAddr + Off::kNetMgrHidSyncState) == kHidSyncStateReady,
            "Hook 2 must restore mHidSyncState=5 (isSyncReady == 1)");
    Require(mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) == (kSeadBtnA | 0x00080000U) &&
                mem.GetU32(kAddr.SyncedPadP2Addr + 0x0CU) == (kSeadBtnA | 0x00080000U) &&
                std::fabs(std::bit_cast<float>(mem.GetU32(kAddr.SyncedPadP2Addr + 0x00U)) - 1.0F) <
                    1e-5F,
            "Hook 2 must inject calibrated P2 SyncedPad[1] at 0x0069C7C4");

    // Simulate dNetGameData::packLocalPacket writing 64B into localPacket (+0xD8),
    // including P1 touchscreen Reserve Item (byte 4 = 1) and barrier byte (byte 6 = 21).
    for (uint32_t b = 0U; b < Off::kNetPacketSize; ++b) {
        mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + b, static_cast<uint8_t>(0xA0U + b));
    }
    mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + Off::kPktOffReserveItem, 1U);
    mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + Off::kPktOffBubble, 0U);
    mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + Off::kPktOffBarrier, 21U);

    // Return to kCoopPackPacketPostPc -> mirrors packet + restores WipeMgr::calc args!
    Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc) &&
                nextPc == kAddr.WipeMgrCalcOrigPc &&
                regs[0] == kWipeTopAddr && regs[1] == 0x22222222U &&
                regs[2] == 0x33333333U && regs[13] == 0x0FF00000U && regs[14] == 0x001376BCU,
            "PackPacketPost must restore exact WipeMgr::calc registers and resume WipeMgr::calc");
    Require(mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + Off::kPktOffBarrier) == 21U &&
                mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffBarrier) == 21U &&
                mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + 0x3FU) ==
                    mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + 0x3FU),
            "PackPacketPost must mirror lockstep barrier & checksum bytes identically to P1 and P2");
    Require(mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + Off::kPktOffReserveItem) == 1U &&
                mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffReserveItem) == 0U,
            "P1 touchscreen Reserve Item tap must stay on P1 and never leak onto P2");

    // 3f. In-course (ScCourse=16): P1 L+R Bubble, P1 D-Pad Up Reserve Item (stripped from guest
    //     pad while L-Stick Up passes through!), P2 D-Pad Up Reserve Item (stripped from guest
    //     pad while P2 L-Stick Up passes through!), P2 L+R Bubble, and P2 Pause forwarding!
    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::Course));
    mem.PutU16(kPlayerMgrAddr + Off::kPlayerMgrActiveMask, 0x0003U);
    mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrBubbleMask, 0x0000U);
    mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 0U, 0x14100000U);
    mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 4U, 0x14102000U);
    // P1 presses L+R + Stick Up (NO D-Pad Up); P2 presses D-Pad Up (Reserve Item) + Stick Up +
    // Start (Pause) + L+R (Bubble).
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, kSeadBubbleChord | kSeadStickUp);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, kSeadBubbleChord | kSeadStickUp);
    mockP2.GuestButtons = (1U << 6U) | (1U << 30U) | (1U << 3U) | (1U << 8U) | (1U << 9U);
    mockP2.CirclePadX = 0;
    mockP2.CirclePadY = 154; // L-Stick Up (bit 30) enters doors/vines natively!

    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "Course Hook 1");
    regs[0] = kWipeTopAddr;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.NetGameDataPackLocalPc,
            "Course Hook 2");
    mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + Off::kPktOffReserveItem, 0U);
    mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + Off::kPktOffBubble, 0U);
    Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc), "Course PackPacketPost");
    Require(mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + Off::kPktOffBubble) == 1U &&
                mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffBubble) == 1U &&
                mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + Off::kPktOffReserveItem) == 0U &&
                mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffReserveItem) == 1U,
            "Independent P1/P2 Bubble and P2 D-Pad Up Reserve Item triggers must write exact packet bytes");
    Require((mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadStickUp) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & kSeadBtnUp) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP2Addr + 0x0CU) & kSeadBtnUp) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & kSeadStickUp) != 0U,
            "Unpaused Course must strip ONLY D-Pad Up (kSeadBtnUp) from P2 while keeping L-Stick Up intact for doors");
    Require((mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBubbleChord) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & kSeadBubbleChord) == 0U,
            "L+R bubble trigger frame must strip shoulder bits to avoid spin/camera wobble");
    Require((mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnStart) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) & kSeadBtnStart) != 0U,
            "P2 Start in-course must forward Pause cleanly into SyncedPad[0]");

    // P1 D-Pad Up triggers P1 Reserve Item independently & strips ONLY kSeadBtnUp (keeps kSeadStickUp)!
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, kSeadBtnUp | kSeadStickUp);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, kSeadBtnUp | kSeadStickUp);
    mockP2.GuestButtons = 0U;
    mockP2.CirclePadY = 0;
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "P1 DpadUp Hook 1");
    regs[0] = kWipeTopAddr;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc), "P1 DpadUp Hook 2");
    Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc), "P1 DpadUp PackPost");
    Require(mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + Off::kPktOffReserveItem) == 1U &&
                mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffReserveItem) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnUp) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) & kSeadBtnUp) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadStickUp) != 0U,
            "P1 D-Pad Up in-course must trigger P1 Reserve independently and strip ONLY kSeadBtnUp");

    // 3f-bis. NSMBUD controls: P2 ZL in-course maps to kSeadBtnDown (Ground Pound /
    //         Crouch) WITHOUT triggering Reserve Item or kSeadBtnL / kSeadBtnA!
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    mockP2.GuestButtons = (1U << 14U); // HID ZL only
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "P2 ZL Hook 1");
    regs[0] = kWipeTopAddr;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                nextPc == kAddr.NetGameDataPackLocalPc,
            "P2 ZL Hook 2");
    Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc), "P2 ZL PackPost");
    Require(mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffReserveItem) == 0U &&
                (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & kSeadBtnDown) != 0U &&
                (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & (kSeadBtnL | kSeadBtnA)) == 0U,
            "P2 ZL in-course must trigger kSeadBtnDown (Ground Pound/Crouch), not Reserve Item or L/Jump");

    // 3g. Mid-course P2 disconnect: keeps mState == 50 and auto-bubbles Luigi when unbubbled,
    //     stopping cleanly as soon as PlayerMgr::mBubbleMask bit 1 sets!
    mockP2.Connected = false;
    mockP2.GuestButtons = 0U;
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, 0U);
    mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, 0U);
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "Disconnect Hook 1");
    Require(mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive,
            "Mid-course disconnect must preserve mState=50");
    regs[0] = kWipeTopAddr;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc), "Disconnect Hook 2");
    Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc), "Disconnect PackPost");
    Require(mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffBubble) == 1U,
            "Mid-course disconnect must auto-trigger P2 Bubble while Luigi is unbubbled");

    // Once Luigi enters bubble (PlayerObject::onEnterBubble clears mActiveMask bit 1),
    // auto-bubble stops pulsing immediately!
    mem.PutU16(kPlayerMgrAddr + Off::kPlayerMgrActiveMask, 0x0001U);
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "Bubbled Hook 1");
    regs[0] = kWipeTopAddr;
    Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc), "Bubbled Hook 2");
    Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc), "Bubbled PackPost");
    Require(mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffBubble) == 0U,
            "Auto-bubble must stop once PlayerMgr::mActiveMask bit 1 is cleared");

    // 3h. Return to World Map with Co-op disabled -> tears down mState=0 & unpatches RootTask!
    coop.SetEnabled(false);
    mockP2.Joined = false;
    mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "Teardown Hook 1");
    Require(mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateSolo &&
                mem.GetU8(kNetMgrAddr + Off::kNetMgrStarted) == 0U,
            "Returning to World Map with Co-op off must tear down dNetGameMgr to Solo (0)");
    Require(coop.Update(mem) && !coop.HooksPatched(),
            "After teardown to Solo with Co-op off, RootTask slot must revert cleanly");
    Require(mem.GetU32(kAddr.RootTaskCalcVtableSlot) == kAddr.RootTaskCalcOrigPc &&
                mem.GetU32(kAddr.WipeMgrCalcVtableSlot) == kCoopMidFramePreHookPc &&
                mem.GetU32(kAddr.TitleMatchBeginSlot) == kCoopTitleMatchBeginPc,
            "Reverted RootTask slot must match original while TitleMatch & WipeMgr stay active");

    // 3i. Seamless World Map Pause 1P <-> 2P Couch Co-op toggle (exact same save file!):
    //     - < 2 controllers + applet cancel -> stays 1P Solo (mState=0, zero broken state)
    //     - < 2 controllers + applet confirm -> enables 2P Co-op -> CourseSelect mState 0 -> 50
    //     - 2P -> 1P toggle -> tears down CourseSelect mState 50 -> 0 cleanly
    //     - >= 2 controllers already linked -> enables 2P without redundant applet launch
    //     - Settings-enabled 2P -> World Map toggle off requests SyncSettingsOff
    //     - Returning to Title Mode Select clears WorldMapCoopSelected cleanly
    {
        bool twoLinked = false;
        coop.SetTwoControllersLinkedSource(
            [](void* ctx) noexcept -> bool { return *static_cast<const bool*>(ctx); },
            &twoLinked);

        int appletCalls = 0;
        bool appletConfirm = false;
        const auto runApplet = [&]() noexcept -> bool {
            ++appletCalls;
            if (appletConfirm) {
                twoLinked = true;
            }
            return appletConfirm;
        };

        // 1P + <2 controllers + cancel applet -> stays cleanly 1P Solo!
        const auto cancelRes = coop.ToggleWorldMapCoop(false, runApplet);
        Require(appletCalls == 1 && cancelRes.LaunchedApplet && !cancelRes.Changed &&
                    !cancelRes.CoopActiveAfter && !coop.Enabled() && !coop.WorldMapCoopSelected(),
                "Cancelling Switch Controller Applet on World Map Pause must keep 1P Solo cleanly");
        Require(mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateSolo,
                "Cancelled World Map co-op toggle must keep dNetGameMgr::mState == 0");

        // 1P + <2 controllers + confirm applet -> arms 2P Co-op!
        // While WorldMapMgr is busy on Event 35 (Pause open), mState MUST stay 0 so
        // MapPlayer::solo_enter finishes closing Pause cleanly; once WorldMapMgr returns
        // to Event 39 (Idle), next frame transitions mState 0 -> 50 immediately!
        constexpr uint32_t kWmMgrAddr = 0x14007700U;
        mem.PutU32(kAddr.WorldMapMgrPtr, kWmMgrAddr);
        mem.PutU32(kWmMgrAddr + Off::kWorldMapMgrCurrentEvent, 35U); // Event 35 = Pause open

        Require(AdvanceBypassedNetState(kNetStateSolo, true, Nsmb2SceneId::CourseSelect, false) ==
                    kNetStateSolo &&
                AdvanceBypassedNetState(kNetStateCoopActive, false, Nsmb2SceneId::CourseSelect, false) ==
                    kNetStateCoopActive,
                "AdvanceBypassedNetState must defer 0 <-> 50 on CourseSelect while WorldMapMgr event is active");

        appletConfirm = true;
        const auto joinRes = coop.ToggleWorldMapCoop(false, runApplet);
        Require(appletCalls == 2 && joinRes.LaunchedApplet && joinRes.Changed &&
                    joinRes.CoopActiveAfter && coop.Enabled() && coop.WorldMapCoopSelected() &&
                    !coop.SettingsEnabled() && coop.DesiredCoopActive(false),
                "Confirming Switch Controller Applet must enable session World Map 2P Co-op");
        Require(coop.Update(mem) && coop.HooksPatched(),
                "Enabling World Map 2P Co-op must patch RootTask::calc cleanly");
        mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
        Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                    mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateSolo,
                "While World Map Pause (ev=35) is still open, mState must stay 0 until Pause finishes closing");

        // Pause finishes closing -> WorldMapMgr returns to Idle (39) -> mState flips 0 -> 50
        // AND SceneMgr::reloadCurrentScene fires (nextId=18, param=0, trigger@SceneMgr-0xC0=18)!
        const uint32_t kSceneTriggerAddr = kAddr.SceneMgrStateAddr - Off::kSceneMgrTriggerDelta;
        mem.MapRange(kSceneTriggerAddr, 4U, 0U);
        mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrNextId, 0U);
        mem.PutU32(kAddr.SceneMgrStateAddr + Off::kSceneMgrParam, 99U);
        mem.PutU16(kSceneTriggerAddr, 0U);
        mem.PutU32(kWmMgrAddr + Off::kWorldMapMgrCurrentEvent, Off::kWorldMapEventIdle);
        Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                    mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive &&
                    mem.GetU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrNextId) == 18U &&
                    mem.GetU32(kAddr.SceneMgrStateAddr + Off::kSceneMgrParam) == 0U &&
                    mem.GetU16(kSceneTriggerAddr) == 18U &&
                    coop.GetStats().WorldMapSceneReloads == 1U,
                "World Map 1P -> 2P toggle must flip mState 0 -> 50 AND trigger live ScCourseSelect reload once Pause closes");

        // 2P -> 1P toggle while World Map Pause (ev=35) is open:
        // First cancelling the 1P controller picker must keep 2P Co-op active!
        int soloAppletCalls = 0;
        bool soloAppletConfirm = false;
        const auto runSoloApplet = [&]() noexcept -> bool {
            ++soloAppletCalls;
            return soloAppletConfirm;
        };
        mem.PutU32(kWmMgrAddr + Off::kWorldMapMgrCurrentEvent, 35U);
        const auto cancelLeaveRes = coop.ToggleWorldMapCoop(true, runApplet, runSoloApplet);
        Require(soloAppletCalls == 1 && appletCalls == 2 && cancelLeaveRes.LaunchedApplet &&
                    !cancelLeaveRes.Changed && cancelLeaveRes.CoopActiveAfter &&
                    coop.DesiredCoopActive(true) && coop.WorldMapCoopSelected(),
                "Cancelling 1P controller picker on Switch to Solo must keep 2P Co-op active");

        // Confirming the 1P controller picker switches to Solo:
        // DesiredCoopActive(true) immediately becomes false so UI updates instantly and
        // toggling back ON works cleanly, while mState stays 50 until Pause closes (ev=39)!
        soloAppletConfirm = true;
        const auto leaveRes = coop.ToggleWorldMapCoop(true, runApplet, runSoloApplet);
        Require(soloAppletCalls == 2 && appletCalls == 2 && leaveRes.LaunchedApplet &&
                    leaveRes.Changed && !leaveRes.CoopActiveAfter && !leaveRes.SyncSettingsOff &&
                    !coop.Enabled() && !coop.WorldMapCoopSelected() &&
                    !coop.DesiredCoopActive(true),
                "Confirming 1P controller picker on Switch to Solo must launch picker and update DesiredCoopActive=false");
        mem.PutU16(kSceneTriggerAddr, 0U);
        Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                    mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive &&
                    mem.GetU16(kSceneTriggerAddr) == 0U,
                "While 2P World Map Pause (ev=35) is still open, mState must stay 50 with no premature reload");

        // Pause finishes closing -> WorldMapMgr returns to Idle (39) -> mState flips 50 -> 0 AND reloads ScCourseSelect!
        mem.PutU32(kWmMgrAddr + Off::kWorldMapMgrCurrentEvent, Off::kWorldMapEventIdle);
        Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                    mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateSolo &&
                    mem.GetU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrNextId) == 18U &&
                    mem.GetU32(kAddr.SceneMgrStateAddr + Off::kSceneMgrParam) == 0U &&
                    mem.GetU16(kSceneTriggerAddr) == 18U &&
                    coop.GetStats().WorldMapSceneReloads == 2U,
                "World Map 2P -> 1P toggle must flip mState 50 -> 0 AND trigger live ScCourseSelect reload once Pause closes");
        Require(coop.Update(mem) && !coop.HooksPatched() && !coop.GetStats().CoursePausePatched,
                "World Map 2P -> 1P teardown must revert RootTask::calc and CoursePauseMainBegin cleanly");

        // 1P -> 2P ALWAYS opens Switch controller pairing applet even when 2 controllers are already linked!
        twoLinked = true;
        const auto alwaysAppletJoin = coop.ToggleWorldMapCoop(false, runApplet);
        Require(appletCalls == 3 && alwaysAppletJoin.LaunchedApplet && alwaysAppletJoin.Changed &&
                    alwaysAppletJoin.CoopActiveAfter && coop.WorldMapCoopSelected(),
                "World Map Switch to Co-op must ALWAYS launch Switch controller pairing applet");

        // Returning to Title Mode Select clears session WorldMapCoopSelected cleanly!
        coop.NotifyTitleModeSelectVisible();
        Require(!coop.WorldMapCoopSelected() && !coop.Enabled(),
                "NotifyTitleModeSelectVisible must clear WorldMapCoopSelected so Solo Play stays 1P");

        // Settings-enabled 2P -> World Map Pause toggle off must clear Settings & request SyncSettingsOff!
        coop.SetEnabled(true);
        Require(coop.SettingsEnabled() && coop.Enabled(), "Settings-enabled co-op active");
        const auto leaveSettings = coop.ToggleWorldMapCoop(true, runApplet);
        Require(leaveSettings.Changed && !leaveSettings.CoopActiveAfter &&
                    leaveSettings.SyncSettingsOff && !coop.SettingsEnabled() && !coop.Enabled(),
                "Leaving Settings-enabled co-op from World Map Pause must sync coop_enabled=0");
    }

    // 3j. Vertical Menu L-Stick Diagonal Swallowing Filter (ButtonGroup::update 0x0038A5B0):
    //     On TitleMenu and Pause, pressing Down-Right (|StickY| > |StickX|) strips
    //     horizontal stick bits from BOTH SyncedPadP1 AND 1P sead::Controller while
    //     leaving D-pad bits untouched and leaving active unpaused Course untouched!
    {
        constexpr uint32_t kCtrlMgrAddr = 0x14008000U;
        constexpr uint32_t kCtrlArrAddr = 0x14008200U;
        constexpr uint32_t kCtrlAddr    = 0x14008400U;
        mem.MapRange(kCtrlMgrAddr, 0x100U, 0U);
        mem.MapRange(kCtrlArrAddr, 0x10U, 0U);
        mem.MapRange(kCtrlAddr, 0x140U, 0U);
        mem.PutU32(kAddr.ControllerMgrPtr, kCtrlMgrAddr);
        mem.PutU32(kCtrlMgrAddr + Off::kCtrlMgrArrayCountOff, 1U);
        mem.PutU32(kCtrlMgrAddr + Off::kCtrlMgrArrayPtrOff, kCtrlArrAddr);
        mem.PutU32(kCtrlArrAddr, kCtrlAddr);

        // TitleMenu: diagonal Down-Right (sx=+0.30, sy=-0.85) with Right+Down+DpadRight.
        mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(Nsmb2SceneId::TitleMenu));
        mem.PutU32(kAddr.SyncedPadP1Addr + 0x00U, std::bit_cast<uint32_t>(0.30F));
        mem.PutU32(kAddr.SyncedPadP1Addr + 0x04U, std::bit_cast<uint32_t>(-0.85F));
        const uint32_t diagBits = kSeadStickRight | kSeadStickDown | 0x00080000U; // + D-Pad Right
        mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, diagBits);
        mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, diagBits);
        mem.PutU32(kCtrlAddr + Off::kCtrlStickXOff, std::bit_cast<uint32_t>(0.30F));
        mem.PutU32(kCtrlAddr + Off::kCtrlStickYOff, std::bit_cast<uint32_t>(-0.85F));
        mem.PutU32(kCtrlAddr + Off::kCtrlTrigOff, diagBits);
        mem.PutU32(kCtrlAddr + Off::kCtrlHoldOff, diagBits);

        regs[0] = kWipeTopAddr;
        Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc), "TitleMenu diag filter");
        const uint32_t expectVert = kSeadStickDown | 0x00080000U;
        Require(mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) == expectVert &&
                    mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) == expectVert &&
                    mem.GetU32(kCtrlAddr + Off::kCtrlTrigOff) == expectVert &&
                    mem.GetU32(kCtrlAddr + Off::kCtrlHoldOff) == expectVert,
                "TitleMenu |y|>|x| must strip kSeadStickRight while preserving kSeadStickDown and D-Pad");

        // Active unpaused Course: diagonal stick bits must stay 100% untouched!
        mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(Nsmb2SceneId::Course));
        mockP1Paused = false;
        mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, diagBits);
        mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, diagBits);
        mem.PutU32(kCtrlAddr + Off::kCtrlTrigOff, diagBits);
        Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc), "Course no-filter");
        Require(mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) == diagBits &&
                    mem.GetU32(kCtrlAddr + Off::kCtrlTrigOff) == diagBits,
                "Active unpaused Course must never strip diagonal stick bits");

        // Paused Course: diagonal Down-Right MUST filter again for Pause menu navigation!
        mockP1Paused = true;
        Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc), "Paused Course filter");
        Require(mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) == expectVert &&
                    mem.GetU32(kCtrlAddr + Off::kCtrlTrigOff) == expectVert,
                "Paused Course must strip minor-axis stick bit for clean Pause navigation");
        mockP1Paused = false;
    }

    // 3k. Wonder-style Player collision toggle (default Vanilla = 1, Off = 0):
    //     - Default Vanilla leaves all 3 .rodata slots unpatched.
    //     - Off patches all 3 .rodata slots + live spawned players' 4 ActivePhysics callbacks.
    //     - P1 <-> P2 body & attack/carry collisions skip cleanly when mBubbleMask == 0.
    //     - P1 <-> P2 Co-op Bubble popping (mBubbleMask != 0) STILL passes through to origPc!
    //     - Player vs Enemy collisions ALWAYS pass through to origPc!
    //     - Restoring Vanilla reverts all 3 .rodata slots + live player callbacks cleanly!
    {
        Require(coop.PlayerCollisionEnabled() && !coop.GetStats().PlayerCollisionHookPatched &&
                    mem.GetU32(kAddr.PlayerBodyCollideSlot) == kAddr.PlayerBodyCollideOrigPc &&
                    mem.GetU32(kAddr.PlayerAttackCollideSlot) == kAddr.PlayerAttackCollideOrigPc &&
                    mem.GetU32(kAddr.PlayerBubbleCollideSlot) == kAddr.PlayerBubbleCollideOrigPc,
                "Player collision must default to Vanilla (1) with zero patches applied");

        constexpr uint32_t kP1Obj = 0x14200000U;
        constexpr uint32_t kP2Obj = 0x14210000U;
        constexpr uint32_t kEnemyObj = 0x14220000U;
        constexpr uint32_t kEnemyAp = 0x14220088U;
        mem.MapRange(kP1Obj, 0x4600U, 0U);
        mem.MapRange(kP2Obj, 0x4600U, 0U);
        mem.MapRange(kEnemyObj, 0x100U, 0U);
        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 0U, kP1Obj);
        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 4U, kP2Obj);
        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrBubbleMask, 0U);

        // Initialize live players' 4 ActivePhysics structs with original owners & callbacks.
        for (const uint32_t pObj : {kP1Obj, kP2Obj}) {
            mem.PutU32(pObj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsOwnerOff, pObj);
            mem.PutU32(pObj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff, kAddr.PlayerBodyCollideOrigPc);
            mem.PutU32(pObj + Off::kPlayerAttackActivePhysics0Off + Off::kActivePhysicsOwnerOff, pObj);
            mem.PutU32(pObj + Off::kPlayerAttackActivePhysics0Off + Off::kActivePhysicsCallbackOff, kAddr.PlayerAttackCollideOrigPc);
            mem.PutU32(pObj + Off::kPlayerAttackActivePhysics1Off + Off::kActivePhysicsOwnerOff, pObj);
            mem.PutU32(pObj + Off::kPlayerAttackActivePhysics1Off + Off::kActivePhysicsCallbackOff, kAddr.PlayerAttackCollideOrigPc);
            mem.PutU32(pObj + Off::kPlayerBubbleActivePhysicsOff + Off::kActivePhysicsOwnerOff, pObj);
            mem.PutU32(pObj + Off::kPlayerBubbleActivePhysicsOff + Off::kActivePhysicsCallbackOff, kAddr.PlayerBubbleCollideOrigPc);
        }
        mem.PutU32(kEnemyAp + Off::kActivePhysicsOwnerOff, kEnemyObj);

        // Switch Player collision -> Off (Wonder-style).
        coop.SetPlayerCollisionEnabled(false);
        Require(!coop.PlayerCollisionEnabled() && coop.Update(mem) &&
                    coop.GetStats().PlayerCollisionHookPatched,
                "Setting Player collision = Off must patch PlayerObject collision callbacks");
        Require(mem.GetU32(kAddr.PlayerBodyCollideSlot) == kCoopPlayerBodyCollideHookPc &&
                    mem.GetU32(kAddr.PlayerAttackCollideSlot) == kCoopPlayerAttackCollideHookPc &&
                    mem.GetU32(kAddr.PlayerBubbleCollideSlot) == kCoopPlayerBodyCollideHookPc &&
                    mem.GetU32(kP1Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff) == kCoopPlayerBodyCollideHookPc &&
                    mem.GetU32(kP2Obj + Off::kPlayerAttackActivePhysics0Off + Off::kActivePhysicsCallbackOff) == kCoopPlayerAttackCollideHookPc,
                "Both .rodata templates and live spawned players must receive Wonder collision hooks");

        // P1 body <-> P2 body (unbubbled): suppressed (returns directly to LR!).
        regs[0] = kP1Obj + Off::kPlayerMainActivePhysicsOff;
        regs[1] = kP2Obj + Off::kPlayerMainActivePhysicsOff;
        regs[14] = 0x00435380U;
        Require(coop.ExecuteHook(kCoopPlayerBodyCollideHookPc, st, mem, &nextPc) &&
                    nextPc == 0x00435380U && coop.GetStats().PlayerCollisionsSuppressed == 1U,
                "Wonder mode must suppress P1<->P2 body bump/stomp/push collision cleanly");

        // P1 attack/carry <-> P2 body (unbubbled): suppressed too!
        regs[0] = kP1Obj + Off::kPlayerAttackActivePhysics0Off;
        regs[1] = kP2Obj + Off::kPlayerMainActivePhysicsOff;
        regs[14] = 0x00435390U;
        Require(coop.ExecuteHook(kCoopPlayerAttackCollideHookPc, st, mem, &nextPc) &&
                    nextPc == 0x00435390U && coop.GetStats().PlayerCollisionsSuppressed == 2U,
                "Wonder mode must suppress P1<->P2 carry/attack collision cleanly");

        // P1 <-> Enemy: ALWAYS passes straight through to origPc!
        regs[0] = kP1Obj + Off::kPlayerMainActivePhysicsOff;
        regs[1] = kEnemyAp;
        regs[14] = 0x004353A0U;
        Require(coop.ExecuteHook(kCoopPlayerBodyCollideHookPc, st, mem, &nextPc) &&
                    nextPc == kAddr.PlayerBodyCollideOrigPc,
                "Wonder mode must never suppress Player vs Enemy/Item collisions");

        // P1 <-> P2 when Luigi is in a Co-op Bubble (mBubbleMask bit 1 set): MUST pop bubble!
        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrBubbleMask, 0x00000002U);
        regs[0] = kP1Obj + Off::kPlayerMainActivePhysicsOff;
        regs[1] = kP2Obj + Off::kPlayerBubbleActivePhysicsOff;
        regs[14] = 0x004353B0U;
        Require(coop.ExecuteHook(kCoopPlayerBodyCollideHookPc, st, mem, &nextPc) &&
                    nextPc == kAddr.PlayerBodyCollideOrigPc,
                "Wonder mode must preserve P1<->P2 Co-op Bubble popping when mBubbleMask != 0");

        // P1 <-> P2 when Mario is in a Co-op Bubble (mBubbleMask bit 0 set): MUST pop bubble!
        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrBubbleMask, 0x00000001U);
        Require(coop.ExecuteHook(kCoopPlayerBodyCollideHookPc, st, mem, &nextPc) &&
                    nextPc == kAddr.PlayerBodyCollideOrigPc,
                "Wonder mode must preserve P2 popping P1 Co-op Bubble when mBubbleMask bit 0 set");

        // Toggle back to On (1): reverts all .rodata & live callbacks cleanly!
        coop.SetPlayerCollisionEnabled(true);
        Require(coop.Update(mem) && !coop.GetStats().PlayerCollisionHookPatched &&
                    mem.GetU32(kAddr.PlayerBodyCollideSlot) == kAddr.PlayerBodyCollideOrigPc &&
                    mem.GetU32(kAddr.PlayerAttackCollideSlot) == kAddr.PlayerAttackCollideOrigPc &&
                    mem.GetU32(kAddr.PlayerBubbleCollideSlot) == kAddr.PlayerBubbleCollideOrigPc &&
                    mem.GetU32(kP1Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff) == kAddr.PlayerBodyCollideOrigPc &&
                    mem.GetU32(kP2Obj + Off::kPlayerAttackActivePhysics0Off + Off::kActivePhysicsCallbackOff) == kAddr.PlayerAttackCollideOrigPc,
                "Restoring On (1) must revert all .rodata and live player collision callbacks");

        // 3l. Steady-state CPU / RAM-read audit:
        //     - Once immutable slots are patched and PlayerCollision == On (default),
        //       subsequent Update() calls must perform ZERO guest RAM reads (no repeated
        //       PlayerMgr / ActivePhysics scans or redundant vtable reads!).
        //     - On idle 1P Solo Course frames (ZR=0, ZL=0), OnMidFramePre must skip all
        //       5 SyncedPadP1 reads (<= 2 reads: WipeMgrTopPtr + SceneMgrCurrentId!).
        mem.ResetReadOps();
        Require(!coop.Update(mem) && mem.ReadOps == 0U,
                "Steady-state CoopHooks::Update() in default On collision mode must do 0 guest RAM reads");

        mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(Nsmb2SceneId::Course));
        mockP1Zr = false;
        mockP1Zl = false;
        mockP1Paused = false;
        regs[0] = kWipeTopAddr;
        mem.ResetReadOps();
        Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                    nextPc == kAddr.WipeMgrCalcOrigPc && mem.ReadOps <= 2U,
                "Idle 1P Solo OnMidFramePre in Course must skip SyncedPadP1 reads (<= 2 guest RAM reads)");
    }
}

class RecordingCanvas final : public StarboardCtr::TitleOverlayCanvas {
  public:
    float W = 1920.0F;
    float H = 1080.0F;
    int Rects = 0;
    int Circles = 0;
    int Texts = 0;

    float Width() const noexcept override { return W; }
    float Height() const noexcept override { return H; }
    void FillRect(const StarboardCtr::TitleOverlayRect&, uint32_t, float) override { ++Rects; }
    void StrokeRect(const StarboardCtr::TitleOverlayRect&, uint32_t, float, float) override {}
    void FillCircle(float, float, float, uint32_t) override { ++Circles; }
    void StrokeCircle(float, float, float, uint32_t, float) override {}
    void FillTriangle(float, float, float, float, float, float, uint32_t) override {}
    StarboardCtr::TitleOverlaySize MeasureText(StarboardCtr::TitleOverlayFont, float sz,
                                               std::string_view text) override {
        return {sz * 0.6F * static_cast<float>(text.size()), sz};
    }
    void Text(StarboardCtr::TitleOverlayFont, float, float, float, uint32_t, std::string_view,
              float) override {
        ++Texts;
    }
    void Image(uint32_t, const StarboardCtr::TitleOverlayRect&, float, float, float, float,
               uint32_t) override {}
    void ButtonGlyph(uint32_t, float, float, float, float) override {}
    void ScreenRegion(const StarboardCtr::TitleOverlayScreenRegion&) override {}
};

void Test2pOverlayAndRgba8Decoder() {
    // 1. Verify 2P Star Coin slot geometry matches LowerHudRegion 3 (NSMBUD top-left Row 2) at 1080p!
    const auto g0 = Nsmb2StarCoinSlotsOverlay::ComputeSlotGeometry(0U, 1920.0F, 1080.0F, true);
    const auto g1 = Nsmb2StarCoinSlotsOverlay::ComputeSlotGeometry(1U, 1920.0F, 1080.0F, true);
    const auto g2 = Nsmb2StarCoinSlotsOverlay::ComputeSlotGeometry(2U, 1920.0F, 1080.0F, true);
    Require(g0.CenterX - g0.Diameter * 0.5F >= 38.0F &&
                g0.CenterX < g1.CenterX && g1.CenterX < g2.CenterX &&
                g2.CenterX + g2.Diameter * 0.5F < 280.0F,
            "2P Star Coin slots must align cleanly in NSMBUD top-left Row 2");
    // Region 3 maps 2P lower X=210 (slot 2 center) to: 9.0 + (210 - 90)*0.30 = 45.0.
    // 1080p WideSide=-1 -> 45.0 * 4.5 = 202.5 px.
    Require(std::fabs(g2.CenterX - 202.5F) < 0.1F,
            "2P Star Coin slot 2 must match LowerHudRegion 3 lifted coin center sub-pixel accurately");

    // 2. Verify 2P detection from Probe 1 (BOTH merged quad and 9 individual
    //    per-digit quads as emitted by RecordLowerDrawProbes), per-slot
    //    collection at 2P centers (110/160/210), and 2P Bubble L+R pill drawing!
    Nsmb2StarCoinSlotsOverlay overlay;
    {
        // Real PICA200 2P Score: 9 individual digit quads spanning [100.6..221.0].
        StarboardCtr::TitleOverlayInput in9{};
        in9.LowerHudPresent = true;
        for (uint8_t d = 0U; d < 9U; ++d) {
            const float x0 = 100.6F + static_cast<float>(d) * 13.38F;
            in9.LowerMarks[d] = {Nsmb2StarCoinSlotsOverlay::kProbeScore1P, x0, 171.0F, x0 + 13.38F, 194.9F};
        }
        in9.LowerMarks[9] = {Nsmb2StarCoinSlotsOverlay::kProbeStarCoin, 190.0F, 98.0F, 230.0F, 138.0F};
        in9.LowerMarkCount = 10U;
        (void)overlay.HandleInput(in9);
        Require(overlay.Visible() && overlay.Is2PMode() &&
                    !overlay.Collected()[0] && !overlay.Collected()[1] && overlay.Collected()[2],
                "9 per-digit 2P Score quads ([100.6..221.0]) must activate 2P mode and collect Star Coin #3");

        // Real PICA200 1P Score: 9 individual digit quads spanning [31.7..165.4].
        StarboardCtr::TitleOverlayInput in1p{};
        in1p.LowerHudPresent = true;
        for (uint8_t d = 0U; d < 9U; ++d) {
            const float x0 = 31.7F + static_cast<float>(d) * 14.85F;
            in1p.LowerMarks[d] = {Nsmb2StarCoinSlotsOverlay::kProbeScore1P, x0, 169.0F, x0 + 14.85F, 195.6F};
        }
        in1p.LowerMarkCount = 9U;
        (void)overlay.HandleInput(in1p);
        Require(overlay.Visible() && !overlay.Is2PMode(),
                "9 per-digit 1P Score quads ([31.7..165.4]) must stay in 1P mode (no 2P Bubble pill)");
    }

    StarboardCtr::TitleOverlayInput in{};
    in.LowerHudPresent = true;
    in.LowerMarks[0] = {Nsmb2StarCoinSlotsOverlay::kProbeScore1P, 98.0F, 171.2F, 222.0F, 194.8F};
    in.LowerMarks[1] = {Nsmb2StarCoinSlotsOverlay::kProbeStarCoin, 190.0F, 98.0F, 230.0F, 138.0F};
    in.LowerMarkCount = 2U;
    (void)overlay.HandleInput(in);
    Require(overlay.Visible() && overlay.Is2PMode() &&
                !overlay.Collected()[0] && !overlay.Collected()[1] && overlay.Collected()[2],
            "2P Score probe must activate 2P mode and mark 2P Star Coin #3 (cx=210) collected");
    {
        RecordingCanvas canvas;
        overlay.Draw(canvas, 0.0);
        Require(canvas.Rects >= 2 && canvas.Texts >= 1 && canvas.Circles >= 3,
                "2P overlay must draw 2 uncollected Star Coin slots plus L+R Bubble pill");
    }

    // Even when all 3 Star Coins are collected in 2P, Bubble L+R pill stays visible.
    in.LowerMarks[2] = {Nsmb2StarCoinSlotsOverlay::kProbeStarCoin, 90.0F, 98.0F, 130.0F, 138.0F};
    in.LowerMarks[3] = {Nsmb2StarCoinSlotsOverlay::kProbeStarCoin, 140.0F, 98.0F, 180.0F, 138.0F};
    in.LowerMarkCount = 4U;
    (void)overlay.HandleInput(in);
    Require(overlay.Visible() && overlay.Is2PMode(),
            "2P overlay must remain visible for the L+R Bubble pill after all 3 Star Coins");

    // 3. Verify CLIM RGBA8 (format 9, A/B/G/R Morton) decoder for BubbleIcon.arc.
    std::vector<uint8_t> clim(64U * 4U + 0x28U, 0U);
    // Morton pixel (0,0) -> outY = 7, outX = 0: A=220, B=255, G=240, R=180.
    clim[0] = 220U;
    clim[1] = 255U;
    clim[2] = 240U;
    clim[3] = 180U;
    const size_t f = 64U * 4U;
    std::memcpy(clim.data() + f, "CLIM", 4U);
    clim[f + 4U] = 0xFFU;
    clim[f + 5U] = 0xFEU;
    std::memcpy(clim.data() + f + 0x14U, "imag", 4U);
    clim[f + 0x1CU] = 8U;
    clim[f + 0x1EU] = 8U;
    clim[f + 0x20U] = 9U; // RGBA8
    const auto decoded = DecodeNsmb2ClimRgba8(clim);
    Require(decoded.has_value() && decoded->Width == 8U && decoded->Height == 8U &&
                decoded->Rgba8[(7U * 8U + 0U) * 4U + 0U] == 180U &&
                decoded->Rgba8[(7U * 8U + 0U) * 4U + 1U] == 240U &&
                decoded->Rgba8[(7U * 8U + 0U) * 4U + 2U] == 255U &&
                decoded->Rgba8[(7U * 8U + 0U) * 4U + 3U] == 220U,
            "DecodeNsmb2ClimRgba8 must decode Morton A/B/G/R to top-down R/G/B/A");
    overlay.Shutdown();
}

void TestAllTenBuildsCoopHooksEndToEnd() {
    using Off = Nsmb2CoopOffsets;

    for (const auto& build : kNsmb2CoopBuilds) {
        const auto& a = build.Addresses;
        FakeGuestMemory mem;
        mem.WritableDataStart = build.Segments.DataAddress;
        PopulateCoopBuildSignatures(mem, build);

        constexpr uint32_t kNetMgrAddr      = 0x14001000U;
        constexpr uint32_t kErrMgrAddr      = 0x14001200U;
        constexpr uint32_t kFlagMgrAddr     = 0x14001400U;
        constexpr uint32_t kNetDataAddr     = 0x14001600U;
        constexpr uint32_t kPlayerMgrAddr   = 0x14001A00U;
        constexpr uint32_t kWipeTopAddr     = 0x14001C00U;
        constexpr uint32_t kTitleSceneAddr  = 0x14002000U;
        constexpr uint32_t kTitleSceneVtbl  = 0x14002100U;
        constexpr uint32_t kChangeStateFn   = 0x00483C00U;
        constexpr uint32_t kModeCtrlAddr    = 0x14002400U;
        constexpr uint32_t kModeCtrlVtbl    = 0x14002500U;
        constexpr uint32_t kModeTickFn      = 0x0038EE00U;
        constexpr uint32_t kP1Obj           = 0x14010000U;
        constexpr uint32_t kP2Obj           = 0x14020000U;

        mem.MapRange(kNetMgrAddr, 0x80U, 0U);
        mem.MapRange(kErrMgrAddr, 0x80U, 0U);
        mem.MapRange(kFlagMgrAddr, 0x40U, 0U);
        mem.MapRange(kNetDataAddr, 0x1C0U, 0U);
        mem.MapRange(kPlayerMgrAddr, 0x80U, 0U);
        mem.MapRange(kWipeTopAddr, 0x40U, 0U);
        mem.MapRange(kTitleSceneAddr, 0x80U, 0U);
        mem.MapRange(kTitleSceneVtbl, 0x80U, 0U);
        mem.MapRange(kModeCtrlAddr, 0x40U, 0U);
        mem.MapRange(kModeCtrlVtbl, 0x80U, 0U);
        mem.MapRange(kP1Obj, 0x4600U, 0U);
        mem.MapRange(kP2Obj, 0x4600U, 0U);
        mem.MapRange(a.SceneMgrStateAddr, 0x20U, 0U);
        mem.MapRange(a.SyncedPadP1Addr, 40U, 0U);

        mem.PutU32(a.NetGameMgrPtr, kNetMgrAddr);
        mem.PutU32(a.NetGameErrMgrPtr, kErrMgrAddr);
        mem.PutU32(a.NetGameFlagMgrPtr, kFlagMgrAddr);
        mem.PutU32(a.NetGameDataPtr, kNetDataAddr);
        mem.PutU32(a.PlayerMgrPtr, kPlayerMgrAddr);
        mem.PutU32(a.WipeMgrTopPtr, kWipeTopAddr);
        mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(Nsmb2SceneId::TitleMenu));

        mem.PutU32(kTitleSceneAddr, kTitleSceneVtbl);
        mem.PutU32(kTitleSceneAddr + 0x40U, kModeCtrlAddr);
        mem.PutU32(kTitleSceneVtbl + 0x48U, kChangeStateFn);
        mem.PutU32(kModeCtrlAddr, kModeCtrlVtbl);
        mem.PutU32(kModeCtrlVtbl + 0x38U, kModeTickFn);

        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 0U, kP1Obj);
        mem.PutU32(kPlayerMgrAddr + Off::kPlayerMgrPlayers + 4U, kP2Obj);
        mem.PutU32(kP1Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsOwnerOff, kP1Obj);
        mem.PutU32(kP1Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff,
                   a.PlayerBodyCollideOrigPc);
        mem.PutU32(kP2Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsOwnerOff, kP2Obj);
        mem.PutU32(kP2Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff,
                   a.PlayerBodyCollideOrigPc);

        StarboardCtr::CoopPortInput mockP2{};
        mockP2.Joined = true;
        mockP2.Connected = true;
        mockP2.GuestButtons = (1U << 0U);
        uint32_t mockCtrlCount = 2U;

        Nsmb2CoopHooks coop;
        coop.SetEnabled(true);
        coop.SetPlayerCollisionEnabled(false);
        coop.SetPort1Source([](void* ctx) noexcept {
            return *static_cast<StarboardCtr::CoopPortInput*>(ctx);
        }, &mockP2);
        coop.SetTwoControllersLinkedSource([](void*) noexcept { return true; }, nullptr);
        coop.SetConnectedControllerCountSource([](void* ctx) noexcept {
            return *static_cast<uint32_t*>(ctx);
        }, &mockCtrlCount);

        Require(coop.Update(mem), "Regional CoopHooks::Update must report initial match and patch");
        Require(coop.Support() == Nsmb2CoopHooks::BuildSupport::Supported &&
                    coop.Region() == build.Region && coop.Build() == &build &&
                    coop.HooksPatched() && coop.GetStats().TitleMatchPatched &&
                    coop.GetStats().TitleModePatched &&
                    coop.GetStats().CoursePausePatched &&
                    coop.GetStats().CourseSceneExecPatched &&
                    coop.GetStats().PlayerObjExecPatched &&
                    coop.GetStats().PlayerCollisionHookPatched,
                "All 10 worldwide builds must patch RootTask, WipeMgr, TitleMatch, TitleMode, CoursePause, DynamicCamera, and Collision slots");
        Require(mem.GetU32(a.RootTaskCalcVtableSlot) == kCoopMainLoopPreHookPc &&
                    mem.GetU32(a.WipeMgrCalcVtableSlot) == kCoopMidFramePreHookPc &&
                    mem.GetU32(a.TitleMatchBeginSlot) == kCoopTitleMatchBeginPc &&
                    mem.GetU32(a.TitleMatchExecSlot) == kCoopTitleMatchExecPc &&
                    mem.GetU32(a.TitleModeExecSlot) == kCoopTitleModeExecPc &&
                    mem.GetU32(a.PlayerBodyCollideSlot) == kCoopPlayerBodyCollideHookPc &&
                    mem.GetU32(a.PlayerAttackCollideSlot) == kCoopPlayerAttackCollideHookPc &&
                    mem.GetU32(a.PlayerBubbleCollideSlot) == kCoopPlayerBodyCollideHookPc &&
                    mem.GetU32(a.CoursePauseMainBeginSlot) == kCoopCoursePauseMainBeginPc &&
                    mem.GetU32(a.CourseSceneExecVtableSlot) == kCoopCamCourseExecPc &&
                    mem.GetU32(a.PlayerObjExecVtableSlot) == kCoopCamPlayerExecPc &&
                    mem.GetU32(kP1Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff) ==
                        kCoopPlayerBodyCollideHookPc,
                "Every regional .rodata slot and live player callback must hold its exact synthetic PC");

        // 1. Hook 1 (RootTask::calc): 0 -> 50 and branch to regional RootTaskCalcOrigPc.
        uint32_t regs[16]{};
        StarboardCtr::TitleCheatGuestState st{regs};
        uint32_t nextPc = 0U;
        regs[14] = 0x00137900U;
        Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                    nextPc == a.RootTaskCalcOrigPc &&
                    mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive,
                "RootTask hook must activate co-op (0->50) and branch to regional RootTaskCalcOrigPc");

        // 2. Hook 2 (WipeMgr::calc): GuestCallChain invokes regional NetGameDataPackLocalPc and
        //    returns to regional WipeMgrCalcOrigPc.
        regs[0] = kWipeTopAddr;
        regs[14] = 0x00255600U;
        Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                    nextPc == a.NetGameDataPackLocalPc &&
                    regs[0] == kNetDataAddr && regs[14] == kCoopPackPacketPostPc,
                "WipeMgr hook must invoke regional NetGameDataPackLocalPc");
        Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc) &&
                    nextPc == a.WipeMgrCalcOrigPc,
                "PackPacket post-hook must branch to regional WipeMgrCalcOrigPc");

        // 3. Solo 2-controller picker hook: invokes regional TitleModeIsFinishedPc and
        //    transitions to regional TitleFileSelectStateAddr after confirm!
        regs[0] = kTitleSceneAddr;
        regs[14] = 0x0024B100U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == kModeTickFn && regs[14] == kCoopTitleModeTickDonePc,
                "TitleMode hook must invoke controller tick");
        regs[0] = 5U; // Solo Play
        Require(coop.ExecuteHook(kCoopTitleModeTickDonePc, st, mem, &nextPc) &&
                    nextPc == a.TitleModeIsFinishedPc && regs[14] == kCoopTitleModeFinishPc,
                "TitleModeTickDone must call regional TitleModeIsFinishedPc");
        regs[0] = 1U; // finished
        Require(coop.ExecuteHook(kCoopTitleModeFinishPc, st, mem, &nextPc) &&
                    nextPc == 0x0024B100U &&
                    coop.CurrentSoloPairingState() == Nsmb2CoopHooks::PairingState::Requested,
                "Solo selection with 2+ controllers must request 1P picker on every region");
        coop.CompleteSoloPairing(true);
        regs[0] = kTitleSceneAddr;
        regs[14] = 0x0024B100U;
        Require(coop.ExecuteHook(kCoopTitleModeExecPc, st, mem, &nextPc) &&
                    nextPc == kChangeStateFn && regs[1] == a.TitleFileSelectStateAddr,
                "Confirming Solo picker must transition to regional TitleFileSelectStateAddr");

        // 4. Player collision bypass suppresses P1<->P2, passes P1<->enemy to regional OrigPc.
        regs[0] = kP1Obj + Off::kPlayerMainActivePhysicsOff;
        regs[1] = kP2Obj + Off::kPlayerMainActivePhysicsOff;
        regs[14] = 0x00435500U;
        Require(coop.ExecuteHook(kCoopPlayerBodyCollideHookPc, st, mem, &nextPc) &&
                    nextPc == 0x00435500U && coop.GetStats().PlayerCollisionsSuppressed == 1U,
                "Player collision Off must suppress P1<->P2 bump on every region");

        // 5. Course Pause "Return to Map" hook enables button 8 on normal Main Game stage across all 10 regions!
        constexpr uint32_t kScCourseObj = 0x14030000U;
        constexpr uint32_t kAreaTaskObj = 0x14031000U;
        constexpr uint32_t kCwObj       = 0x14032000U;
        mem.MapRange(kScCourseObj, 0x200U, 0U);
        mem.MapRange(kAreaTaskObj, 0x80U, 0U);
        mem.MapRange(kCwObj, 0x80U, 0U);
        mem.PutU32(a.ScCoursePtr, kScCourseObj);
        mem.PutU32(a.AreaTaskPtr, kAreaTaskObj);
        mem.PutU32(a.CommonWindowAPtr, kCwObj);
        mem.PutU8(kScCourseObj + Off::kScCourseGameMode, 0U);      // Main Game
        mem.PutU8(kAreaTaskObj + Off::kAreaTaskToadHouseFlag, 0U); // Normal course
        regs[0] = 0x14033000U; // CoursePauseMenu*
        regs[14] = 0x0036A000U;
        Require(coop.ExecuteHook(kCoopCoursePauseMainBeginPc, st, mem, &nextPc) &&
                    nextPc == a.CoursePauseMainBeginOrigPc &&
                    regs[14] == kCoopCoursePauseMainBeginPostPc,
                "CoursePause hook must invoke regional CoursePauseMainBeginOrigPc on every region");
        Require(coop.ExecuteHook(kCoopCoursePauseMainBeginPostPc, st, mem, &nextPc) &&
                    nextPc == a.CommonWindowSetBtnDisabledPc &&
                    regs[0] == kCwObj && regs[1] == Off::kCommonWindowBtnReturnToMap &&
                    regs[2] == 0U && regs[14] == kCoopCoursePauseMainBeginDonePc,
                "CoursePause post-hook must invoke regional CommonWindowA::setButtonDisabled(cw, 8, 0)");
        Require(coop.ExecuteHook(kCoopCoursePauseMainBeginDonePc, st, mem, &nextPc) &&
                    nextPc == 0x0036A000U && coop.GetStats().CoopReturnToMapEnabled == 1U,
                "CoursePause done-hook must restore caller LR and count enabled Return to Map");

        coop.SetPlayerCollisionEnabled(true);
        Require(coop.Update(mem) && !coop.GetStats().PlayerCollisionHookPatched &&
                    mem.GetU32(a.PlayerBodyCollideSlot) == a.PlayerBodyCollideOrigPc &&
                    mem.GetU32(kP1Obj + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff) ==
                        a.PlayerBodyCollideOrigPc,
                "Restoring PlayerCollision On must cleanly revert .rodata and live callbacks on every region");
    }
}

void TestCoopUxFixesReserveReturnToMapAndP2Pause() {
    using Off = Nsmb2CoopOffsets;
    const auto& build = kNsmb2CoopBuilds[0]; // Europe v0
    const auto& a = build.Addresses;

    FakeGuestMemory mem;
    mem.WritableDataStart = build.Segments.DataAddress;
    PopulateCoopBuildSignatures(mem, build);

    constexpr uint32_t kNetMgrAddr   = 0x14001000U;
    constexpr uint32_t kErrMgrAddr   = 0x14001200U;
    constexpr uint32_t kFlagMgrAddr  = 0x14001400U;
    constexpr uint32_t kNetDataAddr  = 0x14001600U;
    constexpr uint32_t kGameInfoAddr = 0x14001800U;
    constexpr uint32_t kScCourseAddr = 0x14001A00U;
    constexpr uint32_t kStockIcon    = 0x14002000U;
    constexpr uint32_t kAreaTaskAddr = 0x14002800U;
    constexpr uint32_t kCwAddr       = 0x14002A00U;
    constexpr uint32_t kWipeTopAddr  = 0x14002C00U;
    constexpr uint32_t kWmMgrAddr    = 0x14002E00U;

    mem.MapRange(kNetMgrAddr, 0x80U, 0U);
    mem.MapRange(kErrMgrAddr, 0x80U, 0U);
    mem.MapRange(kFlagMgrAddr, 0x40U, 0U);
    mem.MapRange(kNetDataAddr, 0x1C0U, 0U);
    mem.MapRange(kGameInfoAddr, 0xC0U, 0U);
    mem.MapRange(kScCourseAddr, 0x200U, 0U);
    mem.MapRange(kStockIcon, 0x700U, 0U);
    mem.MapRange(kAreaTaskAddr, 0x80U, 0U);
    mem.MapRange(kCwAddr, 0x80U, 0U);
    mem.MapRange(kWipeTopAddr, 0x40U, 0U);
    mem.MapRange(kWmMgrAddr, 0x40U, 0U);
    mem.MapRange(a.SceneMgrStateAddr, 0x20U, 0U);
    mem.MapRange(a.SyncedPadP1Addr, 40U, 0U);

    mem.PutU32(a.NetGameMgrPtr, kNetMgrAddr);
    mem.PutU32(a.NetGameErrMgrPtr, kErrMgrAddr);
    mem.PutU32(a.NetGameFlagMgrPtr, kFlagMgrAddr);
    mem.PutU32(a.NetGameDataPtr, kNetDataAddr);
    mem.PutU32(a.GameInfoPtr, kGameInfoAddr);
    mem.PutU32(a.ScCoursePtr, kScCourseAddr);
    mem.PutU32(a.StockIconPtr, kStockIcon);
    mem.PutU32(a.AreaTaskPtr, kAreaTaskAddr);
    mem.PutU32(a.CommonWindowAPtr, kCwAddr);
    mem.PutU32(a.WipeMgrTopPtr, kWipeTopAddr);
    mem.PutU32(a.WorldMapMgrPtr, kWmMgrAddr);
    mem.PutU32(kWmMgrAddr + Off::kWorldMapMgrCurrentEvent, Off::kWorldMapEventIdle);

    StarboardCtr::CoopPortInput mockP2{};
    mockP2.Joined = true;
    mockP2.Connected = true;
    bool coursePaused = false;
    bool worldMapOverlayPause = false;
    bool guestPauseMenu = false;

    Nsmb2CoopHooks coop;
    coop.SetEnabled(true);
    coop.SetPort1Source([](void* ctx) noexcept {
        return *static_cast<StarboardCtr::CoopPortInput*>(ctx);
    }, &mockP2);
    coop.SetTwoControllersLinkedSource([](void*) noexcept { return true; }, nullptr);
    coop.SetP1CoursePausedSource([](void* ctx) noexcept {
        return *static_cast<const bool*>(ctx);
    }, &coursePaused);
    coop.SetWorldMapOverlayPauseSource([](void* ctx) noexcept {
        return *static_cast<const bool*>(ctx);
    }, &worldMapOverlayPause);
    coop.SetGuestPauseMenuSource([](void* ctx) noexcept {
        return *static_cast<const bool*>(ctx);
    }, &guestPauseMenu);

    Require(coop.Update(mem) && coop.HooksPatched() && coop.GetStats().CoursePausePatched,
            "UX test setup must match and patch RootTask, WipeMgr, and CoursePauseMainBegin");

    uint32_t regs[16]{};
    StarboardCtr::TitleCheatGuestState st{regs};
    uint32_t nextPc = 0U;
    const auto runFrame = [&](uint32_t p1Hold = 0U, uint32_t p1Trig = 0U) {
        mem.PutU32(a.SyncedPadP1Addr + 0x00U, 0U);
        mem.PutU32(a.SyncedPadP1Addr + 0x04U, 0U);
        mem.PutU32(a.SyncedPadP1Addr + 0x08U, p1Hold);
        mem.PutU32(a.SyncedPadP1Addr + 0x0CU, p1Trig);
        mem.PutU32(a.SyncedPadP1Addr + 0x10U, 0U);
        regs[14] = 0x00137900U;
        Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "MainLoopPre");
        regs[0] = kWipeTopAddr;
        regs[14] = 0x00255600U;
        Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc), "MidFramePre");
        if (nextPc == a.NetGameDataPackLocalPc) {
            Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc), "PackPacketPost");
        }
    };

    // Enter active Co-op on World Map first (0 -> 50).
    mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    mem.PutU8(kGameInfoAddr + Off::kGameInfoReserveP1, Off::kReserveItemNone);
    mem.PutU8(kGameInfoAddr + Off::kGameInfoReserveP2, Off::kReserveItemNone);
    runFrame();
    Require(mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateCoopActive,
            "Co-op must reach active state 50 on World Map");

    // --- Issue #1: Independent P1 & P2 Reserve Items (NO in-course/map mirroring!) ---
    mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::Course));
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveP1, Off::kReserveItemNone);
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveP2, Off::kReserveItemNone);
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveMirrorP1, Off::kReserveItemNone);
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveMirrorP2, Off::kReserveItemNone);
    mem.PutU8(kStockIcon + Off::kStockIconNextItem, Off::kReserveItemNone);
    mem.PutU8(kStockIcon + Off::kStockIconChanged, 0U);
    runFrame();

    // 1a. P2 picks up a Fire Flower (1) -> P1 stays empty (independent NSMBUD slots)!
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveP2, 1U);
    runFrame();
    Require(mem.GetU8(kScCourseAddr + Off::kScCourseReserveP1) == Off::kReserveItemNone &&
                mem.GetU8(kScCourseAddr + Off::kScCourseReserveP2) == 1U,
            "P2 reserve pickup in-course must stay independent and NOT overwrite P1");

    // 1b. P1 picks up a Super Leaf (6) -> P2 keeps its Fire Flower (1)!
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveP1, 6U);
    runFrame();
    Require(mem.GetU8(kScCourseAddr + Off::kScCourseReserveP1) == 6U &&
                mem.GetU8(kScCourseAddr + Off::kScCourseReserveP2) == 1U,
            "P1 reserve pickup in-course must stay independent and NOT overwrite P2");

    // 1c. P2 deploys reserve item (P2 -> 9) -> P1 keeps its Super Leaf (6)!
    mem.PutU8(kScCourseAddr + Off::kScCourseReserveP2, Off::kReserveItemNone);
    runFrame();
    Require(mem.GetU8(kScCourseAddr + Off::kScCourseReserveP1) == 6U &&
                mem.GetU8(kScCourseAddr + Off::kScCourseReserveP2) == Off::kReserveItemNone,
            "P2 deploying reserve item must NOT clear P1's independent reserve item");

    // 1d. World Map keeps P1 & P2 independent while in Co-op!
    mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    mem.PutU8(kGameInfoAddr + Off::kGameInfoReserveP1, Off::kReserveItemNone);
    mem.PutU8(kGameInfoAddr + Off::kGameInfoReserveP2, 7U); // Gold Flower on P2
    runFrame();
    Require(mem.GetU8(kGameInfoAddr + Off::kGameInfoReserveP1) == Off::kReserveItemNone &&
                mem.GetU8(kGameInfoAddr + Off::kGameInfoReserveP2) == 7U,
            "World Map Co-op must keep P1 & P2 reserve slots independent until exiting to Solo");

    // --- Issue #2: Co-op Course Pause "Return to Map" guardrails ---
    // 2a. Coin Rush (ScCourse + 0x5C == 1) must pass straight through without enabling button 8!
    mem.PutU8(kScCourseAddr + Off::kScCourseGameMode, 1U);
    mem.PutU8(kAreaTaskAddr + Off::kAreaTaskToadHouseFlag, 0U);
    regs[0] = 0x14033000U;
    regs[14] = 0x0036A000U;
    Require(coop.ExecuteHook(kCoopCoursePauseMainBeginPc, st, mem, &nextPc) &&
                nextPc == a.CoursePauseMainBeginOrigPc && regs[14] == 0x0036A000U,
            "CoursePause hook must NOT intercept Coin Rush mode");

    // 2b. Toad House (AreaTask + 0x4D != 0) must pass straight through!
    mem.PutU8(kScCourseAddr + Off::kScCourseGameMode, 0U);
    mem.PutU8(kAreaTaskAddr + Off::kAreaTaskToadHouseFlag, 1U);
    regs[0] = 0x14033000U;
    regs[14] = 0x0036A000U;
    Require(coop.ExecuteHook(kCoopCoursePauseMainBeginPc, st, mem, &nextPc) &&
                nextPc == a.CoursePauseMainBeginOrigPc && regs[14] == 0x0036A000U,
            "CoursePause hook must preserve Toad House Return to Map lock");

    // 2c. Normal Main Game stage enables button 8 via CommonWindowA::setButtonDisabled(cw, 8, 0)!
    mem.PutU8(kAreaTaskAddr + Off::kAreaTaskToadHouseFlag, 0U);
    regs[0] = 0x14033000U;
    regs[14] = 0x0036A000U;
    Require(coop.ExecuteHook(kCoopCoursePauseMainBeginPc, st, mem, &nextPc) &&
                nextPc == a.CoursePauseMainBeginOrigPc &&
                regs[14] == kCoopCoursePauseMainBeginPostPc,
            "Normal Co-op course must chain CoursePauseMainBeginOrigPc");
    Require(coop.ExecuteHook(kCoopCoursePauseMainBeginPostPc, st, mem, &nextPc) &&
                nextPc == a.CommonWindowSetBtnDisabledPc &&
                regs[0] == kCwAddr && regs[1] == Off::kCommonWindowBtnReturnToMap && regs[2] == 0U,
            "Normal Co-op course must re-enable Return to Map button 8");
    Require(coop.ExecuteHook(kCoopCoursePauseMainBeginDonePc, st, mem, &nextPc) &&
                nextPc == 0x0036A000U && coop.GetStats().CoopReturnToMapEnabled == 1U,
            "CoursePause hook must return cleanly to caller LR");

    // --- Issue #3: P2 Pause Menu Navigation (Course Pause + World Map + Sideways Joy-Con) ---
    mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::Course));
    // 3a. P2 holding B (dash) during gameplay when Pause opens must NOT fire spurious B cancel on Pause Frame 1!
    coursePaused = false;
    guestPauseMenu = false;
    mockP2.GuestButtons = (1U << 1U); // B held in gameplay
    mockP2.CirclePadX = 0;
    mockP2.CirclePadY = 0;
    mockP2.Sideways = false;
    runFrame();

    coursePaused = true;
    guestPauseMenu = true;
    runFrame(); // Pause Frame 1 with B still held from gameplay
    Require((mem.GetU32(a.SyncedPadP1Addr + 0x08U) & kSeadBtnB) == 0U &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & kSeadBtnB) == 0U,
            "Buttons P2 already held in gameplay (e.g. dash B) must NOT bleed into Pause Frame 1");

    // 3b. P2 releases B, then presses D-Pad Down -> merges into SyncedPadP1 (navigates to Return to Map)!
    mockP2.GuestButtons = 0U;
    runFrame();
    mockP2.GuestButtons = (1U << 7U); // HID D-Pad Down
    runFrame();
    Require((mem.GetU32(a.SyncedPadP1Addr + 0x08U) & kSeadBtnDown) != 0U &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & kSeadBtnDown) != 0U,
            "P2 D-Pad Down while Course Pause is open must pass through into SyncedPadP1");

    // 3b-bis. P2 D-Pad Up while Course Pause is open MUST NOT be stripped (menu nav works!)
    //         and MUST NOT trigger Reserve Item!
    const uint64_t resPausedBefore = coop.GetStats().P2ReserveItems;
    mockP2.GuestButtons = (1U << 6U); // HID D-Pad Up
    runFrame();
    Require((mem.GetU32(a.SyncedPadP1Addr + 0x08U) & kSeadBtnUp) != 0U &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & kSeadBtnUp) != 0U &&
                coop.GetStats().P2ReserveItems == resPausedBefore,
            "P2 D-Pad Up while Course Pause is open must navigate Pause without stripping or firing Reserve");

    // 3c. P2 diagonal Left Stick (slightly right, strongly down) strips horizontal minor axis!
    mockP2.GuestButtons = (1U << 28U) | (1U << 31U); // Stick Right + Down
    mockP2.CirclePadX = 45;
    mockP2.CirclePadY = -130;
    runFrame();
    Require((mem.GetU32(a.SyncedPadP1Addr + 0x08U) & kSeadStickDown) != 0U &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x08U) & kSeadStickRight) == 0U,
            "P2 Pause stick navigation must strip minor horizontal axis so vertical menus never swallow diagonals");

    // 3d. P2 presses A -> confirms menu option; P2 presses B -> cancels; L+R & Select suppressed while paused!
    const uint64_t bubBefore = coop.GetStats().P2Bubbles;
    const uint64_t resBefore = coop.GetStats().P2ReserveItems;
    mockP2.CirclePadX = 0;
    mockP2.CirclePadY = 0;
    mockP2.GuestButtons = (1U << 0U) | (1U << 2U) | (1U << 8U) | (1U << 9U); // A + Select + L + R
    runFrame();
    Require((mem.GetU32(a.SyncedPadP1Addr + 0x08U) & kSeadBtnA) != 0U &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & kSeadBtnA) != 0U &&
                coop.GetStats().P2Bubbles == bubBefore &&
                coop.GetStats().P2ReserveItems == resBefore,
            "P2 A confirms in Course Pause while Bubble & Reserve Item stay gated while paused");

    // 3e. Sideways single Joy-Con (JoyLeft): Minus (Select) pauses WITHOUT dropping Reserve Item,
    //     and sideways X (ReserveItemTriggered) drops P2 Reserve on rising edge only!
    coursePaused = false;
    guestPauseMenu = false;
    mockP2.GuestButtons = 0U;
    mockP2.Sideways = true;
    mockP2.ReserveItemTriggered = false;
    runFrame();
    const uint64_t pausesBeforeSideways = coop.GetStats().P2Pauses;
    const uint64_t resBeforeSideways = coop.GetStats().P2ReserveItems;
    mockP2.GuestButtons = (1U << 2U); // HID Select (Minus on JoyLeft)
    runFrame();
    Require(coop.GetStats().P2Pauses == pausesBeforeSideways + 1U &&
                coop.GetStats().P2ReserveItems == resBeforeSideways &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & kSeadBtnStart) != 0U,
            "Sideways JoyLeft Minus must trigger Pause cleanly without also dropping Reserve Item");
    mockP2.GuestButtons = (1U << 10U); // Sideways X (top face button)
    mockP2.ReserveItemTriggered = true;
    runFrame();
    Require(coop.GetStats().P2ReserveItems == resBeforeSideways + 1U &&
                (mem.GetU32(a.SyncedPadP2Addr + 0x08U) & (kSeadBtnUp | kSeadBtnX)) == 0U,
            "Sideways Joy-Con X must drop P2 Reserve on rising edge while stripping X (never Run)");
    runFrame(); // Held continuously -> must NOT double-fire
    Require(coop.GetStats().P2ReserveItems == resBeforeSideways + 1U,
            "Holding sideways Joy-Con X must not re-fire Reserve Item");
    mockP2.ReserveItemTriggered = false;

    // 3e-bis. Toad's House guard (AreaTask + 0x4D != 0): neither P1 D-Pad Up nor P2
    //         D-Pad Up / sideways stick-click may emit a Reserve Item packet inside a
    //         Toad House (1:1 parity with 1P overlay's IsToadHouse guard)!
    mem.PutU8(kAreaTaskAddr + Off::kAreaTaskToadHouseFlag, 1U);
    mockP2.Sideways = false;
    mockP2.GuestButtons = 0U;
    runFrame(0U, 0U);
    const uint64_t p1ResInToadBefore = coop.GetStats().P1ReserveItems;
    const uint64_t p2ResInToadBefore = coop.GetStats().P2ReserveItems;
    mockP2.GuestButtons = (1U << 6U); // HID D-Pad Up
    runFrame(kSeadBtnUp, kSeadBtnUp);
    Require(coop.GetStats().P1ReserveItems == p1ResInToadBefore &&
                coop.GetStats().P2ReserveItems == p2ResInToadBefore &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x08U) & kSeadBtnUp) == 0U &&
                (mem.GetU32(a.SyncedPadP2Addr + 0x08U) & kSeadBtnUp) == 0U,
            "Inside Toad House (AreaTask+0x4D!=0), neither P1 nor P2 D-Pad Up may emit Reserve Item");
    // Sideways X is also suppressed inside a Toad House.
    mockP2.Sideways = true;
    mockP2.ReserveItemTriggered = true;
    runFrame(0U, 0U);
    Require(coop.GetStats().P2ReserveItems == p2ResInToadBefore,
            "Inside Toad House, P2 sideways X must not emit Reserve Item");
    // Leaving Toad House (AreaTask + 0x4D == 0) restores both P1 & P2 Reserve cleanly!
    mem.PutU8(kAreaTaskAddr + Off::kAreaTaskToadHouseFlag, 0U);
    mockP2.Sideways = false;
    mockP2.ReserveItemTriggered = false;
    mockP2.GuestButtons = 0U;
    runFrame(0U, 0U);
    mockP2.GuestButtons = (1U << 6U);
    runFrame(kSeadBtnUp, kSeadBtnUp);
    Require(coop.GetStats().P1ReserveItems == p1ResInToadBefore + 1U &&
                coop.GetStats().P2ReserveItems == p2ResInToadBefore + 1U,
            "Leaving Toad House must restore both P1 and P2 Reserve Item triggers immediately");

    // 3e-ter. v0.1.4 single sideways Joy-Con (P2) in active course gameplay:
    //   B = Jump, Y = Run, X = Drop Reserve Item (stripped, never Run), A = Spin Jump
    //   (R, never a second Jump), SL / SR Spin, SL + SR Bubble, SL + A never Bubble,
    //   stick click reserved for Starboard Settings (no gameplay at all); Pause and
    //   Toad Houses keep plain A / X.
    {
        using Sm3dlNativeGame::SwitchNpadStyleKind;
        const auto p2Hold = [&]() { return mem.GetU32(a.SyncedPadP2Addr + 0x08U); };
        const auto joy = [](SwitchNpadStyleKind style, uint64_t raw) {
            return Nsmb2CoopPortFromSwitchNpad(style, raw, 0, 0, 0, 0);
        };
        constexpr uint64_t kJlRight = uint64_t{1U} << 14U; // -> X
        constexpr uint64_t kJlDown = uint64_t{1U} << 15U;  // -> A
        constexpr uint64_t kJlLeft = uint64_t{1U} << 12U;  // -> B
        constexpr uint64_t kJlUp = uint64_t{1U} << 13U;    // -> Y
        constexpr uint64_t kJlSl = uint64_t{1U} << 24U;    // -> L
        constexpr uint64_t kJlSr = uint64_t{1U} << 25U;    // -> R
        constexpr uint64_t kJlStick = uint64_t{1U} << 4U;  // Settings shortcut
        coursePaused = false;
        guestPauseMenu = false;
        mem.PutU8(kAreaTaskAddr + Off::kAreaTaskToadHouseFlag, 0U);
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, 0U);
        runFrame();
        const uint64_t res0 = coop.GetStats().P2ReserveItems;
        const uint64_t bub0 = coop.GetStats().P2Bubbles;

        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, kJlStick);
        Require(mockP2.Sideways && mockP2.GuestButtons == 0U && !mockP2.ReserveItemTriggered &&
                    !StarboardCtr::CoopPortTriggersReserveItem(mockP2) &&
                    !StarboardCtr::CoopPortTriggersPause(mockP2),
                "v0.1.4: P2 single Joy-Con stick click carries no gameplay button (Settings only)");
        runFrame();
        Require(coop.GetStats().P2ReserveItems == res0 && p2Hold() == 0U,
                "v0.1.4: P2 single Joy-Con stick click never drops the Reserve Item");

        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, kJlRight);
        Require(mockP2.ReserveItemTriggered && (mockP2.GuestButtons & (1U << 10U)) != 0U,
                "v0.1.4: P2 single Joy-Con X is its Reserve Item button");
        runFrame();
        Require(coop.GetStats().P2ReserveItems == res0 + 1U &&
                    (p2Hold() & (kSeadBtnX | kSeadBtnY | kSeadBtnUp)) == 0U,
                "v0.1.4: P2 single Joy-Con X drops Reserve Item in course and never Runs");
        runFrame();
        Require(coop.GetStats().P2ReserveItems == res0 + 1U,
                "v0.1.4: holding P2 single Joy-Con X never re-fires Reserve Item");
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, 0U);
        runFrame();

        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, kJlDown);
        runFrame();
        Require((p2Hold() & kSeadBtnR) != 0U && (p2Hold() & (kSeadBtnA | kSeadBtnB)) == 0U,
                "v0.1.4: P2 single Joy-Con A is Spin Jump (R) in course, never a second Jump");
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, kJlDown | kJlSl);
        runFrame();
        Require(coop.GetStats().P2Bubbles == bub0,
                "v0.1.4: P2 single Joy-Con SL + A (both Spin) never triggers the 2P Bubble");
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, 0U);
        runFrame();
        Require((p2Hold() & (kSeadBtnR | kSeadBtnA)) == 0U,
                "v0.1.4: releasing P2 single Joy-Con A releases its Spin Jump");

        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, kJlLeft);
        runFrame();
        Require((p2Hold() & kSeadBtnB) != 0U && (p2Hold() & kSeadBtnR) == 0U,
                "v0.1.4: P2 single Joy-Con B stays Jump");
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, kJlUp);
        runFrame();
        Require((p2Hold() & kSeadBtnY) != 0U && coop.GetStats().P2ReserveItems == res0 + 1U,
                "v0.1.4: P2 single Joy-Con Y stays Run / Fireball / Grab");
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, kJlSl | kJlSr);
        runFrame();
        Require(coop.GetStats().P2Bubbles == bub0 + 1U,
                "v0.1.4: P2 single Joy-Con SL + SR still triggers the 2P Bubble");
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, 0U);
        runFrame();

        // JoyRight: Y (raw bit 3) -> X -> Reserve Item; X (raw bit 2) -> A -> Spin.
        mockP2 = joy(SwitchNpadStyleKind::JoyRight, uint64_t{1U} << 3U);
        runFrame();
        Require(coop.GetStats().P2ReserveItems == res0 + 2U && (p2Hold() & kSeadBtnX) == 0U,
                "v0.1.4: P2 single JoyRight top face button drops Reserve Item");
        mockP2 = joy(SwitchNpadStyleKind::JoyRight, uint64_t{1U} << 2U);
        runFrame();
        Require((p2Hold() & kSeadBtnR) != 0U && (p2Hold() & kSeadBtnA) == 0U,
                "v0.1.4: P2 single JoyRight right face button is Spin Jump");
        mockP2 = joy(SwitchNpadStyleKind::JoyRight, 0U);
        runFrame();

        // A Spin held when Pause opens stays stripped until released (never confirms).
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, kJlDown);
        runFrame();
        coursePaused = true;
        guestPauseMenu = true;
        runFrame();
        Require((p2Hold() & (kSeadBtnA | kSeadBtnR)) == 0U,
                "v0.1.4: P2 Spin A held into Pause stays stripped (never a Pause confirm)");
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, 0U);
        runFrame();
        // Fresh presses in Pause keep plain A / X.
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, kJlDown);
        runFrame();
        Require((p2Hold() & kSeadBtnA) != 0U && (p2Hold() & kSeadBtnR) == 0U,
                "v0.1.4: P2 single Joy-Con A confirms in Pause");
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, kJlRight);
        runFrame();
        Require(coop.GetStats().P2ReserveItems == res0 + 2U && (p2Hold() & kSeadBtnX) != 0U,
                "v0.1.4: P2 single Joy-Con X stays X in Pause (no Reserve Item)");
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, 0U);
        coursePaused = false;
        guestPauseMenu = false;
        runFrame();

        // Toad House: A stays Jump.
        mem.PutU8(kAreaTaskAddr + Off::kAreaTaskToadHouseFlag, 1U);
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, kJlDown);
        runFrame();
        Require((p2Hold() & kSeadBtnA) != 0U && (p2Hold() & kSeadBtnR) == 0U,
                "v0.1.4: P2 single Joy-Con A stays Jump inside a Toad House");
        mockP2 = joy(SwitchNpadStyleKind::JoyLeft, 0U);
        runFrame();
        mem.PutU8(kAreaTaskAddr + Off::kAreaTaskToadHouseFlag, 0U);

        // P1 single Joy-Con: SL + A (Spin from A only) never bubbles; SL + SR does.
        const uint64_t p1Bub0 = coop.GetStats().P1Bubbles;
        runFrame(0U, 0U);
        coop.SetP1SpinFromFaceOnly(true);
        runFrame(kSeadBubbleChord, kSeadBubbleChord);
        Require(coop.GetStats().P1Bubbles == p1Bub0,
                "v0.1.4: P1 single Joy-Con SL + A (Spin from A) never triggers the 2P Bubble");
        coop.SetP1SpinFromFaceOnly(false);
        runFrame(0U, 0U);
        runFrame(kSeadBubbleChord, kSeadBubbleChord);
        Require(coop.GetStats().P1Bubbles == p1Bub0 + 1U,
                "v0.1.4: P1 single Joy-Con SL + SR still triggers the 2P Bubble");
        runFrame(0U, 0U);
        mockP2 = StarboardCtr::CoopPortInput{};
        mockP2.Joined = true;
        mockP2.Connected = true;
    }

    // 3e-quater. v0.1.4 P2 follows a CUSTOM active Button Mapping (the table P1's
    //   Settings -> Button Mapping edits): rebinding moves P2's buttons exactly like
    //   P1's, and a rebound X / A loses its single Joy-Con extra meaning (Reserve
    //   Item / Spin Jump) because it is no longer on its own slot.
    {
        using Sm3dlNativeGame::SwitchNpadStyleKind;
        const auto p2Hold = [&]() { return mem.GetU32(a.SyncedPadP2Addr + 0x08U); };
        constexpr uint32_t kHidA = 1U << 0U;
        constexpr uint32_t kHidB = 1U << 1U;
        constexpr uint32_t kHidX = 1U << 10U;
        constexpr uint32_t kHidY = 1U << 11U;
        constexpr uint64_t kJlRight = uint64_t{1U} << 14U; // -> X
        constexpr uint64_t kJlDown = uint64_t{1U} << 15U;  // -> A
        constexpr uint64_t kJlLeft = uint64_t{1U} << 12U;  // -> B
        constexpr uint64_t kJlUp = uint64_t{1U} << 13U;    // -> Y

        // Custom table: A <-> B swapped, X presses Y, Y untouched.
        StarboardCtr::ButtonMappingTable custom = StarboardCtr::CanonicalButtonMappingTable();
        custom.HidByGamepadBit[0] = kHidB;
        custom.HidByGamepadBit[1] = kHidA;
        custom.HidByGamepadBit[2] = kHidY;
        Require(custom.IsRebound(0U) && custom.IsRebound(1U) && custom.IsRebound(2U) &&
                    !custom.IsRebound(3U),
                "v0.1.4 remap: custom table rebinds A, B and X and keeps Y on its own slot");
        const auto pad = [&](SwitchNpadStyleKind style, uint64_t raw,
                             const StarboardCtr::ButtonMappingTable& table) {
            return Nsmb2CoopPadFromSwitchNpad(style, raw, 0, 0, 0, 0, table);
        };

        // Pure mapping: P2's pad goes through the given table, own-slot bits follow it.
        {
            const auto sA = pad(SwitchNpadStyleKind::JoyLeft, kJlDown, custom);
            const auto sB = pad(SwitchNpadStyleKind::JoyLeft, kJlLeft, custom);
            const auto sX = pad(SwitchNpadStyleKind::JoyLeft, kJlRight, custom);
            const auto sY = pad(SwitchNpadStyleKind::JoyLeft, kJlUp, custom);
            Require(sA.Port.GuestButtons == kHidB && sA.OwnSlotHid == 0U,
                    "v0.1.4 remap: P2 A presses B through the custom table (not on its own slot)");
            Require(sB.Port.GuestButtons == kHidA && sB.OwnSlotHid == 0U,
                    "v0.1.4 remap: P2 B presses A through the custom table (not on its own slot)");
            Require(sX.Port.GuestButtons == kHidY && sX.OwnSlotHid == 0U &&
                        !sX.Port.ReserveItemTriggered,
                    "v0.1.4 remap: P2 X rebound to Y is no Reserve Item button");
            Require(sY.Port.GuestButtons == kHidY && sY.OwnSlotHid == kHidY,
                    "v0.1.4 remap: P2 Y left alone stays Y on its own slot");
            // JoyRight: raw Y (bit 3) -> X, raw X (bit 2) -> A through the same table.
            const auto jrX = pad(SwitchNpadStyleKind::JoyRight, uint64_t{1U} << 3U, custom);
            const auto jrA = pad(SwitchNpadStyleKind::JoyRight, uint64_t{1U} << 2U, custom);
            Require(jrX.Port.GuestButtons == kHidY && !jrX.Port.ReserveItemTriggered &&
                        jrA.Port.GuestButtons == kHidB && jrA.OwnSlotHid == 0U,
                    "v0.1.4 remap: P2 JoyRight follows the same custom table");
            // Canonical table == default overload while nothing is published.
            StarboardCtr::ResetActiveButtonMapping();
            const auto canon = pad(SwitchNpadStyleKind::JoyLeft, kJlRight,
                                   StarboardCtr::CanonicalButtonMappingTable());
            const auto dflt = Nsmb2CoopPadFromSwitchNpad(SwitchNpadStyleKind::JoyLeft, kJlRight,
                                                         0, 0, 0, 0);
            Require(canon.Port.GuestButtons == kHidX && canon.OwnSlotHid == kHidX &&
                        canon.Port.ReserveItemTriggered &&
                        dflt.Port.GuestButtons == canon.Port.GuestButtons &&
                        dflt.OwnSlotHid == canon.OwnSlotHid,
                    "v0.1.4 remap: unpublished active mapping is the canonical table");
            // Published full-controller custom table applies to upright P2 (FullKey / JoyDual).
            StarboardCtr::PublishActiveButtonMapping(custom, 77U);
            uint64_t rev = 0U;
            const auto liveFull = Nsmb2CoopPadFromSwitchNpad(SwitchNpadStyleKind::FullKey,
                                                             uint64_t{1U} << 0U, // Switch A
                                                             0, 0, 0, 0);
            Require(StarboardCtr::ActiveButtonMappingPublished(&rev) && rev == 77U &&
                        liveFull.Port.GuestButtons == kHidB && liveFull.OwnSlotHid == 0U,
                    "v0.1.4 remap: upright live P2 read uses the published active Button Mapping");
#if __has_include("starboard_single_joycon_mapping.h")
            // Single sideways Joy-Con P2 uses its own separate single Joy-Con profile
            // (independent of the full-controller table).
            const auto liveSidewaysDefault = Nsmb2CoopPadFromSwitchNpad(SwitchNpadStyleKind::JoyLeft,
                                                                        kJlDown, 0, 0, 0, 0);
            Require(liveSidewaysDefault.Port.GuestButtons == kHidA && liveSidewaysDefault.OwnSlotHid == kHidA,
                    "v0.1.4 remap: sideways P2 ignores full-controller table and uses single Joy-Con profile");
            auto sjc = StarboardCtr::DefaultSingleJoyConMapping();
            sjc.Targets[0] = Sm3dlNativeGame::NativeControlAction::B; // rotated A -> B
            sjc.Targets[1] = Sm3dlNativeGame::NativeControlAction::A; // rotated B -> A
            StarboardCtr::SetActiveSingleJoyConMapping(sjc);
            const auto liveSidewaysCustom = Nsmb2CoopPadFromSwitchNpad(SwitchNpadStyleKind::JoyLeft,
                                                                       kJlDown, 0, 0, 0, 0);
            Require(liveSidewaysCustom.Port.GuestButtons == kHidB && liveSidewaysCustom.OwnSlotHid == 0U,
                    "v0.1.4 remap: sideways P2 read uses ActiveSingleJoyConButtonMapping");
            StarboardCtr::ResetActiveSingleJoyConMapping();
#else
            const auto live = Nsmb2CoopPadFromSwitchNpad(SwitchNpadStyleKind::JoyLeft, kJlDown,
                                                         0, 0, 0, 0);
            Require(live.Port.GuestButtons == kHidB && live.OwnSlotHid == 0U,
                    "v0.1.4 remap: live P2 read uses the published active Button Mapping");
#endif
            StarboardCtr::CoopPortInput mapped{};
            mapped.GuestButtons = kHidX | kHidY;
            Require(Nsmb2OwnSlotHidFromMapping(mapped, custom) == kHidY &&
                        Nsmb2OwnSlotHidFromMapping(mapped, StarboardCtr::CanonicalButtonMappingTable()) ==
                            (kHidX | kHidY),
                    "v0.1.4 remap: scripted / desktop own-slot bits drop rebound buttons only");
            StarboardCtr::ResetActiveButtonMapping();
        }

        // End to end through the hooks with the sample source (the Switch path).
        coursePaused = false;
        guestPauseMenu = false;
        mem.PutU8(kAreaTaskAddr + Off::kAreaTaskToadHouseFlag, 0U);
        Nsmb2P2PadSample sample = pad(SwitchNpadStyleKind::JoyLeft, 0U, custom);
        coop.SetPort1SampleSource(
            [](void* ctx) noexcept { return *static_cast<Nsmb2P2PadSample*>(ctx); }, &sample);
        runFrame();
        const uint64_t res0 = coop.GetStats().P2ReserveItems;

        sample = pad(SwitchNpadStyleKind::JoyLeft, kJlRight, custom);
        runFrame();
        Require(coop.LastPort1OwnSlotHid() == 0U && coop.GetStats().P2ReserveItems == res0 &&
                    (p2Hold() & kSeadBtnY) != 0U && (p2Hold() & kSeadBtnX) == 0U,
                "v0.1.4 remap: P2 X rebound to Y Runs (Y) in course and never drops Reserve Item");
        sample = pad(SwitchNpadStyleKind::JoyLeft, 0U, custom);
        runFrame();

        sample = pad(SwitchNpadStyleKind::JoyLeft, kJlDown, custom);
        runFrame();
        Require((p2Hold() & kSeadBtnB) != 0U && (p2Hold() & (kSeadBtnA | kSeadBtnR)) == 0U,
                "v0.1.4 remap: P2 A rebound to B Jumps (B) and is never Spin Jump");
        sample = pad(SwitchNpadStyleKind::JoyLeft, 0U, custom);
        runFrame();

        sample = pad(SwitchNpadStyleKind::JoyLeft, kJlLeft, custom);
        runFrame();
        Require((p2Hold() & kSeadBtnA) != 0U && (p2Hold() & kSeadBtnR) == 0U,
                "v0.1.4 remap: P2 B rebound to A presses plain A (a rebound A never Spins)");
        sample = pad(SwitchNpadStyleKind::JoyLeft, 0U, custom);
        runFrame();

        // Y -> X: X arrives from another controller button, so it is plain X (Run).
        StarboardCtr::ButtonMappingTable yToX = StarboardCtr::CanonicalButtonMappingTable();
        yToX.HidByGamepadBit[3] = kHidX;
        sample = pad(SwitchNpadStyleKind::JoyLeft, kJlUp, yToX);
        runFrame();
        Require(coop.GetStats().P2ReserveItems == res0 && (p2Hold() & kSeadBtnX) != 0U,
                "v0.1.4 remap: X pressed by a rebound Y is plain X (no Reserve Item)");
        sample = pad(SwitchNpadStyleKind::JoyLeft, 0U, yToX);
        runFrame();

        // Back to the canonical table: X on its own slot drops the Reserve Item again.
        sample = pad(SwitchNpadStyleKind::JoyLeft, kJlRight, StarboardCtr::CanonicalButtonMappingTable());
        runFrame();
        Require(coop.LastPort1OwnSlotHid() == kHidX && coop.GetStats().P2ReserveItems == res0 + 1U &&
                    (p2Hold() & kSeadBtnX) == 0U,
                "v0.1.4 remap: canonical X on its own slot drops the P2 Reserve Item again");
        sample = pad(SwitchNpadStyleKind::JoyLeft, 0U, StarboardCtr::CanonicalButtonMappingTable());
        runFrame();

        // Legacy Port1 source (scripted / desktop, already mapped): own-slot bits come
        // from the ACTIVE mapping, so a published X rebind also blocks its Reserve Item.
        coop.SetPort1SampleSource(nullptr, nullptr);
        StarboardCtr::PublishActiveButtonMapping(custom, 78U);
        mockP2 = StarboardCtr::CoopPortInput{};
        mockP2.Joined = true;
        mockP2.Connected = true;
        mockP2.Sideways = true;
        runFrame();
        mockP2.GuestButtons = kHidX;
        mockP2.ReserveItemTriggered = true;
        runFrame();
        Require(coop.LastPort1OwnSlotHid() == 0U && coop.GetStats().P2ReserveItems == res0 + 1U &&
                    (p2Hold() & kSeadBtnX) != 0U,
                "v0.1.4 remap: scripted P2 X with X rebound (published) is plain X, no Reserve Item");
        mockP2.GuestButtons = 0U;
        mockP2.ReserveItemTriggered = false;
        runFrame();
        StarboardCtr::ResetActiveButtonMapping();
        mockP2.GuestButtons = kHidX;
        mockP2.ReserveItemTriggered = true;
        runFrame();
        Require(coop.LastPort1OwnSlotHid() == kHidX && coop.GetStats().P2ReserveItems == res0 + 2U,
                "v0.1.4 remap: scripted P2 X with the canonical mapping drops the Reserve Item");
        mockP2 = StarboardCtr::CoopPortInput{};
        mockP2.Joined = true;
        mockP2.Connected = true;
        runFrame();
    }

    // 3f. World Map Pause: P2 + opens World Map Pause; while WorldMapOverlayPause is true,
    //     guest SyncedPadP1 is NOT poked (overlay owns P2 input); when native Save/Quit confirm
    //     sub-dialog opens (guestPauseMenu=true, worldMapOverlayPause=false), P2 controls it!
    mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(Nsmb2SceneId::CourseSelect));
    mockP2.Sideways = false;
    mockP2.GuestButtons = 0U;
    worldMapOverlayPause = false;
    guestPauseMenu = false;
    runFrame();
    const uint64_t wmPausesBefore = coop.GetStats().P2Pauses;
    mockP2.GuestButtons = (1U << 3U); // HID Start (+)
    runFrame();
    Require(coop.GetStats().P2Pauses == wmPausesBefore + 1U &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & kSeadBtnStart) != 0U,
            "P2 + on World Map must open World Map Pause via SyncedPadP1");

    // Overlay open -> P2 D-pad/A/Start stay out of SyncedPadP1!
    worldMapOverlayPause = true;
    guestPauseMenu = true;
    mockP2.GuestButtons = 0U;
    runFrame();
    mockP2.GuestButtons = (1U << 3U) | (1U << 0U);
    runFrame();
    Require(coop.GetStats().P2Pauses == wmPausesBefore + 1U &&
                (mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & (kSeadBtnStart | kSeadBtnA)) == 0U,
            "While WorldMapPause overlay owns Pause, P2 buttons must not leak into SyncedPadP1");

    // Native World Map confirm dialog -> P2 A passes through cleanly into SyncedPadP1!
    worldMapOverlayPause = false;
    guestPauseMenu = true;
    mockP2.GuestButtons = 0U;
    runFrame();
    mockP2.GuestButtons = (1U << 0U); // A
    runFrame();
    Require((mem.GetU32(a.SyncedPadP1Addr + 0x0CU) & kSeadBtnA) != 0U,
            "During World Map native Save/Quit confirm dialog, P2 A must pass through into SyncedPadP1");

    // 3g. Pure helper CoopPortToOverlayPauseButtons maps D-pad, filtered stick, A, B, and Pause!
    {
        namespace OB = StarboardCtr::TitleOverlayButton;
        StarboardCtr::CoopPortInput p2{};
        p2.Joined = true;
        p2.Connected = true;
        p2.GuestButtons = (1U << 0U) | (1U << 3U); // A + Start
        p2.CirclePadX = 35;
        p2.CirclePadY = -120; // Down dominates over slight Right
        const uint32_t mapped = CoopPortToOverlayPauseButtons(p2);
        Require((mapped & OB::A) != 0U && (mapped & OB::Plus) != 0U &&
                    (mapped & OB::Down) != 0U && (mapped & OB::Right) == 0U,
                "CoopPortToOverlayPauseButtons must map A, Plus, and dominant stick axis cleanly");
        p2.Connected = false;
        Require(CoopPortToOverlayPauseButtons(p2) == 0U,
                "Disconnected P2 port must produce zero overlay pause buttons");
    }

    // 1f. Co-op -> Solo transition carries P2 reserve item over to P1 when P1 is empty!
    mem.PutU8(kGameInfoAddr + Off::kGameInfoReserveP1, Off::kReserveItemNone);
    mem.PutU8(kGameInfoAddr + Off::kGameInfoReserveP2, 4U); // Mini Mushroom on P2
    coop.SetEnabled(false);
    mockP2.Joined = false;
    worldMapOverlayPause = false;
    guestPauseMenu = false;
    runFrame();
    Require(mem.GetU32(kNetMgrAddr + Off::kNetMgrState) == kNetStateSolo &&
                mem.GetU8(kGameInfoAddr + Off::kGameInfoReserveP1) == 4U,
            "Switching Co-op -> Solo must carry P2's reserve item over to P1");
}

void TestRealRegionalCodeBinsIfConfigured() {
    const char* codeDirEnv = std::getenv("NSMB2_TEST_CODE_DIR");
    if (codeDirEnv == nullptr || codeDirEnv[0] == '\0') {
        return;
    }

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

    struct WritableCodeBin {
        std::vector<uint8_t> Data;

        [[nodiscard]] bool IsMapped(uint32_t addr, size_t size) const noexcept {
            if (addr < 0x00100000U || size == 0U) return false;
            const size_t off = static_cast<size_t>(addr - 0x00100000U);
            return off <= Data.size() && size <= (Data.size() - off);
        }
        [[nodiscard]] bool Read32(uint32_t addr, uint32_t* out) const noexcept {
            if (!IsMapped(addr, 4U) || (addr & 3U) != 0U) return false;
            const size_t off = static_cast<size_t>(addr - 0x00100000U);
            if (out != nullptr) {
                *out = StarboardCtr::ReadLe32(Data.data() + off);
            }
            return true;
        }
        [[nodiscard]] bool Write32(uint32_t addr, uint32_t val) noexcept {
            if (!IsMapped(addr, 4U) || (addr & 3U) != 0U) return false;
            const size_t off = static_cast<size_t>(addr - 0x00100000U);
            StarboardCtr::WriteLe32(Data.data() + off, val);
            return true;
        }
        [[nodiscard]] bool WriteHostBytes(uint32_t addr, std::span<const uint8_t> bytes) noexcept {
            if (!IsMapped(addr, bytes.size())) return false;
            const size_t off = static_cast<size_t>(addr - 0x00100000U);
            std::memcpy(Data.data() + off, bytes.data(), bytes.size());
            return true;
        }
    };

    const std::filesystem::path dir(codeDirEnv);
    for (size_t i = 0U; i < kBinSpecs.size(); ++i) {
        const auto& spec = kBinSpecs[i];
        const auto& build = kNsmb2CoopBuilds[i];
        const std::filesystem::path binPath = dir / spec.Filename;
        std::ifstream in(binPath, std::ios::binary);
        Require(in.good(), "NSMB2_TEST_CODE_DIR must provide all 10 worldwide code.bin files");
        if (!in.good()) continue;

        WritableCodeBin bin;
        bin.Data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        Require(bin.Data.size() == spec.ExpectedSize,
                "Real code.bin must match exact Standard (5,255,168) or Gold/Special (5,263,360) size");

        // 100% of 49 signatures (196 words) must match bit-for-bit on the exact build!
        Require(VerifyAllCoopSignaturesForBuild(bin, build),
                "Real code.bin must match 49/49 co-op signatures (196/196 words) bit-for-bit");
        const auto probe = ProbeNsmb2CoopBuild(bin);
        Require(probe.Status == CoopSigProbe::Matched && probe.Build == &build &&
                    probe.Build->Region == spec.Region,
                "ProbeNsmb2CoopBuild must identify exact build on real code.bin");

        // Zero cross-build matches against any of the other 9 builds!
        for (size_t j = 0U; j < kNsmb2CoopBuilds.size(); ++j) {
            if (i == j) continue;
            Require(ProbeCoopSignaturesForBuild(bin, kNsmb2CoopBuilds[j]) == CoopSigProbe::Mismatch,
                    "Real code.bin must mismatch all 9 other worldwide co-op signature tables");
        }

        // Verify all 11 .rodata hook slots match their exact OrigPc bit-for-bit!
        const auto& a = build.Addresses;
        uint32_t slotWord = 0U;
        Require(bin.Read32(a.RootTaskCalcVtableSlot, &slotWord) && slotWord == a.RootTaskCalcOrigPc &&
                    bin.Read32(a.WipeMgrCalcVtableSlot, &slotWord) && slotWord == a.WipeMgrCalcOrigPc &&
                    bin.Read32(a.TitleMatchBeginSlot, &slotWord) && slotWord == a.TitleMatchBeginOrigPc &&
                    bin.Read32(a.TitleMatchExecSlot, &slotWord) && slotWord == a.TitleMatchExecOrigPc &&
                    bin.Read32(a.TitleModeExecSlot, &slotWord) && slotWord == a.TitleModeExecOrigPc &&
                    bin.Read32(a.PlayerBodyCollideSlot, &slotWord) && slotWord == a.PlayerBodyCollideOrigPc &&
                    bin.Read32(a.PlayerAttackCollideSlot, &slotWord) && slotWord == a.PlayerAttackCollideOrigPc &&
                    bin.Read32(a.PlayerBubbleCollideSlot, &slotWord) && slotWord == a.PlayerBubbleCollideOrigPc &&
                    bin.Read32(a.CoursePauseMainBeginSlot, &slotWord) && slotWord == a.CoursePauseMainBeginOrigPc &&
                    bin.Read32(a.CourseSceneExecVtableSlot, &slotWord) && slotWord == a.CourseSceneExecOrigPc &&
                    bin.Read32(a.PlayerObjExecVtableSlot, &slotWord) && slotWord == a.PlayerObjExecOrigPc,
                "All 11 .rodata hook slots in real code.bin must match OrigPc bit-for-bit");

        // Patch via Nsmb2CoopHooks::Update, verify savestate re-probe succeeds while patched,
        // and verify disabling reverts every revertible slot cleanly!
        Nsmb2CoopHooks coop;
        coop.SetEnabled(true);
        coop.SetPlayerCollisionEnabled(false);
        Require(coop.Update(bin) && coop.Region() == spec.Region && coop.HooksPatched() &&
                    coop.GetStats().TitleMatchPatched && coop.GetStats().TitleModePatched &&
                    coop.GetStats().CoursePausePatched &&
                    coop.GetStats().CourseSceneExecPatched &&
                    coop.GetStats().PlayerObjExecPatched &&
                    coop.GetStats().PlayerCollisionHookPatched,
                "Nsmb2CoopHooks::Update must patch all 11 hook slots cleanly on real code.bin");
        const auto patchedProbe = ProbeNsmb2CoopBuild(bin);
        Require(patchedProbe.Status == CoopSigProbe::Matched && patchedProbe.Build == &build,
                "Patched real code.bin must still re-verify cleanly after savestate restore");
        coop.SetEnabled(false);
        coop.SetPlayerCollisionEnabled(true);
        (void)coop.Update(bin);
        Require(bin.Read32(a.RootTaskCalcVtableSlot, &slotWord) && slotWord == a.RootTaskCalcOrigPc &&
                    bin.Read32(a.CoursePauseMainBeginSlot, &slotWord) && slotWord == a.CoursePauseMainBeginOrigPc &&
                    bin.Read32(a.CourseSceneExecVtableSlot, &slotWord) && slotWord == a.CourseSceneExecOrigPc &&
                    bin.Read32(a.PlayerObjExecVtableSlot, &slotWord) && slotWord == a.PlayerObjExecOrigPc &&
                    bin.Read32(a.PlayerBodyCollideSlot, &slotWord) && slotWord == a.PlayerBodyCollideOrigPc &&
                    bin.Read32(a.PlayerAttackCollideSlot, &slotWord) && slotWord == a.PlayerAttackCollideOrigPc &&
                    bin.Read32(a.PlayerBubbleCollideSlot, &slotWord) && slotWord == a.PlayerBubbleCollideOrigPc,
                "Disabling co-op and collision bypass must restore original real code.bin bytes");
    }
    std::printf("nsmb2_coop_tests: verified 10/10 real worldwide code.bin binaries (49/49 sigs each) via NSMB2_TEST_CODE_DIR\n");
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

void TestDynamicCoopCamera() {
    using Off = Nsmb2CoopOffsets;
    using Tuning = Nsmb2CoopCameraTuning;
    using Suspend = Nsmb2DynamicCameraSuspendReason;

    // 1. Verify 16:9 tile-cull widening headroom at max dynamic zoom-out (1.45x):
    //    BgRenderer native +8u + Nsmb2RuntimeHooks +24u = 32u/side must exceed
    //    16:9 widescreen expansion at 1.45x (~15.47u/side) by a full 16u tile!
    {
        const float maxW = Tuning::kBaseViewWidth * Tuning::kMaxDynamicZoom;
        const float wideExtraPerSide = maxW * ((16.0F / 9.0F) / (5.0F / 3.0F) - 1.0F) * 0.5F;
        Require(Nsmb2RuntimeHooks::kTileCullExtraHalfWidth + 8.0F > wideExtraPerSide + 16.0F,
                "16:9 BgRenderer tile-cull widening must maintain >=1 full tile margin at max dynamic zoom");
        Require(Tuning::kMaxDynamicZoom >= 1.35F && Tuning::kMaxDynamicZoom <= 1.50F,
                "Max dynamic zoom should stay cleanly in NSMB U Deluxe range (1.35x..1.50x)");
    }

    auto makeBaseInput = []() noexcept -> Nsmb2DynamicCameraInput {
        Nsmb2DynamicCameraInput in{};
        in.CoopCourseActive = true;
        in.DynamicSettingEnabled = true;
        in.StageCameraAddr = 0x14050000U;
        in.CameraActive = true;
        in.NativeZoom = 1.0F;
        in.ZoneMaxZoom = 1.0F;
        in.ZoneBounds = {0.0F, 0.0F, 2400.0F, 384.0F};
        in.EffectiveBounds = {0.0F, 0.0F, 2400.0F, 384.0F};
        in.NativeRect = {440.0F, 0.0F, 760.0F, 192.0F}; // Native centered on P1 around x=600
        in.P1Trackable = true;
        in.P2Trackable = true;
        in.P1IsLeader = true;
        in.P2IsLeader = false;
        in.P1X = 600.0F;
        in.P1Y = 64.0F;
        in.P2X = 640.0F;
        in.P2Y = 64.0F;
        return in;
    };

    // 2. Midpoint tracking horizontally & vertically + smooth zoom-out in wide/tall zone.
    {
        Nsmb2DynamicCoopCamera cam;
        auto in = makeBaseInput();
        in.P1X = 600.0F;
        in.P2X = 960.0F; // dx = 360u -> (360 + 128)/320 > 1.45x -> clamped to 1.45x!
        in.P1Y = 80.0F;
        in.P2Y = 200.0F; // dy = 120u -> midY = 140 + 28 = 168

        float prevZoom = 1.0F;
        float prevCx = in.NativeRect.CenterX();
        Nsmb2DynamicCameraOutput last{};
        for (int f = 0; f < 120; ++f) {
            last = cam.Step(in);
            Require(last.Active && last.ApplyWrite && last.SuspendReason == Suspend::None,
                    "Dynamic camera must be active with two trackable players in wide zone");
            // Smoothness: per-frame zoom and center step must stay bounded (no jerks/snaps!)
            Require(std::fabs(last.Zoom - prevZoom) < 0.06F,
                    "Per-frame dynamic zoom delta must be smoothly damped");
            Require(std::fabs(last.Rect.CenterX() - prevCx) < 30.0F,
                    "Per-frame dynamic horizontal follow delta must be smoothly damped");
            // Strict zone clamping on EVERY single intermediate frame!
            Require(last.Rect.Left >= in.EffectiveBounds.Left - 0.01F &&
                        last.Rect.Right <= in.EffectiveBounds.Right + 0.01F &&
                        last.Rect.Bottom >= in.EffectiveBounds.Bottom - 0.01F &&
                        last.Rect.Top <= in.EffectiveBounds.Top + 0.01F,
                    "Dynamic camera rect must NEVER exceed effective zone bounds on any frame");
            prevZoom = last.Zoom;
            prevCx = last.Rect.CenterX();
        }
        Require(std::fabs(last.Zoom - Tuning::kMaxDynamicZoom) < 0.02F,
                "Wide/tall zone must smoothly zoom out to kMaxDynamicZoom (~1.45x)");
        Require(std::fabs(last.Rect.CenterX() - 780.0F) < 3.0F,
                "Horizontal center must converge to P1/P2 midpoint (780.0)");
        Require(last.Rect.CenterY() >= 166.0F && last.Rect.CenterY() <= 182.0F,
                "Vertical center must smoothly track P1/P2 vertical midpoint + upward vertical-split bias");
        // Both players comfortably inside zoomed frame!
        Require(in.P1X > last.Rect.Left + 40.0F && in.P2X < last.Rect.Right - 40.0F &&
                    in.P1Y > last.Rect.Bottom + 20.0F && in.P2Y < last.Rect.Top - 20.0F,
                "Both P1 and P2 must remain framed inside zoomed-out viewport");

        // Reuniting smoothly eases zoom back down to 1.0x without overshooting.
        in.P2X = 632.0F;
        in.P2Y = 80.0F;
        in.NativeRect = {440.0F, 0.0F, 760.0F, 192.0F};
        for (int f = 0; f < 140; ++f) {
            last = cam.Step(in);
            Require(last.Zoom >= 1.0F - 0.001F && last.Zoom <= Tuning::kMaxDynamicZoom + 0.001F,
                    "Zooming back in must stay cleanly within [1.0, kMaxDynamicZoom]");
        }
        Require(std::fabs(last.Zoom - 1.0F) < 0.02F && std::fabs(last.Rect.CenterX() - 616.0F) < 3.0F,
                "Reuniting players must smoothly ease zoom back to 1.0x centered on midpoint");
    }

    // 3. Strict zone-clamped zoom-out: short/narrow zones & wall clamping NEVER expose OOB void!
    {
        // 3a. Single-screen-tall horizontal corridor (boundsH = 192 -> maxZoneZoom = 1.0x)
        Nsmb2DynamicCoopCamera camShort;
        auto in = makeBaseInput();
        in.ZoneBounds = {0.0F, 0.0F, 2400.0F, 192.0F};
        in.EffectiveBounds = {0.0F, 0.0F, 2400.0F, 192.0F};
        in.P1X = 500.0F;
        in.P2X = 860.0F; // wide separation, but zone height = 192!
        Nsmb2DynamicCameraOutput out{};
        for (int f = 0; f < 90; ++f) {
            out = camShort.Step(in);
            Require(out.Zoom <= 1.0001F &&
                        out.Rect.Bottom >= -0.01F && out.Rect.Top <= 192.01F &&
                        out.Rect.Left >= -0.01F && out.Rect.Right <= 2400.01F,
                    "192u-tall corridor must clamp zoom to 1.0x with zero OOB top/bottom void");
        }
        // Still tracks horizontal midpoint (clamped by leader guard at 1.0x)!
        Require(out.Rect.CenterX() > 540.0F,
                "Even at 1.0x zone-clamped height, dynamic camera still pans smoothly toward midpoint");

        // 3b. Medium-height zone (boundsH = 240 = 15 tiles -> maxZoneZoom = 1.25x exact!)
        //     With true 16:9 kWidescreenViewWidth = 341.333F, left wall clamp keeps
        //     visible 16:9 left edge (cx - 0.5*341.333*1.25) >= 100.0 (native Left >= 113.33).
        Nsmb2DynamicCoopCamera camMed;
        in = makeBaseInput();
        in.ZoneBounds = {100.0F, 40.0F, 2000.0F, 280.0F}; // H = 240 -> 240/192 = 1.25x
        in.EffectiveBounds = {100.0F, 40.0F, 2000.0F, 280.0F};
        in.NativeRect = {100.0F, 40.0F, 420.0F, 232.0F};
        in.P1X = 120.0F; // near left zone wall!
        in.P2X = 520.0F;
        for (int f = 0; f < 100; ++f) {
            out = camMed.Step(in);
            const float wideHalfW = 0.5F * Tuning::kWidescreenViewWidth * out.Zoom;
            Require(out.Zoom <= 1.2501F &&
                        (out.Rect.CenterX() - wideHalfW) >= 99.99F &&
                        (out.Rect.CenterX() + wideHalfW) <= 2000.01F &&
                        out.Rect.Bottom >= 39.99F && out.Rect.Top <= 280.01F,
                    "Medium 240u-tall zone near left wall must clamp 16:9 view strictly inside [100, 2000]");
        }
        const float expectedLeftCx = 100.0F + 0.5F * Tuning::kWidescreenViewWidth * 1.25F;
        Require(std::fabs(out.Zoom - 1.25F) < 0.02F &&
                    std::fabs(out.Rect.CenterX() - expectedLeftCx) < 1.0F,
                "Medium zone must reach exact 1.25x zoom clamped cleanly against 16:9 left zone wall");

        // 3c. Narrow shaft (boundsW = 384 -> 16:9 maxZoneZoom = 384 / 341.333 = 1.125x!)
        Nsmb2DynamicCoopCamera camNarrow;
        in = makeBaseInput();
        in.ZoneBounds = {0.0F, 0.0F, 384.0F, 1200.0F};
        in.EffectiveBounds = {0.0F, 0.0F, 384.0F, 1200.0F};
        in.NativeRect = {32.0F, 100.0F, 352.0F, 292.0F};
        in.P1X = 120.0F;
        in.P2X = 260.0F;
        in.P1Y = 150.0F;
        in.P2Y = 420.0F; // huge vertical split
        for (int f = 0; f < 100; ++f) {
            out = camNarrow.Step(in);
            const float wideHalfW = 0.5F * Tuning::kWidescreenViewWidth * out.Zoom;
            Require(out.Zoom <= 1.126F &&
                        (out.Rect.CenterX() - wideHalfW) >= -0.02F &&
                        (out.Rect.CenterX() + wideHalfW) <= 384.02F,
                    "Narrow 384u shaft must clamp 16:9 zoom to 1.125x with zero left/right black void");
        }
        Require(std::fabs(out.Zoom - 1.125F) < 0.02F,
                "Narrow vertical shaft must reach exact 1.125x 16:9 zone-clamped zoom");

        // 3d. Narrow secret room (boundsW = 320u < 341.333u, e.g. W1-Tower secret room):
        //     BOTH Solo and 2P Co-op must center horizontally at bounds.CenterX() (zero one-sided void!).
        for (const bool coopMode : {false, true}) {
            Nsmb2DynamicCoopCamera camSecret;
            in = makeBaseInput();
            in.CoopCourseActive = coopMode;
            in.CourseActive = true;
            in.ZoneBounds = {1000.0F, 0.0F, 1320.0F, 240.0F}; // W = 320u < 341.333u
            in.EffectiveBounds = {1000.0F, 0.0F, 1320.0F, 240.0F};
            in.NativeRect = {1012.0F, 0.0F, 1332.0F, 192.0F}; // Pinned right by 12u!
            in.P1X = 1260.0F;
            in.P2X = 1280.0F;
            in.P2Trackable = coopMode;
            for (int f = 0; f < 40; ++f) {
                out = camSecret.Step(in);
            }
            Require(out.ApplyWrite && std::fabs(out.Rect.CenterX() - 1160.0F) < 0.5F &&
                        std::fabs(out.Zoom - 1.0F) < 0.005F,
                    "Narrow room (<341.33u, W1-Tower secret room) must center horizontally in both Solo and 2P");
        }
    }

    // 4. Head-aware vertical deadzone, vertical-split upward framing, and midpoint look-ahead:
    {
        Nsmb2DynamicCoopCamera camJump;
        auto in = makeBaseInput();
        in.P1X = 600.0F;
        in.P2X = 640.0F;
        in.P1Y = 64.0F;
        in.P2Y = 64.0F;
        in.NativeRect = {440.0F, 0.0F, 760.0F, 192.0F}; // nativeCy = 96
        Nsmb2DynamicCameraOutput base{};
        for (int f = 0; f < 60; ++f) {
            base = camJump.Step(in);
        }
        const float restCy = base.Rect.CenterY();
        // P1 does a short hop (+30u -> midY rises +15u <= 20u deadzone and maxY+28=122 < top=192)
        in.P1Y = 94.0F;
        Nsmb2DynamicCameraOutput hop{};
        for (int f = 0; f < 10; ++f) {
            hop = camJump.Step(in);
        }
        Require(std::fabs(hop.Rect.CenterY() - restCy) < 1.5F,
                "Small player hop within head-aware vertical deadzone must keep camera Y steady");

        // High jump pushing head (P1Y + 28) near top of screen must break deadzone cleanly!
        in.P1Y = 180.0F;
        for (int f = 0; f < 30; ++f) {
            hop = camJump.Step(in);
        }
        Require(hop.Rect.Top >= in.P1Y + 20.0F && hop.Rect.CenterY() > restCy + 10.0F,
                "High jump pushing maxPlayerY+28 near top edge must raise camera smoothly");

        // Vertical split keeps lower player safely above bottom edge (>= bottom + 24u)!
        Nsmb2DynamicCoopCamera camVert;
        in = makeBaseInput();
        in.ZoneBounds = {0.0F, 0.0F, 2400.0F, 512.0F};
        in.EffectiveBounds = {0.0F, 0.0F, 2400.0F, 512.0F};
        in.NativeRect = {440.0F, 60.0F, 760.0F, 252.0F};
        in.P1X = 600.0F;
        in.P2X = 640.0F;
        in.P1Y = 90.0F;
        in.P2Y = 250.0F; // 160u vertical split!
        Nsmb2DynamicCameraOutput vOut{};
        for (int f = 0; f < 60; ++f) {
            vOut = camVert.Step(in);
        }
        Require(in.P1Y >= vOut.Rect.Bottom + 23.0F && in.P2Y <= vOut.Rect.Top - 16.0F,
                "Vertical split framing must keep lower player >= bottom + 24u and upper player inside view");

        // Running right smoothly adds positive horizontal look-ahead (clamped <= +24u).
        Nsmb2DynamicCoopCamera camRun;
        in = makeBaseInput();
        in.P1X = 500.0F;
        in.P2X = 540.0F;
        for (int f = 0; f < 30; ++f) {
            (void)camRun.Step(in);
        }
        Nsmb2DynamicCameraOutput runOut{};
        for (int f = 0; f < 60; ++f) {
            in.P1X += 3.0F;
            in.P2X += 3.0F;
            in.NativeRect = {in.P1X - 160.0F, 0.0F, in.P1X + 160.0F, 192.0F};
            runOut = camRun.Step(in);
        }
        const float midX = 0.5F * (in.P1X + in.P2X);
        Require(runOut.Rect.CenterX() > midX + 2.0F && runOut.Rect.CenterX() <= midX + 30.0F,
                "Sustained horizontal run must add gentle damped midpoint-velocity look-ahead");
    }

    // 4b. NSMBUD-style automatic course camera: R-Stick deflection produces ZERO
    //     manual camera pan in both Solo and 2P Co-op (while preserving 2P dynamic
    //     framing AND 16:9 narrow-room horizontal centering!).
    {
        Nsmb2DynamicCoopCamera camSoloNoPeek;
        auto in = makeBaseInput();
        in.CoopCourseActive = false;
        in.CourseActive = true;
        in.P2Trackable = false;
        in.NativeRect = {600.0F, 64.0F, 920.0F, 256.0F}; // center (760, 160)
        in.P1X = 760.0F;
        in.P1Y = 140.0F;
        in.PeekStickX = 1.0F;
        in.PeekStickY = 1.0F;
        Nsmb2DynamicCameraOutput soloOut{};
        for (int f = 0; f < 40; ++f) {
            soloOut = camSoloNoPeek.Step(in);
        }
        Require(!soloOut.ApplyWrite && std::fabs(soloOut.Rect.CenterX() - 760.0F) < 0.01F &&
                    std::fabs(soloOut.Zoom - 1.0F) < 0.001F,
                "Solo R-Stick deflection must produce ZERO manual course camera pan (NSMBUD-style)");

        // 16:9 narrow room horizontal centering MUST still stay intact in Solo!
        in.EffectiveBounds = {0.0F, 0.0F, 320.0F, 240.0F};
        in.NativeRect = {20.0F, 0.0F, 340.0F, 192.0F}; // off-center 180 vs room center 160
        const auto narrowOut = camSoloNoPeek.Step(in);
        Require(narrowOut.ApplyWrite && std::fabs(narrowOut.Rect.CenterX() - 160.0F) < 0.01F,
                "16:9 narrow-room centering must stay active even with R-Stick pan removed");

        // 2P Co-op dynamic camera frames both players smoothly with ZERO R-Stick pan!
        Nsmb2DynamicCoopCamera camCoopNoPeek;
        in = makeBaseInput();
        in.P1X = 760.0F;
        in.P2X = 780.0F;
        in.NativeRect = {600.0F, 64.0F, 920.0F, 256.0F};
        in.PeekStickX = 1.0F;
        in.PeekStickY = 0.8F;
        Nsmb2DynamicCameraOutput coopOut{};
        for (int f = 0; f < 50; ++f) {
            coopOut = camCoopNoPeek.Step(in);
        }
        Require(coopOut.Active && std::fabs(coopOut.Rect.CenterX() - 770.0F) < 4.0F,
                "2P Co-op R-Stick deflection must NOT manually pan away from player midpoint");
    }

    // 5. Leader-safe edge guard when separation exceeds max zoomed view (graceful bubble rescue!).
    {
        Nsmb2DynamicCoopCamera camGuard;
        auto in = makeBaseInput();
        in.P1X = 600.0F;
        in.P2X = 1200.0F; // dx = 600u > max zoomed width 464u!
        in.P1IsLeader = true;
        in.P2IsLeader = false;
        Nsmb2DynamicCameraOutput out{};
        for (int f = 0; f < 120; ++f) {
            out = camGuard.Step(in);
        }
        Require(in.P1X >= out.Rect.Left + Tuning::kLeaderHorizEdgeGuard - 3.0F &&
                    in.P1X <= out.Rect.Right - Tuning::kLeaderHorizEdgeGuard + 3.0F,
                "Camera leader (P1) must stay safely inside viewport when players exceed max zoom");
        Require(in.P2X > out.Rect.Right + 24.0F,
                "Trailing player (P2) past max zoom must cleanly cross NSMB2's +24u off-screen bubble tether");
    }

    // 6. All automatic suspension / yield conditions + Pause hold + Zone change instant reset!
    {
        const auto verifySmoothYield = [&](const char* label, auto mutateInput, Suspend expectedReason) {
            Nsmb2DynamicCoopCamera cam;
            auto in = makeBaseInput();
            in.P1X = 600.0F;
            in.P2X = 960.0F;
            for (int f = 0; f < 80; ++f) {
                (void)cam.Step(in);
            }
            Require(cam.CurrentZoom() > 1.35F && cam.CurrentBlend() > 0.99F, label);

            mutateInput(in);
            Nsmb2DynamicCameraOutput firstYield = cam.Step(in);
            Require(firstYield.SuspendReason == expectedReason, label);
            if (expectedReason != Suspend::ScreenWipe && expectedReason != Suspend::NotInCoopCourse &&
                expectedReason != Suspend::CameraInactive) {
                // Smooth yield: must NOT snap immediately to 0 in 1 frame!
                Require(firstYield.Active && firstYield.BlendWeight > 0.5F, label);
            }
            Nsmb2DynamicCameraOutput settled = firstYield;
            for (int f = 0; f < 40; ++f) {
                settled = cam.Step(in);
            }
            Require(!settled.Active && !settled.ApplyWrite &&
                        std::fabs(settled.Zoom - in.NativeZoom) < 0.001F,
                    label);
        };

        verifySmoothYield("Classic setting yields cleanly to native camera",
                          [](Nsmb2DynamicCameraInput& in) { in.DynamicSettingEnabled = false; },
                          Suspend::DisabledOrClassic);
        verifySmoothYield("Solo play yields cleanly to native camera",
                          [](Nsmb2DynamicCameraInput& in) { in.CoopCourseActive = false; },
                          Suspend::NotInCoopCourse);
        verifySmoothYield("Autoscroller yields cleanly to native camera",
                          [](Nsmb2DynamicCameraInput& in) { in.AutoScrollActive = true; },
                          Suspend::AutoScroller);
        verifySmoothYield("Boss/fixed room yields cleanly to native camera",
                          [](Nsmb2DynamicCameraInput& in) { in.BossOrFixedRoom = true; },
                          Suspend::BossOrFixedRoom);
        verifySmoothYield("Flagpole/Goal sequence yields cleanly to native camera",
                          [](Nsmb2DynamicCameraInput& in) { in.GoalOrSpecialZoom = true; },
                          Suspend::GoalOrSpecialZoom);
        verifySmoothYield("Zone transition yields cleanly to native camera",
                          [](Nsmb2DynamicCameraInput& in) { in.ZoneTransitioning = true; },
                          Suspend::GoalOrSpecialZoom);
        verifySmoothYield("CameraOverride/wave yields cleanly to native camera",
                          [](Nsmb2DynamicCameraInput& in) { in.CameraOverrideActive = true; },
                          Suspend::CameraOverride);
        verifySmoothYield("EventMgr cutscene/pipe/door/cannon yields cleanly to native camera",
                          [](Nsmb2DynamicCameraInput& in) { in.EventMgrActive = true; },
                          Suspend::EventOrCutscene);
        verifySmoothYield("Screen wipe fade yields immediately to native camera",
                          [](Nsmb2DynamicCameraInput& in) { in.ScreenWipeActive = true; },
                          Suspend::ScreenWipe);
        verifySmoothYield("Bubbled/single active player yields smoothly to native camera",
                          [](Nsmb2DynamicCameraInput& in) { in.P2Trackable = false; },
                          Suspend::SingleOrNoPlayer);

        // Pause menu holds exact dynamic framing steady without drifting!
        Nsmb2DynamicCoopCamera camPause;
        auto in = makeBaseInput();
        in.P1X = 600.0F;
        in.P2X = 940.0F;
        Nsmb2DynamicCameraOutput beforePause{};
        for (int f = 0; f < 80; ++f) {
            beforePause = camPause.Step(in);
        }
        in.Paused = true;
        Nsmb2DynamicCameraOutput duringPause = camPause.Step(in);
        Require(duringPause.SuspendReason == Suspend::Paused &&
                    duringPause.Active && duringPause.ApplyWrite &&
                    std::fabs(duringPause.Zoom - beforePause.Zoom) < 0.0001F &&
                    std::fabs(duringPause.Rect.CenterX() - beforePause.Rect.CenterX()) < 0.0001F,
                "Course Pause must hold current dynamic framing steady without snapping or drifting");

        // Zone change immediately resets smoother (zero pan from old zone to new zone!).
        in.Paused = false;
        in.ZoneBounds = {3000.0F, 0.0F, 5000.0F, 384.0F};
        in.EffectiveBounds = {3000.0F, 0.0F, 5000.0F, 384.0F};
        in.NativeRect = {3000.0F, 0.0F, 3320.0F, 192.0F};
        in.P1X = 3100.0F;
        in.P2X = 3120.0F;
        const auto afterZone = camPause.Step(in);
        Require(afterZone.Rect.Left >= 2999.99F && afterZone.Rect.Right <= 5000.01F &&
                    std::fabs(afterZone.Zoom - 1.0F) < 0.01F,
                "Zone change must reset dynamic camera immediately to new zone native rect");

        // 6b. Wave 12B W1-5 underwater U-pit EffectiveBounds jump:
        //     When ScrollLimitMgr shifts EffectiveBounds.Bottom/Top by ~100u inside the
        //     SAME ZoneBounds, camera MUST glide smoothly (never half-screen 1-frame snap,
        //     never reset mBlend=0, always staying strictly inside ZoneBounds!).
        {
            Nsmb2DynamicCoopCamera camPit;
            auto pitIn = makeBaseInput();
            pitIn.ZoneBounds = {0.0F, 0.0F, 2400.0F, 480.0F};
            pitIn.EffectiveBounds = {0.0F, 120.0F, 2400.0F, 340.0F};
            pitIn.NativeRect = {500.0F, 120.0F, 820.0F, 312.0F};
            pitIn.P1X = 620.0F;
            pitIn.P1Y = 200.0F;
            pitIn.P2X = 760.0F;
            pitIn.P2Y = 220.0F;
            Nsmb2DynamicCameraOutput prev{};
            for (int f = 0; f < 45; ++f) {
                prev = camPit.Step(pitIn);
            }
            // Mario drops into U-pit -> ScrollLimitMgr jumps EffectiveBounds down by 110u in 1 frame!
            pitIn.EffectiveBounds = {0.0F, 10.0F, 2400.0F, 260.0F};
            pitIn.NativeRect = {500.0F, 10.0F, 820.0F, 202.0F};
            pitIn.P1Y = 60.0F;
            pitIn.P2Y = 190.0F;
            float maxDy = 0.0F;
            Nsmb2DynamicCameraOutput cur = prev;
            for (int f = 0; f < 60; ++f) {
                cur = camPit.Step(pitIn);
                const float dy = std::fabs(cur.Rect.CenterY() - prev.Rect.CenterY());
                if (dy > maxDy) {
                    maxDy = dy;
                }
                Require(cur.Rect.Bottom >= pitIn.ZoneBounds.Bottom - 0.05F &&
                            cur.Rect.Top <= pitIn.ZoneBounds.Top + 0.05F,
                        "Smoothed EffectiveBounds camera must never expose void outside ZoneBounds");
                prev = cur;
            }
            Require(maxDy <= Tuning::kMaxPanStepY + 0.25F,
                    "W1-5 ScrollLimitMgr EffectiveBounds 110u jump must glide smoothly without half-screen vertical snap");
            Require(cur.Rect.Bottom < 80.0F,
                    "After gliding, smoothed bounds must settle cleanly into the lower U-pit");
        }

        // 6c. Wave 12B continuous leader handoff (P1IsLeader <-> P2IsLeader flip):
        //     Flipping camera leader while players are widely separated must glide smoothly
        //     without a discontinuous horizontal snap!
        {
            Nsmb2DynamicCoopCamera camLead;
            auto leadIn = makeBaseInput();
            leadIn.ZoneBounds = {0.0F, 0.0F, 3000.0F, 384.0F};
            leadIn.EffectiveBounds = leadIn.ZoneBounds;
            leadIn.NativeRect = {600.0F, 0.0F, 920.0F, 192.0F};
            leadIn.P1X = 680.0F;
            leadIn.P1Y = 64.0F;
            leadIn.P2X = 1180.0F;
            leadIn.P2Y = 64.0F;
            leadIn.P1IsLeader = true;
            leadIn.P2IsLeader = false;
            Nsmb2DynamicCameraOutput prev{};
            for (int f = 0; f < 50; ++f) {
                prev = camLead.Step(leadIn);
            }
            // Flip leader from P1 to P2 instantaneously!
            leadIn.P1IsLeader = false;
            leadIn.P2IsLeader = true;
            leadIn.NativeRect = {1020.0F, 0.0F, 1340.0F, 192.0F};
            float maxDx = 0.0F;
            for (int f = 0; f < 40; ++f) {
                const auto cur = camLead.Step(leadIn);
                const float dx = std::fabs(cur.Rect.CenterX() - prev.Rect.CenterX());
                if (dx > maxDx) {
                    maxDx = dx;
                }
                prev = cur;
            }
            Require(maxDx <= Tuning::kMaxPanStepX + 0.25F,
                    "Leader handoff P1 <-> P2 must glide continuously without horizontal snap");
        }
    }

    // 7. End-to-end guest-memory hook pipeline across ALL 10 worldwide ROM tables:
    //    RootTask::calc restore -> StageCamera::execute native -> PlayerObject::execute
    //    dynamic write -> P2 PlayerObject::execute 1-branch no-op -> CourseScene::execute
    //    no-op -> next frame RootTask::calc compare-before-write native restore!
    for (const auto& build : kNsmb2CoopBuilds) {
        const auto& a = build.Addresses;
        FakeGuestMemory mem;
        mem.WritableDataStart = build.Segments.DataAddress;
        PopulateCoopBuildSignatures(mem, build);

        constexpr uint32_t kNetMgr       = 0x14001000U;
        constexpr uint32_t kErrMgr       = 0x14001200U;
        constexpr uint32_t kFlagMgr      = 0x14001400U;
        constexpr uint32_t kNetData      = 0x14001600U;
        constexpr uint32_t kWipeTop      = 0x14001800U;
        constexpr uint32_t kWipeBot      = 0x14001900U;
        constexpr uint32_t kFaderIdle    = 0x14001A00U;
        constexpr uint32_t kPlayerMgr    = 0x14002000U;
        constexpr uint32_t kAreaTask     = 0x14003000U;
        constexpr uint32_t kEventMgr     = 0x14003200U;
        constexpr uint32_t kStageCam     = 0x14004000U;
        constexpr uint32_t kZoneSettings    = 0x14004800U;
        constexpr uint32_t kGoalCtrl        = 0x14004900U;
        constexpr uint32_t kAutoScroll      = 0x14004A00U;
        constexpr uint32_t kScrollLimitMgr  = 0x14004B00U;
        constexpr uint32_t kP1              = 0x14010000U;
        constexpr uint32_t kP2              = 0x14020000U;

        mem.MapRange(kNetMgr, 0x80U, 0U);
        mem.MapRange(kErrMgr, 0x80U, 0U);
        mem.MapRange(kFlagMgr, 0x40U, 0U);
        mem.MapRange(kNetData, 0x200U, 0U);
        mem.MapRange(kWipeTop, 0x20U, 0U);
        mem.MapRange(kWipeBot, 0x20U, 0U);
        mem.MapRange(kFaderIdle, 0x10U, 0U);
        mem.MapRange(kPlayerMgr, 0x80U, 0U);
        mem.MapRange(kAreaTask, 0x80U, 0U);
        mem.MapRange(kEventMgr, 0x40U, 0U);
        mem.MapRange(kStageCam, 0x140U, 0U);
        mem.MapRange(kZoneSettings, 0x40U, 0U);
        mem.MapRange(kGoalCtrl, 0x20U, 0U);
        mem.MapRange(kAutoScroll, 0x30U, 0U);
        mem.MapRange(kScrollLimitMgr, 0x40U, 0U);
        mem.MapRange(kP1, 0x4800U, 0U);
        mem.MapRange(kP2, 0x4800U, 0U);
        mem.MapRange(a.SceneMgrStateAddr, 0x20U, 0U);
        mem.MapRange(a.CameraSharedFlagAddr, 4U, 0U);

        mem.PutU32(a.NetGameMgrPtr, kNetMgr);
        mem.PutU32(a.NetGameErrMgrPtr, kErrMgr);
        mem.PutU32(a.NetGameFlagMgrPtr, kFlagMgr);
        mem.PutU32(a.NetGameDataPtr, kNetData);
        mem.PutU32(a.WipeMgrTopPtr, kWipeTop);
        mem.PutU32(a.WipeMgrBottomPtr, kWipeBot);
        mem.PutU32(a.PlayerMgrPtr, kPlayerMgr);
        mem.PutU32(a.AreaTaskPtr, kAreaTask);
        mem.PutU32(a.EventMgrPtr, kEventMgr);
        mem.PutU32(a.StageCameraPtr, kStageCam);

        mem.PutU32(kNetMgr + Off::kNetMgrState, kNetStateCoopActive);
        mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::Course));
        mem.PutU32(kWipeTop + Off::kWipeMgrFader0Ptr, kFaderIdle);
        mem.PutU32(kWipeBot + Off::kWipeMgrFader0Ptr, kFaderIdle);
        mem.PutU8(kFaderIdle + Off::kWipeFaderState, Off::kWipeFaderIdle);

        mem.PutU32(kPlayerMgr + Off::kPlayerMgrPlayers + 0U, kP1);
        mem.PutU32(kPlayerMgr + Off::kPlayerMgrPlayers + 4U, kP2);
        mem.PutU16(kPlayerMgr + Off::kPlayerMgrActiveMask, 0x0003U);
        mem.PutU32(kPlayerMgr + Off::kPlayerMgrBubbleMask, 0U);

        const auto putF = [&](uint32_t addr, float v) {
            mem.PutU32(addr, std::bit_cast<uint32_t>(v));
        };
        const auto getF = [&](uint32_t addr) {
            return std::bit_cast<float>(mem.GetU32(addr));
        };

        putF(kP1 + Off::kPlayerPosXOff, 600.0F);
        putF(kP1 + Off::kPlayerPosYOff, 64.0F);
        mem.PutU8(kP1 + Off::kPlayerIsCamLeaderOff, 1U);
        putF(kP2 + Off::kPlayerPosXOff, 960.0F);
        putF(kP2 + Off::kPlayerPosYOff, 140.0F);
        mem.PutU8(kP2 + Off::kPlayerIsCamLeaderOff, 0U);

        // Configure StageCamera + sub-controllers (mirroring real NSMB2 RAM:
        // ScrollLimitMgr at +0xB8 holds immutable full zone height 384u, while
        // StageCamera +0x1C holds UpperBoundCtrl's 192u ground-ceiling lock!)
        mem.PutU8(kStageCam + Off::kStageCamActive, 1U);
        mem.PutU32(kStageCam + Off::kStageCamScrollLimitMgrPtr, kScrollLimitMgr);
        mem.PutU32(kStageCam + Off::kStageCamZoneSettingsPtr, kZoneSettings);
        mem.PutU32(kStageCam + Off::kStageCamAutoScrollPtr, kAutoScroll);
        putF(kScrollLimitMgr + Off::kScrollLimitMgrBaseBounds + 0x00U, 0.0F);
        putF(kScrollLimitMgr + Off::kScrollLimitMgrBaseBounds + 0x04U, 0.0F);
        putF(kScrollLimitMgr + Off::kScrollLimitMgrBaseBounds + 0x08U, 2400.0F);
        putF(kScrollLimitMgr + Off::kScrollLimitMgrBaseBounds + 0x0CU, 384.0F);
        putF(kAreaTask + Off::kAreaTaskZoneBounds + 0x00U, 0.0F);
        putF(kAreaTask + Off::kAreaTaskZoneBounds + 0x04U, 0.0F);
        putF(kAreaTask + Off::kAreaTaskZoneBounds + 0x08U, 2400.0F);
        putF(kAreaTask + Off::kAreaTaskZoneBounds + 0x0CU, 384.0F);
        putF(kZoneSettings + Off::kZoneSettingsMaxZoom, 1.0F);
        mem.PutU32(kZoneSettings + Off::kZoneSettingsGoalCtrlPtr, kGoalCtrl);
        // CameraOverride inactive sentinels
        putF(kStageCam + Off::kStageCamOverrideOff + Off::kCamOverrideZoomOff, 0.0F);
        mem.PutU32(kStageCam + Off::kStageCamOverrideOff + Off::kCamOverridePosXOff,
                   Off::kCameraOverridePosSentinel);
        mem.PutU32(kStageCam + Off::kStageCamOverrideOff + Off::kCamOverridePosYOff,
                   Off::kCameraOverridePosSentinel);
        mem.PutU8(kStageCam + Off::kStageCamOverrideOff + Off::kCamOverrideWaveFlagOff, 0U);

        auto writeNativeStageCam = [&]() {
            putF(kStageCam + Off::kStageCamZoom, 1.0F);
            // UpperBoundCtrl ground-ceiling lock at +0x1C is ONLY 192u tall!
            putF(kStageCam + Off::kStageCamZoneBounds + 0x00U, 0.0F);
            putF(kStageCam + Off::kStageCamZoneBounds + 0x04U, 0.0F);
            putF(kStageCam + Off::kStageCamZoneBounds + 0x08U, 2400.0F);
            putF(kStageCam + Off::kStageCamZoneBounds + 0x0CU, 192.0F);
            putF(kStageCam + Off::kStageCamEffectiveBounds + 0x00U, 0.0F);
            putF(kStageCam + Off::kStageCamEffectiveBounds + 0x04U, 0.0F);
            putF(kStageCam + Off::kStageCamEffectiveBounds + 0x08U, 2400.0F);
            putF(kStageCam + Off::kStageCamEffectiveBounds + 0x0CU, 384.0F);
            putF(kStageCam + Off::kStageCamRect + 0x00U, 440.0F);
            putF(kStageCam + Off::kStageCamRect + 0x04U, 0.0F);
            putF(kStageCam + Off::kStageCamRect + 0x08U, 760.0F);
            putF(kStageCam + Off::kStageCamRect + 0x0CU, 192.0F);
            putF(kStageCam + Off::kStageCamScreenRect + 0x00U, 440.0F);
            putF(kStageCam + Off::kStageCamScreenRect + 0x04U, -192.0F);
            putF(kStageCam + Off::kStageCamScreenRect + 0x08U, 760.0F);
            putF(kStageCam + Off::kStageCamScreenRect + 0x0CU, 0.0F);
            putF(kStageCam + Off::kStageCamInnerRect + 0x00U, 440.0F);
            putF(kStageCam + Off::kStageCamInnerRect + 0x04U, 0.0F);
            putF(kStageCam + Off::kStageCamInnerRect + 0x08U, 760.0F);
            putF(kStageCam + Off::kStageCamInnerRect + 0x0CU, 192.0F);
        };

        Nsmb2CoopHooks coop;
        StarboardCtr::CoopPortInput mockP2{};
        mockP2.Joined = true;
        mockP2.Connected = true;
        coop.SetEnabled(true);
        coop.SetDynamicCameraEnabled(true);
        coop.SetPort1Source([](void* ctx) noexcept {
            return *static_cast<StarboardCtr::CoopPortInput*>(ctx);
        }, &mockP2);
        coop.SetTwoControllersLinkedSource([](void*) noexcept { return true; }, nullptr);
        Require(coop.Update(mem) && coop.GetStats().CourseSceneExecPatched &&
                    coop.GetStats().PlayerObjExecPatched,
                "Dynamic camera hooks must patch cleanly on every worldwide ROM");

        uint32_t regs[16]{};
        StarboardCtr::TitleCheatGuestState st{regs};
        uint32_t nextPc = 0U;

        for (int f = 0; f < 60; ++f) {
            // Frame start: Hook 1 restores native StageCamera before StageCamera::execute()!
            Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc) &&
                        nextPc == a.RootTaskCalcOrigPc,
                    "RootTask hook must succeed on every dynamic camera frame");
            if (f > 0) {
                Require(std::fabs(getF(kStageCam + Off::kStageCamZoom) - 1.0F) < 0.0001F &&
                            std::fabs(getF(kStageCam + Off::kStageCamRect + 0x00U) - 440.0F) < 0.0001F &&
                            std::fabs(getF(kStageCam + Off::kStageCamScreenRect + 0x00U) - 440.0F) < 0.0001F &&
                            std::fabs(getF(kStageCam + Off::kStageCamInnerRect + 0x00U) - 440.0F) < 0.0001F &&
                            std::fabs(getF(kStageCam + Off::kStageCamInnerRect + 0x08U) - 760.0F) < 0.0001F,
                        "RootTask pre-hook must restore native StageCamera (including mInnerRect) before StageCamera::execute()");
            }
            // Simulate StageCamera::execute() writing native frame output
            writeNativeStageCam();

            // P1 PlayerObject::execute runs dynamic camera ONCE for this frame!
            const uint64_t framesBefore = coop.GetStats().DynamicCameraFrames;
            Require(coop.ExecuteHook(kCoopCamPlayerExecPc, st, mem, &nextPc) &&
                        nextPc == a.PlayerObjExecOrigPc,
                    "PlayerObject::execute hook must apply dynamic camera and branch to OrigPc");
            Require(coop.GetStats().DynamicCameraFrames == framesBefore + 1U,
                    "First PlayerObject::execute must write dynamic StageCamera once");

            // P2 PlayerObject::execute + CourseScene::execute must be 1-branch no-ops this frame!
            Require(coop.ExecuteHook(kCoopCamPlayerExecPc, st, mem, &nextPc) &&
                        nextPc == a.PlayerObjExecOrigPc &&
                        coop.GetStats().DynamicCameraFrames == framesBefore + 1U,
                    "Second PlayerObject::execute must not double-step dynamic camera");
            Require(coop.ExecuteHook(kCoopCamCourseExecPc, st, mem, &nextPc) &&
                        nextPc == a.CourseSceneExecOrigPc &&
                        coop.GetStats().DynamicCameraFrames == framesBefore + 1U,
                    "CourseScene::execute must branch to OrigPc without double-stepping");
        }

        // After 60 frames with P1=600, P2=960, StageCamera must be zoomed out & centered near 780,
        // with mScreenRect {L, -T, R, -B} and derived edges (+0x6C..+0x88) 100% consistent!
        const float dynZoom = getF(kStageCam + Off::kStageCamZoom);
        const float dynL = getF(kStageCam + Off::kStageCamRect + 0x00U);
        const float dynB = getF(kStageCam + Off::kStageCamRect + 0x04U);
        const float dynR = getF(kStageCam + Off::kStageCamRect + 0x08U);
        const float dynT = getF(kStageCam + Off::kStageCamRect + 0x0CU);
        Require(dynZoom > 1.35F && dynZoom <= Tuning::kMaxDynamicZoom + 0.001F &&
                    std::fabs(0.5F * (dynL + dynR) - 780.0F) < 6.0F &&
                    std::fabs(getF(kStageCam + Off::kStageCamDerivedLeft) - dynL) < 0.001F &&
                    std::fabs(getF(kStageCam + Off::kStageCamDerivedRight) - dynR) < 0.001F &&
                    std::fabs(getF(kStageCam + Off::kStageCamDerivedTop) - dynT) < 0.001F &&
                    std::fabs(getF(kStageCam + Off::kStageCamDerivedBottom) - dynB) < 0.001F &&
                    std::fabs(getF(kStageCam + Off::kStageCamScreenRect + 0x00U) - dynL) < 0.001F &&
                    std::fabs(getF(kStageCam + Off::kStageCamScreenRect + 0x04U) - (-dynT)) < 0.001F &&
                    std::fabs(getF(kStageCam + Off::kStageCamScreenRect + 0x08U) - dynR) < 0.001F &&
                    std::fabs(getF(kStageCam + Off::kStageCamScreenRect + 0x0CU) - (-dynB)) < 0.001F &&
                    std::fabs(getF(kStageCam + Off::kStageCamInnerRect + 0x00U) - dynL) < 0.001F &&
                    std::fabs(getF(kStageCam + Off::kStageCamInnerRect + 0x04U) - dynB) < 0.001F &&
                    std::fabs(getF(kStageCam + Off::kStageCamInnerRect + 0x08U) - dynR) < 0.001F &&
                    std::fabs(getF(kStageCam + Off::kStageCamInnerRect + 0x0CU) - dynT) < 0.001F &&
                    std::fabs(getF(kStageCam + Off::kStageCamDistantViewX) - 0.5F * (dynL + dynR)) < 0.001F &&
                    std::fabs(getF(kStageCam + Off::kStageCamDistantViewY) -
                              (dynB + 0.5F * Tuning::kBaseViewHeight)) < 0.001F,
                "Guest StageCamera derived edges, mScreenRect, mInnerRect (full zoomed rect!), & DistantView pos must match dynamic zoomed rect on all 10 builds");

        // Verify FormatPerfMetrics includes cam_dyn=1, cam_zoom=, and cam_peak=
        char perfBuf[256]{};
        const size_t perfLen = coop.FormatPerfMetrics(perfBuf, sizeof(perfBuf));
        Require(perfLen > 0U && std::strstr(perfBuf, "cam_dyn=1 cam_zoom=1.") != nullptr &&
                    std::strstr(perfBuf, "cam_peak=1.") != nullptr,
                "FormatPerfMetrics must report active dynamic camera telemetry");

        // Verify Classic toggle + Autoscroller suspension via live guest memory!
        mem.PutU8(kAutoScroll + Off::kAutoScrollHasFlag, 1U);
        mem.PutU8(kAutoScroll + Off::kAutoScrollActiveFlag, 1U);
        for (int f = 0; f < 30; ++f) {
            (void)coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc);
            writeNativeStageCam();
            (void)coop.ExecuteHook(kCoopCamPlayerExecPc, st, mem, &nextPc);
        }
        Require(!coop.GetStats().DynamicCameraActive &&
                    coop.GetStats().LastCameraSuspendReason == Suspend::AutoScroller &&
                    std::fabs(getF(kStageCam + Off::kStageCamZoom) - 1.0F) < 0.001F,
                "Guest AutoScrollCtrl +0x0E must yield camera cleanly back to native 1.0x");
    }

    // 7b. Exact World 1-1 regression test: StageCamera +0x1C is locked to 192u by
    // UpperBoundCtrl ({16, -496, 4640, -304}), while ScrollLimitMgr (+0xB8) and
    // AreaTask (+0x14) hold the real 352u zone ({16, -496, 4640, -144}). With Mario
    // on the blue block (409.97, -448) and Luigi at the left edge (16, -480), dynamic
    // camera MUST zoom out to ~1.45x keeping BOTH players visible instead of locking 1.0x!
    {
        const auto& a = kNsmb2CoopBuilds[0].Addresses;
        FakeGuestMemory mem;
        constexpr uint32_t kStageCam       = 0x14004400U;
        constexpr uint32_t kAreaTask       = 0x14004200U;
        constexpr uint32_t kEventMgr       = 0x14004300U;
        constexpr uint32_t kPlayerMgr      = 0x14004100U;
        constexpr uint32_t kWipeTop        = 0x14003000U;
        constexpr uint32_t kWipeBot        = 0x14003020U;
        constexpr uint32_t kFaderIdle      = 0x14003100U;
        constexpr uint32_t kZoneSettings   = 0x14004800U;
        constexpr uint32_t kGoalCtrl       = 0x14004900U;
        constexpr uint32_t kAutoScroll     = 0x14004A00U;
        constexpr uint32_t kScrollLimitMgr = 0x14004B00U;
        constexpr uint32_t kP1             = 0x14010000U;
        constexpr uint32_t kP2             = 0x14020000U;
        mem.MapRange(a.StageCameraPtr, 4U, 0U);
        mem.MapRange(a.AreaTaskPtr, 4U, 0U);
        mem.MapRange(a.EventMgrPtr, 4U, 0U);
        mem.MapRange(a.PlayerMgrPtr, 4U, 0U);
        mem.MapRange(a.WipeMgrTopPtr, 4U, 0U);
        mem.MapRange(a.WipeMgrBottomPtr, 4U, 0U);
        mem.MapRange(a.CameraSharedFlagAddr, 4U, 0U);
        mem.MapRange(kStageCam, 0x140U, 0U);
        mem.MapRange(kAreaTask, 0x80U, 0U);
        mem.MapRange(kEventMgr, 0x40U, 0U);
        mem.MapRange(kPlayerMgr, 0x80U, 0U);
        mem.MapRange(kWipeTop, 0x20U, 0U);
        mem.MapRange(kWipeBot, 0x20U, 0U);
        mem.MapRange(kFaderIdle, 0x10U, 0U);
        mem.MapRange(kZoneSettings, 0x40U, 0U);
        mem.MapRange(kGoalCtrl, 0x20U, 0U);
        mem.MapRange(kAutoScroll, 0x30U, 0U);
        mem.MapRange(kScrollLimitMgr, 0x40U, 0U);
        mem.MapRange(kP1, 0x4800U, 0U);
        mem.MapRange(kP2, 0x4800U, 0U);
        mem.PutU32(a.StageCameraPtr, kStageCam);
        mem.PutU32(a.AreaTaskPtr, kAreaTask);
        mem.PutU32(a.EventMgrPtr, kEventMgr);
        mem.PutU32(a.PlayerMgrPtr, kPlayerMgr);
        mem.PutU32(a.WipeMgrTopPtr, kWipeTop);
        mem.PutU32(a.WipeMgrBottomPtr, kWipeBot);
        mem.PutU32(kWipeTop + Off::kWipeMgrFader0Ptr, kFaderIdle);
        mem.PutU32(kWipeBot + Off::kWipeMgrFader0Ptr, kFaderIdle);
        mem.PutU8(kFaderIdle + Off::kWipeFaderState, Off::kWipeFaderIdle);
        mem.PutU32(kPlayerMgr + Off::kPlayerMgrPlayers + 0U, kP1);
        mem.PutU32(kPlayerMgr + Off::kPlayerMgrPlayers + 4U, kP2);
        mem.PutU16(kPlayerMgr + Off::kPlayerMgrActiveMask, 0x0003U);
        const auto putF = [&](uint32_t addr, float v) {
            mem.PutU32(addr, std::bit_cast<uint32_t>(v));
        };
        putF(kP1 + Off::kPlayerPosXOff, 409.97F);
        putF(kP1 + Off::kPlayerPosYOff, -448.0F);
        mem.PutU8(kP1 + Off::kPlayerIsCamLeaderOff, 1U);
        putF(kP2 + Off::kPlayerPosXOff, 16.0F);
        putF(kP2 + Off::kPlayerPosYOff, -480.0F);
        mem.PutU8(kP2 + Off::kPlayerIsCamLeaderOff, 0U);
        mem.PutU8(kStageCam + Off::kStageCamActive, 1U);
        mem.PutU32(kStageCam + Off::kStageCamScrollLimitMgrPtr, kScrollLimitMgr);
        mem.PutU32(kStageCam + Off::kStageCamZoneSettingsPtr, kZoneSettings);
        mem.PutU32(kStageCam + Off::kStageCamAutoScrollPtr, kAutoScroll);
        putF(kZoneSettings + Off::kZoneSettingsMaxZoom, 1.0F);
        mem.PutU32(kZoneSettings + Off::kZoneSettingsGoalCtrlPtr, kGoalCtrl);
        putF(kStageCam + Off::kStageCamOverrideOff + Off::kCamOverrideZoomOff, 0.0F);
        mem.PutU32(kStageCam + Off::kStageCamOverrideOff + Off::kCamOverridePosXOff,
                   Off::kCameraOverridePosSentinel);
        mem.PutU32(kStageCam + Off::kStageCamOverrideOff + Off::kCamOverridePosYOff,
                   Off::kCameraOverridePosSentinel);
        putF(kStageCam + Off::kStageCamZoom, 1.0F);
        putF(kScrollLimitMgr + Off::kScrollLimitMgrBaseBounds + 0x00U, 16.0F);
        putF(kScrollLimitMgr + Off::kScrollLimitMgrBaseBounds + 0x04U, -496.0F);
        putF(kScrollLimitMgr + Off::kScrollLimitMgrBaseBounds + 0x08U, 4640.0F);
        putF(kScrollLimitMgr + Off::kScrollLimitMgrBaseBounds + 0x0CU, -144.0F);
        putF(kStageCam + Off::kStageCamZoneBounds + 0x00U, 16.0F);
        putF(kStageCam + Off::kStageCamZoneBounds + 0x04U, -496.0F);
        putF(kStageCam + Off::kStageCamZoneBounds + 0x08U, 4640.0F);
        putF(kStageCam + Off::kStageCamZoneBounds + 0x0CU, -304.0F); // 192u UpperBoundCtrl!
        putF(kStageCam + Off::kStageCamEffectiveBounds + 0x00U, 16.0F);
        putF(kStageCam + Off::kStageCamEffectiveBounds + 0x04U, -496.0F);
        putF(kStageCam + Off::kStageCamEffectiveBounds + 0x08U, 4640.0F);
        putF(kStageCam + Off::kStageCamEffectiveBounds + 0x0CU, -144.0F);
        putF(kStageCam + Off::kStageCamRect + 0x00U, 109.0F);
        putF(kStageCam + Off::kStageCamRect + 0x04U, -496.0F);
        putF(kStageCam + Off::kStageCamRect + 0x08U, 429.0F);
        putF(kStageCam + Off::kStageCamRect + 0x0CU, -304.0F);

        Nsmb2DynamicCoopCamera cam;
        Nsmb2DynamicCameraOutput lastOut{};
        for (int f = 0; f < 90; ++f) {
            Nsmb2DynamicCameraInput camIn{};
            Require(cam.ReadGuestCameraInput(mem, a, true, true, &camIn),
                    "W1-1 ReadGuestCameraInput must succeed");
            Require(std::fabs(camIn.ZoneBounds.Height() - 352.0F) < 0.01F,
                    "W1-1 ZoneBounds must use ScrollLimitMgr 352u height, not 192u UpperBoundCtrl +0x1C");
            lastOut = cam.Step(camIn);
        }
        const float halfWideW = 0.5F * Tuning::kWidescreenViewWidth * lastOut.Zoom;
        const float visLeft = lastOut.Rect.CenterX() - halfWideW;
        const float visRight = lastOut.Rect.CenterX() + halfWideW;
        Require(lastOut.Active && lastOut.Zoom >= 1.40F &&
                    lastOut.Zoom <= Tuning::kMaxDynamicZoom + 0.001F &&
                    visLeft <= 16.5F && visRight >= 410.0F &&
                    std::fabs(lastOut.Rect.Bottom - (-496.0F)) < 0.01F,
                "W1-1 spread must zoom smoothly to ~1.45x keeping both Mario (410) and Luigi (16) inside 16:9 viewport with floor locked at -496");
    }

    // 8. Settings callback wiring check (OnNsmb2SettingChanged for coop_camera).
    {
        const auto& hooks = StarboardCtr::GetTitleHooks();
        Require(hooks.Settings.OnSettingChanged != nullptr,
                "Settings provider must expose OnSettingChanged");
        hooks.Settings.OnSettingChanged("coop_camera", 0); // Classic
        hooks.Settings.OnSettingChanged("coop_camera", 1); // Dynamic (default restored)
    }
}

void TestGameplayQolToggles() {
    using namespace nsmb2_coop;
    using Off = Nsmb2CoopOffsets;

    const auto& eurBuild = kNsmb2KnownBuilds[0];
    const auto* coopBuild = FindNsmb2CoopBuild(Nsmb2BuildRegion::Europe);
    const auto* uiAddrs = FindNsmb2UiAddresses(Nsmb2BuildRegion::Europe);
    Require(coopBuild != nullptr && uiAddrs != nullptr, "EUR tables required for QoL test");
    const auto& a = coopBuild->Addresses;

    const auto encodeArmBl = [](uint32_t pc, uint32_t target) -> uint32_t {
        const int32_t delta = static_cast<int32_t>(target - (pc + 8U)) >> 2;
        return 0xEB000000U | (static_cast<uint32_t>(delta) & 0x00FFFFFFU);
    };

    // Synthetic guest RAM image with verified EUR signature, MapPauseMgr vtable +
    // exact ARM32 State_MainMenu::begin/exec + State_Saving::exec BL chain + SaveMgr.
    FakeGuestMemory mem;
    mem.WritableDataStart = coopBuild->Segments.DataAddress;
    PopulateCoopBuildSignatures(mem, *coopBuild);
    mem.MapRange(a.SceneMgrStateAddr, 0x20U, 0U);

    constexpr uint32_t kGameInfo = 0x14020000U;
    constexpr uint32_t kScCourse = 0x14020800U;
    constexpr uint32_t kAreaTask = 0x14021000U;
    constexpr uint32_t kCwObj = 0x14022000U;
    constexpr uint32_t kGameData = 0x14023000U;
    constexpr uint32_t kSaveMgr = 0x14024000U;
    constexpr uint32_t kWmMgr = 0x14025000U;
    constexpr uint32_t kMapPauseMgr = 0x14026000U;
    constexpr uint32_t kMapPauseMenu = 0x14026400U;
    constexpr uint32_t kWipeTop = 0x14027000U;
    // Place synthetic MapPauseMenu vtable inside EUR immutable .rodata range!
    const uint32_t kMapPauseVtable = eurBuild.Segments.RodataAddress + 0x1000U;
    const uint32_t kMainBeginPc = eurBuild.Segments.TextAddress + 0x20000U;
    const uint32_t kMainExecPc = eurBuild.Segments.TextAddress + 0x20200U;
    const uint32_t kSavingExecPc = eurBuild.Segments.TextAddress + 0x20400U;
    const uint32_t kPrepareSavePc = eurBuild.Segments.TextAddress + 0x21000U;
    const uint32_t kCopySavePc = eurBuild.Segments.TextAddress + 0x21200U;
    const uint32_t kStartSavePc = eurBuild.Segments.TextAddress + 0x21400U;

    mem.PutU32(a.GameInfoPtr, kGameInfo);
    mem.PutU32(a.ScCoursePtr, kScCourse);
    mem.PutU32(a.AreaTaskPtr, kAreaTask);
    mem.PutU32(a.CommonWindowAPtr, kCwObj);
    mem.PutU32(a.WorldMapMgrPtr, kWmMgr);
    mem.PutU32(a.WipeMgrTopPtr, kWipeTop);
    mem.PutU32(uiAddrs->GameDataInstance, kGameData);
    mem.PutU32(uiAddrs->SaveMgrInstance, kSaveMgr);
    mem.PutU32(uiAddrs->MapPauseMgrInstance, kMapPauseMgr);
    // MapPauseMgr + 0x4C starts NULL before World Map Pause opens -> .rodata scan resolves on Frame 0!
    mem.PutU32(kMapPauseMgr + Nsmb2UiOffsets::kMapPauseMgrMenuOff, 0U);
    mem.PutU32(kMapPauseMenu, kMapPauseVtable);

    // Populate MapPauseMenu vtable slots (+0x44, +0x48, +0x90) & verified ARM32 opcodes.
    mem.PutU32(kMapPauseVtable + Nsmb2UiOffsets::kMapPauseVtableMainBeginOff, kMainBeginPc);
    mem.PutU32(kMapPauseVtable + Nsmb2UiOffsets::kMapPauseVtableMainExecOff, kMainExecPc);
    mem.PutU32(kMapPauseVtable + Nsmb2UiOffsets::kMapPauseVtableSavingExecOff, kSavingExecPc);

    mem.PutU32(kMainBeginPc + 0x00U, 0xE92D4FF0U);
    mem.PutU32(kMainBeginPc + 0x18U, 0xE5C0702CU);
    mem.PutU32(kMainExecPc + 0x00U, 0xE92D4070U);
    mem.PutU32(kMainExecPc + 0x1CU, 0xE3500006U);
    mem.PutU32(kMainExecPc + 0x24U, 0xE3500008U);
    mem.PutU32(kMainExecPc + 0x2CU, 0xE350000AU);
    mem.MapRange(kSavingExecPc, 0x100U, 0U);

    const uint32_t seqPc = kSavingExecPc + 0x4CU;
    mem.PutU32(seqPc + 0x00U, encodeArmBl(seqPc + 0x00U, kPrepareSavePc));
    mem.PutU32(seqPc + 0x04U, 0xE5960000U);
    mem.PutU32(seqPc + 0x08U, 0xE3A02000U);
    mem.PutU32(seqPc + 0x0CU, 0xE2800A01U);
    mem.PutU32(seqPc + 0x10U, 0xE5D01052U);
    mem.PutU32(seqPc + 0x14U, 0xE5950000U);
    mem.PutU32(seqPc + 0x18U, encodeArmBl(seqPc + 0x18U, kCopySavePc));
    mem.PutU32(seqPc + 0x1CU, 0xE5950000U);
    mem.PutU32(seqPc + 0x20U, encodeArmBl(seqPc + 0x20U, kStartSavePc));

    mem.PutU32(kStartSavePc + 0x00U, 0xE92D4010U);
    mem.PutU32(kStartSavePc + 0x0CU, 0xE5C40158U);
    mem.PutU32(kStartSavePc + 0x10U, 0xE5D40160U);

    // 1. Always allow Return to Map (Solo uncleared course, skips Coin Rush & Toad House):
    {
        Nsmb2CoopHooks qol;
        qol.SetEnabled(false); // Solo mode!
        qol.SetAlwaysReturnToMapEnabled(true);
        Require(qol.Update(mem) && qol.GetStats().CoursePausePatched,
                "AlwaysReturnToMap must patch CoursePauseMainBegin even in 1P Solo mode");
        Require(mem.GetU32(a.CoursePauseMainBeginSlot) == kCoopCoursePauseMainBeginPc,
                "CoursePauseMainBeginSlot must point to kCoopCoursePauseMainBeginPc");

        uint32_t regs[16]{};
        regs[0] = 0x14033000U;
        regs[13] = 0x0FF00000U;
        regs[14] = 0x0036A000U;
        StarboardCtr::TitleCheatGuestState st{regs};
        uint32_t nextPc = 0U;

        // Main Game normal stage (ScCourse mode=0, ToadHouse=0) -> unlocks Return to Map!
        mem.PutU8(kScCourse + Off::kScCourseGameMode, 0U);
        mem.PutU8(kAreaTask + Off::kAreaTaskToadHouseFlag, 0U);
        Require(qol.ExecuteHook(kCoopCoursePauseMainBeginPc, st, mem, &nextPc) &&
                    nextPc == a.CoursePauseMainBeginOrigPc &&
                    regs[14] == kCoopCoursePauseMainBeginPostPc,
                "1P AlwaysReturnToMap must chain CoursePauseMainBeginOrigPc");
        Require(qol.ExecuteHook(kCoopCoursePauseMainBeginPostPc, st, mem, &nextPc) &&
                    nextPc == a.CommonWindowSetBtnDisabledPc &&
                    regs[0] == kCwObj && regs[1] == Off::kCommonWindowBtnReturnToMap && regs[2] == 0U,
                "1P AlwaysReturnToMap post-hook must enable CommonWindowA Return to Map (btn 8)");
        Require(qol.ExecuteHook(kCoopCoursePauseMainBeginDonePc, st, mem, &nextPc) &&
                    nextPc == 0x0036A000U && qol.GetStats().CoopReturnToMapEnabled == 1U,
                "1P AlwaysReturnToMap done-hook must return cleanly to caller LR");

        // Toad's House (ToadHouse=1) & Coin Rush (ScCourse mode=1) remain untouched!
        mem.PutU8(kAreaTask + Off::kAreaTaskToadHouseFlag, 1U);
        regs[14] = 0x0036A000U;
        Require(qol.ExecuteHook(kCoopCoursePauseMainBeginPc, st, mem, &nextPc) &&
                    nextPc == a.CoursePauseMainBeginOrigPc && regs[14] == 0x0036A000U,
                "AlwaysReturnToMap must preserve Toad House lock");
        mem.PutU8(kAreaTask + Off::kAreaTaskToadHouseFlag, 0U);
        mem.PutU8(kScCourse + Off::kScCourseGameMode, 1U);
        Require(qol.ExecuteHook(kCoopCoursePauseMainBeginPc, st, mem, &nextPc) &&
                    nextPc == a.CoursePauseMainBeginOrigPc && regs[14] == 0x0036A000U,
                "AlwaysReturnToMap must not intercept Coin Rush");

        // Disabling restores original CoursePauseMainBeginSlot!
        qol.SetAlwaysReturnToMapEnabled(false);
        Require(qol.Update(mem) && !qol.GetStats().CoursePausePatched &&
                    mem.GetU32(a.CoursePauseMainBeginSlot) == a.CoursePauseMainBeginOrigPc,
                "Disabling AlwaysReturnToMap must restore original CoursePauseMainBegin slot");
    }

    // 2. Always allow Save on World Map (dynamic ARM32 resolution, scoped spoof, exact restore!):
    {
        Nsmb2CoopHooks qol;
        qol.SetEnabled(false);
        qol.SetAlwaysSaveOnMapEnabled(true);
        Require(qol.Update(mem) && qol.GetStats().MapPauseQolResolved &&
                    qol.GetStats().MapPauseSavePatched,
                "AlwaysSaveOnMap must resolve MapPauseMenu vtable via Frame-0 .rodata scan even before Pause opens");
        Require(mem.GetU32(kMapPauseVtable + Nsmb2UiOffsets::kMapPauseVtableMainBeginOff) == kQolMapPauseMainBeginPc &&
                    mem.GetU32(kMapPauseVtable + Nsmb2UiOffsets::kMapPauseVtableMainExecOff) == kQolMapPauseMainExecPc,
                "MapPauseMenu vtable slots +0x44 and +0x48 must point to QoL save-unlock hooks");

        // Pre-Bowser file: [GameData + 0x31A] = 0x12 ((0x12 & 0x0D) == 0, unrelated bits preserved!).
        mem.PutU8(kGameData + Nsmb2UiOffsets::kGameDataBowserClearFlags, 0x12U);
        uint32_t regs[16]{};
        regs[0] = kMapPauseMenu;
        regs[13] = 0x0FF00000U;
        regs[14] = 0x00370000U;
        StarboardCtr::TitleCheatGuestState st{regs};
        uint32_t nextPc = 0U;

        // Pre-hook sets bit 0 temporarily (0x12 -> 0x13) while calling kMainBeginPc.
        Require(qol.ExecuteHook(kQolMapPauseMainBeginPc, st, mem, &nextPc) &&
                    nextPc == kMainBeginPc && regs[14] == kQolMapPauseMainBeginPostPc,
                "AlwaysSaveOnMap pre-hook must chain original State_MainMenu::begin");
        uint8_t midByte = 0U;
        Require(mem.Read8(kGameData + Nsmb2UiOffsets::kGameDataBowserClearFlags, &midByte) &&
                    midByte == 0x13U,
                "During State_MainMenu::begin, [GameData+0x31A] bit 0 must be temporarily set");

        // Post-hook IMMEDIATELY restores exact original byte 0x12 (zero progression corruption!).
        Require(qol.ExecuteHook(kQolMapPauseMainBeginPostPc, st, mem, &nextPc) &&
                    nextPc == 0x00370000U,
                "AlwaysSaveOnMap post-hook must return to caller LR");
        uint8_t restoredByte = 0U;
        Require(mem.Read8(kGameData + Nsmb2UiOffsets::kGameDataBowserClearFlags, &restoredByte) &&
                    restoredByte == 0x12U && qol.GetStats().MapSaveUnlockedCalls == 1U,
                "AlwaysSaveOnMap post-hook must restore exact pre-spoof byte (0x12) before State_Saving");

        // Already Bowser-cleared file (bit 0 == 1) passes straight through untouched!
        mem.PutU8(kGameData + Nsmb2UiOffsets::kGameDataBowserClearFlags, 0x01U);
        regs[14] = 0x00370004U;
        Require(qol.ExecuteHook(kQolMapPauseMainExecPc, st, mem, &nextPc) &&
                    nextPc == kMainExecPc && regs[14] == 0x00370004U,
                "Bowser-cleared save (bit 0 == 1) must bypass spoof untouched");

        // Disabling restores MapPauseMgr vtable slots cleanly!
        qol.SetAlwaysSaveOnMapEnabled(false);
        Require(qol.Update(mem) && !qol.GetStats().MapPauseSavePatched &&
                    mem.GetU32(kMapPauseVtable + Nsmb2UiOffsets::kMapPauseVtableMainBeginOff) == kMainBeginPc &&
                    mem.GetU32(kMapPauseVtable + Nsmb2UiOffsets::kMapPauseVtableMainExecOff) == kMainExecPc,
                "Disabling AlwaysSaveOnMap must restore original MapPauseMgr vtable slots");

        // Fail-closed test: tampered opcode in State_Saving::exec must refuse to resolve/patch!
        FakeGuestMemory badMem = mem;
        badMem.PutU32(seqPc + 0x04U, 0xE1A00000U); // tamper ldr r0, [r6]
        Nsmb2CoopHooks badQol;
        badQol.SetAlwaysSaveOnMapEnabled(true);
        (void)badQol.Update(badMem);
        Require(!badQol.GetStats().MapPauseQolResolved && !badQol.GetStats().MapPauseSavePatched &&
                    badMem.GetU32(kMapPauseVtable + Nsmb2UiOffsets::kMapPauseVtableMainBeginOff) == kMainBeginPc,
                "AlwaysSaveOnMap must fail closed without patching if ARM32 opcodes do not match");
    }

    // 2b. Savestate Load / NSO Rewind safety for AlwaysSaveOnMap (.rodata vtable hooks)
    //     and PlayerCollision (.rodata + live ActivePhysics callbacks):
    {
        const uint32_t beginSlot = kMapPauseVtable + Nsmb2UiOffsets::kMapPauseVtableMainBeginOff;
        const uint32_t execSlot = kMapPauseVtable + Nsmb2UiOffsets::kMapPauseVtableMainExecOff;

        // (a) Within-session Rewind with AlwaysSaveOnMap == On: NoteStateRestored() MUST
        //     preserve mMapPauseQol so pressing + on World Map never crashes with origPc==0!
        FakeGuestMemory rewMem = mem;
        Nsmb2CoopHooks rewQol;
        rewQol.SetEnabled(false);
        rewQol.SetAlwaysSaveOnMapEnabled(true);
        Require(rewQol.Update(rewMem) && rewQol.GetStats().MapPauseQolResolved &&
                    rewQol.GetStats().MapPauseSavePatched &&
                    rewMem.GetU32(beginSlot) == kQolMapPauseMainBeginPc &&
                    rewMem.GetU32(execSlot) == kQolMapPauseMainExecPc,
                "Rewind setup: AlwaysSaveOnMap must patch MapPauseMenu vtable slots");

        // Snapshot guest RAM while patched, then simulate Rewind / Savestate Load!
        FakeGuestMemory savedPatchedMem = rewMem;
        rewQol.NoteStateRestored();
        Require(rewQol.GetStats().MapPauseQolResolved && rewQol.ShouldUpdate(),
                "NoteStateRestored must preserve resolved MapPauseQol targets and arm post-restore reconcile");
        Require(rewQol.Update(rewMem) && rewQol.GetStats().MapPauseQolResolved &&
                    rewQol.GetStats().MapPauseSavePatched,
                "Post-Rewind Update with AlwaysSaveOnMap=On must keep MapPauseSavePatched active");

        rewMem.PutU8(kGameData + Nsmb2UiOffsets::kGameDataBowserClearFlags, 0x10U);
        uint32_t regs[16]{};
        regs[0] = kMapPauseMenu;
        regs[13] = 0x0FF00000U;
        regs[14] = 0x00370100U;
        StarboardCtr::TitleCheatGuestState st{regs};
        uint32_t nextPc = 0U;
        Require(rewQol.ExecuteHook(kQolMapPauseMainBeginPc, st, rewMem, &nextPc) &&
                    nextPc == kMainBeginPc && regs[14] == kQolMapPauseMainBeginPostPc,
                "Pressing + after within-session Rewind must jump cleanly to kMainBeginPc (never crash!)");
        Require(rewQol.ExecuteHook(kQolMapPauseMainBeginPostPc, st, rewMem, &nextPc) &&
                    nextPc == 0x00370100U,
                "Post-hook after within-session Rewind must restore Bowser flag and return to LR");
        uint8_t bowserByte = 0U;
        Require(rewMem.Read8(kGameData + Nsmb2UiOffsets::kGameDataBowserClearFlags, &bowserByte) &&
                    bowserByte == 0x10U,
                "Bowser flag must be restored exactly after post-Rewind Map Pause");

        // (b) Within-session savestate load when AlwaysSaveOnMap was toggled Off:
        //     must revert stale synthetic PCs in .rodata back to kMainBeginPc/kMainExecPc!
        rewQol.SetAlwaysSaveOnMapEnabled(false);
        rewQol.NoteStateRestored();
        Require(rewQol.Update(rewMem) && !rewQol.GetStats().MapPauseSavePatched &&
                    rewMem.GetU32(beginSlot) == kMainBeginPc &&
                    rewMem.GetU32(execSlot) == kMainExecPc,
                "Within-session restore with AlwaysSaveOnMap=Off must revert .rodata slots to OrigPcs");

        // (c) Cross-restart cold savestate load (AlwaysSaveOnMap=On when saved -> Off after restart):
        //     brand-new Nsmb2CoopHooks (mMapPauseQol.Resolved == false!) loads savedPatchedMem
        //     whose .rodata ALREADY contains kQolMapPauseMainBeginPc/ExecPc!
        FakeGuestMemory coldOffMem = savedPatchedMem;
        Nsmb2CoopHooks coldOff;
        coldOff.SetEnabled(false);
        coldOff.SetAlwaysSaveOnMapEnabled(false);
        coldOff.NoteStateRestored();
        Require(coldOff.Update(coldOffMem) && coldOff.GetStats().MapPauseQolResolved &&
                    !coldOff.GetStats().MapPauseSavePatched &&
                    coldOffMem.GetU32(beginSlot) == kMainBeginPc &&
                    coldOffMem.GetU32(execSlot) == kMainExecPc,
                "Cross-restart restore (On -> Off) must recover OrigPcs from .text and revert .rodata slots");
        // Even if kQolMapPauseMainBeginPc/ExecPc is dispatched while Off, it passes through safely!
        regs[14] = 0x00370200U;
        Require(coldOff.ExecuteHook(kQolMapPauseMainBeginPc, st, coldOffMem, &nextPc) &&
                    nextPc == kMainBeginPc && regs[14] == 0x00370200U,
                "Cross-restart AlwaysSaveOnMap=Off dispatch must pass through to kMainBeginPc without spoofing");
        Require(coldOff.ExecuteHook(kQolMapPauseMainExecPc, st, coldOffMem, &nextPc) &&
                    nextPc == kMainExecPc && regs[14] == 0x00370200U,
                "Cross-restart AlwaysSaveOnMap=Off exec dispatch must pass through to kMainExecPc");

        // (d) Cross-restart cold savestate load (AlwaysSaveOnMap=On when saved -> On after restart):
        FakeGuestMemory coldOnMem = savedPatchedMem;
        Nsmb2CoopHooks coldOn;
        coldOn.SetEnabled(false);
        coldOn.SetAlwaysSaveOnMapEnabled(true);
        coldOn.NoteStateRestored();
        Require(coldOn.Update(coldOnMem) && coldOn.GetStats().MapPauseQolResolved &&
                    coldOn.GetStats().MapPauseSavePatched &&
                    coldOnMem.GetU32(beginSlot) == kQolMapPauseMainBeginPc &&
                    coldOnMem.GetU32(execSlot) == kQolMapPauseMainExecPc,
                "Cross-restart restore (On -> On) must recover OrigPcs from .text and keep hooks armed");
        coldOnMem.PutU8(kGameData + Nsmb2UiOffsets::kGameDataBowserClearFlags, 0x02U);
        regs[14] = 0x00370300U;
        Require(coldOn.ExecuteHook(kQolMapPauseMainBeginPc, st, coldOnMem, &nextPc) &&
                    nextPc == kMainBeginPc && regs[14] == kQolMapPauseMainBeginPostPc,
                "Cross-restart (On -> On) Map Pause must unlock Save cleanly via recovered kMainBeginPc");
        Require(coldOn.ExecuteHook(kQolMapPauseMainBeginPostPc, st, coldOnMem, &nextPc) &&
                    nextPc == 0x00370300U,
                "Cross-restart (On -> On) Map Pause post-hook must restore flag cleanly");

        // (e) PlayerCollision savestate restore (Off -> On/Vanilla):
        //     must revert BOTH the 3 .rodata slots AND live PlayerObject ActivePhysics callbacks!
        FakeGuestMemory colMem = mem;
        constexpr uint32_t kColPlayerMgr = 0x14080000U;
        constexpr uint32_t kColP1 = 0x14090000U;
        colMem.MapRange(kColPlayerMgr, 0x60U, 0U);
        colMem.MapRange(kColP1, 0x4600U, 0U);
        colMem.PutU32(a.PlayerMgrPtr, kColPlayerMgr);
        colMem.PutU32(kColPlayerMgr + Off::kPlayerMgrPlayers + 0U, kColP1);
        colMem.PutU32(a.PlayerBodyCollideSlot, kCoopPlayerBodyCollideHookPc);
        colMem.PutU32(a.PlayerAttackCollideSlot, kCoopPlayerAttackCollideHookPc);
        colMem.PutU32(a.PlayerBubbleCollideSlot, kCoopPlayerBodyCollideHookPc);
        colMem.PutU32(kColP1 + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff,
                      kCoopPlayerBodyCollideHookPc);
        colMem.PutU32(kColP1 + Off::kPlayerAttackActivePhysics0Off + Off::kActivePhysicsCallbackOff,
                      kCoopPlayerAttackCollideHookPc);
        colMem.PutU32(kColP1 + Off::kPlayerAttackActivePhysics1Off + Off::kActivePhysicsCallbackOff,
                      kCoopPlayerAttackCollideHookPc);
        colMem.PutU32(kColP1 + Off::kPlayerBubbleActivePhysicsOff + Off::kActivePhysicsCallbackOff,
                      kCoopPlayerBodyCollideHookPc);
        Nsmb2CoopHooks colRestored;
        colRestored.SetEnabled(false);
        colRestored.SetPlayerCollisionEnabled(true); // Vanilla!
        colRestored.NoteStateRestored();
        Require(colRestored.Update(colMem) && !colRestored.GetStats().PlayerCollisionHookPatched &&
                    colMem.GetU32(a.PlayerBodyCollideSlot) == a.PlayerBodyCollideOrigPc &&
                    colMem.GetU32(a.PlayerAttackCollideSlot) == a.PlayerAttackCollideOrigPc &&
                    colMem.GetU32(a.PlayerBubbleCollideSlot) == a.PlayerBubbleCollideOrigPc &&
                    colMem.GetU32(kColP1 + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff) == a.PlayerBodyCollideOrigPc &&
                    colMem.GetU32(kColP1 + Off::kPlayerAttackActivePhysics0Off + Off::kActivePhysicsCallbackOff) == a.PlayerAttackCollideOrigPc &&
                    colMem.GetU32(kColP1 + Off::kPlayerAttackActivePhysics1Off + Off::kActivePhysicsCallbackOff) == a.PlayerAttackCollideOrigPc &&
                    colMem.GetU32(kColP1 + Off::kPlayerBubbleActivePhysicsOff + Off::kActivePhysicsCallbackOff) == a.PlayerBubbleCollideOrigPc,
                "Restoring a PlayerCollision=Off savestate when Vanilla is On must revert all .rodata and live ActivePhysics callbacks");
    }

    // 3. Autosave after every level (Main Game Course clear -> CourseSelect Idle -> 3-call save chain):
    {
        Nsmb2CoopHooks qol;
        qol.SetEnabled(false);
        qol.SetAutosaveAfterLevelEnabled(true);
        Require(qol.Update(mem) && qol.GetStats().WipeMgrPatched,
                "AutosaveAfterLevel runs cleanly on WipeMgr::calc in 1P Solo");

        uint32_t regs[16]{};
        regs[0] = kWipeTop;
        regs[13] = 0x0FF00000U;
        regs[14] = 0x00112230U;
        StarboardCtr::TitleCheatGuestState st{regs};
        uint32_t nextPc = 0U;

        // Enter Main Game Course (mode == 0).
        mem.PutU8(kGameInfo + Off::kGameInfoMode, 0U);
        mem.PutU8(kGameData + Nsmb2UiOffsets::kGameDataActiveSaveSlotOff, 1U); // File 2 (slot 1)
        mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::Course));
        Require(qol.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                    nextPc == a.WipeMgrCalcOrigPc,
                "WipeMgr hook while in Course must branch cleanly to OrigPc");

        // Exit Course with result == 1 (failed / died) -> must NOT autosave!
        mem.PutU32(kGameData + Nsmb2UiOffsets::kGameDataCourseResultOff, 1U);
        mem.PutU8(kSaveMgr + Nsmb2UiOffsets::kSaveMgrBusyOff, 0U);
        mem.PutU32(kWmMgr + Off::kWorldMapMgrCurrentEvent, Off::kWorldMapEventIdle);
        mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::CourseSelect));
        Require(qol.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                    nextPc == a.WipeMgrCalcOrigPc && qol.GetStats().AutosavesTriggered == 0U,
                "Failed/exited course (result == 1) must NEVER trigger autosave");

        // Re-enter Main Game Course, then CLEAR it (result == 2)!
        mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::Course));
        (void)qol.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc);

        // Return to CourseSelect while World Map event is still animating (e.g. path unlock event 12):
        // must wait cleanly until event == 39 (Idle)!
        mem.PutU32(kGameData + Nsmb2UiOffsets::kGameDataCourseResultOff,
                   Nsmb2UiOffsets::kGameDataCourseResultCleared);
        mem.PutU32(kWmMgr + Off::kWorldMapMgrCurrentEvent, 12U);
        mem.PutU8(kSaveMgr + Nsmb2UiOffsets::kSaveMgrBusyOff, 0U);
        mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::CourseSelect));
        Require(qol.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                    nextPc == a.WipeMgrCalcOrigPc && qol.GetStats().AutosavesTriggered == 0U,
                "Autosave must wait while World Map path-unlock event is active");

        // World Map settles to Event 39 (Idle) -> triggers exact 3-call permanent save chain!
        mem.PutU32(kWmMgr + Off::kWorldMapMgrCurrentEvent, Off::kWorldMapEventIdle);
        Require(qol.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                    nextPc == kPrepareSavePc && regs[0] == kGameData &&
                    regs[14] == kQolAutosaveCopyPc,
                "Autosave step 1 must call prepareSave(gameData)");
        Require(qol.ExecuteHook(kQolAutosaveCopyPc, st, mem, &nextPc) &&
                    nextPc == kCopySavePc && regs[0] == kSaveMgr && regs[1] == 1U && regs[2] == 0U &&
                    regs[14] == kQolAutosaveStartPc,
                "Autosave step 2 must call copyToSaveBuffer(saveMgr, activeSlot=1, isQuickSave=0)");
        Require(qol.ExecuteHook(kQolAutosaveStartPc, st, mem, &nextPc) &&
                    nextPc == kStartSavePc && regs[0] == kSaveMgr &&
                    regs[14] == kQolAutosaveDonePc,
                "Autosave step 3 must call startSave(saveMgr)");
        Require(qol.ExecuteHook(kQolAutosaveDonePc, st, mem, &nextPc) &&
                    nextPc == a.WipeMgrCalcOrigPc && regs[0] == kWipeTop &&
                    qol.GetStats().AutosavesTriggered == 1U,
                "Autosave completion must restore r0=WipeMgr::sTop, resume WipeMgr::calc, and increment AutosavesTriggered");

        // Next idle frame on World Map must NOT save a second time!
        Require(qol.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                    nextPc == a.WipeMgrCalcOrigPc && qol.GetStats().AutosavesTriggered == 1U,
                "Autosave must fire exactly once per cleared course");

        // Normal level clear where TotalCoin mode-2 save pulses SaveMgr::busy=1 on World Map
        // entry -> MUST wait cleanly for saveBusy==0 and STILL fire permanent autosave!
        // Also tests secret exit (courseResult == 3) + intermediate ExceedCoinNum scene!
        mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::Course));
        (void)qol.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc);
        mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::ExceedCoinNum));
        (void)qol.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc);
        mem.PutU32(kGameData + Nsmb2UiOffsets::kGameDataCourseResultOff,
                   Nsmb2UiOffsets::kGameDataCourseResultSecretCleared);
        mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::CourseSelect));
        mem.PutU8(kSaveMgr + Nsmb2UiOffsets::kSaveMgrBusyOff, 1U); // TotalCoin mode-2 save busy!
        Require(qol.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                    nextPc == a.WipeMgrCalcOrigPc && qol.GetStats().AutosavesTriggered == 1U,
                "Autosave must wait while TotalCoin mode-2 SaveMgr::busy is 1");
        mem.PutU8(kSaveMgr + Nsmb2UiOffsets::kSaveMgrBusyOff, 0U); // TotalCoin save finished!
        Require(qol.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                    nextPc == kPrepareSavePc && regs[0] == kGameData &&
                    regs[14] == kQolAutosaveCopyPc,
                "Autosave must STILL trigger permanent save after TotalCoin busy pulse and secret exit");
        Require(qol.ExecuteHook(kQolAutosaveCopyPc, st, mem, &nextPc) && nextPc == kCopySavePc &&
                    qol.ExecuteHook(kQolAutosaveStartPc, st, mem, &nextPc) && nextPc == kStartSavePc &&
                    qol.ExecuteHook(kQolAutosaveDonePc, st, mem, &nextPc) &&
                    nextPc == a.WipeMgrCalcOrigPc && qol.GetStats().AutosavesTriggered == 2U,
                "Second permanent autosave after TotalCoin busy pulse must complete cleanly");
    }

    // 4. World Map Co-op post-clear protection tests:
    //    a) Stuck-in-37 (kNetStateSyncPaused) recovery on live CourseSelect after 3 frames
    //    b) Post-course-return 50 -> 0 teardown held during State_NetWait / WipeMgr / Event 2
    //       settle window, then reloads ScCourseSelect cleanly once players are at 1.0f!
    //    c) NoteStateRestored() auto-adopts guest NetGameMgr::mState == 50 with coop_enabled=0!
    {
        const auto& coopBuild = kNsmb2CoopBuilds[0];
        const auto& a = coopBuild.Addresses;
        const auto* uiAddrs = FindNsmb2UiAddresses(coopBuild.Region);
        Require(uiAddrs != nullptr && uiAddrs->CourseSelectInstance != 0U,
                "EUR UI addresses must expose CourseSelectInstance");

        FakeGuestMemory mem;
        PopulateCoopBuildSignatures(mem, coopBuild);
        constexpr uint32_t kNetMgr   = 0x14001000U;
        constexpr uint32_t kErrMgr   = 0x14001100U;
        constexpr uint32_t kFlagMgr  = 0x14001200U;
        constexpr uint32_t kWmMgr    = 0x14001300U;
        constexpr uint32_t kWipeTop  = 0x14001400U;
        constexpr uint32_t kFaderTop = 0x14001480U;
        constexpr uint32_t kScCs     = 0x14001500U;
        const uint32_t kSceneTriggerAddr = a.SceneMgrStateAddr - Off::kSceneMgrTriggerDelta;
        mem.MapRange(kNetMgr, 0x80U, 0U);
        mem.MapRange(kErrMgr, 0x80U, 0U);
        mem.MapRange(kFlagMgr, 0x40U, 0U);
        mem.MapRange(kWmMgr, 0x40U, 0U);
        mem.MapRange(kWipeTop, 0x20U, 0U);
        mem.MapRange(kFaderTop, 0x10U, 0U);
        mem.MapRange(kScCs, 0x60U, 0U);
        mem.MapRange(a.SceneMgrStateAddr, 0x20U, 0U);
        mem.MapRange(kSceneTriggerAddr, 4U, 0U);
        mem.MapRange(uiAddrs->CourseSelectInstance, 4U, 0U);
        mem.PutU32(a.NetGameMgrPtr, kNetMgr);
        mem.PutU32(a.NetGameErrMgrPtr, kErrMgr);
        mem.PutU32(a.NetGameFlagMgrPtr, kFlagMgr);
        mem.PutU32(a.WorldMapMgrPtr, kWmMgr);
        mem.PutU32(a.WipeMgrTopPtr, kWipeTop);
        mem.PutU32(kWipeTop + Off::kWipeMgrFader0Ptr, kFaderTop);
        mem.PutU8(kFaderTop + Off::kWipeFaderState, Off::kWipeFaderIdle);
        mem.PutU32(uiAddrs->CourseSelectInstance, kScCs);
        mem.PutU32(kWmMgr + Off::kWorldMapMgrCurrentEvent, Off::kWorldMapEventIdle);

        Nsmb2CoopHooks coop;
        StarboardCtr::CoopPortInput mockP2{};
        mockP2.Joined = true;
        mockP2.Connected = true;
        bool p2Linked = true;
        coop.SetEnabled(true);
        coop.SetPort1Source([](void* ctx) noexcept {
            return *static_cast<StarboardCtr::CoopPortInput*>(ctx);
        }, &mockP2);
        coop.SetTwoControllersLinkedSource([](void* ctx) noexcept {
            return *static_cast<bool*>(ctx);
        }, &p2Linked);
        Require(coop.Update(mem) && coop.HooksPatched(),
                "Coop hooks must patch for World Map recovery test");

        uint32_t regs[16]{};
        StarboardCtr::TitleCheatGuestState st{regs};
        uint32_t nextPc = 0U;

        // a) Stuck-in-37 recovery on live CourseSelect after 3 frames!
        mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::CourseSelect));
        mem.PutU32(kNetMgr + Off::kNetMgrState, kNetStateSyncPaused);
        (void)coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc);
        Require(mem.GetU32(kNetMgr + Off::kNetMgrState) == kNetStateSyncPaused,
                "State 37 must give vanilla preCreate 37->39 priority on frame 1");
        (void)coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc);
        (void)coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc);
        Require(mem.GetU32(kNetMgr + Off::kNetMgrState) == kNetStateCoopActive,
                "Stuck state 37 on live CourseSelect must recover to 50 by frame 3");

        // b) Returning from a Co-op Course while P2 drops: MUST hold 50 during State_NetWait,
        //    WipeMgr fade, and 45-frame Event 2 settle window, then tear down 50 -> 0 WITH reload!
        mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::Course));
        mem.PutU32(kNetMgr + Off::kNetMgrState, kNetStateCoopActive);
        (void)coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc);

        // Drop P2 right before returning to World Map (Settings coop_enabled=1, no sticky session).
        mockP2.Joined = false;
        mockP2.Connected = false;
        p2Linked = false;
        mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::CourseSelect));
        mem.PutU8(kScCs + Off::kCourseSelectNetWaitActive, 1U);
        mem.PutU8(kScCs + Off::kCourseSelectNetWaitStep, 1U); // inside State_NetWait!
        for (int f = 0; f < 10; ++f) {
            (void)coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc);
        }
        Require(mem.GetU32(kNetMgr + Off::kNetMgrState) == kNetStateCoopActive,
                "50 -> 0 teardown must NEVER fire during ScCourseSelect State_NetWait");

        // Finish State_NetWait, fade in completes, hold through Event 2 settle window (< 45 idle frames).
        mem.PutU8(kScCs + Off::kCourseSelectNetWaitStep, 3U);
        for (int f = 0; f < 40; ++f) {
            (void)coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc);
        }
        Require(mem.GetU32(kNetMgr + Off::kNetMgrState) == kNetStateCoopActive,
                "50 -> 0 teardown must hold through post-course Event 2 settle window");

        // Once 45 consecutive safe-idle frames elapse, cleanly flip 50 -> 0 AND reload CourseSelect!
        for (int f = 0; f < 10; ++f) {
            (void)coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc);
        }
        Require(mem.GetU32(kNetMgr + Off::kNetMgrState) == kNetStateSolo &&
                    mem.GetU16(kSceneTriggerAddr) == 18U &&
                    coop.GetStats().WorldMapSceneReloads == 1U,
                "After Event 2 settles, Settings P2-drop teardown must flip 50 -> 0 AND reload ScCourseSelect");

        // c) NoteStateRestored() loading a mid-Co-op savestate with coop_enabled=0 must
        //    auto-adopt guest NetGameMgr::mState == 50 and patch RootTask immediately!
        Nsmb2CoopHooks restored;
        restored.SetEnabled(false);
        mem.PutU32(kNetMgr + Off::kNetMgrState, kNetStateCoopActive);
        restored.NoteStateRestored();
        Require(restored.ShouldUpdate(),
                "NoteStateRestored must arm post-restore Co-op probe even with coop_enabled=0");
        Require(restored.Update(mem) && restored.HooksPatched() && restored.Enabled(),
                "Loading a mid-Co-op savestate with coop_enabled=0 must auto-adopt active Co-op hooks without crashing");
    }
}

void TestActive2pHotPathTrims() {
    std::printf("[TEST] NSMB2 Active-2P hot-path trims (ErrMgr, PackPacket, PlayerCollide cache)\n");
    using Off = Nsmb2CoopOffsets;
    const auto& build = kNsmb2CoopBuilds[0];
    const auto& a = build.Addresses;

    FakeGuestMemory mem;
    PopulateCoopBuildSignatures(mem, build);
    constexpr uint32_t kNetMgr     = 0x14001000U;
    constexpr uint32_t kErrMgr     = 0x14001200U;
    constexpr uint32_t kFlagMgr    = 0x14001400U;
    constexpr uint32_t kNetData    = 0x14001800U;
    constexpr uint32_t kPlayerMgr  = 0x14002000U;
    constexpr uint32_t kP1         = 0x14010000U;
    constexpr uint32_t kP2         = 0x14020000U;
    constexpr uint32_t kEnemy      = 0x14030000U;
    constexpr uint32_t kApP1       = 0x14040000U;
    constexpr uint32_t kApEnemy    = 0x14040100U;
    constexpr uint32_t kApP2       = 0x14040200U;

    mem.MapRange(kNetMgr, 0x200U, 0U);
    mem.MapRange(kErrMgr, 0x80U, 0U);
    mem.MapRange(kFlagMgr, 0x80U, 0U);
    mem.MapRange(kNetData, 0x200U, 0U);
    mem.MapRange(kPlayerMgr, 0x80U, 0U);
    mem.MapRange(kP1, 0x800U, 0U);
    mem.MapRange(kP2, 0x800U, 0U);
    mem.MapRange(kEnemy, 0x100U, 0U);
    mem.MapRange(kApP1, 0x40U, 0U);
    mem.MapRange(kApEnemy, 0x40U, 0U);
    mem.MapRange(kApP2, 0x40U, 0U);

    mem.PutU32(a.NetGameMgrPtr, kNetMgr);
    mem.PutU32(a.NetGameErrMgrPtr, kErrMgr);
    mem.PutU32(a.NetGameFlagMgrPtr, kFlagMgr);
    mem.PutU32(a.NetGameDataPtr, kNetData);
    mem.PutU32(a.PlayerMgrPtr, kPlayerMgr);
    mem.PutU32(kPlayerMgr + Off::kPlayerMgrPlayers + 0U, kP1);
    mem.PutU32(kPlayerMgr + Off::kPlayerMgrPlayers + 4U, kP2);
    mem.PutU16(kPlayerMgr + Off::kPlayerMgrActiveMask, 0x0003U);
    mem.PutU32(kNetMgr + Off::kNetMgrState, kNetStateCoopActive);
    mem.PutU16(a.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
               static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::Course));
    // Seed live player ActivePhysics callbacks with original PCs.
    for (uint32_t p : {kP1, kP2}) {
        mem.PutU32(p + Off::kPlayerMainActivePhysicsOff + Off::kActivePhysicsCallbackOff,
                   a.PlayerBodyCollideOrigPc);
        mem.PutU32(p + Off::kPlayerAttackActivePhysics0Off + Off::kActivePhysicsCallbackOff,
                   a.PlayerAttackCollideOrigPc);
        mem.PutU32(p + Off::kPlayerAttackActivePhysics1Off + Off::kActivePhysicsCallbackOff,
                   a.PlayerAttackCollideOrigPc);
        mem.PutU32(p + Off::kPlayerBubbleActivePhysicsOff + Off::kActivePhysicsCallbackOff,
                   a.PlayerBubbleCollideOrigPc);
    }
    mem.PutU32(kApP1 + Off::kActivePhysicsOwnerOff, kP1);
    mem.PutU32(kApP2 + Off::kActivePhysicsOwnerOff, kP2);
    mem.PutU32(kApEnemy + Off::kActivePhysicsOwnerOff, kEnemy);

    Nsmb2CoopHooks coop;
    coop.SetEnabled(true);
    coop.SetPlayerCollisionEnabled(false); // Wonder pass-through!
    coop.SetTwoControllersLinkedSource([](void*) noexcept { return true; }, nullptr);
    (void)coop.Update(mem);
    Require(coop.GetStats().PlayerCollisionHookPatched,
            "Wonder collision hook must patch on Update");

    // Second Update() with unchanged (P1, P2) skips all 8 ActivePhysics callback reads!
    mem.ResetReadOps();
    (void)coop.Update(mem);
    Require(mem.ReadOps <= 3U,
            "SyncLivePlayerCollisionCallbacks must skip 8 ActivePhysics reads when (p1,p2) unchanged");

    // Run Hook 1 once to populate LastP1Ptr / LastP2Ptr and zero dirty ErrMgr.
    mem.PutU32(kErrMgr + Off::kErrMgrState, 7U);
    mem.PutU8(kErrMgr + Off::kErrMgrFlag2, 1U);
    uint32_t regs[16]{};
    regs[14] = 0x00200000U;
    StarboardCtr::TitleCheatGuestState st{regs};
    uint32_t nextPc = 0U;
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc),
            "Hook 1 must succeed on dirty ErrMgr");
    Require(mem.GetU32(kErrMgr + Off::kErrMgrState) == 0U &&
                mem.GetU8(kErrMgr + Off::kErrMgrFlag2) == 0U,
            "ClearErrMgr must clear dirty error fields");

    // Clean ErrMgr on next Hook 1 performs fewer writes (0 ErrMgr writes instead of 9!).
    mem.ResetWriteOps();
    Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc),
            "Hook 1 must succeed on clean ErrMgr");
    // Only 1 FlagMgr + 8 NetMgr writes (9 total, vs 18 before compare-before-write ClearErrMgr!).
    Require(mem.WriteOps <= 9U,
            "ClearErrMgr must perform 0 writes on clean frames");

    // Player-vs-enemy collision uses cached LastP1Ptr/LastP2Ptr (only 2 owner reads, 0 PlayerMgr reads!).
    mem.ResetReadOps();
    regs[0] = kApP1;
    regs[1] = kApEnemy;
    regs[14] = 0x00435380U;
    Require(coop.ExecuteHook(kCoopPlayerBodyCollideHookPc, st, mem, &nextPc) &&
                nextPc == a.PlayerBodyCollideOrigPc,
            "Player-vs-enemy collision must pass through to original");
    Require(mem.ReadOps == 2U,
            "Player-vs-enemy collision fast reject must perform only 2 owner reads (0 PlayerMgr reads)");

    // Player-vs-player collision still suppresses cleanly when unbubbled!
    regs[0] = kApP1;
    regs[1] = kApP2;
    regs[14] = 0x00435380U;
    Require(coop.ExecuteHook(kCoopPlayerBodyCollideHookPc, st, mem, &nextPc) &&
                nextPc == 0x00435380U && coop.GetStats().PlayerCollisionsSuppressed == 1U,
            "Player-vs-player collision must still be suppressed using cached P1/P2");
}

// End-to-end Switch single sideways Joy-Con (JoyLeft & JoyRight) verification
// for 2P co-op: proves Horizon horizontal hold never skips sideways rotation,
// every face button/stick direction/SL/SR/Bubble/Reserve/Pause maps cleanly,
// Left '-' pauses without dropping a reserve item, and stick click drops a
// reserve item without triggering door-up or pause-menu cursor up.
void TestSingleJoyCon2pCoopEndToEnd() {
    using Sm3dlNativeGame::GamepadMaskToRawSdlButtons;
    using Sm3dlNativeGame::MapSwitchNpadStyleButtonsToGamepadMask;
    using Sm3dlNativeGame::MapSwitchNpadStyleSticks;
    using Sm3dlNativeGame::SwitchNpadStyleKind;

    const auto gbToCtrHid = [](uint32_t gbMask) noexcept -> uint32_t {
        uint32_t hid = 0U;
        if ((gbMask & (1U << 0U)) != 0U)  hid |= (1U << 0U);
        if ((gbMask & (1U << 1U)) != 0U)  hid |= (1U << 1U);
        if ((gbMask & (1U << 2U)) != 0U)  hid |= (1U << 10U);
        if ((gbMask & (1U << 3U)) != 0U)  hid |= (1U << 11U);
        if ((gbMask & (1U << 4U)) != 0U)  hid |= (1U << 2U);
        if ((gbMask & (1U << 6U)) != 0U)  hid |= (1U << 3U);
        if ((gbMask & (1U << 9U)) != 0U)  hid |= (1U << 9U);
        if ((gbMask & (1U << 10U)) != 0U) hid |= (1U << 8U);
        if ((gbMask & (1U << 11U)) != 0U) hid |= (1U << 6U);
        if ((gbMask & (1U << 12U)) != 0U) hid |= (1U << 7U);
        if ((gbMask & (1U << 13U)) != 0U) hid |= (1U << 5U);
        if ((gbMask & (1U << 14U)) != 0U) hid |= (1U << 4U);
        return hid;
    };

    const auto makePort = [&](SwitchNpadStyleKind style, uint64_t rawBtns,
                              int32_t lx, int32_t ly, int32_t rx, int32_t ry,
                              bool horizHold) noexcept {
        const uint32_t gb = MapSwitchNpadStyleButtonsToGamepadMask(
            rawBtns, style, /*crossShoulders=*/false, horizHold);
        const auto st = MapSwitchNpadStyleSticks(lx, ly, rx, ry, style, horizHold);
        StarboardCtr::CoopPortInput cp{};
        cp.Joined = true;
        cp.Connected = true;
        cp.Sideways = true;
        cp.CirclePadX = static_cast<int16_t>((static_cast<int32_t>(st.LeftX) * 154) / 32767);
        cp.CirclePadY = static_cast<int16_t>((static_cast<int32_t>(st.LeftY) * 154) / 32767);
        cp.GuestButtons = gbToCtrHid(gb) |
                          StarboardCtr::CoopCirclePadDirections(cp.CirclePadX, cp.CirclePadY);
        // starboard-ctr 8bcae305: the stick click is the Settings shortcut only;
        // the single Joy-Con's X is its Reserve Item button.
        cp.ReserveItemTriggered = (gb & (1U << 2U)) != 0U;
        if (!horizHold) {
            const auto real = Nsmb2CoopPortFromSwitchNpad(style, rawBtns, lx, ly, rx, ry);
            Require(real.GuestButtons == cp.GuestButtons && real.CirclePadX == cp.CirclePadX &&
                        real.CirclePadY == cp.CirclePadY && real.Sideways &&
                        real.ReserveItemTriggered == cp.ReserveItemTriggered,
                    "Nsmb2CoopPortFromSwitchNpad matches the reference single Joy-Con mapping");
        }
        return cp;
    };

    // 1. Verify BOTH JoyLeft and JoyRight under Horizon Horizontal hold (horiz=true)
    //    produce exact rotated A/B/X/Y, SL/SR -> L/R, Minus/Plus -> Start,
    //    StickClick -> Reserve (never Pause or Pause-menu Up), and 4-way rotated stick.
    for (const bool horiz : {false, true}) {
        // JoyLeft: Down->A, Left->B, Right->X, Up->Y, LeftSL->L, LeftSR->R, Minus->Start, StickL->Reserve
        const auto jlA = makePort(SwitchNpadStyleKind::JoyLeft, uint64_t{1U} << 15U, 0, 0, 0, 0, horiz);
        const auto jlB = makePort(SwitchNpadStyleKind::JoyLeft, uint64_t{1U} << 12U, 0, 0, 0, 0, horiz);
        const auto jlX = makePort(SwitchNpadStyleKind::JoyLeft, uint64_t{1U} << 14U, 0, 0, 0, 0, horiz);
        const auto jlY = makePort(SwitchNpadStyleKind::JoyLeft, uint64_t{1U} << 13U, 0, 0, 0, 0, horiz);
        const auto jlSlSr = makePort(SwitchNpadStyleKind::JoyLeft, (uint64_t{1U} << 24U) | (uint64_t{1U} << 25U), 0, 0, 0, 0, horiz);
        const auto jlMinus = makePort(SwitchNpadStyleKind::JoyLeft, uint64_t{1U} << 11U, 0, 0, 0, 0, horiz);
        const auto jlStickClick = makePort(SwitchNpadStyleKind::JoyLeft, uint64_t{1U} << 4U, 0, 0, 0, 0, horiz);
        // Sideways Right on Left Joy-Con = raw ly=-32767 -> LeftX=+32767; Sideways Up = raw lx=+32767 -> LeftY=+32767
        const auto jlStickRight = makePort(SwitchNpadStyleKind::JoyLeft, 0U, 0, -32767, 0, 0, horiz);
        const auto jlStickUp = makePort(SwitchNpadStyleKind::JoyLeft, 0U, 32767, 0, 0, 0, horiz);

        Require(HidToSeadControllerBits(jlA.GuestButtons) == kSeadBtnA, "JoyLeft Down must map to sead A");
        Require(HidToSeadControllerBits(jlB.GuestButtons) == kSeadBtnB, "JoyLeft Left must map to sead B");
        Require(HidToSeadControllerBits(jlX.GuestButtons) == kSeadBtnX, "JoyLeft Right must map to sead X");
        Require(HidToSeadControllerBits(jlY.GuestButtons) == kSeadBtnY, "JoyLeft Up must map to sead Y");
        Require(HidToSeadControllerBits(jlSlSr.GuestButtons) == kSeadBubbleChord, "JoyLeft SL+SR must trigger Bubble chord");
        Require(StarboardCtr::CoopPortTriggersPause(jlMinus) && !StarboardCtr::CoopPortTriggersReserveItem(jlMinus),
                "JoyLeft Minus must trigger Pause ONLY (never Reserve Item)");
        Require(!StarboardCtr::CoopPortTriggersReserveItem(jlStickClick) &&
                    !StarboardCtr::CoopPortTriggersPause(jlStickClick) &&
                    jlStickClick.GuestButtons == 0U,
                "JoyLeft Stick click is the Settings shortcut only (no Reserve Item, Pause or button)");
        Require(jlX.ReserveItemTriggered && !StarboardCtr::CoopPortTriggersPause(jlX),
                "JoyLeft top face button (X) is the single Joy-Con Reserve Item button");
        Require((CoopPortToOverlayPauseButtons(jlStickClick) & StarboardCtr::TitleOverlayButton::Up) == 0U,
                "JoyLeft Stick click must not spuriously move World Map Pause cursor Up");
        Require(jlStickRight.CirclePadX == 154 && jlStickRight.CirclePadY == 0 &&
                    (HidToSeadControllerBits(jlStickRight.GuestButtons) & kSeadStickRight) != 0U,
                "JoyLeft sideways Right stick must map to +CirclePadX / StickRight");
        Require(jlStickUp.CirclePadX == 0 && jlStickUp.CirclePadY == 154 &&
                    (HidToSeadControllerBits(jlStickUp.GuestButtons) & kSeadStickUp) != 0U,
                "JoyLeft sideways Up stick must map to +CirclePadY / StickUp");

        // JoyRight: X->A, A->B, Y->X, B->Y, RightSL->L, RightSR->R, Plus->Start, StickR->Reserve
        const auto jrA = makePort(SwitchNpadStyleKind::JoyRight, uint64_t{1U} << 2U, 0, 0, 0, 0, horiz);
        const auto jrB = makePort(SwitchNpadStyleKind::JoyRight, uint64_t{1U} << 0U, 0, 0, 0, 0, horiz);
        const auto jrX = makePort(SwitchNpadStyleKind::JoyRight, uint64_t{1U} << 3U, 0, 0, 0, 0, horiz);
        const auto jrY = makePort(SwitchNpadStyleKind::JoyRight, uint64_t{1U} << 1U, 0, 0, 0, 0, horiz);
        const auto jrSlSr = makePort(SwitchNpadStyleKind::JoyRight, (uint64_t{1U} << 26U) | (uint64_t{1U} << 27U), 0, 0, 0, 0, horiz);
        const auto jrPlus = makePort(SwitchNpadStyleKind::JoyRight, uint64_t{1U} << 10U, 0, 0, 0, 0, horiz);
        const auto jrStickClick = makePort(SwitchNpadStyleKind::JoyRight, uint64_t{1U} << 5U, 0, 0, 0, 0, horiz);
        // Sideways Right on Right Joy-Con = raw ry=+32767 -> LeftX=+32767; Sideways Up = raw rx=-32767 -> LeftY=+32767
        const auto jrStickRight = makePort(SwitchNpadStyleKind::JoyRight, 0U, 0, 0, 0, 32767, horiz);
        const auto jrStickUp = makePort(SwitchNpadStyleKind::JoyRight, 0U, 0, 0, -32767, 0, horiz);

        Require(HidToSeadControllerBits(jrA.GuestButtons) == kSeadBtnA, "JoyRight X must map to sead A");
        Require(HidToSeadControllerBits(jrB.GuestButtons) == kSeadBtnB, "JoyRight A must map to sead B");
        Require(HidToSeadControllerBits(jrX.GuestButtons) == kSeadBtnX, "JoyRight Y must map to sead X");
        Require(HidToSeadControllerBits(jrY.GuestButtons) == kSeadBtnY, "JoyRight B must map to sead Y");
        Require(HidToSeadControllerBits(jrSlSr.GuestButtons) == kSeadBubbleChord, "JoyRight SL+SR must trigger Bubble chord");
        Require(StarboardCtr::CoopPortTriggersPause(jrPlus) && !StarboardCtr::CoopPortTriggersReserveItem(jrPlus),
                "JoyRight Plus must trigger Pause ONLY (never Reserve Item)");
        Require(!StarboardCtr::CoopPortTriggersReserveItem(jrStickClick) &&
                    !StarboardCtr::CoopPortTriggersPause(jrStickClick) &&
                    jrStickClick.GuestButtons == 0U,
                "JoyRight Stick click is the Settings shortcut only (no Reserve Item, Pause or button)");
        Require(jrX.ReserveItemTriggered && !StarboardCtr::CoopPortTriggersPause(jrX),
                "JoyRight top face button (X) is the single Joy-Con Reserve Item button");
        Require((CoopPortToOverlayPauseButtons(jrStickClick) & StarboardCtr::TitleOverlayButton::Up) == 0U,
                "JoyRight Stick click must not spuriously move World Map Pause cursor Up");
        Require(jrStickRight.CirclePadX == 154 && jrStickRight.CirclePadY == 0 &&
                    (HidToSeadControllerBits(jrStickRight.GuestButtons) & kSeadStickRight) != 0U,
                "JoyRight sideways Right stick must map to +CirclePadX / StickRight");
        Require(jrStickUp.CirclePadX == 0 && jrStickUp.CirclePadY == 154 &&
                    (HidToSeadControllerBits(jrStickUp.GuestButtons) & kSeadStickUp) != 0U,
                "JoyRight sideways Up stick must map to +CirclePadY / StickUp");

        // Verify P1 direct rawPadButtons layout matches JoyLeft / JoyRight too.
        const uint32_t p1RawSlSr = GamepadMaskToRawSdlButtons(
            MapSwitchNpadStyleButtonsToGamepadMask(
                (uint64_t{1U} << 24U) | (uint64_t{1U} << 25U) | (uint64_t{1U} << 11U),
                SwitchNpadStyleKind::JoyLeft, /*crossShoulders=*/false, horiz));
        Require(p1RawSlSr == ((1U << 9U) | (1U << 10U) | (1U << 6U)),
                "P1 JoyLeft rawPadButtons must map SL/SR -> Left/RightShoulder and Minus -> Start");
    }
}

void TestIssue3ReserveItemTriggerSoloAndCoop() {
    using namespace nsmb2_coop;
    using Off = Nsmb2CoopOffsets;
    using StarboardTitle::Nsmb2CoopHooks;
    using StarboardTitle::Nsmb2CoopPadFromSwitchNpad;
    using StarboardTitle::Nsmb2P2PadSample;
    using StarboardTitle::Nsmb2ReserveItemTrigger;
    using Sm3dlNativeGame::SwitchNpadStyleKind;

    // 1. Nsmb2CoopPadFromSwitchNpad R3 detection:
    //    - FullKey / JoyDual with StickR alone -> R3Held == true
    //    - FullKey with StickL + StickR (L3+R3 Settings chord) -> R3Held == false
    //    - Single sideways Joy-Con -> R3Held == false (stick click reserved for Settings)
    {
        const auto r3Full = Nsmb2CoopPadFromSwitchNpad(
            SwitchNpadStyleKind::FullKey, uint64_t{1U} << 5U, 0, 0, 0, 0);
        const auto r3Dual = Nsmb2CoopPadFromSwitchNpad(
            SwitchNpadStyleKind::JoyDual, uint64_t{1U} << 5U, 0, 0, 0, 0);
        const auto l3r3Chord = Nsmb2CoopPadFromSwitchNpad(
            SwitchNpadStyleKind::FullKey, (uint64_t{1U} << 4U) | (uint64_t{1U} << 5U), 0, 0, 0, 0);
        const auto jrStick = Nsmb2CoopPadFromSwitchNpad(
            SwitchNpadStyleKind::JoyRight, uint64_t{1U} << 5U, 0, 0, 0, 0);
        Require(r3Full.R3Held && r3Dual.R3Held,
                "Issue #3: FullKey and JoyDual StickR click alone must set sample.R3Held");
        Require(!l3r3Chord.R3Held,
                "Issue #3: L3+R3 Settings shortcut chord must suppress sample.R3Held");
        Require(!jrStick.R3Held,
                "Issue #3: Single sideways Joy-Con stick click must never set sample.R3Held");
    }

    // 2. 1P Solo OnMidFramePre stripping across all 4 Reserve Item triggers + P1 sideways Joy-Con.
    {
        FakeGuestMemory mem;
        PopulateEurV0Signatures(mem);
        const auto& kAddr = kNsmb2CoopBuilds[0].Addresses;

        constexpr uint32_t kWipeTopAddr = 0x08005000U;
        mem.PutU32(kAddr.WipeMgrTopPtr, kWipeTopAddr);
        mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::Course));

        Nsmb2CoopHooks coop;
        coop.SetEnabled(false);
        bool p1ReserveSrc = false;
        coop.SetP1DpadUpSource(
            [](void* ctx) noexcept -> bool { return *static_cast<const bool*>(ctx); },
            &p1ReserveSrc);
        Require(coop.Update(mem), "Issue #3 1P Solo Update patches WipeMgr");

        std::array<uint32_t, 16> regs{};
        StarboardCtr::TitleCheatGuestState st{regs.data()};
        uint32_t nextPc = 0U;

        const auto runSoloPad = [&](float sx, float sy, uint32_t hold, uint32_t trig, uint32_t rel) {
            mem.PutU32(kAddr.SyncedPadP1Addr + 0x00U, std::bit_cast<uint32_t>(sx));
            mem.PutU32(kAddr.SyncedPadP1Addr + 0x04U, std::bit_cast<uint32_t>(sy));
            mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, hold);
            mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, trig);
            mem.PutU32(kAddr.SyncedPadP1Addr + 0x10U, rel);
            regs[0] = kWipeTopAddr;
            Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                        nextPc == kAddr.WipeMgrCalcOrigPc,
                    "Issue #3 1P Solo MidFramePre succeeds");
        };

        // StickUp: strips ONLY kSeadStickUp + positive StickY; preserves D-Pad Up (doors/pipes!) and StickX!
        coop.SetReserveItemTrigger(Nsmb2ReserveItemTrigger::StickUp);
        p1ReserveSrc = false; // Even below trigger threshold (slight stick tilt), strip StickUp!
        runSoloPad(0.60F, 0.35F, kSeadBtnUp | kSeadStickUp | kSeadStickRight,
                   kSeadBtnUp | kSeadStickUp, 0U);
        Require((mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnUp) != 0U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) & kSeadBtnUp) != 0U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadStickUp) == 0U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x0CU) & kSeadStickUp) == 0U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadStickRight) != 0U &&
                    std::bit_cast<float>(mem.GetU32(kAddr.SyncedPadP1Addr + 0x00U)) == 0.60F &&
                    std::bit_cast<float>(mem.GetU32(kAddr.SyncedPadP1Addr + 0x04U)) == 0.0F,
                "Issue #3 1P Solo StickUp must strip kSeadStickUp/positive StickY while keeping D-Pad Up and StickX intact");

        // StickUp must NEVER clamp negative StickY (crouching/ground-pounding with stick down).
        runSoloPad(0.0F, -0.85F, kSeadStickDown, kSeadStickDown, 0U);
        Require((mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadStickDown) != 0U &&
                    std::bit_cast<float>(mem.GetU32(kAddr.SyncedPadP1Addr + 0x04U)) == -0.85F,
                "Issue #3 1P Solo StickUp must preserve downward StickY and kSeadStickDown");

        // StickUp with P1 single sideways Joy-Con must NEVER strip StickUp (its only movement stick!).
        coop.SetP1SidewaysJoyCon(true);
        runSoloPad(0.0F, 0.90F, kSeadStickUp, kSeadStickUp, 0U);
        Require((mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadStickUp) != 0U &&
                    std::bit_cast<float>(mem.GetU32(kAddr.SyncedPadP1Addr + 0x04U)) == 0.90F,
                "Issue #3 1P Solo single sideways Joy-Con must preserve StickUp even when setting is StickUp");
        coop.SetP1SidewaysJoyCon(false);

        // Minus: strips ONLY kSeadBtnSelect; preserves BOTH D-Pad Up and Stick Up!
        coop.SetReserveItemTrigger(Nsmb2ReserveItemTrigger::Minus);
        p1ReserveSrc = true;
        runSoloPad(0.0F, 0.90F, kSeadBtnUp | kSeadStickUp | kSeadBtnSelect,
                   kSeadBtnUp | kSeadStickUp | kSeadBtnSelect, 0U);
        Require((mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnUp) != 0U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadStickUp) != 0U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnSelect) == 0U &&
                    std::bit_cast<float>(mem.GetU32(kAddr.SyncedPadP1Addr + 0x04U)) == 0.90F,
                "Issue #3 1P Solo Minus must strip only Select while preserving D-Pad Up and Stick Up");

        // R3: preserves D-Pad Up, Stick Up, AND Select!
        coop.SetReserveItemTrigger(Nsmb2ReserveItemTrigger::R3);
        p1ReserveSrc = true;
        runSoloPad(0.0F, 0.90F, kSeadBtnUp | kSeadStickUp | kSeadBtnSelect,
                   kSeadBtnUp | kSeadStickUp | kSeadBtnSelect, 0U);
        Require((mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnUp) != 0U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadStickUp) != 0U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnSelect) != 0U &&
                    std::bit_cast<float>(mem.GetU32(kAddr.SyncedPadP1Addr + 0x04U)) == 0.90F,
                "Issue #3 1P Solo R3 must leave D-Pad Up, Stick Up, and Select untouched");
    }

    // 3. 2P Co-op end-to-end: independent P1 + P2 Reserve triggers & direction preservation across
    //    StickUp, Minus, R3 (and P2 sideways Joy-Con override).
    {
        FakeGuestMemory mem;
        PopulateEurV0Signatures(mem);
        const auto& kAddr = kNsmb2CoopBuilds[0].Addresses;

        constexpr uint32_t kNetMgrAddr = 0x14001000U;
        constexpr uint32_t kNetFlagAddr = 0x14001400U;
        constexpr uint32_t kNetErrAddr = 0x14001200U;
        constexpr uint32_t kNetDataAddr = 0x14001600U;
        constexpr uint32_t kWipeTopAddr = 0x14001C00U;
        constexpr uint32_t kPlayerMgrAddr = 0x14001A00U;

        mem.MapRange(kNetMgrAddr, 0x80U, 0U);
        mem.MapRange(kNetFlagAddr, 0x40U, 0U);
        mem.MapRange(kNetErrAddr, 0x80U, 0U);
        mem.MapRange(kNetDataAddr, 0x200U, 0U);
        mem.MapRange(kWipeTopAddr, 0x40U, 0U);
        mem.MapRange(kPlayerMgrAddr, 0x80U, 0U);
        mem.MapRange(kAddr.SceneMgrStateAddr, 0x20U, 0U);
        mem.MapRange(kAddr.SyncedPadP1Addr, 40U, 0U);

        mem.PutU32(kAddr.NetGameMgrPtr, kNetMgrAddr);
        mem.PutU32(kAddr.NetGameFlagMgrPtr, kNetFlagAddr);
        mem.PutU32(kAddr.NetGameErrMgrPtr, kNetErrAddr);
        mem.PutU32(kAddr.NetGameDataPtr, kNetDataAddr);
        mem.PutU32(kAddr.WipeMgrTopPtr, kWipeTopAddr);
        mem.PutU32(kAddr.PlayerMgrPtr, kPlayerMgrAddr);
        mem.PutU32(kNetMgrAddr + Off::kNetMgrState, kNetStateCoopActive);
        mem.PutU16(kAddr.SceneMgrStateAddr + Off::kSceneMgrCurrentId,
                   static_cast<uint16_t>(nsmb2_coop::Nsmb2SceneId::Course));
        mem.PutU16(kPlayerMgrAddr + Off::kPlayerMgrActiveMask, 0x0003U);
        for (uint32_t i = 0U; i < Off::kNetPacketSize; ++i) {
            mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + i, 0U);
        }

        Nsmb2P2PadSample p2Sample{};
        p2Sample.Port.Joined = true;
        p2Sample.Port.Connected = true;
        bool p1ReserveSrc = false;

        Nsmb2CoopHooks coop;
        coop.SetEnabled(true);
        coop.SetPort1SampleSource(
            [](void* ctx) noexcept -> Nsmb2P2PadSample {
                return *static_cast<const Nsmb2P2PadSample*>(ctx);
            },
            &p2Sample);
        coop.SetP1DpadUpSource(
            [](void* ctx) noexcept -> bool { return *static_cast<const bool*>(ctx); },
            &p1ReserveSrc);
        Require(coop.Update(mem) && coop.HooksPatched(), "Issue #3 2P Co-op Update patches hooks");

        std::array<uint32_t, 16> regs{};
        regs[13] = 0x0FFFF000U;
        regs[14] = 0x00222222U;
        StarboardCtr::TitleCheatGuestState st{regs.data()};
        uint32_t nextPc = 0U;

        const auto runCoopFrame = [&](float p1Sx, float p1Sy, uint32_t p1Hold, uint32_t p1Trig) {
            mem.PutU32(kAddr.SyncedPadP1Addr + 0x00U, std::bit_cast<uint32_t>(p1Sx));
            mem.PutU32(kAddr.SyncedPadP1Addr + 0x04U, std::bit_cast<uint32_t>(p1Sy));
            mem.PutU32(kAddr.SyncedPadP1Addr + 0x08U, p1Hold);
            mem.PutU32(kAddr.SyncedPadP1Addr + 0x0CU, p1Trig);
            mem.PutU32(kAddr.SyncedPadP1Addr + 0x10U, 0U);
            mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + Off::kPktOffReserveItem, 0U);
            mem.PutU8(kNetDataAddr + Off::kNetDataLocalPacket + Off::kPktOffBubble, 0U);
            Require(coop.ExecuteHook(kCoopMainLoopPreHookPc, st, mem, &nextPc), "Issue #3 Hook 1");
            regs[0] = kWipeTopAddr;
            Require(coop.ExecuteHook(kCoopMidFramePreHookPc, st, mem, &nextPc) &&
                        nextPc == kAddr.NetGameDataPackLocalPc,
                    "Issue #3 Hook 2");
            Require(coop.ExecuteHook(kCoopPackPacketPostPc, st, mem, &nextPc), "Issue #3 PackPost");
        };

        // 3a. StickUp: D-Pad Up on BOTH P1 & P2 passes through intact (zero Reserve drops!).
        coop.SetReserveItemTrigger(Nsmb2ReserveItemTrigger::StickUp);
        p1ReserveSrc = false;
        p2Sample.Port.Sideways = false;
        p2Sample.Port.GuestButtons = (1U << 6U); // P2 D-Pad Up
        p2Sample.Port.CirclePadX = 0;
        p2Sample.Port.CirclePadY = 0;
        p2Sample.R3Held = false;
        runCoopFrame(0.0F, 0.0F, kSeadBtnUp, kSeadBtnUp);
        Require(mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + Off::kPktOffReserveItem) == 0U &&
                    mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffReserveItem) == 0U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnUp) != 0U &&
                    (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & kSeadBtnUp) != 0U,
                "Issue #3 2P StickUp: D-Pad Up must NOT drop Reserve Item and must pass through for doors/pipes");

        // 3b. StickUp: Left Stick Up on P1 & P2 drops Reserve Item independently and strips Stick Up!
        p1ReserveSrc = true;
        p2Sample.Port.GuestButtons = (1U << 6U) | (1U << 30U); // D-Pad Up + Stick Up
        p2Sample.Port.CirclePadY = 140;
        runCoopFrame(0.0F, 0.90F, kSeadBtnUp | kSeadStickUp, kSeadBtnUp | kSeadStickUp);
        Require(mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + Off::kPktOffReserveItem) == 1U &&
                    mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffReserveItem) == 1U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadStickUp) == 0U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnUp) != 0U &&
                    std::bit_cast<float>(mem.GetU32(kAddr.SyncedPadP1Addr + 0x04U)) == 0.0F &&
                    (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & kSeadStickUp) == 0U &&
                    (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & kSeadBtnUp) != 0U &&
                    std::bit_cast<float>(mem.GetU32(kAddr.SyncedPadP2Addr + 0x04U)) == 0.0F,
                "Issue #3 2P StickUp: Stick Up drops P1/P2 Reserve Item and strips only StickUp while keeping D-Pad Up");

        // Release both triggers for clean edge reset.
        p1ReserveSrc = false;
        p2Sample.Port.GuestButtons = 0U;
        p2Sample.Port.CirclePadY = 0;
        runCoopFrame(0.0F, 0.0F, 0U, 0U);

        // 3c. Minus: P1 & P2 Minus drop Reserve Item independently and strip Select; D-Pad Up & Stick Up stay intact!
        coop.SetReserveItemTrigger(Nsmb2ReserveItemTrigger::Minus);
        p1ReserveSrc = true;
        p2Sample.Port.GuestButtons = (1U << 2U) | (1U << 6U) | (1U << 30U); // Select + D-Pad Up + Stick Up
        p2Sample.Port.CirclePadY = 140;
        runCoopFrame(0.0F, 0.90F, kSeadBtnSelect | kSeadBtnUp | kSeadStickUp,
                     kSeadBtnSelect | kSeadBtnUp | kSeadStickUp);
        Require(mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + Off::kPktOffReserveItem) == 1U &&
                    mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffReserveItem) == 1U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & kSeadBtnSelect) == 0U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & (kSeadBtnUp | kSeadStickUp)) ==
                        (kSeadBtnUp | kSeadStickUp) &&
                    (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & kSeadBtnSelect) == 0U &&
                    (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & (kSeadBtnUp | kSeadStickUp)) ==
                        (kSeadBtnUp | kSeadStickUp),
                "Issue #3 2P Minus: Minus drops Reserve Item and strips Select while keeping D-Pad Up & Stick Up");

        p1ReserveSrc = false;
        p2Sample.Port.GuestButtons = 0U;
        p2Sample.Port.CirclePadY = 0;
        runCoopFrame(0.0F, 0.0F, 0U, 0U);

        // 3d. R3: P1 (source) & P2 (sample.R3Held) drop Reserve Item independently; D-Pad Up & Stick Up stay intact!
        coop.SetReserveItemTrigger(Nsmb2ReserveItemTrigger::R3);
        p1ReserveSrc = true;
        p2Sample.Port.GuestButtons = (1U << 6U) | (1U << 30U);
        p2Sample.Port.CirclePadY = 140;
        p2Sample.R3Held = true;
        runCoopFrame(0.0F, 0.90F, kSeadBtnUp | kSeadStickUp, kSeadBtnUp | kSeadStickUp);
        Require(mem.GetU8(kNetDataAddr + Off::kNetDataP1Packet + Off::kPktOffReserveItem) == 1U &&
                    mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffReserveItem) == 1U &&
                    (mem.GetU32(kAddr.SyncedPadP1Addr + 0x08U) & (kSeadBtnUp | kSeadStickUp)) ==
                        (kSeadBtnUp | kSeadStickUp) &&
                    (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & (kSeadBtnUp | kSeadStickUp)) ==
                        (kSeadBtnUp | kSeadStickUp),
                "Issue #3 2P R3: R3 drops Reserve Item independently while preserving D-Pad Up & Stick Up");

        // 3e. P2 single sideways Joy-Con with StickUp setting still uses X and NEVER strips its movement Stick Up!
        p1ReserveSrc = false;
        p2Sample.R3Held = false;
        coop.SetReserveItemTrigger(Nsmb2ReserveItemTrigger::StickUp);
        p2Sample.Port.Sideways = true;
        p2Sample.Port.GuestButtons = (1U << 30U); // Sideways Stick Up (no X)
        p2Sample.Port.CirclePadY = 140;
        p2Sample.OwnSlotHid = 0U;
        runCoopFrame(0.0F, 0.0F, 0U, 0U);
        Require(mem.GetU8(kNetDataAddr + Off::kNetDataP2Packet + Off::kPktOffReserveItem) == 0U &&
                    (mem.GetU32(kAddr.SyncedPadP2Addr + 0x08U) & kSeadStickUp) != 0U &&
                    std::bit_cast<float>(mem.GetU32(kAddr.SyncedPadP2Addr + 0x04U)) > 0.8F,
                "Issue #3 2P sideways Joy-Con under StickUp setting must NOT drop on Stick Up and must keep Stick Up for doors");
    }
}

int main() {
    TestSignaturesAndProbing();
    TestHidTranslationAndStateMachine();
    TestEndToEndCoopHooks();
    TestAllTenBuildsCoopHooksEndToEnd();
    TestCoopUxFixesReserveReturnToMapAndP2Pause();
    TestDynamicCoopCamera();
    TestGameplayQolToggles();
    TestRealRegionalCodeBinsIfConfigured();
    Test2pOverlayAndRgba8Decoder();
    TestActive2pHotPathTrims();
    TestSingleJoyCon2pCoopEndToEnd();
    TestV014CameraDistanceSoloAndCoop();
    TestIssue3ReserveItemTriggerSoloAndCoop();

    if (gFailures != 0) {
        std::fprintf(stderr, "nsmb2_coop_tests: %d failure(s)\n", gFailures);
        return 1;
    }
    std::printf("nsmb2_coop_tests: PASS\n");
    return 0;
}
