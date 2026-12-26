#pragma once

// Pure locomotion math shared by the player (CharacterMotorSystem) and the wild AI
// (WildAISystem). No engine dependencies: only the header-only Freya math module and <cmath>, so it is unit-testable.
//
// Conventions
//  * Planar vectors are fra::Vec2 (x, z).
//  * Yaw is a rotation about +Y in radians; the body's local +Z (mesh front) points to
//    (sin yaw, cos yaw). YawToQuat(yaw) equals quatLookAt(-front, up) used by the old code.
//  * The step only computes; the caller applies the result to physics (single writer).

#include <Freya/Math/Math.hpp>

#include <algorithm>
#include <cmath>

namespace Locomotion
{
    constexpr float kPi    = 3.14159265358979f;
    constexpr float kTwoPi = 6.28318530717959f;

    enum class Mode
    {
        Ground,
        Crouch,
        Air,
        Swim,
    };

    struct Settings
    {
        float walkSpeed = 4.0f; ///< Reference speeds for turn-rate interpolation.
        float runSpeed  = 7.0f;

        float groundAccel = 18.0f; ///< units/s^2 while speeding up / changing direction
        float brakeDecel  = 24.0f; ///< units/s^2 while slowing down
        float airControl  = 0.35f; ///< fraction of groundAccel available in the air

        float turnStill  = 720.0f; ///< deg/s at rest
        float turnWalk   = 540.0f; ///< deg/s at walkSpeed
        float turnRun    = 360.0f; ///< deg/s at runSpeed
        float turnCrouch = 270.0f;
        float turnAir    = 180.0f;
        float turnSwim   = 200.0f;

        float swimControl = 0.45f; ///< fraction of groundAccel / brakeDecel in water

        /// Speed scale vs. heading error (frontal locomotion): 100% up to full, 0 from none.
        float fullSpeedAngleDeg = 30.0f;
        float zeroSpeedAngleDeg = 135.0f;

        float snapAngleDeg = 0.5f;     ///< Final tolerance: closer than this snaps to target.
        float maxSubstep   = 1.0f / 60.0f;
    };

    /// Per-entity physical multipliers (species profile). 1 = the shared defaults.
    struct Profile
    {
        float accelMul = 1.0f;
        float brakeMul = 1.0f;
        float turnMul  = 1.0f;
    };

    /// Settings scaled by a profile. Non-finite or non-positive multipliers are ignored.
    [[nodiscard]] inline Settings Scale(const Settings &base, const Profile &p)
    {
        const auto ok = [](float m) { return std::isfinite(m) && m > 0.0f; };
        Settings   s  = base;
        if(ok(p.accelMul))
        {
            s.groundAccel *= p.accelMul;
        }
        if(ok(p.brakeMul))
        {
            s.brakeDecel *= p.brakeMul;
        }
        if(ok(p.turnMul))
        {
            s.turnStill *= p.turnMul;
            s.turnWalk *= p.turnMul;
            s.turnRun *= p.turnMul;
            s.turnCrouch *= p.turnMul;
            s.turnAir *= p.turnMul;
            s.turnSwim *= p.turnMul;
        }
        return s;
    }

    /// Per-entity state. Zero-initialised means "not initialised yet".
    struct State
    {
        fra::Vec2 velocity {0.0f}; ///< Commanded XZ velocity (after limits and reconciliation)
        fra::Vec2 commanded {0.0f}; ///< Same, before reconciliation with measured velocity
        float     yaw        = 0.0f;
        float     turnSign   = 1.0f; ///< Last valid turn direction, used for exact 180° flips
        bool      initialized = false;
    };

    struct Input
    {
        /// Wanted XZ velocity. Its length is the wanted speed (preserved, never renormalised).
        fra::Vec2 intent {0.0f};
        /// Optional independent look direction (AI). When set the body turns toward it and the
        /// velocity follows `intent` as given instead of the body front.
        bool      hasFacing = false;
        fra::Vec2 facing {0.0f};
        Mode      mode = Mode::Ground;
        /// Velocity measured by physics (for reconciliation after collisions).
        bool      hasMeasured = false;
        fra::Vec2 measured {0.0f};
    };

    struct Output
    {
        float     yaw = 0.0f;
        fra::Vec2 velocity {0.0f};
        fra::Vec2 commanded {0.0f}; ///< Pre-reconciliation velocity: expected progress for AI
        bool      turning = false; ///< Still rotating toward the target after this step.
    };

    [[nodiscard]] inline float Radians(float deg) { return deg * (kPi / 180.0f); }

    [[nodiscard]] inline float WrapAngle(float a)
    {
        a = std::fmod(a + kPi, kTwoPi);
        if(a < 0.0f)
        {
            a += kTwoPi;
        }
        return a - kPi;
    }

    /// Yaw of a planar direction; 0 for near-zero vectors (callers check length first).
    [[nodiscard]] inline float YawOf(const fra::Vec2 &dir)
    {
        return std::atan2(dir.x, dir.y);
    }

