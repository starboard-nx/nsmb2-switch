#pragma once

// NSMB U Deluxe-style Dynamic Couch Co-op Camera for New Super Mario Bros. 2.
//
// Features:
//   - Smoothly tracks the horizontal & vertical midpoint of active (alive,
//     non-bubbled, camera-trackable) P1 & P2 positions with gentle vertical
//     jump deadzone and asymmetric exponential damping (no jerks on jumps,
//     bubble transitions, or Classic <-> Dynamic toggling).
//   - Smooth zone-clamped dynamic zoom-out up to 1.45x (464.0 x 278.4 world
//     units vs native 320.0 x 192.0) when P1 & P2 spread apart, strictly
//     clamping zoom and all 4 camera edges inside NSMB2's effective zone bounds
//     (StageCamera + 0x2C..+0x38, post ScrollLimitMgr & SpecialBoundCtrl) so
//     out-of-bounds void/garbage tiles are never exposed and zone scroll limits
//     never break.
//   - Leader-safe edge guard when separation exceeds max zoom so the camera
//     leader stays safely framed while the trailing player gracefully triggers
//     NSMB2's native off-screen Co-op Bubble rescue.
//   - Automatic smooth suspension / yield back to native camera on solo play,
//     Classic setting, autoscrollers, boss/fixed-zoom arenas, flagpole/goal &
//     special zoom sequences, camera overrides/waves, pipes/doors/cutscenes
//     (EventMgr / WipeMgr), and single/zero active players (holding steady
//     while paused).
//   - Strict compare-before-write native StageCamera save/restore before each
//     frame's StageCamera::execute() so native scroll/zoom controllers never
//     fight dynamic overrides.
//
// Pure 7-bit ASCII, zero timed synthetic inputs, verified across all 10 global
// NSMB2 builds (5 Standard + 5 Gold/Special Edition).

#include "nsmb2_coop_signatures.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace StarboardTitle {
namespace nsmb2_coop {

struct Nsmb2CameraRect {
    float Left = 0.0F;
    float Bottom = 0.0F;
    float Right = 0.0F;
    float Top = 0.0F;

    [[nodiscard]] constexpr float Width() const noexcept { return Right - Left; }
    [[nodiscard]] constexpr float Height() const noexcept { return Top - Bottom; }
    [[nodiscard]] constexpr float CenterX() const noexcept { return 0.5F * (Left + Right); }
    [[nodiscard]] constexpr float CenterY() const noexcept { return 0.5F * (Bottom + Top); }

    [[nodiscard]] bool IsFiniteAndValid() const noexcept {
        return std::isfinite(Left) && std::isfinite(Bottom) &&
               std::isfinite(Right) && std::isfinite(Top) &&
               Right > Left && Top > Bottom;
    }
};

enum class Nsmb2DynamicCameraSuspendReason : uint8_t {
    None                 = 0,
    DisabledOrClassic    = 1,
    NotInCoopCourse      = 2,
    CameraInactive       = 3,
    Paused               = 4,
    BossOrFixedRoom      = 5,
    AutoScroller         = 6,
    GoalOrSpecialZoom    = 7,
    CameraOverride       = 8,
    EventOrCutscene      = 9,
    ScreenWipe           = 10,
    SingleOrNoPlayer     = 11,
    InvalidBounds        = 12,
};

struct Nsmb2CoopCameraTuning {
    // Native 1.0x StageCamera world viewport dimensions (5:3 = 400:240) and
    // true 16:9 widescreen visible world width (320 * (16/9) / (5/3) = 341.333u).
    static constexpr float kBaseViewWidth              = 320.0F;
    static constexpr float kWidescreenViewWidth        = 320.0F * (16.0F / 15.0F);
    static constexpr float kBaseViewHeight             = 192.0F;

    // Clean NSMB U Deluxe-style max dynamic zoom-out (464.0 x 278.4 world units;
    // keeps BgRenderer's 16x16 tile mesh safely below its 1000-tile/layer cap
    // even with 16:9 widescreen expansion).
    static constexpr float kMinZoom                    = 1.0F;
    static constexpr float kMaxDynamicZoom             = 1.45F;

    // Camera distance setting (Normal / Far / Very far): base zoom multiplier on
    // top of the native StageCamera zoom, in Solo AND 2P Co-op. Very far (1.28x,
    // 436.9 x 245.8 world units at 16:9) stays below kMaxDynamicZoom so 2P dynamic
    // zoom keeps headroom above it, and every value is still capped per zone by
    // ClampZoomToBounds (zone width / 341.333u, zone height / 192u), so a narrow
    // or short room simply keeps its native framing (zero out-of-bounds void).
    static constexpr float kDistanceZoomNormal         = 1.00F;
    static constexpr float kDistanceZoomFar            = 1.15F;
    static constexpr float kDistanceZoomVeryFar        = 1.28F;
    static constexpr float kDistanceActiveEpsilon      = 0.0005F;

    // Total horizontal & vertical edge comfort padding before zoom-out begins:
    //   X: 128u total (64u/side) -> zoom starts past 192u (12 tiles) apart
    //   Y:  76u total (38u/edge) -> normal jumps stay steady; vertical splits zoom out
    static constexpr float kHorizComfortPadding        = 128.0F;
    static constexpr float kVertComfortPadding         = 76.0F;

    // Vertical framing center above player feet (+Y is up in NSMB2 world space).
    static constexpr float kPlayerVerticalCenterOffset = 28.0F;
    static constexpr float kVertJumpDeadzone           = 20.0F;
    static constexpr float kLowerPlayerBottomMargin    = 24.0F;
    static constexpr float kVertSplitUpwardBiasMax     = 6.0F;

    // Leader-safe edge guard when player separation exceeds max zoomed view:
    // ensures the camera leader stays safely inside the screen so the trailing
    // player gracefully enters NSMB2's native off-screen Co-op Bubble rescue.
    static constexpr float kLeaderHorizEdgeGuard       = 40.0F;
    static constexpr float kLeaderVertEdgeGuard        = 32.0F;

    // 60 Hz exponential smoothing factors (silky, responsive, zero oscillation).
    static constexpr float kFollowXAlpha               = 0.14F;
    static constexpr float kFollowYAlpha               = 0.085F;
    static constexpr float kFollowYVerticalSplitAlpha  = 0.14F;
    static constexpr float kZoomOutAlpha               = 0.10F;
    static constexpr float kZoomInAlpha                = 0.060F;
    static constexpr float kLeaderBlendAlpha           = 0.10F;

    // Smooth ScrollLimitMgr bound damping within the same zone (prevents violent
    // half-screen vertical snaps when crossing W1-5 underwater U-pit or sub-zone
    // scroll limit triggers while hard-clamping inside ZoneBounds so void never shows).
    static constexpr float kBoundsFollowAlpha          = 0.085F;
    static constexpr float kBoundsMaxStepPerFrame      = 3.5F;

    // Gentle per-frame output slew caps (world units / zoom units per 60 Hz frame)
    // so simultaneous scroll-limit, leader-handoff, jump, or bubble events can never jolt.
    static constexpr float kMaxPanStepX                = 8.5F;
    static constexpr float kMaxPanStepY                = 5.5F;
    static constexpr float kMaxZoomStep                = 0.024F;

    // Gentle damped horizontal midpoint-velocity look-ahead (+/-24u, alpha=0.04).
    static constexpr float kLookAheadMaxX              = 24.0F;
    static constexpr float kLookAheadVelGain           = 8.0F;
    static constexpr float kLookAheadAlpha             = 0.04F;

    // Zone-clamped spring-back Right-Stick camera peek (works in Solo & 2P Co-op).
    static constexpr float kPeekMaxX                   = 64.0F;
    static constexpr float kPeekMaxY                   = 40.0F;
    static constexpr float kPeekDeadzone               = 0.22F;
    static constexpr float kPeekCurveExp               = 1.5F;
    static constexpr float kPeekPushAlpha              = 0.16F;
    static constexpr float kPeekReturnAlpha            = 0.12F;
    static constexpr float kPeekActiveEpsilon          = 0.15F;

    // Linear blend ramp per frame between native camera (0.0) and dynamic (1.0).
    static constexpr float kBlendInStep                = 0.06F;  // ~0.28s
    static constexpr float kBlendOutStep               = 0.045F; // ~0.37s smooth yield
    static constexpr float kYieldFollowAlpha           = 0.08F;
    static constexpr float kBlendActiveEpsilon         = 0.001F;

    // Discontinuity / zone-change detection thresholds (ignore small within-zone
    // ScrollLimit adjustments; snap only on genuine zone/pipe/area teleports!).
    static constexpr float kZoneBoundsJumpThreshold    = 96.0F;
    static constexpr float kNativeTeleportThreshold    = 160.0F;
};

struct Nsmb2DynamicCameraInput {
    bool CoopCourseActive = false;
    bool CourseActive = false;     // True in ANY ScCourse (Solo or 2P Co-op) for R-Stick peek & narrow-room centering
    bool DynamicSettingEnabled = true;
    // Camera distance setting multiplier (1.00 Normal, 1.15 Far, 1.28 Very far).
    float DistanceZoom = 1.0F;
    uint32_t StageCameraAddr = 0U;
    bool CameraActive = false;

