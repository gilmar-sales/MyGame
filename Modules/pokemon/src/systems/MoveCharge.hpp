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

    struct AimInput
    {
        bool pressed[4] {}; // edges of the move buttons
        bool ready[4] {};   // slot can start right now
        bool confirm = false;
        bool cancel = false;
    };

    /// One tick of the player's aim. A move button starts charging its slot, no need to hold it;
    /// confirm (or the same button again) casts, cancel drops it, another button switches slot.
    /// Returns the slot to cast with the current charge, or -1. The caller then clears the aim.
    inline int StepAim(int &slot, float &charge, const AimInput &input, float dt)
    {
        if(slot >= 0 && (input.cancel || !input.ready[slot]))
        {
            slot = -1;
            charge = 0.f;
            return -1;
        }
        for(int i = 0; i < 4; ++i)
        {
            if(!input.pressed[i] || !input.ready[i])
                continue;
            if(i == slot)
                return slot;
            slot = i;
            charge = 0.f;
            return -1;
        }
        if(slot < 0)
            return -1;
        if(input.confirm)
            return slot;
        charge = Advance(charge, dt); // full charge never auto-casts
        return -1;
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
