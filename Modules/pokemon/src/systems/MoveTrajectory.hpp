#pragma once

#include "data/PokemonCatalog.hpp"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>

namespace MoveTrajectory
{
    constexpr float kSpawnHeight = 0.75f;
    constexpr float kSpawnForward = 0.55f;
    constexpr float kEmberLift = 5.2f;
    constexpr float kGravity = 18.0f;
    constexpr float kScorchRadius = 0.72f;

    inline glm::vec3 Spawn(const glm::vec3 &origin, const glm::vec3 &forward)
    {
        return origin + glm::vec3 {0, kSpawnHeight, 0} + forward * kSpawnForward;
    }

    inline glm::vec3 LaneDirection(const MoveDef &move, const glm::vec3 &forward, float lane)
    {
        return glm::angleAxis(lane * move.projectileSpread, glm::vec3 {0, 1, 0}) * forward;
    }

    inline glm::vec3 BubbleOffset(const glm::vec3 &direction, float lane)
    {
        return glm::vec3 {direction.z, 0, -direction.x} * (lane * 0.32f);
    }

    inline bool IsBallistic(ProjectileStyle style)
    {
        return style == ProjectileStyle::Ember || style == ProjectileStyle::Seed;
    }

    constexpr float kTrailSeconds = 0.30f;
    constexpr float kTrailLength = 2.50f;

    // Constant gravity makes the recent path recoverable from the current velocity.
    // Speed peaks at one of the two endpoints, bounding the entire arc length.
    inline float TrailDuration(const glm::vec3 &velocity, float age)
    {
        const float window = std::clamp(age, 0.f, kTrailSeconds);
        const auto earlier = velocity + glm::vec3 {0, kGravity * window, 0};
        const float speed = std::max(glm::length(velocity), glm::length(earlier));
        return speed * window > kTrailLength ? kTrailLength / speed : window;
    }

    inline glm::vec3 TrailOffset(const glm::vec3 &velocity, float secondsBack)
    {
        return -velocity * secondsBack -
               glm::vec3 {0, 0.5f * kGravity * secondsBack * secondsBack, 0};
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

    inline glm::vec3 Flight(const MoveDef &move, const glm::vec3 &direction, float t)
    {
        glm::vec3 offset = direction * ((move.projectileSpeed > 0 ? move.projectileSpeed : 10.f) * t);
        if(IsBallistic(move.projectileStyle))
            offset.y += (LaunchLift(move) - 0.5f * kGravity * t) * t;
        return offset;
    }
}