    // Right-stick camera peek input normalized to [-1..+1] (combined P1/P2; +Y = up).
    float PeekStickX = 0.0F;
    float PeekStickY = 0.0F;

    // Suspension / special-state flags read directly from native NSMB2 singletons.
    bool Paused = false;           // AreaTask + 0x35 == 1
    bool AreaClosingOrEvent = false; // AreaTask + 0x35 >= 2
    bool BossOrFixedRoom = false;  // AreaTask + 0x34 == 1
    bool AutoScrollActive = false; // AutoScrollCtrl +0x0C && (+0x0D || +0x0E)
    bool GoalOrSpecialZoom = false; // ZoneSettings +0x1C != 0 || (*[+0x20]+0x04) != 0 || SharedFlag != 0
    bool ZoneTransitioning = false; // ZoneSettings +0x18 > 1
    bool CameraOverrideActive = false; // StageCamera +0xD8 overrideZoom/pos/wave
    bool EventMgrActive = false;   // *[EventMgrPtr] + 0x20 != 0
    bool ScreenWipeActive = false; // WipeMgrTop or WipeMgrBottom fader state != 3

    // Native StageCamera frame output (prior to our dynamic override).
    float NativeZoom = 1.0F;
    float ZoneMaxZoom = 1.0F;
    Nsmb2CameraRect ZoneBounds{};      // [StageCamera + 0xB8] + 0x00..+0x0C (ScrollLimitMgr full zone)
    Nsmb2CameraRect EffectiveBounds{}; // StageCamera + 0x2C..+0x38
    Nsmb2CameraRect NativeRect{};      // StageCamera + 0x3C..+0x48

    // Live player positions & trackability (active, alive, unbubbled, camState not 1/3).
    bool P1Trackable = false;
    bool P2Trackable = false;
    bool P1IsLeader = true;
    bool P2IsLeader = false;
    float P1X = 0.0F;
    float P1Y = 0.0F;
    float P2X = 0.0F;
    float P2Y = 0.0F;
};

struct Nsmb2DynamicCameraOutput {
    bool Active = false;     // True while dynamic camera is contributing (blend > epsilon)
    bool ApplyWrite = false; // True when StageCamera should be overwritten with Rect/Zoom
    float Zoom = 1.0F;
    Nsmb2CameraRect Rect{};
    float PrevZoom = 1.0F;
    Nsmb2CameraRect PrevRect{};
    float BlendWeight = 0.0F;
    float TargetZoom = 1.0F;
    float MaxZoneZoom = 1.0F;
    // True when only the camera distance is applied (Solo, Classic, or one player
    // bubbled): NSMB2's own camera center is kept and only the zoom widens.
    bool DistanceOnly = false;
    Nsmb2DynamicCameraSuspendReason SuspendReason = Nsmb2DynamicCameraSuspendReason::None;
};

class Nsmb2DynamicCoopCamera {
  public:
    using Tuning = Nsmb2CoopCameraTuning;

    void Reset() noexcept {
        mInitialized = false;
        mHasPrevOutput = false;
        mLastStageCameraAddr = 0U;
        mLastZoneBounds = {};
        mSmoothBounds = {};
        mLastNativeCx = 0.0F;
        mLastNativeCy = 0.0F;
        mSmoothCx = 0.0F;
        mSmoothCy = 0.0F;
        mTargetVertAnchor = 0.0F;
        mLeaderWeight = 0.0F;
        mPrevMidX = 0.0F;
        mHasPrevMidX = false;
        mLookAheadX = 0.0F;
        mPeekX = 0.0F;
        mPeekY = 0.0F;
        mSmoothZoom = 1.0F;
        mBlend = 0.0F;
        mPrevOutZoom = 1.0F;
        mPrevOutRect = {};
        mSavedNative = {};
    }

    [[nodiscard]] bool HasSavedNativeState() const noexcept {
        return mSavedNative.Valid;
    }

    [[nodiscard]] float CurrentBlend() const noexcept { return mBlend; }
    [[nodiscard]] float CurrentZoom() const noexcept { return mSmoothZoom; }
    [[nodiscard]] float CurrentPeekX() const noexcept { return mPeekX; }
    [[nodiscard]] float CurrentPeekY() const noexcept { return mPeekY; }
    [[nodiscard]] float CurrentLookAheadX() const noexcept { return mLookAheadX; }

    // Maps the camera_distance setting index (0 Normal, 1 Far, 2 Very far) to its
    // base zoom multiplier; any other index falls back to Normal.
    [[nodiscard]] static constexpr float DistanceZoomForSetting(uint8_t index) noexcept {
        return index == 1U ? Tuning::kDistanceZoomFar
                           : (index == 2U ? Tuning::kDistanceZoomVeryFar : Tuning::kDistanceZoomNormal);
    }

    [[nodiscard]] static float SanitizeDistanceZoom(float distanceZoom) noexcept {
        if (!std::isfinite(distanceZoom)) {
            return Tuning::kDistanceZoomNormal;
        }
        return std::clamp(distanceZoom, Tuning::kDistanceZoomNormal, Tuning::kDistanceZoomVeryFar);
    }

    [[nodiscard]] static float ClampZoomToBounds(float desiredZoom,
                                                 float nativeZoom,
                                                 const Nsmb2CameraRect& bounds) noexcept {
        const float minAllowed =
            (std::isfinite(nativeZoom) && nativeZoom > 0.1F) ? nativeZoom : Tuning::kMinZoom;
        if (!bounds.IsFiniteAndValid()) {
            return minAllowed;
        }
        // Use true 16:9 visible width (341.333u) so zooming out never exposes
        // left/right out-of-bounds black void on 16:9 Switch displays.
        const float maxZoomX = bounds.Width() / Tuning::kWidescreenViewWidth;
        const float maxZoomY = bounds.Height() / Tuning::kBaseViewHeight;
        const float maxZoneZoom = std::min(maxZoomX, maxZoomY);
        const float cap = std::max(minAllowed, std::min(Tuning::kMaxDynamicZoom, maxZoneZoom));
        const float clamped = std::clamp(desiredZoom, minAllowed, cap);
        return std::isfinite(clamped) ? clamped : minAllowed;
    }

    [[nodiscard]] static Nsmb2CameraRect BuildClampedRect(float cx,
                                                          float cy,
                                                          float zoom,
                                                          const Nsmb2CameraRect& bounds) noexcept {
        const float halfW = 0.5F * Tuning::kBaseViewWidth * zoom;
        const float wideHalfW = 0.5F * Tuning::kWidescreenViewWidth * zoom;
        const float halfH = 0.5F * Tuning::kBaseViewHeight * zoom;
        float clampedCx = cx;
        float clampedCy = cy;
        if (bounds.IsFiniteAndValid()) {
            const float bw = bounds.Width();
            const float bh = bounds.Height();
            // Clamp X against the true 16:9 visible half-width; when a room is
            // narrower than 341.333u * zoom (e.g. W1-Tower secret room), center
            // horizontally cleanly instead of pinning to one edge with void!
            if (bw >= 2.0F * wideHalfW) {
                clampedCx = std::clamp(clampedCx, bounds.Left + wideHalfW, bounds.Right - wideHalfW);
            } else {
                clampedCx = bounds.CenterX();
            }
            if (bh >= 2.0F * halfH) {
                clampedCy = std::clamp(clampedCy, bounds.Bottom + halfH, bounds.Top - halfH);
            } else {
                clampedCy = bounds.CenterY();
            }
        }
        return {clampedCx - halfW, clampedCy - halfH, clampedCx + halfW, clampedCy + halfH};
    }

    // Evaluates radial deadzone + ^1.5 response curve for Right-Stick camera peek.
    static void ComputePeekTarget(float rawX, float rawY, float& outTargetX, float& outTargetY) noexcept {
        outTargetX = 0.0F;
        outTargetY = 0.0F;
        if (!std::isfinite(rawX) || !std::isfinite(rawY)) {
            return;
        }
        const float sx = std::clamp(rawX, -1.0F, 1.0F);
        const float sy = std::clamp(rawY, -1.0F, 1.0F);
        const float mag = std::hypot(sx, sy);
        if (mag <= Tuning::kPeekDeadzone) {
            return;
        }
        const float norm = std::clamp((mag - Tuning::kPeekDeadzone) / (1.0F - Tuning::kPeekDeadzone), 0.0F, 1.0F);
        const float shaped = std::pow(norm, Tuning::kPeekCurveExp);
        const float invMag = 1.0F / mag;
        outTargetX = (sx * invMag) * shaped * Tuning::kPeekMaxX;
        outTargetY = (sy * invMag) * shaped * Tuning::kPeekMaxY;
    }