    [[nodiscard]] inline fra::Vec2 Front(float yaw) { return {std::sin(yaw), std::cos(yaw)}; }

    [[nodiscard]] inline fra::Quat YawToQuat(float yaw)
    {
        return fra::AngleAxis(yaw, fra::Vec3 {0.0f, 1.0f, 0.0f});
    }

    [[nodiscard]] inline float QuatToYaw(const fra::Quat &q)
    {
        const fra::Vec3 f = q * fra::Vec3 {0.0f, 0.0f, 1.0f};
        if(f.x * f.x + f.z * f.z < 1e-8f)
        {
            return 0.0f;
        }
        return std::atan2(f.x, f.z);
    }

    [[nodiscard]] inline bool HasLength(const fra::Vec2 &v, float eps = 1e-4f)
    {
        return v.x * v.x + v.y * v.y > eps * eps;
    }

    /// Keep tangential motion and enforce a minimum outward speed relative to the
    /// support. At the exact apex there is no downhill direction, so use motion
    /// or, from rest, the character's facing.
    [[nodiscard]] inline fra::Vec2 SlideOffCharacter(fra::Vec2 velocity, fra::Vec2 support,
                                                     fra::Vec2 normalXZ, float yaw)
    {
        constexpr float minSlideSpeed = 2.0f;
        const fra::Vec2 relative = velocity - support;
        const fra::Vec2 outward = HasLength(normalXZ) ? fra::Normalize(normalXZ)
                                : HasLength(relative) ? fra::Normalize(relative)
                                                      : Front(yaw);
        return velocity + outward * std::max(0.0f, minSlideSpeed - fra::Dot(relative, outward));
    }

    /// Shortest signed angle from `from` to `to` about Y (positive = increasing yaw), via
    /// cross/dot. At exactly 180° (within `eps`) the fallback sign is used.
    [[nodiscard]] inline float SignedAngle(float from, float to, float fallbackSign = 1.0f,
                                           float eps = 1e-4f)
    {
        const fra::Vec2 a = Front(from);
        const fra::Vec2 b = Front(to);
        const float     cross = a.y * b.x - a.x * b.y; // sin(to - from)
        const float     dot   = a.x * b.x + a.y * b.y; // cos(to - from)
        const float     angle = std::atan2(cross, dot);
        if(std::abs(angle) > kPi - eps)
        {
            return (fallbackSign < 0.0f ? -1.0f : 1.0f) * kPi;
        }
        return angle;
    }

    /// Turn rate (rad/s) for the current mode, interpolated by horizontal speed on the ground.
    [[nodiscard]] inline float TurnRate(const Settings &s, Mode mode, float speed)
    {
        if(mode == Mode::Air)
        {
            return Radians(s.turnAir);
        }
        if(mode == Mode::Crouch)
        {
            return Radians(s.turnCrouch);
        }
        if(mode == Mode::Swim)
        {
            return Radians(s.turnSwim);
        }
        float deg;
        if(speed <= 0.0f)
        {
            deg = s.turnStill;
        }
        else if(speed < s.walkSpeed)
        {
            deg = s.turnStill + (s.turnWalk - s.turnStill) * (speed / s.walkSpeed);
        }
        else if(speed < s.runSpeed)
        {
            const float t = (speed - s.walkSpeed) / std::max(s.runSpeed - s.walkSpeed, 1e-3f);
            deg           = s.turnWalk + (s.turnRun - s.turnWalk) * t;
        }
        else
        {
            deg = s.turnRun;
        }
        return Radians(deg);
    }

    /// 1 up to fullSpeedAngle, 0 from zeroSpeedAngle, linear in between.
    [[nodiscard]] inline float AlignmentScale(const Settings &s, float absErrorRad)
    {
        const float full = Radians(s.fullSpeedAngleDeg);
        const float zero = Radians(s.zeroSpeedAngleDeg);
        if(absErrorRad <= full)
        {
            return 1.0f;
        }
        if(absErrorRad >= zero)
        {
            return 0.0f;
        }
        return 1.0f - (absErrorRad - full) / (zero - full);
    }

    /// Moves `current` toward `target` changing its vector by at most `maxDelta` (length-based,
    /// so diagonals get no advantage).
    [[nodiscard]] inline fra::Vec2 ApproachVector(const fra::Vec2 &current, const fra::Vec2 &target,
                                                  float maxDelta)
    {
        const fra::Vec2 delta = target - current;
        const float     len   = std::sqrt(delta.x * delta.x + delta.y * delta.y);
        if(len <= maxDelta || len < 1e-6f)
        {
            return target;
        }
        return current + delta * (maxDelta / len);
    }

    [[nodiscard]] inline bool IsFinite(const fra::Vec2 &v)
    {
        return std::isfinite(v.x) && std::isfinite(v.y);
    }

    /// (Re)start from the real pose: drops any stale command.
    inline void Reset(State &state, float yaw, const fra::Vec2 &velocity = fra::Vec2 {0.0f})
    {
        state.yaw         = std::isfinite(yaw) ? yaw : 0.0f;
        state.velocity    = IsFinite(velocity) ? velocity : fra::Vec2 {0.0f};
        state.commanded   = state.velocity;
        state.turnSign    = 1.0f;
        state.initialized = true;
    }

