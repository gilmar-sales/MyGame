#pragma once

#include "data/PokemonCatalog.hpp"

#include <Freya/Math/Math.hpp>

#include <algorithm>

namespace MoveTrajectory
{
    constexpr float kLeafRadius = 0.55f;
    constexpr float kSpawnHeight = 0.75f;
    constexpr float kSpawnForward = 0.55f;
    constexpr float kEmberLift = 5.2f;
    constexpr float kGravity = 18.0f;
    constexpr float kScorchRadius = 0.72f;

    inline fra::Vec3 Spawn(const fra::Vec3 &origin, const fra::Vec3 &forward)
    {
        return origin + fra::Vec3 {0, kSpawnHeight, 0} + forward * kSpawnForward;
    }

    inline fra::Vec3 LaneDirection(const MoveDef &move, const fra::Vec3 &forward, float lane)
    {
        return fra::AngleAxis(lane * move.projectileSpread, fra::Vec3 {0, 1, 0}) * forward;
    }

    inline fra::Vec3 BubbleOffset(const fra::Vec3 &direction, float lane)
    {
        return fra::Vec3 {direction.z, 0, -direction.x} * (lane * 0.32f);
    }

    inline bool IsBallistic(ProjectileStyle style)
    {
        return style == ProjectileStyle::Ember || style == ProjectileStyle::Seed;
    }

    constexpr float kTrailSeconds = 0.30f;
    constexpr float kTrailLength = 2.50f;

    // Constant gravity makes the recent path recoverable from the current velocity.
    // Speed peaks at one of the two endpoints, bounding the entire arc length.
    inline float TrailDuration(const fra::Vec3 &velocity, float age)
    {
        const float window = std::clamp(age, 0.f, kTrailSeconds);
        const auto earlier = velocity + fra::Vec3 {0, kGravity * window, 0};
        const float speed = std::max(fra::Length(velocity), fra::Length(earlier));
        return speed * window > kTrailLength ? kTrailLength / speed : window;
    }

    inline fra::Vec3 TrailOffset(const fra::Vec3 &velocity, float secondsBack)
    {
        return -velocity * secondsBack -
               fra::Vec3 {0, 0.5f * kGravity * secondsBack * secondsBack, 0};
    }

    inline float LaunchLift(const MoveDef &move)
    {
        if(move.projectileStyle == ProjectileStyle::Ember)
            return kEmberLift;
        if(move.projectileStyle != ProjectileStyle::Seed || move.projectileSpeed <= 0.f ||
           move.range <= kSpawnForward)
            return 0.f;

        // On level ground the seed touches down at the charged range from the caster.
        const float time = (move.range - kSpawnForward) / move.projectileSpeed;
        return 0.5f * kGravity * time + (move.projectileRadius - kSpawnHeight) / time;
    }

    inline fra::Vec3 Flight(const MoveDef &move, const fra::Vec3 &direction, float t)
    {
        fra::Vec3 offset = direction * ((move.projectileSpeed > 0 ? move.projectileSpeed : 10.f) * t);
        if(IsBallistic(move.projectileStyle))
            offset.y += (LaunchLift(move) - 0.5f * kGravity * t) * t;
        return offset;
    }
}