    [[nodiscard]] Nsmb2DynamicCameraOutput Step(const Nsmb2DynamicCameraInput& in) noexcept {
        Nsmb2DynamicCameraOutput out{};
        out.Zoom = (std::isfinite(in.NativeZoom) && in.NativeZoom > 0.1F) ? in.NativeZoom : 1.0F;
        out.Rect = in.NativeRect;
        out.PrevZoom = out.Zoom;
        out.PrevRect = in.NativeRect;
        out.TargetZoom = out.Zoom;

        const bool anyCourse = in.CoopCourseActive || in.CourseActive;
        if (!anyCourse) {
            Reset();
            out.SuspendReason = Nsmb2DynamicCameraSuspendReason::NotInCoopCourse;
            return out;
        }
        if (!in.NativeRect.IsFiniteAndValid() || !in.EffectiveBounds.IsFiniteAndValid() ||
            !std::isfinite(in.NativeZoom) || in.NativeZoom < 0.1F || in.NativeZoom > 4.0F) {
            Reset();
            out.SuspendReason = Nsmb2DynamicCameraSuspendReason::InvalidBounds;
            return out;
        }
        if (!in.CameraActive) {
            // Preserve smoother across temporary camera freeze when paused/frozen; do not write.
            out.SuspendReason = Nsmb2DynamicCameraSuspendReason::CameraInactive;
            return out;
        }

        const float nativeCx = in.NativeRect.CenterX();
        const float nativeCy = in.NativeRect.CenterY();
        // Previous frame's native center (for camera-distance ride-along below).
        const bool hadPrevNative = mInitialized;
        const float prevNativeCx = mLastNativeCx;
        const float prevNativeCy = mLastNativeCy;

        // Detect genuine stage reload, zone change, or sudden camera teleport
        // (e.g. pipe warp / respawn) and snap internal state to native camera so
        // we never pan across zones, while ignoring minor within-zone ScrollLimit
        // adjustments that must glide smoothly instead of snapping mBlend to 0!
        const bool zoneBoundsDisjoint =
            in.ZoneBounds.IsFiniteAndValid() && mLastZoneBounds.IsFiniteAndValid() &&
            (in.ZoneBounds.Right <= mLastZoneBounds.Left ||
             in.ZoneBounds.Left >= mLastZoneBounds.Right ||
             in.ZoneBounds.Top <= mLastZoneBounds.Bottom ||
             in.ZoneBounds.Bottom >= mLastZoneBounds.Top);
        const bool bothPlayersFinite =
            in.P1Trackable && in.P2Trackable &&
            std::isfinite(in.P1X) && std::isfinite(in.P1Y) &&
            std::isfinite(in.P2X) && std::isfinite(in.P2Y);
        const bool playersStayedLocal =
            (bothPlayersFinite && mHasPrevMidX &&
             std::fabs(0.5F * (in.P1X + in.P2X) - mPrevMidX) < Tuning::kNativeTeleportThreshold &&
             std::fabs(0.5F * (in.P1Y + in.P2Y) - mPrevMidY) < Tuning::kNativeTeleportThreshold) ||
            (mHasPrevOutput && !in.ScreenWipeActive &&
             ((in.P1Trackable && std::isfinite(in.P1X) && std::isfinite(in.P1Y) &&
               std::fabs(in.P1X - mPrevOutRect.CenterX()) <=
                   0.5F * mPrevOutRect.Width() + Tuning::kNativeTeleportThreshold &&
               std::fabs(in.P1Y - mPrevOutRect.CenterY()) <=
                   0.5F * mPrevOutRect.Height() + Tuning::kNativeTeleportThreshold) ||
              (in.P2Trackable && std::isfinite(in.P2X) && std::isfinite(in.P2Y) &&
               std::fabs(in.P2X - mPrevOutRect.CenterX()) <=
                   0.5F * mPrevOutRect.Width() + Tuning::kNativeTeleportThreshold &&
               std::fabs(in.P2Y - mPrevOutRect.CenterY()) <=
                   0.5F * mPrevOutRect.Height() + Tuning::kNativeTeleportThreshold)));
        const bool nativeTeleported =
            !playersStayedLocal &&
            (std::fabs(nativeCx - mLastNativeCx) > Tuning::kNativeTeleportThreshold ||
             std::fabs(nativeCy - mLastNativeCy) > Tuning::kNativeTeleportThreshold);

        const bool zoneChanged =
            !mInitialized ||
            in.StageCameraAddr != mLastStageCameraAddr ||
            zoneBoundsDisjoint ||
            (in.ZoneBounds.IsFiniteAndValid() && mLastZoneBounds.IsFiniteAndValid() &&
             (std::fabs(in.ZoneBounds.Left - mLastZoneBounds.Left) > Tuning::kZoneBoundsJumpThreshold ||
              std::fabs(in.ZoneBounds.Bottom - mLastZoneBounds.Bottom) > Tuning::kZoneBoundsJumpThreshold ||
              std::fabs(in.ZoneBounds.Right - mLastZoneBounds.Right) > Tuning::kZoneBoundsJumpThreshold ||
              std::fabs(in.ZoneBounds.Top - mLastZoneBounds.Top) > Tuning::kZoneBoundsJumpThreshold)) ||
            nativeTeleported;

        const auto stepBoundEdge = [](float cur, float target) noexcept -> float {
            const float delta = (target - cur) * Tuning::kBoundsFollowAlpha;
            const float clampedDelta =
                std::clamp(delta, -Tuning::kBoundsMaxStepPerFrame, Tuning::kBoundsMaxStepPerFrame);
            if (std::fabs(target - cur) <= 0.05F) {
                return target;
            }
            return cur + clampedDelta;
        };

        if (zoneChanged) {
            mInitialized = true;
            mHasPrevOutput = false;
            mLastStageCameraAddr = in.StageCameraAddr;
            mLastZoneBounds = in.ZoneBounds;
            mSmoothBounds = in.EffectiveBounds;
            mLastNativeCx = nativeCx;
            mLastNativeCy = nativeCy;
            mSmoothCx = nativeCx;
            mSmoothCy = nativeCy;
            mTargetVertAnchor = nativeCy;
            mLeaderWeight = (in.P2IsLeader && !in.P1IsLeader) ? 1.0F : 0.0F;
            mPrevMidX = nativeCx;
            mPrevMidY = nativeCy;
            mHasPrevMidX = false;
            mLookAheadX = 0.0F;
            mPeekX = 0.0F;
            mPeekY = 0.0F;
            mSmoothZoom = in.NativeZoom;
            mBlend = 0.0F;
        } else {
            mLastZoneBounds = in.ZoneBounds;
            mLastNativeCx = nativeCx;
            mLastNativeCy = nativeCy;
            if (!mSmoothBounds.IsFiniteAndValid() || in.ScreenWipeActive) {
                mSmoothBounds = in.EffectiveBounds;
            } else if (!in.Paused) {
                // Smoothly damp ScrollLimitMgr bound transitions within the same zone
                // while ALWAYS hard-clamping inside ZoneBounds so out-of-bounds void
                // can never be exposed!
                Nsmb2CameraRect nextBounds{
                    stepBoundEdge(mSmoothBounds.Left, in.EffectiveBounds.Left),
                    stepBoundEdge(mSmoothBounds.Bottom, in.EffectiveBounds.Bottom),
                    stepBoundEdge(mSmoothBounds.Right, in.EffectiveBounds.Right),
                    stepBoundEdge(mSmoothBounds.Top, in.EffectiveBounds.Top),
                };
                if (in.ZoneBounds.IsFiniteAndValid()) {
                    nextBounds.Left = std::max(nextBounds.Left, in.ZoneBounds.Left);
                    nextBounds.Bottom = std::max(nextBounds.Bottom, in.ZoneBounds.Bottom);
                    nextBounds.Right = std::min(nextBounds.Right, in.ZoneBounds.Right);
                    nextBounds.Top = std::min(nextBounds.Top, in.ZoneBounds.Top);
                }
                mSmoothBounds = nextBounds.IsFiniteAndValid() ? nextBounds : in.EffectiveBounds;
            }
        }

        const Nsmb2CameraRect& activeBounds =
            mSmoothBounds.IsFiniteAndValid() ? mSmoothBounds : in.EffectiveBounds;
        const float maxZoneZoom = std::min(activeBounds.Width() / Tuning::kWidescreenViewWidth,
                                           activeBounds.Height() / Tuning::kBaseViewHeight);
        out.MaxZoneZoom = maxZoneZoom;

        // While Course Pause menu is open, hold the exact current dynamic framing
        // steady so opening Pause never drifts or snaps the camera.
        if (in.Paused) {
            out.SuspendReason = Nsmb2DynamicCameraSuspendReason::Paused;
            if ((mBlend > Tuning::kBlendActiveEpsilon ||
                 std::fabs(mPeekX) > Tuning::kPeekActiveEpsilon ||
                 std::fabs(mPeekY) > Tuning::kPeekActiveEpsilon) && mHasPrevOutput) {
                out.Active = true;
                out.ApplyWrite = true;
                out.BlendWeight = mBlend;
                out.Zoom = mPrevOutZoom;
                out.Rect = mPrevOutRect;
                out.PrevZoom = mPrevOutZoom;
                out.PrevRect = mPrevOutRect;
                out.TargetZoom = mPrevOutZoom;
            }
            return out;
        }

        // Hard camera suspension conditions that disable BOTH dynamic co-op zoom
        // and Right-Stick peek (autoscroll, boss/fixed room, goal, wipe, override, event).
        Nsmb2DynamicCameraSuspendReason hardSuspend = Nsmb2DynamicCameraSuspendReason::None;
        if (in.BossOrFixedRoom) {
            hardSuspend = Nsmb2DynamicCameraSuspendReason::BossOrFixedRoom;
        } else if (in.AutoScrollActive) {
            hardSuspend = Nsmb2DynamicCameraSuspendReason::AutoScroller;
        } else if (in.GoalOrSpecialZoom || in.ZoneTransitioning) {
            hardSuspend = Nsmb2DynamicCameraSuspendReason::GoalOrSpecialZoom;
        } else if (in.CameraOverrideActive) {
            hardSuspend = Nsmb2DynamicCameraSuspendReason::CameraOverride;
        } else if (in.ScreenWipeActive) {
            hardSuspend = Nsmb2DynamicCameraSuspendReason::ScreenWipe;
        } else if (in.AreaClosingOrEvent || in.EventMgrActive) {
            hardSuspend = Nsmb2DynamicCameraSuspendReason::EventOrCutscene;
        }

        // Right-Stick course camera panning is disabled (matching NSMBUD's
        // automatic course camera framing; keeps 2P dynamic midpoint/zoom and
        // 16:9 narrow-room horizontal centering untouched).
        mPeekX = 0.0F;
        mPeekY = 0.0F;
        const bool peekActive = false;

        // Classify whether 2P dynamic midpoint/zoom is active or yielding to native.
        Nsmb2DynamicCameraSuspendReason suspend = hardSuspend;
        if (suspend == Nsmb2DynamicCameraSuspendReason::None) {
            if (!in.CoopCourseActive) {
                suspend = Nsmb2DynamicCameraSuspendReason::NotInCoopCourse;
            } else if (!in.DynamicSettingEnabled) {
                suspend = Nsmb2DynamicCameraSuspendReason::DisabledOrClassic;
            } else if (!in.P1Trackable || !in.P2Trackable ||
                       !std::isfinite(in.P1X) || !std::isfinite(in.P1Y) ||
                       !std::isfinite(in.P2X) || !std::isfinite(in.P2Y)) {
                suspend = Nsmb2DynamicCameraSuspendReason::SingleOrNoPlayer;
            }
        }
        out.SuspendReason = suspend;

        // Camera distance (Normal / Far / Very far). In 2P dynamic mode it is the
        // zoom floor; without the 2P midpoint (Solo, Classic, one player bubbled)
        // it widens NSMB2's own camera around its own center. Hard suspensions
        // (boss / fixed-zoom room, autoscroll, goal / special zoom, override, wipe,
        // event) still yield smoothly back to the native camera.
        const float distanceZoom = SanitizeDistanceZoom(in.DistanceZoom);
        const bool distanceWanted =
            distanceZoom > Tuning::kDistanceZoomNormal + Tuning::kDistanceActiveEpsilon;
        const float distanceFloorZoom = in.NativeZoom * distanceZoom;
        const bool distanceOnly =
            distanceWanted && hardSuspend == Nsmb2DynamicCameraSuspendReason::None &&
            (suspend == Nsmb2DynamicCameraSuspendReason::NotInCoopCourse ||
             suspend == Nsmb2DynamicCameraSuspendReason::DisabledOrClassic ||
             suspend == Nsmb2DynamicCameraSuspendReason::SingleOrNoPlayer);
        out.DistanceOnly = distanceOnly;

        // Continuously smoothed leader weight (0.0 = P1 leads, 1.0 = P2 leads)
        // so leader handoffs in 2P co-op glide smoothly with zero discontinuous jumps.
        if (in.P1Trackable && in.P2Trackable) {
            const float targetLeaderWeight = (in.P2IsLeader && !in.P1IsLeader) ? 1.0F : 0.0F;
            mLeaderWeight += (targetLeaderWeight - mLeaderWeight) * Tuning::kLeaderBlendAlpha;
        } else if (in.P1Trackable) {
            mLeaderWeight = 0.0F;
        } else if (in.P2Trackable) {
            mLeaderWeight = 1.0F;
        }

        // Leader-safe guard helper (prevents dynamic midpoint from pushing the
        // camera leader past the screen edge while gliding continuously on handoffs!).
        const auto clampToLeaderSafe = [&](float& ioCx, float& ioCy, float zoom) noexcept {
            const float halfW = 0.5F * Tuning::kBaseViewWidth * zoom;
            const float halfH = 0.5F * Tuning::kBaseViewHeight * zoom;
            const float maxOffX = std::max(0.0F, halfW - Tuning::kLeaderHorizEdgeGuard);
            const float maxOffY = std::max(0.0F, halfH - Tuning::kLeaderVertEdgeGuard);
            bool hasLeader = false;
            float leaderX = ioCx;
            float leaderY = ioCy;
            if (in.P1Trackable && in.P2Trackable) {
                leaderX = in.P1X + (in.P2X - in.P1X) * mLeaderWeight;
                leaderY = (in.P1Y + (in.P2Y - in.P1Y) * mLeaderWeight) +
                          Tuning::kPlayerVerticalCenterOffset;
                hasLeader = true;
            } else if (in.P1Trackable) {
                leaderX = in.P1X;
                leaderY = in.P1Y + Tuning::kPlayerVerticalCenterOffset;
                hasLeader = true;
            } else if (in.P2Trackable) {
                leaderX = in.P2X;
                leaderY = in.P2Y + Tuning::kPlayerVerticalCenterOffset;
                hasLeader = true;
            }
            if (hasLeader && std::isfinite(leaderX) && std::isfinite(leaderY)) {
                ioCx = std::clamp(ioCx, leaderX - maxOffX, leaderX + maxOffX);
                ioCy = std::clamp(ioCy, leaderY - maxOffY, leaderY + maxOffY);
            }
        };

        const auto stepSmoothZoomToward = [&](float targetZoom) noexcept {
            // Asymmetric zoom smoothing with per-frame slew cap: open up crisply
            // when spreading apart, ease gently back in, zero abrupt snaps!
            const float zoomAlpha =
                (targetZoom >= mSmoothZoom) ? Tuning::kZoomOutAlpha : Tuning::kZoomInAlpha;
            const float zoomDelta = std::clamp((targetZoom - mSmoothZoom) * zoomAlpha,
                                               -Tuning::kMaxZoomStep, Tuning::kMaxZoomStep);
            mSmoothZoom = ClampZoomToBounds(mSmoothZoom + zoomDelta, in.NativeZoom, activeBounds);
        };

        if (suspend == Nsmb2DynamicCameraSuspendReason::None || distanceOnly) {
            // Fresh ramp-in from rest: seed directly at native camera so frame 0 has zero pop!
            // (The blend weight alone ramps the camera distance in, so the distance zoom is
            // seeded at its zone-clamped target.)
            if (mBlend <= Tuning::kBlendActiveEpsilon) {
                mSmoothCx = nativeCx;
                mSmoothCy = nativeCy;
                mTargetVertAnchor = nativeCy;
                mSmoothZoom = distanceWanted
                    ? ClampZoomToBounds(distanceFloorZoom, in.NativeZoom, activeBounds)
                    : in.NativeZoom;
                mHasPrevMidX = false;
                mLookAheadX = 0.0F;
                mLeaderWeight = (in.P2IsLeader && !in.P1IsLeader) ? 1.0F : 0.0F;
            }
            mBlend = std::min(1.0F, mBlend + Tuning::kBlendInStep);
        }

        if (distanceOnly) {
            const float targetZoom = ClampZoomToBounds(distanceFloorZoom, in.NativeZoom, activeBounds);
            out.TargetZoom = targetZoom;
            stepSmoothZoomToward(targetZoom);
            // Ride along with NSMB2's own camera exactly (so the player is framed just
            // like the native camera frames them), easing out any offset left over from
            // the 2P midpoint (e.g. P2 just got bubbled) with the usual pan caps.
            if (hadPrevNative && !zoneChanged) {
                mSmoothCx += nativeCx - prevNativeCx;
                mSmoothCy += nativeCy - prevNativeCy;
            }
            mSmoothCx += std::clamp((nativeCx - mSmoothCx) * Tuning::kFollowXAlpha,
                                    -Tuning::kMaxPanStepX, Tuning::kMaxPanStepX);
            mSmoothCy += std::clamp((nativeCy - mSmoothCy) * Tuning::kFollowYVerticalSplitAlpha,
                                    -Tuning::kMaxPanStepY, Tuning::kMaxPanStepY);
            mTargetVertAnchor = mSmoothCy;
            mHasPrevMidX = false;
            mLookAheadX += (0.0F - mLookAheadX) * Tuning::kYieldFollowAlpha;
        } else if (suspend == Nsmb2DynamicCameraSuspendReason::None) {
            const float dx = std::fabs(in.P1X - in.P2X);
            const float dy = std::fabs(in.P1Y - in.P2Y);
            const float reqZoomX = (dx + Tuning::kHorizComfortPadding) / Tuning::kBaseViewWidth;
            const float reqZoomY = (dy + Tuning::kVertComfortPadding) / Tuning::kBaseViewHeight;
            // The camera distance is the floor: P1 & P2 start wider and still zoom
            // out further (up to the zone-safe kMaxDynamicZoom) when they separate.
            const float rawDesiredZoom =
                std::max(std::max(in.NativeZoom, distanceFloorZoom), std::max(reqZoomX, reqZoomY));
            const float targetZoom = ClampZoomToBounds(rawDesiredZoom, in.NativeZoom, activeBounds);
            out.TargetZoom = targetZoom;
            stepSmoothZoomToward(targetZoom);

            // Horizontal midpoint + gentle damped midpoint-velocity look-ahead (+/-24u, alpha=0.04).
            const float rawMidX = 0.5F * (in.P1X + in.P2X);
            if (mHasPrevMidX) {
                const float velX = std::clamp(rawMidX - mPrevMidX, -6.0F, 6.0F);
                const float desiredLook = std::clamp(velX * Tuning::kLookAheadVelGain,
                                                     -Tuning::kLookAheadMaxX,
                                                     Tuning::kLookAheadMaxX);
                mLookAheadX += (desiredLook - mLookAheadX) * Tuning::kLookAheadAlpha;
            } else {
                mLookAheadX = 0.0F;
            }
            mPrevMidX = rawMidX;
            mPrevMidY = 0.5F * (in.P1Y + in.P2Y);
            mHasPrevMidX = true;

            float targetCx = rawMidX + mLookAheadX;
            const float rawMidY =
                0.5F * (in.P1Y + in.P2Y) + Tuning::kPlayerVerticalCenterOffset;

            const float curHalfH = 0.5F * Tuning::kBaseViewHeight * mSmoothZoom;
            const float minPlayerY = std::min(in.P1Y, in.P2Y);
            const float maxPlayerY = std::max(in.P1Y, in.P2Y);
            // Head-aware vertical deadzone: check maxPlayerY + 28.0F (top of Mario/Luigi's head!).
            const float maxPlayerHeadY = maxPlayerY + Tuning::kPlayerVerticalCenterOffset;
            const bool playerNearVertEdge =
                (minPlayerY < (mSmoothCy - curHalfH + Tuning::kLeaderVertEdgeGuard)) ||
                (maxPlayerHeadY > (mSmoothCy + curHalfH - Tuning::kLeaderVertEdgeGuard));

            // Replicate NSMB2's native StageCamera ground-locked vertical feel:
            // when players are at similar elevations (dy <= 24u) and safely away
            // from the top/bottom edges, smoothly anchor vertical baseline to
            // NSMB2's native ground-locked nativeCy so ordinary jumps never bob
            // the camera; smoothly cross-fade to player vertical midpoint as dy
            // widens into a vertical split or when either player nears an edge!
            const bool verticalSplit = (dy > 48.0F);
            const float vertSplitT = std::clamp((dy - 24.0F) / 48.0F, 0.0F, 1.0F);
            const float vertSplitSmooth = vertSplitT * vertSplitT * (3.0F - 2.0F * vertSplitT);
            const float blendedVertGoal = nativeCy + (rawMidY - nativeCy) * vertSplitSmooth;
            if (playerNearVertEdge || verticalSplit) {
                mTargetVertAnchor = rawMidY;
            } else if (std::fabs(blendedVertGoal - mTargetVertAnchor) > Tuning::kVertJumpDeadzone) {
                mTargetVertAnchor = blendedVertGoal;
            } else if (dy <= 24.0F) {
                // Gently track native ground-locked camera drift when landing on a new platform.
                mTargetVertAnchor += (nativeCy - mTargetVertAnchor) * 0.08F;
            }
            float targetCy = mTargetVertAnchor;
            if (verticalSplit) {
                // Slight upward framing bias during vertical splits while strictly
                // keeping the lower player at >= bottom + 24u!
                const float splitFrac = std::clamp((dy - 48.0F) / 96.0F, 0.0F, 1.0F);
                targetCy += Tuning::kVertSplitUpwardBiasMax * splitFrac;
                if (curHalfH > Tuning::kLowerPlayerBottomMargin) {
                    const float maxCyForLower = minPlayerY + curHalfH - Tuning::kLowerPlayerBottomMargin;
                    targetCy = std::min(targetCy, maxCyForLower);
                }
            }

            // Leader-safe edge guard when player separation exceeds the zoomed viewport.
            clampToLeaderSafe(targetCx, targetCy, mSmoothZoom);

            // Clamp targets to smoothed 16:9 effective bounds BEFORE damping so walls never build lag.
            const Nsmb2CameraRect clampedTarget =
                BuildClampedRect(targetCx, targetCy, mSmoothZoom, activeBounds);
            const float followYAlpha = (verticalSplit || playerNearVertEdge)
                ? Tuning::kFollowYVerticalSplitAlpha
                : Tuning::kFollowYAlpha;
            const float dxStep = std::clamp((clampedTarget.CenterX() - mSmoothCx) * Tuning::kFollowXAlpha,
                                            -Tuning::kMaxPanStepX, Tuning::kMaxPanStepX);
            const float dyStep = std::clamp((clampedTarget.CenterY() - mSmoothCy) * followYAlpha,
                                            -Tuning::kMaxPanStepY, Tuning::kMaxPanStepY);
            mSmoothCx += dxStep;
            mSmoothCy += dyStep;
        } else {
            // Smoothly yield 2P dynamic blend back to native camera.
            mLookAheadX += (0.0F - mLookAheadX) * Tuning::kYieldFollowAlpha;
            mHasPrevMidX = false;
            if (in.ScreenWipeActive) {
                mBlend = 0.0F;
                mLookAheadX = 0.0F;
            } else {
                mBlend = std::max(0.0F, mBlend - Tuning::kBlendOutStep);
            }
            out.TargetZoom = in.NativeZoom;
            if (mBlend <= Tuning::kBlendActiveEpsilon) {
                mBlend = 0.0F;
                mSmoothCx = nativeCx;
                mSmoothCy = nativeCy;
                mTargetVertAnchor = nativeCy;
                mSmoothZoom = in.NativeZoom;

                // Even when 2P dynamic zoom is inactive (Solo play, Classic setting,
                // or 1 player bubbled), apply 16:9 narrow-room horizontal centering
                // (fixes W1-Tower secret room void!).
                const bool narrowRoomNeedsCenter =
                    hardSuspend == Nsmb2DynamicCameraSuspendReason::None &&
                    in.EffectiveBounds.Width() < Tuning::kWidescreenViewWidth * in.NativeZoom &&
                    std::fabs(nativeCx - in.EffectiveBounds.CenterX()) > 0.5F;
                if (peekActive || narrowRoomNeedsCenter) {
                    float soloCx = nativeCx + mPeekX;
                    float soloCy = nativeCy + mPeekY;
                    if (peekActive) {
                        clampToLeaderSafe(soloCx, soloCy, in.NativeZoom);
                    }
                    const Nsmb2CameraRect soloRect =
                        BuildClampedRect(soloCx, soloCy, in.NativeZoom, in.EffectiveBounds);
                    out.Active = true;
                    out.ApplyWrite = true;
                    out.BlendWeight = peekActive ? 1.0F : 0.0F;
                    out.Zoom = in.NativeZoom;
                    out.Rect = soloRect;
                    out.PrevZoom = mHasPrevOutput ? mPrevOutZoom : in.NativeZoom;
                    out.PrevRect = mHasPrevOutput ? mPrevOutRect : in.NativeRect;
                    mPrevOutZoom = out.Zoom;
                    mPrevOutRect = soloRect;
                    mHasPrevOutput = true;
                    return out;
                }
                mHasPrevOutput = false;
                return out;
            }
            mSmoothCx += (nativeCx - mSmoothCx) * Tuning::kYieldFollowAlpha;
            mSmoothCy += (nativeCy - mSmoothCy) * Tuning::kYieldFollowAlpha;
            mSmoothZoom += (in.NativeZoom - mSmoothZoom) * Tuning::kZoomInAlpha;
            mSmoothZoom = ClampZoomToBounds(mSmoothZoom, in.NativeZoom, activeBounds);
        }

        // Smoothstep-shaped blend between native camera and dynamic smoothed camera,
        // clamped inside smoothed bounds (always inside hard ZoneBounds -> zero OOB void,
        // zero ScrollLimitMgr teleport snaps!).
        const float t = mBlend * mBlend * (3.0F - 2.0F * mBlend);
        float finalZoom = ClampZoomToBounds(
            in.NativeZoom + (mSmoothZoom - in.NativeZoom) * t,
            in.NativeZoom,
            activeBounds);
        float finalCx = nativeCx + (mSmoothCx - nativeCx) * t + mPeekX;
        float finalCy = nativeCy + (mSmoothCy - nativeCy) * t + mPeekY;
        if (peekActive) {
            clampToLeaderSafe(finalCx, finalCy, finalZoom);
        }
        Nsmb2CameraRect finalRect =
            BuildClampedRect(finalCx, finalCy, finalZoom, activeBounds);

        // Velocity-limit final camera output across consecutive non-teleport frames
        // while always honoring hard ZoneBounds safety!
        if (mHasPrevOutput && !zoneChanged) {
            // In distance-only mode the pan cap is measured against NSMB2's own camera
            // motion, so a fast native scroll (long falls, P-Switch runs) is never held
            // back and the player stays framed exactly as the native camera frames them.
            const float rideX =
                (distanceOnly && hadPrevNative) ? (nativeCx - prevNativeCx) : 0.0F;
            const float rideY =
                (distanceOnly && hadPrevNative) ? (nativeCy - prevNativeCy) : 0.0F;
            const float prevCx = mPrevOutRect.CenterX() + rideX;
            const float prevCy = mPrevOutRect.CenterY() + rideY;
            const float limitedZoom = ClampZoomToBounds(
                mPrevOutZoom + std::clamp(finalZoom - mPrevOutZoom,
                                          -Tuning::kMaxZoomStep, Tuning::kMaxZoomStep),
                in.NativeZoom,
                activeBounds);
            const float limitedCx =
                prevCx + std::clamp(finalRect.CenterX() - prevCx,
                                    -Tuning::kMaxPanStepX, Tuning::kMaxPanStepX);
            const float limitedCy =
                prevCy + std::clamp(finalRect.CenterY() - prevCy,
                                    -Tuning::kMaxPanStepY, Tuning::kMaxPanStepY);
            finalZoom = limitedZoom;
            finalRect = BuildClampedRect(
                limitedCx, limitedCy, finalZoom,
                in.ZoneBounds.IsFiniteAndValid() ? in.ZoneBounds : activeBounds);
        }

        out.Active = true;
        out.ApplyWrite = true;
        out.BlendWeight = mBlend;
        out.Zoom = finalZoom;
        out.Rect = finalRect;
        out.PrevZoom = mHasPrevOutput ? mPrevOutZoom : in.NativeZoom;
        out.PrevRect = mHasPrevOutput ? mPrevOutRect : in.NativeRect;

        mPrevOutZoom = finalZoom;
        mPrevOutRect = finalRect;
        mHasPrevOutput = true;
        return out;
    }

