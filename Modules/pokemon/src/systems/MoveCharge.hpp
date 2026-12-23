#pragma once

#include "data/PokemonCatalog.hpp"

#include <algorithm>

namespace MoveCharge
{
    constexpr float kFullSeconds = 1.5f;
    constexpr float kMinReach = 0.5f;
    constexpr float kMinPower = 0.6f;
    // AI casts have no hold input and use the unmodified catalog values.
    constexpr float kCatalogCast = -1.f;
    constexpr float kMaxReach = 1.5f;
    constexpr float kMaxPower = 1.5f;

    inline float Advance(float fraction, float dt)
    {
        return std::clamp(fraction + std::max(dt, 0.f) / kFullSeconds, 0.f, 1.f);
    }

    // Always scale a catalog copy, never a previous frame's result.
    inline MoveDef Apply(MoveDef move, float fraction)
    {
        if(fraction == kCatalogCast)
            return move;
        const float t = std::clamp(fraction, 0.f, 1.f);
        const float reach = kMinReach + t * (kMaxReach - kMinReach);
        const float power = kMinPower + t * (kMaxPower - kMinPower);
        // Keep the widest sweep below the 0.6 m launch height on level ground.
        if(move.id == "water_gun")
            move.radius += 0.15f * t;
        move.range *= reach;
        move.lungeDistance *= reach;
        move.chargeSpeed *= reach;
        move.projectileSpeed *= reach;
        move.power *= power;
        move.statusDps *= power;
        move.inflictIntensity *= power;
        return move;
    }
}