    namespace detail
    {
        inline void SubStep(const Settings &s, State &st, const Input &in, float h, bool &turning)
        {
            const float curSpeed = std::sqrt(st.velocity.x * st.velocity.x +
                                             st.velocity.y * st.velocity.y);
            const bool  hasIntent = HasLength(in.intent);
            const float wantSpeed = hasIntent
                                        ? std::sqrt(in.intent.x * in.intent.x +
                                                    in.intent.y * in.intent.y)
                                        : 0.0f;

            // --- target orientation -------------------------------------------------------
            bool  hasTarget = false;
            float targetYaw = st.yaw;
            if(in.hasFacing && HasLength(in.facing))
            {
                hasTarget = true;
                targetYaw = YawOf(in.facing);
            }
            else if(!in.hasFacing && hasIntent)
            {
                hasTarget = true;
                targetYaw = YawOf(in.intent);
            }

            float remaining = 0.0f;
            if(hasTarget)
            {
                const float err = SignedAngle(st.yaw, targetYaw, st.turnSign);
                const float rate = TurnRate(s, in.mode, curSpeed);
                const float maxStep = rate * h;
                if(std::abs(err) <= Radians(s.snapAngleDeg) || std::abs(err) <= maxStep)
                {
                    st.yaw = targetYaw;
                    remaining = 0.0f;
                }
                else
                {
                    const float sign = err < 0.0f ? -1.0f : 1.0f;
                    st.yaw           = WrapAngle(st.yaw + sign * maxStep);
                    st.turnSign      = sign;
                    remaining        = std::abs(err) - maxStep;
                }
            }
            turning = remaining > 0.0f;

            // --- desired velocity ---------------------------------------------------------
            fra::Vec2 desired {0.0f};
            if(hasIntent)
            {
                if(in.hasFacing)
                {
                    desired = in.intent; // independent look: keep the requested direction
                }
                else
                {
                    desired = Front(st.yaw) * (wantSpeed * AlignmentScale(s, remaining));
                }
            }

            // --- accelerate / brake -------------------------------------------------------
            float accel;
            if(in.mode == Mode::Air)
            {
                // Preserve momentum without input; limited steering with it.
                if(!hasIntent)
                {
                    desired = st.velocity;
                }
                accel = s.groundAccel * s.airControl;
            }
            else
            {
                const float desiredSpeed = std::sqrt(desired.x * desired.x + desired.y * desired.y);
                accel = desiredSpeed < curSpeed - 1e-4f ? s.brakeDecel : s.groundAccel;
                if(in.mode == Mode::Swim)
                {
                    accel *= s.swimControl;
                }
            }
            st.velocity  = ApproachVector(st.velocity, desired, accel * h);
            st.commanded = st.velocity;

            // --- reconcile with what physics resolved (walls) -----------------------------
            if(in.hasMeasured && in.mode != Mode::Air && IsFinite(in.measured))
            {
                const float m = std::sqrt(in.measured.x * in.measured.x +
                                          in.measured.y * in.measured.y);
                const float v = std::sqrt(st.velocity.x * st.velocity.x +
                                          st.velocity.y * st.velocity.y);
                // Allow a couple of steps of lag between command and measurement.
                const float cap = m + s.groundAccel * h * 2.0f;
                if(v > cap && v > 1e-6f)
                {
                    st.velocity *= cap / v;
                }
            }
        }
    } // namespace detail

    /// Advances one locomotion step. Zero/negative/non-finite dt returns the current state.
    /// Long frames are subdivided; the final command is returned once.
    inline Output Step(const Settings &settings, State &state, const Input &input, float dt)
    {
        Output out;
        if(!state.initialized)
        {
            Reset(state, 0.0f);
        }
        out.yaw      = state.yaw;
        out.velocity = state.velocity;
        out.commanded = state.commanded;
        if(!(dt > 0.0f) || !std::isfinite(dt))
        {
            return out;
        }

        Input in = input;
        if(!IsFinite(in.intent))
        {
            in.intent = fra::Vec2 {0.0f};
        }
        if(!IsFinite(in.facing))
        {
            in.hasFacing = false;
        }

        const int   n = std::max(1, static_cast<int>(std::ceil(dt / settings.maxSubstep - 1e-4f)));
        const float h = dt / static_cast<float>(n);
        bool        turning = false;
        for(int i = 0; i < n; ++i)
        {
            detail::SubStep(settings, state, in, h, turning);
        }
        if(!IsFinite(state.velocity) || !std::isfinite(state.yaw))
        {
            Reset(state, std::isfinite(state.yaw) ? state.yaw : 0.0f);
        }

        out.yaw      = state.yaw;
        out.velocity = state.velocity;
        out.commanded = state.commanded;
        out.turning  = turning;
        return out;
    }
} // namespace Locomotion