    template <typename Memory>
    static bool ReadGuestCameraInput(const Memory& mem,
                                     const Nsmb2CoopAddresses& kAddr,
                                     bool coopCourseActive,
                                     bool dynamicSettingEnabled,
                                     Nsmb2DynamicCameraInput* out,
                                     bool courseActive = false) noexcept {
        if (out == nullptr) {
            return false;
        }
        *out = {};
        out->CoopCourseActive = coopCourseActive;
        out->CourseActive = courseActive || coopCourseActive;
        out->DynamicSettingEnabled = dynamicSettingEnabled;
        if (!out->CourseActive) {
            return false;
        }

        using Off = Nsmb2CoopOffsets;
        const auto validPtr = [](uint32_t ptr) noexcept -> bool {
            return ptr >= 0x00100000U && (ptr & 3U) == 0U;
        };
        const auto readPtr = [&](uint32_t staticAddr, uint32_t* ptrOut) noexcept -> bool {
            uint32_t p = 0U;
            if (!mem.Read32(staticAddr, &p) || !validPtr(p)) {
                return false;
            }
            *ptrOut = p;
            return true;
        };
        const auto readFloat = [&](uint32_t addr, float* fOut) noexcept -> bool {
            uint32_t bits = 0U;
            if (!mem.Read32(addr, &bits)) {
                return false;
            }
            *fOut = std::bit_cast<float>(bits);
            return true;
        };
        const auto readRect = [&](uint32_t base, Nsmb2CameraRect* rOut) noexcept -> bool {
            return readFloat(base + 0x00U, &rOut->Left) &&
                   readFloat(base + 0x04U, &rOut->Bottom) &&
                   readFloat(base + 0x08U, &rOut->Right) &&
                   readFloat(base + 0x0CU, &rOut->Top);
        };

        uint32_t stageCam = 0U;
        if (!readPtr(kAddr.StageCameraPtr, &stageCam)) {
            return false;
        }
        out->StageCameraAddr = stageCam;

        uint8_t activeByte = 0U;
        if (!mem.Read8(stageCam + Off::kStageCamActive, &activeByte)) {
            return false;
        }
        out->CameraActive = (activeByte != 0U);

        if (!readFloat(stageCam + Off::kStageCamZoom, &out->NativeZoom) ||
            !readRect(stageCam + Off::kStageCamEffectiveBounds, &out->EffectiveBounds) ||
            !readRect(stageCam + Off::kStageCamRect, &out->NativeRect)) {
            return false;
        }
        out->ZoneMaxZoom = out->NativeZoom;

        // AreaTask state (Pause, Event/Closing, Boss/Fixed-zoom room flag, and full zone bounds).
        uint32_t areaTask = 0U;
        if (readPtr(kAddr.AreaTaskPtr, &areaTask)) {
            uint8_t fixedZoom = 0U;
            uint8_t areaState = 0U;
            if (mem.Read8(areaTask + Off::kAreaTaskFixedZoomFlag, &fixedZoom)) {
                out->BossOrFixedRoom = (fixedZoom != 0U);
            }
            if (mem.Read8(areaTask + Off::kAreaTaskState, &areaState)) {
                out->Paused = (areaState == 1U);
                out->AreaClosingOrEvent = (areaState >= 2U);
            }
        }

        // True immutable full zone bounds live in ScrollLimitMgr::mBaseZoneBounds
        // ([StageCamera + 0xB8] + 0x00..+0x0C), mirrored at AreaTask + 0x14..+0x20.
        // StageCamera + 0x1C..+0x28 is UpperBoundCtrl's ground-ceiling-locked 192u rect
        // (1.0x tall on ground stages where upper_bound == 0) and MUST NOT be used to
        // clamp dynamic zoom! Fall back to EffectiveBounds (+0x2C) only if both pointers
        // are unpopulated (e.g. minimal synthetic test fixtures).
        Nsmb2CameraRect fullZone{};
        uint32_t scrollLimitMgr = 0U;
        if (mem.Read32(stageCam + Off::kStageCamScrollLimitMgrPtr, &scrollLimitMgr) &&
            validPtr(scrollLimitMgr) &&
            readRect(scrollLimitMgr + Off::kScrollLimitMgrBaseBounds, &fullZone) &&
            fullZone.IsFiniteAndValid()) {
            out->ZoneBounds = fullZone;
        } else if (validPtr(areaTask) &&
                   readRect(areaTask + Off::kAreaTaskZoneBounds, &fullZone) &&
                   fullZone.IsFiniteAndValid()) {
            out->ZoneBounds = fullZone;
        } else {
            out->ZoneBounds = out->EffectiveBounds;
        }

        // ZoneCameraSettings: maxZoom, zone transition countdown, Goal/Boss/Special zoom.
        uint32_t zoneSettings = 0U;
        if (mem.Read32(stageCam + Off::kStageCamZoneSettingsPtr, &zoneSettings) &&
            validPtr(zoneSettings)) {
            float zMaxZoom = out->NativeZoom;
            if (readFloat(zoneSettings + Off::kZoneSettingsMaxZoom, &zMaxZoom) &&
                std::isfinite(zMaxZoom) && zMaxZoom > 0.1F && zMaxZoom <= 4.0F) {
                out->ZoneMaxZoom = zMaxZoom;
            }
            uint32_t transFrames = 0U;
            if (mem.Read32(zoneSettings + Off::kZoneSettingsTransFrames, &transFrames)) {
                out->ZoneTransitioning = (transFrames > 1U);
            }
            uint8_t scrollZoomState = 0U;
            if (mem.Read8(zoneSettings + Off::kZoneSettingsScrollState, &scrollZoomState) &&
                scrollZoomState != 0U) {
                out->GoalOrSpecialZoom = true;
            }
            uint32_t goalCtrl = 0U;
            uint32_t goalState = 0U;
            if (mem.Read32(zoneSettings + Off::kZoneSettingsGoalCtrlPtr, &goalCtrl) &&
                validPtr(goalCtrl) &&
                mem.Read32(goalCtrl + Off::kGoalZoomCtrlState, &goalState) &&
                goalState != 0U) {
                out->GoalOrSpecialZoom = true;
            }
        }

        // Global shared-camera flag (set during Goal Pole / special sequences).
        uint8_t sharedFlag = 0U;
        if (mem.Read8(kAddr.CameraSharedFlagAddr, &sharedFlag) && sharedFlag != 0U) {
            out->GoalOrSpecialZoom = true;
        }

        // AutoScrollCtrl: yield cleanly whenever an autoscroller has started or is active.
        uint32_t autoScroll = 0U;
        if (mem.Read32(stageCam + Off::kStageCamAutoScrollPtr, &autoScroll) &&
            validPtr(autoScroll)) {
            uint8_t hasAuto = 0U;
            uint8_t started = 0U;
            uint8_t scrolling = 0U;
            (void)mem.Read8(autoScroll + Off::kAutoScrollHasFlag, &hasAuto);
            (void)mem.Read8(autoScroll + Off::kAutoScrollStartedFlag, &started);
            (void)mem.Read8(autoScroll + Off::kAutoScrollActiveFlag, &scrolling);
            out->AutoScrollActive = (scrolling != 0U) || (hasAuto != 0U && started != 0U);
        }

        // CameraOverride (embedded at StageCamera + 0xD8): forced zoom, forced pos, or wave.
        const uint32_t ovBase = stageCam + Off::kStageCamOverrideOff;
        float ovZoom = 0.0F;
        uint32_t ovXBits = Off::kCameraOverridePosSentinel;
        uint32_t ovYBits = Off::kCameraOverridePosSentinel;
        uint8_t ovWave = 0U;
        (void)readFloat(ovBase + Off::kCamOverrideZoomOff, &ovZoom);
        (void)mem.Read32(ovBase + Off::kCamOverridePosXOff, &ovXBits);
        (void)mem.Read32(ovBase + Off::kCamOverridePosYOff, &ovYBits);
        (void)mem.Read8(ovBase + Off::kCamOverrideWaveFlagOff, &ovWave);
        out->CameraOverrideActive =
            (std::isfinite(ovZoom) && std::fabs(ovZoom) > 0.0001F) ||
            (ovXBits != Off::kCameraOverridePosSentinel) ||
            (ovYBits != Off::kCameraOverridePosSentinel) ||
            (ovWave != 0U);

        // Course EventMgr (+0x20 != 0 during cutscenes, pipes, doors, cannons, boss intros).
        uint32_t eventMgr = 0U;
        uint32_t activeEvent = 0U;
        if (readPtr(kAddr.EventMgrPtr, &eventMgr) &&
            mem.Read32(eventMgr + Off::kEventMgrActiveEventPtr, &activeEvent) &&
            activeEvent != 0U) {
            out->EventMgrActive = true;
        }

        // WipeMgrTop / WipeMgrBottom: any non-idle fader (state != 3) indicates transition wipe.
        const auto checkWipeActive = [&](uint32_t wipePtrAddr) noexcept -> bool {
            uint32_t wipeMgr = 0U;
            if (!readPtr(wipePtrAddr, &wipeMgr)) {
                return false;
            }
            for (const uint32_t faderOff : {Off::kWipeMgrFader0Ptr, Off::kWipeMgrFader1Ptr}) {
                uint32_t fader = 0U;
                uint8_t state = Off::kWipeFaderIdle;
                if (mem.Read32(wipeMgr + faderOff, &fader) && validPtr(fader) &&
                    mem.Read8(fader + Off::kWipeFaderState, &state) &&
                    state != Off::kWipeFaderIdle) {
                    return true;
                }
            }
            return false;
        };
        out->ScreenWipeActive =
            checkWipeActive(kAddr.WipeMgrTopPtr) || checkWipeActive(kAddr.WipeMgrBottomPtr);

        // PlayerMgr + P1/P2 positions and trackability.
        uint32_t playerMgr = 0U;
        if (readPtr(kAddr.PlayerMgrPtr, &playerMgr)) {
            uint16_t activeMask = 0U;
            uint32_t bubbleMask = 0U;
            uint32_t p1 = 0U;
            uint32_t p2 = 0U;
            (void)mem.Read16(playerMgr + Off::kPlayerMgrActiveMask, &activeMask);
            (void)mem.Read32(playerMgr + Off::kPlayerMgrBubbleMask, &bubbleMask);
            (void)mem.Read32(playerMgr + Off::kPlayerMgrPlayers + 0U, &p1);
            (void)mem.Read32(playerMgr + Off::kPlayerMgrPlayers + 4U, &p2);

            const auto readPlayer = [&](uint32_t ptr, uint32_t idx,
                                        bool* trackable, bool* isLeader,
                                        float* px, float* py) noexcept {
                if (!validPtr(ptr)) {
                    return;
                }
                const uint32_t bit = 1U << idx;
                if ((activeMask & bit) == 0U || (bubbleMask & bit) != 0U) {
                    return;
                }
                uint8_t camExclude = 0U;
                uint8_t leaderByte = 0U;
                float x = 0.0F;
                float y = 0.0F;
                if (!mem.Read8(ptr + Off::kPlayerCamExcludeStateOff, &camExclude) ||
                    camExclude == 1U || camExclude == 3U) {
                    return;
                }
                if (!readFloat(ptr + Off::kPlayerPosXOff, &x) ||
                    !readFloat(ptr + Off::kPlayerPosYOff, &y) ||
                    !std::isfinite(x) || !std::isfinite(y)) {
                    return;
                }
                (void)mem.Read8(ptr + Off::kPlayerIsCamLeaderOff, &leaderByte);
                *trackable = true;
                *isLeader = (leaderByte != 0U);
                *px = x;
                *py = y;
            };

            readPlayer(p1, 0U, &out->P1Trackable, &out->P1IsLeader, &out->P1X, &out->P1Y);
            readPlayer(p2, 1U, &out->P2Trackable, &out->P2IsLeader, &out->P2X, &out->P2Y);
        }

        return true;
    }

