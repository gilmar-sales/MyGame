#pragma once

#include <Freya/Math/Math.hpp>

#include <algorithm>
#include <cmath>

/// Terrain following for moves. `ground(point)` returns the std::optional height of the
/// floor under (or slightly above) a point.
namespace MoveTerrain
{
    constexpr float kMaxSlope  = 1.0f; // 45 degrees, the characters' walkable limit.
    constexpr float kStepSlack = 0.3f; // Small ledges a move still climbs.
    constexpr float kSample    = 0.4f;

    /// Anything steeper is a wall or a cliff: the move keeps its height there.
    inline bool Walkable(float rise, float run)
    {
        return std::abs(rise) <= run * kMaxSlope + kStepSlack;
    }

    /// Height to add to `to` so it stays as far above the floor as `from` was.
    template <typename Ground>
    float Follow(const Ground &ground, const fra::Vec3 &from, const fra::Vec3 &to)
    {
        const auto before = ground(from);
        const auto after  = ground(to);
        if(!before || !after)
            return 0.f;
        const float rise = *after - *before;
        return Walkable(rise, std::hypot(to.x - from.x, to.z - from.z)) ? rise : 0.f;
    }

    /// Pitches a straight beam so it clears the floor ahead of `feet`, up to the first wall.
    template <typename Ground>
    fra::Vec3 AimBeam(const Ground &ground, const fra::Vec3 &feet, const fra::Vec3 &forward,
                      float range)
    {
        const auto base = ground(feet);
        if(!base)
            return forward;
        fra::Vec3 previous {feet.x, *base, feet.z};
        float     travelled = 0.f;
        float     slope     = -kMaxSlope;
        bool      sampled   = false;
        while(travelled < range - 1e-3f)
        {
            const float step = std::min(kSample, range - travelled);
            travelled += step;
            const auto next   = previous + forward * step;
            const auto height = ground(next);
            if(!height || !Walkable(*height - previous.y, step))
                break;
            previous = {next.x, *height, next.z};
            // Ignore the first metre: a pebble underfoot must not tilt the whole beam.
            if(travelled >= 1.f)
            {
                slope   = std::max(slope, (*height - *base) / travelled);
                sampled = true;
            }
        }
        if(!sampled)
            return forward;
        return fra::Normalize(forward + fra::Vec3 {0.f, std::min(slope, kMaxSlope), 0.f});
    }
} // namespace MoveTerrain