    template <typename Memory>
    bool WriteStageCameraDynamicRect(Memory& mem,
                                     uint32_t stageCam,
                                     float zoneMaxZoom,
                                     float nativeZoom,
                                     const Nsmb2DynamicCameraOutput& out) noexcept {
        using Off = Nsmb2CoopOffsets;
        if (!out.ApplyWrite || stageCam < 0x00100000U || (stageCam & 3U) != 0U ||
            !out.Rect.IsFiniteAndValid() || !std::isfinite(out.Zoom)) {
            return false;
        }

        // Save native StageCamera mZoom (+0x14) and mCameraRect (+0x3C..+0x48)
        // for exact compare-before-write restoration before next frame's
        // StageCamera::execute().
        SavedNativeStageCamera saved{};
        saved.StageCameraAddr = stageCam;
        if (!mem.Read32(stageCam + Off::kStageCamZoom, &saved.OrigZoomBits) ||
            !mem.Read32(stageCam + Off::kStageCamRect + 0x00U, &saved.OrigRectBits[0]) ||
            !mem.Read32(stageCam + Off::kStageCamRect + 0x04U, &saved.OrigRectBits[1]) ||
            !mem.Read32(stageCam + Off::kStageCamRect + 0x08U, &saved.OrigRectBits[2]) ||
            !mem.Read32(stageCam + Off::kStageCamRect + 0x0CU, &saved.OrigRectBits[3])) {
            return false;
        }

        const auto writeFloat = [&](uint32_t addr, float v) noexcept -> bool {
            return mem.Write32(addr, std::bit_cast<uint32_t>(v));
        };

        const float w = out.Rect.Width();
        const float h = out.Rect.Height();
        const float cx = out.Rect.CenterX();
        const float cy = out.Rect.CenterY();

        // Mirror StageCamera::updateRects (0x0021DBFC) for mInnerRect (+0x5C..+0x68):
        // Vanilla mZoom is always <= zoneMaxZoom so mInnerRect expands to zoneMaxZoom
        // when zoomed in. When our 2P camera zooms OUT (out.Zoom > zoneMaxZoom), NEVER
        // shrink mInnerRect below out.Rect (otherwise actors & off-screen checks think
        // on-screen players/objects near the edges are off-screen!).
        Nsmb2CameraRect inner = out.Rect;
        if (std::isfinite(zoneMaxZoom) && zoneMaxZoom > 0.1F &&
            out.Zoom < zoneMaxZoom - 0.0001F) {
            const float ihw = 0.5F * Tuning::kBaseViewWidth * zoneMaxZoom;
            const float ihh = 0.5F * Tuning::kBaseViewHeight * zoneMaxZoom;
            inner = {cx - ihw, cy - ihh, cx + ihw, cy + ihh};
        }

        const Nsmb2CameraRect prev =
            out.PrevRect.IsFiniteAndValid() ? out.PrevRect : out.Rect;
        const float prevZoom = std::isfinite(out.PrevZoom) ? out.PrevZoom : out.Zoom;

        const float baseHalfH =
            0.5F * Tuning::kBaseViewHeight *
            ((std::isfinite(nativeZoom) && nativeZoom > 0.1F) ? nativeZoom : 1.0F);
        // Anchor DistantView parallax Y to the ground-referenced native half-height
        // (equals cy at native zoom, and keeps midground hills grounded on the
        // stage floor during dynamic zoom-out instead of lifting their bottom skirt).
        const float dvY = out.Rect.Bottom + baseHalfH;

        const bool ok =
            writeFloat(stageCam + Off::kStageCamZoom, out.Zoom) &&
            writeFloat(stageCam + Off::kStageCamPrevZoom, prevZoom) &&
            writeFloat(stageCam + Off::kStageCamRect + 0x00U, out.Rect.Left) &&
            writeFloat(stageCam + Off::kStageCamRect + 0x04U, out.Rect.Bottom) &&
            writeFloat(stageCam + Off::kStageCamRect + 0x08U, out.Rect.Right) &&
            writeFloat(stageCam + Off::kStageCamRect + 0x0CU, out.Rect.Top) &&
            writeFloat(stageCam + Off::kStageCamPrevRect + 0x00U, prev.Left) &&
            writeFloat(stageCam + Off::kStageCamPrevRect + 0x04U, prev.Bottom) &&
            writeFloat(stageCam + Off::kStageCamPrevRect + 0x08U, prev.Right) &&
            writeFloat(stageCam + Off::kStageCamPrevRect + 0x0CU, prev.Top) &&
            writeFloat(stageCam + Off::kStageCamInnerRect + 0x00U, inner.Left) &&
            writeFloat(stageCam + Off::kStageCamInnerRect + 0x04U, inner.Bottom) &&
            writeFloat(stageCam + Off::kStageCamInnerRect + 0x08U, inner.Right) &&
            writeFloat(stageCam + Off::kStageCamInnerRect + 0x0CU, inner.Top) &&
            writeFloat(stageCam + Off::kStageCamDerivedWidth, w) &&
            writeFloat(stageCam + Off::kStageCamDerivedHeight, h) &&
            writeFloat(stageCam + Off::kStageCamDerivedLeft, out.Rect.Left) &&
            writeFloat(stageCam + Off::kStageCamDerivedCenterX, cx) &&
            writeFloat(stageCam + Off::kStageCamDerivedRight, out.Rect.Right) &&
            writeFloat(stageCam + Off::kStageCamDerivedTop, out.Rect.Top) &&
            writeFloat(stageCam + Off::kStageCamDerivedCenterY, cy) &&
            writeFloat(stageCam + Off::kStageCamDerivedBottom, out.Rect.Bottom) &&
            writeFloat(stageCam + Off::kStageCamScreenRect + 0x00U, out.Rect.Left) &&
            writeFloat(stageCam + Off::kStageCamScreenRect + 0x04U, -out.Rect.Top) &&
            writeFloat(stageCam + Off::kStageCamScreenRect + 0x08U, out.Rect.Right) &&
            writeFloat(stageCam + Off::kStageCamScreenRect + 0x0CU, -out.Rect.Bottom) &&
            writeFloat(stageCam + Off::kStageCamPrevScreenRect + 0x00U, prev.Left) &&
            writeFloat(stageCam + Off::kStageCamPrevScreenRect + 0x04U, -prev.Top) &&
            writeFloat(stageCam + Off::kStageCamPrevScreenRect + 0x08U, prev.Right) &&
            writeFloat(stageCam + Off::kStageCamPrevScreenRect + 0x0CU, -prev.Bottom) &&
            writeFloat(stageCam + Off::kStageCamDistantViewX, cx) &&
            writeFloat(stageCam + Off::kStageCamDistantViewY, dvY);

        if (!ok) {
            return false;
        }

        saved.WrittenZoomBits = std::bit_cast<uint32_t>(out.Zoom);
        saved.WrittenRectBits[0] = std::bit_cast<uint32_t>(out.Rect.Left);
        saved.WrittenRectBits[1] = std::bit_cast<uint32_t>(out.Rect.Bottom);
        saved.WrittenRectBits[2] = std::bit_cast<uint32_t>(out.Rect.Right);
        saved.WrittenRectBits[3] = std::bit_cast<uint32_t>(out.Rect.Top);
        saved.Valid = true;
        mSavedNative = saved;
        return true;
    }

    template <typename Memory>
    void RestoreSavedNativeStageCamera(Memory& mem, uint32_t stageCameraPtrAddr) noexcept {
        if (!mSavedNative.Valid) {
            return;
        }
        using Off = Nsmb2CoopOffsets;
        const SavedNativeStageCamera saved = mSavedNative;
        mSavedNative = {};

        uint32_t curCam = 0U;
        if (!mem.Read32(stageCameraPtrAddr, &curCam) || curCam != saved.StageCameraAddr) {
            return;
        }

        bool restoredRect = false;
        const auto restoreIfUnchanged = [&](uint32_t addr, uint32_t expected, uint32_t orig) noexcept -> bool {
            uint32_t cur = 0U;
            if (mem.Read32(addr, &cur) && cur == expected) {
                return mem.Write32(addr, orig);
            }
            return false;
        };

        (void)restoreIfUnchanged(curCam + Off::kStageCamZoom, saved.WrittenZoomBits, saved.OrigZoomBits);
        for (uint32_t i = 0U; i < 4U; ++i) {
            if (restoreIfUnchanged(curCam + Off::kStageCamRect + i * 4U,
                                   saved.WrittenRectBits[i], saved.OrigRectBits[i])) {
                restoredRect = true;
            }
        }
        // Keep derived edges (+0x6C..+0x88) and mScreenRect (+0x8C..+0x98) consistent
        // with the restored native rect even if StageCamera::execute() early-exits
        // (e.g. mActive == 0, pause, or co-op teardown).
        if (restoredRect) {
            const float l = std::bit_cast<float>(saved.OrigRectBits[0]);
            const float b = std::bit_cast<float>(saved.OrigRectBits[1]);
            const float r = std::bit_cast<float>(saved.OrigRectBits[2]);
            const float t = std::bit_cast<float>(saved.OrigRectBits[3]);
            if (std::isfinite(l) && std::isfinite(b) && std::isfinite(r) && std::isfinite(t) &&
                r > l && t > b) {
                const auto writeFloat = [&](uint32_t addr, float v) noexcept {
                    (void)mem.Write32(addr, std::bit_cast<uint32_t>(v));
                };
                writeFloat(curCam + Off::kStageCamInnerRect + 0x00U, l);
                writeFloat(curCam + Off::kStageCamInnerRect + 0x04U, b);
                writeFloat(curCam + Off::kStageCamInnerRect + 0x08U, r);
                writeFloat(curCam + Off::kStageCamInnerRect + 0x0CU, t);
                writeFloat(curCam + Off::kStageCamDerivedWidth, r - l);
                writeFloat(curCam + Off::kStageCamDerivedHeight, t - b);
                writeFloat(curCam + Off::kStageCamDerivedLeft, l);
                writeFloat(curCam + Off::kStageCamDerivedCenterX, 0.5F * (l + r));
                writeFloat(curCam + Off::kStageCamDerivedRight, r);
                writeFloat(curCam + Off::kStageCamDerivedTop, t);
                writeFloat(curCam + Off::kStageCamDerivedCenterY, 0.5F * (b + t));
                writeFloat(curCam + Off::kStageCamDerivedBottom, b);
                writeFloat(curCam + Off::kStageCamScreenRect + 0x00U, l);
                writeFloat(curCam + Off::kStageCamScreenRect + 0x04U, -t);
                writeFloat(curCam + Off::kStageCamScreenRect + 0x08U, r);
                writeFloat(curCam + Off::kStageCamScreenRect + 0x0CU, -b);
                writeFloat(curCam + Off::kStageCamDistantViewX, 0.5F * (l + r));
                writeFloat(curCam + Off::kStageCamDistantViewY, 0.5F * (b + t));
            }
        }
    }

  private:
    struct SavedNativeStageCamera {
        bool Valid = false;
        uint32_t StageCameraAddr = 0U;
        uint32_t OrigZoomBits = 0U;
        std::array<uint32_t, 4U> OrigRectBits{};
        uint32_t WrittenZoomBits = 0U;
        std::array<uint32_t, 4U> WrittenRectBits{};
    };

    bool mInitialized = false;
    bool mHasPrevOutput = false;
    uint32_t mLastStageCameraAddr = 0U;
    Nsmb2CameraRect mLastZoneBounds{};
    Nsmb2CameraRect mSmoothBounds{};
    float mLastNativeCx = 0.0F;
    float mLastNativeCy = 0.0F;
    float mSmoothCx = 0.0F;
    float mSmoothCy = 0.0F;
    float mTargetVertAnchor = 0.0F;
    float mLeaderWeight = 0.0F;
    float mPrevMidX = 0.0F;
    float mPrevMidY = 0.0F;
    bool mHasPrevMidX = false;
    float mLookAheadX = 0.0F;
    float mPeekX = 0.0F;
    float mPeekY = 0.0F;
    float mSmoothZoom = 1.0F;
    float mBlend = 0.0F;
    float mPrevOutZoom = 1.0F;
    Nsmb2CameraRect mPrevOutRect{};
    SavedNativeStageCamera mSavedNative{};
};

} // namespace nsmb2_coop
} // namespace StarboardTitle
